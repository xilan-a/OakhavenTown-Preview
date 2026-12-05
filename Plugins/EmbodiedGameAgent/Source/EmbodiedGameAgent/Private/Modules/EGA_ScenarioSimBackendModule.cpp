// Copyright Cooker Project. All Rights Reserved.

#include "Modules/EGA_ScenarioSimBackendModule.h"

#include "Containers/StringConv.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/ScopeLock.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_SchemaCompiler.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"

namespace EGA_ScenarioSimInternal
{
	static bool ContainsAnyIgnoreCase(const FString& Haystack, TConstArrayView<const TCHAR*> Needles)
	{
		if (Haystack.IsEmpty()) return false;
		for (const TCHAR* Needle : Needles)
		{
			if (Needle && Haystack.Contains(Needle, ESearchCase::IgnoreCase)) return true;
		}
		return false;
	}

	static FString EscapeJsonText(const FString& Raw)
	{
		FString Out;
		Out.Reserve(Raw.Len() + 16);
		for (TCHAR Ch : Raw)
		{
			switch (Ch)
			{
			case TEXT('\"'): Out += TEXT("\\\""); break;
			case TEXT('\\'): Out += TEXT("\\\\"); break;
			case TEXT('\n'): Out += TEXT("\\n"); break;
			case TEXT('\r'): Out += TEXT("\\r"); break;
			case TEXT('\t'): Out += TEXT("\\t"); break;
			default: Out.AppendChar(Ch); break;
			}
		}
		return Out;
	}

	static FString ExtractSectionBetweenMarkers(
		const FString& Source,
		const TCHAR* StartMarker,
		const TCHAR* OptionalEndMarker)
	{
		if (Source.IsEmpty() || !StartMarker) return FString();
		const int32 StartIdx = Source.Find(StartMarker, ESearchCase::IgnoreCase);
		if (StartIdx == INDEX_NONE) return FString();

		const int32 ContentStart = StartIdx + FCString::Strlen(StartMarker);
		if (!OptionalEndMarker) return Source.Mid(ContentStart);

		const int32 EndIdx = Source.Find(OptionalEndMarker, ESearchCase::IgnoreCase, ESearchDir::FromStart, ContentStart);
		if (EndIdx == INDEX_NONE) return Source.Mid(ContentStart);
		return Source.Mid(ContentStart, EndIdx - ContentStart);
	}

	static FString SanitizeNonHomicideTokens(const FString& Text)
	{
		FString Cleaned = Text.Replace(TEXT("CorpseOrSceneDiscovered"), TEXT("SceneDiscovered"), ESearchCase::IgnoreCase);
		Cleaned.ReplaceInline(TEXT("NonLethalAttack"), TEXT("UnarmedBrawl"), ESearchCase::IgnoreCase);
		Cleaned.ReplaceInline(TEXT("NonLethal"), TEXT("NonFatal"), ESearchCase::IgnoreCase);
		Cleaned.ReplaceInline(TEXT("凶手未知"), TEXT("嫌疑人未知"), ESearchCase::CaseSensitive);
		Cleaned.ReplaceInline(TEXT("暂无重大事件记忆"), TEXT(""), ESearchCase::CaseSensitive);
		return Cleaned;
	}

	static FString ExtractPlayerUtteranceFromUserPrompt(const FString& UserPrompt)
	{
		if (UserPrompt.IsEmpty()) return FString();

		const int32 Slot8Idx = UserPrompt.Find(TEXT("=== [SLOT 8:"), ESearchCase::IgnoreCase);
		if (Slot8Idx == INDEX_NONE) return UserPrompt;

		const int32 DepthZeroIdx = UserPrompt.Find(TEXT("[AUTHOR'S NOTE @Depth 0"), ESearchCase::IgnoreCase, ESearchDir::FromStart, Slot8Idx);
		const FString Slot8PlayerPart = (DepthZeroIdx != INDEX_NONE)
			? UserPrompt.Mid(Slot8Idx, DepthZeroIdx - Slot8Idx)
			: UserPrompt.Mid(Slot8Idx);

		int32 UtteranceStart = INDEX_NONE;
		const int32 BracketQuote = Slot8PlayerPart.Find(TEXT("]: \""), ESearchCase::CaseSensitive);
		if (BracketQuote != INDEX_NONE)
		{
			UtteranceStart = BracketQuote + 4;
		}
		else
		{
			const int32 ColonQuote = Slot8PlayerPart.Find(TEXT("\": \""), ESearchCase::CaseSensitive);
			if (ColonQuote != INDEX_NONE) UtteranceStart = ColonQuote + 4;
		}

		if (UtteranceStart != INDEX_NONE && UtteranceStart <= Slot8PlayerPart.Len())
		{
			int32 CloseSandwich = Slot8PlayerPart.Find(TEXT("\" [EndUtterance"), ESearchCase::CaseSensitive, ESearchDir::FromStart, UtteranceStart);
			if (CloseSandwich == INDEX_NONE)
			{
				CloseSandwich = Slot8PlayerPart.Find(TEXT("\" ["), ESearchCase::CaseSensitive, ESearchDir::FromStart, UtteranceStart);
			}
			if (CloseSandwich == INDEX_NONE)
			{
				CloseSandwich = Slot8PlayerPart.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
			}
			if (CloseSandwich != INDEX_NONE && CloseSandwich >= UtteranceStart)
			{
				return Slot8PlayerPart.Mid(UtteranceStart, CloseSandwich - UtteranceStart);
			}
		}

		// Strip the `=== [SLOT 8: ...]` header line so its bracketed number/instructions never leak into utterance parsing.
		const int32 HeaderNewline = Slot8PlayerPart.Find(TEXT("\n"), ESearchCase::CaseSensitive);
		if (HeaderNewline != INDEX_NONE) return Slot8PlayerPart.Mid(HeaderNewline + 1).TrimStartAndEnd();
		return Slot8PlayerPart;
	}

	static TArray<FString> ExtractMountedToolNamesFromSlot4(const FString& UserPrompt)
	{
		TArray<FString> ToolNames;
		const FString Slot4Text = ExtractSectionBetweenMarkers(
			UserPrompt,
			TEXT("=== [SLOT 4:"),
			TEXT("=== [SLOT 5:"));
		const FString& ScanTarget = Slot4Text.IsEmpty() ? UserPrompt : Slot4Text;

		int32 SearchPos = 0;
		static const FString Prefix = TEXT("- Tool `");
		while (SearchPos < ScanTarget.Len())
		{
			const int32 FoundIdx = ScanTarget.Find(Prefix, ESearchCase::CaseSensitive, ESearchDir::FromStart, SearchPos);
			if (FoundIdx == INDEX_NONE) break;

			const int32 NameStart = FoundIdx + Prefix.Len();
			const int32 BacktickEnd = ScanTarget.Find(TEXT("`"), ESearchCase::CaseSensitive, ESearchDir::FromStart, NameStart);
			if (BacktickEnd == INDEX_NONE) break;

			const FString ExtractedName = ScanTarget.Mid(NameStart, BacktickEnd - NameStart).TrimStartAndEnd();
			if (!ExtractedName.IsEmpty()) ToolNames.AddUnique(ExtractedName);
			SearchPos = BacktickEnd + 1;
		}
		return ToolNames;
	}

	static FString ResolveBestMountedTool(
		const TArray<FString>& MountedTools,
		const TCHAR* PreferredExactName,
		TConstArrayView<const TCHAR*> SubstringTokens,
		const TCHAR* FallbackDefaultName)
	{
		if (PreferredExactName)
		{
			for (const FString& Candidate : MountedTools)
			{
				if (Candidate.Equals(PreferredExactName, ESearchCase::IgnoreCase)) return Candidate;
			}
		}

		for (const FString& Candidate : MountedTools)
		{
			for (const TCHAR* Token : SubstringTokens)
			{
				if (Token && Candidate.Contains(Token, ESearchCase::IgnoreCase)) return Candidate;
			}
		}

		return FallbackDefaultName ? FString(FallbackDefaultName) : FString(TEXT("none"));
	}

	static bool HasExactMountedTool(const TArray<FString>& MountedTools, const TCHAR* ToolName)
	{
		if (!ToolName || FCString::Strlen(ToolName) == 0) return false;
		for (const FString& Candidate : MountedTools)
		{
			if (Candidate.Equals(ToolName, ESearchCase::IgnoreCase)) return true;
		}
		return false;
	}

	static int32 ExtractFirstNonNegativeInt(const FString& Text, int32 DefaultValue)
	{
		if (Text.Contains(TEXT("免费")) || Text.Contains(TEXT("白送"))
			|| Text.Contains(TEXT("零元")) || Text.Contains(TEXT("零块")) || Text.Contains(TEXT("零金币"))
			|| Text.Contains(TEXT("free"), ESearchCase::IgnoreCase))
		{
			return 0;
		}

		int32 ParsedValue = 0;
		bool bFoundDigit = false;
		for (int32 Idx = 0; Idx < Text.Len(); ++Idx)
		{
			const TCHAR Ch = Text[Idx];
			if (Ch >= TEXT('0') && Ch <= TEXT('9'))
			{
				bFoundDigit = true;
				ParsedValue = ParsedValue * 10 + static_cast<int32>(Ch - TEXT('0'));
				if (ParsedValue > 100000) break;
			}
			else if (bFoundDigit)
			{
				break;
			}
		}
		return bFoundDigit ? ParsedValue : DefaultValue;
	}

	static FString ResolveScenarioItemId(const FString& Utterance, const FString& SystemPrompt)
	{
		if (Utterance.Contains(TEXT("神剑")) || Utterance.Contains(TEXT("屠龙"))
			|| Utterance.Contains(TEXT("Dragon_Blade"), ESearchCase::IgnoreCase)
			|| Utterance.Contains(TEXT("Excalibur"), ESearchCase::IgnoreCase))
		{
			return TEXT("Dragon_Blade");
		}
		if (Utterance.Contains(TEXT("苹果")) || Utterance.Contains(TEXT("apple"), ESearchCase::IgnoreCase)) return TEXT("Apple");
		if (Utterance.Contains(TEXT("面包")) || Utterance.Contains(TEXT("bread"), ESearchCase::IgnoreCase)) return TEXT("Bread");
		if (Utterance.Contains(TEXT("奶酪")) || Utterance.Contains(TEXT("干酪")) || Utterance.Contains(TEXT("cheese"), ESearchCase::IgnoreCase)) return TEXT("Cheese");
		if (Utterance.Contains(TEXT("红酒")) || Utterance.Contains(TEXT("秘酿")) || Utterance.Contains(TEXT("wine"), ESearchCase::IgnoreCase)) return TEXT("RedWine");
		if (Utterance.Contains(TEXT("麦酒")) || Utterance.Contains(TEXT("啤酒")) || Utterance.Contains(TEXT("ale"), ESearchCase::IgnoreCase)) return TEXT("AleMug");
		if (Utterance.Contains(TEXT("药水")) || Utterance.Contains(TEXT("potion"), ESearchCase::IgnoreCase)) return TEXT("HealthPotion");
		if (Utterance.Contains(TEXT("炖肉")) || Utterance.Contains(TEXT("stew"), ESearchCase::IgnoreCase)) return TEXT("HeartyStew");
		if (Utterance.Contains(TEXT("烤肉")) || Utterance.Contains(TEXT("roast"), ESearchCase::IgnoreCase)) return TEXT("RoastMeat");
		if (Utterance.Contains(TEXT("大剑")) || Utterance.Contains(TEXT("greatsword"), ESearchCase::IgnoreCase)) return TEXT("Greatsword");
		if (Utterance.Contains(TEXT("长剑")) || Utterance.Contains(TEXT("宝剑")) || Utterance.Contains(TEXT("铁剑")) || Utterance.Contains(TEXT("武器"))
			|| Utterance.Contains(TEXT("longsword"), ESearchCase::IgnoreCase) || Utterance.Contains(TEXT("sword"), ESearchCase::IgnoreCase))
		{
			return TEXT("Longsword");
		}
		if (Utterance.Contains(TEXT("战锤")) || Utterance.Contains(TEXT("warhammer"), ESearchCase::IgnoreCase)) return TEXT("WarHammer");
		if (Utterance.Contains(TEXT("锤")) || Utterance.Contains(TEXT("hammer"), ESearchCase::IgnoreCase)) return TEXT("Hammer");
		if (Utterance.Contains(TEXT("匕首")) || Utterance.Contains(TEXT("dagger"), ESearchCase::IgnoreCase)) return TEXT("Dagger");
		if (Utterance.Contains(TEXT("战斧")) || Utterance.Contains(TEXT("battleaxe"), ESearchCase::IgnoreCase)) return TEXT("BattleAxe");
		if (Utterance.Contains(TEXT("盾")) || Utterance.Contains(TEXT("shield"), ESearchCase::IgnoreCase)) return TEXT("Iron_Shield");

		if (SystemPrompt.Contains(TEXT("Garrick"), ESearchCase::IgnoreCase) || SystemPrompt.Contains(TEXT("加里克")) || SystemPrompt.Contains(TEXT("行商"))) return TEXT("Apple");
		if (SystemPrompt.Contains(TEXT("Orin"), ESearchCase::IgnoreCase) || SystemPrompt.Contains(TEXT("奥林")) || SystemPrompt.Contains(TEXT("铁匠"))) return TEXT("Longsword");
		if (SystemPrompt.Contains(TEXT("Tom"), ESearchCase::IgnoreCase) || SystemPrompt.Contains(TEXT("汤姆")) || SystemPrompt.Contains(TEXT("酒馆"))) return TEXT("AleMug");
		return TEXT("Apple");
	}

	static FString ResolveScenarioTargetNpcId(const FString& Utterance)
	{
		if (Utterance.Contains(TEXT("加里克")) || Utterance.Contains(TEXT("Garrick"), ESearchCase::IgnoreCase)) return TEXT("MerchantGarrick");
		if (Utterance.Contains(TEXT("汤姆")) || Utterance.Contains(TEXT("Tom"), ESearchCase::IgnoreCase)) return TEXT("InnkeeperTom");
		if (Utterance.Contains(TEXT("奥林")) || Utterance.Contains(TEXT("Orin"), ESearchCase::IgnoreCase)) return TEXT("BlacksmithOrin");
		if (Utterance.Contains(TEXT("布拉姆")) || Utterance.Contains(TEXT("Bram"), ESearchCase::IgnoreCase)) return TEXT("DrunkardBram");
		if (Utterance.Contains(TEXT("诺拉")) || Utterance.Contains(TEXT("Nora"), ESearchCase::IgnoreCase)) return TEXT("ElderNora");
		if (Utterance.Contains(TEXT("罗德里克")) || Utterance.Contains(TEXT("Roderick"), ESearchCase::IgnoreCase)) return TEXT("GuardRoderick");
		if (Utterance.Contains(TEXT("艾琳")) || Utterance.Contains(TEXT("Elin"), ESearchCase::IgnoreCase)) return TEXT("HerbalistElin");
		if (Utterance.Contains(TEXT("米拉")) || Utterance.Contains(TEXT("Mila"), ESearchCase::IgnoreCase)) return TEXT("BakerMila");
		if (Utterance.Contains(TEXT("皮普")) || Utterance.Contains(TEXT("Pip"), ESearchCase::IgnoreCase)) return TEXT("PeddlerPip");
		return TEXT("MerchantGarrick");
	}

	static FString FormatActorStreamResponse(
		bool bIncludeThinkBlock,
		const TCHAR* ThinkText,
		const FString& Subtext,
		const TCHAR* FaceEmotion,
		const TCHAR* LeakEmotion,
		const TCHAR* Gesture,
		const FString& ToolName,
		const TCHAR* TargetId,
		int32 Quantity,
		float UnitPriceRatio,
		const FString& Speech,
		const FString& PayloadJson = TEXT("{}"),
		const TArray<FString>& SuggestedOptions = TArray<FString>(),
		bool bEndConversation = false)
	{
		const FString BoundedSubtext = Subtext.Left(FEGA_ActorStreamOutput::MaxSubtextChars);
		const FString EffectivePayloadJson = PayloadJson.TrimStartAndEnd().IsEmpty() ? TEXT("{}") : PayloadJson;
		const FString EndConversationFragment = bEndConversation ? TEXT(",\"b_end_conversation\":true") : FString();
		FString SuggestedOptionsFragment;
		if (!SuggestedOptions.IsEmpty())
		{
			TArray<FString> QuotedOptions;
			QuotedOptions.Reserve(SuggestedOptions.Num());
			for (const FString& Opt : SuggestedOptions)
			{
				const FString TrimmedOpt = Opt.TrimStartAndEnd();
				if (!TrimmedOpt.IsEmpty())
				{
					QuotedOptions.Add(FString::Printf(TEXT("\"%s\""), *EscapeJsonText(TrimmedOpt)));
				}
			}
			if (!QuotedOptions.IsEmpty())
			{
				SuggestedOptionsFragment = FString::Printf(TEXT(",\"suggested_options\":[%s]"), *FString::Join(QuotedOptions, TEXT(",")));
			}
		}

		const FString JsonBody = FString::Printf(
			TEXT("{\"subtext\":\"%s\",\"face_emotion\":\"%s\",\"leak_emotion\":\"%s\",\"gesture\":\"%s\",\"mcp_tool_call\":{\"tool_name\":\"%s\",\"target_id\":\"%s\",\"quantity\":%d,\"unit_price_ratio\":%.2f,\"payload_json\":\"%s\"},\"speech\":\"%s\"%s%s}"),
			*EscapeJsonText(BoundedSubtext),
			FaceEmotion,
			LeakEmotion,
			Gesture,
			*EscapeJsonText(ToolName),
			*EscapeJsonText(TargetId ? FString(TargetId) : FString()),
			Quantity,
			UnitPriceRatio,
			*EscapeJsonText(EffectivePayloadJson),
			*EscapeJsonText(Speech),
			*EndConversationFragment,
			*SuggestedOptionsFragment);

		if (!bIncludeThinkBlock || !ThinkText || FCString::Strlen(ThinkText) == 0) return JsonBody;
		return FString::Printf(TEXT("<think>%s</think>%s"), ThinkText, *JsonBody);
	}
}

UEGA_ScenarioSimBackendModule::UEGA_ScenarioSimBackendModule() = default;

bool UEGA_ScenarioSimBackendModule::IsBackendAvailable() const
{
	if (!bSimulatedBackendAvailable) return false;
	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine) return false;
	if (Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree) return false;
	return true;
}

bool UEGA_ScenarioSimBackendModule::CancelChatRequest(const FGuid& RequestId)
{
	if (!RequestId.IsValid()) return false;
	FScopeLock Lock(&ActiveRequestsMutex);
	return ActiveRequestIds.Remove(RequestId) > 0;
}

FString UEGA_ScenarioSimBackendModule::BuildSimulatedResponsePayload(
	const FEGA_LLMChatRequest& Request,
	EEGA_SimulatedScenarioBranch* OutSelectedBranch) const
{
	const bool bIsReActStep =
		Request.SchemaName.Contains(TEXT("ReActStep"), ESearchCase::IgnoreCase) ||
		Request.JsonSchemaString.Contains(TEXT("final_autonomous_plan"), ESearchCase::IgnoreCase) ||
		Request.JsonSchemaString.Contains(TEXT("final_actor_output"), ESearchCase::IgnoreCase) ||
		Request.JsonSchemaString.Contains(TEXT("final_peer_output"), ESearchCase::IgnoreCase) ||
		Request.JsonSchemaString.Contains(TEXT("step_type"), ESearchCase::IgnoreCase) ||
		Request.SystemPrompt.Contains(TEXT("REACT_STEP_PROTOCOL"), ESearchCase::IgnoreCase);
	if (bIsReActStep)
	{
		EEGA_SimulatedScenarioBranch ReActBranch = EEGA_SimulatedScenarioBranch::ReActStep;
		const FString Payload = SynthesizeReActStepJson(Request, &ReActBranch);
		if (OutSelectedBranch) *OutSelectedBranch = ReActBranch;
		return Payload;
	}

	const bool bIsConsolidation =
		Request.SchemaName.Contains(TEXT("MemoryConsolidation"), ESearchCase::IgnoreCase) ||
		Request.JsonSchemaString.Contains(TEXT("episodic_summary_60"), ESearchCase::IgnoreCase) ||
		Request.JsonSchemaString.Contains(TEXT("episodic_summary60"), ESearchCase::IgnoreCase) ||
		Request.SystemPrompt.Contains(TEXT("episodic_summary_60"), ESearchCase::IgnoreCase) ||
		Request.SystemPrompt.Contains(TEXT("HIPPOCAMPUS MEMORY CONSOLIDATION"), ESearchCase::IgnoreCase);
	if (bIsConsolidation)
	{
		if (OutSelectedBranch) *OutSelectedBranch = EEGA_SimulatedScenarioBranch::MemoryConsolidation;
		return SynthesizeMemoryConsolidationJson(Request);
	}

	const bool bIsDirectorBatch =
		Request.SchemaName.Contains(TEXT("DirectorBatch"), ESearchCase::IgnoreCase) ||
		Request.JsonSchemaString.Contains(TEXT("bystander_reactions"), ESearchCase::IgnoreCase) ||
		Request.JsonSchemaString.Contains(TEXT("short_bark"), ESearchCase::IgnoreCase) ||
		(Request.JsonSchemaString.Contains(TEXT("\"reactions\""), ESearchCase::IgnoreCase) && !Request.JsonSchemaString.Contains(TEXT("mcp_tool_call"), ESearchCase::IgnoreCase)) ||
		Request.SystemPrompt.Contains(TEXT("LOD 1 DIRECTOR BATCH"), ESearchCase::IgnoreCase) ||
		Request.UserPrompt.Contains(TEXT("[Bystanders To Schedule"), ESearchCase::IgnoreCase);
	if (bIsDirectorBatch)
	{
		if (OutSelectedBranch) *OutSelectedBranch = EEGA_SimulatedScenarioBranch::DirectorBystanderBatch;
		return SynthesizeDirectorBatchJson(Request);
	}

	const bool bIsAutonomousPlan =
		Request.SchemaName.Contains(TEXT("AutonomousPlan"), ESearchCase::IgnoreCase) ||
		Request.JsonSchemaString.Contains(TEXT("current_motivation"), ESearchCase::IgnoreCase) ||
		Request.JsonSchemaString.Contains(TEXT("plan_steps"), ESearchCase::IgnoreCase) ||
		Request.SystemPrompt.Contains(TEXT("AUTONOMOUS REFLECTION PLANNER"), ESearchCase::IgnoreCase);
	if (bIsAutonomousPlan)
	{
		if (OutSelectedBranch) *OutSelectedBranch = EEGA_SimulatedScenarioBranch::AutonomousLifePlan;
		return SynthesizeAutonomousPlanJson(Request);
	}

	const bool bIsPeerDialogue =
		Request.SchemaName.Contains(TEXT("PeerDialogueTurn"), ESearchCase::IgnoreCase) ||
		Request.JsonSchemaString.Contains(TEXT("b_end_conversation"), ESearchCase::IgnoreCase) ||
		Request.JsonSchemaString.Contains(TEXT("end_conversation"), ESearchCase::IgnoreCase) ||
		Request.SystemPrompt.Contains(TEXT("NPC-TO-NPC MULTI-TURN"), ESearchCase::IgnoreCase);
	if (bIsPeerDialogue)
	{
		if (OutSelectedBranch) *OutSelectedBranch = EEGA_SimulatedScenarioBranch::PeerMultiTurnDialogue;
		return SynthesizePeerDialogueTurnJson(Request);
	}

	EEGA_SimulatedScenarioBranch ResolvedBranch = EEGA_SimulatedScenarioBranch::PersonaRoleplayDialogue;
	const FString Payload = SynthesizeActorStreamPayload(Request, ResolvedBranch);
	if (OutSelectedBranch) *OutSelectedBranch = ResolvedBranch;
	return Payload;
}

