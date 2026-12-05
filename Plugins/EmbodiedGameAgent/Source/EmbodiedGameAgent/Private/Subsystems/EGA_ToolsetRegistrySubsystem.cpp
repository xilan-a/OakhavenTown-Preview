// Copyright Cooker Project. All Rights Reserved.

#include "Subsystems/EGA_ToolsetRegistrySubsystem.h"

#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EmbodiedGameAgent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_Tags.h"

namespace EGA_ToolsetInternal
{
	using FCompactJsonWriter = TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;

	static FString SerializeJsonObjectCompact(const TSharedRef<FJsonObject>& Obj)
	{
		FString Out;
		const TSharedRef<FCompactJsonWriter> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Obj, Writer);
		return Out;
	}

	static TSharedPtr<FJsonObject> ParseArgsObject(const FString& ArgsJson)
	{
		if (ArgsJson.TrimStartAndEnd().IsEmpty()) return MakeShared<FJsonObject>();
		TSharedPtr<FJsonObject> Parsed;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ArgsJson);
		if (FJsonSerializer::Deserialize(Reader, Parsed) && Parsed.IsValid()) return Parsed;
		return MakeShared<FJsonObject>();
	}

	static FString GetStringArg(const TSharedPtr<FJsonObject>& Args, const TCHAR* Key, const FString& DefaultVal = FString())
	{
		if (!Args.IsValid()) return DefaultVal;
		FString Val;
		if (Args->TryGetStringField(Key, Val)) return Val.TrimStartAndEnd();
		return DefaultVal;
	}

	static float GetFloatArg(const TSharedPtr<FJsonObject>& Args, const TCHAR* Key, float DefaultVal)
	{
		if (!Args.IsValid()) return DefaultVal;
		double Val = 0.0;
		if (Args->TryGetNumberField(Key, Val)) return static_cast<float>(Val);
		return DefaultVal;
	}

	static int32 GetIntArg(const TSharedPtr<FJsonObject>& Args, const TCHAR* Key, int32 DefaultVal)
	{
		if (!Args.IsValid()) return DefaultVal;
		int32 Val = 0;
		if (Args->TryGetNumberField(Key, Val)) return Val;
		return DefaultVal;
	}

	static bool GetBoolArg(const TSharedPtr<FJsonObject>& Args, const TCHAR* Key, bool DefaultVal)
	{
		if (!Args.IsValid()) return DefaultVal;
		bool Val = false;
		if (Args->TryGetBoolField(Key, Val)) return Val;
		return DefaultVal;
	}

	static FEGA_ToolParamSchema MakeParam(
		const TCHAR* Name,
		const TCHAR* Type,
		const TCHAR* Desc,
		bool bRequired,
		const TArray<FString>& Enums = TArray<FString>(),
		const TCHAR* DefaultValue = TEXT(""))
	{
		FEGA_ToolParamSchema P;
		P.ParamName = Name;
		P.ParamType = Type;
		P.Description = Desc;
		P.bRequired = bRequired;
		P.EnumValues = Enums;
		P.DefaultValue = DefaultValue;
		return P;
	}

	static const TCHAR* OwnershipNormToString(EEGA_OwnershipNorm Norm)
	{
		switch (Norm)
		{
		case EEGA_OwnershipNorm::PublicFree: return TEXT("PublicFree");
		case EEGA_OwnershipNorm::PrivateOwned: return TEXT("PrivateOwned");
		case EEGA_OwnershipNorm::MerchantStock: return TEXT("MerchantStock");
		case EEGA_OwnershipNorm::RestrictedAuthority: return TEXT("RestrictedAuthority");
		default: return TEXT("PublicFree");
		}
	}

	static bool IsCallerIncapacitated(const FEGA_ToolCallContext& Context)
	{
		if (Context.CallerStateTags.HasTag(EGA_Tags::State_KnockedOut)
			|| Context.CallerStateTags.HasTag(EGA_Tags::State_PermanentlyDead))
		{
			return true;
		}
		if (const AActor* CallerActor = Context.CallerActor.Get(); IsValid(CallerActor))
		{
			if (const UEGA_AgentComponent* AgentComp = CallerActor->FindComponentByClass<UEGA_AgentComponent>())
			{
				if (AgentComp->GetIncapacitationState() != EEGA_CombatIncapacitationState::Active) return true;
			}
		}
		return false;
	}

	static TSharedRef<FJsonObject> BuildToolSchemaJsonObject(const FEGA_ToolSchema& Schema)
	{
		TSharedRef<FJsonObject> ToolObj = MakeShared<FJsonObject>();
		ToolObj->SetStringField(TEXT("name"), Schema.ToolName);
		ToolObj->SetStringField(TEXT("toolset"), Schema.ToolsetName.ToString());
		ToolObj->SetStringField(TEXT("access_mode"), UEGA_ToolsetRegistrySubsystem::AccessModeToString(Schema.AccessMode));
		ToolObj->SetStringField(TEXT("description"), Schema.Description);
		if (!Schema.PreconditionHint.IsEmpty())
		{
			ToolObj->SetStringField(TEXT("precondition"), Schema.PreconditionHint);
		}

		TSharedRef<FJsonObject> PropsObj = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> RequiredArr;
		for (const FEGA_ToolParamSchema& Param : Schema.Parameters)
		{
			if (Param.ParamName.IsEmpty()) continue;
			TSharedRef<FJsonObject> ParamObj = MakeShared<FJsonObject>();
			ParamObj->SetStringField(TEXT("type"), Param.ParamType.IsEmpty() ? TEXT("string") : Param.ParamType);
			ParamObj->SetStringField(TEXT("description"), Param.Description);
			if (!Param.EnumValues.IsEmpty())
			{
				TArray<TSharedPtr<FJsonValue>> EnumVals;
				for (const FString& E : Param.EnumValues) EnumVals.Add(MakeShared<FJsonValueString>(E));
				ParamObj->SetArrayField(TEXT("enum"), EnumVals);
			}
			if (!Param.DefaultValue.IsEmpty())
			{
				ParamObj->SetStringField(TEXT("default"), Param.DefaultValue);
			}
			PropsObj->SetObjectField(Param.ParamName, ParamObj);
			if (Param.bRequired) RequiredArr.Add(MakeShared<FJsonValueString>(Param.ParamName));
		}

		TSharedRef<FJsonObject> InputSchemaObj = MakeShared<FJsonObject>();
		InputSchemaObj->SetStringField(TEXT("type"), TEXT("object"));
		InputSchemaObj->SetObjectField(TEXT("properties"), PropsObj);
		InputSchemaObj->SetArrayField(TEXT("required"), RequiredArr);
		ToolObj->SetObjectField(TEXT("parameters"), InputSchemaObj);
		return ToolObj;
	}
}

UEGA_ToolsetRegistrySubsystem* UEGA_ToolsetRegistrySubsystem::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	UWorld* World = WorldContextObject->GetWorld();
	if (!IsValid(World)) return nullptr;
	return World->GetSubsystem<UEGA_ToolsetRegistrySubsystem>();
}

bool UEGA_ToolsetRegistrySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return Super::ShouldCreateSubsystem(Outer);
}

bool UEGA_ToolsetRegistrySubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game
		|| WorldType == EWorldType::PIE
		|| WorldType == EWorldType::GamePreview
		|| WorldType == EWorldType::Editor;
}

void UEGA_ToolsetRegistrySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	RegisteredToolsets.Reset();
	LegacyToolAliasToCanonical.Reset();
	LegacyToolsetAliasToCanonical.Reset();
	DynamicStationToolsetsByCaller.Reset();
	RegisterBuiltInCoreToolsets();
	RegisterDefaultLegacyToolAliases();
}

void UEGA_ToolsetRegistrySubsystem::Deinitialize()
{
	RegisteredToolsets.Reset();
	LegacyToolAliasToCanonical.Reset();
	LegacyToolsetAliasToCanonical.Reset();
	DynamicStationToolsetsByCaller.Reset();
	Super::Deinitialize();
}

bool UEGA_ToolsetRegistrySubsystem::RegisterToolset(FEGA_RegisteredToolset&& Toolset)
{
	if (Toolset.ToolsetName.IsNone()) return false;
	for (FEGA_ToolSchema& Schema : Toolset.Tools)
	{
		if (Schema.ToolsetName.IsNone()) Schema.ToolsetName = Toolset.ToolsetName;
	}
	for (FEGA_ToolsetExtension& Ext : Toolset.Extensions)
	{
		for (FEGA_ToolSchema& Schema : Ext.Tools)
		{
			if (Schema.ToolsetName.IsNone()) Schema.ToolsetName = Toolset.ToolsetName;
		}
	}
	// Preserve any previously attached extensions when re-registering a core toolset with empty Extensions.
	if (Toolset.Extensions.IsEmpty())
	{
		if (FEGA_RegisteredToolset* Existing = RegisteredToolsets.Find(Toolset.ToolsetName); Existing && !Existing->Extensions.IsEmpty())
		{
			Toolset.Extensions = MoveTemp(Existing->Extensions);
		}
	}
	RegisteredToolsets.Add(Toolset.ToolsetName, MoveTemp(Toolset));
	return true;
}

bool UEGA_ToolsetRegistrySubsystem::RegisterToolset(const FEGA_RegisteredToolset& Toolset)
{
	FEGA_RegisteredToolset Copy = Toolset;
	return RegisterToolset(MoveTemp(Copy));
}

bool UEGA_ToolsetRegistrySubsystem::AppendToolsetExtension(
	FName ToolsetName,
	FName ExtensionId,
	TArray<FEGA_ToolSchema> ExtraTools,
	TFunction<FEGA_ToolExecutionOutcome(
		const FEGA_ToolCallContext&,
		const FString&,
		const FString&)> ExecuteFunc)
{
	if (ToolsetName.IsNone() || ExtensionId.IsNone()) return false;
	const FName CanonicalName = ResolveCanonicalToolsetName(ToolsetName);
	FEGA_RegisteredToolset* Found = RegisteredToolsets.Find(CanonicalName);
	if (!Found) return false;

	for (FEGA_ToolSchema& Schema : ExtraTools)
	{
		if (Schema.ToolsetName.IsNone()) Schema.ToolsetName = CanonicalName;
	}

	for (FEGA_ToolsetExtension& Ext : Found->Extensions)
	{
		if (Ext.ExtensionId == ExtensionId)
		{
			Ext.Tools = MoveTemp(ExtraTools);
			Ext.ExecuteToolFunc = MoveTemp(ExecuteFunc);
			return true;
		}
	}

	FEGA_ToolsetExtension NewExt;
	NewExt.ExtensionId = ExtensionId;
	NewExt.Tools = MoveTemp(ExtraTools);
	NewExt.ExecuteToolFunc = MoveTemp(ExecuteFunc);
	Found->Extensions.Add(MoveTemp(NewExt));
	return true;
}

bool UEGA_ToolsetRegistrySubsystem::RemoveToolsetExtension(FName ToolsetName, FName ExtensionId)
{
	if (ToolsetName.IsNone() || ExtensionId.IsNone()) return false;
	const FName CanonicalName = ResolveCanonicalToolsetName(ToolsetName);
	FEGA_RegisteredToolset* Found = RegisteredToolsets.Find(CanonicalName);
	if (!Found) return false;

	return Found->Extensions.RemoveAll([ExtensionId](const FEGA_ToolsetExtension& Ext)
	{
		return Ext.ExtensionId == ExtensionId;
	}) > 0;
}

bool UEGA_ToolsetRegistrySubsystem::UnregisterToolset(FName ToolsetName)
{
	if (ToolsetName.IsNone()) return false;
	if (RegisteredToolsets.Remove(ToolsetName) > 0) return true;
	const FName Canonical = ResolveCanonicalToolsetName(ToolsetName);
	return (Canonical != ToolsetName) && (RegisteredToolsets.Remove(Canonical) > 0);
}

bool UEGA_ToolsetRegistrySubsystem::HasToolset(FName ToolsetName) const
{
	if (ToolsetName.IsNone()) return false;
	if (RegisteredToolsets.Contains(ToolsetName)) return true;
	const FName Canonical = ResolveCanonicalToolsetName(ToolsetName);
	return (Canonical != ToolsetName) && RegisteredToolsets.Contains(Canonical);
}

TArray<FName> UEGA_ToolsetRegistrySubsystem::GetRegisteredToolsetNames() const
{
	TArray<FName> Names;
	RegisteredToolsets.GetKeys(Names);
	Names.Sort(FNameLexicalLess());
	return Names;
}

TArray<FName> UEGA_ToolsetRegistrySubsystem::GetRegisteredToolsetNamesByTier(EEGA_ToolsetTier Tier) const
{
	TArray<FName> Names;
	for (const TPair<FName, FEGA_RegisteredToolset>& Pair : RegisteredToolsets)
	{
		if (Pair.Value.Tier == Tier) Names.Add(Pair.Key);
	}
	Names.Sort(FNameLexicalLess());
	return Names;
}

void UEGA_ToolsetRegistrySubsystem::RegisterToolAlias(FName LegacyAliasName, FName CanonicalToolName)
{
	if (LegacyAliasName.IsNone() || CanonicalToolName.IsNone()) return;
	LegacyToolAliasToCanonical.Add(LegacyAliasName.ToString().TrimStartAndEnd().ToLower(), CanonicalToolName);
}

FName UEGA_ToolsetRegistrySubsystem::ResolveCanonicalToolName(FName RequestedToolName) const
{
	if (RequestedToolName.IsNone()) return NAME_None;
	const FString Key = RequestedToolName.ToString().TrimStartAndEnd().ToLower();
	if (const FName* Mapped = LegacyToolAliasToCanonical.Find(Key)) return *Mapped;
	return RequestedToolName;
}

bool UEGA_ToolsetRegistrySubsystem::HasToolAlias(FName LegacyAliasName) const
{
	if (LegacyAliasName.IsNone()) return false;
	return LegacyToolAliasToCanonical.Contains(LegacyAliasName.ToString().TrimStartAndEnd().ToLower());
}

void UEGA_ToolsetRegistrySubsystem::RegisterToolsetAlias(FName LegacyToolsetName, FName CanonicalToolsetName)
{
	if (LegacyToolsetName.IsNone() || CanonicalToolsetName.IsNone()) return;
	LegacyToolsetAliasToCanonical.Add(LegacyToolsetName.ToString().TrimStartAndEnd().ToLower(), CanonicalToolsetName);
}

FName UEGA_ToolsetRegistrySubsystem::ResolveCanonicalToolsetName(FName RequestedToolsetName) const
{
	if (RequestedToolsetName.IsNone()) return NAME_None;
	const FString Key = RequestedToolsetName.ToString().TrimStartAndEnd().ToLower();
	if (const FName* Mapped = LegacyToolsetAliasToCanonical.Find(Key)) return *Mapped;
	return RequestedToolsetName;
}

bool UEGA_ToolsetRegistrySubsystem::RegisterTransientStationToolset(const FEGA_RegisteredToolset& Toolset)
{
	if (Toolset.ToolsetName.IsNone()) return false;
	FEGA_RegisteredToolset Copy = Toolset;
	Copy.Tier = EEGA_ToolsetTier::Tier3_SmartObjectStation;
	Copy.bIsTransientStationToolset = true;
	return RegisterToolset(MoveTemp(Copy));
}

bool UEGA_ToolsetRegistrySubsystem::UnregisterTransientStationToolset(FName ToolsetName)
{
	return UnregisterToolset(ToolsetName);
}

void UEGA_ToolsetRegistrySubsystem::SetDynamicMountedToolsetsForCaller(FName CallerNPCId, const TArray<FName>& StationToolsetNames)
{
	if (CallerNPCId.IsNone()) return;
	TArray<FName> Cleaned;
	for (const FName Name : StationToolsetNames)
	{
		if (!Name.IsNone()) Cleaned.AddUnique(Name);
	}
	if (Cleaned.IsEmpty()) DynamicStationToolsetsByCaller.Remove(CallerNPCId);
	else DynamicStationToolsetsByCaller.Add(CallerNPCId, MoveTemp(Cleaned));
}

void UEGA_ToolsetRegistrySubsystem::ClearDynamicMountedToolsetsForCaller(FName CallerNPCId)
{
	if (!CallerNPCId.IsNone()) DynamicStationToolsetsByCaller.Remove(CallerNPCId);
}

TArray<FName> UEGA_ToolsetRegistrySubsystem::GetDynamicMountedToolsetsForCaller(FName CallerNPCId) const
{
	if (const TArray<FName>* Found = DynamicStationToolsetsByCaller.Find(CallerNPCId)) return *Found;
	return TArray<FName>();
}

