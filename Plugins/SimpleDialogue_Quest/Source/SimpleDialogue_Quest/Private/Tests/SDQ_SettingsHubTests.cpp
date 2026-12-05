// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_DialogueInteractionComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "GameplayTagsManager.h"
#include "Misc/ScopeExit.h"
#include "SaveGame/SDQ_SaveGame.h"
#include "Settings/SDQ_ConfigDataAsset.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "Types/SDQ_NarrativeTypes.h"
#include "Types/SDQ_Tags.h"

namespace
{
	FGameplayTag GetSDQSettingsTestNPCTag()
	{
		return SDQ_Tags::NPC::Blacksmith;
	}

	FGameplayTag GetSDQSettingsTestStageTag()
	{
		return SDQ_Tags::Quest::Location::Forge;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSDQ_SettingsHub_DualCoreAndPresetsTest,
	"SimpleDialogue_Quest.Settings.DualCoreAndPresets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_SettingsHub_DualCoreAndPresetsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT
	{
		USDQ_DeveloperSettings::ClearRuntimeConfigOverride();
	};

	const USDQ_DeveloperSettings* Settings = USDQ_DeveloperSettings::Get();
	if (!TestNotNull(TEXT("USDQ_DeveloperSettings CDO exists"), Settings)) return false;

	TestEqual(TEXT("ContainerName is Project"), Settings->GetContainerName(), FName(TEXT("Project")));
	TestEqual(TEXT("CategoryName is Plugins"), Settings->GetCategoryName(), FName(TEXT("Plugins")));
	TestEqual(TEXT("SectionName is SimpleDialogue_Quest"), Settings->GetSectionName(), FName(TEXT("SimpleDialogue_Quest")));

	USDQ_DeveloperSettings::ClearRuntimeConfigOverride();
	TestFalse(TEXT("No runtime override initially"), USDQ_DeveloperSettings::HasRuntimeConfigOverride());

	// Isolate struct default assertions from project DefaultGame.ini / OverrideConfigAsset settings.
	const FSDQ_FeatureConfig StructDefaultCfg;
	TestTrue(TEXT("Default bEnableDialogueSystem is true"), StructDefaultCfg.bEnableDialogueSystem);
	TestTrue(TEXT("Default bEnablePersonalQuests is true"), StructDefaultCfg.bEnablePersonalQuests);
	TestEqual(TEXT("Default GlobalNonBlockingDistanceScale is 1.0"), StructDefaultCfg.GlobalNonBlockingDistanceScale, 1.0f);
	TestTrue(TEXT("Default bEnableTypewriterEffect is true"), StructDefaultCfg.bEnableTypewriterEffect);

	// Capture baseline active config before testing runtime overrides so restore assertion is INI-independent.
	const FSDQ_FeatureConfig BaselineActiveCfg = USDQ_DeveloperSettings::GetActiveConfig();

	// Test DataAsset Presets & Override
	USDQ_ConfigDataAsset* PresetAsset = USDQ_ConfigDataAsset::MakeArcadePreset(GetTransientPackage());
	if (!TestNotNull(TEXT("USDQ_ConfigDataAsset created"), PresetAsset)) return false;

	USDQ_DeveloperSettings::SetRuntimeConfigOverride(PresetAsset);
	TestTrue(TEXT("Runtime override active after SetRuntimeConfigOverride"), USDQ_DeveloperSettings::HasRuntimeConfigOverride());

	const FSDQ_FeatureConfig& ArcadeCfg = USDQ_DeveloperSettings::GetActiveConfig();
	TestEqual(TEXT("Arcade preset GlobalQuestRewardQuantityScale is 2.0"), ArcadeCfg.GlobalQuestRewardQuantityScale, 2.0f);
	TestEqual(TEXT("Arcade preset GlobalPositiveRelationshipGainScale is 2.0"), ArcadeCfg.GlobalPositiveRelationshipGainScale, 2.0f);
	TestEqual(TEXT("Arcade preset GlobalTypewriterSpeedScale is 2.0"), ArcadeCfg.GlobalTypewriterSpeedScale, 2.0f);

	USDQ_ConfigDataAsset* MinimalPreset = USDQ_ConfigDataAsset::MakeMinimalPerformancePreset(GetTransientPackage());
	if (!TestNotNull(TEXT("MinimalPreset created"), MinimalPreset)) return false;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(MinimalPreset->Config);
	TestFalse(TEXT("Minimal preset disables typewriter"), USDQ_DeveloperSettings::GetActiveConfig().bEnableTypewriterEffect);
	TestFalse(TEXT("Minimal preset disables token formatting"), USDQ_DeveloperSettings::GetActiveConfig().bEnableNarrativeTokenFormatting);
	TestFalse(TEXT("Minimal preset disables map bridge"), USDQ_DeveloperSettings::GetActiveConfig().bEnableQuestMapBridge);

	USDQ_DeveloperSettings::ClearRuntimeConfigOverride();
	TestFalse(TEXT("Runtime override cleared"), USDQ_DeveloperSettings::HasRuntimeConfigOverride());
	TestEqual(TEXT("Restored bEnableTypewriterEffect matches pre-override baseline"),
		USDQ_DeveloperSettings::GetActiveConfig().bEnableTypewriterEffect,
		BaselineActiveCfg.bEnableTypewriterEffect);
	TestEqual(TEXT("Restored GlobalQuestRewardQuantityScale matches pre-override baseline"),
		USDQ_DeveloperSettings::GetActiveConfig().GlobalQuestRewardQuantityScale,
		BaselineActiveCfg.GlobalQuestRewardQuantityScale);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSDQ_SettingsHub_DialogueWiringTest,
	"SimpleDialogue_Quest.Settings.DialogueWiring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_SettingsHub_DialogueWiringTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT
	{
		USDQ_DeveloperSettings::ClearRuntimeConfigOverride();
	};

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance allocation"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("SDQSettingsDialogueWiringWorld"));
	ON_SCOPE_EXIT
	{
		GameInstance->Shutdown();
	};

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	AActor* NPCActor = World->SpawnActor<AActor>();
	USDQ_DialogueComponent* DialogueComp = NewObject<USDQ_DialogueComponent>(NPCActor);
	DialogueComp->RegisterComponent();
	NPCActor->AddOwnedComponent(DialogueComp);

	USDQ_DialogueInteractionComponent* InteractionComp = NewObject<USDQ_DialogueInteractionComponent>(NPCActor);
	InteractionComp->RegisterComponent();
	NPCActor->AddOwnedComponent(InteractionComp);

	USDQ_DialogueAsset* DialogueAsset = NewObject<USDQ_DialogueAsset>(GetTransientPackage());
	DialogueAsset->PresentationMode = ESDQ_DialoguePresentationMode::NonBlocking;
	DialogueAsset->NonBlockingBreakDistance = 800.0f;
	DialogueAsset->NonBlockingResumeDistance = 600.0f;
	DialogueAsset->NonBlockingAutoAdvanceDelay = 2.0f;
	DialogueAsset->StartNodeID = FName(TEXT("Start"));
	FSDQ_DialogueNode StartNode;
	StartNode.NodeGuid = FGuid::NewGuid();
	StartNode.DialogueText = FText::FromString(TEXT("Hello {PlayerName}!"));
	DialogueAsset->GraphNodes.Add(DialogueAsset->StartNodeID, StartNode);

	DialogueComp->AvailableDialogues.Add(DialogueAsset);
	DialogueComp->SetDialogueSessionState(NPCActor, DialogueAsset, DialogueAsset->StartNodeID);

	// 1. Default config behavior (explicitly pin clean FSDQ_FeatureConfig to decouple from DefaultGame.ini)
	const FSDQ_FeatureConfig CleanDefaultCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanDefaultCfg);
	TestTrue(TEXT("Default IsCurrentDialogueNonBlocking is true"), DialogueComp->IsCurrentDialogueNonBlocking());
	TestEqual(TEXT("Default break distance is 800"), DialogueComp->GetNonBlockingBreakDistance(), 800.0f);
	TestEqual(TEXT("Default auto-advance delay is 2.0"), DialogueComp->GetNonBlockingAutoAdvanceDelay(), 2.0f);
	TestTrue(TEXT("Default ShouldAutoContinueCurrentNode is true"), DialogueComp->ShouldAutoContinueCurrentNode());
	TestNotNull(TEXT("GetBestDialogue returns asset when enabled"), DialogueComp->GetBestDialogue(NPCActor));