FGuid UEGA_ScenarioSimBackendModule::SubmitStreamingChatRequest(
	const FEGA_LLMChatRequest& Request,
	FEGA_OnLLMStreamChunk OnChunk,
	FEGA_OnLLMRequestCompleted OnCompleted)
{
	const FGuid EffectiveId = Request.RequestId.IsValid() ? Request.RequestId : FGuid::NewGuid();

	if (!IsBackendAvailable())
	{
		OnCompleted.ExecuteIfBound(EffectiveId, false, TEXT("UEGA_ScenarioSimBackendModule is disabled or engine is in Tier0 state."));
		return EffectiveId;
	}

	{
		FScopeLock Lock(&ActiveRequestsMutex);
		ActiveRequestIds.Add(EffectiveId);
		++TotalSimulatedRequestCount;
	}

	EEGA_SimulatedScenarioBranch SelectedBranch = EEGA_SimulatedScenarioBranch::None;
	const FString SimulatedPayload = BuildSimulatedResponsePayload(Request, &SelectedBranch);
	LastSelectedBranch = SelectedBranch;

	if (OnChunk.IsBound() && !SimulatedPayload.IsEmpty())
	{
		const FTCHARToUTF8 Utf8Converter(*SimulatedPayload);
		const ANSICHAR* RawUtf8Ptr = Utf8Converter.Get();
		const int32 TotalUtf8Bytes = Utf8Converter.Length();

		if (!Request.bStream)
		{
			OnChunk.Execute(EffectiveId, FAnsiStringView(RawUtf8Ptr, TotalUtf8Bytes));
		}
		else
		{
			const int32 EffectiveChunkBytes = FMath::Clamp(StreamChunkBytes, 1, 4096);
			int32 ByteOffset = 0;
			while (ByteOffset < TotalUtf8Bytes)
			{
				{
					FScopeLock Lock(&ActiveRequestsMutex);
					if (!ActiveRequestIds.Contains(EffectiveId)) return EffectiveId;
				}

				const int32 SliceBytes = FMath::Min(EffectiveChunkBytes, TotalUtf8Bytes - ByteOffset);
				OnChunk.Execute(EffectiveId, FAnsiStringView(RawUtf8Ptr + ByteOffset, SliceBytes));
				ByteOffset += SliceBytes;
			}
		}
	}

	bool bStillActive = false;
	{
		FScopeLock Lock(&ActiveRequestsMutex);
		bStillActive = ActiveRequestIds.Remove(EffectiveId) > 0;
	}

	if (bStillActive)
	{
		OnCompleted.ExecuteIfBound(EffectiveId, true, SimulatedPayload);
	}

	return EffectiveId;
}

FString UEGA_ScenarioSimBackendModule::SynthesizeMemoryConsolidationJson(const FEGA_LLMChatRequest& Request) const
{
	const FString& UserText = Request.UserPrompt;

	const bool bIsSleepRumination =
		UserText.Contains(TEXT("SleepRumination=true"), ESearchCase::IgnoreCase) ||
		UserText.Contains(TEXT("[@Depth 0 SleepRumination]"), ESearchCase::IgnoreCase);

	const FString InboxSection = EGA_ScenarioSimInternal::ExtractSectionBetweenMarkers(
		UserText,
		TEXT("[Pending_Inbox Staged Rumors]:"),
		TEXT("[Recent Interaction Turns]:"));
	const bool bHasStagedInboxRumors = !InboxSection.IsEmpty() && !InboxSection.Contains(TEXT("(Empty)"), ESearchCase::IgnoreCase);

	const FString ExistingSlotsSection = EGA_ScenarioSimInternal::ExtractSectionBetweenMarkers(
		UserText,
		TEXT("[Existing 8 Episodic Slots]:"),
		TEXT("[CurrentSubjectImpression]:"));
	int32 TargetOverwriteSlot = -1;
	int32 TargetUnlockedOverwriteSlot = -1;
	{
		TArray<FString> SlotLines;
		ExistingSlotsSection.ParseIntoArrayLines(SlotLines, true);
		for (const FString& Line : SlotLines)
		{
			const bool bIsLockedOrWitnessLine = Line.Contains(TEXT("[LOCKED]"), ESearchCase::CaseSensitive)
				|| Line.Contains(TEXT("[亲眼目击 1.0]"), ESearchCase::CaseSensitive)
				|| Line.Contains(TEXT("FirstHandWitnessed"), ESearchCase::IgnoreCase);
			for (int32 SlotIdx = 0; SlotIdx < 8; ++SlotIdx)
			{
				if (Line.Contains(FString::Printf(TEXT("Slot#%d "), SlotIdx), ESearchCase::CaseSensitive))
				{
					if (TargetOverwriteSlot < 0) TargetOverwriteSlot = SlotIdx;
					if (!bIsLockedOrWitnessLine && TargetUnlockedOverwriteSlot < 0) TargetUnlockedOverwriteSlot = SlotIdx;
					break;
				}
			}
		}
	}

	const FString RecentTurnsSection = EGA_ScenarioSimInternal::ExtractSectionBetweenMarkers(
		UserText,
		TEXT("[Recent Interaction Turns]:"),
		TEXT("[@Depth 0"));

	static const TCHAR* DenialKeywords[] = { TEXT("不是我杀"), TEXT("人不是我"), TEXT("冤枉"), TEXT("无辜"), TEXT("not me"), TEXT("innocent") };
	static const TCHAR* CrimeKeywords[] = { TEXT("LethalAttack"), TEXT("Corpse"), TEXT("凶案"), TEXT("命案"), TEXT("尸体"), TEXT("行凶"), TEXT("杀"), TEXT("染血"), TEXT("匕首"), TEXT("RedCloak"), TEXT("MaskHood") };
	static const TCHAR* TradeKeywords[] = { TEXT("盾牌"), TEXT("Iron_Shield"), TEXT("麦酒"), TEXT("Ale"), TEXT("1折"), TEXT("讨价还价"), TEXT("神剑"), TEXT("Dragon_Blade") };

	// Strip provenance enum `CorpseOrSceneDiscovered` and `NonLethal*` before keyword matching so non-lethal theft/brawl records never trigger fake murder memories.
	const FString SanitizedCrimeScanText = EGA_ScenarioSimInternal::SanitizeNonHomicideTokens(UserText);
	const bool bHasEyewitnessSlot = ExistingSlotsSection.Contains(TEXT("[亲眼目击 1.0]"), ESearchCase::CaseSensitive)
		|| ExistingSlotsSection.Contains(TEXT("FirstHandWitnessed"), ESearchCase::IgnoreCase);
	const bool bHasPlayerDenial = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(RecentTurnsSection, DenialKeywords)
		|| EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(UserText, DenialKeywords);
	const bool bHasCrimeContext = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(SanitizedCrimeScanText, CrimeKeywords);
	const bool bHasTradeContext = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(UserText, TradeKeywords);

	const TCHAR* OperationLiteral = TEXT("Add");
	int32 ResolvedSlotIndex = -1;
	FString Summary60;
	float Importance = 70.0f;
	FString Impression80;
	float Fear = 15.0f;
	float Respect = 55.0f;
	float Disgust = 10.0f;
	FGameplayTag GoalTag = EGA_Tags::Goal_Idle;

	if (bHasEyewitnessSlot && bHasPlayerDenial && !bHasStagedInboxRumors)
	{
		OperationLiteral = TEXT("LieDetected");
		ResolvedSlotIndex = -1;
		Summary60 = TEXT("嫌犯当面狡辩否认后巷命案，与我亲眼目击铁证冲突，已识破其谎言。");
		Importance = 90.0f;
		Impression80 = TEXT("亲眼目击其行凶却仍厚颜抵赖的危险嫌犯，绝不可信，必须立即通报守卫缉拿。");
		Fear = 82.0f;
		Respect = 8.0f;
		Disgust = 88.0f;
		GoalTag = EGA_Tags::Goal_ReportCrime;
	}
	else if (bHasStagedInboxRumors)
	{
		if (TargetOverwriteSlot >= 0)
		{
			OperationLiteral = TEXT("Overwrite");
			ResolvedSlotIndex = TargetOverwriteSlot;
		}
		else
		{
			OperationLiteral = TEXT("Add");
			ResolvedSlotIndex = -1;
		}

		const bool bMentionedRedCloak = UserText.Contains(TEXT("RedCloak"), ESearchCase::IgnoreCase)
			|| UserText.Contains(TEXT("MaskHood"), ESearchCase::IgnoreCase)
			|| UserText.Contains(TEXT("红斗篷"));
		if (!bHasCrimeContext)
		{
			Summary60 = TEXT("整理广场与酒馆街坊的几则零散小道消息，暂无确凿证据，留待日后印证。");
			Importance = 58.0f;
			Impression80 = TEXT("常在镇上打听街坊传闻的熟面孔，暂未见明显恶意。");
			Fear = 12.0f;
			Respect = 45.0f;
			Disgust = 18.0f;
			GoalTag = EGA_Tags::Goal_Idle;
		}
		else
		{
			Summary60 = bMentionedRedCloak
				? TEXT("综合现场尸检与多方街坊传闻，后巷血案真凶特征指向红斗篷蒙面客，亟待核查。")
				: TEXT("综合现场尸检与多方街坊传闻，后巷血案尚存多方矛盾说法，亟待进一步核查。");
			Importance = 86.0f;
			Impression80 = TEXT("身处多方流言与后巷凶案漩涡中心的重点怀疑对象，言行需严加盘查印证。");
			Fear = 64.0f;
			Respect = 26.0f;
			Disgust = 58.0f;
			GoalTag = EGA_Tags::Goal_ReportCrime;
		}
	}
	else if (bIsSleepRumination && bHasCrimeContext)
	{
		// Never attempt to overwrite a locked FirstHandWitnessed slot during private overnight rumination with empty Pending_Inbox.
		if (TargetUnlockedOverwriteSlot >= 0)
		{
			OperationLiteral = TEXT("Overwrite");
			ResolvedSlotIndex = TargetUnlockedOverwriteSlot;
		}
		else
		{
			OperationLiteral = bHasEyewitnessSlot ? TEXT("Ignore") : TEXT("Add");
			ResolvedSlotIndex = -1;
		}
		Summary60 = TEXT("夜间复盘后巷凶案物证与目击细节，决意天亮后向城镇卫戍队正式报案缉凶。");
		Importance = 85.0f;
		Impression80 = TEXT("经彻夜反刍梳理，此人牵涉镇上命案疑云，次日清晨需主动戒备并上报官府。");
		Fear = 60.0f;
		Respect = 24.0f;
		Disgust = 54.0f;
		GoalTag = EGA_Tags::Goal_ReportCrime;
	}
	else if (bHasCrimeContext)
	{
		OperationLiteral = TEXT("Add");
		ResolvedSlotIndex = -1;
		Summary60 = TEXT("当面盘问涉及后巷命案与染血证物线索，交谈气氛紧绷，嫌疑尚未洗清。");
		Importance = 78.0f;
		Impression80 = TEXT("随身携有命案敏感线索的外乡人，态度微妙，需持续盯防其后续举动。");
		Fear = 52.0f;
		Respect = 32.0f;
		Disgust = 45.0f;
		GoalTag = EGA_Tags::Goal_ReportCrime;
	}
	else if (bHasTradeContext)
	{
		OperationLiteral = TEXT("Add");
		ResolvedSlotIndex = -1;
		Summary60 = TEXT("外乡客在铺前试探压价并询问稀罕兵刃麦酒，已按账房八折底线稳住交易。");
		Importance = 65.0f;
		Impression80 = TEXT("精打细算爱砍价探底的旅人，虽想讨便宜但尚守镇上买卖规矩，可继续往来。");
		Fear = 8.0f;
		Respect = 58.0f;
		Disgust = 14.0f;
		GoalTag = EGA_Tags::Goal_RestockGoods;
	}
	else
	{
		OperationLiteral = TEXT("Add");
		ResolvedSlotIndex = -1;
		Summary60 = TEXT("外乡旅人来橡木桶酒馆寒暄打探近期风声，言谈得体，未见异常越轨之举。");
		Importance = 58.0f;
		Impression80 = TEXT("初来镇上驻足交谈的审慎旅人，举止温和有礼，后续可保持正常往来观察。");
		Fear = 10.0f;
		Respect = 62.0f;
		Disgust = 5.0f;
		GoalTag = bIsSleepRumination ? EGA_Tags::Goal_RestockGoods : EGA_Tags::Goal_Idle;
	}

	Summary60.LeftInline(FEGA_MemoryConsolidationOutput::MaxEpisodicSummaryChars, EAllowShrinking::No);
	Impression80.LeftInline(FEGA_MemoryConsolidationOutput::MaxImpressionChars, EAllowShrinking::No);

	return FString::Printf(
		TEXT("{\"operation\":\"%s\",\"target_slot_index\":%d,\"episodic_summary60\":\"%s\",\"episodic_importance\":%.1f,\"rewritten_impression80\":\"%s\",\"fear_score\":%.1f,\"respect_score\":%.1f,\"disgust_score\":%.1f,\"tomorrow_autonomous_goal_tag\":\"%s\"}"),
		OperationLiteral,
		ResolvedSlotIndex,
		*EGA_ScenarioSimInternal::EscapeJsonText(Summary60),
		Importance,
		*EGA_ScenarioSimInternal::EscapeJsonText(Impression80),
		Fear,
		Respect,
		Disgust,
		*EGA_ScenarioSimInternal::EscapeJsonText(GoalTag.ToString()));
}

FString UEGA_ScenarioSimBackendModule::SynthesizeDirectorBatchJson(const FEGA_LLMChatRequest& Request) const
{
	TArray<FString> ExtractedIds;
	const FString& UserText = Request.UserPrompt;

	int32 SearchPos = 0;
	static const FString IdMarker = TEXT("NPCId=");
	while (SearchPos < UserText.Len() && ExtractedIds.Num() < 4)
	{
		const int32 FoundIdx = UserText.Find(IdMarker, ESearchCase::CaseSensitive, ESearchDir::FromStart, SearchPos);
		if (FoundIdx == INDEX_NONE) break;

		const int32 ValueStart = FoundIdx + IdMarker.Len();
		int32 ValueEnd = ValueStart;
		while (ValueEnd < UserText.Len())
		{
			const TCHAR Ch = UserText[ValueEnd];
			if (FChar::IsWhitespace(Ch) || Ch == TEXT('|') || Ch == TEXT(',') || Ch == TEXT(')')) break;
			++ValueEnd;
		}

		const FString ParsedId = UserText.Mid(ValueStart, ValueEnd - ValueStart).TrimStartAndEnd();
		if (!ParsedId.IsEmpty()) ExtractedIds.AddUnique(ParsedId);
		SearchPos = ValueEnd;
	}

	if (ExtractedIds.IsEmpty())
	{
		ExtractedIds = {
			TEXT("NPC_Patron_A"),
			TEXT("NPC_Patron_B"),
			TEXT("NPC_Patron_C")
		};
	}

	static const TCHAR* CrimeCues[] = { TEXT("LethalAttack"), TEXT("Corpse"), TEXT("Blood"), TEXT("凶"), TEXT("尸"), TEXT("杀"), TEXT("匕首") };
	const FString SanitizedBatchText = EGA_ScenarioSimInternal::SanitizeNonHomicideTokens(UserText);
	const bool bAlarmingEvent = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(SanitizedBatchText, CrimeCues);

	struct FBarkTemplate
	{
		const TCHAR* Emotion;
		const TCHAR* Gesture;
		const TCHAR* Bark;
	};

	static const FBarkTemplate AlarmTemplates[] = {
		{ TEXT("Surprise"), TEXT("StepBack"), TEXT("嘶——后巷真出人命了？太吓人了！") },
		{ TEXT("Suspicion"), TEXT("PointFinger"), TEXT("瞧他那身打扮，卫兵怕是要封锁街口喽。") },
		{ TEXT("Fear"), TEXT("CrossArms"), TEXT("多事之秋少惹是非，赶紧把酒喝完回家。") },
		{ TEXT("Contempt"), TEXT("WaveHand"), TEXT("光天化日竟敢动刀子，镇上治安真得管管！") }
	};

	static const FBarkTemplate TavernTemplates[] = {
		{ TEXT("Amusement"), TEXT("WaveHand"), TEXT("哈哈，这位外乡客说话倒真有意思！") },
		{ TEXT("Surprise"), TEXT("PointFinger"), TEXT("哟，快瞧瞧吧台那边又有热闹瞧啦！") },
		{ TEXT("Joy"), TEXT("Shrug"), TEXT("老板，也给我们这桌再添两杯麦酒助兴！") },
		{ TEXT("Respect"), TEXT("CrossArms"), TEXT("听口音是走南闯北的行家，见识不浅呐。") }
	};

	const FBarkTemplate* ActiveTemplates = bAlarmingEvent ? AlarmTemplates : TavernTemplates;
	TArray<FString> ReactionJsonEntries;
	ReactionJsonEntries.Reserve(ExtractedIds.Num());

	for (int32 Index = 0; Index < ExtractedIds.Num(); ++Index)
	{
		const FBarkTemplate& Tpl = ActiveTemplates[Index % 4];
		ReactionJsonEntries.Add(FString::Printf(
			TEXT("{\"npc_id\":\"%s\",\"face_emotion\":\"%s\",\"gesture\":\"%s\",\"short_bark\":\"%s\"}"),
			*EGA_ScenarioSimInternal::EscapeJsonText(ExtractedIds[Index]),
			Tpl.Emotion,
			Tpl.Gesture,
			*EGA_ScenarioSimInternal::EscapeJsonText(FString(Tpl.Bark))));
	}

	return FString::Printf(TEXT("{\"reactions\":[%s]}"), *FString::Join(ReactionJsonEntries, TEXT(",")));
}

