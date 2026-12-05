// Copyright Cooker Project. All Rights Reserved.

#include "Solvers/EGA_PromptAssembler.h"

#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_LorebookDataAsset.h"
#include "Math/UnrealMathUtility.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_SchemaCompiler.h"
#include "Types/EGA_OutputContracts.h"

namespace EGA_PromptAssemblerInternal
{
	static void StripDelimitedSpanCaseInsensitive(FString& InOutText, const FString& OpenTag, const FString& CloseTag)
	{
		if (InOutText.IsEmpty()) return;

		int32 GuardIterations = 0;
		while (GuardIterations++ < 32)
		{
			const int32 OpenIdx = InOutText.Find(OpenTag, ESearchCase::IgnoreCase, ESearchDir::FromStart);
			if (OpenIdx == INDEX_NONE) break;

			const int32 SearchFrom = OpenIdx + OpenTag.Len();
			const int32 CloseIdx = InOutText.Find(CloseTag, ESearchCase::IgnoreCase, ESearchDir::FromStart, SearchFrom);
			if (CloseIdx == INDEX_NONE)
			{
				InOutText.LeftInline(OpenIdx, EAllowShrinking::No);
				break;
			}

			const int32 RemoveCount = (CloseIdx + CloseTag.Len()) - OpenIdx;
			InOutText.RemoveAt(OpenIdx, RemoveCount, EAllowShrinking::No);
		}
	}

	static FString FormatSortedTagList(const FGameplayTagContainer& Container)
	{
		TArray<FString> TagNames;
		for (const FGameplayTag& Tag : Container)
		{
			if (Tag.IsValid())
			{
				TagNames.Add(Tag.ToString());
			}
		}
		TagNames.Sort();
		return TagNames.Num() > 0 ? FString::Join(TagNames, TEXT(", ")) : TEXT("None");
	}

	static FGameplayTagContainer ResolveEffectiveKnowledgeTags(const FEGA_PromptAssemblyContext& Context)
	{
		FGameplayTagContainer EffectiveTags = Context.AuthorizedKnowledgeTags;
		if (IsValid(Context.CharacterCard))
		{
			EffectiveTags.AppendTags(Context.CharacterCard->KnowledgePermissionTags);
		}
		return EffectiveTags;
	}

	static FString ResolvePersonaDisplayName(const UEGA_CharacterCardDataAsset* Card)
	{
		if (!IsValid(Card)) return TEXT("NPC");
		if (!Card->DisplayName.IsEmpty()) return Card->DisplayName.ToString();
		if (!Card->NpcId.IsNone()) return Card->NpcId.ToString();
		return TEXT("NPC");
	}

	static FString UnwrapSandwichPayloadForKeywordScan(const FString& PotentiallyWrappedInput)
	{
		if (PotentiallyWrappedInput.IsEmpty()) return FString();

		const int32 BracketQuote = PotentiallyWrappedInput.Find(TEXT("]: \""), ESearchCase::CaseSensitive);
		const int32 ColonQuote = (BracketQuote == INDEX_NONE)
			? PotentiallyWrappedInput.Find(TEXT("\": \""), ESearchCase::CaseSensitive)
			: INDEX_NONE;
		const int32 ContentStart = (BracketQuote != INDEX_NONE)
			? (BracketQuote + 4)
			: ((ColonQuote != INDEX_NONE) ? (ColonQuote + 4) : INDEX_NONE);
		if (ContentStart != INDEX_NONE && ContentStart <= PotentiallyWrappedInput.Len())
		{
			int32 ClosingMarker = PotentiallyWrappedInput.Find(TEXT("\" [EndUtterance"), ESearchCase::CaseSensitive, ESearchDir::FromStart, ContentStart);
			if (ClosingMarker == INDEX_NONE)
			{
				ClosingMarker = PotentiallyWrappedInput.Find(TEXT("\" ["), ESearchCase::CaseSensitive, ESearchDir::FromStart, ContentStart);
			}
			if (ClosingMarker != INDEX_NONE && ClosingMarker >= ContentStart)
			{
				return PotentiallyWrappedInput.Mid(ContentStart, ClosingMarker - ContentStart);
			}
		}
		return PotentiallyWrappedInput;
	}

	static FString CompactParamTypeAlias(const FString& RawType)
	{
		if (RawType.IsEmpty() || RawType.Equals(TEXT("string"), ESearchCase::IgnoreCase)) return TEXT("str");
		if (RawType.Equals(TEXT("integer"), ESearchCase::IgnoreCase)) return TEXT("int");
		if (RawType.Equals(TEXT("number"), ESearchCase::IgnoreCase)) return TEXT("num");
		if (RawType.Equals(TEXT("boolean"), ESearchCase::IgnoreCase)) return TEXT("bool");
		return RawType;
	}

	static FString FormatSingleToolSignatureLine(const FEGA_MCPToolSignature& Sig)
	{
		TArray<FString> ParamTokens;
		ParamTokens.Reserve(Sig.Parameters.Num());
		for (const FEGA_MCPToolParamDescriptor& Param : Sig.Parameters)
		{
			const FString TypeStr = CompactParamTypeAlias(Param.ParamType);
			const FString CleanParamDesc = Param.Description.TrimStartAndEnd();
			if (!CleanParamDesc.IsEmpty())
			{
				ParamTokens.Add(FString::Printf(
					TEXT("%s:%s%s(%s)"),
					*Param.ParamName,
					*TypeStr,
					Param.bRequired ? TEXT("*") : TEXT("?"),
					*CleanParamDesc));
			}
			else
			{
				ParamTokens.Add(FString::Printf(
					TEXT("%s:%s%s"),
					*Param.ParamName,
					*TypeStr,
					Param.bRequired ? TEXT("*") : TEXT("?")));
			}
		}

		const FString FullDesc = Sig.Description.TrimStartAndEnd();
		return FString::Printf(
			TEXT("- Tool `%s`(%s): %s"),
			*Sig.ToolName,
			*FString::Join(ParamTokens, TEXT(", ")),
			*FullDesc);
	}
}

FEGA_DialogueTurnRecord FEGA_DialogueTurnRecord::MakeSanitizedCopy() const
{
	FEGA_DialogueTurnRecord Copy = *this;
	Copy.VisibleSpeech = FEGA_PromptAssembler::StripThinkAndHiddenTraces(VisibleSpeech);
	return Copy;
}

bool FEGA_DepthZeroImperative::HasAnyImperative() const
{
	if (!ActionFailureTagOrReason.IsEmpty()) return true;
	if (RepeatState == EEGA_InputSanitizeVerdict::RepeatWarning1 || RepeatState == EEGA_InputSanitizeVerdict::RepeatIrritated2) return true;
	if (bEpistemicLieDetected) return true;
	if (!SovereigntyRejectionNote.IsEmpty()) return true;
	if (!CustomImperativeText.IsEmpty()) return true;
	return false;
}

FString FEGA_PromptAssembler::StripThinkAndHiddenTraces(const FString& RawText)
{
	if (RawText.IsEmpty()) return FString();

	FString Cleaned = RawText;
	EGA_PromptAssemblerInternal::StripDelimitedSpanCaseInsensitive(Cleaned, TEXT("<think>"), TEXT("</think>"));
	EGA_PromptAssemblerInternal::StripDelimitedSpanCaseInsensitive(Cleaned, TEXT("<subtext>"), TEXT("</subtext>"));
	EGA_PromptAssemblerInternal::StripDelimitedSpanCaseInsensitive(Cleaned, TEXT("[Subtext:"), TEXT("]"));
	EGA_PromptAssemblerInternal::StripDelimitedSpanCaseInsensitive(Cleaned, TEXT("[潜台词:"), TEXT("]"));
	Cleaned.ReplaceInline(TEXT("</think>"), TEXT(""), ESearchCase::IgnoreCase);
	Cleaned.ReplaceInline(TEXT("</subtext>"), TEXT(""), ESearchCase::IgnoreCase);
	Cleaned.TrimStartAndEndInline();
	return Cleaned;
}