TArray<FEGA_RegisteredToolset> UEGA_ToolsetRegistrySubsystem::BuildDynamicStationToolsetsForCaller(
	const FEGA_ToolCallContext& Context,
	float ProximityRadiusCm) const
{
	TArray<FEGA_RegisteredToolset> Out;
	if (EGA_ToolsetInternal::IsCallerIncapacitated(Context)) return Out;

	TSet<FName> EmittedIds;

	// 1. Explicitly mounted transient Tier-3 station toolsets for this caller
	if (const TArray<FName>* ExplicitList = DynamicStationToolsetsByCaller.Find(Context.CallerNPCId))
	{
		for (const FName StationName : *ExplicitList)
		{
			if (EmittedIds.Contains(StationName)) continue;
			if (const FEGA_RegisteredToolset* Found = RegisteredToolsets.Find(StationName);
				Found && Found->Tier == EEGA_ToolsetTier::Tier3_SmartObjectStation)
			{
				EmittedIds.Add(StationName);
				Out.Add(*Found);
			}
		}
	}

	// 2. Proximate or claimed UEGA_SmartObjectAffordanceComponent station toolsets (O(1) prompt growth!)
	UWorld* World = Context.World.IsValid() ? Context.World.Get() : GetWorld();
	const AActor* CallerActor = Context.CallerActor.Get();
	if (!IsValid(World) || !IsValid(CallerActor)) return Out;

	const UEGA_AgentComponent* CallerAgent = CallerActor->FindComponentByClass<UEGA_AgentComponent>();
	const FName ActiveClaimedId = IsValid(CallerAgent) ? CallerAgent->GetReplicatedActiveSmartObjectId() : NAME_None;
	const FVector CallerLoc = CallerActor->GetActorLocation();
	const float SafeRadiusCm = FMath::Max(50.0f, ProximityRadiusCm);
	const UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World);
	const double NowSimHours = IsValid(Harness) ? Harness->GetCurrentAuthoritativeSimTimeHours() : 0.0;

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor) || Actor == CallerActor) continue;
		UEGA_SmartObjectAffordanceComponent* Affordance = Actor->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
		if (!IsValid(Affordance) || !Affordance->HasDynamicStationToolset()) continue;

		const bool bIsClaimed = !ActiveClaimedId.IsNone() && Affordance->GetInteractablePortId() == ActiveClaimedId;
		const float EffectiveRadius = FMath::Max(SafeRadiusCm, Affordance->StationToolsetMountRadiusCm);
		const float DistCm = FVector::Dist(CallerLoc, Actor->GetActorLocation());
		if (!bIsClaimed && DistCm > EffectiveRadius) continue;

		FName EffectiveOwnerId = Affordance->OwnerEntityId;
		if (EffectiveOwnerId.IsNone())
		{
			if (const IEGA_ParameterizedStationPort* StationPort = Affordance->FindParameterizedStationPort())
			{
				EffectiveOwnerId = StationPort->GetStationOwnerEntityId();
			}
		}

		// EGA v5 Seam 2/3: Allow authorized guests holding an active station-scoped FEGA_StandingAuthorization
		// to mount the station's Tier-3 toolset (`Station_Kitchen`, etc.) while keeping unauthorized passersby excluded!
		const bool bHasStandingAuth = IsValid(Harness)
			&& !Context.CallerNPCId.IsNone()
			&& Harness->HasActiveStandingAuthorization(
				Context.CallerNPCId,
				EffectiveOwnerId,
				Affordance->GetInteractablePortId(),
				FName(TEXT("use")),
				NowSimHours);

		// Only mount profession-restricted or privately owned workstations onto qualified owners/occupants/authorized guests
		// (prevents passersby like Drunkard Bram without authorization from bloating their prompt with private station tools!).
		if (!bHasStandingAuth && !Affordance->DoesActorHaveRequiredProfession(CallerActor)) continue;
		if (!bHasStandingAuth
			&& !EffectiveOwnerId.IsNone()
			&& !bIsClaimed
			&& EffectiveOwnerId != Context.CallerNPCId
			&& Affordance->CurrentOccupantId != Context.CallerNPCId)
		{
			continue;
		}

		FEGA_RegisteredToolset StationToolset;
		if (!Affordance->BuildDynamicStationToolset(StationToolset)) continue;
		if (EmittedIds.Contains(StationToolset.ToolsetName)) continue;

		TWeakObjectPtr<UEGA_SmartObjectAffordanceComponent> WeakAffordance = Affordance;
		StationToolset.ExecuteToolFunc = [WeakAffordance](const FEGA_ToolCallContext& Ctx, const FString& InvokedTool, const FString& ArgsJson) -> FEGA_ToolExecutionOutcome
		{
			AActor* LiveCaller = Ctx.CallerActor.Get();
			if (!IsValid(LiveCaller) || !LiveCaller->HasAuthority())
			{
				return FEGA_ToolExecutionOutcome::MakeError(TEXT("NoServerAuthority"), TEXT("Tier-3 station tools require server authority."));
			}
			if (const UEGA_AgentComponent* CallerAgentComp = LiveCaller->FindComponentByClass<UEGA_AgentComponent>();
				IsValid(CallerAgentComp) && !CallerAgentComp->HasAgentAuthority())
			{
				return FEGA_ToolExecutionOutcome::MakeError(TEXT("NoServerAuthority"), TEXT("Caller agent lacks server authority."));
			}
			UEGA_SmartObjectAffordanceComponent* LiveAffordance = WeakAffordance.Get();
			if (!IsValid(LiveAffordance))
			{
				return FEGA_ToolExecutionOutcome::MakeError(TEXT("StationUnavailable"), TEXT("SmartObject station no longer exists."));
			}
			if (LiveAffordance->OnStationToolInvokedNative.IsBound())
			{
				FEGA_ToolExecutionOutcome Outcome;
				LiveAffordance->OnStationToolInvokedNative.Broadcast(LiveCaller, LiveAffordance, InvokedTool, ArgsJson, Outcome);
				if (Outcome.bSuccess || !Outcome.ErrorCode.IsEmpty() || (!Outcome.ResultJson.IsEmpty() && Outcome.ResultJson != TEXT("{}")))
				{
					return Outcome;
				}
				return FEGA_ToolExecutionOutcome::MakeError(
					TEXT("StationToolUnhandled"),
					FString::Printf(TEXT("Station tool '%s' was not handled by bound station delegate."), *InvokedTool));
			}
			TSharedRef<FJsonObject> OkObj = MakeShared<FJsonObject>();
			OkObj->SetBoolField(TEXT("ok"), true);
			OkObj->SetStringField(TEXT("station_id"), LiveAffordance->GetInteractablePortId().ToString());
			OkObj->SetStringField(TEXT("tool"), InvokedTool);
			return FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(OkObj));
		};

		EmittedIds.Add(StationToolset.ToolsetName);
		Out.Add(MoveTemp(StationToolset));
		if (Out.Num() >= 4) break; // Hard O(1) cap even if multiple stations overlap at a single bench
	}

	return Out;
}

bool UEGA_ToolsetRegistrySubsystem::TryExecuteDynamicStationToolForCaller(
	const FEGA_ToolCallContext& Context,
	const FString& ToolName,
	const FString& ArgsJson,
	FEGA_ToolExecutionOutcome& OutOutcome) const
{
	const TArray<FEGA_RegisteredToolset> DynamicSets = BuildDynamicStationToolsetsForCaller(Context, 350.0f);
	for (const FEGA_RegisteredToolset& Set : DynamicSets)
	{
		for (const FEGA_ToolSchema& Schema : Set.Tools)
		{
			if (!Schema.ToolName.Equals(ToolName, ESearchCase::IgnoreCase)) continue;
			FString ToolDenyReason;
			if (!IsToolPermittedForContext(Schema, Context, &ToolDenyReason))
			{
				OutOutcome = FEGA_ToolExecutionOutcome::MakeError(
					ToolDenyReason.IsEmpty() ? TEXT("ToolPermissionDenied") : ToolDenyReason,
					FString::Printf(TEXT("Caller '%s' is not permitted to invoke station tool '%s'."), *Context.CallerNPCId.ToString(), *ToolName));
				return true;
			}
			if (!Set.ExecuteToolFunc)
			{
				OutOutcome = FEGA_ToolExecutionOutcome::MakeError(TEXT("NoStationExecutor"), TEXT("Dynamic station toolset has no executor."));
				return true;
			}
			OutOutcome = Set.ExecuteToolFunc(Context, Schema.ToolName, ArgsJson);
			return true;
		}
	}
	return false;
}

bool UEGA_ToolsetRegistrySubsystem::IsToolPermittedForContext(
	const FEGA_ToolSchema& Schema,
	const FEGA_ToolCallContext& Context,
	FString* OutDenyReason) const
{
	if (Context.BrainMode == EEGA_BrainMode::Interactive && !Schema.bAllowedInInteractive)
	{
		if (OutDenyReason) *OutDenyReason = TEXT("DisallowedInInteractiveBrain");
		return false;
	}
	if (Context.BrainMode == EEGA_BrainMode::Autonomous && !Schema.bAllowedInAutonomous)
	{
		if (OutDenyReason) *OutDenyReason = TEXT("DisallowedInAutonomousBrain");
		return false;
	}
	if (!Schema.RequiredKnowledgeTags.IsEmpty())
	{
		FGameplayTagContainer EffectiveKnowledge = Context.CallerKnowledgeTags;
		if (const AActor* CallerActor = Context.CallerActor.Get(); IsValid(CallerActor))
		{
			if (const UEGA_AgentComponent* AgentComp = CallerActor->FindComponentByClass<UEGA_AgentComponent>())
			{
				EffectiveKnowledge.AppendTags(AgentComp->AuthorizedKnowledgeTags);
				if (IsValid(AgentComp->CharacterCard))
				{
					EffectiveKnowledge.AppendTags(AgentComp->CharacterCard->KnowledgePermissionTags);
				}
			}
		}
		if (!EffectiveKnowledge.HasAll(Schema.RequiredKnowledgeTags))
		{
			if (OutDenyReason) *OutDenyReason = TEXT("ToolPermissionDenied");
			return false;
		}
	}
	return true;
}

const TCHAR* UEGA_ToolsetRegistrySubsystem::AccessModeToString(EEGA_ToolAccessMode Mode)
{
	switch (Mode)
	{
	case EEGA_ToolAccessMode::Read: return TEXT("Read");
	case EEGA_ToolAccessMode::Write: return TEXT("Write");
	case EEGA_ToolAccessMode::Execute: return TEXT("Execute");
	default: return TEXT("Read");
	}
}

bool UEGA_ToolsetRegistrySubsystem::IsToolsetPermittedForContext(
	FName ToolsetName,
	const FEGA_ToolCallContext& Context,
	FString* OutDenyReason) const
{
	const FName EffectiveName = RegisteredToolsets.Contains(ToolsetName)
		? ToolsetName
		: ResolveCanonicalToolsetName(ToolsetName);
	const FEGA_RegisteredToolset* Found = RegisteredToolsets.Find(EffectiveName);
	if (!Found)
	{
		if (OutDenyReason) *OutDenyReason = TEXT("ToolsetNotFound");
		return false;
	}

	if (EGA_ToolsetInternal::IsCallerIncapacitated(Context))
	{
		if (OutDenyReason) *OutDenyReason = TEXT("CallerIncapacitated");
		return false;
	}

	if (Context.BrainMode == EEGA_BrainMode::Interactive && !Found->bAllowedInInteractive)
	{
		if (OutDenyReason) *OutDenyReason = TEXT("DisallowedInInteractiveBrain");
		return false;
	}
	if (Context.BrainMode == EEGA_BrainMode::Autonomous && !Found->bAllowedInAutonomous)
	{
		if (OutDenyReason) *OutDenyReason = TEXT("DisallowedInAutonomousBrain");
		return false;
	}

	// Tier-3 transient station toolsets registered globally are only permitted when explicitly mounted for caller
	if (Found->Tier == EEGA_ToolsetTier::Tier3_SmartObjectStation && Found->bIsTransientStationToolset)
	{
		const TArray<FName>* Mounted = DynamicStationToolsetsByCaller.Find(Context.CallerNPCId);
		if (!Mounted || !Mounted->Contains(EffectiveName))
		{
			if (OutDenyReason) *OutDenyReason = TEXT("StationToolsetNotMountedForCaller");
			return false;
		}
	}

	if (Found->PermissionCheckFunc)
	{
		FString CustomReason;
		if (!Found->PermissionCheckFunc(Context, CustomReason))
		{
			if (OutDenyReason) *OutDenyReason = CustomReason.IsEmpty() ? TEXT("PermissionDenied") : CustomReason;
			return false;
		}
	}

	return true;
}

bool UEGA_ToolsetRegistrySubsystem::TryFindToolSchema(const FString& ToolName, FEGA_ToolSchema& OutSchema) const
{
	const FString Trimmed = ToolName.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;

	const FString CanonicalStr = ResolveCanonicalToolName(FName(*Trimmed)).ToString();

	auto MatchToolset = [&OutSchema](const FEGA_RegisteredToolset& Toolset, const FString& Target) -> bool
	{
		for (const FEGA_ToolSchema& Tool : Toolset.Tools)
		{
			if (Tool.ToolName.Equals(Target, ESearchCase::IgnoreCase))
			{
				OutSchema = Tool;
				return true;
			}
		}
		for (const FEGA_ToolsetExtension& Ext : Toolset.Extensions)
		{
			for (const FEGA_ToolSchema& Tool : Ext.Tools)
			{
				if (Tool.ToolName.Equals(Target, ESearchCase::IgnoreCase))
				{
					OutSchema = Tool;
					return true;
				}
			}
		}
		return false;
	};

	for (const TPair<FName, FEGA_RegisteredToolset>& Pair : RegisteredToolsets)
	{
		if (MatchToolset(Pair.Value, Trimmed)) return true;
	}
	if (!CanonicalStr.Equals(Trimmed, ESearchCase::IgnoreCase))
	{
		for (const TPair<FName, FEGA_RegisteredToolset>& Pair : RegisteredToolsets)
		{
			if (MatchToolset(Pair.Value, CanonicalStr)) return true;
		}
	}
	return false;
}

FEGA_ToolSchema UEGA_ToolsetRegistrySubsystem::ConvertSkillToolSignatureToLosslessSchema(
	const FEGA_MCPToolSignature& Sig,
	FName ToolsetName)
{
	FEGA_ToolSchema Schema;
	Schema.ToolName = Sig.ToolName;
	Schema.ToolsetName = ToolsetName;
	Schema.AccessMode = (Sig.InventoryCommitTiming != EEGA_InventoryCommitTiming::None || Sig.IntentEventTag.IsValid())
		? EEGA_ToolAccessMode::Write
		: EEGA_ToolAccessMode::Execute;
	Schema.Description = Sig.Description; // LOSSLESS: never truncated!
	Schema.IntentEventTag = Sig.IntentEventTag;
	Schema.Parameters.Reserve(Sig.Parameters.Num());
	for (const FEGA_MCPToolParamDescriptor& Param : Sig.Parameters)
	{
		FEGA_ToolParamSchema P;
		P.ParamName = Param.ParamName;
		P.ParamType = Param.ParamType.IsEmpty() ? TEXT("string") : Param.ParamType;
		P.Description = Param.Description; // LOSSLESS: full param description preserved!
		P.bRequired = Param.bRequired;
		Schema.Parameters.Add(MoveTemp(P));
	}
	return Schema;
}

FString UEGA_ToolsetRegistrySubsystem::FormatToolSchemaLossless(const FEGA_ToolSchema& Schema)
{
	auto CompactType = [](const FString& RawType) -> FString
	{
		if (RawType.IsEmpty() || RawType.Equals(TEXT("string"), ESearchCase::IgnoreCase)) return TEXT("str");
		if (RawType.Equals(TEXT("integer"), ESearchCase::IgnoreCase)) return TEXT("int");
		if (RawType.Equals(TEXT("number"), ESearchCase::IgnoreCase)) return TEXT("num");
		if (RawType.Equals(TEXT("boolean"), ESearchCase::IgnoreCase)) return TEXT("bool");
		return RawType;
	};

	TArray<FString> ParamParts;
	ParamParts.Reserve(Schema.Parameters.Num());
	for (const FEGA_ToolParamSchema& Param : Schema.Parameters)
	{
		if (Param.ParamName.IsEmpty()) continue;
		FString ParamStr = FString::Printf(
			TEXT("%s:%s%s"),
			*Param.ParamName,
			*CompactType(Param.ParamType),
			Param.bRequired ? TEXT("*") : TEXT("?"));
		if (!Param.EnumValues.IsEmpty())
		{
			ParamStr += FString::Printf(TEXT("[%s]"), *FString::Join(Param.EnumValues, TEXT("|")));
		}
		if (!Param.Description.IsEmpty())
		{
			ParamStr += FString::Printf(TEXT("(%s)"), *Param.Description);
		}
		ParamParts.Add(MoveTemp(ParamStr));
	}

	FString Line = FString::Printf(
		TEXT("- Tool `%s` [%s] (%s): %s"),
		*Schema.ToolName,
		AccessModeToString(Schema.AccessMode),
		*FString::Join(ParamParts, TEXT(", ")),
		*Schema.Description);
	if (!Schema.PreconditionHint.IsEmpty())
	{
		Line += FString::Printf(TEXT(" | Precondition: %s"), *Schema.PreconditionHint);
	}
	return Line;
}

