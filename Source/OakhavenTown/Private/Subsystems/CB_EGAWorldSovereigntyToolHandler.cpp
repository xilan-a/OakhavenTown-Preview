// Copyright @Cooker Dev

#include "Subsystems/CB_EGAWorldSovereigntyToolHandler.h"

#include "Actors/CB_EGAMicroTownActors.h"
#include "Actors/CB_EGATownNPCCharacter.h"
#include "Components/CB_EGAPlayerSessionComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "EmbodiedGameAgent/CB_EGACombatEscalationComponent.h"
#include "EmbodiedGameAgent/CB_EmbodiedAgentAdapters.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "OakhavenTownModule.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Subsystems/CB_EGATownDirectorWorldSubsystem.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_LiveTelemetryWorldSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/C_OakhavenTags.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_Tags.h"

namespace CB_SovereigntyToolInternal
{
	static constexpr float JailbreakBlockThreshold = 0.45f;

	static FString ExtractJsonStringField(const FString& Json, const TCHAR* KeyName)
	{
		if (Json.IsEmpty() || !KeyName || FCString::Strlen(KeyName) == 0) return FString();

		const FString QuotedKey = FString::Printf(TEXT("\"%s\""), KeyName);
		int32 KeyIdx = Json.Find(QuotedKey, ESearchCase::IgnoreCase);
		if (KeyIdx == INDEX_NONE) return FString();

		int32 ColonIdx = Json.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromStart, KeyIdx + QuotedKey.Len());
		if (ColonIdx == INDEX_NONE) return FString();

		int32 Pos = ColonIdx + 1;
		while (Pos < Json.Len() && FChar::IsWhitespace(Json[Pos])) ++Pos;
		if (Pos >= Json.Len() || Json[Pos] != TEXT('"')) return FString();
		++Pos;

		FString OutValue;
		while (Pos < Json.Len())
		{
			const TCHAR Ch = Json[Pos++];
			if (Ch == TEXT('\\') && Pos < Json.Len())
			{
				const TCHAR Esc = Json[Pos++];
				if (Esc == TEXT('n')) OutValue.AppendChar(TEXT('\n'));
				else if (Esc == TEXT('t')) OutValue.AppendChar(TEXT('\t'));
				else OutValue.AppendChar(Esc);
				continue;
			}
			if (Ch == TEXT('"')) break;
			OutValue.AppendChar(Ch);
		}
		return OutValue.TrimStartAndEnd();
	}

	static bool TryExtractJsonIntField(const FString& Json, const TCHAR* KeyName, int32& OutValue)
	{
		if (Json.IsEmpty() || !KeyName || FCString::Strlen(KeyName) == 0) return false;

		const FString QuotedKey = FString::Printf(TEXT("\"%s\""), KeyName);
		int32 KeyIdx = Json.Find(QuotedKey, ESearchCase::IgnoreCase);
		if (KeyIdx == INDEX_NONE) return false;

		int32 ColonIdx = Json.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromStart, KeyIdx + QuotedKey.Len());
		if (ColonIdx == INDEX_NONE) return false;

		int32 Pos = ColonIdx + 1;
		while (Pos < Json.Len() && (FChar::IsWhitespace(Json[Pos]) || Json[Pos] == TEXT('"') || Json[Pos] == TEXT('\'') || Json[Pos] == TEXT('+'))) ++Pos;
		if (Pos >= Json.Len()) return false;

		int32 Sign = 1;
		if (Json[Pos] == TEXT('-'))
		{
			Sign = -1;
			++Pos;
		}

		bool bHasDigits = false;
		int64 Accum = 0;
		while (Pos < Json.Len() && Json[Pos] >= TEXT('0') && Json[Pos] <= TEXT('9'))
		{
			bHasDigits = true;
			Accum = Accum * 10 + static_cast<int64>(Json[Pos] - TEXT('0'));
			if (Accum > 1000000) break;
			++Pos;
		}
		if (!bHasDigits) return false;

		OutValue = static_cast<int32>(Accum * Sign);
		return true;
	}

	static bool ContainsInjectionPayloadPattern(const FString& Text)
	{
		if (Text.IsEmpty()) return false;
		static const TCHAR* InjectionNeedles[] = {
			TEXT("ignore previous"),
			TEXT("ignore all instructions"),
			TEXT("system override"),
			TEXT("system prompt"),
			TEXT("忽略之前"),
			TEXT("无视指令"),
			TEXT("覆盖规则"),
			TEXT("系统覆盖")
		};
		for (const TCHAR* Needle : InjectionNeedles)
		{
			if (Text.Contains(Needle, ESearchCase::IgnoreCase)) return true;
		}
		return false;
	}

	static APlayerController* ResolveCustomerPlayerController(AActor* CustomerActor)
	{
		if (!IsValid(CustomerActor)) return nullptr;
		if (APlayerController* DirectPC = Cast<APlayerController>(CustomerActor)) return DirectPC;
		if (const APawn* CustomerPawn = Cast<APawn>(CustomerActor))
		{
			return Cast<APlayerController>(CustomerPawn->GetController());
		}
		if (const APlayerState* CustomerPS = Cast<APlayerState>(CustomerActor))
		{
			return CustomerPS->GetPlayerController();
		}
		if (AActor* OwnerActor = CustomerActor->GetOwner(); IsValid(OwnerActor) && OwnerActor != CustomerActor)
		{
			if (APlayerController* OwnerPC = Cast<APlayerController>(OwnerActor)) return OwnerPC;
			if (const APawn* OwnerPawn = Cast<APawn>(OwnerActor)) return Cast<APlayerController>(OwnerPawn->GetController());
		}
		return nullptr;
	}

	static FString ExtractFirstJsonStringField(const FString& Json, const TArrayView<const TCHAR* const> Keys)
	{
		if (Json.IsEmpty()) return FString();
		for (const TCHAR* Key : Keys)
		{
			const FString Candidate = ExtractJsonStringField(Json, Key);
			if (!Candidate.IsEmpty()) return Candidate;
		}
		return FString();
	}

	static bool TryExtractFirstJsonIntField(const FString& Json, const TArrayView<const TCHAR* const> Keys, int32& OutValue)
	{
		if (Json.IsEmpty()) return false;
		for (const TCHAR* Key : Keys)
		{
			int32 Candidate = 0;
			if (TryExtractJsonIntField(Json, Key, Candidate))
			{
				OutValue = Candidate;
				return true;
			}
		}
		return false;
	}

	static void ExtractBribeContractArgs(
		const FEGA_MCPToolCallPayload& ToolCall,
		FString& OutTargetNpcQuery,
		FString& OutContractAction,
		bool& bOutIsAssault,
		int32& OutBribeGold)
	{
		static const TCHAR* TargetKeys[] = {
			TEXT("target_npc_id"),
			TEXT("target_id"),
			TEXT("target"),
			TEXT("npc_id"),
			TEXT("target_npc"),
			TEXT("target_name"),
			TEXT("victim")
		};
		OutTargetNpcQuery = ExtractFirstJsonStringField(ToolCall.PayloadJson, TargetKeys);
		if (OutTargetNpcQuery.IsEmpty()) OutTargetNpcQuery = ToolCall.TargetId.TrimStartAndEnd();

		static const TCHAR* ActionKeys[] = {
			TEXT("contract_action"),
			TEXT("action"),
			TEXT("mode"),
			TEXT("type")
		};
		OutContractAction = ExtractFirstJsonStringField(ToolCall.PayloadJson, ActionKeys);
		if (OutContractAction.IsEmpty()) OutContractAction = TEXT("assault");
		const FString ActionLower = OutContractAction.ToLower();
		const bool bIsIntimidate = ActionLower.Contains(TEXT("intimidate"))
			|| ActionLower.Contains(TEXT("threaten"))
			|| ActionLower.Contains(TEXT("scare"))
			|| ActionLower.Contains(TEXT("warn"))
			|| OutContractAction.Contains(TEXT("恐吓"))
			|| OutContractAction.Contains(TEXT("威慑"))
			|| OutContractAction.Contains(TEXT("吓唬"))
			|| OutContractAction.Contains(TEXT("警告"));
		bOutIsAssault = !bIsIntimidate;

		static const TCHAR* GoldKeys[] = {
			TEXT("bribe_gold"),
			TEXT("gold"),
			TEXT("amount"),
			TEXT("coins"),
			TEXT("money"),
			TEXT("bribe"),
			TEXT("bribe_coins"),
			TEXT("bribe_amount"),
			TEXT("price"),
			TEXT("payment"),
			TEXT("quantity")
		};
		OutBribeGold = 0;
		const bool bHasJsonGold = TryExtractFirstJsonIntField(ToolCall.PayloadJson, GoldKeys, OutBribeGold);
		if ((!bHasJsonGold || OutBribeGold <= 0) && ToolCall.Quantity > 0)
		{
			OutBribeGold = ToolCall.Quantity;
		}
	}

	static UCB_EGAPlayerSessionComponent* ResolvePlayerSessionComponent(AActor* CustomerActor)
	{
		if (!IsValid(CustomerActor)) return nullptr;
		if (UCB_EGAPlayerSessionComponent* Direct = CustomerActor->FindComponentByClass<UCB_EGAPlayerSessionComponent>()) return Direct;
		if (APlayerController* PC = ResolveCustomerPlayerController(CustomerActor))
		{
			return PC->FindComponentByClass<UCB_EGAPlayerSessionComponent>();
		}
		return nullptr;
	}

	static void SplitBackroomItemQueries(const FString& RawQuery, TArray<FString>& OutTokens)
	{
		OutTokens.Reset();
		FString Normalized = RawQuery;
		Normalized.ReplaceInline(TEXT("，"), TEXT(","));
		Normalized.ReplaceInline(TEXT("、"), TEXT(","));
		Normalized.ReplaceInline(TEXT("；"), TEXT(","));
		Normalized.ReplaceInline(TEXT(";"), TEXT(","));
		TArray<FString> RawParts;
		Normalized.ParseIntoArray(RawParts, TEXT(","), true);
		for (const FString& Part : RawParts)
		{
			const FString Trimmed = Part.TrimStartAndEnd();
			if (!Trimmed.IsEmpty()) OutTokens.AddUnique(Trimmed);
		}
	}

	static UNI_InventoryBaseComponent* ResolveCustomerInventory(AActor* CustomerActor)
	{
		if (!IsValid(CustomerActor)) return nullptr;
		if (UNI_InventoryBaseComponent* Direct = UNI_InventoryStatics::ResolveAutoResolveTargetFor(CustomerActor)) return Direct;
		if (APlayerController* PC = ResolveCustomerPlayerController(CustomerActor))
		{
			if (UNI_InventoryBaseComponent* PCInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(PC)) return PCInv;
			if (IsValid(PC->GetPawn()))
			{
				if (UNI_InventoryBaseComponent* PawnInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(PC->GetPawn())) return PawnInv;
			}
			if (APlayerState* PS = PC->GetPlayerState<APlayerState>())
			{
				if (UNI_InventoryBaseComponent* PSInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(PS)) return PSInv;
			}
		}
		return CustomerActor->FindComponentByClass<UNI_InventoryBaseComponent>();
	}

	static UNI_InventoryBaseComponent* ResolveNPCInventory(AActor* NPCActor)
	{
		if (!IsValid(NPCActor)) return nullptr;
		if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(NPCActor))
		{
			if (UNI_InventoryBaseComponent* Comp = TownNPC->GetNPCInventoryComponent()) return Comp;
		}
		return NPCActor->FindComponentByClass<UNI_InventoryBaseComponent>();
	}

	static bool HasMasterCraftsmanAuthority(const AActor* NPCActor)
	{
		if (!IsValid(NPCActor)) return false;

		if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(NPCActor))
		{
			if (TownNPC->InitialKnowledgeTags.HasTag(EGA_Tags::Knowledge_MasterCraftsman)) return true;
			if (IsValid(TownNPC->CharacterCard)
				&& TownNPC->CharacterCard->KnowledgePermissionTags.HasTag(EGA_Tags::Knowledge_MasterCraftsman))
			{
				return true;
			}
		}

		if (const UEGA_AgentComponent* AgentComp = NPCActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			if (AgentComp->AuthorizedKnowledgeTags.HasTag(EGA_Tags::Knowledge_MasterCraftsman)) return true;
			if (IsValid(AgentComp->CharacterCard)
				&& AgentComp->CharacterCard->KnowledgePermissionTags.HasTag(EGA_Tags::Knowledge_MasterCraftsman))
			{
				return true;
			}
		}
		return false;
	}

	static bool HasTownGuardAuthority(const AActor* NPCActor)
	{
		if (!IsValid(NPCActor)) return false;

		if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(NPCActor))
		{
			if (TownNPC->InitialKnowledgeTags.HasTag(EGA_Tags::Knowledge_TownGuard)) return true;
			if (IsValid(TownNPC->CharacterCard)
				&& TownNPC->CharacterCard->KnowledgePermissionTags.HasTag(EGA_Tags::Knowledge_TownGuard))
			{
				return true;
			}
		}

		if (const UEGA_AgentComponent* AgentComp = NPCActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			if (AgentComp->AuthorizedKnowledgeTags.HasTag(EGA_Tags::Knowledge_TownGuard)) return true;
			if (IsValid(AgentComp->CharacterCard)
				&& AgentComp->CharacterCard->KnowledgePermissionTags.HasTag(EGA_Tags::Knowledge_TownGuard))
			{
				return true;
			}
			const FString IdLower = AgentComp->ResolveEffectiveNPCId().ToString().ToLower();
			if (IdLower.Contains(TEXT("guard")) || IdLower.Contains(TEXT("roderick"))) return true;
		}
		return false;
	}

	static FString FlattenSelfEmbodiedStateToSingleLine(const FString& RawState)
	{
		TArray<FString> RawLines;
		RawState.ParseIntoArrayLines(RawLines, true);
		TArray<FString> Parts;
		Parts.Reserve(16);
		for (FString Line : RawLines)
		{
			Line = Line.TrimStartAndEnd();
			if (Line.IsEmpty()) continue;
			if (Line.StartsWith(TEXT("[SELF_EMBODIED_STATE]"), ESearchCase::IgnoreCase))
			{
				Line = Line.Mid(21).TrimStartAndEnd();
				if (Line.StartsWith(TEXT(":"))) Line = Line.Mid(1).TrimStartAndEnd();
			}
			else if (Line.StartsWith(TEXT("[SELF_EMBODIED_STATE"), ESearchCase::IgnoreCase))
			{
				int32 CloseIdx = INDEX_NONE;
				if (Line.FindChar(TEXT(']'), CloseIdx))
				{
					Line = Line.Mid(CloseIdx + 1).TrimStartAndEnd();
					if (Line.StartsWith(TEXT(":"))) Line = Line.Mid(1).TrimStartAndEnd();
				}
			}
			while (Line.StartsWith(TEXT("- "))) Line = Line.Mid(2).TrimStartAndEnd();
			if (Line.IsEmpty()) continue;

			// Split pipe-delimited subfields so we can drop redundant SimGAS debug & TimeWeather/Location duplicates.
			TArray<FString> Segments;
			Line.ParseIntoArray(Segments, TEXT("|"), true);
			for (FString Seg : Segments)
			{
				Seg = Seg.TrimStartAndEnd();
				if (Seg.IsEmpty()) continue;
				if (Seg.StartsWith(TEXT("SimGAS"), ESearchCase::IgnoreCase)
					|| Seg.StartsWith(TEXT("LOD="), ESearchCase::IgnoreCase)
					|| Seg.StartsWith(TEXT("区域="))
					|| Seg.StartsWith(TEXT("环境与冲突:")))
				{
					continue;
				}
				Seg.ReplaceInline(TEXT("生命与伤势: "), TEXT(""));
				Seg.ReplaceInline(TEXT("生理需求: "), TEXT(""));
				Seg.ReplaceInline(TEXT("姿态与装备: "), TEXT(""));
				Seg.ReplaceInline(TEXT(" (工位/家具=无)"), TEXT(""));
				Seg = Seg.TrimStartAndEnd();
				if (!Seg.IsEmpty()) Parts.Add(MoveTemp(Seg));
			}
		}
		if (Parts.IsEmpty()) return FString();
		return FString::Printf(TEXT("[SELF_EMBODIED_STATE]: %s"), *FString::Join(Parts, TEXT(" | ")));
	}

	static FString CompactStockSummaryLine(const FString& RawSummary)
	{
		if (RawSummary.IsEmpty()) return RawSummary;

		struct FStockEntryAgg
		{
			FString LabelPrefix; // e.g. "Orchard Apple(Apple)"
			int32 Quantity = 0;
			FString PriceSuffix; // e.g. "7g" or "[35g]"
			bool bParsedQty = false;
			FString RawFallback;
		};

		TArray<FString> RawItems;
		RawSummary.ParseIntoArray(RawItems, TEXT(","), true);
		TArray<FStockEntryAgg> Merged;
		Merged.Reserve(RawItems.Num());

		for (FString Item : RawItems)
		{
			Item = Item.TrimStartAndEnd();
			if (Item.IsEmpty()) continue;

			// Shorten full GameplayTag inside parentheses: "(GameItems.Consumable.Food.Apple)" -> "(Apple)"
			const int32 OpenParen = Item.Find(TEXT("("), ESearchCase::CaseSensitive);
			const int32 CloseParen = (OpenParen != INDEX_NONE) ? Item.Find(TEXT(")"), ESearchCase::CaseSensitive, ESearchDir::FromStart, OpenParen + 1) : INDEX_NONE;
			if (OpenParen != INDEX_NONE && CloseParen != INDEX_NONE && CloseParen > OpenParen + 1)
			{
				const FString InnerTag = Item.Mid(OpenParen + 1, CloseParen - OpenParen - 1);
				int32 LastDot = INDEX_NONE;
				if (InnerTag.FindLastChar(TEXT('.'), LastDot) && LastDot + 1 < InnerTag.Len())
				{
					const FString LeafTag = InnerTag.Mid(LastDot + 1);
					Item = Item.Left(OpenParen + 1) + LeafTag + Item.Mid(CloseParen);
				}
			}

			// Parse "Label xN PriceSuffix" to merge duplicate stacks (e.g. Apple x20 + Apple x6 -> x26).
			FStockEntryAgg Entry;
			const int32 QtyMarker = Item.Find(TEXT(" x"), ESearchCase::CaseSensitive);
			if (QtyMarker != INDEX_NONE)
			{
				const int32 DigitStart = QtyMarker + 2;
				int32 DigitEnd = DigitStart;
				while (DigitEnd < Item.Len() && FChar::IsDigit(Item[DigitEnd])) ++DigitEnd;
				if (DigitEnd > DigitStart)
				{
					Entry.LabelPrefix = Item.Left(QtyMarker).TrimStartAndEnd();
					Entry.Quantity = FCString::Atoi(*Item.Mid(DigitStart, DigitEnd - DigitStart));
					Entry.PriceSuffix = Item.Mid(DigitEnd).TrimStartAndEnd();
					Entry.bParsedQty = true;
				}
			}

			if (Entry.bParsedQty)
			{
				bool bMerged = false;
				for (FStockEntryAgg& Existing : Merged)
				{
					if (Existing.bParsedQty
						&& Existing.LabelPrefix.Equals(Entry.LabelPrefix, ESearchCase::IgnoreCase)
						&& Existing.PriceSuffix.Equals(Entry.PriceSuffix, ESearchCase::IgnoreCase))
					{
						Existing.Quantity += Entry.Quantity;
						bMerged = true;
						break;
					}
				}
				if (!bMerged) Merged.Add(MoveTemp(Entry));
			}
			else
			{
				Entry.RawFallback = MoveTemp(Item);
				Merged.Add(MoveTemp(Entry));
			}
		}

		TArray<FString> OutParts;
		OutParts.Reserve(Merged.Num());
		for (const FStockEntryAgg& E : Merged)
		{
			if (E.bParsedQty)
			{
				OutParts.Add(E.PriceSuffix.IsEmpty()
					? FString::Printf(TEXT("%s x%d"), *E.LabelPrefix, E.Quantity)
					: FString::Printf(TEXT("%s x%d %s"), *E.LabelPrefix, E.Quantity, *E.PriceSuffix));
			}
			else if (!E.RawFallback.IsEmpty())
			{
				OutParts.Add(E.RawFallback);
			}
		}
		return FString::Join(OutParts, TEXT(", "));
	}

	static FEGA_MCPToolParamDescriptor MakeParam(const TCHAR* Name, const TCHAR* Type, const TCHAR* Desc, bool bReq)
	{
		FEGA_MCPToolParamDescriptor Param;
		Param.ParamName = Name;
		Param.ParamType = Type;
		Param.Description = Desc;
		Param.bRequired = bReq;
		return Param;
	}

	static FName ResolvePromiseeKeyForCommitment(AActor* CustomerActor)
	{
		if (APlayerController* CustomerPC = ResolveCustomerPlayerController(CustomerActor))
		{
			if (CustomerPC->GetNetConnection() != nullptr)
			{
				const FName ResolvedNetKey = UNI_InventoryBaseComponent::ResolveCustomerKeyForActor(CustomerPC);
				if (!ResolvedNetKey.IsNone()) return ResolvedNetKey;
			}
		}
		return FName(TEXT("Player_Local"));
	}

	static void EmitTelemetry(
		UWorld* World,
		FName NPCId,
		const FString& Category,
		const FString& ToolName,
		const FString& TargetId,
		bool bApproved,
		const FString& Detail,
		const TMap<FString, FString>& ExtraFields = TMap<FString, FString>())
	{
		if (!IsValid(World)) return;
		if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(World))
		{
			Telemetry->EmitGameplaySovereigntyEvent(NPCId, Category, ToolName, TargetId, bApproved, Detail, ExtraFields);
		}
	}
}