FString FEGA_PromptAssembler::SanitizeSpokenSpeech(const FString& RawSpeech, int32 MaxSoftChars)
{
	FString Cleaned = StripThinkAndHiddenTraces(RawSpeech);
	if (Cleaned.IsEmpty()) return FString();

	EGA_PromptAssemblerInternal::StripDelimitedSpanCaseInsensitive(Cleaned, TEXT("[Action:"), TEXT("]"));
	EGA_PromptAssemblerInternal::StripDelimitedSpanCaseInsensitive(Cleaned, TEXT("[动作:"), TEXT("]"));
	EGA_PromptAssemblerInternal::StripDelimitedSpanCaseInsensitive(Cleaned, TEXT("[旁白:"), TEXT("]"));

	// Strip inline markdown stage directions like `*叹了口气*` or `*nods*` without touching normal speech.
	int32 AsteriskGuard = 0;
	while (AsteriskGuard++ < 16)
	{
		const int32 OpenStar = Cleaned.Find(TEXT("*"), ESearchCase::CaseSensitive, ESearchDir::FromStart);
		if (OpenStar == INDEX_NONE) break;
		const int32 CloseStar = Cleaned.Find(TEXT("*"), ESearchCase::CaseSensitive, ESearchDir::FromStart, OpenStar + 1);
		if (CloseStar == INDEX_NONE) break;
		const int32 SpanLen = CloseStar - OpenStar + 1;
		if (SpanLen > 2 && SpanLen <= 36)
		{
			Cleaned.RemoveAt(OpenStar, SpanLen, EAllowShrinking::No);
		}
		else
		{
			break;
		}
	}

	Cleaned.ReplaceInline(TEXT("\r\n"), TEXT(" "), ESearchCase::CaseSensitive);
	Cleaned.ReplaceInline(TEXT("\n"), TEXT(" "), ESearchCase::CaseSensitive);
	Cleaned.ReplaceInline(TEXT("\r"), TEXT(" "), ESearchCase::CaseSensitive);
	while (Cleaned.Contains(TEXT("  "), ESearchCase::CaseSensitive))
	{
		Cleaned.ReplaceInline(TEXT("  "), TEXT(" "), ESearchCase::CaseSensitive);
	}
	Cleaned.TrimStartAndEndInline();

	if (MaxSoftChars > 0 && Cleaned.Len() > MaxSoftChars)
	{
		const int32 MinBoundaryIdx = FMath::Max(8, MaxSoftChars / 2);
		const int32 ScanEnd = FMath::Min(Cleaned.Len() - 1, MaxSoftChars + 24);
		int32 BestEndIdx = INDEX_NONE;
		for (int32 Idx = ScanEnd; Idx >= MinBoundaryIdx; --Idx)
		{
			const TCHAR Ch = Cleaned[Idx];
			if (Ch == TEXT('。') || Ch == TEXT('！') || Ch == TEXT('？') || Ch == TEXT('!') || Ch == TEXT('?') || Ch == TEXT('.'))
			{
				BestEndIdx = Idx + 1;
				break;
			}
		}
		if (BestEndIdx != INDEX_NONE)
		{
			Cleaned.LeftInline(BestEndIdx, EAllowShrinking::No);
			Cleaned.TrimStartAndEndInline();
		}
		else if (Cleaned.Len() > MaxSoftChars + 30)
		{
			Cleaned.LeftInline(MaxSoftChars + 28, EAllowShrinking::No);
			Cleaned.TrimStartAndEndInline();
			Cleaned += TEXT("……");
		}
	}

	return Cleaned;
}

FString FEGA_PromptAssembler::FormatEpistemicProvenanceBadge(EEGA_EpistemicSourceType SourceType)
{
	switch (SourceType)
	{
	case EEGA_EpistemicSourceType::FirstHandWitnessed:
		return TEXT("[亲眼目击 1.0]");
	case EEGA_EpistemicSourceType::CorpseOrSceneDiscovered:
		return TEXT("[发现现场 0.85]");
	case EEGA_EpistemicSourceType::TrustedOfficialReport:
		return TEXT("[官方通报 0.75]");
	case EEGA_EpistemicSourceType::SecondHandGossip:
		return TEXT("[道听途说 0.5]");
	case EEGA_EpistemicSourceType::UnverifiedPlayerClaim:
		return TEXT("[嫌犯辩解 0.2]");
	default:
		return TEXT("[未知来源 0.2]");
	}
}

FEGA_AssembledPromptBundle FEGA_PromptAssembler::AssembleActorDialoguePrompt(const FEGA_PromptAssemblyContext& Context)
{
	return AssembleActorDialoguePrompt(Context, UEGA_DeveloperSettings::GetActiveConfig());
}

