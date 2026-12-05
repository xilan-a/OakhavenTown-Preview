// Copyright Cooker Project. All Rights Reserved.

#include "Components/EGA_SmartObjectAffordanceComponent.h"

#include "AI/EGA_SmartObjectSkillData.h"
#include "Components/EGA_AgentComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SmartObjectComponent.h"
#include "SmartObjectDefinition.h"
#include "SmartObjectSubsystem.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Types/EGA_Tags.h"

namespace EGA_SmartObjectAffordanceInternal
{
	static FName ExtractActionFromArgs(FName FallbackParam, const FString& ExtraArgsJson)
	{
		const FString Trimmed = ExtraArgsJson.TrimStartAndEnd();
		if (!Trimmed.IsEmpty())
		{
			TSharedPtr<FJsonObject> RootObj;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Trimmed);
			if (FJsonSerializer::Deserialize(Reader, RootObj) && RootObj.IsValid())
			{
				FString ActionStr;
				if (RootObj->TryGetStringField(TEXT("action"), ActionStr) && !ActionStr.TrimStartAndEnd().IsEmpty())
				{
					return FName(*ActionStr.TrimStartAndEnd().ToLower());
				}
			}
		}
		return FallbackParam;
	}
}

UEGA_SmartObjectAffordanceComponent::UEGA_SmartObjectAffordanceComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	InteractableTag = EGA_Tags::Interactable_Prop;
}

void UEGA_SmartObjectAffordanceComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UEGA_SmartObjectAffordanceComponent, bIsLocked);
	DOREPLIFETIME(UEGA_SmartObjectAffordanceComponent, bIsOpen);
	DOREPLIFETIME(UEGA_SmartObjectAffordanceComponent, CurrentOccupantId);
	DOREPLIFETIME(UEGA_SmartObjectAffordanceComponent, ReplicatedStockCount);
	DOREPLIFETIME(UEGA_SmartObjectAffordanceComponent, ReplicatedMaxStockCount);
	DOREPLIFETIME(UEGA_SmartObjectAffordanceComponent, bShopPermanentlyClosed);
}

void UEGA_SmartObjectAffordanceComponent::BeginPlay()
{
	Super::BeginPlay();

	if (bAutoRegisterSmartObjectOnBeginPlay)
	{
		EnsureRuntimeSmartObjectRegistered();
	}
}

void UEGA_SmartObjectAffordanceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		ForceReleaseCurrentOccupant();
	}

	Super::EndPlay(EndPlayReason);
}

USmartObjectComponent* UEGA_SmartObjectAffordanceComponent::FindOwnerSmartObjectComponent() const
{
	const AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return nullptr;
	return OwnerActor->FindComponentByClass<USmartObjectComponent>();
}

FName UEGA_SmartObjectAffordanceComponent::ResolveActorLogicalId(const AActor* Actor) const
{
	if (!IsValid(Actor)) return NAME_None;
	if (const UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>())
	{
		const FName EffectiveId = AgentComp->ResolveEffectiveNPCId();
		if (!EffectiveId.IsNone()) return EffectiveId;
	}
	return Actor->GetFName();
}

FTransform UEGA_SmartObjectAffordanceComponent::ComputeFallbackSlotWorldTransform() const
{
	const AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return FTransform::Identity;

	const FTransform OwnerTransform = OwnerActor->GetActorTransform();
	const FTransform LocalSlotTransform(SlotApproachRotation, SlotApproachOffset);
	return LocalSlotTransform * OwnerTransform;
}