	// 2. Override distance scale, delay scale, and disable auto-advance
	FSDQ_FeatureConfig CustomCfg;
	CustomCfg.GlobalNonBlockingDistanceScale = 1.5f;
	CustomCfg.GlobalNonBlockingAutoAdvanceDelayScale = 0.5f;
	CustomCfg.bEnableNonBlockingAutoAdvance = false;
	CustomCfg.DefaultInteractionHintText = FText::FromString(TEXT("CustomInteract"));
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);

	TestEqual(TEXT("Scaled break distance is 1200"), DialogueComp->GetNonBlockingBreakDistance(), 1200.0f);
	TestEqual(TEXT("Scaled resume distance is 900"), DialogueComp->GetNonBlockingResumeDistance(), 900.0f);
	TestEqual(TEXT("Scaled auto-advance delay is 1.0"), DialogueComp->GetNonBlockingAutoAdvanceDelay(), 1.0f);
	TestFalse(TEXT("ShouldAutoContinueCurrentNode is false when disabled"), DialogueComp->ShouldAutoContinueCurrentNode());
	TestEqual(
		TEXT("Interaction hint uses configured DefaultInteractionHintText"),
		InteractionComp->SDQ_GetDialogueInteractionHint_Implementation(NPCActor).ToString(),
		FString(TEXT("CustomInteract")));

	// 3. Disable NonBlockingDialogue -> forces Blocking mode
	CustomCfg.bEnableNonBlockingDialogue = false;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);
	TestFalse(TEXT("IsCurrentDialogueNonBlocking is false when bEnableNonBlockingDialogue=false"), DialogueComp->IsCurrentDialogueNonBlocking());

	// 4. Disable DialogueSystem -> blocks GetBestDialogue and CanStartDialogue
	CustomCfg.bEnableDialogueSystem = false;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);
	TestNull(TEXT("GetBestDialogue returns nullptr when bEnableDialogueSystem=false"), DialogueComp->GetBestDialogue(NPCActor));
	TestFalse(TEXT("CanStartDialogue returns false when bEnableDialogueSystem=false"), InteractionComp->SDQ_CanStartDialogue_Implementation(NPCActor));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSDQ_SettingsHub_QuestRelationshipAndPersistenceWiringTest,
	"SimpleDialogue_Quest.Settings.QuestRelationshipAndPersistenceWiring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_SettingsHub_QuestRelationshipAndPersistenceWiringTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT
	{
		USDQ_DeveloperSettings::ClearRuntimeConfigOverride();
	};

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance allocation"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("SDQSettingsQuestWiringWorld"));
	ON_SCOPE_EXIT
	{
		GameInstance->Shutdown();
	};

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	APlayerController* PC = World->SpawnActor<APlayerController>();
	PC->SetRole(ROLE_Authority);
	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(PC);
	PQC->RegisterComponent();
	PC->AddOwnedComponent(PQC);

	AGameStateBase* GS = World->SpawnActor<AGameStateBase>();
	GS->SetRole(ROLE_Authority);
	USDQ_WorldQuestComponent* WQC = NewObject<USDQ_WorldQuestComponent>(GS);
	WQC->RegisterComponent();
	GS->AddOwnedComponent(WQC);

	const FGameplayTag NPCTag = GetSDQSettingsTestNPCTag();
	const FGameplayTag StageTag = GetSDQSettingsTestStageTag();
	if (!TestTrue(TEXT("Valid test tags"), NPCTag.IsValid() && StageTag.IsValid())) return false;

	// 1. Relationship toggles, multipliers, and clamp bounds
	FSDQ_FeatureConfig CustomCfg;
	CustomCfg.bEnableRelationshipSystem = false;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);

	PQC->AddRelationship(NPCTag, 50);
	TestEqual(TEXT("Relationship unchanged when bEnableRelationshipSystem=false"), PQC->GetRelationship(NPCTag), 0);

	CustomCfg.bEnableRelationshipSystem = true;
	CustomCfg.GlobalPositiveRelationshipGainScale = 2.0f;
	CustomCfg.GlobalNegativeRelationshipLossScale = 0.5f;
	CustomCfg.MinRelationshipValue = -50;
	CustomCfg.MaxRelationshipValue = 120;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);

	PQC->AddRelationship(NPCTag, 40); // +40 * 2.0 = +80
	TestEqual(TEXT("Positive relationship gain scaled by 2.0"), PQC->GetRelationship(NPCTag), 80);

	PQC->AddRelationship(NPCTag, -20); // -20 * 0.5 = -10 -> 70
	TestEqual(TEXT("Negative relationship loss scaled by 0.5"), PQC->GetRelationship(NPCTag), 70);

	PQC->AddRelationship(NPCTag, 100); // +200 -> clamped to MaxRelationshipValue=120
	TestEqual(TEXT("Relationship clamped to MaxRelationshipValue=120"), PQC->GetRelationship(NPCTag), 120);

	PQC->SetRelationship(NPCTag, -999);
	TestEqual(TEXT("SetRelationship clamped to MinRelationshipValue=-50"), PQC->GetRelationship(NPCTag), -50);

	// 2. Blackboard & Option Read Memory toggles
	CustomCfg.bEnableNarrativeBlackboard = false;
	CustomCfg.bEnableOptionReadMemory = false;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);

	PQC->SetNarrativeFlag(StageTag, true);
	PQC->SetNarrativeInt(StageTag, 42);
	const FGuid OptionGuid = FGuid::NewGuid();
	PQC->MarkOptionRead(OptionGuid);
	TestFalse(TEXT("NarrativeFlag ignored when bEnableNarrativeBlackboard=false"), PQC->HasNarrativeFlag(StageTag));
	TestEqual(TEXT("NarrativeInt ignored when bEnableNarrativeBlackboard=false"), PQC->GetNarrativeInt(StageTag), 0);
	TestFalse(TEXT("OptionRead ignored when bEnableOptionReadMemory=false"), PQC->HasReadOption(OptionGuid));

	CustomCfg.bEnableNarrativeBlackboard = true;
	CustomCfg.bEnableOptionReadMemory = true;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);
	PQC->SetNarrativeFlag(StageTag, true);
	PQC->SetNarrativeInt(StageTag, 42);
	PQC->MarkOptionRead(OptionGuid);
	TestTrue(TEXT("NarrativeFlag set when enabled"), PQC->HasNarrativeFlag(StageTag));
	TestEqual(TEXT("NarrativeInt set when enabled"), PQC->GetNarrativeInt(StageTag), 42);
	TestTrue(TEXT("OptionRead set when enabled"), PQC->HasReadOption(OptionGuid));

	// 3. Personal & World Quest toggles + Stage Time Limit scale
	UPackage* TmpPkg = CreatePackage(TEXT("/Temp/SDQ_SettingsHub_QuestTestPkg"));
	USDQ_QuestAsset* QuestAsset = NewObject<USDQ_QuestAsset>(TmpPkg, TEXT("SDQ_SettingsHub_QuestAsset"));
	QuestAsset->InitialStageTag = StageTag;
	FSDQ_QuestStageDef StageDef;
	StageDef.TimeLimit = 60.0f;
	QuestAsset->Stages.Add(StageTag, StageDef);

	CustomCfg.bEnablePersonalQuests = false;
	CustomCfg.bEnableWorldQuests = false;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);

	PQC->StartQuest(QuestAsset);
	WQC->StartQuest(QuestAsset);
	TestNull(TEXT("Personal quest blocked when bEnablePersonalQuests=false"), PQC->GetActiveQuestEntry(QuestAsset));
	TestNull(TEXT("World quest blocked when bEnableWorldQuests=false"), WQC->GetActiveQuestEntry(QuestAsset));

	CustomCfg.bEnablePersonalQuests = true;
	CustomCfg.bEnableStageTimeLimits = true;
	CustomCfg.GlobalStageTimeLimitScale = 2.0f;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);

	PQC->StartQuest(QuestAsset);
	FSDQ_QuestStateEntry* StartedEntry = PQC->GetActiveQuestEntry(QuestAsset);
	if (!TestNotNull(TEXT("Personal quest started when enabled"), StartedEntry)) return false;
	TestTrue(
		TEXT("Stage TimeLimit scaled by GlobalStageTimeLimitScale=2.0 (expected ~120s)"),
		FMath::IsNearlyEqual(StartedEntry->SavedRemainingTimeSeconds, 120.0f, 1.0f));

	PQC->ClearAllActiveQuests();
	CustomCfg.bEnableStageTimeLimits = false;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);
	PQC->StartQuest(QuestAsset);
	StartedEntry = PQC->GetActiveQuestEntry(QuestAsset);
	if (!TestNotNull(TEXT("Personal quest started with time limits disabled"), StartedEntry)) return false;
	TestEqual(TEXT("StageDeadlineServerTime is 0 when bEnableStageTimeLimits=false"), StartedEntry->StageDeadlineServerTime, 0.0);

	// 4. Token Formatting & Narrative Persistence toggles
	CustomCfg.bEnableNarrativeTokenFormatting = false;
	CustomCfg.bEnableNarrativePersistence = false;
	CustomCfg.bEnableCrossStreamNPCMemoryCache = false;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);

	const FText RawTokenText = FText::FromString(TEXT("Hello {PlayerName}"));
	const FText UnformattedResult = SDQ::FormatNarrativeTokens(RawTokenText, PC);
	TestEqual(TEXT("Token formatting bypassed when disabled"), UnformattedResult.ToString(), FString(TEXT("Hello {PlayerName}")));

	USDQ_NarrativeSubsystem* Subsystem = GameInstance->GetSubsystem<USDQ_NarrativeSubsystem>();
	if (!Subsystem) Subsystem = NewObject<USDQ_NarrativeSubsystem>(GameInstance);
	TSet<FGuid> DummyPlayed;
	DummyPlayed.Add(FGuid::NewGuid());
	Subsystem->RecordNPCDialogueState(NPCTag, DummyPlayed);
	TSet<FGuid> OutCached;
	TestFalse(TEXT("Cross-stream NPC memory cache bypassed when disabled"), Subsystem->GetCachedNPCDialogueState(NPCTag, OutCached));

	USDQ_SaveGame* SaveObj = NewObject<USDQ_SaveGame>(GameInstance);
	TestFalse(TEXT("LoadNarrativeState returns false when bEnableNarrativePersistence=false"), Subsystem->LoadNarrativeState(SaveObj, PC));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