FEGA_AssembledPromptBundle FEGA_PromptAssembler::AssembleActorDialoguePrompt(
	const FEGA_PromptAssemblyContext& Context,
	const FEGA_FeatureConfig& Config)
{
	FEGA_AssembledPromptBundle Bundle;

	// Zero-Fake-Switch #1: Master engine switch or Tier 0 pure StateTree mode -> 0ms bypass
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine || Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree)
	{
		Bundle.bBypassedByDisabledEngine = true;
		return Bundle;
	}

	const bool bHasToolsetManifest = !Context.ToolsetManifestSection.IsEmpty();

	// ============================================================================================
	// STATIC KV-CACHE PREFIX (SLOTS 1 - 3): Byte-identical across turns within a dialogue session!
	// ============================================================================================
	TArray<FString> StaticSlots;
	StaticSlots.Reserve(3);

	// --- Slot 1: System Framing + Tier-Adaptive Preset + Output Contract ---
	{
		TArray<FString> Slot1Lines;
		Slot1Lines.Add(TEXT("=== [SLOT 1: SYSTEM_RULES_AND_OUTPUT_CONTRACT] ==="));

		// Zero-Fake-Switch #2: Fictional Roleplay Framing disclaimer (prevents false-positive safety blocks on fantasy combat/bounties)
		if (Config.CloudEndpoint.bEnableFictionalRoleplayFraming)
		{
			Slot1Lines.Add(TEXT("[Fiction]: 虚构扮演，保角色视角，不说教。"));
		}

		if (Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier3_CloudEndpoint)
		{
			Slot1Lines.Add(TEXT("[Preset: Tier3]: 性格鲜明、潜台词反差，严守局部认知。"));
		}
		else
		{
			Slot1Lines.Add(TEXT("[Preset: CompactLocal]: 紧凑输出，守事实溯源与工具约束。"));
		}

		Slot1Lines.Add(TEXT("[Epistemic Grounding 严禁无据脑补]: 仅依据记忆与当前感知发言；二手传闻不可冒充亲眼所见；未知事实不得编造。"));
		Slot1Lines.Add(TEXT("[Speech]: <think><=60字；口语1~2句(<=55字；线索/交易<=80字)，禁旁白。"));

		const FString FaceEmotionLiterals = FString::Join(FEGA_SchemaCompiler::ExtractEnumNames(StaticEnum<EEGA_FaceEmotion>()), TEXT("|"));
		const FString LeakEmotionLiterals = FString::Join(FEGA_SchemaCompiler::ExtractEnumNames(StaticEnum<EEGA_MicroLeakEmotion>()), TEXT("|"));
		const FString GestureLiterals = FString::Join(FEGA_SchemaCompiler::ExtractEnumNames(StaticEnum<EEGA_GestureIntent>()), TEXT("|"));
		if (!bHasToolsetManifest)
		{
			Slot1Lines.Add(TEXT("[JSON顺序]: 1.subtext(<=15字)->2.face_emotion->3.leak_emotion->4.gesture->5.mcp_tool_call->6.speech。"));
		}
		Slot1Lines.Add(FString::Printf(TEXT("- face_emotion: %s"), *FaceEmotionLiterals));
		Slot1Lines.Add(FString::Printf(TEXT("- leak_emotion: %s"), *LeakEmotionLiterals));
		Slot1Lines.Add(FString::Printf(TEXT("- gesture: %s"), *GestureLiterals));
		if (!bHasToolsetManifest)
		{
			Slot1Lines.Add(TEXT("- mcp_tool_call: {\"tool_name\":str(\"none\"),\"target_id\":str,\"quantity\":int,\"unit_price_ratio\":float,\"payload_json\":str}"));
		}
		Slot1Lines.Add(TEXT("- [Truth]: 先查后写，以[SLOT 4/6]为准，禁虚报。"));
		Slot1Lines.Add(TEXT("- 可选: b_end_conversation(bool); suggested_options(<=2条<=16字)。"));
		StaticSlots.Add(FString::Join(Slot1Lines, TEXT("\n")));
	}

	// --- Slot 2: Character Card (4-Layer Dynamic or Layer-1 Static Base via Zero-Fake-Switch) ---
	{
		TArray<FString> Slot2Lines;
		Slot2Lines.Add(TEXT("=== [SLOT 2: CHARACTER_CARD] ==="));
		if (IsValid(Context.CharacterCard))
		{
			// Zero-Fake-Switch #3: bEnableDynamicCharacterCard (when false, injects ONLY Layer 1 static CorePersona)
			const FGameplayTagContainer EffectiveStateTags = Config.HarnessAndLorebook.bEnableDynamicCharacterCard
				? Context.ActiveNPCStateTags
				: FGameplayTagContainer();
			const FGameplayTagContainer EffectiveWorldTags = Config.HarnessAndLorebook.bEnableDynamicCharacterCard
				? Context.ActiveWorldTags
				: FGameplayTagContainer();

			const FString CardPrompt = Context.CharacterCard->AssembleCharacterPrompt(EffectiveStateTags, EffectiveWorldTags);
			if (!CardPrompt.IsEmpty())
			{
				Slot2Lines.Add(CardPrompt);
			}
		}
		else
		{
			Slot2Lines.Add(TEXT("[NPC]: Unnamed Commoner"));
		}
		StaticSlots.Add(FString::Join(Slot2Lines, TEXT("\n")));
	}

	// --- Slot 3: Static Blue-Light Authorized Lorebook Base (Zero keyword dependency -> 100% turn-invariant!) ---
	const FGameplayTagContainer EffectiveKnowledgeTags = EGA_PromptAssemblerInternal::ResolveEffectiveKnowledgeTags(Context);
	TSet<FName> InjectedStaticLoreIds;
	{
		TArray<FString> Slot3Lines;
		Slot3Lines.Add(TEXT("=== [SLOT 3: STATIC_AUTHORIZED_LOREBOOK] ==="));

		// Zero-Fake-Switch #4: bEnablePermissionMaskedLorebook
		if (Config.HarnessAndLorebook.bEnablePermissionMaskedLorebook && IsValid(Context.Lorebook))
		{
			const TArray<FEGA_LorebookEntry> BlueLightEntries = Context.Lorebook->QueryAuthorizedEntries(
				TEXT(""),
				Context.CurrentLocationTag,
				EffectiveKnowledgeTags,
				4);

			for (const FEGA_LorebookEntry& Entry : BlueLightEntries)
			{
				if (!Entry.bAlwaysActiveBlueLight) continue;
				Slot3Lines.Add(FString::Printf(TEXT("- [Lore|%s]: %s"), *Entry.EntryId.ToString(), *Entry.ContentSnippet));
				if (!Entry.EntryId.IsNone())
				{
					InjectedStaticLoreIds.Add(Entry.EntryId);
				}
				++Bundle.StaticLoreEntryCount;
			}
		}

		if (Bundle.StaticLoreEntryCount == 0)
		{
			Slot3Lines.Add(TEXT("- (No static regional lore active)"));
		}
		StaticSlots.Add(FString::Join(Slot3Lines, TEXT("\n")));
	}

	Bundle.StaticCachePrefix = FString::Join(StaticSlots, TEXT("\n\n"));

	// ============================================================================================
	// DYNAMIC TURN SUFFIX (SLOTS 4 - 8): Per-turn progressive disclosure, memory, sensory & @Depth 0
	// ============================================================================================
	TArray<FString> DynamicSlots;
	DynamicSlots.Reserve(5);

	// Pre-sanitize and FIFO-trim sliding history to last N turns (`MaxSlidingContextTurns`, default 4)
	const int32 MaxTurns = FMath::Clamp(Config.HarnessAndLorebook.MaxSlidingContextTurns, 1, 16);
	TArray<FEGA_DialogueTurnRecord> SanitizedSlidingWindow;
	{
		TArray<FEGA_DialogueTurnRecord> CleanedCandidates;
		CleanedCandidates.Reserve(Context.SlidingHistory.Num());
		for (const FEGA_DialogueTurnRecord& RawTurn : Context.SlidingHistory)
		{
			FEGA_DialogueTurnRecord CleanTurn = RawTurn.MakeSanitizedCopy();
			if (CleanTurn.VisibleSpeech.IsEmpty() && !CleanTurn.GestureOrActionTag.IsValid()) continue;
			CleanedCandidates.Add(MoveTemp(CleanTurn));
		}

		const int32 StartIdx = FMath::Max(0, CleanedCandidates.Num() - MaxTurns);
		for (int32 Index = StartIdx; Index < CleanedCandidates.Num(); ++Index)
		{
			SanitizedSlidingWindow.Add(MoveTemp(CleanedCandidates[Index]));
		}
		Bundle.RetainedSlidingTurnCount = SanitizedSlidingWindow.Num();
	}

	const FString CleanedRawPlayerSpeech = StripThinkAndHiddenTraces(Context.SanitizedSandwichPlayerInput);

	// --- Slot 4: Dynamic Keyword-Matched Lorebook + Progressive Mounted Skills (<=200 SOP, <=8 MCP Tools) ---
	{
		TArray<FString> Slot4Lines;
		Slot4Lines.Add(TEXT("=== [SLOT 4: DYNAMIC_LORE_AND_MOUNTED_SKILLS] ==="));

		// Dynamic Green-Light keyword Lorebook scan across recent 2 turns + current player utterance (respecting RequiredKnowledgeTags!)
		if (Config.HarnessAndLorebook.bEnablePermissionMaskedLorebook && IsValid(Context.Lorebook))
		{
			TArray<FString> KeywordScanSegments;
			const int32 RecentScanStart = FMath::Max(0, SanitizedSlidingWindow.Num() - 2);
			for (int32 Index = RecentScanStart; Index < SanitizedSlidingWindow.Num(); ++Index)
			{
				KeywordScanSegments.Add(SanitizedSlidingWindow[Index].VisibleSpeech);
			}
			const FString UnwrappedPlayerText = EGA_PromptAssemblerInternal::UnwrapSandwichPayloadForKeywordScan(CleanedRawPlayerSpeech);
			if (!UnwrappedPlayerText.IsEmpty())
			{
				KeywordScanSegments.Add(UnwrappedPlayerText);
			}

			const FString CombinedDialogueScan = FString::Join(KeywordScanSegments, TEXT(" "));
			if (!CombinedDialogueScan.IsEmpty())
			{
				const TArray<FEGA_LorebookEntry> MatchedEntries = Context.Lorebook->QueryAuthorizedEntries(
					CombinedDialogueScan,
					Context.CurrentLocationTag,
					EffectiveKnowledgeTags,
					6);

				for (const FEGA_LorebookEntry& Entry : MatchedEntries)
				{
					if (Entry.bAlwaysActiveBlueLight) continue;
					if (!Entry.EntryId.IsNone() && InjectedStaticLoreIds.Contains(Entry.EntryId)) continue;
					Slot4Lines.Add(FString::Printf(TEXT("[KeywordLore|%s]: %s"), *Entry.EntryId.ToString(), *Entry.ContentSnippet));
					++Bundle.DynamicLoreEntryCount;
				}
			}
		}

		// Progressive Toolset Manifest (EGA v3 ToolsetRegistry two-level disclosure) + Legacy Mounted Skills
		if (bHasToolsetManifest)
		{
			Slot4Lines.Add(Context.ToolsetManifestSection);
		}

		// Zero-Fake-Switch #5: bEnableProgressiveSkillMounting + MaxActiveMCPTools (<= 8 hard cap!)
		if (Config.HarnessAndLorebook.bEnableProgressiveSkillMounting && Context.MountedSkills.Num() > 0)
		{
			const int32 EffectiveMaxTools = FMath::Clamp(
				Config.HarnessAndLorebook.MaxActiveMCPTools,
				0,
				HardMaxActiveMCPTools);

			TSet<FString> SeenToolNamesLower;
			for (const UEGA_SkillDataAsset* Skill : Context.MountedSkills)
			{
				if (!IsValid(Skill)) continue;

				// When ToolsetManifestSection is active (ReAct mode), it already provides the curated
				// ToolsetDirectory + ActiveTools manifest — never duplicate legacy [Skill|...] blocks in Slot 4!
				const bool bAlreadyInManifest = bHasToolsetManifest;

				if (!bAlreadyInManifest)
				{
					const FString ClampedSOP = Skill->SOPInstruction.Len() > UEGA_SkillDataAsset::MaxSOPInstructionChars
						? Skill->SOPInstruction.Left(UEGA_SkillDataAsset::MaxSOPInstructionChars)
						: Skill->SOPInstruction;
					const FString SkillLabel = Skill->SkillTag.IsValid() ? Skill->SkillTag.ToString() : Skill->GetName();
					Slot4Lines.Add(FString::Printf(TEXT("[Skill|%s]: %s"), *SkillLabel, *ClampedSOP));
				}

				for (const FEGA_MCPToolSignature& Sig : Skill->ToolSignatures)
				{
					if (Bundle.ActiveToolSignatures.Num() >= EffectiveMaxTools) break;
					if (Sig.ToolName.IsEmpty()) continue;

					const FString LowerTool = Sig.ToolName.ToLower();
					if (SeenToolNamesLower.Contains(LowerTool)) continue;

					SeenToolNamesLower.Add(LowerTool);
					Bundle.ActiveToolSignatures.Add(Sig);
					if (!bAlreadyInManifest)
					{
						Slot4Lines.Add(EGA_PromptAssemblerInternal::FormatSingleToolSignatureLine(Sig));
					}
				}
			}
		}
		else if (!bHasToolsetManifest)
		{
			Slot4Lines.Add(TEXT("[MountedSkills]: None (tool_name=\"none\")"));
		}

		DynamicSlots.Add(FString::Join(Slot4Lines, TEXT("\n")));
	}

	// --- Slot 5: Episodic Memories (with Epistemic Provenance Badges) + Subject Impression + Region Epithet ---
	{
		TArray<FString> Slot5Lines;
		Slot5Lines.Add(TEXT("=== [SLOT 5: EPISODIC_MEMORY_AND_SUBJECT_IMPRESSION] ==="));

		if (Config.MemoryAndGossip.bEnableSQLiteWorkingMemory)
		{
			const int32 ConfigMaxEpisodicSlots = FMath::Clamp(Config.MemoryAndGossip.MaxEpisodicSlotsPerNPC, 1, 5);
			// In ReAct mode, SelfAndSocial.query_memories exposes the full episodic archive on demand; keep Slot 5 focused on top 3.
			const int32 MaxEpisodicSlots = bHasToolsetManifest ? FMath::Min(ConfigMaxEpisodicSlots, 3) : ConfigMaxEpisodicSlots;
			TArray<const FEGA_EpisodicMemorySlot*> RankedSlots;
			RankedSlots.Reserve(Context.EpisodicSlots.Num());
			for (const FEGA_EpisodicMemorySlot& Slot : Context.EpisodicSlots)
			{
				if (!Slot.IsEmptySlot()) RankedSlots.Add(&Slot);
			}
			if (RankedSlots.Num() > MaxEpisodicSlots)
			{
				const float LockThreshold = Config.MemoryAndGossip.PermanentLockImportance;
				RankedSlots.StableSort([LockThreshold](const FEGA_EpisodicMemorySlot& A, const FEGA_EpisodicMemorySlot& B)
				{
					const bool bLockA = A.IsEffectivelyLocked(LockThreshold);
					const bool bLockB = B.IsEffectivelyLocked(LockThreshold);
					if (bLockA != bLockB) return bLockA;
					const bool bWitnessA = (A.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed);
					const bool bWitnessB = (B.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed);
					if (bWitnessA != bWitnessB) return bWitnessA;
					const float ScoreA = A.CurrentRetentionScore + A.SourceCredibilityWeight * 30.0f;
					const float ScoreB = B.CurrentRetentionScore + B.SourceCredibilityWeight * 30.0f;
					return ScoreA > ScoreB;
				});
			}

			int32 EmittedMemoryCount = 0;
			for (const FEGA_EpisodicMemorySlot* SlotPtr : RankedSlots)
			{
				if (EmittedMemoryCount >= MaxEpisodicSlots) break;
				const FEGA_EpisodicMemorySlot& Slot = *SlotPtr;

				const FString Badge = FormatEpistemicProvenanceBadge(Slot.SourceType);
				const FString LockTag = Slot.IsEffectivelyLocked(Config.MemoryAndGossip.PermanentLockImportance)
					? TEXT("[永久核心锁]")
					: TEXT("");
				const FString CulpritLabel = Slot.SubjectKey.IsNone() ? TEXT("未知") : Slot.SubjectKey.ToString();
				const FString HearsayNote = (Slot.SourceType == EEGA_EpistemicSourceType::SecondHandGossip)
					? FString::Printf(
						TEXT("|转述=%s"),
						Slot.SourceNPCId.IsNone() ? TEXT("坊间") : *Slot.SourceNPCId.ToString())
					: FString();
				const FString HearsayBiasTag = (Slot.HearsayHopCount > 0 && !Slot.RumorDistortionTag.IsNone())
					? FString::Printf(TEXT("[Hop=%d,%s]"), Slot.HearsayHopCount, *Slot.RumorDistortionTag.ToString())
					: FString();

				Slot5Lines.Add(FString::Printf(
					TEXT("- #%d %s%s (Subject=%s|R=%.0f%s)%s: %s"),
					Slot.SlotIndex,
					*Badge,
					*LockTag,
					*CulpritLabel,
					Slot.CurrentRetentionScore,
					*HearsayNote,
					*HearsayBiasTag,
					*Slot.SummaryText));
				++EmittedMemoryCount;
			}

			if (EmittedMemoryCount == 0)
			{
				Slot5Lines.Add(TEXT("- [EpisodicMemories]: 暂无重大事件记忆（你此刻从未目击或听说任何凶案、盗窃或暴力事件；严禁无中生有指控眼前人或脑补命案）"));
			}

			if (Context.ActiveTasksSummary.IsEmpty() && !Context.ActiveGoalsSummary.IsEmpty())
			{
				Slot5Lines.Add(FString::Printf(TEXT("[ActiveGoals]:\n%s"), *Context.ActiveGoalsSummary));
			}

			if (!Context.ActiveCommitmentsSummary.IsEmpty())
			{
				Slot5Lines.Add(FString::Printf(TEXT("[ActiveCommitments]: %s"), *Context.ActiveCommitmentsSummary));
			}

			FEGA_NPCSubjectRelationRow ClampedRelation = Context.SubjectRelation;
			ClampedRelation.SanitizeInPlace();
			const FString ImpressionText = ClampedRelation.ImpressionSummary80.IsEmpty()
				? TEXT("初次接触或尚无特殊定性印象")
				: ClampedRelation.ImpressionSummary80;
			if (bHasToolsetManifest)
			{
				Slot5Lines.Add(FString::Printf(
					TEXT("[SubjectImpression|%s]: \"%s\" (F=%.0f,R=%.0f,D=%.0f)"),
					*ClampedRelation.SubjectKey.ToString(),
					*ImpressionText,
					ClampedRelation.FearScore,
					ClampedRelation.RespectScore,
					ClampedRelation.DisgustScore));
			}
			else
			{
				Slot5Lines.Add(FString::Printf(
					TEXT("[SubjectImpression|%s]: \"%s\" (Fear=%.0f, Respect=%.0f, Disgust=%.0f)"),
					*ClampedRelation.SubjectKey.ToString(),
					*ImpressionText,
					ClampedRelation.FearScore,
					ClampedRelation.RespectScore,
					ClampedRelation.DisgustScore));
			}

			if (!Context.RegionEpithet.EpithetTitle.IsEmpty())
			{
				Slot5Lines.Add(FString::Printf(
					TEXT("[RegionEpithet|%s]: 外号\"%s\" (Reputation=%.1f, Appearance=%s)"),
					*Context.RegionEpithet.RegionTag.ToString(),
					*Context.RegionEpithet.EpithetTitle,
					Context.RegionEpithet.ReputationScore,
					*EGA_PromptAssemblerInternal::FormatSortedTagList(Context.RegionEpithet.AssociatedAppearanceTags)));
			}
		}
		else
		{
			Slot5Lines.Add(TEXT("- [WorkingMemoryDisabled]: 会话工作记忆已关闭"));
		}

		if (!Context.SocialGraphSummary.IsEmpty())
		{
			FString EffectiveSocialSummary = Context.SocialGraphSummary;
			if (bHasToolsetManifest)
			{
				// In ReAct mode, query_top_relations exposes full top edges on demand; keep direct Target edge inline.
				const int32 TopIdx = EffectiveSocialSummary.Find(TEXT(" | Top=["), ESearchCase::IgnoreCase);
				if (TopIdx != INDEX_NONE) EffectiveSocialSummary.LeftInline(TopIdx, EAllowShrinking::No);
			}
			Slot5Lines.Add(FString::Printf(TEXT("[SocialGraph]: %s"), *EffectiveSocialSummary));
		}

		DynamicSlots.Add(FString::Join(Slot5Lines, TEXT("\n")));
	}

	// --- Slot 6: Symbolic Surroundings (TimeWeather, PhysicalEventAtoms, PlayerAppearanceTags, HeldEvidence) ---
	{
		TArray<FString> Slot6Lines;
		Slot6Lines.Add(TEXT("=== [SLOT 6: SYMBOLIC_SURROUNDINGS] ==="));

		if (!Context.ActiveTasksSummary.IsEmpty())
		{
			Slot6Lines.Add(FString::Printf(TEXT("[ActiveTasks]:\n%s"), *Context.ActiveTasksSummary));
		}

		// EGA v5: Bounded `[ObservedWorld]` + `[PendingProposals]` combined <= 280c (omitted completely when empty;
		// on Step 2+ with live `[ReActToolResults]`, omit redundant `[ObservedWorld]` to protect <= 6,500c wire budget!).
		const bool bHasScratchpad = !Context.ReActScratchpadSection.IsEmpty();
		const bool bEmitObserved = !bHasScratchpad && !Context.ObservedWorldSummary.IsEmpty();
		if (bEmitObserved || !Context.PendingProposalsSummary.IsEmpty())
		{
			const int32 MaxCombinedChars = bHasScratchpad ? 120 : 280;
			int32 RemainingBudget = MaxCombinedChars;
			if (!Context.PendingProposalsSummary.IsEmpty() && RemainingBudget > 16)
			{
				FString PropLine = Context.PendingProposalsSummary.TrimStartAndEnd();
				if (PropLine.Len() > RemainingBudget) PropLine = PropLine.Left(RemainingBudget - 3) + TEXT("...");
				Slot6Lines.Add(FString::Printf(TEXT("[PendingProposals]: %s"), *PropLine));
				RemainingBudget = FMath::Max(0, RemainingBudget - PropLine.Len());
			}
			if (bEmitObserved && RemainingBudget > 16)
			{
				FString ObsLine = Context.ObservedWorldSummary.TrimStartAndEnd();
				if (ObsLine.Len() > RemainingBudget) ObsLine = ObsLine.Left(RemainingBudget - 3) + TEXT("...");
				Slot6Lines.Add(FString::Printf(TEXT("[ObservedWorld]: %s"), *ObsLine));
			}
		}

		const FString WeatherStr = Context.TimeWeatherSnapshot.IsEmpty() ? TEXT("Unspecified") : Context.TimeWeatherSnapshot;
		const FString LocationStr = Context.CurrentLocationTag.IsValid() ? Context.CurrentLocationTag.ToString() : TEXT("Unspecified");
		Slot6Lines.Add(FString::Printf(TEXT("[TimeWeather & Location]: %s | Location=%s"), *WeatherStr, *LocationStr));
		if (!Context.PlayerAppearanceTags.IsEmpty())
		{
			Slot6Lines.Add(FString::Printf(
				TEXT("[InterlocutorAppearance]: %s"),
				*EGA_PromptAssemblerInternal::FormatSortedTagList(Context.PlayerAppearanceTags)));
		}
		else
		{
			Slot6Lines.Add(TEXT("[InterlocutorAppearance]: Normal"));
		}

		if (!Context.HeldEvidenceDescription.IsEmpty())
		{
			Slot6Lines.Add(FString::Printf(TEXT("[HeldPhysicalEvidence 呈堂证物 0.85+]: %s"), *Context.HeldEvidenceDescription));
		}

		TArray<FString> SelfEmbodiedLines;
		TArray<FString> SovereigntyLines;
		TArray<FString> AffordanceLines;
		for (const FString& RawLine : Context.NearbyAffordanceSummaries)
		{
			FString Line = RawLine.TrimStartAndEnd();
			while (Line.StartsWith(TEXT("- "))) Line = Line.Mid(2).TrimStart();
			if (Line.IsEmpty()) continue;

			if (Line.StartsWith(TEXT("[SELF_EMBODIED_STATE"), ESearchCase::IgnoreCase)
				|| Line.Contains(TEXT("[SELF_EMBODIED_STATE]"), ESearchCase::IgnoreCase)
				|| Line.Contains(TEXT("SimGAS"), ESearchCase::IgnoreCase))
			{
				SelfEmbodiedLines.Add(Line);
			}
			else if (Line.StartsWith(TEXT("[Shop"), ESearchCase::IgnoreCase)
				|| Line.StartsWith(TEXT("[Backroom"), ESearchCase::IgnoreCase)
				|| Line.StartsWith(TEXT("[Negotiation"), ESearchCase::IgnoreCase)
				|| Line.StartsWith(TEXT("[Morality"), ESearchCase::IgnoreCase)
				|| Line.StartsWith(TEXT("[Craft"), ESearchCase::IgnoreCase)
				|| Line.StartsWith(TEXT("[MissingStockAudit"), ESearchCase::IgnoreCase))
			{
				SovereigntyLines.Add(Line);
			}
			else
			{
				AffordanceLines.Add(Line);
			}
		}

		// When [SELF_EMBODIED_STATE] is already injected, it includes posture/vitals/daily phase; skip duplicate summaries to save tokens.
		if (SelfEmbodiedLines.IsEmpty())
		{
			if (!Context.CurrentPostureSummary.IsEmpty())
			{
				Slot6Lines.Add(FString::Printf(TEXT("[CurrentBodyPosture 当前姿态]: %s"), *Context.CurrentPostureSummary));
			}
			if (!Context.DailyRhythmAndNeedsSummary.IsEmpty())
			{
				Slot6Lines.Add(FString::Printf(TEXT("[DailyRhythm & VitalState]: %s"), *Context.DailyRhythmAndNeedsSummary));
			}
		}

		if (SelfEmbodiedLines.Num() > 0)
		{
			Slot6Lines.Add(TEXT("[SELF_EMBODIED_STATE]:"));
			for (const FString& SelfLine : SelfEmbodiedLines)
			{
				FString CleanSelfLine = SelfLine;
				if (CleanSelfLine.StartsWith(TEXT("[SELF_EMBODIED_STATE]:"), ESearchCase::IgnoreCase))
				{
					CleanSelfLine = CleanSelfLine.Mid(22).TrimStart();
				}
				else if (CleanSelfLine.StartsWith(TEXT("[SELF_EMBODIED_STATE]"), ESearchCase::IgnoreCase))
				{
					CleanSelfLine = CleanSelfLine.Mid(21).TrimStart();
				}
				if (!CleanSelfLine.IsEmpty()) Slot6Lines.Add(FString::Printf(TEXT("- %s"), *CleanSelfLine));
			}
		}
		if (SovereigntyLines.Num() > 0)
		{
			Slot6Lines.Add(TEXT("[SovereigntyState]:"));
			for (const FString& SovLine : SovereigntyLines)
			{
				Slot6Lines.Add(FString::Printf(TEXT("- %s"), *SovLine));
			}
		}
		if (AffordanceLines.Num() > 0)
		{
			Slot6Lines.Add(TEXT("[NearbySmartObjects 附近可交互物]:"));
			const int32 MaxAffordances = bHasToolsetManifest ? FMath::Min(AffordanceLines.Num(), 2) : AffordanceLines.Num();
			for (int32 AffIdx = 0; AffIdx < MaxAffordances; ++AffIdx)
			{
				Slot6Lines.Add(FString::Printf(TEXT("- %s"), *AffordanceLines[AffIdx]));
			}
		}

		if (Config.SensoryAndAntiAbuse.bEnableSymbolicPerception && Context.RecentPerceptionAtoms.Num() > 0)
		{
			const int32 MaxAtoms = bHasToolsetManifest ? 1 : 4;
			const int32 StartAtomIdx = FMath::Max(0, Context.RecentPerceptionAtoms.Num() - MaxAtoms);
			for (int32 AtomIdx = StartAtomIdx; AtomIdx < Context.RecentPerceptionAtoms.Num(); ++AtomIdx)
			{
				FString CompactAtom = Context.RecentPerceptionAtoms[AtomIdx].FormatAtomCompact();
				CompactAtom.ReplaceInline(TEXT("(None)"), TEXT(""), ESearchCase::CaseSensitive);
				if (bHasToolsetManifest)
				{
					Slot6Lines.Add(FString::Printf(TEXT("- Atom: %s"), *CompactAtom));
				}
				else
				{
					Slot6Lines.Add(FString::Printf(TEXT("- PerceptionAtom: %s"), *CompactAtom));
				}
			}
		}

		DynamicSlots.Add(FString::Join(Slot6Lines, TEXT("\n")));
	}

	// --- Slot 7: Sliding N-Turn Dialogue History (Context Isolation Wall enforced!) ---
	{
		TArray<FString> Slot7Lines;
		const int32 EffectiveSlot7MaxTurns = bHasToolsetManifest ? FMath::Min(MaxTurns, 3) : MaxTurns;
		Slot7Lines.Add(FString::Printf(TEXT("=== [SLOT 7: SLIDING_DIALOGUE_HISTORY (Max=%d)] ==="), EffectiveSlot7MaxTurns));

		if (SanitizedSlidingWindow.Num() == 0)
		{
			Slot7Lines.Add(TEXT("- (Dialogue just started)"));
		}
		else
		{
			const int32 Slot7StartIdx = FMath::Max(0, SanitizedSlidingWindow.Num() - EffectiveSlot7MaxTurns);
			for (int32 TurnIdx = Slot7StartIdx; TurnIdx < SanitizedSlidingWindow.Num(); ++TurnIdx)
			{
				const FEGA_DialogueTurnRecord& Turn = SanitizedSlidingWindow[TurnIdx];
				const FString SpeakerLabel = Turn.SpeakerId.IsNone() ? TEXT("Unknown") : Turn.SpeakerId.ToString();
				if (Turn.GestureOrActionTag.IsValid())
				{
					Slot7Lines.Add(FString::Printf(
						TEXT("[Turn#%d %s (%s)]: %s"),
						Turn.TurnIndex,
						*SpeakerLabel,
						*Turn.GestureOrActionTag.ToString(),
						*Turn.VisibleSpeech));
				}
				else if (Turn.VisibleSpeech.StartsWith(TEXT("[")))
				{
					// Already carries explicit `[Player]: "..." -> [NPC]: "..."` speaker labels; avoid repeating NPCId twice.
					Slot7Lines.Add(FString::Printf(
						TEXT("[T#%d]: %s"),
						Turn.TurnIndex,
						*Turn.VisibleSpeech));
				}
				else
				{
					Slot7Lines.Add(FString::Printf(
						TEXT("[Turn#%d %s]: %s"),
						Turn.TurnIndex,
						*SpeakerLabel,
						*Turn.VisibleSpeech));
				}
			}
		}

		DynamicSlots.Add(FString::Join(Slot7Lines, TEXT("\n")));
	}

	// --- Slot 8: Sandwich-Wrapped Player Speech + @Depth 0 Immediate C++ Imperatives (Right Before Generation!) ---
	{
		TArray<FString> Slot8Lines;
		Slot8Lines.Add(TEXT("=== [SLOT 8: PLAYER_UTTERANCE_AND_DEPTH_0_IMPERATIVES] ==="));

		const FString PersonaName = EGA_PromptAssemblerInternal::ResolvePersonaDisplayName(Context.CharacterCard);
		if (!CleanedRawPlayerSpeech.IsEmpty())
		{
			const bool bAlreadySandwichWrapped =
				CleanedRawPlayerSpeech.Contains(TEXT("[InterlocutorUtterance]:"), ESearchCase::CaseSensitive)
				|| CleanedRawPlayerSpeech.Contains(TEXT("[EndUtterance"), ESearchCase::CaseSensitive);
			const FString FinalSandwichInput = bAlreadySandwichWrapped
				? CleanedRawPlayerSpeech
				: FEGA_InputSanitizer::WrapSandwichBoundary(CleanedRawPlayerSpeech, PersonaName);
			Slot8Lines.Add(FinalSandwichInput);
		}

		if (!Context.ReActScratchpadSection.IsEmpty())
		{
			Slot8Lines.Add(TEXT("[ReActToolResults]:"));
			Slot8Lines.Add(Context.ReActScratchpadSection);
		}

		if (Context.DepthZero.HasAnyImperative() || !Context.BusyBrushOffDirective.IsEmpty())
		{
			Slot8Lines.Add(TEXT("[AUTHOR'S NOTE @Depth 0 — IMMEDIATE IMPERATIVES]:"));

			if (!Context.DepthZero.ActionFailureTagOrReason.IsEmpty())
			{
				Slot8Lines.Add(FString::Printf(
					TEXT("  * [@Depth 0 ActionFailure]: %s —— 物理动作受阻失败，须当场自然圆场，严禁假装已完成！"),
					*Context.DepthZero.ActionFailureTagOrReason));
			}

			if (Context.DepthZero.RepeatState == EEGA_InputSanitizeVerdict::RepeatWarning1)
			{
				Slot8Lines.Add(TEXT("  * [@Depth 0 RepeatWarning1]: [玩家刚问过同样问题(重复1次)，表现出轻微困惑并简短重申，切勿机械复读上一轮原话]"));
			}
			else if (Context.DepthZero.RepeatState == EEGA_InputSanitizeVerdict::RepeatIrritated2)
			{
				Slot8Lines.Add(TEXT("  * [@Depth 0 RepeatIrritated2]: [玩家故意反复纠缠同一问题(重复2次)！耐心彻底耗尽，语气转为明显恼火与训斥！]"));
			}

			if (Context.DepthZero.bEpistemicLieDetected)
			{
				Slot8Lines.Add(TEXT("  * [@Depth 0 EpistemicLieDetected]: [玩家辩解与你亲眼目击(1.0)或铁证记忆直接冲突！你已识破其在当面撒谎抵赖，严禁动摇既有事实认知！]"));
			}

			if (!Context.DepthZero.SovereigntyRejectionNote.IsEmpty())
			{
				Slot8Lines.Add(FString::Printf(
					TEXT("  * [@Depth 0 SovereigntyRejection]: %s —— 引擎权限网关已拦截越权交易/物品请求，严禁口头答应非法条件！"),
					*Context.DepthZero.SovereigntyRejectionNote));
			}

			if (!Context.DepthZero.CustomImperativeText.IsEmpty())
			{
				Slot8Lines.Add(FString::Printf(TEXT("  * [@Depth 0 Directive]: %s"), *Context.DepthZero.CustomImperativeText));
			}

			if (!Context.BusyBrushOffDirective.IsEmpty())
			{
				Slot8Lines.Add(FString::Printf(TEXT("  * [@Depth 0 BusyBrushOff]: %s"), *Context.BusyBrushOffDirective));
			}
		}

		DynamicSlots.Add(FString::Join(Slot8Lines, TEXT("\n")));
	}

	Bundle.DynamicTurnSuffix = FString::Join(DynamicSlots, TEXT("\n\n"));
	Bundle.FullSystemPrompt = Bundle.StaticCachePrefix;
	Bundle.FullUserPrompt = Bundle.DynamicTurnSuffix;
	return Bundle;
}