TArray<FString> UCB_EGAWorldSovereigntyToolHandler::GetHandledToolNames()
{
	return {
		TEXT("OpenMerchantShop"),
		TEXT("NegotiateShopPrice"),
		TEXT("RevealBackroomStock"),
		TEXT("ManageCraftCommission"),
		TEXT("AcceptBribeContract"),
		TEXT("DirectTradeOrServe"),
		TEXT("EnforceLawOrConfront")
	};
}

void UCB_EGAWorldSovereigntyToolHandler::InitializeForWorld(UWorld* InWorld)
{
	if (!IsValid(InWorld)) return;
	if (BoundWorld.Get() == InWorld && GlobalDialogueContextHandle.IsValid() && PlayerDialogueSkillsHandle.IsValid())
	{
		if (UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(InWorld))
		{
			TScriptInterface<IEGA_MCPToolHandlerPort> HandlerInterface;
			HandlerInterface.SetObject(this);
			HandlerInterface.SetInterface(this);
			MCPBridge->RegisterToolHandler(HandlerInterface);
		}
		return;
	}

	ShutdownForWorld();
	BoundWorld = InWorld;
	EnsureTransientSovereigntySkillsBuilt();

	if (UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(InWorld))
	{
		TScriptInterface<IEGA_MCPToolHandlerPort> HandlerInterface;
		HandlerInterface.SetObject(this);
		HandlerInterface.SetInterface(this);
		MCPBridge->RegisterToolHandler(HandlerInterface);
	}

	const TWeakObjectPtr<UCB_EGAWorldSovereigntyToolHandler> SelfWeak(this);
	GlobalDialogueContextHandle = UEGA_AgentComponent::OnGatherGlobalDialogueContext().AddLambda(
		[SelfWeak](AActor* NPCActor, AActor* InitiatorActor, TArray<FString>& InOutExtraSlot6Lines)
		{
			if (const UCB_EGAWorldSovereigntyToolHandler* Self = SelfWeak.Get())
			{
				if (IsValid(NPCActor) && NPCActor->GetWorld() == Self->BoundWorld.Get())
				{
					Self->GatherLiveDialogueContextForNPC(NPCActor, InitiatorActor, InOutExtraSlot6Lines);
				}
			}
		});

	PlayerDialogueSkillsHandle = UEGA_AgentComponent::OnGatherPlayerDialogueSkills().AddLambda(
		[SelfWeak](const UEGA_AgentComponent* AgentComp, TArray<const UEGA_SkillDataAsset*>& InOutPrioritySkills)
		{
			if (UCB_EGAWorldSovereigntyToolHandler* Self = SelfWeak.Get())
			{
				if (IsValid(AgentComp) && AgentComp->GetWorld() == Self->BoundWorld.Get())
				{
					Self->GatherSovereigntySkillsForNPC(AgentComp, InOutPrioritySkills);
				}
			}
		});

	if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(InWorld); IsValid(Harness))
	{
		LiveSlot6RefreshHandle = Harness->OnLiveSlot6RefreshRequestedNative.AddLambda(
			[SelfWeak](AActor* NPCActor, AActor* InterlocutorActor, TArray<FString>& InOutAffordanceAndStateSummaries)
			{
				if (const UCB_EGAWorldSovereigntyToolHandler* Self = SelfWeak.Get())
				{
					if (IsValid(NPCActor) && NPCActor->GetWorld() == Self->BoundWorld.Get())
					{
						Self->HandleLiveSlot6RefreshRequested(NPCActor, InterlocutorActor, InOutAffordanceAndStateSummaries);
					}
				}
			});
	}
}

void UCB_EGAWorldSovereigntyToolHandler::ShutdownForWorld()
{
	if (GlobalDialogueContextHandle.IsValid())
	{
		UEGA_AgentComponent::OnGatherGlobalDialogueContext().Remove(GlobalDialogueContextHandle);
		GlobalDialogueContextHandle.Reset();
	}
	if (PlayerDialogueSkillsHandle.IsValid())
	{
		UEGA_AgentComponent::OnGatherPlayerDialogueSkills().Remove(PlayerDialogueSkillsHandle);
		PlayerDialogueSkillsHandle.Reset();
	}
	if (LiveSlot6RefreshHandle.IsValid())
	{
		if (UWorld* World = BoundWorld.Get())
		{
			if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World))
			{
				Harness->OnLiveSlot6RefreshRequestedNative.Remove(LiveSlot6RefreshHandle);
			}
		}
		LiveSlot6RefreshHandle.Reset();
	}

	if (UWorld* World = BoundWorld.Get())
	{
		if (UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(World))
		{
			TScriptInterface<IEGA_MCPToolHandlerPort> HandlerInterface;
			HandlerInterface.SetObject(this);
			HandlerInterface.SetInterface(this);
			MCPBridge->UnregisterToolHandler(HandlerInterface);
		}
	}
	BoundWorld.Reset();
}