bool UEGA_SmartObjectAffordanceComponent::EnsureRuntimeSmartObjectRegistered()
{
	USmartObjectComponent* SOComp = FindOwnerSmartObjectComponent();
	if (!IsValid(SOComp)) return false;

	if (!IsValid(SOComp->GetDefinition()))
	{
		if (!IsValid(RuntimeGeneratedDefinition))
		{
			RuntimeGeneratedDefinition = NewObject<USmartObjectDefinition>(this, NAME_None, RF_Transient);
			FGameplayTagContainer ActivityTags;
			if (InteractableTag.IsValid()) ActivityTags.AddTag(InteractableTag);
			RuntimeGeneratedDefinition->SetActivityTags(ActivityTags);

			FSmartObjectSlotDefinition& SlotDef = RuntimeGeneratedDefinition->DebugAddSlot();
			SlotDef.Offset = FVector3f(SlotApproachOffset);
			SlotDef.Rotation = FRotator3f(SlotApproachRotation);
			SlotDef.bEnabled = true;
			SlotDef.ActivityTags = ActivityTags;

			UEGA_SmartObjectBehaviorDefinition* BehaviorDef = NewObject<UEGA_SmartObjectBehaviorDefinition>(
				RuntimeGeneratedDefinition,
				NAME_None,
				RF_Transient);
			SlotDef.BehaviorDefinitions.Add(BehaviorDef);

			if (!StationProgressiveSkills.IsEmpty() || StationLocationTag.IsValid())
			{
				FEGA_SmartObjectSkillDefinitionData SkillData;
				SkillData.ProgressiveSkills = StationProgressiveSkills;
				SkillData.StationLocationTag = StationLocationTag;
				SlotDef.DefinitionData.Add(SkillData.ToDefinitionDataProxy());
			}
		}

		SOComp->SetDefinition(RuntimeGeneratedDefinition);
	}

	UWorld* World = GetWorld();
	USmartObjectSubsystem* SOSubsystem = IsValid(World) ? USmartObjectSubsystem::GetCurrent(World) : nullptr;
	if (!IsValid(SOSubsystem)) return false;

	if (!SOComp->GetRegisteredHandle().IsValid())
	{
		return SOSubsystem->RegisterSmartObject(SOComp);
	}
	return true;
}

bool UEGA_SmartObjectAffordanceComponent::DoesActorHaveRequiredProfession(const AActor* RequestingActor) const
{
	if (RequiredKnowledgeTags.IsEmpty()) return true;
	if (!IsValid(RequestingActor)) return false;

	const UEGA_AgentComponent* AgentComp = RequestingActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp)) return false;

	FGameplayTagContainer EffectiveKnowledge = AgentComp->AuthorizedKnowledgeTags;
	if (IsValid(AgentComp->CharacterCard))
	{
		EffectiveKnowledge.AppendTags(AgentComp->CharacterCard->KnowledgePermissionTags);
	}

	return EffectiveKnowledge.HasAll(RequiredKnowledgeTags);
}

