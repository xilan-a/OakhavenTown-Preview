// Copyright Cooker Project. All Rights Reserved.

#include "Solvers/EGA_SovereigntyGateSolver.h"

#include "Math/UnrealMathUtility.h"
#include "Misc/Crc.h"
#include "Ports/EGA_CorePorts.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_Tags.h"

namespace EGA_SovereigntyInternal
{
	static FString FormatRejectionDirective(const FString& ToolName, const TCHAR* ReasonCode)
	{
		const FString SafeTool = ToolName.IsEmpty() ? TEXT("UnknownTool") : ToolName;
		return FString::Printf(TEXT("[SovereigntyRejected: %s, Reason: %s]"), *SafeTool, ReasonCode);
	}

	static bool ToolNameContainsAnyToken(const FString& LowerToolName, TConstArrayView<const TCHAR*> Tokens)
	{
		for (const TCHAR* Token : Tokens)
		{
			if (Token && LowerToolName.Contains(Token, ESearchCase::CaseSensitive)) return true;
		}
		return false;
	}

	static FGameplayTag ResolveRegisteredTargetActionOrLocationTag(const FString& RawTargetId)
	{
		const FString Trimmed = RawTargetId.TrimStartAndEnd();
		if (Trimmed.IsEmpty()) return FGameplayTag();

		const FGameplayTag DirectDeserialized = FEGA_MemoryTagSerializer::DeserializeTag(Trimmed);
		if (DirectDeserialized.IsValid()) return DirectDeserialized;

		if (Trimmed.Contains(TEXT("Tavern"), ESearchCase::IgnoreCase)) return EGA_Tags::Location_Tavern;
		if (Trimmed.Contains(TEXT("Alley"), ESearchCase::IgnoreCase)) return EGA_Tags::Location_AlleyBack;
		if (Trimmed.Contains(TEXT("Blacksmith"), ESearchCase::IgnoreCase) || Trimmed.Contains(TEXT("Forge"), ESearchCase::IgnoreCase)) return EGA_Tags::Location_Blacksmith;
		if (Trimmed.Contains(TEXT("Square"), ESearchCase::IgnoreCase)) return EGA_Tags::Location_TownSquare;
		if (Trimmed.Contains(TEXT("Guard"), ESearchCase::IgnoreCase) || Trimmed.Contains(TEXT("Barracks"), ESearchCase::IgnoreCase)) return EGA_Tags::Location_GuardPost;
		return FGameplayTag();
	}
}

bool FEGA_SovereigntyArbitrationResult::IsRejected() const
{
	switch (Verdict)
	{
	case EEGA_SovereigntyVerdict::RejectedHallucinatedInventory:
	case EEGA_SovereigntyVerdict::RejectedQuestProtectedItem:
	case EEGA_SovereigntyVerdict::RejectedInvalidQuantity:
	case EEGA_SovereigntyVerdict::RejectedUnauthorizedTool:
	case EEGA_SovereigntyVerdict::RejectedNoAuthority:
		return true;
	case EEGA_SovereigntyVerdict::Approved:
	case EEGA_SovereigntyVerdict::ApprovedPriceClamped:
	case EEGA_SovereigntyVerdict::BypassedRouterOrEngineDisabled:
	default:
		return false;
	}
}