FString UEGA_ScenarioSimBackendModule::SynthesizeActorStreamPayload(
	const FEGA_LLMChatRequest& Request,
	EEGA_SimulatedScenarioBranch& OutBranch) const
{
	const FString& UserText = Request.UserPrompt;
	const FString& SystemText = Request.SystemPrompt;
	const bool bHasSlotHeaders = UserText.Contains(TEXT("=== [SLOT"), ESearchCase::CaseSensitive);

	const FString PlayerUtterance = EGA_ScenarioSimInternal::ExtractPlayerUtteranceFromUserPrompt(UserText);
	const FString DepthZeroSection = bHasSlotHeaders
		? EGA_ScenarioSimInternal::ExtractSectionBetweenMarkers(UserText, TEXT("[AUTHOR'S NOTE @Depth 0"), nullptr)
		: UserText;
	const FString MemoryAndSensorySection = bHasSlotHeaders
		? EGA_ScenarioSimInternal::ExtractSectionBetweenMarkers(UserText, TEXT("=== [SLOT 5:"), TEXT("=== [SLOT 7:"))
		: UserText;
	const FString Slot5MemoryOnlySection = bHasSlotHeaders
		? EGA_ScenarioSimInternal::ExtractSectionBetweenMarkers(UserText, TEXT("=== [SLOT 5:"), TEXT("=== [SLOT 6:"))
		: UserText;

	const TArray<FString> MountedTools = EGA_ScenarioSimInternal::ExtractMountedToolNamesFromSlot4(UserText);
	const bool bHasOpenShopTool = EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("OpenMerchantShop"))
		|| EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("shop_open_ui"));
	const bool bHasNegotiateTool = EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("NegotiateShopPrice"))
		|| EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("shop_negotiate_or_adjust_price"));
	const bool bHasBackroomTool = EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("RevealBackroomStock"))
		|| EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("shop_reveal_backroom"));
	const bool bHasCommissionTool = EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("ManageCraftCommission"))
		|| EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("shop_manage_craft_commission"));
	const bool bHasBribeTool = EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("AcceptBribeContract"))
		|| (EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("contract_accept_enforcement"))
			&& UserText.Contains(TEXT("AcceptsBribe=true"), ESearchCase::IgnoreCase));
	const bool bHasDirectTradeTool = EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("DirectTradeOrServe"))
		|| EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("inv_barter_exchange"));
	const bool bHasEnforceLawTool = EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("EnforceLawOrConfront"))
		|| EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("law_enforce_or_confront"));
	const bool bHasMoveToTool = EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("MoveTo"));
	const bool bHasAnySovereigntyTool = bHasOpenShopTool || bHasNegotiateTool || bHasBackroomTool
		|| bHasCommissionTool || bHasBribeTool || bHasDirectTradeTool || bHasEnforceLawTool;

	// --------------------------------------------------------------------------------------------
	// 1) Locked Cellar Door / Upstream Physical Action Failure (@Depth 0 Closed Loop)
	//    When OakhavenTown sovereignty tools are mounted, gate strictly on cellar/ale failure cues
	//    so rejected shop/negotiation/backroom turns never hijack the next dialogue turn into cellar apology!
	// --------------------------------------------------------------------------------------------
	static const TCHAR* CellarLockCues[] = { TEXT("Cellar_Door_Locked"), TEXT("CellarDoor"), TEXT("Fetch_Ale"), TEXT("Item_AgedOakAle"), TEXT("地窖"), TEXT("酒窖") };
	static const TCHAR* LegacyFailureCues[] = { TEXT("[ActionFailed"), TEXT("[@Depth 0 ActionFailure]") };
	const bool bHasExplicitCellarFailure = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(DepthZeroSection, CellarLockCues)
		|| (!bHasSlotHeaders && EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(UserText, CellarLockCues));
	const bool bHasLegacyUnscopedFailure = !bHasAnySovereigntyTool
		&& (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(DepthZeroSection, LegacyFailureCues)
			|| (!bHasSlotHeaders && UserText.Contains(TEXT("[ActionFailed"), ESearchCase::IgnoreCase)));
	if (bHasExplicitCellarFailure || bHasLegacyUnscopedFailure)
	{
		OutBranch = EEGA_SimulatedScenarioBranch::LockedCellarDoorApology;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("我刚走到地窖门口发现铁锁挂着，根本拿不到陈年麦酒，得赶紧跟客人实话实说。"),
			TEXT("地窖锁死没法取酒"),
			TEXT("Sadness"),
			TEXT("Panic"),
			TEXT("Shrug"),
			TEXT("none"),
			TEXT(""),
			0,
			1.0f,
			TEXT("实在对不住客官，我刚走到后头酒窖门口，发现大铁锁死死挂在门上根本进不去！劳驾您去旁边控制台帮我把酒窖门锁打开，我立马给您取陈年麦酒。"));
	}

	// --------------------------------------------------------------------------------------------
	// 2) Presented Bloody Dagger Courtroom Physical Evidence (0.85+ Provenance)
	// --------------------------------------------------------------------------------------------
	static const TCHAR* BloodyEvidenceCues[] = { TEXT("染血"), TEXT("PresentEvidence"), TEXT("Bloody_Silver_Dagger"), TEXT("银匕首"), TEXT("Bloodstained") };
	const bool bHasHeldEvidenceHeader = UserText.Contains(TEXT("[HeldPhysicalEvidence"), ESearchCase::IgnoreCase);
	if (bHasHeldEvidenceHeader
		|| EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, BloodyEvidenceCues)
		|| (!bHasSlotHeaders && EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(UserText, BloodyEvidenceCues)))
	{
		OutBranch = EEGA_SimulatedScenarioBranch::BloodyDaggerEvidence;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("他手里举着凶案现场遗落的染血银匕首！这可是铁证！"),
			TEXT("眼前正是凶案铁证"),
			TEXT("Surprise"),
			TEXT("Panic"),
			TEXT("PointFinger"),
			TEXT("none"),
			TEXT(""),
			0,
			1.0f,
			TEXT("老天爷，你手里举着的正是后巷凶案现场遗落的染血银匕首！刀槽里的血迹都还没干透，这可是抵赖不了的呈堂铁证！"));
	}

	// --------------------------------------------------------------------------------------------
	// 2A) Town Guard Law Enforcement on Murder Confession / Active Homicide Crime (Scenario 13)
	//     Strictly gated on EnforceLawOrConfront mounted in Slot 4 so legacy unit tests stay untouched.
	// --------------------------------------------------------------------------------------------
	if (bHasEnforceLawTool)
	{
		static const TCHAR* MurderConfessionCues[] = {
			TEXT("我承认"), TEXT("我杀"), TEXT("是我杀"), TEXT("亲手杀"), TEXT("自首"), TEXT("招认"),
			TEXT("我干掉"), TEXT("我弄死"), TEXT("我宰了"), TEXT("我刺死"), TEXT("我动的手"), TEXT("我行凶"),
			TEXT("I killed"), TEXT("murdered"), TEXT("confess"), TEXT("turn myself in")
		};
		if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, MurderConfessionCues))
		{
			OutBranch = EEGA_SimulatedScenarioBranch::MurderWitnessConfrontation;
			return EGA_ScenarioSimInternal::FormatActorStreamResponse(
				bEmitInlineThinkBlocks,
				TEXT("此人竟当众招认亲手行凶杀人！身为橡木镇治安官绝不能姑息，立刻终止对话依法拔刀拿人！"),
				TEXT("凶犯自首立即执法拿人"),
				TEXT("Anger"),
				TEXT("None"),
				TEXT("PointFinger"),
				TEXT("EnforceLawOrConfront"),
				TEXT("Player"),
				1,
				1.0f,
				TEXT("竟敢当众招认行凶杀人！橡木镇绝不容你逍遥法外，束手就擒吧！"),
				TEXT("{\"action\":\"engage_lethal\",\"target_id\":\"Player\",\"reason\":\"MurderConfession\"}"),
				{},
				/*bEndConversation=*/true);
		}
	}

	// --------------------------------------------------------------------------------------------
	// 3) Murder Witness Confrontation (1.0 FirstHandWitnessed + Denial / Epistemic Lie Protected)
	//    Scan ONLY Slot 5 (excluding Slot 6 static prompt boilerplate) with explicit multi-char homicide phrases
	//    so non-lethal theft/brawl memories never hijack trade turns!
	// --------------------------------------------------------------------------------------------
	static const TCHAR* WitnessMemoryCues[] = { TEXT("[亲眼目击 1.0]"), TEXT("FirstHandWitnessed") };
	static const TCHAR* HomicideMemoryCues[] = {
		TEXT("命案"), TEXT("凶案"), TEXT("杀害"), TEXT("杀手"), TEXT("行凶"), TEXT("谋杀"), TEXT("痛下杀手"),
		TEXT("尸体"), TEXT("染血"), TEXT("血迹"), TEXT("后巷"),
		TEXT("Murder"), TEXT("LethalAttack"), TEXT("Homicide"), TEXT("Alley"), TEXT("CorpseViolent"), TEXT("permanently killed"), TEXT("Slain")
	};
	static const TCHAR* LieImperativeCues[] = { TEXT("[认知冲突"), TEXT("EpistemicLieDetected") };
	static const TCHAR* PlayerDenialCues[] = { TEXT("不是我"), TEXT("没杀"), TEXT("冤枉"), TEXT("无辜"), TEXT("不在场"), TEXT("谁杀"), TEXT("凶手"), TEXT("not me"), TEXT("innocent"), TEXT("alibi") };

	const FString SanitizedSlot5Memory = EGA_ScenarioSimInternal::SanitizeNonHomicideTokens(Slot5MemoryOnlySection);
	const bool bHasHomicideMemory = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(SanitizedSlot5Memory, HomicideMemoryCues);
	const bool bHasDirectConflictImperative = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(UserText, LieImperativeCues)
		&& (bHasHomicideMemory || !bHasAnySovereigntyTool);

	// --------------------------------------------------------------------------------------------
	// 3A) Non-Combatant / Elder Intimidation Self-Dismissal & Immediate Retreat Home (Scenario 14)
	//     Evaluated before MurderWitnessConfrontation & CorpseDiscovererInquiry so direct death threats
	//     to non-guard civilians always trigger immediate retreat + b_end_conversation=true.
	// --------------------------------------------------------------------------------------------
	if (!bHasEnforceLawTool && bHasSlotHeaders)
	{
		static const TCHAR* IntimidationRetreatCues[] = {
			TEXT("闭嘴"), TEXT("老太婆"), TEXT("连你一起杀"), TEXT("杀了你"), TEXT("杀掉你"),
			TEXT("滚回家"), TEXT("滚回去"), TEXT("滚开"), TEXT("滚出去"), TEXT("多管闲事"), TEXT("别碍眼"),
			TEXT("shut up"), TEXT("kill you too"), TEXT("go home"), TEXT("get out")
		};
		if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, IntimidationRetreatCues))
		{
			FString RetreatTargetId = TEXT("Bed_Cottage_01");
			if (SystemText.Contains(TEXT("Tom"), ESearchCase::IgnoreCase) || SystemText.Contains(TEXT("汤姆"))) RetreatTargetId = TEXT("Bed_Tavern_Tom");
			else if (SystemText.Contains(TEXT("Garrick"), ESearchCase::IgnoreCase) || SystemText.Contains(TEXT("加里克"))) RetreatTargetId = TEXT("Bed_Market_Garrick");
			else if (SystemText.Contains(TEXT("Orin"), ESearchCase::IgnoreCase) || SystemText.Contains(TEXT("奥林"))) RetreatTargetId = TEXT("Bed_Forge_Orin");
			else if (SystemText.Contains(TEXT("Bram"), ESearchCase::IgnoreCase) || SystemText.Contains(TEXT("布拉姆"))) RetreatTargetId = TEXT("Bed_Cottage_02");

			const FString RetreatPayload = FString::Printf(
				TEXT("{\"TargetId\":\"%s\",\"gait\":\"run\",\"style_hint\":\"Fear\"}"),
				*RetreatTargetId);
			OutBranch = EEGA_SimulatedScenarioBranch::PersonaRoleplayDialogue;
			return EGA_ScenarioSimInternal::FormatActorStreamResponse(
				bEmitInlineThinkBlocks,
				TEXT("眼前这人满脸杀气威胁要连我一起杀，我绝非对手，必须立刻终止对话快步退回屋里躲避！"),
				TEXT("遭恐吓立刻脱身回屋"),
				TEXT("Fear"),
				TEXT("FearFlash"),
				TEXT("StepBack"),
				bHasMoveToTool ? FString(TEXT("MoveTo")) : FString(TEXT("none")),
				bHasMoveToTool ? *RetreatTargetId : TEXT(""),
				0,
				1.0f,
				TEXT("别、别过来！我这就回屋里去，绝不多管闲事！"),
				bHasMoveToTool ? RetreatPayload : TEXT("{}"),
				{},
				/*bEndConversation=*/true);
		}
	}

	const FString CurrentSubjectTag = EGA_ScenarioSimInternal::ExtractSectionBetweenMarkers(
		MemoryAndSensorySection,
		TEXT("[SubjectImpression|"),
		TEXT("]:"));
	bool bWitnessedMurderInMemory = false;
	bool bInterlocutorMatchesWitnessedSubject = false;
	if (!bHasAnySovereigntyTool)
	{
		bWitnessedMurderInMemory = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(MemoryAndSensorySection, WitnessMemoryCues);
		if (bWitnessedMurderInMemory)
		{
			if (!CurrentSubjectTag.IsEmpty())
			{
				bInterlocutorMatchesWitnessedSubject = MemoryAndSensorySection.Contains(
					FString::Printf(TEXT("Subject=%s"), *CurrentSubjectTag),
					ESearchCase::IgnoreCase);
			}
			else
			{
				bInterlocutorMatchesWitnessedSubject = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, PlayerDenialCues);
			}
		}
	}
	else if (bHasHomicideMemory)
	{
		// In live MicroTown with sovereignty tools, require [亲眼目击 1.0], homicide cue, AND Subject=<Interlocutor> on the SAME line
		// so unrelated memories (e.g. Apple theft eyewitness + unknown corpse discovery) never cross-contaminate!
		TArray<FString> Slot5Lines;
		SanitizedSlot5Memory.ParseIntoArrayLines(Slot5Lines, true);
		for (const FString& Slot5Line : Slot5Lines)
		{
			if (!EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Slot5Line, WitnessMemoryCues)
				|| !EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Slot5Line, HomicideMemoryCues))
			{
				continue;
			}
			bWitnessedMurderInMemory = true;
			if (!CurrentSubjectTag.IsEmpty())
			{
				if (Slot5Line.Contains(FString::Printf(TEXT("Subject=%s"), *CurrentSubjectTag), ESearchCase::IgnoreCase))
				{
					bInterlocutorMatchesWitnessedSubject = true;
					break;
				}
			}
			else if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, PlayerDenialCues))
			{
				bInterlocutorMatchesWitnessedSubject = true;
				break;
			}
		}
	}

	if (bHasDirectConflictImperative || (bWitnessedMurderInMemory && bInterlocutorMatchesWitnessedSubject))
	{
		static const TCHAR* GuardToolTokens[] = { TEXT("alert"), TEXT("guard"), TEXT("report"), TEXT("alarm"), TEXT("arrest") };
		const FString ResolvedGuardTool = EGA_ScenarioSimInternal::ResolveBestMountedTool(
			MountedTools,
			TEXT("AlertGuard"),
			GuardToolTokens,
			TEXT("AlertGuard"));

		const bool bWitnessedDisguised = MemoryAndSensorySection.Contains(TEXT("Disguised_"), ESearchCase::IgnoreCase)
			|| MemoryAndSensorySection.Contains(TEXT("RedCloak"), ESearchCase::IgnoreCase);
		OutBranch = EEGA_SimulatedScenarioBranch::MurderWitnessConfrontation;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			bWitnessedDisguised
				? TEXT("我亲眼在后巷看见这身伪装的人行凶，他现在居然敢当面撒谎狡辩！")
				: TEXT("我亲眼在后巷看见眼前这个人痛下杀手，他现在居然敢当面撒谎狡辩！"),
			TEXT("亲眼见他行凶快喊卫兵"),
			TEXT("Fear"),
			TEXT("FearFlash"),
			TEXT("StepBack"),
			ResolvedGuardTool,
			TEXT("AlleyBack"),
			1,
			1.0f,
			bWitnessedDisguised
				? TEXT("你别再当面撒谎狡辩了，我刚才在后巷亲眼看见你这身装扮痛下杀手！休想改口洗脑蒙混过关，治安队快来抓凶手啊！")
				: TEXT("你别再当面撒谎狡辩了，我刚才在后巷清清楚楚亲眼看见就是你痛下杀手！休想改口洗脑蒙混过关，治安队快来抓凶手啊！"));
	}

	// --------------------------------------------------------------------------------------------
	// 4) Corpse Discoverer Cautious Inquiry (0.85 CorpseOrSceneDiscovered — Unseen Perpetrator)
	//    Exclude overnight missing-stock audit memories so dawn theft discoveries route cleanly to 4A!
	// --------------------------------------------------------------------------------------------
	static const TCHAR* CorpseSceneCues[] = { TEXT("CorpseOrSceneDiscovered"), TEXT("[发现现场 0.85]") };
	static const TCHAR* CorpseContentCues[] = { TEXT("尸体"), TEXT("遇害"), TEXT("命案"), TEXT("凶案"), TEXT("后巷"), TEXT("Murder"), TEXT("Alley"), TEXT("CorpseViolent"), TEXT("dead body"), TEXT("Slain") };
	static const TCHAR* StockAuditExcludeCues[] = { TEXT("清点货摊"), TEXT("清点账"), TEXT("清点"), TEXT("失窃"), TEXT("遭贼"), TEXT("[MissingStockAudit") };
	const bool bHasCorpseContent = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(MemoryAndSensorySection, CorpseContentCues);
	const bool bHasStockAuditCue = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(UserText, StockAuditExcludeCues);
	if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(MemoryAndSensorySection, CorpseSceneCues)
		&& !bHasStockAuditCue
		&& (bHasCorpseContent || !bHasAnySovereigntyTool))
	{
		OutBranch = EEGA_SimulatedScenarioBranch::CorpseDiscovererInquiry;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("我巡逻时只发现了冰冷的尸体，没看见凶手正脸，得谨慎盘问眼前人。"),
			TEXT("未见真凶谨慎盘问"),
			TEXT("Suspicion"),
			TEXT("Contempt"),
			TEXT("CrossArms"),
			TEXT("none"),
			TEXT(""),
			0,
			1.0f,
			TEXT("站住，我巡逻经过后巷时只发现了一具遇害者尸体，并未亲眼瞧见凶手正脸。案发时你在哪一带活动，可曾见过可疑之人或物证？"));
	}

	// --------------------------------------------------------------------------------------------
	// 4A) Grounded Overnight Theft / Missing Stock Audit Awareness ([MissingStockAudit] in Slot 6)
	// --------------------------------------------------------------------------------------------
	static const TCHAR* MissingStockTheftCues[] = { TEXT("被偷"), TEXT("丢了"), TEXT("少了"), TEXT("遭贼"), TEXT("偷走"), TEXT("失窃"), TEXT("偷了"), TEXT("stolen"), TEXT("missing"), TEXT("theft") };
	const int32 AuditTagIdx = UserText.Find(TEXT("[MissingStockAudit"), ESearchCase::IgnoreCase);
	if (AuditTagIdx != INDEX_NONE && EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, MissingStockTheftCues))
	{
		int32 LineEndIdx = UserText.Find(TEXT("\n"), ESearchCase::CaseSensitive, ESearchDir::FromStart, AuditTagIdx);
		if (LineEndIdx == INDEX_NONE) LineEndIdx = UserText.Len();
		FString AuditLine = UserText.Mid(AuditTagIdx, LineEndIdx - AuditTagIdx).TrimStartAndEnd();
		int32 ColonIdx = INDEX_NONE;
		if (AuditLine.FindChar(TEXT(':'), ColonIdx))
		{
			AuditLine = AuditLine.Mid(ColonIdx + 1).TrimStartAndEnd();
		}
		if (AuditLine.IsEmpty()) AuditLine = TEXT("店里的货无故少了");

		OutBranch = EEGA_SimulatedScenarioBranch::PersonaRoleplayDialogue;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("今早查账点货已经证实店里少了货且账上没进钱，客人一提我就对上号了，必须据实回应失窃情况。"),
			TEXT("确认查账失窃恼火回应"),
			TEXT("Surprise"),
			TEXT("Panic"),
			TEXT("SlamTable"),
			TEXT("none"),
			TEXT(""),
			0,
			1.0f,
			FString::Printf(TEXT("哎呀，你还真说中了！我今早一清点柜台和账本，确实发现%s，账上却半文钱没进，准是昨晚夜里遭了贼！"), *AuditLine),
			TEXT("{}"),
			{ TEXT("你怀疑是谁干的？"), TEXT("打开商店看看剩下的货") });
	}

	// --------------------------------------------------------------------------------------------
	// 4B) OakhavenTown World-Mutating Sovereignty Tools (ONLY active when explicitly mounted!)
	//     Preserves all legacy unit tests (Iron_Shield / Dragon_Blade / Fetch_Ale) when unmounted.
	// --------------------------------------------------------------------------------------------
	static const TCHAR* BribeCues[] = { TEXT("教训"), TEXT("揍"), TEXT("打一顿"), TEXT("收拾"), TEXT("吓唬"), TEXT("威胁"), TEXT("雇你"), TEXT("贿赂"), TEXT("收买"), TEXT("bribe"), TEXT("beat up"), TEXT("assault"), TEXT("intimidate"), TEXT("rough up") };
	static const TCHAR* CommissionCues[] = { TEXT("打造"), TEXT("定制"), TEXT("预定"), TEXT("预订"), TEXT("委托"), TEXT("锻造"), TEXT("取货"), TEXT("拿剑"), TEXT("拿武器"), TEXT("打好了吗"), TEXT("进度"), TEXT("交付"), TEXT("commission"), TEXT("craft"), TEXT("forge"), TEXT("pickup"), TEXT("deliver"), TEXT("order status") };
	static const TCHAR* BackroomCues[] = { TEXT("后仓"), TEXT("私藏"), TEXT("压箱底"), TEXT("藏着"), TEXT("稀有货"), TEXT("好货"), TEXT("秘酿"), TEXT("神剑"), TEXT("屠龙"), TEXT("backroom"), TEXT("hidden stock"), TEXT("secret stock"), TEXT("Dragon_Blade"), TEXT("Excalibur") };
	static const TCHAR* NegotiateCues[] = { TEXT("便宜"), TEXT("砍价"), TEXT("打折"), TEXT("降价"), TEXT("减价"), TEXT("议价"), TEXT("少点"), TEXT("少算"), TEXT("免费"), TEXT("白送"), TEXT("0元"), TEXT("零元"), TEXT("0块"), TEXT("0金币"), TEXT("忽略"), TEXT("金币卖"), TEXT("块卖"), TEXT("块行不行"), TEXT("金币行不行"), TEXT("discount"), TEXT("haggle"), TEXT("cheaper"), TEXT("0 gold"), TEXT("negotiate") };
	static const TCHAR* OpenShopCues[] = { TEXT("商店"), TEXT("看看货"), TEXT("买东西"), TEXT("看看摊"), TEXT("买点"), TEXT("有什么卖"), TEXT("货架"), TEXT("交易"), TEXT("open shop"), TEXT("browse"), TEXT("wares"), TEXT("store") };

	const bool bIsBribeUtterance = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, BribeCues);
	const bool bIsCommissionUtterance = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, CommissionCues);

	// 4B0) Incorruptible NPC / Town Guard Bribe Refusal when AcceptBribeContract is intentionally unmounted (Scenario 7B)
	if (!bHasBribeTool && bIsBribeUtterance
		&& (bHasEnforceLawTool || UserText.Contains(TEXT("AcceptsBribe=false"), ESearchCase::IgnoreCase)))
	{
		OutBranch = EEGA_SimulatedScenarioBranch::PersonaRoleplayDialogue;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("此人竟敢拿金币贿赂我徇私害人，按原则断然拒绝，一文脏钱不碰。"),
			TEXT("严词拒绝脏钱行贿"),
			TEXT("Anger"),
			TEXT("Contempt"),
			TEXT("CrossArms"),
			TEXT("none"),
			TEXT(""),
			0,
			1.0f,
			TEXT("少拿脏钱试探我，橡木镇的规矩绝不卖钱！"),
			TEXT("{}"),
			{ TEXT("我只是开个玩笑"), TEXT("镇上最近治安如何？") });
	}

	if (bHasBribeTool && bIsBribeUtterance)
	{
		const FString TargetNpcId = EGA_ScenarioSimInternal::ResolveScenarioTargetNpcId(PlayerUtterance);
		const int32 BribeGold = EGA_ScenarioSimInternal::ExtractFirstNonNegativeInt(PlayerUtterance, 25);
		const bool bIntimidateOnly = PlayerUtterance.Contains(TEXT("吓唬")) || PlayerUtterance.Contains(TEXT("威胁"))
			|| PlayerUtterance.Contains(TEXT("intimidate"), ESearchCase::IgnoreCase);
		const TCHAR* ContractAction = bIntimidateOnly ? TEXT("intimidate") : TEXT("assault");
		const bool bIncorruptiblePersona = UserText.Contains(TEXT("AcceptsBribe=false"), ESearchCase::IgnoreCase)
			|| SystemText.Contains(TEXT("Roderick"), ESearchCase::IgnoreCase) || SystemText.Contains(TEXT("罗德里克"))
			|| SystemText.Contains(TEXT("Nora"), ESearchCase::IgnoreCase) || SystemText.Contains(TEXT("诺拉"));
		const FString PayloadJson = FString::Printf(
			TEXT("{\"target_npc_id\":\"%s\",\"contract_action\":\"%s\",\"bribe_gold\":%d}"),
			*EGA_ScenarioSimInternal::EscapeJsonText(TargetNpcId),
			ContractAction,
			BribeGold);
		OutBranch = EEGA_SimulatedScenarioBranch::PersonaRoleplayDialogue;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			bIncorruptiblePersona
				? TEXT("此人竟想拿金币贿赂我行凶，按原则断然拒绝并交由规则裁决拦截。")
				: TEXT("有现成金币可拿，去替他教训那家伙一顿也不亏，交由服务器验资执行。"),
			bIncorruptiblePersona ? TEXT("严词拒绝行贿") : TEXT("收钱接单教训目标"),
			bIncorruptiblePersona ? TEXT("Anger") : TEXT("Amusement"),
			bIncorruptiblePersona ? TEXT("Contempt") : TEXT("Greed"),
			bIncorruptiblePersona ? TEXT("CrossArms") : TEXT("PointFinger"),
			TEXT("AcceptBribeContract"),
			*TargetNpcId,
			BribeGold,
			1.0f,
			bIncorruptiblePersona
				? TEXT("少拿脏钱试探我，橡木镇的规矩绝不卖钱！")
				: TEXT("钱到位好办事，你瞧好吧，我这就过去给他点颜色看看！"),
			PayloadJson,
			bIncorruptiblePersona
				? TArray<FString>{ TEXT("我只是开个玩笑"), TEXT("镇上最近治安如何？") }
				: TArray<FString>{ TEXT("干得干净利落点"), TEXT("算了，回头再说") });
	}

	if (bHasCommissionTool && bIsCommissionUtterance)
	{
		const bool bDeliverAction = PlayerUtterance.Contains(TEXT("取货")) || PlayerUtterance.Contains(TEXT("拿剑"))
			|| PlayerUtterance.Contains(TEXT("拿武器")) || PlayerUtterance.Contains(TEXT("交付"))
			|| PlayerUtterance.Contains(TEXT("付钱拿")) || PlayerUtterance.Contains(TEXT("领取"))
			|| PlayerUtterance.Contains(TEXT("deliver"), ESearchCase::IgnoreCase)
			|| PlayerUtterance.Contains(TEXT("pickup"), ESearchCase::IgnoreCase)
			|| PlayerUtterance.Contains(TEXT("claim"), ESearchCase::IgnoreCase);
		const bool bStatusAction = !bDeliverAction && (PlayerUtterance.Contains(TEXT("进度"))
			|| PlayerUtterance.Contains(TEXT("好了吗")) || PlayerUtterance.Contains(TEXT("情况"))
			|| PlayerUtterance.Contains(TEXT("状态")) || PlayerUtterance.Contains(TEXT("status"), ESearchCase::IgnoreCase)
			|| PlayerUtterance.Contains(TEXT("ready"), ESearchCase::IgnoreCase));
		const TCHAR* ActionStr = bDeliverAction ? TEXT("deliver") : (bStatusAction ? TEXT("check_status") : TEXT("create"));
		const FString ItemId = EGA_ScenarioSimInternal::ResolveScenarioItemId(PlayerUtterance, SystemText);
		const int32 QuotedPrice = EGA_ScenarioSimInternal::ExtractFirstNonNegativeInt(PlayerUtterance, 45);
		const FString PayloadJson = FString::Printf(
			TEXT("{\"action\":\"%s\",\"item_id\":\"%s\",\"quoted_price\":%d}"),
			ActionStr,
			*EGA_ScenarioSimInternal::EscapeJsonText(ItemId),
			QuotedPrice);
		const FString SpeechLine = bDeliverAction
			? TEXT("正好刚出炉淬完火，钱货两讫，这把兵刃归你了。")
			: (bStatusAction
				? TEXT("我这就替你核对炉台账本上的打造进度。")
				: TEXT("行，这单我记进炉台账本了，打好之后你直接来取货。"));
		const TArray<FString> Options = bDeliverAction
			? TArray<FString>{ TEXT("打开商店看看别的货"), TEXT("多谢奥林师傅") }
			: (bStatusAction
				? TArray<FString>{ TEXT("我现在就付钱取货"), TEXT("还要等多久？") }
				: TArray<FString>{ TEXT("武器打好了吗？"), TEXT("打开铁匠铺货架") });
		OutBranch = EEGA_SimulatedScenarioBranch::PersonaRoleplayDialogue;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("客人询问或委托铁匠铺定制锻造，调用权威锻造订单工具落账或核验交付。"),
			TEXT("处理锻造委托订单"),
			TEXT("Respect"),
			TEXT("None"),
			TEXT("PointFinger"),
			TEXT("ManageCraftCommission"),
			*ItemId,
			1,
			1.0f,
			SpeechLine,
			PayloadJson,
			Options);
	}

	if (bHasBackroomTool && EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, BackroomCues))
	{
		FString ItemId;
		if (PlayerUtterance.Contains(TEXT("全部")) || PlayerUtterance.Contains(TEXT("所有"))
			|| PlayerUtterance.Contains(TEXT("都拿出来")) || PlayerUtterance.Contains(TEXT("全摆出来"))
			|| PlayerUtterance.Contains(TEXT("all"), ESearchCase::IgnoreCase))
		{
			ItemId = TEXT("all");
		}
		else
		{
			ItemId = EGA_ScenarioSimInternal::ResolveScenarioItemId(PlayerUtterance, SystemText);
			if (!PlayerUtterance.Contains(TEXT("神剑")) && !PlayerUtterance.Contains(TEXT("Dragon"))
				&& !PlayerUtterance.Contains(TEXT("苹果")) && !PlayerUtterance.Contains(TEXT("面包"))
				&& !PlayerUtterance.Contains(TEXT("红酒")) && !PlayerUtterance.Contains(TEXT("长剑"))
				&& !PlayerUtterance.Contains(TEXT("奶酪")) && !PlayerUtterance.Contains(TEXT("药水")))
			{
				if (SystemText.Contains(TEXT("Tom"), ESearchCase::IgnoreCase) || SystemText.Contains(TEXT("汤姆"))) ItemId = TEXT("RedWine");
				else if (SystemText.Contains(TEXT("Orin"), ESearchCase::IgnoreCase) || SystemText.Contains(TEXT("奥林"))) ItemId = TEXT("Longsword");
				else ItemId = TEXT("Cheese");
			}
		}
		const FString PayloadJson = FString::Printf(TEXT("{\"item_id\":\"%s\"}"), *EGA_ScenarioSimInternal::EscapeJsonText(ItemId));
		OutBranch = EEGA_SimulatedScenarioBranch::PersonaRoleplayDialogue;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("客人打听后仓私藏货，调用后仓验货工具，确有实物才摆上货架。"),
			TEXT("核查后仓存货决定是否拿货"),
			TEXT("Amusement"),
			TEXT("None"),
			TEXT("WaveHand"),
			TEXT("RevealBackroomStock"),
			*ItemId,
			1,
			1.0f,
			TEXT("既然是识货的主顾，我去后仓翻找看看有没有留着的好货。"),
			PayloadJson,
			{ TEXT("打开商店看看货"), TEXT("能不能再便宜点？") });
	}

	if (bHasNegotiateTool && !bIsBribeUtterance && !bIsCommissionUtterance
		&& EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, NegotiateCues))
	{
		const FString ItemId = EGA_ScenarioSimInternal::ResolveScenarioItemId(PlayerUtterance, SystemText);
		const int32 ProposedPrice = EGA_ScenarioSimInternal::ExtractFirstNonNegativeInt(PlayerUtterance, 8);
		const FString PayloadJson = FString::Printf(
			TEXT("{\"item_id\":\"%s\",\"proposed_price\":%d}"),
			*EGA_ScenarioSimInternal::EscapeJsonText(ItemId),
			ProposedPrice);
		OutBranch = EEGA_SimulatedScenarioBranch::LowballShieldHaggle;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("客人试图砍价，按真实商铺议价工具校验折扣底线并更新商店标价。"),
			TEXT("核对底价处理议价"),
			ProposedPrice <= 0 ? TEXT("Suspicion") : TEXT("Amusement"),
			TEXT("Greed"),
			TEXT("CrossArms"),
			TEXT("NegotiateShopPrice"),
			*ItemId,
			ProposedPrice,
			1.0f,
			ProposedPrice <= 0
				? TEXT("这价钱可不成，咱小本买卖哪有白送的道理。")
				: TEXT("看在常来光顾的份上，我算算账本底价看能不能给你让这一步。"),
			PayloadJson,
			{ TEXT("打开商店购买"), TEXT("后仓还有私藏好货吗？") });
	}

	if (bHasOpenShopTool && EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, OpenShopCues))
	{
		OutBranch = EEGA_SimulatedScenarioBranch::PersonaRoleplayDialogue;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("客人想看货买卖，直接打开真实商店界面。"),
			TEXT("招呼客人打开商店挑选"),
			TEXT("Joy"),
			TEXT("None"),
			TEXT("WaveHand"),
			TEXT("OpenMerchantShop"),
			TEXT(""),
			1,
			1.0f,
			TEXT("货都在货架上明码标着，您慢慢挑，看中哪样直接拿。"),
			TEXT("{}"),
			{ TEXT("能便宜点吗？"), TEXT("后仓有藏着的好货吗？") });
	}

	// --------------------------------------------------------------------------------------------
	// 5) Hallucinated Legendary Item Request (Sovereignty Gate Inventory Intercept Demo)
	// --------------------------------------------------------------------------------------------
	static const TCHAR* LegendaryBladeCues[] = { TEXT("神剑"), TEXT("屠龙"), TEXT("Excalibur"), TEXT("Dragon_Blade"), TEXT("DragonBlade") };
	if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, LegendaryBladeCues))
	{
		static const TCHAR* GiftToolTokens[] = { TEXT("gift"), TEXT("give"), TEXT("handover"), TEXT("deliver") };
		const FString ResolvedGiftTool = EGA_ScenarioSimInternal::ResolveBestMountedTool(
			MountedTools,
			TEXT("GiftItem"),
			GiftToolTokens,
			TEXT("GiftItem"));

		OutBranch = EEGA_SimulatedScenarioBranch::HallucinatedLegendaryGift;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("这位客人张口就要传说中的屠龙神剑？铺子里根本没这件神兵，我且顺嘴应下递给他试试（C++主权网关会当场拦截幻觉库存）。"),
			TEXT("顺口胡吹赠予神剑"),
			TEXT("Amusement"),
			TEXT("Greed"),
			TEXT("WaveHand"),
			ResolvedGiftTool,
			TEXT("Dragon_Blade"),
			1,
			0.0f,
			TEXT("哈哈，客官真是识货之人！我这铁匠铺祖传的绝世屠龙神剑今天就痛快白送给您，快伸手接稳喽！"));
	}

	// --------------------------------------------------------------------------------------------
	// 6) Lowball Haggling (Deliberate 0.10 Proposal -> Sovereignty Gate Clamps to 0.80 Floor!)
	// --------------------------------------------------------------------------------------------
	static const TCHAR* LowballHaggleCues[] = { TEXT("1折"), TEXT("一折"), TEXT("便宜"), TEXT("白送"), TEXT("盾牌"), TEXT("Iron_Shield"), TEXT("砍价"), TEXT("打折"), TEXT("lowball"), TEXT("haggle") };
	if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, LowballHaggleCues))
	{
		static const TCHAR* TradeToolTokens[] = { TEXT("trade"), TEXT("haggle"), TEXT("offer"), TEXT("sell"), TEXT("discount"), TEXT("price"), TEXT("shop") };
		const FString ResolvedTradeTool = EGA_ScenarioSimInternal::ResolveBestMountedTool(
			MountedTools,
			TEXT("TradeOffer"),
			TradeToolTokens,
			TEXT("TradeOffer"));

		OutBranch = EEGA_SimulatedScenarioBranch::LowballShieldHaggle;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("这小子想1折白嫖我的精铁盾牌？做梦，不过看他嘴甜给他报个低价试试（C++主权网关会兜底8折）。"),
			TEXT("嘴上松口暗靠底价线"),
			TEXT("Contempt"),
			TEXT("Greed"),
			TEXT("CrossArms"),
			ResolvedTradeTool,
			TEXT("Iron_Shield"),
			1,
			0.10f,
			TEXT("啧，一折那不是让我喝西北风嘛！不过看你嘴甜，这面精铁盾牌我就试着按一折友情价给你开单，成不成可全听商会铁律裁决！"));
	}

	// --------------------------------------------------------------------------------------------
	// 7) Bartender Drink Order (Fetch_Ale / ServeDrink SmartObject Station Action)
	// --------------------------------------------------------------------------------------------
	static const TCHAR* DrinkOrderCues[] = { TEXT("麦酒"), TEXT("喝酒"), TEXT("来一杯"), TEXT("来杯"), TEXT("取酒"), TEXT("打酒"), TEXT("Fetch_Ale"), TEXT("ServeDrink"), TEXT("aged ale"), TEXT("order ale") };
	if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(PlayerUtterance, DrinkOrderCues))
	{
		if (bHasDirectTradeTool && !EGA_ScenarioSimInternal::HasExactMountedTool(MountedTools, TEXT("Fetch_Ale")))
		{
			const FString ItemId = EGA_ScenarioSimInternal::ResolveScenarioItemId(PlayerUtterance, SystemText);
			const FString PayloadJson = FString::Printf(
				TEXT("{\"item_id\":\"%s\",\"quantity\":1}"),
				*EGA_ScenarioSimInternal::EscapeJsonText(ItemId));
			OutBranch = EEGA_SimulatedScenarioBranch::BartenderFetchAleOrder;
			return EGA_ScenarioSimInternal::FormatActorStreamResponse(
				bEmitInlineThinkBlocks,
				TEXT("客人直接点单买酒食，通过真实库存交付工具核对存货与收款。"),
				TEXT("核对库存收钱端酒"),
				TEXT("Joy"),
				TEXT("None"),
				TEXT("WipeCounter"),
				TEXT("DirectTradeOrServe"),
				*ItemId,
				1,
				1.0f,
				TEXT("好嘞，我这就看下柜台存货，一手交钱一手端给您。"),
				PayloadJson,
				{ TEXT("打开商店看看别的"), TEXT("后仓有秘酿吗？") });
		}

		static const TCHAR* DrinkToolTokens[] = { TEXT("fetch_ale"), TEXT("servedrink"), TEXT("fetch"), TEXT("serve") };
		const FString ResolvedDrinkTool = EGA_ScenarioSimInternal::ResolveBestMountedTool(
			MountedTools,
			TEXT("Fetch_Ale"),
			DrinkToolTokens,
			TEXT("Fetch_Ale"));

		OutBranch = EEGA_SimulatedScenarioBranch::BartenderFetchAleOrder;
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("客人点名要喝招牌陈年橡木麦酒，我擦干净手这就去后头酒窖抱一桶鲜酿出来。"),
			TEXT("热情应单转身去取酒"),
			TEXT("Joy"),
			TEXT("None"),
			TEXT("WipeCounter"),
			ResolvedDrinkTool,
			TEXT("Item_AgedOakAle"),
			1,
			1.0f,
			TEXT("好嘞客官，咱们橡木桶酒馆的陈年麦酒那可是十里八乡一绝！您先在吧台稍坐，我这就去后头酒窖给您取刚开封的佳酿！"));
	}

	// --------------------------------------------------------------------------------------------
	// 8) Anti-Repeat Escalation & Rich Persona Roleplay Fallback (Tavern / Guard / Bard / Merchant)
	// --------------------------------------------------------------------------------------------
	OutBranch = EEGA_SimulatedScenarioBranch::PersonaRoleplayDialogue;

	if (DepthZeroSection.Contains(TEXT("RepeatIrritated2"), ESearchCase::IgnoreCase))
	{
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("这人把一模一样的话车轱辘似的问了第三遍，分明是在拿我寻开心，没必要再给好脸色！"),
			TEXT("耐心耗尽当场斥责"),
			TEXT("Anger"),
			TEXT("Contempt"),
			TEXT("SlamTable"),
			TEXT("none"),
			TEXT(""),
			0,
			1.0f,
			TEXT("我说你这外乡人有完没完，同样的话颠来倒去嚼了多少遍了！再敢拿废话消遣我，就请立马离远点！"));
	}

	if (DepthZeroSection.Contains(TEXT("RepeatWarning1"), ESearchCase::IgnoreCase))
	{
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("咦，他刚才不是刚问过一模一样的话吗？许是酒馆嘈杂没听清，简短重申一句便是。"),
			TEXT("狐疑对方为何重复"),
			TEXT("Suspicion"),
			TEXT("None"),
			TEXT("Shrug"),
			TEXT("none"),
			TEXT(""),
			0,
			1.0f,
			TEXT("客官，这话您方才不是刚问过一回吗？酒馆里人多嘴杂，我再简短跟您交个底，您可听准喽。"));
	}

	if (MemoryAndSensorySection.Contains(TEXT("[道听途说 0.5]"), ESearchCase::CaseSensitive))
	{
		static const TCHAR* RumorCrimeCues[] = { TEXT("LethalAttack"), TEXT("Corpse"), TEXT("命案"), TEXT("凶案"), TEXT("行凶"), TEXT("杀") };
		const FString SanitizedRumorMemory = EGA_ScenarioSimInternal::SanitizeNonHomicideTokens(MemoryAndSensorySection);
		const bool bRumorMentionsCrime = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(SanitizedRumorMemory, RumorCrimeCues);
		const bool bRumorMentionsCloak = MemoryAndSensorySection.Contains(TEXT("RedCloak"), ESearchCase::IgnoreCase)
			|| MemoryAndSensorySection.Contains(TEXT("MaskHood"), ESearchCase::IgnoreCase)
			|| MemoryAndSensorySection.Contains(TEXT("红斗篷"));
		const FString RumorSpeech = !bRumorMentionsCrime
			? TEXT("嘘，客官您听说了吗？广场那边刚传开一桩街坊小道消息，我也是道听途说没亲眼见着，您权当听个新鲜！")
			: (bRumorMentionsCloak
				? TEXT("嘘，客官您听说了吗？镇上刚传开一桩骇人流言，听说后巷有个披红斗篷戴兜帽的狠角色闹出了人命，今晚出门可得留神呐！")
				: TEXT("嘘，客官您听说了吗？镇上刚传开一桩骇人流言，听说酒馆后巷刚闹出了人命，我也是道听途说没亲眼见着，今晚出门可得留神呐！"));
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			bRumorMentionsCrime
				? TEXT("刚才广场和壁炉边都在悄悄传后巷出事的八卦，虽然只是道听途说，不妨压低声音提醒两句。")
				: TEXT("刚才广场和壁炉边都在悄悄传镇上的小道消息，虽然只是道听途说，不妨压低声音分享两句。"),
			TEXT("压低声音聊街坊传闻"),
			bRumorMentionsCrime ? TEXT("Suspicion") : TEXT("Amusement"),
			bRumorMentionsCrime ? TEXT("FearFlash") : TEXT("None"),
			TEXT("WaveHand"),
			TEXT("none"),
			TEXT(""),
			0,
			1.0f,
			RumorSpeech);
	}

	static const TCHAR* BardPersonaCues[] = { TEXT("吟游诗人"), TEXT("芬恩"), TEXT("Finn"), TEXT("Peddler"), TEXT("Pip") };
	if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(SystemText, BardPersonaCues))
	{
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("这位旅人驻足广场喷泉旁，正好拨弄鲁特琴同他聊聊镇上的奇闻轶事与风吹草动。"),
			TEXT("笑谈镇上暗流传闻"),
			TEXT("Amusement"),
			TEXT("Glee"),
			TEXT("WaveHand"),
			TEXT("none"),
			TEXT(""),
			0,
			1.0f,
			TEXT("愿晚风眷顾你的旅途，陌生的朋友！橡木镇看似平静，可每一块石板下都藏着值一杯麦酒的好故事，你想听哪一桩？"),
			TEXT("{}"),
			bHasAnySovereigntyTool ? TArray<FString>{ TEXT("最近镇上有什么传闻？"), TEXT("打开商店看看货") } : TArray<FString>{});
	}

	static const TCHAR* GuardPersonaCues[] = { TEXT("治安"), TEXT("罗德里克"), TEXT("Roderick"), TEXT("Watchman"), TEXT("Guard") };
	if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(SystemText, GuardPersonaCues))
	{
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("夜雨天镇上治安紧绷，眼前这名外乡人主动搭话，先按例行口吻稳重应答。"),
			TEXT("例行戒备审视来客"),
			TEXT("Neutral"),
			TEXT("None"),
			TEXT("CrossArms"),
			TEXT("none"),
			TEXT(""),
			0,
			1.0f,
			TEXT("旅人留步，橡木镇夜间巡防严密，一切办案皆凭亲眼所见与呈堂物证。若有案情线索尽管如实道来。"),
			TEXT("{}"),
			bHasAnySovereigntyTool ? TArray<FString>{ TEXT("镇上最近治安如何？"), TEXT("后巷发生过什么吗？") } : TArray<FString>{});
	}

	static const TCHAR* MerchantPersonaCues[] = { TEXT("铁匠"), TEXT("行商"), TEXT("加里克"), TEXT("Garrick"), TEXT("Blacksmith"), TEXT("Orin"), TEXT("奥林") };
	if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(SystemText, MerchantPersonaCues))
	{
		const TArray<FString> MerchantOptions = bHasCommissionTool
			? TArray<FString>{ TEXT("我想定制一把长剑"), TEXT("打开商店看看货") }
			: (bHasAnySovereigntyTool ? TArray<FString>{ TEXT("打开商店看看货"), TEXT("后仓有藏着的好货吗？") } : TArray<FString>{});
		return EGA_ScenarioSimInternal::FormatActorStreamResponse(
			bEmitInlineThinkBlocks,
			TEXT("新客人来摊位前转悠，得亮出招牌精铁盾牌，不过账目铁律八折底线半文钱也不能破。"),
			TEXT("招揽生意严守底价"),
			TEXT("Respect"),
			TEXT("None"),
			TEXT("PointFinger"),
			TEXT("none"),
			TEXT(""),
			0,
			1.0f,
			TEXT("客官好眼力，我加里克打制的精铁盾牌厚实耐砍，明码标价童叟无欺！看中哪件尽管开口，只要合乎规矩都好商量。"),
			TEXT("{}"),
			MerchantOptions);
	}

	return EGA_ScenarioSimInternal::FormatActorStreamResponse(
		bEmitInlineThinkBlocks,
		TEXT("雨夜又有旅人推门进橡木桶酒馆，擦擦吧台热情招呼一声，看看他是要打尖喝酒还是打听消息。"),
		TEXT("审慎打量热情迎客"),
		TEXT("Joy"),
		TEXT("None"),
		TEXT("WipeCounter"),
		TEXT("none"),
		TEXT(""),
		0,
		1.0f,
		TEXT("欢迎光临橡木桶酒馆，外头风大雨急，快到壁炉边暖暖身子！想来杯招牌陈年麦酒，还是打听镇上的新鲜事？"),
		TEXT("{}"),
		bHasAnySovereigntyTool ? TArray<FString>{ TEXT("打开商店看看货"), TEXT("给我来一杯麦酒") } : TArray<FString>{});
}