bool UEGA_SmartObjectAffordanceComponent::HasActiveStandingAuthorizationForActor(
	const AActor* RequestingActor,
	FName RequestedAction) const
{
	if (!IsValid(RequestingActor)) return false;
	const UWorld* World = GetWorld();
	const UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World);
	if (!IsValid(Harness)) return false;

	FName EffectiveOwner = OwnerEntityId;
	if (EffectiveOwner.IsNone())
	{
		if (const IEGA_ParameterizedStationPort* StationPort = FindParameterizedStationPort())
		{
			EffectiveOwner = StationPort->GetStationOwnerEntityId();
		}
	}

	const FName StationId = GetInteractablePortId();
	const FName EffectiveVerb = RequestedAction.IsNone() ? FName(TEXT("use")) : RequestedAction;
	const double NowSimHours = Harness->GetCurrentAuthoritativeSimTimeHours();

	// Resolve logical ID for both NPCs (`UEGA_AgentComponent`) and Player pawns (`Player_<PlayerId>` / `Player_Local`).
	FName ActorEntityId = NAME_None;
	if (const UEGA_AgentComponent* AgentComp = RequestingActor->FindComponentByClass<UEGA_AgentComponent>())
	{
		ActorEntityId = AgentComp->ResolveEffectiveNPCId();
	}
	else if (const APawn* Pawn = Cast<APawn>(RequestingActor); IsValid(Pawn) && Pawn->IsPlayerControlled())
	{
		if (const APlayerState* PS = Pawn->GetPlayerState(); IsValid(PS) && PS->GetPlayerId() > 0)
		{
			ActorEntityId = FName(*FString::Printf(TEXT("Player_%d"), PS->GetPlayerId()));
		}
		else
		{
			ActorEntityId = FName(TEXT("Player_Local"));
		}
	}
	if (ActorEntityId.IsNone()) ActorEntityId = ResolveActorLogicalId(RequestingActor);
	if (ActorEntityId.IsNone()) return false;

	if (Harness->HasActiveStandingAuthorization(
		ActorEntityId,
		EffectiveOwner,
		StationId,
		EffectiveVerb,
		NowSimHours))
	{
		return true;
	}

	// If RequestedAction is a recipe ID (e.g. `craft_iron_dagger`) or station action other than a trade verb,
	// resolve the recipe's RequiredVerb (if declared on IEGA_ParameterizedStationPort) or fall back to `"use"`
	// so slot claim passes and `ExecuteStationRecipeAuthoritative` enforces the exact recipe rules!
	const FString VerbStr = EffectiveVerb.ToString();
	const bool bIsTradeVerb = VerbStr.Equals(TEXT("trade"), ESearchCase::IgnoreCase)
		|| VerbStr.Equals(TEXT("barter"), ESearchCase::IgnoreCase)
		|| VerbStr.Equals(TEXT("transfer"), ESearchCase::IgnoreCase)
		|| VerbStr.Equals(TEXT("exchange"), ESearchCase::IgnoreCase);
	if (!bIsTradeVerb && !VerbStr.Equals(TEXT("use"), ESearchCase::IgnoreCase))
	{
		if (const IEGA_ParameterizedStationPort* StationPort = FindParameterizedStationPort())
		{
			TArray<FEGA_StationRecipeSpec> Recipes;
			StationPort->GetStationRecipes(Recipes);
			for (const FEGA_StationRecipeSpec& Spec : Recipes)
			{
				if (Spec.RecipeId == EffectiveVerb && !Spec.RequiredVerb.IsNone())
				{
					if (Harness->HasActiveStandingAuthorization(ActorEntityId, EffectiveOwner, StationId, Spec.RequiredVerb, NowSimHours))
					{
						return true;
					}
					break;
				}
			}
		}
		return Harness->HasActiveStandingAuthorization(
			ActorEntityId,
			EffectiveOwner,
			StationId,
			FName(TEXT("use")),
			NowSimHours);
	}
	return false;
}

bool UEGA_SmartObjectAffordanceComponent::CanActorUseSmartObject(
	const AActor* RequestingActor,
	FName RequestedAction,
	FString& OutBlockedReason) const
{
	OutBlockedReason.Reset();

	if (bShopPermanentlyClosed)
	{
		OutBlockedReason = TEXT("ShopPermanentlyClosed");
		return false;
	}

	if (!DoesActorHaveRequiredProfession(RequestingActor) && !HasActiveStandingAuthorizationForActor(RequestingActor, RequestedAction))
	{
		OutBlockedReason = TEXT("Unauthorized_Profession_SmartObject");
		return false;
	}

	const FString ActionLower = RequestedAction.ToString().TrimStartAndEnd().ToLower();
	const bool bIsConsumeAction = (ActionLower == TEXT("use")
		|| ActionLower == TEXT("eat")
		|| ActionLower == TEXT("buy")
		|| ActionLower == TEXT("pickup"));
	const bool bIsStockTrackedFoodOrShop = (InteractableTag == EGA_Tags::Interactable_FoodPickup
		|| InteractableTag == EGA_Tags::Interactable_MarketStall
		|| InteractableTag == EGA_Tags::Interactable_DiningTable);
	if (IsDepletedStock() && bIsConsumeAction && bIsStockTrackedFoodOrShop)
	{
		OutBlockedReason = TEXT("已售罄/空盘");
		return false;
	}

	if (bIsLocked && ActionLower != TEXT("close") && ActionLower != TEXT("unlock"))
	{
		OutBlockedReason = TEXT("SmartObject_Door_Locked");
		return false;
	}

	if (bRequireSmartObjectSlotClaim)
	{
		if (CurrentOccupantActor.IsValid() && CurrentOccupantActor.Get() != RequestingActor)
		{
			OutBlockedReason = TEXT("SmartObject_Slot_Occupied");
			return false;
		}

		const USmartObjectComponent* SOComp = FindOwnerSmartObjectComponent();
		const UWorld* World = GetWorld();
		const USmartObjectSubsystem* SOSubsystem = IsValid(World) ? USmartObjectSubsystem::GetCurrent(World) : nullptr;
		if (IsValid(SOSubsystem) && IsValid(SOComp) && SOComp->GetRegisteredHandle().IsValid())
		{
			if (!CurrentOccupantActor.IsValid() || CurrentOccupantActor.Get() != RequestingActor)
			{
				TArray<FSmartObjectSlotHandle> Slots;
				SOSubsystem->GetAllSlots(SOComp->GetRegisteredHandle(), Slots);
				bool bAnyClaimable = false;
				for (const FSmartObjectSlotHandle& SlotHandle : Slots)
				{
					if (SOSubsystem->CanBeClaimed(SlotHandle, ESmartObjectClaimPriority::Normal))
					{
						bAnyClaimable = true;
						break;
					}
				}
				if (!Slots.IsEmpty() && !bAnyClaimable)
				{
					OutBlockedReason = TEXT("SmartObject_Slot_Occupied");
					return false;
				}
			}
		}
	}

	return true;
}