FGameplayTag FEGA_SovereigntyGateSolver::ResolveBuiltInIntentEventTag(const FString& ToolName)
{
	const FString Lower = ToolName.TrimStartAndEnd().ToLower();
	if (Lower.IsEmpty() || Lower == TEXT("none")) return FGameplayTag();

	static const TCHAR* GiftTokens[] = { TEXT("gift"), TEXT("give"), TEXT("serve"), TEXT("deliver"), TEXT("handover") };
	if (EGA_SovereigntyInternal::ToolNameContainsAnyToken(Lower, GiftTokens)) return EGA_Tags::StateTreeEvent_Intent_GiftItem;

	static const TCHAR* TradeTokens[] = { TEXT("trade"), TEXT("sell"), TEXT("haggle"), TEXT("discount"), TEXT("barter"), TEXT("price"), TEXT("shop"), TEXT("backroom"), TEXT("commission"), TEXT("craft"), TEXT("forge") };
	if (EGA_SovereigntyInternal::ToolNameContainsAnyToken(Lower, TradeTokens)) return EGA_Tags::StateTreeEvent_Intent_Trade;

	static const TCHAR* LeadTokens[] = { TEXT("lead"), TEXT("guide"), TEXT("escort"), TEXT("follow"), TEXT("navigate") };
	if (EGA_SovereigntyInternal::ToolNameContainsAnyToken(Lower, LeadTokens)) return EGA_Tags::StateTreeEvent_Intent_LeadWay;

	static const TCHAR* CombatTokens[] = { TEXT("combat"), TEXT("attack"), TEXT("hostile"), TEXT("drawweapon"), TEXT("fight"), TEXT("bribe"), TEXT("assault"), TEXT("intimidate") };
	if (EGA_SovereigntyInternal::ToolNameContainsAnyToken(Lower, CombatTokens)) return EGA_Tags::StateTreeEvent_Intent_HostileCombat;

	static const TCHAR* FleeTokens[] = { TEXT("flee"), TEXT("escape"), TEXT("runaway"), TEXT("retreat") };
	if (EGA_SovereigntyInternal::ToolNameContainsAnyToken(Lower, FleeTokens)) return EGA_Tags::StateTreeEvent_Intent_Flee;

	static const TCHAR* GuardTokens[] = { TEXT("guard"), TEXT("report"), TEXT("alert"), TEXT("alarm"), TEXT("arrest") };
	if (EGA_SovereigntyInternal::ToolNameContainsAnyToken(Lower, GuardTokens)) return EGA_Tags::StateTreeEvent_Intent_AlertGuard;

	static const TCHAR* DismissTokens[] = { TEXT("dismiss"), TEXT("refuse"), TEXT("expel"), TEXT("kickout"), TEXT("leave") };
	if (EGA_SovereigntyInternal::ToolNameContainsAnyToken(Lower, DismissTokens)) return EGA_Tags::StateTreeEvent_Intent_Dismiss;

	return EGA_Tags::StateTreeEvent_Root;
}

FEGA_MCPToolSignature FEGA_SovereigntyGateSolver::MakeGiftToolSignature(
	const FString& InToolName,
	const FString& InDescription)
{
	FEGA_MCPToolSignature Sig;
	Sig.ToolName = InToolName;
	Sig.Description = InDescription;
	Sig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_GiftItem;
	Sig.bRequiresInventoryOwnershipCheck = true;
	Sig.bRequiresPriceFloorClamp = false;
	Sig.InventoryCommitTiming = EEGA_InventoryCommitTiming::ImmediateOnApproval;
	Sig.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildSocialTradeOrGiftSteps();
	return Sig;
}

FEGA_MCPToolSignature FEGA_SovereigntyGateSolver::MakeTradeToolSignature(
	const FString& InToolName,
	bool bRequireInventoryStockCheck,
	const FString& InDescription)
{
	FEGA_MCPToolSignature Sig;
	Sig.ToolName = InToolName;
	Sig.Description = InDescription;
	Sig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Trade;
	Sig.bRequiresInventoryOwnershipCheck = bRequireInventoryStockCheck;
	Sig.bRequiresPriceFloorClamp = true;
	Sig.InventoryCommitTiming = bRequireInventoryStockCheck
		? EEGA_InventoryCommitTiming::DeferredToActionPlanStep
		: EEGA_InventoryCommitTiming::None;
	Sig.ActionPlanSteps = bRequireInventoryStockCheck
		? FEGA_ActionPlanBuilder::BuildServeDrinkSteps()
		: FEGA_ActionPlanBuilder::BuildSocialTradeOrGiftSteps();
	return Sig;
}

FEGA_SovereigntyArbitrationResult FEGA_SovereigntyGateSolver::ArbitrateToolCall(
	FName NPCId,
	FName TargetSubjectKey,
	const FEGA_MCPToolCallPayload& Payload,
	TConstArrayView<FEGA_MCPToolSignature> ActiveToolSignatures,
	const IEGA_InventoryPort* InventoryPort,
	const IEGA_QuestGuardPort* QuestGuardPort)
{
	return ArbitrateToolCall(
		NPCId,
		TargetSubjectKey,
		Payload,
		ActiveToolSignatures,
		InventoryPort,
		QuestGuardPort,
		UEGA_DeveloperSettings::GetActiveConfig());
}