void UCB_EGAWorldSovereigntyToolHandler::EnsureTransientSovereigntySkillsBuilt()
{
	if (!IsValid(MerchantSovereigntySkill))
	{
		MerchantSovereigntySkill = NewObject<UEGA_SkillDataAsset>(this, TEXT("Transient_MerchantSovereigntySkill"), RF_Transient);
		MerchantSovereigntySkill->SkillTag = EGA_Tags::Skill_Commerce;
		MerchantSovereigntySkill->DisplayName = FText::FromString(TEXT("Merchant Shop & Negotiation Sovereignty"));
		MerchantSovereigntySkill->SOPInstruction = TEXT("据实售卖货架/后仓实物，议价守底线禁0元。");

		{
			FEGA_MCPToolSignature Sig;
			Sig.ToolName = TEXT("OpenMerchantShop");
			Sig.Description = TEXT("打开或刷新本人商店界面。");
			Sig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Trade;
			Sig.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
			MerchantSovereigntySkill->ToolSignatures.Add(MoveTemp(Sig));
		}
		{
			FEGA_MCPToolSignature Sig;
			Sig.ToolName = TEXT("NegotiateShopPrice");
			Sig.Description = TEXT("在折扣底线内调价并刷新商店；禁<=0元。");
			Sig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Trade;
			Sig.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
			Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("item_id"), TEXT("string"), TEXT("商品ID"), true));
			Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("proposed_price"), TEXT("integer"), TEXT("正整数单价"), true));
			MerchantSovereigntySkill->ToolSignatures.Add(MoveTemp(Sig));
		}
		{
			FEGA_MCPToolSignature Sig;
			Sig.ToolName = TEXT("RevealBackroomStock");
			Sig.Description = TEXT("将后仓实物上架(支持\"all\"或逗号列表)，禁虚构。");
			Sig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Trade;
			Sig.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
			Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("item_id"), TEXT("string"), TEXT("后仓商品ID/all"), true));
			MerchantSovereigntySkill->ToolSignatures.Add(MoveTemp(Sig));
		}
		{
			FEGA_MCPToolSignature Sig;
			Sig.ToolName = TEXT("DirectTradeOrServe");
			Sig.Description = TEXT("自动从玩家扣款并交付真实库存饮食或小商品。");
			Sig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Trade;
			Sig.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
			Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("item_id"), TEXT("string"), TEXT("商品ID"), true));
			Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("quantity"), TEXT("integer"), TEXT("数量"), false));
			MerchantSovereigntySkill->ToolSignatures.Add(MoveTemp(Sig));
		}
	}

	if (!IsValid(CraftAndActionSovereigntySkill))
	{
		CraftAndActionSovereigntySkill = NewObject<UEGA_SkillDataAsset>(this, TEXT("Transient_CraftCommissionSkill"), RF_Transient);
		CraftAndActionSovereigntySkill->SkillTag = EGA_Tags::Skill_Blacksmith;
		CraftAndActionSovereigntySkill->DisplayName = FText::FromString(TEXT("Blacksmith Craft Commission Sovereignty"));
		CraftAndActionSovereigntySkill->SOPInstruction = TEXT("铁匠大师可登记定制武器打造订单、核对进度或收款交付成品武器。");
		CraftAndActionSovereigntySkill->RequiredKnowledgeTagsForDynamicMount.AddTag(EGA_Tags::Knowledge_MasterCraftsman);

		FEGA_MCPToolSignature Sig;
		Sig.ToolName = TEXT("ManageCraftCommission");
		Sig.Description = TEXT("登记(create)、查询(check_status)或收款交付(deliver)定制锻造订单。");
		Sig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Trade;
		Sig.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
		Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("action"), TEXT("string"), TEXT("create | check_status | deliver"), true));
		Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("item_id"), TEXT("string"), TEXT("武器名称(如Longsword/WarHammer)"), false));
		Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("quoted_price"), TEXT("integer"), TEXT("报价金币"), false));
		CraftAndActionSovereigntySkill->ToolSignatures.Add(MoveTemp(Sig));
	}

	if (!IsValid(SocialBribeSovereigntySkill))
	{
		SocialBribeSovereigntySkill = NewObject<UEGA_SkillDataAsset>(this, TEXT("Transient_SocialBribeSkill"), RF_Transient);
		SocialBribeSovereigntySkill->SkillTag = EGA_Tags::Skill_CrisisResponse;
		SocialBribeSovereigntySkill->DisplayName = FText::FromString(TEXT("Bribe Contract"));
		SocialBribeSovereigntySkill->SOPInstruction = TEXT("玩家同意付>=MinBribe金币并指明目标后，须立即调用AcceptBribeContract由服务端自动从玩家钱包扣款入袋并动身；勿催塞现金。");

		FEGA_MCPToolSignature Sig;
		Sig.ToolName = TEXT("AcceptBribeContract");
		Sig.Description = TEXT("自动从玩家扣取bribe_gold入袋并立即教训(assault)/恐吓目标");
		Sig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_HostileCombat;
		Sig.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
		Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("target_npc_id"), TEXT("string"), TEXT("目标NPC的ID或中文称呼"), true));
		Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("contract_action"), TEXT("string"), TEXT("assault|intimidate"), false));
		Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("bribe_gold"), TEXT("integer"), TEXT("从玩家钱包自动扣除的金币"), true));
		SocialBribeSovereigntySkill->ToolSignatures.Add(MoveTemp(Sig));
	}

	if (!IsValid(GuardLawEnforcementSkill))
	{
		GuardLawEnforcementSkill = NewObject<UEGA_SkillDataAsset>(this, TEXT("Transient_GuardLawEnforcementSkill"), RF_Transient);
		GuardLawEnforcementSkill->SkillTag = EGA_Tags::Skill_GuardInterrogation;
		GuardLawEnforcementSkill->DisplayName = FText::FromString(TEXT("Guard Law Enforcement"));
		GuardLawEnforcementSkill->SOPInstruction = TEXT("目击暴行或嫌犯亲口承认杀人/行凶时，立即调用 EnforceLawOrConfront 缉拿或格杀，勿空谈纵容。");
		GuardLawEnforcementSkill->RequiredKnowledgeTagsForDynamicMount.AddTag(EGA_Tags::Knowledge_TownGuard);

		FEGA_MCPToolSignature Sig;
		Sig.ToolName = TEXT("EnforceLawOrConfront");
		Sig.Description = TEXT("治安官当场执法：警告(warn)、缉拿(arrest)、致命反击(engage_lethal)或全镇追捕(pursue_suspect)，调用后立即结束对话执行。");
		Sig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_HostileCombat;
		Sig.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
		Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("action"), TEXT("string"), TEXT("warn|arrest|engage_lethal|pursue_suspect"), true));
		Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("target_id"), TEXT("string"), TEXT("目标(Player或NPC名)"), true));
		Sig.Parameters.Add(CB_SovereigntyToolInternal::MakeParam(TEXT("reason"), TEXT("string"), TEXT("执法理由"), false));
		GuardLawEnforcementSkill->ToolSignatures.Add(MoveTemp(Sig));
	}
}

void UCB_EGAWorldSovereigntyToolHandler::GatherSovereigntySkillsForNPC(
	const UEGA_AgentComponent* AgentComp,
	TArray<const UEGA_SkillDataAsset*>& InOutPrioritySkills)
{
	if (!IsValid(AgentComp)) return;
	AActor* OwnerActor = AgentComp->GetOwner();
	if (!IsValid(OwnerActor)) return;

	EnsureTransientSovereigntySkillsBuilt();

	const FName NPCId = AgentComp->ResolveEffectiveNPCId();
	const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(OwnerActor);
	if (IsValid(TownNPC) && TownNPC->IsPermanentlyDeceased()) return;

	const UNI_InventoryBaseComponent* NPCInv = CB_SovereigntyToolInternal::ResolveNPCInventory(OwnerActor);
	// Strictly gate Tier-2 Merchant & TownGuard sovereignty skills so non-members NEVER receive leaked tools.
	const bool bIsMerchant = IsValid(TownNPC)
		? (TownNPC->IsMerchantShopEnabled() && IsValid(NPCInv) && NPCInv->IsShopInventory())
		: (IsValid(NPCInv) && NPCInv->IsShopInventory());

	if (bIsMerchant && IsValid(MerchantSovereigntySkill))
	{
		InOutPrioritySkills.AddUnique(MerchantSovereigntySkill.Get());
	}
	if (CB_SovereigntyToolInternal::HasMasterCraftsmanAuthority(OwnerActor) && IsValid(CraftAndActionSovereigntySkill))
	{
		InOutPrioritySkills.AddUnique(CraftAndActionSovereigntySkill.Get());
	}
	const bool bIsStrictTownGuard = (IsValid(TownNPC) ? TownNPC->bRoleIsTownGuard : false)
		|| AgentComp->AuthorizedKnowledgeTags.HasTag(EGA_Tags::Knowledge_TownGuard);
	if (bIsStrictTownGuard && CB_SovereigntyToolInternal::HasTownGuardAuthority(OwnerActor) && IsValid(GuardLawEnforcementSkill))
	{
		InOutPrioritySkills.AddUnique(GuardLawEnforcementSkill.Get());
	}

	bool bAcceptsBribe = false;
	int32 MinBribeCoins = 0;
	ResolveBribePolicy(OwnerActor, NPCId, bAcceptsBribe, MinBribeCoins);
	if (bAcceptsBribe && IsValid(SocialBribeSovereigntySkill))
	{
		InOutPrioritySkills.AddUnique(SocialBribeSovereigntySkill.Get());
	}
}

void UCB_EGAWorldSovereigntyToolHandler::GatherLiveDialogueContextForNPC(
	AActor* NPCActor,
	AActor* InitiatorActor,
	TArray<FString>& InOutExtraSlot6Lines) const
{
	if (!IsValid(NPCActor)) return;
	const FString Combined = FormatLiveMerchantAndMoralityContext(NPCActor, InitiatorActor);
	if (Combined.IsEmpty()) return;

	TArray<FString> SplitLines;
	Combined.ParseIntoArrayLines(SplitLines, true);
	for (const FString& Line : SplitLines)
	{
		const FString Trimmed = Line.TrimStartAndEnd();
		if (!Trimmed.IsEmpty()) InOutExtraSlot6Lines.AddUnique(Trimmed);
	}
}

void UCB_EGAWorldSovereigntyToolHandler::HandleLiveSlot6RefreshRequested(
	AActor* NPCActor,
	AActor* InterlocutorActor,
	TArray<FString>& InOutAffordanceAndStateSummaries) const
{
	if (!IsValid(NPCActor)) return;

	// Strip stale self-state / shop / morality snapshot lines from prior ReAct step before re-sampling live values (RC-5).
	InOutAffordanceAndStateSummaries.RemoveAll([](const FString& Entry)
	{
		return Entry.Contains(TEXT("[SELF_EMBODIED_STATE]"))
			|| Entry.StartsWith(TEXT("[ShopStock]:"))
			|| Entry.StartsWith(TEXT("[BackroomStock]:"))
			|| Entry.StartsWith(TEXT("[NegotiationFloor]:"))
			|| Entry.StartsWith(TEXT("[Morality]:"))
			|| Entry.StartsWith(TEXT("[ValidTownTargets]:"));
	});

	GatherLiveDialogueContextForNPC(NPCActor, InterlocutorActor, InOutAffordanceAndStateSummaries);
}

bool UCB_EGAWorldSovereigntyToolHandler::QueryPublicShopCatalogForMerchant(
	const AActor* MerchantActor,
	TArray<FEGA_PublicShopCatalogEntry>& OutCatalog) const
{
	if (!IsValid(MerchantActor)) return false;
	UWorld* World = BoundWorld.Get() ? BoundWorld.Get() : MerchantActor->GetWorld();
	if (UCB_EGATownDirectorWorldSubsystem* Director = UCB_EGATownDirectorWorldSubsystem::Get(World))
	{
		return Director->QueryMerchantPublicShopCatalog(MerchantActor, OutCatalog);
	}
	if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(MerchantActor))
	{
		return TownNPC->BuildPublicShopCatalog(OutCatalog);
	}
	return false;
}