bool UEGA_SmartObjectAffordanceComponent::TryClaimAndOccupySlot(
	AActor* UserActor,
	FName RequestedAction,
	FSmartObjectClaimHandle& OutClaimHandle,
	FTransform& OutSlotTransform,
	FString& OutFailureReason)
{
	OutClaimHandle.Invalidate();
	OutSlotTransform = ComputeFallbackSlotWorldTransform();
	OutFailureReason.Reset();

	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority())
	{
		OutFailureReason = TEXT("NoAuthority");
		return false;
	}

	if (!IsValid(UserActor))
	{
		OutFailureReason = TEXT("Invalid_User_Actor");
		return false;
	}

	EnsureRuntimeSmartObjectRegistered();

	if (!CanActorUseSmartObject(UserActor, RequestedAction, OutFailureReason))
	{
		return false;
	}

	if (!bRequireSmartObjectSlotClaim)
	{
		const bool bHasOpenCloseState = (InteractableTag == EGA_Tags::Interactable_Door
			|| InteractableTag == EGA_Tags::Interactable_CellarDoor
			|| InteractableTag == EGA_Tags::Interactable_Chest
			|| SupportedActions.Contains(FName(TEXT("open")))
			|| SupportedActions.Contains(FName(TEXT("close"))));
		const FString ActionLower = RequestedAction.ToString().TrimStartAndEnd().ToLower();
		if (ActionLower == TEXT("open"))
		{
			SetOpenAuthoritative(true);
		}
		else if (ActionLower == TEXT("close"))
		{
			SetOpenAuthoritative(false);
		}
		else if (ActionLower == TEXT("lock"))
		{
			SetOpenAuthoritative(false);
			SetLockedAuthoritative(true);
		}
		else if (ActionLower == TEXT("unlock"))
		{
			SetLockedAuthoritative(false);
		}
		else if (bHasOpenCloseState)
		{
			SetOpenAuthoritative(!bIsOpen);
		}
		return true;
	}

	// Idempotent re-entry if this exact actor already occupies the slot.
	if (CurrentOccupantActor.Get() == UserActor)
	{
		OutClaimHandle = ActiveClaimHandle;
		if (USmartObjectSubsystem* SOSubsystem = IsValid(GetWorld()) ? USmartObjectSubsystem::GetCurrent(GetWorld()) : nullptr;
			IsValid(SOSubsystem) && ActiveClaimHandle.IsValid())
		{
			SOSubsystem->GetSlotTransform(ActiveClaimHandle, OutSlotTransform);
		}
		return true;
	}

	USmartObjectComponent* SOComp = FindOwnerSmartObjectComponent();
	USmartObjectSubsystem* SOSubsystem = IsValid(GetWorld()) ? USmartObjectSubsystem::GetCurrent(GetWorld()) : nullptr;
	if (IsValid(SOSubsystem) && IsValid(SOComp) && SOComp->GetRegisteredHandle().IsValid())
	{
		TArray<FSmartObjectSlotHandle> Slots;
		SOSubsystem->GetAllSlots(SOComp->GetRegisteredHandle(), Slots);

		FSmartObjectSlotHandle ClaimableSlot;
		for (const FSmartObjectSlotHandle& SlotHandle : Slots)
		{
			if (SOSubsystem->CanBeClaimed(SlotHandle, ESmartObjectClaimPriority::Normal))
			{
				ClaimableSlot = SlotHandle;
				break;
			}
		}

		if (!ClaimableSlot.IsValid())
		{
			OutFailureReason = TEXT("SmartObject_Slot_Occupied");
			return false;
		}

		const FSmartObjectClaimHandle ClaimHandle = SOSubsystem->MarkSlotAsClaimed(
			ClaimableSlot,
			ESmartObjectClaimPriority::Normal,
			FConstStructView::Make(FSmartObjectActorUserData(UserActor)));

		if (!ClaimHandle.IsValid())
		{
			OutFailureReason = TEXT("SmartObject_Claim_Failed");
			return false;
		}

		const UEGA_SmartObjectBehaviorDefinition* BehaviorDef =
			SOSubsystem->MarkSlotAsOccupied<UEGA_SmartObjectBehaviorDefinition>(ClaimHandle);
		if (!BehaviorDef)
		{
			SOSubsystem->MarkSlotAsFree(ClaimHandle);
			OutFailureReason = TEXT("SmartObject_Occupy_Failed");
			return false;
		}

		SOSubsystem->GetSlotTransform(ClaimHandle, OutSlotTransform);
		ActiveClaimHandle = ClaimHandle;
		OutClaimHandle = ClaimHandle;
	}

	CurrentOccupantActor = UserActor;
	CurrentOccupantId = ResolveActorLogicalId(UserActor);
	OnAffordanceStateChanged.Broadcast();
	return true;
}