FEGA_SovereigntyArbitrationResult FEGA_SovereigntyGateSolver::ArbitrateToolCall(
	FName NPCId,
	FName TargetSubjectKey,
	const FEGA_MCPToolCallPayload& Payload,
	TConstArrayView<FEGA_MCPToolSignature> ActiveToolSignatures,
	const IEGA_InventoryPort* InventoryPort,
	const IEGA_QuestGuardPort* QuestGuardPort,
	const FEGA_FeatureConfig& Config)
{
	FEGA_SovereigntyArbitrationResult Result;

	// --------------------------------------------------------------------------------------------
	// Step 0: Zero-Fake-Switch & No-Op Tool Check
	// --------------------------------------------------------------------------------------------
	const bool bRouterActive = Config.CoreAndTier.bEnableEmergentAgentEngine
		&& Config.CoreAndTier.ActiveTier != EEGA_HardwareTier::Tier0_PureStateTree
		&& Config.MCPAndSovereignty.bEnableInMemoryMCPRouter;
	if (!bRouterActive || !Payload.HasToolCall())
	{
		Result.Verdict = EEGA_SovereigntyVerdict::BypassedRouterOrEngineDisabled;
		Result.bPermittedToExecute = false;
		return Result;
	}

	const FString RequestedToolName = Payload.ToolName.TrimStartAndEnd();
	const FString RequestedToolLower = RequestedToolName.ToLower();
	const FString TrimmedTargetStr = Payload.TargetId.TrimStartAndEnd();
	const bool bHasTargetId = !TrimmedTargetStr.IsEmpty() && !TrimmedTargetStr.Equals(TEXT("none"), ESearchCase::IgnoreCase);
	const FName TargetIdName = bHasTargetId ? FName(*TrimmedTargetStr) : NAME_None;

	// --------------------------------------------------------------------------------------------
	// Gate 1: Active Mounted Tool Whitelist (Deduplicated & Hard-Capped at <= MaxActiveMCPTools <= 8)
	// --------------------------------------------------------------------------------------------
	const int32 EffectiveMaxTools = FMath::Clamp(
		Config.HarnessAndLorebook.MaxActiveMCPTools,
		1,
		HardMaxActiveMCPTools);

	const FEGA_MCPToolSignature* MatchedSignature = nullptr;
	TSet<FString> SeenWhitelistNamesLower;
	int32 AcceptedWhitelistCount = 0;

	for (const FEGA_MCPToolSignature& CandidateSig : ActiveToolSignatures)
	{
		const FString CandidateTrimmed = CandidateSig.ToolName.TrimStartAndEnd();
		if (CandidateTrimmed.IsEmpty()) continue;

		const FString CandidateLower = CandidateTrimmed.ToLower();
		if (SeenWhitelistNamesLower.Contains(CandidateLower)) continue;
		if (AcceptedWhitelistCount >= EffectiveMaxTools) break;

		SeenWhitelistNamesLower.Add(CandidateLower);
		++AcceptedWhitelistCount;

		if (CandidateLower == RequestedToolLower)
		{
			MatchedSignature = &CandidateSig;
			break;
		}
	}

	if (!MatchedSignature)
	{
		Result.Verdict = EEGA_SovereigntyVerdict::RejectedUnauthorizedTool;
		Result.bPermittedToExecute = false;
		Result.DepthZeroRejectionFeedback = EGA_SovereigntyInternal::FormatRejectionDirective(
			RequestedToolName,
			TEXT("Unauthorized_Tool"));
		return Result;
	}

	const FString CanonicalToolName = MatchedSignature->ToolName.TrimStartAndEnd();
	FGameplayTag ResolvedEventTag = MatchedSignature->IntentEventTag;
	if (!ResolvedEventTag.IsValid() || !ResolvedEventTag.MatchesTag(EGA_Tags::StateTreeEvent_Root))
	{
		ResolvedEventTag = ResolveBuiltInIntentEventTag(CanonicalToolName);
	}
	Result.ResolvedStateTreeEventTag = ResolvedEventTag;

	// Classify tool intent family strictly from explicit signature flags & resolved GameplayTag (no fragile tool-name string overrides!)
	const bool bIsTradeIntent = MatchedSignature->bRequiresPriceFloorClamp
		|| ResolvedEventTag == EGA_Tags::StateTreeEvent_Intent_Trade;
	const bool bIsGiftIntent = !bIsTradeIntent
		&& ResolvedEventTag == EGA_Tags::StateTreeEvent_Intent_GiftItem;
	const bool bNeedsInventoryOwnershipCheck = MatchedSignature->bRequiresInventoryOwnershipCheck
		|| bIsGiftIntent
		|| (MatchedSignature->InventoryCommitTiming != EEGA_InventoryCommitTiming::None);
	const bool bIsTradeOrGiftFamily = bIsGiftIntent || bIsTradeIntent || bNeedsInventoryOwnershipCheck;

	// --------------------------------------------------------------------------------------------
	// Gate 2: Main-Quest Protected Item Lock (`bEnforceQuestItemProtection`)
	// Note: Evaluated independently of `bEnableSovereigntyGate` so controlled test mode still
	// honors quest locks unless `bEnforceQuestItemProtection` is explicitly disabled!
	// --------------------------------------------------------------------------------------------
	if (Config.MCPAndSovereignty.bEnforceQuestItemProtection && !TargetIdName.IsNone() && QuestGuardPort)
	{
		if (QuestGuardPort->IsQuestProtectedItem(TargetIdName))
		{
			Result.Verdict = EEGA_SovereigntyVerdict::RejectedQuestProtectedItem;
			Result.bPermittedToExecute = false;
			Result.DepthZeroRejectionFeedback = EGA_SovereigntyInternal::FormatRejectionDirective(
				CanonicalToolName,
				TEXT("Quest_Protected_Item"));
			return Result;
		}
	}

	// Sanitize baseline quantity
	int32 EffectiveQuantity = Payload.Quantity;
	if (!bIsTradeOrGiftFamily)
	{
		EffectiveQuantity = FMath::Max(0, Payload.Quantity);
	}
	else if (bIsTradeIntent && !bNeedsInventoryOwnershipCheck && Payload.Quantity == 0)
	{
		// Price quote / haggle / open-trade calls frequently omit explicit stack count (defaulting Quantity=0 -> 1 unit quote)
		EffectiveQuantity = TargetIdName.IsNone() ? 0 : 1;
	}

	// --------------------------------------------------------------------------------------------
	// Gate 3: Anti-Hallucination Real Inventory Existence & Quantity Bounds (`bEnableSovereigntyGate`)
	// --------------------------------------------------------------------------------------------
	if (Config.MCPAndSovereignty.bEnableSovereigntyGate && bIsTradeOrGiftFamily)
	{
		if (Payload.Quantity < 0 || (bNeedsInventoryOwnershipCheck && EffectiveQuantity <= 0))
		{
			Result.Verdict = EEGA_SovereigntyVerdict::RejectedInvalidQuantity;
			Result.bPermittedToExecute = false;
			Result.DepthZeroRejectionFeedback = EGA_SovereigntyInternal::FormatRejectionDirective(
				CanonicalToolName,
				TEXT("Invalid_Quantity"));
			return Result;
		}

		if (bNeedsInventoryOwnershipCheck)
		{
			if (TargetIdName.IsNone() || !InventoryPort || !InventoryPort->HasItem(TargetIdName, EffectiveQuantity))
			{
				Result.Verdict = EEGA_SovereigntyVerdict::RejectedHallucinatedInventory;
				Result.bPermittedToExecute = false;
				Result.DepthZeroRejectionFeedback = EGA_SovereigntyInternal::FormatRejectionDirective(
					CanonicalToolName,
					TEXT("Item_Not_In_NPC_Inventory"));
				return Result;
			}
		}

		if (bIsGiftIntent)
		{
			const int32 MaxGiftQty = FMath::Max(1, Config.MCPAndSovereignty.MaxSingleGiftQuantity);
			if (EffectiveQuantity > MaxGiftQty)
			{
				Result.Verdict = EEGA_SovereigntyVerdict::RejectedInvalidQuantity;
				Result.bPermittedToExecute = false;
				Result.DepthZeroRejectionFeedback = EGA_SovereigntyInternal::FormatRejectionDirective(
					CanonicalToolName,
					TEXT("Exceeds_Max_Single_Gift_Quantity"));
				return Result;
			}
		}
	}
	else if (!Config.MCPAndSovereignty.bEnableSovereigntyGate && bIsTradeOrGiftFamily)
	{
		EffectiveQuantity = FMath::Max(0, EffectiveQuantity);
	}

	// --------------------------------------------------------------------------------------------
	// Gate 4: Anti-Exploit Trade Price Floor Clamp (`MinTradePriceFloorRatio`, default 0.80f)
	// --------------------------------------------------------------------------------------------
	float BaseUnitCost = 0.0f;
	float FinalUnitPrice = 0.0f;
	bool bWasPriceClamped = false;

	if (bIsTradeIntent)
	{
		if (InventoryPort && !TargetIdName.IsNone())
		{
			BaseUnitCost = FMath::Max(0.0f, InventoryPort->QueryItemBaseCost(TargetIdName));
		}

		const float SanitizedProposedRatio = FMath::Max(0.0f, Payload.UnitPriceRatio);
		if (Config.MCPAndSovereignty.bEnableSovereigntyGate)
		{
			const float FloorRatio = FMath::Clamp(Config.MCPAndSovereignty.MinTradePriceFloorRatio, 0.0f, 1.0f);
			if (BaseUnitCost > KINDA_SMALL_NUMBER)
			{
				const float ProposedUnitPrice = SanitizedProposedRatio * BaseUnitCost;
				const float MinAllowedUnitPrice = BaseUnitCost * FloorRatio;
				if (ProposedUnitPrice + 1.0e-4f < MinAllowedUnitPrice)
				{
					bWasPriceClamped = true;
					FinalUnitPrice = MinAllowedUnitPrice;
				}
				else
				{
					FinalUnitPrice = ProposedUnitPrice;
				}
			}
			else if (MatchedSignature->bRequiresPriceFloorClamp && SanitizedProposedRatio + 1.0e-4f < FloorRatio)
			{
				bWasPriceClamped = true;
				FinalUnitPrice = 0.0f;
			}
		}
		else
		{
			FinalUnitPrice = SanitizedProposedRatio * BaseUnitCost;
		}
	}

	// --------------------------------------------------------------------------------------------
	// Step 5: Construct Non-Sliced Polymorphic `FInstancedStruct` Payload (`AGENTS.md` Pitfall #6)
	// --------------------------------------------------------------------------------------------
	Result.Verdict = bWasPriceClamped
		? EEGA_SovereigntyVerdict::ApprovedPriceClamped
		: EEGA_SovereigntyVerdict::Approved;
	Result.bPermittedToExecute = true;
	Result.SanitizedQuantity = EffectiveQuantity;
	Result.ClampedUnitPrice = FinalUnitPrice;

	// Explicit InventoryCommitTiming declared directly on FEGA_MCPToolSignature (zero AutoLegacy / string guessing!)
	const EEGA_InventoryCommitTiming ResolvedCommitTiming = MatchedSignature->InventoryCommitTiming;

	if (bIsTradeOrGiftFamily)
	{
		FEGA_TradeOrGiftIntentPayload TradePayload;
		TradePayload.NPCId = NPCId;
		TradePayload.TargetSubjectKey = TargetSubjectKey;
		TradePayload.ToolName = CanonicalToolName;
		TradePayload.ItemOrTargetId = TargetIdName;
		TradePayload.Quantity = EffectiveQuantity;
		TradePayload.FinalUnitPrice = FinalUnitPrice;
		TradePayload.ExtraPayloadJson = Payload.PayloadJson;
		TradePayload.InventoryCommitTiming = ResolvedCommitTiming;
		TradePayload.ActionPlanSteps = MatchedSignature->ActionPlanSteps;
		TradePayload.bReturnToWorkStationOnFailure = MatchedSignature->bReturnToWorkStationOnFailure;
		TradePayload.bProactiveSpeakOnFailure = MatchedSignature->bProactiveSpeakOnFailure;
		TradePayload.bIsGift = bIsGiftIntent;
		TradePayload.bWasPriceClamped = bWasPriceClamped;
		TradePayload.BaseUnitCost = BaseUnitCost;

		Result.IntentPayload = MakeIntentPayloadInstanced<FEGA_TradeOrGiftIntentPayload>(TradePayload);
	}
	else
	{
		FEGA_NavigationOrActionIntentPayload ActionPayload;
		ActionPayload.NPCId = NPCId;
		ActionPayload.TargetSubjectKey = TargetSubjectKey;
		ActionPayload.ToolName = CanonicalToolName;
		ActionPayload.ItemOrTargetId = TargetIdName;
		ActionPayload.Quantity = EffectiveQuantity;
		ActionPayload.FinalUnitPrice = 0.0f;
		ActionPayload.ExtraPayloadJson = Payload.PayloadJson;
		ActionPayload.InventoryCommitTiming = ResolvedCommitTiming;
		ActionPayload.ActionPlanSteps = MatchedSignature->ActionPlanSteps;
		ActionPayload.bReturnToWorkStationOnFailure = MatchedSignature->bReturnToWorkStationOnFailure;
		ActionPayload.bProactiveSpeakOnFailure = MatchedSignature->bProactiveSpeakOnFailure;
		ActionPayload.DestinationOrActionTag = EGA_SovereigntyInternal::ResolveRegisteredTargetActionOrLocationTag(TrimmedTargetStr);

		Result.IntentPayload = MakeIntentPayloadInstanced<FEGA_NavigationOrActionIntentPayload>(ActionPayload);
	}

	return Result;
}