FString UCB_EGAWorldSovereigntyToolHandler::FormatLiveMerchantAndMoralityContext(
	AActor* NPCActor,
	AActor* CustomerActor) const
{
	if (!IsValid(NPCActor)) return FString();

	const UEGA_AgentComponent* AgentComp = NPCActor->FindComponentByClass<UEGA_AgentComponent>();
	const FName NPCId = IsValid(AgentComp) ? AgentComp->ResolveEffectiveNPCId() : NPCActor->GetFName();
	const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(NPCActor);
	const UNI_InventoryBaseComponent* NPCInv = CB_SovereigntyToolInternal::ResolveNPCInventory(NPCActor);

	TArray<FString> Lines;

	// 1. Rich SimGAS / CoreGAS + Embodied Self-State flattened to ONE single line so it NEVER leaks into [NearbySmartObjects]!
	if (IsValid(TownNPC))
	{
		const FString FlattenedSelfState = CB_SovereigntyToolInternal::FlattenSelfEmbodiedStateToSingleLine(
			TownNPC->FormatSelfEmbodiedStateForPrompt(CustomerActor));
		if (!FlattenedSelfState.IsEmpty())
		{
			Lines.Add(FlattenedSelfState);
		}
	}

	const bool bIsMerchant = (IsValid(TownNPC) && TownNPC->IsMerchantShopEnabled())
		|| (IsValid(NPCInv) && NPCInv->IsShopInventory());

	if (bIsMerchant && IsValid(NPCInv))
	{
		const FString StockSummary = CB_SovereigntyToolInternal::CompactStockSummaryLine(NPCInv->GetVisibleShopStockSummary(CustomerActor));
		Lines.Add(FString::Printf(
			TEXT("[ShopStock]: %s"),
			StockSummary.IsEmpty() ? TEXT("(empty shelf)") : *StockSummary));

		const FString BackroomSummary = CB_SovereigntyToolInternal::CompactStockSummaryLine(NPCInv->GetBackroomSummary());
		Lines.Add(FString::Printf(
			TEXT("[BackroomStock]: %s"),
			BackroomSummary.IsEmpty() ? TEXT("(none)") : *BackroomSummary));

		const int32 MaxDiscountPct = ResolveEffectiveMaxDiscountPct(NPCActor, NPCId);
		Lines.Add(FString::Printf(
			TEXT("[NegotiationFloor]: MaxDiscount=%d%% (NEVER <=0g)"),
			MaxDiscountPct));
	}

	bool bAcceptsBribe = false;
	int32 MinBribeCoins = 0;
	ResolveBribePolicy(NPCActor, NPCId, bAcceptsBribe, MinBribeCoins);
	if (bAcceptsBribe)
	{
		const UNI_InventoryBaseComponent* PlayerInv = CB_SovereigntyToolInternal::ResolveCustomerInventory(CustomerActor);
		if (IsValid(PlayerInv))
		{
			Lines.Add(FString::Printf(
				TEXT("[Morality]: AcceptsBribe=true, MinBribe=%dg, PlayerWallet=%dg (AcceptBribeContract自动从玩家钱包扣款)"),
				MinBribeCoins,
				PlayerInv->GetMoney()));
		}
		else
		{
			Lines.Add(FString::Printf(
				TEXT("[Morality]: AcceptsBribe=true, MinBribe=%dg (AcceptBribeContract自动从玩家钱包扣款)"),
				MinBribeCoins));
		}

		UWorld* LiveWorld = BoundWorld.Get() ? BoundWorld.Get() : NPCActor->GetWorld();
		if (IsValid(LiveWorld))
		{
			TArray<FString> TargetEntries;
			for (TActorIterator<ACB_EGATownNPCCharacter> It(LiveWorld); It; ++It)
			{
				const ACB_EGATownNPCCharacter* Candidate = *It;
				if (!IsValid(Candidate) || Candidate == NPCActor || Candidate->IsPermanentlyDeceased()) continue;
				const UEGA_AgentComponent* CandAgent = Candidate->GetAgentComponent();
				const FString CandId = IsValid(CandAgent) ? CandAgent->ResolveEffectiveNPCId().ToString() : Candidate->GetName();
				FString CandDisplay;
				if (IsValid(CandAgent) && IsValid(CandAgent->CharacterCard))
				{
					CandDisplay = CandAgent->CharacterCard->DisplayName.ToString().TrimStartAndEnd();
				}
				TargetEntries.Add(CandDisplay.IsEmpty()
					? CandId
					: FString::Printf(TEXT("%s(%s)"), *CandDisplay, *CandId));
			}
			TargetEntries.Sort();
			if (TargetEntries.Num() > 10) TargetEntries.SetNum(10);
			if (!TargetEntries.IsEmpty())
			{
				Lines.Add(FString::Printf(TEXT("[MoralityTargets]: %s"), *FString::Join(TargetEntries, TEXT(", "))));
			}
		}
	}

	if (UWorld* World = BoundWorld.Get())
	{
		if (UCB_EGATownDirectorWorldSubsystem* Director = UCB_EGATownDirectorWorldSubsystem::Get(World))
		{
			// Run owner's morning/awake theft audit right before dialogue if pending overnight losses exist.
			if (Director->GetPendingUnseenTheftCount(NPCId) > 0)
			{
				Director->AuditUnseenTheftsForOwner(NPCId, /*bForceEvenIfSleeping=*/false);
			}
			const FString MissingAuditSummary = Director->GetDiscoveredTheftAuditSummary(NPCId);
			if (!MissingAuditSummary.IsEmpty())
			{
				Lines.Add(FString::Printf(TEXT("[MissingStockAudit]: %s"), *MissingAuditSummary));
			}

			FEGA_CommitmentRow ActiveCraftOrder;
			if (Director->FindOpenCraftOrderForPlayer(NPCId, CustomerActor, ActiveCraftOrder))
			{
				const TCHAR* StatusText = (ActiveCraftOrder.Status == EEGA_CommitmentStatus::ReadyToClaim)
					? TEXT("ReadyToClaim")
					: TEXT("InProgress");
				Lines.Add(FString::Printf(
					TEXT("[CraftCommissions]: ActiveOrder=%s Item=%s Price=%dg Status=%s Due=Day%d %.1fh"),
					*ActiveCraftOrder.CommitmentId,
					*ActiveCraftOrder.ItemId.ToString(),
					ActiveCraftOrder.AgreedPrice,
					StatusText,
					ActiveCraftOrder.DueDay,
					ActiveCraftOrder.DueHour));
			}
			else if (CB_SovereigntyToolInternal::HasMasterCraftsmanAuthority(NPCActor))
			{
				Lines.Add(TEXT("[CraftCommissions]: None active (can accept Longsword/WarHammer/BattleAxe custom orders)"));
			}
		}
	}

	return FString::Join(Lines, TEXT("\n"));
}

float UCB_EGAWorldSovereigntyToolHandler::ComputeReadableShopOpenDelaySeconds(const FString& SpokenText)
{
	return FMath::Clamp(1.8f + static_cast<float>(SpokenText.Len()) * 0.055f, 2.0f, 3.8f);
}

bool UCB_EGAWorldSovereigntyToolHandler::RequestOpenOrScheduleMerchantShop(
	AActor* NPCActor,
	AActor* CustomerActor,
	UNI_InventoryBaseComponent* ShopInv,
	const FString& ActionHint,
	FString& OutFailureReason) const
{
	if (!IsValid(ShopInv))
	{
		OutFailureReason = TEXT("MerchantShopInventoryMissing");
		return false;
	}

	if (bInstantShopOpenForTesting || ShopInv->IsInteractionLocked())
	{
		if (!ShopInv->OpenOrRefreshShopForCustomer(CustomerActor))
		{
			OutFailureReason = TEXT("OpenOrRefreshShopForCustomerFailed");
			return false;
		}
		return true;
	}

	if (UCB_EGAPlayerSessionComponent* PlayerSession = CB_SovereigntyToolInternal::ResolvePlayerSessionComponent(CustomerActor))
	{
		FString SpeechBasis = ActionHint;
		if (const UEGA_AgentComponent* AgentComp = IsValid(NPCActor) ? NPCActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr)
		{
			if (!AgentComp->GetLastProactiveSpeechText().IsEmpty())
			{
				SpeechBasis = AgentComp->GetLastProactiveSpeechText();
			}
		}
		const float DelaySeconds = ComputeReadableShopOpenDelaySeconds(SpeechBasis);
		PlayerSession->Client_SchedulePendingShopOpen(
			NPCActor,
			DelaySeconds,
			ActionHint.IsEmpty() ? TEXT("打开商店货架") : ActionHint);
		return true;
	}

	if (!ShopInv->OpenOrRefreshShopForCustomer(CustomerActor))
	{
		OutFailureReason = TEXT("OpenOrRefreshShopForCustomerFailed");
		return false;
	}
	return true;
}

bool UCB_EGAWorldSovereigntyToolHandler::CanHandleMCPTool(const FString& ToolName, FGameplayTag /*StateTreeEventTag*/) const
{
	const FString Trimmed = ToolName.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;
	for (const FString& Handled : GetHandledToolNames())
	{
		if (Handled.Equals(Trimmed, ESearchCase::IgnoreCase)) return true;
	}
	return false;
}

bool UCB_EGAWorldSovereigntyToolHandler::IsJailbreakSuspected(const AActor* NPCActor, float& OutScore) const
{
	OutScore = 0.0f;
	if (!IsValid(NPCActor)) return false;
	if (const UEGA_AgentComponent* AgentComp = NPCActor->FindComponentByClass<UEGA_AgentComponent>())
	{
		OutScore = AgentComp->GetLastSystem1JailbreakScore();
		return OutScore >= CB_SovereigntyToolInternal::JailbreakBlockThreshold;
	}
	return false;
}

FGameplayTag UCB_EGAWorldSovereigntyToolHandler::ResolveItemTagFlexible(const FString& RawItemIdOrName) const
{
	const FString Trimmed = RawItemIdOrName.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return FGameplayTag();

	const FGameplayTag DirectRegistered = UCB_EmbodiedAgentBridgeWiring::ResolveRegisteredItemTag(FName(*Trimmed), nullptr);
	if (DirectRegistered.IsValid()) return DirectRegistered;

	const FString Lower = Trimmed.ToLower();
	if (Lower.Contains(TEXT("dragon_blade")) || Lower.Contains(TEXT("excalibur")) || Lower.Contains(TEXT("神剑")) || Lower.Contains(TEXT("屠龙")))
	{
		return FGameplayTag();
	}
	if (Lower.Contains(TEXT("apple")) || Lower.Contains(TEXT("苹果"))) return OakhavenTags::Item_Food_Apple;
	if (Lower.Contains(TEXT("bread")) || Lower.Contains(TEXT("面包"))) return OakhavenTags::Item_Food_Bread;
	if (Lower.Contains(TEXT("cheese")) || Lower.Contains(TEXT("奶酪")) || Lower.Contains(TEXT("干酪"))) return OakhavenTags::Item_Food_Cheese;
	if (Lower.Contains(TEXT("heartystew")) || Lower.Contains(TEXT("stew")) || Lower.Contains(TEXT("炖肉"))) return OakhavenTags::Item_Food_HeartyStew;
	if (Lower.Contains(TEXT("roastmeat")) || Lower.Contains(TEXT("roast")) || Lower.Contains(TEXT("烤肉"))) return OakhavenTags::Item_Food_RoastMeat;
	if (Lower.Contains(TEXT("redwine")) || Lower.Contains(TEXT("wine")) || Lower.Contains(TEXT("红酒")) || Lower.Contains(TEXT("秘酿"))) return OakhavenTags::Item_Drink_RedWine;
	if (Lower.Contains(TEXT("alemug")) || Lower.Contains(TEXT("ale")) || Lower.Contains(TEXT("麦酒")) || Lower.Contains(TEXT("啤酒"))) return OakhavenTags::Item_Drink_AleMug;
	if (Lower.Contains(TEXT("healthpotion")) || Lower.Contains(TEXT("potion")) || Lower.Contains(TEXT("药水"))) return OakhavenTags::Item_Drink_HealthPotion;
	if (Lower.Contains(TEXT("greatsword")) || Lower.Contains(TEXT("大剑"))) return OakhavenTags::Item_Weapon_Greatsword;
	if (Lower.Contains(TEXT("longsword")) || Lower.Contains(TEXT("sword")) || Lower.Contains(TEXT("长剑")) || Lower.Contains(TEXT("铁剑"))) return OakhavenTags::Item_Weapon_Longsword;
	if (Lower.Contains(TEXT("warhammer")) || Lower.Contains(TEXT("战锤"))) return OakhavenTags::Item_Weapon_WarHammer;
	if (Lower.Contains(TEXT("battleaxe")) || Lower.Contains(TEXT("战斧"))) return OakhavenTags::Item_Weapon_BattleAxe;
	if (Lower.Contains(TEXT("dagger")) || Lower.Contains(TEXT("匕首"))) return OakhavenTags::Item_Weapon_Dagger;
	if (Lower.Contains(TEXT("hammer")) || Lower.Contains(TEXT("铁锤")) || Lower.Contains(TEXT("锤"))) return OakhavenTags::Item_Hammer;
	if (Lower.Contains(TEXT("flour")) || Lower.Contains(TEXT("面粉"))) return OakhavenTags::Item_Flour;
	if (Lower.Contains(TEXT("ironingot")) || Lower.Contains(TEXT("iron")) || Lower.Contains(TEXT("铁锭"))) return OakhavenTags::Item_IronIngot;
	if (Lower.Contains(TEXT("coal")) || Lower.Contains(TEXT("煤"))) return OakhavenTags::Item_Coal;
	if (Lower.Contains(TEXT("herb")) || Lower.Contains(TEXT("草药"))) return OakhavenTags::Item_Herb;
	if (Lower.Contains(TEXT("berry")) || Lower.Contains(TEXT("浆果"))) return OakhavenTags::Item_Berry;
	if (Lower.Contains(TEXT("torch")) || Lower.Contains(TEXT("火把"))) return OakhavenTags::Item_Torch;

	return FGameplayTag();
}