bool UEGA_SmartObjectAffordanceComponent::ReleaseClaimedSlot(
	AActor* UserActor,
	FSmartObjectClaimHandle& InOutClaimHandle)
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return false;

	if (IsValid(UserActor) && CurrentOccupantActor.IsValid() && CurrentOccupantActor.Get() != UserActor)
	{
		return false;
	}

	FSmartObjectClaimHandle HandleToFree = InOutClaimHandle.IsValid() ? InOutClaimHandle : ActiveClaimHandle;
	bool bReleasedAny = false;
	if (HandleToFree.IsValid())
	{
		if (USmartObjectSubsystem* SOSubsystem = IsValid(GetWorld()) ? USmartObjectSubsystem::GetCurrent(GetWorld()) : nullptr)
		{
			bReleasedAny = SOSubsystem->MarkSlotAsFree(HandleToFree);
		}
	}

	const bool bHadOccupant = CurrentOccupantActor.IsValid() || !CurrentOccupantId.IsNone() || ActiveClaimHandle.IsValid();
	ActiveClaimHandle.Invalidate();
	InOutClaimHandle.Invalidate();
	CurrentOccupantActor.Reset();
	CurrentOccupantId = NAME_None;

	if (bHadOccupant || bReleasedAny)
	{
		OnAffordanceStateChanged.Broadcast();
		return true;
	}
	return false;
}

bool UEGA_SmartObjectAffordanceComponent::ForceReleaseCurrentOccupant()
{
	FSmartObjectClaimHandle LocalHandle = ActiveClaimHandle;
	return ReleaseClaimedSlot(/*UserActor=*/nullptr, LocalHandle);
}

void UEGA_SmartObjectAffordanceComponent::SetLockedAuthoritative(bool bNewLocked)
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return;
	if (bIsLocked == bNewLocked) return;

	bIsLocked = bNewLocked;
	if (bIsLocked)
	{
		bIsOpen = false;
	}
	OnAffordanceStateChanged.Broadcast();
}

void UEGA_SmartObjectAffordanceComponent::SetOpenAuthoritative(bool bNewOpen)
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return;
	if (bIsLocked && bNewOpen) return;
	if (bIsOpen == bNewOpen) return;

	bIsOpen = bNewOpen;
	OnAffordanceStateChanged.Broadcast();
}