FString UEGA_ToolsetRegistrySubsystem::BuildToolsetManifestForContext(
	const FEGA_ToolCallContext& Context,
	const TSet<FName>& ExpandedToolsets,
	const TArray<const UEGA_SkillDataAsset*>& MountedSkills) const
{
	if (EGA_ToolsetInternal::IsCallerIncapacitated(Context))
	{
		return TEXT("[Toolsets]: None (Caller incapacitated; 0 tools permitted)");
	}

	TArray<FName> SortedNames = GetRegisteredToolsetNames();
	TArray<FString> DirectoryLines;
	TArray<FString> ExpandedToolLines;
	TSet<FString> EmittedToolNamesLower;

	// Compact formatter for auto-expanded Step-1 & bridged mounted tools: keeps 100% lossless full tool Description + all param
	// names/non-default types/required/enum values (zero truncation), while deferring verbose per-param docstrings to describe_toolset.
	auto FormatToolSchemaAutoExpandedCompact = [](const FEGA_ToolSchema& Schema) -> FString
	{
		auto CompactTypeSuffix = [](const FString& RawType) -> FString
		{
			if (RawType.IsEmpty() || RawType.Equals(TEXT("string"), ESearchCase::IgnoreCase)) return FString();
			if (RawType.Equals(TEXT("integer"), ESearchCase::IgnoreCase)) return TEXT(":int");
			if (RawType.Equals(TEXT("number"), ESearchCase::IgnoreCase)) return TEXT(":num");
			if (RawType.Equals(TEXT("boolean"), ESearchCase::IgnoreCase)) return TEXT(":bool");
			return FString::Printf(TEXT(":%s"), *RawType);
		};
		auto CompactAccessCode = [](EEGA_ToolAccessMode Mode) -> const TCHAR*
		{
			switch (Mode)
			{
			case EEGA_ToolAccessMode::Read: return TEXT("R");
			case EEGA_ToolAccessMode::Write: return TEXT("W");
			case EEGA_ToolAccessMode::Execute: return TEXT("X");
			default: return TEXT("R");
			}
		};
		TArray<FString> ParamParts;
		ParamParts.Reserve(Schema.Parameters.Num());
		for (const FEGA_ToolParamSchema& Param : Schema.Parameters)
		{
			if (Param.ParamName.IsEmpty()) continue;
			FString ParamStr = FString::Printf(
				TEXT("%s%s%s"),
				*Param.ParamName,
				*CompactTypeSuffix(Param.ParamType),
				Param.bRequired ? TEXT("*") : TEXT("?"));
			if (!Param.EnumValues.IsEmpty())
			{
				ParamStr += FString::Printf(TEXT("[%s]"), *FString::Join(Param.EnumValues, TEXT("|")));
			}
			ParamParts.Add(MoveTemp(ParamStr));
		}
		return FString::Printf(
			TEXT("- Tool `%s` [%s] (%s): %s"),
			*Schema.ToolName,
			CompactAccessCode(Schema.AccessMode),
			*FString::Join(ParamParts, TEXT(", ")),
			*Schema.Description);
	};

	// Normalize any caller-passed legacy names in ExpandedToolsets to canonical EGA v4 Toolset names.
	TSet<FName> CanonicalExpanded;
	CanonicalExpanded.Reserve(ExpandedToolsets.Num());
	for (const FName RawExp : ExpandedToolsets)
	{
		CanonicalExpanded.Add(RawExp);
		const FName Canon = ResolveCanonicalToolsetName(RawExp);
		if (!Canon.IsNone()) CanonicalExpanded.Add(Canon);
	}

	const UEGA_AgentComponent* CallerAgent = Context.CallerActor.IsValid()
		? Context.CallerActor->FindComponentByClass<UEGA_AgentComponent>()
		: nullptr;
	const bool bHasOpenAgentTask = IsValid(CallerAgent) && CallerAgent->HasOpenAgentTasks();
	const bool bInActiveConflict = IsValid(CallerAgent)
		&& CallerAgent->GetCombatEscalationLevel() != EEGA_CombatEscalationLevel::Peaceful;

	// In Interactive Brain mode, cap secondary contextual auto-expansions (beyond CoreDiscovery + Inventory)
	// to the single highest-priority role/utterance-matched Toolset so Interactive wire prompts stay <= 6,500 chars!
	FName SelectedPrimaryAutoRoleToolset = NAME_None;
	if (Context.BrainMode == EEGA_BrainMode::Interactive)
	{
		TArray<FName> SecondaryAutoCandidates;
		for (const FName ToolsetName : SortedNames)
		{
			if (!IsToolsetPermittedForContext(ToolsetName, Context)) continue;
			const FEGA_RegisteredToolset& Toolset = RegisteredToolsets[ToolsetName];
			if (Toolset.Tier == EEGA_ToolsetTier::Tier3_SmartObjectStation) continue;
			if (Toolset.bAlwaysExpanded || CanonicalExpanded.Contains(ToolsetName)) continue;
			if (ToolsetName == FName(TEXT("Inventory")) || ToolsetName == FName(TEXT("NormalInventory"))) continue;
			const bool bWantsAuto = Toolset.AutoExpandCheckFunc
				? Toolset.AutoExpandCheckFunc(Context)
				: Toolset.bAutoExpandInInteractive;
			if (bWantsAuto) SecondaryAutoCandidates.Add(ToolsetName);
		}
		if (SecondaryAutoCandidates.Num() == 1)
		{
			SelectedPrimaryAutoRoleToolset = SecondaryAutoCandidates[0];
		}
		else if (SecondaryAutoCandidates.Num() > 1)
		{
			const FString& Utter = Context.CurrentUtteranceText;
			const bool bUtterQuestOrBoard = Utter.Contains(TEXT("任务")) || Utter.Contains(TEXT("委托"))
				|| Utter.Contains(TEXT("公告栏")) || Utter.Contains(TEXT("通缉")) || Utter.Contains(TEXT("悬赏"))
				|| Utter.Contains(TEXT("盘问")) || Utter.Contains(TEXT("要紧事")) || Utter.Contains(TEXT("赚"))
				|| Utter.Contains(TEXT("干活")) || Utter.Contains(TEXT("活计")) || Utter.Contains(TEXT("讨账"))
				|| Utter.Contains(TEXT("催")) || Utter.Contains(TEXT("还账")) || Utter.Contains(TEXT("差事"))
				|| Utter.Contains(TEXT("帮忙"))
				|| Utter.Contains(TEXT("quest"), ESearchCase::IgnoreCase)
				|| Utter.Contains(TEXT("bounty"), ESearchCase::IgnoreCase) || Utter.Contains(TEXT("board"), ESearchCase::IgnoreCase);
			const bool bUtterErrand = Utter.Contains(TEXT("帮我")) || Utter.Contains(TEXT("去买"))
				|| Utter.Contains(TEXT("跑腿")) || Utter.Contains(TEXT("替我"))
				|| Utter.Contains(TEXT("帮我找")) || Utter.Contains(TEXT("go buy"), ESearchCase::IgnoreCase)
				|| Utter.Contains(TEXT("errand"), ESearchCase::IgnoreCase);
			if (bInActiveConflict && SecondaryAutoCandidates.Contains(FName(TEXT("Profession_LawEnforcement"))))
			{
				SelectedPrimaryAutoRoleToolset = FName(TEXT("Profession_LawEnforcement"));
			}
			else if (bInActiveConflict && SecondaryAutoCandidates.Contains(FName(TEXT("CombatAndSafety"))))
			{
				SelectedPrimaryAutoRoleToolset = FName(TEXT("CombatAndSafety"));
			}
			else if (bUtterQuestOrBoard && SecondaryAutoCandidates.Contains(FName(TEXT("SDQ"))))
			{
				SelectedPrimaryAutoRoleToolset = FName(TEXT("SDQ"));
			}
			else if ((bUtterErrand || bHasOpenAgentTask) && SecondaryAutoCandidates.Contains(FName(TEXT("TaskAndBody"))))
			{
				SelectedPrimaryAutoRoleToolset = FName(TEXT("TaskAndBody"));
			}
			else if (SecondaryAutoCandidates.Contains(FName(TEXT("Profession_LawEnforcement"))))
			{
				SelectedPrimaryAutoRoleToolset = FName(TEXT("Profession_LawEnforcement"));
			}
			else if (SecondaryAutoCandidates.Contains(FName(TEXT("Profession_Commerce"))))
			{
				SelectedPrimaryAutoRoleToolset = FName(TEXT("Profession_Commerce"));
			}
			else if (SecondaryAutoCandidates.Contains(FName(TEXT("CombatAndSafety"))))
			{
				SelectedPrimaryAutoRoleToolset = FName(TEXT("CombatAndSafety"));
			}
			else
			{
				SelectedPrimaryAutoRoleToolset = SecondaryAutoCandidates[0];
			}
		}
	}

	auto EmitToolsetSchemas = [this, &Context, &EmittedToolNamesLower, &ExpandedToolLines, &FormatToolSchemaAutoExpandedCompact](
		const FEGA_RegisteredToolset& Toolset,
		bool bUseLosslessFull)
	{
		auto EmitOne = [&](const FEGA_ToolSchema& Tool)
		{
			if (!IsToolPermittedForContext(Tool, Context)) return;
			const FString Lower = Tool.ToolName.ToLower();
			if (EmittedToolNamesLower.Contains(Lower)) return;
			EmittedToolNamesLower.Add(Lower);
			ExpandedToolLines.Add(bUseLosslessFull
				? FormatToolSchemaLossless(Tool)
				: FormatToolSchemaAutoExpandedCompact(Tool));
		};
		for (const FEGA_ToolSchema& Tool : Toolset.Tools) EmitOne(Tool);
		for (const FEGA_ToolsetExtension& Ext : Toolset.Extensions)
		{
			for (const FEGA_ToolSchema& Tool : Ext.Tools) EmitOne(Tool);
		}
	};

	for (const FName ToolsetName : SortedNames)
	{
		if (!IsToolsetPermittedForContext(ToolsetName, Context)) continue;
		const FEGA_RegisteredToolset& Toolset = RegisteredToolsets[ToolsetName];
		if (Toolset.Tier == EEGA_ToolsetTier::Tier3_SmartObjectStation) continue;

		const bool bExplicitlyExpanded = CanonicalExpanded.Contains(ToolsetName);
		bool bAutoExpandForContext = Toolset.AutoExpandCheckFunc
			? Toolset.AutoExpandCheckFunc(Context)
			: ((Context.BrainMode == EEGA_BrainMode::Interactive && Toolset.bAutoExpandInInteractive)
				|| (Context.BrainMode == EEGA_BrainMode::Autonomous && Toolset.bAutoExpandInAutonomous));

		// EGA v4.1.2: in Autonomous mode with an open AgentTask, keep Inventory + TaskAndBody + WorldAndStealth expanded;
		// fold SocialAndMemory into [ToolsetDirectory] unless the active task explicitly involves debt/social coordination!
		if (Context.BrainMode == EEGA_BrainMode::Autonomous && bHasOpenAgentTask)
		{
			if (ToolsetName == FName(TEXT("SocialAndMemory")) && !bExplicitlyExpanded)
			{
				const FString TaskText = IsValid(CallerAgent) ? CallerAgent->FormatCompactActiveTasksPrompt(350) : FString();
				const bool bTaskNeedsSocial = TaskText.Contains(TEXT("账")) || TaskText.Contains(TEXT("欠"))
					|| TaskText.Contains(TEXT("还")) || TaskText.Contains(TEXT("债"))
					|| TaskText.Contains(TEXT("聊")) || TaskText.Contains(TEXT("谈"))
					|| TaskText.Contains(TEXT("debt"), ESearchCase::IgnoreCase)
					|| TaskText.Contains(TEXT("repay"), ESearchCase::IgnoreCase)
					|| TaskText.Contains(TEXT("tab"), ESearchCase::IgnoreCase)
					|| TaskText.Contains(TEXT("social"), ESearchCase::IgnoreCase);
				bAutoExpandForContext = bTaskNeedsSocial;
			}
			else if (ToolsetName == FName(TEXT("Inventory"))
				|| ToolsetName == FName(TEXT("NormalInventory"))
				|| ToolsetName == FName(TEXT("TaskAndBody"))
				|| ToolsetName == FName(TEXT("WorldAndStealth")))
			{
				bAutoExpandForContext = true;
			}
		}

		// EGA v5 Budget Rule (#410): NEVER auto-expand SocialAndMemory in Interactive Step 1
		// unless caller has a Pending incoming bilateral proposal targeting them (`TargetEntityId == CallerNPCId`).
		if (Context.BrainMode == EEGA_BrainMode::Interactive
			&& ToolsetName == FName(TEXT("SocialAndMemory"))
			&& !bExplicitlyExpanded)
		{
			bool bHasIncomingPendingProposal = false;
			if (!Context.CallerNPCId.IsNone())
			{
				if (const UEGA_HarnessWorldSubsystem* HarnessForProp = UEGA_HarnessWorldSubsystem::Get(Context.World.IsValid() ? Context.World.Get() : GetWorld()))
				{
					const TArray<FEGA_BilateralProposal> OpenProps = HarnessForProp->QueryCommitmentProposalsForEntity(Context.CallerNPCId, /*bOnlyOpen=*/true);
					for (const FEGA_BilateralProposal& P : OpenProps)
					{
						if (P.TargetEntityId == Context.CallerNPCId && P.Status == EEGA_ProposalStatus::Pending)
						{
							bHasIncomingPendingProposal = true;
							break;
						}
					}
				}
			}
			bAutoExpandForContext = bHasIncomingPendingProposal;
		}

		// When a large suite (Profession_Commerce or SDQ) is auto-expanded in Interactive Step 1, keep Inventory
		// compact in ToolsetDirectory (expandable via describe_toolset("Inventory")) so wire prompts stay <= 6,500c!
		const bool bDeferInventoryForLargeSuite =
			Context.BrainMode == EEGA_BrainMode::Interactive
			&& (ToolsetName == FName(TEXT("Inventory")) || ToolsetName == FName(TEXT("NormalInventory")))
			&& !bExplicitlyExpanded
			&& (SelectedPrimaryAutoRoleToolset == FName(TEXT("Profession_Commerce"))
				|| SelectedPrimaryAutoRoleToolset == FName(TEXT("SDQ")));
		if (bDeferInventoryForLargeSuite)
		{
			bAutoExpandForContext = false;
		}
		if (bAutoExpandForContext
			&& Context.BrainMode == EEGA_BrainMode::Interactive
			&& !Toolset.bAlwaysExpanded
			&& !bExplicitlyExpanded
			&& ToolsetName != FName(TEXT("Inventory"))
			&& ToolsetName != FName(TEXT("NormalInventory"))
			&& !SelectedPrimaryAutoRoleToolset.IsNone()
			&& ToolsetName != SelectedPrimaryAutoRoleToolset)
		{
			bAutoExpandForContext = false;
		}
		const bool bExpand = Toolset.bAlwaysExpanded || bAutoExpandForContext || bExplicitlyExpanded;

		if (!bExpand)
		{
			// EGA v4.1: count ONLY tools passing per-tool RequiredKnowledgeTags & BrainMode checks so hidden
			// guard/role tools NEVER leak in directory counts (e.g. non-guards see `SDQ (10)`, guards see `SDQ (13)`).
			int32 TotalToolCount = 0;
			for (const FEGA_ToolSchema& Tool : Toolset.Tools)
			{
				if (IsToolPermittedForContext(Tool, Context)) ++TotalToolCount;
			}
			for (const FEGA_ToolsetExtension& Ext : Toolset.Extensions)
			{
				for (const FEGA_ToolSchema& Tool : Ext.Tools)
				{
					if (IsToolPermittedForContext(Tool, Context)) ++TotalToolCount;
				}
			}
			if (TotalToolCount <= 0) continue;
			DirectoryLines.Add(FString::Printf(
				TEXT("  - `%s` (%d): %s"),
				*ToolsetName.ToString(),
				TotalToolCount,
				*Toolset.DisplaySummary));
			continue;
		}

		// EGA v4.1.2: Always emit compact lossless schema in manifests (Step 1, Step 2+ describe_toolset, and Autonomous)
		// preserving 100% param names/types/required/enums & full tool descriptions while keeping Step 2+ wire size <= ~7k
		// (full per-param docstrings remain available directly in describe_toolset JSON output).
		EmitToolsetSchemas(Toolset, /*bUseLosslessFull=*/false);
	}

	// EGA v4 Tier-3 Dynamic SmartObject Station Hot-Mount (O(1) prompt size regardless of total world SmartObject count!):
	const TArray<FEGA_RegisteredToolset> DynamicStationSets = BuildDynamicStationToolsetsForCaller(Context, 350.0f);
	for (const FEGA_RegisteredToolset& StationSet : DynamicStationSets)
	{
		EmitToolsetSchemas(StationSet, /*bUseLosslessFull=*/false);
	}

	// Bridge mounted legacy UEGA_SkillDataAsset tools losslessly into the manifest, deduplicated strictly by ToolName.
	// When host domain Toolsets (>4) are registered, skip redundant UniversalEmbodied primitives AND any legacy skill tool
	// already covered by a registered canonical Toolset tool (via alias map), while preserving unique Proving Grounds tools!
	const bool bHasHostDomainToolsets = RegisteredToolsets.Num() > 4;
	for (const UEGA_SkillDataAsset* Skill : MountedSkills)
	{
		if (!IsValid(Skill)) continue;
		const FName SkillLabel = Skill->SkillTag.IsValid() ? Skill->SkillTag.GetTagName() : Skill->GetFName();
		const bool bIsUniversalEmbodied = Skill->SkillTag == EGA_Tags::Skill_UniversalEmbodied;
		for (const FEGA_MCPToolSignature& Sig : Skill->ToolSignatures)
		{
			if (Sig.ToolName.IsEmpty()) continue;
			const FString Lower = Sig.ToolName.ToLower();
			if (bHasHostDomainToolsets && bIsUniversalEmbodied) continue;
			if (EmittedToolNamesLower.Contains(Lower)) continue;
			if (bHasHostDomainToolsets)
			{
				const FName SigFName(*Sig.ToolName);
				const FName CanonicalName = ResolveCanonicalToolName(SigFName);
				if (EmittedToolNamesLower.Contains(CanonicalName.ToString().ToLower())) continue;
				FEGA_ToolSchema ExistingDomainSchema;
				if (HasToolAlias(SigFName) && TryFindToolSchema(CanonicalName.ToString(), ExistingDomainSchema)) continue;
			}
			EmittedToolNamesLower.Add(Lower);
			ExpandedToolLines.Add(FormatToolSchemaAutoExpandedCompact(ConvertSkillToolSignatureToLosslessSchema(Sig, SkillLabel)));
		}
	}

	TArray<FString> Sections;
	if (!DirectoryLines.IsEmpty())
	{
		Sections.Add(TEXT("[ToolsetDirectory (use describe_toolset)]:"));
		Sections.Append(DirectoryLines);
	}
	if (!ExpandedToolLines.IsEmpty())
	{
		Sections.Add(TEXT("[ActiveTools]:"));
		Sections.Append(ExpandedToolLines);
	}
	return FString::Join(Sections, TEXT("\n"));
}

FString UEGA_ToolsetRegistrySubsystem::DescribeToolsetJson(FName ToolsetName, const FEGA_ToolCallContext& Context) const
{
	const FName EffectiveName = RegisteredToolsets.Contains(ToolsetName)
		? ToolsetName
		: ResolveCanonicalToolsetName(ToolsetName);

	FString DenyReason;
	if (!IsToolsetPermittedForContext(EffectiveName, Context, &DenyReason))
	{
		return FEGA_ToolExecutionOutcome::MakeError(DenyReason, FString::Printf(TEXT("Toolset '%s' is not available to this caller."), *ToolsetName.ToString())).ResultJson;
	}

	const FEGA_RegisteredToolset& Toolset = RegisteredToolsets[EffectiveName];
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetBoolField(TEXT("ok"), true);
	Root->SetStringField(TEXT("toolset"), Toolset.ToolsetName.ToString());
	Root->SetStringField(TEXT("summary"), Toolset.DisplaySummary);

	TArray<TSharedPtr<FJsonValue>> ToolVals;
	auto AppendTool = [&](const FEGA_ToolSchema& Tool)
	{
		if (!IsToolPermittedForContext(Tool, Context)) return;
		ToolVals.Add(MakeShared<FJsonValueObject>(EGA_ToolsetInternal::BuildToolSchemaJsonObject(Tool)));
	};
	for (const FEGA_ToolSchema& Tool : Toolset.Tools) AppendTool(Tool);
	for (const FEGA_ToolsetExtension& Ext : Toolset.Extensions)
	{
		for (const FEGA_ToolSchema& Tool : Ext.Tools) AppendTool(Tool);
	}
	Root->SetArrayField(TEXT("tools"), ToolVals);
	return EGA_ToolsetInternal::SerializeJsonObjectCompact(Root);
}