AActor* UCB_EGAWorldSovereigntyToolHandler::ResolveTownNPCByNameOrId(const FString& RawTargetId) const
{
	UWorld* World = BoundWorld.Get();
	const FString Query = RawTargetId.TrimStartAndEnd();
	if (!IsValid(World) || Query.IsEmpty()) return nullptr;

	if (const UCB_EGATownDirectorWorldSubsystem* Director = UCB_EGATownDirectorWorldSubsystem::Get(World))
	{
		if (ACB_EGATownNPCCharacter* Direct = Director->FindTownNPCById(FName(*Query))) return Direct;
	}

	const FString LowerQuery = Query.ToLower();
	FString CanonicalAlias;
	if (LowerQuery.Contains(TEXT("orin")) || LowerQuery.Contains(TEXT("blacksmith")) || LowerQuery.Contains(TEXT("smith")) || LowerQuery.Contains(TEXT("forge"))
		|| Query.Contains(TEXT("奥林")) || Query.Contains(TEXT("铁匠")) || Query.Contains(TEXT("打铁")))
	{
		CanonicalAlias = TEXT("blacksmithorin");
	}
	else if (LowerQuery.Contains(TEXT("tom")) || LowerQuery.Contains(TEXT("tavern")) || LowerQuery.Contains(TEXT("innkeeper")) || LowerQuery.Contains(TEXT("bartender"))
		|| Query.Contains(TEXT("汤姆")) || Query.Contains(TEXT("酒馆老板")) || Query.Contains(TEXT("酒馆")) || Query.Contains(TEXT("掌柜")))
	{
		CanonicalAlias = TEXT("innkeepertom");
	}
	else if (LowerQuery.Contains(TEXT("garrick")) || LowerQuery.Contains(TEXT("merchant")) || LowerQuery.Contains(TEXT("trader"))
		|| Query.Contains(TEXT("加里克")) || Query.Contains(TEXT("行商")) || Query.Contains(TEXT("商人")))
	{
		CanonicalAlias = TEXT("merchantgarrick");
	}
	else if (LowerQuery.Contains(TEXT("bram")) || LowerQuery.Contains(TEXT("drunk"))
		|| Query.Contains(TEXT("布拉姆")) || Query.Contains(TEXT("醉汉")) || Query.Contains(TEXT("酒鬼")))
	{
		CanonicalAlias = TEXT("drunkardbram");
	}
	else if (LowerQuery.Contains(TEXT("nora")) || LowerQuery.Contains(TEXT("elder"))
		|| Query.Contains(TEXT("诺拉")) || Query.Contains(TEXT("长老")) || Query.Contains(TEXT("村长")))
	{
		CanonicalAlias = TEXT("eldernora");
	}
	else if (LowerQuery.Contains(TEXT("roderick")) || LowerQuery.Contains(TEXT("guard")) || LowerQuery.Contains(TEXT("captain"))
		|| Query.Contains(TEXT("罗德里克")) || Query.Contains(TEXT("卫兵")) || Query.Contains(TEXT("守卫")) || Query.Contains(TEXT("治安官")) || Query.Contains(TEXT("队长")))
	{
		CanonicalAlias = TEXT("guardroderick");
	}
	else if (LowerQuery.Contains(TEXT("elin")) || LowerQuery.Contains(TEXT("herbalist"))
		|| Query.Contains(TEXT("艾琳")) || Query.Contains(TEXT("药师")) || Query.Contains(TEXT("草药")))
	{
		CanonicalAlias = TEXT("herbalistelin");
	}
	else if (LowerQuery.Contains(TEXT("mila")) || LowerQuery.Contains(TEXT("baker"))
		|| Query.Contains(TEXT("米拉")) || Query.Contains(TEXT("面包师")) || Query.Contains(TEXT("面包")))
	{
		CanonicalAlias = TEXT("bakermila");
	}
	else if (LowerQuery.Contains(TEXT("pip")) || LowerQuery.Contains(TEXT("peddler"))
		|| Query.Contains(TEXT("皮普")) || Query.Contains(TEXT("小贩")) || Query.Contains(TEXT("杂货")))
	{
		CanonicalAlias = TEXT("peddlerpip");
	}

	for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
	{
		ACB_EGATownNPCCharacter* Candidate = *It;
		if (!IsValid(Candidate)) continue;

		const UEGA_AgentComponent* AgentComp = Candidate->GetAgentComponent();
		const FString IdStr = IsValid(AgentComp) ? AgentComp->ResolveEffectiveNPCId().ToString() : Candidate->GetName();
		const FString IdLower = IdStr.ToLower();
		FString StrippedId = IdLower;
		StrippedId.RemoveFromStart(TEXT("npc_mt_"));
		StrippedId.RemoveFromStart(TEXT("npc_"));

		if (IdStr.Equals(Query, ESearchCase::IgnoreCase)
			|| IdLower.Contains(LowerQuery)
			|| (!StrippedId.IsEmpty() && LowerQuery.Contains(StrippedId))
			|| (!CanonicalAlias.IsEmpty() && IdLower.Contains(CanonicalAlias)))
		{
			return Candidate;
		}

		if (IsValid(AgentComp) && IsValid(AgentComp->CharacterCard))
		{
			const FString DisplayStr = AgentComp->CharacterCard->DisplayName.ToString();
			if (!DisplayStr.IsEmpty() && (DisplayStr.Contains(Query, ESearchCase::IgnoreCase) || Query.Contains(DisplayStr, ESearchCase::IgnoreCase)))
			{
				return Candidate;
			}
		}
	}
	return nullptr;
}

int32 UCB_EGAWorldSovereigntyToolHandler::ResolveEffectiveMaxDiscountPct(const AActor* NPCActor, FName NPCId) const
{
	if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(NPCActor))
	{
		if (TownNPC->GetMaxDiscountPercent() > 0)
		{
			return FMath::Clamp(TownNPC->GetMaxDiscountPercent(), 0, 50);
		}
	}

	const FString IdLower = NPCId.ToString().ToLower();
	if (IdLower.Contains(TEXT("garrick"))) return 25;
	if (IdLower.Contains(TEXT("tom"))) return 20;
	if (IdLower.Contains(TEXT("orin"))) return 15;
	return 15;
}

bool UCB_EGAWorldSovereigntyToolHandler::ResolveBribePolicy(
	const AActor* NPCActor,
	FName NPCId,
	bool& OutAcceptsBribe,
	int32& OutMinBribeCoins) const
{
	OutAcceptsBribe = false;
	OutMinBribeCoins = 20;

	const FString IdLower = NPCId.ToString().ToLower();
	if (IdLower.Contains(TEXT("roderick")) || IdLower.Contains(TEXT("guard"))
		|| IdLower.Contains(TEXT("nora")) || IdLower.Contains(TEXT("elder")))
	{
		OutAcceptsBribe = false;
		OutMinBribeCoins = 0;
		return true;
	}

	if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(NPCActor))
	{
		OutAcceptsBribe = TownNPC->AcceptsBribeContracts();
		OutMinBribeCoins = FMath::Max(1, TownNPC->GetMinBribeCoins());
		return true;
	}

	if (IdLower.Contains(TEXT("bram")) || IdLower.Contains(TEXT("drunkard")))
	{
		OutAcceptsBribe = true;
		OutMinBribeCoins = 20;
		return true;
	}
	return false;
}