void UEGA_SmartObjectAffordanceComponent::SetTrackedStockAuthoritative(int32 NewStockCount, int32 NewMaxStockCount)
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return;

	const int32 ClampedMax = FMath::Max(0, NewMaxStockCount);
	const int32 ClampedStock = (ClampedMax > 0) ? FMath::Clamp(NewStockCount, 0, ClampedMax) : -1;
	if (ReplicatedStockCount == ClampedStock && ReplicatedMaxStockCount == ClampedMax) return;

	ReplicatedStockCount = ClampedStock;
	ReplicatedMaxStockCount = ClampedMax;
	OwnerActor->ForceNetUpdate();
	OnAffordanceStateChanged.Broadcast();
}

void UEGA_SmartObjectAffordanceComponent::SetShopClosedAuthoritative(bool bNewClosed)
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return;
	if (bShopPermanentlyClosed == bNewClosed) return;

	bShopPermanentlyClosed = bNewClosed;
	OwnerActor->ForceNetUpdate();
	OnAffordanceStateChanged.Broadcast();
}

FString UEGA_SmartObjectAffordanceComponent::DescribeAffordanceForPrompt(
	const AActor* ObserverActor,
	float DistanceCm) const
{
	const FName ResolvedId = GetInteractablePortId();
	const FString Label = !DisplayName.IsEmpty() ? DisplayName.ToString() : ResolvedId.ToString();

	TArray<FString> ActionStrings;
	for (const FName Action : SupportedActions)
	{
		if (!Action.IsNone()) ActionStrings.Add(Action.ToString());
	}
	if (ActionStrings.IsEmpty()) ActionStrings.Add(TEXT("use"));

	FString StatusStr;
	if (!DoesActorHaveRequiredProfession(ObserverActor))
	{
		const FString ProfLabel = !RestrictedProfessionLabel.IsEmpty()
			? RestrictedProfessionLabel.ToString()
			: RequiredKnowledgeTags.ToStringSimple();
		StatusStr = FString::Printf(TEXT("专职受限(需%s资质)-你无权操作"), *ProfLabel);
	}
	else if (bRequireSmartObjectSlotClaim)
	{
		if (IsOccupied())
		{
			const bool bOccupiedBySelf = IsValid(ObserverActor) && CurrentOccupantActor.Get() == ObserverActor;
			StatusStr = bOccupiedBySelf
				? TEXT("你正在使用中")
				: FString::Printf(TEXT("已被占用:%s"), *CurrentOccupantId.ToString());
		}
		else if (!RequiredKnowledgeTags.IsEmpty())
		{
			StatusStr = TEXT("空闲,专职权限已认证");
		}
		else
		{
			StatusStr = TEXT("空闲");
		}
	}
	else
	{
		const bool bHasOpenCloseState = (InteractableTag == EGA_Tags::Interactable_Door
			|| InteractableTag == EGA_Tags::Interactable_CellarDoor
			|| InteractableTag == EGA_Tags::Interactable_Chest
			|| SupportedActions.Contains(FName(TEXT("open")))
			|| SupportedActions.Contains(FName(TEXT("close"))));
		if (bHasOpenCloseState)
		{
			// Do NOT omnisciently leak internal deadbolt `bIsLocked` state to distant NPCs;
			// a locked closed door looks visually closed until an NPC physically tries the handle
			// and hits `SmartObject_Door_Locked` -> `@Depth 0 ActionFailure`.
			StatusStr = bIsOpen ? TEXT("已开启") : TEXT("已关闭");
		}
		else
		{
			StatusStr = TEXT("可用");
		}
	}

	FString StockSuffix;
	if (bShopPermanentlyClosed)
	{
		StockSuffix = TEXT(" [停业/店主已故]");
	}
	else if (IsDepletedStock())
	{
		StockSuffix = TEXT(" [已售罄/空盘]");
	}
	else if (ReplicatedMaxStockCount > 0)
	{
		StockSuffix = FString::Printf(TEXT(" [余量:%d/%d]"), ReplicatedStockCount, ReplicatedMaxStockCount);
	}

	return FString::Printf(
		TEXT("%s (%s, %.1fm): actions=[%s], status=[%s]%s"),
		*ResolvedId.ToString(),
		*Label,
		FMath::Max(0.0f, DistanceCm) / 100.0f,
		*FString::Join(ActionStrings, TEXT(",")),
		*StatusStr,
		*StockSuffix);
}

