// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "GameplayTagContainer.h"
#include "GameplayTagsManager.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_DialogueInteractionComponent.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Types/SDQ_DialogueAction.h"
#include "UI/SDQ_DialogueWidget.h"
#include "UI/SDQ_NonBlockingDialogueWidget.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Types/SDQ_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueComponent_InitialStateTest,
	"SimpleDialogue_Quest.DialogueComponent.InitialState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueComponent_InitialStateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USDQ_DialogueComponent* Comp = NewObject<USDQ_DialogueComponent>();
	if (!TestNotNull(TEXT("Component allocation"), Comp)) return false;

	TestFalse(TEXT("Default NPCTag is invalid"), Comp->NPCTag.IsValid());
	TestEqual(TEXT("Default AvailableDialogues is empty"), Comp->AvailableDialogues.Num(), 0);
	TestNull(TEXT("Default interactor is null"), Comp->GetCurrentInteractor());
	TestFalse(TEXT("Default dialogue is not paused"), Comp->IsDialoguePaused());
	UClass* BlockingWidgetClass = Comp->DialogueWidgetClass.Get();
	TestNotNull(TEXT("Default blocking widget class is set"), BlockingWidgetClass);
	if (BlockingWidgetClass)
	{
		TestTrue(TEXT("Default blocking widget derives from SDQ dialogue widget"),
			BlockingWidgetClass->IsChildOf(USDQ_DialogueWidget::StaticClass()));
	}
	UClass* NonBlockingWidgetClass = Comp->NonBlockingDialogueWidgetClass.Get();
	TestNotNull(TEXT("Default non-blocking widget class is set"), NonBlockingWidgetClass);
	if (NonBlockingWidgetClass)
	{
		TestTrue(TEXT("Default non-blocking widget derives from lightweight native widget"),
			NonBlockingWidgetClass->IsChildOf(USDQ_NonBlockingDialogueWidget::StaticClass()));
	}
	TestEqual(TEXT("Default PlayedDialogueGuids is empty"), Comp->GetPlayedDialogueGuids().Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueComponent_PlayedDialogueTrackingTest,
	"SimpleDialogue_Quest.DialogueComponent.PlayedDialogueTracking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueComponent_PlayedDialogueTrackingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USDQ_DialogueComponent* Comp = NewObject<USDQ_DialogueComponent>();
	if (!TestNotNull(TEXT("Component allocation"), Comp)) return false;

	const FGuid GuidA = FGuid::NewGuid();
	const FGuid GuidB = FGuid::NewGuid();
	TSet<FGuid> PlayedGuids;
	PlayedGuids.Add(GuidA);
	PlayedGuids.Add(GuidB);

	Comp->SetPlayedDialogueGuids(PlayedGuids);

	const TSet<FGuid>& RetrievedGuids = Comp->GetPlayedDialogueGuids();
	TestEqual(TEXT("Retrieved played dialogue count is 2"), RetrievedGuids.Num(), 2);
	TestTrue(TEXT("Contains GuidA"), RetrievedGuids.Contains(GuidA));
	TestTrue(TEXT("Contains GuidB"), RetrievedGuids.Contains(GuidB));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueComponent_NullStartSafetyTest,
	"SimpleDialogue_Quest.DialogueComponent.NullStartSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueComponent_NullStartSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USDQ_DialogueComponent* Comp = NewObject<USDQ_DialogueComponent>();
	if (!TestNotNull(TEXT("Component allocation"), Comp)) return false;

	// 验证在没有 AvailableDialogues 且没有 Interactor 时，开始和结束对话的安全鲁棒性。
	Comp->StartDialogue(nullptr);
	Comp->EndDialogue();
	Comp->ContinueDialogue();
	Comp->SelectOption(0);

	TestTrue(TEXT("Dialogue Component handles APIs safely without crashing when empty"), true);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueComponent_StartDialogueIsNotBlueprintCallableTest,
	"SimpleDialogue_Quest.DialogueComponent.StartDialogueNotBlueprintCallable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueComponent_StartDialogueIsNotBlueprintCallableTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UFunction* StartDialogueFunction =
		USDQ_DialogueComponent::StaticClass()->FindFunctionByName(TEXT("StartDialogue"));
	if (!TestNotNull(TEXT("StartDialogue function exists"), StartDialogueFunction)) return false;

	TestFalse(TEXT("StartDialogue is no longer BlueprintCallable"),
		StartDialogueFunction->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialoguePredictionDoesNotStartDialogueTest,
	"SimpleDialogue_Quest.DialogueComponent.PredictedInteractDoesNotStartDialogue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialoguePredictionDoesNotStartDialogueTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	AActor* Owner = World->SpawnActor<AActor>();
	APawn* LocalPawn = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Owner exists"), Owner)
		|| !TestNotNull(TEXT("Local pawn exists"), LocalPawn))
	{
		World->DestroyWorld(true);
		return false;
	}

	USDQ_DialogueComponent* DialogueComponent =
		NewObject<USDQ_DialogueComponent>(Owner, TEXT("DialogueComponent"));
	DialogueComponent->RegisterComponent();
	Owner->AddOwnedComponent(DialogueComponent);

	UPackage* TmpPackage = CreatePackage(TEXT("/Temp/SDQ_TestPackage_PredictedInteract"));
	USDQ_DialogueAsset* DialogueAsset =
		NewObject<USDQ_DialogueAsset>(TmpPackage, TEXT("SDQ_TestDialogueAsset_PredictedInteract"));
	const FName StartNodeId(TEXT("StartNode"));
	FSDQ_DialogueNode StartNode;
	StartNode.bAutoSkip = false;
	DialogueAsset->GraphNodes.Add(StartNodeId, StartNode);
	DialogueAsset->StartNodeID = StartNodeId;
	DialogueComponent->AvailableDialogues.Add(DialogueAsset);

	USDQ_DialogueInteractionComponent* InteractionComponent =
		NewObject<USDQ_DialogueInteractionComponent>(Owner, TEXT("DialogueInteractionComponent"));
	InteractionComponent->RegisterComponent();
	Owner->AddOwnedComponent(InteractionComponent);

	InteractionComponent->TriggerDialogue(LocalPawn);

	TestNull(TEXT("Predicted interaction does not set current interactor"),
		DialogueComponent->GetCurrentInteractor());
	TestNull(TEXT("Predicted interaction does not start dialogue asset"),
		DialogueComponent->GetCurrentDialogue());
	TestFalse(TEXT("Predicted interaction does not allocate a dialogue session guid"),
		DialogueComponent->GetCurrentDialogueSessionGuid().IsValid());

	World->DestroyWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueNegativePrioritySelectionTest,
	"SimpleDialogue_Quest.DialogueComponent.NegativePrioritySelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueNegativePrioritySelectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	AActor* Speaker = World->SpawnActor<AActor>();
	AActor* Interactor = World->SpawnActor<AActor>();
	USDQ_DialogueComponent* Component =
		NewObject<USDQ_DialogueComponent>(Speaker, TEXT("NegativePriorityDialogue"));
	USDQ_DialogueAsset* LowPriority =
		NewObject<USDQ_DialogueAsset>(GetTransientPackage(), TEXT("SDQ_NegativePriorityLow"));
	USDQ_DialogueAsset* HighPriority =
		NewObject<USDQ_DialogueAsset>(GetTransientPackage(), TEXT("SDQ_NegativePriorityHigh"));

	LowPriority->Priority = -50;
	HighPriority->Priority = -10;
	Component->AvailableDialogues = {LowPriority, HighPriority};

	TestEqual(TEXT("Highest negative priority dialogue is selected"),
		Component->GetBestDialogue(Interactor),
		HighPriority);

	World->DestroyWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueExecutionContextUsesExplicitInteractorTest,
	"SimpleDialogue_Quest.DialogueComponent.ExecutionContextUsesExplicitInteractor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueExecutionContextUsesExplicitInteractorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	AActor* Speaker = World->SpawnActor<AActor>();
	AActor* Interactor = World->SpawnActor<AActor>();
	USDQ_DialogueComponent* Component =
		NewObject<USDQ_DialogueComponent>(Speaker, TEXT("ExplicitInteractorDialogue"));
	USDQ_DialogueAsset* Dialogue =
		NewObject<USDQ_DialogueAsset>(GetTransientPackage(), TEXT("SDQ_ExplicitInteractorAsset"));

	const FSDQ_NarrativeExecutionContext Context = Component->BuildNarrativeExecutionContext(
		Dialogue,
		FGuid::NewGuid(),
		FGuid::NewGuid(),
		FGuid::NewGuid(),
		Interactor);

	TestEqual(TEXT("Execution context keeps explicit interactor"), Context.Interactor.Get(), Interactor);
	TestEqual(TEXT("Execution context keeps speaker owner"), Context.Speaker.Get(), Speaker);
	TestEqual(TEXT("Execution context keeps dialogue component"), Context.DialogueComponent.Get(), Component);
	TestEqual(TEXT("Execution context keeps dialogue asset"), Context.DialogueAsset.Get(), Dialogue);

	World->DestroyWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueVisibleOptionGuidMappingTest,
	"SimpleDialogue_Quest.DialogueComponent.VisibleOptionGuidMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueVisibleOptionGuidMappingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	AActor* Speaker = World->SpawnActor<AActor>();
	AActor* Interactor = World->SpawnActor<AActor>();
	USDQ_DialogueComponent* Component =
		NewObject<USDQ_DialogueComponent>(Speaker, TEXT("VisibleOptionDialogue"));
	USDQ_DialogueAsset* Dialogue =
		NewObject<USDQ_DialogueAsset>(GetTransientPackage(), TEXT("SDQ_VisibleOptionAsset"));

	const FName NodeID(TEXT("VisibleOptions"));
	FSDQ_DialogueNode Node;
	FSDQ_DialogueOption HiddenOption;
	HiddenOption.OptionText = FText::FromString(TEXT("Hidden"));
	FSDQ_Condition_HasItem UnsatisfiedItemCondition;
	HiddenOption.ShowConditions.Add(FInstancedStruct::Make(UnsatisfiedItemCondition));
	Node.Options.Add(HiddenOption);

	FSDQ_DialogueOption VisibleOption;
	VisibleOption.OptionText = FText::FromString(TEXT("Visible"));
	Node.Options.Add(VisibleOption);
	Dialogue->GraphNodes.Add(NodeID, Node);
	Dialogue->StartNodeID = NodeID;

	Component->SetDialogueSessionState(Interactor, Dialogue, NodeID);
	Component->RebuildVisibleOptionMapping();

	TestEqual(TEXT("Only one option is visible"), Component->GetVisibleOptionGuids().Num(), 1);
	TestEqual(TEXT("Visible slot zero maps to source option one"),
		Component->ResolveVisibleOptionSourceIndex(0),
		1);
	TestTrue(TEXT("Visible slot stores the stable second option GUID"),
		Component->GetVisibleOptionGuid(0) == Dialogue->ResolveOptionGuid(NodeID, 1));

	World->DestroyWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueOptionPathCollectsAutoSkipBatchTest,
	"SimpleDialogue_Quest.DialogueComponent.OptionPathCollectsAutoSkipBatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueOptionPathCollectsAutoSkipBatchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	AActor* Speaker = World->SpawnActor<AActor>();
	APawn* Interactor = World->SpawnActor<APawn>();
	USDQ_DialogueComponent* Component =
		NewObject<USDQ_DialogueComponent>(Speaker, TEXT("ResolvedPathDialogue"));
	USDQ_PlayerQuestComponent* PlayerQuestComponent =
		NewObject<USDQ_PlayerQuestComponent>(Interactor, TEXT("ResolvedPathPlayerQuest"));
	PlayerQuestComponent->RegisterComponent();
	Interactor->AddOwnedComponent(PlayerQuestComponent);
	USDQ_DialogueAsset* Dialogue =
		NewObject<USDQ_DialogueAsset>(GetTransientPackage(), TEXT("SDQ_ResolvedPathAsset"));

	const FName StartID(TEXT("Start"));
	const FName AutoOneID(TEXT("AutoOne"));
	const FName AutoTwoID(TEXT("AutoTwo"));
	const FName PresentedID(TEXT("Presented"));
	USDQ_NPCDefinition* BlacksmithDef =
		NewObject<USDQ_NPCDefinition>(GetTransientPackage(), TEXT("SDQ_ResolvedPathBlacksmithDef"));
	BlacksmithDef->NPCTag = SDQ_Tags::NPC::Blacksmith;
	FSDQ_Action_AddRelationship AuthorityAction;
	AuthorityAction.NPCDef = BlacksmithDef;
	AuthorityAction.Amount = 5;
	FSDQ_Action_PrintLog OwningClientAction;

	FSDQ_DialogueNode StartNode;
	FSDQ_DialogueOption Option;
	Option.NextNodeID = AutoOneID;
	Option.OnSelectActions.Add(FInstancedStruct::Make(AuthorityAction));
	StartNode.Options.Add(Option);
	Dialogue->GraphNodes.Add(StartID, StartNode);

	FSDQ_DialogueNode AutoOneNode;
	AutoOneNode.bAutoSkip = true;
	AutoOneNode.NextNodeID = AutoTwoID;
	AutoOneNode.OnEnterActions.Add(FInstancedStruct::Make(AuthorityAction));
	Dialogue->GraphNodes.Add(AutoOneID, AutoOneNode);

	FSDQ_DialogueNode AutoTwoNode;
	AutoTwoNode.bAutoSkip = true;
	AutoTwoNode.NextNodeID = PresentedID;
	AutoTwoNode.bMarkAssetAsPlayed = true;
	AutoTwoNode.OnEnterActions.Add(FInstancedStruct::Make(AuthorityAction));
	Dialogue->GraphNodes.Add(AutoTwoID, AutoTwoNode);

	FSDQ_DialogueNode PresentedNode;
	PresentedNode.OnEnterActions.Add(FInstancedStruct::Make(OwningClientAction));
	Dialogue->GraphNodes.Add(PresentedID, PresentedNode);
	Dialogue->StartNodeID = StartID;

	FSDQ_ResolvedDialoguePath Path;
	FText FailureReason;
	const bool bResolved = Component->ResolveDialogueOptionPath(
		Dialogue,
		Dialogue->ResolveNodeGuid(StartID),
		Dialogue->ResolveOptionGuid(StartID, 0),
		Interactor,
		Path,
		FailureReason);

	TestTrue(TEXT("Option path resolves"), bResolved);
	TestEqual(TEXT("Option and all entered-node actions are collected before execution"),
		Path.Actions.Num(),
		4);
	TestEqual(TEXT("Auto-skip chain enters three nodes"), Path.EnteredNodeGuids.Num(), 3);
	TestTrue(TEXT("Path resolves the final presented node"),
		Path.PresentedNodeGuid == Dialogue->ResolveNodeGuid(PresentedID));
	TestTrue(TEXT("Path carries mark-as-played intent to the authority"),
		Path.bMarkDialoguePlayed);
	TestFalse(TEXT("Path does not end the dialogue"), Path.bEndsDialogue);

	Component->SetDialogueSessionState(Interactor, Dialogue, StartID);
	const FGuid SessionGuid = FGuid::NewGuid();
	Component->SetCurrentDialogueSessionGuid(SessionGuid);
	const FSDQ_ActionBatchResult AuthorityResult = Component->ExecuteResolvedDialoguePath(
		Path,
		ESDQ_ActionExecutionDomain::Authority,
		SessionGuid);
	TestTrue(TEXT("Entire auto-skip authority batch preflights and executes"),
		AuthorityResult.bSucceeded);
	TestEqual(TEXT("All three authority actions in the auto-skip path execute exactly once"),
		PlayerQuestComponent->GetRelationship(BlacksmithDef->NPCTag), 15);

	const FSDQ_ActionBatchResult OwningClientResult = Component->ExecuteResolvedDialoguePath(
		Path,
		ESDQ_ActionExecutionDomain::OwningClient,
		SessionGuid);
	TestTrue(TEXT("Owning-client half of the same auto-skip batch executes"),
		OwningClientResult.bSucceeded);
	TestEqual(TEXT("Owning-client execution never replays authority actions"),
		PlayerQuestComponent->GetRelationship(BlacksmithDef->NPCTag), 15);

	World->DestroyWorld(true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