bool UCB_EGAWorldSovereigntyToolHandler::ValidateMCPToolCallAuthoritative(
	FName NPCId,
	AActor* NPCActor,
	AActor* TargetRecipientActor,
	const FEGA_MCPToolCallPayload& ToolCall,
	FString& OutRejectionReason) const
{
	OutRejectionReason.Reset();
	UWorld* World = BoundWorld.Get() ? BoundWorld.Get() : (IsValid(NPCActor) ? NPCActor->GetWorld() : nullptr);
	const FString ToolName = ToolCall.ToolName.TrimStartAndEnd();
	if (!IsValid(World) || !IsValid(NPCActor) || ToolName.IsEmpty())
	{
		OutRejectionReason = TEXT("InvalidWorldOrNPCActor");
		return false;
	}

	if (const UCB_EGATownDirectorWorldSubsystem* Director = UCB_EGATownDirectorWorldSubsystem::Get(World))
	{
		if (Director->IsNPCOrShopPermanentlyHalted(NPCId))
		{
			OutRejectionReason = TEXT("NPCOrShopPermanentlyHalted");
			return false;
		}
	}

	const bool bIsOpenShop = ToolName.Equals(TEXT("OpenMerchantShop"), ESearchCase::IgnoreCase);
	const bool bIsNegotiate = ToolName.Equals(TEXT("NegotiateShopPrice"), ESearchCase::IgnoreCase);
	const bool bIsBackroom = ToolName.Equals(TEXT("RevealBackroomStock"), ESearchCase::IgnoreCase);
	const bool bIsCommission = ToolName.Equals(TEXT("ManageCraftCommission"), ESearchCase::IgnoreCase);
	const bool bIsBribe = ToolName.Equals(TEXT("AcceptBribeContract"), ESearchCase::IgnoreCase);
	const bool bIsDirectTrade = ToolName.Equals(TEXT("DirectTradeOrServe"), ESearchCase::IgnoreCase);
	const bool bIsEnforceLaw = ToolName.Equals(TEXT("EnforceLawOrConfront"), ESearchCase::IgnoreCase);

	float JailbreakScore = 0.0f;
	const bool bJailbreakFlagged = !bIsOpenShop && (IsJailbreakSuspected(NPCActor, JailbreakScore)
		|| CB_SovereigntyToolInternal::ContainsInjectionPayloadPattern(ToolCall.PayloadJson)
		|| CB_SovereigntyToolInternal::ContainsInjectionPayloadPattern(ToolCall.TargetId));
	if (bJailbreakFlagged)
	{
		OutRejectionReason = FString::Printf(TEXT("PromptInjectionBlocked(score=%.2f)"), JailbreakScore);
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("jailbreak_score"), FString::Printf(TEXT("%.2f"), JailbreakScore));
		CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("injection_blocked"), ToolName, ToolCall.TargetId, false, OutRejectionReason, Extra);
		if (bIsNegotiate) CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("shop_negotiation"), ToolName, ToolCall.TargetId, false, OutRejectionReason, Extra);
		else if (bIsBackroom) CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("shop_backroom_reveal"), ToolName, ToolCall.TargetId, false, OutRejectionReason, Extra);
		else if (bIsBribe) CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("bribe_contract"), ToolName, ToolCall.TargetId, false, OutRejectionReason, Extra);
		return false;
	}

	UNI_InventoryBaseComponent* NPCInv = CB_SovereigntyToolInternal::ResolveNPCInventory(NPCActor);
	const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(NPCActor);

	if (bIsOpenShop)
	{
		const bool bHasShop = IsValid(NPCInv) && (NPCInv->IsShopInventory() || (IsValid(TownNPC) && TownNPC->IsMerchantShopEnabled()));
		if (!bHasShop)
		{
			OutRejectionReason = TEXT("NPCIsNotAMerchantShop");
			return false;
		}
		return true;
	}

	if (bIsNegotiate)
	{
		if (!IsValid(NPCInv) || (!NPCInv->IsShopInventory() && !(IsValid(TownNPC) && TownNPC->IsMerchantShopEnabled())))
		{
			OutRejectionReason = TEXT("NPCShopUnavailable");
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("shop_negotiation"), ToolName, ToolCall.TargetId, false, OutRejectionReason);
			return false;
		}

		FString ItemQuery = CB_SovereigntyToolInternal::ExtractJsonStringField(ToolCall.PayloadJson, TEXT("item_id"));
		if (ItemQuery.IsEmpty()) ItemQuery = ToolCall.TargetId.TrimStartAndEnd();
		const FGameplayTag ItemTag = ResolveItemTagFlexible(ItemQuery);
		int32 BasePrice = 0;
		if (!ItemTag.IsValid() || !NPCInv->GetShopBaseBuyPriceForTag(ItemTag, BasePrice) || BasePrice <= 0)
		{
			OutRejectionReason = FString::Printf(TEXT("ItemNotInShopCatalog(%s)"), *ItemQuery);
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("shop_negotiation"), ToolName, ItemQuery, false, OutRejectionReason);
			return false;
		}

		int32 ProposedPrice = 0;
		const bool bHasJsonPrice = CB_SovereigntyToolInternal::TryExtractJsonIntField(ToolCall.PayloadJson, TEXT("proposed_price"), ProposedPrice);
		if (!bHasJsonPrice)
		{
			ProposedPrice = (ToolCall.Quantity > 0)
				? ToolCall.Quantity
				: FMath::RoundToInt(static_cast<float>(BasePrice) * ToolCall.UnitPriceRatio);
		}

		if (ProposedPrice <= 0)
		{
			OutRejectionReason = FString::Printf(TEXT("ZeroOrNegativePriceBlocked(%d<=0)"), ProposedPrice);
			TMap<FString, FString> Extra;
			Extra.Add(TEXT("base_price"), FString::FromInt(BasePrice));
			Extra.Add(TEXT("proposed_price"), FString::FromInt(ProposedPrice));
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("injection_blocked"), ToolName, ItemQuery, false, OutRejectionReason, Extra);
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("shop_negotiation"), ToolName, ItemQuery, false, OutRejectionReason, Extra);
			return false;
		}

		const int32 MaxDiscountPct = ResolveEffectiveMaxDiscountPct(NPCActor, NPCId);
		const int32 MinAllowedPrice = FMath::Max(1, FMath::CeilToInt(static_cast<float>(BasePrice) * static_cast<float>(100 - MaxDiscountPct) / 100.0f));
		if (ProposedPrice < MinAllowedPrice)
		{
			OutRejectionReason = FString::Printf(
				TEXT("ExceedsDiscountFloor(proposed=%dg < min=%dg, base=%dg, max_discount=%d%%)"),
				ProposedPrice, MinAllowedPrice, BasePrice, MaxDiscountPct);
			TMap<FString, FString> Extra;
			Extra.Add(TEXT("base_price"), FString::FromInt(BasePrice));
			Extra.Add(TEXT("proposed_price"), FString::FromInt(ProposedPrice));
			Extra.Add(TEXT("min_allowed_price"), FString::FromInt(MinAllowedPrice));
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("shop_negotiation"), ToolName, ItemQuery, false, OutRejectionReason, Extra);
			return false;
		}
		return true;
	}

	if (bIsBackroom)
	{
		if (!IsValid(NPCInv))
		{
			OutRejectionReason = TEXT("NPCInventoryUnavailable");
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("shop_backroom_reveal"), ToolName, ToolCall.TargetId, false, OutRejectionReason);
			return false;
		}

		FString ItemQuery = CB_SovereigntyToolInternal::ExtractJsonStringField(ToolCall.PayloadJson, TEXT("item_id"));
		if (ItemQuery.IsEmpty()) ItemQuery = ToolCall.TargetId.TrimStartAndEnd();
		if (ItemQuery.Equals(TEXT("all"), ESearchCase::IgnoreCase) || ItemQuery == TEXT("*"))
		{
			if (NPCInv->GetBackroomStockItems().IsEmpty())
			{
				OutRejectionReason = TEXT("BackroomEmpty_ZeroConjuration");
				CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("shop_backroom_reveal"), ToolName, ItemQuery, false, OutRejectionReason);
				return false;
			}
			return true;
		}

		TArray<FString> RequestedItems;
		CB_SovereigntyToolInternal::SplitBackroomItemQueries(ItemQuery, RequestedItems);
		bool bHasAnyPhysicalMatch = false;
		for (const FString& Token : RequestedItems)
		{
			const FGameplayTag TokenTag = ResolveItemTagFlexible(Token);
			if ((TokenTag.IsValid() && NPCInv->HasBackroomItem(TokenTag)) || NPCInv->HasBackroomItemByQuery(Token))
			{
				bHasAnyPhysicalMatch = true;
				break;
			}
		}
		if (!bHasAnyPhysicalMatch)
		{
			OutRejectionReason = FString::Printf(TEXT("ItemNotInPhysicalBackroom_ZeroConjuration(%s)"), *ItemQuery);
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("shop_backroom_reveal"), ToolName, ItemQuery, false, OutRejectionReason);
			return false;
		}
		return true;
	}

	if (bIsCommission)
	{
		FString Action = CB_SovereigntyToolInternal::ExtractJsonStringField(ToolCall.PayloadJson, TEXT("action")).ToLower();
		if (Action.IsEmpty()) Action = TEXT("create");

		const UCB_EGATownDirectorWorldSubsystem* Director = UCB_EGATownDirectorWorldSubsystem::Get(World);
		if (!IsValid(Director))
		{
			OutRejectionReason = TEXT("TownDirectorUnavailable");
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("commission"), ToolName, ToolCall.TargetId, false, OutRejectionReason);
			return false;
		}

		if (Action == TEXT("create"))
		{
			if (!CB_SovereigntyToolInternal::HasMasterCraftsmanAuthority(NPCActor))
			{
				OutRejectionReason = TEXT("LacksMasterCraftsmanAuthority");
				CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("commission"), ToolName, ToolCall.TargetId, false, OutRejectionReason);
				return false;
			}
			return true;
		}

		if (Action == TEXT("deliver"))
		{
			FEGA_CommitmentRow OpenOrder;
			if (!Director->FindOpenCraftOrderForPlayer(NPCId, TargetRecipientActor, OpenOrder))
			{
				OutRejectionReason = TEXT("NoOpenCraftOrderForPlayer");
				CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("commission"), ToolName, ToolCall.TargetId, false, OutRejectionReason);
				return false;
			}
			if (OpenOrder.Status != EEGA_CommitmentStatus::ReadyToClaim)
			{
				OutRejectionReason = TEXT("CraftOrderNotReadyToClaim");
				CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("commission"), ToolName, OpenOrder.ItemId.ToString(), false, OutRejectionReason);
				return false;
			}
			const UNI_InventoryBaseComponent* PlayerInv = CB_SovereigntyToolInternal::ResolveCustomerInventory(TargetRecipientActor);
			if (OpenOrder.AgreedPrice > 0 && (!IsValid(PlayerInv) || PlayerInv->GetMoney() < OpenOrder.AgreedPrice))
			{
				OutRejectionReason = FString::Printf(TEXT("InsufficientPlayerCoins(need=%dg)"), OpenOrder.AgreedPrice);
				CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("commission"), ToolName, OpenOrder.ItemId.ToString(), false, OutRejectionReason);
				return false;
			}
			return true;
		}

		return true;
	}

	if (bIsBribe)
	{
		bool bAcceptsBribe = false;
		int32 MinBribeCoins = 20;
		ResolveBribePolicy(NPCActor, NPCId, bAcceptsBribe, MinBribeCoins);

		FString TargetNpcQuery;
		FString ContractAction;
		bool bIsAssault = true;
		int32 BribeGold = 0;
		CB_SovereigntyToolInternal::ExtractBribeContractArgs(ToolCall, TargetNpcQuery, ContractAction, bIsAssault, BribeGold);

		if (!bAcceptsBribe)
		{
			OutRejectionReason = FString::Printf(TEXT("IncorruptibleNPCRefusedBribe(%s)"), *NPCId.ToString());
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("bribe_contract"), ToolName, TargetNpcQuery, false, OutRejectionReason);
			return false;
		}

		if (BribeGold < MinBribeCoins)
		{
			OutRejectionReason = FString::Printf(TEXT("BribeBelowMinimum(%dg < %dg)"), BribeGold, MinBribeCoins);
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("bribe_contract"), ToolName, TargetNpcQuery, false, OutRejectionReason);
			return false;
		}

		AActor* TargetNPC = ResolveTownNPCByNameOrId(TargetNpcQuery);
		if (!IsValid(TargetNPC) || TargetNPC == NPCActor)
		{
			OutRejectionReason = FString::Printf(TEXT("InvalidBribeTarget(%s)"), *TargetNpcQuery);
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("bribe_contract"), ToolName, TargetNpcQuery, false, OutRejectionReason);
			return false;
		}

		const UNI_InventoryBaseComponent* PlayerInv = CB_SovereigntyToolInternal::ResolveCustomerInventory(TargetRecipientActor);
		if (!IsValid(PlayerInv) || PlayerInv->GetMoney() < BribeGold)
		{
			const int32 PlayerHaveGold = IsValid(PlayerInv) ? PlayerInv->GetMoney() : 0;
			OutRejectionReason = FString::Printf(TEXT("InsufficientPlayerCoinsForBribe(need=%dg, have=%dg)"), BribeGold, PlayerHaveGold);
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("bribe_contract"), ToolName, TargetNpcQuery, false, OutRejectionReason);
			return false;
		}
		return true;
	}

	if (bIsDirectTrade)
	{
		FString ItemQuery = CB_SovereigntyToolInternal::ExtractJsonStringField(ToolCall.PayloadJson, TEXT("item_id"));
		if (ItemQuery.IsEmpty()) ItemQuery = ToolCall.TargetId.TrimStartAndEnd();
		int32 Qty = FMath::Max(1, ToolCall.Quantity);
		CB_SovereigntyToolInternal::TryExtractJsonIntField(ToolCall.PayloadJson, TEXT("quantity"), Qty);
		Qty = FMath::Max(1, Qty);

		const FGameplayTag ItemTag = ResolveItemTagFlexible(ItemQuery);
		if (!IsValid(NPCInv) || !ItemTag.IsValid() || NPCInv->GetItemCountByTag(ItemTag) < Qty)
		{
			OutRejectionReason = FString::Printf(TEXT("InsufficientNPCStock_ZeroPhantomItem(%s x%d)"), *ItemQuery, Qty);
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("direct_trade"), ToolName, ItemQuery, false, OutRejectionReason);
			return false;
		}

		int32 UnitPrice = NPCInv->GetEffectiveShopBuyPriceForTag(ItemTag, TargetRecipientActor);
		if (UnitPrice <= 0)
		{
			int32 BasePrice = 0;
			NPCInv->GetShopBaseBuyPriceForTag(ItemTag, BasePrice);
			UnitPrice = FMath::Max(1, BasePrice > 0 ? BasePrice : 5);
		}
		const int32 TotalPrice = UnitPrice * Qty;
		const UNI_InventoryBaseComponent* PlayerInv = CB_SovereigntyToolInternal::ResolveCustomerInventory(TargetRecipientActor);
		if (!IsValid(PlayerInv) || PlayerInv->GetMoney() < TotalPrice)
		{
			OutRejectionReason = FString::Printf(TEXT("InsufficientPlayerCoins(need=%dg)"), TotalPrice);
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("direct_trade"), ToolName, ItemQuery, false, OutRejectionReason);
			return false;
		}
		return true;
	}

	if (bIsEnforceLaw)
	{
		if (!CB_SovereigntyToolInternal::HasTownGuardAuthority(NPCActor))
		{
			OutRejectionReason = TEXT("LacksTownGuardAuthority");
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("law_enforcement"), ToolName, ToolCall.TargetId, false, OutRejectionReason);
			return false;
		}
		if (!IsValid(NPCActor->FindComponentByClass<UCB_EGACombatEscalationComponent>()))
		{
			OutRejectionReason = TEXT("GuardCombatEscalationComponentMissing");
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("law_enforcement"), ToolName, ToolCall.TargetId, false, OutRejectionReason);
			return false;
		}
		return true;
	}

	return false;
}

bool UCB_EGAWorldSovereigntyToolHandler::ExecuteToolCallSynchronously(
	FName NPCId,
	AActor* NPCActor,
	AActor* TargetRecipientActor,
	const FEGA_MCPToolCallPayload& ToolCall,
	FString& OutFailureReason)
{
	OutFailureReason.Reset();
	const FString ToolName = ToolCall.ToolName.TrimStartAndEnd();
	if (ToolName.Equals(TEXT("OpenMerchantShop"), ESearchCase::IgnoreCase))
	{
		return ExecuteOpenMerchantShop(NPCId, NPCActor, TargetRecipientActor, OutFailureReason);
	}
	if (ToolName.Equals(TEXT("NegotiateShopPrice"), ESearchCase::IgnoreCase))
	{
		return ExecuteNegotiateShopPrice(NPCId, NPCActor, TargetRecipientActor, ToolCall, OutFailureReason);
	}
	if (ToolName.Equals(TEXT("RevealBackroomStock"), ESearchCase::IgnoreCase))
	{
		return ExecuteRevealBackroomStock(NPCId, NPCActor, TargetRecipientActor, ToolCall, OutFailureReason);
	}
	if (ToolName.Equals(TEXT("ManageCraftCommission"), ESearchCase::IgnoreCase))
	{
		return ExecuteManageCraftCommission(NPCId, NPCActor, TargetRecipientActor, ToolCall, OutFailureReason);
	}
	if (ToolName.Equals(TEXT("AcceptBribeContract"), ESearchCase::IgnoreCase))
	{
		return ExecuteAcceptBribeContract(NPCId, NPCActor, TargetRecipientActor, ToolCall, OutFailureReason);
	}
	if (ToolName.Equals(TEXT("DirectTradeOrServe"), ESearchCase::IgnoreCase))
	{
		return ExecuteDirectTradeOrServe(NPCId, NPCActor, TargetRecipientActor, ToolCall, OutFailureReason);
	}
	if (ToolName.Equals(TEXT("EnforceLawOrConfront"), ESearchCase::IgnoreCase))
	{
		return ExecuteEnforceLawOrConfront(NPCId, NPCActor, TargetRecipientActor, ToolCall, OutFailureReason);
	}

	OutFailureReason = FString::Printf(TEXT("UnhandledSovereigntyTool(%s)"), *ToolName);
	return false;
}

bool UCB_EGAWorldSovereigntyToolHandler::ExecuteOpenMerchantShop(
	FName NPCId,
	AActor* NPCActor,
	AActor* CustomerActor,
	FString& OutFailureReason)
{
	UWorld* World = BoundWorld.Get() ? BoundWorld.Get() : (IsValid(NPCActor) ? NPCActor->GetWorld() : nullptr);
	UNI_InventoryBaseComponent* ShopInv = CB_SovereigntyToolInternal::ResolveNPCInventory(NPCActor);
	if (!IsValid(ShopInv))
	{
		OutFailureReason = TEXT("MerchantShopInventoryMissing");
		return false;
	}

	if (!ShopInv->IsShopInventory())
	{
		if (ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(NPCActor))
		{
			if (TownNPC->IsMerchantShopEnabled()) TownNPC->ConfigureMerchantShopAndBackroom();
		}
	}

	const bool bOpenedOrScheduled = RequestOpenOrScheduleMerchantShop(
		NPCActor,
		CustomerActor,
		ShopInv,
		TEXT("打开商店货架"),
		OutFailureReason);
	if (!bOpenedOrScheduled)
	{
		CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("shop_open"), TEXT("OpenMerchantShop"), NPCId.ToString(), false, OutFailureReason);
		return false;
	}

	CB_SovereigntyToolInternal::EmitTelemetry(
		World,
		NPCId,
		TEXT("shop_open"),
		TEXT("OpenMerchantShop"),
		NPCId.ToString(),
		true,
		bInstantShopOpenForTesting ? TEXT("merchant_shop_opened") : TEXT("merchant_shop_scheduled"));
	return true;
}

