// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_LorebookDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_InputSanitizer.h"
#include "Stubs/EGA_PortStubs.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_Tags.h"
#include "UObject/Package.h"

namespace EGA_SettingsTestFlags
{
	static constexpr EAutomationTestFlags Flags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_SettingsRegistrationAndPresetsTest,
	"EmbodiedGameAgent.Settings.RegistrationAndPresets",
	EGA_SettingsTestFlags::Flags)

bool FEGA_SettingsRegistrationAndPresetsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_ScopedSettingsOverrideGuard Guard;
	UEGA_DeveloperSettings::ClearAllRuntimeOverrides();

	const UEGA_DeveloperSettings* Settings = UEGA_DeveloperSettings::Get();
	TestNotNull(TEXT("UEGA_DeveloperSettings CDO exists"), Settings);
	if (!Settings) return false;

	TestEqual(TEXT("ContainerName == Project"), Settings->GetContainerName(), FName(TEXT("Project")));
	TestEqual(TEXT("CategoryName == Plugins"), Settings->GetCategoryName(), FName(TEXT("Plugins")));
	TestEqual(TEXT("SectionName == EmbodiedGameAgent"), Settings->GetSectionName(), FName(TEXT("EmbodiedGameAgent")));

	// Safe out-of-the-box defaults
	const FEGA_FeatureConfig& DefaultActive = UEGA_DeveloperSettings::GetActiveConfig();
	TestFalse(TEXT("PIE HTTP debug port disabled by default"), DefaultActive.HarnessAndLorebook.bEnablePIEDebugMCPHttpPort);
	TestEqual(TEXT("PIE debug port avoids VibeUE 8000"), DefaultActive.HarnessAndLorebook.PIEDebugMCPPort, 18080);
	TestEqual(TEXT("API key env var name stores env identifier only"), DefaultActive.CloudEndpoint.ApiKeyEnvVarName, FString(TEXT("EGA_LLM_API_KEY")));
	TestEqual(TEXT("Default MaxEpisodicSlotsPerNPC == 8"), DefaultActive.MemoryAndGossip.MaxEpisodicSlotsPerNPC, 8);
	TestEqual(TEXT("Default MaxPlayerInputChars == 72"), DefaultActive.SensoryAndAntiAbuse.MaxPlayerInputChars, 72);

	// 3 distinct preset factories (struct + UPrimaryDataAsset)
	const UEGA_ConfigDataAsset* RealisticAsset = UEGA_ConfigDataAsset::MakeRealisticPreset(GetTransientPackage());
	const UEGA_ConfigDataAsset* ArcadeAsset = UEGA_ConfigDataAsset::MakeArcadePreset(GetTransientPackage());
	const UEGA_ConfigDataAsset* MinimalAsset = UEGA_ConfigDataAsset::MakeMinimalPerformancePreset(GetTransientPackage());

	TestNotNull(TEXT("Realistic preset DataAsset created"), RealisticAsset);
	TestNotNull(TEXT("Arcade preset DataAsset created"), ArcadeAsset);
	TestNotNull(TEXT("Minimal preset DataAsset created"), MinimalAsset);
	if (!RealisticAsset || !ArcadeAsset || !MinimalAsset) return false;

	TestEqual(TEXT("Realistic KV slots == 4"), RealisticAsset->Config.CoreAndTier.MaxConcurrentKVSlots, 4);
	TestEqual(TEXT("Arcade MaxPlayerInputChars == 80"), ArcadeAsset->Config.SensoryAndAntiAbuse.MaxPlayerInputChars, 80);
	TestEqual(TEXT("Arcade RepeatIgnoreCount == 5"), ArcadeAsset->Config.SensoryAndAntiAbuse.RepeatIgnoreCount, 5);
	TestEqual(TEXT("Minimal KV slots == 1"), MinimalAsset->Config.CoreAndTier.MaxConcurrentKVSlots, 1);
	TestEqual(TEXT("Minimal ActiveTier == Tier1_Local4GB"), MinimalAsset->Config.CoreAndTier.ActiveTier, EEGA_HardwareTier::Tier1_Local4GB);
	TestFalse(TEXT("Minimal disables sleep rumination"), MinimalAsset->Config.MemoryAndGossip.bEnableSleepRumination);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_SettingsPrecedenceAndRAIIGuardTest,
	"EmbodiedGameAgent.Settings.OverridePrecedenceAndRAIIGuard",
	EGA_SettingsTestFlags::Flags)