bool UEGA_SmartObjectAffordanceComponent::BuildDynamicStationToolset(FEGA_RegisteredToolset& OutToolset) const
{
	if (!HasDynamicStationToolset()) return false;

	OutToolset = FEGA_RegisteredToolset();
	OutToolset.ToolsetName = StationToolsetId;
	OutToolset.Tier = EEGA_ToolsetTier::Tier3_SmartObjectStation;
	OutToolset.bIsTransientStationToolset = true;
	OutToolset.DisplaySummary = !StationToolsetSummary.IsEmpty()
		? StationToolsetSummary
		: FString::Printf(TEXT("Station tools for %s."), *GetInteractablePortId().ToString());
	OutToolset.bAlwaysExpanded = false;
	OutToolset.bAutoExpandInInteractive = true;
	OutToolset.bAutoExpandInAutonomous = true;
	OutToolset.bAllowedInInteractive = true;
	OutToolset.bAllowedInAutonomous = true;

	for (FEGA_ToolSchema Tool : StationTools)
	{
		if (Tool.ToolName.IsEmpty()) continue;
		Tool.ToolsetName = StationToolsetId;
		OutToolset.Tools.Add(MoveTemp(Tool));
	}
	if (OutToolset.Tools.IsEmpty()) return false;

	auto HasStationStandingAuth = [](const UEGA_SmartObjectAffordanceComponent* Comp, const FEGA_ToolCallContext& Ctx) -> bool
	{
		if (!IsValid(Comp)) return false;
		if (Comp->HasActiveStandingAuthorizationForActor(Ctx.CallerActor.Get(), FName(TEXT("use")))) return true;
		if (Ctx.CallerNPCId.IsNone()) return false;
		const UWorld* World = Ctx.World.IsValid() ? Ctx.World.Get() : Comp->GetWorld();
		const UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World);
		if (!IsValid(Harness)) return false;
		FName EffectiveOwner = Comp->OwnerEntityId;
		if (EffectiveOwner.IsNone())
		{
			if (const IEGA_ParameterizedStationPort* StationPort = Comp->FindParameterizedStationPort())
			{
				EffectiveOwner = StationPort->GetStationOwnerEntityId();
			}
		}
		return Harness->HasActiveStandingAuthorization(
			Ctx.CallerNPCId,
			EffectiveOwner,
			Comp->GetInteractablePortId(),
			FName(TEXT("use")),
			Harness->GetCurrentAuthoritativeSimTimeHours());
	};

	const TWeakObjectPtr<const UEGA_SmartObjectAffordanceComponent> WeakConstSelf(this);
	OutToolset.PermissionCheckFunc = [WeakConstSelf, HasStationStandingAuth](const FEGA_ToolCallContext& Ctx, FString& OutDenyReason) -> bool
	{
		const UEGA_SmartObjectAffordanceComponent* Self = WeakConstSelf.Get();
		if (!IsValid(Self))
		{
			OutDenyReason = TEXT("StationUnavailable");
			return false;
		}
		if (!Self->DoesActorHaveRequiredProfession(Ctx.CallerActor.Get()) && !HasStationStandingAuth(Self, Ctx))
		{
			OutDenyReason = TEXT("UnauthorizedProfessionForStation");
			return false;
		}
		return true;
	};

	const TWeakObjectPtr<UEGA_SmartObjectAffordanceComponent> WeakMutableSelf(const_cast<UEGA_SmartObjectAffordanceComponent*>(this));
	OutToolset.ExecuteToolFunc = [WeakMutableSelf, HasStationStandingAuth](const FEGA_ToolCallContext& Ctx, const FString& ToolName, const FString& ArgsJson) -> FEGA_ToolExecutionOutcome
	{
		UEGA_SmartObjectAffordanceComponent* Self = WeakMutableSelf.Get();
		if (!IsValid(Self))
		{
			return FEGA_ToolExecutionOutcome::MakeError(TEXT("StationUnavailable"), TEXT("SmartObject station no longer exists."));
		}
		if (!Self->DoesActorHaveRequiredProfession(Ctx.CallerActor.Get()) && !HasStationStandingAuth(Self, Ctx))
		{
			return FEGA_ToolExecutionOutcome::MakeError(TEXT("UnauthorizedProfessionForStation"), TEXT("Caller lacks required station profession tags."));
		}

		FEGA_ToolExecutionOutcome Outcome;
		Outcome.bSuccess = false;
		Outcome.ErrorCode = TEXT("StationToolUnhandled");
		if (Self->OnStationToolInvokedNative.IsBound())
		{
			Self->OnStationToolInvokedNative.Broadcast(Ctx.CallerActor.Get(), Self, ToolName, ArgsJson, Outcome);
			if (Outcome.bSuccess || Outcome.ErrorCode != TEXT("StationToolUnhandled"))
			{
				return Outcome;
			}
		}

		// Clean default acknowledgement for declarative Tier-3 station tools without a custom host callback.
		return FEGA_ToolExecutionOutcome::MakeSuccess(FString::Printf(
			TEXT("{\"ok\":true,\"station_id\":\"%s\",\"tool\":\"%s\"}"),
			*Self->GetInteractablePortId().ToString(),
			*ToolName));
	};

	return true;
}

