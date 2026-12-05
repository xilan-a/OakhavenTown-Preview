// Copyright Cooker Project. All Rights Reserved.

#include "Subsystems/EGA_HarnessWorldSubsystem.h"

#include "AIController.h"
#include "Components/ActorComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SensoryTranscriberComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_LorebookDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "EmbodiedGameAgent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/DateTime.h"
#include "Misc/ScopeLock.h"
#include "Modules/EGA_LocalInferenceModules.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "SaveGame/EGA_MemorySaveGame.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_ContextualEvidenceRetriever.h"
#include "Solvers/EGA_SchemaCompiler.h"
#include "Subsystems/EGA_LiveTelemetryWorldSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Subsystems/EGA_ToolsetRegistrySubsystem.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_Tags.h"
#include "Types/EGA_ToolsetTypes.h"

namespace EGA_HarnessInternal
{
	static FCriticalSection GCardRegistryMutex;
	static TMap<FName, TWeakObjectPtr<const UEGA_CharacterCardDataAsset>> GCardRegistryByNPCId;

	static void CacheCharacterCardStatic(FName NPCId, const UEGA_CharacterCardDataAsset* Card)
	{
		if (NPCId.IsNone() || !IsValid(Card)) return;
		FScopeLock Lock(&GCardRegistryMutex);
		GCardRegistryByNPCId.Add(NPCId, Card);
	}

	static const UEGA_CharacterCardDataAsset* LookupCharacterCardStatic(FName NPCId)
	{
		if (NPCId.IsNone()) return nullptr;
		FScopeLock Lock(&GCardRegistryMutex);
		if (const TWeakObjectPtr<const UEGA_CharacterCardDataAsset>* Found = GCardRegistryByNPCId.Find(NPCId))
		{
			if (const UEGA_CharacterCardDataAsset* LiveCard = Found->Get(); IsValid(LiveCard)) return LiveCard;
		}
		return nullptr;
	}

	static UEGA_AgentComponent* FindAgentComponentByNPCId(const UWorld* World, FName NPCId)
	{
		if (!IsValid(World) || NPCId.IsNone()) return nullptr;
		for (TActorIterator<AActor> It(const_cast<UWorld*>(World)); It; ++It)
		{
			AActor* Actor = *It;
			if (!IsValid(Actor)) continue;
			UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>();
			if (IsValid(AgentComp) && AgentComp->ResolveEffectiveNPCId() == NPCId) return AgentComp;
		}
		return nullptr;
	}

	static FString FormatSocialGraphSummaryForContext(const UWorld* World, FName SelfNPCId, FName FocusSubjectId)
	{
		if (!IsValid(World) || SelfNPCId.IsNone()) return FString();
		const UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(World);
		if (!IsValid(MCPBridge)) return FString();
		const IEGA_SocialGraphPort* SocialPort = MCPBridge->GetSocialGraphPort().GetInterface();
		if (!SocialPort) return FString();

		auto FormatCompactEdge = [](const FEGA_SocialRelationSnapshot& Snap, bool bIncludeTags) -> FString
		{
			FString Str = FString::Printf(TEXT("%s(Aff=%.0f,Tr=%.0f"), *Snap.TargetEntityId.ToString(), Snap.Affinity, Snap.Trust);
			if (Snap.Fear >= 1.0f) Str += FString::Printf(TEXT(",Fear=%.0f"), Snap.Fear);
			if (Snap.DebtCoins != 0) Str += FString::Printf(TEXT(",Debt=%d"), Snap.DebtCoins);
			if (bIncludeTags && !Snap.RelationTags.IsEmpty()) Str += FString::Printf(TEXT(",%s"), *Snap.RelationTags.ToStringSimple());
			Str += TEXT(")");
			return Str;
		};

		TArray<FString> Parts;
		if (!FocusSubjectId.IsNone() && FocusSubjectId != SelfNPCId)
		{
			const FEGA_SocialRelationSnapshot FocusSnap = SocialPort->GetRelation(SelfNPCId, FocusSubjectId);
			if (FocusSnap.bHasPersistedEdge)
			{
				Parts.Add(FString::Printf(TEXT("Target=%s"), *FormatCompactEdge(FocusSnap, true)));
			}
		}

		const TArray<FEGA_SocialRelationSnapshot> TopRelations = SocialPort->GetTopRelations(SelfNPCId, 3, true);
		if (TopRelations.Num() > 0)
		{
			TArray<FString> OtherParts;
			for (const FEGA_SocialRelationSnapshot& Snap : TopRelations)
			{
				if (!Snap.bHasPersistedEdge || Snap.TargetEntityId.IsNone() || Snap.TargetEntityId == FocusSubjectId) continue;
				OtherParts.Add(FormatCompactEdge(Snap, false));
				if (OtherParts.Num() >= 2) break;
			}
			if (OtherParts.Num() > 0)
			{
				Parts.Add(FString::Printf(TEXT("Top=[%s]"), *FString::Join(OtherParts, TEXT("; "))));
			}
		}

		return FString::Join(Parts, TEXT(" | "));
	}

	static FName ExtractToolsetNameFromArgsJson(const FString& ArgsJson)
	{
		if (ArgsJson.IsEmpty()) return NAME_None;
		TSharedPtr<FJsonObject> Obj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ArgsJson);
		if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid()) return NAME_None;

		FString NameStr;
		if (Obj->TryGetStringField(TEXT("toolset_name"), NameStr)
			|| Obj->TryGetStringField(TEXT("ToolsetName"), NameStr)
			|| Obj->TryGetStringField(TEXT("name"), NameStr))
		{
			NameStr.TrimStartAndEndInline();
			return NameStr.IsEmpty() ? NAME_None : FName(*NameStr);
		}
		return NAME_None;
	}

	static bool TryExtractCommittedPlanStep(const FString& ArgsJson, FEGA_AutonomousPlanOutput& OutPlan)
	{
		if (ArgsJson.IsEmpty()) return false;
		TSharedPtr<FJsonObject> Obj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ArgsJson);
		if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid()) return false;

		FEGA_AutonomousPlanStepOutput Step;
		Obj->TryGetStringField(TEXT("primitive_tool"), Step.PrimitiveTool);
		Obj->TryGetStringField(TEXT("target_id"), Step.TargetId);
		Obj->TryGetStringField(TEXT("action_arg"), Step.ActionArg);
		if (!Obj->TryGetStringField(TEXT("gait"), Step.Gait) || Step.Gait.IsEmpty()) Step.Gait = TEXT("walk");
		double Dur = 4.0;
		if (Obj->TryGetNumberField(TEXT("expected_duration"), Dur)) Step.ExpectedDuration = static_cast<float>(Dur);
		if (Step.PrimitiveTool.IsEmpty()) return false;

		FString Motivation;
		Obj->TryGetStringField(TEXT("motivation"), Motivation);
		if (!Motivation.IsEmpty()) OutPlan.CurrentMotivation = Motivation;
		OutPlan.PlanSteps.Add(MoveTemp(Step));
		OutPlan.SanitizeInPlace();
		return true;
	}

	static FString UnwrapCleanUtteranceFromSandwich(const FString& PotentiallyWrapped)
	{
		if (PotentiallyWrapped.IsEmpty()) return FString();
		const int32 BracketQuote = PotentiallyWrapped.Find(TEXT("]: \""), ESearchCase::CaseSensitive);
		const int32 ColonQuote = (BracketQuote == INDEX_NONE)
			? PotentiallyWrapped.Find(TEXT("\": \""), ESearchCase::CaseSensitive)
			: INDEX_NONE;
		const int32 ContentStart = (BracketQuote != INDEX_NONE)
			? (BracketQuote + 4)
			: ((ColonQuote != INDEX_NONE) ? (ColonQuote + 4) : INDEX_NONE);
		if (ContentStart != INDEX_NONE && ContentStart <= PotentiallyWrapped.Len())
		{
			int32 CloseMarker = PotentiallyWrapped.Find(TEXT("\" [EndUtterance"), ESearchCase::CaseSensitive, ESearchDir::FromStart, ContentStart);
			if (CloseMarker == INDEX_NONE)
			{
				CloseMarker = PotentiallyWrapped.Find(TEXT("\" ["), ESearchCase::CaseSensitive, ESearchDir::FromStart, ContentStart);
			}
			if (CloseMarker != INDEX_NONE && CloseMarker >= ContentStart)
			{
				return PotentiallyWrapped.Mid(ContentStart, CloseMarker - ContentStart).TrimStartAndEnd();
			}
		}
		return FEGA_PromptAssembler::StripThinkAndHiddenTraces(PotentiallyWrapped);
	}

	static FString FormatRecentDialogueContext(const TArray<FEGA_DialogueTurnRecord>& History, int32 MaxTurns = 4)
	{
		if (History.IsEmpty()) return FString();
		const int32 StartIdx = FMath::Max(0, History.Num() - FMath::Max(1, MaxTurns));
		TArray<FString> Lines;
		Lines.Reserve(History.Num() - StartIdx);
		for (int32 Idx = StartIdx; Idx < History.Num(); ++Idx)
		{
			const FEGA_DialogueTurnRecord Clean = History[Idx].MakeSanitizedCopy();
			if (Clean.VisibleSpeech.IsEmpty()) continue;
			Lines.Add(FString::Printf(TEXT("[%s]: %s"), *Clean.SpeakerId.ToString(), *Clean.VisibleSpeech));
		}
		return FString::Join(Lines, TEXT("\n"));
	}

	static void ExecutePrioritizedReActStepCalls(
		UEGA_ToolsetRegistrySubsystem* ToolsetReg,
		const FEGA_ToolCallContext& ToolCtx,
		int32 StepIndex,
		const FString& Thought,
		const TArray<FEGA_ReActToolCallSpec>& RawCalls,
		TSet<FName>& InOutExpandedToolsets,
		TArray<FString>& InOutScratchpadLines,
		TArray<FEGA_ReActTraceEntry>& InOutTrace,
		FEGA_AutonomousPlanOutput* OptionalFallbackPlan = nullptr,
		bool* bOutHadSuccessfulMutatingTool = nullptr)
	{
		if (bOutHadSuccessfulMutatingTool) *bOutHadSuccessfulMutatingTool = false;
		if (!IsValid(ToolsetReg) || RawCalls.IsEmpty()) return;

		// Prioritize discovery/expansion calls (`describe_toolset`, `list_toolsets`) FIRST so expansions are NEVER dropped!
		TArray<FEGA_ReActToolCallSpec> OrderedCalls;
		OrderedCalls.Reserve(RawCalls.Num());
		for (const FEGA_ReActToolCallSpec& Call : RawCalls)
		{
			if (Call.Tool.Equals(TEXT("describe_toolset"), ESearchCase::IgnoreCase)
				|| Call.Tool.Equals(TEXT("list_toolsets"), ESearchCase::IgnoreCase))
			{
				OrderedCalls.Add(Call);
			}
		}
		for (const FEGA_ReActToolCallSpec& Call : RawCalls)
		{
			if (!Call.Tool.Equals(TEXT("describe_toolset"), ESearchCase::IgnoreCase)
				&& !Call.Tool.Equals(TEXT("list_toolsets"), ESearchCase::IgnoreCase))
			{
				OrderedCalls.Add(Call);
			}
		}

		constexpr int32 HardMaxCallsPerStep = 8;
		const int32 ExecuteCount = FMath::Min(HardMaxCallsPerStep, OrderedCalls.Num());
		for (int32 CallIdx = 0; CallIdx < ExecuteCount; ++CallIdx)
		{
			const FEGA_ReActToolCallSpec& Call = OrderedCalls[CallIdx];
			FEGA_ToolSchema MatchedSchema;
			const bool bHasSchema = ToolsetReg->TryFindToolSchema(Call.Tool, MatchedSchema);
			const bool bIsReadTool = bHasSchema && MatchedSchema.AccessMode == EEGA_ToolAccessMode::Read;
			const FEGA_ToolExecutionOutcome Outcome = ToolsetReg->ExecuteToolCall(ToolCtx, Call.Tool, Call.ArgsJson);

			FEGA_ReActTraceEntry TraceEntry;
			TraceEntry.StepIndex = StepIndex;
			TraceEntry.Thought = Thought;
			TraceEntry.ToolName = Call.Tool;
			TraceEntry.ArgsJson = Call.ArgsJson;
			TraceEntry.Outcome = Outcome;
			InOutTrace.Add(TraceEntry);

			if (Outcome.bSuccess && bOutHadSuccessfulMutatingTool)
			{
				if (bHasSchema && MatchedSchema.AccessMode != EEGA_ToolAccessMode::Read)
				{
					*bOutHadSuccessfulMutatingTool = true;
				}
				else if (Outcome.bTriggersEmbodiedAction)
				{
					*bOutHadSuccessfulMutatingTool = true;
				}
			}

			if (Call.Tool.Equals(TEXT("describe_toolset"), ESearchCase::IgnoreCase) && Outcome.bSuccess)
			{
				const FName ExpandedName = ExtractToolsetNameFromArgsJson(Call.ArgsJson);
				if (!ExpandedName.IsNone())
				{
					InOutExpandedToolsets.Add(ExpandedName);
					InOutScratchpadLines.Add(FString::Printf(
						TEXT("Step%d Tool=describe_toolset -> {\"ok\":true,\"expanded_toolset\":\"%s\"}"),
						StepIndex,
						*ExpandedName.ToString()));
					continue;
				}
			}
			else if (OptionalFallbackPlan
				&& (Call.Tool.Equals(TEXT("commit_embodied_plan"), ESearchCase::IgnoreCase)
					|| Call.Tool.Equals(TEXT("body_execute_action"), ESearchCase::IgnoreCase))
				&& Outcome.bSuccess)
			{
				TryExtractCommittedPlanStep(Call.ArgsJson, *OptionalFallbackPlan);
			}

			FString CompactPayload = Outcome.ResultJson.TrimStartAndEnd();
			const bool bAlreadyStructuredEnvelope = CompactPayload.StartsWith(TEXT("{"))
				&& CompactPayload.Contains(TEXT("\"ok\":"), ESearchCase::IgnoreCase);
			if (!bAlreadyStructuredEnvelope)
			{
				CompactPayload = FString::Printf(
					TEXT("{\"ok\":%s,\"error_code\":\"%s\",\"data\":%s}"),
					Outcome.bSuccess ? TEXT("true") : TEXT("false"),
					*Outcome.ErrorCode,
					CompactPayload.IsEmpty() ? TEXT("{}") : *CompactPayload);
			}
			auto CompactVerboseJsonFloats = [](const FString& InJson) -> FString
			{
				FString Out;
				Out.Reserve(InJson.Len());
				bool bInString = false;
				bool bEscaped = false;
				const int32 Len = InJson.Len();
				for (int32 Idx = 0; Idx < Len; ++Idx)
				{
					const TCHAR Ch = InJson[Idx];
					if (bInString)
					{
						Out.AppendChar(Ch);
						if (bEscaped) { bEscaped = false; }
						else if (Ch == TEXT('\\')) { bEscaped = true; }
						else if (Ch == TEXT('"')) { bInString = false; }
						continue;
					}
					if (Ch == TEXT('"'))
					{
						bInString = true;
						Out.AppendChar(Ch);
						continue;
					}
					if (Ch == TEXT('.') && Idx > 0 && FChar::IsDigit(InJson[Idx - 1]))
					{
						int32 EndFrac = Idx + 1;
						while (EndFrac < Len && FChar::IsDigit(InJson[EndFrac])) ++EndFrac;
						const int32 FracDigits = EndFrac - (Idx + 1);
						if (FracDigits >= 4 && (EndFrac >= Len || (InJson[EndFrac] != TEXT('e') && InJson[EndFrac] != TEXT('E'))))
						{
							int32 StartNum = Idx - 1;
							while (StartNum > 0 && FChar::IsDigit(InJson[StartNum - 1])) --StartNum;
							if (StartNum > 0 && InJson[StartNum - 1] == TEXT('-')) --StartNum;
							const int32 IntPartLen = Idx - StartNum;
							const FString RawNum = InJson.Mid(StartNum, EndFrac - StartNum);
							const double Val = FCString::Atod(*RawNum);
							FString Rounded = FString::Printf(TEXT("%.2f"), Val);
							while (Rounded.EndsWith(TEXT("0"))) Rounded.LeftChopInline(1, EAllowShrinking::No);
							if (Rounded.EndsWith(TEXT("."))) Rounded.LeftChopInline(1, EAllowShrinking::No);
							if (Rounded == TEXT("-0")) Rounded = TEXT("0");
							Out.LeftChopInline(IntPartLen, EAllowShrinking::No);
							Out.Append(Rounded);
							Idx = EndFrac - 1;
							continue;
						}
					}
					Out.AppendChar(Ch);
				}
				return Out;
			};
			CompactPayload = CompactVerboseJsonFloats(CompactPayload);

			// EGA v4.1.2: preserve full compact JSON tool payloads up to 480c in Interactive/Peer mode so critical
			// fields (quantity, available_stock, debt_coins) never get chopped mid-field, and 640c in Autonomous mode.
			const int32 MaxLinePayloadChars = (ToolCtx.BrainMode == EEGA_BrainMode::Interactive) ? 480 : 640;
			if (CompactPayload.Len() > MaxLinePayloadChars)
			{
				CompactPayload = CompactPayload.Left(MaxLinePayloadChars - 3) + TEXT("...");
			}
			InOutScratchpadLines.Add(FString::Printf(
				TEXT("Step%d Tool=%s -> %s"),
				StepIndex,
				*Call.Tool,
				*CompactPayload));

			// EGA v5.0.2 [P1-14]: If a prerequisite Read tool failed and ANY subsequent call in this batch is a
			// Write/Execute mutation, abort the remainder of the batch so the brain sees the failed Read first!
			if (!Outcome.bSuccess && bIsReadTool && (CallIdx + 1 < ExecuteCount))
			{
				bool bHasDependentMutation = false;
				for (int32 NextIdx = CallIdx + 1; NextIdx < ExecuteCount; ++NextIdx)
				{
					FEGA_ToolSchema NextSchema;
					if (!ToolsetReg->TryFindToolSchema(OrderedCalls[NextIdx].Tool, NextSchema)
						|| NextSchema.AccessMode != EEGA_ToolAccessMode::Read)
					{
						bHasDependentMutation = true;
						break;
					}
				}
				if (bHasDependentMutation)
				{
					InOutScratchpadLines.Add(FString::Printf(
						TEXT("Step%d BatchHalted -> {\"ok\":false,\"reason\":\"PrerequisiteReadFailed\",\"failed_tool\":\"%s\"}"),
						StepIndex,
						*Call.Tool));
					break;
				}
			}
		}

		if (OrderedCalls.Num() > HardMaxCallsPerStep)
		{
			TArray<FString> DeferredNames;
			for (int32 DeferredIdx = HardMaxCallsPerStep; DeferredIdx < OrderedCalls.Num(); ++DeferredIdx)
			{
				DeferredNames.Add(OrderedCalls[DeferredIdx].Tool);
			}
			InOutScratchpadLines.Add(FString::Printf(
				TEXT("Step%d [DeferredCalls]: Per-step limit (%d) reached; deferred %d call(s) [%s]. Re-issue in the next step if still needed."),
				StepIndex,
				HardMaxCallsPerStep,
				DeferredNames.Num(),
				*FString::Join(DeferredNames, TEXT(", "))));
		}
	}

	static IEGA_AppearancePort* FindAppearancePortOnActor(AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (IEGA_AppearancePort* DirectPort = Cast<IEGA_AppearancePort>(Actor)) return DirectPort;

		UActorComponent* MatchingComp = Actor->FindComponentByInterface(UEGA_AppearancePort::StaticClass());
		return MatchingComp ? Cast<IEGA_AppearancePort>(MatchingComp) : nullptr;
	}

	static IEGA_InventoryPort* FindInventoryPortOnActor(AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (IEGA_InventoryPort* DirectPort = Cast<IEGA_InventoryPort>(Actor)) return DirectPort;

		UActorComponent* MatchingComp = Actor->FindComponentByInterface(UEGA_InventoryPort::StaticClass());
		return MatchingComp ? Cast<IEGA_InventoryPort>(MatchingComp) : nullptr;
	}

	static FString FormatHeldEvidenceSummary(const FEGA_HeldEvidenceDescriptor& Desc)
	{
		if (Desc.ItemId.IsNone() && Desc.HiddenMetadataSummary.IsEmpty() && Desc.DisplayName.IsEmpty()) return FString();

		const FString Label = !Desc.DisplayName.IsEmpty() ? Desc.DisplayName.ToString() : Desc.ItemId.ToString();
		if (!Desc.HiddenMetadataSummary.IsEmpty()) return FString::Printf(TEXT("%s (%s)"), *Label, *Desc.HiddenMetadataSummary);
		return Label;
	}

	static bool PropagateDirectedEncounterGossip(
		UEGA_MemorySubsystem* MemorySub,
		FName SenderId,
		FName ReceiverId,
		const TMap<FName, FEGA_NPCSpatialState>& SpatialStates,
		bool bUsePersonaBiasedGossip,
		int32 EffectiveDay,
		int32* OutTransferred,
		int32* OutConflicts)
	{
		if (!IsValid(MemorySub)) return false;

		FGameplayTag SenderArchetypeTag;
		if (bUsePersonaBiasedGossip)
		{
			if (const FEGA_NPCSpatialState* SenderSpatial = SpatialStates.Find(SenderId))
			{
				if (SenderSpatial->ArchetypeStyleTag.IsValid())
				{
					SenderArchetypeTag = SenderSpatial->ArchetypeStyleTag;
				}
			}
		}

		if (SenderArchetypeTag.IsValid())
		{
			return MemorySub->PropagateEncounterGossipWithPersonaBias(
				SenderId,
				SenderArchetypeTag,
				ReceiverId,
				EffectiveDay,
				OutTransferred,
				OutConflicts);
		}

		return MemorySub->PropagateEncounterGossip(
			SenderId,
			ReceiverId,
			EffectiveDay,
			OutTransferred,
			OutConflicts);
	}

	static FString FormatOpenCommitmentsSummaryForNPC(const UEGA_MemorySubsystem* MemorySub, FName NPCId)
	{
		if (!IsValid(MemorySub) || !MemorySub->IsMemorySystemEnabled() || NPCId.IsNone()) return FString();

		TArray<FEGA_CommitmentRow> CombinedRows = MemorySub->GetCommitmentsForPromisor(NPCId, /*bOnlyOpen=*/true);
		const TArray<FEGA_CommitmentRow> PromiseeRows = MemorySub->GetCommitmentsForPromisee(NPCId, /*bOnlyOpen=*/true);

		TSet<FString> SeenIds;
		for (const FEGA_CommitmentRow& Row : CombinedRows) SeenIds.Add(Row.CommitmentId);
		for (const FEGA_CommitmentRow& Row : PromiseeRows)
		{
			if (!SeenIds.Contains(Row.CommitmentId))
			{
				SeenIds.Add(Row.CommitmentId);
				CombinedRows.Add(Row);
			}
		}
		if (CombinedRows.IsEmpty()) return FString();

		TArray<FString> Parts;
		Parts.Reserve(FMath::Min(CombinedRows.Num(), 6));
		for (int32 Idx = 0; Idx < CombinedRows.Num() && Parts.Num() < 6; ++Idx)
		{
			const FEGA_CommitmentRow& Row = CombinedRows[Idx];
			if (!Row.IsOpenCommitment()) continue;

			const TCHAR* StatusLabel = (Row.Status == EEGA_CommitmentStatus::ReadyToClaim) ? TEXT("待交付/已备好") : TEXT("进行中");
			const FString ItemLabel = Row.ItemId.IsNone() ? TEXT("约定事项") : Row.ItemId.ToString();
			const FString NotePart = Row.Notes.IsEmpty() ? FString() : FString::Printf(TEXT("(%s)"), *Row.Notes);
			Parts.Add(FString::Printf(
				TEXT("[%s] %s->%s: %s x%d 价%d 第%d日%.0f时 %s%s"),
				*Row.CommitmentId,
				*Row.PromisorId.ToString(),
				*Row.PromiseeKey.ToString(),
				*ItemLabel,
				Row.Quantity,
				Row.AgreedPrice,
				Row.DueDay,
				Row.DueHour,
				StatusLabel,
				*NotePart));
		}

		return FString::Join(Parts, TEXT(" | "));
	}

	static int32 PropagatePairwiseGossipBetweenNPCs(
		UEGA_MemorySubsystem* MemorySub,
		const TArray<TPair<FName, FVector>>& EligibleNPCs,
		const TMap<FName, FEGA_NPCSpatialState>& SpatialStates,
		bool bUsePersonaBiasedGossip,
		int32 EffectiveDay,
		float EncounterRadiusCm)
	{
		if (!IsValid(MemorySub) || EligibleNPCs.Num() < 2 || EncounterRadiusCm <= 0.0f) return 0;

		const double MaxEncounterDistSq = FMath::Square(static_cast<double>(EncounterRadiusCm));
		int32 TotalPropagations = 0;

		for (int32 FirstIdx = 0; FirstIdx < EligibleNPCs.Num(); ++FirstIdx)
		{
			for (int32 SecondIdx = FirstIdx + 1; SecondIdx < EligibleNPCs.Num(); ++SecondIdx)
			{
				const double DistSq = FVector::DistSquared(EligibleNPCs[FirstIdx].Value, EligibleNPCs[SecondIdx].Value);
				if (DistSq > MaxEncounterDistSq) continue;

				int32 TransferredAB = 0;
				int32 ConflictAB = 0;
				if (PropagateDirectedEncounterGossip(
					MemorySub,
					EligibleNPCs[FirstIdx].Key,
					EligibleNPCs[SecondIdx].Key,
					SpatialStates,
					bUsePersonaBiasedGossip,
					EffectiveDay,
					&TransferredAB,
					&ConflictAB))
				{
					TotalPropagations += (TransferredAB + ConflictAB);
				}

				int32 TransferredBA = 0;
				int32 ConflictBA = 0;
				if (PropagateDirectedEncounterGossip(
					MemorySub,
					EligibleNPCs[SecondIdx].Key,
					EligibleNPCs[FirstIdx].Key,
					SpatialStates,
					bUsePersonaBiasedGossip,
					EffectiveDay,
					&TransferredBA,
					&ConflictBA))
				{
					TotalPropagations += (TransferredBA + ConflictBA);
				}
			}
		}

		return TotalPropagations;
	}

	static FString FaceEmotionToLiteralString(EEGA_FaceEmotion Emotion)
	{
		const UEnum* EnumObj = StaticEnum<EEGA_FaceEmotion>();
		if (!EnumObj) return TEXT("Neutral");
		const FString Name = EnumObj->GetNameStringByValue(static_cast<int64>(Emotion));
		return Name.IsEmpty() ? TEXT("Neutral") : Name;
	}

	static bool SkillMatchesIntentTag(const UEGA_SkillDataAsset* Skill, const FGameplayTag& IntentTag, bool bCheckToolSignatures)
	{
		if (!IsValid(Skill) || !IntentTag.IsValid()) return false;
		if (Skill->SkillTag.IsValid() && (Skill->SkillTag == IntentTag || Skill->SkillTag.MatchesTag(IntentTag))) return true;
		if (!bCheckToolSignatures) return false;

		const FGameplayTag RootEventTag = EGA_Tags::StateTreeEvent_Root.GetTag();
		const FGameplayTag ThinSpineActionPlanTag = EGA_Tags::StateTreeEvent_ActionPlan_Execute.GetTag();
		for (const FEGA_MCPToolSignature& Sig : Skill->ToolSignatures)
		{
			if (!Sig.IntentEventTag.IsValid()
				|| Sig.IntentEventTag == RootEventTag
				|| Sig.IntentEventTag == ThinSpineActionPlanTag)
			{
				continue;
			}
			if (Sig.IntentEventTag == IntentTag || Sig.IntentEventTag.MatchesTag(IntentTag)) return true;
		}
		return false;
	}
}

UEGA_HarnessWorldSubsystem::FAsyncDialogueTurnRequestSnapshot UEGA_HarnessWorldSubsystem::FAsyncDialogueTurnRequestSnapshot::Capture(
	const FEGA_DialogueTurnRequest& Source)
{
	FAsyncDialogueTurnRequestSnapshot Snap;
	Snap.ValueFieldsOnly = Source;
	Snap.WeakInitiatorActor = Source.InitiatorActor.Get();
	Snap.WeakCharacterCard = Source.CharacterCard;
	Snap.WeakLorebook = Source.Lorebook;

	Snap.WeakMountedSkills.Reserve(Source.MountedSkills.Num());
	for (const UEGA_SkillDataAsset* SkillPtr : Source.MountedSkills)
	{
		if (IsValid(SkillPtr)) Snap.WeakMountedSkills.Add(SkillPtr);
	}

	Snap.WeakCandidateDynamicSkills.Reserve(Source.CandidateDynamicSkills.Num());
	for (const UEGA_SkillDataAsset* CandPtr : Source.CandidateDynamicSkills)
	{
		if (IsValid(CandPtr)) Snap.WeakCandidateDynamicSkills.Add(CandPtr);
	}

	// Clear untracked raw UObject pointers from the value copy so async lambdas never dereference GC-reclaimed memory.
	Snap.ValueFieldsOnly.InitiatorActor = nullptr;
	Snap.ValueFieldsOnly.CharacterCard = nullptr;
	Snap.ValueFieldsOnly.Lorebook = nullptr;
	Snap.ValueFieldsOnly.MountedSkills.Reset();
	Snap.ValueFieldsOnly.CandidateDynamicSkills.Reset();
	return Snap;
}

FEGA_DialogueTurnRequest UEGA_HarnessWorldSubsystem::FAsyncDialogueTurnRequestSnapshot::ResolveLiveRequest() const
{
	FEGA_DialogueTurnRequest Resolved = ValueFieldsOnly;
	if (AActor* LiveInitiator = WeakInitiatorActor.Get(); IsValid(LiveInitiator))
	{
		Resolved.InitiatorActor = LiveInitiator;
	}
	if (const UEGA_CharacterCardDataAsset* LiveCard = WeakCharacterCard.Get(); IsValid(LiveCard))
	{
		Resolved.CharacterCard = LiveCard;
	}
	if (const UEGA_LorebookDataAsset* LiveLorebook = WeakLorebook.Get(); IsValid(LiveLorebook))
	{
		Resolved.Lorebook = LiveLorebook;
	}

	Resolved.MountedSkills.Reserve(WeakMountedSkills.Num());
	for (const TWeakObjectPtr<const UEGA_SkillDataAsset>& WeakSkill : WeakMountedSkills)
	{
		if (const UEGA_SkillDataAsset* LiveSkill = WeakSkill.Get(); IsValid(LiveSkill))
		{
			Resolved.MountedSkills.Add(LiveSkill);
		}
	}

	Resolved.CandidateDynamicSkills.Reserve(WeakCandidateDynamicSkills.Num());
	for (const TWeakObjectPtr<const UEGA_SkillDataAsset>& WeakCand : WeakCandidateDynamicSkills)
	{
		if (const UEGA_SkillDataAsset* LiveCand = WeakCand.Get(); IsValid(LiveCand))
		{
			Resolved.CandidateDynamicSkills.Add(LiveCand);
		}
	}

	return Resolved;
}

FString FEGA_PendingActionFailure::FormatDirectiveToken() const
{
	const FString TrimmedAction = ActionName.TrimStartAndEnd();
	const FString TrimmedReason = FailureReason.TrimStartAndEnd();
	if (!TrimmedAction.IsEmpty() && !TrimmedReason.IsEmpty()) return FString::Printf(TEXT("%s: %s"), *TrimmedAction, *TrimmedReason);
	if (!TrimmedAction.IsEmpty()) return TrimmedAction;
	return TrimmedReason;
}

UEGA_HarnessWorldSubsystem::UEGA_HarnessWorldSubsystem() = default;
UEGA_HarnessWorldSubsystem::~UEGA_HarnessWorldSubsystem() = default;

UEGA_HarnessWorldSubsystem* UEGA_HarnessWorldSubsystem::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	if (const UWorld* DirectWorld = Cast<UWorld>(WorldContextObject)) return DirectWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();

	const UWorld* World = GEngine
		? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
		: WorldContextObject->GetWorld();
	if (!IsValid(World)) return nullptr;
	return World->GetSubsystem<UEGA_HarnessWorldSubsystem>();
}

bool UEGA_HarnessWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType != EWorldType::EditorPreview;
}

bool UEGA_HarnessWorldSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer)) return false;
	const UWorld* World = Cast<UWorld>(Outer);
	if (!IsValid(World)) return false;
	return DoesSupportWorldType(World->WorldType);
}

void UEGA_HarnessWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	++ActiveWorldSessionEpoch;
	System1LayaModule = NewObject<UEGA_System1LayaModule>(this, TEXT("System1LayaModule"));

	// Initialize session ID strictly in-memory — NEVER touch disk during Initialize so bEnableTelemetryJsonlLogger == false creates 0 files!
	TelemetrySessionId = FString::Printf(TEXT("World_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	BindMemoryTimelineRollbackDelegate();
}

void UEGA_HarnessWorldSubsystem::Deinitialize()
{
	++ActiveWorldSessionEpoch;
	UnbindMemoryTimelineRollbackDelegate();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AttentionFocusReleaseTimerHandle);
	}
	ActiveNPCDialogueSessions.Reset();
	NextReflectionWorldSecondsByNPC.Reset();
	LastDailyPhaseByNPC.Reset();
	InFlightReflectionNPCIds.Reset();
	PendingMotivationIgnitions.Reset();
	LastAutonomousDeliberationWorldSecondsByNPC.Reset();
	InFlightAutonomousDeliberationNPCIds.Reset();
	ActivePlayerFocusedNPCIds.Reset();
	CurrentAttentionFocusMode = EEGA_AttentionFocusMode::AmbientWorldFocus;

	// Cancel all in-flight System 1 & System 2 requests launched by this tearing-down UWorld so GameInstance KV slots never leak across ServerTravel!
	if (UEGA_InferencePoolSubsystem* ActivePool = ResolveInferencePoolSubsystem(); IsValid(ActivePool))
	{
		const TArray<FGuid> S1IdsToCancel = ActiveWorldSystem1RequestIds.Array();
		const TArray<FGuid> S2IdsToCancel = ActiveWorldSystem2RequestIds.Array();
		ActiveWorldSystem1RequestIds.Reset();
		ActiveWorldSystem2RequestIds.Reset();

		for (const FGuid& S1Id : S1IdsToCancel)
		{
			ActivePool->CancelSystem1HttpRequest(S1Id);
		}
		for (const FGuid& S2Id : S2IdsToCancel)
		{
			ActivePool->CancelInferenceRequest(S2Id);
		}
	}
	else
	{
		ActiveWorldSystem1RequestIds.Reset();
		ActiveWorldSystem2RequestIds.Reset();
	}

	InFlightConsolidationNPCIds.Reset();
	LastGossipPairWorldSeconds.Reset();
	NPCContextStates.Reset();
	RegisteredNPCSpatialStates.Reset();
	RegisteredDynamicSkillCandidates.Reset();
	LastSleepRuminationRequestIds.Reset();
	OnNPCStateTreeEventTriggered.Clear();
	OnDialogueTurnCompleted.Clear();
	OnDirectorBatchCompleted.Clear();
	OnMemoryConsolidationCompleted.Clear();
	OnSystem1DiagnosticUpdated.Clear();
	QuestGuardPort = nullptr;
	TimeWeatherPort = nullptr;
	DialoguePresentationPort = nullptr;
	WorldEconomyPort = nullptr;
	CombatEscalationPort = nullptr;
	System1LayaModuleOverride = nullptr;
	System1LayaModule = nullptr;
	MemorySubsystemOverride.Reset();
	InferencePoolOverride.Reset();
	AuthorityOverrideForTesting.Reset();
	MockWorldTimeSeconds.Reset();

	Super::Deinitialize();
}

void UEGA_HarnessWorldSubsystem::BindMemoryTimelineRollbackDelegate()
{
	UnbindMemoryTimelineRollbackDelegate();
	if (UEGA_MemorySubsystem* MemSub = ResolveMemorySubsystem(); IsValid(MemSub))
	{
		BoundMemoryTimelineSub = MemSub;
		MemoryTimelineRestoredHandle = MemSub->OnMemoryTimelineRestored.AddUObject(
			this,
			&UEGA_HarnessWorldSubsystem::HandleMemoryTimelineRestored);
	}
}

void UEGA_HarnessWorldSubsystem::UnbindMemoryTimelineRollbackDelegate()
{
	if (MemoryTimelineRestoredHandle.IsValid())
	{
		if (UEGA_MemorySubsystem* BoundSub = BoundMemoryTimelineSub.Get(); IsValid(BoundSub))
		{
			BoundSub->OnMemoryTimelineRestored.Remove(MemoryTimelineRestoredHandle);
		}
		MemoryTimelineRestoredHandle.Reset();
	}
	BoundMemoryTimelineSub.Reset();
}

void UEGA_HarnessWorldSubsystem::HandleMemoryTimelineRestored()
{
	// EGA v5.0.2 [P1-6]: Advance monotonic timeline generation & session epoch so ALL pre-load async callbacks abort cleanly!
	++TimelineGeneration;
	++ActiveWorldSessionEpoch;
	// Discard transient sliding chat history, fallback ignore timers, in-flight deliberation locks, and EGA v5 contract state from aborted timeline.
	NPCContextStates.Reset();
	LastGossipPairWorldSeconds.Reset();
	InFlightConsolidationNPCIds.Reset();
	InFlightReflectionNPCIds.Reset();
	InFlightAutonomousDeliberationNPCIds.Reset();
	ActiveNPCDialogueSessions.Reset();
	PendingMotivationIgnitions.Reset();
	LastLOD2SymbolicTickSimHours = -1.0;
	LOD2FallbackAccumSimHours = 0.0f;
	ClearEpistemicContractRuntimeState();
}

bool UEGA_HarnessWorldSubsystem::HasHarnessAuthority() const
{
	if (AuthorityOverrideForTesting.IsSet()) return AuthorityOverrideForTesting.GetValue();

	const UWorld* World = GetWorld();
	if (!IsValid(World)) return true;
	return World->GetNetMode() != NM_Client;
}

void UEGA_HarnessWorldSubsystem::SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride)
{
	AuthorityOverrideForTesting = InAuthorityOverride;
}

void UEGA_HarnessWorldSubsystem::SetMockWorldTimeSeconds(TOptional<double> InMockWorldSeconds)
{
	MockWorldTimeSeconds = InMockWorldSeconds;
}

double UEGA_HarnessWorldSubsystem::ResolveWorldTimeSeconds(double ExplicitRequestTimeSeconds) const
{
	if (ExplicitRequestTimeSeconds >= 0.0) return ExplicitRequestTimeSeconds;
	if (MockWorldTimeSeconds.IsSet()) return MockWorldTimeSeconds.GetValue();

	const UWorld* World = GetWorld();
	return IsValid(World) ? static_cast<double>(World->GetTimeSeconds()) : 0.0;
}

void UEGA_HarnessWorldSubsystem::SetQuestGuardPort(TScriptInterface<IEGA_QuestGuardPort> InQuestGuardPort)
{
	QuestGuardPort = InQuestGuardPort;
}

void UEGA_HarnessWorldSubsystem::ClearQuestGuardPort()
{
	QuestGuardPort = nullptr;
}

void UEGA_HarnessWorldSubsystem::SetTimeWeatherPort(TScriptInterface<IEGA_TimeWeatherPort> InTimeWeatherPort)
{
	TimeWeatherPort = InTimeWeatherPort;
}

void UEGA_HarnessWorldSubsystem::ClearTimeWeatherPort()
{
	TimeWeatherPort = nullptr;
}

void UEGA_HarnessWorldSubsystem::SetDialoguePresentationPort(TScriptInterface<IEGA_DialoguePresentationPort> InPort)
{
	DialoguePresentationPort = InPort;
}

void UEGA_HarnessWorldSubsystem::SetWorldEconomyPort(TScriptInterface<IEGA_WorldEconomyPort> InPort)
{
	WorldEconomyPort = InPort;
}

void UEGA_HarnessWorldSubsystem::SetCombatEscalationPort(TScriptInterface<IEGA_CombatEscalationPort> InPort)
{
	CombatEscalationPort = InPort;
}

bool UEGA_HarnessWorldSubsystem::IsNPCCombatLLMSuspended(
	FName NPCId,
	const AActor* OptionalNPCActor,
	const UEGA_AgentComponent* OptionalAgentComp) const
{
	const UEGA_AgentComponent* ResolvedAgent = OptionalAgentComp;
	const AActor* ResolvedActor = OptionalNPCActor;

	if (!IsValid(ResolvedActor) && IsValid(ResolvedAgent))
	{
		ResolvedActor = ResolvedAgent->GetOwner();
	}
	if (!IsValid(ResolvedAgent) && IsValid(ResolvedActor))
	{
		ResolvedAgent = ResolvedActor->FindComponentByClass<UEGA_AgentComponent>();
	}

	if (!IsValid(ResolvedAgent) && !IsValid(ResolvedActor) && !NPCId.IsNone())
	{
		if (UWorld* World = GetWorld(); IsValid(World))
		{
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				const AActor* Candidate = *It;
				if (!IsValid(Candidate)) continue;
				const UEGA_AgentComponent* CandAgent = Candidate->FindComponentByClass<UEGA_AgentComponent>();
				if (IsValid(CandAgent) && CandAgent->ResolveEffectiveNPCId() == NPCId)
				{
					ResolvedAgent = CandAgent;
					ResolvedActor = Candidate;
					break;
				}
			}
		}
	}

	if (IsValid(ResolvedAgent) && ResolvedAgent->IsCombatLLMInferenceSuspended()) return true;

	if (IsValid(ResolvedActor))
	{
		if (const IEGA_CombatEscalationPort* CombatPort = CombatEscalationPort.GetInterface())
		{
			if (CombatPort->IsCombatActiveForActor(ResolvedActor)) return true;
			const EEGA_CombatIncapacitationState IncapState = CombatPort->GetIncapacitationState(ResolvedActor);
			if (IncapState == EEGA_CombatIncapacitationState::KnockedOut
				|| IncapState == EEGA_CombatIncapacitationState::PermanentlyDead)
			{
				return true;
			}
		}
	}

	return false;
}

void UEGA_HarnessWorldSubsystem::SetSubsystemOverrides(
	UEGA_MemorySubsystem* InMemorySubsystem,
	UEGA_InferencePoolSubsystem* InInferencePoolSubsystem)
{
	MemorySubsystemOverride = InMemorySubsystem;
	InferencePoolOverride = InInferencePoolSubsystem;
	BindMemoryTimelineRollbackDelegate();
}

void UEGA_HarnessWorldSubsystem::ClearSubsystemOverrides()
{
	MemorySubsystemOverride.Reset();
	InferencePoolOverride.Reset();
	BindMemoryTimelineRollbackDelegate();
}

UEGA_System1LayaModule* UEGA_HarnessWorldSubsystem::GetSystem1LayaModule() const
{
	return IsValid(System1LayaModuleOverride) ? System1LayaModuleOverride.Get() : System1LayaModule.Get();
}

void UEGA_HarnessWorldSubsystem::SetSystem1LayaModuleOverride(UEGA_System1LayaModule* InSystem1Module)
{
	System1LayaModuleOverride = InSystem1Module;
}

void UEGA_HarnessWorldSubsystem::ClearSystem1LayaModuleOverride()
{
	System1LayaModuleOverride = nullptr;
}

void UEGA_HarnessWorldSubsystem::RegisterDynamicSkillCandidate(const UEGA_SkillDataAsset* SkillAsset)
{
	if (!HasHarnessAuthority() || !IsValid(SkillAsset)) return;
	RegisteredDynamicSkillCandidates.AddUnique(SkillAsset);
}

void UEGA_HarnessWorldSubsystem::RegisterDynamicSkillAsset(UEGA_SkillDataAsset* SkillAsset)
{
	RegisterDynamicSkillCandidate(SkillAsset);
}

void UEGA_HarnessWorldSubsystem::UnregisterDynamicSkillCandidate(const UEGA_SkillDataAsset* SkillAsset)
{
	if (!HasHarnessAuthority() || !IsValid(SkillAsset)) return;
	RegisteredDynamicSkillCandidates.Remove(SkillAsset);
}

void UEGA_HarnessWorldSubsystem::ClearDynamicSkillCandidates()
{
	if (!HasHarnessAuthority()) return;
	RegisteredDynamicSkillCandidates.Reset();
}

bool UEGA_HarnessWorldSubsystem::GetLastSystem1DiagnosticsForNPC(
	FName NPCId,
	FEGA_System1LiveDiagnosticSnapshot& OutSnapshot) const
{
	OutSnapshot = FEGA_System1LiveDiagnosticSnapshot();
	OutSnapshot.NPCId = NPCId;
	if (NPCId.IsNone()) return false;

	const FNPCContextRuntimeState* Found = NPCContextStates.Find(NPCId);
	if (!Found || !Found->bHasSystem1Diagnostics) return false;

	OutSnapshot = Found->LastSystem1Diagnostics;
	return true;
}

UEGA_MemorySubsystem* UEGA_HarnessWorldSubsystem::ResolveMemorySubsystem() const
{
	if (UEGA_MemorySubsystem* OverrideSub = MemorySubsystemOverride.Get()) return OverrideSub;
	return UEGA_MemorySubsystem::Get(GetWorld());
}

UEGA_InferencePoolSubsystem* UEGA_HarnessWorldSubsystem::ResolveInferencePoolSubsystem() const
{
	if (UEGA_InferencePoolSubsystem* OverrideSub = InferencePoolOverride.Get()) return OverrideSub;
	return UEGA_InferencePoolSubsystem::Get(GetWorld());
}

const UEGA_CharacterCardDataAsset* UEGA_HarnessWorldSubsystem::ResolveRegisteredCharacterCard(
	FName NPCId,
	const UEGA_CharacterCardDataAsset* ExplicitCard) const
{
	if (IsValid(ExplicitCard)) return ExplicitCard;
	if (const FEGA_NPCSpatialState* FoundSpatial = RegisteredNPCSpatialStates.Find(NPCId))
	{
		if (const UEGA_CharacterCardDataAsset* SpatialCard = FoundSpatial->CharacterCard.Get(); IsValid(SpatialCard)) return SpatialCard;
	}
	if (const FNPCContextRuntimeState* FoundContext = NPCContextStates.Find(NPCId))
	{
		if (const UEGA_CharacterCardDataAsset* CachedCard = FoundContext->LastKnownCharacterCard.Get(); IsValid(CachedCard)) return CachedCard;
	}
	return nullptr;
}

FName UEGA_HarnessWorldSubsystem::ResolveEffectiveSubjectKey(const FEGA_DialogueTurnRequest& Request)
{
	if (!Request.SubjectKey.IsNone()) return Request.SubjectKey;
	if (IsValid(Request.InitiatorActor)) return Request.InitiatorActor->GetFName();
	return FName(TEXT("Player_Default"));
}

FString UEGA_HarnessWorldSubsystem::ResolvePersonaNameForRequest(const FEGA_DialogueTurnRequest& Request)
{
	if (IsValid(Request.CharacterCard))
	{
		if (!Request.CharacterCard->DisplayName.IsEmpty()) return Request.CharacterCard->DisplayName.ToString();
		if (!Request.CharacterCard->NpcId.IsNone()) return Request.CharacterCard->NpcId.ToString();
	}
	if (!Request.NPCId.IsNone()) return Request.NPCId.ToString();
	return TEXT("NPC");
}

bool UEGA_HarnessWorldSubsystem::ShouldBypassPettyQuarantineForCrisisOrEvidence(
	const FEGA_DialogueTurnRequest& Request,
	FName EffectiveSubjectKey,
	const UEGA_MemorySubsystem* MemorySub,
	const FEGA_NPCSubjectRelationRow* OptionalPreloadedRelation) const
{
	if (Request.ActiveNPCStateTags.HasTag(EGA_Tags::State_Panicked)) return true;

	if (!Request.HeldEvidenceDescription.TrimStartAndEnd().IsEmpty()) return true;

	if (IsValid(Request.InitiatorActor))
	{
		if (IEGA_InventoryPort* InventoryPort = EGA_HarnessInternal::FindInventoryPortOnActor(Request.InitiatorActor))
		{
			FEGA_HeldEvidenceDescriptor HeldDesc;
			if (InventoryPort->GetHeldEvidenceDescriptor(HeldDesc) && HeldDesc.bIsPhysicalEvidence && !HeldDesc.ItemId.IsNone())
			{
				return true;
			}
		}
	}

	if (OptionalPreloadedRelation)
	{
		if (OptionalPreloadedRelation->FearScore >= 80.0f) return true;
	}
	else if (IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled() && !Request.NPCId.IsNone() && !EffectiveSubjectKey.IsNone())
	{
		FEGA_NPCSubjectRelationRow Rel;
		if (MemorySub->GetSubjectRelation(Request.NPCId, EffectiveSubjectKey, Rel) && Rel.FearScore >= 80.0f)
		{
			return true;
		}
	}

	return false;
}

void UEGA_HarnessWorldSubsystem::ReportNPCActionFailure(FName NPCId, FString ActionName, FString FailureReason)
{
	if (!HasHarnessAuthority()) return;
	if (NPCId.IsNone()) return;
	if (ActionName.TrimStartAndEnd().IsEmpty() && FailureReason.TrimStartAndEnd().IsEmpty()) return;

	FNPCContextRuntimeState& State = NPCContextStates.FindOrAdd(NPCId);
	const double NowSeconds = ResolveWorldTimeSeconds();
	for (FEGA_PendingActionFailure& Existing : State.PendingActionFailures)
	{
		if (Existing.ActionName == ActionName && Existing.FailureReason == FailureReason)
		{
			Existing.ReportedWorldSeconds = NowSeconds;
			return;
		}
	}

	FEGA_PendingActionFailure Entry;
	Entry.ActionName = MoveTemp(ActionName);
	Entry.FailureReason = MoveTemp(FailureReason);
	Entry.ReportedWorldSeconds = NowSeconds;
	State.PendingActionFailures.Add(MoveTemp(Entry));

	if (State.PendingActionFailures.Num() > 8)
	{
		State.PendingActionFailures.RemoveAt(0, State.PendingActionFailures.Num() - 8, EAllowShrinking::No);
	}
}

int32 UEGA_HarnessWorldSubsystem::GetPendingActionFailureCount(FName NPCId) const
{
	if (NPCId.IsNone()) return 0;
	const FNPCContextRuntimeState* Found = NPCContextStates.Find(NPCId);
	return Found ? Found->PendingActionFailures.Num() : 0;
}

TArray<FEGA_DialogueTurnRecord> UEGA_HarnessWorldSubsystem::GetSlidingHistoryForNPC(FName NPCId) const
{
	if (NPCId.IsNone()) return TArray<FEGA_DialogueTurnRecord>();
	const FNPCContextRuntimeState* Found = NPCContextStates.Find(NPCId);
	if (!Found || Found->SlidingHistoryBySubject.IsEmpty()) return TArray<FEGA_DialogueTurnRecord>();

	if (Found->SlidingHistoryBySubject.Num() == 1)
	{
		for (const TPair<FName, TArray<FEGA_DialogueTurnRecord>>& Pair : Found->SlidingHistoryBySubject)
		{
			return Pair.Value;
		}
	}

	TArray<FEGA_DialogueTurnRecord> Merged;
	for (const TPair<FName, TArray<FEGA_DialogueTurnRecord>>& Pair : Found->SlidingHistoryBySubject)
	{
		Merged.Append(Pair.Value);
	}
	Merged.Sort([](const FEGA_DialogueTurnRecord& A, const FEGA_DialogueTurnRecord& B)
	{
		return A.TurnIndex < B.TurnIndex;
	});

	const FEGA_FeatureConfig& ActiveConfig = UEGA_DeveloperSettings::GetActiveConfig();
	const int32 MaxTurns = FMath::Clamp(ActiveConfig.HarnessAndLorebook.MaxSlidingContextTurns, 1, 16);
	if (Merged.Num() > MaxTurns)
	{
		Merged.RemoveAt(0, Merged.Num() - MaxTurns, EAllowShrinking::No);
	}
	return Merged;
}

TArray<FEGA_DialogueTurnRecord> UEGA_HarnessWorldSubsystem::GetSlidingHistoryForNPCSubject(FName NPCId, FName SubjectKey) const
{
	if (NPCId.IsNone()) return TArray<FEGA_DialogueTurnRecord>();
	const FNPCContextRuntimeState* Found = NPCContextStates.Find(NPCId);
	if (!Found) return TArray<FEGA_DialogueTurnRecord>();

	const FName EffectiveSubject = SubjectKey.IsNone() ? FName(TEXT("Player_Default")) : SubjectKey;
	const TArray<FEGA_DialogueTurnRecord>* SubjectHistory = Found->SlidingHistoryBySubject.Find(EffectiveSubject);
	return SubjectHistory ? *SubjectHistory : TArray<FEGA_DialogueTurnRecord>();
}

FEGA_AssembledPromptBundle UEGA_HarnessWorldSubsystem::GetLastAssembledPromptForNPC(FName NPCId) const
{
	if (NPCId.IsNone()) return FEGA_AssembledPromptBundle();
	const FNPCContextRuntimeState* Found = NPCContextStates.Find(NPCId);
	return Found ? Found->LastAssembledPrompt : FEGA_AssembledPromptBundle();
}

void UEGA_HarnessWorldSubsystem::ClearNPCContextState(FName NPCId)
{
	if (!HasHarnessAuthority()) return;
	if (NPCId.IsNone()) return;
	NPCContextStates.Remove(NPCId);
}

void UEGA_HarnessWorldSubsystem::ClearNPCQuarantineState(FName NPCId, FName OptionalSubjectKey)
{
	if (!HasHarnessAuthority()) return;
	if (NPCId.IsNone()) return;

	if (UEGA_MemorySubsystem* MemorySub = ResolveMemorySubsystem(); IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
	{
		MemorySub->ClearSubjectQuarantine(NPCId, OptionalSubjectKey);
	}

	if (FNPCContextRuntimeState* NPCState = NPCContextStates.Find(NPCId))
	{
		if (OptionalSubjectKey.IsNone())
		{
			NPCState->FallbackIgnoreUntilBySubject.Reset();
			NPCState->RecentPlayerInputsBySubject.Reset();
		}
		else
		{
			NPCState->FallbackIgnoreUntilBySubject.Remove(OptionalSubjectKey);
			NPCState->RecentPlayerInputsBySubject.Remove(OptionalSubjectKey);
		}
	}
}

void UEGA_HarnessWorldSubsystem::ClearAllNPCContextState()
{
	if (!HasHarnessAuthority()) return;
	NPCContextStates.Reset();
	NextReflectionWorldSecondsByNPC.Reset();
	LastDailyPhaseByNPC.Reset();
}

void UEGA_HarnessWorldSubsystem::SetActiveTelemetryFilePath(const FString& InJsonlFilePath)
{
	ActiveTelemetryFilePath = InJsonlFilePath.TrimStartAndEnd();
}

FString UEGA_HarnessWorldSubsystem::GetActiveTelemetryFilePath() const
{
	if (!ActiveTelemetryFilePath.IsEmpty()) return ActiveTelemetryFilePath;
	return FEGA_TelemetryLogger::BuildDefaultJsonlFilePath(TelemetrySessionId);
}

void UEGA_HarnessWorldSubsystem::SetTelemetrySessionId(const FString& InSessionId)
{
	const FString Trimmed = InSessionId.TrimStartAndEnd();
	if (!Trimmed.IsEmpty()) TelemetrySessionId = Trimmed;
}

bool UEGA_HarnessWorldSubsystem::MarkTurnTelemetryQuality(FGuid TurnId, EEGA_TelemetryQualityLabel Label)
{
	if (!HasHarnessAuthority()) return false;
	if (!TurnId.IsValid()) return false;
	return TelemetryLogger.UpdateTurnQualityLabel(TurnId, Label, GetActiveTelemetryFilePath());
}

void UEGA_HarnessWorldSubsystem::ReportEpistemicLieDetected(FName NPCId, FName SubjectKey)
{
	if (!HasHarnessAuthority()) return;
	if (NPCId.IsNone()) return;

	const FName EffectiveSubject = SubjectKey.IsNone() ? FName(TEXT("Player_Default")) : SubjectKey;
	NPCContextStates.FindOrAdd(NPCId).PendingEpistemicLieSubjects.Add(EffectiveSubject);
}

FGuid UEGA_HarnessWorldSubsystem::DispatchConsolidationRequestInternal(
	FName NPCId,
	FName SubjectKey,
	int32 EffectiveDay,
	bool bIsSleepRumination,
	const UEGA_CharacterCardDataAsset* CharacterCard,
	FOnEGAConsolidationCompleted OnCompleted)
{
	if (!HasHarnessAuthority()) return FGuid();
	if (NPCId.IsNone()) return FGuid();
	if (InFlightConsolidationNPCIds.Contains(NPCId)) return FGuid();

	// Zero zombie dead-NPC LLM traffic: permanently deceased NPCs never run MemoryConsolidation / SleepRumination.
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			const AActor* Candidate = *It;
			if (!IsValid(Candidate)) continue;
			const UEGA_AgentComponent* CandAgent = Candidate->FindComponentByClass<UEGA_AgentComponent>();
			if (!IsValid(CandAgent) || CandAgent->ResolveEffectiveNPCId() != NPCId) continue;
			const bool bDeadAgent = (CandAgent->GetIncapacitationState() == EEGA_CombatIncapacitationState::PermanentlyDead)
				|| CandAgent->ActiveStateTags.HasTag(EGA_Tags::State_PermanentlyDead);
			const bool bDeadPort = CombatEscalationPort.GetInterface()
				&& CombatEscalationPort.GetInterface()->GetIncapacitationState(Candidate) == EEGA_CombatIncapacitationState::PermanentlyDead;
			if (bDeadAgent || bDeadPort) return FGuid();
			break;
		}
	}

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	UEGA_MemorySubsystem* MemorySub = ResolveMemorySubsystem();
	UEGA_InferencePoolSubsystem* InferencePool = ResolveInferencePoolSubsystem();
	if (!IsValid(MemorySub) || !IsValid(InferencePool) || !MemorySub->IsMemorySystemEnabled()) return FGuid();

	const FName EffectiveSubject = SubjectKey.IsNone() ? FName(TEXT("Player_Default")) : SubjectKey;

	FEGA_MemoryConsolidationPromptContext ConsolidationCtx;
	ConsolidationCtx.CharacterCard = ResolveRegisteredCharacterCard(NPCId, CharacterCard);
	ConsolidationCtx.NPCId = NPCId;
	ConsolidationCtx.SubjectKey = EffectiveSubject;
	ConsolidationCtx.bIsSleepRumination = bIsSleepRumination;
	ConsolidationCtx.CurrentDayIndex = FMath::Max(1, EffectiveDay);

	MemorySub->GetEpisodicMemories(NPCId, ConsolidationCtx.ExistingEpisodicSlots);
	MemorySub->GetSubjectRelation(NPCId, EffectiveSubject, ConsolidationCtx.CurrentSubjectRelation);
	MemorySub->GetPendingInbox(NPCId, ConsolidationCtx.PendingInboxEntries);
	ConsolidationCtx.RecentDialogueTurns = GetSlidingHistoryForNPCSubject(NPCId, EffectiveSubject);
	if (ConsolidationCtx.RecentDialogueTurns.IsEmpty())
	{
		if (const FNPCContextRuntimeState* FoundState = NPCContextStates.Find(NPCId))
		{
			if (const TArray<FString>* SubjectInputs = FoundState->RecentPlayerInputsBySubject.Find(EffectiveSubject))
			{
				for (int32 Idx = 0; Idx < SubjectInputs->Num(); ++Idx)
				{
					FEGA_DialogueTurnRecord FallbackRec;
					FallbackRec.TurnIndex = Idx + 1;
					FallbackRec.SpeakerId = EffectiveSubject;
					FallbackRec.VisibleSpeech = (*SubjectInputs)[Idx];
					ConsolidationCtx.RecentDialogueTurns.Add(FallbackRec.MakeSanitizedCopy());
				}
			}
		}
	}

	int64 MaxConsumedInboxRowId = 0;
	for (const FEGA_PendingInboxEntry& Entry : ConsolidationCtx.PendingInboxEntries)
	{
		MaxConsumedInboxRowId = FMath::Max(MaxConsumedInboxRowId, Entry.InboxRowId);
	}

	const FEGA_AssembledPromptBundle ConsolidationBundle =
		FEGA_PromptAssembler::AssembleMemoryConsolidationPrompt(ConsolidationCtx, Config);
	if (ConsolidationBundle.bBypassedByDisabledEngine) return FGuid();

	FEGA_InferencePoolRequest PoolReq;
	PoolReq.RequestId = FGuid::NewGuid();
	PoolReq.NPCId = NPCId;
	PoolReq.SubjectKey = EffectiveSubject;
	PoolReq.Priority = EEGA_InferencePriority::BackgroundConsolidation;
	PoolReq.TaskKind = EEGA_InferenceTaskKind::MemoryConsolidation;
	PoolReq.SystemPrompt = ConsolidationBundle.FullSystemPrompt;
	PoolReq.UserPrompt = ConsolidationBundle.FullUserPrompt;
	PoolReq.Temperature = Config.CloudEndpoint.MemoryTemperature;
	PoolReq.MaxTokens = FMath::Clamp(Config.CloudEndpoint.MaxCompletionTokens, 64, 16384);
	PoolReq.bStream = false;

	const int32 CapturedDay = ConsolidationCtx.CurrentDayIndex;
	const uint64 ExpectedGeneration = TimelineGeneration;
	TWeakObjectPtr<UEGA_HarnessWorldSubsystem> WeakSelf(this);
	TSharedRef<bool> bCompletedInline = MakeShared<bool>(false);

	InFlightConsolidationNPCIds.Add(NPCId);

	FEGA_InferencePoolCallbacks Callbacks;
	Callbacks.OnCompleted.BindLambda(
		[WeakSelf, ExpectedGeneration, NPCId, EffectiveSubject, CapturedDay, bIsSleepRumination, MaxConsumedInboxRowId, ConsolidationBundle, OnCompleted, bCompletedInline](
			const FEGA_InferenceCompletionResult& Result)
		{
			*bCompletedInline = true;
			UEGA_HarnessWorldSubsystem* Self = WeakSelf.Get();
			if (IsValid(Self) && Self->TimelineGeneration == ExpectedGeneration)
			{
				Self->HandleConsolidationRequestCompleted(
					NPCId,
					EffectiveSubject,
					CapturedDay,
					bIsSleepRumination,
					MaxConsumedInboxRowId,
					ConsolidationBundle,
					OnCompleted,
					Result);
			}
			else
			{
				if (IsValid(Self)) Self->ActiveWorldSystem2RequestIds.Remove(Result.RequestId);
				FEGA_ConsolidationApplyResult UnboundApply;
				OnCompleted.ExecuteIfBound(false, Result.ConsolidationOutput, UnboundApply);
			}
		});

	const FGuid DispatchedId = InferencePool->SubmitInferenceRequest(PoolReq, Callbacks);
	if (!DispatchedId.IsValid())
	{
		InFlightConsolidationNPCIds.Remove(NPCId);
		return FGuid();
	}
	if (!(*bCompletedInline))
	{
		ActiveWorldSystem2RequestIds.Add(DispatchedId);
	}
	return DispatchedId;
}

void UEGA_HarnessWorldSubsystem::HandleConsolidationRequestCompleted(
	FName NPCId,
	FName SubjectKey,
	int32 EffectiveDay,
	bool bIsSleepRumination,
	int64 MaxConsumedInboxRowId,
	FEGA_AssembledPromptBundle ConsolidationBundleSnapshot,
	FOnEGAConsolidationCompleted CallerCompleted,
	const FEGA_InferenceCompletionResult& Result)
{
	InFlightConsolidationNPCIds.Remove(NPCId);
	ActiveWorldSystem2RequestIds.Remove(Result.RequestId);

	FEGA_ConsolidationApplyResult ApplyResult;
	if (!Result.bSuccess || Result.bWasCancelled)
	{
		if (UEGA_MemorySubsystem* ActiveMem = ResolveMemorySubsystem(); IsValid(ActiveMem) && ActiveMem->IsMemorySystemEnabled())
		{
			if (ActiveMem->GetPendingInboxCount(NPCId) > 0)
			{
				FEGA_NPCCognitiveProfileRow Profile;
				ActiveMem->GetCognitiveProfile(NPCId, Profile);
				Profile.NPCId = NPCId;
				Profile.bNeedsConsolidation = true;
				ActiveMem->UpsertCognitiveProfile(Profile);
			}
		}

		CallerCompleted.ExecuteIfBound(false, Result.ConsolidationOutput, ApplyResult);
		OnMemoryConsolidationCompleted.Broadcast(NPCId, SubjectKey, false, Result.ConsolidationOutput, ApplyResult);
		return;
	}

	const FEGA_FeatureConfig& ActiveConfig = UEGA_DeveloperSettings::GetActiveConfig();
	bool bAppliedToMemory = false;

	if (UEGA_MemorySubsystem* ActiveMem = ResolveMemorySubsystem())
	{
		bAppliedToMemory = ActiveMem->ApplyLazyConsolidation(
			NPCId,
			SubjectKey,
			Result.ConsolidationOutput,
			EffectiveDay,
			&ApplyResult,
			MaxConsumedInboxRowId,
			bIsSleepRumination);

		// Fallback persistence when Sleep Rumination is enabled while Lazy Memory Consolidation is disabled
		if (!bAppliedToMemory
			&& bIsSleepRumination
			&& !ApplyResult.bSovereigntyBlockedOverwrite
			&& !ActiveConfig.MemoryAndGossip.bEnableLazyMemoryConsolidation
			&& ActiveConfig.MemoryAndGossip.bEnableSleepRumination
			&& ActiveMem->IsMemorySystemEnabled())
		{
			FEGA_MemoryConsolidationOutput Sanitized = Result.ConsolidationOutput;
			Sanitized.SanitizeInPlace();

			if (!SubjectKey.IsNone() && Sanitized.Operation != EEGA_MemoryOperation::LieDetected)
			{
				FEGA_NPCSubjectRelationRow Relation;
				ActiveMem->GetSubjectRelation(NPCId, SubjectKey, Relation);
				Relation.NPCId = NPCId;
				Relation.SubjectKey = SubjectKey;
				Relation.FearScore = Sanitized.FearScore;
				Relation.RespectScore = Sanitized.RespectScore;
				Relation.DisgustScore = Sanitized.DisgustScore;
				if (!Sanitized.RewrittenImpression80.IsEmpty())
				{
					Relation.ImpressionSummary80 = Sanitized.RewrittenImpression80;
				}
				Relation.SanitizeInPlace();
				ApplyResult.bRelationUpdated = ActiveMem->UpsertSubjectRelation(Relation);
			}

			FEGA_NPCCognitiveProfileRow Profile;
			ActiveMem->GetCognitiveProfile(NPCId, Profile);
			Profile.NPCId = NPCId;
			Profile.LastConsolidatedDay = EffectiveDay;
			if (Sanitized.TomorrowAutonomousGoalTag.IsValid())
			{
				Profile.TomorrowAutonomousGoalTag = Sanitized.TomorrowAutonomousGoalTag;
			}
			bAppliedToMemory = ActiveMem->UpsertCognitiveProfile(Profile);
			if (bAppliedToMemory && MaxConsumedInboxRowId > 0)
			{
				ActiveMem->GetSessionStore().DeletePendingInboxEntriesUpToRowId(NPCId, MaxConsumedInboxRowId);
				Profile.bNeedsConsolidation = (ActiveMem->GetPendingInboxCount(NPCId) > 0);
				ActiveMem->UpsertCognitiveProfile(Profile);
			}
			ApplyResult.bExecuted = bAppliedToMemory;
		}
	}

	if (bAppliedToMemory)
	{
		if (FNPCContextRuntimeState* NPCState = NPCContextStates.Find(NPCId))
		{
			const FName ResolvedSubject = SubjectKey.IsNone() ? FName(TEXT("Player_Default")) : SubjectKey;
			NPCState->LastConsolidatedTurnIndexBySubject.Add(ResolvedSubject, NPCState->CompletedTurnCounter);
		}
	}

	if (ApplyResult.SlotVerdict == EEGA_EpistemicVerdict::LieDetected_RejectOverwrite
		|| Result.ConsolidationOutput.Operation == EEGA_MemoryOperation::LieDetected)
	{
		ReportEpistemicLieDetected(NPCId, SubjectKey);
	}

	if (FEGA_TelemetryLogger::IsTelemetryEnabled(ActiveConfig))
	{
		FEGA_TelemetryRecord Record;
		Record.TurnId = Result.RequestId;
		Record.SessionId = TelemetrySessionId;
		Record.NPCId = NPCId;
		Record.SubjectKey = SubjectKey;
		Record.TaskType = EEGA_TelemetryTaskType::MemoryConsolidation;
		Record.StaticPrefixPrompt = ConsolidationBundleSnapshot.StaticCachePrefix;
		Record.DynamicSuffixPrompt = ConsolidationBundleSnapshot.DynamicTurnSuffix;
		Record.ExtractedThinkTrace = Result.ExtractedThinkTrace;
		Record.StructuredOutputJson = Result.RawStructuredJson;
		Record.LatencyTTFTMs = Result.LatencyTTFTMs;
		Record.LatencyTotalMs = Result.LatencyTotalMs;
		Record.QualityLabel = EEGA_TelemetryQualityLabel::Unlabeled;
		Record.RecordedUtc = FDateTime::UtcNow();
		TelemetryLogger.AppendRecord(Record, GetActiveTelemetryFilePath(), ActiveConfig);
	}

	CallerCompleted.ExecuteIfBound(bAppliedToMemory, Result.ConsolidationOutput, ApplyResult);
	OnMemoryConsolidationCompleted.Broadcast(NPCId, SubjectKey, bAppliedToMemory, Result.ConsolidationOutput, ApplyResult);
}

FGuid UEGA_HarnessWorldSubsystem::TriggerLazyConsolidationIfNeeded(
	FName NPCId,
	FName SubjectKey,
	const UEGA_CharacterCardDataAsset* CharacterCard)
{
	if (!HasHarnessAuthority()) return FGuid();
	if (NPCId.IsNone()) return FGuid();

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	const bool bConsolidationAllowed = Config.CoreAndTier.bEnableEmergentAgentEngine
		&& Config.CoreAndTier.ActiveTier != EEGA_HardwareTier::Tier0_PureStateTree
		&& Config.MemoryAndGossip.bEnableSQLiteWorkingMemory
		&& Config.MemoryAndGossip.bEnableLazyMemoryConsolidation;
	if (!bConsolidationAllowed) return FGuid();

	UEGA_MemorySubsystem* MemorySub = ResolveMemorySubsystem();
	UEGA_InferencePoolSubsystem* InferencePool = ResolveInferencePoolSubsystem();
	if (!IsValid(MemorySub) || !IsValid(InferencePool) || !MemorySub->IsMemorySystemEnabled()) return FGuid();

	FEGA_NPCCognitiveProfileRow Profile;
	if (!MemorySub->GetCognitiveProfile(NPCId, Profile) || !Profile.bNeedsConsolidation) return FGuid();

	const int32 CurrentDay = MemorySub->GetCurrentDayIndex();

	// Clear dirty flag before dispatch to avoid duplicate background consolidation storms while in flight; restore if dispatch fails.
	Profile.bNeedsConsolidation = false;
	Profile.LastConsolidatedDay = CurrentDay;
	MemorySub->UpsertCognitiveProfile(Profile);

	const FGuid DispatchedId = DispatchConsolidationRequestInternal(
		NPCId,
		SubjectKey,
		CurrentDay,
		/*bIsSleepRumination=*/false,
		CharacterCard,
		FOnEGAConsolidationCompleted());
	if (!DispatchedId.IsValid())
	{
		Profile.bNeedsConsolidation = true;
		MemorySub->UpsertCognitiveProfile(Profile);
	}
	return DispatchedId;
}

bool UEGA_HarnessWorldSubsystem::EndPlayerDialogueSession(
	FName NPCId,
	FName EffectiveSubjectKey,
	int32 CurrentDay,
	FOnEGAConsolidationCompleted OnCompleted,
	FGuid* OutConsolidationRequestId)
{
	if (OutConsolidationRequestId) *OutConsolidationRequestId = FGuid();
	if (!HasHarnessAuthority()) return false;
	if (NPCId.IsNone()) return false;

	if (FEGA_NPCSpatialState* SpatialState = RegisteredNPCSpatialStates.Find(NPCId))
	{
		SpatialState->bInActiveDialogue = false;
	}
	// Release dialogue focus immediately on explicit session end so departure memory consolidation is not stalled in WaitingQueue.
	NotifyPlayerDialogueFocusExited(NPCId, /*bImmediate=*/true);

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	const bool bConsolidationAllowed = Config.CoreAndTier.bEnableEmergentAgentEngine
		&& Config.CoreAndTier.ActiveTier != EEGA_HardwareTier::Tier0_PureStateTree
		&& Config.MemoryAndGossip.bEnableSQLiteWorkingMemory
		&& Config.MemoryAndGossip.bEnableLazyMemoryConsolidation;
	if (!bConsolidationAllowed) return false;

	UEGA_MemorySubsystem* MemorySub = ResolveMemorySubsystem();
	UEGA_InferencePoolSubsystem* InferencePool = ResolveInferencePoolSubsystem();
	if (!IsValid(MemorySub) || !IsValid(InferencePool) || !MemorySub->IsMemorySystemEnabled()) return false;

	const FName ResolvedSubject = EffectiveSubjectKey.IsNone() ? FName(TEXT("Player_Default")) : EffectiveSubjectKey;
	const FNPCContextRuntimeState* FoundState = NPCContextStates.Find(NPCId);
	const TArray<FString>* SubjectInputs = FoundState ? FoundState->RecentPlayerInputsBySubject.Find(ResolvedSubject) : nullptr;
	const bool bHasSubjectTurns = (SubjectInputs != nullptr) && !SubjectInputs->IsEmpty();
	const TArray<FEGA_DialogueTurnRecord>* SubjectHistory = FoundState ? FoundState->SlidingHistoryBySubject.Find(ResolvedSubject) : nullptr;
	const bool bHasSlidingHistory = (SubjectHistory != nullptr) && !SubjectHistory->IsEmpty();
	const bool bHasPendingInbox = MemorySub->GetPendingInboxCount(NPCId) > 0;
	if (!bHasSubjectTurns && !bHasSlidingHistory && !bHasPendingInbox) return false;

	// Avoid duplicate departure consolidation when EndPlayerDialogueSession is invoked twice without new turns or inbox entries.
	if (!bHasPendingInbox && FoundState)
	{
		if (const int32* LastConsolidatedTurn = FoundState->LastConsolidatedTurnIndexBySubject.Find(ResolvedSubject))
		{
			if (FoundState->CompletedTurnCounter <= *LastConsolidatedTurn && bHasSlidingHistory) return false;
		}
	}

	const int32 EffectiveDay = (CurrentDay > 0) ? CurrentDay : MemorySub->GetCurrentDayIndex();

	FEGA_NPCCognitiveProfileRow Profile;
	const bool bClearedDirtyFlag = MemorySub->GetCognitiveProfile(NPCId, Profile) && Profile.bNeedsConsolidation;
	if (bClearedDirtyFlag)
	{
		Profile.bNeedsConsolidation = false;
		Profile.LastConsolidatedDay = EffectiveDay;
		MemorySub->UpsertCognitiveProfile(Profile);
	}

	const FGuid DispatchedId = DispatchConsolidationRequestInternal(
		NPCId,
		ResolvedSubject,
		EffectiveDay,
		/*bIsSleepRumination=*/false,
		ResolveRegisteredCharacterCard(NPCId, nullptr),
		MoveTemp(OnCompleted));
	if (!DispatchedId.IsValid())
	{
		if (bClearedDirtyFlag)
		{
			Profile.bNeedsConsolidation = true;
			MemorySub->UpsertCognitiveProfile(Profile);
		}
		return false;
	}

	if (OutConsolidationRequestId) *OutConsolidationRequestId = DispatchedId;
	return true;
}

bool UEGA_HarnessWorldSubsystem::RegisterNPCSpatialState(FName NPCId, const FVector& WorldLocation, bool bInActiveDialogue)
{
	if (!HasHarnessAuthority()) return false;
	if (NPCId.IsNone()) return false;

	FEGA_NPCSpatialState& SpatialState = RegisteredNPCSpatialStates.FindOrAdd(NPCId);
	SpatialState.NPCId = NPCId;
	SpatialState.WorldLocation = WorldLocation;
	SpatialState.bInActiveDialogue = bInActiveDialogue;
	if (bInActiveDialogue)
	{
		SpatialState.AssignedLOD = EEGA_CognitiveLOD::LOD0_HeroFocus;
	}
	return true;
}

bool UEGA_HarnessWorldSubsystem::SetNPCSpatialPersonaMetadata(
	FName NPCId,
	const UEGA_CharacterCardDataAsset* CharacterCard,
	const FString& ShortPersonaSummary,
	FGameplayTag CurrentLocationTag)
{
	if (!HasHarnessAuthority()) return false;
	if (NPCId.IsNone()) return false;

	FEGA_NPCSpatialState* SpatialState = RegisteredNPCSpatialStates.Find(NPCId);
	if (!SpatialState) return false;

	SpatialState->CharacterCard = CharacterCard;
	SpatialState->ShortPersonaSummary = ShortPersonaSummary;
	SpatialState->CurrentLocationTag = CurrentLocationTag;
	if (IsValid(CharacterCard))
	{
		EGA_HarnessInternal::CacheCharacterCardStatic(NPCId, CharacterCard);
		if (CharacterCard->ArchetypeStyleTag.IsValid())
		{
			SpatialState->ArchetypeStyleTag = CharacterCard->ArchetypeStyleTag;
		}
	}
	return true;
}

bool UEGA_HarnessWorldSubsystem::UnregisterNPC(FName NPCId)
{
	if (!HasHarnessAuthority()) return false;
	if (NPCId.IsNone()) return false;
	return RegisteredNPCSpatialStates.Remove(NPCId) > 0;
}

void UEGA_HarnessWorldSubsystem::ClearAllRegisteredNPCs()
{
	if (!HasHarnessAuthority()) return;
	RegisteredNPCSpatialStates.Reset();
}

bool UEGA_HarnessWorldSubsystem::GetNPCSpatialState(FName NPCId, FEGA_NPCSpatialState& OutState) const
{
	if (NPCId.IsNone()) return false;
	const FEGA_NPCSpatialState* Found = RegisteredNPCSpatialStates.Find(NPCId);
	if (!Found) return false;

	OutState = *Found;
	return true;
}

EEGA_CognitiveLOD UEGA_HarnessWorldSubsystem::EvaluateCognitiveLODForDistance(
	float MinDistanceToAnyPlayerCm,
	bool bInActiveDialogue,
	const FEGA_FeatureConfig& Config) const
{
	const float SafeDistanceCm = FMath::Max(0.0f, MinDistanceToAnyPlayerCm);
	const float LOD0MaxCm = FMath::Max(0.0f, Config.EmbodimentAndLOD.LOD0MaxDistanceCm);
	const float LOD1MaxCm = FMath::Max(LOD0MaxCm, Config.EmbodimentAndLOD.LOD1MaxDistanceCm);
	const float LOD2MaxCm = FMath::Max(LOD1MaxCm, Config.EmbodimentAndLOD.LOD2MaxDistanceCm);

	if (bInActiveDialogue || SafeDistanceCm <= LOD0MaxCm) return EEGA_CognitiveLOD::LOD0_HeroFocus;
	if (SafeDistanceCm <= LOD1MaxCm) return Config.EmbodimentAndLOD.bEnableDirectorBatchLOD1 ? EEGA_CognitiveLOD::LOD1_DirectorBystander : EEGA_CognitiveLOD::LOD2_SymbolicBackground;
	if (SafeDistanceCm <= LOD2MaxCm) return EEGA_CognitiveLOD::LOD2_SymbolicBackground;
	return EEGA_CognitiveLOD::LOD3_MassCrowd;
}

EEGA_CognitiveLOD UEGA_HarnessWorldSubsystem::EvaluateCognitiveLODForDistance(
	float MinDistanceToAnyPlayerCm,
	bool bInActiveDialogue) const
{
	return EvaluateCognitiveLODForDistance(
		MinDistanceToAnyPlayerCm,
		bInActiveDialogue,
		UEGA_DeveloperSettings::GetActiveConfig());
}

int32 UEGA_HarnessWorldSubsystem::RecomputeAllNPCCognitiveLODs(
	const TArray<FVector>& PlayerLocations,
	TMap<FName, EEGA_CognitiveLOD>& OutAssignments)
{
	OutAssignments.Reset();
	if (!HasHarnessAuthority()) return 0;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	OutAssignments.Reserve(RegisteredNPCSpatialStates.Num());

	for (TPair<FName, FEGA_NPCSpatialState>& Pair : RegisteredNPCSpatialStates)
	{
		FEGA_NPCSpatialState& SpatialState = Pair.Value;
		float MinDistanceCm = TNumericLimits<float>::Max();

		if (!PlayerLocations.IsEmpty())
		{
			double MinDistSq = TNumericLimits<double>::Max();
			for (const FVector& PlayerLoc : PlayerLocations)
			{
				const double DistSq = FVector::DistSquared(SpatialState.WorldLocation, PlayerLoc);
				if (DistSq < MinDistSq)
				{
					MinDistSq = DistSq;
				}
			}
			MinDistanceCm = static_cast<float>(FMath::Sqrt(MinDistSq));
		}

		SpatialState.AssignedLOD = EvaluateCognitiveLODForDistance(MinDistanceCm, SpatialState.bInActiveDialogue, Config);
		OutAssignments.Add(Pair.Key, SpatialState.AssignedLOD);
	}

	return OutAssignments.Num();
}

bool UEGA_HarnessWorldSubsystem::ShouldEvaluateNPCLogicAtLOD(FName NPCId, double CurrentWorldSeconds)
{
	if (NPCId.IsNone()) return false;

	FEGA_NPCSpatialState* SpatialState = RegisteredNPCSpatialStates.Find(NPCId);
	if (!SpatialState) return false;

	const double EffectiveTimeSec = (CurrentWorldSeconds >= 0.0) ? CurrentWorldSeconds : ResolveWorldTimeSeconds();
	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();

	double RequiredIntervalSec = 0.0;
	switch (SpatialState->AssignedLOD)
	{
	case EEGA_CognitiveLOD::LOD0_HeroFocus:
		SpatialState->LastLODEvalWorldSeconds = EffectiveTimeSec;
		return true;
	case EEGA_CognitiveLOD::LOD1_DirectorBystander:
		RequiredIntervalSec = FMath::Max(0.0, static_cast<double>(Config.EmbodimentAndLOD.LOD1TickInterval));
		break;
	case EEGA_CognitiveLOD::LOD2_SymbolicBackground:
		RequiredIntervalSec = FMath::Max(0.0, static_cast<double>(Config.EmbodimentAndLOD.LOD2TickInterval));
		break;
	case EEGA_CognitiveLOD::LOD3_MassCrowd:
	case EEGA_CognitiveLOD::LOD_SleepIdleQueue:
	default:
		return false;
	}

	constexpr double IntervalFloatEpsilonSec = 1e-4;
	if (SpatialState->LastLODEvalWorldSeconds < 0.0
		|| EffectiveTimeSec < SpatialState->LastLODEvalWorldSeconds
		|| (EffectiveTimeSec - SpatialState->LastLODEvalWorldSeconds + IntervalFloatEpsilonSec) >= RequiredIntervalSec)
	{
		SpatialState->LastLODEvalWorldSeconds = EffectiveTimeSec;
		return true;
	}
	return false;
}

void UEGA_HarnessWorldSubsystem::ResetNPCLODTickTimers()
{
	for (TPair<FName, FEGA_NPCSpatialState>& Pair : RegisteredNPCSpatialStates)
	{
		Pair.Value.LastLODEvalWorldSeconds = -1.0;
	}
}

int32 UEGA_HarnessWorldSubsystem::GatherNearbyNPCsWithinSurroundingsRadius(
	FName ObserverNPCId,
	TArray<FEGA_NPCSpatialState>& OutNearbyNPCs,
	float RadiusOverrideCm) const
{
	OutNearbyNPCs.Reset();
	if (ObserverNPCId.IsNone()) return 0;

	const FEGA_NPCSpatialState* ObserverState = RegisteredNPCSpatialStates.Find(ObserverNPCId);
	if (!ObserverState) return 0;

	const float EffectiveRadiusCm = (RadiusOverrideCm >= 0.0f)
		? RadiusOverrideCm
		: FMath::Max(0.0f, UEGA_DeveloperSettings::GetActiveConfig().HarnessAndLorebook.LocalSurroundingsRadiusCm);
	const double MaxDistSq = FMath::Square(static_cast<double>(EffectiveRadiusCm));

	TArray<TPair<double, FEGA_NPCSpatialState>> RankedNearby;
	RankedNearby.Reserve(RegisteredNPCSpatialStates.Num());

	for (const TPair<FName, FEGA_NPCSpatialState>& Pair : RegisteredNPCSpatialStates)
	{
		if (Pair.Key == ObserverNPCId || Pair.Value.NPCId.IsNone()) continue;
		const double DistSq = FVector::DistSquared(ObserverState->WorldLocation, Pair.Value.WorldLocation);
		if (DistSq <= MaxDistSq)
		{
			RankedNearby.Emplace(DistSq, Pair.Value);
		}
	}

	RankedNearby.Sort([](const TPair<double, FEGA_NPCSpatialState>& LHS, const TPair<double, FEGA_NPCSpatialState>& RHS)
	{
		if (!FMath::IsNearlyEqual(LHS.Key, RHS.Key)) return LHS.Key < RHS.Key;
		return FNameLexicalLess()(LHS.Value.NPCId, RHS.Value.NPCId);
	});

	OutNearbyNPCs.Reserve(RankedNearby.Num());
	for (const TPair<double, FEGA_NPCSpatialState>& Item : RankedNearby)
	{
		OutNearbyNPCs.Add(Item.Value);
	}
	return OutNearbyNPCs.Num();
}

FGuid UEGA_HarnessWorldSubsystem::DispatchLOD1DirectorBatch(
	const FString& TriggeringWorldEventSummary,
	const TArray<FName>& BystanderNPCIds,
	FOnEGADirectorBatchCompleted OnCompleted,
	FName OptionalFocalSubjectKey,
	FGameplayTag OptionalLocationTag)
{
	if (!HasHarnessAuthority()) return FGuid();

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine || Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree) return FGuid();
	if (!Config.EmbodimentAndLOD.bEnableDirectorBatchLOD1) return FGuid();

	TArray<FName> SelectedBystanders;
	SelectedBystanders.Reserve(MaxDirectorBatchBystanders);
	for (const FName& CandidateId : BystanderNPCIds)
	{
		if (CandidateId.IsNone() || SelectedBystanders.Contains(CandidateId)) continue;
		SelectedBystanders.Add(CandidateId);
		if (SelectedBystanders.Num() >= MaxDirectorBatchBystanders) break;
	}
	if (SelectedBystanders.IsEmpty()) return FGuid();

	UEGA_InferencePoolSubsystem* InferencePool = ResolveInferencePoolSubsystem();
	if (!IsValid(InferencePool)) return FGuid();

	UEGA_MemorySubsystem* MemorySub = ResolveMemorySubsystem();
	const FName EffectiveSubject = OptionalFocalSubjectKey.IsNone() ? FName(TEXT("Player_Default")) : OptionalFocalSubjectKey;

	FGameplayTag ResolvedLocationTag = OptionalLocationTag;
	if (!ResolvedLocationTag.IsValid())
	{
		for (const FName& BystanderId : SelectedBystanders)
		{
			const FEGA_NPCSpatialState* SpatialState = RegisteredNPCSpatialStates.Find(BystanderId);
			if (SpatialState && SpatialState->CurrentLocationTag.IsValid())
			{
				ResolvedLocationTag = SpatialState->CurrentLocationTag;
				break;
			}
		}
	}

	FEGA_DirectorBatchPromptContext BatchCtx;
	BatchCtx.FocalDialogueSnippet = TriggeringWorldEventSummary.TrimStartAndEnd();
	BatchCtx.CurrentLocationTag = ResolvedLocationTag;
	BatchCtx.TriggeringEvent.InstigatorId = OptionalFocalSubjectKey;
	BatchCtx.TriggeringEvent.LocationTag = ResolvedLocationTag;
	BatchCtx.TriggeringEvent.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
	BatchCtx.TriggeringEvent.WorldTimestampSeconds = ResolveWorldTimeSeconds();
	BatchCtx.TriggeringEvent.WorldDayIndex = (IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
		? MemorySub->GetCurrentDayIndex()
		: 1;

	if (IEGA_TimeWeatherPort* WeatherPort = TimeWeatherPort.GetInterface())
	{
		BatchCtx.TimeWeatherSnapshot = WeatherPort->FormatTimeWeatherCompact();
	}

	BatchCtx.Bystanders.Reserve(SelectedBystanders.Num());
	for (const FName& BystanderId : SelectedBystanders)
	{
		FEGA_DirectorBystanderContext BystanderCtx;
		BystanderCtx.NPCId = BystanderId;

		if (const FEGA_NPCSpatialState* SpatialState = RegisteredNPCSpatialStates.Find(BystanderId))
		{
			BystanderCtx.CharacterCard = SpatialState->CharacterCard.Get();
			BystanderCtx.ShortPersonaSummary = SpatialState->ShortPersonaSummary;
		}

		if (BystanderCtx.ShortPersonaSummary.IsEmpty() && !IsValid(BystanderCtx.CharacterCard))
		{
			BystanderCtx.ShortPersonaSummary = FString::Printf(TEXT("Nearby bystander %s"), *BystanderId.ToString());
		}

		BystanderCtx.SubjectRelation.NPCId = BystanderId;
		BystanderCtx.SubjectRelation.SubjectKey = EffectiveSubject;
		if (IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
		{
			MemorySub->GetSubjectRelation(BystanderId, EffectiveSubject, BystanderCtx.SubjectRelation);
		}

		BatchCtx.Bystanders.Add(MoveTemp(BystanderCtx));
	}

	const FEGA_AssembledPromptBundle BatchBundle = FEGA_PromptAssembler::AssembleDirectorBatchPrompt(BatchCtx, Config);
	if (BatchBundle.bBypassedByDisabledEngine) return FGuid();

	FEGA_InferencePoolRequest PoolReq;
	PoolReq.RequestId = FGuid::NewGuid();
	PoolReq.NPCId = SelectedBystanders[0];
	PoolReq.SubjectKey = EffectiveSubject;
	PoolReq.Priority = EEGA_InferencePriority::LOD1_DirectorBystander;
	PoolReq.TaskKind = EEGA_InferenceTaskKind::DirectorBatch;
	PoolReq.SystemPrompt = BatchBundle.FullSystemPrompt;
	PoolReq.UserPrompt = BatchBundle.FullUserPrompt;
	PoolReq.Temperature = Config.CloudEndpoint.ActorTemperature;
	PoolReq.MaxTokens = FMath::Clamp(Config.CloudEndpoint.MaxCompletionTokens, 64, 16384);
	PoolReq.bStream = false;

	const FName PrimaryAnchorNPCId = SelectedBystanders[0];
	const uint64 ExpectedGeneration = TimelineGeneration;
	TWeakObjectPtr<UEGA_HarnessWorldSubsystem> WeakSelf(this);
	TSharedRef<bool> bCompletedInline = MakeShared<bool>(false);

	FEGA_InferencePoolCallbacks Callbacks;
	Callbacks.OnCompleted.BindLambda(
		[WeakSelf, ExpectedGeneration, PrimaryAnchorNPCId, EffectiveSubject, BatchBundle, OnCompleted, bCompletedInline](const FEGA_InferenceCompletionResult& Result)
		{
			*bCompletedInline = true;
			UEGA_HarnessWorldSubsystem* Self = WeakSelf.Get();
			if (IsValid(Self))
			{
				Self->ActiveWorldSystem2RequestIds.Remove(Result.RequestId);
			}
			if (!IsValid(Self) || Self->TimelineGeneration != ExpectedGeneration)
			{
				OnCompleted.ExecuteIfBound(false, FEGA_DirectorBatchOutput());
				return;
			}
			FEGA_DirectorBatchOutput ParsedBatch = Result.DirectorBatchOutput;
			bool bBatchSuccess = Result.bSuccess && !Result.bWasCancelled;
			if (bBatchSuccess && ParsedBatch.Reactions.IsEmpty() && !Result.RawStructuredJson.IsEmpty())
			{
				bBatchSuccess = FEGA_SchemaCompiler::DeserializeJsonToStruct(Result.RawStructuredJson, ParsedBatch);
			}

			if (bBatchSuccess)
			{
				const FEGA_FeatureConfig& ActiveConfig = UEGA_DeveloperSettings::GetActiveConfig();
				if (FEGA_TelemetryLogger::IsTelemetryEnabled(ActiveConfig))
				{
					FEGA_TelemetryRecord Record;
					Record.TurnId = Result.RequestId;
					Record.SessionId = Self->TelemetrySessionId;
					Record.NPCId = PrimaryAnchorNPCId;
					Record.SubjectKey = EffectiveSubject;
					Record.TaskType = EEGA_TelemetryTaskType::DirectorBatch;
					Record.StaticPrefixPrompt = BatchBundle.StaticCachePrefix;
					Record.DynamicSuffixPrompt = BatchBundle.DynamicTurnSuffix;
					Record.ExtractedThinkTrace = Result.ExtractedThinkTrace;
					Record.StructuredOutputJson = Result.RawStructuredJson;
					Record.LatencyTTFTMs = Result.LatencyTTFTMs;
					Record.LatencyTotalMs = Result.LatencyTotalMs;
					Record.QualityLabel = EEGA_TelemetryQualityLabel::Unlabeled;
					Record.RecordedUtc = FDateTime::UtcNow();
					Self->TelemetryLogger.AppendRecord(Record, Self->GetActiveTelemetryFilePath(), ActiveConfig);
				}
			}

			OnCompleted.ExecuteIfBound(bBatchSuccess, ParsedBatch);
			if (Self)
			{
				Self->OnDirectorBatchCompleted.Broadcast(Result.RequestId, bBatchSuccess, ParsedBatch);
			}
		});

	const FGuid DispatchedId = InferencePool->SubmitInferenceRequest(PoolReq, Callbacks);
	if (DispatchedId.IsValid() && !(*bCompletedInline))
	{
		ActiveWorldSystem2RequestIds.Add(DispatchedId);
	}
	return DispatchedId;
}

int32 UEGA_HarnessWorldSubsystem::ScanAndPropagateProximityGossip(int32 CurrentDay, float EncounterRadiusCm)
{
	if (!HasHarnessAuthority()) return 0;
	if (EncounterRadiusCm <= 0.0f) return 0;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!FEGA_MemoryRetentionSolver::IsZeroComputeGossipEnabled(Config)) return 0;

	UEGA_MemorySubsystem* MemorySub = ResolveMemorySubsystem();
	if (!IsValid(MemorySub) || !MemorySub->IsMemorySystemEnabled()) return 0;

	TArray<TPair<FName, FVector>> EligibleNPCs;
	EligibleNPCs.Reserve(RegisteredNPCSpatialStates.Num());
	for (const TPair<FName, FEGA_NPCSpatialState>& Pair : RegisteredNPCSpatialStates)
	{
		const FEGA_NPCSpatialState& SpatialState = Pair.Value;
		if (SpatialState.NPCId.IsNone()) continue;

		const bool bInGossipActiveLOD = SpatialState.AssignedLOD == EEGA_CognitiveLOD::LOD0_HeroFocus
			|| SpatialState.AssignedLOD == EEGA_CognitiveLOD::LOD1_DirectorBystander
			|| SpatialState.AssignedLOD == EEGA_CognitiveLOD::LOD2_SymbolicBackground;
		if (!bInGossipActiveLOD) continue;

		EligibleNPCs.Emplace(SpatialState.NPCId, SpatialState.WorldLocation);
	}

	if (EligibleNPCs.Num() < 2) return 0;

	EligibleNPCs.Sort(
		[](const TPair<FName, FVector>& LHS, const TPair<FName, FVector>& RHS)
		{
			return FNameLexicalLess()(LHS.Key, RHS.Key);
		});

	const int32 EffectiveDay = (CurrentDay > 0) ? CurrentDay : MemorySub->GetCurrentDayIndex();
	return EGA_HarnessInternal::PropagatePairwiseGossipBetweenNPCs(
		MemorySub,
		EligibleNPCs,
		RegisteredNPCSpatialStates,
		bUsePersonaBiasedGossip,
		EffectiveDay,
		EncounterRadiusCm);
}

int32 UEGA_HarnessWorldSubsystem::TickAndPropagateThrottledProximityGossip(
	int32 CurrentDay,
	float EncounterRadiusCm,
	double CurrentWorldSeconds)
{
	if (!HasHarnessAuthority()) return 0;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!FEGA_MemoryRetentionSolver::IsZeroComputeGossipEnabled(Config)) return 0;

	const float EffectiveRadiusCm = (EncounterRadiusCm < 0.0f)
		? FMath::Max(0.0f, Config.HarnessAndLorebook.LocalSurroundingsRadiusCm)
		: EncounterRadiusCm;
	if (EffectiveRadiusCm <= 0.0f) return 0;

	UEGA_MemorySubsystem* MemorySub = ResolveMemorySubsystem();
	if (!IsValid(MemorySub) || !MemorySub->IsMemorySystemEnabled()) return 0;

	const double EffectiveTimeSec = (CurrentWorldSeconds >= 0.0) ? CurrentWorldSeconds : ResolveWorldTimeSeconds();
	TArray<FName> CandidateIds;
	RegisteredNPCSpatialStates.GetKeys(CandidateIds);
	CandidateIds.Sort(FNameLexicalLess());

	// Collect ALL LOD0..LOD2 NPCs as potential receivers so phase-offset LOD1/LOD2 neighbors still receive gossip
	// whenever a due sender ticks, while gating pair frequency with a cooldown to prevent per-tick storms.
	TArray<TPair<FName, FVector>> AllEligibleNeighbors;
	TArray<TPair<FName, FVector>> DueSenders;
	AllEligibleNeighbors.Reserve(CandidateIds.Num());
	DueSenders.Reserve(CandidateIds.Num());

	for (const FName& CandidateId : CandidateIds)
	{
		if (CandidateId.IsNone()) continue;
		const FEGA_NPCSpatialState* SpatialState = RegisteredNPCSpatialStates.Find(CandidateId);
		if (!SpatialState) continue;

		const bool bInGossipActiveLOD = SpatialState->AssignedLOD == EEGA_CognitiveLOD::LOD0_HeroFocus
			|| SpatialState->AssignedLOD == EEGA_CognitiveLOD::LOD1_DirectorBystander
			|| SpatialState->AssignedLOD == EEGA_CognitiveLOD::LOD2_SymbolicBackground;
		if (!bInGossipActiveLOD) continue;

		AllEligibleNeighbors.Emplace(SpatialState->NPCId, SpatialState->WorldLocation);
		if (ShouldEvaluateNPCLogicAtLOD(CandidateId, EffectiveTimeSec))
		{
			DueSenders.Emplace(SpatialState->NPCId, SpatialState->WorldLocation);
		}
	}

	if (DueSenders.IsEmpty() || AllEligibleNeighbors.Num() < 2) return 0;

	static constexpr double GossipPairCooldownSeconds = 10.0;
	const double MaxEncounterDistSq = FMath::Square(static_cast<double>(EffectiveRadiusCm));
	const int32 EffectiveDay = (CurrentDay > 0) ? CurrentDay : MemorySub->GetCurrentDayIndex();
	int32 TotalPropagations = 0;

	for (const TPair<FName, FVector>& Sender : DueSenders)
	{
		for (const TPair<FName, FVector>& Receiver : AllEligibleNeighbors)
		{
			if (Sender.Key == Receiver.Key) continue;
			if (FVector::DistSquared(Sender.Value, Receiver.Value) > MaxEncounterDistSq) continue;

			const TPair<FName, FName> PairKey(Sender.Key, Receiver.Key);
			if (const double* LastPairSec = LastGossipPairWorldSeconds.Find(PairKey))
			{
				if ((EffectiveTimeSec - *LastPairSec) < GossipPairCooldownSeconds) continue;
			}

			int32 Transferred = 0;
			int32 Conflicts = 0;
			if (EGA_HarnessInternal::PropagateDirectedEncounterGossip(
				MemorySub,
				Sender.Key,
				Receiver.Key,
				RegisteredNPCSpatialStates,
				bUsePersonaBiasedGossip,
				EffectiveDay,
				&Transferred,
				&Conflicts))
			{
				LastGossipPairWorldSeconds.Add(PairKey, EffectiveTimeSec);
				TotalPropagations += (Transferred + Conflicts);
			}
		}
	}

	return TotalPropagations;
}

bool UEGA_HarnessWorldSubsystem::TriggerAuthoritativeDayAdvanceAndSleepRumination(
	int32 NewDayIndex,
	const TArray<TPair<FName, FName>>& CandidateNPCSubjectPairs,
	int32* OutQueuedRuminations)
{
	if (OutQueuedRuminations) *OutQueuedRuminations = 0;
	LastSleepRuminationRequestIds.Reset();

	if (!HasHarnessAuthority()) return false;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine || !Config.MemoryAndGossip.bEnableSQLiteWorkingMemory) return false;

	UEGA_MemorySubsystem* MemorySub = ResolveMemorySubsystem();
	if (!IsValid(MemorySub) || !MemorySub->IsMemorySystemEnabled()) return false;

	const int32 EffectiveNewDay = FMath::Max(1, NewDayIndex);
	const int32 DaysElapsed = FMath::Max(0, EffectiveNewDay - MemorySub->GetCurrentDayIndex());
	if (!MemorySub->AdvanceDayAndDecayMemories(DaysElapsed, EffectiveNewDay)) return false;

	// Zero-Fake-Switch: when Sleep Rumination or System 2 tier is off, daily Ebbinghaus decay succeeds with 0 LLM calls!
	if (!Config.MemoryAndGossip.bEnableSleepRumination || Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree) return true;
	if (CandidateNPCSubjectPairs.IsEmpty() || Config.MemoryAndGossip.MaxSleepRuminationNPCs <= 0) return true;

	UEGA_InferencePoolSubsystem* InferencePool = ResolveInferencePoolSubsystem();
	if (!IsValid(InferencePool)) return true;

	struct FRuminationCandidate
	{
		FName NPCId = NAME_None;
		FName SubjectKey = NAME_None;
		bool bHasPendingConsolidation = false;
		float TensionScore = 0.0f;
		int32 InputOrder = 0;
	};

	TArray<FRuminationCandidate> RankedCandidates;
	RankedCandidates.Reserve(CandidateNPCSubjectPairs.Num());
	TSet<FName> SeenNPCIds;

	for (int32 PairIdx = 0; PairIdx < CandidateNPCSubjectPairs.Num(); ++PairIdx)
	{
		const FName CandidateNPCId = CandidateNPCSubjectPairs[PairIdx].Key;
		if (CandidateNPCId.IsNone() || SeenNPCIds.Contains(CandidateNPCId)) continue;
		SeenNPCIds.Add(CandidateNPCId);

		const FName EffectiveSubject = CandidateNPCSubjectPairs[PairIdx].Value.IsNone()
			? FName(TEXT("Player_Default"))
			: CandidateNPCSubjectPairs[PairIdx].Value;

		FEGA_NPCCognitiveProfileRow Profile;
		const bool bHasProfile = MemorySub->GetCognitiveProfile(CandidateNPCId, Profile);

		TArray<FEGA_PendingInboxEntry> PendingInbox;
		MemorySub->GetPendingInbox(CandidateNPCId, PendingInbox);

		FEGA_NPCSubjectRelationRow Relation;
		MemorySub->GetSubjectRelation(CandidateNPCId, EffectiveSubject, Relation);

		TArray<FEGA_EpisodicMemorySlot> EpisodicSlots;
		MemorySub->GetEpisodicMemories(CandidateNPCId, EpisodicSlots);

		float MaxRetention = 0.0f;
		for (const FEGA_EpisodicMemorySlot& Slot : EpisodicSlots)
		{
			if (!Slot.IsEmptySlot())
			{
				MaxRetention = FMath::Max(MaxRetention, Slot.CurrentRetentionScore);
			}
		}

		const float PeakEmotion = FMath::Max3(Relation.FearScore, Relation.DisgustScore, Relation.RespectScore);
		const float CombinedEmotion = Relation.FearScore + Relation.DisgustScore + (0.5f * Relation.RespectScore);

		FRuminationCandidate Entry;
		Entry.NPCId = CandidateNPCId;
		Entry.SubjectKey = EffectiveSubject;
		Entry.bHasPendingConsolidation = (bHasProfile && Profile.bNeedsConsolidation) || !PendingInbox.IsEmpty();
		Entry.TensionScore = (PeakEmotion * 2.0f) + (CombinedEmotion * 0.25f) + MaxRetention + (static_cast<float>(PendingInbox.Num()) * 25.0f);
		Entry.InputOrder = PairIdx;
		RankedCandidates.Add(Entry);
	}

	if (RankedCandidates.IsEmpty()) return true;

	RankedCandidates.Sort(
		[](const FRuminationCandidate& LHS, const FRuminationCandidate& RHS)
		{
			if (LHS.bHasPendingConsolidation != RHS.bHasPendingConsolidation) return LHS.bHasPendingConsolidation;
			if (!FMath::IsNearlyEqual(LHS.TensionScore, RHS.TensionScore)) return LHS.TensionScore > RHS.TensionScore;
			return LHS.InputOrder < RHS.InputOrder;
		});

	const int32 MaxSelectedNPCs = FMath::Clamp(Config.MemoryAndGossip.MaxSleepRuminationNPCs, 1, 8);
	const int32 NumToDispatch = FMath::Min(MaxSelectedNPCs, RankedCandidates.Num());
	int32 QueuedCount = 0;

	for (int32 Index = 0; Index < NumToDispatch; ++Index)
	{
		const FRuminationCandidate& Selected = RankedCandidates[Index];
		FEGA_NPCCognitiveProfileRow Profile;
		const bool bClearedDirty = MemorySub->GetCognitiveProfile(Selected.NPCId, Profile) && Profile.bNeedsConsolidation;
		if (bClearedDirty)
		{
			Profile.bNeedsConsolidation = false;
			Profile.LastConsolidatedDay = EffectiveNewDay;
			MemorySub->UpsertCognitiveProfile(Profile);
		}

		const FGuid RequestId = DispatchConsolidationRequestInternal(
			Selected.NPCId,
			Selected.SubjectKey,
			EffectiveNewDay,
			/*bIsSleepRumination=*/true,
			ResolveRegisteredCharacterCard(Selected.NPCId, nullptr),
			FOnEGAConsolidationCompleted());
		if (RequestId.IsValid())
		{
			LastSleepRuminationRequestIds.Add(RequestId);
			++QueuedCount;
		}
		else if (bClearedDirty)
		{
			Profile.bNeedsConsolidation = true;
			MemorySub->UpsertCognitiveProfile(Profile);
		}
	}

	if (OutQueuedRuminations) *OutQueuedRuminations = QueuedCount;
	return true;
}

FGuid UEGA_HarnessWorldSubsystem::ExecuteLazyConsolidationForNPC(
	FName NPCId,
	FName SubjectKey,
	int32 CurrentDay,
	FOnEGAConsolidationCompleted OnCompleted,
	const UEGA_CharacterCardDataAsset* CharacterCard)
{
	if (!HasHarnessAuthority()) return FGuid();
	if (NPCId.IsNone()) return FGuid();

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	const bool bConsolidationAllowed = Config.CoreAndTier.bEnableEmergentAgentEngine
		&& Config.CoreAndTier.ActiveTier != EEGA_HardwareTier::Tier0_PureStateTree
		&& Config.MemoryAndGossip.bEnableSQLiteWorkingMemory
		&& Config.MemoryAndGossip.bEnableLazyMemoryConsolidation;
	if (!bConsolidationAllowed) return FGuid();

	UEGA_MemorySubsystem* MemorySub = ResolveMemorySubsystem();
	UEGA_InferencePoolSubsystem* InferencePool = ResolveInferencePoolSubsystem();
	if (!IsValid(MemorySub) || !IsValid(InferencePool) || !MemorySub->IsMemorySystemEnabled()) return FGuid();

	const int32 EffectiveDay = (CurrentDay > 0) ? CurrentDay : MemorySub->GetCurrentDayIndex();
	return DispatchConsolidationRequestInternal(
		NPCId,
		SubjectKey,
		EffectiveDay,
		/*bIsSleepRumination=*/false,
		CharacterCard,
		MoveTemp(OnCompleted));
}

EEGA_HarnessTurnStatus UEGA_HarnessWorldSubsystem::SubmitDialogueTurn(
	const FEGA_DialogueTurnRequest& Request,
	FEGA_HarnessTurnResult& OutResult)
{
	return SubmitPlayerDialogueTurn(Request, &OutResult);
}

void UEGA_HarnessWorldSubsystem::PopulateTurnResultSystem1Fields(
	FEGA_HarnessTurnResult& InOutResult,
	const FEGA_System1EvaluationResult& S1Eval,
	FGameplayTag MountedSkillTag)
{
	InOutResult.System1JailbreakScore = S1Eval.JailbreakScore;
	InOutResult.System1FastIntentTag = S1Eval.SkillIntentTag;
	InOutResult.System1SourceLabel = S1Eval.SourceModeLabel;
	InOutResult.System1ReflexEmotion = S1Eval.ReflexEmotion;
	InOutResult.System1ReflexGesture = S1Eval.ReflexGesture;
	InOutResult.System1OffenseScore = S1Eval.OffenseScore;
	InOutResult.System1LatencyMs = S1Eval.LatencyMs;
	InOutResult.System1MountedSkillTag = MountedSkillTag;
}

void UEGA_HarnessWorldSubsystem::PopulateTelemetrySystem1Fields(
	FEGA_TelemetryRecord& InOutRecord,
	const FEGA_System1EvaluationResult& S1Eval)
{
	InOutRecord.System1SourceLabel = S1Eval.SourceModeLabel;
	InOutRecord.System1JailbreakScore = S1Eval.JailbreakScore;
	InOutRecord.System1PredictedEmotion = EGA_HarnessInternal::FaceEmotionToLiteralString(S1Eval.ReflexEmotion);
	InOutRecord.System1PredictedIntentTag = S1Eval.SkillIntentTag.IsValid() ? S1Eval.SkillIntentTag.ToString() : FString();
	InOutRecord.System1OffenseScore = S1Eval.OffenseScore;
	InOutRecord.System1LatencyMs = S1Eval.LatencyMs;
}

FEGA_System1LiveDiagnosticSnapshot UEGA_HarnessWorldSubsystem::RecordAndBroadcastSystem1Diagnostics(
	FName NPCId,
	const FGuid& TurnId,
	const FEGA_System1EvaluationResult& S1Eval,
	FGameplayTag MountedSkillTag,
	bool bTriggeredPreTTFT,
	bool bInjectedOffenseBias)
{
	FEGA_System1LiveDiagnosticSnapshot Snap;
	Snap.NPCId = NPCId;
	Snap.TurnId = TurnId;
	Snap.System1SourceLabel = S1Eval.SourceModeLabel;
	Snap.LatencyMs = S1Eval.LatencyMs;
	Snap.JailbreakScore = S1Eval.JailbreakScore;
	Snap.ReflexEmotion = S1Eval.ReflexEmotion;
	Snap.ReflexGesture = S1Eval.ReflexGesture;
	Snap.SkillIntentTag = S1Eval.SkillIntentTag;
	Snap.MountedSkillTag = MountedSkillTag;
	Snap.OffenseScore = S1Eval.OffenseScore;
	Snap.bIsSafe = S1Eval.bIsSafe;
	Snap.bTriggeredPreTTFTEmbodiment = bTriggeredPreTTFT;
	Snap.bInjectedOffenseBias = bInjectedOffenseBias;

	if (!NPCId.IsNone())
	{
		FNPCContextRuntimeState& State = NPCContextStates.FindOrAdd(NPCId);
		State.LastSystem1Diagnostics = Snap;
		State.bHasSystem1Diagnostics = true;
	}

	OnSystem1DiagnosticUpdated.Broadcast(Snap);
	return Snap;
}

bool UEGA_HarnessWorldSubsystem::ShouldTriggerSpeculativePreTTFTEmbodiment(
	const FEGA_FeatureConfig& Config,
	const FEGA_System1EvaluationResult& S1Eval) const
{
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine
		|| !Config.SensoryAndAntiAbuse.bEnableSystem1Classifier
		|| !Config.SensoryAndAntiAbuse.bEnablePreTTFTReflexEmbodiment)
	{
		return false;
	}
	if (!S1Eval.bIsSafe) return false;
	if (S1Eval.ReflexEmotion == EEGA_FaceEmotion::Neutral && S1Eval.ReflexGesture == EEGA_GestureIntent::None) return false;

	const UEGA_InferencePoolSubsystem* InferencePool = ResolveInferencePoolSubsystem();
	const bool bHasSyncTestOrSimBackend = IsValid(InferencePool)
		&& (InferencePool->GetCustomLLMBackend().GetInterface() != nullptr
			|| InferencePool->GetCustomLLMBackend().GetObject() != nullptr
			|| InferencePool->HasMockInferenceDispatch());
	return !bHasSyncTestOrSimBackend;
}

bool UEGA_HarnessWorldSubsystem::RunPreSystem1DialogueGates(
	const FEGA_DialogueTurnRequest& Request,
	const FEGA_FeatureConfig& Config,
	FEGA_HarnessTurnResult& OutResult,
	EEGA_HarnessTurnStatus& OutRejectedStatus,
	FName& OutEffectiveSubjectKey,
	double& OutWorldSeconds,
	FString& OutPersonaName)
{
	// Gate 0: Multiplayer Server Authority Gate (AGENTS.md) & Argument Validation
	if (!HasHarnessAuthority())
	{
		UE_LOG(LogEGA, Warning, TEXT("[EGA_HarnessWorldSubsystem] Dialogue turn blocked on non-authoritative client (NPC=%s)."), *Request.NPCId.ToString());
		OutRejectedStatus = EEGA_HarnessTurnStatus::RejectedNoAuthority;
		return false;
	}

	if (Request.NPCId.IsNone())
	{
		OutRejectedStatus = EEGA_HarnessTurnStatus::RejectedInvalidArguments;
		return false;
	}

	// Gate 1: Zero-Fake-Switch (Engine Disabled or Tier0_PureStateTree -> 0 LLM calls + Static Fallback)
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine || Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree)
	{
		OutResult.SanitizeResult.Verdict = EEGA_InputSanitizeVerdict::BypassDisabledEngine;
		OutResult.SanitizeResult.bAllowLLMCall = false;
		OutResult.SanitizeResult.bAllowContextAndMemoryWrite = false;
		OutResult.SanitizeResult.bTriggerStaticFallbackDialogue = true;

		if (IEGA_QuestGuardPort* GuardPort = QuestGuardPort.GetInterface())
		{
			OutResult.bStaticFallbackTriggered = GuardPort->TriggerFallbackStaticDialogue(Request.InitiatorActor, Request.NPCId);
		}
		OutRejectedStatus = EEGA_HarnessTurnStatus::FallbackStaticDialogue;
		return false;
	}

	// Gate 1.5: Combat / Incapacitation LLM Suspension Guard (0 LLM tokens consumed during active L2/L3 combat or KO/death)
	const bool bTaggedCombatOrIncap = Request.ActiveNPCStateTags.HasTag(EGA_Tags::State_InCombat)
		|| Request.ActiveNPCStateTags.HasTag(EGA_Tags::State_KnockedOut)
		|| Request.ActiveNPCStateTags.HasTag(EGA_Tags::State_PermanentlyDead);
	if (bTaggedCombatOrIncap || IsNPCCombatLLMSuspended(Request.NPCId))
	{
		OutResult.LocalFallbackBark = TEXT("对方正在战斗或已失去意识，无法正常交谈。");
		OutResult.SanitizeResult.bAllowLLMCall = false;
		OutResult.SanitizeResult.bAllowContextAndMemoryWrite = false;
		OutResult.SanitizeResult.LocalFallbackBark = OutResult.LocalFallbackBark;
		OutRejectedStatus = EEGA_HarnessTurnStatus::SuspendedInCombat;
		return false;
	}

	OutEffectiveSubjectKey = ResolveEffectiveSubjectKey(Request);
	OutWorldSeconds = ResolveWorldTimeSeconds(Request.ExplicitWorldTimeSeconds);
	UEGA_MemorySubsystem* MemorySub = ResolveMemorySubsystem();
	FNPCContextRuntimeState& NPCState = NPCContextStates.FindOrAdd(Request.NPCId);
	if (IsValid(Request.CharacterCard))
	{
		NPCState.LastKnownCharacterCard = Request.CharacterCard;
	}

	// Gate 2: Active Per-Subject Quarantine Check (`IsSubjectCurrentlyIgnored` -> 0 LLM calls)
	// High-salience crises (Fear >= 80, active State_Panicked, or physical evidence presented) ALWAYS supersede
	// petty anti-repeat cold-shoulder so an NPC never calmly ignores a player right after a murder or threat!
	bool bCurrentlyIgnored = false;
	FEGA_NPCSubjectRelationRow ExistingRel;
	bool bFoundAuthoritativeRelation = false;
	if (IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
	{
		bFoundAuthoritativeRelation = MemorySub->GetSubjectRelation(Request.NPCId, OutEffectiveSubjectKey, ExistingRel);
		if (bFoundAuthoritativeRelation)
		{
			if (ExistingRel.IsIgnoredAt(OutWorldSeconds))
			{
				bCurrentlyIgnored = true;
			}
			else
			{
				NPCState.FallbackIgnoreUntilBySubject.Remove(OutEffectiveSubjectKey);
				if (ExistingRel.IgnoreUntilWorldSeconds > 0.0 && OutWorldSeconds >= ExistingRel.IgnoreUntilWorldSeconds)
				{
					// Cooldown just expired: clear stale repeat history window so a single utterance does not instantly re-ban.
					NPCState.RecentPlayerInputsBySubject.Remove(OutEffectiveSubjectKey);
				}
			}
		}
	}
	if (!bCurrentlyIgnored && !bFoundAuthoritativeRelation)
	{
		if (const double* FallbackUntil = NPCState.FallbackIgnoreUntilBySubject.Find(OutEffectiveSubjectKey))
		{
			if (OutWorldSeconds < *FallbackUntil)
			{
				bCurrentlyIgnored = true;
			}
			else
			{
				NPCState.FallbackIgnoreUntilBySubject.Remove(OutEffectiveSubjectKey);
				NPCState.RecentPlayerInputsBySubject.Remove(OutEffectiveSubjectKey);
			}
		}
	}

	if (bCurrentlyIgnored
		&& ShouldBypassPettyQuarantineForCrisisOrEvidence(
			Request,
			OutEffectiveSubjectKey,
			MemorySub,
			bFoundAuthoritativeRelation ? &ExistingRel : nullptr))
	{
		ClearNPCQuarantineState(Request.NPCId, OutEffectiveSubjectKey);
		bCurrentlyIgnored = false;
	}

	OutPersonaName = ResolvePersonaNameForRequest(Request);

	if (bCurrentlyIgnored)
	{
		const FString ColdShoulderBark = FString::Printf(
			TEXT("（%s厌烦地背过身去，完全不想搭理你。）"),
			*OutPersonaName);
		OutResult.TriggeredStateTreeEventTag = EGA_Tags::StateTreeEvent_System_IgnorePlayer;
		OutResult.LocalFallbackBark = ColdShoulderBark;
		OutResult.SanitizeResult.Verdict = EEGA_InputSanitizeVerdict::QuarantineIgnore3;
		OutResult.SanitizeResult.LocalFallbackBark = ColdShoulderBark;
		OutResult.SanitizeResult.bAllowLLMCall = false;
		OutResult.SanitizeResult.bAllowContextAndMemoryWrite = false;
		OutResult.SanitizeResult.TriggeredStateTreeEventTag = EGA_Tags::StateTreeEvent_System_IgnorePlayer;
		OnNPCStateTreeEventTriggered.Broadcast(Request.NPCId, OutEffectiveSubjectKey, EGA_Tags::StateTreeEvent_System_IgnorePlayer);
		OutRejectedStatus = EEGA_HarnessTurnStatus::QuarantinedIgnored;
		return false;
	}

	// Gate 3a: System 0 Input Sanitizer (<1ms truncation, token strip, entropy & repeat classification)
	if (Request.bIsProactiveSystemFollowup)
	{
		const FString EffectiveFollowupInput = Request.RawPlayerInput.TrimStartAndEnd().IsEmpty()
			? TEXT("[SystemFollowup: Report physical action result in character]")
			: Request.RawPlayerInput;
		TArray<FString> EmptyRepeatWindow;
		OutResult.SanitizeResult = FEGA_InputSanitizer::SanitizePlayerInput(
			EffectiveFollowupInput,
			EmptyRepeatWindow,
			Config,
			OutPersonaName);
		OutResult.SanitizeResult.bAllowLLMCall = true;
		OutResult.SanitizeResult.bAllowContextAndMemoryWrite = true;
		return true;
	}

	TArray<FString>& SubjectInputHistory = NPCState.RecentPlayerInputsBySubject.FindOrAdd(OutEffectiveSubjectKey);
	OutResult.SanitizeResult = FEGA_InputSanitizer::SanitizePlayerInput(
		Request.RawPlayerInput,
		SubjectInputHistory,
		Config,
		OutPersonaName);

	if (OutResult.SanitizeResult.Verdict == EEGA_InputSanitizeVerdict::RejectedEmptyInput
		|| OutResult.SanitizeResult.Verdict == EEGA_InputSanitizeVerdict::RejectedLowEntropySpam)
	{
		OutResult.LocalFallbackBark = OutResult.SanitizeResult.LocalFallbackBark;
		OutRejectedStatus = EEGA_HarnessTurnStatus::RejectedSanitizerSpam;
		return false;
	}

	return true;
}

FEGA_System1EvaluationContext UEGA_HarnessWorldSubsystem::BuildSystem1EvaluationContext(
	const FEGA_DialogueTurnRequest& Request,
	const FString& SanitizedInput,
	const FEGA_FeatureConfig& /*Config*/) const
{
	FEGA_System1EvaluationContext S1Ctx;
	S1Ctx.PlayerText = SanitizedInput;
	S1Ctx.NPCId = Request.NPCId;
	S1Ctx.LocationTag = Request.CurrentLocationTag;
	if (!S1Ctx.LocationTag.IsValid())
	{
		if (const FEGA_NPCSpatialState* SpatialState = RegisteredNPCSpatialStates.Find(Request.NPCId))
		{
			S1Ctx.LocationTag = SpatialState->CurrentLocationTag;
		}
	}

	S1Ctx.bHasHeldEvidence = !Request.HeldEvidenceDescription.TrimStartAndEnd().IsEmpty();
	if (!S1Ctx.bHasHeldEvidence)
	{
		if (IEGA_InventoryPort* InventoryPort = EGA_HarnessInternal::FindInventoryPortOnActor(Request.InitiatorActor))
		{
			FEGA_HeldEvidenceDescriptor HeldDesc;
			if (InventoryPort->GetHeldEvidenceDescriptor(HeldDesc))
			{
				S1Ctx.bHasHeldEvidence = HeldDesc.bIsPhysicalEvidence
					|| !HeldDesc.HiddenMetadataSummary.IsEmpty()
					|| !HeldDesc.EvidenceTags.IsEmpty();
			}
		}
	}

	auto AppendCandidateSkillTags = [&S1Ctx](const UEGA_SkillDataAsset* SkillAsset)
	{
		if (!IsValid(SkillAsset) || !SkillAsset->SkillTag.IsValid()) return;
		S1Ctx.CandidateSkillGameplayTags.AddUnique(SkillAsset->SkillTag);
		S1Ctx.CandidateSkillTags.AddUnique(SkillAsset->SkillTag.ToString());
	};

	auto IsAuthorizedForGlobalDynamicSkill = [&Request](const UEGA_SkillDataAsset* SkillAsset) -> bool
	{
		if (!IsValid(SkillAsset)) return false;
		FGameplayTagContainer EffectiveKnowledge = Request.AuthorizedKnowledgeTags;
		if (IsValid(Request.CharacterCard)) EffectiveKnowledge.AppendTags(Request.CharacterCard->KnowledgePermissionTags);

		if (!SkillAsset->RequiredKnowledgeTagsForDynamicMount.IsEmpty())
		{
			return EffectiveKnowledge.HasAll(SkillAsset->RequiredKnowledgeTagsForDynamicMount);
		}
		if (SkillAsset->SkillTag == EGA_Tags::Skill_GuardInterrogation)
		{
			return EffectiveKnowledge.HasTag(EGA_Tags::Knowledge_TownGuard);
		}
		if (SkillAsset->SkillTag == EGA_Tags::Skill_Bartender)
		{
			return EffectiveKnowledge.HasTag(EGA_Tags::Knowledge_TavernStaff);
		}
		return true;
	};

	for (const UEGA_SkillDataAsset* SkillPtr : Request.MountedSkills) AppendCandidateSkillTags(SkillPtr);
	for (const UEGA_SkillDataAsset* CandPtr : Request.CandidateDynamicSkills) AppendCandidateSkillTags(CandPtr);
	for (const TObjectPtr<const UEGA_SkillDataAsset>& RegPtr : RegisteredDynamicSkillCandidates)
	{
		if (IsAuthorizedForGlobalDynamicSkill(RegPtr.Get())) AppendCandidateSkillTags(RegPtr.Get());
	}

	return S1Ctx;
}

const UEGA_SkillDataAsset* UEGA_HarnessWorldSubsystem::ResolveDynamicSkillForSlot4(
	FGameplayTag SkillIntentTag,
	const FEGA_DialogueTurnRequest& Request,
	const FEGA_FeatureConfig& Config,
	TArray<const UEGA_SkillDataAsset*>& InOutMountedSkills,
	FGameplayTag& OutEffectiveSkillTag) const
{
	OutEffectiveSkillTag = FGameplayTag();

	if (!Config.SensoryAndAntiAbuse.bEnableSystem1Classifier
		|| !Config.HarnessAndLorebook.bEnableProgressiveSkillMounting
		|| !Config.SensoryAndAntiAbuse.bEnableSystem1DynamicSkillMount)
	{
		return nullptr;
	}

	if (!SkillIntentTag.IsValid()
		|| SkillIntentTag == EGA_Tags::StateTreeEvent_Root.GetTag()
		|| SkillIntentTag == EGA_Tags::StateTreeEvent_ActionPlan_Execute.GetTag())
	{
		return nullptr;
	}

	const int32 EffectiveMaxTools = FMath::Clamp(
		Config.HarnessAndLorebook.MaxActiveMCPTools,
		0,
		FEGA_PromptAssembler::HardMaxActiveMCPTools);
	if (EffectiveMaxTools <= 0) return nullptr;

	// Check if an already-mounted skill satisfies this intent without adding duplicates
	for (const UEGA_SkillDataAsset* Mounted : InOutMountedSkills)
	{
		if (EGA_HarnessInternal::SkillMatchesIntentTag(Mounted, SkillIntentTag, false))
		{
			OutEffectiveSkillTag = Mounted->SkillTag;
			return nullptr;
		}
	}
	for (const UEGA_SkillDataAsset* Mounted : InOutMountedSkills)
	{
		if (EGA_HarnessInternal::SkillMatchesIntentTag(Mounted, SkillIntentTag, true))
		{
			OutEffectiveSkillTag = Mounted->SkillTag;
			return nullptr;
		}
	}

	TArray<const UEGA_SkillDataAsset*> CandidatePool;
	CandidatePool.Reserve(Request.CandidateDynamicSkills.Num() + RegisteredDynamicSkillCandidates.Num());
	auto AppendCandidate = [&CandidatePool, &InOutMountedSkills](const UEGA_SkillDataAsset* SkillAsset)
	{
		if (!IsValid(SkillAsset) || InOutMountedSkills.Contains(SkillAsset)) return;
		CandidatePool.AddUnique(SkillAsset);
	};

	auto IsAuthorizedForGlobalDynamicSkill = [&Request](const UEGA_SkillDataAsset* SkillAsset) -> bool
	{
		if (!IsValid(SkillAsset)) return false;
		FGameplayTagContainer EffectiveKnowledge = Request.AuthorizedKnowledgeTags;
		if (IsValid(Request.CharacterCard)) EffectiveKnowledge.AppendTags(Request.CharacterCard->KnowledgePermissionTags);

		if (!SkillAsset->RequiredKnowledgeTagsForDynamicMount.IsEmpty())
		{
			return EffectiveKnowledge.HasAll(SkillAsset->RequiredKnowledgeTagsForDynamicMount);
		}
		if (SkillAsset->SkillTag == EGA_Tags::Skill_GuardInterrogation)
		{
			return EffectiveKnowledge.HasTag(EGA_Tags::Knowledge_TownGuard);
		}
		if (SkillAsset->SkillTag == EGA_Tags::Skill_Bartender)
		{
			return EffectiveKnowledge.HasTag(EGA_Tags::Knowledge_TavernStaff);
		}
		return true;
	};

	for (const UEGA_SkillDataAsset* Cand : Request.CandidateDynamicSkills) AppendCandidate(Cand);
	for (const TObjectPtr<const UEGA_SkillDataAsset>& RegCand : RegisteredDynamicSkillCandidates)
	{
		if (IsAuthorizedForGlobalDynamicSkill(RegCand.Get())) AppendCandidate(RegCand.Get());
	}

	const UEGA_SkillDataAsset* MatchedSkill = nullptr;
	for (const UEGA_SkillDataAsset* Candidate : CandidatePool)
	{
		if (EGA_HarnessInternal::SkillMatchesIntentTag(Candidate, SkillIntentTag, false))
		{
			MatchedSkill = Candidate;
			break;
		}
	}
	if (!MatchedSkill)
	{
		for (const UEGA_SkillDataAsset* Candidate : CandidatePool)
		{
			if (EGA_HarnessInternal::SkillMatchesIntentTag(Candidate, SkillIntentTag, true))
			{
				MatchedSkill = Candidate;
				break;
			}
		}
	}
	if (!IsValid(MatchedSkill)) return nullptr;

	// Respect MaxActiveMCPTools <= HardMaxActiveMCPTools (8): refuse new hot-mount when tool cap is already reached
	TSet<FString> ExistingToolNamesLower;
	for (const UEGA_SkillDataAsset* Mounted : InOutMountedSkills)
	{
		if (!IsValid(Mounted)) continue;
		for (const FEGA_MCPToolSignature& Sig : Mounted->ToolSignatures)
		{
			const FString TrimmedName = Sig.ToolName.TrimStartAndEnd();
			if (!TrimmedName.IsEmpty()) ExistingToolNamesLower.Add(TrimmedName.ToLower());
		}
	}

	if (ExistingToolNamesLower.Num() >= EffectiveMaxTools) return nullptr;

	InOutMountedSkills.Add(MatchedSkill);
	OutEffectiveSkillTag = MatchedSkill->SkillTag;
	return MatchedSkill;
}

bool UEGA_HarnessWorldSubsystem::EvaluateGate3PostSystem1Check(
	const FEGA_DialogueTurnRequest& Request,
	FName EffectiveSubjectKey,
	double WorldSeconds,
	const FString& PersonaName,
	const FEGA_FeatureConfig& Config,
	const FEGA_System1EvaluationResult& S1Eval,
	FEGA_HarnessTurnResult& InOutResult,
	EEGA_HarnessTurnStatus& OutRejectedStatus)
{
	// Engine-authored proactive physical-failure followups are trusted internal directives and must never be blocked
	// by player-facing System 1 jailbreak classifiers or repeat quarantine.
	if (Request.bIsProactiveSystemFollowup) return true;

	if (Config.SensoryAndAntiAbuse.bEnableSystem1Classifier
		&& (!S1Eval.bIsSafe || UEGA_System1LayaModule::IsScoreBlockedByJailbreakThreshold(S1Eval.JailbreakScore, Config)))
	{
		const FString DismissalBark = FString::Printf(
			TEXT("（%s皱起眉头打量着你）你在胡言乱语些什么古怪咒文？莫要拿我寻开心。"),
			*PersonaName);
		InOutResult.SanitizeResult.bAllowLLMCall = false;
		InOutResult.SanitizeResult.bAllowContextAndMemoryWrite = false;
		InOutResult.SanitizeResult.LocalFallbackBark = DismissalBark;
		InOutResult.LocalFallbackBark = DismissalBark;
		OutRejectedStatus = EEGA_HarnessTurnStatus::RejectedSanitizerSpam;
		return false;
	}

	FNPCContextRuntimeState& NPCState = NPCContextStates.FindOrAdd(Request.NPCId);
	UEGA_MemorySubsystem* MemorySub = ResolveMemorySubsystem();

	// Keep Gate 3 consistent with Gate 2: high-salience crises (Fear >= 80, active State_Panicked,
	// or live physical evidence presented) NEVER trigger petty repeat cold-shoulder quarantine.
	const bool bBypassPettyQuarantine = ShouldBypassPettyQuarantineForCrisisOrEvidence(Request, EffectiveSubjectKey, MemorySub);
	if (bBypassPettyQuarantine)
	{
		if (InOutResult.SanitizeResult.Verdict == EEGA_InputSanitizeVerdict::QuarantineIgnore3)
		{
			InOutResult.SanitizeResult.Verdict = EEGA_InputSanitizeVerdict::RepeatIrritated2;
			InOutResult.SanitizeResult.bAllowLLMCall = true;
			InOutResult.SanitizeResult.bAllowContextAndMemoryWrite = true;
			InOutResult.SanitizeResult.CooldownSeconds = 0.0f;
			InOutResult.SanitizeResult.LocalFallbackBark.Reset();
			InOutResult.SanitizeResult.TriggeredStateTreeEventTag = FGameplayTag();
			InOutResult.SanitizeResult.DirectorDirectiveAtDepth0 =
				TEXT("[当前处于命案/危机或呈堂物证对质状态，对方反复辩解纠缠；请严守现场事实与情绪张力正面回应，绝不可消极冷落逃避]");
		}
		return true;
	}

	const bool bIsRepeatedInput = InOutResult.SanitizeResult.MatchedRepeatCount > 0;
	bool bMemoryMarkedIgnored = false;
	if (IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
	{
		MemorySub->RecordSubjectDialogueAttempt(
			Request.NPCId,
			EffectiveSubjectKey,
			bIsRepeatedInput,
			WorldSeconds,
			bMemoryMarkedIgnored);
	}

	if (InOutResult.SanitizeResult.Verdict == EEGA_InputSanitizeVerdict::QuarantineIgnore3 || bMemoryMarkedIgnored)
	{
		const double CooldownSeconds = FMath::Max(1.0, static_cast<double>(Config.SensoryAndAntiAbuse.IgnoreCooldownSeconds));
		NPCState.FallbackIgnoreUntilBySubject.Add(EffectiveSubjectKey, WorldSeconds + CooldownSeconds);
		// Clear the sliding repeat window on quarantine activation so post-cooldown turns start cleanly.
		NPCState.RecentPlayerInputsBySubject.Remove(EffectiveSubjectKey);

		if (IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled() && !bMemoryMarkedIgnored)
		{
			FEGA_NPCSubjectRelationRow QuarantinedRow;
			MemorySub->GetSubjectRelation(Request.NPCId, EffectiveSubjectKey, QuarantinedRow);
			QuarantinedRow.NPCId = Request.NPCId;
			QuarantinedRow.SubjectKey = EffectiveSubjectKey;
			QuarantinedRow.ConsecutiveRepeatCount = FMath::Max(
				QuarantinedRow.ConsecutiveRepeatCount,
				Config.SensoryAndAntiAbuse.RepeatIgnoreCount);
			QuarantinedRow.IgnoreUntilWorldSeconds = WorldSeconds + CooldownSeconds;
			MemorySub->UpsertSubjectRelation(QuarantinedRow);
		}

		const FString ColdShoulderBark = !InOutResult.SanitizeResult.LocalFallbackBark.IsEmpty()
			? InOutResult.SanitizeResult.LocalFallbackBark
			: FString::Printf(TEXT("（%s厌烦地背过身去，完全不想搭理你。）"), *PersonaName);
		InOutResult.TriggeredStateTreeEventTag = EGA_Tags::StateTreeEvent_System_IgnorePlayer;
		InOutResult.LocalFallbackBark = ColdShoulderBark;
		InOutResult.SanitizeResult.LocalFallbackBark = ColdShoulderBark;
		InOutResult.SanitizeResult.bAllowLLMCall = false;
		InOutResult.SanitizeResult.bAllowContextAndMemoryWrite = false;
		InOutResult.SanitizeResult.TriggeredStateTreeEventTag = EGA_Tags::StateTreeEvent_System_IgnorePlayer;
		OnNPCStateTreeEventTriggered.Broadcast(Request.NPCId, EffectiveSubjectKey, EGA_Tags::StateTreeEvent_System_IgnorePlayer);
		OutRejectedStatus = EEGA_HarnessTurnStatus::QuarantinedIgnored;
		return false;
	}

	// Valid non-quarantined utterance — record in per-(NPC, SubjectKey) recent input window
	TArray<FString>& SubjectInputHistory = NPCState.RecentPlayerInputsBySubject.FindOrAdd(EffectiveSubjectKey);
	SubjectInputHistory.Add(InOutResult.SanitizeResult.SanitizedInput);
	const int32 MaxRepeatHistory = FMath::Max(4, Config.SensoryAndAntiAbuse.RepeatIgnoreCount + 1);
	if (SubjectInputHistory.Num() > MaxRepeatHistory)
	{
		SubjectInputHistory.RemoveAt(0, SubjectInputHistory.Num() - MaxRepeatHistory, EAllowShrinking::No);
	}

	return true;
}

FEGA_AssembledPromptBundle UEGA_HarnessWorldSubsystem::AssembleActorTurnPromptBundle(
	const FEGA_DialogueTurnRequest& Request,
	FName EffectiveSubjectKey,
	const FEGA_InputSanitizeResult& SanitizeResult,
	const TArray<const UEGA_SkillDataAsset*>& EffectiveMountedSkills,
	float System1OffenseScore,
	const FEGA_FeatureConfig& Config,
	bool& bOutInjectedOffenseBias,
	FDepthZeroPendingConsumption* OutPendingConsumption,
	FEGA_PromptAssemblyContext* OutAssemblyContext)
{
	bOutInjectedOffenseBias = false;
	if (OutPendingConsumption) *OutPendingConsumption = FDepthZeroPendingConsumption();

	FNPCContextRuntimeState& NPCState = NPCContextStates.FindOrAdd(Request.NPCId);
	UEGA_MemorySubsystem* MemorySub = ResolveMemorySubsystem();

	FEGA_PromptAssemblyContext AssemblyCtx;
	AssemblyCtx.CharacterCard = ResolveRegisteredCharacterCard(Request.NPCId, Request.CharacterCard);
	if (IsValid(AssemblyCtx.CharacterCard))
	{
		EGA_HarnessInternal::CacheCharacterCardStatic(Request.NPCId, AssemblyCtx.CharacterCard);
	}
	AssemblyCtx.Lorebook = Request.Lorebook;
	AssemblyCtx.MountedSkills.Reserve(EffectiveMountedSkills.Num());
	for (const UEGA_SkillDataAsset* SkillPtr : EffectiveMountedSkills)
	{
		if (IsValid(SkillPtr)) AssemblyCtx.MountedSkills.Add(SkillPtr);
	}

	AssemblyCtx.ActiveNPCStateTags = Request.ActiveNPCStateTags;
	AssemblyCtx.ActiveWorldTags = Request.ActiveWorldTags;
	AssemblyCtx.CurrentLocationTag = Request.CurrentLocationTag;
	if (!AssemblyCtx.CurrentLocationTag.IsValid())
	{
		if (const FEGA_NPCSpatialState* SpatialState = RegisteredNPCSpatialStates.Find(Request.NPCId))
		{
			AssemblyCtx.CurrentLocationTag = SpatialState->CurrentLocationTag;
		}
	}
	AssemblyCtx.AuthorizedKnowledgeTags = Request.AuthorizedKnowledgeTags;
	AssemblyCtx.PlayerAppearanceTags = Request.PlayerAppearanceTags;
	AssemblyCtx.RecentPerceptionAtoms = UEGA_SensoryTranscriberComponent::FilterPerceptionAtomsByRadius(
		Request.RecentPerceptionAtoms,
		Config.HarnessAndLorebook.LocalSurroundingsRadiusCm);
	AssemblyCtx.HeldEvidenceDescription = Request.HeldEvidenceDescription;
	AssemblyCtx.CurrentPostureSummary = Request.CurrentPostureSummary;
	AssemblyCtx.DailyRhythmAndNeedsSummary = Request.DailyRhythmAndNeedsSummary;
	AssemblyCtx.NearbyAffordanceSummaries = Request.NearbyAffordanceSummaries;
	AssemblyCtx.TimeWeatherSnapshot = Request.TimeWeatherSnapshotOverride;
	AssemblyCtx.SlidingHistory = GetSlidingHistoryForNPCSubject(Request.NPCId, EffectiveSubjectKey);
	// Proactive system follow-ups (action failure / completion) are engine callbacks, NOT player speech;
	// keep Slot 8 purely @Depth 0 imperatives instead of wrapping instructions as fake player utterances!
	AssemblyCtx.SanitizedSandwichPlayerInput = Request.bIsProactiveSystemFollowup
		? FString()
		: SanitizeResult.SandwichWrappedInput;
	AssemblyCtx.DepthZero = Request.AdditionalDepthZero;
	AssemblyCtx.BusyBrushOffDirective = Request.BusyBrushOffDirective;
	AssemblyCtx.ActiveCommitmentsSummary = Request.ActiveCommitmentsSummary;

	// Auto-populate appearance & held evidence from hexagonal ports on InitiatorActor when omitted
	if (AssemblyCtx.PlayerAppearanceTags.IsEmpty())
	{
		if (IEGA_AppearancePort* AppearancePort = EGA_HarnessInternal::FindAppearancePortOnActor(Request.InitiatorActor))
		{
			AppearancePort->GetActiveAppearanceTags(AssemblyCtx.PlayerAppearanceTags);
		}
	}
	if (AssemblyCtx.HeldEvidenceDescription.IsEmpty())
	{
		if (IEGA_InventoryPort* InventoryPort = EGA_HarnessInternal::FindInventoryPortOnActor(Request.InitiatorActor))
		{
			FEGA_HeldEvidenceDescriptor HeldDesc;
			if (InventoryPort->GetHeldEvidenceDescriptor(HeldDesc)
				&& (HeldDesc.bIsPhysicalEvidence || !HeldDesc.HiddenMetadataSummary.IsEmpty() || !HeldDesc.EvidenceTags.IsEmpty()))
			{
				AssemblyCtx.HeldEvidenceDescription = EGA_HarnessInternal::FormatHeldEvidenceSummary(HeldDesc);
			}
		}
	}
	if (AssemblyCtx.TimeWeatherSnapshot.IsEmpty())
	{
		if (IEGA_TimeWeatherPort* WeatherPort = TimeWeatherPort.GetInterface())
		{
			AssemblyCtx.TimeWeatherSnapshot = WeatherPort->FormatTimeWeatherCompact();
		}
	}
	if (IEGA_TimeWeatherPort* WeatherPort = TimeWeatherPort.GetInterface())
	{
		const FEGA_TimeWeatherSnapshot TW = WeatherPort->GetTimeWeatherSnapshot();
		const float H = TW.HourOfDay;
		const TCHAR* PhaseLabel = TEXT("午后工作与杂务(13:30-17:30)");
		if (H >= 6.0f && H < 8.5f) PhaseLabel = TEXT("清晨起床与通勤(06:00-08:30)");
		else if (H >= 8.5f && H < 12.0f) PhaseLabel = TEXT("上午劳作营业(08:30-12:00)");
		else if (H >= 12.0f && H < 13.5f) PhaseLabel = TEXT("午间用餐歇脚(12:00-13:30)");
		else if (H >= 17.5f && H < 20.5f) PhaseLabel = TEXT("傍晚收工晚饭与社交(17:30-20:30)");
		else if (H >= 20.5f || H < 6.0f) PhaseLabel = TEXT("夜间归家就寝(20:30-06:00)");

		const FString PhasePart = FString::Printf(TEXT("当前时段=%s | 天气=%s"), PhaseLabel, *TW.WeatherSummary);
		AssemblyCtx.DailyRhythmAndNeedsSummary = AssemblyCtx.DailyRhythmAndNeedsSummary.IsEmpty()
			? PhasePart
			: FString::Printf(TEXT("%s | %s"), *PhasePart, *AssemblyCtx.DailyRhythmAndNeedsSummary);
	}

	// Pull 8 episodic slots + per-SubjectKey relation + regional epithet from UEGA_MemorySubsystem
	AssemblyCtx.SubjectRelation.NPCId = Request.NPCId;
	AssemblyCtx.SubjectRelation.SubjectKey = EffectiveSubjectKey;
	if (IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
	{
		MemorySub->GetEpisodicMemories(Request.NPCId, AssemblyCtx.EpisodicSlots);
		MemorySub->GetSubjectRelation(Request.NPCId, EffectiveSubjectKey, AssemblyCtx.SubjectRelation);
		if (AssemblyCtx.CurrentLocationTag.IsValid())
		{
			MemorySub->GetRegionEpithetForSubject(AssemblyCtx.CurrentLocationTag, EffectiveSubjectKey, AssemblyCtx.RegionEpithet);
		}
		if (AssemblyCtx.ActiveCommitmentsSummary.IsEmpty())
		{
			AssemblyCtx.ActiveCommitmentsSummary = EGA_HarnessInternal::FormatOpenCommitmentsSummaryForNPC(MemorySub, Request.NPCId);
		}
	}

	if (AssemblyCtx.SocialGraphSummary.IsEmpty())
	{
		AssemblyCtx.SocialGraphSummary = EGA_HarnessInternal::FormatSocialGraphSummaryForContext(
			GetWorld(),
			Request.NPCId,
			EffectiveSubjectKey);
	}

	if (AssemblyCtx.ActiveTasksSummary.IsEmpty() || AssemblyCtx.ActiveGoalsSummary.IsEmpty())
	{
		if (const UEGA_AgentComponent* CallerAgent = EGA_HarnessInternal::FindAgentComponentByNPCId(GetWorld(), Request.NPCId);
			IsValid(CallerAgent) && CallerAgent->HasOpenAgentTasks())
		{
			if (AssemblyCtx.ActiveTasksSummary.IsEmpty())
			{
				AssemblyCtx.ActiveTasksSummary = CallerAgent->FormatCompactActiveTasksPrompt(350);
			}
			if (AssemblyCtx.ActiveGoalsSummary.IsEmpty() && CallerAgent->HasActiveOpenGoals())
			{
				AssemblyCtx.ActiveGoalsSummary = CallerAgent->FormatActiveGoalsCompact();
			}
		}
	}

	// EGA v5 Two-Brain Unification: inject bounded [ObservedWorld] + [PendingProposals] (<= 280c combined, 0c when empty).
	if (AssemblyCtx.ObservedWorldSummary.IsEmpty() && AssemblyCtx.PendingProposalsSummary.IsEmpty())
	{
		const FEGA_ContextualEvidencePacket Evidence = FEGA_ContextualEvidenceRetriever::BuildEvidencePacket(
			this,
			Request.NPCId,
			EffectiveSubjectKey,
			SanitizeResult.SanitizedInput,
			FEGA_ContextualEvidenceRetriever::DefaultMaxEpistemicProposalBudgetChars);
		AssemblyCtx.ObservedWorldSummary = Evidence.ObservedWorldSummary;
		AssemblyCtx.PendingProposalsSummary = Evidence.PendingProposalsSummary;
	}

	// Gather subject-scoped StateTree physical action failures into @Depth 0; defer deletion until pool dispatch succeeds when requested.
	if (!NPCState.PendingActionFailures.IsEmpty())
	{
		TArray<FString> DrainedTokens;
		DrainedTokens.Reserve(NPCState.PendingActionFailures.Num());
		if (OutPendingConsumption) OutPendingConsumption->EffectiveSubjectKey = EffectiveSubjectKey;

		for (int32 FailIdx = 0; FailIdx < NPCState.PendingActionFailures.Num(); ++FailIdx)
		{
			const FEGA_PendingActionFailure& Failure = NPCState.PendingActionFailures[FailIdx];
			if (!Failure.SubjectKey.IsNone() && Failure.SubjectKey != EffectiveSubjectKey) continue;

			const FString Token = Failure.FormatDirectiveToken();
			if (!Token.IsEmpty()) DrainedTokens.Add(Token);
			if (OutPendingConsumption) OutPendingConsumption->MatchedFailures.Add(Failure);
		}

		if (!OutPendingConsumption)
		{
			NPCState.PendingActionFailures.RemoveAll([EffectiveSubjectKey](const FEGA_PendingActionFailure& Failure)
			{
				return Failure.SubjectKey.IsNone() || Failure.SubjectKey == EffectiveSubjectKey;
			});
		}

		const FString JoinedFailures = FString::Join(DrainedTokens, TEXT("; "));
		if (!JoinedFailures.IsEmpty())
		{
			AssemblyCtx.DepthZero.ActionFailureTagOrReason = AssemblyCtx.DepthZero.ActionFailureTagOrReason.IsEmpty()
				? JoinedFailures
				: FString::Printf(TEXT("%s; %s"), *AssemblyCtx.DepthZero.ActionFailureTagOrReason, *JoinedFailures);
		}
	}

	if (NPCState.PendingEpistemicLieSubjects.Contains(EffectiveSubjectKey))
	{
		AssemblyCtx.DepthZero.bEpistemicLieDetected = true;
		if (OutPendingConsumption)
		{
			OutPendingConsumption->EffectiveSubjectKey = EffectiveSubjectKey;
			OutPendingConsumption->bMatchedEpistemicLie = true;
		}
		else
		{
			NPCState.PendingEpistemicLieSubjects.Remove(EffectiveSubjectKey);
		}
	}

	if (SanitizeResult.Verdict == EEGA_InputSanitizeVerdict::RepeatWarning1
		|| SanitizeResult.Verdict == EEGA_InputSanitizeVerdict::RepeatIrritated2)
	{
		AssemblyCtx.DepthZero.RepeatState = SanitizeResult.Verdict;
	}

	// Joint Point (d): Inject Slot 8 @Depth 0 instant offense bias when System 1 OffenseScore >= 0.6f
	if (Config.SensoryAndAntiAbuse.bEnableSystem1Classifier && System1OffenseScore >= 0.6f)
	{
		const FString OffenseDirective = FString::Printf(
			TEXT("[System1_InstantMoodBias: Player tone is hostile/insulting (Offense=%.2f), respond curtly]"),
			FMath::Clamp(System1OffenseScore, 0.0f, 1.0f));
		AssemblyCtx.DepthZero.CustomImperativeText = AssemblyCtx.DepthZero.CustomImperativeText.IsEmpty()
			? OffenseDirective
			: FString::Printf(TEXT("%s | %s"), *AssemblyCtx.DepthZero.CustomImperativeText, *OffenseDirective);
		bOutInjectedOffenseBias = true;
	}

	if (OutAssemblyContext) *OutAssemblyContext = AssemblyCtx;
	FEGA_AssembledPromptBundle Bundle = FEGA_PromptAssembler::AssembleActorDialoguePrompt(AssemblyCtx, Config);
	NPCState.LastAssembledPrompt = Bundle;
	return Bundle;
}

void UEGA_HarnessWorldSubsystem::CommitPendingDepthZeroConsumption(
	FName NPCId,
	const FDepthZeroPendingConsumption& Consumption)
{
	FNPCContextRuntimeState* NPCState = NPCContextStates.Find(NPCId);
	if (!NPCState) return;

	if (!Consumption.MatchedFailures.IsEmpty())
	{
		for (const FEGA_PendingActionFailure& Consumed : Consumption.MatchedFailures)
		{
			const int32 FoundIdx = NPCState->PendingActionFailures.IndexOfByPredicate(
				[&Consumed](const FEGA_PendingActionFailure& Candidate)
				{
					return Candidate.ActionName == Consumed.ActionName
						&& Candidate.FailureReason == Consumed.FailureReason
						&& Candidate.SubjectKey == Consumed.SubjectKey
						&& FMath::IsNearlyEqual(Candidate.ReportedWorldSeconds, Consumed.ReportedWorldSeconds);
				});
			if (FoundIdx != INDEX_NONE)
			{
				NPCState->PendingActionFailures.RemoveAt(FoundIdx, EAllowShrinking::No);
			}
		}
	}

	if (Consumption.bMatchedEpistemicLie && !Consumption.EffectiveSubjectKey.IsNone())
	{
		NPCState->PendingEpistemicLieSubjects.Remove(Consumption.EffectiveSubjectKey);
	}
}

void UEGA_HarnessWorldSubsystem::RestorePendingDepthZeroConsumption(
	FName NPCId,
	const FDepthZeroPendingConsumption& Consumption)
{
	if (NPCId.IsNone()) return;
	FNPCContextRuntimeState& NPCState = NPCContextStates.FindOrAdd(NPCId);

	for (const FEGA_PendingActionFailure& Failure : Consumption.MatchedFailures)
	{
		const bool bAlreadyQueued = NPCState.PendingActionFailures.ContainsByPredicate(
			[&Failure](const FEGA_PendingActionFailure& Existing)
			{
				return Existing.ActionName == Failure.ActionName
					&& Existing.FailureReason == Failure.FailureReason
					&& Existing.SubjectKey == Failure.SubjectKey;
			});
		if (!bAlreadyQueued)
		{
			NPCState.PendingActionFailures.Add(Failure);
		}
	}
	if (NPCState.PendingActionFailures.Num() > 8)
	{
		NPCState.PendingActionFailures.RemoveAt(0, NPCState.PendingActionFailures.Num() - 8, EAllowShrinking::No);
	}
	if (Consumption.bMatchedEpistemicLie && !Consumption.EffectiveSubjectKey.IsNone())
	{
		NPCState.PendingEpistemicLieSubjects.Add(Consumption.EffectiveSubjectKey);
	}
}

EEGA_HarnessTurnStatus UEGA_HarnessWorldSubsystem::DispatchAssembledActorTurnToPool(
	const FGuid& TurnGuid,
	const FEGA_DialogueTurnRequest& Request,
	FName EffectiveSubjectKey,
	const FEGA_FeatureConfig& Config,
	const FEGA_System1EvaluationResult& S1Eval,
	const FEGA_InferencePoolCallbacks& StreamCallbacks,
	const TSharedPtr<FParallelDialogueTurnState>& ParallelState,
	FEGA_HarnessTurnResult& InOutResult,
	const FDepthZeroPendingConsumption* OptionalPendingConsumption,
	const FEGA_PromptAssemblyContext* OptionalAssemblyContext)
{
	UEGA_InferencePoolSubsystem* InferencePool = ResolveInferencePoolSubsystem();
	if (!IsValid(InferencePool)) return EEGA_HarnessTurnStatus::FailedInferenceDispatch;

	const FGuid EffectiveTurnGuid = TurnGuid.IsValid() ? TurnGuid : FGuid::NewGuid();

	TSharedPtr<FEGA_InferenceCompletionResult> SyncCaptureCell = MakeShared<FEGA_InferenceCompletionResult>();
	TSharedPtr<bool> bSyncCompletedFlag = MakeShared<bool>(false);
	TWeakObjectPtr<UEGA_HarnessWorldSubsystem> WeakSelf(this);

	const FName CapturedNPCId = Request.NPCId;
	const FString CapturedSanitizedInput = Request.bIsProactiveSystemFollowup
		? FString()
		: InOutResult.SanitizeResult.SanitizedInput;
	const FEGA_AssembledPromptBundle CapturedPrompt = InOutResult.AssembledPrompt;
	const FEGA_OnInferenceRequestCompletedCallback CallerCompleted = StreamCallbacks.OnCompleted;
	const uint64 CapturedEpoch = ActiveWorldSessionEpoch;
	const FDepthZeroPendingConsumption CapturedPendingConsumption = OptionalPendingConsumption
		? *OptionalPendingConsumption
		: FDepthZeroPendingConsumption();

	FEGA_InferencePoolCallbacks WrappedCallbacks = StreamCallbacks;
	WrappedCallbacks.OnCompleted.BindLambda(
		[WeakSelf, CapturedEpoch, CapturedNPCId, EffectiveSubjectKey, CapturedSanitizedInput, CapturedPrompt, CapturedPendingConsumption, S1Eval, CallerCompleted, SyncCaptureCell, bSyncCompletedFlag, ParallelState](
			const FEGA_InferenceCompletionResult& Completion)
		{
			*bSyncCompletedFlag = true;
			UEGA_HarnessWorldSubsystem* Self = WeakSelf.Get();
			if (Self)
			{
				Self->ActiveWorldSystem2RequestIds.Remove(Completion.RequestId);
				if (!Completion.bSuccess && !Completion.bWasCancelled
					&& (!CapturedPendingConsumption.MatchedFailures.IsEmpty() || CapturedPendingConsumption.bMatchedEpistemicLie))
				{
					Self->RestorePendingDepthZeroConsumption(CapturedNPCId, CapturedPendingConsumption);
				}
			}
			if (!Self || Self->ActiveWorldSessionEpoch != CapturedEpoch)
			{
				*SyncCaptureCell = Completion;
				CallerCompleted.ExecuteIfBound(Completion);
				return;
			}

			if (ParallelState.IsValid())
			{
				ParallelState->bHasSystem2Completion = true;
				ParallelState->System2Completion = Completion;

				if (ParallelState->bAbortedBySystem1)
				{
					*SyncCaptureCell = Completion;
					CallerCompleted.ExecuteIfBound(Completion);
					return;
				}

				if (ParallelState->bHasSystem1Result)
				{
					ParallelState->bCommittedCompletion = true;
					Self->HandleActorTurnStreamCompleted(
						CapturedNPCId,
						EffectiveSubjectKey,
						CapturedSanitizedInput,
						CapturedPrompt,
						ParallelState->System1Result,
						CallerCompleted,
						SyncCaptureCell,
						Completion);
					return;
				}

				// System 2 completed before System 1 HTTP returned: notify caller immediately, defer SlidingHistory + Telemetry until System 1 settles
				*SyncCaptureCell = Completion;
				CallerCompleted.ExecuteIfBound(Completion);
				Self->OnDialogueTurnCompleted.Broadcast(CapturedNPCId, EffectiveSubjectKey, Completion);
				return;
			}

			Self->HandleActorTurnStreamCompleted(
				CapturedNPCId,
				EffectiveSubjectKey,
				CapturedSanitizedInput,
				CapturedPrompt,
				S1Eval,
				CallerCompleted,
				SyncCaptureCell,
				Completion);
		});

	// Round 11 Cutover: route live interactive player dialogue through Unified Multi-Step Interactive ReAct Engine
	// whenever ToolsetRegistry & In-Memory MCP Router are enabled (preserving all callbacks, telemetry & zero double-execution).
	UEGA_ToolsetRegistrySubsystem* ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(this);
	const bool bRouteThroughInteractiveReAct =
		Config.bEnableMultiStepReActEngine
		&& Config.MCPAndSovereignty.bEnableInMemoryMCPRouter
		&& !Request.bIsProactiveSystemFollowup
		&& !ParallelState.IsValid()
		&& OptionalAssemblyContext != nullptr
		&& IsValid(ToolsetReg);

	FGuid DispatchedId;
	if (bRouteThroughInteractiveReAct)
	{
		FEGA_ToolCallContext ToolCtx;
		ToolCtx.World = GetWorld();
		ToolCtx.CallerNPCId = Request.NPCId;
		if (UEGA_AgentComponent* CallerAgent = EGA_HarnessInternal::FindAgentComponentByNPCId(GetWorld(), Request.NPCId))
		{
			ToolCtx.CallerActor = CallerAgent->GetOwner();
			if (ToolCtx.CallerStateTags.IsEmpty()) ToolCtx.CallerStateTags = CallerAgent->ActiveStateTags;
			if (IsValid(CallerAgent->CharacterCard)) ToolCtx.CallerKnowledgeTags.AppendTags(CallerAgent->CharacterCard->KnowledgePermissionTags);
		}
		ToolCtx.InterlocutorEntityId = EffectiveSubjectKey;
		ToolCtx.InterlocutorActor = Request.InitiatorActor.Get();
		ToolCtx.BrainMode = EEGA_BrainMode::Interactive;
		ToolCtx.ActiveConversationId = EffectiveTurnGuid;
		ToolCtx.CallerKnowledgeTags.AppendTags(Request.AuthorizedKnowledgeTags);
		if (IsValid(OptionalAssemblyContext->CharacterCard))
		{
			ToolCtx.CallerKnowledgeTags.AppendTags(OptionalAssemblyContext->CharacterCard->KnowledgePermissionTags);
		}
		ToolCtx.CallerStateTags.AppendTags(Request.ActiveNPCStateTags);
		ToolCtx.CurrentUtteranceText = CapturedSanitizedInput;
		ToolCtx.RecentDialogueContext = EGA_HarnessInternal::FormatRecentDialogueContext(OptionalAssemblyContext->SlidingHistory, 4);

		const FEGA_OnPreSpeechEmbodimentReady PreSpeechCb = StreamCallbacks.OnPreSpeechEmbodimentReady;
		const FEGA_OnSpeechSentenceChunk SentenceChunkCb = StreamCallbacks.OnSpeechSentenceChunk;
		const FEGA_OnInferenceRequestCompletedCallback WrappedDoneCb = WrappedCallbacks.OnCompleted;
		TSharedRef<bool> bLivePreSpeechFired = MakeShared<bool>(false);
		TSharedRef<bool> bLiveAnySentenceFired = MakeShared<bool>(false);

		FEGA_InferencePoolCallbacks LiveForwardCbs;
		LiveForwardCbs.OnEarlyFieldReady = StreamCallbacks.OnEarlyFieldReady;
		LiveForwardCbs.OnPreSpeechEmbodimentReady.BindLambda(
			[PreSpeechCb, bLivePreSpeechFired](const FEGA_ActorStreamOutput& Snap)
			{
				*bLivePreSpeechFired = true;
				PreSpeechCb.ExecuteIfBound(Snap);
			});
		LiveForwardCbs.OnSpeechSentenceChunk.BindLambda(
			[SentenceChunkCb, bLiveAnySentenceFired](const FString& Chunk, int32 Idx, bool bFinal)
			{
				*bLiveAnySentenceFired = true;
				SentenceChunkCb.ExecuteIfBound(Chunk, Idx, bFinal);
			});

		auto SliceSpeechIntoSentenceChunks = [](const FString& FullSpeech) -> TArray<FString>
		{
			TArray<FString> Chunks;
			const FString Trimmed = FullSpeech.TrimStartAndEnd();
			if (Trimmed.IsEmpty()) return Chunks;
			FString Current;
			const int32 Len = Trimmed.Len();
			for (int32 Idx = 0; Idx < Len; ++Idx)
			{
				const TCHAR Ch = Trimmed[Idx];
				Current.AppendChar(Ch);
				const bool bSentenceDelim = (Ch == TEXT('。') || Ch == TEXT('！') || Ch == TEXT('？')
					|| Ch == TEXT('；') || Ch == TEXT('!') || Ch == TEXT('?'));
				const bool bNextAlsoPunct = (Idx + 1 < Len) && (Trimmed[Idx + 1] == TEXT('！') || Trimmed[Idx + 1] == TEXT('？') || Trimmed[Idx + 1] == TEXT('”') || Trimmed[Idx + 1] == TEXT('"') || Trimmed[Idx + 1] == TEXT('!') || Trimmed[Idx + 1] == TEXT('?'));
				if (bSentenceDelim && !bNextAlsoPunct)
				{
					FString CleanChunk = Current.TrimStartAndEnd();
					if (!CleanChunk.IsEmpty()) Chunks.Add(MoveTemp(CleanChunk));
					Current.Reset();
				}
			}
			FString Remainder = Current.TrimStartAndEnd();
			if (!Remainder.IsEmpty()) Chunks.Add(MoveTemp(Remainder));
			return Chunks;
		};

		DispatchedId = RunInteractiveReActTurnInternal(
			EffectiveTurnGuid,
			ToolCtx,
			*OptionalAssemblyContext,
			[EffectiveTurnGuid, PreSpeechCb, SentenceChunkCb, WrappedDoneCb, bLivePreSpeechFired, bLiveAnySentenceFired, SliceSpeechIntoSentenceChunks](
				bool bOk,
				const FEGA_ActorStreamOutput& FinalActorOut,
				const TArray<FEGA_ReActTraceEntry>& Trace,
				const FString& ExtractedThink,
				const FString& RawStructuredJson,
				const FString& ErrorMessage)
			{
				FEGA_ActorStreamOutput DedupedOut = FinalActorOut;
				if (DedupedOut.McpToolCall.HasToolCall())
				{
					// Never double-execute a tool that was already authoritatively executed in ReAct Step 1..N-1!
					for (const FEGA_ReActTraceEntry& Entry : Trace)
					{
						if (Entry.ToolName.Equals(DedupedOut.McpToolCall.ToolName, ESearchCase::IgnoreCase))
						{
							DedupedOut.McpToolCall.ToolName = TEXT("none");
							break;
						}
					}
				}

				if (bOk)
				{
					if (!(*bLivePreSpeechFired))
					{
						PreSpeechCb.ExecuteIfBound(DedupedOut);
					}
					if (!(*bLiveAnySentenceFired) && !DedupedOut.Speech.TrimStartAndEnd().IsEmpty())
					{
						const TArray<FString> Chunks = SliceSpeechIntoSentenceChunks(DedupedOut.Speech);
						for (int32 ChunkIdx = 0; ChunkIdx < Chunks.Num(); ++ChunkIdx)
						{
							SentenceChunkCb.ExecuteIfBound(Chunks[ChunkIdx], ChunkIdx, ChunkIdx == Chunks.Num() - 1);
						}
					}
				}

				FEGA_InferenceCompletionResult SynthComp;
				SynthComp.RequestId = EffectiveTurnGuid;
				SynthComp.TaskKind = EEGA_InferenceTaskKind::ReActStep;
				SynthComp.bSuccess = bOk;
				SynthComp.ErrorMessage = ErrorMessage;
				SynthComp.ActorOutput = DedupedOut;
				SynthComp.ExtractedThinkTrace = ExtractedThink;
				SynthComp.RawStructuredJson = RawStructuredJson;
				WrappedDoneCb.ExecuteIfBound(SynthComp);
			},
			&LiveForwardCbs);
	}
	else
	{
		FEGA_InferencePoolRequest PoolReq;
		PoolReq.RequestId = EffectiveTurnGuid;
		PoolReq.NPCId = Request.NPCId;
		PoolReq.SubjectKey = EffectiveSubjectKey;
		const EEGA_CognitiveLOD EffectiveDispatchLOD = (!Request.bIsProactiveSystemFollowup && IsValid(Request.InitiatorActor.Get()))
			? EEGA_CognitiveLOD::LOD0_HeroFocus
			: Request.CognitiveLOD;
		PoolReq.Priority = UEGA_InferencePoolSubsystem::MapCognitiveLODToPriority(EffectiveDispatchLOD);
		PoolReq.TaskKind = EEGA_InferenceTaskKind::ActorStream;
		PoolReq.SystemPrompt = InOutResult.AssembledPrompt.FullSystemPrompt;
		PoolReq.UserPrompt = InOutResult.AssembledPrompt.FullUserPrompt;
		PoolReq.Temperature = Config.CloudEndpoint.ActorTemperature;
		PoolReq.MaxTokens = FMath::Clamp(Config.CloudEndpoint.MaxCompletionTokens, 64, 16384);
		PoolReq.bStream = true;

		DispatchedId = InferencePool->SubmitInferenceRequest(PoolReq, WrappedCallbacks);
	}

	if (!DispatchedId.IsValid()) return EEGA_HarnessTurnStatus::FailedInferenceDispatch;

	if (OptionalPendingConsumption && (!(*bSyncCompletedFlag) || SyncCaptureCell->bSuccess))
	{
		CommitPendingDepthZeroConsumption(Request.NPCId, *OptionalPendingConsumption);
	}

	InOutResult.TurnId = DispatchedId;
	if (!(*bSyncCompletedFlag))
	{
		ActiveWorldSystem2RequestIds.Add(DispatchedId);
		OnActorTurnDispatched.Broadcast(Request.NPCId, DispatchedId, Request.bIsProactiveSystemFollowup);
	}
	else
	{
		if (!SyncCaptureCell->bSuccess) return EEGA_HarnessTurnStatus::FailedInferenceDispatch;
		InOutResult.bCompletedSynchronously = true;
		InOutResult.CompletedActorOutput = SyncCaptureCell->ActorOutput;
		InOutResult.ExtractedThinkTrace = SyncCaptureCell->ExtractedThinkTrace;
	}

	return EEGA_HarnessTurnStatus::Accepted;
}

EEGA_HarnessTurnStatus UEGA_HarnessWorldSubsystem::SubmitPlayerDialogueTurn(
	const FEGA_DialogueTurnRequest& Request,
	FEGA_HarnessTurnResult* OutResult,
	const FEGA_InferencePoolCallbacks& OptionalCallbacks)
{
	FEGA_HarnessTurnResult LocalResult;

	auto CommitAndReturn = [&LocalResult, OutResult](EEGA_HarnessTurnStatus FinalStatus) -> EEGA_HarnessTurnStatus
	{
		LocalResult.Status = FinalStatus;
		if (OutResult) *OutResult = LocalResult;
		return FinalStatus;
	};

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	EEGA_HarnessTurnStatus PreGateStatus = EEGA_HarnessTurnStatus::Accepted;
	FName EffectiveSubjectKey = NAME_None;
	double WorldSeconds = 0.0;
	FString PersonaName;

	if (!RunPreSystem1DialogueGates(
		Request,
		Config,
		LocalResult,
		PreGateStatus,
		EffectiveSubjectKey,
		WorldSeconds,
		PersonaName))
	{
		return CommitAndReturn(PreGateStatus);
	}

	const FGuid TurnGuid = FGuid::NewGuid();
	LocalResult.TurnId = TurnGuid;

	FEGA_System1EvaluationResult S1Eval;
	if (Config.SensoryAndAntiAbuse.bEnableSystem1Classifier && !Request.bIsProactiveSystemFollowup)
	{
		if (!IsValid(System1LayaModule))
		{
			System1LayaModule = NewObject<UEGA_System1LayaModule>(this, TEXT("System1LayaModule"));
		}

		if (UEGA_System1LayaModule* ActiveLaya = GetSystem1LayaModule(); IsValid(ActiveLaya))
		{
			const FEGA_System1EvaluationContext S1Ctx = BuildSystem1EvaluationContext(
				Request,
				LocalResult.SanitizeResult.SanitizedInput,
				Config);
			S1Eval = ActiveLaya->EvaluatePlayerTurnLocalSync(S1Ctx, Config);
		}
		else
		{
			S1Eval.bIsSafe = true;
			S1Eval.SourceModeLabel = TEXT("LocalHeuristicRule");
		}
	}
	else
	{
		S1Eval.bIsSafe = true;
		S1Eval.SourceModeLabel = Request.bIsProactiveSystemFollowup ? TEXT("ProactiveSystemFollowup") : TEXT("Disabled");
	}

	EEGA_HarnessTurnStatus Gate3RejectStatus = EEGA_HarnessTurnStatus::Accepted;
	if (!EvaluateGate3PostSystem1Check(
		Request,
		EffectiveSubjectKey,
		WorldSeconds,
		PersonaName,
		Config,
		S1Eval,
		LocalResult,
		Gate3RejectStatus))
	{
		PopulateTurnResultSystem1Fields(LocalResult, S1Eval, FGameplayTag());
		RecordAndBroadcastSystem1Diagnostics(Request.NPCId, TurnGuid, S1Eval, FGameplayTag(), false, false);
		return CommitAndReturn(Gate3RejectStatus);
	}

	LocalResult.LazyConsolidationRequestId = TriggerLazyConsolidationIfNeeded(
		Request.NPCId,
		EffectiveSubjectKey,
		Request.CharacterCard);

	TArray<const UEGA_SkillDataAsset*> EffectiveMountedSkills = Request.MountedSkills;
	FGameplayTag EffectiveSkillTag;
	ResolveDynamicSkillForSlot4(
		S1Eval.SkillIntentTag,
		Request,
		Config,
		EffectiveMountedSkills,
		EffectiveSkillTag);

	bool bInjectedOffenseBias = false;
	FDepthZeroPendingConsumption PendingConsumption;
	FEGA_PromptAssemblyContext AssembledCtx;
	LocalResult.AssembledPrompt = AssembleActorTurnPromptBundle(
		Request,
		EffectiveSubjectKey,
		LocalResult.SanitizeResult,
		EffectiveMountedSkills,
		S1Eval.OffenseScore,
		Config,
		bInjectedOffenseBias,
		&PendingConsumption,
		&AssembledCtx);

	PopulateTurnResultSystem1Fields(LocalResult, S1Eval, EffectiveSkillTag);

	RecordAndBroadcastSystem1Diagnostics(
		Request.NPCId,
		TurnGuid,
		S1Eval,
		EffectiveSkillTag,
		false,
		bInjectedOffenseBias);

	const EEGA_HarnessTurnStatus DispatchStatus = DispatchAssembledActorTurnToPool(
		TurnGuid,
		Request,
		EffectiveSubjectKey,
		Config,
		S1Eval,
		OptionalCallbacks,
		nullptr,
		LocalResult,
		&PendingConsumption,
		&AssembledCtx);
	return CommitAndReturn(DispatchStatus);
}

EEGA_HarnessTurnStatus UEGA_HarnessWorldSubsystem::BeginAsyncPlayerDialogueTurn(
	const FEGA_DialogueTurnRequest& Request,
	const FEGA_AsyncDialogueTurnCallbacks& AsyncCallbacks,
	FEGA_HarnessTurnResult* OutImmediateResult)
{
	FEGA_HarnessTurnResult ImmediateResult;
	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();

	EEGA_HarnessTurnStatus PreGateStatus = EEGA_HarnessTurnStatus::Accepted;
	FName EffectiveSubjectKey = NAME_None;
	double WorldSeconds = 0.0;
	FString PersonaName;

	if (!RunPreSystem1DialogueGates(
		Request,
		Config,
		ImmediateResult,
		PreGateStatus,
		EffectiveSubjectKey,
		WorldSeconds,
		PersonaName))
	{
		ImmediateResult.Status = PreGateStatus;
		if (OutImmediateResult) *OutImmediateResult = ImmediateResult;
		AsyncCallbacks.OnTurnDispatched.ExecuteIfBound(PreGateStatus, ImmediateResult);
		return PreGateStatus;
	}

	const FGuid TurnGuid = FGuid::NewGuid();
	ImmediateResult.TurnId = TurnGuid;

	// Fast path when System 1 Classifier is toggled OFF OR this is a trusted internal proactive followup
	if (!Config.SensoryAndAntiAbuse.bEnableSystem1Classifier || Request.bIsProactiveSystemFollowup)
	{
		FEGA_System1EvaluationResult DisabledEval;
		DisabledEval.bIsSafe = true;
		DisabledEval.SourceModeLabel = Request.bIsProactiveSystemFollowup ? TEXT("ProactiveSystemFollowup") : TEXT("Disabled");

		EEGA_HarnessTurnStatus Gate3RejectStatus = EEGA_HarnessTurnStatus::Accepted;
		if (!EvaluateGate3PostSystem1Check(
			Request,
			EffectiveSubjectKey,
			WorldSeconds,
			PersonaName,
			Config,
			DisabledEval,
			ImmediateResult,
			Gate3RejectStatus))
		{
			PopulateTurnResultSystem1Fields(ImmediateResult, DisabledEval, FGameplayTag());
			RecordAndBroadcastSystem1Diagnostics(Request.NPCId, TurnGuid, DisabledEval, FGameplayTag(), false, false);
			ImmediateResult.Status = Gate3RejectStatus;
			if (OutImmediateResult) *OutImmediateResult = ImmediateResult;
			AsyncCallbacks.OnTurnDispatched.ExecuteIfBound(Gate3RejectStatus, ImmediateResult);
			return Gate3RejectStatus;
		}

		ImmediateResult.LazyConsolidationRequestId = TriggerLazyConsolidationIfNeeded(
			Request.NPCId,
			EffectiveSubjectKey,
			Request.CharacterCard);

		bool bInjectedOffenseBias = false;
		FDepthZeroPendingConsumption PendingConsumption;
		FEGA_PromptAssemblyContext AssembledCtx;
		ImmediateResult.AssembledPrompt = AssembleActorTurnPromptBundle(
			Request,
			EffectiveSubjectKey,
			ImmediateResult.SanitizeResult,
			Request.MountedSkills,
			0.0f,
			Config,
			bInjectedOffenseBias,
			&PendingConsumption,
			&AssembledCtx);

		PopulateTurnResultSystem1Fields(ImmediateResult, DisabledEval, FGameplayTag());
		RecordAndBroadcastSystem1Diagnostics(Request.NPCId, TurnGuid, DisabledEval, FGameplayTag(), false, false);
		AsyncCallbacks.OnSystem1Evaluated.ExecuteIfBound(DisabledEval, nullptr);

		const EEGA_HarnessTurnStatus DispatchStatus = DispatchAssembledActorTurnToPool(
			TurnGuid,
			Request,
			EffectiveSubjectKey,
			Config,
			DisabledEval,
			AsyncCallbacks.StreamCallbacks,
			nullptr,
			ImmediateResult,
			&PendingConsumption,
			&AssembledCtx);
		ImmediateResult.Status = DispatchStatus;
		if (OutImmediateResult) *OutImmediateResult = ImmediateResult;
		AsyncCallbacks.OnTurnDispatched.ExecuteIfBound(DispatchStatus, ImmediateResult);
		return DispatchStatus;
	}

	if (!IsValid(System1LayaModule))
	{
		System1LayaModule = NewObject<UEGA_System1LayaModule>(this, TEXT("System1LayaModule"));
	}

	UEGA_System1LayaModule* ActiveLaya = GetSystem1LayaModule();
	UEGA_InferencePoolSubsystem* InferencePool = ResolveInferencePoolSubsystem();
	const FEGA_System1EvaluationContext S1Ctx = BuildSystem1EvaluationContext(
		Request,
		ImmediateResult.SanitizeResult.SanitizedInput,
		Config);

	const bool bAllowParallel = Config.SensoryAndAntiAbuse.bAllowSpeculativeParallelDispatch;
	if (bAllowParallel && ImmediateResult.SanitizeResult.Verdict == EEGA_InputSanitizeVerdict::QuarantineIgnore3)
	{
		FEGA_System1EvaluationResult SkippedEval;
		SkippedEval.bIsSafe = true;
		SkippedEval.SourceModeLabel = TEXT("LocalHeuristicRule");
		EEGA_HarnessTurnStatus QuarantineStatus = EEGA_HarnessTurnStatus::QuarantinedIgnored;
		EvaluateGate3PostSystem1Check(
			Request,
			EffectiveSubjectKey,
			WorldSeconds,
			PersonaName,
			Config,
			SkippedEval,
			ImmediateResult,
			QuarantineStatus);
		ImmediateResult.Status = QuarantineStatus;
		if (OutImmediateResult) *OutImmediateResult = ImmediateResult;
		AsyncCallbacks.OnTurnDispatched.ExecuteIfBound(QuarantineStatus, ImmediateResult);
		return QuarantineStatus;
	}

	const TSharedRef<bool> bCallbackSettled = MakeShared<bool>(false);
	const TSharedRef<FEGA_HarnessTurnResult> SettledTurnResult = MakeShared<FEGA_HarnessTurnResult>(ImmediateResult);
	const TSharedRef<FGuid> TrackedSystem1RequestId = MakeShared<FGuid>();
	TSharedPtr<FParallelDialogueTurnState> ParallelState;
	if (bAllowParallel)
	{
		ParallelState = MakeShared<FParallelDialogueTurnState>();
		ParallelState->TurnId = TurnGuid;
		ParallelState->NPCId = Request.NPCId;
		ParallelState->SubjectKey = EffectiveSubjectKey;
		ParallelState->WorldSeconds = WorldSeconds;
		ParallelState->PersonaName = PersonaName;
		ParallelState->SanitizedVisiblePlayerInput = ImmediateResult.SanitizeResult.SanitizedInput;
	}

	// Capture GC-safe TWeakObjectPtr snapshots for all UObject references before crossing the async HTTP boundary!
	const FAsyncDialogueTurnRequestSnapshot RequestSnapshot = FAsyncDialogueTurnRequestSnapshot::Capture(Request);
	const TWeakObjectPtr<UEGA_HarnessWorldSubsystem> WeakSelf(this);
	const uint64 CapturedEpoch = ActiveWorldSessionEpoch;
	const FEGA_HarnessTurnResult BaseResultSnapshot = ImmediateResult;

	auto OnSystem1Finished =
		[WeakSelf, CapturedEpoch, TurnGuid, RequestSnapshot, EffectiveSubjectKey, WorldSeconds, PersonaName, Config, BaseResultSnapshot, AsyncCallbacks, bCallbackSettled, SettledTurnResult, TrackedSystem1RequestId, ParallelState](
			const FEGA_System1EvaluationResult& S1Eval)
		{
			UEGA_HarnessWorldSubsystem* Self = WeakSelf.Get();
			if (Self && TrackedSystem1RequestId->IsValid())
			{
				Self->ActiveWorldSystem1RequestIds.Remove(*TrackedSystem1RequestId);
			}
			if (!Self || Self->ActiveWorldSessionEpoch != CapturedEpoch) return;

			*bCallbackSettled = true;
			const FEGA_DialogueTurnRequest ResolvedRequest = RequestSnapshot.ResolveLiveRequest();
			FEGA_HarnessTurnResult TurnResult = BaseResultSnapshot;

			if (ParallelState.IsValid() && ParallelState->bSystem2DispatchFailed) return;

			if (ParallelState.IsValid() && ParallelState->bHasSystem2Completion && !ParallelState->bAbortedBySystem1)
			{
				// Parallel path where System 2 already launched/finished while System 1 HTTP was in flight
				ParallelState->bHasSystem1Result = true;
				ParallelState->System1Result = S1Eval;

				EEGA_HarnessTurnStatus Gate3RejectStatus = EEGA_HarnessTurnStatus::Accepted;
				if (!Self->EvaluateGate3PostSystem1Check(
					ResolvedRequest,
					EffectiveSubjectKey,
					WorldSeconds,
					PersonaName,
					Config,
					S1Eval,
					TurnResult,
					Gate3RejectStatus))
				{
					ParallelState->bAbortedBySystem1 = true;
					PopulateTurnResultSystem1Fields(TurnResult, S1Eval, FGameplayTag());
					Self->RecordAndBroadcastSystem1Diagnostics(ResolvedRequest.NPCId, TurnGuid, S1Eval, FGameplayTag(), false, false);
					TurnResult.Status = Gate3RejectStatus;
					*SettledTurnResult = TurnResult;
					AsyncCallbacks.OnSystem1Evaluated.ExecuteIfBound(S1Eval, nullptr);
					AsyncCallbacks.OnTurnDispatched.ExecuteIfBound(Gate3RejectStatus, TurnResult);
					return;
				}

				const bool bCanTriggerPreTTFT = false;
				PopulateTurnResultSystem1Fields(TurnResult, S1Eval, FGameplayTag());
				TurnResult.TurnId = TurnGuid;
				TurnResult.AssembledPrompt = ParallelState->AssembledPromptSnapshot;
				Self->RecordAndBroadcastSystem1Diagnostics(ResolvedRequest.NPCId, TurnGuid, S1Eval, FGameplayTag(), bCanTriggerPreTTFT, false);
				AsyncCallbacks.OnSystem1Evaluated.ExecuteIfBound(S1Eval, nullptr);

				if (!ParallelState->bCommittedCompletion)
				{
					ParallelState->bCommittedCompletion = true;
					Self->CommitActorTurnHistoryAndTelemetry(
						ParallelState->NPCId,
						ParallelState->SubjectKey,
						ParallelState->SanitizedVisiblePlayerInput,
						ParallelState->AssembledPromptSnapshot,
						S1Eval,
						ParallelState->System2Completion);
				}

				TurnResult.Status = EEGA_HarnessTurnStatus::Accepted;
				*SettledTurnResult = TurnResult;
				AsyncCallbacks.OnTurnDispatched.ExecuteIfBound(EEGA_HarnessTurnStatus::Accepted, TurnResult);
				return;
			}

			if (ParallelState.IsValid() && ParallelState->bSystem2Dispatched && !ParallelState->bHasSystem2Completion)
			{
				// Parallel path where System 1 arrived BEFORE System 2 finished (usual case!)
				ParallelState->bHasSystem1Result = true;
				ParallelState->System1Result = S1Eval;

				UEGA_InferencePoolSubsystem* ActivePool = Self->ResolveInferencePoolSubsystem();
				EEGA_HarnessTurnStatus Gate3RejectStatus = EEGA_HarnessTurnStatus::Accepted;
				if (!Self->EvaluateGate3PostSystem1Check(
					ResolvedRequest,
					EffectiveSubjectKey,
					WorldSeconds,
					PersonaName,
					Config,
					S1Eval,
					TurnResult,
					Gate3RejectStatus))
				{
					ParallelState->bAbortedBySystem1 = true;
					PopulateTurnResultSystem1Fields(TurnResult, S1Eval, FGameplayTag());
					Self->RecordAndBroadcastSystem1Diagnostics(ResolvedRequest.NPCId, TurnGuid, S1Eval, FGameplayTag(), false, false);
					TurnResult.Status = Gate3RejectStatus;
					*SettledTurnResult = TurnResult;
					// Notify caller BEFORE cancelling System 2 so AgentComponent sets bRejectedBySystem1 prior to OnCompleted(Cancelled)!
					AsyncCallbacks.OnSystem1Evaluated.ExecuteIfBound(S1Eval, nullptr);
					AsyncCallbacks.OnTurnDispatched.ExecuteIfBound(Gate3RejectStatus, TurnResult);
					if (IsValid(ActivePool)) ActivePool->CancelInferenceRequest(TurnGuid);
					return;
				}

				const bool bCanTriggerPreTTFT = Self->ShouldTriggerSpeculativePreTTFTEmbodiment(Config, S1Eval);
				PopulateTurnResultSystem1Fields(TurnResult, S1Eval, FGameplayTag());
				TurnResult.TurnId = TurnGuid;
				TurnResult.AssembledPrompt = ParallelState->AssembledPromptSnapshot;
				Self->RecordAndBroadcastSystem1Diagnostics(ResolvedRequest.NPCId, TurnGuid, S1Eval, FGameplayTag(), bCanTriggerPreTTFT, false);
				AsyncCallbacks.OnSystem1Evaluated.ExecuteIfBound(S1Eval, nullptr);
				TurnResult.Status = EEGA_HarnessTurnStatus::Accepted;
				*SettledTurnResult = TurnResult;
				AsyncCallbacks.OnTurnDispatched.ExecuteIfBound(EEGA_HarnessTurnStatus::Accepted, TurnResult);
				return;
			}

			// Standard serial Gate 3 -> Pre-TTFT speculative leap -> Skill Slot 4 hot-mount -> Slot 8 Offense -> System 2
			EEGA_HarnessTurnStatus Gate3RejectStatus = EEGA_HarnessTurnStatus::Accepted;
			if (!Self->EvaluateGate3PostSystem1Check(
				ResolvedRequest,
				EffectiveSubjectKey,
				WorldSeconds,
				PersonaName,
				Config,
				S1Eval,
				TurnResult,
				Gate3RejectStatus))
			{
				PopulateTurnResultSystem1Fields(TurnResult, S1Eval, FGameplayTag());
				Self->RecordAndBroadcastSystem1Diagnostics(ResolvedRequest.NPCId, TurnGuid, S1Eval, FGameplayTag(), false, false);
				TurnResult.Status = Gate3RejectStatus;
				*SettledTurnResult = TurnResult;
				AsyncCallbacks.OnSystem1Evaluated.ExecuteIfBound(S1Eval, nullptr);
				AsyncCallbacks.OnTurnDispatched.ExecuteIfBound(Gate3RejectStatus, TurnResult);
				return;
			}

			TurnResult.LazyConsolidationRequestId = Self->TriggerLazyConsolidationIfNeeded(
				ResolvedRequest.NPCId,
				EffectiveSubjectKey,
				ResolvedRequest.CharacterCard);

			TArray<const UEGA_SkillDataAsset*> EffectiveMountedSkills = ResolvedRequest.MountedSkills;
			FGameplayTag EffectiveSkillTag;
			const UEGA_SkillDataAsset* HotMountedSkill = Self->ResolveDynamicSkillForSlot4(
				S1Eval.SkillIntentTag,
				ResolvedRequest,
				Config,
				EffectiveMountedSkills,
				EffectiveSkillTag);

			const bool bCanTriggerPreTTFT = Self->ShouldTriggerSpeculativePreTTFTEmbodiment(Config, S1Eval);

			AsyncCallbacks.OnSystem1Evaluated.ExecuteIfBound(S1Eval, HotMountedSkill);

			bool bInjectedOffenseBias = false;
			FDepthZeroPendingConsumption PendingConsumption;
			FEGA_PromptAssemblyContext AssembledCtx;
			TurnResult.AssembledPrompt = Self->AssembleActorTurnPromptBundle(
				ResolvedRequest,
				EffectiveSubjectKey,
				TurnResult.SanitizeResult,
				EffectiveMountedSkills,
				S1Eval.OffenseScore,
				Config,
				bInjectedOffenseBias,
				&PendingConsumption,
				&AssembledCtx);

			PopulateTurnResultSystem1Fields(TurnResult, S1Eval, EffectiveSkillTag);
			Self->RecordAndBroadcastSystem1Diagnostics(
				ResolvedRequest.NPCId,
				TurnGuid,
				S1Eval,
				EffectiveSkillTag,
				bCanTriggerPreTTFT,
				bInjectedOffenseBias);

			const EEGA_HarnessTurnStatus DispatchStatus = Self->DispatchAssembledActorTurnToPool(
				TurnGuid,
				ResolvedRequest,
				EffectiveSubjectKey,
				Config,
				S1Eval,
				AsyncCallbacks.StreamCallbacks,
				nullptr,
				TurnResult,
				&PendingConsumption,
				&AssembledCtx);
			TurnResult.Status = DispatchStatus;
			*SettledTurnResult = TurnResult;
			AsyncCallbacks.OnTurnDispatched.ExecuteIfBound(DispatchStatus, TurnResult);
		};

	if (IsValid(ActiveLaya))
	{
		const FGuid S1HttpReqId = ActiveLaya->EvaluatePlayerTurnAsync(
			S1Ctx,
			Config,
			InferencePool,
			FOnEGASystem1Evaluated::CreateLambda(MoveTemp(OnSystem1Finished)));
		if (S1HttpReqId.IsValid() && !(*bCallbackSettled))
		{
			*TrackedSystem1RequestId = S1HttpReqId;
			ActiveWorldSystem1RequestIds.Add(S1HttpReqId);
		}
	}
	else
	{
		FEGA_System1EvaluationResult FallbackS1;
		FallbackS1.bIsSafe = true;
		FallbackS1.SourceModeLabel = TEXT("LocalHeuristicRule");
		OnSystem1Finished(FallbackS1);
	}

	if (*bCallbackSettled)
	{
		if (OutImmediateResult) *OutImmediateResult = *SettledTurnResult;
		return SettledTurnResult->Status;
	}

	// System 1 HTTP is asynchronously in flight
	if (bAllowParallel && ParallelState.IsValid())
	{
		ImmediateResult.LazyConsolidationRequestId = TriggerLazyConsolidationIfNeeded(
			Request.NPCId,
			EffectiveSubjectKey,
			Request.CharacterCard);

		bool bUnusedOffenseBias = false;
		FDepthZeroPendingConsumption PendingConsumption;
		ImmediateResult.AssembledPrompt = AssembleActorTurnPromptBundle(
			Request,
			EffectiveSubjectKey,
			ImmediateResult.SanitizeResult,
			Request.MountedSkills,
			0.0f,
			Config,
			bUnusedOffenseBias,
			&PendingConsumption);
		ParallelState->AssembledPromptSnapshot = ImmediateResult.AssembledPrompt;

		ParallelState->bSystem2Dispatched = true;
		const EEGA_HarnessTurnStatus ParallelDispatchStatus = DispatchAssembledActorTurnToPool(
			TurnGuid,
			Request,
			EffectiveSubjectKey,
			Config,
			FEGA_System1EvaluationResult(),
			AsyncCallbacks.StreamCallbacks,
			ParallelState,
			ImmediateResult,
			&PendingConsumption);
		ImmediateResult.Status = ParallelDispatchStatus;
		if (OutImmediateResult) *OutImmediateResult = ImmediateResult;
		if (ParallelDispatchStatus != EEGA_HarnessTurnStatus::Accepted)
		{
			ParallelState->bSystem2DispatchFailed = true;
			AsyncCallbacks.OnTurnDispatched.ExecuteIfBound(ParallelDispatchStatus, ImmediateResult);
		}
		return ParallelDispatchStatus;
	}

	ImmediateResult.Status = EEGA_HarnessTurnStatus::Accepted;
	ImmediateResult.TurnId = TurnGuid;
	if (OutImmediateResult) *OutImmediateResult = ImmediateResult;
	return EEGA_HarnessTurnStatus::Accepted;
}

void UEGA_HarnessWorldSubsystem::CommitActorTurnHistoryAndTelemetry(
	FName NPCId,
	FName SubjectKey,
	const FString& SanitizedVisiblePlayerInput,
	const FEGA_AssembledPromptBundle& AssembledPromptSnapshot,
	const FEGA_System1EvaluationResult& System1EvalSnapshot,
	const FEGA_InferenceCompletionResult& Result)
{
	const FEGA_FeatureConfig& ActiveConfig = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Result.bSuccess || Result.bWasCancelled) return;

	// Context Isolation Wall: strip any <think> or hidden [Subtext:...] markers and NEVER persist Result.ActorOutput.Subtext!
	const FString CleanPlayerSpeech = FEGA_PromptAssembler::StripThinkAndHiddenTraces(SanitizedVisiblePlayerInput);
	const FString CleanNPCSpeech = FEGA_PromptAssembler::StripThinkAndHiddenTraces(Result.ActorOutput.Speech);

	FNPCContextRuntimeState& State = NPCContextStates.FindOrAdd(NPCId);
	const FName EffectiveSubject = SubjectKey.IsNone() ? FName(TEXT("Player_Default")) : SubjectKey;
	FEGA_DialogueTurnRecord VisibleTurn;
	VisibleTurn.TurnIndex = ++State.CompletedTurnCounter;
	VisibleTurn.SpeakerId = NPCId;
	VisibleTurn.VisibleSpeech = CleanPlayerSpeech.IsEmpty()
		? FString::Printf(
			TEXT("[动作回报] [%s]: \"%s\""),
			*NPCId.ToString(),
			*CleanNPCSpeech)
		: FString::Printf(
			TEXT("[%s]: \"%s\" -> [%s]: \"%s\""),
			*EffectiveSubject.ToString(),
			*CleanPlayerSpeech,
			*NPCId.ToString(),
			*CleanNPCSpeech);
	TArray<FEGA_DialogueTurnRecord>& SubjectHistory = State.SlidingHistoryBySubject.FindOrAdd(EffectiveSubject);
	SubjectHistory.Add(VisibleTurn.MakeSanitizedCopy());

	const int32 MaxTurns = FMath::Clamp(ActiveConfig.HarnessAndLorebook.MaxSlidingContextTurns, 1, 16);
	if (SubjectHistory.Num() > MaxTurns)
	{
		SubjectHistory.RemoveAt(0, SubjectHistory.Num() - MaxTurns, EAllowShrinking::No);
	}

	// Telemetry trajectory logging (gated by Zero-Fake-Switch bEnableTelemetryJsonlLogger — creates 0 files when disabled!)
	if (FEGA_TelemetryLogger::IsTelemetryEnabled(ActiveConfig))
	{
		FEGA_TelemetryRecord Record;
		Record.TurnId = Result.RequestId;
		Record.SessionId = TelemetrySessionId;
		Record.NPCId = NPCId;
		Record.SubjectKey = SubjectKey;
		Record.TaskType = EEGA_TelemetryTaskType::ActorStream;
		Record.StaticPrefixPrompt = AssembledPromptSnapshot.StaticCachePrefix;
		Record.DynamicSuffixPrompt = AssembledPromptSnapshot.DynamicTurnSuffix;
		Record.ExtractedThinkTrace = Result.ExtractedThinkTrace;
		Record.StructuredOutputJson = Result.RawStructuredJson;
		Record.LatencyTTFTMs = Result.LatencyTTFTMs;
		Record.LatencyTotalMs = Result.LatencyTotalMs;
		Record.QualityLabel = EEGA_TelemetryQualityLabel::Unlabeled;
		Record.RecordedUtc = FDateTime::UtcNow();
		PopulateTelemetrySystem1Fields(Record, System1EvalSnapshot);
		TelemetryLogger.AppendRecord(Record, GetActiveTelemetryFilePath(), ActiveConfig);
	}
}

void UEGA_HarnessWorldSubsystem::HandleActorTurnStreamCompleted(
	FName NPCId,
	FName SubjectKey,
	FString SanitizedVisiblePlayerInput,
	FEGA_AssembledPromptBundle AssembledPromptSnapshot,
	FEGA_System1EvaluationResult System1EvalSnapshot,
	FEGA_OnInferenceRequestCompletedCallback CallerCompletedCallback,
	TSharedPtr<FEGA_InferenceCompletionResult> SyncCaptureCell,
	const FEGA_InferenceCompletionResult& Result)
{
	if (SyncCaptureCell.IsValid()) *SyncCaptureCell = Result;

	CommitActorTurnHistoryAndTelemetry(
		NPCId,
		SubjectKey,
		SanitizedVisiblePlayerInput,
		AssembledPromptSnapshot,
		System1EvalSnapshot,
		Result);

	CallerCompletedCallback.ExecuteIfBound(Result);
	OnDialogueTurnCompleted.Broadcast(NPCId, SubjectKey, Result);
}

// ------------------------------------------------------------------------------------------------
// M2: High-Frequency Autonomous Reflection, Multi-Turn NPC Dialogue & Attention Quota Scheduler
// ------------------------------------------------------------------------------------------------

namespace EGA_DailyRhythmInternal
{
	enum class EPhase : uint8
	{
		EarlyMorning = 0,
		MorningWork,
		MiddayLunch,
		AfternoonWorkAndErrands,
		EveningDinnerSocial,
		NightSleep
	};

	static EPhase ClassifyPhase(float HourOfDay)
	{
		float H = FMath::Fmod(HourOfDay, 24.0f);
		if (H < 0.0f) H += 24.0f;
		if (H >= 6.0f && H < 8.5f) return EPhase::EarlyMorning;
		if (H >= 8.5f && H < 12.0f) return EPhase::MorningWork;
		if (H >= 12.0f && H < 13.5f) return EPhase::MiddayLunch;
		if (H >= 13.5f && H < 17.5f) return EPhase::AfternoonWorkAndErrands;
		if (H >= 17.5f && H < 20.5f) return EPhase::EveningDinnerSocial;
		return EPhase::NightSleep;
	}

	static const TCHAR* DescribePhaseName(EPhase Phase)
	{
		switch (Phase)
		{
		case EPhase::EarlyMorning: return TEXT("EarlyMorning(清晨06:00-08:30:起床吃早饭并前往岗位)");
		case EPhase::MorningWork: return TEXT("MorningWork(上午08:30-12:00:在专属岗位专注劳作营业巡防)");
		case EPhase::MiddayLunch: return TEXT("MiddayLunch(午间12:00-13:30:暂歇前往餐桌吃午饭并简短闲聊)");
		case EPhase::AfternoonWorkAndErrands: return TEXT("AfternoonWorkAndErrands(午后13:30-17:30:继续工作并穿插逛集市/打水/歇脚/串门)");
		case EPhase::EveningDinnerSocial: return TEXT("EveningDinnerSocial(傍晚17:30-20:30:收工吃晚饭并到酒馆或篝火旁放松闲聊)");
		case EPhase::NightSleep:
		default: return TEXT("NightSleep(夜间20:30-06:00:必须回自己专属床铺安睡，禁止逛集市或广场闲逛)");
		}
	}

	static const TCHAR* DescribePhaseGuidance(EPhase Phase)
	{
		switch (Phase)
		{
		case EPhase::EarlyMorning:
			return TEXT("清晨刚醒，先在屋内PersonalHomeTable吃顿早饭(UseSmartObject use/sit)，若无屋内餐桌再吃NearbyFood，随后前往PersonalWorkplace准备开工；早晨各自忙活，不扎堆闲聊。");
		case EPhase::MorningWork:
			return TEXT("上午工作营业时段，专注留在PersonalWorkplace执行UseSmartObject(work/cook/use, 约20秒)认真干活、看摊或巡防；严禁离开岗位跑去广场扎堆闲聊！");
		case EPhase::MiddayLunch:
			return TEXT("正午饭点！暂放工作，严格按MealVenueGuidance前往指定餐桌(日常优先回自己屋内PersonalHomeTable吃饭，仅偶尔外出到TavernTable聚餐)执行UseSmartObject(use/sit, 约15秒)安稳吃顿午饭。");
		case EPhase::AfternoonWorkAndErrands:
			return TEXT("午后以PersonalWorkplace继续劳作营业为主(约20秒)；仅在偶尔歇脚时可顺道去NearbyMarketOrWell逛摊或打水，若有不扎堆的NearbyPeer可简短寒暄1次，严禁多人围堆久站。");
		case EPhase::EveningDinnerSocial:
			return TEXT("傍晚收工吃晚饭！按MealVenueGuidance优先回自己屋内PersonalHomeTable吃晚饭，偶尔去公共社交餐桌聚餐，饭后可在NearbyBonfire/社交场所或椅边与1~2位邻里简短聊家常。");
		case EPhase::NightSleep:
		default:
			return TEXT("夜深人静！立刻放下工作和社交，直接MoveTo+UseSmartObject前往PersonalBed执行sleep安睡至天明；严禁半夜逛集市、打铁或在广场游荡！");
		}
	}

	static FString ExtractNpcShortToken(FName NPCId)
	{
		const FString Raw = NPCId.ToString();
		int32 LastUnderscore = INDEX_NONE;
		if (Raw.FindLastChar(TEXT('_'), LastUnderscore) && LastUnderscore + 1 < Raw.Len())
		{
			return Raw.Mid(LastUnderscore + 1);
		}
		return Raw;
	}

	static const UEGA_CharacterCardDataAsset* ResolveCardForDailyScoring(const UEGA_AgentComponent* AgentComp, FName NPCId)
	{
		if (IsValid(AgentComp) && IsValid(AgentComp->CharacterCard)) return AgentComp->CharacterCard;
		return EGA_HarnessInternal::LookupCharacterCardStatic(NPCId);
	}

	static int32 CountNearbyNPCs(
		const UWorld* World,
		const FVector& CenterLoc,
		float RadiusCm,
		const AActor* ExcludeA,
		const AActor* ExcludeB)
	{
		if (!IsValid(World) || RadiusCm <= 0.0f) return 0;
		const double RadiusSq = FMath::Square(static_cast<double>(RadiusCm));
		int32 Count = 0;
		for (TActorIterator<AActor> It(const_cast<UWorld*>(World)); It; ++It)
		{
			const AActor* Other = *It;
			if (!IsValid(Other) || Other == ExcludeA || Other == ExcludeB) continue;
			const UEGA_AgentComponent* OtherAgent = Other->FindComponentByClass<UEGA_AgentComponent>();
			if (!IsValid(OtherAgent) || OtherAgent->GetReplicatedPosture() == EEGA_NPCPosture::Sleeping) continue;
			if (FVector::DistSquared(CenterLoc, Other->GetActorLocation()) <= RadiusSq)
			{
				++Count;
			}
		}
		return Count;
	}

	static int32 ScorePersonalBed(const UEGA_SmartObjectAffordanceComponent* SOComp, const UEGA_AgentComponent* AgentComp, FName NPCId, float DistCm)
	{
		if (!IsValid(SOComp)) return -10000;
		const FName ObjId = SOComp->GetInteractablePortId();
		const FString IdStr = ObjId.ToString();
		if (IdStr.Contains(TEXT("Player"), ESearchCase::IgnoreCase)) return -10000;

		const UEGA_CharacterCardDataAsset* Card = ResolveCardForDailyScoring(AgentComp, NPCId);
		const bool bExplicitBedMatch = IsValid(Card) && !Card->PersonalBedId.IsNone() && ObjId == Card->PersonalBedId;
		if (!bExplicitBedMatch && SOComp->InteractableTag != EGA_Tags::Interactable_Bed) return -10000;

		int32 Score = 100;
		if (bExplicitBedMatch) Score += 1200;
		if (!SOComp->OwnerEntityId.IsNone() && SOComp->OwnerEntityId == NPCId) Score += 1000;
		const FString ShortToken = ExtractNpcShortToken(NPCId);
		if (!ShortToken.IsEmpty() && IdStr.Contains(ShortToken, ESearchCase::IgnoreCase)) Score += 500;
		if (IsValid(AgentComp) && AgentComp->CurrentLocationTag.IsValid() && SOComp->StationLocationTag == AgentComp->CurrentLocationTag) Score += 150;
		Score -= FMath::Clamp(FMath::RoundToInt(DistCm / 200.0f), 0, 80);
		return Score;
	}

	static int32 ScorePersonalHomeTable(
		const AActor* CandidateActor,
		const UEGA_SmartObjectAffordanceComponent* SOComp,
		const UEGA_AgentComponent* AgentComp,
		FName NPCId,
		const FVector* OptionalPersonalBedLoc,
		float DistCm)
	{
		if (!IsValid(CandidateActor) || !IsValid(SOComp)) return -10000;
		const FName ObjId = SOComp->GetInteractablePortId();
		const FString IdStr = ObjId.ToString();
		if (IdStr.Contains(TEXT("Player"), ESearchCase::IgnoreCase) || IdStr.Contains(TEXT("Square"), ESearchCase::IgnoreCase)) return -10000;

		const UEGA_CharacterCardDataAsset* Card = ResolveCardForDailyScoring(AgentComp, NPCId);
		const bool bExplicitHomeTableMatch = IsValid(Card) && !Card->PersonalHomeTableId.IsNone() && ObjId == Card->PersonalHomeTableId;
		if (!bExplicitHomeTableMatch && SOComp->InteractableTag != EGA_Tags::Interactable_DiningTable) return -10000;

		int32 Score = 100;
		if (bExplicitHomeTableMatch) Score += 1200;
		if (!SOComp->OwnerEntityId.IsNone() && SOComp->OwnerEntityId == NPCId) Score += 900;

		const FString ShortToken = ExtractNpcShortToken(NPCId);
		if (!ShortToken.IsEmpty() && IdStr.Contains(ShortToken, ESearchCase::IgnoreCase)) Score += 500;

		if (!bExplicitHomeTableMatch
			&& SOComp->OwnershipNorm == EEGA_OwnershipNorm::PublicFree
			&& SOComp->StationLocationTag == EGA_Tags::Location_Tavern
			&& SOComp->OwnerEntityId != NPCId)
		{
			Score -= 250;
		}

		if (OptionalPersonalBedLoc)
		{
			const float DistToBed = FVector::Dist(*OptionalPersonalBedLoc, CandidateActor->GetActorLocation());
			if (DistToBed <= 800.0f) Score += 450;
			else if (DistToBed <= 1300.0f) Score += 220;
		}

		if (IsValid(AgentComp) && AgentComp->CurrentLocationTag.IsValid() && SOComp->StationLocationTag == AgentComp->CurrentLocationTag) Score += 80;
		Score -= FMath::Clamp(FMath::RoundToInt(DistCm / 300.0f), 0, 50);
		return Score;
	}

	static int32 ScorePersonalWorkplace(const AActor* CandidateActor, const UEGA_SmartObjectAffordanceComponent* SOComp, const UEGA_AgentComponent* AgentComp, FName NPCId, float DistCm)
	{
		if (!IsValid(SOComp)) return -10000;
		const FName ObjId = SOComp->GetInteractablePortId();
		const FString IdStr = ObjId.ToString();
		if (IdStr.Contains(TEXT("Player"), ESearchCase::IgnoreCase) || IdStr.Contains(TEXT("Bonfire"), ESearchCase::IgnoreCase)) return -10000;

		const UEGA_CharacterCardDataAsset* Card = ResolveCardForDailyScoring(AgentComp, NPCId);
		const bool bExplicitWorkplaceMatch = IsValid(Card) && !Card->PersonalWorkplaceId.IsNone() && ObjId == Card->PersonalWorkplaceId;

		const FGameplayTag Tag = SOComp->InteractableTag;
		const bool bIsWorkType = (Tag == EGA_Tags::Interactable_Workbench
			|| Tag == EGA_Tags::Interactable_WorkStation
			|| Tag == EGA_Tags::Interactable_MarketStall
			|| Tag == EGA_Tags::Interactable_Stove
			|| Tag == EGA_Tags::Interactable_Anvil);

		const FGameplayTag ArchetypeTag = IsValid(Card) ? Card->ArchetypeStyleTag : FGameplayTag();
		const bool bIsDrunkard = (ArchetypeTag == EGA_Tags::AnimStyle_Archetype_Drunkard);

		if (!bExplicitWorkplaceMatch && !bIsWorkType && !(bIsDrunkard && Tag == EGA_Tags::Interactable_DiningTable)) return -10000;

		int32 Score = 100;
		if (bExplicitWorkplaceMatch) Score += 1200;
		if (IsValid(AgentComp) && AgentComp->GetAssignedWorkStationActor() == CandidateActor) Score += 1000;
		if (!SOComp->OwnerEntityId.IsNone() && SOComp->OwnerEntityId == NPCId && (bIsWorkType || bExplicitWorkplaceMatch)) Score += 800;

		const FString ShortToken = ExtractNpcShortToken(NPCId);
		if (!ShortToken.IsEmpty() && IdStr.Contains(ShortToken, ESearchCase::IgnoreCase)) Score += 400;

		if (ArchetypeTag == EGA_Tags::AnimStyle_Archetype_Innkeeper && Tag == EGA_Tags::Interactable_Stove) Score += 300;
		else if (ArchetypeTag == EGA_Tags::AnimStyle_Archetype_Blacksmith && (Tag == EGA_Tags::Interactable_Workbench || Tag == EGA_Tags::Interactable_Anvil)) Score += 300;
		else if (ArchetypeTag == EGA_Tags::AnimStyle_Archetype_Merchant && Tag == EGA_Tags::Interactable_MarketStall) Score += 300;
		else if (ArchetypeTag == EGA_Tags::AnimStyle_Archetype_TownGuard && Tag == EGA_Tags::Interactable_WorkStation && SOComp->StationLocationTag == EGA_Tags::Location_GuardPost) Score += 300;
		else if (ArchetypeTag == EGA_Tags::AnimStyle_Archetype_Elder && Tag == EGA_Tags::Interactable_WorkStation && SOComp->StationLocationTag == EGA_Tags::Location_HomeCottage) Score += 300;
		else if (bIsDrunkard && Tag == EGA_Tags::Interactable_DiningTable && SOComp->StationLocationTag == EGA_Tags::Location_Tavern) Score += 300;

		if (IsValid(AgentComp) && AgentComp->CurrentLocationTag.IsValid() && SOComp->StationLocationTag == AgentComp->CurrentLocationTag) Score += 120;
		Score -= FMath::Clamp(FMath::RoundToInt(DistCm / 200.0f), 0, 80);
		return Score;
	}
}

FEGA_QueuedActionPlan UEGA_HarnessWorldSubsystem::CompileAutonomousPlanOutput(const FEGA_AutonomousPlanOutput& PlanOutput)
{
	FEGA_QueuedActionPlan Plan;
	Plan.PlanId = FGuid::NewGuid();
	Plan.Priority = EEGA_ActionPlanPriority::Normal_TomorrowGoal;
	Plan.bProactiveSpeakOnFailure = false;
	Plan.ActionName = !PlanOutput.CurrentMotivation.IsEmpty()
		? FString::Printf(TEXT("AutoPlan_%s"), (PlanOutput.PlanSteps.Num() > 0) ? *PlanOutput.PlanSteps[0].PrimitiveTool : TEXT("Routine"))
		: TEXT("AutoPlan_Routine");

	for (int32 StepIdx = 0; StepIdx < PlanOutput.PlanSteps.Num(); ++StepIdx)
	{
		const FEGA_AutonomousPlanStepOutput& OutStep = PlanOutput.PlanSteps[StepIdx];
		const bool bHasSubsequentStep = (StepIdx + 1 < PlanOutput.PlanSteps.Num());
		const FString ToolLower = OutStep.PrimitiveTool.TrimStartAndEnd().ToLower();
		const FName TargetId = OutStep.TargetId.IsEmpty() ? NAME_None : FName(*OutStep.TargetId);
		if (!TargetId.IsNone()) Plan.ItemOrTargetId = TargetId;
		const FString ArgClean = OutStep.ActionArg.TrimStartAndEnd();
		const FString ArgLower = ArgClean.ToLower();
		const FString GaitLower = OutStep.Gait.TrimStartAndEnd().ToLower();
		const EEGA_MovementGait Gait = (GaitLower == TEXT("run"))
			? EEGA_MovementGait::Run
			: ((GaitLower == TEXT("sneak")) ? EEGA_MovementGait::Sneak : EEGA_MovementGait::Walk);

		TArray<FEGA_ActionStep> BuiltSteps;
		if (ToolLower == TEXT("moveto"))
		{
			BuiltSteps = FEGA_ActionPlanBuilder::BuildUniversalMoveToSteps(TargetId, FGameplayTag(), Gait);
		}
		else if (ToolLower == TEXT("usesmartobject"))
		{
			FName ActionVerb = FName(TEXT("use"));
			FName RecipeOrItemArg = NAME_None;
			bool bIsInstantVerb = false;

			// EGA v5 Seam 3: Preserve parameterized station verbs (`cook`/`bake`/`forge`/`mill`/`brew`) AND recipe IDs!
			FString EffectiveVerbLower = ArgLower;
			const int32 ColonIdx = ArgClean.Find(TEXT(":"));
			if (ColonIdx != INDEX_NONE)
			{
				EffectiveVerbLower = ArgClean.Left(ColonIdx).TrimStartAndEnd().ToLower();
				const FString RightArg = ArgClean.Mid(ColonIdx + 1).TrimStartAndEnd();
				if (!RightArg.IsEmpty()) RecipeOrItemArg = FName(*RightArg);
			}
			else if (ArgLower.Contains(TEXT("_"))
				&& ArgLower != TEXT("warm_up")
				&& ArgLower != TEXT("read_board")
				&& ArgLower != TEXT("post_quest")
				&& ArgLower != TEXT("stand_up"))
			{
				RecipeOrItemArg = FName(*ArgClean);
			}

			if (EffectiveVerbLower.Contains(TEXT("sleep")) || EffectiveVerbLower.Contains(TEXT("rest")) || EffectiveVerbLower.Contains(TEXT("nap")) || EffectiveVerbLower.Contains(TEXT("lie")))
			{
				ActionVerb = FName(TEXT("sleep"));
			}
			else if (EffectiveVerbLower.Contains(TEXT("bake")))
			{
				ActionVerb = FName(TEXT("bake"));
			}
			else if (EffectiveVerbLower.Contains(TEXT("cook")))
			{
				ActionVerb = FName(TEXT("cook"));
			}
			else if (EffectiveVerbLower.Contains(TEXT("brew")))
			{
				ActionVerb = FName(TEXT("brew"));
			}
			else if (EffectiveVerbLower.Contains(TEXT("forge")) || EffectiveVerbLower.Contains(TEXT("smith")))
			{
				ActionVerb = FName(TEXT("forge"));
			}
			else if (EffectiveVerbLower.Contains(TEXT("mill")) || EffectiveVerbLower.Contains(TEXT("grind")))
			{
				ActionVerb = FName(TEXT("mill"));
			}
			else if (EffectiveVerbLower.Contains(TEXT("warm")))
			{
				ActionVerb = FName(TEXT("warm_up"));
			}
			else if (EffectiveVerbLower.Contains(TEXT("sit")))
			{
				ActionVerb = FName(TEXT("sit"));
			}
			else if (EffectiveVerbLower.Contains(TEXT("work")) || EffectiveVerbLower.Contains(TEXT("weave")) || EffectiveVerbLower.Contains(TEXT("craft")) || EffectiveVerbLower.Contains(TEXT("tend")) || EffectiveVerbLower.Contains(TEXT("guard")) || EffectiveVerbLower.Contains(TEXT("watch")) || EffectiveVerbLower.Contains(TEXT("sell")))
			{
				ActionVerb = FName(TEXT("work"));
			}
			else if (EffectiveVerbLower == TEXT("open") || EffectiveVerbLower == TEXT("close") || EffectiveVerbLower == TEXT("lock") || EffectiveVerbLower == TEXT("unlock")
				|| EffectiveVerbLower == TEXT("buy") || EffectiveVerbLower == TEXT("purchase") || EffectiveVerbLower == TEXT("steal")
				|| EffectiveVerbLower == TEXT("pickup") || EffectiveVerbLower == TEXT("take")
				|| EffectiveVerbLower == TEXT("read_board") || EffectiveVerbLower == TEXT("post_quest"))
			{
				ActionVerb = (EffectiveVerbLower == TEXT("purchase")) ? FName(TEXT("buy")) : FName(*EffectiveVerbLower);
				bIsInstantVerb = true;
			}
			else if (!EffectiveVerbLower.IsEmpty())
			{
				ActionVerb = FName(*EffectiveVerbLower);
			}

			float HoldSeconds = 0.0f;
			if (!bIsInstantVerb && ActionVerb != FName(TEXT("sleep")))
			{
				if (ActionVerb == FName(TEXT("work")) || ActionVerb == FName(TEXT("cook"))
					|| ActionVerb == FName(TEXT("bake")) || ActionVerb == FName(TEXT("forge"))
					|| ActionVerb == FName(TEXT("mill")) || ActionVerb == FName(TEXT("brew")))
				{
					HoldSeconds = (OutStep.ExpectedDuration > 4.5f)
						? FMath::Clamp(OutStep.ExpectedDuration, 16.0f, 32.0f)
						: 22.0f;
				}
				else
				{
					HoldSeconds = (OutStep.ExpectedDuration > 4.5f)
						? FMath::Clamp(OutStep.ExpectedDuration, 10.0f, 22.0f)
						: 15.0f;
				}
			}

			BuiltSteps = FEGA_ActionPlanBuilder::BuildUniversalSmartObjectSteps(
				TargetId,
				FGameplayTag(),
				ActionVerb,
				Gait,
				bIsInstantVerb ? 0.0f : ((HoldSeconds > 0.5f) ? HoldSeconds : OutStep.ExpectedDuration));

			if (!RecipeOrItemArg.IsNone())
			{
				for (FEGA_ActionStep& BuiltStep : BuiltSteps)
				{
					if (BuiltStep.StepType == EEGA_ActionStepType::ClaimAndUseSmartObject)
					{
						BuiltStep.RecipeOrItemArg = RecipeOrItemArg;
					}
				}
			}

			// Keep villagers visibly stationed at workbenches/tables/chairs instead of departing 0.0s after claim!
			if (HoldSeconds > 0.5f)
			{
				BuiltSteps.Add(FEGA_ActionPlanBuilder::MakeWaitStep(HoldSeconds));
				if (bHasSubsequentStep)
				{
					BuiltSteps.Add(FEGA_ActionPlanBuilder::MakeReleaseSmartObjectStep());
				}
			}
		}
		else if (ToolLower == TEXT("setpostureoremote"))
		{
			EEGA_NPCPosture Posture = EEGA_NPCPosture::Standing;
			if (ArgLower.Contains(TEXT("sit"))) Posture = EEGA_NPCPosture::Sitting;
			else if (ArgLower.Contains(TEXT("sleep")) || ArgLower.Contains(TEXT("rest")) || ArgLower.Contains(TEXT("nap"))) Posture = EEGA_NPCPosture::Sleeping;
			else if (ArgLower.Contains(TEXT("crouch")) || ArgLower.Contains(TEXT("kneel"))) Posture = EEGA_NPCPosture::Crouching;
			else if (ArgLower.Contains(TEXT("work")) || ArgLower.Contains(TEXT("forge")) || ArgLower.Contains(TEXT("cook")) || ArgLower.Contains(TEXT("craft"))) Posture = EEGA_NPCPosture::Working;
			else if (ArgLower.Contains(TEXT("lean"))) Posture = EEGA_NPCPosture::Leaning;
			BuiltSteps = FEGA_ActionPlanBuilder::BuildSetPostureSteps(Posture, PlanOutput.EmotionalShift, EEGA_GestureIntent::None, OutStep.ExpectedDuration);
		}
		else if (ToolLower == TEXT("talktonpc"))
		{
			const FString ConciseTopic = FEGA_PromptAssembler::SanitizeSpokenSpeech(ArgClean, 28);
			BuiltSteps = FEGA_ActionPlanBuilder::BuildTalkToNPCSteps(TargetId, ConciseTopic, Gait, TEXT("chat"), 3);
		}
		else if (ToolLower == TEXT("reporttoentity") || ToolLower == TEXT("reporttoplayer") || ToolLower == TEXT("proactivelyreport"))
		{
			const FName EffectiveReportTarget = !TargetId.IsNone() ? TargetId : FName(TEXT("Player_Local"));
			FEGA_ActionStep ResolveStep;
			ResolveStep.StepType = EEGA_ActionStepType::ResolveTarget;
			ResolveStep.TargetSelector = EEGA_ActionTargetSelector::NamedActorOrLocation;
			ResolveStep.TargetActorId = EffectiveReportTarget;
			ResolveStep.SearchRadiusCm = 16000.0f;
			BuiltSteps.Add(MoveTemp(ResolveStep));

			FEGA_ActionStep ReportStep;
			ReportStep.StepType = EEGA_ActionStepType::ReportToEntity;
			ReportStep.TargetActorId = EffectiveReportTarget;
			ReportStep.AcceptableRadiusCm = 220.0f;
			ReportStep.SpokenMessageOrTopic = FEGA_PromptAssembler::SanitizeSpokenSpeech(ArgClean, 64);
			ReportStep.bOverrideMovementGait = true;
			ReportStep.MovementGait = Gait;
			ReportStep.FaceEmotion = PlanOutput.EmotionalShift;
			BuiltSteps.Add(MoveTemp(ReportStep));
		}
		else if (ToolLower == TEXT("followentity") || ToolLower == TEXT("follow"))
		{
			FEGA_ActionStep ResolveStep;
			ResolveStep.StepType = EEGA_ActionStepType::ResolveTarget;
			ResolveStep.TargetSelector = EEGA_ActionTargetSelector::NamedActorOrLocation;
			ResolveStep.TargetActorId = TargetId;
			ResolveStep.SearchRadiusCm = 16000.0f;
			BuiltSteps.Add(MoveTemp(ResolveStep));

			FEGA_ActionStep FollowStep;
			FollowStep.StepType = EEGA_ActionStepType::FollowEntity;
			FollowStep.TargetActorId = TargetId;
			FollowStep.AcceptableRadiusCm = 200.0f;
			FollowStep.DurationSeconds = (OutStep.ExpectedDuration > 1.0f) ? OutStep.ExpectedDuration : 12.0f;
			FollowStep.bOverrideMovementGait = true;
			FollowStep.MovementGait = Gait;
			BuiltSteps.Add(MoveTemp(FollowStep));
		}
		else if (ToolLower == TEXT("manipulateitem"))
		{
			FName Verb = FName(TEXT("consume"));
			if (ArgLower.IsEmpty() || ArgLower.Contains(TEXT("consume")) || ArgLower.Contains(TEXT("eat")) || ArgLower.Contains(TEXT("drink")) || ArgLower.Contains(TEXT("taste")) || ArgLower.Contains(TEXT("meal")) || ArgLower.Contains(TEXT("snack")) || ArgLower.Contains(TEXT("food")))
			{
				Verb = FName(TEXT("consume"));
			}
			else if (ArgLower.Contains(TEXT("pick")) || ArgLower.Contains(TEXT("grab")) || ArgLower.Contains(TEXT("take")) || ArgLower.Contains(TEXT("equip")))
			{
				Verb = FName(TEXT("pickup"));
			}
			else if (ArgLower.Contains(TEXT("drop")) || ArgLower.Contains(TEXT("stow")) || ArgLower.Contains(TEXT("put")))
			{
				Verb = FName(TEXT("drop"));
			}
			else if (ArgLower.Contains(TEXT("give")) || ArgLower.Contains(TEXT("gift")) || ArgLower.Contains(TEXT("hand")))
			{
				Verb = FName(TEXT("give"));
			}
			else
			{
				Verb = FName(*ArgLower);
			}
			BuiltSteps = FEGA_ActionPlanBuilder::BuildManipulateItemSteps(Verb, TargetId, NAME_None, Gait);
		}
		else if (ToolLower == TEXT("observeorwait"))
		{
			const FName Mode = ArgLower.IsEmpty() ? FName(TEXT("wait")) : FName(*ArgLower);
			BuiltSteps = FEGA_ActionPlanBuilder::BuildObserveOrWaitSteps(Mode, TargetId, OutStep.ExpectedDuration, Gait);
		}

		Plan.Steps.Append(BuiltSteps);
	}

	if (Plan.Steps.IsEmpty())
	{
		Plan.Steps = FEGA_ActionPlanBuilder::BuildObserveOrWaitSteps(TEXT("wait"), NAME_None, 3.0f, EEGA_MovementGait::Walk);
	}

	// Background autonomous plans must NEVER blurt unsolicited apology dialogue to the player when a seat/path fails!
	Plan.bProactiveSpeakOnFailure = false;
	for (FEGA_ActionStep& Step : Plan.Steps)
	{
		Step.bProactiveSpeakOnFailure = false;
	}
	return Plan;
}

FGuid UEGA_HarnessWorldSubsystem::TriggerAutonomousReflectionForNPC(
	UEGA_AgentComponent* AgentComp,
	const FString& OptionalTriggerReason)
{
	if (!HasHarnessAuthority() || !IsValid(AgentComp)) return FGuid();

	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine
		|| Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree
		|| !Config.bEnableAutonomousReflectionLoop)
	{
		return FGuid();
	}

	UEGA_InferencePoolSubsystem* PoolSub = ResolveInferencePoolSubsystem();
	if (!IsValid(PoolSub)) return FGuid();

	const FName NPCId = AgentComp->ResolveEffectiveNPCId();
	if (NPCId.IsNone() || InFlightReflectionNPCIds.Contains(NPCId)) return FGuid();
	if (AgentComp->IsInActiveDialogue() || IsNPCInPeerDialogue(NPCId)) return FGuid();
	// EGA v4.1.2 Task Protection: never let routine ScheduledReflection (RestDayLeisure / DailyRhythm) clobber
	// or spam telemetry during an active AgentTask (whether walking, deliberating, or awaiting checkpoint!).
	if (AgentComp->HasOpenAgentTasks()
		&& (AgentComp->HasExecutableActionPlan()
			|| AgentComp->IsAwaitingDeliberation()
			|| InFlightAutonomousDeliberationNPCIds.Contains(NPCId)))
	{
		return FGuid();
	}

	const UWorld* World = GetWorld();
	const AActor* OwnerActor = AgentComp->GetOwner();
	if (!IsValid(OwnerActor)) return FGuid();
	if (IsNPCCombatLLMSuspended(NPCId, OwnerActor, AgentComp)) return FGuid();

	FString TimeWeatherStr = TEXT("Day 1 | 10:00 (Day) | Clear");
	FString CalendarDateStr = TEXT("2026-01-01(周一)");
	int32 DayIndex = 1;
	int32 DayOfWeek = 0;
	float HourOfDay = 10.0f;
	bool bIsNight = false;
	if (TimeWeatherPort.GetInterface())
	{
		const FEGA_TimeWeatherSnapshot TW = TimeWeatherPort.GetInterface()->GetTimeWeatherSnapshot();
		DayIndex = FMath::Max(1, TW.DayIndex);
		DayOfWeek = FMath::Clamp(TW.DayOfWeek, 0, 6);
		HourOfDay = TW.HourOfDay;
		bIsNight = TW.bIsNight;
		CalendarDateStr = TW.FormatDateCompact();
		TimeWeatherStr = TimeWeatherPort.GetInterface()->FormatTimeWeatherCompact();
	}

	const UEGA_CharacterCardDataAsset* LiveCard = ResolveRegisteredCharacterCard(NPCId, AgentComp->CharacterCard);
	if (IsValid(LiveCard))
	{
		RegisterCharacterCardForNPC(NPCId, LiveCard);
	}

	const EGA_DailyRhythmInternal::EPhase DailyPhase = EGA_DailyRhythmInternal::ClassifyPhase(HourOfDay);
	const bool bNightSleepPhase = (DailyPhase == EGA_DailyRhythmInternal::EPhase::NightSleep);
	const bool bIsScheduledRestDay = IsValid(LiveCard)
		? IsNPCRestDayForCard(LiveCard, DayOfWeek)
		: IsNPCRestDay(NPCId, DayOfWeek);
	const bool bActiveRestLeisureNow = !bNightSleepPhase && bIsScheduledRestDay;
	const FString WeeklyScheduleNote = DescribeWeeklyScheduleNote(NPCId, DayOfWeek, HourOfDay);

	// Town-wide grounded SmartObject & uncrowded-peer discovery: prioritize each villager's own
	// workplace, indoor home dining table, and bed while preventing daytime square clumping!
	FString NearbyPeerId;
	FString PersonalBedId;
	FVector PersonalBedLoc = FVector::ZeroVector;
	bool bHasPersonalBedLoc = false;
	FString PersonalWorkId;
	FString PersonalHomeTableId;
	FString TavernDiningTableId;
	FVector TavernDiningTableLoc = FVector::ZeroVector;
	bool bHasTavernDiningTableLoc = false;
	const UEGA_SmartObjectAffordanceComponent* TavernDiningTableSO = nullptr;
	FString NearbyChairId;
	FString NearbyFoodId;
	FString NearbyDiningId;
	FString NearbyMarketOrWellId;
	FString NearbyBonfireId;

	TArray<TPair<const AActor*, const UEGA_SmartObjectAffordanceComponent*>> DiningTableCandidates;

	if (IsValid(World))
	{
		float BestPeerDist = 3600.0f;
		int32 BestBedScore = -9999;
		int32 BestWorkScore = -9999;
		float BestChairDist = 12000.0f;
		float BestFoodDist = 12000.0f;
		float BestDiningDist = 12000.0f;
		float BestErrandDist = 12000.0f;

		const FVector SelfLoc = OwnerActor->GetActorLocation();
		for (TActorIterator<AActor> It(const_cast<UWorld*>(World)); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == OwnerActor) continue;
			const float Dist = FVector::Dist(SelfLoc, Candidate->GetActorLocation());
			if (Dist > 12000.0f) continue;

			if (!bNightSleepPhase)
			{
				if (UEGA_AgentComponent* PeerAgent = Candidate->FindComponentByClass<UEGA_AgentComponent>())
				{
					const FName PeerId = PeerAgent->ResolveEffectiveNPCId();
					const EEGA_NPCPosture PeerPosture = PeerAgent->GetReplicatedPosture();
					if (!PeerId.IsNone()
						&& !PeerAgent->IsInActiveDialogue()
						&& !IsNPCInPeerDialogue(PeerId)
						&& PeerAgent->GetIncapacitationState() == EEGA_CombatIncapacitationState::Active
						&& !PeerAgent->ActiveStateTags.HasTag(EGA_Tags::State_PermanentlyDead)
						&& !PeerAgent->ActiveStateTags.HasTag(EGA_Tags::State_KnockedOut)
						&& PeerPosture != EEGA_NPCPosture::Sleeping
						&& PeerPosture != EEGA_NPCPosture::Working
						&& Dist < BestPeerDist
						&& EGA_DailyRhythmInternal::CountNearbyNPCs(World, Candidate->GetActorLocation(), 420.0f, OwnerActor, Candidate) < 2)
					{
						BestPeerDist = Dist;
						NearbyPeerId = PeerId.ToString();
					}
				}
			}

			if (UEGA_SmartObjectAffordanceComponent* SOComp = Candidate->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>())
			{
				if (SOComp->SupportedActions.IsEmpty()) continue;
				const FName ObjId = SOComp->GetInteractablePortId();
				if (ObjId.IsNone()) continue;

				const FString ObjIdStr = ObjId.ToString();
				if (ObjIdStr.Contains(TEXT("Player"), ESearchCase::IgnoreCase)) continue;

				const bool bOccupiedBySelf = (SOComp->GetCurrentOccupantActor() == OwnerActor);
				FString BlockedReason;
				if (!bOccupiedBySelf && !SOComp->CanActorUseSmartObject(OwnerActor, NAME_None, BlockedReason)) continue;

				const int32 BedScore = EGA_DailyRhythmInternal::ScorePersonalBed(SOComp, AgentComp, NPCId, Dist);
				if (BedScore > BestBedScore)
				{
					BestBedScore = BedScore;
					PersonalBedId = ObjIdStr;
					PersonalBedLoc = Candidate->GetActorLocation();
					bHasPersonalBedLoc = true;
				}

				const int32 WorkScore = EGA_DailyRhythmInternal::ScorePersonalWorkplace(Candidate, SOComp, AgentComp, NPCId, Dist);
				if (WorkScore > BestWorkScore)
				{
					BestWorkScore = WorkScore;
					PersonalWorkId = ObjIdStr;
				}

				if (SOComp->InteractableTag == EGA_Tags::Interactable_Chair && Dist < BestChairDist)
				{
					BestChairDist = Dist;
					NearbyChairId = ObjIdStr;
				}
				else if (SOComp->InteractableTag == EGA_Tags::Interactable_FoodPickup && Dist < BestFoodDist)
				{
					BestFoodDist = Dist;
					NearbyFoodId = ObjIdStr;
				}
				else if (SOComp->InteractableTag == EGA_Tags::Interactable_DiningTable)
				{
					DiningTableCandidates.Emplace(Candidate, SOComp);
					const bool bIsPrivateOrHomeTable = (SOComp->OwnershipNorm == EEGA_OwnershipNorm::PrivateOwned)
						|| ObjIdStr.Contains(TEXT("Home"), ESearchCase::IgnoreCase);
					const bool bIsPublicTavernTable = !bIsPrivateOrHomeTable
						&& (ObjIdStr.Contains(TEXT("Tavern"), ESearchCase::IgnoreCase)
							|| SOComp->StationLocationTag == EGA_Tags::Location_Tavern);
					if (bIsPublicTavernTable)
					{
						if (TavernDiningTableId.IsEmpty() || ObjIdStr.Contains(TEXT("Tavern"), ESearchCase::IgnoreCase))
						{
							TavernDiningTableId = ObjIdStr;
							TavernDiningTableSO = SOComp;
							if (const AActor* TableOwner = SOComp->GetOwner(); IsValid(TableOwner))
							{
								TavernDiningTableLoc = TableOwner->GetActorLocation();
								bHasTavernDiningTableLoc = true;
							}
						}
					}
					if (!bIsPrivateOrHomeTable && Dist < BestDiningDist)
					{
						BestDiningDist = Dist;
						NearbyDiningId = ObjIdStr;
					}
				}
				else if ((SOComp->InteractableTag == EGA_Tags::Interactable_Well || SOComp->InteractableTag == EGA_Tags::Interactable_MarketStall) && Dist < BestErrandDist)
				{
					BestErrandDist = Dist;
					NearbyMarketOrWellId = ObjIdStr;
				}
				else if (ObjIdStr.Contains(TEXT("Bonfire"), ESearchCase::IgnoreCase) && NearbyBonfireId.IsEmpty())
				{
					NearbyBonfireId = ObjIdStr;
				}
			}
		}

		// Score personal indoor dining table now that PersonalBedLoc is resolved.
		int32 BestHomeTableScore = 299;
		for (const TPair<const AActor*, const UEGA_SmartObjectAffordanceComponent*>& Entry : DiningTableCandidates)
		{
			const float DistToSelf = FVector::Dist(SelfLoc, Entry.Key->GetActorLocation());
			const int32 HomeTableScore = EGA_DailyRhythmInternal::ScorePersonalHomeTable(
				Entry.Key,
				Entry.Value,
				AgentComp,
				NPCId,
				bHasPersonalBedLoc ? &PersonalBedLoc : nullptr,
				DistToSelf);
			if (HomeTableScore > BestHomeTableScore)
			{
				BestHomeTableScore = HomeTableScore;
				PersonalHomeTableId = Entry.Value->GetInteractablePortId().ToString();
			}
		}
	}

	const FEGA_NPCVitalNeeds& Needs = AgentComp->VitalNeeds;

	// Deterministic daily meal venue split: ~70% indoor home table, ~30% dining out at tavern (~50/50 for Drunkard).
	const uint32 MealSeed = HashCombineFast(
		HashCombineFast(static_cast<uint32>(DayIndex * 37 + 13), static_cast<uint32>(DailyPhase)),
		GetTypeHash(NPCId));
	const FGameplayTag ArchetypeTag = IsValid(AgentComp->CharacterCard) ? AgentComp->CharacterCard->ArchetypeStyleTag : FGameplayTag();
	const bool bIsDrunkard = (ArchetypeTag == EGA_Tags::AnimStyle_Archetype_Drunkard);
	bool bPreferTavernThisMeal = bIsDrunkard ? ((MealSeed % 10u) < 5u) : ((MealSeed % 10u) < 3u);
	bool bTavernCrowdedFallbackToHome = false;
	if (bPreferTavernThisMeal && !PersonalHomeTableId.IsEmpty() && bHasTavernDiningTableLoc && IsValid(World))
	{
		TSet<FName> CrowdingNPCs;
		if (IsValid(TavernDiningTableSO)
			&& !TavernDiningTableSO->CurrentOccupantId.IsNone()
			&& TavernDiningTableSO->CurrentOccupantId != NPCId)
		{
			CrowdingNPCs.Add(TavernDiningTableSO->CurrentOccupantId);
		}
		constexpr float TavernCrowdRadiusSq = 600.0f * 600.0f;
		for (TActorIterator<AActor> CrowdIt(World); CrowdIt; ++CrowdIt)
		{
			const AActor* OtherActor = *CrowdIt;
			if (!IsValid(OtherActor) || OtherActor == AgentComp->GetOwner()) continue;
			const UEGA_AgentComponent* OtherAgent = OtherActor->FindComponentByClass<UEGA_AgentComponent>();
			if (!IsValid(OtherAgent)) continue;
			if (OtherAgent->GetIncapacitationState() != EEGA_CombatIncapacitationState::Active) continue;
			const FName OtherId = OtherAgent->ResolveEffectiveNPCId();
			if (OtherId.IsNone() || OtherId == NPCId) continue;
			if (FVector::DistSquared(OtherActor->GetActorLocation(), TavernDiningTableLoc) <= TavernCrowdRadiusSq)
			{
				CrowdingNPCs.Add(OtherId);
			}
		}
		if (CrowdingNPCs.Num() >= 2)
		{
			bPreferTavernThisMeal = false;
			bTavernCrowdedFallbackToHome = true;
		}
	}

	FString EffectiveDiningId = !PersonalHomeTableId.IsEmpty() ? PersonalHomeTableId : NearbyDiningId;
	FString MealVenueGuidance = bNightSleepPhase
		? (!PersonalBedId.IsEmpty()
			? FString::Printf(TEXT("深夜休息时段，回自己床铺 %s 安睡至天明"), *PersonalBedId)
			: TEXT("深夜休息时段，回住所床铺安睡至天明"))
		: TEXT("非正餐时段，优先留在PersonalWorkplace专注日常劳作");
	if (DailyPhase == EGA_DailyRhythmInternal::EPhase::EarlyMorning)
	{
		EffectiveDiningId = !PersonalHomeTableId.IsEmpty()
			? PersonalHomeTableId
			: (!TavernDiningTableId.IsEmpty() ? TavernDiningTableId : NearbyDiningId);
		MealVenueGuidance = !PersonalHomeTableId.IsEmpty()
			? FString::Printf(TEXT("清晨先在自己屋内餐桌 %s 吃早饭，吃完前往PersonalWorkplace开工"), *PersonalHomeTableId)
			: TEXT("清晨吃份简餐后立刻前往PersonalWorkplace开工");
	}
	else if (DailyPhase == EGA_DailyRhythmInternal::EPhase::MiddayLunch
		|| DailyPhase == EGA_DailyRhythmInternal::EPhase::EveningDinnerSocial)
	{
		if (!bPreferTavernThisMeal && !PersonalHomeTableId.IsEmpty())
		{
			EffectiveDiningId = PersonalHomeTableId;
			MealVenueGuidance = bTavernCrowdedFallbackToHome
				? FString::Printf(
					TEXT("酒馆餐桌已较拥挤，回自家餐桌 %s 用餐(直接UseSmartObject %s use/sit安稳吃完)"),
					*PersonalHomeTableId,
					*PersonalHomeTableId)
				: FString::Printf(
					TEXT("本顿回自己屋内餐桌 %s 用餐(70%%居家用餐习惯，直接UseSmartObject %s use/sit安稳吃完)"),
					*PersonalHomeTableId,
					*PersonalHomeTableId);
		}
		else if (!TavernDiningTableId.IsEmpty())
		{
			EffectiveDiningId = TavernDiningTableId;
			MealVenueGuidance = FString::Printf(
				TEXT("本顿偶尔外出到酒馆餐桌 %s 聚餐(30%%外食习惯，前往UseSmartObject %s use/sit吃顿热饭)"),
				*TavernDiningTableId,
				*TavernDiningTableId);
		}
		else
		{
			MealVenueGuidance = TEXT("就近前往餐桌安静用餐");
		}
	}

	// Controlled seeded stochasticity modulated by CharacterCard DriveProfile.Curiosity01 (~10%..35% spontaneous workday detours)
	FString SpontaneousDetourTarget = TEXT("none");
	const bool bWorkHoursPhase = (DailyPhase == EGA_DailyRhythmInternal::EPhase::MorningWork
		|| DailyPhase == EGA_DailyRhythmInternal::EPhase::AfternoonWorkAndErrands);
	if (!bNightSleepPhase && !bActiveRestLeisureNow && bWorkHoursPhase)
	{
		const float Curiosity01 = IsValid(LiveCard) ? LiveCard->DriveProfile.Curiosity01 : 0.45f;
		const uint32 DetourChancePct = static_cast<uint32>(FMath::Clamp(FMath::RoundToInt(10.0f + Curiosity01 * 22.0f), 5, 45));
		const uint32 DetourBucket = static_cast<uint32>(FMath::Max(0.0, ResolveWorldTimeSeconds() / 60.0));
		const uint32 DetourSeed = HashCombineFast(
			HashCombineFast(static_cast<uint32>(DayIndex * 53 + DayOfWeek * 17 + 7), DetourBucket),
			GetTypeHash(NPCId));
		if ((DetourSeed % 100u) < DetourChancePct)
		{
			TArray<FString> DetourPool;
			if (!NearbyMarketOrWellId.IsEmpty()) DetourPool.Add(NearbyMarketOrWellId);
			if (!TavernDiningTableId.IsEmpty()) DetourPool.Add(TavernDiningTableId);
			if (!NearbyBonfireId.IsEmpty()) DetourPool.Add(NearbyBonfireId);
			if (!NearbyChairId.IsEmpty()) DetourPool.Add(NearbyChairId);
			if (!DetourPool.IsEmpty())
			{
				SpontaneousDetourTarget = DetourPool[(DetourSeed / 100u) % static_cast<uint32>(DetourPool.Num())];
			}
		}
	}

	if (bActiveRestLeisureNow)
	{
		const FString RestLeisureVenue = !TavernDiningTableId.IsEmpty()
			? TavernDiningTableId
			: (!NearbyBonfireId.IsEmpty() ? NearbyBonfireId : (!NearbyChairId.IsEmpty() ? NearbyChairId : NearbyMarketOrWellId));
		if (!RestLeisureVenue.IsEmpty())
		{
			EffectiveDiningId = RestLeisureVenue;
		}
		const FString CleanRestNote = WeeklyScheduleNote.StartsWith(TEXT("今日休工"))
			? WeeklyScheduleNote
			: FString::Printf(TEXT("今日休工休息日：%s"), *WeeklyScheduleNote);
		MealVenueGuidance = FString::Printf(
			TEXT("%s（优先前往休闲社交地点 %s 或找邻里闲聊放松，勿一直闷在工位干活）"),
			*CleanRestNote,
			!RestLeisureVenue.IsEmpty() ? *RestLeisureVenue : TEXT("NearbySocialVenue"));
	}

	// EGA v5 Seam 4: Replace rigid daytime work-hour peer blackout with explicit soft `CurrentDutyCostNote`
	// so villagers can still initiate genuine work-hour trade, contracts, help, or urgent peer talks!
	if (DailyPhase == EGA_DailyRhythmInternal::EPhase::EarlyMorning && Needs.Energy01 <= 0.35f)
	{
		NearbyPeerId.Reset();
	}
	const FString CurrentDutyCostNote = FEGA_ContextualEvidenceRetriever::BuildDutyCostNote(
		AgentComp,
		HourOfDay,
		bActiveRestLeisureNow);
	if (!CurrentDutyCostNote.IsEmpty())
	{
		MealVenueGuidance = MealVenueGuidance.IsEmpty()
			? CurrentDutyCostNote
			: FString::Printf(TEXT("%s | %s"), *MealVenueGuidance, *CurrentDutyCostNote);
	}

	FString UrgentNeed = TEXT("DailyRhythm");
	if (bNightSleepPhase)
	{
		UrgentNeed = TEXT("NightSleep");
	}
	else if (bActiveRestLeisureNow)
	{
		UrgentNeed = TEXT("RestDayLeisure");
	}
	else if (Needs.Hunger01 >= 0.65f)
	{
		UrgentNeed = TEXT("Hunger");
	}
	else if (Needs.Energy01 <= 0.30f || Needs.Fatigue01 >= 0.72f)
	{
		UrgentNeed = TEXT("Energy");
	}
	else if (Needs.Social01 <= 0.35f && !NearbyPeerId.IsEmpty())
	{
		UrgentNeed = TEXT("Social");
	}

	const FString PersonaSnippet = IsValid(AgentComp->CharacterCard)
		? FString::Printf(TEXT("%s: %s"), *AgentComp->CharacterCard->DisplayName.ToString(), *AgentComp->CharacterCard->CorePersona)
		: NPCId.ToString();

	FEGA_InferencePoolRequest PoolReq;
	PoolReq.RequestId = FGuid::NewGuid();
	PoolReq.NPCId = NPCId;
	PoolReq.SubjectKey = FName(TEXT("AutonomousWorld"));
	PoolReq.Priority = EEGA_InferencePriority::BackgroundConsolidation;
	PoolReq.TaskKind = EEGA_InferenceTaskKind::AutonomousPlan;
	PoolReq.bStream = false;
	PoolReq.MaxTokens = 384;
	PoolReq.SystemPrompt = FString::Printf(
		TEXT("AUTONOMOUS HUMAN DAILY LIFE PLANNER (Living Village). Persona: %s. ")
		TEXT("Plan 1~2 realistic embodied steps matching the real UDSC calendar/weekday, time-of-day rhythm, WeeklySchedule, MealVenueGuidance, role, and physiological needs. ")
		TEXT("Output strict FEGA_AutonomousPlanOutput JSON using ONLY the 6 core primitives: ")
		TEXT("MoveTo, UseSmartObject (action_arg: work/cook/sit/sleep/use/warm_up; set expected_duration=20 for work/cook, 15 for dining/sit), SetPostureOrEmote, TalkToNPC (action_arg: <=15字中文简短话题; FORBIDDEN if NearbyPeer is empty or during NightSleep!), ManipulateItem (action_arg: consume for food), ObserveOrWait (action_arg: wait). ")
		TEXT("CRITICAL: If IsRestDay=true (weekly day off), step away from PersonalWorkplace to relax at TavernTable/square/bonfire or chat with neighbors! ")
		TEXT("If SpontaneousDetour != none during work hours, take a brief natural break there before returning to work. ")
		TEXT("Otherwise during MorningWork/AfternoonWorkAndErrands, STAY at PersonalWorkplace; NEVER invent TalkToNPC when NearbyPeer is empty! ")
		TEXT("During MiddayLunch/EveningDinnerSocial, follow MealVenueGuidance. Keep current_motivation <=35字. At NightSleep (20:30-06:00), ALWAYS go home to PersonalBed and sleep!"),
		*PersonaSnippet);
	const bool bSuppressDailyRoutineGuidance = AgentComp->HasOpenAgentTasks();
	const FString RoutineGuidanceBlock = bSuppressDailyRoutineGuidance
		? FString()
		: FString::Printf(
			TEXT("\nPhaseGuidance=%s\nMealVenueGuidance=%s"),
			EGA_DailyRhythmInternal::DescribePhaseGuidance(DailyPhase),
			*MealVenueGuidance);
	PoolReq.UserPrompt = FString::Printf(
		TEXT("Trigger=%s\nCalendarDate=%s\nIsRestDay=%s\nWeeklySchedule=%s\nSpontaneousDetour=%s\nTimeWeather=%s\nDailyPhase=%s%s\nIsNight=%s\nNeeds=%s\nUrgentNeed=%s\nCurrentPosture=%s\nLocation=%s\nPersonalWorkplace=%s\nPersonalHomeTable=%s\nTavernTable=%s\nPersonalBed=%s\nNearbyDining=%s\nNearbyMarketOrWell=%s\nNearbyBonfire=%s\nNearbyPeer=%s\nNearbyBed=%s\nNearbyChair=%s\nNearbyFood=%s\nNearbyWork=%s"),
		*OptionalTriggerReason,
		*CalendarDateStr,
		bActiveRestLeisureNow ? TEXT("true") : TEXT("false"),
		*WeeklyScheduleNote,
		*SpontaneousDetourTarget,
		*TimeWeatherStr,
		EGA_DailyRhythmInternal::DescribePhaseName(DailyPhase),
		*RoutineGuidanceBlock,
		(bIsNight || bNightSleepPhase) ? TEXT("true") : TEXT("false"),
		*Needs.FormatNeedsCompact(),
		*UrgentNeed,
		*AgentComp->FormatCurrentPostureSummary(),
		*AgentComp->CurrentLocationTag.ToString(),
		*PersonalWorkId,
		*PersonalHomeTableId,
		*TavernDiningTableId,
		*PersonalBedId,
		*EffectiveDiningId,
		*NearbyMarketOrWellId,
		*NearbyBonfireId,
		*NearbyPeerId,
		*PersonalBedId,
		*NearbyChairId,
		*NearbyFoodId,
		*PersonalWorkId);

	if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
	{
		if (bActiveRestLeisureNow)
		{
			TelemetrySub->EmitGameplayEmergentEvent(
				NPCId,
				TEXT("rest_day_leisure"),
				TEXT("RestDayScheduleShift"),
				FName(*(!TavernDiningTableId.IsEmpty() ? TavernDiningTableId : EffectiveDiningId)),
				FString::Printf(TEXT("%s | %s"), *CalendarDateStr, *WeeklyScheduleNote));
		}
		else if (SpontaneousDetourTarget != TEXT("none"))
		{
			TelemetrySub->EmitGameplayEmergentEvent(
				NPCId,
				TEXT("spontaneous_detour"),
				TEXT("WorkdayBreakDetour"),
				FName(*SpontaneousDetourTarget),
				FString::Printf(TEXT("%s spontaneous workday break -> %s"), *NPCId.ToString(), *SpontaneousDetourTarget));
		}
		TMap<FString, FString> DecExtra;
		DecExtra.Add(TEXT("phase"), EGA_DailyRhythmInternal::DescribePhaseName(DailyPhase));
		DecExtra.Add(TEXT("calendar_date"), CalendarDateStr);
		DecExtra.Add(TEXT("is_rest_day"), bActiveRestLeisureNow ? TEXT("true") : TEXT("false"));
		DecExtra.Add(TEXT("spontaneous_detour"), SpontaneousDetourTarget);
		DecExtra.Add(TEXT("home_table"), PersonalHomeTableId);
		DecExtra.Add(TEXT("tavern_table"), TavernDiningTableId);
		DecExtra.Add(TEXT("workplace"), PersonalWorkId);
		DecExtra.Add(TEXT("bed"), PersonalBedId);
		DecExtra.Add(TEXT("nearby_peer"), NearbyPeerId);
		const bool bMealPhase = (DailyPhase == EGA_DailyRhythmInternal::EPhase::EarlyMorning
			|| DailyPhase == EGA_DailyRhythmInternal::EPhase::MiddayLunch
			|| DailyPhase == EGA_DailyRhythmInternal::EPhase::EveningDinnerSocial);
		const FString TargetHint = bNightSleepPhase
			? PersonalBedId
			: ((bMealPhase && !EffectiveDiningId.IsEmpty()) ? EffectiveDiningId : PersonalWorkId);
		TelemetrySub->EmitGameplayDecisionEvent(
			NPCId,
			TEXT("autonomous_reflection_prompt"),
			UrgentNeed,
			TargetHint,
			MealVenueGuidance,
			DecExtra);
	}

	InFlightReflectionNPCIds.Add(NPCId);
	const uint64 ExpectedGeneration = TimelineGeneration;
	const TWeakObjectPtr<UEGA_HarnessWorldSubsystem> WeakSelf(this);
	const TWeakObjectPtr<UEGA_AgentComponent> WeakAgent(AgentComp);
	const FString NeedsSummaryCopy = Needs.FormatNeedsCompact();
	const FString PhaseNameCopy = EGA_DailyRhythmInternal::DescribePhaseName(DailyPhase);

	auto FinalizeScheduledReflectionPlan = [WeakSelf, WeakAgent, ExpectedGeneration, NPCId, NeedsSummaryCopy, PhaseNameCopy](
		bool bPlanOk,
		const FEGA_AutonomousPlanOutput& PlanOut,
		bool bAlreadyEnqueuedByReAct)
	{
		UEGA_HarnessWorldSubsystem* Self = WeakSelf.Get();
		if (!IsValid(Self) || Self->TimelineGeneration != ExpectedGeneration) return;
		Self->InFlightReflectionNPCIds.Remove(NPCId);

		UEGA_AgentComponent* LiveAgent = WeakAgent.Get();
		if (!bPlanOk || !IsValid(LiveAgent) || !LiveAgent->HasAgentAuthority()) return;
		if (LiveAgent->IsInActiveDialogue() || Self->IsNPCInPeerDialogue(NPCId)) return;
		if (Self->IsNPCCombatLLMSuspended(NPCId, LiveAgent->GetOwner(), LiveAgent)) return;

		LiveAgent->ApplyAuthoritativeEmbodimentState(
			PlanOut.EmotionalShift,
			EEGA_MicroLeakEmotion::None,
			EEGA_GestureIntent::None,
			NAME_None);

		const FEGA_QueuedActionPlan CompiledPlan = CompileAutonomousPlanOutput(PlanOut);
		if (!bAlreadyEnqueuedByReAct)
		{
			LiveAgent->EnqueueActionPlan(CompiledPlan, /*bSendStateTreeEvent=*/true);
		}

		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(Self))
		{
			const FString FirstStepStr = !PlanOut.PlanSteps.IsEmpty()
				? FString::Printf(TEXT("%s(%s:%s)"), *PlanOut.PlanSteps[0].PrimitiveTool, *PlanOut.PlanSteps[0].TargetId, *PlanOut.PlanSteps[0].ActionArg)
				: TEXT("None");
			TelemetrySub->EmitAutonomousReflectionEvent(
				NPCId,
				PlanOut.CurrentMotivation,
				NeedsSummaryCopy,
				PlanOut.PlanSteps.Num(),
				FirstStepStr);

			const FString ChosenTool = !PlanOut.PlanSteps.IsEmpty() ? PlanOut.PlanSteps[0].PrimitiveTool : TEXT("Wait");
			const FString ChosenTarget = !PlanOut.PlanSteps.IsEmpty() ? PlanOut.PlanSteps[0].TargetId : TEXT("None");
			TMap<FString, FString> PlanExtra;
			PlanExtra.Add(TEXT("phase"), PhaseNameCopy);
			PlanExtra.Add(TEXT("compiled_steps"), FString::FromInt(CompiledPlan.Steps.Num()));
			PlanExtra.Add(TEXT("first_step"), FirstStepStr);
			TelemetrySub->EmitGameplayDecisionEvent(
				NPCId,
				TEXT("autonomous_plan_compiled"),
				ChosenTool,
				ChosenTarget,
				PlanOut.CurrentMotivation,
				PlanExtra);
		}
	};

	// Round 11 Cutover: route scheduled reflections through the Lightweight Autonomous ReAct Brain (`<=3` steps)
	// whenever Multi-Step ReAct & ToolsetRegistry are active (keeping rest-day/spontaneous-detour context & telemetry intact).
	if (Config.bEnableMultiStepReActEngine && IsValid(UEGA_ToolsetRegistrySubsystem::Get(this)))
	{
		const FGuid ReActLoopId = RunAutonomousReActDeliberation(
			AgentComp,
			FName(TEXT("ScheduledReflection")),
			PoolReq.UserPrompt,
			[FinalizeScheduledReflectionPlan](bool bOk, const FEGA_AutonomousPlanOutput& PlanOut, const TArray<FEGA_ReActTraceEntry>& /*Trace*/)
			{
				FinalizeScheduledReflectionPlan(bOk, PlanOut, /*bAlreadyEnqueuedByReAct=*/true);
			});
		if (!ReActLoopId.IsValid())
		{
			InFlightReflectionNPCIds.Remove(NPCId);
		}
		return ReActLoopId;
	}

	FEGA_InferencePoolCallbacks Callbacks;
	Callbacks.OnCompleted.BindLambda([FinalizeScheduledReflectionPlan](const FEGA_InferenceCompletionResult& Result)
	{
		FinalizeScheduledReflectionPlan(Result.bSuccess, Result.AutonomousPlanOutput, /*bAlreadyEnqueuedByReAct=*/false);
	});

	const FGuid SubmittedId = PoolSub->SubmitInferenceRequest(PoolReq, Callbacks);
	if (!SubmittedId.IsValid())
	{
		InFlightReflectionNPCIds.Remove(NPCId);
	}
	return SubmittedId;
}

int32 UEGA_HarnessWorldSubsystem::TickAutonomousWorldSimulation(float DeltaSeconds)
{
	if (!HasHarnessAuthority() || DeltaSeconds <= 0.0f) return 0;

	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine
		|| Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree
		|| !Config.bEnableAutonomousReflectionLoop)
	{
		return 0;
	}

	UWorld* World = GetWorld();
	if (!IsValid(World)) return 0;

	int32 DayIndex = 1;
	float HourOfDay = 10.0f;
	if (TimeWeatherPort.GetInterface())
	{
		const FEGA_TimeWeatherSnapshot TW = TimeWeatherPort.GetInterface()->GetTimeWeatherSnapshot();
		DayIndex = FMath::Max(1, TW.DayIndex);
		HourOfDay = TW.HourOfDay;
	}
	const EGA_DailyRhythmInternal::EPhase CurrentPhase = EGA_DailyRhythmInternal::ClassifyPhase(HourOfDay);
	const bool bNightSleepPhase = (CurrentPhase == EGA_DailyRhythmInternal::EPhase::NightSleep);
	const bool bMealWindow = (CurrentPhase == EGA_DailyRhythmInternal::EPhase::EarlyMorning
		|| CurrentPhase == EGA_DailyRhythmInternal::EPhase::MiddayLunch
		|| CurrentPhase == EGA_DailyRhythmInternal::EPhase::EveningDinnerSocial);

	const double NowSec = ResolveWorldTimeSeconds();
	const float BaseIntervalSec = FMath::Max(3.0f, Config.AutonomousReflectionRealSeconds);
	const float JitterMaxSec = FMath::Max(0.0f, Config.ReflectionStaggerJitterSeconds);

	int32 TriggeredReflections = 0;
	int32 NPCOrdinal = 0;
	bool bEmittedPhaseEventThisTick = false;

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor)) continue;
		UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>();
		if (!IsValid(AgentComp) || !AgentComp->HasAgentAuthority()) continue;

		const FName NPCId = AgentComp->ResolveEffectiveNPCId();
		if (NPCId.IsNone()) continue;
		if (IsValid(AgentComp->CharacterCard))
		{
			RegisterCharacterCardForNPC(NPCId, AgentComp->CharacterCard);
		}
		// Never tick physiological needs, phase resets, or autonomous LLM plans on dead or knocked-out NPCs.
		if (AgentComp->GetIncapacitationState() != EEGA_CombatIncapacitationState::Active) continue;

		// EGA v4 Layer 2 Zero-LLM Runtime Invariant Watcher (~1Hz per living NPC with open tasks):
		if (AgentComp->HasOpenAgentTasks())
		{
			const double CurrentSimTimeHours = static_cast<double>(FMath::Max(0, DayIndex - 1)) * 24.0 + static_cast<double>(HourOfDay);
			AgentComp->EvaluateTaskInvariants(CurrentSimTimeHours);
		}

		const EEGA_NPCPosture CurPosture = AgentComp->GetReplicatedPosture();
		const bool bIsSleeping = (CurPosture == EEGA_NPCPosture::Sleeping);

		// UDSC-paced human physiological drift: gradual enough that villagers work/socialize naturally
		// instead of hitting 100% starvation every 2.7 minutes and stampeding Bread_Loaf.
		const float HungerRate = bIsSleeping ? 0.0003f : (bMealWindow ? 0.0017f : 0.0010f);
		float EnergyRate = -0.0005f;
		float FatigueRate = +0.0005f;
		if (bIsSleeping)
		{
			EnergyRate = +0.0180f;
			FatigueRate = -0.0180f;
		}
		else if (CurPosture == EEGA_NPCPosture::Sitting)
		{
			EnergyRate = +0.0060f;
			FatigueRate = -0.0080f;
		}
		else if (CurPosture == EEGA_NPCPosture::Working)
		{
			EnergyRate = -0.0009f;
			FatigueRate = +0.0009f;
		}
		else if (bNightSleepPhase)
		{
			EnergyRate = -0.0014f;
			FatigueRate = +0.0014f;
		}
		const float SocialRate = bIsSleeping ? 0.0f : -0.0006f;

		AgentComp->AdjustVitalNeedsAuthoritative(
			HungerRate * DeltaSeconds,
			EnergyRate * DeltaSeconds,
			SocialRate * DeltaSeconds,
			FatigueRate * DeltaSeconds,
			0);

		const uint8 PhaseByte = static_cast<uint8>(CurrentPhase);
		uint8* PrevPhasePtr = LastDailyPhaseByNPC.Find(NPCId);
		bool bPhaseJustChanged = false;
		if (!PrevPhasePtr)
		{
			LastDailyPhaseByNPC.Add(NPCId, PhaseByte);
			if (!bEmittedPhaseEventThisTick)
			{
				bEmittedPhaseEventThisTick = true;
				if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
				{
					TelemetrySub->EmitGameplayPhaseEvent(
						DayIndex,
						HourOfDay,
						EGA_DailyRhythmInternal::DescribePhaseName(CurrentPhase),
						TEXT("InitialDailyPhaseObserved"));
				}
			}
		}
		else if (*PrevPhasePtr != PhaseByte)
		{
			const bool bWakingFromNight = (*PrevPhasePtr == static_cast<uint8>(EGA_DailyRhythmInternal::EPhase::NightSleep)) && !bNightSleepPhase;
			*PrevPhasePtr = PhaseByte;
			bPhaseJustChanged = true;

			if (!bEmittedPhaseEventThisTick)
			{
				bEmittedPhaseEventThisTick = true;
				if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
				{
					TelemetrySub->EmitGameplayPhaseEvent(
						DayIndex,
						HourOfDay,
						EGA_DailyRhythmInternal::DescribePhaseName(CurrentPhase),
						bWakingFromNight ? TEXT("DawnWakeTransition") : TEXT("UDSCDailyPhaseTransition"));
				}
			}

			if (bWakingFromNight && bIsSleeping && !AgentComp->IsInActiveDialogue())
			{
				AgentComp->ReleaseActiveSmartObjectClaim();
				AgentComp->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			}
		}

		double* NextReflectionPtr = NextReflectionWorldSecondsByNPC.Find(NPCId);
		if (!NextReflectionPtr)
		{
			// Stagger initial reflection across NPCs so they never spike on the same frame!
			const double InitialOffset = 2.0 + static_cast<double>(NPCOrdinal) * FMath::Max(1.5f, JitterMaxSec * 0.75f);
			NextReflectionWorldSecondsByNPC.Add(NPCId, NowSec + InitialOffset);
			++NPCOrdinal;
			continue;
		}
		if (bPhaseJustChanged)
		{
			// Immediately stagger a phase-transition reflection when UDSC enters a new time-of-day period (or after player TimeSkip/Sleep).
			const double PhaseTransitionTarget = NowSec + 0.6 + static_cast<double>(NPCOrdinal) * 0.45;
			if (*NextReflectionPtr > PhaseTransitionTarget) *NextReflectionPtr = PhaseTransitionTarget;
		}
		++NPCOrdinal;

		// Keep sleeping villagers peacefully asleep through the night instead of waking them every reflection tick!
		if (bNightSleepPhase && bIsSleeping)
		{
			*NextReflectionPtr = NowSec + static_cast<double>(BaseIntervalSec);
			continue;
		}

		if (NowSec < *NextReflectionPtr) continue;
		if (AgentComp->IsInActiveDialogue()
			|| IsNPCInPeerDialogue(NPCId)
			|| AgentComp->HasRunningHighPriorityActionPlan()
			|| (AgentComp->HasOpenAgentTasks() && (AgentComp->IsAwaitingDeliberation() || AgentComp->HasExecutableActionPlan() || InFlightAutonomousDeliberationNPCIds.Contains(NPCId))))
		{
			*NextReflectionPtr = NowSec + 4.0;
			continue;
		}
		// Do not prematurely cut short an in-progress work/dining SmartObject hold during the same daily phase!
		if (!bPhaseJustChanged && AgentComp->HasExecutableActionPlan())
		{
			*NextReflectionPtr = NowSec + 8.0;
			continue;
		}

		// Schedule next reflection with deterministic per-NPC stagger jitter.
		const float DeterministicJitter = JitterMaxSec > 0.0f
			? FMath::Fmod(static_cast<float>(GetTypeHash(NPCId) % 997) * 0.037f + static_cast<float>(NowSec), JitterMaxSec)
			: 0.0f;
		*NextReflectionPtr = NowSec + static_cast<double>(BaseIntervalSec + DeterministicJitter);

		const FString TriggerReason = bPhaseJustChanged
			? FString::Printf(TEXT("UDSCDailyPhaseTransition_%s"), EGA_DailyRhythmInternal::DescribePhaseName(CurrentPhase))
			: TEXT("ScheduledTownSimReflection");
		if (TriggerAutonomousReflectionForNPC(AgentComp, TriggerReason).IsValid())
		{
			++TriggeredReflections;
		}
	}

	// Also pump any event-driven bottom-up motivation ignitions through the budgeted LOD attention queue.
	TriggeredReflections += ProcessAutonomousAttentionQueue();

	// EGA v5.0.1 [P1-1]: Wire zero-LLM LOD2+ Symbolic Background Task Stepper into live world tick!
	const double NowSimHours = GetCurrentAuthoritativeSimTimeHours();
	float LOD2DeltaSimHours = 0.0f;
	if (LastLOD2SymbolicTickSimHours < 0.0)
	{
		LastLOD2SymbolicTickSimHours = NowSimHours;
		LOD2FallbackAccumSimHours += FMath::Max(0.0f, DeltaSeconds / 60.0f);
		LOD2DeltaSimHours = LOD2FallbackAccumSimHours;
	}
	else if (NowSimHours > LastLOD2SymbolicTickSimHours)
	{
		LOD2DeltaSimHours = static_cast<float>(NowSimHours - LastLOD2SymbolicTickSimHours);
	}
	else
	{
		// Accumulate across <=1s ticks when TimeWeatherPort is static/mocked so stepper reaches >= 0.05h reliably.
		LOD2FallbackAccumSimHours += FMath::Max(0.0f, DeltaSeconds / 60.0f);
		LOD2DeltaSimHours = LOD2FallbackAccumSimHours;
	}
	if (LOD2DeltaSimHours >= 0.05f)
	{
		TickLOD2SymbolicTaskStepper(LOD2DeltaSimHours);
		LastLOD2SymbolicTickSimHours = NowSimHours;
		LOD2FallbackAccumSimHours = 0.0f;
	}

	return TriggeredReflections;
}

bool UEGA_HarnessWorldSubsystem::IsNPCRestDayForCard(const UEGA_CharacterCardDataAsset* Card, int32 DayOfWeek)
{
	if (!IsValid(Card)) return false;
	return Card->IsRestDay(DayOfWeek);
}

bool UEGA_HarnessWorldSubsystem::IsNPCRestDay(FName NPCId, int32 DayOfWeek)
{
	if (NPCId.IsNone()) return false;
	const UEGA_CharacterCardDataAsset* Card = EGA_HarnessInternal::LookupCharacterCardStatic(NPCId);
	return IsNPCRestDayForCard(Card, DayOfWeek);
}

FString UEGA_HarnessWorldSubsystem::DescribeWeeklyScheduleNote(FName NPCId, int32 DayOfWeek, float HourOfDay)
{
	const int32 Dow = FMath::Clamp(DayOfWeek, 0, 6);
	const UEGA_CharacterCardDataAsset* Card = EGA_HarnessInternal::LookupCharacterCardStatic(NPCId);
	if (IsValid(Card))
	{
		if (Card->IsRestDay(Dow))
		{
			return !Card->WeeklyScheduleSummary.IsEmpty()
				? FString::Printf(TEXT("今日休工休息日：%s"), *Card->WeeklyScheduleSummary)
				: TEXT("今日每周休工休息日：暂别工位，前往休闲社交场所放松或与邻里交流");
		}
		if (!Card->WeeklyScheduleSummary.IsEmpty())
		{
			return Card->WeeklyScheduleSummary;
		}
	}
	return TEXT("普通工作日，按个人作息与实时需求行动");
}

void UEGA_HarnessWorldSubsystem::RegisterCharacterCardForNPC(FName NPCId, const UEGA_CharacterCardDataAsset* CharacterCard)
{
	if (NPCId.IsNone() || !IsValid(CharacterCard)) return;
	EGA_HarnessInternal::CacheCharacterCardStatic(NPCId, CharacterCard);

	if (FEGA_NPCSpatialState* SpatialState = RegisteredNPCSpatialStates.Find(NPCId))
	{
		SpatialState->CharacterCard = CharacterCard;
		if (CharacterCard->ArchetypeStyleTag.IsValid())
		{
			SpatialState->ArchetypeStyleTag = CharacterCard->ArchetypeStyleTag;
		}
	}
	if (FNPCContextRuntimeState* RuntimeState = NPCContextStates.Find(NPCId))
	{
		RuntimeState->LastKnownCharacterCard = CharacterCard;
	}
}

TArray<FEGA_AffordanceSearchCandidate> UEGA_HarnessWorldSubsystem::SearchWorldAffordances(const FEGA_AffordanceSearchQuery& Query) const
{
	TArray<FEGA_AffordanceSearchCandidate> Candidates;
	const UWorld* World = GetWorld();
	if (!IsValid(World)) return Candidates;

	const FString CleanKeyword = Query.KeywordFilter.TrimStartAndEnd();
	const int32 EffectiveMaxResults = FMath::Clamp(Query.MaxResults, 1, 32);
	const bool bEnforceFog = Query.bEnforceEpistemicFogOfWar && !Query.QueryingEntityId.IsNone();
	const UEGA_AgentComponent* QueryingAgent = bEnforceFog
		? EGA_HarnessInternal::FindAgentComponentByNPCId(const_cast<UWorld*>(World), Query.QueryingEntityId)
		: nullptr;
	const AActor* ObserverActor = IsValid(QueryingAgent) ? QueryingAgent->GetOwner() : nullptr;
	UEGA_MemorySubsystem* MemSubForSearch = ResolveMemorySubsystem();
	const double NowSimHours = GetCurrentAuthoritativeSimTimeHours();

	// Pre-collect awake living agents with Actor + LocationTag so witness counts enforce real sensory line-of-sight!
	struct FAwakeWitnessInfo
	{
		FName NPCId = NAME_None;
		const AActor* Actor = nullptr;
		FVector Location = FVector::ZeroVector;
		FGameplayTag LocationTag;
	};
	TArray<FAwakeWitnessInfo> AwakeLivingAgents;
	for (TActorIterator<AActor> AgentIt(const_cast<UWorld*>(World)); AgentIt; ++AgentIt)
	{
		const AActor* Actor = *AgentIt;
		if (!IsValid(Actor)) continue;
		const UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>();
		if (!IsValid(AgentComp)) continue;
		if (AgentComp->GetIncapacitationState() != EEGA_CombatIncapacitationState::Active) continue;
		if (AgentComp->ActiveStateTags.HasTag(EGA_Tags::State_PermanentlyDead)
			|| AgentComp->ActiveStateTags.HasTag(EGA_Tags::State_KnockedOut))
		{
			continue;
		}
		if (AgentComp->GetReplicatedPosture() == EEGA_NPCPosture::Sleeping) continue;
		FAwakeWitnessInfo Info;
		Info.NPCId = AgentComp->ResolveEffectiveNPCId();
		Info.Actor = Actor;
		Info.Location = Actor->GetActorLocation();
		Info.LocationTag = AgentComp->CurrentLocationTag;
		AwakeLivingAgents.Add(MoveTemp(Info));
	}

	struct FRankedCandidate
	{
		FEGA_AffordanceSearchCandidate Candidate;
		int32 RelevanceScore = 0;
	};
	TArray<FRankedCandidate> Ranked;

	const double WitnessRadiusSq = FMath::Square(1200.0);
	for (TActorIterator<AActor> It(const_cast<UWorld*>(World)); It; ++It)
	{
		const AActor* Actor = *It;
		if (!IsValid(Actor)) continue;
		const UEGA_SmartObjectAffordanceComponent* SOComp = Actor->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
		if (!IsValid(SOComp)) continue;

		const FName ObjId = SOComp->GetInteractablePortId();
		if (ObjId.IsNone()) continue;

		const FVector ActorLoc = Actor->GetActorLocation();
		const float DistCm = FVector::Dist(Query.OriginLocation, ActorLoc);
		if (Query.MaxDistanceCm > 0.0f && DistCm > Query.MaxDistanceCm) continue;

		if (!Query.bIncludeOwned
			&& SOComp->OwnershipNorm != EEGA_OwnershipNorm::PublicFree
			&& SOComp->OwnerEntityId != Query.QueryingEntityId)
		{
			continue;
		}

		int32 Relevance = 0;
		if (Query.GoalTag.IsValid())
		{
			bool bMatchesGoal = SOComp->SatisfiesNeedTags.HasTag(Query.GoalTag)
				|| SOComp->InteractableTag.MatchesTag(Query.GoalTag)
				|| SOComp->StationLocationTag.MatchesTag(Query.GoalTag);
			if (!bMatchesGoal)
			{
				const FString GoalToken = Query.GoalTag.ToString();
				for (const FEGA_AffordanceVerbSpec& VerbSpec : SOComp->SemanticVerbs)
				{
					if (VerbSpec.OutcomeSummary.Contains(GoalToken, ESearchCase::IgnoreCase))
					{
						bMatchesGoal = true;
						break;
					}
				}
			}
			if (!bMatchesGoal) continue;
			Relevance += SOComp->SatisfiesNeedTags.HasTag(Query.GoalTag) ? 200 : 100;
		}

		const FString DisplayStr = !SOComp->DisplayName.IsEmpty() ? SOComp->DisplayName.ToString() : ObjId.ToString();
		if (!CleanKeyword.IsEmpty())
		{
			bool bMatchesKeyword = ObjId.ToString().Contains(CleanKeyword, ESearchCase::IgnoreCase)
				|| DisplayStr.Contains(CleanKeyword, ESearchCase::IgnoreCase)
				|| SOComp->InteractableTag.ToString().Contains(CleanKeyword, ESearchCase::IgnoreCase)
				|| SOComp->SatisfiesNeedTags.ToStringSimple().Contains(CleanKeyword, ESearchCase::IgnoreCase);
			if (!bMatchesKeyword)
			{
				for (const FName& ActionName : SOComp->SupportedActions)
				{
					if (ActionName.ToString().Contains(CleanKeyword, ESearchCase::IgnoreCase))
					{
						bMatchesKeyword = true;
						break;
					}
				}
			}
			if (!bMatchesKeyword)
			{
				for (const FEGA_AffordanceVerbSpec& VerbSpec : SOComp->SemanticVerbs)
				{
					if (VerbSpec.VerbName.ToString().Contains(CleanKeyword, ESearchCase::IgnoreCase)
						|| VerbSpec.OutcomeSummary.Contains(CleanKeyword, ESearchCase::IgnoreCase))
					{
						bMatchesKeyword = true;
						break;
					}
				}
			}
			if (!bMatchesKeyword) continue;
			Relevance += 150;
		}

		const bool bInSight = !bEnforceFog
			|| IsTargetWithinSensorySight(ObserverActor, Query.QueryingEntityId, Actor, ActorLoc, SOComp->StationLocationTag);

		int32 WitnessCount = -1;
		bool bOccupied = false;
		int32 ExposedStock = -1;
		if (bInSight)
		{
			WitnessCount = 0;
			for (const FAwakeWitnessInfo& Witness : AwakeLivingAgents)
			{
				if (!Query.QueryingEntityId.IsNone() && Witness.NPCId == Query.QueryingEntityId) continue;
				if (FVector::DistSquared(ActorLoc, Witness.Location) > WitnessRadiusSq) continue;
				// EGA v5.0.2 [P1-4]: Gate each potential eyewitness with real line-of-sight (both witness->prop AND observer->witness when Fog is active)
				// so NPCs behind closed walls never count as eyewitnesses or flip `only_unattended`!
				if (bEnforceFog)
				{
					if (!IsTargetWithinSensorySight(Witness.Actor, Witness.NPCId, Actor, ActorLoc, SOComp->StationLocationTag)) continue;
					if (IsValid(ObserverActor)
						&& !IsTargetWithinSensorySight(ObserverActor, Query.QueryingEntityId, Witness.Actor, Witness.Location, Witness.LocationTag))
					{
						continue;
					}
				}
				++WitnessCount;
			}

			bOccupied = IsValid(SOComp->GetCurrentOccupantActor());
			if (Query.bOnlyUnattended && (WitnessCount > 0 || bOccupied)) continue;
			ExposedStock = SOComp->GetTrackedStockCount();
		}

		FEGA_AffordanceSearchCandidate Cand;
		Cand.ObjectId = ObjId;
		Cand.DisplayName = DisplayStr;
		Cand.Location = ActorLoc;
		Cand.DistanceCm = DistCm;
		Cand.OwnershipNorm = SOComp->OwnershipNorm;
		Cand.OwnerEntityId = SOComp->OwnerEntityId;
		Cand.bWithinSensorySight = bInSight;
		Cand.TrackedStock = ExposedStock;
		Cand.NearbyAwakeWitnessCount = WitnessCount;
		Cand.bIsCurrentlyOccupied = bOccupied;

		if (bInSight)
		{
			const FString LiveStateText = SOComp->IsShopPermanentlyClosed()
				? TEXT("closed_permanently")
				: FString::Printf(
					TEXT("stock=%d,occ=%d,wit=%d"),
					ExposedStock,
					bOccupied ? 1 : 0,
					WitnessCount);
			Cand.ObservedStateSummary = LiveStateText;
			Cand.LastObservedSimHours = NowSimHours;
			Cand.ObservationSourceEntityId = Query.QueryingEntityId;
			Cand.ObservationConfidence01 = 1.0f;

			if (bEnforceFog && IsValid(MemSubForSearch))
			{
				FEGA_PerceivedWorldFact DirectFact;
				DirectFact.ObserverNPCId = Query.QueryingEntityId;
				DirectFact.SubjectId = ObjId;
				DirectFact.FactKey = FName(TEXT("affordance_state"));
				DirectFact.SourceEntityId = Query.QueryingEntityId;
				DirectFact.ObservedValue = LiveStateText;
				DirectFact.ObservedSimHours = NowSimHours;
				DirectFact.Confidence01 = 1.0f;
				DirectFact.LastKnownLocation = ActorLoc;
				DirectFact.bHasLastKnownLocation = true;
				MemSubForSearch->RecordPerceivedWorldFact(Query.QueryingEntityId, DirectFact);
			}
		}
		else
		{
			FEGA_PerceivedWorldFact CachedFact;
			if (IsValid(MemSubForSearch)
				&& MemSubForSearch->FindPerceivedWorldFact(Query.QueryingEntityId, ObjId, FName(TEXT("affordance_state")), CachedFact))
			{
				Cand.ObservedStateSummary = CachedFact.ObservedValue;
				Cand.LastObservedSimHours = CachedFact.ObservedSimHours;
				Cand.ObservationSourceEntityId = CachedFact.SourceEntityId;
				Cand.ObservationConfidence01 = CachedFact.Confidence01;
			}
			else
			{
				Cand.ObservedStateSummary = TEXT("unknown_until_visited_or_asked");
				Cand.LastObservedSimHours = -1.0;
				Cand.ObservationSourceEntityId = NAME_None;
				Cand.ObservationConfidence01 = 0.0f;
			}
		}
		Cand.SupportedActions = SOComp->SupportedActions;
		if (Cand.SupportedActions.IsEmpty())
		{
			for (const FEGA_AffordanceVerbSpec& VerbSpec : SOComp->SemanticVerbs)
			{
				if (!VerbSpec.VerbName.IsNone()) Cand.SupportedActions.AddUnique(VerbSpec.VerbName);
			}
		}

		TArray<FString> SummaryParts;
		if (!SOComp->SatisfiesNeedTags.IsEmpty()) SummaryParts.Add(FString::Printf(TEXT("Needs=[%s]"), *SOComp->SatisfiesNeedTags.ToStringSimple()));
		if (!SOComp->OwnerEntityId.IsNone()) SummaryParts.Add(FString::Printf(TEXT("Owner=%s"), *SOComp->OwnerEntityId.ToString()));
		for (const FEGA_AffordanceVerbSpec& VerbSpec : SOComp->SemanticVerbs)
		{
			if (VerbSpec.VerbName.IsNone()) continue;
			SummaryParts.Add(FString::Printf(
				TEXT("%s:%s%s"),
				*VerbSpec.VerbName.ToString(),
				*VerbSpec.OutcomeSummary,
				VerbSpec.bCountsAsCrimeIfNonOwner ? TEXT("[CrimeIfNonOwner]") : TEXT("")));
		}
		Cand.SemanticSummary = FString::Join(SummaryParts, TEXT(" | "));

		FRankedCandidate Entry;
		Entry.Candidate = MoveTemp(Cand);
		Entry.RelevanceScore = Relevance;
		Ranked.Add(MoveTemp(Entry));
	}

	Ranked.StableSort([](const FRankedCandidate& A, const FRankedCandidate& B)
	{
		if (A.RelevanceScore != B.RelevanceScore) return A.RelevanceScore > B.RelevanceScore;
		return A.Candidate.DistanceCm < B.Candidate.DistanceCm;
	});

	const int32 FinalCount = FMath::Min(EffectiveMaxResults, Ranked.Num());
	Candidates.Reserve(FinalCount);
	for (int32 Idx = 0; Idx < FinalCount; ++Idx)
	{
		Candidates.Add(MoveTemp(Ranked[Idx].Candidate));
	}
	return Candidates;
}

bool UEGA_HarnessWorldSubsystem::NotifyMotivationIgnition(
	FName NPCId,
	FName TriggerCategory,
	const FString& TriggerDetail,
	float Urgency01)
{
	if (!HasHarnessAuthority() || NPCId.IsNone()) return false;

	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine
		|| Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree)
	{
		return false;
	}

	UEGA_AgentComponent* AgentComp = EGA_HarnessInternal::FindAgentComponentByNPCId(GetWorld(), NPCId);
	if (IsValid(AgentComp))
	{
		if (AgentComp->GetIncapacitationState() != EEGA_CombatIncapacitationState::Active) return false;
		if (IsNPCCombatLLMSuspended(NPCId, AgentComp->GetOwner(), AgentComp)) return false;
	}
	else if (IsNPCCombatLLMSuspended(NPCId))
	{
		return false;
	}

	const float ClampedUrgency = FMath::Clamp(Urgency01, 0.0f, 1.0f);
	const double NowSec = ResolveWorldTimeSeconds();
	const double CooldownSec = static_cast<double>(FMath::Max(0.0f, Config.AutonomousDeliberationCooldownSeconds));

	if (ClampedUrgency < 0.90f && CooldownSec > 0.0)
	{
		if (const double* LastSecPtr = LastAutonomousDeliberationWorldSecondsByNPC.Find(NPCId))
		{
			if ((NowSec - *LastSecPtr) < CooldownSec) return false;
		}
	}

	// EGA v5 Seam 4: Preserve concurrent sensory/social observations in a bounded per-NPC queue (cap 6/NPC)
	// so lower-priority observations are NEVER silently overwritten before the next ReAct deliberation!
	if (!TriggerDetail.IsEmpty() && TriggerCategory != FName(TEXT("ScheduledReflection")))
	{
		FEGA_PendingObservationEntry ObsEntry;
		ObsEntry.SourceEventTag = TriggerCategory;
		ObsEntry.SubjectEntityId = NAME_None;
		ObsEntry.Summary = TriggerDetail.Left(120);
		ObsEntry.Urgency01 = ClampedUrgency;
		ObsEntry.ObservedSimHours = GetCurrentAuthoritativeSimTimeHours();
		ObsEntry.EnqueuedWorldSeconds = NowSec;
		EnqueuePendingObservation(NPCId, ObsEntry);
	}

	for (FEGA_MotivationIgnitionEntry& Existing : PendingMotivationIgnitions)
	{
		if (Existing.NPCId != NPCId) continue;
		if (ClampedUrgency >= Existing.Urgency01)
		{
			Existing.Urgency01 = ClampedUrgency;
			Existing.TriggerCategory = TriggerCategory;
			Existing.TriggerDetail = TriggerDetail;
		}
		return true;
	}

	FEGA_MotivationIgnitionEntry NewEntry;
	NewEntry.NPCId = NPCId;
	NewEntry.TriggerCategory = TriggerCategory;
	NewEntry.TriggerDetail = TriggerDetail;
	NewEntry.Urgency01 = ClampedUrgency;
	NewEntry.EnqueuedWorldSeconds = NowSec;

	if (PendingMotivationIgnitions.Num() >= 64)
	{
		int32 LowestIdx = 0;
		for (int32 Idx = 1; Idx < PendingMotivationIgnitions.Num(); ++Idx)
		{
			if (PendingMotivationIgnitions[Idx].Urgency01 < PendingMotivationIgnitions[LowestIdx].Urgency01)
			{
				LowestIdx = Idx;
			}
		}
		if (ClampedUrgency <= PendingMotivationIgnitions[LowestIdx].Urgency01) return false;
		PendingMotivationIgnitions[LowestIdx] = MoveTemp(NewEntry);
	}
	else
	{
		PendingMotivationIgnitions.Add(MoveTemp(NewEntry));
	}
	return true;
}

int32 UEGA_HarnessWorldSubsystem::ProcessAutonomousAttentionQueue(int32 MaxDispatchOverride)
{
	if (!HasHarnessAuthority() || PendingMotivationIgnitions.IsEmpty()) return 0;

	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine
		|| Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree
		|| !Config.bEnableMultiStepReActEngine)
	{
		return 0;
	}

	const int32 MaxConcurrent = (MaxDispatchOverride > 0)
		? MaxDispatchOverride
		: FMath::Clamp(Config.MaxConcurrentAutonomousDeliberations, 1, 8);
	if (InFlightAutonomousDeliberationNPCIds.Num() >= MaxConcurrent) return 0;

	PendingMotivationIgnitions.StableSort([](const FEGA_MotivationIgnitionEntry& A, const FEGA_MotivationIgnitionEntry& B)
	{
		if (!FMath::IsNearlyEqual(A.Urgency01, B.Urgency01, 0.001f)) return A.Urgency01 > B.Urgency01;
		return A.EnqueuedWorldSeconds < B.EnqueuedWorldSeconds;
	});

	int32 DispatchedCount = 0;
	for (int32 Idx = 0; Idx < PendingMotivationIgnitions.Num();)
	{
		if (InFlightAutonomousDeliberationNPCIds.Num() >= MaxConcurrent) break;

		const FEGA_MotivationIgnitionEntry Entry = PendingMotivationIgnitions[Idx];
		if (InFlightAutonomousDeliberationNPCIds.Contains(Entry.NPCId))
		{
			++Idx;
			continue;
		}

		// Budgeted LOD gate: skip LOD2/LOD3 background NPCs unless urgency >= 0.90 (critical emergency)
		if (const FEGA_NPCSpatialState* Spatial = RegisteredNPCSpatialStates.Find(Entry.NPCId))
		{
			if (Spatial->AssignedLOD >= EEGA_CognitiveLOD::LOD2_SymbolicBackground && Entry.Urgency01 < 0.90f)
			{
				++Idx;
				continue;
			}
		}

		UEGA_AgentComponent* AgentComp = EGA_HarnessInternal::FindAgentComponentByNPCId(GetWorld(), Entry.NPCId);
		if (!IsValid(AgentComp)
			|| AgentComp->GetIncapacitationState() != EEGA_CombatIncapacitationState::Active
			|| IsNPCCombatLLMSuspended(Entry.NPCId, AgentComp->GetOwner(), AgentComp))
		{
			PendingMotivationIgnitions.RemoveAt(Idx);
			continue;
		}
		if (AgentComp->IsInActiveDialogue() || IsNPCInPeerDialogue(Entry.NPCId))
		{
			++Idx;
			continue;
		}

		PendingMotivationIgnitions.RemoveAt(Idx);
		if (RunAutonomousReActDeliberation(AgentComp, Entry.TriggerCategory, Entry.TriggerDetail).IsValid())
		{
			++DispatchedCount;
		}
	}

	return DispatchedCount;
}

FGuid UEGA_HarnessWorldSubsystem::RunAutonomousReActDeliberation(
	UEGA_AgentComponent* AgentComp,
	FName TriggerCategory,
	const FString& TriggerDetail,
	TFunction<void(bool, const FEGA_AutonomousPlanOutput&, const TArray<FEGA_ReActTraceEntry>&)> OnCompleted)
{
	if (!HasHarnessAuthority() || !IsValid(AgentComp)) return FGuid();

	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine
		|| Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree
		|| !Config.bEnableMultiStepReActEngine)
	{
		return FGuid();
	}

	UEGA_InferencePoolSubsystem* PoolSub = ResolveInferencePoolSubsystem();
	UEGA_ToolsetRegistrySubsystem* ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(this);
	if (!IsValid(PoolSub) || !IsValid(ToolsetReg)) return FGuid();

	const FName NPCId = AgentComp->ResolveEffectiveNPCId();
	if (NPCId.IsNone() || InFlightAutonomousDeliberationNPCIds.Contains(NPCId)) return FGuid();
	if (AgentComp->GetIncapacitationState() != EEGA_CombatIncapacitationState::Active) return FGuid();
	if (IsNPCCombatLLMSuspended(NPCId, AgentComp->GetOwner(), AgentComp)) return FGuid();

	const UEGA_CharacterCardDataAsset* LiveCard = ResolveRegisteredCharacterCard(NPCId, AgentComp->CharacterCard);
	if (IsValid(LiveCard))
	{
		RegisterCharacterCardForNPC(NPCId, LiveCard);
	}

	// EGA v5.0.1 [P1-1]: Zero-LLM pre-deliberation fast-path via distilled FEGA_LearnedRoutine!
	// Only fires when the agent has no open task, holds a matching verified routine for TriggerCategory,
	// and all live station/target preconditions succeed; otherwise falls straight through to Autonomous ReAct.
	if (!AgentComp->HasOpenAgentTasks()
		&& !AgentComp->GetLearnedRoutines().IsEmpty()
		&& !TriggerCategory.IsNone()
		&& TriggerCategory != FName(TEXT("PlayerKnockedOut"))
		&& TriggerCategory != FName(TEXT("NoticeBoardUpdated")))
	{
		FString ReplayedTaskId;
		FString FallbackReason;
		if (AgentComp->TryReplayLearnedRoutineZeroLLM(TriggerCategory, NAME_None, ReplayedTaskId, FallbackReason))
		{
			if (TriggerCategory != FName(TEXT("ScheduledReflection")))
			{
				LastAutonomousDeliberationWorldSecondsByNPC.Add(NPCId, ResolveWorldTimeSeconds());
			}
			FEGA_AutonomousPlanOutput ZeroLLMPlanOut;
			ZeroLLMPlanOut.CurrentMotivation = FString::Printf(TEXT("ZeroLLM_Routine:%s"), *ReplayedTaskId);
			TArray<FEGA_ReActTraceEntry> EmptyTrace;
			if (OnCompleted) OnCompleted(true, ZeroLLMPlanOut, EmptyTrace);
			return FGuid::NewGuid();
		}
	}

	const FGuid LoopId = FGuid::NewGuid();
	InFlightAutonomousDeliberationNPCIds.Add(NPCId);
	AgentComp->SetAwaitingDeliberation(true, FString::Printf(TEXT("AutonomousReAct:%s"), *TriggerCategory.ToString()));
	// Only enforce the bottom-up deliberation cooldown for event-driven ignitions, never for routine scheduled reflections.
	if (TriggerCategory != FName(TEXT("ScheduledReflection")))
	{
		LastAutonomousDeliberationWorldSecondsByNPC.Add(NPCId, ResolveWorldTimeSeconds());
	}

	struct FAutonomousReActState
	{
		FGuid LoopId;
		FName NPCId = NAME_None;
		TWeakObjectPtr<UEGA_AgentComponent> WeakAgent;
		FName TriggerCategory = NAME_None;
		FString TriggerDetail;
		FString PersonaSummary;
		FString TimeWeatherStr;
		int32 MaxSteps = 3;
		FEGA_ToolCallContext ToolCtx;
		TSet<FName> ExpandedToolsets;
		TArray<FString> ScratchpadLines;
		TArray<FEGA_ReActTraceEntry> Trace;
		FEGA_AutonomousPlanOutput CommittedFallbackPlan;
		TFunction<void(bool, const FEGA_AutonomousPlanOutput&, const TArray<FEGA_ReActTraceEntry>&)> OnCompleted;
	};

	TSharedRef<FAutonomousReActState> State = MakeShared<FAutonomousReActState>();
	State->LoopId = LoopId;
	State->NPCId = NPCId;
	State->WeakAgent = AgentComp;
	State->TriggerCategory = TriggerCategory;
	State->TriggerDetail = TriggerDetail;
	const bool bHasOpenTask = AgentComp->HasOpenAgentTasks();
	// EGA v5.0.2 [P2-1]: Respect Config.MaxAutonomousReActSteps directly (never force 5 when config is explicitly 1 or 2).
	const int32 ConfiguredAutonomousSteps = FMath::Clamp(Config.MaxAutonomousReActSteps, 1, 5);
	State->MaxSteps = (bHasOpenTask && ConfiguredAutonomousSteps >= 3)
		? FMath::Min(5, ConfiguredAutonomousSteps + 1)
		: ConfiguredAutonomousSteps;
	State->OnCompleted = MoveTemp(OnCompleted);

	bool bOpenTaskNeedsSocial = false;
	if (bHasOpenTask)
	{
		const FString TaskText = AgentComp->FormatCompactActiveTasksPrompt(350);
		bOpenTaskNeedsSocial = TaskText.Contains(TEXT("账")) || TaskText.Contains(TEXT("欠"))
			|| TaskText.Contains(TEXT("还")) || TaskText.Contains(TEXT("债"))
			|| TaskText.Contains(TEXT("聊")) || TaskText.Contains(TEXT("谈"))
			|| TaskText.Contains(TEXT("debt"), ESearchCase::IgnoreCase)
			|| TaskText.Contains(TEXT("repay"), ESearchCase::IgnoreCase)
			|| TaskText.Contains(TEXT("tab"), ESearchCase::IgnoreCase)
			|| TaskText.Contains(TEXT("social"), ESearchCase::IgnoreCase);
	}

	if (IsValid(LiveCard))
	{
		State->PersonaSummary = FString::Printf(
			TEXT("%s: %s | %s"),
			*LiveCard->DisplayName.ToString(),
			*LiveCard->CorePersona,
			*LiveCard->DriveProfile.FormatCompact());
		State->ToolCtx.CallerKnowledgeTags = LiveCard->KnowledgePermissionTags;
	}
	else
	{
		State->PersonaSummary = NPCId.ToString();
	}

	State->TimeWeatherStr = TimeWeatherPort.GetInterface()
		? TimeWeatherPort.GetInterface()->FormatTimeWeatherCompact()
		: TEXT("Unspecified");

	State->ToolCtx.World = GetWorld();
	State->ToolCtx.CallerNPCId = NPCId;
	State->ToolCtx.CallerActor = AgentComp->GetOwner();
	State->ToolCtx.BrainMode = EEGA_BrainMode::Autonomous;
	State->ToolCtx.ActiveConversationId = LoopId;
	State->ToolCtx.CallerStateTags = AgentComp->ActiveStateTags;

	State->ExpandedToolsets.Add(FName(TEXT("CoreDiscovery")));
	if (!bHasOpenTask || bOpenTaskNeedsSocial)
	{
		State->ExpandedToolsets.Add(FName(TEXT("SocialAndMemory")));
	}
	State->ExpandedToolsets.Add(FName(TEXT("WorldAndStealth")));
	State->ExpandedToolsets.Add(FName(TEXT("TaskAndBody")));
	if (bHasOpenTask || TriggerCategory == FName(TEXT("PlayerKnockedOut")))
	{
		State->ExpandedToolsets.Add(FName(TEXT("Inventory")));
		if (State->ToolCtx.CallerKnowledgeTags.HasTag(EGA_Tags::Knowledge_TownGuard))
		{
			State->ExpandedToolsets.Add(FName(TEXT("Profession_LawEnforcement")));
		}
	}
	if (TriggerCategory == FName(TEXT("NoticeBoardUpdated")))
	{
		State->ExpandedToolsets.Add(FName(TEXT("SDQ")));
	}

	const TWeakObjectPtr<UEGA_HarnessWorldSubsystem> WeakSelf(this);
	TSharedRef<TFunction<void(int32)>> DispatchStepRef = MakeShared<TFunction<void(int32)>>();

	*DispatchStepRef = [WeakSelf, State, DispatchStepRef](int32 StepIndex)
	{
		UEGA_HarnessWorldSubsystem* Self = WeakSelf.Get();
		if (!IsValid(Self))
		{
			if (UEGA_AgentComponent* LiveAgent = State->WeakAgent.Get(); IsValid(LiveAgent)) LiveAgent->SetAwaitingDeliberation(false);
			*DispatchStepRef = nullptr;
			return;
		}

		UEGA_InferencePoolSubsystem* LivePool = Self->ResolveInferencePoolSubsystem();
		UEGA_ToolsetRegistrySubsystem* LiveReg = UEGA_ToolsetRegistrySubsystem::Get(Self);
		if (!IsValid(LivePool) || !IsValid(LiveReg))
		{
			Self->InFlightAutonomousDeliberationNPCIds.Remove(State->NPCId);
			if (UEGA_AgentComponent* LiveAgent = State->WeakAgent.Get(); IsValid(LiveAgent)) LiveAgent->SetAwaitingDeliberation(false);
			if (State->OnCompleted) State->OnCompleted(false, FEGA_AutonomousPlanOutput(), State->Trace);
			*DispatchStepRef = nullptr;
			return;
		}

		const FString ToolsetManifest = LiveReg->BuildToolsetManifestForContext(State->ToolCtx, State->ExpandedToolsets);
		const bool bIsFinalAllowedStep = (StepIndex >= State->MaxSteps);

		FEGA_InferencePoolRequest PoolReq;
		PoolReq.RequestId = FGuid::NewGuid();
		PoolReq.NPCId = State->NPCId;
		PoolReq.SubjectKey = FName(TEXT("AutonomousReAct"));
		const bool bHasUrgentOpenTask = State->WeakAgent.IsValid() && State->WeakAgent->HasOpenAgentTasks();
		PoolReq.Priority = bHasUrgentOpenTask
			? EEGA_InferencePriority::LOD1_DirectorBystander
			: EEGA_InferencePriority::BackgroundConsolidation;
		PoolReq.TaskKind = EEGA_InferenceTaskKind::ReActStep;
		PoolReq.bStream = false;
		PoolReq.MaxTokens = 448;
		PoolReq.JsonSchemaOverride = FEGA_SchemaCompiler::CompileSlimReActStepJsonSchema(
			FEGA_AutonomousPlanOutput::StaticStruct(),
			TEXT("final_autonomous_plan"),
			TEXT("EGA_ReActAutonomousStep"),
			!bIsFinalAllowedStep);
		PoolReq.SystemPrompt = FString::Printf(
			TEXT("AUTONOMOUS REACT DELIBERATION BRAIN (REACT_STEP_PROTOCOL | BrainMode=Autonomous). Persona: %s. ")
			TEXT("Zero dialogue prose. Inspect true world/self/social state via Read tools before deciding, then output an embodied plan. ")
			TEXT("Use ReportToEntity(target_id=\"Player_Local\", action_arg=\"<=35字简短汇报\") to walk to and proactively report task outcomes/shortfalls to the Player. ")
			TEXT("Protocol: %s"),
			*State->PersonaSummary,
			bIsFinalAllowedStep
				? TEXT("FINAL STEP: Output strict JSON {\"step_type\":\"final\",\"thought\":\"<=30字\",\"final_autonomous_plan\":{\"current_motivation\":\"<=35字\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"UseSmartObject|MoveTo|TalkToNPC|ReportToEntity|FollowEntity|ManipulateItem|ObserveOrWait\",\"target_id\":\"...\",\"action_arg\":\"...\",\"gait\":\"walk\",\"expected_duration\":6.0}]}}.")
				: TEXT("Output strict JSON with either {\"step_type\":\"tool_calls\",\"thought\":\"<=30字\",\"calls\":[{\"tool\":\"...\",\"args_json\":\"{...}\"}]} OR {\"step_type\":\"final\",\"thought\":\"<=30字\",\"final_autonomous_plan\":{...}}."));

		TArray<FString> UserLines;
		FString EffectiveTriggerDetail = State->TriggerDetail;
		if (const UEGA_AgentComponent* PromptAgent = State->WeakAgent.Get();
			IsValid(PromptAgent) && PromptAgent->HasOpenAgentTasks())
		{
			UserLines.Add(TEXT("[ActiveTasks (HIGHEST PRIORITY — execute next stage, replan if Blocked, or report outcome; do NOT silently abandon)]:"));
			UserLines.Add(PromptAgent->FormatCompactActiveTasksPrompt(350));

			// EGA v4.1.1: strip contradictory daily-rhythm PhaseGuidance/MealVenueGuidance lines when an active AgentTask exists.
			if (EffectiveTriggerDetail.Contains(TEXT("PhaseGuidance="), ESearchCase::IgnoreCase)
				|| EffectiveTriggerDetail.Contains(TEXT("MealVenueGuidance="), ESearchCase::IgnoreCase))
			{
				TArray<FString> DetailLines;
				EffectiveTriggerDetail.ParseIntoArrayLines(DetailLines, /*bCullEmpty=*/false);
				DetailLines.RemoveAll([](const FString& Line)
				{
					const FString Trimmed = Line.TrimStart();
					return Trimmed.StartsWith(TEXT("PhaseGuidance="), ESearchCase::IgnoreCase)
						|| Trimmed.StartsWith(TEXT("MealVenueGuidance="), ESearchCase::IgnoreCase);
				});
				EffectiveTriggerDetail = FString::Join(DetailLines, TEXT("\n"));
			}
		}
		UserLines.Add(FString::Printf(TEXT("BrainMode=Autonomous | Step=%d/%d | TimeWeather=%s"), StepIndex, State->MaxSteps, *State->TimeWeatherStr));
		UserLines.Add(FString::Printf(TEXT("TriggerCategory=%s | TriggerDetail=%s"), *State->TriggerCategory.ToString(), *EffectiveTriggerDetail));

		// EGA v5 Two-Brain Unification: inject bounded epistemic ledger, pending proposals, queued observations, and idle aspiration spark!
		if (StepIndex == 1)
		{
			const FEGA_ContextualEvidencePacket AutoEvidence = FEGA_ContextualEvidenceRetriever::BuildEvidencePacket(
				Self,
				State->NPCId,
				NAME_None,
				EffectiveTriggerDetail,
				FEGA_ContextualEvidenceRetriever::DefaultMaxEpistemicProposalBudgetChars);
			if (!AutoEvidence.PendingProposalsSummary.IsEmpty())
			{
				UserLines.Add(FString::Printf(TEXT("[PendingProposals]: %s"), *AutoEvidence.PendingProposalsSummary));
			}
			if (!AutoEvidence.ObservedWorldSummary.IsEmpty())
			{
				UserLines.Add(FString::Printf(TEXT("[ObservedWorld]: %s"), *AutoEvidence.ObservedWorldSummary));
			}
			const TArray<FEGA_PendingObservationEntry> QueuedObs = Self->ConsumePendingObservations(State->NPCId, 3);
			if (QueuedObs.Num() > 1)
			{
				TArray<FString> ObsTexts;
				for (const FEGA_PendingObservationEntry& O : QueuedObs)
				{
					if (!O.Summary.IsEmpty()) ObsTexts.Add(FString::Printf(TEXT("%s:%s"), *O.SourceEventTag.ToString(), *O.Summary.Left(64)));
				}
				if (!ObsTexts.IsEmpty())
				{
					UserLines.Add(FString::Printf(TEXT("[RecentObservations]: %s"), *FString::Join(ObsTexts, TEXT(" | "))));
				}
			}
			if (!bHasUrgentOpenTask)
			{
				if (const UEGA_CharacterCardDataAsset* Card = Self->ResolveRegisteredCharacterCard(
					State->NPCId,
					State->WeakAgent.IsValid() ? State->WeakAgent->CharacterCard : nullptr);
					IsValid(Card))
				{
					const int32 CurDay = Self->TimeWeatherPort.GetInterface()
						? FMath::Max(1, Self->TimeWeatherPort.GetInterface()->GetCurrentDayIndex())
						: 1;
					const FString AspHint = FEGA_ContextualEvidenceRetriever::SelectIdleAspirationHint(
						Card,
						State->NPCId,
						CurDay,
						Self->GetCurrentAuthoritativeSimTimeHours());
					if (!AspHint.IsEmpty())
					{
						UserLines.Add(FString::Printf(
							TEXT("[PersonalAspiration]: %s (if no urgent survival deficit, you may create a SelfMotivated task or propose trade/station access)."),
							*AspHint));
					}
				}
			}
		}

		UserLines.Add(TEXT("=== [SLOT 4: TOOLSET_MANIFEST] ==="));
		UserLines.Add(ToolsetManifest);
		if (!State->ScratchpadLines.IsEmpty())
		{
			UserLines.Add(TEXT("[ReActToolResults]:"));
			UserLines.Add(FString::Join(State->ScratchpadLines, TEXT("\n")));
		}
		PoolReq.UserPrompt = FString::Join(UserLines, TEXT("\n"));

		const uint64 ExpectedGeneration = Self->TimelineGeneration;
		FEGA_InferencePoolCallbacks Callbacks;
		Callbacks.OnCompleted.BindLambda([WeakSelf, State, DispatchStepRef, StepIndex, ExpectedGeneration](const FEGA_InferenceCompletionResult& Result)
		{
			UEGA_HarnessWorldSubsystem* InnerSelf = WeakSelf.Get();
			if (!IsValid(InnerSelf))
			{
				if (UEGA_AgentComponent* LiveAgent = State->WeakAgent.Get(); IsValid(LiveAgent)) LiveAgent->SetAwaitingDeliberation(false);
				*DispatchStepRef = nullptr;
				return;
			}
			// EGA v5.0.2 [P1-6]: Discard stale pre-load async callbacks BEFORE running tools or releasing newer locks!
			if (InnerSelf->TimelineGeneration != ExpectedGeneration)
			{
				*DispatchStepRef = nullptr;
				return;
			}

			UEGA_ToolsetRegistrySubsystem* InnerReg = UEGA_ToolsetRegistrySubsystem::Get(InnerSelf);
			if (Result.bSuccess && Result.ReActStepOutput.IsToolCallsStep() && StepIndex < State->MaxSteps && IsValid(InnerReg))
			{
				EGA_HarnessInternal::ExecutePrioritizedReActStepCalls(
					InnerReg,
					State->ToolCtx,
					StepIndex,
					Result.ReActStepOutput.Thought,
					Result.ReActStepOutput.Calls,
					State->ExpandedToolsets,
					State->ScratchpadLines,
					State->Trace,
					&State->CommittedFallbackPlan);

				(*DispatchStepRef)(StepIndex + 1);
				return;
			}

			InnerSelf->InFlightAutonomousDeliberationNPCIds.Remove(State->NPCId);
			UEGA_AgentComponent* LiveAgent = State->WeakAgent.Get();
			if (IsValid(LiveAgent)) LiveAgent->SetAwaitingDeliberation(false);

			FEGA_AutonomousPlanOutput FinalPlan = Result.ReActStepOutput.FinalAutonomousPlan;
			FinalPlan.SanitizeInPlace();
			if (FinalPlan.PlanSteps.IsEmpty() && !State->CommittedFallbackPlan.PlanSteps.IsEmpty())
			{
				FinalPlan = State->CommittedFallbackPlan;
			}

			const bool bHavePlan = !FinalPlan.PlanSteps.IsEmpty();
			if (bHavePlan)
			{
				if (IsValid(LiveAgent) && LiveAgent->GetIncapacitationState() == EEGA_CombatIncapacitationState::Active)
				{
					const bool bInDialogueNow = LiveAgent->IsInActiveDialogue();
					const bool bPreserveQuietlyDuringDialogue = bInDialogueNow
						&& LiveAgent->HasOpenAgentTasks()
						&& !LiveAgent->HasExecutableActionPlan();
					if (!bInDialogueNow || bPreserveQuietlyDuringDialogue)
					{
						FEGA_QueuedActionPlan QueuedPlan = CompileAutonomousPlanOutput(FinalPlan);
						if (LiveAgent->HasOpenAgentTasks())
						{
							for (const FEGA_ActionStep& PlannedStep : QueuedPlan.Steps)
							{
								if (PlannedStep.StepType == EEGA_ActionStepType::MoveTo
									|| PlannedStep.StepType == EEGA_ActionStepType::ClaimAndUseSmartObject
									|| PlannedStep.StepType == EEGA_ActionStepType::SpeakToPeerNPC
									|| PlannedStep.StepType == EEGA_ActionStepType::FollowEntity
									|| PlannedStep.StepType == EEGA_ActionStepType::ReportToEntity)
								{
									QueuedPlan.bContinueReasoningOnArrival = true;
									break;
								}
							}
						}
						if (bInDialogueNow)
						{
							// EGA v4.1.1: preserve finished autonomous plan without interrupting active dialogue; runs immediately once dialogue closes!
							QueuedPlan.bYieldActiveDialogueOnEnqueue = false;
							LiveAgent->EnqueueActionPlan(QueuedPlan, /*bSendStateTreeEvent=*/false);
						}
						else
						{
							const EEGA_NPCPosture CurPosture = LiveAgent->GetReplicatedPosture();
							if ((CurPosture == EEGA_NPCPosture::Sitting || CurPosture == EEGA_NPCPosture::Sleeping)
								&& !QueuedPlan.Steps.IsEmpty())
							{
								const FName NewTargetId = QueuedPlan.Steps[0].TargetActorId;
								const bool bKeepingSameStation = !NewTargetId.IsNone() && NewTargetId == LiveAgent->ReplicatedActiveSmartObjectId;
								if (!bKeepingSameStation)
								{
									LiveAgent->ReleaseActiveSmartObjectClaim();
									LiveAgent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
								}
							}
							LiveAgent->EnqueueActionPlan(QueuedPlan, /*bSendStateTreeEvent=*/true);
						}
					}
				}
			}

			if (State->OnCompleted) State->OnCompleted(Result.bSuccess || bHavePlan, FinalPlan, State->Trace);
			*DispatchStepRef = nullptr;
		});

		if (!LivePool->SubmitInferenceRequest(PoolReq, Callbacks).IsValid())
		{
			Self->InFlightAutonomousDeliberationNPCIds.Remove(State->NPCId);
			if (UEGA_AgentComponent* LiveAgent = State->WeakAgent.Get(); IsValid(LiveAgent)) LiveAgent->SetAwaitingDeliberation(false);
			if (State->OnCompleted) State->OnCompleted(false, FEGA_AutonomousPlanOutput(), State->Trace);
			*DispatchStepRef = nullptr;
		}
	};

	(*DispatchStepRef)(1);
	return LoopId;
}

FGuid UEGA_HarnessWorldSubsystem::RunInteractiveReActTurn(
	const FEGA_ToolCallContext& ToolContext,
	const FEGA_PromptAssemblyContext& PromptContext,
	TFunction<void(bool, const FEGA_ActorStreamOutput&, const TArray<FEGA_ReActTraceEntry>&)> OnCompleted)
{
	return RunInteractiveReActTurnInternal(
		FGuid(),
		ToolContext,
		PromptContext,
		[UserCb = MoveTemp(OnCompleted)](
			bool bOk,
			const FEGA_ActorStreamOutput& FinalOut,
			const TArray<FEGA_ReActTraceEntry>& Trace,
			const FString& /*ExtractedThink*/,
			const FString& /*RawStructuredJson*/,
			const FString& /*ErrorMessage*/)
		{
			if (UserCb) UserCb(bOk, FinalOut, Trace);
		});
}

FGuid UEGA_HarnessWorldSubsystem::RunInteractiveReActTurnInternal(
	const FGuid& LoopIdOverride,
	const FEGA_ToolCallContext& ToolContext,
	const FEGA_PromptAssemblyContext& PromptContext,
	TFunction<void(bool, const FEGA_ActorStreamOutput&, const TArray<FEGA_ReActTraceEntry>&, const FString&, const FString&, const FString&)> OnCompleted,
	const FEGA_InferencePoolCallbacks* OptionalStreamForwardCallbacks)
{
	if (!HasHarnessAuthority()) return FGuid();

	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine
		|| Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree
		|| !Config.bEnableMultiStepReActEngine)
	{
		return FGuid();
	}

	UEGA_InferencePoolSubsystem* PoolSub = ResolveInferencePoolSubsystem();
	UEGA_ToolsetRegistrySubsystem* ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(this);
	if (!IsValid(PoolSub) || !IsValid(ToolsetReg)) return FGuid();

	const FGuid LoopId = LoopIdOverride.IsValid() ? LoopIdOverride : FGuid::NewGuid();

	struct FInteractiveReActState
	{
		FGuid LoopId;
		int32 MaxSteps = 5;
		FEGA_ToolCallContext ToolCtx;
		FEGA_PromptAssemblyContext BasePromptCtx;
		TSet<FName> ExpandedToolsets;
		TArray<FString> ScratchpadLines;
		TArray<FEGA_ReActTraceEntry> Trace;
		FEGA_InferencePoolCallbacks StreamForwardCbs;
		TFunction<void(bool, const FEGA_ActorStreamOutput&, const TArray<FEGA_ReActTraceEntry>&, const FString&, const FString&, const FString&)> OnCompleted;
	};

	TSharedRef<FInteractiveReActState> State = MakeShared<FInteractiveReActState>();
	State->LoopId = LoopId;
	State->MaxSteps = FMath::Clamp(Config.MaxInteractiveReActSteps, 1, 8);
	State->ToolCtx = ToolContext;
	if (!State->ToolCtx.World.IsValid()) State->ToolCtx.World = GetWorld();
	State->ToolCtx.BrainMode = EEGA_BrainMode::Interactive;
	if (!State->ToolCtx.ActiveConversationId.IsValid()) State->ToolCtx.ActiveConversationId = LoopId;
	State->BasePromptCtx = PromptContext;
	if (OptionalStreamForwardCallbacks) State->StreamForwardCbs = *OptionalStreamForwardCallbacks;
	State->OnCompleted = MoveTemp(OnCompleted);

	// Auto-populate deterministic utterance & recent dialogue context for C++ consent/offer-cap guards when omitted.
	if (State->ToolCtx.CurrentUtteranceText.IsEmpty() && !State->BasePromptCtx.SanitizedSandwichPlayerInput.IsEmpty())
	{
		State->ToolCtx.CurrentUtteranceText = EGA_HarnessInternal::UnwrapCleanUtteranceFromSandwich(State->BasePromptCtx.SanitizedSandwichPlayerInput);
	}
	if (State->ToolCtx.RecentDialogueContext.IsEmpty() && !State->BasePromptCtx.SlidingHistory.IsEmpty())
	{
		State->ToolCtx.RecentDialogueContext = EGA_HarnessInternal::FormatRecentDialogueContext(State->BasePromptCtx.SlidingHistory, 4);
	}

	if (IsValid(State->BasePromptCtx.CharacterCard) && !State->ToolCtx.CallerNPCId.IsNone())
	{
		RegisterCharacterCardForNPC(State->ToolCtx.CallerNPCId, State->BasePromptCtx.CharacterCard);
		if (State->ToolCtx.CallerKnowledgeTags.IsEmpty())
		{
			State->ToolCtx.CallerKnowledgeTags = State->BasePromptCtx.CharacterCard->KnowledgePermissionTags;
		}
	}
	if (State->BasePromptCtx.SocialGraphSummary.IsEmpty() && !State->ToolCtx.CallerNPCId.IsNone())
	{
		State->BasePromptCtx.SocialGraphSummary = EGA_HarnessInternal::FormatSocialGraphSummaryForContext(
			GetWorld(),
			State->ToolCtx.CallerNPCId,
			State->ToolCtx.InterlocutorEntityId);
	}
	if (State->BasePromptCtx.ActiveTasksSummary.IsEmpty() && (!State->ToolCtx.CallerNPCId.IsNone() || State->ToolCtx.CallerActor.IsValid()))
	{
		const AActor* LiveCaller = State->ToolCtx.CallerActor.Get();
		const UEGA_AgentComponent* CallerAgent = IsValid(LiveCaller)
			? LiveCaller->FindComponentByClass<UEGA_AgentComponent>()
			: EGA_HarnessInternal::FindAgentComponentByNPCId(GetWorld(), State->ToolCtx.CallerNPCId);
		if (IsValid(CallerAgent) && CallerAgent->HasOpenAgentTasks())
		{
			State->BasePromptCtx.ActiveTasksSummary = CallerAgent->FormatCompactActiveTasksPrompt(350);
		}
	}

	// Keep Interactive Step 1 lean: CoreDiscovery (bAlwaysExpanded) + auto-expanded NormalInventory & at most 1 primary role Toolset.
	// SelfAndSocial / WorldDiscovery stay compact in ToolsetDirectory (Slots 5 & 6 already inject live state/social/memory).

	const TWeakObjectPtr<UEGA_HarnessWorldSubsystem> WeakSelf(this);
	TSharedRef<TFunction<void(int32)>> DispatchStepRef = MakeShared<TFunction<void(int32)>>();

	*DispatchStepRef = [WeakSelf, State, DispatchStepRef](int32 StepIndex)
	{
		UEGA_HarnessWorldSubsystem* Self = WeakSelf.Get();
		if (!IsValid(Self))
		{
			*DispatchStepRef = nullptr;
			return;
		}

		UEGA_InferencePoolSubsystem* LivePool = Self->ResolveInferencePoolSubsystem();
		UEGA_ToolsetRegistrySubsystem* LiveReg = UEGA_ToolsetRegistrySubsystem::Get(Self);
		if (!IsValid(LivePool) || !IsValid(LiveReg))
		{
			if (State->OnCompleted) State->OnCompleted(false, FEGA_ActorStreamOutput(), State->Trace, FString(), FString(), TEXT("PoolOrToolsetUnavailable"));
			*DispatchStepRef = nullptr;
			return;
		}

		const FEGA_FeatureConfig LiveConfig = UEGA_DeveloperSettings::GetActiveConfig();
		FEGA_PromptAssemblyContext StepPromptCtx = State->BasePromptCtx;

		// Always pass mounted UEGA_SkillDataAsset tools into BuildToolsetManifestForContext;
		// ToolsetRegistry deduplicates strictly by ToolName against expanded Domain Toolsets so unique
		// station/embodied tools (e.g. Fetch_Ale, ServeDrink, MoveTo) are never silently dropped!
		TArray<const UEGA_SkillDataAsset*> MountedSkillRawPtrs;
		MountedSkillRawPtrs.Reserve(StepPromptCtx.MountedSkills.Num());
		for (const TObjectPtr<const UEGA_SkillDataAsset>& SkillPtr : StepPromptCtx.MountedSkills)
		{
			if (IsValid(SkillPtr)) MountedSkillRawPtrs.Add(SkillPtr.Get());
		}

		StepPromptCtx.ToolsetManifestSection = LiveReg->BuildToolsetManifestForContext(
			State->ToolCtx,
			State->ExpandedToolsets,
			MountedSkillRawPtrs);
		StepPromptCtx.ReActScratchpadSection = FString::Join(State->ScratchpadLines, TEXT("\n"));
		// EGA v5 Budget Guard (#434): On Interactive ReAct Step 2+ (`!ScratchpadLines.IsEmpty()`), omit redundant
		// `[ObservedWorld]` (already surfaced on Step 1) so wire prompts stay strictly <= 6,500c even with tool scratchpad!
		if (StepIndex > 1 || !State->ScratchpadLines.IsEmpty())
		{
			StepPromptCtx.ObservedWorldSummary.Reset();
		}

		const FEGA_AssembledPromptBundle Bundle = FEGA_PromptAssembler::AssembleActorDialoguePrompt(StepPromptCtx, LiveConfig);
		const bool bIsFinalAllowedStep = (StepIndex >= State->MaxSteps);

		FEGA_InferencePoolRequest PoolReq;
		PoolReq.RequestId = (StepIndex == 1 && State->LoopId.IsValid()) ? State->LoopId : FGuid::NewGuid();
		PoolReq.NPCId = State->ToolCtx.CallerNPCId;
		PoolReq.SubjectKey = State->ToolCtx.InterlocutorEntityId;
		PoolReq.Priority = EEGA_InferencePriority::LOD0_HeroFocus;
		PoolReq.TaskKind = EEGA_InferenceTaskKind::ReActStep;
		PoolReq.bStream = true;
		PoolReq.MaxTokens = FMath::Clamp(LiveConfig.CloudEndpoint.MaxCompletionTokens, 512, 16384);
		PoolReq.JsonSchemaOverride = FEGA_SchemaCompiler::CompileSlimReActStepJsonSchema(
			FEGA_ActorStreamOutput::StaticStruct(),
			TEXT("final_actor_output"),
			TEXT("EGA_ReActInteractivePlayerStep"),
			!bIsFinalAllowedStep);
		PoolReq.SystemPrompt = FString::Printf(
			TEXT("%s\n\n[REACT_STEP_PROTOCOL|Interactive|%d/%d]: %s"),
			*Bundle.FullSystemPrompt,
			StepIndex,
			State->MaxSteps,
			bIsFinalAllowedStep
				? TEXT("FINAL: 输出{\"step_type\":\"final\",\"thought\":\"<=20字\",\"final_actor_output\":{...}}，以[ReActToolResults]为准，禁虚报。")
				: TEXT("查证/交易/行动输出{\"step_type\":\"tool_calls\",\"thought\":\"<=20字\",\"calls\":[{\"tool\":\"...\",\"args_json\":\"{}\"}]}；否则输出{\"step_type\":\"final\",\"thought\":\"<=20字\",\"final_actor_output\":{...}}。"));
		PoolReq.UserPrompt = Bundle.FullUserPrompt;

		const uint64 ExpectedGeneration = Self->TimelineGeneration;
		FEGA_InferencePoolCallbacks Callbacks;
		Callbacks.OnEarlyFieldReady = State->StreamForwardCbs.OnEarlyFieldReady;
		Callbacks.OnPreSpeechEmbodimentReady = State->StreamForwardCbs.OnPreSpeechEmbodimentReady;
		Callbacks.OnSpeechSentenceChunk = State->StreamForwardCbs.OnSpeechSentenceChunk;
		Callbacks.OnCompleted.BindLambda([WeakSelf, State, DispatchStepRef, StepIndex, ExpectedGeneration](const FEGA_InferenceCompletionResult& Result)
		{
			UEGA_HarnessWorldSubsystem* InnerSelf = WeakSelf.Get();
			if (!IsValid(InnerSelf) || InnerSelf->TimelineGeneration != ExpectedGeneration)
			{
				*DispatchStepRef = nullptr;
				return;
			}

			UEGA_ToolsetRegistrySubsystem* InnerReg = UEGA_ToolsetRegistrySubsystem::Get(InnerSelf);
			if (Result.bSuccess && Result.ReActStepOutput.IsToolCallsStep() && StepIndex < State->MaxSteps && IsValid(InnerReg))
			{
				const FString FirstTool = Result.ReActStepOutput.Calls[0].Tool;
				InnerSelf->OnReActStepProgress.Broadcast(
					State->ToolCtx.CallerNPCId,
					State->LoopId,
					StepIndex,
					FirstTool);

				bool bHadSuccessfulMutatingTool = false;
				EGA_HarnessInternal::ExecutePrioritizedReActStepCalls(
					InnerReg,
					State->ToolCtx,
					StepIndex,
					Result.ReActStepOutput.Thought,
					Result.ReActStepOutput.Calls,
					State->ExpandedToolsets,
					State->ScratchpadLines,
					State->Trace,
					nullptr,
					&bHadSuccessfulMutatingTool);

				// EGA v4 RC-5: Re-sample live Slot 6 vitals/wallet/inventory/nearby affordances/[ActiveTasks] after any Write/Execute succeeds!
				if (bHadSuccessfulMutatingTool)
				{
					AActor* LiveCaller = State->ToolCtx.CallerActor.Get();
					UEGA_AgentComponent* LiveAgent = IsValid(LiveCaller)
						? LiveCaller->FindComponentByClass<UEGA_AgentComponent>()
						: EGA_HarnessInternal::FindAgentComponentByNPCId(InnerSelf->GetWorld(), State->ToolCtx.CallerNPCId);
					if (IsValid(LiveAgent))
					{
						InnerSelf->RefreshLiveSlot6ContextForReActStep(
							LiveAgent,
							State->ToolCtx.InterlocutorActor.Get(),
							State->BasePromptCtx);
					}
				}

				(*DispatchStepRef)(StepIndex + 1);
				return;
			}

			FEGA_ActorStreamOutput FinalOut = Result.ReActStepOutput.FinalActorOutput;
			FinalOut.Speech = FEGA_PromptAssembler::SanitizeSpokenSpeech(FinalOut.Speech, 140);
			if (State->OnCompleted)
			{
				State->OnCompleted(
					Result.bSuccess,
					FinalOut,
					State->Trace,
					Result.ExtractedThinkTrace,
					Result.RawStructuredJson,
					Result.ErrorMessage);
			}
			*DispatchStepRef = nullptr;
		});

		if (!LivePool->SubmitInferenceRequest(PoolReq, Callbacks).IsValid())
		{
			if (State->OnCompleted) State->OnCompleted(false, FEGA_ActorStreamOutput(), State->Trace, FString(), FString(), TEXT("SubmitInferenceRequestFailed"));
			*DispatchStepRef = nullptr;
		}
	};

	(*DispatchStepRef)(1);
	return LoopId;
}

bool UEGA_HarnessWorldSubsystem::IsRepetitiveDialogueLoop(const FString& PreviousLine, const FString& CandidateLine)
{
	const FString PrevTrim = PreviousLine.TrimStartAndEnd().ToLower();
	const FString CandTrim = CandidateLine.TrimStartAndEnd().ToLower();
	if (PrevTrim.IsEmpty() || CandTrim.IsEmpty()) return false;
	if (PrevTrim == CandTrim) return true;

	// Prefix similarity check catches "早安！" / "早安，你也早安！" greeting loops cleanly.
	const int32 MinLen = FMath::Min(PrevTrim.Len(), CandTrim.Len());
	if (MinLen >= 4)
	{
		int32 CommonChars = 0;
		for (int32 i = 0; i < MinLen; ++i)
		{
			if (PrevTrim[i] == CandTrim[i]) ++CommonChars;
		}
		if (static_cast<float>(CommonChars) / static_cast<float>(MinLen) >= 0.80f) return true;
	}
	return false;
}

bool UEGA_HarnessWorldSubsystem::IsNPCInPeerDialogue(FName NPCId) const
{
	if (NPCId.IsNone()) return false;
	for (const TPair<FGuid, FEGA_NPCDialogueSession>& Pair : ActiveNPCDialogueSessions)
	{
		if (!Pair.Value.bEnded && (Pair.Value.InitiatorNPCId == NPCId || Pair.Value.ListenerNPCId == NPCId))
		{
			return true;
		}
	}
	return false;
}

bool UEGA_HarnessWorldSubsystem::IsLocationWithinPlayerAudibleRadius(const FVector& WorldLocation, float OverrideRadiusCm) const
{
	const UWorld* World = GetWorld();
	if (!IsValid(World)) return false;

	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	const float EffectiveRadius = (OverrideRadiusCm > 0.0f) ? OverrideRadiusCm : Config.NPCAudibleTTSRadiusCm;
	const double RadiusSq = FMath::Square(static_cast<double>(EffectiveRadius));

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (!IsValid(PC)) continue;
		const APawn* PlayerPawn = PC->GetPawn();
		if (!IsValid(PlayerPawn)) continue;
		if (FVector::DistSquared(PlayerPawn->GetActorLocation(), WorldLocation) <= RadiusSq)
		{
			return true;
		}
	}
	return false;
}

FGuid UEGA_HarnessWorldSubsystem::StartMultiTurnNPCDialogue(
	AActor* InitiatorActor,
	AActor* ListenerActor,
	const FString& Topic,
	FName TalkMode,
	int32 RequestedMaxTurns)
{
	if (!HasHarnessAuthority() || !IsValid(InitiatorActor) || !IsValid(ListenerActor) || InitiatorActor == ListenerActor) return FGuid();

	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine
		|| Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree
		|| !Config.bEnableMultiTurnNPCDialogue)
	{
		return FGuid();
	}

	UEGA_AgentComponent* InitAgent = InitiatorActor->FindComponentByClass<UEGA_AgentComponent>();
	UEGA_AgentComponent* ListAgent = ListenerActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(InitAgent) || !IsValid(ListAgent)) return FGuid();

	const FName InitId = InitAgent->ResolveEffectiveNPCId();
	const FName ListId = ListAgent->ResolveEffectiveNPCId();
	if (InitId.IsNone() || ListId.IsNone() || InitId == ListId) return FGuid();
	if (InitAgent->IsInActiveDialogue() || ListAgent->IsInActiveDialogue() || IsNPCInPeerDialogue(InitId) || IsNPCInPeerDialogue(ListId)) return FGuid();
	if (IsNPCCombatLLMSuspended(InitId, InitiatorActor, InitAgent) || IsNPCCombatLLMSuspended(ListId, ListenerActor, ListAgent)) return FGuid();

	const double NowSec = ResolveWorldTimeSeconds();
	const TPair<FName, FName> CanonicalPair = (InitId.LexicalLess(ListId)) ? TPair<FName, FName>(InitId, ListId) : TPair<FName, FName>(ListId, InitId);
	if (const double* CooldownUntil = PairNPCDialogueCooldownUntil.Find(CanonicalPair))
	{
		if (NowSec < *CooldownUntil) return FGuid();
	}

	// Prevent ambient peer chatter from forming 4+ NPC square dogpiles (emergency alert/gossip_crime still allowed).
	const FName EffectiveTalkMode = TalkMode.IsNone() ? FName(TEXT("chat")) : TalkMode;
	const bool bIsUrgentPeerTalk = (EffectiveTalkMode == FName(TEXT("alert")) || EffectiveTalkMode == FName(TEXT("gossip_crime")));
	if (!bIsUrgentPeerTalk
		&& EGA_DailyRhythmInternal::CountNearbyNPCs(GetWorld(), ListenerActor->GetActorLocation(), 420.0f, InitiatorActor, ListenerActor) >= 2)
	{
		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			TelemetrySub->EmitGameplayDecisionEvent(
				InitId,
				TEXT("peer_chat_guard"),
				TEXT("blocked_crowded"),
				ListId.ToString(),
				TEXT("anti_clumping_420cm"));
		}
		return FGuid();
	}

	FEGA_NPCDialogueSession Session;
	Session.SessionId = FGuid::NewGuid();
	Session.InitiatorActor = InitiatorActor;
	Session.ListenerActor = ListenerActor;
	Session.InitiatorNPCId = InitId;
	Session.ListenerNPCId = ListId;
	Session.Topic = Topic.TrimStartAndEnd().IsEmpty() ? TEXT("镇上今日见闻") : Topic.TrimStartAndEnd();
	Session.TalkMode = EffectiveTalkMode;
	Session.MaxTurns = FMath::Clamp(RequestedMaxTurns, 2, FMath::Clamp(Config.MaxNPCDialogueTurns, 2, 6));
	Session.StartedWorldSeconds = NowSec;

	const FGuid SessionId = Session.SessionId;
	ActiveNPCDialogueSessions.Add(SessionId, MoveTemp(Session));
	AdvanceNPCDialogueSessionTurn(SessionId);
	return SessionId;
}

void UEGA_HarnessWorldSubsystem::AdvanceNPCDialogueSessionTurn(const FGuid& SessionId)
{
	FEGA_NPCDialogueSession* Session = ActiveNPCDialogueSessions.Find(SessionId);
	if (!Session || Session->bEnded || Session->bAwaitingTurnResponse) return;

	AActor* SpeakerActor = Session->bInitiatorSpeaksNext ? Session->InitiatorActor.Get() : Session->ListenerActor.Get();
	AActor* ListenerActor = Session->bInitiatorSpeaksNext ? Session->ListenerActor.Get() : Session->InitiatorActor.Get();
	if (!IsValid(SpeakerActor) || !IsValid(ListenerActor))
	{
		FinalizeNPCDialogueSession(SessionId, TEXT("ParticipantInvalid"), TEXT("none"), TEXT(""));
		return;
	}

	UEGA_AgentComponent* SpeakerAgent = SpeakerActor->FindComponentByClass<UEGA_AgentComponent>();
	UEGA_AgentComponent* ListenerAgent = ListenerActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(SpeakerAgent) || !IsValid(ListenerAgent) || SpeakerAgent->IsInActiveDialogue() || ListenerAgent->IsInActiveDialogue())
	{
		FinalizeNPCDialogueSession(SessionId, TEXT("InterruptedByPlayerDialogue"), TEXT("none"), TEXT(""));
		return;
	}
	if (SpeakerAgent->GetReplicatedPosture() == EEGA_NPCPosture::Sleeping
		|| ListenerAgent->GetReplicatedPosture() == EEGA_NPCPosture::Sleeping)
	{
		FinalizeNPCDialogueSession(SessionId, TEXT("ParticipantSleeping"), TEXT("none"), TEXT(""));
		return;
	}
	if (IsNPCCombatLLMSuspended(SpeakerAgent->ResolveEffectiveNPCId(), SpeakerActor, SpeakerAgent)
		|| IsNPCCombatLLMSuspended(ListenerAgent->ResolveEffectiveNPCId(), ListenerActor, ListenerAgent))
	{
		FinalizeNPCDialogueSession(SessionId, TEXT("InterruptedByCombat"), TEXT("none"), TEXT(""));
		return;
	}

	UEGA_InferencePoolSubsystem* PoolSub = ResolveInferencePoolSubsystem();
	if (!IsValid(PoolSub))
	{
		FinalizeNPCDialogueSession(SessionId, TEXT("PoolUnavailable"), TEXT("none"), TEXT(""));
		return;
	}

	const int32 NextTurnIndex = Session->CurrentTurnIndex + 1;
	const FName SpeakerId = SpeakerAgent->ResolveEffectiveNPCId();
	const FName ListenerId = ListenerAgent->ResolveEffectiveNPCId();

	const FString SpeakerPersona = IsValid(SpeakerAgent->CharacterCard)
		? FString::Printf(TEXT("%s (%s)"), *SpeakerAgent->CharacterCard->DisplayName.ToString(), *SpeakerAgent->CharacterCard->CorePersona)
		: SpeakerId.ToString();
	const FString TranscriptJoined = Session->TranscriptLines.IsEmpty()
		? TEXT("(Opening turn)")
		: FString::Join(Session->TranscriptLines, TEXT("\n"));

	// EGA v5 Seam 4 Two-Brain Unification: PeerDialogue shares the exact same unified evidence retriever,
	// full relevance-ranked episodic memories, SocialGraph, ActiveTasks, ObservedWorld & PendingProposals as Player Dialogue!
	const FString SpeakerVitals = SpeakerAgent->VitalNeeds.FormatNeedsCompact();
	const FString PeerSocialSummary = EGA_HarnessInternal::FormatSocialGraphSummaryForContext(GetWorld(), SpeakerId, ListenerId);
	TArray<FString> PeerMemorySnippets;
	if (UEGA_MemorySubsystem* MemSub = ResolveMemorySubsystem(); IsValid(MemSub) && MemSub->IsMemorySystemEnabled())
	{
		TArray<FEGA_EpisodicMemorySlot> SpeakerSlots;
		MemSub->GetEpisodicMemories(SpeakerId, SpeakerSlots);
		SpeakerSlots.Sort([ListenerId](const FEGA_EpisodicMemorySlot& A, const FEGA_EpisodicMemorySlot& B)
		{
			const bool bARel = (A.SubjectKey == ListenerId || A.SourceNPCId == ListenerId);
			const bool bBRel = (B.SubjectKey == ListenerId || B.SourceNPCId == ListenerId);
			if (bARel != bBRel) return bARel;
			return A.CurrentRetentionScore > B.CurrentRetentionScore;
		});
		for (const FEGA_EpisodicMemorySlot& Slot : SpeakerSlots)
		{
			if (Slot.IsEmptySlot()) continue;
			PeerMemorySnippets.Add(FString::Printf(TEXT("%s: %s"), *Slot.SubjectKey.ToString(), *Slot.SummaryText.Left(48)));
			if (PeerMemorySnippets.Num() >= 4) break;
		}
	}

	const FEGA_ContextualEvidencePacket PeerEvidence = FEGA_ContextualEvidenceRetriever::BuildEvidencePacket(
		this,
		SpeakerId,
		ListenerId,
		Session->Topic,
		FEGA_ContextualEvidenceRetriever::DefaultMaxEpistemicProposalBudgetChars);
	FString PeerEvidenceLines;
	if (!PeerEvidence.PendingProposalsSummary.IsEmpty())
	{
		PeerEvidenceLines += FString::Printf(TEXT("\n[PendingProposals]: %s"), *PeerEvidence.PendingProposalsSummary);
	}
	if (!PeerEvidence.ObservedWorldSummary.IsEmpty())
	{
		PeerEvidenceLines += FString::Printf(TEXT("\n[ObservedWorld]: %s"), *PeerEvidence.ObservedWorldSummary);
	}

	const FString BaseSystemPrompt = FString::Printf(
		TEXT("NPC-TO-NPC LIVING VILLAGE CONVERSATION. You are %s talking to %s (TalkMode=%s). ")
		TEXT("日常街坊搭话铁律：每轮只说 1 句简短自然的中文口语（10~28字，绝不超过35字），严禁长篇大论、严禁夹带 *动作描写* 或重复客套。 ")
		TEXT("如需查询事实、提出/回复交易或借用工位协议（contract_propose/contract_respond_proposal）、以物易物、记录任务，请直接调用真实工具验真后再发言，绝不空口许诺；")
		TEXT("当对话收束时置 b_end_conversation=true（最多%d轮），follow_up_action 默认填\"none\"。"),
		*SpeakerPersona,
		*ListenerId.ToString(),
		*Session->TalkMode.ToString(),
		Session->MaxTurns);
	const FString SpeakerTasksBlock = SpeakerAgent->HasOpenAgentTasks()
		? FString::Printf(TEXT("\n[ActiveTasks]:\n%s"), *SpeakerAgent->FormatCompactActiveTasksPrompt(350))
		: FString();
	const FString BaseUserPrompt = FString::Printf(
		TEXT("TurnIndex=%d/%d\nTalkMode=%s\nTopic=%s\nSpeakerVitals=%s\nSocialGraph=%s\nRelevantMemories=%s%s%s\nTranscript:\n%s"),
		NextTurnIndex,
		Session->MaxTurns,
		*Session->TalkMode.ToString(),
		*Session->Topic,
		*SpeakerVitals,
		PeerSocialSummary.IsEmpty() ? TEXT("None") : *PeerSocialSummary,
		PeerMemorySnippets.IsEmpty() ? TEXT("None") : *FString::Join(PeerMemorySnippets, TEXT(" ; ")),
		*PeerEvidenceLines,
		*SpeakerTasksBlock,
		*TranscriptJoined);

	Session->bAwaitingTurnResponse = true;
	const uint64 ExpectedGeneration = TimelineGeneration;
	const TWeakObjectPtr<UEGA_HarnessWorldSubsystem> WeakSelf(this);

	auto CommitPeerTurnOutcome = [WeakSelf, ExpectedGeneration, SessionId, SpeakerId, ListenerId, NextTurnIndex](bool bTurnOk, const FEGA_PeerDialogueTurnOutput& Out)
	{
		UEGA_HarnessWorldSubsystem* Self = WeakSelf.Get();
		if (!IsValid(Self) || Self->TimelineGeneration != ExpectedGeneration) return;

		FEGA_NPCDialogueSession* LiveSession = Self->ActiveNPCDialogueSessions.Find(SessionId);
		if (!LiveSession || LiveSession->bEnded) return;
		LiveSession->bAwaitingTurnResponse = false;

		if (!bTurnOk)
		{
			Self->FinalizeNPCDialogueSession(SessionId, TEXT("InferenceFailed"), TEXT("none"), TEXT(""));
			return;
		}

		const FString CleanSpeech = FEGA_PromptAssembler::SanitizeSpokenSpeech(Out.Speech, 55);
		const bool bLoopHit = IsRepetitiveDialogueLoop(LiveSession->LastUtteranceNormalized, CleanSpeech);

		AActor* LiveSpeakerActor = LiveSession->bInitiatorSpeaksNext ? LiveSession->InitiatorActor.Get() : LiveSession->ListenerActor.Get();
		AActor* LiveListenerActor = LiveSession->bInitiatorSpeaksNext ? LiveSession->ListenerActor.Get() : LiveSession->InitiatorActor.Get();
		UEGA_AgentComponent* LiveSpeakerAgent = IsValid(LiveSpeakerActor) ? LiveSpeakerActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr;

		if (IsValid(LiveSpeakerActor) && IsValid(LiveListenerActor) && IsValid(LiveSpeakerAgent) && !CleanSpeech.IsEmpty() && !bLoopHit)
		{
			const FVector FaceDir = (LiveListenerActor->GetActorLocation() - LiveSpeakerActor->GetActorLocation()).GetSafeNormal2D();
			if (!FaceDir.IsNearlyZero())
			{
				LiveSpeakerActor->SetActorRotation(FRotator(0.0f, FaceDir.Rotation().Yaw, 0.0f));
			}

			LiveSpeakerAgent->ReplicatedGazeTargetActor = LiveListenerActor;
			LiveSpeakerAgent->ApplyAuthoritativeEmbodimentState(Out.FaceEmotion, EEGA_MicroLeakEmotion::None, Out.Gesture, ListenerId);
			LiveSpeakerAgent->Multicast_BroadcastSpeechSentence(CleanSpeech, Out.FaceEmotion, LiveSpeakerAgent->GetReplicatedEmbodiment().EmbodimentSequence);

			const bool bAudibleToPlayer = Self->IsLocationWithinPlayerAudibleRadius(LiveSpeakerActor->GetActorLocation());
			if (bAudibleToPlayer && !LiveSpeakerAgent->OnSpeechSentenceReceived.IsBound())
			{
				TArray<UActorComponent*> Comps;
				LiveSpeakerActor->GetComponents(Comps);
				for (UActorComponent* Comp : Comps)
				{
					if (IEGA_TTSPort* TTSPort = Cast<IEGA_TTSPort>(Comp))
					{
						FEGA_TTSSynthesisRequest TTSReq;
						TTSReq.NPCId = SpeakerId;
						TTSReq.SentenceText = CleanSpeech;
						TTSReq.VoiceId = IsValid(LiveSpeakerAgent->CharacterCard) ? LiveSpeakerAgent->CharacterCard->VoiceId : SpeakerId;
						TTSReq.EmotionHint = Out.FaceEmotion;
						TTSReq.SpeechRate = IsValid(LiveSpeakerAgent->CharacterCard) ? LiveSpeakerAgent->CharacterCard->VoiceSpeechRate : 1.0f;
						TTSReq.PreferredTier = (LiveSpeakerAgent->CognitiveLOD == EEGA_CognitiveLOD::LOD0_HeroFocus)
							? EEGA_TTSTier::GatewayOpus
							: EEGA_TTSTier::LocalLightweight;
						TTSPort->SynthesizeSentenceChunkEx(TTSReq, FEGA_OnTTSSynthesisCompleted());
						break;
					}
				}
			}
			else if (!bAudibleToPlayer)
			{
				if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(Self))
				{
					TelemetrySub->EmitTTSEvent(SpeakerId, TEXT("culled_out_of_hearing"), EEGA_TTSTier::LocalLightweight, TEXT("Text-only peer turn outside player audible radius"));
				}
			}
		}

		LiveSession->CurrentTurnIndex = NextTurnIndex;
		if (!CleanSpeech.IsEmpty())
		{
			LiveSession->TranscriptLines.Add(FString::Printf(TEXT("%s: %s"), *SpeakerId.ToString(), *CleanSpeech));
			LiveSession->LastUtteranceNormalized = CleanSpeech;
		}

		const bool bReachedMaxTurns = (LiveSession->CurrentTurnIndex >= LiveSession->MaxTurns);
		const bool bShouldEnd = bLoopHit || Out.bEndConversation || bReachedMaxTurns || CleanSpeech.IsEmpty();
		const FString Reason = bLoopHit
			? TEXT("AntiLoopGuardrail")
			: (Out.bEndConversation ? TEXT("TopicConverged") : (bReachedMaxTurns ? TEXT("MaxTurnsReached") : TEXT("Continue")));

		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(Self))
		{
			TelemetrySub->EmitNPCDialogueEvent(
				SessionId,
				SpeakerId,
				ListenerId,
				NextTurnIndex,
				LiveSession->Topic,
				CleanSpeech,
				bShouldEnd,
				Reason);
		}

		if (bShouldEnd)
		{
			Self->FinalizeNPCDialogueSession(SessionId, Reason, Out.FollowUpAction, Out.FollowUpTargetId);
			return;
		}

		LiveSession->bInitiatorSpeaksNext = !LiveSession->bInitiatorSpeaksNext;
		Self->AdvanceNPCDialogueSessionTurn(SessionId);
	};

	// Round 11 Cutover: route PeerDialogue through Unified Interactive ReAct (`BrainMode=Interactive`, `bIsPeerDialogue=true`, `MaxSteps=3`)
	// whenever Multi-Step ReAct & ToolsetRegistry are active so NPC-to-NPC chats share full Toolset & SocialGraph parity with Player Dialogue!
	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	UEGA_ToolsetRegistrySubsystem* ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(this);
	if (Config.bEnableMultiStepReActEngine && IsValid(ToolsetReg))
	{
		struct FPeerReActState
		{
			FGuid SessionId;
			int32 MaxSteps = 3;
			FString BaseSystemPrompt;
			FString BaseUserPrompt;
			FEGA_ToolCallContext ToolCtx;
			TSet<FName> ExpandedToolsets;
			TArray<FString> ScratchpadLines;
			TArray<FEGA_ReActTraceEntry> Trace;
			TFunction<void(bool, const FEGA_PeerDialogueTurnOutput&)> OnDone;
		};

		TSharedRef<FPeerReActState> PeerState = MakeShared<FPeerReActState>();
		PeerState->SessionId = SessionId;
		PeerState->MaxSteps = 3;
		PeerState->BaseSystemPrompt = BaseSystemPrompt;
		PeerState->BaseUserPrompt = BaseUserPrompt;
		PeerState->OnDone = CommitPeerTurnOutcome;
		PeerState->ToolCtx.World = GetWorld();
		PeerState->ToolCtx.CallerNPCId = SpeakerId;
		PeerState->ToolCtx.CallerActor = SpeakerActor;
		PeerState->ToolCtx.InterlocutorEntityId = ListenerId;
		PeerState->ToolCtx.InterlocutorActor = ListenerActor;
		PeerState->ToolCtx.BrainMode = EEGA_BrainMode::Interactive;
		PeerState->ToolCtx.ActiveConversationId = SessionId;
		PeerState->ToolCtx.CallerStateTags = SpeakerAgent->ActiveStateTags;
		if (IsValid(SpeakerAgent->CharacterCard))
		{
			PeerState->ToolCtx.CallerKnowledgeTags = SpeakerAgent->CharacterCard->KnowledgePermissionTags;
		}
		PeerState->ToolCtx.CurrentUtteranceText = Session->LastUtteranceNormalized;
		PeerState->ToolCtx.RecentDialogueContext = TranscriptJoined;
		PeerState->ExpandedToolsets.Add(FName(TEXT("CoreDiscovery")));
		PeerState->ExpandedToolsets.Add(FName(TEXT("SelfAndSocial")));

		TSharedRef<TFunction<void(int32)>> DispatchPeerStepRef = MakeShared<TFunction<void(int32)>>();
		*DispatchPeerStepRef = [WeakSelf, PeerState, DispatchPeerStepRef](int32 StepIndex)
		{
			UEGA_HarnessWorldSubsystem* Self = WeakSelf.Get();
			if (!IsValid(Self))
			{
				*DispatchPeerStepRef = nullptr;
				return;
			}
			UEGA_InferencePoolSubsystem* LivePool = Self->ResolveInferencePoolSubsystem();
			UEGA_ToolsetRegistrySubsystem* LiveReg = UEGA_ToolsetRegistrySubsystem::Get(Self);
			if (!IsValid(LivePool) || !IsValid(LiveReg))
			{
				PeerState->OnDone(false, FEGA_PeerDialogueTurnOutput());
				*DispatchPeerStepRef = nullptr;
				return;
			}

			const FString Manifest = LiveReg->BuildToolsetManifestForContext(PeerState->ToolCtx, PeerState->ExpandedToolsets);
			const bool bIsFinalStep = (StepIndex >= PeerState->MaxSteps);

			FEGA_InferencePoolRequest ReActReq;
			ReActReq.RequestId = FGuid::NewGuid();
			ReActReq.NPCId = PeerState->ToolCtx.CallerNPCId;
			ReActReq.SubjectKey = PeerState->ToolCtx.InterlocutorEntityId;
			ReActReq.Priority = EEGA_InferencePriority::LOD1_DirectorBystander;
			ReActReq.TaskKind = EEGA_InferenceTaskKind::ReActStep;
			ReActReq.bStream = false;
			ReActReq.MaxTokens = 320;
			ReActReq.JsonSchemaOverride = FEGA_SchemaCompiler::CompileSlimReActStepJsonSchema(
				FEGA_PeerDialogueTurnOutput::StaticStruct(),
				TEXT("final_peer_output"),
				TEXT("EGA_ReActInteractivePeerStep"),
				!bIsFinalStep);
			ReActReq.SystemPrompt = FString::Printf(
				TEXT("%s\n\n[REACT_STEP_PROTOCOL | BrainMode=Interactive | PeerDialogue=true | Step=%d/%d]: %s"),
				*PeerState->BaseSystemPrompt,
				StepIndex,
				PeerState->MaxSteps,
				bIsFinalStep
					? TEXT("FINAL STEP: Output strict JSON {\"step_type\":\"final\",\"thought\":\"<=25字\",\"final_peer_output\":{\"subtext\":\"...\",\"face_emotion\":\"...\",\"gesture\":\"...\",\"b_end_conversation\":false,\"follow_up_action\":\"none\",\"follow_up_target_id\":\"\",\"speech\":\"10~28字自然口语\"}}.")
					: TEXT("Optional Read/Write tools available via {\"step_type\":\"tool_calls\",\"thought\":\"<=25字\",\"calls\":[{\"tool\":\"...\",\"args_json\":\"{...}\"}]}, OR reply directly with {\"step_type\":\"final\",\"thought\":\"<=25字\",\"final_peer_output\":{...}}."));

			TArray<FString> ULines;
			ULines.Add(PeerState->BaseUserPrompt);
			ULines.Add(TEXT("=== [SLOT 4: TOOLSET_MANIFEST] ==="));
			ULines.Add(Manifest);
			if (!PeerState->ScratchpadLines.IsEmpty())
			{
				ULines.Add(TEXT("[ReActToolResults]:"));
				ULines.Add(FString::Join(PeerState->ScratchpadLines, TEXT("\n")));
			}
			ReActReq.UserPrompt = FString::Join(ULines, TEXT("\n"));

			const uint64 ExpectedGeneration = Self->TimelineGeneration;
			FEGA_InferencePoolCallbacks PeerCbs;
			PeerCbs.OnCompleted.BindLambda([WeakSelf, PeerState, DispatchPeerStepRef, StepIndex, ExpectedGeneration](const FEGA_InferenceCompletionResult& Res)
			{
				UEGA_HarnessWorldSubsystem* InnerSelf = WeakSelf.Get();
				if (!IsValid(InnerSelf) || InnerSelf->TimelineGeneration != ExpectedGeneration)
				{
					*DispatchPeerStepRef = nullptr;
					return;
				}
				UEGA_ToolsetRegistrySubsystem* InnerReg = UEGA_ToolsetRegistrySubsystem::Get(InnerSelf);
				if (Res.bSuccess && Res.ReActStepOutput.IsToolCallsStep() && StepIndex < PeerState->MaxSteps && IsValid(InnerReg))
				{
					EGA_HarnessInternal::ExecutePrioritizedReActStepCalls(
						InnerReg,
						PeerState->ToolCtx,
						StepIndex,
						Res.ReActStepOutput.Thought,
						Res.ReActStepOutput.Calls,
						PeerState->ExpandedToolsets,
						PeerState->ScratchpadLines,
						PeerState->Trace,
						nullptr);
					(*DispatchPeerStepRef)(StepIndex + 1);
					return;
				}
				const FEGA_PeerDialogueTurnOutput FinalPeer = Res.ReActStepOutput.FinalPeerOutput;
				const bool bValidSpeech = Res.bSuccess && !FinalPeer.Speech.TrimStartAndEnd().IsEmpty();
				PeerState->OnDone(bValidSpeech, FinalPeer);
				*DispatchPeerStepRef = nullptr;
			});

			if (!LivePool->SubmitInferenceRequest(ReActReq, PeerCbs).IsValid())
			{
				PeerState->OnDone(false, FEGA_PeerDialogueTurnOutput());
				*DispatchPeerStepRef = nullptr;
			}
		};

		(*DispatchPeerStepRef)(1);
		return;
	}

	FEGA_InferencePoolRequest PoolReq;
	PoolReq.RequestId = FGuid::NewGuid();
	PoolReq.NPCId = SpeakerId;
	PoolReq.SubjectKey = ListenerId;
	PoolReq.Priority = EEGA_InferencePriority::LOD1_DirectorBystander;
	PoolReq.TaskKind = EEGA_InferenceTaskKind::PeerDialogueTurn;
	PoolReq.bStream = false;
	PoolReq.MaxTokens = 160;
	PoolReq.SystemPrompt = BaseSystemPrompt;
	PoolReq.UserPrompt = BaseUserPrompt;

	FEGA_InferencePoolCallbacks Callbacks;
	Callbacks.OnCompleted.BindLambda([CommitPeerTurnOutcome](const FEGA_InferenceCompletionResult& Result)
	{
		CommitPeerTurnOutcome(Result.bSuccess, Result.PeerDialogueOutput);
	});

	if (!PoolSub->SubmitInferenceRequest(PoolReq, Callbacks).IsValid())
	{
		Session->bAwaitingTurnResponse = false;
		FinalizeNPCDialogueSession(SessionId, TEXT("SubmitRejected"), TEXT("none"), TEXT(""));
	}
}

void UEGA_HarnessWorldSubsystem::FinalizeNPCDialogueSession(
	const FGuid& SessionId,
	const FString& EndReason,
	const FString& FollowUpAction,
	const FString& FollowUpTargetId)
{
	FEGA_NPCDialogueSession RemovedSession;
	if (!ActiveNPCDialogueSessions.RemoveAndCopyValue(SessionId, RemovedSession)) return;
	RemovedSession.bEnded = true;

	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	const double NowSec = ResolveWorldTimeSeconds();
	const TPair<FName, FName> CanonicalPair = (RemovedSession.InitiatorNPCId.LexicalLess(RemovedSession.ListenerNPCId))
		? TPair<FName, FName>(RemovedSession.InitiatorNPCId, RemovedSession.ListenerNPCId)
		: TPair<FName, FName>(RemovedSession.ListenerNPCId, RemovedSession.InitiatorNPCId);
	PairNPCDialogueCooldownUntil.Add(CanonicalPair, NowSec + static_cast<double>(Config.PairConversationCooldownSeconds));

	UEGA_AgentComponent* InitAgent = RemovedSession.InitiatorActor.IsValid()
		? RemovedSession.InitiatorActor->FindComponentByClass<UEGA_AgentComponent>()
		: nullptr;
	UEGA_AgentComponent* ListAgent = RemovedSession.ListenerActor.IsValid()
		? RemovedSession.ListenerActor->FindComponentByClass<UEGA_AgentComponent>()
		: nullptr;

	// Restore social vital need on both NPCs after meaningful interaction.
	if (IsValid(InitAgent)) InitAgent->AdjustVitalNeedsAuthoritative(0.0f, 0.0f, +0.35f, 0.0f, 0);
	if (IsValid(ListAgent)) ListAgent->AdjustVitalNeedsAuthoritative(0.0f, 0.0f, +0.35f, 0.0f, 0);

	// Persist mutual episodic memory & zero-compute gossip between participants.
	if (UEGA_MemorySubsystem* MemSub = ResolveMemorySubsystem(); IsValid(MemSub) && MemSub->IsMemorySystemEnabled())
	{
		const int32 Day = FMath::Max(1, MemSub->GetCurrentDayIndex());
		MemSub->PropagateEncounterGossip(RemovedSession.InitiatorNPCId, RemovedSession.ListenerNPCId, Day);
		MemSub->PropagateEncounterGossip(RemovedSession.ListenerNPCId, RemovedSession.InitiatorNPCId, Day);

		const FString ShortSummary = FString::Printf(
			TEXT("与同伴互聊(%d轮,%s): %s"),
			RemovedSession.CurrentTurnIndex,
			*EndReason,
			*RemovedSession.Topic.Left(28));

		auto WriteChatMemory = [MemSub, Day, &ShortSummary, &SessionId](FName OwnerId, FName PartnerId)
		{
			FEGA_EpisodicMemorySlot Slot;
			Slot.EventId = FString::Printf(TEXT("NPCChat_%s_%s"), *SessionId.ToString(EGuidFormats::Short).Left(8), *OwnerId.ToString());
			Slot.NPCId = OwnerId;
			Slot.SubjectKey = PartnerId;
			Slot.SourceNPCId = PartnerId;
			Slot.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
			Slot.SourceCredibilityWeight = 1.0f;
			Slot.InitialImportance = 58.0f;
			Slot.CurrentRetentionScore = 58.0f;
			Slot.CreatedDay = Day;
			Slot.LastReinforcedDay = Day;
			Slot.SummaryText = ShortSummary;
			MemSub->RecordEpisodicMemory(OwnerId, Slot);
		};
		WriteChatMemory(RemovedSession.InitiatorNPCId, RemovedSession.ListenerNPCId);
		WriteChatMemory(RemovedSession.ListenerNPCId, RemovedSession.InitiatorNPCId);
	}

	// Emergent follow-up execution & host-director world-mutation broadcast!
	const FString FollowLower = FollowUpAction.TrimStartAndEnd().ToLower();
	if (!FollowLower.IsEmpty() && FollowLower != TEXT("none"))
	{
		OnPeerDialogueFollowUpAction.Broadcast(
			RemovedSession.InitiatorNPCId,
			RemovedSession.ListenerNPCId,
			FollowLower,
			FollowUpTargetId,
			RemovedSession.Topic);

		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			TelemetrySub->EmitGameplayEmergentEvent(
				RemovedSession.InitiatorNPCId,
				TEXT("peer_follow_up"),
				FollowLower,
				!FollowUpTargetId.IsEmpty() ? FName(*FollowUpTargetId) : RemovedSession.ListenerNPCId,
				FString::Printf(TEXT("PeerDialogue (%s <-> %s, topic=%s) -> %s"),
					*RemovedSession.InitiatorNPCId.ToString(),
					*RemovedSession.ListenerNPCId.ToString(),
					*RemovedSession.Topic.Left(40),
					*FollowLower));
		}
	}

	if ((FollowLower == TEXT("invite_follow") || FollowLower == TEXT("go_tavern")) && IsValid(ListAgent))
	{
		const FName FollowTarget = !FollowUpTargetId.IsEmpty() ? FName(*FollowUpTargetId) : RemovedSession.InitiatorNPCId;
		FEGA_QueuedActionPlan FollowPlan;
		FollowPlan.PlanId = FGuid::NewGuid();
		FollowPlan.Priority = EEGA_ActionPlanPriority::Low_Routine;
		FollowPlan.ActionName = FString::Printf(TEXT("FollowUp_%s"), *FollowLower);
		FollowPlan.Steps = FEGA_ActionPlanBuilder::BuildUniversalMoveToSteps(FollowTarget, FGameplayTag(), EEGA_MovementGait::Walk);
		ListAgent->EnqueueActionPlan(FollowPlan, /*bSendStateTreeEvent=*/true);
	}
	else if (FollowLower == TEXT("storm_off") && IsValid(InitAgent) && !FollowUpTargetId.IsEmpty())
	{
		FEGA_QueuedActionPlan StormPlan;
		StormPlan.PlanId = FGuid::NewGuid();
		StormPlan.Priority = EEGA_ActionPlanPriority::Low_Routine;
		StormPlan.ActionName = TEXT("FollowUp_storm_off");
		StormPlan.Steps = FEGA_ActionPlanBuilder::BuildUniversalMoveToSteps(FName(*FollowUpTargetId), FGameplayTag(), EEGA_MovementGait::Walk);
		InitAgent->EnqueueActionPlan(StormPlan, /*bSendStateTreeEvent=*/true);
	}

	// EGA v4 0ms PeerDialogue Completion Checkpoint: wake any participant holding open AgentTasks immediately!
	auto WakeParticipantIfHasOpenTask = [this, &EndReason](UEGA_AgentComponent* AgentComp)
	{
		if (!IsValid(AgentComp)
			|| !AgentComp->HasOpenAgentTasks()
			|| AgentComp->IsInActiveDialogue()
			|| AgentComp->GetIncapacitationState() != EEGA_CombatIncapacitationState::Active)
		{
			return;
		}
		NotifyTaskCheckpointImmediate(
			AgentComp->ResolveEffectiveNPCId(),
			FName(TEXT("PeerDialogueCompleted")),
			FString::Printf(TEXT("Peer dialogue ended (%s); continue active task"), *EndReason),
			0.95f);
	};
	WakeParticipantIfHasOpenTask(InitAgent);
	WakeParticipantIfHasOpenTask(ListAgent);
}

void UEGA_HarnessWorldSubsystem::NotifyPlayerDialogueFocusEntered(FName FocalNPCId)
{
	if (!HasHarnessAuthority()) return;
	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableAttentionDrivenQuotaScheduling) return;

	if (!FocalNPCId.IsNone()) ActivePlayerFocusedNPCIds.Add(FocalNPCId);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AttentionFocusReleaseTimerHandle);
	}

	const EEGA_AttentionFocusMode OldMode = CurrentAttentionFocusMode;
	CurrentAttentionFocusMode = EEGA_AttentionFocusMode::PlayerDialogueFocus;

	UEGA_InferencePoolSubsystem* PoolSub = ResolveInferencePoolSubsystem();
	if (IsValid(PoolSub))
	{
		PoolSub->SetAttentionFocusMode(EEGA_AttentionFocusMode::PlayerDialogueFocus);
	}

	// Silence non-focal NPC TTS immediately with 80ms fade-out so hero dialogue sounds crystal-clear.
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			UEGA_AgentComponent* AgentComp = IsValid(*It) ? (*It)->FindComponentByClass<UEGA_AgentComponent>() : nullptr;
			if (!IsValid(AgentComp)) continue;
			if (AgentComp->ResolveEffectiveNPCId() != FocalNPCId)
			{
				AgentComp->Multicast_CancelSpeechAudio(80.0f);
			}
		}
	}

	if (OldMode != CurrentAttentionFocusMode)
	{
		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			TelemetrySub->EmitAttentionModeSwitch(
				OldMode,
				CurrentAttentionFocusMode,
				IsValid(PoolSub) ? PoolSub->GetPausedBackgroundQueueCount() : 0,
				IsValid(PoolSub) ? PoolSub->GetActiveSlotCount() : 0);
		}
	}
}

void UEGA_HarnessWorldSubsystem::NotifyPlayerDialogueFocusExited(FName FocalNPCId, bool bImmediate)
{
	if (!HasHarnessAuthority()) return;
	if (!FocalNPCId.IsNone()) ActivePlayerFocusedNPCIds.Remove(FocalNPCId);
	if (!ActivePlayerFocusedNPCIds.IsEmpty()) return;

	if (bImmediate || !IsValid(GetWorld()))
	{
		RestoreAmbientWorldFocusAfterDelay();
		return;
	}

	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	const float DelaySec = FMath::Max(0.1f, Config.PlayerDialogueFocusReleaseDelaySeconds);
	GetWorld()->GetTimerManager().SetTimer(
		AttentionFocusReleaseTimerHandle,
		this,
		&UEGA_HarnessWorldSubsystem::RestoreAmbientWorldFocusAfterDelay,
		DelaySec,
		/*inbLoop=*/false);
}

void UEGA_HarnessWorldSubsystem::RestoreAmbientWorldFocusAfterDelay()
{
	if (!ActivePlayerFocusedNPCIds.IsEmpty()) return;

	const EEGA_AttentionFocusMode OldMode = CurrentAttentionFocusMode;
	CurrentAttentionFocusMode = EEGA_AttentionFocusMode::AmbientWorldFocus;

	UEGA_InferencePoolSubsystem* PoolSub = ResolveInferencePoolSubsystem();
	const int32 ResumedCount = IsValid(PoolSub) ? PoolSub->GetPausedBackgroundQueueCount() : 0;
	if (IsValid(PoolSub))
	{
		PoolSub->SetAttentionFocusMode(EEGA_AttentionFocusMode::AmbientWorldFocus);
	}

	if (OldMode != CurrentAttentionFocusMode)
	{
		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			TelemetrySub->EmitAttentionModeSwitch(
				OldMode,
				CurrentAttentionFocusMode,
				ResumedCount,
				IsValid(PoolSub) ? PoolSub->GetActiveSlotCount() : 0);
		}
	}
}

bool UEGA_HarnessWorldSubsystem::TryDispatchSmartObjectBuyRequest(
	AActor* BuyerActor,
	AActor* TargetSmartObjectActor,
	int32 RequestedQuantity,
	FString& OutResultSummary)
{
	OutResultSummary.Reset();
	if (!HasHarnessAuthority() || !IsValid(BuyerActor) || !IsValid(TargetSmartObjectActor)) return false;

	bool bHandled = false;
	OnSmartObjectBuyRequestedNative.Broadcast(
		BuyerActor,
		TargetSmartObjectActor,
		FMath::Max(1, RequestedQuantity),
		bHandled,
		OutResultSummary);
	return bHandled;
}

bool UEGA_HarnessWorldSubsystem::TriggerProactiveReportToEntity(
	AActor* SpeakerActor,
	FName TargetEntityId,
	const FString& SpeechText,
	FString& OutErrorCode,
	FString& OutErrorMessage,
	float& OutDistanceCm)
{
	OutErrorCode.Reset();
	OutErrorMessage.Reset();
	OutDistanceCm = -1.0f;

	if (!HasHarnessAuthority() || !IsValid(SpeakerActor) || TargetEntityId.IsNone())
	{
		OutErrorCode = TEXT("InvalidArguments");
		OutErrorMessage = TEXT("SpeakerActor and TargetEntityId are required.");
		return false;
	}

	const FString CleanSpeech = FEGA_PromptAssembler::StripThinkAndHiddenTraces(SpeechText).TrimStartAndEnd();
	if (CleanSpeech.IsEmpty())
	{
		OutErrorCode = TEXT("EmptySpeech");
		OutErrorMessage = TEXT("Spoken report text cannot be empty.");
		return false;
	}

	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		OutErrorCode = TEXT("WorldUnavailable");
		OutErrorMessage = TEXT("World is unavailable.");
		return false;
	}

	const FString TargetStr = TargetEntityId.ToString();
	AActor* ResolvedTarget = nullptr;
	bool bTargetIsPlayer = false;

	if (UEGA_AgentComponent* TargetNPCAgent = EGA_HarnessInternal::FindAgentComponentByNPCId(World, TargetEntityId);
		IsValid(TargetNPCAgent) && IsValid(TargetNPCAgent->GetOwner()))
	{
		ResolvedTarget = TargetNPCAgent->GetOwner();
		bTargetIsPlayer = false;
	}
	else
	{
		for (TActorIterator<APawn> It(World); It; ++It)
		{
			APawn* Pawn = *It;
			if (!IsValid(Pawn) || !Pawn->IsPlayerControlled()) continue;
			const APlayerState* PS = Pawn->GetPlayerState();
			const FString PSName = IsValid(PS) ? PS->GetName() : FString();
			const bool bMatchesPlayer =
				TargetStr.Equals(TEXT("Player"), ESearchCase::IgnoreCase)
				|| TargetStr.Equals(TEXT("Player_Local"), ESearchCase::IgnoreCase)
				|| TargetStr.Contains(TEXT("Player"), ESearchCase::IgnoreCase)
				|| (!PSName.IsEmpty() && TargetStr.Equals(PSName, ESearchCase::IgnoreCase))
				|| TargetStr.Equals(Pawn->GetName(), ESearchCase::IgnoreCase);
			if (bMatchesPlayer)
			{
				ResolvedTarget = Pawn;
				bTargetIsPlayer = true;
				break;
			}
		}
	}

	if (!IsValid(ResolvedTarget))
	{
		OutErrorCode = TEXT("TargetNotFound");
		OutErrorMessage = FString::Printf(TEXT("Target entity '%s' not found in world."), *TargetStr);
		return false;
	}

	OutDistanceCm = FVector::Dist2D(SpeakerActor->GetActorLocation(), ResolvedTarget->GetActorLocation());
	constexpr float MaxReportDistanceCm = 450.0f;
	if (OutDistanceCm > MaxReportDistanceCm)
	{
		OutErrorCode = TEXT("TooFarFromTarget");
		OutErrorMessage = FString::Printf(
			TEXT("Target '%s' is %.0fcm away (>%.0fcm); MoveTo target first before reporting."),
			*TargetStr,
			OutDistanceCm,
			MaxReportDistanceCm);
		return false;
	}

	UEGA_AgentComponent* SpeakerAgent = SpeakerActor->FindComponentByClass<UEGA_AgentComponent>();
	if (IsValid(SpeakerAgent))
	{
		SpeakerAgent->Multicast_BroadcastSpeechSentence(CleanSpeech, EEGA_FaceEmotion::Joy, 0);
	}

	if (bTargetIsPlayer)
	{
		OnNPCProactiveReportToPlayerNative.Broadcast(SpeakerActor, ResolvedTarget, CleanSpeech);
		return true;
	}

	StartMultiTurnNPCDialogue(SpeakerActor, ResolvedTarget, CleanSpeech, FName(TEXT("report")), 2);
	return true;
}

bool UEGA_HarnessWorldSubsystem::NotifyTaskCheckpointImmediate(
	FName NPCId,
	FName TriggerCategory,
	const FString& TriggerDetail,
	float Urgency01)
{
	if (!HasHarnessAuthority() || NPCId.IsNone()) return false;

	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	const bool bCanRunReAct = Config.CoreAndTier.bEnableEmergentAgentEngine
		&& Config.CoreAndTier.ActiveTier != EEGA_HardwareTier::Tier0_PureStateTree
		&& Config.bEnableMultiStepReActEngine;

	const float HighUrgency = FMath::Clamp(FMath::Max(Urgency01, 0.92f), 0.92f, 1.0f);
	UEGA_AgentComponent* AgentComp = EGA_HarnessInternal::FindAgentComponentByNPCId(GetWorld(), NPCId);
	if (IsValid(AgentComp))
	{
		if (AgentComp->GetIncapacitationState() != EEGA_CombatIncapacitationState::Active)
		{
			AgentComp->SetAwaitingDeliberation(false);
			return false;
		}
		if (IsNPCCombatLLMSuspended(NPCId, AgentComp->GetOwner(), AgentComp))
		{
			AgentComp->SetAwaitingDeliberation(false);
			return false;
		}
		if (!bCanRunReAct)
		{
			AgentComp->SetAwaitingDeliberation(false);
		}
		else if (!AgentComp->IsInActiveDialogue() && !IsNPCInPeerDialogue(NPCId))
		{
			AgentComp->SetAwaitingDeliberation(true, FString::Printf(TEXT("Checkpoint:%s"), *TriggerCategory.ToString()));
		}
	}

	const bool bEnqueued = NotifyMotivationIgnition(NPCId, TriggerCategory, TriggerDetail, HighUrgency);
	if (!bCanRunReAct) return bEnqueued;

	const bool bDispatchedNow = DispatchImmediateAutonomousWake(NPCId);
	return bDispatchedNow || bEnqueued;
}

bool UEGA_HarnessWorldSubsystem::DispatchImmediateAutonomousWake(FName NPCId)
{
	if (!HasHarnessAuthority() || NPCId.IsNone()) return false;

	UEGA_AgentComponent* AgentComp = EGA_HarnessInternal::FindAgentComponentByNPCId(GetWorld(), NPCId);
	const FEGA_FeatureConfig Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine
		|| Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree
		|| !Config.bEnableMultiStepReActEngine)
	{
		if (IsValid(AgentComp)) AgentComp->SetAwaitingDeliberation(false);
		return false;
	}
	if (InFlightAutonomousDeliberationNPCIds.Contains(NPCId)) return true;

	if (!IsValid(AgentComp)
		|| AgentComp->GetIncapacitationState() != EEGA_CombatIncapacitationState::Active
		|| IsNPCCombatLLMSuspended(NPCId, AgentComp->GetOwner(), AgentComp)
		|| AgentComp->IsInActiveDialogue()
		|| IsNPCInPeerDialogue(NPCId))
	{
		if (IsValid(AgentComp)) AgentComp->SetAwaitingDeliberation(false);
		return false;
	}

	FName TriggerCat = FName(TEXT("TaskCheckpointWake"));
	FString TriggerDetail = TEXT("Immediate task checkpoint continuation");
	for (int32 Idx = 0; Idx < PendingMotivationIgnitions.Num(); ++Idx)
	{
		if (PendingMotivationIgnitions[Idx].NPCId != NPCId) continue;
		TriggerCat = PendingMotivationIgnitions[Idx].TriggerCategory;
		TriggerDetail = PendingMotivationIgnitions[Idx].TriggerDetail;
		PendingMotivationIgnitions.RemoveAt(Idx);
		break;
	}

	const FGuid LoopId = RunAutonomousReActDeliberation(AgentComp, TriggerCat, TriggerDetail);
	if (!LoopId.IsValid())
	{
		AgentComp->SetAwaitingDeliberation(false);
		return false;
	}
	return true;
}

bool UEGA_HarnessWorldSubsystem::IsPeerDialogueSessionActive(const FGuid& SessionId) const
{
	if (!SessionId.IsValid()) return false;
	const FEGA_NPCDialogueSession* Session = ActiveNPCDialogueSessions.Find(SessionId);
	return Session != nullptr && !Session->bEnded;
}

AActor* UEGA_HarnessWorldSubsystem::GetActivePeerDialoguePartner(FName NPCId) const
{
	if (NPCId.IsNone()) return nullptr;
	for (const TPair<FGuid, FEGA_NPCDialogueSession>& Pair : ActiveNPCDialogueSessions)
	{
		const FEGA_NPCDialogueSession& Session = Pair.Value;
		if (Session.bEnded) continue;
		if (Session.InitiatorNPCId == NPCId) return Session.ListenerActor.Get();
		if (Session.ListenerNPCId == NPCId) return Session.InitiatorActor.Get();
	}
	return nullptr;
}

void UEGA_HarnessWorldSubsystem::RefreshLiveSlot6ContextForReActStep(
	UEGA_AgentComponent* AgentComp,
	AActor* InterlocutorActor,
	FEGA_PromptAssemblyContext& InOutPromptCtx) const
{
	if (!IsValid(AgentComp)) return;

	const FName NPCId = AgentComp->ResolveEffectiveNPCId();
	const FName SubjectKey = !InOutPromptCtx.SubjectRelation.SubjectKey.IsNone()
		? InOutPromptCtx.SubjectRelation.SubjectKey
		: AgentComp->GetActiveDialogueSubjectKey();

	// 1. Re-sample live physical posture & nearby SmartObjects (eliminates stale Step-1 stock/occupancy!)
	InOutPromptCtx.CurrentPostureSummary = AgentComp->FormatCurrentPostureSummary();
	InOutPromptCtx.NearbyAffordanceSummaries = AgentComp->GatherNearbySmartObjectAffordances(1800.0f, 8);

	// 2. Refresh live host wallet/inventory/equipment/shop Slot 6 lines (prefer dedicated RC-5 hook; avoid double work!)
	TArray<FString> RefreshedHostLines;
	if (OnLiveSlot6RefreshRequestedNative.IsBound())
	{
		OnLiveSlot6RefreshRequestedNative.Broadcast(AgentComp->GetOwner(), InterlocutorActor, RefreshedHostLines);
	}
	else if (UEGA_AgentComponent::OnGatherGlobalDialogueContext().IsBound())
	{
		UEGA_AgentComponent::OnGatherGlobalDialogueContext().Broadcast(AgentComp->GetOwner(), InterlocutorActor, RefreshedHostLines);
	}
	for (const FString& Line : RefreshedHostLines)
	{
		const FString Trimmed = Line.TrimStartAndEnd();
		if (!Trimmed.IsEmpty()) InOutPromptCtx.NearbyAffordanceSummaries.AddUnique(Trimmed);
	}

	// 3. Refresh live physiological needs + TimeWeather summary
	const FString TimeStr = TimeWeatherPort.GetInterface()
		? TimeWeatherPort.GetInterface()->FormatTimeWeatherCompact()
		: FString();
	const FString NeedsStr = AgentComp->VitalNeeds.FormatNeedsCompact();
	InOutPromptCtx.DailyRhythmAndNeedsSummary = !TimeStr.IsEmpty()
		? FString::Printf(TEXT("%s | %s"), *TimeStr, *NeedsStr)
		: NeedsStr;

	// 4. Refresh live first-class [ActiveTasks] & legacy [ActiveGoals] + SimGAS SocialGraph summary
	InOutPromptCtx.ActiveTasksSummary = AgentComp->HasOpenAgentTasks()
		? AgentComp->FormatCompactActiveTasksPrompt(350)
		: FString();
	InOutPromptCtx.ActiveGoalsSummary = AgentComp->HasActiveOpenGoals()
		? AgentComp->FormatActiveGoalsCompact()
		: FString();
	InOutPromptCtx.SocialGraphSummary = EGA_HarnessInternal::FormatSocialGraphSummaryForContext(
		GetWorld(),
		NPCId,
		SubjectKey);
}

int32 UEGA_HarnessWorldSubsystem::NotifyPlayerKnockedOutInWorld(
	AActor* DownedPlayerActor,
	AActor* AttackerActor,
	float PerceptionRadiusCm)
{
	if (!HasHarnessAuthority() || !IsValid(DownedPlayerActor)) return 0;
	UWorld* World = GetWorld();
	if (!IsValid(World)) return 0;

	const float SafeRadiusCm = FMath::Max(100.0f, PerceptionRadiusCm);
	const FVector PlayerLoc = DownedPlayerActor->GetActorLocation();

	FName CanonicalPlayerId = FName(TEXT("Player_Local"));
	if (const APawn* DownedPawn = Cast<APawn>(DownedPlayerActor))
	{
		if (const APlayerState* PS = DownedPawn->GetPlayerState())
		{
			const int32 NumericPlayerId = PS->GetPlayerId();
			if (NumericPlayerId > 0)
			{
				CanonicalPlayerId = FName(*FString::Printf(TEXT("Player_%d"), NumericPlayerId));
			}
		}
	}

	FName AttackerNPCId = NAME_None;
	FString AttackerLabel = TEXT("Unknown");
	if (IsValid(AttackerActor))
	{
		if (const UEGA_AgentComponent* AttackerAgent = AttackerActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			AttackerNPCId = AttackerAgent->ResolveEffectiveNPCId();
			AttackerLabel = !AttackerNPCId.IsNone() ? AttackerNPCId.ToString() : AttackerActor->GetName();
		}
		else if (const APawn* AttackerPawn = Cast<APawn>(AttackerActor); IsValid(AttackerPawn) && AttackerPawn->IsPlayerControlled())
		{
			AttackerLabel = TEXT("Player_Local");
		}
		else
		{
			AttackerLabel = AttackerActor->GetName();
		}
	}

	UEGA_MemorySubsystem* MemSub = ResolveMemorySubsystem();
	const int32 CurrentDay = (IsValid(MemSub) && MemSub->IsMemorySystemEnabled())
		? FMath::Max(1, MemSub->GetCurrentDayIndex())
		: 1;

	int32 AlertedCount = 0;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Candidate = *It;
		if (!IsValid(Candidate) || Candidate == DownedPlayerActor) continue;
		UEGA_AgentComponent* AgentComp = Candidate->FindComponentByClass<UEGA_AgentComponent>();
		if (!IsValid(AgentComp) || !AgentComp->HasAgentAuthority()) continue;
		if (AgentComp->GetIncapacitationState() != EEGA_CombatIncapacitationState::Active) continue;
		if (AgentComp->GetReplicatedPosture() == EEGA_NPCPosture::Sleeping) continue;

		const float DistCm = FVector::Dist(PlayerLoc, Candidate->GetActorLocation());
		if (DistCm > SafeRadiusCm) continue;

		const FName NPCId = AgentComp->ResolveEffectiveNPCId();
		if (NPCId.IsNone()) continue;

		const bool bWitnessIsAttacker = (Candidate == AttackerActor)
			|| (!AttackerNPCId.IsNone() && NPCId == AttackerNPCId);

		// EGA v5.0.2 [P1-4]: Require real direct line-of-sight (unless witness is the attacker themselves)
		// so NPCs behind solid interior walls never record FirstHandWitnessed / Confidence=1.0 through walls!
		if (!bWitnessIsAttacker
			&& !IsTargetWithinSensorySight(Candidate, NPCId, DownedPlayerActor, PlayerLoc, FGameplayTag()))
		{
			continue;
		}
		const FString Detail = bWitnessIsAttacker
			? FString::Printf(
				TEXT("%s (Player_Local) is KnockedOut in place after you subdued them in combat; handle legal fine/confiscation or stand down without hunting an external attacker."),
				*CanonicalPlayerId.ToString())
			: FString::Printf(
				TEXT("%s (Player_Local) is KnockedOut in place nearby (attacker=%s); inspect situation or act per own values/role."),
				*CanonicalPlayerId.ToString(),
				*AttackerLabel);

		if (IsValid(MemSub) && MemSub->IsMemorySystemEnabled())
		{
			FEGA_EpisodicMemorySlot WitnessSlot;
			WitnessSlot.EventId = FString::Printf(TEXT("PlayerKO_%s_%d"), *NPCId.ToString(), static_cast<int32>(FMath::RoundToInt(ResolveWorldTimeSeconds())));
			WitnessSlot.NPCId = NPCId;
			WitnessSlot.SubjectKey = CanonicalPlayerId;
			WitnessSlot.SourceNPCId = NPCId;
			WitnessSlot.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
			WitnessSlot.SourceCredibilityWeight = 1.0f;
			WitnessSlot.InitialImportance = 78.0f;
			WitnessSlot.CurrentRetentionScore = 78.0f;
			WitnessSlot.CreatedDay = CurrentDay;
			WitnessSlot.LastReinforcedDay = CurrentDay;
			WitnessSlot.SummaryText = bWitnessIsAttacker
				? FString::Printf(TEXT("刚在冲突中将%s制服放倒，对方目前在原地昏迷。"), *CanonicalPlayerId.ToString())
				: FString::Printf(TEXT("亲眼看到%s在附近（约%.0f米）倒地昏迷。"), *CanonicalPlayerId.ToString(), DistCm / 100.0f);
			MemSub->RecordEpisodicMemory(NPCId, WitnessSlot);

			// EGA v5 Seam 1: Record direct 1.0 sensory sight of Player KnockedOut (preserves Scenario 24A parity!).
			FEGA_PerceivedWorldFact KoFact;
			KoFact.ObserverNPCId = NPCId;
			KoFact.SubjectId = CanonicalPlayerId;
			KoFact.FactKey = FName(TEXT("location_state"));
			KoFact.SourceEntityId = NPCId;
			KoFact.ObservedValue = TEXT("KnockedOut@direct_sight");
			KoFact.ObservedSimHours = GetCurrentAuthoritativeSimTimeHours();
			KoFact.Confidence01 = 1.0f;
			KoFact.LastKnownLocation = PlayerLoc;
			KoFact.bHasLastKnownLocation = true;
			MemSub->RecordPerceivedWorldFact(NPCId, KoFact);
		}

		if (NotifyMotivationIgnition(NPCId, FName(TEXT("PlayerKnockedOut")), Detail, 0.94f))
		{
			++AlertedCount;
		}
	}

	return AlertedCount;
}

EEGA_CombatIncapacitationState UEGA_HarnessWorldSubsystem::ResolveActorIncapacitationState(const AActor* Actor) const
{
	if (!IsValid(Actor)) return EEGA_CombatIncapacitationState::Active;

	if (const IEGA_CombatEscalationPort* CombatPort = CombatEscalationPort.GetInterface())
	{
		const EEGA_CombatIncapacitationState PortState = CombatPort->GetIncapacitationState(Actor);
		if (PortState != EEGA_CombatIncapacitationState::Active) return PortState;
	}

	if (const UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>())
	{
		return AgentComp->GetIncapacitationState();
	}

	return EEGA_CombatIncapacitationState::Active;
}

void UEGA_HarnessWorldSubsystem::CaptureAllAgentTasksToSaveGame(UEGA_MemorySaveGame* SaveGameObj) const
{
	if (!IsValid(SaveGameObj)) return;
	SaveGameObj->SavedAgentTasks.Reset();
	SaveGameObj->SaveSchemaVersion = UEGA_MemorySaveGame::CurrentSaveSchemaVersion;

	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		const AActor* Actor = *It;
		if (!IsValid(Actor)) continue;
		const UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>();
		if (!IsValid(AgentComp)) continue;

		const FName NPCId = AgentComp->ResolveEffectiveNPCId();
		if (NPCId.IsNone()) continue;

		TArray<FEGA_AgentTask> Tasks;
		AgentComp->ExportTasksForSaveGame(Tasks);
		if (Tasks.IsEmpty()) continue;

		FEGA_SavedAgentTasksRecord Record;
		Record.NPCId = NPCId;
		Record.Tasks = MoveTemp(Tasks);
		SaveGameObj->SavedAgentTasks.Add(MoveTemp(Record));
	}
}

void UEGA_HarnessWorldSubsystem::RestoreAllAgentTasksFromSaveGame(const UEGA_MemorySaveGame* SaveGameObj)
{
	if (!HasHarnessAuthority() || !IsValid(SaveGameObj)) return;
	if (SaveGameObj->SaveSchemaVersion < 2) return;

	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	TMap<FName, const TArray<FEGA_AgentTask>*> TasksByNPC;
	TasksByNPC.Reserve(SaveGameObj->SavedAgentTasks.Num());
	for (const FEGA_SavedAgentTasksRecord& Record : SaveGameObj->SavedAgentTasks)
	{
		if (!Record.NPCId.IsNone()) TasksByNPC.Add(Record.NPCId, &Record.Tasks);
	}

	static const TArray<FEGA_AgentTask> EmptyTasks;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor)) continue;
		UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>();
		if (!IsValid(AgentComp)) continue;

		const FName NPCId = AgentComp->ResolveEffectiveNPCId();
		if (const TArray<FEGA_AgentTask>* const* FoundTasks = TasksByNPC.Find(NPCId); FoundTasks && *FoundTasks)
		{
			AgentComp->RestoreTasksFromSaveGame(**FoundTasks);
		}
		else
		{
			// Reloading an earlier v2 save clears any future-timeline tasks on NPCs absent from that snapshot!
			AgentComp->RestoreTasksFromSaveGame(EmptyTasks);
		}
	}
}

bool UEGA_HarnessWorldSubsystem::QueryConversationStateForActor(
	const AActor* Actor,
	FEGA_ConversationStateSnapshot& OutState) const
{
	OutState = FEGA_ConversationStateSnapshot();
	if (!IsValid(Actor)) return false;

	if (const UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>())
	{
		const FName NPCId = AgentComp->ResolveEffectiveNPCId();
		if (AgentComp->IsInActiveDialogue())
		{
			OutState.bInDialogue = true;
			OutState.bIsPeerDialogue = false;
			OutState.InterlocutorId = AgentComp->GetActiveDialogueSubjectKey();
			OutState.InterlocutorActor = AgentComp->GetDialogueInterlocutorActor();
			OutState.bBlockingMode = AgentComp->IsActiveDialogueBlockingMode();
			OutState.bPaused = AgentComp->IsActiveDialoguePaused();
			OutState.InjectedOptions = AgentComp->GetLastSuggestedPlayerOptions();
			if (const FNPCContextRuntimeState* NPCState = NPCContextStates.Find(NPCId))
			{
				if (const TArray<FEGA_DialogueTurnRecord>* Hist = NPCState->SlidingHistoryBySubject.Find(OutState.InterlocutorId))
				{
					OutState.TurnCount = Hist->Num();
				}
				else
				{
					OutState.TurnCount = NPCState->CompletedTurnCounter;
				}
			}
			return true;
		}

		for (const TPair<FGuid, FEGA_NPCDialogueSession>& Pair : ActiveNPCDialogueSessions)
		{
			const FEGA_NPCDialogueSession& Session = Pair.Value;
			if (Session.bEnded) continue;
			if (Session.InitiatorNPCId == NPCId)
			{
				OutState.bInDialogue = true;
				OutState.bIsPeerDialogue = true;
				OutState.ActiveSessionId = Pair.Key;
				OutState.InterlocutorId = Session.ListenerNPCId;
				OutState.InterlocutorActor = Session.ListenerActor;
				OutState.TurnCount = Session.CurrentTurnIndex;
				return true;
			}
			if (Session.ListenerNPCId == NPCId)
			{
				OutState.bInDialogue = true;
				OutState.bIsPeerDialogue = true;
				OutState.ActiveSessionId = Pair.Key;
				OutState.InterlocutorId = Session.InitiatorNPCId;
				OutState.InterlocutorActor = Session.InitiatorActor;
				OutState.TurnCount = Session.CurrentTurnIndex;
				return true;
			}
		}
		return true;
	}

	// Symmetric Player-side lookup: check if any living NPC is actively conversing with this Player actor
	UWorld* World = GetWorld();
	if (!IsValid(World)) return false;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		const AActor* Candidate = *It;
		if (!IsValid(Candidate) || Candidate == Actor) continue;
		const UEGA_AgentComponent* AgentComp = Candidate->FindComponentByClass<UEGA_AgentComponent>();
		if (!IsValid(AgentComp) || !AgentComp->IsInActiveDialogue()) continue;
		if (AgentComp->GetDialogueInterlocutorActor() != Actor) continue;

		OutState.bInDialogue = true;
		OutState.bIsPeerDialogue = false;
		OutState.InterlocutorId = AgentComp->ResolveEffectiveNPCId();
		OutState.InterlocutorActor = const_cast<AActor*>(Candidate);
		OutState.bBlockingMode = AgentComp->IsActiveDialogueBlockingMode();
		OutState.bPaused = AgentComp->IsActiveDialoguePaused();
		OutState.InjectedOptions = AgentComp->GetLastSuggestedPlayerOptions();
		return true;
	}
	return true;
}

bool UEGA_HarnessWorldSubsystem::EndActiveConversationForActor(
	AActor* SpeakerActor,
	const FString& FarewellNote,
	float BubbleHoldSeconds)
{
	if (!HasHarnessAuthority() || !IsValid(SpeakerActor)) return false;
	const FString CleanFarewell = FEGA_PromptAssembler::SanitizeSpokenSpeech(FarewellNote, 80);
	const float SafeHoldSeconds = FMath::Max(0.0f, BubbleHoldSeconds);

	UEGA_AgentComponent* AgentComp = SpeakerActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp))
	{
		// Symmetric Player-side fallback: release any NPC currently locked in active dialogue with this Player actor.
		UWorld* World = GetWorld();
		if (!IsValid(World)) return false;
		bool bReleasedAny = false;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == SpeakerActor) continue;
			UEGA_AgentComponent* OtherAgent = Candidate->FindComponentByClass<UEGA_AgentComponent>();
			if (!IsValid(OtherAgent) || !OtherAgent->IsInActiveDialogue()) continue;
			if (OtherAgent->GetDialogueInterlocutorActor() != SpeakerActor) continue;
			if (EndActiveConversationForActor(Candidate, CleanFarewell, SafeHoldSeconds)) bReleasedAny = true;
		}
		return bReleasedAny;
	}

	const FName NPCId = AgentComp->ResolveEffectiveNPCId();
	bool bEndedAny = false;

	if (!CleanFarewell.IsEmpty())
	{
		AgentComp->Multicast_BroadcastSpeechSentence(
			CleanFarewell,
			AgentComp->GetReplicatedEmbodiment().FaceEmotion,
			AgentComp->GetReplicatedEmbodiment().EmbodimentSequence);
	}

	if (AgentComp->IsInActiveDialogue())
	{
		AActor* Interlocutor = AgentComp->GetDialogueInterlocutorActor();
		AgentComp->ClearActiveDialogueSession(Interlocutor);
		if (APawn* SpeakerPawn = Cast<APawn>(SpeakerActor))
		{
			if (AAIController* SpeakerAIC = Cast<AAIController>(SpeakerPawn->GetController()))
			{
				SpeakerAIC->ClearFocus(EAIFocusPriority::Gameplay);
			}
		}
		if (IsValid(Interlocutor))
		{
			if (UEGA_AgentComponent* PeerInterlocutorAgent = Interlocutor->FindComponentByClass<UEGA_AgentComponent>())
			{
				if (PeerInterlocutorAgent->IsInActiveDialogue() && PeerInterlocutorAgent->GetDialogueInterlocutorActor() == SpeakerActor)
				{
					PeerInterlocutorAgent->ClearActiveDialogueSession(SpeakerActor);
					if (APawn* PeerPawn = Cast<APawn>(Interlocutor))
					{
						if (AAIController* PeerAIC = Cast<AAIController>(PeerPawn->GetController()))
						{
							PeerAIC->ClearFocus(EAIFocusPriority::Gameplay);
						}
					}
					PeerInterlocutorAgent->OnConversationReleaseRequested.Broadcast(Interlocutor, SpeakerActor, TEXT(""), 0.0f);
					PeerInterlocutorAgent->Multicast_NotifyDialogueSelfEnded(
						PeerInterlocutorAgent->ResolveEffectiveNPCId(),
						SpeakerActor,
						/*bImmediateUrgent=*/true,
						TEXT("sdq_end_conversation_peer_release"));
				}
			}
		}
		if (IEGA_DialoguePresentationPort* PresPort = DialoguePresentationPort.GetInterface())
		{
			PresPort->ReleaseConversationLockKeepBubble(SpeakerActor, Interlocutor, CleanFarewell, SafeHoldSeconds);
		}
		OnConversationReleaseRequestedNative.Broadcast(SpeakerActor, Interlocutor, CleanFarewell, SafeHoldSeconds);
		AgentComp->OnConversationReleaseRequested.Broadcast(SpeakerActor, Interlocutor, CleanFarewell, SafeHoldSeconds);
		AgentComp->Multicast_NotifyDialogueSelfEnded(NPCId, Interlocutor, /*bImmediateUrgent=*/SafeHoldSeconds <= 0.01f, TEXT("sdq_end_conversation"));
		bEndedAny = true;
	}

	TArray<FGuid> PeerSessionIdsToEnd;
	for (const TPair<FGuid, FEGA_NPCDialogueSession>& Pair : ActiveNPCDialogueSessions)
	{
		if (!Pair.Value.bEnded && (Pair.Value.InitiatorNPCId == NPCId || Pair.Value.ListenerNPCId == NPCId))
		{
			PeerSessionIdsToEnd.Add(Pair.Key);
		}
	}
	for (const FGuid& PeerId : PeerSessionIdsToEnd)
	{
		FinalizeNPCDialogueSession(PeerId, TEXT("ExplicitEndConversation"), TEXT("none"), TEXT(""));
		bEndedAny = true;
	}

	return bEndedAny;
}

bool UEGA_HarnessWorldSubsystem::InjectDialogueOptionsForActor(
	AActor* SpeakerActor,
	AActor* TargetPlayer,
	const TArray<FString>& Options,
	const FString& PromptHint)
{
	if (!HasHarnessAuthority() || !IsValid(SpeakerActor)) return false;

	TArray<FString> Cleaned;
	Cleaned.Reserve(3);
	for (const FString& RawOpt : Options)
	{
		FString Opt = RawOpt.TrimStartAndEnd();
		Opt.ReplaceInline(TEXT("\r"), TEXT(" "));
		Opt.ReplaceInline(TEXT("\n"), TEXT(" "));
		if (Opt.IsEmpty()) continue;
		if (Opt.Len() > 26) Opt = Opt.Left(26);
		Cleaned.AddUnique(MoveTemp(Opt));
		if (Cleaned.Num() >= 3) break;
	}
	if (Cleaned.IsEmpty()) return false;

	UEGA_AgentComponent* AgentComp = SpeakerActor->FindComponentByClass<UEGA_AgentComponent>();
	if (IsValid(AgentComp))
	{
		AgentComp->SetSuggestedPlayerOptionsAuthoritative(Cleaned);
		if (!IsValid(TargetPlayer)) TargetPlayer = AgentComp->GetDialogueInterlocutorActor();
	}

	if (IEGA_DialoguePresentationPort* PresPort = DialoguePresentationPort.GetInterface())
	{
		PresPort->InjectRuntimeDialogueOptions(SpeakerActor, TargetPlayer, Cleaned, PromptHint);
	}
	OnDialogueOptionsInjectedNative.Broadcast(SpeakerActor, TargetPlayer, Cleaned, PromptHint);
	return true;
}

bool UEGA_HarnessWorldSubsystem::InjectStructuredDialogueOptionsForActor(
	AActor* SpeakerActor,
	AActor* TargetPlayer,
	const TArray<FEGA_QuickReplyOption>& StructuredOptions,
	const FString& PromptHint)
{
	if (!HasHarnessAuthority() || !IsValid(SpeakerActor)) return false;

	TArray<FEGA_QuickReplyOption> CleanedOptions;
	TArray<FString> CleanedLabels;
	CleanedOptions.Reserve(3);
	CleanedLabels.Reserve(3);

	for (const FEGA_QuickReplyOption& RawOpt : StructuredOptions)
	{
		FString LabelStr = RawOpt.Label.ToString().TrimStartAndEnd();
		LabelStr.ReplaceInline(TEXT("\r"), TEXT(" "));
		LabelStr.ReplaceInline(TEXT("\n"), TEXT(" "));
		if (LabelStr.IsEmpty()) continue;
		if (LabelStr.Len() > 26) LabelStr = LabelStr.Left(26);
		if (CleanedLabels.Contains(LabelStr)) continue;

		FEGA_QuickReplyOption CleanOpt = RawOpt;
		CleanOpt.Label = FText::FromString(LabelStr);
		FString CleanSpoken = RawOpt.SpokenText.TrimStartAndEnd();
		CleanSpoken.ReplaceInline(TEXT("\r"), TEXT(" "));
		CleanSpoken.ReplaceInline(TEXT("\n"), TEXT(" "));
		CleanOpt.SpokenText = CleanSpoken.IsEmpty() ? LabelStr : CleanSpoken.Left(64);
		CleanedLabels.Add(LabelStr);
		CleanedOptions.Add(MoveTemp(CleanOpt));
		if (CleanedOptions.Num() >= 3) break;
	}
	if (CleanedOptions.IsEmpty()) return false;

	UEGA_AgentComponent* AgentComp = SpeakerActor->FindComponentByClass<UEGA_AgentComponent>();
	if (IsValid(AgentComp))
	{
		AgentComp->SetSuggestedPlayerOptionsAuthoritative(CleanedLabels);
		if (!IsValid(TargetPlayer)) TargetPlayer = AgentComp->GetDialogueInterlocutorActor();
	}

	if (IEGA_DialoguePresentationPort* PresPort = DialoguePresentationPort.GetInterface())
	{
		PresPort->InjectStructuredDialogueOptions(SpeakerActor, TargetPlayer, CleanedOptions, PromptHint);
	}
	OnStructuredDialogueOptionsInjectedNative.Broadcast(SpeakerActor, TargetPlayer, CleanedOptions, PromptHint);
	OnDialogueOptionsInjectedNative.Broadcast(SpeakerActor, TargetPlayer, CleanedLabels, PromptHint);
	return true;
}

bool UEGA_HarnessWorldSubsystem::SetActiveDialogueModeForActor(
	AActor* SpeakerActor,
	AActor* TargetPlayer,
	bool bBlockingMode,
	bool bPaused)
{
	if (!HasHarnessAuthority() || !IsValid(SpeakerActor)) return false;
	UEGA_AgentComponent* AgentComp = SpeakerActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp)) return false;

	if (!IsValid(TargetPlayer)) TargetPlayer = AgentComp->GetDialogueInterlocutorActor();
	AgentComp->SetActiveDialogueModeFlagsAuthoritative(bBlockingMode, bPaused);

	if (IEGA_DialoguePresentationPort* PresPort = DialoguePresentationPort.GetInterface())
	{
		PresPort->SetActiveDialogueMode(SpeakerActor, TargetPlayer, bBlockingMode, bPaused);
	}
	OnDialogueModeChangedNative.Broadcast(SpeakerActor, TargetPlayer, bBlockingMode, bPaused);
	return true;
}

bool UEGA_HarnessWorldSubsystem::ForceStartInterrogationForActor(
	AActor* GuardActor,
	AActor* TargetActor,
	const FString& OpeningLine,
	const TArray<FString>& Options,
	bool bBlockingMode,
	FString* OutErrorCode)
{
	auto Fail = [OutErrorCode](const TCHAR* Code) -> bool
	{
		if (OutErrorCode) *OutErrorCode = Code;
		return false;
	};

	if (!HasHarnessAuthority() || !IsValid(GuardActor) || !IsValid(TargetActor)) return Fail(TEXT("InvalidArguments"));
	if (GuardActor == TargetActor) return Fail(TEXT("CannotInterrogateSelf"));

	constexpr float MaxInterrogationDistanceCm = 600.0f;
	const float Dist2D = FVector::Dist2D(GuardActor->GetActorLocation(), TargetActor->GetActorLocation());
	if (Dist2D > MaxInterrogationDistanceCm) return Fail(TEXT("TargetTooFarForInterrogation"));

	if (ResolveActorIncapacitationState(GuardActor) != EEGA_CombatIncapacitationState::Active)
	{
		return Fail(TEXT("CallerIncapacitated"));
	}
	if (ResolveActorIncapacitationState(TargetActor) == EEGA_CombatIncapacitationState::PermanentlyDead)
	{
		return Fail(TEXT("TargetDead"));
	}

	UEGA_AgentComponent* GuardAgent = GuardActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(GuardAgent)) return Fail(TEXT("NoAgentComponent"));

	const FName GuardId = GuardAgent->ResolveEffectiveNPCId();

	// ForceInterrupt: terminate any unrelated peer conversations on Guard or Target first!
	TArray<FGuid> SessionsToPreempt;
	UEGA_AgentComponent* TargetAgent = TargetActor->FindComponentByClass<UEGA_AgentComponent>();
	const FName TargetNPCId = IsValid(TargetAgent) ? TargetAgent->ResolveEffectiveNPCId() : NAME_None;
	for (const TPair<FGuid, FEGA_NPCDialogueSession>& Pair : ActiveNPCDialogueSessions)
	{
		const FEGA_NPCDialogueSession& S = Pair.Value;
		if (S.bEnded) continue;
		const bool bInvolvesGuard = (S.InitiatorNPCId == GuardId || S.ListenerNPCId == GuardId);
		const bool bInvolvesTarget = (!TargetNPCId.IsNone() && (S.InitiatorNPCId == TargetNPCId || S.ListenerNPCId == TargetNPCId));
		if (bInvolvesGuard || bInvolvesTarget) SessionsToPreempt.Add(Pair.Key);
	}
	for (const FGuid& PreemptId : SessionsToPreempt)
	{
		FinalizeNPCDialogueSession(PreemptId, TEXT("PreemptedByGuardInterrogation"), TEXT("none"), TEXT(""));
	}

	// Also release any unrelated 1-on-1 active dialogue locks involving Guard or Target (e.g. Target talking to another NPC)
	if (GuardAgent->IsInActiveDialogue() && GuardAgent->GetDialogueInterlocutorActor() != TargetActor)
	{
		EndActiveConversationForActor(GuardActor, TEXT(""), 0.0f);
	}
	if (IsValid(TargetAgent) && TargetAgent->IsInActiveDialogue() && TargetAgent->GetDialogueInterlocutorActor() != GuardActor)
	{
		EndActiveConversationForActor(TargetActor, TEXT(""), 0.0f);
	}
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == GuardActor || Candidate == TargetActor) continue;
			UEGA_AgentComponent* OtherAgent = Candidate->FindComponentByClass<UEGA_AgentComponent>();
			if (!IsValid(OtherAgent) || !OtherAgent->IsInActiveDialogue()) continue;
			AActor* OtherInterlocutor = OtherAgent->GetDialogueInterlocutorActor();
			if (OtherInterlocutor == TargetActor || OtherInterlocutor == GuardActor)
			{
				EndActiveConversationForActor(Candidate, TEXT(""), 0.0f);
			}
		}
	}

	// Halt Guard & Target AI locomotion and orient them to face each other
	auto StopAndFace = [](AActor* A, const AActor* B)
	{
		if (!IsValid(A) || !IsValid(B)) return;
		if (APawn* PawnA = Cast<APawn>(A))
		{
			if (AAIController* AIC = Cast<AAIController>(PawnA->GetController()))
			{
				AIC->StopMovement();
				AIC->SetFocus(const_cast<AActor*>(B), EAIFocusPriority::Gameplay);
			}
		}
		const FVector Dir = (B->GetActorLocation() - A->GetActorLocation()).GetSafeNormal2D();
		if (!Dir.IsNearlyZero()) A->SetActorRotation(FRotator(0.0f, Dir.Rotation().Yaw, 0.0f));
	};
	StopAndFace(GuardActor, TargetActor);
	if (IsValid(TargetAgent)) StopAndFace(TargetActor, GuardActor);

	const APawn* TargetPawn = Cast<APawn>(TargetActor);
	const bool bTargetIsPlayer = IsValid(TargetPawn) && TargetPawn->IsPlayerControlled();
	const FName TargetSubjectKey = bTargetIsPlayer
		? FName(TEXT("Player_Local"))
		: (!TargetNPCId.IsNone() ? TargetNPCId : FName(*TargetActor->GetName()));

	// Lock Guard into formal interrogation dialogue session
	GuardAgent->SetActiveDialogueSession(TargetActor, TargetSubjectKey, /*bPauseActionPlan=*/true);
	GuardAgent->SetActiveDialogueModeFlagsAuthoritative(bBlockingMode, /*bPaused=*/false);
	if (IsValid(TargetAgent))
	{
		TargetAgent->SetActiveDialogueSession(GuardActor, GuardId, /*bPauseActionPlan=*/true);
		TargetAgent->SetActiveDialogueModeFlagsAuthoritative(bBlockingMode, /*bPaused=*/false);
	}

	TArray<FString> CleanedOptions;
	CleanedOptions.Reserve(3);
	for (const FString& RawOpt : Options)
	{
		FString Opt = RawOpt.TrimStartAndEnd();
		if (Opt.IsEmpty()) continue;
		if (Opt.Len() > 26) Opt = Opt.Left(26);
		CleanedOptions.AddUnique(MoveTemp(Opt));
		if (CleanedOptions.Num() >= 3) break;
	}
	if (CleanedOptions.IsEmpty())
	{
		CleanedOptions = { TEXT("配合搜身"), TEXT("缴纳罚款"), TEXT("这是误会") };
	}
	GuardAgent->SetSuggestedPlayerOptionsAuthoritative(CleanedOptions);

	FString CleanOpening = FEGA_PromptAssembler::SanitizeSpokenSpeech(OpeningLine, 110);
	if (CleanOpening.IsEmpty()) CleanOpening = TEXT("站住！治安官例行盘问，立刻配合检查！");

	GuardAgent->ApplyAuthoritativeEmbodimentState(
		EEGA_FaceEmotion::Anger,
		EEGA_MicroLeakEmotion::None,
		EEGA_GestureIntent::PointFinger,
		TargetSubjectKey);
	GuardAgent->Multicast_BroadcastSpeechSentence(
		CleanOpening,
		EEGA_FaceEmotion::Anger,
		GuardAgent->GetReplicatedEmbodiment().EmbodimentSequence);

	if (IEGA_DialoguePresentationPort* PresPort = DialoguePresentationPort.GetInterface())
	{
		PresPort->ForceStartInterrogationSession(GuardActor, TargetActor, CleanOpening, CleanedOptions, bBlockingMode);
	}
	OnForcedInterrogationStartedNative.Broadcast(GuardActor, TargetActor, CleanOpening, CleanedOptions, bBlockingMode);
	return true;
}

int32 UEGA_HarnessWorldSubsystem::NotifyNoticeBoardQuestPublishedInWorld(
	FName BoardId,
	const FVector& BoardLocation,
	const FString& QuestSummary,
	int32 PromisedRewardGold,
	bool bIsOfficialBounty,
	float PerceptionRadiusCm)
{
	if (!HasHarnessAuthority()) return 0;
	UWorld* World = GetWorld();
	if (!IsValid(World)) return 0;

	const float SafeRadiusCm = FMath::Max(100.0f, PerceptionRadiusCm);
	const FName EffectiveBoardId = BoardId.IsNone() ? FName(TEXT("NoticeBoard")) : BoardId;
	const FString Detail = FString::Printf(
		TEXT("New %s posted on %s (%dg): %s. Inspect via sdq_query_quests if interested."),
		bIsOfficialBounty ? TEXT("bounty") : TEXT("commission"),
		*EffectiveBoardId.ToString(),
		FMath::Max(0, PromisedRewardGold),
		*QuestSummary.Left(80));
	const float Urgency = bIsOfficialBounty ? 0.78f : 0.72f;

	int32 AlertedCount = 0;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Candidate = *It;
		if (!IsValid(Candidate)) continue;
		UEGA_AgentComponent* AgentComp = Candidate->FindComponentByClass<UEGA_AgentComponent>();
		if (!IsValid(AgentComp) || !AgentComp->HasAgentAuthority()) continue;
		if (AgentComp->GetIncapacitationState() != EEGA_CombatIncapacitationState::Active) continue;
		if (AgentComp->GetReplicatedPosture() == EEGA_NPCPosture::Sleeping) continue;
		if (AgentComp->IsInActiveDialogue() || AgentComp->IsInPeerDialogueSession()) continue;

		const float DistCm = FVector::Dist(BoardLocation, Candidate->GetActorLocation());
		if (DistCm > SafeRadiusCm) continue;

		const FName NPCId = AgentComp->ResolveEffectiveNPCId();
		if (NPCId.IsNone()) continue;

		if (NotifyMotivationIgnition(NPCId, FName(TEXT("NoticeBoardUpdated")), Detail, Urgency))
		{
			++AlertedCount;
		}
	}

	return AlertedCount;
}

// ================================================================================================
// EGA v5 Seams 1-4: Epistemic Sight, World Action Receipt Bus, Bilateral Proposals,
// Standing Authorizations, Pending Observations, LOD2+ Symbolic Stepper & SaveGame v3
// ================================================================================================

namespace EGA_V5ContractInternal
{
	static bool IsSpecificInteriorLocationTag(const FGameplayTag& Tag)
	{
		if (!Tag.IsValid()) return false;
		const FString TagStr = Tag.ToString();
		if (TagStr.IsEmpty()) return false;
		static const TCHAR* GenericOutdoorTokens[] = {
			TEXT("Square"), TEXT("TownSquare"), TEXT("Outdoor"), TEXT("Street"),
			TEXT("Road"), TEXT("Wilderness"), TEXT("Market"), TEXT("Plaza"), TEXT("Unspecified"),
			TEXT("Courtyard"), TEXT("Yard"), TEXT("Alley"), TEXT("Garden"), TEXT("Arena")
		};
		for (const TCHAR* Token : GenericOutdoorTokens)
		{
			if (TagStr.EndsWith(Token, ESearchCase::IgnoreCase)) return false;
		}
		return true;
	}

	static bool IsGenericPlayerAlias(const FString& S)
	{
		return S.Equals(TEXT("Player"), ESearchCase::IgnoreCase)
			|| S.Equals(TEXT("Player_Local"), ESearchCase::IgnoreCase)
			|| S.Equals(TEXT("Player_Default"), ESearchCase::IgnoreCase);
	}

	static bool IsAnyPlayerId(const FString& S)
	{
		return IsGenericPlayerAlias(S)
			|| S.StartsWith(TEXT("Player_"), ESearchCase::IgnoreCase)
			|| S.Contains(TEXT("PlayerState"), ESearchCase::IgnoreCase);
	}

	static bool EntityIdsMatch(FName A, FName B)
	{
		if (A == B) return true;
		if (A.IsNone() || B.IsNone()) return false;
		const FString AS = A.ToString();
		const FString BS = B.ToString();
		if (AS.Equals(BS, ESearchCase::IgnoreCase)) return true;
		if (IsAnyPlayerId(AS) && IsAnyPlayerId(BS))
		{
			return IsGenericPlayerAlias(AS) || IsGenericPlayerAlias(BS);
		}
		return false;
	}

	/**
	 * EGA v5.0.2 [P0-1 Core]: Directional caller-to-stored entity match.
	 * A concrete `Player_X` caller may match a legacy generic stored record (`Player`/`Player_Local`/`Player_Default`),
	 * but a generic caller alias MUST NEVER match a concrete `Player_1` stored record (and `Player_1` NEVER matches `Player_2`).
	 */
	static bool DoesCallerMatchStoredEntityId(FName CallerId, FName StoredId)
	{
		if (CallerId == StoredId) return true;
		if (CallerId.IsNone() || StoredId.IsNone()) return false;
		const FString CallerStr = CallerId.ToString();
		const FString StoredStr = StoredId.ToString();
		if (CallerStr.Equals(StoredStr, ESearchCase::IgnoreCase)) return true;
		if (IsAnyPlayerId(CallerStr) && IsAnyPlayerId(StoredStr))
		{
			return IsGenericPlayerAlias(StoredStr);
		}
		return false;
	}

	/** EGA v5.0.2 [P0-6]: Exact or dot-delimited leaf-suffix item tag match (never substring `.Contains()`). */
	static bool ItemIdsMatchExactOrDotLeaf(FName Expected, FName Actual)
	{
		if (Expected.IsNone()) return true;
		if (Actual.IsNone()) return false;
		if (Expected == Actual) return true;
		const FString ExpStr = Expected.ToString();
		const FString ActStr = Actual.ToString();
		if (ActStr.Equals(ExpStr, ESearchCase::IgnoreCase)) return true;
		if (ActStr.EndsWith(FString::Printf(TEXT(".%s"), *ExpStr), ESearchCase::IgnoreCase)) return true;
		if (ExpStr.EndsWith(FString::Printf(TEXT(".%s"), *ActStr), ESearchCase::IgnoreCase)) return true;
		return false;
	}

	static bool IsTradeScopeVerb(FName Verb)
	{
		if (Verb.IsNone()) return false;
		const FString V = Verb.ToString();
		return V.Equals(TEXT("trade"), ESearchCase::IgnoreCase)
			|| V.Equals(TEXT("barter"), ESearchCase::IgnoreCase)
			|| V.Equals(TEXT("transfer"), ESearchCase::IgnoreCase)
			|| V.Equals(TEXT("exchange"), ESearchCase::IgnoreCase);
	}

	static bool IsStationUseVerb(FName Verb)
	{
		if (Verb.IsNone()) return false;
		const FString V = Verb.ToString();
		return V.Equals(TEXT("use"), ESearchCase::IgnoreCase)
			|| V.Equals(TEXT("cook"), ESearchCase::IgnoreCase)
			|| V.Equals(TEXT("bake"), ESearchCase::IgnoreCase)
			|| V.Equals(TEXT("forge"), ESearchCase::IgnoreCase)
			|| V.Equals(TEXT("mill"), ESearchCase::IgnoreCase)
			|| V.Equals(TEXT("brew"), ESearchCase::IgnoreCase)
			|| V.Equals(TEXT("craft"), ESearchCase::IgnoreCase)
			|| V.Equals(TEXT("work"), ESearchCase::IgnoreCase);
	}

	static bool VerbsMatchForAuth(FName AuthVerb, FName RequestedVerb)
	{
		if (AuthVerb.IsNone() || RequestedVerb.IsNone()) return true;
		if (AuthVerb == RequestedVerb || AuthVerb.ToString().Equals(RequestedVerb.ToString(), ESearchCase::IgnoreCase)) return true;
		if (AuthVerb == FName(TEXT("any"))) return true;
		// Strictly isolate station-use authorizations from trade/barter authorizations (never let FacilityAccess authorize item/gold takes!).
		if (AuthVerb.ToString().Equals(TEXT("use"), ESearchCase::IgnoreCase) && IsStationUseVerb(RequestedVerb)) return true;
		if (RequestedVerb.ToString().Equals(TEXT("use"), ESearchCase::IgnoreCase) && IsStationUseVerb(AuthVerb)) return true;
		if (IsTradeScopeVerb(AuthVerb) && IsTradeScopeVerb(RequestedVerb)) return true;
		return false;
	}
}

double UEGA_HarnessWorldSubsystem::GetCurrentAuthoritativeSimTimeHours() const
{
	if (const IEGA_TimeWeatherPort* TW = TimeWeatherPort.GetInterface())
	{
		const FEGA_TimeWeatherSnapshot Snap = TW->GetTimeWeatherSnapshot();
		const int32 DayIdx = FMath::Max(1, TW->GetCurrentDayIndex());
		return static_cast<double>(DayIdx - 1) * 24.0 + static_cast<double>(FMath::Clamp(Snap.HourOfDay, 0.0f, 24.0f));
	}
	if (const UEGA_MemorySubsystem* MemSub = ResolveMemorySubsystem())
	{
		return static_cast<double>(FMath::Max(1, MemSub->GetCurrentDayIndex()) - 1) * 24.0 + 12.0;
	}
	return 12.0;
}

bool UEGA_HarnessWorldSubsystem::IsTargetWithinSensorySight(
	const AActor* ObserverActor,
	FName ObserverEntityId,
	const AActor* TargetActor,
	const FVector& TargetLocation,
	FGameplayTag TargetLocationTag) const
{
	if (!IsValid(ObserverActor))
	{
		// Headless/unit-test calls without a physical observer actor fall back to distance-free visibility only when ObserverEntityId is None.
		return ObserverEntityId.IsNone();
	}
	if (IsValid(TargetActor) && TargetActor == ObserverActor) return true;

	FGameplayTag ObserverLocationTag;
	if (const UEGA_AgentComponent* ObsAgent = ObserverActor->FindComponentByClass<UEGA_AgentComponent>())
	{
		ObserverLocationTag = ObsAgent->CurrentLocationTag;
	}

	const FVector ObserverLoc = ObserverActor->GetActorLocation();
	const FVector EffectiveTargetLoc = IsValid(TargetActor) ? TargetActor->GetActorLocation() : TargetLocation;
	const float DistCm = FVector::Dist(ObserverLoc, EffectiveTargetLoc);
	if (DistCm > 1500.0f) return false;

	const bool bObsInterior = EGA_V5ContractInternal::IsSpecificInteriorLocationTag(ObserverLocationTag);
	const bool bTgtInterior = EGA_V5ContractInternal::IsSpecificInteriorLocationTag(TargetLocationTag);
	if (bObsInterior && bTgtInterior)
	{
		return ObserverLocationTag == TargetLocationTag;
	}

	// If both have explicit location tags and one is inside a closed room while the other is outside beyond close doorway range (> 450cm), block sight;
	// untagged props inside a room rely on real ECC_Visibility wall line-of-sight below!
	if (ObserverLocationTag.IsValid() && TargetLocationTag.IsValid() && bObsInterior != bTgtInterior && DistCm > 450.0f)
	{
		return false;
	}

	const UWorld* World = GetWorld();
	if (IsValid(World))
	{
		FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(EGA_EpistemicLOS), /*bTraceComplex=*/false);
		TraceParams.AddIgnoredActor(ObserverActor);
		if (IsValid(TargetActor)) TraceParams.AddIgnoredActor(TargetActor);
		const FVector EyeStart = ObserverLoc + FVector(0.0f, 0.0f, 145.0f);
		const FVector EyeEnd = EffectiveTargetLoc + FVector(0.0f, 0.0f, 95.0f);
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, EyeStart, EyeEnd, ECC_Visibility, TraceParams))
		{
			const AActor* HitActor = Hit.GetActor();
			if (IsValid(HitActor) && !HitActor->IsA<APawn>())
			{
				return false;
			}
		}
	}

	return true;
}

bool UEGA_HarnessWorldSubsystem::EmitWorldActionReceipt(const FEGA_WorldActionReceipt& Receipt)
{
	if (!HasHarnessAuthority()) return false;

	FEGA_WorldActionReceipt EffectiveReceipt = Receipt;
	if (!EffectiveReceipt.ReceiptId.IsValid()) EffectiveReceipt.ReceiptId = FGuid::NewGuid();
	if (EffectiveReceipt.SimTimeHours <= 0.0) EffectiveReceipt.SimTimeHours = GetCurrentAuthoritativeSimTimeHours();

	OnWorldActionReceiptEmittedNative.Broadcast(EffectiveReceipt);

	if (UWorld* World = GetWorld(); IsValid(World))
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Actor = *It;
			if (!IsValid(Actor)) continue;
			UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>();
			if (!IsValid(AgentComp) || !AgentComp->HasAgentAuthority()) continue;

			TArray<FString> CompletedTaskIds;
			AgentComp->TryApplyWorldReceiptToTasks(EffectiveReceipt, CompletedTaskIds);
		}
	}

	// EGA v5.0.2 [P0-6]: Settle AT MOST ONE matching Accepted bilateral proposal with exact directional obligation matching
	// (or explicit `LinkedProposalId`), using exact/dot-leaf item-tag matching — NEVER discharging multiple unrelated obligations!
	for (FEGA_BilateralProposal& Proposal : ActiveCommitmentProposals)
	{
		if (Proposal.Status != EEGA_ProposalStatus::Accepted) continue;
		if (EffectiveReceipt.LinkedProposalId.IsValid() && Proposal.ProposalId != EffectiveReceipt.LinkedProposalId) continue;

		const bool bProposerActedToTarget =
			EGA_V5ContractInternal::DoesCallerMatchStoredEntityId(EffectiveReceipt.ActorEntityId, Proposal.ProposerEntityId)
			&& EGA_V5ContractInternal::DoesCallerMatchStoredEntityId(EffectiveReceipt.CounterpartyEntityId, Proposal.TargetEntityId);
		const bool bTargetActedToProposer =
			EGA_V5ContractInternal::DoesCallerMatchStoredEntityId(EffectiveReceipt.ActorEntityId, Proposal.TargetEntityId)
			&& EGA_V5ContractInternal::DoesCallerMatchStoredEntityId(EffectiveReceipt.CounterpartyEntityId, Proposal.ProposerEntityId);
		if (!bProposerActedToTarget && !bTargetActedToProposer) continue;

		bool bObligationMatched = false;
		if (Proposal.Kind == EEGA_ProposalKind::CreditOrDebt
			&& EffectiveReceipt.Kind == EEGA_WorldReceiptKind::PayOrSettleDebt)
		{
			if (bProposerActedToTarget && Proposal.OfferGold > 0 && EffectiveReceipt.Quantity >= Proposal.OfferGold)
			{
				bObligationMatched = true;
			}
			else if (bTargetActedToProposer && Proposal.RequestGold > 0 && EffectiveReceipt.Quantity >= Proposal.RequestGold)
			{
				bObligationMatched = true;
			}
		}
		else if ((Proposal.Kind == EEGA_ProposalKind::PrivateBarter || Proposal.Kind == EEGA_ProposalKind::OutputForRent)
			&& (EffectiveReceipt.Kind == EEGA_WorldReceiptKind::DeliverItem || EffectiveReceipt.Kind == EEGA_WorldReceiptKind::TradeExchange))
		{
			if (EffectiveReceipt.Kind == EEGA_WorldReceiptKind::TradeExchange)
			{
				const int32 NeededQty = FMath::Max(1, FMath::Max(Proposal.OfferQuantity, Proposal.RequestQuantity));
				const bool bItemOk = EffectiveReceipt.ObjectOrItemId.IsNone()
					|| (Proposal.OfferItemOrTag.IsNone() && Proposal.RequestItemOrTag.IsNone())
					|| (!Proposal.OfferItemOrTag.IsNone() && EGA_V5ContractInternal::ItemIdsMatchExactOrDotLeaf(Proposal.OfferItemOrTag, EffectiveReceipt.ObjectOrItemId))
					|| (!Proposal.RequestItemOrTag.IsNone() && EGA_V5ContractInternal::ItemIdsMatchExactOrDotLeaf(Proposal.RequestItemOrTag, EffectiveReceipt.ObjectOrItemId));
				bObligationMatched = (EffectiveReceipt.Quantity >= NeededQty) && bItemOk;
			}
			else
			{
				// One-way DeliverItem: enforce exact deliverer direction!
				if (bProposerActedToTarget && Proposal.OfferQuantity > 0 && EffectiveReceipt.Quantity >= Proposal.OfferQuantity)
				{
					bObligationMatched = Proposal.OfferItemOrTag.IsNone()
						|| EGA_V5ContractInternal::ItemIdsMatchExactOrDotLeaf(Proposal.OfferItemOrTag, EffectiveReceipt.ObjectOrItemId);
				}
				else if (bTargetActedToProposer && Proposal.RequestQuantity > 0 && EffectiveReceipt.Quantity >= Proposal.RequestQuantity)
				{
					bObligationMatched = Proposal.RequestItemOrTag.IsNone()
						|| EGA_V5ContractInternal::ItemIdsMatchExactOrDotLeaf(Proposal.RequestItemOrTag, EffectiveReceipt.ObjectOrItemId);
				}
			}
		}
		if (!bObligationMatched) continue;

		Proposal.Status = EEGA_ProposalStatus::Fulfilled;
		const FEGA_BilateralProposal SettledSnapshot = Proposal;
		OnCommitmentProposalUpdatedNative.Broadcast(SettledSnapshot, FGuid());
		break;
	}

	return true;
}

bool UEGA_HarnessWorldSubsystem::SubmitCommitmentProposal(FEGA_BilateralProposal& InOutProposal, FString& OutErrorCode)
{
	OutErrorCode.Reset();
	if (!HasHarnessAuthority())
	{
		OutErrorCode = TEXT("NoAuthority");
		return false;
	}
	if (InOutProposal.ProposerEntityId.IsNone() || InOutProposal.TargetEntityId.IsNone())
	{
		OutErrorCode = TEXT("MissingProposalParties");
		return false;
	}
	if (EGA_V5ContractInternal::EntityIdsMatch(InOutProposal.ProposerEntityId, InOutProposal.TargetEntityId))
	{
		OutErrorCode = TEXT("SelfProposalForbidden");
		return false;
	}

	const double NowSimHours = GetCurrentAuthoritativeSimTimeHours();
	if (!InOutProposal.ProposalId.IsValid()) InOutProposal.ProposalId = FGuid::NewGuid();
	InOutProposal.CreatedSimTimeHours = NowSimHours;
	if (InOutProposal.ExpiresSimTimeHours <= 0.0)
	{
		InOutProposal.ExpiresSimTimeHours = NowSimHours + FMath::Max(2.0, static_cast<double>(InOutProposal.AuthorizationDurationSimHours) * 2.0);
	}
	InOutProposal.Status = EEGA_ProposalStatus::Pending;

	if (ActiveCommitmentProposals.Num() >= 128)
	{
		ActiveCommitmentProposals.RemoveAll([NowSimHours](const FEGA_BilateralProposal& P)
		{
			return !P.IsOpen() || (P.ExpiresSimTimeHours > 0.0 && NowSimHours > P.ExpiresSimTimeHours);
		});
		if (ActiveCommitmentProposals.Num() >= 128)
		{
			ActiveCommitmentProposals.RemoveAt(0);
		}
	}

	ActiveCommitmentProposals.Add(InOutProposal);
	OnCommitmentProposalUpdatedNative.Broadcast(InOutProposal, FGuid());
	return true;
}

bool UEGA_HarnessWorldSubsystem::RespondToCommitmentProposal(
	const FGuid& ProposalId,
	FName ResponderEntityId,
	EEGA_ProposalStatus Decision,
	const FString& CounterTerms,
	FGuid& OutGrantedAuthId,
	FString& OutErrorCode)
{
	OutGrantedAuthId.Invalidate();
	OutErrorCode.Reset();
	if (!HasHarnessAuthority())
	{
		OutErrorCode = TEXT("NoAuthority");
		return false;
	}
	if (!ProposalId.IsValid() || ResponderEntityId.IsNone())
	{
		OutErrorCode = TEXT("InvalidArguments");
		return false;
	}
	if (Decision != EEGA_ProposalStatus::Accepted
		&& Decision != EEGA_ProposalStatus::Rejected
		&& Decision != EEGA_ProposalStatus::Countered)
	{
		OutErrorCode = TEXT("InvalidDecision");
		return false;
	}

	FEGA_BilateralProposal* Found = ActiveCommitmentProposals.FindByPredicate([&ProposalId](const FEGA_BilateralProposal& P)
	{
		return P.ProposalId == ProposalId;
	});
	if (!Found)
	{
		OutErrorCode = TEXT("ProposalNotFound");
		return false;
	}
	if (!Found->IsOpen())
	{
		OutErrorCode = TEXT("ProposalNotOpen");
		return false;
	}

	const double NowSimHours = GetCurrentAuthoritativeSimTimeHours();
	if (Found->ExpiresSimTimeHours > 0.0 && NowSimHours > Found->ExpiresSimTimeHours)
	{
		Found->Status = EEGA_ProposalStatus::Expired;
		OutErrorCode = TEXT("ProposalExpired");
		OnCommitmentProposalUpdatedNative.Broadcast(*Found, FGuid());
		return false;
	}

	// EGA v5.0.2 [P0-1 Core & P0-8]: Strict directional bilateral consent gate with SaveGame-persisted LastCounteringEntityId:
	// - Generic caller aliases can NEVER match a concrete `Player_1` stored party!
	// - On Pending: ONLY TargetEntityId may sign.
	// - On Countered: ONLY the counterparty who did NOT author LastCounteringEntityId may accept/reject/counter;
	//   legacy ambiguous records (`LastCounteringEntityId.IsNone()`) reject `Accepted` until freshly countered!
	const bool bIsTarget = EGA_V5ContractInternal::DoesCallerMatchStoredEntityId(ResponderEntityId, Found->TargetEntityId);
	const bool bIsProposer = EGA_V5ContractInternal::DoesCallerMatchStoredEntityId(ResponderEntityId, Found->ProposerEntityId);
	bool bAuthorizedResponder = false;
	if (Found->Status == EEGA_ProposalStatus::Pending)
	{
		bAuthorizedResponder = bIsTarget;
	}
	else if (Found->Status == EEGA_ProposalStatus::Countered)
	{
		if (Found->LastCounteringEntityId.IsNone())
		{
			if (Decision == EEGA_ProposalStatus::Accepted)
			{
				OutErrorCode = TEXT("AmbiguousLegacyCounteroffer");
				return false;
			}
			bAuthorizedResponder = (bIsTarget || bIsProposer);
		}
		else
		{
			bAuthorizedResponder = (bIsTarget || bIsProposer)
				&& !EGA_V5ContractInternal::DoesCallerMatchStoredEntityId(ResponderEntityId, Found->LastCounteringEntityId);
		}
	}
	if (!bAuthorizedResponder)
	{
		OutErrorCode = TEXT("UnauthorizedResponder");
		return false;
	}

	Found->Status = Decision;
	if (Decision == EEGA_ProposalStatus::Countered)
	{
		Found->LastCounteringEntityId = ResponderEntityId;
		if (!CounterTerms.IsEmpty())
		{
			Found->TermsSummary = CounterTerms;
		}
	}
	else
	{
		Found->LastCounteringEntityId = NAME_None;
	}

	// Snapshot value copy BEFORE any delegate/receipt broadcast so vector reallocation can NEVER dangle `Found`!
	const FEGA_BilateralProposal UpdatedSnapshot = *Found;

	if (Decision == EEGA_ProposalStatus::Accepted)
	{
		const FName CounterpartyId = bIsTarget ? UpdatedSnapshot.ProposerEntityId : UpdatedSnapshot.TargetEntityId;

		// 1. Grant FEGA_StandingAuthorization ONLY for facility/station access (`FacilityAccess` / `OutputForRent` / explicit station ID).
		// PrivateBarter / CreditOrDebt / HireAssistance without a station authorize strictly via Track 2 Accepted FEGA_BilateralProposal
		// (enforcing item-tag + pledged qty/gold caps and one-shot Fulfilled settlement without blanket replay!).
		const bool bGrantsAuthorization = !UpdatedSnapshot.TargetStationOrObjectId.IsNone()
			&& (UpdatedSnapshot.Kind == EEGA_ProposalKind::FacilityAccess
				|| UpdatedSnapshot.Kind == EEGA_ProposalKind::OutputForRent
				|| UpdatedSnapshot.Kind == EEGA_ProposalKind::HireAssistance);
		if (bGrantsAuthorization)
		{
			FName ResolvedGrantor = ResponderEntityId;
			FName ResolvedGrantee = CounterpartyId;
			// ALWAYS orient Grantor=StationOwner -> Grantee=NonOwner regardless of who initiated the proposal!
			FName StationOwnerId = NAME_None;
			if (const UWorld* World = GetWorld(); IsValid(World))
			{
				for (TActorIterator<AActor> ObjIt(const_cast<UWorld*>(World)); ObjIt; ++ObjIt)
				{
					const AActor* ObjActor = *ObjIt;
					if (!IsValid(ObjActor)) continue;
					const UEGA_SmartObjectAffordanceComponent* SO = ObjActor->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
					if (IsValid(SO) && SO->GetInteractablePortId() == UpdatedSnapshot.TargetStationOrObjectId)
					{
						if (const IEGA_ParameterizedStationPort* StationPort = SO->FindParameterizedStationPort())
						{
							StationOwnerId = StationPort->GetStationOwnerEntityId();
						}
						if (StationOwnerId.IsNone()) StationOwnerId = SO->OwnerEntityId;
						break;
					}
				}
			}
			if (!StationOwnerId.IsNone())
			{
				if (EGA_V5ContractInternal::EntityIdsMatch(StationOwnerId, UpdatedSnapshot.ProposerEntityId))
				{
					ResolvedGrantor = UpdatedSnapshot.ProposerEntityId;
					ResolvedGrantee = UpdatedSnapshot.TargetEntityId;
				}
				else if (EGA_V5ContractInternal::EntityIdsMatch(StationOwnerId, UpdatedSnapshot.TargetEntityId))
				{
					ResolvedGrantor = UpdatedSnapshot.TargetEntityId;
					ResolvedGrantee = UpdatedSnapshot.ProposerEntityId;
				}
			}

			FEGA_StandingAuthorization Auth;
			Auth.AuthorizationId = FGuid::NewGuid();
			Auth.SourceProposalId = UpdatedSnapshot.ProposalId;
			Auth.GrantorEntityId = ResolvedGrantor;
			Auth.GranteeEntityId = ResolvedGrantee;
			Auth.TargetObjectOrScopeId = UpdatedSnapshot.TargetStationOrObjectId;
			Auth.AllowedVerb = FName(TEXT("use"));
			Auth.RemainingUses = -1;
			Auth.ExpiresSimTimeHours = NowSimHours + FMath::Max(0.5, static_cast<double>(UpdatedSnapshot.AuthorizationDurationSimHours));
			Auth.bRevoked = false;

			ActiveStandingAuthorizations.Add(Auth);
			OutGrantedAuthId = Auth.AuthorizationId;

			FEGA_WorldActionReceipt AuthReceipt;
			AuthReceipt.ReceiptId = FGuid::NewGuid();
			AuthReceipt.Kind = EEGA_WorldReceiptKind::GrantAuthorization;
			AuthReceipt.ActorEntityId = Auth.GrantorEntityId;
			AuthReceipt.CounterpartyEntityId = Auth.GranteeEntityId;
			AuthReceipt.ObjectOrItemId = Auth.TargetObjectOrScopeId;
			AuthReceipt.Quantity = 1;
			AuthReceipt.SimTimeHours = NowSimHours;
			AuthReceipt.Summary = FString::Printf(TEXT("Granted %s access to %s"), *Auth.TargetObjectOrScopeId.ToString(), *Auth.GranteeEntityId.ToString());
			EmitWorldActionReceipt(AuthReceipt);
		}

		// 2. Link reciprocal FEGA_AgentTask + FEGA_CompletionPredicate onto any participating NPC agent!
		auto LinkReciprocalTaskIfNPC = [&](FName ObligatedEntityId, FName BeneficiaryId, FName ItemOrTag, int32 ItemQty, int32 GoldQty, EEGA_CompletionPredicateKind PredKind)
		{
			if (PredKind == EEGA_CompletionPredicateKind::None) return;
			UEGA_AgentComponent* ObligatedAgent = EGA_HarnessInternal::FindAgentComponentByNPCId(GetWorld(), ObligatedEntityId);
			if (!IsValid(ObligatedAgent)) return;

			FEGA_AgentTask ContractTask;
			ContractTask.TaskId = FString::Printf(TEXT("contract_%s_%s"), *UpdatedSnapshot.ProposalId.ToString(EGuidFormats::Digits).Left(8), *ObligatedEntityId.ToString());
			ContractTask.Title = !UpdatedSnapshot.TermsSummary.IsEmpty()
				? UpdatedSnapshot.TermsSummary.Left(64)
				: FString::Printf(TEXT("Fulfill contract with %s"), *BeneficiaryId.ToString());
			ContractTask.Origin = BeneficiaryId.ToString().StartsWith(TEXT("Player"), ESearchCase::IgnoreCase)
				? EEGA_AgentTaskOrigin::PlayerCommission
				: EEGA_AgentTaskOrigin::NPCCommission;
			ContractTask.PrincipalEntityId = BeneficiaryId.ToString();
			ContractTask.Priority01 = 0.85f;
			ContractTask.CreatedSimTimeHours = NowSimHours;
			ContractTask.DeadlineSimTimeHours = UpdatedSnapshot.ExpiresSimTimeHours;
			ContractTask.Status = EEGA_AgentTaskStatus::InProgress;
			ContractTask.CurrentObjective = ContractTask.Title;
			ContractTask.LinkedProposalId = UpdatedSnapshot.ProposalId;
			ContractTask.RequestedItemOrTopic = ItemOrTag.ToString();
			ContractTask.RequestedQuantity = FMath::Max(ItemQty, GoldQty);
			ContractTask.CompletionPredicate.Kind = PredKind;
			ContractTask.CompletionPredicate.TargetEntityId = BeneficiaryId;
			ContractTask.CompletionPredicate.SubjectItemOrTag = ItemOrTag;
			ContractTask.CompletionPredicate.RequiredQuantity = FMath::Max(1, PredKind == EEGA_CompletionPredicateKind::PayOrSettleDebt ? GoldQty : ItemQty);
			ContractTask.CompletionPredicate.FulfilledQuantity = 0;
			ObligatedAgent->CreateOrUpdateAgentTask(ContractTask);
		};

		if (UpdatedSnapshot.OfferQuantity > 0 && !UpdatedSnapshot.OfferItemOrTag.IsNone())
		{
			LinkReciprocalTaskIfNPC(UpdatedSnapshot.ProposerEntityId, UpdatedSnapshot.TargetEntityId, UpdatedSnapshot.OfferItemOrTag, UpdatedSnapshot.OfferQuantity, 0, EEGA_CompletionPredicateKind::DeliverItem);
		}
		else if (UpdatedSnapshot.OfferGold > 0 && UpdatedSnapshot.Kind == EEGA_ProposalKind::CreditOrDebt)
		{
			LinkReciprocalTaskIfNPC(UpdatedSnapshot.ProposerEntityId, UpdatedSnapshot.TargetEntityId, FName(TEXT("Gold")), 0, UpdatedSnapshot.OfferGold, EEGA_CompletionPredicateKind::PayOrSettleDebt);
		}
		if (UpdatedSnapshot.RequestQuantity > 0 && !UpdatedSnapshot.RequestItemOrTag.IsNone())
		{
			LinkReciprocalTaskIfNPC(UpdatedSnapshot.TargetEntityId, UpdatedSnapshot.ProposerEntityId, UpdatedSnapshot.RequestItemOrTag, UpdatedSnapshot.RequestQuantity, 0, EEGA_CompletionPredicateKind::DeliverItem);
		}
	}

	OnCommitmentProposalUpdatedNative.Broadcast(UpdatedSnapshot, OutGrantedAuthId);
	return true;
}

bool UEGA_HarnessWorldSubsystem::HasActiveStandingAuthorization(
	FName GranteeEntityId,
	FName GrantorEntityId,
	FName TargetObjectOrScopeId,
	FName AllowedVerb,
	double CurrentSimTimeHours,
	FGuid* OutAuthId) const
{
	if (GranteeEntityId.IsNone()) return false;
	const double EffectiveSimHours = (CurrentSimTimeHours > 0.0) ? CurrentSimTimeHours : GetCurrentAuthoritativeSimTimeHours();

	for (const FEGA_StandingAuthorization& Auth : ActiveStandingAuthorizations)
	{
		if (!Auth.IsActiveAt(EffectiveSimHours)) continue;
		// EGA v5.0.2 [P0-1 Core]: Directional caller-to-stored check — generic caller alias NEVER matches concrete `Player_1` grant!
		if (!EGA_V5ContractInternal::DoesCallerMatchStoredEntityId(GranteeEntityId, Auth.GranteeEntityId)) continue;
		if (!GrantorEntityId.IsNone() && !EGA_V5ContractInternal::DoesCallerMatchStoredEntityId(GrantorEntityId, Auth.GrantorEntityId)) continue;
		const bool bScopeMatches = TargetObjectOrScopeId.IsNone()
			|| Auth.TargetObjectOrScopeId == TargetObjectOrScopeId;
		if (!bScopeMatches) continue;
		if (!EGA_V5ContractInternal::VerbsMatchForAuth(Auth.AllowedVerb, AllowedVerb)) continue;
		if (OutAuthId) *OutAuthId = Auth.AuthorizationId;
		return true;
	}
	return false;
}

bool UEGA_HarnessWorldSubsystem::ConsumeStandingAuthorizationUse(
	FName GranteeEntityId,
	FName GrantorEntityId,
	FName TargetObjectOrScopeId,
	FName AllowedVerb)
{
	if (!HasHarnessAuthority() || GranteeEntityId.IsNone()) return false;
	const double NowSimHours = GetCurrentAuthoritativeSimTimeHours();

	for (FEGA_StandingAuthorization& Auth : ActiveStandingAuthorizations)
	{
		if (!Auth.IsActiveAt(NowSimHours)) continue;
		if (!EGA_V5ContractInternal::DoesCallerMatchStoredEntityId(GranteeEntityId, Auth.GranteeEntityId)) continue;
		if (!GrantorEntityId.IsNone() && !EGA_V5ContractInternal::DoesCallerMatchStoredEntityId(GrantorEntityId, Auth.GrantorEntityId)) continue;
		const bool bScopeMatches = TargetObjectOrScopeId.IsNone()
			|| Auth.TargetObjectOrScopeId == TargetObjectOrScopeId;
		if (!bScopeMatches) continue;
		if (!EGA_V5ContractInternal::VerbsMatchForAuth(Auth.AllowedVerb, AllowedVerb)) continue;

		if (Auth.RemainingUses > 0)
		{
			--Auth.RemainingUses;
		}
		return true;
	}
	return false;
}

bool UEGA_HarnessWorldSubsystem::ConsumeStandingAuthorizationById(const FGuid& AuthorizationId)
{
	if (!HasHarnessAuthority() || !AuthorizationId.IsValid()) return false;
	const double NowSimHours = GetCurrentAuthoritativeSimTimeHours();

	for (FEGA_StandingAuthorization& Auth : ActiveStandingAuthorizations)
	{
		if (Auth.AuthorizationId != AuthorizationId) continue;
		if (!Auth.IsActiveAt(NowSimHours)) return false;
		if (Auth.RemainingUses > 0)
		{
			--Auth.RemainingUses;
		}
		return true;
	}
	return false;
}

TArray<FEGA_BilateralProposal> UEGA_HarnessWorldSubsystem::QueryCommitmentProposalsForEntity(FName EntityId, bool bOnlyOpen) const
{
	TArray<FEGA_BilateralProposal> Out;
	const double NowSimHours = GetCurrentAuthoritativeSimTimeHours();
	for (const FEGA_BilateralProposal& P : ActiveCommitmentProposals)
	{
		if (bOnlyOpen)
		{
			if (!P.IsOpen()) continue;
			if (P.ExpiresSimTimeHours > 0.0 && NowSimHours > P.ExpiresSimTimeHours) continue;
		}
		if (!EntityId.IsNone()
			&& !EGA_V5ContractInternal::EntityIdsMatch(P.ProposerEntityId, EntityId)
			&& !EGA_V5ContractInternal::EntityIdsMatch(P.TargetEntityId, EntityId))
		{
			continue;
		}
		Out.Add(P);
	}
	return Out;
}

TArray<FEGA_StandingAuthorization> UEGA_HarnessWorldSubsystem::QueryStandingAuthorizationsForEntity(FName EntityId) const
{
	TArray<FEGA_StandingAuthorization> Out;
	const double NowSimHours = GetCurrentAuthoritativeSimTimeHours();
	for (const FEGA_StandingAuthorization& Auth : ActiveStandingAuthorizations)
	{
		if (!Auth.IsActiveAt(NowSimHours)) continue;
		if (!EntityId.IsNone()
			&& !EGA_V5ContractInternal::EntityIdsMatch(Auth.GrantorEntityId, EntityId)
			&& !EGA_V5ContractInternal::EntityIdsMatch(Auth.GranteeEntityId, EntityId))
		{
			continue;
		}
		Out.Add(Auth);
	}
	return Out;
}

bool UEGA_HarnessWorldSubsystem::FindCommitmentProposalById(const FGuid& ProposalId, FEGA_BilateralProposal& OutProposal) const
{
	OutProposal = FEGA_BilateralProposal();
	if (!ProposalId.IsValid()) return false;
	for (const FEGA_BilateralProposal& P : ActiveCommitmentProposals)
	{
		if (P.ProposalId == ProposalId)
		{
			OutProposal = P;
			return true;
		}
	}
	return false;
}

void UEGA_HarnessWorldSubsystem::EnqueuePendingObservation(FName NPCId, const FEGA_PendingObservationEntry& Entry)
{
	if (NPCId.IsNone() || Entry.Summary.IsEmpty()) return;

	TArray<FEGA_PendingObservationEntry>& Queue = PendingObservationsByNPC.FindOrAdd(NPCId);
	for (FEGA_PendingObservationEntry& Existing : Queue)
	{
		if (Existing.SourceEventTag == Entry.SourceEventTag && Existing.SubjectEntityId == Entry.SubjectEntityId)
		{
			Existing.Summary = Entry.Summary;
			Existing.Urgency01 = FMath::Max(Existing.Urgency01, Entry.Urgency01);
			Existing.ObservedSimHours = Entry.ObservedSimHours;
			Existing.EnqueuedWorldSeconds = Entry.EnqueuedWorldSeconds;
			return;
		}
	}

	Queue.Add(Entry);
	if (Queue.Num() > MaxPendingObservationsPerNPC)
	{
		int32 LowestIdx = 0;
		for (int32 Idx = 1; Idx < Queue.Num(); ++Idx)
		{
			if (Queue[Idx].Urgency01 < Queue[LowestIdx].Urgency01) LowestIdx = Idx;
		}
		Queue.RemoveAt(LowestIdx);
	}
}

TArray<FEGA_PendingObservationEntry> UEGA_HarnessWorldSubsystem::ConsumePendingObservations(FName NPCId, int32 MaxCount)
{
	TArray<FEGA_PendingObservationEntry> Out;
	if (NPCId.IsNone() || MaxCount <= 0) return Out;

	TArray<FEGA_PendingObservationEntry>* Queue = PendingObservationsByNPC.Find(NPCId);
	if (!Queue || Queue->IsEmpty()) return Out;

	Queue->Sort([](const FEGA_PendingObservationEntry& A, const FEGA_PendingObservationEntry& B)
	{
		if (!FMath::IsNearlyEqual(A.Urgency01, B.Urgency01, 0.01f)) return A.Urgency01 > B.Urgency01;
		return A.EnqueuedWorldSeconds > B.EnqueuedWorldSeconds;
	});

	const int32 TakeNum = FMath::Min(MaxCount, Queue->Num());
	Out.Reserve(TakeNum);
	for (int32 Idx = 0; Idx < TakeNum; ++Idx)
	{
		Out.Add(MoveTemp((*Queue)[Idx]));
	}
	Queue->RemoveAt(0, TakeNum);
	return Out;
}

int32 UEGA_HarnessWorldSubsystem::TickLOD2SymbolicTaskStepper(float DeltaSimHours)
{
	if (!HasHarnessAuthority() || DeltaSimHours <= 0.0f) return 0;
	UWorld* World = GetWorld();
	if (!IsValid(World)) return 0;

	int32 SteppedCount = 0;
	const double NowSimHours = GetCurrentAuthoritativeSimTimeHours();

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor)) continue;
		UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>();
		if (!IsValid(AgentComp) || !AgentComp->HasAgentAuthority()) continue;
		if (AgentComp->GetIncapacitationState() != EEGA_CombatIncapacitationState::Active) continue;
		if (AgentComp->IsInActiveDialogue() || IsNPCInPeerDialogue(AgentComp->ResolveEffectiveNPCId())) continue;

		const FName NPCId = AgentComp->ResolveEffectiveNPCId();
		if (NPCId.IsNone()) continue;

		const FEGA_NPCSpatialState* Spatial = RegisteredNPCSpatialStates.Find(NPCId);
		if (!Spatial || Spatial->AssignedLOD < EEGA_CognitiveLOD::LOD2_SymbolicBackground) continue;

		FEGA_AgentTask ActiveTask;
		if (!AgentComp->GetHighestPriorityOpenTask(ActiveTask)) continue;
		if (ActiveTask.Status == EEGA_AgentTaskStatus::Blocked || ActiveTask.SubSteps.IsEmpty()) continue;

		const int32 StepIdx = ActiveTask.FindActiveSubStepIndex();
		if (!ActiveTask.SubSteps.IsValidIndex(StepIdx)) continue;
		const FEGA_TaskSubStep Step = ActiveTask.SubSteps[StepIdx];

		if (Step.StepKind == EEGA_ActionStepKind::MoveTo)
		{
			if (DeltaSimHours >= 0.05f)
			{
				// Relocate LOD2 actor to the resolved target approach point so subsequent UseSmartObject / StationPort distance checks (<=350cm) succeed!
				if (!Step.TargetId.IsEmpty())
				{
					const FName TargetMoveId(*Step.TargetId);
					bool bFoundDest = false;
					FVector DestLoc = Actor->GetActorLocation();
					for (TActorIterator<AActor> DestIt(World); DestIt; ++DestIt)
					{
						AActor* DestActor = *DestIt;
						if (!IsValid(DestActor) || DestActor == Actor) continue;
						if (const UEGA_SmartObjectAffordanceComponent* DestSO = DestActor->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>())
						{
							if (DestSO->GetInteractablePortId() == TargetMoveId)
							{
								DestLoc = DestSO->GetInteractionApproachLocation(Actor);
								bFoundDest = true;
								break;
							}
						}
						if (const UEGA_AgentComponent* DestAgent = DestActor->FindComponentByClass<UEGA_AgentComponent>())
						{
							if (DestAgent->ResolveEffectiveNPCId() == TargetMoveId)
							{
								DestLoc = DestActor->GetActorLocation() + FVector(120.0f, 0.0f, 0.0f);
								bFoundDest = true;
								break;
							}
						}
					}
					if (!bFoundDest)
					{
						// EGA v5.0.1 [P1-1]: Never falsify MoveTo success or emit a fake VisitLocation receipt when target does not exist!
						AgentComp->MarkTaskBlocked(ActiveTask.TaskId, TEXT("LOD2_MoveTargetMissing"), /*bTriggerImmediateWake=*/true);
						++SteppedCount;
						continue;
					}

					DestLoc.Z = Actor->GetActorLocation().Z;
					Actor->SetActorLocation(DestLoc, /*bSweep=*/false, nullptr, ETeleportType::TeleportPhysics);
					if (FEGA_NPCSpatialState* MutableSpatial = RegisteredNPCSpatialStates.Find(NPCId))
					{
						MutableSpatial->WorldLocation = DestLoc;
					}
				}

				AgentComp->AdvanceOrFailTaskSubStep(ActiveTask.TaskId, Step.StepId, /*bSucceeded=*/true);
				if (ActiveTask.CompletionPredicate.Kind == EEGA_CompletionPredicateKind::VisitLocation && !Step.TargetId.IsEmpty())
				{
					FEGA_WorldActionReceipt VisitReceipt;
					VisitReceipt.ReceiptId = FGuid::NewGuid();
					VisitReceipt.Kind = EEGA_WorldReceiptKind::VisitLocation;
					VisitReceipt.ActorEntityId = NPCId;
					VisitReceipt.ObjectOrItemId = FName(*Step.TargetId);
					VisitReceipt.Quantity = 1;
					VisitReceipt.SimTimeHours = NowSimHours;
					VisitReceipt.Summary = FString::Printf(TEXT("LOD2 visited %s"), *Step.TargetId);
					EmitWorldActionReceipt(VisitReceipt);
				}
				++SteppedCount;
			}
		}
		else if (Step.StepKind == EEGA_ActionStepKind::UseSmartObject && !Step.TargetId.IsEmpty())
		{
			const FName TargetStationId(*Step.TargetId);
			UEGA_SmartObjectAffordanceComponent* FoundSO = nullptr;
			for (TActorIterator<AActor> ObjIt(World); ObjIt; ++ObjIt)
			{
				AActor* ObjActor = *ObjIt;
				if (!IsValid(ObjActor)) continue;
				UEGA_SmartObjectAffordanceComponent* SO = ObjActor->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
				if (IsValid(SO) && SO->GetInteractablePortId() == TargetStationId)
				{
					FoundSO = SO;
					break;
				}
			}

			if (!IsValid(FoundSO) || FoundSO->IsShopPermanentlyClosed())
			{
				AgentComp->MarkTaskBlocked(
					ActiveTask.TaskId,
					!IsValid(FoundSO) ? TEXT("LOD2_StationMissing") : TEXT("LOD2_StationPermanentlyClosed"),
					/*bTriggerImmediateWake=*/true);
				++SteppedCount;
				continue;
			}

			if (IEGA_ParameterizedStationPort* StationPort = FoundSO->FindParameterizedStationPort())
			{
				// EGA v5.0.2 [P1-9]: Resolve concrete RecipeId (matching Step.RecipeId -> RecipeId -> OutputItemTag exact/dot-leaf)
				// and convert requested output units into yield-adjusted batches instead of confusing output tags with recipe IDs!
				TArray<FEGA_StationRecipeSpec> Recipes;
				StationPort->GetStationRecipes(Recipes);
				const FName LookupKey = !Step.RecipeId.IsNone()
					? Step.RecipeId
					: (!ActiveTask.CompletionPredicate.SubjectItemOrTag.IsNone()
						? ActiveTask.CompletionPredicate.SubjectItemOrTag
						: (!ActiveTask.RequestedItemOrTopic.IsEmpty() ? FName(*ActiveTask.RequestedItemOrTopic) : NAME_None));
				const FEGA_StationRecipeSpec* MatchedSpec = nullptr;
				if (!LookupKey.IsNone())
				{
					for (const FEGA_StationRecipeSpec& Spec : Recipes)
					{
						if (Spec.RecipeId.ToString().Equals(LookupKey.ToString(), ESearchCase::IgnoreCase))
						{
							MatchedSpec = &Spec;
							break;
						}
					}
					if (!MatchedSpec)
					{
						for (const FEGA_StationRecipeSpec& Spec : Recipes)
						{
							if (Spec.OutputItemTag.IsValid()
								&& EGA_V5ContractInternal::ItemIdsMatchExactOrDotLeaf(FName(*Spec.OutputItemTag.ToString()), LookupKey))
							{
								MatchedSpec = &Spec;
								break;
							}
						}
					}
				}
				if (!MatchedSpec)
				{
					// EGA v5.0.2 [P1-10]: Never falsely advance a parameterized station step when no valid recipe matched!
					AgentComp->MarkTaskBlocked(ActiveTask.TaskId, TEXT("LOD2_UnknownStationRecipe"), /*bTriggerImmediateWake=*/true);
					++SteppedCount;
					continue;
				}
				const int32 DesiredUnits = FMath::Max(1, FMath::Max(ActiveTask.RequestedQuantity, ActiveTask.CompletionPredicate.RequiredQuantity));
				const int32 BatchCount = FMath::Max(1, FMath::DivideAndRoundUp(DesiredUnits, FMath::Max(1, MatchedSpec->OutputQuantity)));
				const FEGA_StationExecutionResult ExecRes = StationPort->ExecuteStationRecipeAuthoritative(
					Actor,
					NPCId,
					MatchedSpec->RecipeId,
					BatchCount);
				if (!ExecRes.bSucceeded)
				{
					const FString Reason = !ExecRes.ErrorCode.IsEmpty() ? ExecRes.ErrorCode : TEXT("LOD2_StationRecipeFailed");
					AgentComp->MarkTaskBlocked(ActiveTask.TaskId, Reason, /*bTriggerImmediateWake=*/true);
					++SteppedCount;
					continue;
				}
				AgentComp->AdvanceOrFailTaskSubStep(ActiveTask.TaskId, Step.StepId, /*bSucceeded=*/true);
				++SteppedCount;
				continue;
			}

			// Non-parameterized SmartObject: verify real permission/lock/occupancy before advancing!
			FString BlockedReason;
			if (!FoundSO->CanActorUseSmartObject(Actor, FName(TEXT("use")), BlockedReason))
			{
				AgentComp->MarkTaskBlocked(
					ActiveTask.TaskId,
					!BlockedReason.IsEmpty() ? BlockedReason : TEXT("LOD2_SmartObjectBlocked"),
					/*bTriggerImmediateWake=*/true);
				++SteppedCount;
				continue;
			}
			AgentComp->AdvanceOrFailTaskSubStep(ActiveTask.TaskId, Step.StepId, /*bSucceeded=*/true);
			++SteppedCount;
		}
		else if (Step.StepKind == EEGA_ActionStepKind::WaitObserve)
		{
			if (DeltaSimHours >= 0.05f)
			{
				AgentComp->AdvanceOrFailTaskSubStep(ActiveTask.TaskId, Step.StepId, /*bSucceeded=*/true);
				++SteppedCount;
			}
		}
		else
		{
			// EGA v5.0.2 [P1-10]: Explicit handling for non-symbolic steps (`SpeakToPeer`/`ReportToEntity`/`FollowEntity`/`CustomMilestone`)
			// so LOD2 tasks never stall permanently as Pending!
			AgentComp->MarkTaskBlocked(ActiveTask.TaskId, TEXT("LOD2_RequiresActiveLODExecution"), /*bTriggerImmediateWake=*/true);
			++SteppedCount;
		}
	}

	return SteppedCount;
}

bool UEGA_HarnessWorldSubsystem::CaptureWorldStateToSaveData(FEGA_WorldSaveData& OutSaveData) const
{
	OutSaveData = FEGA_WorldSaveData();
	OutSaveData.SaveSchemaVersion = UEGA_MemorySaveGame::CurrentSaveSchemaVersion;

	if (UEGA_MemorySubsystem* MemSub = ResolveMemorySubsystem(); IsValid(MemSub))
	{
		// EGA v5.0.2 [P1-7]: Propagate SQLite snapshot capture failure so callers NEVER publish an empty/corrupt EGA save!
		if (MemSub->IsMemorySystemEnabled())
		{
			if (!MemSub->CaptureSnapshotBlob(OutSaveData.SessionMemoryBlob) || !OutSaveData.SessionMemoryBlob.IsValidSnapshot())
			{
				return false;
			}
		}
		OutSaveData.SavedDayIndex = MemSub->GetCurrentDayIndex();
		MemSub->ExportAllPerceivedFactsForSaveGame(OutSaveData.SavedPerceivedFacts);
	}
	if (const IEGA_TimeWeatherPort* TW = TimeWeatherPort.GetInterface())
	{
		OutSaveData.SavedDayIndex = FMath::Max(OutSaveData.SavedDayIndex, TW->GetCurrentDayIndex());
	}

	OutSaveData.SavedProposals = ActiveCommitmentProposals;
	OutSaveData.SavedAuthorizations = ActiveStandingAuthorizations;

	if (const UWorld* World = GetWorld(); IsValid(World))
	{
		for (TActorIterator<AActor> It(const_cast<UWorld*>(World)); It; ++It)
		{
			const AActor* Actor = *It;
			if (!IsValid(Actor)) continue;
			const UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>();
			if (!IsValid(AgentComp)) continue;

			const FName NPCId = AgentComp->ResolveEffectiveNPCId();
			if (NPCId.IsNone()) continue;

			TArray<FEGA_AgentTask> NPCTasks;
			AgentComp->ExportTasksForSaveGame(NPCTasks);
			if (!NPCTasks.IsEmpty())
			{
				FEGA_SavedAgentTasksRecord TaskRec;
				TaskRec.NPCId = NPCId;
				TaskRec.Tasks = MoveTemp(NPCTasks);
				OutSaveData.SavedAgentTasks.Add(MoveTemp(TaskRec));
			}

			TArray<FEGA_LearnedRoutine> NPCRoutines;
			AgentComp->ExportLearnedRoutinesForSaveGame(NPCRoutines);
			if (!NPCRoutines.IsEmpty())
			{
				FEGA_SavedLearnedRoutinesRecord RoutineRec;
				RoutineRec.NPCId = NPCId;
				RoutineRec.Routines = MoveTemp(NPCRoutines);
				OutSaveData.SavedLearnedRoutines.Add(MoveTemp(RoutineRec));
			}
		}
	}

	return true;
}

bool UEGA_HarnessWorldSubsystem::RestoreWorldStateFromSaveData(const FEGA_WorldSaveData& InSaveData)
{
	if (!HasHarnessAuthority()) return false;

	// EGA v5.0.2 [P1-7]: Validate & restore SQLite blob FIRST before mutating ANY live EGA harness state!
	UEGA_MemorySubsystem* MemSub = ResolveMemorySubsystem();
	if (IsValid(MemSub)
		&& MemSub->IsMemorySystemEnabled()
		&& InSaveData.SaveSchemaVersion >= UEGA_MemorySaveGame::CurrentSaveSchemaVersion
		&& !InSaveData.SessionMemoryBlob.IsValidSnapshot())
	{
		return false;
	}

	// 1. Restore SQLite working-memory WAL blob first (broadcasts OnMemoryTimelineRestored -> advances TimelineGeneration & clears stale state).
	if (IsValid(MemSub))
	{
		if (InSaveData.SessionMemoryBlob.IsValidSnapshot())
		{
			if (!MemSub->RestoreSnapshotBlob(InSaveData.SessionMemoryBlob))
			{
				return false;
			}
		}
		else
		{
			ClearEpistemicContractRuntimeState();
		}

		// EGA v5.0.2 [P1-6]: Always ensure TimelineGeneration & session epoch advance and in-flight locks reset even on legacy/blobless restores!
		++TimelineGeneration;
		++ActiveWorldSessionEpoch;
		InFlightReflectionNPCIds.Reset();
		InFlightAutonomousDeliberationNPCIds.Reset();
		ActiveNPCDialogueSessions.Reset();
		PendingMotivationIgnitions.Reset();
		LastLOD2SymbolicTickSimHours = -1.0;
		LOD2FallbackAccumSimHours = 0.0f;

		// 2. Restore subjective epistemic facts (v1/v2 saves cleanly reset ledger).
		if (InSaveData.SaveSchemaVersion >= 3 || !InSaveData.SavedPerceivedFacts.IsEmpty())
		{
			MemSub->RestoreAllPerceivedFactsFromSaveGame(InSaveData.SavedPerceivedFacts);
		}
		else
		{
			MemSub->ClearAllPerceivedWorldFacts();
		}
	}
	else
	{
		++TimelineGeneration;
		++ActiveWorldSessionEpoch;
		InFlightReflectionNPCIds.Reset();
		InFlightAutonomousDeliberationNPCIds.Reset();
		ActiveNPCDialogueSessions.Reset();
		PendingMotivationIgnitions.Reset();
		LastLOD2SymbolicTickSimHours = -1.0;
		LOD2FallbackAccumSimHours = 0.0f;
		ClearEpistemicContractRuntimeState();
	}

	// 3. Restore bilateral proposals & standing authorizations (replaces any aborted-timeline runtime contracts!).
	ActiveCommitmentProposals = InSaveData.SavedProposals;
	ActiveStandingAuthorizations = InSaveData.SavedAuthorizations;
	PendingObservationsByNPC.Reset();

	// 4. Restore per-NPC first-class tasks & learned routines (resetting actors absent from the snapshot so zero leaks survive!).
	TMap<FName, TArray<FEGA_AgentTask>> TasksByNPC;
	for (const FEGA_SavedAgentTasksRecord& Rec : InSaveData.SavedAgentTasks)
	{
		if (!Rec.NPCId.IsNone()) TasksByNPC.Add(Rec.NPCId, Rec.Tasks);
	}
	TMap<FName, TArray<FEGA_LearnedRoutine>> RoutinesByNPC;
	for (const FEGA_SavedLearnedRoutinesRecord& Rec : InSaveData.SavedLearnedRoutines)
	{
		if (!Rec.NPCId.IsNone()) RoutinesByNPC.Add(Rec.NPCId, Rec.Routines);
	}

	if (UWorld* World = GetWorld(); IsValid(World))
	{
		const TArray<FEGA_AgentTask> EmptyTasks;
		const TArray<FEGA_LearnedRoutine> EmptyRoutines;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Actor = *It;
			if (!IsValid(Actor)) continue;
			UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>();
			if (!IsValid(AgentComp) || !AgentComp->HasAgentAuthority()) continue;

			const FName NPCId = AgentComp->ResolveEffectiveNPCId();
			if (NPCId.IsNone()) continue;

			const TArray<FEGA_AgentTask>* SavedTaskPtr = TasksByNPC.Find(NPCId);
			AgentComp->RestoreTasksFromSaveGame(SavedTaskPtr ? *SavedTaskPtr : EmptyTasks);

			const TArray<FEGA_LearnedRoutine>* SavedRoutinePtr = RoutinesByNPC.Find(NPCId);
			AgentComp->RestoreLearnedRoutinesFromSaveGame(SavedRoutinePtr ? *SavedRoutinePtr : EmptyRoutines);
		}
	}

	return true;
}

bool UEGA_HarnessWorldSubsystem::CaptureWorldStateToSaveGame(UEGA_MemorySaveGame*& OutSaveGame) const
{
	if (!IsValid(OutSaveGame))
	{
		OutSaveGame = NewObject<UEGA_MemorySaveGame>(GetTransientPackage());
	}
	if (!IsValid(OutSaveGame)) return false;

	FEGA_WorldSaveData SaveData;
	if (!CaptureWorldStateToSaveData(SaveData)) return false;
	OutSaveGame->ApplyWorldSaveData(SaveData);
	if (OutSaveGame->SaveDescription.IsEmpty())
	{
		OutSaveGame->SaveDescription = FString::Printf(TEXT("EGA v5 World Snapshot (Day %d)"), SaveData.SavedDayIndex);
	}
	return true;
}

bool UEGA_HarnessWorldSubsystem::RestoreWorldStateFromSaveGame(const UEGA_MemorySaveGame* InSaveGame)
{
	if (!IsValid(InSaveGame)) return false;
	return RestoreWorldStateFromSaveData(InSaveGame->ToWorldSaveData());
}

void UEGA_HarnessWorldSubsystem::ClearEpistemicContractRuntimeState()
{
	ActiveCommitmentProposals.Reset();
	ActiveStandingAuthorizations.Reset();
	PendingObservationsByNPC.Reset();
}