FEGA_AssembledPromptBundle FEGA_PromptAssembler::AssembleMemoryConsolidationPrompt(const FEGA_MemoryConsolidationPromptContext& Context)
{
	return AssembleMemoryConsolidationPrompt(Context, UEGA_DeveloperSettings::GetActiveConfig());
}

FEGA_AssembledPromptBundle FEGA_PromptAssembler::AssembleMemoryConsolidationPrompt(
	const FEGA_MemoryConsolidationPromptContext& Context,
	const FEGA_FeatureConfig& Config)
{
	FEGA_AssembledPromptBundle Bundle;

	const bool bFeatureAllowed = Config.CoreAndTier.bEnableEmergentAgentEngine
		&& Config.CoreAndTier.ActiveTier != EEGA_HardwareTier::Tier0_PureStateTree
		&& Config.MemoryAndGossip.bEnableSQLiteWorkingMemory
		&& (Context.bIsSleepRumination
			? Config.MemoryAndGossip.bEnableSleepRumination
			: Config.MemoryAndGossip.bEnableLazyMemoryConsolidation);

	if (!bFeatureAllowed)
	{
		Bundle.bBypassedByDisabledEngine = true;
		return Bundle;
	}

	const FString SchemaJson = FEGA_SchemaCompiler::CompileJsonSchema(
		FEGA_MemoryConsolidationOutput::StaticStruct(),
		TEXT("EGA_MemoryConsolidationOutput"));

	const FString OperationLiterals = FString::Join(FEGA_SchemaCompiler::ExtractEnumNames(StaticEnum<EEGA_MemoryOperation>()), TEXT(" | "));

	TArray<FString> SystemLines;
	SystemLines.Add(TEXT("=== [HIPPOCAMPUS MEMORY CONSOLIDATION ENGINE (Temp=0.1)] ==="));
	SystemLines.Add(TEXT("你是 NPC 幕后海马体认知消化器（LoRA_Input_Memory）。请客观审视现有 8 个记忆槽位、待消化冲突收件箱（Pending_Inbox）与刚结束离场的对话历史（Recent Interaction Turns），输出严格符合 FEGA_MemoryConsolidationOutput 的 JSON："));
	SystemLines.Add(FString::Printf(TEXT("- 合法槽位操作枚举 (operation 仅限以下精确值): %s。"), *OperationLiterals));
	SystemLines.Add(TEXT("- 溯源防洗脑铁律：[亲眼目击 1.0] > [发现现场 0.85] > [官方通报 0.75] > [道听途说 0.5] > [嫌犯辩解 0.2]。严禁用低权重辩解覆盖亲眼目击事实（违者必须输出 Operation=LieDetected）！"));
	SystemLines.Add(TEXT("- 事件槽摘要与重要度（episodic_summary60 / EpisodicSummary60 <= 60 字，episodic_importance / EpisodicImportance [0..100]）：当执行 Operation=Add 或 Operation=Overwrite 时，必须在 episodic_summary60 中输出 <= 60 字的第一人称完整事件合并叙事，并在 episodic_importance 中给出 [0..100] 事件重要度评分。"));
	SystemLines.Add(TEXT("- 拼图补全升级：若某槽位仅见尸体凶手未知(0.85)，而收件箱传来目击者转述真凶身份，则输出 Operation=Overwrite 并指定对应 TargetSlotIndex [0..7]，在 episodic_summary60 中将发现尸体事实与听闻真凶传闻合并为 <=60 字完整叙事。"));
	SystemLines.Add(TEXT("- 对话离场消化（Pending_Inbox 为空且提供 Recent Interaction Turns）：根据刚结束的当面对话刷新对 Subject 的印象与情绪；若对话中发生争吵辱骂、威胁、重要承诺或关键线索，输出 Operation=Add（或 Overwrite 对应槽位）并填写 <=60 字 episodic_summary60 与 episodic_importance；若仅为平淡寒暄，输出 Operation=Ignore 并仅刷新印象。"));
	SystemLines.Add(TEXT("- 总体印象重写：rewritten_impression80 (RewrittenImpression80) 严格控制在 80 字以内，并同步刷新 fear_score / respect_score / disgust_score [0..100]。"));
	SystemLines.Add(TEXT("- 速度约束：严禁输出冗长思考过程，请直接高效返回严格符合下方 Schema 的 JSON 对象。"));
	SystemLines.Add(FString::Printf(TEXT("[Output JSON Schema]:\n%s"), *SchemaJson));
	Bundle.StaticCachePrefix = FString::Join(SystemLines, TEXT("\n"));

	TArray<FString> UserLines;
	const FString ResolvedNPC = !Context.NPCId.IsNone()
		? Context.NPCId.ToString()
		: EGA_PromptAssemblerInternal::ResolvePersonaDisplayName(Context.CharacterCard);
	UserLines.Add(FString::Printf(
		TEXT("[ConsolidationTarget]: NPC=%s | Subject=%s | Day=%d | SleepRumination=%s"),
		*ResolvedNPC,
		*Context.SubjectKey.ToString(),
		Context.CurrentDayIndex,
		Context.bIsSleepRumination ? TEXT("true") : TEXT("false")));

	if (IsValid(Context.CharacterCard))
	{
		UserLines.Add(Context.CharacterCard->AssembleCharacterPrompt(FGameplayTagContainer(), FGameplayTagContainer()));
	}

	UserLines.Add(TEXT("[Existing 8 Episodic Slots]:"));
	for (const FEGA_EpisodicMemorySlot& Slot : Context.ExistingEpisodicSlots)
	{
		if (Slot.IsEmptySlot()) continue;
		UserLines.Add(FString::Printf(
			TEXT("  - Slot#%d %s%s Event=%s Subject=%s: %s"),
			Slot.SlotIndex,
			*FormatEpistemicProvenanceBadge(Slot.SourceType),
			Slot.bPermanentLocked ? TEXT("[LOCKED]") : TEXT(""),
			*Slot.EventId,
			*Slot.SubjectKey.ToString(),
			*Slot.SummaryText));
	}

	FEGA_NPCSubjectRelationRow RelationCopy = Context.CurrentSubjectRelation;
	RelationCopy.SanitizeInPlace();
	UserLines.Add(FString::Printf(
		TEXT("[CurrentSubjectImpression]: \"%s\" (Fear=%.0f, Respect=%.0f, Disgust=%.0f)"),
		*RelationCopy.ImpressionSummary80,
		RelationCopy.FearScore,
		RelationCopy.RespectScore,
		RelationCopy.DisgustScore));

	UserLines.Add(TEXT("[Pending_Inbox Staged Rumors]:"));
	if (Context.PendingInboxEntries.Num() == 0)
	{
		UserLines.Add(TEXT("  - (Empty)"));
	}
	else
	{
		for (const FEGA_PendingInboxEntry& Entry : Context.PendingInboxEntries)
		{
			UserLines.Add(FString::Printf(
				TEXT("  - From=%s %s Event=%s ClaimedSubject=%s Conflict=%s: %s"),
				*Entry.SenderNPCId.ToString(),
				*FormatEpistemicProvenanceBadge(Entry.SourceType),
				*Entry.EventId,
				*Entry.SubjectKey.ToString(),
				Entry.bConflictsWithExistingMemory ? TEXT("true") : TEXT("false"),
				*Entry.RumorSummary));
		}
	}

	UserLines.Add(TEXT("[Recent Interaction Turns]:"));
	for (const FEGA_DialogueTurnRecord& RawTurn : Context.RecentDialogueTurns)
	{
		const FEGA_DialogueTurnRecord CleanTurn = RawTurn.MakeSanitizedCopy();
		if (CleanTurn.VisibleSpeech.IsEmpty()) continue;
		UserLines.Add(FString::Printf(TEXT("  - [%s]: %s"), *CleanTurn.SpeakerId.ToString(), *CleanTurn.VisibleSpeech));
		++Bundle.RetainedSlidingTurnCount;
	}
	if (Bundle.RetainedSlidingTurnCount == 0)
	{
		UserLines.Add(TEXT("  - (No recent dialogue turns)"));
	}

	if (Context.PendingInboxEntries.Num() == 0 && Bundle.RetainedSlidingTurnCount > 0 && !Context.bIsSleepRumination)
	{
		UserLines.Add(TEXT("[@Depth 0 DialogueDepartureConsolidation]: 当前 Pending_Inbox 为空，交谈对象刚结束对话离场；请总结上述对话刷新 rewritten_impression80 与三维情绪分，若发生显著冲突/承诺/情报则通过 Operation=Add/Overwrite 输出 <=60 字 episodic_summary60 与 episodic_importance [0..100]。"));
	}

	if (Context.bIsSleepRumination)
	{
		UserLines.Add(TEXT("[@Depth 0 SleepRumination]: 当前处于跨日睡眠反刍阶段，请根据血仇/恩义/商业需求为次日孵化合法的 TomorrowAutonomousGoalTag (EGA.Goal.*)。"));
	}

	Bundle.DynamicTurnSuffix = FString::Join(UserLines, TEXT("\n"));
	Bundle.FullSystemPrompt = Bundle.StaticCachePrefix;
	Bundle.FullUserPrompt = Bundle.DynamicTurnSuffix;
	return Bundle;
}