IEGA_ParameterizedStationPort* UEGA_SmartObjectAffordanceComponent::FindParameterizedStationPort() const
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return nullptr;

	if (IEGA_ParameterizedStationPort* ActorPort = Cast<IEGA_ParameterizedStationPort>(OwnerActor))
	{
		return ActorPort;
	}
	TInlineComponentArray<UActorComponent*> Comps;
	OwnerActor->GetComponents(Comps);
	for (UActorComponent* Comp : Comps)
	{
		if (!IsValid(Comp)) continue;
		if (IEGA_ParameterizedStationPort* CompPort = Cast<IEGA_ParameterizedStationPort>(Comp))
		{
			return CompPort;
		}
	}
	return nullptr;
}

FName UEGA_SmartObjectAffordanceComponent::GetInteractablePortId() const
{
	if (!ObjectId.IsNone()) return ObjectId;
	if (const AActor* OwnerActor = GetOwner()) return OwnerActor->GetFName();
	return GetFName();
}

FVector UEGA_SmartObjectAffordanceComponent::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	return ComputeFallbackSlotWorldTransform().GetLocation();
}

bool UEGA_SmartObjectAffordanceComponent::CanInteractWithPort(
	const AActor* RequestingActor,
	FName ItemOrParamId,
	FString& OutBlockedReason) const
{
	return CanActorUseSmartObject(RequestingActor, ItemOrParamId, OutBlockedReason);
}

bool UEGA_SmartObjectAffordanceComponent::ExecutePortInteraction(
	AActor* RequestingActor,
	FName ItemOrParamId,
	const FString& ExtraArgsJson,
	FString& OutFailureReason)
{
	const FName EffectiveAction = EGA_SmartObjectAffordanceInternal::ExtractActionFromArgs(ItemOrParamId, ExtraArgsJson);
	FSmartObjectClaimHandle ClaimHandle;
	FTransform SlotTransform;
	if (!TryClaimAndOccupySlot(RequestingActor, EffectiveAction, ClaimHandle, SlotTransform, OutFailureReason))
	{
		return false;
	}

	if (UEGA_AgentComponent* AgentComp = IsValid(RequestingActor) ? RequestingActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr)
	{
		if (bRequireSmartObjectSlotClaim)
		{
			AgentComp->BindActiveSmartObjectClaim(this, ClaimHandle, TargetPosture);
		}
	}

	return true;
}

void UEGA_SmartObjectAffordanceComponent::OnRep_AffordanceState()
{
	OnAffordanceStateChanged.Broadcast();
}