FEGA_ToolExecutionOutcome UEGA_ToolsetRegistrySubsystem::ExecuteToolCall(
	const FEGA_ToolCallContext& Context,
	const FString& ToolName,
	const FString& ArgsJson) const
{
	const FString TrimmedName = ToolName.TrimStartAndEnd();
	if (TrimmedName.IsEmpty() || TrimmedName.Equals(TEXT("none"), ESearchCase::IgnoreCase))
	{
		return FEGA_ToolExecutionOutcome::MakeError(TEXT("EmptyToolName"), TEXT("Tool name must not be empty or 'none'."));
	}

	if (EGA_ToolsetInternal::IsCallerIncapacitated(Context))
	{
		return FEGA_ToolExecutionOutcome::MakeError(TEXT("CallerIncapacitated"), TEXT("Dead or knocked-out agents cannot execute tools."));
	}

	// 1. Check Tier-3 dynamic SmartObject station toolsets mounted for this caller first (O(1) proximity/claim).
	FEGA_ToolExecutionOutcome StationOutcome;
	if (TryExecuteDynamicStationToolForCaller(Context, TrimmedName, ArgsJson, StationOutcome))
	{
		return StationOutcome;
	}

	// 2. Resolve canonical alias transparently on execution (zero prompt token cost for aliases!).
	//    For direction/action-bearing legacy aliases, inject missing semantic default fields into EffectiveArgsJson
	//    so canonical executors always honor the legacy tool's exact direction/action semantics!
	const FString CanonicalName = ResolveCanonicalToolName(FName(*TrimmedName)).ToString();
	FString EffectiveArgsJson = ArgsJson;
	if (!CanonicalName.Equals(TrimmedName, ESearchCase::IgnoreCase))
	{
		auto InjectDefaultArgIfMissing = [&EffectiveArgsJson](const TCHAR* Key, const TCHAR* DefaultValue)
		{
			TSharedPtr<FJsonObject> Obj = EGA_ToolsetInternal::ParseArgsObject(EffectiveArgsJson);
			if (!Obj.IsValid()) Obj = MakeShared<FJsonObject>();
			if (!Obj->HasField(Key))
			{
				Obj->SetStringField(Key, DefaultValue);
				EffectiveArgsJson = EGA_ToolsetInternal::SerializeJsonObjectCompact(Obj.ToSharedRef());
			}
		};
		if (TrimmedName.Equals(TEXT("TransferGoldToEntity"), ESearchCase::IgnoreCase))
		{
			InjectDefaultArgIfMissing(TEXT("direction"), TEXT("from_self_to_target"));
		}
		else if (TrimmedName.Equals(TEXT("ReceiveGoldPayment"), ESearchCase::IgnoreCase))
		{
			InjectDefaultArgIfMissing(TEXT("direction"), TEXT("from_target_to_self"));
		}
		else if (TrimmedName.Equals(TEXT("SettleDebt"), ESearchCase::IgnoreCase))
		{
			InjectDefaultArgIfMissing(TEXT("action"), TEXT("settle"));
		}
		else if (TrimmedName.Equals(TEXT("RecordDebt"), ESearchCase::IgnoreCase))
		{
			InjectDefaultArgIfMissing(TEXT("action"), TEXT("record"));
		}
		else if (TrimmedName.Equals(TEXT("proactively_report_to_entity"), ESearchCase::IgnoreCase))
		{
			InjectDefaultArgIfMissing(TEXT("action_kind"), TEXT("ReportToEntity"));
		}
	}

	auto TryDispatchInToolset = [&](const FEGA_RegisteredToolset& Toolset, const FString& LookupName, const FString& DispatchArgs, FEGA_ToolExecutionOutcome& OutResult) -> bool
	{
		auto ValidateContextAndSchema = [&](const FEGA_ToolSchema& Schema, FEGA_ToolExecutionOutcome& OutErr) -> bool
		{
			FString DenyReason;
			if (!IsToolsetPermittedForContext(Toolset.ToolsetName, Context, &DenyReason))
			{
				OutErr = FEGA_ToolExecutionOutcome::MakeError(
					DenyReason,
					FString::Printf(TEXT("Caller '%s' is not permitted to invoke tool '%s' in toolset '%s'."),
						*Context.CallerNPCId.ToString(), *TrimmedName, *Toolset.ToolsetName.ToString()));
				return false;
			}
			FString ToolDenyReason;
			if (!IsToolPermittedForContext(Schema, Context, &ToolDenyReason))
			{
				OutErr = FEGA_ToolExecutionOutcome::MakeError(
					ToolDenyReason.IsEmpty() ? TEXT("ToolPermissionDenied") : ToolDenyReason,
					FString::Printf(TEXT("Caller '%s' is not permitted to invoke tool '%s'."),
						*Context.CallerNPCId.ToString(), *TrimmedName));
				return false;
			}
			return true;
		};

		for (const FEGA_ToolSchema& Schema : Toolset.Tools)
		{
			if (!Schema.ToolName.Equals(LookupName, ESearchCase::IgnoreCase)) continue;
			if (!ValidateContextAndSchema(Schema, OutResult)) return true;
			if (!Toolset.ExecuteToolFunc)
			{
				OutResult = FEGA_ToolExecutionOutcome::MakeError(TEXT("NoExecutorBound"), TEXT("Toolset has no executor bound."));
				return true;
			}
			OutResult = Toolset.ExecuteToolFunc(Context, Schema.ToolName, DispatchArgs);
			return true;
		}
		for (const FEGA_ToolsetExtension& Ext : Toolset.Extensions)
		{
			for (const FEGA_ToolSchema& Schema : Ext.Tools)
			{
				if (!Schema.ToolName.Equals(LookupName, ESearchCase::IgnoreCase)) continue;
				if (!ValidateContextAndSchema(Schema, OutResult)) return true;
				if (!Ext.ExecuteToolFunc)
				{
					OutResult = FEGA_ToolExecutionOutcome::MakeError(TEXT("NoExtensionExecutorBound"), TEXT("Toolset extension has no executor bound."));
					return true;
				}
				OutResult = Ext.ExecuteToolFunc(Context, Schema.ToolName, DispatchArgs);
				return true;
			}
		}
		return false;
	};

	FEGA_ToolExecutionOutcome DispatchedResult;
	for (const TPair<FName, FEGA_RegisteredToolset>& Pair : RegisteredToolsets)
	{
		if (TryDispatchInToolset(Pair.Value, TrimmedName, ArgsJson, DispatchedResult)) return DispatchedResult;
	}
	if (!CanonicalName.Equals(TrimmedName, ESearchCase::IgnoreCase))
	{
		for (const TPair<FName, FEGA_RegisteredToolset>& Pair : RegisteredToolsets)
		{
			if (TryDispatchInToolset(Pair.Value, CanonicalName, EffectiveArgsJson, DispatchedResult)) return DispatchedResult;
		}
	}

	// Graceful fallback: execute legacy mounted UEGA_SkillDataAsset tools via UEGA_MCPBridgeSubsystem!
	UWorld* World = Context.World.IsValid() ? Context.World.Get() : GetWorld();
	if (UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(World))
	{
		AActor* CallerActor = Context.CallerActor.Get();
		if (UEGA_AgentComponent* AgentComp = IsValid(CallerActor) ? CallerActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr)
		{
			TArray<FEGA_MCPToolSignature> ActiveSigs;
			AgentComp->GatherPlayerDialogueToolSignatures(ActiveSigs, nullptr);
			const TSharedPtr<FJsonObject> ParsedArgs = EGA_ToolsetInternal::ParseArgsObject(ArgsJson);

			FEGA_MCPToolCallPayload LegacyPayload;
			LegacyPayload.ToolName = TrimmedName;
			LegacyPayload.TargetId = EGA_ToolsetInternal::GetStringArg(ParsedArgs, TEXT("target_id"),
				EGA_ToolsetInternal::GetStringArg(ParsedArgs, TEXT("TargetId"),
					EGA_ToolsetInternal::GetStringArg(ParsedArgs, TEXT("item_id"),
						EGA_ToolsetInternal::GetStringArg(ParsedArgs, TEXT("target_npc_id")))));
			LegacyPayload.Quantity = EGA_ToolsetInternal::GetIntArg(ParsedArgs, TEXT("quantity"),
				EGA_ToolsetInternal::GetIntArg(ParsedArgs, TEXT("bribe_gold"), 1));
			LegacyPayload.UnitPriceRatio = EGA_ToolsetInternal::GetFloatArg(ParsedArgs, TEXT("unit_price_ratio"), 1.0f);
			LegacyPayload.PayloadJson = ArgsJson.TrimStartAndEnd().IsEmpty() ? TEXT("{}") : ArgsJson;

			const FEGA_SovereigntyArbitrationResult Arb = MCPBridge->ExecuteToolCallAuthoritative(
				Context.CallerNPCId,
				Context.InterlocutorEntityId,
				LegacyPayload,
				ActiveSigs,
				Context.InterlocutorActor.Get(),
				CallerActor);
			if (Arb.bPermittedToExecute)
			{
				TSharedRef<FJsonObject> ResObj = MakeShared<FJsonObject>();
				ResObj->SetBoolField(TEXT("ok"), true);
				ResObj->SetStringField(TEXT("tool"), TrimmedName);
				ResObj->SetStringField(TEXT("target_id"), LegacyPayload.TargetId);
				ResObj->SetNumberField(TEXT("quantity"), LegacyPayload.Quantity);
				return FEGA_ToolExecutionOutcome::MakeSuccess(
					EGA_ToolsetInternal::SerializeJsonObjectCompact(ResObj),
					Arb.ResolvedStateTreeEventTag.IsValid(),
					Arb.ResolvedStateTreeEventTag);
			}
			return FEGA_ToolExecutionOutcome::MakeError(
				TEXT("SovereigntyRejected"),
				Arb.DepthZeroRejectionFeedback.IsEmpty() ? TEXT("Tool rejected by sovereignty gate.") : Arb.DepthZeroRejectionFeedback);
		}
	}

	return FEGA_ToolExecutionOutcome::MakeError(
		TEXT("UnknownTool"),
		FString::Printf(TEXT("Tool '%s' is not registered in UEGA_ToolsetRegistrySubsystem."), *TrimmedName));
}

void UEGA_ToolsetRegistrySubsystem::RegisterDefaultLegacyToolAliases()
{
	// Toolset name aliases (v3 -> EGA v4 3-Tier orthogonal taxonomy; zero prompt token overhead!)
	RegisterToolsetAlias(FName(TEXT("SelfAndSocial")), FName(TEXT("SocialAndMemory")));
	RegisterToolsetAlias(FName(TEXT("SocialAndGossip")), FName(TEXT("SocialAndMemory")));
	RegisterToolsetAlias(FName(TEXT("WorldDiscovery")), FName(TEXT("WorldAndStealth")));
	RegisterToolsetAlias(FName(TEXT("StealthAndCrime")), FName(TEXT("WorldAndStealth")));
	RegisterToolsetAlias(FName(TEXT("UDSC_Environment")), FName(TEXT("WorldAndStealth")));
	RegisterToolsetAlias(FName(TEXT("EmbodiedPlan")), FName(TEXT("TaskAndBody")));
	RegisterToolsetAlias(FName(TEXT("NormalInventory")), FName(TEXT("Inventory")));
	RegisterToolsetAlias(FName(TEXT("Commerce")), FName(TEXT("Profession_Commerce")));
	RegisterToolsetAlias(FName(TEXT("CombatAndLaw")), FName(TEXT("CombatAndSafety")));
	RegisterToolsetAlias(FName(TEXT("ContractsAndFavors")), FName(TEXT("CombatAndSafety")));

	// Core EGA tool aliases
	RegisterToolAlias(FName(TEXT("query_self_state")), FName(TEXT("self_query_state")));
	RegisterToolAlias(FName(TEXT("query_relation")), FName(TEXT("social_query_relation")));
	RegisterToolAlias(FName(TEXT("query_top_relations")), FName(TEXT("social_query_top_relations")));
	RegisterToolAlias(FName(TEXT("query_memories")), FName(TEXT("memory_query")));
	RegisterToolAlias(FName(TEXT("search_world_affordances")), FName(TEXT("world_search_affordances")));
	RegisterToolAlias(FName(TEXT("locate_entity")), FName(TEXT("world_locate_entity")));
	RegisterToolAlias(FName(TEXT("manage_active_goal")), FName(TEXT("task_create_or_update")));
	RegisterToolAlias(FName(TEXT("commit_embodied_plan")), FName(TEXT("body_execute_action")));
	RegisterToolAlias(FName(TEXT("proactively_report_to_entity")), FName(TEXT("body_execute_action")));

	// Host domain canonical aliases (aligned with CookerBridge CB_EGADomainToolsets)
	RegisterToolAlias(FName(TEXT("ni_query_self_inventory")), FName(TEXT("inv_query_self")));
	RegisterToolAlias(FName(TEXT("ni_query_target_inventory")), FName(TEXT("inv_query_target")));
	RegisterToolAlias(FName(TEXT("ni_transfer_gold")), FName(TEXT("inv_transfer_gold")));
	RegisterToolAlias(FName(TEXT("ReceiveGoldPayment")), FName(TEXT("inv_transfer_gold")));
	RegisterToolAlias(FName(TEXT("TransferGoldToEntity")), FName(TEXT("inv_transfer_gold")));
	RegisterToolAlias(FName(TEXT("ni_transfer_item")), FName(TEXT("inv_transfer_item")));
	RegisterToolAlias(FName(TEXT("ni_barter_exchange")), FName(TEXT("inv_barter_exchange")));
	RegisterToolAlias(FName(TEXT("DirectTradeOrServe")), FName(TEXT("inv_barter_exchange")));
	RegisterToolAlias(FName(TEXT("query_inventory")), FName(TEXT("inv_query_self")));
	RegisterToolAlias(FName(TEXT("transfer_gold")), FName(TEXT("inv_transfer_gold")));
	RegisterToolAlias(FName(TEXT("transfer_item")), FName(TEXT("inv_transfer_item")));
	RegisterToolAlias(FName(TEXT("barter_exchange")), FName(TEXT("inv_barter_exchange")));
	RegisterToolAlias(FName(TEXT("contracts_query_debts")), FName(TEXT("social_query_top_relations")));
	RegisterToolAlias(FName(TEXT("RecordOrSettleDebt")), FName(TEXT("social_record_or_settle_debt")));
	RegisterToolAlias(FName(TEXT("query_nearby_peers")), FName(TEXT("social_query_nearby_peers")));
	RegisterToolAlias(FName(TEXT("SpreadRumorToNearby")), FName(TEXT("social_spread_rumor")));
	RegisterToolAlias(FName(TEXT("social_start_conversation")), FName(TEXT("sdq_start_conversation")));
	RegisterToolAlias(FName(TEXT("StartPeerConversation")), FName(TEXT("sdq_start_conversation")));
	RegisterToolAlias(FName(TEXT("StartPeerDialogue")), FName(TEXT("sdq_start_conversation")));
	RegisterToolAlias(FName(TEXT("ModifySocialStance")), FName(TEXT("social_modify_stance")));
	RegisterToolAlias(FName(TEXT("combat_query_threat_and_law_status")), FName(TEXT("combat_query_status")));
	RegisterToolAlias(FName(TEXT("EscalateConflict")), FName(TEXT("combat_escalate")));
	RegisterToolAlias(FName(TEXT("ReportCrimeToGuard")), FName(TEXT("civic_report_crime")));
	RegisterToolAlias(FName(TEXT("OfferSurrenderOrPayFine")), FName(TEXT("combat_surrender_or_pay_fine")));
	RegisterToolAlias(FName(TEXT("AcceptBribeContract")), FName(TEXT("contract_accept_enforcement")));
	RegisterToolAlias(FName(TEXT("env_query_time_weather_calendar")), FName(TEXT("world_query_environment")));
	RegisterToolAlias(FName(TEXT("stealth_scout_target_risk")), FName(TEXT("world_scout_risk")));
	RegisterToolAlias(FName(TEXT("AttemptTakeOwnedItem")), FName(TEXT("world_steal_prop_item")));
	RegisterToolAlias(FName(TEXT("OperateDoorOrContainer")), FName(TEXT("world_operate_door_or_container")));
	RegisterToolAlias(FName(TEXT("commerce_query_shop_stock")), FName(TEXT("shop_query_management")));
	RegisterToolAlias(FName(TEXT("OpenMerchantShop")), FName(TEXT("shop_open_ui")));
	RegisterToolAlias(FName(TEXT("NegotiateShopPrice")), FName(TEXT("shop_negotiate_or_adjust_price")));
	RegisterToolAlias(FName(TEXT("AdjustShopPrice")), FName(TEXT("shop_negotiate_or_adjust_price")));
	RegisterToolAlias(FName(TEXT("RevealBackroomStock")), FName(TEXT("shop_reveal_backroom")));
	RegisterToolAlias(FName(TEXT("ManageCraftCommission")), FName(TEXT("shop_manage_craft_commission")));
	RegisterToolAlias(FName(TEXT("EnforceLawOrConfront")), FName(TEXT("law_enforce_or_confront")));
}