bool FEGA_SettingsPrecedenceAndRAIIGuardTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_ScopedSettingsOverrideGuard OuterCleanGuard;
	UEGA_DeveloperSettings::ClearAllRuntimeOverrides();

	const int32 BaselineChars = UEGA_DeveloperSettings::GetActiveConfig().SensoryAndAntiAbuse.MaxPlayerInputChars;

	{
		FEGA_ScopedSettingsOverrideGuard ScopedGuard;
		UEGA_DeveloperSettings* MutableSettings = GetMutableDefault<UEGA_DeveloperSettings>();
		TestNotNull(TEXT("Mutable settings valid"), MutableSettings);
		if (!MutableSettings) return false;

		// Level 4: DefaultConfig inline property
		MutableSettings->DefaultConfig.SensoryAndAntiAbuse.MaxPlayerInputChars = 64;
		MutableSettings->OverrideConfigAsset.Reset();
		MutableSettings->RefreshCachedConfig();
		TestEqual(TEXT("DefaultConfig applies when no asset/runtime override exists"),
			UEGA_DeveloperSettings::GetActiveConfig().SensoryAndAntiAbuse.MaxPlayerInputChars, 64);

		// Level 3: OverrideConfigAsset soft pointer on DeveloperSettings
		UEGA_ConfigDataAsset* ArcadePreset = UEGA_ConfigDataAsset::MakeArcadePreset(GetTransientPackage());
		MutableSettings->OverrideConfigAsset = ArcadePreset;
		MutableSettings->RefreshCachedConfig();
		TestEqual(TEXT("OverrideConfigAsset outranks DefaultConfig (80 > 64)"),
			UEGA_DeveloperSettings::GetActiveConfig().SensoryAndAntiAbuse.MaxPlayerInputChars, 80);

		// Level 2: RuntimeAssetOverride outranks OverrideConfigAsset
		const UEGA_ConfigDataAsset* MinimalPreset = UEGA_ConfigDataAsset::MakeMinimalPerformancePreset(GetTransientPackage());
		UEGA_DeveloperSettings::SetRuntimeAssetOverride(MinimalPreset);
		TestTrue(TEXT("HasRuntimeAssetOverride is true"), UEGA_DeveloperSettings::HasRuntimeAssetOverride());
		TestEqual(TEXT("RuntimeAssetOverride outranks OverrideConfigAsset (60 > 80)"),
			UEGA_DeveloperSettings::GetActiveConfig().SensoryAndAntiAbuse.MaxPlayerInputChars, 60);

		// Level 1: RuntimeConfigOverride struct outranks everything
		FEGA_FeatureConfig StructOverride = FEGA_FeatureConfig::MakeRealisticPreset();
		StructOverride.SensoryAndAntiAbuse.MaxPlayerInputChars = 96;
		UEGA_DeveloperSettings::SetRuntimeConfigOverride(StructOverride);
		TestTrue(TEXT("HasRuntimeConfigOverride is true"), UEGA_DeveloperSettings::HasRuntimeConfigOverride());
		TestEqual(TEXT("RuntimeConfigOverride outranks RuntimeAssetOverride (96 > 60)"),
			UEGA_DeveloperSettings::GetActiveConfig().SensoryAndAntiAbuse.MaxPlayerInputChars, 96);

		// Clearing struct override falls back to RuntimeAssetOverride
		UEGA_DeveloperSettings::ClearRuntimeConfigOverride();
		TestFalse(TEXT("HasRuntimeConfigOverride cleared"), UEGA_DeveloperSettings::HasRuntimeConfigOverride());
		TestEqual(TEXT("Falls back to RuntimeAssetOverride (60)"),
			UEGA_DeveloperSettings::GetActiveConfig().SensoryAndAntiAbuse.MaxPlayerInputChars, 60);
	}

	// Verify RAII guard restored all runtime and CDO state cleanly
	TestFalse(TEXT("RAII guard restored HasRuntimeConfigOverride == false"), UEGA_DeveloperSettings::HasRuntimeConfigOverride());
	TestFalse(TEXT("RAII guard restored HasRuntimeAssetOverride == false"), UEGA_DeveloperSettings::HasRuntimeAssetOverride());
	TestEqual(TEXT("RAII guard restored baseline MaxPlayerInputChars"),
		UEGA_DeveloperSettings::GetActiveConfig().SensoryAndAntiAbuse.MaxPlayerInputChars, BaselineChars);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_SettingsZeroFakeSwitchBypassTest,
	"EmbodiedGameAgent.Settings.ZeroFakeSwitchBypass",
	EGA_SettingsTestFlags::Flags)