bool FEGA_SovereigntyGateSolver::ValidateCommitmentProposal(
	const FEGA_CommitmentProposal& Proposal,
	int32 CurrentDay,
	float CurrentHour,
	const FGameplayTagContainer& PromisorKnowledgeTags,
	FEGA_CommitmentRow& OutValidatedRow,
	FString& OutRejectionReason)
{
	OutValidatedRow = FEGA_CommitmentRow();
	OutRejectionReason.Reset();

	if (Proposal.PromisorId.IsNone() || Proposal.PromiseeKey.IsNone())
	{
		OutRejectionReason = TEXT("InvalidPromisorOrPromisee");
		return false;
	}

	if (Proposal.PromisorId == Proposal.PromiseeKey)
	{
		OutRejectionReason = TEXT("SelfCommitmentForbidden");
		return false;
	}

	if (Proposal.Quantity < 1 || Proposal.Quantity > 99)
	{
		OutRejectionReason = TEXT("QuantityOutOfRange");
		return false;
	}

	if (Proposal.AgreedPrice < 0)
	{
		OutRejectionReason = TEXT("NegativeAgreedPrice");
		return false;
	}

	if (!FMath::IsFinite(Proposal.DueHour) || Proposal.DueHour < 0.0f || Proposal.DueHour > 24.0f)
	{
		OutRejectionReason = TEXT("DueHourOutOfRange");
		return false;
	}

	if (Proposal.DueDay < CurrentDay || Proposal.DueDay > CurrentDay + 14)
	{
		OutRejectionReason = TEXT("DueDayOutOfRange");
		return false;
	}

	if (Proposal.DueDay == CurrentDay && FMath::IsFinite(CurrentHour) && Proposal.DueHour <= CurrentHour)
	{
		OutRejectionReason = TEXT("DueTimeAlreadyPassed");
		return false;
	}

	if (Proposal.Kind == EEGA_CommitmentKind::CraftOrder)
	{
		if (!PromisorKnowledgeTags.HasTag(EGA_Tags::Knowledge_MasterCraftsman))
		{
			OutRejectionReason = TEXT("CraftOrderRequiresMasterCraftsman");
			return false;
		}
		if (Proposal.ItemId.IsNone())
		{
			OutRejectionReason = TEXT("CraftOrderRequiresItemId");
			return false;
		}
	}

	const int32 DueHourTenths = FMath::RoundToInt(Proposal.DueHour * 10.0f);
	const FString CanonicalTuple = FString::Printf(
		TEXT("%s|%s|%d|%s|%d|%d|%s|%d|%d|%s"),
		*Proposal.PromisorId.ToString(),
		*Proposal.PromiseeKey.ToString(),
		static_cast<int32>(Proposal.Kind),
		*Proposal.ItemId.ToString(),
		Proposal.Quantity,
		Proposal.AgreedPrice,
		*FEGA_MemoryTagSerializer::SerializeTag(Proposal.LocationTag),
		Proposal.DueDay,
		DueHourTenths,
		*Proposal.Notes);
	const uint32 DeterministicHash = FCrc::StrCrc32(*CanonicalTuple);

	OutValidatedRow.CommitmentId = FString::Printf(
		TEXT("Commit_D%d_%s_%s_%08X"),
		CurrentDay,
		*Proposal.PromisorId.ToString(),
		*Proposal.PromiseeKey.ToString(),
		DeterministicHash);
	OutValidatedRow.PromisorId = Proposal.PromisorId;
	OutValidatedRow.PromiseeKey = Proposal.PromiseeKey;
	OutValidatedRow.Kind = Proposal.Kind;
	OutValidatedRow.ItemId = Proposal.ItemId;
	OutValidatedRow.Quantity = Proposal.Quantity;
	OutValidatedRow.AgreedPrice = Proposal.AgreedPrice;
	OutValidatedRow.LocationTag = Proposal.LocationTag;
	OutValidatedRow.DueDay = Proposal.DueDay;
	OutValidatedRow.DueHour = Proposal.DueHour;
	OutValidatedRow.Status = EEGA_CommitmentStatus::Active;
	OutValidatedRow.Notes = Proposal.Notes;
	OutValidatedRow.CreatedDay = CurrentDay;
	return true;
}
