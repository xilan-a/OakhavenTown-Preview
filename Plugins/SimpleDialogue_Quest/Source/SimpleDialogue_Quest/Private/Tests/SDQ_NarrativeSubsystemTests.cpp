// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "Misc/ScopeExit.h"
#include "SaveGame/SDQ_SaveGame.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "Types/SDQ_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_NarrativeSubsystem_BroadcastNullSafetyTest,
	"SimpleDialogue_Quest.Narrative.BroadcastNullSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_NarrativeSubsystem_BroadcastNullSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance allocation"), GameInstance)) return false;

	USDQ_NarrativeSubsystem* Sub = NewObject<USDQ_NarrativeSubsystem>(GameInstance);
	if (!TestNotNull(TEXT("Subsystem allocation"), Sub)) return false;

	Sub->BroadcastReachLocation(nullptr, nullptr, SDQ_Tags::Quest::Location::Forge);
	Sub->BroadcastInteractNPC(nullptr, SDQ_Tags::NPC::Blacksmith);
	Sub->BroadcastCollectItem(nullptr, SDQ_Tags::Quest::Main::FindBlacksmith, 5);
	Sub->BroadcastNarrativeEvent(nullptr, SDQ_Tags::Quest::Main::FindBlacksmith, SDQ_Tags::NPC::Blacksmith, 1);

	TestTrue(TEXT("Successfully completed broadcasts without crashing"), true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_NarrativeSubsystem_BroadcastEmptyTagsTest,
	"SimpleDialogue_Quest.Narrative.BroadcastEmptyTags",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_NarrativeSubsystem_BroadcastEmptyTagsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance allocation"), GameInstance)) return false;

	USDQ_NarrativeSubsystem* Sub = NewObject<USDQ_NarrativeSubsystem>(GameInstance);
	if (!TestNotNull(TEXT("Subsystem allocation"), Sub)) return false;

	Sub->BroadcastReachLocation(nullptr, nullptr, FGameplayTag::EmptyTag);
	Sub->BroadcastInteractNPC(nullptr, FGameplayTag::EmptyTag);
	Sub->BroadcastCollectItem(nullptr, FGameplayTag::EmptyTag, 0);
	Sub->BroadcastNarrativeEvent(nullptr, FGameplayTag::EmptyTag, FGameplayTag::EmptyTag, 0);

	TestTrue(TEXT("Successfully completed empty tag broadcasts without crashing"), true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_NarrativeSubsystem_SaveNarrativeStateClearsReuseTest,
	"SimpleDialogue_Quest.Narrative.SaveNarrativeStateClearsReusedSaveObject",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_NarrativeSubsystem_SaveNarrativeStateClearsReuseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance allocation"), GameInstance)) return false;

	USDQ_NarrativeSubsystem* Sub = NewObject<USDQ_NarrativeSubsystem>(GameInstance);
	USDQ_SaveGame* Save = NewObject<USDQ_SaveGame>(GameInstance);
	if (!TestNotNull(TEXT("Subsystem allocation"), Sub) ||
		!TestNotNull(TEXT("SaveGame allocation"), Save)) return false;

	Save->ActiveWorldQuests.Add(FSDQ_QuestStateEntry());
	Save->CompletedWorldQuests.Add(FSDQ_CompletedQuest());
	Save->PlayerQuestData.Add(TEXT("StalePlayer"), FSDQ_PlayerSaveData());
	Save->DialogueStateByNPC.Add(SDQ_Tags::NPC::Blacksmith, FSDQ_DialogueSaveData());

	Sub->SaveNarrativeState(Save, nullptr);

	TestEqual(TEXT("ActiveWorldQuests cleared"), Save->ActiveWorldQuests.Num(), 0);
	TestEqual(TEXT("CompletedWorldQuests cleared"), Save->CompletedWorldQuests.Num(), 0);
	TestEqual(TEXT("PlayerQuestData cleared"), Save->PlayerQuestData.Num(), 0);
	TestEqual(TEXT("DialogueStateByNPC cleared"), Save->DialogueStateByNPC.Num(), 0);

	return true;
}

// End-to-end SaveNarrativeState -> LoadNarrativeState -> RestorePlayerStateFromSavedData including registered NPC memory
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_NarrativeSubsystem_TrackedQuestSaveLoadTest,
	"SimpleDialogue_Quest.Narrative.TrackedQuestSaveLoad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_NarrativeSubsystem_TrackedQuestSaveLoadTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance allocation"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("SDQTrackedQuestSaveLoadWorld"));
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	USDQ_NarrativeSubsystem* Sub = GameInstance->GetSubsystem<USDQ_NarrativeSubsystem>();
	if (!TestNotNull(TEXT("Subsystem allocation"), Sub)) return false;

	USDQ_SaveGame* Save = NewObject<USDQ_SaveGame>(GameInstance);
	APlayerController* PC = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("SaveGame allocation"), Save) ||
		!TestNotNull(TEXT("PlayerController allocation"), PC)) return false;

	PC->SetRole(ROLE_Authority);

	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(PC);
	PQC->RegisterComponent();
	PC->AddOwnedComponent(PQC);

	// Register an NPC DialogueComponent with played memory so Save/Load verifies full NPC collection & write-back
	AActor* NPCActor = World->SpawnActor<AActor>();
	NPCActor->SetRole(ROLE_Authority);
	USDQ_DialogueComponent* DialogueComp = NewObject<USDQ_DialogueComponent>(NPCActor);
	DialogueComp->NPCTag = SDQ_Tags::NPC::Blacksmith;
	DialogueComp->RegisterComponent();
	NPCActor->AddOwnedComponent(DialogueComp);
	Sub->RegisterDialogueComponent(DialogueComp);

	const FGuid PlayedNPCDialogueGuid = FGuid::NewGuid();
	DialogueComp->SetPlayedDialogueGuids({ PlayedNPCDialogueGuid });

	UPackage* TmpPackage = CreatePackage(TEXT("/Temp/SDQ_TestPackage_TrackedQuestSave"));
	USDQ_QuestAsset* QuestAsset = NewObject<USDQ_QuestAsset>(TmpPackage, TEXT("SDQ_TestQuestAsset_TrackedQuestSave"));
	QuestAsset->QuestGuid = FGuid::NewGuid();
	const FGameplayTag StageTag = SDQ_Tags::Quest::Main::Stage::GoToForge;
	if (!TestTrue(TEXT("Stage tag is valid"), StageTag.IsValid())) return false;

	QuestAsset->InitialStageTag = StageTag;
	QuestAsset->Stages.Add(StageTag, FSDQ_QuestStageDef());

	PQC->StartQuest(QuestAsset);
	PQC->SetTrackedQuest(QuestAsset);
	PQC->SetRelationship(SDQ_Tags::NPC::Blacksmith, 42);
	PQC->SetNarrativeFlag(SDQ_Tags::Quest::Location::Forge, true);
	PQC->SetNarrativeInt(SDQ_Tags::Quest::Location::Forge, 7);

	// 1. Real SaveNarrativeState capture (no manual bypass!)
	Sub->SaveNarrativeState(Save, PC);

	if (TestEqual(TEXT("Player save entry captured by SaveNarrativeState"), Save->PlayerQuestData.Num(), 1))
	{
		const FSDQ_PlayerSaveData& SavedPlayerData = Save->PlayerQuestData.CreateConstIterator().Value();
		TestEqual(TEXT("Tracked quest captured"), SavedPlayerData.TrackedQuest.Get(), QuestAsset);
		TestEqual(TEXT("Tracked quest GUID captured"), SavedPlayerData.TrackedQuestGuid, QuestAsset->GetStableQuestGuid());
		TestEqual(TEXT("NPC relationship captured"), SavedPlayerData.NPCRelationships.FindRef(SDQ_Tags::NPC::Blacksmith), 42);
		TestTrue(TEXT("Narrative flag captured"), SavedPlayerData.NarrativeFlags.HasTagExact(SDQ_Tags::Quest::Location::Forge));
	}

	const FSDQ_DialogueSaveData* SavedNPCData = Save->DialogueStateByNPC.Find(SDQ_Tags::NPC::Blacksmith);
	if (TestNotNull(TEXT("Registered NPC DialogueComponent captured into Save->DialogueStateByNPC"), SavedNPCData))
	{
		TestTrue(TEXT("NPC played dialogue GUID captured"), SavedNPCData->PlayedDialogueGuids.Contains(PlayedNPCDialogueGuid));
	}

	// 2. Wipe live runtime state completely, then call LoadNarrativeState
	PQC->ClearAllActiveQuests();
	PQC->CompletedPersonalQuests.Empty();
	PQC->SetAllRelationships({});
	PQC->SetNarrativeFlag(SDQ_Tags::Quest::Location::Forge, false);
	PQC->SetNarrativeInt(SDQ_Tags::Quest::Location::Forge, 0);
	DialogueComp->SetPlayedDialogueGuids({});
	Sub->ClearCachedNarrativeState();

	TestNull(TEXT("Tracked quest cleared before load"), PQC->TrackedQuest.Get());
	TestFalse(TEXT("TrackedQuestGuid cleared before load"), PQC->GetTrackedQuestGuid().IsValid());
	TestEqual(TEXT("NPC played dialogue cleared before load"), DialogueComp->GetPlayedDialogueGuids().Num(), 0);

	TestTrue(TEXT("LoadNarrativeState succeeds"), Sub->LoadNarrativeState(Save, PC));

	TestNotNull(TEXT("Quest restored as active after LoadNarrativeState"), PQC->GetActiveQuestEntry(QuestAsset));
	TestEqual(TEXT("Tracked quest restored after LoadNarrativeState"), PQC->TrackedQuest.Get(), QuestAsset);
	TestEqual(TEXT("Relationship restored after LoadNarrativeState"), PQC->GetRelationship(SDQ_Tags::NPC::Blacksmith), 42);
	TestTrue(TEXT("Narrative flag restored after LoadNarrativeState"), PQC->HasNarrativeFlag(SDQ_Tags::Quest::Location::Forge));
	TestEqual(TEXT("Narrative int restored after LoadNarrativeState"), PQC->GetNarrativeInt(SDQ_Tags::Quest::Location::Forge), 7);
	TestTrue(TEXT("Registered NPC DialogueComponent memory written back after LoadNarrativeState"),
		DialogueComp->GetPlayedDialogueGuids().Contains(PlayedNPCDialogueGuid));

	// 3. Simulate JIP / reconnect via RestorePlayerStateFromSavedData from subsystem cache
	PQC->ClearAllActiveQuests();
	PQC->SetAllRelationships({});
	TestNull(TEXT("Active quest cleared before RestorePlayerStateFromSavedData"), PQC->GetActiveQuestEntry(QuestAsset));

	TestTrue(TEXT("RestorePlayerStateFromSavedData restores player from cached save state"),
		Sub->RestorePlayerStateFromSavedData(PC));
	TestNotNull(TEXT("Quest restored by RestorePlayerStateFromSavedData"), PQC->GetActiveQuestEntry(QuestAsset));
	TestEqual(TEXT("Tracked quest restored by RestorePlayerStateFromSavedData"), PQC->TrackedQuest.Get(), QuestAsset);
	TestEqual(TEXT("Relationship restored by RestorePlayerStateFromSavedData"), PQC->GetRelationship(SDQ_Tags::NPC::Blacksmith), 42);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_NarrativeSubsystem_SaveVersionGateTest,
	"SimpleDialogue_Quest.Narrative.SaveVersionGateRejectsLegacyData",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_NarrativeSubsystem_SaveVersionGateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	USDQ_NarrativeSubsystem* Subsystem = GameInstance ? NewObject<USDQ_NarrativeSubsystem>(GameInstance) : nullptr;
	USDQ_SaveGame* Save = GameInstance ? NewObject<USDQ_SaveGame>(GameInstance) : nullptr;
	if (!TestNotNull(TEXT("GameInstance allocation"), GameInstance) ||
		!TestNotNull(TEXT("Subsystem allocation"), Subsystem) ||
		!TestNotNull(TEXT("Save allocation"), Save)) return false;

	TestTrue(TEXT("Current SDQ save version is accepted"), Subsystem->IsSaveDataCompatible(Save));

	// Version 5 (CleanAuthoritativeClosure) is supported and migrates cleanly to Latest (v6)
	Save->SaveVersion = ESDQSaveVersion::CleanAuthoritativeClosure;
	TestTrue(TEXT("v5 save version is compatible"), Subsystem->IsSaveDataCompatible(Save));
	TestTrue(TEXT("v5 save migrates to Latest"), Save->MigrateToLatestVersion());
	TestEqual(TEXT("SaveVersion updated to Latest after migration"), Save->SaveVersion, static_cast<int32>(ESDQSaveVersion::Latest));

	// Legacy <= v3 is rejected without mutating payload
	Save->SaveVersion = ESDQSaveVersion::LegacyLatest;
	FSDQ_PlayerSaveData LegacyPlayerData;
	LegacyPlayerData.NPCRelationships.Add(SDQ_Tags::NPC::Blacksmith, 99);
	Save->PlayerQuestData.Add(TEXT("LegacyPlayer"), LegacyPlayerData);
	TestFalse(TEXT("Legacy SDQ save version is incompatible"), Subsystem->IsSaveDataCompatible(Save));
	TestFalse(TEXT("Legacy SDQ save is rejected before state application"), Subsystem->LoadNarrativeState(Save, nullptr));
	TestEqual(TEXT("Rejected save payload is not rewritten"), Save->SaveVersion, static_cast<int32>(ESDQSaveVersion::LegacyLatest));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