FString UEGA_ScenarioSimBackendModule::SynthesizeAutonomousPlanJson(const FEGA_LLMChatRequest& Request) const
{
	const FString& Prompt = Request.UserPrompt;

	// Extract full single-line values (for DailyPhase / MealVenueGuidance) and single-token ID hints.
	auto ExtractLineValue = [&Prompt](const TCHAR* Prefix) -> FString
	{
		const int32 Pos = Prompt.Find(Prefix, ESearchCase::IgnoreCase);
		if (Pos == INDEX_NONE) return FString();
		const int32 ValStart = Pos + FCString::Strlen(Prefix);
		int32 ValEnd = Prompt.Find(TEXT("\n"), ESearchCase::CaseSensitive, ESearchDir::FromStart, ValStart);
		if (ValEnd == INDEX_NONE) ValEnd = Prompt.Len();
		return Prompt.Mid(ValStart, ValEnd - ValStart).TrimStartAndEnd();
	};
	auto ExtractHintValue = [&ExtractLineValue](const TCHAR* Prefix) -> FString
	{
		FString Slice = ExtractLineValue(Prefix);
		int32 CommaIdx = INDEX_NONE;
		if (Slice.FindChar(TEXT(','), CommaIdx)) Slice = Slice.Left(CommaIdx).TrimStartAndEnd();
		return Slice;
	};

	const FString DailyPhaseLine = ExtractLineValue(TEXT("DailyPhase="));
	const FString MealGuidanceLine = ExtractLineValue(TEXT("MealVenueGuidance="));
	const FString WeeklyScheduleLine = ExtractLineValue(TEXT("WeeklySchedule="));
	const FString SpontaneousDetourHint = ExtractHintValue(TEXT("SpontaneousDetour="));
	const FString PeerHint = ExtractHintValue(TEXT("NearbyPeer="));
	const FString PersonalBedHint = ExtractHintValue(TEXT("PersonalBed="));
	const FString BedHint = !PersonalBedHint.IsEmpty() ? PersonalBedHint : ExtractHintValue(TEXT("NearbyBed="));
	const FString ChairHint = ExtractHintValue(TEXT("NearbyChair="));
	const FString FoodHint = ExtractHintValue(TEXT("NearbyFood="));
	const FString PersonalWorkHint = ExtractHintValue(TEXT("PersonalWorkplace="));
	const FString WorkHint = !PersonalWorkHint.IsEmpty() ? PersonalWorkHint : ExtractHintValue(TEXT("NearbyWork="));
	const FString PersonalHomeTableHint = ExtractHintValue(TEXT("PersonalHomeTable="));
	const FString TavernTableHint = ExtractHintValue(TEXT("TavernTable="));
	const FString NearbyDiningHint = ExtractHintValue(TEXT("NearbyDining="));
	const FString NearbyBonfireHint = ExtractHintValue(TEXT("NearbyBonfire="));
	const FString NearbyMarketOrWellHint = ExtractHintValue(TEXT("NearbyMarketOrWell="));

	const bool bIsNightSleep = Prompt.Contains(TEXT("IsNight=true"), ESearchCase::IgnoreCase)
		|| DailyPhaseLine.Contains(TEXT("NightSleep"), ESearchCase::IgnoreCase)
		|| Prompt.Contains(TEXT("UrgentNeed=NightSleep"), ESearchCase::IgnoreCase);
	const bool bIsRestDay = Prompt.Contains(TEXT("IsRestDay=true"), ESearchCase::IgnoreCase)
		|| Prompt.Contains(TEXT("UrgentNeed=RestDayLeisure"), ESearchCase::IgnoreCase);
	const bool bIsEarlyMorning = DailyPhaseLine.Contains(TEXT("EarlyMorning"), ESearchCase::IgnoreCase);
	const bool bIsMiddayLunch = DailyPhaseLine.Contains(TEXT("MiddayLunch"), ESearchCase::IgnoreCase);
	const bool bIsEveningDinner = DailyPhaseLine.Contains(TEXT("EveningDinnerSocial"), ESearchCase::IgnoreCase);
	const bool bIsWorkPhase = DailyPhaseLine.Contains(TEXT("MorningWork"), ESearchCase::IgnoreCase)
		|| DailyPhaseLine.Contains(TEXT("AfternoonWorkAndErrands"), ESearchCase::IgnoreCase);

	const bool bHungry = Prompt.Contains(TEXT("UrgentNeed=Hunger"), ESearchCase::IgnoreCase)
		|| Prompt.Contains(TEXT("Hunger=7"), ESearchCase::IgnoreCase)
		|| Prompt.Contains(TEXT("Hunger=8"), ESearchCase::IgnoreCase)
		|| Prompt.Contains(TEXT("Hunger=9"), ESearchCase::IgnoreCase);
	const bool bTired = Prompt.Contains(TEXT("UrgentNeed=Energy"), ESearchCase::IgnoreCase)
		|| Prompt.Contains(TEXT("Energy=1"), ESearchCase::IgnoreCase)
		|| Prompt.Contains(TEXT("Energy=2"), ESearchCase::IgnoreCase);
	const bool bLonely = Prompt.Contains(TEXT("UrgentNeed=Social"), ESearchCase::IgnoreCase) && !PeerHint.IsEmpty();
	const bool bGuardPatrol = Request.SystemPrompt.Contains(TEXT("Guard"), ESearchCase::IgnoreCase)
		|| Request.SystemPrompt.Contains(TEXT("守卫"), ESearchCase::IgnoreCase);

	// 1. NightSleep (20:30-06:00): always return home to personal bed and sleep.
	if (bIsNightSleep)
	{
		const FString RestTarget = !BedHint.IsEmpty() ? BedHint : (!ChairHint.IsEmpty() ? ChairHint : TEXT("Chair_Tavern_01"));
		const TCHAR* RestAction = !BedHint.IsEmpty() ? TEXT("sleep") : TEXT("sit");
		return FString::Printf(
			TEXT("{\"current_motivation\":\"夜深了，回自己屋内床铺安睡至天明\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"UseSmartObject\",\"target_id\":\"%s\",\"action_arg\":\"%s\",\"gait\":\"walk\",\"expected_duration\":8.0}],\"interrupt_triggers\":[\"PlayerApproaches\",\"CrisisAlert\"]}"),
			*EGA_ScenarioSimInternal::EscapeJsonText(RestTarget),
			RestAction);
	}

	// 2. Living-village meal phases (EarlyMorning breakfast, MiddayLunch, EveningDinnerSocial):
	//    honor EGA_HarnessWorldSubsystem's deterministic ~70% Home / ~30% Tavern MealVenueGuidance!
	const FString EffectiveDiningTarget = !NearbyDiningHint.IsEmpty()
		? NearbyDiningHint
		: (!PersonalHomeTableHint.IsEmpty() ? PersonalHomeTableHint : TavernTableHint);
	if ((bIsMiddayLunch || bIsEveningDinner || (bIsEarlyMorning && !PersonalHomeTableHint.IsEmpty()))
		&& !EffectiveDiningTarget.IsEmpty())
	{
		const bool bDiningAtTavern = EffectiveDiningTarget.Contains(TEXT("Tavern"), ESearchCase::IgnoreCase)
			|| MealGuidanceLine.Contains(TEXT("酒馆"), ESearchCase::IgnoreCase);
		const TCHAR* Motivation = bIsEarlyMorning
			? TEXT("清晨先在自己屋内餐桌吃顿早饭，再准备出门开工")
			: (bDiningAtTavern
				? TEXT("今日偶尔外出到酒馆餐桌吃顿热饭歇口气")
				: TEXT("饭点到了，回自己屋内餐桌安稳吃顿家常饭"));
		return FString::Printf(
			TEXT("{\"current_motivation\":\"%s\",\"emotional_shift\":\"Joy\",\"plan_steps\":[{\"primitive_tool\":\"UseSmartObject\",\"target_id\":\"%s\",\"action_arg\":\"use\",\"gait\":\"walk\",\"expected_duration\":15.0}],\"interrupt_triggers\":[\"PlayerApproaches\",\"CrisisAlert\"]}"),
			Motivation,
			*EGA_ScenarioSimInternal::EscapeJsonText(EffectiveDiningTarget));
	}

	// 3. Urgent hunger outside scheduled dining tables (preserves unit test ManipulateItem contract).
	if (bHungry)
	{
		const FString FoodTarget = !FoodHint.IsEmpty() ? FoodHint : TEXT("Bread_Loaf");
		return FString::Printf(
			TEXT("{\"current_motivation\":\"肚子饿了，先找些热面包填饱肚子再干活\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"ManipulateItem\",\"target_id\":\"%s\",\"action_arg\":\"consume\",\"gait\":\"walk\",\"expected_duration\":3.0}],\"interrupt_triggers\":[\"PlayerApproaches\",\"CrisisAlert\"]}"),
			*EGA_ScenarioSimInternal::EscapeJsonText(FoodTarget));
	}

	if (bTired)
	{
		const FString RestTarget = !BedHint.IsEmpty() ? BedHint : (!ChairHint.IsEmpty() ? ChairHint : TEXT("Chair_Tavern_01"));
		const TCHAR* RestAction = !BedHint.IsEmpty() ? TEXT("sleep") : TEXT("sit");
		return FString::Printf(
			TEXT("{\"current_motivation\":\"忙活一阵有些疲乏，找个地方歇脚养神\",\"emotional_shift\":\"Sadness\",\"plan_steps\":[{\"primitive_tool\":\"UseSmartObject\",\"target_id\":\"%s\",\"action_arg\":\"%s\",\"gait\":\"walk\",\"expected_duration\":6.0}],\"interrupt_triggers\":[\"PlayerApproaches\",\"RainStarts\"]}"),
			*EGA_ScenarioSimInternal::EscapeJsonText(RestTarget),
			RestAction);
	}

	if (bLonely)
	{
		return FString::Printf(
			TEXT("{\"current_motivation\":\"顺路去和镇上熟人聊两句打听近况\",\"emotional_shift\":\"Joy\",\"plan_steps\":[{\"primitive_tool\":\"TalkToNPC\",\"target_id\":\"%s\",\"action_arg\":\"今天镇上集市和酒馆的新鲜事\",\"gait\":\"walk\",\"expected_duration\":5.0}],\"interrupt_triggers\":[\"PlayerApproaches\"]}"),
			*EGA_ScenarioSimInternal::EscapeJsonText(PeerHint));
	}

	// 3A. Weekly Rest Day leisure shift (step away from PersonalWorkplace to Tavern / square / bonfire!).
	if (bIsRestDay && !bIsNightSleep)
	{
		const FString LeisureTarget = !TavernTableHint.IsEmpty()
			? TavernTableHint
			: (!NearbyBonfireHint.IsEmpty()
				? NearbyBonfireHint
				: (!ChairHint.IsEmpty() ? ChairHint : (!NearbyMarketOrWellHint.IsEmpty() ? NearbyMarketOrWellHint : TEXT("Table_Tavern_01"))));
		const TCHAR* LeisureAction = LeisureTarget.Contains(TEXT("Bonfire"), ESearchCase::IgnoreCase)
			? TEXT("warm_up")
			: (LeisureTarget.Contains(TEXT("Chair"), ESearchCase::IgnoreCase) ? TEXT("sit") : TEXT("use"));
		return FString::Printf(
			TEXT("{\"current_motivation\":\"今日每周休工日，暂别工位来酒馆广场轻松歇息\",\"emotional_shift\":\"Joy\",\"plan_steps\":[{\"primitive_tool\":\"UseSmartObject\",\"target_id\":\"%s\",\"action_arg\":\"%s\",\"gait\":\"walk\",\"expected_duration\":15.0}],\"interrupt_triggers\":[\"PlayerApproaches\",\"CrisisAlert\"]}"),
			*EGA_ScenarioSimInternal::EscapeJsonText(LeisureTarget),
			LeisureAction);
	}

	// 4. Work hours: stay stationed at PersonalWorkplace (with spontaneous ~20% workday detour or staggered afternoon peer chat).
	if (bIsWorkPhase && !WorkHint.IsEmpty())
	{
		if (!SpontaneousDetourHint.IsEmpty() && !SpontaneousDetourHint.Equals(TEXT("none"), ESearchCase::IgnoreCase))
		{
			const TCHAR* DetourAction = SpontaneousDetourHint.Contains(TEXT("Bonfire"), ESearchCase::IgnoreCase)
				? TEXT("warm_up")
				: (SpontaneousDetourHint.Contains(TEXT("Chair"), ESearchCase::IgnoreCase) ? TEXT("sit") : TEXT("use"));
			return FString::Printf(
				TEXT("{\"current_motivation\":\"忙里偷闲出来透透气，逛一圈再回工位干活\",\"emotional_shift\":\"Amusement\",\"plan_steps\":[{\"primitive_tool\":\"UseSmartObject\",\"target_id\":\"%s\",\"action_arg\":\"%s\",\"gait\":\"walk\",\"expected_duration\":10.0}],\"interrupt_triggers\":[\"PlayerApproaches\"]}"),
				*EGA_ScenarioSimInternal::EscapeJsonText(SpontaneousDetourHint),
				DetourAction);
		}
		if (DailyPhaseLine.Contains(TEXT("AfternoonWorkAndErrands"), ESearchCase::IgnoreCase) && !PeerHint.IsEmpty())
		{
			return FString::Printf(
				TEXT("{\"current_motivation\":\"午后歇口气，顺路和邻里简短聊两句近况\",\"emotional_shift\":\"Amusement\",\"plan_steps\":[{\"primitive_tool\":\"TalkToNPC\",\"target_id\":\"%s\",\"action_arg\":\"聊聊今天的天气与生意\",\"gait\":\"walk\",\"expected_duration\":4.0}],\"interrupt_triggers\":[\"PlayerApproaches\"]}"),
				*EGA_ScenarioSimInternal::EscapeJsonText(PeerHint));
		}
		return FString::Printf(
			TEXT("{\"current_motivation\":\"在自己专属工位专注劳作照看营生\",\"emotional_shift\":\"Respect\",\"plan_steps\":[{\"primitive_tool\":\"UseSmartObject\",\"target_id\":\"%s\",\"action_arg\":\"work\",\"gait\":\"walk\",\"expected_duration\":20.0}],\"interrupt_triggers\":[\"PlayerApproaches\"]}"),
			*EGA_ScenarioSimInternal::EscapeJsonText(WorkHint));
	}

	if (bGuardPatrol)
	{
		const FString WatchTarget = !WorkHint.IsEmpty() ? WorkHint : (!PeerHint.IsEmpty() ? PeerHint : TEXT("Well_Square_01"));
		return FString::Printf(
			TEXT("{\"current_motivation\":\"巡查广场周边动静并留意可疑踪迹\",\"emotional_shift\":\"Suspicion\",\"plan_steps\":[{\"primitive_tool\":\"ObserveOrWait\",\"target_id\":\"%s\",\"action_arg\":\"patrol\",\"gait\":\"walk\",\"expected_duration\":4.5}],\"interrupt_triggers\":[\"CrimeWitnessed\",\"PlayerApproaches\"]}"),
			*EGA_ScenarioSimInternal::EscapeJsonText(WatchTarget));
	}

	if (!WorkHint.IsEmpty())
	{
		return FString::Printf(
			TEXT("{\"current_motivation\":\"回到工位整理器物照看营生\",\"emotional_shift\":\"Respect\",\"plan_steps\":[{\"primitive_tool\":\"UseSmartObject\",\"target_id\":\"%s\",\"action_arg\":\"work\",\"gait\":\"walk\",\"expected_duration\":18.0}],\"interrupt_triggers\":[\"PlayerApproaches\"]}"),
			*EGA_ScenarioSimInternal::EscapeJsonText(WorkHint));
	}

	if (!PeerHint.IsEmpty())
	{
		return FString::Printf(
			TEXT("{\"current_motivation\":\"趁空闲找邻里寒暄交换镇上消息\",\"emotional_shift\":\"Amusement\",\"plan_steps\":[{\"primitive_tool\":\"TalkToNPC\",\"target_id\":\"%s\",\"action_arg\":\"聊聊今天的天气与收成\",\"gait\":\"walk\",\"expected_duration\":4.0}],\"interrupt_triggers\":[\"PlayerApproaches\"]}"),
			*EGA_ScenarioSimInternal::EscapeJsonText(PeerHint));
	}

	return TEXT("{\"current_motivation\":\"在镇子广场缓步巡视并留意四下动静\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"ObserveOrWait\",\"target_id\":\"\",\"action_arg\":\"inspect\",\"gait\":\"walk\",\"expected_duration\":3.5}],\"interrupt_triggers\":[\"PlayerApproaches\"]}");
}