void UEGA_ToolsetRegistrySubsystem::RegisterBuiltInCoreToolsets()
{
	// 1. CoreDiscovery (Tier 1, Always Expanded, Read-Only)
	{
		FEGA_RegisteredToolset Set;
		Set.ToolsetName = FName(TEXT("CoreDiscovery"));
		Set.DisplaySummary = TEXT("Discover & expand toolsets.");
		Set.Tier = EEGA_ToolsetTier::Tier1_Universal;
		Set.bAlwaysExpanded = true;

		FEGA_ToolSchema ListTool;
		ListTool.ToolName = TEXT("list_toolsets");
		ListTool.ToolsetName = Set.ToolsetName;
		ListTool.AccessMode = EEGA_ToolAccessMode::Read;
		ListTool.Description = TEXT("List permitted toolsets.");
		Set.Tools.Add(MoveTemp(ListTool));

		FEGA_ToolSchema DescTool;
		DescTool.ToolName = TEXT("describe_toolset");
		DescTool.ToolsetName = Set.ToolsetName;
		DescTool.AccessMode = EEGA_ToolAccessMode::Read;
		DescTool.Description = TEXT("Expand a toolset's full schema.");
		DescTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("toolset_name"), TEXT("string"), TEXT("Exact toolset name from ToolsetDirectory."), true));
		Set.Tools.Add(MoveTemp(DescTool));

		Set.ExecuteToolFunc = [this](const FEGA_ToolCallContext& Ctx, const FString& Name, const FString& Args)
		{
			return ExecuteCoreDiscoveryTool(Ctx, Name, Args);
		};
		RegisterToolset(MoveTemp(Set));
	}

	// 2. SocialAndMemory (Tier 1 Read Core; host bridges extend Write/Peer tools via AppendToolsetExtension)
	{
		FEGA_RegisteredToolset Set;
		Set.ToolsetName = FName(TEXT("SocialAndMemory"));
		Set.DisplaySummary = TEXT("Vitals, relations, memories & peer talk.");
		Set.Tier = EEGA_ToolsetTier::Tier1_Universal;
		Set.bAlwaysExpanded = false;
		Set.bAutoExpandInAutonomous = true;
		Set.bAutoExpandInInteractive = false;

		FEGA_ToolSchema SelfTool;
		SelfTool.ToolName = TEXT("self_query_state");
		SelfTool.ToolsetName = Set.ToolsetName;
		SelfTool.AccessMode = EEGA_ToolAccessMode::Read;
		SelfTool.Description = TEXT("Read authoritative self vitals, posture, location, drives, and rest-day status.");
		Set.Tools.Add(MoveTemp(SelfTool));

		FEGA_ToolSchema RelTool;
		RelTool.ToolName = TEXT("social_query_relation");
		RelTool.ToolsetName = Set.ToolsetName;
		RelTool.AccessMode = EEGA_ToolAccessMode::Read;
		RelTool.Description = TEXT("Read directed SimGAS relation (Affinity/Trust/Fear/DebtCoins/Tags) toward a target.");
		RelTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("target_entity_id"), TEXT("string"), TEXT("Target entity ID."), true));
		Set.Tools.Add(MoveTemp(RelTool));

		FEGA_ToolSchema TopRelTool;
		TopRelTool.ToolName = TEXT("social_query_top_relations");
		TopRelTool.ToolsetName = Set.ToolsetName;
		TopRelTool.AccessMode = EEGA_ToolAccessMode::Read;
		TopRelTool.Description = TEXT("List strongest or highest-tension directed social edges.");
		TopRelTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("max_count"), TEXT("integer"), TEXT("1..12, default 6."), false, {}, TEXT("6")));
		Set.Tools.Add(MoveTemp(TopRelTool));

		FEGA_ToolSchema MemTool;
		MemTool.ToolName = TEXT("memory_query");
		MemTool.ToolsetName = Set.ToolsetName;
		MemTool.AccessMode = EEGA_ToolAccessMode::Read;
		MemTool.Description = TEXT("Query persisted episodic memories with provenance weights.");
		MemTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("query"), TEXT("string"), TEXT("Optional keyword filter."), false));
		MemTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("max_count"), TEXT("integer"), TEXT("1..8, default 5."), false, {}, TEXT("5")));
		Set.Tools.Add(MoveTemp(MemTool));

		Set.ExecuteToolFunc = [this](const FEGA_ToolCallContext& Ctx, const FString& Name, const FString& Args)
		{
			return ExecuteSelfAndSocialTool(Ctx, Name, Args);
		};
		RegisterToolset(MoveTemp(Set));
	}

	// 3. WorldAndStealth (Tier 1 Read Core; host bridges extend stealth/crime/weather tools via AppendToolsetExtension)
	{
		FEGA_RegisteredToolset Set;
		Set.ToolsetName = FName(TEXT("WorldAndStealth"));
		Set.DisplaySummary = TEXT("SmartObjects, locate, weather & stealth.");
		Set.Tier = EEGA_ToolsetTier::Tier1_Universal;
		Set.bAlwaysExpanded = false;
		Set.bAutoExpandInAutonomous = true;
		Set.bAutoExpandInInteractive = false;

		FEGA_ToolSchema SearchTool;
		SearchTool.ToolName = TEXT("world_search_affordances");
		SearchTool.ToolsetName = Set.ToolsetName;
		SearchTool.AccessMode = EEGA_ToolAccessMode::Read;
		SearchTool.Description = TEXT("Search world SmartObjects by goal tag, keyword, distance, ownership, and witness count.");
		SearchTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("goal_tag"), TEXT("string"), TEXT("Optional GameplayTag (e.g. Sim.Stat.Hunger, EGA.Goal.Rest)."), false));
		SearchTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("keyword"), TEXT("string"), TEXT("Optional keyword matching ID, display name, or verb."), false));
		SearchTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("max_distance_cm"), TEXT("number"), TEXT("Search radius in cm (default 6000)."), false, {}, TEXT("6000")));
		SearchTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("only_unattended"), TEXT("boolean"), TEXT("If true, only return unoccupied objects with 0 awake witnesses."), false, {}, TEXT("false")));
		SearchTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("include_owned"), TEXT("boolean"), TEXT("If false, exclude objects owned by other entities."), false, {}, TEXT("true")));
		Set.Tools.Add(MoveTemp(SearchTool));

		FEGA_ToolSchema LocateTool;
		LocateTool.ToolName = TEXT("world_locate_entity");
		LocateTool.ToolsetName = Set.ToolsetName;
		LocateTool.AccessMode = EEGA_ToolAccessMode::Read;
		LocateTool.Description = TEXT("Locate a Player, NPC (with incapacitation_state), or SmartObject by ID/name.");
		LocateTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("entity_query"), TEXT("string"), TEXT("Entity ID or partial display name."), true));
		LocateTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("max_distance_cm"), TEXT("number"), TEXT("Max radius in cm (default 12000)."), false, {}, TEXT("12000")));
		Set.Tools.Add(MoveTemp(LocateTool));

		Set.ExecuteToolFunc = [this](const FEGA_ToolCallContext& Ctx, const FString& Name, const FString& Args)
		{
			return ExecuteWorldDiscoveryTool(Ctx, Name, Args);
		};
		RegisterToolset(MoveTemp(Set));
	}

	// 4. TaskAndBody (Tier 1 First-Class Task Graph + Unified Physical Execution)
	{
		FEGA_RegisteredToolset Set;
		Set.ToolsetName = FName(TEXT("TaskAndBody"));
		Set.DisplaySummary = TEXT("AgentTasks & physical body actions.");
		Set.Tier = EEGA_ToolsetTier::Tier1_Universal;
		Set.bAlwaysExpanded = false;
		Set.bAutoExpandInAutonomous = true;
		Set.AutoExpandCheckFunc = [](const FEGA_ToolCallContext& Ctx) -> bool
		{
			if (Ctx.BrainMode == EEGA_BrainMode::Autonomous) return true;
			if (const AActor* Caller = Ctx.CallerActor.Get(); IsValid(Caller))
			{
				if (const UEGA_AgentComponent* AgentComp = Caller->FindComponentByClass<UEGA_AgentComponent>())
				{
					if (AgentComp->HasOpenAgentTasks()) return true;
				}
			}
			const FString& Utter = Ctx.CurrentUtteranceText;
			return Utter.Contains(TEXT("帮我")) || Utter.Contains(TEXT("去买"))
				|| Utter.Contains(TEXT("跑腿")) || Utter.Contains(TEXT("替我"))
				|| Utter.Contains(TEXT("帮我找")) || Utter.Contains(TEXT("go buy"), ESearchCase::IgnoreCase)
				|| Utter.Contains(TEXT("errand"), ESearchCase::IgnoreCase);
		};

		FEGA_ToolSchema ListTasksTool;
		ListTasksTool.ToolName = TEXT("task_list_active");
		ListTasksTool.ToolsetName = Set.ToolsetName;
		ListTasksTool.AccessMode = EEGA_ToolAccessMode::Read;
		ListTasksTool.Description = TEXT("List open AgentTasks.");
		Set.Tools.Add(MoveTemp(ListTasksTool));

		FEGA_ToolSchema UpsertTaskTool;
		UpsertTaskTool.ToolName = TEXT("task_create_or_update");
		UpsertTaskTool.ToolsetName = Set.ToolsetName;
		UpsertTaskTool.AccessMode = EEGA_ToolAccessMode::Write;
		UpsertTaskTool.Description = TEXT("Create/update AgentTask (keeps principal).");
		UpsertTaskTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("task_id"), TEXT("string"), TEXT("Stable task ID."), true));
		UpsertTaskTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("title"), TEXT("string"), TEXT("Short title."), false));
		UpsertTaskTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("principal_entity_id"), TEXT("string"), TEXT("Principal ID."), false));
		UpsertTaskTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("objective"), TEXT("string"), TEXT("Current objective."), false));
		UpsertTaskTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("target_id"), TEXT("string"), TEXT("Target ID."), false));
		UpsertTaskTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("status"), TEXT("string"), TEXT("Task status."), false, { TEXT("Pending"), TEXT("InProgress"), TEXT("AwaitingCheckpoint"), TEXT("Blocked"), TEXT("ReturningToReport") }));
		UpsertTaskTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("requested_item"), TEXT("string"), TEXT("Item or topic."), false));
		UpsertTaskTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("requested_quantity"), TEXT("integer"), TEXT("Qty (>=0)."), false));
		UpsertTaskTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("blocked_reason"), TEXT("string"), TEXT("Blocked/note."), false));
		Set.Tools.Add(MoveTemp(UpsertTaskTool));

		FEGA_ToolSchema CompleteTaskTool;
		CompleteTaskTool.ToolName = TEXT("task_complete_or_abandon");
		CompleteTaskTool.ToolsetName = Set.ToolsetName;
		CompleteTaskTool.AccessMode = EEGA_ToolAccessMode::Write;
		CompleteTaskTool.Description = TEXT("Finish/abandon an AgentTask.");
		CompleteTaskTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("task_id"), TEXT("string"), TEXT("Task ID."), true));
		CompleteTaskTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("status"), TEXT("string"), TEXT("Terminal status."), true, { TEXT("Completed"), TEXT("Failed"), TEXT("Abandoned") }));
		CompleteTaskTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("resolution_note"), TEXT("string"), TEXT("Resolution note."), false));
		Set.Tools.Add(MoveTemp(CompleteTaskTool));

		FEGA_ToolSchema BodyExecTool;
		BodyExecTool.ToolName = TEXT("body_execute_action");
		BodyExecTool.ToolsetName = Set.ToolsetName;
		BodyExecTool.AccessMode = EEGA_ToolAccessMode::Execute;
		BodyExecTool.Description = TEXT("Run move, SmartObject, talk, follow, or report.");
		BodyExecTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("action_kind"), TEXT("string"), TEXT("Action primitive."), true, { TEXT("MoveTo"), TEXT("UseSmartObject"), TEXT("TalkToNPC"), TEXT("ObserveOrWait"), TEXT("FollowEntity"), TEXT("ReportToEntity") }));
		BodyExecTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("target_id"), TEXT("string"), TEXT("Target ID."), true));
		BodyExecTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("action_arg"), TEXT("string"), TEXT("Verb or speech."), false));
		BodyExecTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("gait"), TEXT("string"), TEXT("Gait."), false, { TEXT("walk"), TEXT("run"), TEXT("sneak") }, TEXT("walk")));
		BodyExecTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("b_continue_on_arrival"), TEXT("boolean"), TEXT("0ms wake on arrival."), false));
		BodyExecTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("b_end_conversation_now"), TEXT("boolean"), TEXT("Release dialogue lock."), false));
		BodyExecTool.Parameters.Add(EGA_ToolsetInternal::MakeParam(TEXT("linked_task_id"), TEXT("string"), TEXT("Linked task ID."), false));
		BodyExecTool.IntentEventTag = EGA_Tags::StateTreeEvent_ActionPlan_Execute;
		Set.Tools.Add(MoveTemp(BodyExecTool));

		Set.ExecuteToolFunc = [this](const FEGA_ToolCallContext& Ctx, const FString& Name, const FString& Args)
		{
			return ExecuteEmbodiedPlanTool(Ctx, Name, Args);
		};
		RegisterToolset(MoveTemp(Set));
	}
}

FEGA_ToolExecutionOutcome UEGA_ToolsetRegistrySubsystem::ExecuteCoreDiscoveryTool(
	const FEGA_ToolCallContext& Context,
	const FString& ToolName,
	const FString& ArgsJson) const
{
	if (ToolName.Equals(TEXT("list_toolsets"), ESearchCase::IgnoreCase))
	{
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetBoolField(TEXT("ok"), true);
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const FName Name : GetRegisteredToolsetNames())
		{
			if (!IsToolsetPermittedForContext(Name, Context)) continue;
			const FEGA_RegisteredToolset& Set = RegisteredToolsets[Name];
			if (Set.Tier == EEGA_ToolsetTier::Tier3_SmartObjectStation) continue;
			int32 ToolCount = 0;
			for (const FEGA_ToolSchema& Tool : Set.Tools)
			{
				if (IsToolPermittedForContext(Tool, Context)) ++ToolCount;
			}
			for (const FEGA_ToolsetExtension& Ext : Set.Extensions)
			{
				for (const FEGA_ToolSchema& Tool : Ext.Tools)
				{
					if (IsToolPermittedForContext(Tool, Context)) ++ToolCount;
				}
			}
			if (ToolCount <= 0) continue;
			TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("toolset"), Name.ToString());
			Entry->SetStringField(TEXT("summary"), Set.DisplaySummary);
			Entry->SetNumberField(TEXT("tool_count"), ToolCount);
			Arr.Add(MakeShared<FJsonValueObject>(Entry));
		}
		Root->SetArrayField(TEXT("toolsets"), Arr);
		return FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(Root));
	}

	if (ToolName.Equals(TEXT("describe_toolset"), ESearchCase::IgnoreCase))
	{
		const TSharedPtr<FJsonObject> Args = EGA_ToolsetInternal::ParseArgsObject(ArgsJson);
		const FString TargetToolset = EGA_ToolsetInternal::GetStringArg(Args, TEXT("toolset_name"));
		if (TargetToolset.IsEmpty())
		{
			return FEGA_ToolExecutionOutcome::MakeError(TEXT("MissingToolsetName"), TEXT("Parameter 'toolset_name' is required."));
		}
		const FName ToolsetFName(*TargetToolset);
		FString DenyReason;
		if (!IsToolsetPermittedForContext(ToolsetFName, Context, &DenyReason))
		{
			return FEGA_ToolExecutionOutcome::MakeError(DenyReason, FString::Printf(TEXT("Toolset '%s' unavailable."), *TargetToolset));
		}
		return FEGA_ToolExecutionOutcome::MakeSuccess(DescribeToolsetJson(ToolsetFName, Context));
	}

	return FEGA_ToolExecutionOutcome::MakeError(TEXT("UnknownDiscoveryTool"), ToolName);
}