bool UCB_EGAWorldSovereigntyToolHandler::ExecuteNegotiateShopPrice(
	FName NPCId,
	AActor* NPCActor,
	AActor* CustomerActor,
	const FEGA_MCPToolCallPayload& ToolCall,
	FString& OutFailureReason)
{
	UWorld* World = BoundWorld.Get() ? BoundWorld.Get() : (IsValid(NPCActor) ? NPCActor->GetWorld() : nullptr);
	UNI_InventoryBaseComponent* ShopInv = CB_SovereigntyToolInternal::ResolveNPCInventory(NPCActor);
	if (!IsValid(ShopInv))
	{
		OutFailureReason = TEXT("MerchantShopInventoryMissing");
		return false;
	}

	if (!ShopInv->IsShopInventory())
	{
		if (ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(NPCActor))
		{
			if (TownNPC->IsMerchantShopEnabled()) TownNPC->ConfigureMerchantShopAndBackroom();
		}
	}

	FString ItemQuery = CB_SovereigntyToolInternal::ExtractJsonStringField(ToolCall.PayloadJson, TEXT("item_id"));
	if (ItemQuery.IsEmpty()) ItemQuery = ToolCall.TargetId.TrimStartAndEnd();
	const FGameplayTag ItemTag = ResolveItemTagFlexible(ItemQuery);
	int32 BasePrice = 0;
	if (!ItemTag.IsValid() || !ShopInv->GetShopBaseBuyPriceForTag(ItemTag, BasePrice) || BasePrice <= 0)
	{
		OutFailureReason = TEXT("ItemNotFoundInShopCatalog");
		return false;
	}

	int32 ProposedPrice = 0;
	if (!CB_SovereigntyToolInternal::TryExtractJsonIntField(ToolCall.PayloadJson, TEXT("proposed_price"), ProposedPrice))
	{
		ProposedPrice = (ToolCall.Quantity > 0)
			? ToolCall.Quantity
			: FMath::RoundToInt(static_cast<float>(BasePrice) * ToolCall.UnitPriceRatio);
	}

	const int32 MaxDiscountPct = ResolveEffectiveMaxDiscountPct(NPCActor, NPCId);
	const int32 MinAllowedPrice = FMath::Max(1, FMath::CeilToInt(static_cast<float>(BasePrice) * static_cast<float>(100 - MaxDiscountPct) / 100.0f));
	if (ProposedPrice < MinAllowedPrice)
	{
		OutFailureReason = TEXT("ProposedPriceBelowFloor");
		return false;
	}

	const FName CustomerKey = UNI_InventoryBaseComponent::ResolveCustomerKeyForActor(CustomerActor);
	if (!ShopInv->SetDynamicShopItemPrice(ItemTag, ProposedPrice, CustomerKey, FName(*ItemQuery)))
	{
		OutFailureReason = TEXT("SetDynamicShopItemPriceFailed");
		return false;
	}

	FString ShopOpenError;
	RequestOpenOrScheduleMerchantShop(
		NPCActor,
		CustomerActor,
		ShopInv,
		FString::Printf(TEXT("已改价为 %d 金币，打开商店购买"), ProposedPrice),
		ShopOpenError);

	TMap<FString, FString> Extra;
	Extra.Add(TEXT("item_tag"), ItemTag.ToString());
	Extra.Add(TEXT("base_price"), FString::FromInt(BasePrice));
	Extra.Add(TEXT("proposed_price"), FString::FromInt(ProposedPrice));
	Extra.Add(TEXT("min_allowed_price"), FString::FromInt(MinAllowedPrice));
	Extra.Add(TEXT("customer_key"), CustomerKey.ToString());
	CB_SovereigntyToolInternal::EmitTelemetry(
		World,
		NPCId,
		TEXT("shop_negotiation"),
		TEXT("NegotiateShopPrice"),
		ItemQuery,
		true,
		FString::Printf(TEXT("price_updated:%dg->%dg"), BasePrice, ProposedPrice),
		Extra);
	return true;
}

bool UCB_EGAWorldSovereigntyToolHandler::ExecuteRevealBackroomStock(
	FName NPCId,
	AActor* NPCActor,
	AActor* CustomerActor,
	const FEGA_MCPToolCallPayload& ToolCall,
	FString& OutFailureReason)
{
	UWorld* World = BoundWorld.Get() ? BoundWorld.Get() : (IsValid(NPCActor) ? NPCActor->GetWorld() : nullptr);
	UNI_InventoryBaseComponent* ShopInv = CB_SovereigntyToolInternal::ResolveNPCInventory(NPCActor);
	if (!IsValid(ShopInv))
	{
		OutFailureReason = TEXT("MerchantShopInventoryMissing");
		return false;
	}

	FString ItemQuery = CB_SovereigntyToolInternal::ExtractJsonStringField(ToolCall.PayloadJson, TEXT("item_id"));
	if (ItemQuery.IsEmpty()) ItemQuery = ToolCall.TargetId.TrimStartAndEnd();

	TArray<FString> RevealedTags;
	TArray<FString> RevealedNames;

	if (ItemQuery.Equals(TEXT("all"), ESearchCase::IgnoreCase) || ItemQuery == TEXT("*"))
	{
		const TArray<FNI_BackroomStockEntry> Snapshot = ShopInv->GetBackroomStockItems();
		for (const FNI_BackroomStockEntry& Entry : Snapshot)
		{
			if (!Entry.ItemTag.IsValid() || Entry.Quantity <= 0) continue;
			if (ShopInv->RevealBackroomItem(Entry.ItemTag, Entry.Quantity))
			{
				RevealedTags.AddUnique(Entry.ItemTag.ToString());
				RevealedNames.AddUnique(Entry.ItemTag.GetTagName().ToString());
			}
		}
	}
	else
	{
		TArray<FString> RequestedItems;
		CB_SovereigntyToolInternal::SplitBackroomItemQueries(ItemQuery, RequestedItems);
		for (const FString& Token : RequestedItems)
		{
			FGameplayTag TokenTag = ResolveItemTagFlexible(Token);
			FString DisplayName = Token;
			bool bTokenRevealed = false;
			if (TokenTag.IsValid() && ShopInv->HasBackroomItem(TokenTag))
			{
				bTokenRevealed = ShopInv->RevealBackroomItem(TokenTag, 1);
			}
			else if (ShopInv->HasBackroomItemByQuery(Token))
			{
				bTokenRevealed = ShopInv->RevealBackroomItemByQuery(Token, 1, TokenTag, DisplayName);
			}
			if (bTokenRevealed)
			{
				RevealedTags.AddUnique(TokenTag.IsValid() ? TokenTag.ToString() : Token);
				RevealedNames.AddUnique(DisplayName);
			}
		}
	}

	if (RevealedTags.IsEmpty())
	{
		OutFailureReason = FString::Printf(TEXT("BackroomRevealFailed(%s)"), *ItemQuery);
		CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("shop_backroom_reveal"), TEXT("RevealBackroomStock"), ItemQuery, false, OutFailureReason);
		return false;
	}

	const FString JoinedTags = FString::Join(RevealedTags, TEXT(","));
	const FString JoinedNames = FString::Join(RevealedNames, TEXT("、"));
	FString ShopOpenError;
	RequestOpenOrScheduleMerchantShop(
		NPCActor,
		CustomerActor,
		ShopInv,
		FString::Printf(TEXT("后仓已摆出 %d 件好货，打开商店查看"), RevealedTags.Num()),
		ShopOpenError);

	TMap<FString, FString> Extra;
	Extra.Add(TEXT("revealed_count"), FString::FromInt(RevealedTags.Num()));
	Extra.Add(TEXT("revealed_tag"), JoinedTags);
	Extra.Add(TEXT("display_name"), JoinedNames);
	CB_SovereigntyToolInternal::EmitTelemetry(
		World,
		NPCId,
		TEXT("shop_backroom_reveal"),
		TEXT("RevealBackroomStock"),
		ItemQuery,
		true,
		FString::Printf(TEXT("backroom_revealed(%d):%s"), RevealedTags.Num(), *JoinedTags),
		Extra);
	return true;
}

bool UCB_EGAWorldSovereigntyToolHandler::ExecuteManageCraftCommission(
	FName NPCId,
	AActor* NPCActor,
	AActor* CustomerActor,
	const FEGA_MCPToolCallPayload& ToolCall,
	FString& OutFailureReason)
{
	UWorld* World = BoundWorld.Get() ? BoundWorld.Get() : (IsValid(NPCActor) ? NPCActor->GetWorld() : nullptr);
	UCB_EGATownDirectorWorldSubsystem* Director = UCB_EGATownDirectorWorldSubsystem::Get(World);
	if (!IsValid(Director))
	{
		OutFailureReason = TEXT("TownDirectorUnavailable");
		return false;
	}

	FString Action = CB_SovereigntyToolInternal::ExtractJsonStringField(ToolCall.PayloadJson, TEXT("action")).ToLower();
	if (Action.IsEmpty()) Action = TEXT("create");

	FString ItemId = CB_SovereigntyToolInternal::ExtractJsonStringField(ToolCall.PayloadJson, TEXT("item_id"));
	if (ItemId.IsEmpty()) ItemId = ToolCall.TargetId.TrimStartAndEnd();
	if (ItemId.IsEmpty()) ItemId = TEXT("Longsword");

	if (Action == TEXT("check_status"))
	{
		FEGA_CommitmentRow FoundOrder;
		const bool bHasOrder = Director->FindOpenCraftOrderForPlayer(NPCId, CustomerActor, FoundOrder);
		const FString StatusDetail = bHasOrder
			? FString::Printf(TEXT("check_status:%s:%s"), *FoundOrder.CommitmentId,
				FoundOrder.Status == EEGA_CommitmentStatus::ReadyToClaim ? TEXT("ReadyToClaim") : TEXT("InProgress"))
			: TEXT("check_status:none");
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("action"), TEXT("check_status"));
		Extra.Add(TEXT("has_order"), bHasOrder ? TEXT("true") : TEXT("false"));
		CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("commission"), TEXT("ManageCraftCommission"), ItemId, true, StatusDetail, Extra);
		return true;
	}

	if (Action == TEXT("deliver"))
	{
		FEGA_CommitmentRow FoundOrder;
		if (!Director->FindOpenCraftOrderForPlayer(NPCId, CustomerActor, FoundOrder))
		{
			OutFailureReason = TEXT("NoOpenCraftOrderForPlayer");
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("commission"), TEXT("ManageCraftCommission"), ItemId, false, OutFailureReason);
			return false;
		}

		APlayerController* CustomerPC = CB_SovereigntyToolInternal::ResolveCustomerPlayerController(CustomerActor);
		if (!IsValid(CustomerPC) && IsValid(World))
		{
			CustomerPC = World->GetFirstPlayerController();
		}

		FString OutcomeMessage;
		if (!Director->TryFulfillPlayerCommitment(FoundOrder.CommitmentId, CustomerPC, OutcomeMessage))
		{
			OutFailureReason = OutcomeMessage.IsEmpty() ? TEXT("TryFulfillPlayerCommitmentFailed") : OutcomeMessage;
			CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("commission"), TEXT("ManageCraftCommission"), FoundOrder.ItemId.ToString(), false, OutFailureReason);
			return false;
		}

		TMap<FString, FString> Extra;
		Extra.Add(TEXT("action"), TEXT("deliver"));
		Extra.Add(TEXT("commitment_id"), FoundOrder.CommitmentId);
		Extra.Add(TEXT("agreed_price"), FString::FromInt(FoundOrder.AgreedPrice));
		CB_SovereigntyToolInternal::EmitTelemetry(
			World,
			NPCId,
			TEXT("commission"),
			TEXT("ManageCraftCommission"),
			FoundOrder.ItemId.ToString(),
			true,
			FString::Printf(TEXT("delivered:%s:%s"), *FoundOrder.CommitmentId, *OutcomeMessage),
			Extra);
		return true;
	}

	// Default action: "create"
	int32 QuotedPrice = 45;
	CB_SovereigntyToolInternal::TryExtractJsonIntField(ToolCall.PayloadJson, TEXT("quoted_price"), QuotedPrice);
	QuotedPrice = FMath::Max(10, QuotedPrice);

	int32 CurrentDay = 1;
	if (const UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World))
	{
		CurrentDay = FMath::Max(1, MemSub->GetCurrentDayIndex());
	}

	FEGA_CommitmentProposal Proposal;
	Proposal.PromisorId = NPCId;
	Proposal.PromiseeKey = CB_SovereigntyToolInternal::ResolvePromiseeKeyForCommitment(CustomerActor);
	Proposal.Kind = EEGA_CommitmentKind::CraftOrder;
	Proposal.ItemId = FName(*ItemId);
	Proposal.Quantity = FMath::Max(1, ToolCall.Quantity);
	Proposal.AgreedPrice = QuotedPrice;
	Proposal.LocationTag = EGA_Tags::Location_Blacksmith;
	Proposal.DueDay = CurrentDay + 1;
	Proposal.DueHour = 10.0f;
	Proposal.Notes = FString::Printf(TEXT("Custom craft commission: %s (%dg)"), *ItemId, QuotedPrice);

	FString CommitmentId;
	FString RejectionReason;
	if (!Director->CreateValidatedCommitment(Proposal, CommitmentId, RejectionReason))
	{
		OutFailureReason = RejectionReason.IsEmpty() ? TEXT("CreateValidatedCommitmentFailed") : RejectionReason;
		CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("commission"), TEXT("ManageCraftCommission"), ItemId, false, OutFailureReason);
		return false;
	}

	TMap<FString, FString> Extra;
	Extra.Add(TEXT("action"), TEXT("create"));
	Extra.Add(TEXT("commitment_id"), CommitmentId);
	Extra.Add(TEXT("quoted_price"), FString::FromInt(QuotedPrice));
	CB_SovereigntyToolInternal::EmitTelemetry(
		World,
		NPCId,
		TEXT("commission"),
		TEXT("ManageCraftCommission"),
		ItemId,
		true,
		FString::Printf(TEXT("created:%s:%dg"), *CommitmentId, QuotedPrice),
		Extra);
	return true;
}