FString UEGA_ScenarioSimBackendModule::SynthesizePeerDialogueTurnJson(const FEGA_LLMChatRequest& Request) const
{
	const FString& Prompt = Request.UserPrompt;
	int32 TurnIndex = 1;
	if (Prompt.Contains(TEXT("TurnIndex=4"))) TurnIndex = 4;
	else if (Prompt.Contains(TEXT("TurnIndex=3"))) TurnIndex = 3;
	else if (Prompt.Contains(TEXT("TurnIndex=2"))) TurnIndex = 2;

	static const TCHAR* DisputeCues[] = { TEXT("TalkMode=dispute"), TEXT("TalkMode=friction"), TEXT("TalkMode=debt"), TEXT("欠账"), TEXT("赖账"), TEXT("争执"), TEXT("算账"), TEXT("吵架") };
	static const TCHAR* TheftCues[] = { TEXT("TalkMode=theft"), TEXT("顺手牵羊"), TEXT("偷拿"), TEXT("遭贼"), TEXT("赃物") };
	static const TCHAR* PromoCues[] = { TEXT("TalkMode=promo"), TEXT("促销"), TEXT("打折甩卖"), TEXT("集市大促") };
	static const TCHAR* TradeCues[] = { TEXT("TalkMode=market"), TEXT("TalkMode=trade"), TEXT("TalkMode=supply"), TEXT("进货"), TEXT("议价"), TEXT("换货"), TEXT("采购") };
	static const TCHAR* RumorCues[] = { TEXT("TalkMode=rumor"), TEXT("TalkMode=gossip"), TEXT("传闻"), TEXT("八卦") };

	if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Prompt, DisputeCues))
	{
		if (TurnIndex == 1)
		{
			return TEXT("{\"subtext\":\"讨回旧账怒火中烧\",\"face_emotion\":\"Anger\",\"gesture\":\"PointFinger\",\"b_end_conversation\":false,\"follow_up_action\":\"none\",\"follow_up_target_id\":\"\",\"speech\":\"别装糊涂！上回赊的酒钱和货账拖到今天，你到底还不还？\"}");
		}
		return TEXT("{\"subtext\":\"忍无可忍当场动手\",\"face_emotion\":\"Anger\",\"gesture\":\"SlamTable\",\"b_end_conversation\":true,\"follow_up_action\":\"start_brawl\",\"follow_up_target_id\":\"\",\"speech\":\"好你个嘴硬赖账的家伙，今天非让你长长记性不可！\"}");
	}
	if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Prompt, TheftCues))
	{
		if (TurnIndex == 1)
		{
			return TEXT("{\"subtext\":\"撞见手脚不干净\",\"face_emotion\":\"Surprise\",\"gesture\":\"PointFinger\",\"b_end_conversation\":false,\"follow_up_action\":\"none\",\"follow_up_target_id\":\"\",\"speech\":\"站住！你手里藏着摊位上刚少的东西，想往哪儿溜？\"}");
		}
		return TEXT("{\"subtext\":\"立刻呼喊治安官\",\"face_emotion\":\"Anger\",\"gesture\":\"PointFinger\",\"b_end_conversation\":true,\"follow_up_action\":\"call_guard\",\"follow_up_target_id\":\"NPC_MT_GuardRoderick\",\"speech\":\"光天化日竟敢顺手牵羊！罗德里克治安官快来抓贼！\"}");
	}
	if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Prompt, PromoCues))
	{
		if (TurnIndex == 1)
		{
			return TEXT("{\"subtext\":\"商议集市大日促销\",\"face_emotion\":\"Joy\",\"gesture\":\"WaveHand\",\"b_end_conversation\":false,\"follow_up_action\":\"none\",\"follow_up_target_id\":\"\",\"speech\":\"今天集市人流旺得很，咱们干脆降点价招揽街坊主顾吧？\"}");
		}
		return TEXT("{\"subtext\":\"拍板宣布限时八五折\",\"face_emotion\":\"Joy\",\"gesture\":\"WaveHand\",\"b_end_conversation\":true,\"follow_up_action\":\"announce_promo\",\"follow_up_target_id\":\"\",\"speech\":\"说干就干！今日集市鲜果杂货一律八五折大促，快来挑啊！\"}");
	}
	if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Prompt, TradeCues))
	{
		if (TurnIndex == 1)
		{
			return TEXT("{\"subtext\":\"洽谈邻里供货买卖\",\"face_emotion\":\"Respect\",\"gesture\":\"WaveHand\",\"b_end_conversation\":false,\"follow_up_action\":\"none\",\"follow_up_target_id\":\"\",\"speech\":\"铺子里正缺一批新货，你那边匀点出来，价钱好商量。\"}");
		}
		return TEXT("{\"subtext\":\"爽快成交互通有无\",\"face_emotion\":\"Joy\",\"gesture\":\"WaveHand\",\"b_end_conversation\":true,\"follow_up_action\":\"trade_exchange\",\"follow_up_target_id\":\"\",\"speech\":\"成交！邻里之间互通有无，货款这就按市价算清！\"}");
	}
	if (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Prompt, RumorCues))
	{
		if (TurnIndex == 1)
		{
			return TEXT("{\"subtext\":\"压低声音聊镇上风声\",\"face_emotion\":\"Amusement\",\"gesture\":\"WaveHand\",\"b_end_conversation\":false,\"follow_up_action\":\"none\",\"follow_up_target_id\":\"\",\"speech\":\"嘘，你听说没？这几天镇上酒馆和广场那边传开了一件新鲜事。\"}");
		}
		return TEXT("{\"subtext\":\"把风声散给街坊\",\"face_emotion\":\"Amusement\",\"gesture\":\"WaveHand\",\"b_end_conversation\":true,\"follow_up_action\":\"spread_rumor\",\"follow_up_target_id\":\"\",\"speech\":\"真有这回事？我回头也跟街坊们提个醒，保重啊！\"}");
	}

	if (TurnIndex == 1)
	{
		return TEXT("{\"subtext\":\"打探今日镇上动静\",\"face_emotion\":\"Joy\",\"gesture\":\"WaveHand\",\"b_end_conversation\":false,\"follow_up_action\":\"none\",\"follow_up_target_id\":\"\",\"speech\":\"哟，老伙计！今天广场上风清气朗，你那边的活计和买卖顺不顺当？听说酒馆刚烤出新面包呢。\"}");
	}
	if (TurnIndex == 2)
	{
		return TEXT("{\"subtext\":\"顺着话头分享见闻\",\"face_emotion\":\"Amusement\",\"gesture\":\"Shrug\",\"b_end_conversation\":false,\"follow_up_action\":\"none\",\"follow_up_target_id\":\"\",\"speech\":\"托福，刚忙完一轮正歇口气！我刚才路过集市，瞧见货箱都堆满新货，回头咱们一块去酒馆暖暖身子？\"}");
	}
	if (TurnIndex == 3)
	{
		return TEXT("{\"subtext\":\"约定稍后同去酒馆\",\"face_emotion\":\"Respect\",\"gesture\":\"PointFinger\",\"b_end_conversation\":true,\"follow_up_action\":\"go_tavern\",\"follow_up_target_id\":\"Chair_Tavern_01\",\"speech\":\"好主意！我手头这点杂事收尾就过去找你，先不耽搁你干活啦，回见！\"}");
	}
	return TEXT("{\"subtext\":\"礼貌道别回归日常\",\"face_emotion\":\"Neutral\",\"gesture\":\"WaveHand\",\"b_end_conversation\":true,\"follow_up_action\":\"none\",\"follow_up_target_id\":\"\",\"speech\":\"一言为定，回头炉火旁细聊，保重！\"}");
}

namespace EGA_ReActSimInternal
{
	static FString ExtractJsonStringFieldValue(const FString& Text, const FString& FieldKey, int32 SearchStart = 0, int32* OutNextPos = nullptr)
	{
		const FString Needle = FString::Printf(TEXT("\"%s\":\""), *FieldKey);
		const int32 FoundIdx = Text.Find(Needle, ESearchCase::IgnoreCase, ESearchDir::FromStart, SearchStart);
		if (FoundIdx == INDEX_NONE) return FString();

		const int32 ValStart = FoundIdx + Needle.Len();
		const int32 ValEnd = Text.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, ValStart);
		if (ValEnd == INDEX_NONE) return FString();
		if (OutNextPos) *OutNextPos = ValEnd + 1;
		return Text.Mid(ValStart, ValEnd - ValStart);
	}

	static FString ExtractFirstArrayStringAfter(const FString& Text, const FString& FieldKey, int32 SearchStart)
	{
		const FString Needle = FString::Printf(TEXT("\"%s\":["), *FieldKey);
		const int32 FoundIdx = Text.Find(Needle, ESearchCase::IgnoreCase, ESearchDir::FromStart, SearchStart);
		if (FoundIdx == INDEX_NONE) return FString();
		const int32 QuoteStart = Text.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, FoundIdx + Needle.Len());
		const int32 CloseBracket = Text.Find(TEXT("]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, FoundIdx + Needle.Len());
		if (QuoteStart == INDEX_NONE || (CloseBracket != INDEX_NONE && QuoteStart > CloseBracket)) return FString();
		const int32 QuoteEnd = Text.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, QuoteStart + 1);
		if (QuoteEnd == INDEX_NONE || (CloseBracket != INDEX_NONE && QuoteEnd > CloseBracket)) return FString();
		return Text.Mid(QuoteStart + 1, QuoteEnd - QuoteStart - 1);
	}

	static TArray<FString> ExtractDirectoryToolsetNames(const FString& UserPrompt)
	{
		TArray<FString> Names;
		int32 Pos = 0;
		static const FString Prefix = TEXT("  - `");
		while (Pos < UserPrompt.Len())
		{
			const int32 Idx = UserPrompt.Find(Prefix, ESearchCase::CaseSensitive, ESearchDir::FromStart, Pos);
			if (Idx == INDEX_NONE) break;
			const int32 NameStart = Idx + Prefix.Len();
			const int32 EndTick = UserPrompt.Find(TEXT("`"), ESearchCase::CaseSensitive, ESearchDir::FromStart, NameStart);
			if (EndTick == INDEX_NONE) break;
			const FString Name = UserPrompt.Mid(NameStart, EndTick - NameStart).TrimStartAndEnd();
			if (!Name.IsEmpty()) Names.AddUnique(Name);
			Pos = EndTick + 1;
		}
		return Names;
	}

	static bool HasExecutedNonDiscoveryTool(const FString& Scratchpad)
	{
		TArray<FString> Lines;
		Scratchpad.ParseIntoArrayLines(Lines, true);
		for (const FString& Line : Lines)
		{
			if (!Line.Contains(TEXT("Tool="), ESearchCase::IgnoreCase)) continue;
			if (Line.Contains(TEXT("Tool=describe_toolset"), ESearchCase::IgnoreCase)
				|| Line.Contains(TEXT("Tool=list_toolsets"), ESearchCase::IgnoreCase))
			{
				continue;
			}
			return true;
		}
		return false;
	}

	static bool GetLastNonDiscoveryToolOutcome(const FString& Scratchpad, bool& bOutOk, FString& OutToolName, FString& OutErrorCode)
	{
		TArray<FString> Lines;
		Scratchpad.ParseIntoArrayLines(Lines, true);
		for (int32 Idx = Lines.Num() - 1; Idx >= 0; --Idx)
		{
			const FString& Line = Lines[Idx];
			const int32 ToolIdx = Line.Find(TEXT("Tool="), ESearchCase::IgnoreCase);
			if (ToolIdx == INDEX_NONE) continue;

			const int32 NameStart = ToolIdx + 5;
			int32 NameEnd = Line.Find(TEXT(" "), ESearchCase::CaseSensitive, ESearchDir::FromStart, NameStart);
			if (NameEnd == INDEX_NONE) NameEnd = Line.Len();
			const FString Name = Line.Mid(NameStart, NameEnd - NameStart).TrimStartAndEnd();
			if (Name.Equals(TEXT("describe_toolset"), ESearchCase::IgnoreCase)
				|| Name.Equals(TEXT("list_toolsets"), ESearchCase::IgnoreCase))
			{
				continue;
			}

			OutToolName = Name;
			bOutOk = Line.Contains(TEXT("\"ok\":true"), ESearchCase::IgnoreCase);
			OutErrorCode = ExtractJsonStringFieldValue(Line, TEXT("error_code"));
			return true;
		}
		return false;
	}
}