FEGA_ToolExecutionOutcome UEGA_ToolsetRegistrySubsystem::ExecuteSelfAndSocialTool(
	const FEGA_ToolCallContext& Context,
	const FString& ToolName,
	const FString& ArgsJson) const
{
	UWorld* World = Context.World.IsValid() ? Context.World.Get() : GetWorld();
	const TSharedPtr<FJsonObject> Args = EGA_ToolsetInternal::ParseArgsObject(ArgsJson);
	AActor* CallerActor = Context.CallerActor.Get();
	const UEGA_AgentComponent* AgentComp = IsValid(CallerActor) ? CallerActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr;

	if (ToolName.Equals(TEXT("self_query_state"), ESearchCase::IgnoreCase)
		|| ToolName.Equals(TEXT("query_self_state"), ESearchCase::IgnoreCase))
	{
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetBoolField(TEXT("ok"), true);
		Root->SetStringField(TEXT("npc_id"), Context.CallerNPCId.ToString());
		if (IsValid(AgentComp))
		{
			Root->SetNumberField(TEXT("hunger01"), AgentComp->VitalNeeds.Hunger01);
			Root->SetNumberField(TEXT("energy01"), AgentComp->VitalNeeds.Energy01);
			Root->SetNumberField(TEXT("social01"), AgentComp->VitalNeeds.Social01);
			Root->SetNumberField(TEXT("fatigue01"), AgentComp->VitalNeeds.Fatigue01);
			Root->SetNumberField(TEXT("gold_coins"), AgentComp->VitalNeeds.GoldCoins);
			Root->SetStringField(TEXT("posture"), AgentComp->FormatCurrentPostureSummary());
			Root->SetStringField(TEXT("location"), AgentComp->CurrentLocationTag.ToString());
			if (IsValid(AgentComp->CharacterCard))
			{
				Root->SetStringField(TEXT("drives"), AgentComp->CharacterCard->DriveProfile.FormatCompact());
			}
		}
		if (const UEGA_MCPBridgeSubsystem* MCPBridgeForTime = UEGA_MCPBridgeSubsystem::Get(World))
		{
			if (const IEGA_TimeWeatherPort* WeatherPort = MCPBridgeForTime->GetTimeWeatherPort().GetInterface())
			{
				const FEGA_TimeWeatherSnapshot TW = WeatherPort->GetTimeWeatherSnapshot();
				Root->SetStringField(TEXT("calendar_date"), TW.FormatDateCompact());
				Root->SetNumberField(TEXT("day_of_week"), TW.DayOfWeek);
				Root->SetNumberField(TEXT("hour_of_day"), TW.HourOfDay);
				Root->SetBoolField(TEXT("is_rest_day"), IsValid(AgentComp) && IsValid(AgentComp->CharacterCard)
					? AgentComp->CharacterCard->IsRestDay(TW.DayOfWeek)
					: UEGA_HarnessWorldSubsystem::IsNPCRestDay(Context.CallerNPCId, TW.DayOfWeek));
			}
		}
		return FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(Root));
	}

	UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(World);
	const IEGA_SocialGraphPort* SocialPort = IsValid(MCPBridge) ? MCPBridge->GetSocialGraphPort().GetInterface() : nullptr;

	if (ToolName.Equals(TEXT("social_query_relation"), ESearchCase::IgnoreCase)
		|| ToolName.Equals(TEXT("query_relation"), ESearchCase::IgnoreCase))
	{
		FString TargetIdStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("target_entity_id"));
		if (TargetIdStr.IsEmpty()) TargetIdStr = Context.InterlocutorEntityId.ToString();
		if (TargetIdStr.IsEmpty() || TargetIdStr.Equals(TEXT("None"), ESearchCase::IgnoreCase))
		{
			return FEGA_ToolExecutionOutcome::MakeError(TEXT("MissingTargetEntity"), TEXT("Parameter 'target_entity_id' is required."));
		}

		const FName TargetId(*TargetIdStr);
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetBoolField(TEXT("ok"), true);
		Root->SetStringField(TEXT("source_entity_id"), Context.CallerNPCId.ToString());
		Root->SetStringField(TEXT("target_entity_id"), TargetIdStr);

		if (SocialPort)
		{
			const FEGA_SocialRelationSnapshot Snap = SocialPort->GetRelation(Context.CallerNPCId, TargetId);
			Root->SetStringField(TEXT("source_authority"), TEXT("SimGAS_SocialGraph"));
			Root->SetNumberField(TEXT("affinity"), Snap.Affinity);
			Root->SetNumberField(TEXT("trust"), Snap.Trust);
			Root->SetNumberField(TEXT("fear"), Snap.Fear);
			Root->SetNumberField(TEXT("debt_coins"), Snap.DebtCoins);
			Root->SetBoolField(TEXT("has_persisted_edge"), Snap.bHasPersistedEdge);
			TArray<TSharedPtr<FJsonValue>> TagArr;
			for (const FGameplayTag& Tag : Snap.RelationTags) TagArr.Add(MakeShared<FJsonValueString>(Tag.ToString()));
			Root->SetArrayField(TEXT("relation_tags"), TagArr);
		}
		else if (const UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World))
		{
			FEGA_NPCSubjectRelationRow Row;
			const bool bFound = MemSub->GetSubjectRelation(Context.CallerNPCId, TargetId, Row);
			Root->SetStringField(TEXT("source_authority"), TEXT("EGA_MemoryFallback"));
			Root->SetNumberField(TEXT("affinity"), bFound ? (Row.RespectScore - Row.DisgustScore) : 0.0f);
			Root->SetNumberField(TEXT("trust"), bFound ? Row.RespectScore : 50.0f);
			Root->SetNumberField(TEXT("fear"), bFound ? Row.FearScore : 0.0f);
			Root->SetNumberField(TEXT("debt_coins"), 0);
			Root->SetBoolField(TEXT("has_persisted_edge"), bFound);
		}
		if (const UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World))
		{
			FEGA_NPCSubjectRelationRow Row;
			if (MemSub->GetSubjectRelation(Context.CallerNPCId, TargetId, Row) && !Row.ImpressionSummary80.IsEmpty())
			{
				Root->SetStringField(TEXT("qualitative_impression"), Row.ImpressionSummary80);
			}
		}
		return FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(Root));
	}

	if (ToolName.Equals(TEXT("social_query_top_relations"), ESearchCase::IgnoreCase)
		|| ToolName.Equals(TEXT("query_top_relations"), ESearchCase::IgnoreCase))
	{
		const int32 MaxCount = FMath::Clamp(EGA_ToolsetInternal::GetIntArg(Args, TEXT("max_count"), 6), 1, 12);
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetBoolField(TEXT("ok"), true);
		TArray<TSharedPtr<FJsonValue>> EdgesArr;
		if (SocialPort)
		{
			const TArray<FEGA_SocialRelationSnapshot> TopEdges = SocialPort->GetTopRelations(Context.CallerNPCId, MaxCount, true);
			for (const FEGA_SocialRelationSnapshot& E : TopEdges)
			{
				TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
				Obj->SetStringField(TEXT("target_entity_id"), E.TargetEntityId.ToString());
				Obj->SetNumberField(TEXT("affinity"), E.Affinity);
				Obj->SetNumberField(TEXT("trust"), E.Trust);
				Obj->SetNumberField(TEXT("fear"), E.Fear);
				Obj->SetNumberField(TEXT("debt_coins"), E.DebtCoins);
				Obj->SetNumberField(TEXT("tension"), E.ComputeTensionScore());
				TArray<TSharedPtr<FJsonValue>> TagArr;
				for (const FGameplayTag& Tag : E.RelationTags) TagArr.Add(MakeShared<FJsonValueString>(Tag.ToString()));
				Obj->SetArrayField(TEXT("relation_tags"), TagArr);
				EdgesArr.Add(MakeShared<FJsonValueObject>(Obj));
			}
		}
		Root->SetArrayField(TEXT("relations"), EdgesArr);
		return FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(Root));
	}

	if (ToolName.Equals(TEXT("memory_query"), ESearchCase::IgnoreCase)
		|| ToolName.Equals(TEXT("query_memories"), ESearchCase::IgnoreCase))
	{
		const FString QueryStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("query"));
		const int32 MaxCount = FMath::Clamp(EGA_ToolsetInternal::GetIntArg(Args, TEXT("max_count"), 5), 1, 8);
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetBoolField(TEXT("ok"), true);
		TArray<TSharedPtr<FJsonValue>> MemArr;
		if (const UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World))
		{
			TArray<FEGA_EpisodicMemorySlot> Slots;
			MemSub->GetEpisodicMemories(Context.CallerNPCId, Slots);
			for (const FEGA_EpisodicMemorySlot& S : Slots)
			{
				if (S.IsEmptySlot()) continue;
				if (!QueryStr.IsEmpty()
					&& !S.SummaryText.Contains(QueryStr, ESearchCase::IgnoreCase)
					&& !S.SubjectKey.ToString().Contains(QueryStr, ESearchCase::IgnoreCase)
					&& !S.EventId.Contains(QueryStr, ESearchCase::IgnoreCase))
				{
					continue;
				}
				TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
				Obj->SetStringField(TEXT("subject"), S.SubjectKey.ToString());
				Obj->SetNumberField(TEXT("credibility"), S.SourceCredibilityWeight);
				Obj->SetNumberField(TEXT("retention"), S.CurrentRetentionScore);
				Obj->SetStringField(TEXT("summary"), S.SummaryText);
				MemArr.Add(MakeShared<FJsonValueObject>(Obj));
				if (MemArr.Num() >= MaxCount) break;
			}
		}
		Root->SetArrayField(TEXT("memories"), MemArr);
		return FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(Root));
	}

	return FEGA_ToolExecutionOutcome::MakeError(TEXT("UnknownSelfSocialTool"), ToolName);
}

FEGA_ToolExecutionOutcome UEGA_ToolsetRegistrySubsystem::ExecuteWorldDiscoveryTool(
	const FEGA_ToolCallContext& Context,
	const FString& ToolName,
	const FString& ArgsJson) const
{
	UWorld* World = Context.World.IsValid() ? Context.World.Get() : GetWorld();
	const TSharedPtr<FJsonObject> Args = EGA_ToolsetInternal::ParseArgsObject(ArgsJson);
	const AActor* CallerActor = Context.CallerActor.Get();
	const FVector Origin = IsValid(CallerActor) ? CallerActor->GetActorLocation() : FVector::ZeroVector;

	if (ToolName.Equals(TEXT("world_search_affordances"), ESearchCase::IgnoreCase)
		|| ToolName.Equals(TEXT("search_world_affordances"), ESearchCase::IgnoreCase))
	{
		UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World);
		if (!IsValid(Harness))
		{
			return FEGA_ToolExecutionOutcome::MakeError(TEXT("HarnessUnavailable"), TEXT("UEGA_HarnessWorldSubsystem not active in world."));
		}

		FEGA_AffordanceSearchQuery Query;
		const FString GoalTagStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("goal_tag"));
		if (!GoalTagStr.IsEmpty())
		{
			Query.GoalTag = FGameplayTag::RequestGameplayTag(FName(*GoalTagStr), /*ErrorIfNotFound=*/false);
			if (!Query.GoalTag.IsValid() && Query.KeywordFilter.IsEmpty())
			{
				Query.KeywordFilter = GoalTagStr;
			}
		}
		const FString ExplicitKw = EGA_ToolsetInternal::GetStringArg(Args, TEXT("keyword"));
		if (!ExplicitKw.IsEmpty()) Query.KeywordFilter = ExplicitKw;
		Query.OriginLocation = Origin;
		Query.MaxDistanceCm = FMath::Clamp(EGA_ToolsetInternal::GetFloatArg(Args, TEXT("max_distance_cm"), 6000.0f), 100.0f, 50000.0f);
		Query.bOnlyUnattended = EGA_ToolsetInternal::GetBoolArg(Args, TEXT("only_unattended"), false);
		Query.bIncludeOwned = EGA_ToolsetInternal::GetBoolArg(Args, TEXT("include_owned"), true);
		Query.QueryingEntityId = Context.CallerNPCId;
		Query.MaxResults = FMath::Clamp(EGA_ToolsetInternal::GetIntArg(Args, TEXT("max_results"), 8), 1, 16);

		const TArray<FEGA_AffordanceSearchCandidate> Candidates = Harness->SearchWorldAffordances(Query);
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetBoolField(TEXT("ok"), true);
		Root->SetNumberField(TEXT("count"), Candidates.Num());
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const FEGA_AffordanceSearchCandidate& C : Candidates)
		{
			TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetStringField(TEXT("object_id"), C.ObjectId.ToString());
			Obj->SetStringField(TEXT("display_name"), C.DisplayName);
			Obj->SetNumberField(TEXT("distance_cm"), FMath::RoundToInt(C.DistanceCm));
			Obj->SetStringField(TEXT("ownership_norm"), EGA_ToolsetInternal::OwnershipNormToString(C.OwnershipNorm));
			Obj->SetStringField(TEXT("owner_entity_id"), C.OwnerEntityId.ToString());
			Obj->SetBoolField(TEXT("within_sensory_sight"), C.bWithinSensorySight);
			if (C.bWithinSensorySight)
			{
				Obj->SetNumberField(TEXT("tracked_stock"), C.TrackedStock);
				Obj->SetNumberField(TEXT("nearby_awake_witnesses"), C.NearbyAwakeWitnessCount);
				Obj->SetBoolField(TEXT("occupied"), C.bIsCurrentlyOccupied);
			}
			else
			{
				Obj->SetNumberField(TEXT("tracked_stock"), -1);
				Obj->SetNumberField(TEXT("nearby_awake_witnesses"), -1);
				Obj->SetBoolField(TEXT("occupied"), false);
				Obj->SetStringField(TEXT("observed_state_summary"),
					!C.ObservedStateSummary.IsEmpty() ? C.ObservedStateSummary : TEXT("unknown_until_visited_or_asked"));
				if (C.LastObservedSimHours >= 0.0)
				{
					const double AgeHours = FMath::Max(0.0, Harness->GetCurrentAuthoritativeSimTimeHours() - C.LastObservedSimHours);
					Obj->SetNumberField(TEXT("last_seen_hours_ago"), FMath::RoundToDouble(AgeHours * 10.0) / 10.0);
					Obj->SetStringField(TEXT("source_entity_id"), C.ObservationSourceEntityId.ToString());
					Obj->SetNumberField(TEXT("source_confidence"), FMath::RoundToDouble(C.ObservationConfidence01 * 100.0) / 100.0);
				}
			}
			Obj->SetStringField(TEXT("summary"), C.SemanticSummary);
			Arr.Add(MakeShared<FJsonValueObject>(Obj));
		}
		Root->SetArrayField(TEXT("affordances"), Arr);
		return FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(Root));
	}

	if (ToolName.Equals(TEXT("world_locate_entity"), ESearchCase::IgnoreCase)
		|| ToolName.Equals(TEXT("locate_entity"), ESearchCase::IgnoreCase))
	{
		const FString QueryStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("entity_query"));
		if (QueryStr.IsEmpty())
		{
			return FEGA_ToolExecutionOutcome::MakeError(TEXT("MissingEntityQuery"), TEXT("Parameter 'entity_query' is required."));
		}
		const float MaxDist = FMath::Clamp(EGA_ToolsetInternal::GetFloatArg(Args, TEXT("max_distance_cm"), 12000.0f), 100.0f, 50000.0f);

		auto IncapStateToStr = [](EEGA_CombatIncapacitationState State) -> const TCHAR*
		{
			switch (State)
			{
			case EEGA_CombatIncapacitationState::KnockedOut: return TEXT("KnockedOut");
			case EEGA_CombatIncapacitationState::PermanentlyDead: return TEXT("PermanentlyDead");
			default: return TEXT("Active");
			}
		};
		UEGA_HarnessWorldSubsystem* HarnessForLocate = UEGA_HarnessWorldSubsystem::Get(World);
		UEGA_MemorySubsystem* MemorySubForLocate = UEGA_MemorySubsystem::Get(World);
		const double NowSimHours = IsValid(HarnessForLocate) ? HarnessForLocate->GetCurrentAuthoritativeSimTimeHours() : 0.0;
		const bool bEnforceFog = !Context.CallerNPCId.IsNone() && IsValid(HarnessForLocate);

		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetBoolField(TEXT("ok"), true);
		TArray<TSharedPtr<FJsonValue>> Matches;

		if (IsValid(World))
		{
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				AActor* Actor = *It;
				if (!IsValid(Actor) || Actor == CallerActor) continue;
				const float DistCm = FVector::Dist(Origin, Actor->GetActorLocation());

				if (const UEGA_AgentComponent* PeerAgent = Actor->FindComponentByClass<UEGA_AgentComponent>())
				{
					const FName PeerId = PeerAgent->ResolveEffectiveNPCId();
					const FString DisplayName = IsValid(PeerAgent->CharacterCard)
						? PeerAgent->CharacterCard->DisplayName.ToString()
						: PeerId.ToString();
					if (PeerId.ToString().Contains(QueryStr, ESearchCase::IgnoreCase)
						|| DisplayName.Contains(QueryStr, ESearchCase::IgnoreCase))
					{
						const bool bInSight = !bEnforceFog
							|| HarnessForLocate->IsTargetWithinSensorySight(CallerActor, Context.CallerNPCId, Actor, Actor->GetActorLocation(), PeerAgent->CurrentLocationTag);
						// EGA v5.0.1 [P2-1]: Apply MaxDist ONLY when in sight so max_distance_cm cannot act as an out-of-sight distance oracle!
						if (bInSight && DistCm > MaxDist) continue;
						TSharedRef<FJsonObject> M = MakeShared<FJsonObject>();
						M->SetStringField(TEXT("entity_id"), PeerId.ToString());
						M->SetStringField(TEXT("display_name"), DisplayName);
						M->SetStringField(TEXT("kind"), TEXT("NPC"));
						M->SetBoolField(TEXT("within_sensory_sight"), bInSight);

						if (bInSight)
						{
							const EEGA_CombatIncapacitationState Incap = IsValid(HarnessForLocate)
								? HarnessForLocate->ResolveActorIncapacitationState(Actor)
								: PeerAgent->GetIncapacitationState();
							M->SetNumberField(TEXT("distance_cm"), FMath::RoundToInt(DistCm));
							M->SetStringField(TEXT("location_tag"), PeerAgent->CurrentLocationTag.ToString());
							M->SetBoolField(TEXT("alive"), Incap == EEGA_CombatIncapacitationState::Active);
							M->SetStringField(TEXT("incapacitation_state"), IncapStateToStr(Incap));

							// Auto-record Tier-2 direct sensory sighting (Confidence = 1.0) into subjective epistemic ledger!
							if (bEnforceFog && IsValid(MemorySubForLocate))
							{
								FEGA_PerceivedWorldFact Fact;
								Fact.ObserverNPCId = Context.CallerNPCId;
								Fact.SubjectId = PeerId;
								Fact.FactKey = FName(TEXT("location_state"));
								Fact.SourceEntityId = Context.CallerNPCId;
								Fact.ObservedValue = FString::Printf(TEXT("%s@%s"), IncapStateToStr(Incap), *PeerAgent->CurrentLocationTag.ToString());
								Fact.ObservedSimHours = NowSimHours;
								Fact.Confidence01 = 1.0f;
								Fact.LastKnownLocation = Actor->GetActorLocation();
								Fact.bHasLastKnownLocation = true;
								MemorySubForLocate->RecordPerceivedWorldFact(Context.CallerNPCId, Fact);
							}
						}
						else
						{
							// Anti-omniscience: conceal live moving coordinates & incapacitation state; expose Tier-1 static workplace/home anchor + Tier-2/3 ledger snapshot!
							if (IsValid(PeerAgent->CharacterCard))
							{
								if (!PeerAgent->CharacterCard->PersonalWorkplaceId.IsNone())
								{
									M->SetStringField(TEXT("static_workplace_id"), PeerAgent->CharacterCard->PersonalWorkplaceId.ToString());
								}
								if (!PeerAgent->CharacterCard->PersonalHomeTableId.IsNone())
								{
									M->SetStringField(TEXT("static_home_id"), PeerAgent->CharacterCard->PersonalHomeTableId.ToString());
								}
							}
							FEGA_PerceivedWorldFact CachedFact;
							if (IsValid(MemorySubForLocate)
								&& MemorySubForLocate->FindPerceivedWorldFact(Context.CallerNPCId, PeerId, FName(TEXT("location_state")), CachedFact))
							{
								M->SetStringField(TEXT("last_seen_value"), CachedFact.ObservedValue);
								M->SetNumberField(TEXT("last_seen_hours_ago"), FMath::RoundToDouble(FMath::Max(0.0, NowSimHours - CachedFact.ObservedSimHours) * 10.0) / 10.0);
								M->SetStringField(TEXT("source_entity_id"), CachedFact.SourceEntityId.ToString());
								M->SetNumberField(TEXT("source_confidence"), FMath::RoundToDouble(CachedFact.Confidence01 * 100.0) / 100.0);
							}
							else
							{
								M->SetStringField(TEXT("observed_state_summary"), TEXT("unknown_until_visited_or_asked"));
							}
						}
						Matches.Add(MakeShared<FJsonValueObject>(M));
					}
					continue;
				}

				if (const UEGA_SmartObjectAffordanceComponent* SO = Actor->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>())
				{
					if (DistCm > MaxDist) continue;
					const FName ObjId = SO->GetInteractablePortId();
					const FString DisplayName = SO->DisplayName.ToString();
					if (ObjId.ToString().Contains(QueryStr, ESearchCase::IgnoreCase)
						|| DisplayName.Contains(QueryStr, ESearchCase::IgnoreCase))
					{
						const bool bInSight = !bEnforceFog
							|| HarnessForLocate->IsTargetWithinSensorySight(CallerActor, Context.CallerNPCId, Actor, Actor->GetActorLocation(), SO->StationLocationTag);
						TSharedRef<FJsonObject> M = MakeShared<FJsonObject>();
						M->SetStringField(TEXT("entity_id"), ObjId.ToString());
						M->SetStringField(TEXT("display_name"), DisplayName);
						M->SetStringField(TEXT("kind"), TEXT("SmartObject"));
						M->SetNumberField(TEXT("distance_cm"), FMath::RoundToInt(DistCm));
						M->SetStringField(TEXT("location_tag"), SO->StationLocationTag.ToString());
						M->SetBoolField(TEXT("within_sensory_sight"), bInSight);
						Matches.Add(MakeShared<FJsonValueObject>(M));
					}
					continue;
				}

				if (const APawn* Pawn = Cast<APawn>(Actor); IsValid(Pawn) && Pawn->IsPlayerControlled())
				{
					// EGA v5.0.2 [P1-2]: Resolve each iterated player pawn's OWN canonical `Player_<PlayerId>` identity
					// so distinct multiplayer pawns never share or overwrite each other's epistemic observations!
					FString CanonicalPlayerId;
					if (const APlayerState* PS = Pawn->GetPlayerState(); IsValid(PS) && PS->GetPlayerId() > 0)
					{
						CanonicalPlayerId = FString::Printf(TEXT("Player_%d"), PS->GetPlayerId());
					}
					else if (Context.InterlocutorActor.Get() == Actor && !Context.InterlocutorEntityId.IsNone())
					{
						CanonicalPlayerId = Context.InterlocutorEntityId.ToString();
					}
					else
					{
						CanonicalPlayerId = TEXT("Player_Local");
					}

					const bool bIsGenericQuery = QueryStr.Equals(TEXT("Player"), ESearchCase::IgnoreCase)
						|| QueryStr.Equals(TEXT("Player_Local"), ESearchCase::IgnoreCase)
						|| QueryStr.Contains(TEXT("玩家"), ESearchCase::IgnoreCase);
					if (bIsGenericQuery
						|| CanonicalPlayerId.Equals(QueryStr, ESearchCase::IgnoreCase)
						|| Actor->GetName().Equals(QueryStr, ESearchCase::IgnoreCase))
					{
						const bool bInSight = !bEnforceFog
							|| HarnessForLocate->IsTargetWithinSensorySight(CallerActor, Context.CallerNPCId, Actor, Actor->GetActorLocation(), FGameplayTag());
						// EGA v5.0.1 [P2-1]: Apply MaxDist ONLY when in sight so max_distance_cm cannot act as an out-of-sight distance oracle!
						if (bInSight && DistCm > MaxDist) continue;
						TSharedRef<FJsonObject> M = MakeShared<FJsonObject>();
						M->SetStringField(TEXT("entity_id"), CanonicalPlayerId);
						M->SetStringField(TEXT("display_name"), CanonicalPlayerId);
						M->SetStringField(TEXT("kind"), TEXT("Player"));
						M->SetBoolField(TEXT("within_sensory_sight"), bInSight);
						if (bInSight)
						{
							const EEGA_CombatIncapacitationState PlayerIncap = IsValid(HarnessForLocate)
								? HarnessForLocate->ResolveActorIncapacitationState(Actor)
								: EEGA_CombatIncapacitationState::Active;
							M->SetNumberField(TEXT("distance_cm"), FMath::RoundToInt(DistCm));
							M->SetBoolField(TEXT("alive"), PlayerIncap == EEGA_CombatIncapacitationState::Active);
							M->SetStringField(TEXT("incapacitation_state"), IncapStateToStr(PlayerIncap));
							if (bEnforceFog && IsValid(MemorySubForLocate))
							{
								FEGA_PerceivedWorldFact Fact;
								Fact.ObserverNPCId = Context.CallerNPCId;
								Fact.SubjectId = FName(*CanonicalPlayerId);
								Fact.FactKey = FName(TEXT("location_state"));
								Fact.SourceEntityId = Context.CallerNPCId;
								Fact.ObservedValue = FString::Printf(TEXT("%s@direct_sight"), IncapStateToStr(PlayerIncap));
								Fact.ObservedSimHours = NowSimHours;
								Fact.Confidence01 = 1.0f;
								Fact.LastKnownLocation = Actor->GetActorLocation();
								Fact.bHasLastKnownLocation = true;
								MemorySubForLocate->RecordPerceivedWorldFact(Context.CallerNPCId, Fact);
							}
						}
						else
						{
							FEGA_PerceivedWorldFact CachedFact;
							if (IsValid(MemorySubForLocate)
								&& MemorySubForLocate->FindPerceivedWorldFact(Context.CallerNPCId, FName(*CanonicalPlayerId), FName(TEXT("location_state")), CachedFact))
							{
								M->SetStringField(TEXT("last_seen_value"), CachedFact.ObservedValue);
								M->SetNumberField(TEXT("last_seen_hours_ago"), FMath::RoundToDouble(FMath::Max(0.0, NowSimHours - CachedFact.ObservedSimHours) * 10.0) / 10.0);
								M->SetStringField(TEXT("source_entity_id"), CachedFact.SourceEntityId.ToString());
								M->SetNumberField(TEXT("source_confidence"), FMath::RoundToDouble(CachedFact.Confidence01 * 100.0) / 100.0);
							}
							else
							{
								M->SetStringField(TEXT("observed_state_summary"), TEXT("unknown_until_visited_or_asked"));
							}
						}
						TArray<TSharedPtr<FJsonValue>> AliasArr;
						AliasArr.Add(MakeShared<FJsonValueString>(CanonicalPlayerId));
						if (CanonicalPlayerId.Equals(TEXT("Player_Local"), ESearchCase::IgnoreCase))
						{
							AliasArr.Add(MakeShared<FJsonValueString>(TEXT("Player")));
						}
						M->SetArrayField(TEXT("aliases"), AliasArr);
						Matches.Add(MakeShared<FJsonValueObject>(M));
					}
				}
			}
		}

		Root->SetNumberField(TEXT("count"), Matches.Num());
		Root->SetArrayField(TEXT("matches"), Matches);
		return FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(Root));
	}

	return FEGA_ToolExecutionOutcome::MakeError(TEXT("UnknownWorldDiscoveryTool"), ToolName);
}