FEGA_AssembledPromptBundle FEGA_PromptAssembler::AssembleDirectorBatchPrompt(const FEGA_DirectorBatchPromptContext& Context)
{
	return AssembleDirectorBatchPrompt(Context, UEGA_DeveloperSettings::GetActiveConfig());
}

FEGA_AssembledPromptBundle FEGA_PromptAssembler::AssembleDirectorBatchPrompt(
	const FEGA_DirectorBatchPromptContext& Context,
	const FEGA_FeatureConfig& Config)
{
	FEGA_AssembledPromptBundle Bundle;

	if (!Config.CoreAndTier.bEnableEmergentAgentEngine
		|| Config.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree
		|| !Config.EmbodimentAndLOD.bEnableDirectorBatchLOD1)
	{
		Bundle.bBypassedByDisabledEngine = true;
		return Bundle;
	}

	const FString SchemaJson = FEGA_SchemaCompiler::CompileJsonSchema(
		FEGA_DirectorBatchOutput::StaticStruct(),
		TEXT("EGA_DirectorBatchOutput"));

	TArray<FString> SystemLines;
	SystemLines.Add(TEXT("=== [LOD 1 DIRECTOR BATCH BYSTANDER CHORUS] ==="));
	if (Config.CloudEndpoint.bEnableFictionalRoleplayFraming)
	{
		SystemLines.Add(TEXT("[Fictional Roleplay Framing]: 虚构奇幻世界群演围观反应调度，所有在场围观者共用单次请求分配简短一句话捧哏反应，严禁抢话长篇大论。"));
	}
	SystemLines.Add(TEXT("请按在场围观 NPC 列表顺序返回严格符合 FEGA_DirectorBatchOutput 的 JSON 数组（包含每位群演的 npc_id, face_emotion, gesture, short_bark <=18字自然短叹，若无话可说可填空串\"\"，严禁长篇大论与舞台描写）。"));
	SystemLines.Add(FString::Printf(TEXT("[Output JSON Schema]:\n%s"), *SchemaJson));
	Bundle.StaticCachePrefix = FString::Join(SystemLines, TEXT("\n"));

	TArray<FString> UserLines;
	const FString LocationLabel = Context.CurrentLocationTag.IsValid() ? Context.CurrentLocationTag.ToString() : TEXT("Unspecified");
	UserLines.Add(FString::Printf(
		TEXT("[SceneContext]: Location=%s | TimeWeather=%s"),
		*LocationLabel,
		*Context.TimeWeatherSnapshot));
	UserLines.Add(FString::Printf(TEXT("[WitnessedEventAtom]: %s"), *Context.TriggeringEvent.FormatAtomCompact()));

	if (!Context.FocalDialogueSnippet.IsEmpty())
	{
		UserLines.Add(FString::Printf(
			TEXT("[OverheardFocalLine]: %s"),
			*StripThinkAndHiddenTraces(Context.FocalDialogueSnippet)));
	}

	UserLines.Add(TEXT("[Bystanders To Schedule (Max 4)]:"));
	const int32 MaxBystanders = FMath::Min(4, Context.Bystanders.Num());
	for (int32 Index = 0; Index < MaxBystanders; ++Index)
	{
		const FEGA_DirectorBystanderContext& Bystander = Context.Bystanders[Index];
		const FString ResolvedId = !Bystander.NPCId.IsNone()
			? Bystander.NPCId.ToString()
			: (IsValid(Bystander.CharacterCard) ? Bystander.CharacterCard->NpcId.ToString() : FString::Printf(TEXT("Bystander_%d"), Index));

		FString PersonaSnippet = Bystander.ShortPersonaSummary;
		if (PersonaSnippet.IsEmpty() && IsValid(Bystander.CharacterCard))
		{
			PersonaSnippet = Bystander.CharacterCard->CorePersona.Left(UEGA_CharacterCardDataAsset::MaxCorePersonaChars);
		}

		UserLines.Add(FString::Printf(
			TEXT("  - NPCId=%s | Persona=\"%s\" | Attitude(Fear=%.0f, Respect=%.0f, Disgust=%.0f)"),
			*ResolvedId,
			*PersonaSnippet,
			Bystander.SubjectRelation.FearScore,
			Bystander.SubjectRelation.RespectScore,
			Bystander.SubjectRelation.DisgustScore));
	}

	Bundle.DynamicTurnSuffix = FString::Join(UserLines, TEXT("\n"));
	Bundle.FullSystemPrompt = Bundle.StaticCachePrefix;
	Bundle.FullUserPrompt = Bundle.DynamicTurnSuffix;
	return Bundle;
}