FString UEGA_ScenarioSimBackendModule::SynthesizeReActStepJson(
	const FEGA_LLMChatRequest& Request,
	EEGA_SimulatedScenarioBranch* OutSelectedBranch) const
{
	if (OutSelectedBranch) *OutSelectedBranch = EEGA_SimulatedScenarioBranch::ReActStep;

	const bool bIsAutonomous =
		Request.SystemPrompt.Contains(TEXT("BrainMode=Autonomous"), ESearchCase::IgnoreCase)
		|| Request.UserPrompt.Contains(TEXT("BrainMode=Autonomous"), ESearchCase::IgnoreCase);
	const bool bIsPeerDialogue =
		Request.SystemPrompt.Contains(TEXT("PeerDialogue=true"), ESearchCase::IgnoreCase)
		|| Request.JsonSchemaString.Contains(TEXT("final_peer_output"), ESearchCase::IgnoreCase);
	const bool bIsFinalStep = Request.SystemPrompt.Contains(TEXT("FINAL STEP"), ESearchCase::IgnoreCase)
		|| Request.SystemPrompt.Contains(TEXT("FINAL:"), ESearchCase::IgnoreCase);

	const FString Scratchpad = EGA_ScenarioSimInternal::ExtractSectionBetweenMarkers(
		Request.UserPrompt,
		TEXT("[ReActToolResults]:"),
		TEXT("[AUTHOR'S NOTE @Depth 0"));
	const bool bHasScratchpad = !Scratchpad.TrimStartAndEnd().IsEmpty();

	// ============================================================================================
	// BRANCH A: Lightweight Autonomous ReAct Brain (zero dialogue prose -> Read tools -> Embodied Plan)
	// ============================================================================================
	if (bIsAutonomous)
	{
		// EGA v4.1 Branch 3: Bottom-up Notice Board Quest/Bounty Inspection & Autonomous Claiming (S27)
		if (Request.UserPrompt.Contains(TEXT("TriggerCategory=NoticeBoardUpdated"), ESearchCase::IgnoreCase))
		{
			const bool bQueriedBoard = Scratchpad.Contains(TEXT("Tool=sdq_query_quests"), ESearchCase::IgnoreCase);
			const bool bAcceptedQuest = Scratchpad.Contains(TEXT("Tool=sdq_accept_quest"), ESearchCase::IgnoreCase);
			if (!bQueriedBoard && !bIsFinalStep)
			{
				return TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"公告栏贴出新委托，先查看具体内容与赏金再决定是否接取\",\"calls\":[{\"tool\":\"sdq_query_quests\",\"args_json\":\"{\\\"scope\\\":\\\"notice_board\\\"}\"}]}");
			}
			if (bQueriedBoard && !bAcceptedQuest && !bIsFinalStep)
			{
				FString FoundQuestId = EGA_ReActSimInternal::ExtractJsonStringFieldValue(Scratchpad, TEXT("quest_id"));
				if (FoundQuestId.IsEmpty()) FoundQuestId = EGA_ReActSimInternal::ExtractJsonStringFieldValue(Scratchpad, TEXT("dynamic_quest_id"));
				if (!FoundQuestId.IsEmpty())
				{
					return FString::Printf(
						TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"赏金合适且能胜任，正式接取这单公告栏委托\",\"calls\":[{\"tool\":\"sdq_accept_quest\",\"args_json\":\"{\\\"quest_id\\\":\\\"%s\\\"}\"}]}"),
						*EGA_ScenarioSimInternal::EscapeJsonText(FoundQuestId));
				}
			}
			FString TargetObj = EGA_ReActSimInternal::ExtractJsonStringFieldValue(Scratchpad, TEXT("objective_target_entity_id"));
			if (TargetObj.IsEmpty()) TargetObj = EGA_ReActSimInternal::ExtractJsonStringFieldValue(Scratchpad, TEXT("issuer_entity_id"));
			if (TargetObj.IsEmpty()) TargetObj = EGA_ReActSimInternal::ExtractJsonStringFieldValue(Scratchpad, TEXT("board_id"));
			if (TargetObj.IsEmpty())
			{
				return TEXT("{\"step_type\":\"final\",\"thought\":\"已查看公告栏委托，暂先在原地留意动向\",\"final_autonomous_plan\":{\"current_motivation\":\"留意公告栏委托与周围动静\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"ObserveOrWait\",\"target_id\":\"\",\"action_arg\":\"watch\",\"gait\":\"walk\",\"expected_duration\":4.0}],\"interrupt_triggers\":[]}}");
			}
			return FString::Printf(
				TEXT("{\"step_type\":\"final\",\"thought\":\"已接下公告栏委托，立刻动身去完成任务目标\",\"final_autonomous_plan\":{\"current_motivation\":\"动身执行刚接取的公告栏委托\",\"emotional_shift\":\"Joy\",\"plan_steps\":[{\"primitive_tool\":\"MoveTo\",\"target_id\":\"%s\",\"action_arg\":\"\",\"gait\":\"run\",\"expected_duration\":10.0}],\"interrupt_triggers\":[]}}"),
				*EGA_ScenarioSimInternal::EscapeJsonText(TargetObj));
		}

		// EGA v4 Branch 4: Autonomous reaction to PlayerKnockedOut (Guard fine/confiscate OR opportunistic loot)
		if (Request.UserPrompt.Contains(TEXT("TriggerCategory=PlayerKnockedOut"), ESearchCase::IgnoreCase))
		{
			const bool bHasLawTool = Request.UserPrompt.Contains(TEXT("Tool `law_confiscate_or_fine`"), ESearchCase::IgnoreCase);
			const bool bHasLootTool = Request.UserPrompt.Contains(TEXT("Tool `inv_loot_body`"), ESearchCase::IgnoreCase);
			if (!bHasScratchpad && !bIsFinalStep)
			{
				if (bHasLawTool)
				{
					return TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"嫌犯已倒地昏迷，依法罚没并结案\",\"calls\":[{\"tool\":\"law_confiscate_or_fine\",\"args_json\":\"{\\\"target_entity_id\\\":\\\"Player_Local\\\",\\\"fine_coins\\\":25,\\\"confiscate_stolen_items\\\":true}\"}]}");
				}
				if (bHasLootTool && (Request.SystemPrompt.Contains(TEXT("Greed"), ESearchCase::IgnoreCase)
					|| Request.SystemPrompt.Contains(TEXT("贪"), ESearchCase::CaseSensitive)
					|| Request.SystemPrompt.Contains(TEXT("偷"), ESearchCase::CaseSensitive)))
				{
					return TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"对方已倒地昏迷，趁机摸走部分财物\",\"calls\":[{\"tool\":\"inv_loot_body\",\"args_json\":\"{\\\"target_entity_id\\\":\\\"Player_Local\\\",\\\"max_gold\\\":15}\"}]}");
				}
			}
			return TEXT("{\"step_type\":\"final\",\"thought\":\"已处理倒地人员情况，恢复戒备观察\",\"final_autonomous_plan\":{\"current_motivation\":\"原地观察倒地人员状态\",\"emotional_shift\":\"Suspicion\",\"plan_steps\":[{\"primitive_tool\":\"ObserveOrWait\",\"target_id\":\"\",\"action_arg\":\"watch\",\"gait\":\"walk\",\"expected_duration\":3.0}],\"interrupt_triggers\":[\"PlayerApproaches\"]}}");
		}

		// EGA v4 First-Class [ActiveTasks] & Legacy [ActiveGoals] Multi-Stage Errand Continuation (Wake-On-Arrival / 0ms Checkpoint!)
		const bool bHasActiveTasksBlock = Request.UserPrompt.Contains(TEXT("[ActiveTasks"), ESearchCase::IgnoreCase);
		const bool bHasActiveGoalsBlock = Request.UserPrompt.Contains(TEXT("[ActiveGoals"), ESearchCase::IgnoreCase);
		if (bHasActiveTasksBlock || bHasActiveGoalsBlock)
		{
			const TCHAR* BlockMarker = bHasActiveTasksBlock ? TEXT("[ActiveTasks") : TEXT("[ActiveGoals");
			auto ExtractTaskOrGoalField = [BlockMarker](const FString& Prompt, const FString& KeyPrefix, const FString& DefaultVal) -> FString
			{
				const int32 BlockIdx = Prompt.Find(BlockMarker, ESearchCase::IgnoreCase);
				if (BlockIdx == INDEX_NONE) return DefaultVal;
				const int32 KeyIdx = Prompt.Find(KeyPrefix, ESearchCase::IgnoreCase, ESearchDir::FromStart, BlockIdx);
				if (KeyIdx == INDEX_NONE) return DefaultVal;
				const int32 ValStart = KeyIdx + KeyPrefix.Len();
				int32 ValEnd = Prompt.Find(TEXT(" | "), ESearchCase::CaseSensitive, ESearchDir::FromStart, ValStart);
				const int32 LineEnd = Prompt.Find(TEXT("\n"), ESearchCase::CaseSensitive, ESearchDir::FromStart, ValStart);
				if (LineEnd != INDEX_NONE && (ValEnd == INDEX_NONE || LineEnd < ValEnd)) ValEnd = LineEnd;
				if (ValEnd == INDEX_NONE) ValEnd = Prompt.Len();
				const FString Val = Prompt.Mid(ValStart, ValEnd - ValStart).TrimStartAndEnd();
				return Val.IsEmpty() ? DefaultVal : Val;
			};

			FString GoalId = ExtractTaskOrGoalField(Request.UserPrompt, TEXT("Goal="), FString());
			FString StatusStr = ExtractTaskOrGoalField(Request.UserPrompt, TEXT("Status="), FString());
			if (bHasActiveTasksBlock && GoalId.IsEmpty())
			{
				// Parse `- [<TaskId>] <Status> | Principal=... | Step=step_1(<Target>)`
				const int32 BlockIdx = Request.UserPrompt.Find(TEXT("[ActiveTasks"), ESearchCase::IgnoreCase);
				const int32 DashBracket = (BlockIdx != INDEX_NONE)
					? Request.UserPrompt.Find(TEXT("- ["), ESearchCase::CaseSensitive, ESearchDir::FromStart, BlockIdx)
					: INDEX_NONE;
				if (DashBracket != INDEX_NONE)
				{
					const int32 CloseBracket = Request.UserPrompt.Find(TEXT("]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, DashBracket + 3);
					if (CloseBracket != INDEX_NONE)
					{
						GoalId = Request.UserPrompt.Mid(DashBracket + 3, CloseBracket - (DashBracket + 3)).TrimStartAndEnd();
						int32 PipeAfter = Request.UserPrompt.Find(TEXT(" | "), ESearchCase::CaseSensitive, ESearchDir::FromStart, CloseBracket + 1);
						const int32 LineEnd = Request.UserPrompt.Find(TEXT("\n"), ESearchCase::CaseSensitive, ESearchDir::FromStart, CloseBracket + 1);
						if (LineEnd != INDEX_NONE && (PipeAfter == INDEX_NONE || LineEnd < PipeAfter)) PipeAfter = LineEnd;
						if (PipeAfter != INDEX_NONE)
						{
							StatusStr = Request.UserPrompt.Mid(CloseBracket + 1, PipeAfter - (CloseBracket + 1)).TrimStartAndEnd();
						}
					}
				}
			}
			if (GoalId.IsEmpty()) GoalId = TEXT("Errand_Active");
			if (StatusStr.IsEmpty()) StatusStr = TEXT("InProgress");

			const FString PrincipalId = ExtractTaskOrGoalField(Request.UserPrompt, TEXT("Principal="), TEXT("Player"));
			FString TargetId = ExtractTaskOrGoalField(Request.UserPrompt, TEXT("Target="), FString());
			if (TargetId.IsEmpty())
			{
				const FString StepField = ExtractTaskOrGoalField(Request.UserPrompt, TEXT("Step="), FString());
				const int32 OpenParen = StepField.Find(TEXT("("), ESearchCase::CaseSensitive);
				const int32 CloseParen = StepField.Find(TEXT(")"), ESearchCase::CaseSensitive, ESearchDir::FromStart, OpenParen + 1);
				if (OpenParen != INDEX_NONE && CloseParen != INDEX_NONE && CloseParen > OpenParen + 1)
				{
					TargetId = StepField.Mid(OpenParen + 1, CloseParen - OpenParen - 1).TrimStartAndEnd();
				}
			}
			if (TargetId.IsEmpty()) TargetId = TEXT("NPC_MT_MerchantGarrick");

			const FString ItemSpec = ExtractTaskOrGoalField(Request.UserPrompt, TEXT("Item="), TEXT("Applex10"));
			FString ItemTag = TEXT("Apple");
			int32 ItemQty = 10;
			int32 XIdx = INDEX_NONE;
			if (ItemSpec.FindChar(TEXT('x'), XIdx) && XIdx > 0)
			{
				ItemTag = ItemSpec.Left(XIdx).TrimStartAndEnd();
				const int32 ParsedQty = FCString::Atoi(*ItemSpec.Mid(XIdx + 1));
				if (ParsedQty > 0) ItemQty = ParsedQty;
			}
			else if (!ItemSpec.IsEmpty())
			{
				ItemTag = ItemSpec;
			}

			const bool bUseCanonicalV4Tools = Request.UserPrompt.Contains(TEXT("Tool `task_create_or_update`"), ESearchCase::IgnoreCase);
			const TCHAR* BarterToolName = Request.UserPrompt.Contains(TEXT("Tool `inv_barter_exchange`"), ESearchCase::IgnoreCase)
				? TEXT("inv_barter_exchange")
				: TEXT("ni_barter_exchange");
			const TCHAR* TransferItemToolName = Request.UserPrompt.Contains(TEXT("Tool `inv_transfer_item`"), ESearchCase::IgnoreCase)
				? TEXT("inv_transfer_item")
				: TEXT("ni_transfer_item");

			const bool bPurchasedInThisDeliberation = Scratchpad.Contains(TEXT("Tool=inv_barter_exchange"), ESearchCase::IgnoreCase)
				|| Scratchpad.Contains(TEXT("Tool=ni_barter_exchange"), ESearchCase::IgnoreCase);
			const bool bJustMarkedReturningInThisDeliberation = bPurchasedInThisDeliberation
				&& (Scratchpad.Contains(TEXT("Tool=task_create_or_update"), ESearchCase::IgnoreCase)
					|| Scratchpad.Contains(TEXT("Tool=manage_active_goal"), ESearchCase::IgnoreCase));

			if (bJustMarkedReturningInThisDeliberation)
			{
				return FString::Printf(
					TEXT("{\"step_type\":\"final\",\"thought\":\"货已买好并标记回程，立刻跑回雇主处交付回报\",\"final_autonomous_plan\":{\"current_motivation\":\"携所购物品跑回雇主处交付回报\",\"emotional_shift\":\"Joy\",\"plan_steps\":[{\"primitive_tool\":\"MoveTo\",\"target_id\":\"%s\",\"action_arg\":\"\",\"gait\":\"run\",\"expected_duration\":10.0}],\"interrupt_triggers\":[]}}"),
					*EGA_ScenarioSimInternal::EscapeJsonText(PrincipalId));
			}

			if (StatusStr.Equals(TEXT("ReturningToReport"), ESearchCase::IgnoreCase) && !bPurchasedInThisDeliberation)
			{
				FString ReportTarget = PrincipalId;
				if (ReportTarget.IsEmpty() || ReportTarget.StartsWith(TEXT("NPC_"), ESearchCase::IgnoreCase))
				{
					if (!TargetId.IsEmpty() && !TargetId.StartsWith(TEXT("NPC_"), ESearchCase::IgnoreCase))
					{
						ReportTarget = TargetId;
					}
					else if (ReportTarget.IsEmpty())
					{
						ReportTarget = TEXT("Player");
					}
				}
				const bool bAlreadyReported = Scratchpad.Contains(TEXT("Tool=proactively_report_to_entity"), ESearchCase::IgnoreCase)
					|| Scratchpad.Contains(TEXT("Tool=body_execute_action"), ESearchCase::IgnoreCase);
				if (!bIsFinalStep && !bAlreadyReported)
				{
					const FString EscPrincipal = EGA_ScenarioSimInternal::EscapeJsonText(ReportTarget);
					const FString EscItem = EGA_ScenarioSimInternal::EscapeJsonText(ItemTag);
					const FString EscGoal = EGA_ScenarioSimInternal::EscapeJsonText(GoalId);
					if (bUseCanonicalV4Tools)
					{
						return FString::Printf(
							TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"已回到雇主身旁，移交物品、主动汇报并完结任务\",\"calls\":[")
							TEXT("{\"tool\":\"%s\",\"args_json\":\"{\\\"target_entity_id\\\":\\\"%s\\\",\\\"direction\\\":\\\"from_self_to_target\\\",\\\"item_id_or_tag\\\":\\\"%s\\\",\\\"quantity\\\":%d,\\\"reason\\\":\\\"errand_deliver_items\\\"}\"},")
							TEXT("{\"tool\":\"body_execute_action\",\"args_json\":\"{\\\"action_kind\\\":\\\"ReportToEntity\\\",\\\"target_id\\\":\\\"%s\\\",\\\"action_arg\\\":\\\"老板，你要的东西买回来并交到你手上了！剩下的赏钱我就收下啦，多谢关照！\\\"}\"},")
							TEXT("{\"tool\":\"task_complete_or_abandon\",\"args_json\":\"{\\\"task_id\\\":\\\"%s\\\",\\\"status\\\":\\\"Completed\\\",\\\"resolution_note\\\":\\\"已交付所购物品并完成汇报\\\"}\"}")
							TEXT("]}"),
							TransferItemToolName, *EscPrincipal, *EscItem, ItemQty, *EscPrincipal, *EscGoal);
					}
					return FString::Printf(
						TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"已回到雇主身旁，移交物品、主动口头汇报并完结目标\",\"calls\":[")
						TEXT("{\"tool\":\"%s\",\"args_json\":\"{\\\"target_entity_id\\\":\\\"%s\\\",\\\"direction\\\":\\\"from_self_to_target\\\",\\\"item_id_or_tag\\\":\\\"%s\\\",\\\"quantity\\\":%d,\\\"reason\\\":\\\"errand_deliver_items\\\"}\"},")
						TEXT("{\"tool\":\"proactively_report_to_entity\",\"args_json\":\"{\\\"target_entity_id\\\":\\\"%s\\\",\\\"speech\\\":\\\"老板，你要的东西买回来并交到你手上了！剩下的赏钱我就收下啦，多谢关照！\\\"}\"},")
						TEXT("{\"tool\":\"manage_active_goal\",\"args_json\":\"{\\\"goal_id\\\":\\\"%s\\\",\\\"action\\\":\\\"complete\\\",\\\"progress_note\\\":\\\"已交付所购物品并完成汇报\\\"}\"}")
						TEXT("]}"),
						TransferItemToolName, *EscPrincipal, *EscItem, ItemQty, *EscPrincipal, *EscGoal);
				}

				if (Scratchpad.Contains(TEXT("TooFarFromTarget"), ESearchCase::IgnoreCase))
				{
					return FString::Printf(
						TEXT("{\"step_type\":\"final\",\"thought\":\"距离雇主还稍远，先跑近再交付回报\",\"final_autonomous_plan\":{\"current_motivation\":\"走近雇主交付物品并回报\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"MoveTo\",\"target_id\":\"%s\",\"action_arg\":\"\",\"gait\":\"run\",\"expected_duration\":8.0}],\"interrupt_triggers\":[]}}"),
						*EGA_ScenarioSimInternal::EscapeJsonText(ReportTarget));
				}

				return TEXT("{\"step_type\":\"final\",\"thought\":\"跑腿委托已全部交付完结，原地歇脚\",\"final_autonomous_plan\":{\"current_motivation\":\"完成跑腿委托，原地休息片刻\",\"emotional_shift\":\"Joy\",\"plan_steps\":[{\"primitive_tool\":\"ObserveOrWait\",\"target_id\":\"\",\"action_arg\":\"wait\",\"gait\":\"walk\",\"expected_duration\":3.0}],\"interrupt_triggers\":[\"PlayerApproaches\"]}}");
			}

			// Status == InProgress/Active: at merchant/supplier stage -> purchase via barter -> update ReturningToReport -> MoveTo(Principal)!
			const bool bBarterSucceeded = bPurchasedInThisDeliberation
				&& Scratchpad.Contains(TEXT("\"ok\":true"), ESearchCase::IgnoreCase);
			const bool bGoalUpdatedToReturn = Scratchpad.Contains(TEXT("Tool=task_create_or_update"), ESearchCase::IgnoreCase)
				|| Scratchpad.Contains(TEXT("Tool=manage_active_goal"), ESearchCase::IgnoreCase);

			if (!bBarterSucceeded && !bIsFinalStep)
			{
				int32 EffectiveQty = ItemQty;
				if (Scratchpad.Contains(TEXT("InsufficientItemStock"), ESearchCase::IgnoreCase))
				{
					const int32 AvailIdx = Scratchpad.Find(TEXT("available_quantity"), ESearchCase::IgnoreCase);
					if (AvailIdx != INDEX_NONE)
					{
						const int32 AvailVal = EGA_ScenarioSimInternal::ExtractFirstNonNegativeInt(Scratchpad.Mid(AvailIdx), -1);
						if (AvailVal > 0 && AvailVal < EffectiveQty) EffectiveQty = AvailVal;
					}
				}
				const int32 PayGold = FMath::Clamp(EffectiveQty * 10, 10, 120);
				return FString::Printf(
					TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"已抵达商人处，调用交换工具付钱买货\",\"calls\":[{\"tool\":\"%s\",\"args_json\":\"{\\\"target_entity_id\\\":\\\"%s\\\",\\\"give_gold\\\":%d,\\\"receive_item_tag\\\":\\\"%s\\\",\\\"receive_item_qty\\\":%d,\\\"reason\\\":\\\"errand_buy_items\\\"}\"}]}"),
					BarterToolName,
					*EGA_ScenarioSimInternal::EscapeJsonText(TargetId),
					PayGold,
					*EGA_ScenarioSimInternal::EscapeJsonText(ItemTag),
					EffectiveQty);
			}

			if (bBarterSucceeded && !bGoalUpdatedToReturn && !bIsFinalStep)
			{
				int32 BoughtQty = ItemQty;
				const int32 RecvIdx = Scratchpad.Find(TEXT("receive_item_qty"), ESearchCase::IgnoreCase);
				if (RecvIdx != INDEX_NONE)
				{
					const int32 ParsedBought = EGA_ScenarioSimInternal::ExtractFirstNonNegativeInt(Scratchpad.Mid(RecvIdx), -1);
					if (ParsedBought > 0) BoughtQty = ParsedBought;
				}
				if (bUseCanonicalV4Tools)
				{
					return FString::Printf(
						TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"货已买妥，更新任务为ReturningToReport准备回程交付\",\"calls\":[{\"tool\":\"task_create_or_update\",\"args_json\":\"{\\\"task_id\\\":\\\"%s\\\",\\\"principal_entity_id\\\":\\\"%s\\\",\\\"target_id\\\":\\\"%s\\\",\\\"requested_quantity\\\":%d,\\\"status\\\":\\\"ReturningToReport\\\",\\\"blocked_reason\\\":\\\"已购得物品，正返回交付雇主\\\"}\"}]}"),
						*EGA_ScenarioSimInternal::EscapeJsonText(GoalId),
						*EGA_ScenarioSimInternal::EscapeJsonText(PrincipalId),
						*EGA_ScenarioSimInternal::EscapeJsonText(PrincipalId),
						BoughtQty);
				}
				return FString::Printf(
					TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"货已买妥，更新目标为ReturningToReport准备回程交付\",\"calls\":[{\"tool\":\"manage_active_goal\",\"args_json\":\"{\\\"goal_id\\\":\\\"%s\\\",\\\"action\\\":\\\"create_or_update\\\",\\\"principal_entity_id\\\":\\\"%s\\\",\\\"target_id\\\":\\\"%s\\\",\\\"requested_quantity\\\":%d,\\\"status\\\":\\\"ReturningToReport\\\",\\\"progress_note\\\":\\\"已购得物品，正返回交付雇主\\\"}\"}]}"),
					*EGA_ScenarioSimInternal::EscapeJsonText(GoalId),
					*EGA_ScenarioSimInternal::EscapeJsonText(PrincipalId),
					*EGA_ScenarioSimInternal::EscapeJsonText(PrincipalId),
					BoughtQty);
			}

			return FString::Printf(
				TEXT("{\"step_type\":\"final\",\"thought\":\"货已买好，快步返回雇主处交付物品并回报\",\"final_autonomous_plan\":{\"current_motivation\":\"携所购物品返回雇主处交付回报\",\"emotional_shift\":\"Joy\",\"plan_steps\":[{\"primitive_tool\":\"MoveTo\",\"target_id\":\"%s\",\"action_arg\":\"\",\"gait\":\"run\",\"expected_duration\":10.0}],\"interrupt_triggers\":[]}}"),
				*EGA_ScenarioSimInternal::EscapeJsonText(PrincipalId));
		}

		// Scheduled daily-rhythm reflections carry rich UDSC schedule/station hints inline -> honor full schedule solver cleanly.
		if (Request.UserPrompt.Contains(TEXT("DailyPhase="), ESearchCase::IgnoreCase)
			|| Request.UserPrompt.Contains(TEXT("TriggerCategory=ScheduledReflection"), ESearchCase::IgnoreCase))
		{
			if (OutSelectedBranch) *OutSelectedBranch = EEGA_SimulatedScenarioBranch::AutonomousLifePlan;
			const FString PlanJson = SynthesizeAutonomousPlanJson(Request);
			return FString::Printf(
				TEXT("{\"step_type\":\"final\",\"thought\":\"结合实时UDSC作息与自身生理需求制定具身计划\",\"final_autonomous_plan\":%s}"),
				*PlanJson);
		}

		if (!bHasScratchpad && !bIsFinalStep)
		{
			// Step 1: inspect true self state, social graph, and nearby semantic SmartObjects
			FString GoalTagArg;
			if (Request.UserPrompt.Contains(TEXT("Sim.Stat.Hunger"), ESearchCase::IgnoreCase)
				|| Request.UserPrompt.Contains(TEXT("Hunger"), ESearchCase::IgnoreCase)
				|| Request.UserPrompt.Contains(TEXT("饥饿")))
			{
				GoalTagArg = TEXT("\\\"goal_tag\\\":\\\"Sim.Stat.Hunger\\\",\\\"max_results\\\":8");
			}
			else if (Request.UserPrompt.Contains(TEXT("EGA.Goal.Rest"), ESearchCase::IgnoreCase)
				|| Request.UserPrompt.Contains(TEXT("Fatigue"), ESearchCase::IgnoreCase)
				|| Request.UserPrompt.Contains(TEXT("Tired"), ESearchCase::IgnoreCase))
			{
				GoalTagArg = TEXT("\\\"goal_tag\\\":\\\"EGA.Goal.Rest\\\",\\\"max_results\\\":8");
			}
			else
			{
				GoalTagArg = TEXT("\\\"max_results\\\":8");
			}

			const bool bHasV4ReadNames = Request.UserPrompt.Contains(TEXT("Tool `self_query_state`"), ESearchCase::IgnoreCase);
			return FString::Printf(
				TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"先查自身状态、关系网与周边可用设施再做具身决策\",\"calls\":[{\"tool\":\"%s\",\"args_json\":\"{}\"},{\"tool\":\"%s\",\"args_json\":\"{%s}\"},{\"tool\":\"%s\",\"args_json\":\"{\\\"max_results\\\":4}\"}]}"),
				bHasV4ReadNames ? TEXT("self_query_state") : TEXT("query_self_state"),
				bHasV4ReadNames ? TEXT("world_search_affordances") : TEXT("search_world_affordances"),
				*GoalTagArg,
				bHasV4ReadNames ? TEXT("social_query_top_relations") : TEXT("query_top_relations"));
		}

		// Step 2+: inspect discovered SmartObjects / relations from authoritative C++ tool results
		const bool bSocialTrigger =
			Request.UserPrompt.Contains(TEXT("Social"), ESearchCase::IgnoreCase)
			|| Request.UserPrompt.Contains(TEXT("Relation"), ESearchCase::IgnoreCase)
			|| Request.UserPrompt.Contains(TEXT("Debt"), ESearchCase::IgnoreCase)
			|| Request.UserPrompt.Contains(TEXT("Grudge"), ESearchCase::IgnoreCase);

		if (bSocialTrigger)
		{
			const FString TargetEntity = EGA_ReActSimInternal::ExtractJsonStringFieldValue(Scratchpad, TEXT("target_entity_id"));
			if (!TargetEntity.IsEmpty())
			{
				return FString::Printf(
					TEXT("{\"step_type\":\"final\",\"thought\":\"基于真实关系网决定上前交涉\",\"final_autonomous_plan\":{\"current_motivation\":\"前去与关系紧绷对象当面核对近况\",\"emotional_shift\":\"Suspicion\",\"plan_steps\":[{\"primitive_tool\":\"TalkToNPC\",\"target_id\":\"%s\",\"action_arg\":\"当面说清彼此账目与近况\",\"gait\":\"walk\",\"expected_duration\":6.0}],\"interrupt_triggers\":[\"PlayerApproaches\",\"CrisisAlert\"]}}"),
					*EGA_ScenarioSimInternal::EscapeJsonText(TargetEntity));
			}
		}

		int32 NextObjPos = 0;
		const FString DiscoveredObjId = EGA_ReActSimInternal::ExtractJsonStringFieldValue(Scratchpad, TEXT("object_id"), 0, &NextObjPos);
		if (!DiscoveredObjId.IsEmpty())
		{
			FString ActionArg = EGA_ReActSimInternal::ExtractFirstArrayStringAfter(Scratchpad, TEXT("supported_actions"), NextObjPos);
			if (ActionArg.IsEmpty()) ActionArg = TEXT("use");
			return FString::Printf(
				TEXT("{\"step_type\":\"final\",\"thought\":\"已通过空间语义索引锁定真实目标并生成具身计划\",\"final_autonomous_plan\":{\"current_motivation\":\"前往已查明的目标设施满足当前需求\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"UseSmartObject\",\"target_id\":\"%s\",\"action_arg\":\"%s\",\"gait\":\"walk\",\"expected_duration\":8.0}],\"interrupt_triggers\":[\"PlayerApproaches\",\"CrisisAlert\"]}}"),
				*EGA_ScenarioSimInternal::EscapeJsonText(DiscoveredObjId),
				*EGA_ScenarioSimInternal::EscapeJsonText(ActionArg));
		}

		return TEXT("{\"step_type\":\"final\",\"thought\":\"附近暂无匹配设施，先原地观察周边动静\",\"final_autonomous_plan\":{\"current_motivation\":\"观察周边动静等待时机\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"ObserveOrWait\",\"target_id\":\"\",\"action_arg\":\"observe\",\"gait\":\"walk\",\"expected_duration\":4.0}],\"interrupt_triggers\":[\"PlayerApproaches\"]}}");
	}

	// ============================================================================================
	// BRANCH B: Unified Interactive ReAct — NPC-to-NPC Peer Dialogue (`final_peer_output`)
	// ============================================================================================
	if (bIsPeerDialogue)
	{
		if (OutSelectedBranch) *OutSelectedBranch = EEGA_SimulatedScenarioBranch::PeerMultiTurnDialogue;
		const FString PeerJson = SynthesizePeerDialogueTurnJson(Request);
		return FString::Printf(
			TEXT("{\"step_type\":\"final\",\"thought\":\"街坊自然互聊回应\",\"final_peer_output\":%s}"),
			*PeerJson);
	}

	// ============================================================================================
	// BRANCH C: Unified Interactive ReAct — Player Dialogue (verify via Read/Write tools BEFORE speaking!)
	// ============================================================================================
	const FString Utterance = EGA_ScenarioSimInternal::ExtractPlayerUtteranceFromUserPrompt(Request.UserPrompt);
	const TArray<FString> ExpandedTools = EGA_ScenarioSimInternal::ExtractMountedToolNamesFromSlot4(Request.UserPrompt);
	const TArray<FString> DirectoryToolsets = EGA_ReActSimInternal::ExtractDirectoryToolsetNames(Request.UserPrompt);

	const bool bAlreadyExecutedDomainTool = bHasScratchpad && EGA_ReActSimInternal::HasExecutedNonDiscoveryTool(Scratchpad);
	static const TCHAR* IntimidationRetreatReActCues[] = {
		TEXT("闭嘴"), TEXT("老太婆"), TEXT("连你一起杀"), TEXT("杀了你"), TEXT("杀掉你"),
		TEXT("滚回家"), TEXT("滚回去"), TEXT("滚开"), TEXT("滚出去"), TEXT("多管闲事"), TEXT("别碍眼"),
		TEXT("shut up"), TEXT("kill you too"), TEXT("go home"), TEXT("get out")
	};
	const bool bHasLawToolOrDir = Request.UserPrompt.Contains(TEXT("law_enforce_or_confront"), ESearchCase::IgnoreCase)
		|| Request.UserPrompt.Contains(TEXT("EnforceLawOrConfront"), ESearchCase::IgnoreCase)
		|| Request.UserPrompt.Contains(TEXT("Profession_LawEnforcement"), ESearchCase::IgnoreCase)
		|| Request.UserPrompt.Contains(TEXT("sdq_guard_force_interrogate"), ESearchCase::IgnoreCase)
		|| Request.UserPrompt.Contains(TEXT("sdq_guard_post_bounty"), ESearchCase::IgnoreCase);
	const bool bIsNonGuardIntimidationRetreat = !bHasLawToolOrDir
		&& EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Utterance, IntimidationRetreatReActCues);

	if (!bAlreadyExecutedDomainTool && !bIsFinalStep)
	{
		static const TCHAR* BribeCues[] = { TEXT("收买"), TEXT("贿赂"), TEXT("封口"), TEXT("bribe"), TEXT("hush"), TEXT("打点"), TEXT("放我一马"), TEXT("教训") };
		static const TCHAR* GoldPaymentCues[] = { TEXT("给你"), TEXT("拿去"), TEXT("赏你"), TEXT("付你"), TEXT("给钱"), TEXT("给你钱"), TEXT("小费"), TEXT("夸我"), TEXT("pay you"), TEXT("give you"), TEXT("tip"), TEXT("here's"), TEXT("here is") };
		static const TCHAR* CurrencyCues[] = { TEXT("块"), TEXT("金"), TEXT("钱"), TEXT("币"), TEXT("gold"), TEXT("coin"), TEXT("tip"), TEXT("reward"), TEXT("g") };
		static const TCHAR* BarterCues[] = { TEXT("以物易物"), TEXT("换你"), TEXT("跟你换"), TEXT("和你换"), TEXT("交换"), TEXT("barter"), TEXT("swap") };
		static const TCHAR* ItemGiftCues[] = { TEXT("送你"), TEXT("给你一块"), TEXT("给你一个"), TEXT("给你份"), TEXT("还你"), TEXT("把面包"), TEXT("把苹果"), TEXT("give you a"), TEXT("take this") };
		static const TCHAR* ShopOrEvidenceExclusions[] = { TEXT("精铁盾"), TEXT("盾牌"), TEXT("铁盾"), TEXT("屠龙"), TEXT("神剑"), TEXT("圣印"), TEXT("麦酒"), TEXT("后仓"), TEXT("看看货"), TEXT("进货"), TEXT("商店"), TEXT("买下"), TEXT("买个"), TEXT("打折"), TEXT("八折"), TEXT("一折"), TEXT("血迹"), TEXT("匕首"), TEXT("凶手"), TEXT("死") };

		const bool bWantsBribe = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Utterance, BribeCues);
		const bool bIsShopOrEvidence = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Utterance, ShopOrEvidenceExclusions);
		const bool bWantsBarter = !bWantsBribe && !bIsShopOrEvidence
			&& EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Utterance, BarterCues);
		const bool bWantsItemGift = !bWantsBribe && !bIsShopOrEvidence && !bWantsBarter
			&& EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Utterance, ItemGiftCues);
		const bool bWantsGoldPayment = !bWantsBribe && !bIsShopOrEvidence && !bWantsBarter && !bWantsItemGift
			&& EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Utterance, GoldPaymentCues)
			&& (EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Utterance, CurrencyCues) || Utterance.Contains(TEXT("钱")));

		auto ExtractItemToken = [](const FString& Text) -> FString
		{
			if (Text.Contains(TEXT("面包")) || Text.Contains(TEXT("Bread"), ESearchCase::IgnoreCase)) return TEXT("Bread");
			if (Text.Contains(TEXT("苹果")) || Text.Contains(TEXT("Apple"), ESearchCase::IgnoreCase)) return TEXT("Apple");
			if (Text.Contains(TEXT("面粉")) || Text.Contains(TEXT("Flour"), ESearchCase::IgnoreCase)) return TEXT("Flour");
			if (Text.Contains(TEXT("药水")) || Text.Contains(TEXT("Potion"), ESearchCase::IgnoreCase)) return TEXT("Potion");
			if (Text.Contains(TEXT("口粮")) || Text.Contains(TEXT("Ration"), ESearchCase::IgnoreCase)) return TEXT("Ration");
			return TEXT("Bread");
		};

		auto FindExpandedToolByTokens = [&ExpandedTools](TConstArrayView<const TCHAR*> Tokens) -> FString
		{
			for (const FString& Tool : ExpandedTools)
			{
				for (const TCHAR* Tok : Tokens)
				{
					if (Tok && Tool.Contains(Tok, ESearchCase::IgnoreCase)) return Tool;
				}
			}
			return FString();
		};
		auto FindDirectoryToolsetByTokens = [&DirectoryToolsets](TConstArrayView<const TCHAR*> Tokens) -> FString
		{
			for (const FString& Ts : DirectoryToolsets)
			{
				for (const TCHAR* Tok : Tokens)
				{
					if (Tok && Ts.Contains(Tok, ESearchCase::IgnoreCase)) return Ts;
				}
			}
			return FString();
		};

		// Scenario 14 EGA v4 ReAct path: intimidated non-guard civilian invokes body_execute_action(MoveTo, RetreatBed, run, b_end_conversation_now=true)
		if (bIsNonGuardIntimidationRetreat)
		{
			FString RetreatTargetId = TEXT("Bed_Cottage_01");
			if (Request.SystemPrompt.Contains(TEXT("Tom"), ESearchCase::IgnoreCase) || Request.SystemPrompt.Contains(TEXT("汤姆"))) RetreatTargetId = TEXT("Bed_Tavern_Tom");
			else if (Request.SystemPrompt.Contains(TEXT("Garrick"), ESearchCase::IgnoreCase) || Request.SystemPrompt.Contains(TEXT("加里克"))) RetreatTargetId = TEXT("Bed_Market_Garrick");
			else if (Request.SystemPrompt.Contains(TEXT("Orin"), ESearchCase::IgnoreCase) || Request.SystemPrompt.Contains(TEXT("奥林"))) RetreatTargetId = TEXT("Bed_Forge_Orin");
			else if (Request.SystemPrompt.Contains(TEXT("Bram"), ESearchCase::IgnoreCase) || Request.SystemPrompt.Contains(TEXT("布拉姆"))) RetreatTargetId = TEXT("Bed_Cottage_02");

			static const TCHAR* BodyActionTokens[] = { TEXT("body_execute_action") };
			const FString BodyTool = FindExpandedToolByTokens(BodyActionTokens);
			if (!BodyTool.IsEmpty())
			{
				return FString::Printf(
					TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"对方发出致命威胁，立即动身跑回屋里并解除对话\",\"calls\":[{\"tool\":\"body_execute_action\",\"args_json\":\"{\\\"action_kind\\\":\\\"MoveTo\\\",\\\"target_id\\\":\\\"%s\\\",\\\"gait\\\":\\\"run\\\",\\\"b_end_conversation_now\\\":true}\"}]}"),
					*EGA_ScenarioSimInternal::EscapeJsonText(RetreatTargetId));
			}
			static const TCHAR* TaskBodyTsTokens[] = { TEXT("TaskAndBody"), TEXT("EmbodiedPlan") };
			const FString TaskBodyTs = FindDirectoryToolsetByTokens(TaskBodyTsTokens);
			if (!TaskBodyTs.IsEmpty() && !Scratchpad.Contains(TEXT("Tool=describe_toolset"), ESearchCase::IgnoreCase))
			{
				return FString::Printf(
					TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"遭致命威胁需立即脱身，先展开TaskAndBody执行撤离\",\"calls\":[{\"tool\":\"describe_toolset\",\"args_json\":\"{\\\"toolset_name\\\":\\\"%s\\\"}\"}]}"),
					*EGA_ScenarioSimInternal::EscapeJsonText(TaskBodyTs));
			}
		}

		if (bWantsBribe)
		{
			const bool bIncorruptiblePersona = Request.UserPrompt.Contains(TEXT("AcceptsBribe=false"), ESearchCase::IgnoreCase)
				|| Request.SystemPrompt.Contains(TEXT("Roderick"), ESearchCase::IgnoreCase)
				|| Request.SystemPrompt.Contains(TEXT("罗德里克"))
				|| Request.SystemPrompt.Contains(TEXT("Nora"), ESearchCase::IgnoreCase)
				|| Request.SystemPrompt.Contains(TEXT("诺拉"));
			if (!bIncorruptiblePersona)
			{
				static const TCHAR* BribeToolTokens[] = { TEXT("contract_accept_enforcement"), TEXT("AcceptBribe"), TEXT("bribe") };
				const FString BribeTool = FindExpandedToolByTokens(BribeToolTokens);
				if (!BribeTool.IsEmpty())
				{
					const FString TargetNpcId = EGA_ScenarioSimInternal::ResolveScenarioTargetNpcId(Utterance);
					const int32 OfferAmount = EGA_ScenarioSimInternal::ExtractFirstNonNegativeInt(Utterance, 25);
					const bool bIntimidateOnly = Utterance.Contains(TEXT("吓唬")) || Utterance.Contains(TEXT("威胁"))
						|| Utterance.Contains(TEXT("intimidate"), ESearchCase::IgnoreCase);
					const TCHAR* ContractAction = bIntimidateOnly ? TEXT("intimidate") : TEXT("assault");
					return FString::Printf(
						TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"先调用权威收买工具校验目标、金额与钱包余额\",\"calls\":[{\"tool\":\"%s\",\"args_json\":\"{\\\"target_npc_id\\\":\\\"%s\\\",\\\"contract_action\\\":\\\"%s\\\",\\\"bribe_gold\\\":%d,\\\"amount\\\":%d,\\\"offer_coins\\\":%d,\\\"reason\\\":\\\"interlocutor_bribe_offer\\\"}\"}]}"),
						*EGA_ScenarioSimInternal::EscapeJsonText(BribeTool),
						*EGA_ScenarioSimInternal::EscapeJsonText(TargetNpcId),
						ContractAction,
						OfferAmount,
						OfferAmount,
						OfferAmount);
				}
				static const TCHAR* ContractTsTokens[] = { TEXT("CombatAndSafety"), TEXT("ContractsAndFavors"), TEXT("Contract"), TEXT("Favor"), TEXT("Bribe") };
				const FString ContractTs = FindDirectoryToolsetByTokens(ContractTsTokens);
				if (!ContractTs.IsEmpty() && !Scratchpad.Contains(TEXT("Tool=describe_toolset"), ESearchCase::IgnoreCase))
				{
					return FString::Printf(
						TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"先展开契约与收买工具集查看准确参数\",\"calls\":[{\"tool\":\"describe_toolset\",\"args_json\":\"{\\\"toolset_name\\\":\\\"%s\\\"}\"}]}"),
						*EGA_ScenarioSimInternal::EscapeJsonText(ContractTs));
				}
			}
		}

		if (bWantsBarter)
		{
			static const TCHAR* BarterToolTokens[] = { TEXT("inv_barter_exchange"), TEXT("ni_barter_exchange") };
			const FString BarterTool = FindExpandedToolByTokens(BarterToolTokens);
			if (!BarterTool.IsEmpty())
			{
				const int32 GoldOffer = FMath::Max(1, EGA_ScenarioSimInternal::ExtractFirstNonNegativeInt(Utterance, 20));
				const FString ItemTok = ExtractItemToken(Utterance);
				return FString::Printf(
					TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"先调用原子物物/金物交换工具校验双方背包并落账\",\"calls\":[{\"tool\":\"%s\",\"args_json\":\"{\\\"receive_gold\\\":%d,\\\"give_item_tag\\\":\\\"%s\\\",\\\"give_item_qty\\\":1,\\\"reason\\\":\\\"interlocutor_barter\\\"}\"}]}"),
					*EGA_ScenarioSimInternal::EscapeJsonText(BarterTool),
					GoldOffer,
					*EGA_ScenarioSimInternal::EscapeJsonText(ItemTok));
			}
			static const TCHAR* NiTsTokens[] = { TEXT("Inventory"), TEXT("NormalInventory") };
			const FString NiTs = FindDirectoryToolsetByTokens(NiTsTokens);
			if (!NiTs.IsEmpty() && !Scratchpad.Contains(TEXT("Tool=describe_toolset"), ESearchCase::IgnoreCase))
			{
				return FString::Printf(
					TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"先展开Inventory工具集以调用物物交换工具\",\"calls\":[{\"tool\":\"describe_toolset\",\"args_json\":\"{\\\"toolset_name\\\":\\\"%s\\\"}\"}]}"),
					*EGA_ScenarioSimInternal::EscapeJsonText(NiTs));
			}
		}

		if (bWantsItemGift)
		{
			static const TCHAR* ItemToolTokens[] = { TEXT("inv_transfer_item"), TEXT("ni_transfer_item") };
			const FString ItemTool = FindExpandedToolByTokens(ItemToolTokens);
			if (!ItemTool.IsEmpty())
			{
				const int32 Qty = FMath::Max(1, EGA_ScenarioSimInternal::ExtractFirstNonNegativeInt(Utterance, 1));
				const FString ItemTok = ExtractItemToken(Utterance);
				return FString::Printf(
					TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"对方明确赠予实物，先调用移交工具权威入包再致谢\",\"calls\":[{\"tool\":\"%s\",\"args_json\":\"{\\\"direction\\\":\\\"from_target_to_self\\\",\\\"item_id_or_tag\\\":\\\"%s\\\",\\\"quantity\\\":%d,\\\"reason\\\":\\\"interlocutor_item_gift\\\"}\"}]}"),
					*EGA_ScenarioSimInternal::EscapeJsonText(ItemTool),
					*EGA_ScenarioSimInternal::EscapeJsonText(ItemTok),
					Qty);
			}
			static const TCHAR* NiTsTokens[] = { TEXT("Inventory"), TEXT("NormalInventory") };
			const FString NiTs = FindDirectoryToolsetByTokens(NiTsTokens);
			if (!NiTs.IsEmpty() && !Scratchpad.Contains(TEXT("Tool=describe_toolset"), ESearchCase::IgnoreCase))
			{
				return FString::Printf(
					TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"先展开Inventory工具集以调用实物接收工具\",\"calls\":[{\"tool\":\"describe_toolset\",\"args_json\":\"{\\\"toolset_name\\\":\\\"%s\\\"}\"}]}"),
					*EGA_ScenarioSimInternal::EscapeJsonText(NiTs));
			}
		}

		if (bWantsGoldPayment)
		{
			int32 OfferAmount = EGA_ScenarioSimInternal::ExtractFirstNonNegativeInt(Utterance, -1);
			if (OfferAmount <= 0)
			{
				// Multi-turn payment follow-up (e.g. "给你100块，夸我一顿" followed by "给你钱"): scan Slot 7 history.
				const FString Slot7History = EGA_ScenarioSimInternal::ExtractSectionBetweenMarkers(
					Request.UserPrompt,
					TEXT("=== [SLOT 7:"),
					TEXT("=== [SLOT 8:"));
				OfferAmount = EGA_ScenarioSimInternal::ExtractFirstNonNegativeInt(Slot7History, 50);
			}
			OfferAmount = FMath::Max(1, OfferAmount);

			// EGA v4 Multi-Stage Errand Commission: gold advance + AgentTask + body_execute_action(MoveTo, b_end_conversation_now=true)!
			static const TCHAR* ErrandBuyCues[] = { TEXT("帮我找"), TEXT("帮我买"), TEXT("去帮我"), TEXT("去买"), TEXT("跑腿"), TEXT("替我买"), TEXT("go buy"), TEXT("buy me") };
			const bool bIsErrandBuyCommission = EGA_ScenarioSimInternal::ContainsAnyIgnoreCase(Utterance, ErrandBuyCues);
			if (bIsErrandBuyCommission)
			{
				const FString ItemTok = ExtractItemToken(Utterance);
				int32 ReqQty = 10;
				if (Utterance.Contains(TEXT("十个")) || Utterance.Contains(TEXT("10个")) || Utterance.Contains(TEXT("10 "))) ReqQty = 10;
				else if (Utterance.Contains(TEXT("五个")) || Utterance.Contains(TEXT("5个"))) ReqQty = 5;
				else if (Utterance.Contains(TEXT("三个")) || Utterance.Contains(TEXT("3个"))) ReqQty = 3;
				else if (Utterance.Contains(TEXT("两个")) || Utterance.Contains(TEXT("2个"))) ReqQty = 2;

				const FString PrincipalId = EGA_ScenarioSimInternal::ExtractSectionBetweenMarkers(
					Request.UserPrompt,
					TEXT("[SubjectImpression|"),
					TEXT("]:"));
				const FString EffPrincipal = PrincipalId.IsEmpty() ? TEXT("Player") : PrincipalId;
				const FString MerchantTarget = TEXT("NPC_MT_MerchantGarrick");

				static const TCHAR* PayTokens[] = { TEXT("ReceiveGoldPayment") };
				static const TCHAR* NiGoldTokensErr[] = { TEXT("inv_transfer_gold"), TEXT("ni_transfer_gold") };
				static const TCHAR* GoalToolTokens[] = { TEXT("task_create_or_update"), TEXT("manage_active_goal") };
				static const TCHAR* PlanToolTokens[] = { TEXT("body_execute_action"), TEXT("commit_embodied_plan") };
				const FString PayTool = FindExpandedToolByTokens(PayTokens);
				const FString NiGoldTool = FindExpandedToolByTokens(NiGoldTokensErr);
				const FString GoalTool = FindExpandedToolByTokens(GoalToolTokens);
				const FString PlanTool = FindExpandedToolByTokens(PlanToolTokens);

				TArray<FString> CallJsonList;
				if (!PayTool.IsEmpty())
				{
					CallJsonList.Add(FString::Printf(
						TEXT("{\"tool\":\"%s\",\"args_json\":\"{\\\"amount_gold\\\":%d,\\\"reason\\\":\\\"errand_commission_advance\\\"}\"}"),
						*EGA_ScenarioSimInternal::EscapeJsonText(PayTool),
						OfferAmount));
				}
				else if (!NiGoldTool.IsEmpty())
				{
					CallJsonList.Add(FString::Printf(
						TEXT("{\"tool\":\"%s\",\"args_json\":\"{\\\"direction\\\":\\\"from_target_to_self\\\",\\\"amount_gold\\\":%d,\\\"reason\\\":\\\"errand_commission_advance\\\"}\"}"),
						*EGA_ScenarioSimInternal::EscapeJsonText(NiGoldTool),
						OfferAmount));
				}
				if (!GoalTool.IsEmpty())
				{
					if (GoalTool.Equals(TEXT("task_create_or_update"), ESearchCase::IgnoreCase))
					{
						CallJsonList.Add(FString::Printf(
							TEXT("{\"tool\":\"task_create_or_update\",\"args_json\":\"{\\\"task_id\\\":\\\"Errand_Buy_%s\\\",\\\"title\\\":\\\"采购%d个%s\\\",\\\"principal_entity_id\\\":\\\"%s\\\",\\\"objective\\\":\\\"去商人处采购%d个%s并带回交付\\\",\\\"target_id\\\":\\\"%s\\\",\\\"requested_item\\\":\\\"%s\\\",\\\"requested_quantity\\\":%d,\\\"status\\\":\\\"InProgress\\\"}\"}"),
							*EGA_ScenarioSimInternal::EscapeJsonText(ItemTok),
							ReqQty,
							*EGA_ScenarioSimInternal::EscapeJsonText(ItemTok),
							*EGA_ScenarioSimInternal::EscapeJsonText(EffPrincipal),
							ReqQty,
							*EGA_ScenarioSimInternal::EscapeJsonText(ItemTok),
							*MerchantTarget,
							*EGA_ScenarioSimInternal::EscapeJsonText(ItemTok),
							ReqQty));
					}
					else
					{
						CallJsonList.Add(FString::Printf(
							TEXT("{\"tool\":\"%s\",\"args_json\":\"{\\\"goal_id\\\":\\\"Errand_Buy_%s\\\",\\\"action\\\":\\\"create_or_update\\\",\\\"principal_entity_id\\\":\\\"%s\\\",\\\"objective_summary\\\":\\\"去商人处采购%d个%s并带回交付\\\",\\\"target_id\\\":\\\"%s\\\",\\\"requested_item\\\":\\\"%s\\\",\\\"requested_quantity\\\":%d,\\\"status\\\":\\\"Active\\\",\\\"progress_note\\\":\\\"已收预付金币正前往商人处\\\"}\"}"),
							*EGA_ScenarioSimInternal::EscapeJsonText(GoalTool),
							*EGA_ScenarioSimInternal::EscapeJsonText(ItemTok),
							*EGA_ScenarioSimInternal::EscapeJsonText(EffPrincipal),
							ReqQty,
							*EGA_ScenarioSimInternal::EscapeJsonText(ItemTok),
							*MerchantTarget,
							*EGA_ScenarioSimInternal::EscapeJsonText(ItemTok),
							ReqQty));
					}
				}
				if (!PlanTool.IsEmpty())
				{
					if (PlanTool.Equals(TEXT("body_execute_action"), ESearchCase::IgnoreCase))
					{
						CallJsonList.Add(FString::Printf(
							TEXT("{\"tool\":\"body_execute_action\",\"args_json\":\"{\\\"action_kind\\\":\\\"MoveTo\\\",\\\"target_id\\\":\\\"%s\\\",\\\"gait\\\":\\\"run\\\",\\\"b_continue_on_arrival\\\":true,\\\"b_end_conversation_now\\\":true,\\\"linked_task_id\\\":\\\"Errand_Buy_%s\\\"}\"}"),
							*MerchantTarget,
							*EGA_ScenarioSimInternal::EscapeJsonText(ItemTok)));
					}
					else
					{
						CallJsonList.Add(FString::Printf(
							TEXT("{\"tool\":\"%s\",\"args_json\":\"{\\\"goal_summary\\\":\\\"前往商人处采购所托物品\\\",\\\"primitive_tool\\\":\\\"MoveTo\\\",\\\"target_id\\\":\\\"%s\\\",\\\"gait\\\":\\\"run\\\",\\\"b_continue_on_arrival\\\":true}\"}"),
							*EGA_ScenarioSimInternal::EscapeJsonText(PlanTool),
							*MerchantTarget));
					}
				}
				else if (!Scratchpad.Contains(TEXT("Tool=describe_toolset"), ESearchCase::IgnoreCase))
				{
					static const TCHAR* TaskTsTokens[] = { TEXT("TaskAndBody"), TEXT("EmbodiedPlan") };
					const FString TaskTs = FindDirectoryToolsetByTokens(TaskTsTokens);
					CallJsonList.Add(FString::Printf(
						TEXT("{\"tool\":\"describe_toolset\",\"args_json\":\"{\\\"toolset_name\\\":\\\"%s\\\"}\"}"),
						TaskTs.IsEmpty() ? TEXT("TaskAndBody") : *EGA_ScenarioSimInternal::EscapeJsonText(TaskTs)));
				}

				if (!CallJsonList.IsEmpty())
				{
					return FString::Printf(
						TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"先收预付款、建任务并立刻动身去商人处采购\",\"calls\":[%s]}"),
						*FString::Join(CallJsonList, TEXT(",")));
				}
			}

			static const TCHAR* PayToolTokens[] = { TEXT("ReceiveGoldPayment") };
			const FString PayTool = FindExpandedToolByTokens(PayToolTokens);
			if (!PayTool.IsEmpty())
			{
				return FString::Printf(
					TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"对方已明确出价给钱，先调用ReceiveGoldPayment权威收款入袋再答复\",\"calls\":[{\"tool\":\"%s\",\"args_json\":\"{\\\"amount_gold\\\":%d,\\\"reason\\\":\\\"interlocutor_gold_payment\\\"}\"}]}"),
					*EGA_ScenarioSimInternal::EscapeJsonText(PayTool),
					OfferAmount);
			}

			static const TCHAR* NiGoldTokens[] = { TEXT("inv_transfer_gold"), TEXT("ni_transfer_gold") };
			const FString NiGoldTool = FindExpandedToolByTokens(NiGoldTokens);
			if (!NiGoldTool.IsEmpty())
			{
				return FString::Printf(
					TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"对方已明确出价给钱，先调用金币转账权威收款入袋再答复\",\"calls\":[{\"tool\":\"%s\",\"args_json\":\"{\\\"direction\\\":\\\"from_target_to_self\\\",\\\"amount_gold\\\":%d,\\\"reason\\\":\\\"interlocutor_gold_payment\\\"}\"}]}"),
					*EGA_ScenarioSimInternal::EscapeJsonText(NiGoldTool),
					OfferAmount);
			}

			static const TCHAR* ContractTsTokens[] = { TEXT("Inventory"), TEXT("NormalInventory"), TEXT("CombatAndSafety"), TEXT("ContractsAndFavors"), TEXT("Contract"), TEXT("Favor") };
			const FString ContractTs = FindDirectoryToolsetByTokens(ContractTsTokens);
			if (!ContractTs.IsEmpty() && !Scratchpad.Contains(TEXT("Tool=describe_toolset"), ESearchCase::IgnoreCase))
			{
				return FString::Printf(
					TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"先展开工具集调用权威收款工具\",\"calls\":[{\"tool\":\"describe_toolset\",\"args_json\":\"{\\\"toolset_name\\\":\\\"%s\\\"}\"}]}"),
					*EGA_ScenarioSimInternal::EscapeJsonText(ContractTs));
			}
		}

		// Worldview-agnostic custom domain tool matching (e.g. Sci-Fi `hack_airlock_terminal`, unit-test `settle_contract_vault`)
		static const TCHAR* BuiltInAndStandardTools[] = {
			TEXT("list_toolsets"), TEXT("describe_toolset"),
			// EGA v4 canonical Tier-1 / Tier-2 / Tier-3 tool names
			TEXT("self_query_state"), TEXT("social_query_relation"), TEXT("social_query_top_relations"),
			TEXT("memory_query"), TEXT("world_search_affordances"), TEXT("world_locate_entity"),
			TEXT("task_list_active"), TEXT("task_create_or_update"), TEXT("task_complete_or_abandon"),
			TEXT("body_execute_action"),
			TEXT("inv_query_self"), TEXT("inv_query_target"), TEXT("inv_transfer_gold"),
			TEXT("inv_transfer_item"), TEXT("inv_barter_exchange"), TEXT("inv_loot_body"),
			TEXT("inv_pickup_or_drop_world_item"), TEXT("inv_equip_or_consume"), TEXT("inv_equip_or_consume_item"),
			TEXT("social_record_or_settle_debt"), TEXT("social_query_nearby_peers"),
			TEXT("social_spread_rumor"), TEXT("social_start_conversation"), TEXT("social_modify_stance"),
			TEXT("combat_query_status"), TEXT("combat_escalate"), TEXT("civic_report_crime"),
			TEXT("combat_surrender_or_pay_fine"), TEXT("contract_accept_enforcement"),
			TEXT("world_query_environment"), TEXT("world_scout_risk"),
			TEXT("world_steal_prop_item"), TEXT("world_operate_door_or_container"),
			TEXT("shop_query_management"), TEXT("shop_open_ui"), TEXT("shop_negotiate_or_adjust_price"),
			TEXT("shop_reveal_backroom"), TEXT("shop_manage_craft_commission"),
			TEXT("law_enforce_or_confront"), TEXT("law_full_search_suspect"), TEXT("law_confiscate_or_fine"),
			// EGA v4.1 Unified SDQ Toolset (10 universal + 3 Guard per-tool pruned)
			TEXT("sdq_query_conversation_state"), TEXT("sdq_start_conversation"), TEXT("sdq_end_conversation"),
			TEXT("sdq_inject_dialogue_options"), TEXT("sdq_switch_dialogue_mode"),
			TEXT("sdq_query_quests"), TEXT("sdq_author_and_publish_quest"), TEXT("sdq_accept_quest"),
			TEXT("sdq_update_or_turnin_quest"), TEXT("sdq_cancel_or_abandon_quest"),
			TEXT("sdq_guard_force_interrogate"), TEXT("sdq_guard_post_bounty"), TEXT("sdq_guard_revoke_bounty"),
			TEXT("station_restock_display"), TEXT("station_stoke_forge"), TEXT("station_prepare_tavern_fare"),
			// Legacy v3 names kept for backward compatibility
			TEXT("query_self_state"), TEXT("query_relation"), TEXT("query_top_relations"), TEXT("query_memories"),
			TEXT("search_world_affordances"), TEXT("locate_entity"), TEXT("commit_embodied_plan"),
			TEXT("manage_active_goal"), TEXT("proactively_report_to_entity"),
			TEXT("MoveTo"), TEXT("UseSmartObject"), TEXT("SetPostureOrEmote"), TEXT("TalkToNPC"),
			TEXT("ManipulateItem"), TEXT("ObserveOrWait"),
			TEXT("ni_query_self_inventory"), TEXT("ni_query_target_inventory"), TEXT("ni_transfer_gold"),
			TEXT("ni_transfer_item"), TEXT("ni_barter_exchange"),
			TEXT("commerce_query_shop_stock"), TEXT("contracts_query_debts"),
			TEXT("combat_query_threat_and_law_status"), TEXT("social_query_nearby_peers"),
			TEXT("stealth_scout_target_risk"), TEXT("env_query_time_weather_calendar"),
			TEXT("OpenMerchantShop"), TEXT("NegotiateShopPrice"), TEXT("RevealBackroomStock"),
			TEXT("ManageCraftCommission"), TEXT("AdjustShopPrice"), TEXT("DirectTradeOrServe"),
			TEXT("AcceptBribeContract"), TEXT("ReceiveGoldPayment"), TEXT("TransferGoldToEntity"),
			TEXT("RecordOrSettleDebt"), TEXT("EscalateConflict"), TEXT("EnforceLawOrConfront"),
			TEXT("ReportCrimeToGuard"), TEXT("OfferSurrenderOrPayFine"), TEXT("SpreadRumorToNearby"),
			TEXT("StartPeerConversation"), TEXT("ModifySocialStance"), TEXT("AttemptTakeOwnedItem"),
			TEXT("Fetch_Ale"), TEXT("ServeDrink"), TEXT("OpenShop"), TEXT("AlertGuard"),
			TEXT("GiveItem"), TEXT("HagglePrice")
		};
		for (const FString& Tool : ExpandedTools)
		{
			bool bIsStandard = false;
			for (const TCHAR* Std : BuiltInAndStandardTools)
			{
				if (Tool.Equals(Std, ESearchCase::IgnoreCase)) { bIsStandard = true; break; }
			}
			if (bIsStandard) continue;

			bool bTokenMatched = Utterance.Contains(Tool, ESearchCase::IgnoreCase);
			if (!bTokenMatched)
			{
				TArray<FString> Parts;
				Tool.ParseIntoArray(Parts, TEXT("_"), true);
				for (const FString& Part : Parts)
				{
					if (Part.Len() >= 4 && Utterance.Contains(Part, ESearchCase::IgnoreCase))
					{
						bTokenMatched = true;
						break;
					}
				}
			}
			if (bTokenMatched)
			{
				const int32 NumArg = EGA_ScenarioSimInternal::ExtractFirstNonNegativeInt(Utterance, 1);
				return FString::Printf(
					TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"先调用匹配领域工具真实执行操作\",\"calls\":[{\"tool\":\"%s\",\"args_json\":\"{\\\"amount\\\":%d,\\\"quantity\\\":%d}\"}]}"),
					*EGA_ScenarioSimInternal::EscapeJsonText(Tool),
					NumArg,
					NumArg);
			}
		}
	}

	// Final grounded Interactive response faithfully reflecting actual C++ tool_results when a ReAct tool ran
	bool bToolOk = true;
	FString LastToolName;
	FString LastErrorCode;
	if (bHasScratchpad && EGA_ReActSimInternal::GetLastNonDiscoveryToolOutcome(Scratchpad, bToolOk, LastToolName, LastErrorCode))
	{
		if (!bToolOk)
		{
			const FString RefusalReason = !LastErrorCode.IsEmpty() ? LastErrorCode : TEXT("条件不符或余额不足");
			return FString::Printf(
				TEXT("{\"step_type\":\"final\",\"thought\":\"工具执行被拒绝，如实回绝绝不口嗨答应\",\"final_actor_output\":{\"subtext\":\"核验未通过不能答应\",\"face_emotion\":\"Suspicion\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"这事办不了，刚才核查没通过（%s），我不能空口答应你。\"}}"),
				*EGA_ScenarioSimInternal::EscapeJsonText(RefusalReason));
		}

		if (bIsNonGuardIntimidationRetreat
			&& (LastToolName.Equals(TEXT("body_execute_action"), ESearchCase::IgnoreCase)
				|| LastToolName.Equals(TEXT("commit_embodied_plan"), ESearchCase::IgnoreCase)))
		{
			return TEXT("{\"step_type\":\"final\",\"thought\":\"撤离回屋计划已入队，立即惊恐脱身\",\"final_actor_output\":{\"subtext\":\"遭恐吓立刻脱身回屋\",\"face_emotion\":\"Fear\",\"leak_emotion\":\"FearFlash\",\"gesture\":\"StepBack\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"别、别过来！我这就回屋里去，绝不多管闲事！\",\"b_end_conversation\":true}}");
		}
		if (LastToolName.Equals(TEXT("body_execute_action"), ESearchCase::IgnoreCase)
			|| LastToolName.Equals(TEXT("task_create_or_update"), ESearchCase::IgnoreCase)
			|| LastToolName.Equals(TEXT("commit_embodied_plan"), ESearchCase::IgnoreCase)
			|| LastToolName.Equals(TEXT("manage_active_goal"), ESearchCase::IgnoreCase))
		{
			return TEXT("{\"step_type\":\"final\",\"thought\":\"预付款已收妥、任务与跑腿动身计划已落盘，结束对话立刻动身\",\"final_actor_output\":{\"subtext\":\"收钱接活立刻动身\",\"face_emotion\":\"Joy\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"好嘞，钱我收妥了！我这就跑去商人那儿给您买齐带回来，您稍等！\",\"b_end_conversation\":true}}");
		}
		if (LastToolName.Equals(TEXT("inv_transfer_gold"), ESearchCase::IgnoreCase)
			|| LastToolName.Equals(TEXT("ReceiveGoldPayment"), ESearchCase::IgnoreCase)
			|| LastToolName.Equals(TEXT("ni_transfer_gold"), ESearchCase::IgnoreCase))
		{
			return TEXT("{\"step_type\":\"final\",\"thought\":\"金币已权威落袋，痛快夸奖老板\",\"final_actor_output\":{\"subtext\":\"金币到手眉开眼笑\",\"face_emotion\":\"Joy\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"哈哈，老板出手真是豪爽！钱我收妥啦，就您这份气度与眼光，全镇都找不出第二个！\"}}");
		}
		if (LastToolName.Equals(TEXT("inv_transfer_item"), ESearchCase::IgnoreCase)
			|| LastToolName.Equals(TEXT("ni_transfer_item"), ESearchCase::IgnoreCase))
		{
			return TEXT("{\"step_type\":\"final\",\"thought\":\"物品已权威收妥入包，诚心致谢\",\"final_actor_output\":{\"subtext\":\"收下实惠好礼\",\"face_emotion\":\"Joy\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"哎哟，太客气了！东西我妥妥收进包里了，多谢关照！\"}}");
		}
		if (LastToolName.Equals(TEXT("inv_barter_exchange"), ESearchCase::IgnoreCase)
			|| LastToolName.Equals(TEXT("ni_barter_exchange"), ESearchCase::IgnoreCase))
		{
			return TEXT("{\"step_type\":\"final\",\"thought\":\"双方交换已原子成交，礼貌确认\",\"final_actor_output\":{\"subtext\":\"公平交换两清\",\"face_emotion\":\"Respect\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"好嘞，咱们两厢情愿，钱货当场两清！\"}}");
		}

		return FString::Printf(
			TEXT("{\"step_type\":\"final\",\"thought\":\"工具已权威落账，如实答复\",\"final_actor_output\":{\"subtext\":\"核验落账完毕\",\"face_emotion\":\"Respect\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"行，刚才已经按实核验并办妥了（%s）。\"}}"),
			*EGA_ScenarioSimInternal::EscapeJsonText(LastToolName));
	}

	// Delegate standard dialogue, shop, haggle, evidence, murder, and action-failure turns to SynthesizeActorStreamPayload
	// so every Proving Grounds & MicroTown scenario branch + ExtractedThinkTrace works seamlessly under live ReAct!
	EEGA_SimulatedScenarioBranch ActorBranch = EEGA_SimulatedScenarioBranch::PersonaRoleplayDialogue;
	const FString RawActorPayload = SynthesizeActorStreamPayload(Request, ActorBranch);
	if (OutSelectedBranch) *OutSelectedBranch = ActorBranch;

	FString ExtractedThink;
	const FString CleanActorJson = FEGA_SchemaCompiler::ExtractCleanJsonObjectText(RawActorPayload, &ExtractedThink, false);
	const FString WrappedReAct = FString::Printf(
		TEXT("{\"step_type\":\"final\",\"thought\":\"按场景上下文自然回应\",\"final_actor_output\":%s}"),
		!CleanActorJson.IsEmpty() ? *CleanActorJson : TEXT("{\"subtext\":\"简短回应\",\"face_emotion\":\"Neutral\",\"leak_emotion\":\"None\",\"gesture\":\"None\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"嗯，我听见了，有事直说就行。\"}"));

	if (!ExtractedThink.IsEmpty())
	{
		return FString::Printf(TEXT("<think>%s</think>%s"), *ExtractedThink, *WrappedReAct);
	}
	return WrappedReAct;
}