FEGA_ToolExecutionOutcome UEGA_ToolsetRegistrySubsystem::ExecuteEmbodiedPlanTool(
	const FEGA_ToolCallContext& Context,
	const FString& ToolName,
	const FString& ArgsJson) const
{
	AActor* CallerActor = Context.CallerActor.Get();
	UEGA_AgentComponent* AgentComp = IsValid(CallerActor) ? CallerActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr;
	if (!IsValid(AgentComp))
	{
		return FEGA_ToolExecutionOutcome::MakeError(TEXT("NoAgentComponent"), TEXT("CallerActor has no UEGA_AgentComponent."));
	}

	const TSharedPtr<FJsonObject> Args = EGA_ToolsetInternal::ParseArgsObject(ArgsJson);

	if (ToolName.Equals(TEXT("task_list_active"), ESearchCase::IgnoreCase))
	{
		const TArray<FEGA_AgentTask> Tasks = AgentComp->GetActiveAgentTasks(/*bIncludeTerminal=*/false);
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetBoolField(TEXT("ok"), true);
		Root->SetNumberField(TEXT("count"), Tasks.Num());
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const FEGA_AgentTask& Task : Tasks)
		{
			TSharedRef<FJsonObject> T = MakeShared<FJsonObject>();
			T->SetStringField(TEXT("task_id"), Task.TaskId);
			T->SetStringField(TEXT("title"), Task.Title);
			T->SetStringField(TEXT("principal_entity_id"), Task.PrincipalEntityId);
			T->SetStringField(TEXT("objective"), Task.CurrentObjective);
			T->SetStringField(TEXT("blocked_reason"), Task.BlockedReason);
			T->SetNumberField(TEXT("priority"), Task.Priority01);
			if (!Task.RequestedItemOrTopic.IsEmpty()) T->SetStringField(TEXT("requested_item"), Task.RequestedItemOrTopic);
			if (Task.RequestedQuantity > 0) T->SetNumberField(TEXT("requested_quantity"), Task.RequestedQuantity);
			Arr.Add(MakeShared<FJsonValueObject>(T));
		}
		Root->SetArrayField(TEXT("tasks"), Arr);
		return FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(Root));
	}

	if (ToolName.Equals(TEXT("task_complete_or_abandon"), ESearchCase::IgnoreCase))
	{
		FString TaskIdStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("task_id"));
		if (TaskIdStr.IsEmpty()) TaskIdStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("goal_id"));
		if (TaskIdStr.IsEmpty())
		{
			return FEGA_ToolExecutionOutcome::MakeError(TEXT("MissingTaskId"), TEXT("Parameter 'task_id' is required."));
		}
		const FString StatusStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("status"),
			EGA_ToolsetInternal::GetStringArg(Args, TEXT("action"), TEXT("Completed")));
		const FString Note = EGA_ToolsetInternal::GetStringArg(Args, TEXT("resolution_note"),
			EGA_ToolsetInternal::GetStringArg(Args, TEXT("progress_note")));
		EEGA_AgentTaskStatus TerminalStatus = EEGA_AgentTaskStatus::Completed;
		if (StatusStr.Equals(TEXT("Failed"), ESearchCase::IgnoreCase) || StatusStr.Equals(TEXT("fail"), ESearchCase::IgnoreCase))
		{
			TerminalStatus = EEGA_AgentTaskStatus::Failed;
		}
		else if (StatusStr.Equals(TEXT("Abandoned"), ESearchCase::IgnoreCase) || StatusStr.Equals(TEXT("abandon"), ESearchCase::IgnoreCase))
		{
			TerminalStatus = EEGA_AgentTaskStatus::Abandoned;
		}

		// EGA v5.0.2 [P0-7]: Scan ALL tasks (incl. terminal) so Failed/Abandoned tasks can NEVER be resurrected to Completed!
		{
			const TArray<FEGA_AgentTask> AllTasks = AgentComp->GetActiveAgentTasks(/*bIncludeTerminal=*/true);
			for (const FEGA_AgentTask& ExistingTask : AllTasks)
			{
				if (ExistingTask.TaskId.Equals(TaskIdStr, ESearchCase::IgnoreCase))
				{
					if (ExistingTask.IsTerminal())
					{
						return FEGA_ToolExecutionOutcome::MakeError(
							TEXT("TaskAlreadyTerminal"),
							FString::Printf(TEXT("AgentTask '%s' is already terminal and cannot be modified or resurrected."), *TaskIdStr));
					}
					if (TerminalStatus == EEGA_AgentTaskStatus::Completed
						&& ExistingTask.CompletionPredicate.Kind != EEGA_CompletionPredicateKind::None
						&& !ExistingTask.CompletionPredicate.IsSatisfied())
					{
						return FEGA_ToolExecutionOutcome::MakeError(
							TEXT("UnverifiedObjectivePredicate"),
							FString::Printf(
								TEXT("Task '%s' objective predicate not yet satisfied (%d/%d). Execute the real world action to emit a receipt, or report/abandon instead."),
								*TaskIdStr,
								ExistingTask.CompletionPredicate.FulfilledQuantity,
								FMath::Max(1, ExistingTask.CompletionPredicate.RequiredQuantity)));
					}
					break;
				}
			}
		}

		const bool bUpdated = AgentComp->CompleteOrAbandonAgentTask(TaskIdStr, TerminalStatus, Note);
		if (!bUpdated)
		{
			return FEGA_ToolExecutionOutcome::MakeError(TEXT("TaskNotFound"), FString::Printf(TEXT("AgentTask '%s' not found."), *TaskIdStr));
		}
		TSharedRef<FJsonObject> ResObj = MakeShared<FJsonObject>();
		ResObj->SetBoolField(TEXT("ok"), true);
		ResObj->SetStringField(TEXT("task_id"), TaskIdStr);
		ResObj->SetStringField(TEXT("status"), StatusStr);
		ResObj->SetBoolField(TEXT("has_open_tasks"), AgentComp->HasOpenAgentTasks());
		return FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(ResObj));
	}

	if (ToolName.Equals(TEXT("task_create_or_update"), ESearchCase::IgnoreCase)
		|| ToolName.Equals(TEXT("manage_active_goal"), ESearchCase::IgnoreCase))
	{
		FString TaskIdStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("task_id"));
		if (TaskIdStr.IsEmpty()) TaskIdStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("goal_id"));
		if (TaskIdStr.IsEmpty())
		{
			return FEGA_ToolExecutionOutcome::MakeError(TEXT("MissingTaskId"), TEXT("Parameter 'task_id' (or 'goal_id') is required."));
		}

		const FString ActionStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("action"), TEXT("create_or_update")).ToLower();
		const FString NoteStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("blocked_reason"),
			EGA_ToolsetInternal::GetStringArg(Args, TEXT("progress_note"),
				EGA_ToolsetInternal::GetStringArg(Args, TEXT("resolution_note"))));

		if (ActionStr == TEXT("complete") || ActionStr == TEXT("fail") || ActionStr == TEXT("abandon"))
		{
			const EEGA_AgentTaskStatus TerminalStatus = (ActionStr == TEXT("fail"))
				? EEGA_AgentTaskStatus::Failed
				: (ActionStr == TEXT("abandon") ? EEGA_AgentTaskStatus::Abandoned : EEGA_AgentTaskStatus::Completed);
			const TArray<FEGA_AgentTask> AllTasks = AgentComp->GetActiveAgentTasks(/*bIncludeTerminal=*/true);
			for (const FEGA_AgentTask& ExistingTask : AllTasks)
			{
				if (ExistingTask.TaskId.Equals(TaskIdStr, ESearchCase::IgnoreCase))
				{
					if (ExistingTask.IsTerminal())
					{
						return FEGA_ToolExecutionOutcome::MakeError(
							TEXT("TaskAlreadyTerminal"),
							FString::Printf(TEXT("AgentTask '%s' is already terminal and cannot be resurrected."), *TaskIdStr));
					}
					if (TerminalStatus == EEGA_AgentTaskStatus::Completed
						&& ExistingTask.CompletionPredicate.Kind != EEGA_CompletionPredicateKind::None
						&& !ExistingTask.CompletionPredicate.IsSatisfied())
					{
						return FEGA_ToolExecutionOutcome::MakeError(
							TEXT("UnverifiedObjectivePredicate"),
							FString::Printf(
								TEXT("Task '%s' objective predicate not yet satisfied (%d/%d). Execute the real world action first."),
								*TaskIdStr,
								ExistingTask.CompletionPredicate.FulfilledQuantity,
								FMath::Max(1, ExistingTask.CompletionPredicate.RequiredQuantity)));
					}
					break;
				}
			}
			const bool bUpdated = AgentComp->CompleteOrAbandonAgentTask(TaskIdStr, TerminalStatus, NoteStr);
			if (!bUpdated)
			{
				return FEGA_ToolExecutionOutcome::MakeError(TEXT("TaskNotFound"), FString::Printf(TEXT("AgentTask '%s' not found."), *TaskIdStr));
			}
			TSharedRef<FJsonObject> ResObj = MakeShared<FJsonObject>();
			ResObj->SetBoolField(TEXT("ok"), true);
			ResObj->SetStringField(TEXT("task_id"), TaskIdStr);
			ResObj->SetStringField(TEXT("goal_id"), TaskIdStr);
			ResObj->SetStringField(TEXT("status"), ActionStr == TEXT("fail") ? TEXT("Failed") : (ActionStr == TEXT("abandon") ? TEXT("Abandoned") : TEXT("Completed")));
			ResObj->SetBoolField(TEXT("has_open_tasks"), AgentComp->HasOpenAgentTasks());
			ResObj->SetBoolField(TEXT("has_open_goals"), AgentComp->HasActiveOpenGoals());
			return FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(ResObj));
		}

		FEGA_AgentTask Task;
		Task.TaskId = TaskIdStr;
		const bool bUpdatingExisting = AgentComp->ActiveAgentTasks.ContainsByPredicate([&TaskIdStr](const FEGA_AgentTask& Existing)
		{
			return Existing.TaskId.Equals(TaskIdStr, ESearchCase::IgnoreCase);
		});
		const FString PrincipalStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("principal_entity_id"));
		if (!PrincipalStr.IsEmpty())
		{
			Task.PrincipalEntityId = PrincipalStr;
		}
		else if (!bUpdatingExisting)
		{
			Task.PrincipalEntityId = !Context.InterlocutorEntityId.IsNone()
				? Context.InterlocutorEntityId.ToString()
				: Context.CallerNPCId.ToString();
		}
		Task.Origin = Task.PrincipalEntityId.StartsWith(TEXT("Player"), ESearchCase::IgnoreCase)
			? EEGA_AgentTaskOrigin::PlayerCommission
			: (!Task.PrincipalEntityId.IsEmpty() && !Task.PrincipalEntityId.Equals(Context.CallerNPCId.ToString(), ESearchCase::IgnoreCase)
				? EEGA_AgentTaskOrigin::NPCCommission
				: EEGA_AgentTaskOrigin::SelfMotivated);

		Task.CurrentObjective = EGA_ToolsetInternal::GetStringArg(Args, TEXT("objective"),
			EGA_ToolsetInternal::GetStringArg(Args, TEXT("objective_summary")));
		Task.Title = EGA_ToolsetInternal::GetStringArg(Args, TEXT("title"),
			!Task.CurrentObjective.IsEmpty() ? Task.CurrentObjective.Left(64) : TaskIdStr);
		Task.Priority01 = FMath::Clamp(EGA_ToolsetInternal::GetFloatArg(Args, TEXT("priority"), 0.8f), 0.0f, 1.0f);
		Task.DeadlineSimTimeHours = static_cast<double>(EGA_ToolsetInternal::GetFloatArg(Args, TEXT("deadline_sim_hours"), -1.0f));
		Task.RequestedItemOrTopic = EGA_ToolsetInternal::GetStringArg(Args, TEXT("requested_item"));
		Task.RequestedQuantity = FMath::Max(0, EGA_ToolsetInternal::GetIntArg(Args, TEXT("requested_quantity"), 0));
		Task.BlockedReason = NoteStr;
		Task.bNotifyPrincipalOnResolution = EGA_ToolsetInternal::GetBoolArg(Args, TEXT("b_notify_principal"), true);

		const FString StatusStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("status"), TEXT("InProgress"));
		if (StatusStr.Equals(TEXT("ReturningToReport"), ESearchCase::IgnoreCase)) Task.Status = EEGA_AgentTaskStatus::ReturningToReport;
		else if (StatusStr.Equals(TEXT("Blocked"), ESearchCase::IgnoreCase)) Task.Status = EEGA_AgentTaskStatus::Blocked;
		else if (StatusStr.Equals(TEXT("AwaitingCheckpoint"), ESearchCase::IgnoreCase)) Task.Status = EEGA_AgentTaskStatus::AwaitingCheckpoint;
		else if (StatusStr.Equals(TEXT("Completed"), ESearchCase::IgnoreCase)) Task.Status = EEGA_AgentTaskStatus::Completed;
		else if (StatusStr.Equals(TEXT("Failed"), ESearchCase::IgnoreCase)) Task.Status = EEGA_AgentTaskStatus::Failed;
		else if (StatusStr.Equals(TEXT("Abandoned"), ESearchCase::IgnoreCase)) Task.Status = EEGA_AgentTaskStatus::Abandoned;
		else Task.Status = EEGA_AgentTaskStatus::InProgress;

		// EGA v5.0.2 [P0-7] + v5.0.1 [P0-1]: Reject resurrecting terminal tasks AND reject `status="Completed"` when an objective predicate is unsatisfied!
		{
			const TArray<FEGA_AgentTask> AllTasks = AgentComp->GetActiveAgentTasks(/*bIncludeTerminal=*/true);
			for (const FEGA_AgentTask& ExistingTask : AllTasks)
			{
				if (!ExistingTask.TaskId.Equals(TaskIdStr, ESearchCase::IgnoreCase)) continue;
				if (ExistingTask.IsTerminal())
				{
					return FEGA_ToolExecutionOutcome::MakeError(
						TEXT("TaskAlreadyTerminal"),
						FString::Printf(TEXT("Task '%s' is already in terminal state and cannot be resurrected or modified."), *TaskIdStr));
				}
				if (Task.Status == EEGA_AgentTaskStatus::Completed
					&& ExistingTask.CompletionPredicate.Kind != EEGA_CompletionPredicateKind::None
					&& !ExistingTask.CompletionPredicate.IsSatisfied())
				{
					return FEGA_ToolExecutionOutcome::MakeError(
						TEXT("UnverifiedObjectivePredicate"),
						FString::Printf(
							TEXT("Task '%s' objective predicate not yet satisfied (%d/%d). Execute the real world action to emit a receipt first."),
							*TaskIdStr,
							ExistingTask.CompletionPredicate.FulfilledQuantity,
							FMath::Max(1, ExistingTask.CompletionPredicate.RequiredQuantity)));
				}
				break;
			}
		}

		const FString TargetStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("target_id"));
		if (!TargetStr.IsEmpty())
		{
			FEGA_TaskSubStep Step;
			Step.StepId = TEXT("step_1");
			Step.Description = !Task.CurrentObjective.IsEmpty() ? Task.CurrentObjective.Left(48) : TargetStr;
			Step.StepKind = (Task.Status == EEGA_AgentTaskStatus::ReturningToReport)
				? EEGA_ActionStepKind::ReportToEntity
				: EEGA_ActionStepKind::MoveTo;
			Step.TargetId = TargetStr;
			Step.Status = Task.IsTerminal() ? EEGA_TaskSubStepStatus::Done : EEGA_TaskSubStepStatus::Active;
			Task.SubSteps.Add(MoveTemp(Step));
		}

		const bool bUpserted = AgentComp->CreateOrUpdateAgentTask(Task, /*bAllowClearPrincipal=*/false);
		TSharedRef<FJsonObject> ResObj = MakeShared<FJsonObject>();
		ResObj->SetBoolField(TEXT("ok"), bUpserted);
		ResObj->SetStringField(TEXT("task_id"), TaskIdStr);
		ResObj->SetStringField(TEXT("goal_id"), TaskIdStr);
		ResObj->SetStringField(TEXT("status"), StatusStr);
		ResObj->SetBoolField(TEXT("has_open_tasks"), AgentComp->HasOpenAgentTasks());
		ResObj->SetBoolField(TEXT("has_open_goals"), AgentComp->HasActiveOpenGoals());
		return bUpserted
			? FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(ResObj))
			: FEGA_ToolExecutionOutcome::MakeError(TEXT("TaskUpsertFailed"), TEXT("Failed to upsert AgentTask."));
	}

	// Direct close-range proactive report (legacy proactively_report_to_entity OR body_execute_action with speech & no explicit MoveTo)
	const bool bIsLegacyProactiveReport = ToolName.Equals(TEXT("proactively_report_to_entity"), ESearchCase::IgnoreCase)
		|| (ToolName.Equals(TEXT("body_execute_action"), ESearchCase::IgnoreCase)
			&& Args.IsValid()
			&& Args->HasField(TEXT("speech"))
			&& Args->HasField(TEXT("target_entity_id"))
			&& !Args->HasField(TEXT("action_kind"))
			&& !Args->HasField(TEXT("primitive_tool")));
	if (bIsLegacyProactiveReport)
	{
		const FString TargetStr = EGA_ToolsetInternal::GetStringArg(Args, TEXT("target_entity_id"),
			EGA_ToolsetInternal::GetStringArg(Args, TEXT("target_id")));
		const FString Speech = EGA_ToolsetInternal::GetStringArg(Args, TEXT("speech"),
			EGA_ToolsetInternal::GetStringArg(Args, TEXT("action_arg")));
		if (TargetStr.IsEmpty() || Speech.IsEmpty())
		{
			return FEGA_ToolExecutionOutcome::MakeError(TEXT("MissingArgs"), TEXT("Parameters 'target_entity_id' and 'speech' are required."));
		}

		UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this);
		if (!IsValid(Harness))
		{
			return FEGA_ToolExecutionOutcome::MakeError(TEXT("HarnessUnavailable"), TEXT("UEGA_HarnessWorldSubsystem unavailable."));
		}

		FString ErrCode;
		FString ErrMsg;
		float DistCm = -1.0f;
		const bool bDelivered = Harness->TriggerProactiveReportToEntity(
			CallerActor,
			FName(*TargetStr),
			Speech,
			ErrCode,
			ErrMsg,
			DistCm);
		if (!bDelivered)
		{
			TSharedRef<FJsonObject> ErrObj = MakeShared<FJsonObject>();
			ErrObj->SetBoolField(TEXT("ok"), false);
			ErrObj->SetStringField(TEXT("error_code"), ErrCode.IsEmpty() ? TEXT("ProactiveReportFailed") : ErrCode);
			ErrObj->SetStringField(TEXT("error_message"), ErrMsg);
			if (DistCm >= 0.0f) ErrObj->SetNumberField(TEXT("distance_cm"), FMath::RoundToInt(DistCm));
			FEGA_ToolExecutionOutcome FailOut;
			FailOut.bSuccess = false;
			FailOut.ErrorCode = ErrCode.IsEmpty() ? TEXT("ProactiveReportFailed") : ErrCode;
			FailOut.ResultJson = EGA_ToolsetInternal::SerializeJsonObjectCompact(ErrObj);
			return FailOut;
		}

		TSharedRef<FJsonObject> OkObj = MakeShared<FJsonObject>();
		OkObj->SetBoolField(TEXT("ok"), true);
		OkObj->SetStringField(TEXT("target_entity_id"), TargetStr);
		OkObj->SetNumberField(TEXT("distance_cm"), FMath::RoundToInt(FMath::Max(0.0f, DistCm)));
		return FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(OkObj));
	}

	if (!ToolName.Equals(TEXT("body_execute_action"), ESearchCase::IgnoreCase)
		&& !ToolName.Equals(TEXT("commit_embodied_plan"), ESearchCase::IgnoreCase))
	{
		return FEGA_ToolExecutionOutcome::MakeError(TEXT("UnknownEmbodiedTool"), ToolName);
	}

	const FString GoalSummary = EGA_ToolsetInternal::GetStringArg(Args, TEXT("goal_summary"), TEXT("Embodied action"));
	const FString Primitive = EGA_ToolsetInternal::GetStringArg(Args, TEXT("action_kind"),
		EGA_ToolsetInternal::GetStringArg(Args, TEXT("primitive_tool"), TEXT("MoveTo")));
	const FString TargetId = EGA_ToolsetInternal::GetStringArg(Args, TEXT("target_id"),
		EGA_ToolsetInternal::GetStringArg(Args, TEXT("target_entity_id")));
	const FString ActionArg = EGA_ToolsetInternal::GetStringArg(Args, TEXT("action_arg"),
		EGA_ToolsetInternal::GetStringArg(Args, TEXT("speech")));
	const FString Gait = EGA_ToolsetInternal::GetStringArg(Args, TEXT("gait"), TEXT("walk"));
	const FString LinkedTaskId = EGA_ToolsetInternal::GetStringArg(Args, TEXT("linked_task_id"));
	const FString LinkedSubStepId = EGA_ToolsetInternal::GetStringArg(Args, TEXT("linked_sub_step_id"));
	const bool bExplicitEndConv = EGA_ToolsetInternal::GetBoolArg(Args, TEXT("b_end_conversation_now"), false);
	if (TargetId.IsEmpty())
	{
		return FEGA_ToolExecutionOutcome::MakeError(TEXT("MissingTargetId"), TEXT("Parameter 'target_id' is required."));
	}

	// Fast-path ReportToEntity when target is already within 450cm and a spoken report is provided
	if (Primitive.Equals(TEXT("ReportToEntity"), ESearchCase::IgnoreCase) && !ActionArg.IsEmpty())
	{
		if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this); IsValid(Harness))
		{
			FString ErrCode;
			FString ErrMsg;
			float DistCm = -1.0f;
			if (Harness->TriggerProactiveReportToEntity(CallerActor, FName(*TargetId), ActionArg, ErrCode, ErrMsg, DistCm))
			{
				if (!LinkedTaskId.IsEmpty()) AgentComp->AdvanceOrFailTaskSubStep(LinkedTaskId, LinkedSubStepId, /*bSucceeded=*/true);
				TSharedRef<FJsonObject> OkObj = MakeShared<FJsonObject>();
				OkObj->SetBoolField(TEXT("ok"), true);
				OkObj->SetStringField(TEXT("action_kind"), TEXT("ReportToEntity"));
				OkObj->SetStringField(TEXT("target_id"), TargetId);
				OkObj->SetNumberField(TEXT("distance_cm"), FMath::RoundToInt(FMath::Max(0.0f, DistCm)));
				return FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(OkObj));
			}
		}
	}

	const bool bDefaultContinue = AgentComp->HasOpenAgentTasks();
	const bool bContinueOnArrival = (Args.IsValid() && Args->HasField(TEXT("b_continue_on_arrival")))
		? EGA_ToolsetInternal::GetBoolArg(Args, TEXT("b_continue_on_arrival"), bDefaultContinue)
		: bDefaultContinue;

	FEGA_QueuedActionPlan CompiledPlan;
	if (Primitive.Equals(TEXT("FollowEntity"), ESearchCase::IgnoreCase)
		|| Primitive.Equals(TEXT("ReportToEntity"), ESearchCase::IgnoreCase))
	{
		CompiledPlan.PlanId = FGuid::NewGuid();
		CompiledPlan.ActionName = FString::Printf(TEXT("%s:%s"), *Primitive, *TargetId);
		CompiledPlan.ItemOrTargetId = FName(*TargetId);
		CompiledPlan.Priority = (Context.BrainMode == EEGA_BrainMode::Interactive)
			? EEGA_ActionPlanPriority::High_MCP_Command
			: EEGA_ActionPlanPriority::Normal_TomorrowGoal;

		FEGA_ActionStep ResolveStep;
		ResolveStep.StepType = EEGA_ActionStepType::ResolveTarget;
		ResolveStep.TargetSelector = EEGA_ActionTargetSelector::NamedActorOrLocation;
		ResolveStep.TargetActorId = FName(*TargetId);
		ResolveStep.SearchRadiusCm = 16000.0f;
		CompiledPlan.Steps.Add(MoveTemp(ResolveStep));

		FEGA_ActionStep ExecStep;
		ExecStep.StepType = Primitive.Equals(TEXT("FollowEntity"), ESearchCase::IgnoreCase)
			? EEGA_ActionStepType::FollowEntity
			: EEGA_ActionStepType::ReportToEntity;
		ExecStep.TargetActorId = FName(*TargetId);
		ExecStep.AcceptableRadiusCm = 220.0f;
		ExecStep.SpokenMessageOrTopic = ActionArg;
		ExecStep.bOverrideMovementGait = !Gait.IsEmpty();
		ExecStep.MovementGait = Gait.Equals(TEXT("run"), ESearchCase::IgnoreCase)
			? EEGA_MovementGait::Run
			: (Gait.Equals(TEXT("sneak"), ESearchCase::IgnoreCase) ? EEGA_MovementGait::Sneak : EEGA_MovementGait::Walk);
		CompiledPlan.Steps.Add(MoveTemp(ExecStep));
	}
	else
	{
		FEGA_AutonomousPlanOutput PlanOut;
		PlanOut.CurrentMotivation = GoalSummary;
		FEGA_AutonomousPlanStepOutput Step;
		Step.PrimitiveTool = Primitive;
		Step.TargetId = TargetId;
		Step.ActionArg = ActionArg;
		Step.Gait = Gait;
		Step.ExpectedDuration = 12.0f;
		PlanOut.PlanSteps.Add(MoveTemp(Step));
		PlanOut.SanitizeInPlace();

		CompiledPlan = UEGA_HarnessWorldSubsystem::CompileAutonomousPlanOutput(PlanOut);
		if (Context.BrainMode == EEGA_BrainMode::Interactive)
		{
			CompiledPlan.Priority = EEGA_ActionPlanPriority::High_MCP_Command;
		}
	}

	CompiledPlan.bContinueReasoningOnArrival = bContinueOnArrival;
	CompiledPlan.LinkedTaskId = LinkedTaskId;
	CompiledPlan.LinkedSubStepId = LinkedSubStepId;
	// EGA v4 outbound departure release: release active dialogue lock immediately when departing during Interactive dialogue!
	const bool bOutboundLocomotion = !Primitive.Equals(TEXT("ObserveOrWait"), ESearchCase::IgnoreCase);
	CompiledPlan.bYieldActiveDialogueOnEnqueue = bExplicitEndConv
		|| (Context.BrainMode == EEGA_BrainMode::Interactive && bOutboundLocomotion);
	if (Args.IsValid() && Args->HasField(TEXT("quantity")))
	{
		CompiledPlan.Quantity = FMath::Max(1, EGA_ToolsetInternal::GetIntArg(Args, TEXT("quantity"), 1));
	}

	const EEGA_NPCPosture CurPosture = AgentComp->GetReplicatedPosture();
	if ((CurPosture == EEGA_NPCPosture::Sitting || CurPosture == EEGA_NPCPosture::Sleeping) && !CompiledPlan.Steps.IsEmpty())
	{
		const FName NewTargetName(*TargetId);
		if (NewTargetName != AgentComp->ReplicatedActiveSmartObjectId)
		{
			AgentComp->ReleaseActiveSmartObjectClaim();
			AgentComp->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
		}
	}

	const bool bEnqueued = AgentComp->EnqueueActionPlan(CompiledPlan, /*bSendStateTreeEvent=*/true);

	TSharedRef<FJsonObject> ResObj = MakeShared<FJsonObject>();
	ResObj->SetBoolField(TEXT("ok"), bEnqueued);
	ResObj->SetStringField(TEXT("action_kind"), Primitive);
	ResObj->SetStringField(TEXT("primitive_tool"), Primitive);
	ResObj->SetStringField(TEXT("target_id"), TargetId);
	ResObj->SetBoolField(TEXT("b_continue_on_arrival"), bContinueOnArrival);
	ResObj->SetBoolField(TEXT("b_yielded_dialogue"), CompiledPlan.bYieldActiveDialogueOnEnqueue);
	ResObj->SetNumberField(TEXT("step_count"), CompiledPlan.Steps.Num());
	return bEnqueued
		? FEGA_ToolExecutionOutcome::MakeSuccess(EGA_ToolsetInternal::SerializeJsonObjectCompact(ResObj), true, EGA_Tags::StateTreeEvent_ActionPlan_Execute)
		: FEGA_ToolExecutionOutcome::MakeError(TEXT("EnqueuePlanFailed"), TEXT("AgentComponent rejected compiled action plan."));
}