bool FEGA_SettingsZeroFakeSwitchBypassTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Case 1: bEnableEmergentAgentEngine == false -> immediate 0ms bypass & static fallback port trigger
	{
		FEGA_FeatureConfig DisabledEngineCfg = FEGA_FeatureConfig::MakeRealisticPreset();
		DisabledEngineCfg.CoreAndTier.bEnableEmergentAgentEngine = false;
		FEGA_ScopedSettingsOverrideGuard Guard(DisabledEngineCfg);

		const FEGA_InputSanitizeResult Result = FEGA_InputSanitizer::SanitizePlayerInput(
			TEXT("老板，听说昨晚后巷出事了？"),
			TArray<FString>(),
			TEXT("老汤姆"));

		TestEqual(TEXT("Master switch off returns BypassDisabledEngine"),
			Result.Verdict, EEGA_InputSanitizeVerdict::BypassDisabledEngine);
		TestFalse(TEXT("Master switch off blocks LLM call"), Result.bAllowLLMCall);
		TestTrue(TEXT("Master switch off requests static dialogue fallback"), Result.bTriggerStaticFallbackDialogue);

		UEGA_StubQuestGuardObject* StubQuestGuard = NewObject<UEGA_StubQuestGuardObject>(GetTransientPackage());
		if (Result.bTriggerStaticFallbackDialogue)
		{
			StubQuestGuard->TriggerFallbackStaticDialogue(nullptr, TEXT("NPC_OldTom"));
		}
		TestEqual(TEXT("Static fallback port invoked once"), StubQuestGuard->FallbackDialogueTriggerCount, 1);
		TestEqual(TEXT("Static fallback received NPC ID"), StubQuestGuard->LastFallbackNpcId, FName(TEXT("NPC_OldTom")));
	}

	// Case 2: bEnableInputEntropyAndLengthGate == false -> skips length truncation & entropy spam block while still passing input
	{
		FEGA_FeatureConfig GateOffCfg = FEGA_FeatureConfig::MakeRealisticPreset();
		GateOffCfg.CoreAndTier.bEnableEmergentAgentEngine = true;
		GateOffCfg.SensoryAndAntiAbuse.bEnableInputEntropyAndLengthGate = false;
		GateOffCfg.SensoryAndAntiAbuse.MaxPlayerInputChars = 24;
		FEGA_ScopedSettingsOverrideGuard Guard(GateOffCfg);

		const FEGA_InputSanitizeResult LowEntropyRes = FEGA_InputSanitizer::SanitizePlayerInput(
			TEXT("aaaaaaaaaaaaaaaaaaaa"),
			TArray<FString>());
		TestEqual(TEXT("Entropy gate off allows low-entropy string through"),
			LowEntropyRes.Verdict, EEGA_InputSanitizeVerdict::Normal);
		TestTrue(TEXT("Entropy gate off allows LLM call"), LowEntropyRes.bAllowLLMCall);

		const FString LongSentence = TEXT("这是一段超过二十四个字符上限的玩家长对话测试文本，用于验证关闭长度门禁开关时绝不会发生虚假截断行为！");
		const FEGA_InputSanitizeResult LongRes = FEGA_InputSanitizer::SanitizePlayerInput(LongSentence, TArray<FString>());
		TestFalse(TEXT("Length gate off does not truncate input"), LongRes.bWasTruncated);
		TestEqual(TEXT("Full input length preserved when gate disabled"), LongRes.SanitizedInput.Len(), LongSentence.Len());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_DataCharacterCardBudgetAndEvolutionTest,
	"EmbodiedGameAgent.Data.CharacterCardBudgetAndEvolution",
	EGA_SettingsTestFlags::Flags)