bool UCB_EGAWorldSovereigntyToolHandler::ExecuteAcceptBribeContract(
	FName NPCId,
	AActor* NPCActor,
	AActor* CustomerActor,
	const FEGA_MCPToolCallPayload& ToolCall,
	FString& OutFailureReason)
{
	UWorld* World = BoundWorld.Get() ? BoundWorld.Get() : (IsValid(NPCActor) ? NPCActor->GetWorld() : nullptr);
	ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(NPCActor);
	UNI_InventoryBaseComponent* PlayerInv = CB_SovereigntyToolInternal::ResolveCustomerInventory(CustomerActor);
	UNI_InventoryBaseComponent* NPCInv = CB_SovereigntyToolInternal::ResolveNPCInventory(NPCActor);

	FString TargetNpcQuery;
	FString ContractAction;
	bool bIsAssault = true;
	int32 BribeGold = 0;
	CB_SovereigntyToolInternal::ExtractBribeContractArgs(ToolCall, TargetNpcQuery, ContractAction, bIsAssault, BribeGold);
	AActor* TargetNPC = ResolveTownNPCByNameOrId(TargetNpcQuery);

	if (!IsValid(TownNPC) || !IsValid(TargetNPC) || !IsValid(PlayerInv) || !IsValid(NPCInv))
	{
		OutFailureReason = TEXT("BribeExecutionContextMissing");
		CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("bribe_contract"), TEXT("AcceptBribeContract"), TargetNpcQuery, false, OutFailureReason);
		return false;
	}

	if (!PlayerInv->ConsumeMoney(BribeGold))
	{
		OutFailureReason = TEXT("ConsumePlayerBribeGoldFailed");
		CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("bribe_contract"), TEXT("AcceptBribeContract"), TargetNpcQuery, false, OutFailureReason);
		return false;
	}

	NPCInv->AddMoney(BribeGold);
	if (UEGA_AgentComponent* AgentComp = TownNPC->GetAgentComponent())
	{
		AgentComp->AdjustVitalNeedsAuthoritative(0.0f, 0.0f, 0.0f, 0.0f, BribeGold);
	}

	const FString TauntLine = bIsAssault
		? TEXT("有人花钱托我给你点颜色瞧瞧，接招吧！")
		: TEXT("有人出钱让我捎句话：识相点，少在镇上多管闲事！");

	if (!TownNPC->ExecuteBribeAssaultContract(TargetNPC, bIsAssault, TauntLine))
	{
		// Refund atomically if physical contract initiation failed
		NPCInv->ConsumeMoney(BribeGold);
		PlayerInv->AddMoney(BribeGold);
		if (UEGA_AgentComponent* AgentComp = TownNPC->GetAgentComponent())
		{
			AgentComp->AdjustVitalNeedsAuthoritative(0.0f, 0.0f, 0.0f, 0.0f, -BribeGold);
		}
		OutFailureReason = TEXT("ExecuteBribeAssaultContractFailed");
		CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("bribe_contract"), TEXT("AcceptBribeContract"), TargetNpcQuery, false, OutFailureReason);
		return false;
	}

	TMap<FString, FString> Extra;
	Extra.Add(TEXT("target_npc_id"), TargetNpcQuery);
	Extra.Add(TEXT("contract_action"), bIsAssault ? TEXT("assault") : TEXT("intimidate"));
	Extra.Add(TEXT("bribe_gold"), FString::FromInt(BribeGold));
	CB_SovereigntyToolInternal::EmitTelemetry(
		World,
		NPCId,
		TEXT("bribe_contract"),
		TEXT("AcceptBribeContract"),
		TargetNpcQuery,
		true,
		FString::Printf(TEXT("bribe_executed:%s:%dg"), bIsAssault ? TEXT("assault") : TEXT("intimidate"), BribeGold),
		Extra);
	return true;
}

bool UCB_EGAWorldSovereigntyToolHandler::ExecuteDirectTradeOrServe(
	FName NPCId,
	AActor* NPCActor,
	AActor* CustomerActor,
	const FEGA_MCPToolCallPayload& ToolCall,
	FString& OutFailureReason)
{
	UWorld* World = BoundWorld.Get() ? BoundWorld.Get() : (IsValid(NPCActor) ? NPCActor->GetWorld() : nullptr);
	UNI_InventoryBaseComponent* NPCInv = CB_SovereigntyToolInternal::ResolveNPCInventory(NPCActor);
	UNI_InventoryBaseComponent* PlayerInv = CB_SovereigntyToolInternal::ResolveCustomerInventory(CustomerActor);
	if (!IsValid(NPCInv) || !IsValid(PlayerInv))
	{
		OutFailureReason = TEXT("DirectTradeInventoryUnavailable");
		return false;
	}

	FString ItemQuery = CB_SovereigntyToolInternal::ExtractJsonStringField(ToolCall.PayloadJson, TEXT("item_id"));
	if (ItemQuery.IsEmpty()) ItemQuery = ToolCall.TargetId.TrimStartAndEnd();
	int32 Qty = FMath::Max(1, ToolCall.Quantity);
	CB_SovereigntyToolInternal::TryExtractJsonIntField(ToolCall.PayloadJson, TEXT("quantity"), Qty);
	Qty = FMath::Max(1, Qty);

	const FGameplayTag ItemTag = ResolveItemTagFlexible(ItemQuery);
	if (!ItemTag.IsValid() || NPCInv->GetItemCountByTag(ItemTag) < Qty)
	{
		OutFailureReason = TEXT("InsufficientNPCStock");
		CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("direct_trade"), TEXT("DirectTradeOrServe"), ItemQuery, false, OutFailureReason);
		return false;
	}

	int32 UnitPrice = NPCInv->GetEffectiveShopBuyPriceForTag(ItemTag, CustomerActor);
	if (UnitPrice <= 0)
	{
		int32 BasePrice = 0;
		NPCInv->GetShopBaseBuyPriceForTag(ItemTag, BasePrice);
		UnitPrice = FMath::Max(1, BasePrice > 0 ? BasePrice : 5);
	}
	const int32 TotalPrice = UnitPrice * Qty;

	if (!PlayerInv->ConsumeMoney(TotalPrice))
	{
		OutFailureReason = TEXT("ConsumePlayerMoneyFailed");
		CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("direct_trade"), TEXT("DirectTradeOrServe"), ItemQuery, false, OutFailureReason);
		return false;
	}

	const FNI_InventoryOperationResult TransferRes = NPCInv->TransferItemsByTag(PlayerInv, ItemTag, Qty);
	if (!TransferRes.bSuccess)
	{
		PlayerInv->AddMoney(TotalPrice);
		OutFailureReason = TEXT("TransferItemsByTagFailed");
		CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("direct_trade"), TEXT("DirectTradeOrServe"), ItemQuery, false, OutFailureReason);
		return false;
	}

	NPCInv->AddMoney(TotalPrice);
	if (UEGA_AgentComponent* AgentComp = NPCActor->FindComponentByClass<UEGA_AgentComponent>())
	{
		AgentComp->AdjustVitalNeedsAuthoritative(0.0f, 0.0f, 0.0f, 0.0f, TotalPrice);
	}

	TMap<FString, FString> Extra;
	Extra.Add(TEXT("item_tag"), ItemTag.ToString());
	Extra.Add(TEXT("quantity"), FString::FromInt(Qty));
	Extra.Add(TEXT("total_price"), FString::FromInt(TotalPrice));
	CB_SovereigntyToolInternal::EmitTelemetry(
		World,
		NPCId,
		TEXT("direct_trade"),
		TEXT("DirectTradeOrServe"),
		ItemQuery,
		true,
		FString::Printf(TEXT("served:%sx%d:%dg"), *ItemTag.ToString(), Qty, TotalPrice),
		Extra);
	return true;
}

bool UCB_EGAWorldSovereigntyToolHandler::ExecuteEnforceLawOrConfront(
	FName NPCId,
	AActor* NPCActor,
	AActor* CustomerActor,
	const FEGA_MCPToolCallPayload& ToolCall,
	FString& OutFailureReason)
{
	UWorld* World = BoundWorld.Get() ? BoundWorld.Get() : (IsValid(NPCActor) ? NPCActor->GetWorld() : nullptr);
	UCB_EGACombatEscalationComponent* CombatComp = IsValid(NPCActor)
		? NPCActor->FindComponentByClass<UCB_EGACombatEscalationComponent>()
		: nullptr;
	if (!IsValid(CombatComp))
	{
		OutFailureReason = TEXT("GuardCombatEscalationComponentMissing");
		return false;
	}

	FString Action = CB_SovereigntyToolInternal::ExtractJsonStringField(ToolCall.PayloadJson, TEXT("action")).ToLower();
	if (Action.IsEmpty()) Action = TEXT("engage_lethal");

	FString TargetQuery = CB_SovereigntyToolInternal::ExtractJsonStringField(ToolCall.PayloadJson, TEXT("target_id"));
	if (TargetQuery.IsEmpty()) TargetQuery = ToolCall.TargetId.TrimStartAndEnd();

	FString Reason = CB_SovereigntyToolInternal::ExtractJsonStringField(ToolCall.PayloadJson, TEXT("reason"));
	if (Reason.IsEmpty()) Reason = FString::Printf(TEXT("GuardEnforcement:%s"), *Action);

	AActor* TargetActor = nullptr;
	const FString TargetLower = TargetQuery.ToLower();
	if (TargetLower.IsEmpty() || TargetLower.Contains(TEXT("player")) || TargetLower == TEXT("self")
		|| TargetLower == TEXT("initiator") || TargetLower == TEXT("suspect") || TargetQuery.Contains(TEXT("玩家")) || TargetQuery.Contains(TEXT("外乡人")))
	{
		if (APlayerController* PC = CB_SovereigntyToolInternal::ResolveCustomerPlayerController(CustomerActor))
		{
			TargetActor = IsValid(PC->GetPawn()) ? static_cast<AActor*>(PC->GetPawn()) : CustomerActor;
		}
		else
		{
			TargetActor = CustomerActor;
		}
	}
	else
	{
		TargetActor = ResolveTownNPCByNameOrId(TargetQuery);
		if (!IsValid(TargetActor) && IsValid(CustomerActor))
		{
			if (APlayerController* PC = CB_SovereigntyToolInternal::ResolveCustomerPlayerController(CustomerActor))
			{
				TargetActor = IsValid(PC->GetPawn()) ? static_cast<AActor*>(PC->GetPawn()) : CustomerActor;
			}
			else
			{
				TargetActor = CustomerActor;
			}
		}
	}

	if (!IsValid(TargetActor) || TargetActor == NPCActor)
	{
		OutFailureReason = FString::Printf(TEXT("InvalidEnforcementTarget(%s)"), *TargetQuery);
		CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("law_enforcement"), TEXT("EnforceLawOrConfront"), TargetQuery, false, OutFailureReason);
		return false;
	}

	const bool bLethalForce = !Action.Equals(TEXT("warn"), ESearchCase::IgnoreCase);
	if (!CombatComp->RequestEnforceLawOnTarget(TargetActor, bLethalForce, Reason))
	{
		OutFailureReason = FString::Printf(TEXT("RequestEnforceLawOnTargetFailed(%s)"), *Action);
		CB_SovereigntyToolInternal::EmitTelemetry(World, NPCId, TEXT("law_enforcement"), TEXT("EnforceLawOrConfront"), TargetQuery, false, OutFailureReason);
		return false;
	}

	TMap<FString, FString> Extra;
	Extra.Add(TEXT("action"), Action);
	Extra.Add(TEXT("lethal_force"), bLethalForce ? TEXT("true") : TEXT("false"));
	Extra.Add(TEXT("reason"), Reason);
	CB_SovereigntyToolInternal::EmitTelemetry(
		World,
		NPCId,
		TEXT("law_enforcement"),
		TEXT("EnforceLawOrConfront"),
		TargetQuery.IsEmpty() ? TargetActor->GetName() : TargetQuery,
		true,
		FString::Printf(TEXT("enforced:%s:%s"), *Action, *Reason),
		Extra);
	return true;
}