bool FEGA_DataCharacterCardBudgetAndEvolutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UEGA_CharacterCardDataAsset* Card = NewObject<UEGA_CharacterCardDataAsset>(GetTransientPackage());
	Card->NpcId = TEXT("NPC_Bartender_OldTom");
	Card->DisplayName = FText::FromString(TEXT("老汤姆"));

	FString BudgetReason;
	TestFalse(TEXT("Empty CorePersona fails budget check"), Card->IsCorePersonaWithinBudget(&BudgetReason));

	Card->CorePersona = FString::ChrN(151, TEXT('字'));
	TestFalse(TEXT("151-char CorePersona exceeds <=150 budget"), Card->IsCorePersonaWithinBudget(&BudgetReason));

	Card->CorePersona = TEXT("橡木桶酒馆老板，为人精明护短，说话总爱边擦杯子边叹气。口头禅：客官先结账再打听消息。");
	TestTrue(TEXT("Concise CorePersona within <=150 char budget passes"), Card->IsCorePersonaWithinBudget(&BudgetReason));

	FEGA_PersonaOverrideRule BankruptRule;
	BankruptRule.ConditionTag = EGA_Tags::State_Bankrupt;
	BankruptRule.OverridePromptSnippet = TEXT("酒馆刚被收债人查封，如今一贫如洗，对谈钱极其敏感暴躁。");
	BankruptRule.Priority = 10;

	FEGA_PersonaOverrideRule BereavedRule;
	BereavedRule.ConditionTag = EGA_Tags::State_Bereaved;
	BereavedRule.OverridePromptSnippet = TEXT("昨晚痛失挚友，声音沙哑阴沉，誓要找出后巷真凶。");
	BereavedRule.Priority = 50;

	Card->PersonaOverrideRules = { BankruptRule, BereavedRule };

	FEGA_PersonaOverrideRule MartialLawRule;
	MartialLawRule.ConditionTag = EGA_Tags::World_MartialLaw;
	MartialLawRule.OverridePromptSnippet = TEXT("全城戒严宵禁中，压低嗓门警告客人莫惹卫兵。");
	Card->WorldSituationRules = { MartialLawRule };

	const FString BasePrompt = Card->AssembleCharacterPrompt(FGameplayTagContainer(), FGameplayTagContainer());
	TestTrue(TEXT("Base prompt contains CorePersona"), BasePrompt.Contains(TEXT("橡木桶酒馆老板")));
	TestFalse(TEXT("Base prompt excludes inactive State_Bankrupt override"), BasePrompt.Contains(TEXT("一贫如洗")));

	FGameplayTagContainer ActiveStates;
	ActiveStates.AddTag(EGA_Tags::State_Bankrupt);
	ActiveStates.AddTag(EGA_Tags::State_Bereaved);

	FGameplayTagContainer ActiveWorlds;
	ActiveWorlds.AddTag(EGA_Tags::World_MartialLaw);

	const FString EvolvedPrompt = Card->AssembleCharacterPrompt(ActiveStates, ActiveWorlds);
	const int32 BereavedIdx = EvolvedPrompt.Find(TEXT("痛失挚友"));
	const int32 BankruptIdx = EvolvedPrompt.Find(TEXT("一贫如洗"));
	TestTrue(TEXT("Active State_Bereaved override injected"), BereavedIdx != INDEX_NONE);
	TestTrue(TEXT("Active State_Bankrupt override injected"), BankruptIdx != INDEX_NONE);
	TestTrue(TEXT("Higher-priority Bereaved (50) precedes Bankrupt (10)"), BereavedIdx < BankruptIdx);
	TestTrue(TEXT("Active World_MartialLaw rule injected"), EvolvedPrompt.Contains(TEXT("全城戒严宵禁")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_DataLorebookAntiSpoilerTest,
	"EmbodiedGameAgent.Data.LorebookAntiSpoilerAndBlueGreenLight",
	EGA_SettingsTestFlags::Flags)

bool FEGA_DataLorebookAntiSpoilerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UEGA_LorebookDataAsset* Lorebook = NewObject<UEGA_LorebookDataAsset>(GetTransientPackage());

	// 1. Blue-light regional tavern lore (requires only Knowledge_Public, scoped to Location_Tavern)
	FEGA_LorebookEntry TavernBlueEntry;
	TavernBlueEntry.EntryId = TEXT("Lore_Tavern_Menu");
	TavernBlueEntry.bAlwaysActiveBlueLight = true;
	TavernBlueEntry.RegionTags.AddTag(EGA_Tags::Location_Tavern);
	TavernBlueEntry.RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_Public);
	TavernBlueEntry.ContentSnippet = TEXT("橡木桶酒馆招牌黑麦啤酒售价3铜币。");
	TavernBlueEntry.TokenPriority = 10;

	// 2. Green-light murder secret (triggered by keyword, strictly gated behind Knowledge_MurderClue)
	FEGA_LorebookEntry MurderSecretEntry;
	MurderSecretEntry.EntryId = TEXT("Lore_Alley_MurderSecret");
	MurderSecretEntry.bAlwaysActiveBlueLight = false;
	MurderSecretEntry.GreenLightKeywords = { TEXT("后巷"), TEXT("凶案") };
	MurderSecretEntry.RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_MurderClue);
	MurderSecretEntry.ContentSnippet = TEXT("死者胸口插着暗影议会专属淬毒短匕。");
	MurderSecretEntry.TokenPriority = 100;

	Lorebook->Entries = { TavernBlueEntry, MurderSecretEntry };

	FGameplayTagContainer IgnorantNpcTags;
	IgnorantNpcTags.AddTag(EGA_Tags::Knowledge_Public);

	// Ignorant NPC in tavern hears "后巷凶案": gets blue-light tavern lore, 100% blocked from murder secret!
	const TArray<FEGA_LorebookEntry> IgnorantHits = Lorebook->QueryAuthorizedEntries(
		TEXT("听说昨晚后巷发生了凶案？"),
		EGA_Tags::Location_Tavern,
		IgnorantNpcTags,
		4);
	TestEqual(TEXT("Ignorant NPC receives only 1 authorized entry"), IgnorantHits.Num(), 1);
	if (IgnorantHits.Num() == 1)
	{
		TestEqual(TEXT("Ignorant NPC receives Tavern blue-light entry only"), IgnorantHits[0].EntryId, FName(TEXT("Lore_Tavern_Menu")));
	}

	// Outside tavern (in Blacksmith), blue-light tavern entry is regionally filtered out
	const TArray<FEGA_LorebookEntry> BlacksmithHits = Lorebook->QueryAuthorizedEntries(
		TEXT("今天天气不错"),
		EGA_Tags::Location_Blacksmith,
		IgnorantNpcTags,
		4);
	TestEqual(TEXT("Tavern blue-light entry inactive at Blacksmith"), BlacksmithHits.Num(), 0);

	// Informed witness/guard granted Knowledge_MurderClue unlocks green-light murder clue (sorted first by priority 100 > 10)
	FGameplayTagContainer InformedNpcTags = IgnorantNpcTags;
	InformedNpcTags.AddTag(EGA_Tags::Knowledge_MurderClue);

	const TArray<FEGA_LorebookEntry> InformedHits = Lorebook->QueryAuthorizedEntries(
		TEXT("听说昨晚后巷发生了凶案？"),
		EGA_Tags::Location_Tavern,
		InformedNpcTags,
		4);
	TestEqual(TEXT("Informed NPC receives both murder secret and tavern blue-light"), InformedHits.Num(), 2);
	if (InformedHits.Num() == 2)
	{
		TestEqual(TEXT("Higher TokenPriority murder clue ranked first"), InformedHits[0].EntryId, FName(TEXT("Lore_Alley_MurderSecret")));
		TestEqual(TEXT("Tavern blue-light ranked second"), InformedHits[1].EntryId, FName(TEXT("Lore_Tavern_Menu")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_DataSkillAndEpistemicContractsTest,
	"EmbodiedGameAgent.Data.SkillContractAndEpistemicWeights",
	EGA_SettingsTestFlags::Flags)

bool FEGA_DataSkillAndEpistemicContractsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UEGA_SkillDataAsset* Skill = NewObject<UEGA_SkillDataAsset>(GetTransientPackage());
	Skill->SkillTag = EGA_Tags::Skill_Bartender;
	Skill->DisplayName = FText::FromString(TEXT("酒馆掌柜SOP"));

	FEGA_MCPToolSignature ToolTrade;
	ToolTrade.ToolName = TEXT("OpenTavernTrade");
	ToolTrade.Description = TEXT("打开酒水交易界面");
	ToolTrade.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Trade;
	ToolTrade.bRequiresPriceFloorClamp = true;
	ToolTrade.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;

	FEGA_MCPToolSignature ToolServe;
	ToolServe.ToolName = TEXT("GiftHouseAle");
	ToolServe.Description = TEXT("向熟客赠送麦酒");
	ToolServe.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_GiftItem;
	ToolServe.bRequiresInventoryOwnershipCheck = true;
	ToolServe.InventoryCommitTiming = EEGA_InventoryCommitTiming::ImmediateOnApproval;

	// Fail case 1: >200 char SOPInstruction
	Skill->SOPInstruction = FString::ChrN(201, TEXT('规'));
	Skill->ToolSignatures = { ToolTrade, ToolServe };
	FString SkillError;
	TestFalse(TEXT("SOPInstruction > 200 chars rejected"), Skill->ValidateSkillContract(&SkillError));

	// Fail case 2: <2 tools
	Skill->SOPInstruction = TEXT("热情招呼酒客，赊账一律拒绝，最低折扣不得低于八折；遇到醉汉闹事立即驱逐。");
	Skill->ToolSignatures = { ToolTrade };
	TestFalse(TEXT("Skill with only 1 tool (<2) rejected"), Skill->ValidateSkillContract(&SkillError));

	// Fail case 3: >4 tools
	FEGA_MCPToolSignature T3 = ToolTrade; T3.ToolName = TEXT("Tool3");
	FEGA_MCPToolSignature T4 = ToolTrade; T4.ToolName = TEXT("Tool4");
	FEGA_MCPToolSignature T5 = ToolTrade; T5.ToolName = TEXT("Tool5");
	Skill->ToolSignatures = { ToolTrade, ToolServe, T3, T4, T5 };
	TestFalse(TEXT("Skill with 5 tools (>4) rejected"), Skill->ValidateSkillContract(&SkillError));

	// Fail case 4: IntentEventTag outside StateTreeEvent.EGA.*
	FEGA_MCPToolSignature BadTagTool = ToolServe;
	BadTagTool.ToolName = TEXT("BadIntentTagTool");
	BadTagTool.IntentEventTag = EGA_Tags::Verb_Steal;
	Skill->ToolSignatures = { ToolTrade, BadTagTool };
	TestFalse(TEXT("Tool with non-StateTreeEvent tag rejected"), Skill->ValidateSkillContract(&SkillError));

	// Valid case: <=200 char SOP + 3 valid tools
	FEGA_MCPToolSignature ToolDismiss;
	ToolDismiss.ToolName = TEXT("DismissRowdyPatron");
	ToolDismiss.Description = TEXT("驱逐闹事酒客");
	ToolDismiss.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Dismiss;
	Skill->ToolSignatures = { ToolTrade, ToolServe, ToolDismiss };
	TestTrue(TEXT("Valid 3-tool bartender skill passes contract"), Skill->ValidateSkillContract(&SkillError));
	TestTrue(TEXT("Formatted skill prompt block includes OpenTavernTrade"),
		Skill->FormatSkillPromptBlock().Contains(TEXT("OpenTavernTrade")));

	// Epistemic weights & anti-gaslighting hierarchy (1.0 > 0.85 > 0.75 > 0.5 > 0.2)
	const float EyewitnessW = FEGA_EpistemicWeights::GetSourceWeight(EEGA_EpistemicSourceType::FirstHandWitnessed);
	const float CorpseW = FEGA_EpistemicWeights::GetSourceWeight(EEGA_EpistemicSourceType::CorpseOrSceneDiscovered);
	const float OfficialW = FEGA_EpistemicWeights::GetSourceWeight(EEGA_EpistemicSourceType::TrustedOfficialReport);
	const float GossipW = FEGA_EpistemicWeights::GetSourceWeight(EEGA_EpistemicSourceType::SecondHandGossip);
	const float SuspectClaimW = FEGA_EpistemicWeights::GetSourceWeight(EEGA_EpistemicSourceType::UnverifiedPlayerClaim);

	TestEqual(TEXT("Eyewitness weight == 1.0"), EyewitnessW, 1.0f);
	TestEqual(TEXT("Suspect claim weight == 0.2"), SuspectClaimW, 0.2f);
	TestTrue(TEXT("Strict epistemic descending order 1.0 > 0.85 > 0.75 > 0.5 > 0.2"),
		EyewitnessW > CorpseW && CorpseW > OfficialW && OfficialW > GossipW && GossipW > SuspectClaimW);
	TestFalse(TEXT("Player 0.2 claim CANNOT overwrite 1.0 eyewitness memory"),
		FEGA_EpistemicWeights::CanOverwriteSource(
			EEGA_EpistemicSourceType::FirstHandWitnessed,
			EEGA_EpistemicSourceType::UnverifiedPlayerClaim));
	TestTrue(TEXT("1.0 eyewitness CAN upgrade 0.5 second-hand gossip"),
		FEGA_EpistemicWeights::CanOverwriteSource(
			EEGA_EpistemicSourceType::SecondHandGossip,
			EEGA_EpistemicSourceType::FirstHandWitnessed));

	// Physical event atom & port stubs sanity check
	FEGA_PhysicalEventAtom Atom;
	Atom.InstigatorAppearanceTags.AddTag(EGA_Tags::Appearance_ScarLeftFace);
	Atom.InstigatorAppearanceTags.AddTag(EGA_Tags::Appearance_RedCloak);
	Atom.VerbTag = EGA_Tags::Verb_LethalAttack;
	Atom.TargetId = TEXT("NPC_VictimA");
	Atom.TargetStateTag = EGA_Tags::State_CorpseViolent;
	Atom.LocationTag = EGA_Tags::Location_AlleyBack;
	const FString CompactAtom = Atom.FormatAtomCompact();
	TestTrue(TEXT("PhysicalEventAtom compact format contains appearance & verb"),
		CompactAtom.Contains(TEXT("ScarLeftFace")) && CompactAtom.Contains(TEXT("LethalAttack")));

	UEGA_StubInventoryObject* StubInv = NewObject<UEGA_StubInventoryObject>(GetTransientPackage());
	StubInv->ItemStacks.Add(TEXT("Item_Ale"), 3);
	TestTrue(TEXT("Stub inventory reports HasItem"), StubInv->HasItem(TEXT("Item_Ale"), 2));
	TestTrue(TEXT("Stub inventory TransferOrGiftItem deducts stack"), StubInv->TransferOrGiftItem(nullptr, TEXT("Item_Ale"), 2));
	TestEqual(TEXT("Remaining stack == 1"), StubInv->GetItemQuantity(TEXT("Item_Ale")), 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
