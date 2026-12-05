// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Actors/EGA_ProvingGroundsBuilder.h"
#include "Actors/EGA_TavernSandboxActors.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/EGA_SandboxArenaManager.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "SmartObjectComponent.h"
#include "SmartObjectSubsystem.h"
#include "Solvers/EGA_PromptAssembler.h"
#include "Solvers/EGA_SovereigntyGateSolver.h"
#include "Stubs/EGA_PortStubs.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"
#include "UObject/StrongObjectPtr.h"

namespace EGA_SmartObjectTestUtils
{
	static constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

	struct FEGA_ScopedSmartObjectTestWorld final
	{
		TStrongObjectPtr<UGameInstance> TestGI;
		UWorld* TestWorld = nullptr;
		UEGA_MemorySubsystem* MemSub = nullptr;
		UEGA_HarnessWorldSubsystem* HarnessSub = nullptr;
		UEGA_MCPBridgeSubsystem* MCPBridgeSub = nullptr;
		FString TempTestDir;
		bool bRegisteredWorldContext = false;

		bool Initialize()
		{
			if (!GEngine) return false;

			const FString GuidToken = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			TempTestDir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / (TEXT("EGA/Tests_SmartObject_") + GuidToken));

			UGameInstance* CreatedGI = NewObject<UGameInstance>(GEngine);
			if (!CreatedGI) return false;

			TestGI.Reset(CreatedGI);
			TestGI->Init();

			MemSub = UEGA_MemorySubsystem::Get(TestGI.Get());
			if (!MemSub) return false;

			IFileManager::Get().MakeDirectory(*(TempTestDir / TEXT("DB")), true);
			if (!MemSub->StartIsolatedSession(TempTestDir / TEXT("DB/SmartObjectTest.db"))) return false;

			const FName UniqueWorldName(*FString::Printf(TEXT("EGA_SmartObjectWorld_%s"), *GuidToken));
			TestWorld = UWorld::CreateWorld(EWorldType::Game, false, UniqueWorldName, GetTransientPackage());
			if (!TestWorld) return false;

			TestWorld->SetGameInstance(TestGI.Get());
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.OwningGameInstance = TestGI.Get();
			WorldContext.SetCurrentWorld(TestWorld);
			bRegisteredWorldContext = true;
			TestWorld->InitializeActorsForPlay(FURL());
			TestWorld->BeginPlay();

			HarnessSub = TestWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();
			MCPBridgeSub = TestWorld->GetSubsystem<UEGA_MCPBridgeSubsystem>();
			return HarnessSub != nullptr && MCPBridgeSub != nullptr;
		}

		~FEGA_ScopedSmartObjectTestWorld()
		{
			if (MCPBridgeSub)
			{
				MCPBridgeSub->OnMCPIntentApproved.Clear();
				MCPBridgeSub->OnMCPToolCallRejected.Clear();
				MCPBridgeSub->ClearToolHandlers();
				MCPBridgeSub = nullptr;
			}
			if (HarnessSub)
			{
				HarnessSub->ClearDynamicSkillCandidates();
				HarnessSub = nullptr;
			}
			if (TestWorld)
			{
				if (bRegisteredWorldContext && GEngine)
				{
					GEngine->DestroyWorldContext(TestWorld);
					bRegisteredWorldContext = false;
				}
				TestWorld->DestroyWorld(false);
				TestWorld = nullptr;
			}
			if (MemSub)
			{
				MemSub->CloseSession();
				MemSub = nullptr;
			}
			if (TestGI.IsValid())
			{
				TestGI->Shutdown();
				TestGI.Reset();
			}
			if (!TempTestDir.IsEmpty())
			{
				IFileManager::Get().DeleteDirectory(*TempTestDir, false, true);
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_SmartObjectSlotAndProfessionGateTest,
	"EmbodiedGameAgent.SmartObjects.SlotLifecycleAndProfessionGate",
	EGA_SmartObjectTestUtils::TestFlags)

bool FEGA_SmartObjectSlotAndProfessionGateTest::RunTest(const FString& Parameters)
{
	EGA_SmartObjectTestUtils::FEGA_ScopedSmartObjectTestWorld Rig;
	TestTrue(TEXT("Test world initialized"), Rig.Initialize());
	if (!Rig.TestWorld) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AEGA_ProvingGroundsBuilder* Builder = Rig.TestWorld->SpawnActor<AEGA_ProvingGroundsBuilder>(
		AEGA_ProvingGroundsBuilder::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	AEGA_SandboxArenaManager* Arena = Rig.TestWorld->SpawnActor<AEGA_SandboxArenaManager>(
		AEGA_SandboxArenaManager::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	TestNotNull(TEXT("Builder spawned"), Builder);
	TestNotNull(TEXT("Arena spawned"), Arena);
	if (!Builder || !Arena) return false;

	Builder->BuildProvingGrounds();
	TestTrue(TEXT("Arena bound to ProvingGroundsBuilder"), Arena->BindToProvingGroundsBuilder(Builder));

	AEGA_TavernNPCCharacter* Owen = Builder->GetCraftsmanOwenNPC();
	AEGA_TavernNPCCharacter* Leo = Builder->GetApprenticeLeoNPC();
	AEGA_SandboxSmartObjectPropActor* Chair = Builder->GetZone6ChairProp();
	AEGA_SandboxSmartObjectPropActor* Bed = Builder->GetZone6BedProp();
	AEGA_SandboxSmartObjectPropActor* Door = Builder->GetZone6DoorProp();
	AEGA_SandboxSmartObjectPropActor* Workbench = Builder->GetZone6WorkbenchProp();

	TestNotNull(TEXT("Zone 6 Owen spawned"), Owen);
	TestNotNull(TEXT("Zone 6 Leo spawned"), Leo);
	TestNotNull(TEXT("Zone 6 Chair spawned"), Chair);
	TestNotNull(TEXT("Zone 6 Bed spawned"), Bed);
	TestNotNull(TEXT("Zone 6 Door spawned"), Door);
	TestNotNull(TEXT("Zone 6 Workbench spawned"), Workbench);
	if (!Owen || !Leo || !Chair || !Bed || !Door || !Workbench) return false;

	UEGA_AgentComponent* OwenAgent = Owen->GetAgentComponent();
	UEGA_AgentComponent* LeoAgent = Leo->GetAgentComponent();
	UEGA_SmartObjectAffordanceComponent* ChairAff = Chair->GetAffordanceComponent();
	UEGA_SmartObjectAffordanceComponent* DoorAff = Door->GetAffordanceComponent();
	UEGA_SmartObjectAffordanceComponent* BenchAff = Workbench->GetAffordanceComponent();
	TestNotNull(TEXT("OwenAgent valid"), OwenAgent);
	TestNotNull(TEXT("LeoAgent valid"), LeoAgent);
	TestNotNull(TEXT("ChairAff valid"), ChairAff);
	TestNotNull(TEXT("DoorAff valid"), DoorAff);
	TestNotNull(TEXT("BenchAff valid"), BenchAff);
	if (!OwenAgent || !LeoAgent || !ChairAff || !DoorAff || !BenchAff) return false;

	// 1) Real UE 5.9 USmartObjectSubsystem registration + claim + contention + MarkSlotAsFree
	TestTrue(TEXT("Chair registered in UE 5.9 SmartObjectSubsystem"), ChairAff->EnsureRuntimeSmartObjectRegistered());
	USmartObjectSubsystem* SOSub = USmartObjectSubsystem::GetCurrent(Rig.TestWorld);
	TestNotNull(TEXT("USmartObjectSubsystem present in test world"), SOSub);

	FSmartObjectClaimHandle LeoClaim;
	FTransform SlotTx;
	FString FailReason;
	TestTrue(TEXT("Leo claims Chair_Oak_01"), ChairAff->TryClaimAndOccupySlot(Leo, TEXT("sit"), LeoClaim, SlotTx, FailReason));
	LeoAgent->BindActiveSmartObjectClaim(ChairAff, LeoClaim, EEGA_NPCPosture::Sitting);
	TestTrue(TEXT("Chair marked occupied"), ChairAff->IsOccupied());
	TestEqual(TEXT("Leo posture is Sitting"), LeoAgent->GetReplicatedPosture(), EEGA_NPCPosture::Sitting);
	TestEqual(TEXT("Leo active SmartObjectId is Chair_Oak_01"), LeoAgent->GetReplicatedActiveSmartObjectId(), FName(TEXT("Chair_Oak_01")));

	if (SOSub && Chair->GetSmartObjectComponent() && Chair->GetSmartObjectComponent()->GetRegisteredHandle().IsValid())
	{
		TArray<FSmartObjectSlotHandle> Slots;
		SOSub->GetAllSlots(Chair->GetSmartObjectComponent()->GetRegisteredHandle(), Slots);
		TestTrue(TEXT("Chair has >= 1 UE SmartObject slot"), Slots.Num() >= 1);
		if (Slots.Num() > 0)
		{
			TestFalse(TEXT("Occupied UE SmartObject slot cannot be claimed by second NPC"), SOSub->CanBeClaimed(Slots[0]));
		}
	}

	// Second NPC (Owen) attempting to sit on occupied chair MUST fail with SmartObject_Slot_Occupied
	FSmartObjectClaimHandle OwenChairClaim;
	FString ConflictReason;
	TestFalse(TEXT("Owen rejected from occupied Chair_Oak_01"), ChairAff->TryClaimAndOccupySlot(Owen, TEXT("sit"), OwenChairClaim, SlotTx, ConflictReason));
	TestEqual(TEXT("Conflict reason is SmartObject_Slot_Occupied"), ConflictReason, FString(TEXT("SmartObject_Slot_Occupied")));

	// Release via MarkSlotAsFree -> Owen can now claim it
	TestTrue(TEXT("Leo releases Chair_Oak_01 via MarkSlotAsFree"), LeoAgent->ReleaseActiveSmartObjectClaim());
	TestFalse(TEXT("Chair is free after release"), ChairAff->IsOccupied());
	TestEqual(TEXT("Leo restored to Standing"), LeoAgent->GetReplicatedPosture(), EEGA_NPCPosture::Standing);

	TestTrue(TEXT("Owen claims Chair_Oak_01 after release"), ChairAff->TryClaimAndOccupySlot(Owen, TEXT("sit"), OwenChairClaim, SlotTx, ConflictReason));
	OwenAgent->BindActiveSmartObjectClaim(ChairAff, OwenChairClaim, EEGA_NPCPosture::Sitting);

	// 2) Profession-Restricted SmartObject Gate (Workbench_Craft_01 requires Knowledge_MasterCraftsman)
	TestFalse(TEXT("Leo lacks MasterCraftsman profession tag"), BenchAff->DoesActorHaveRequiredProfession(Leo));
	TestTrue(TEXT("Owen has MasterCraftsman profession tag"), BenchAff->DoesActorHaveRequiredProfession(Owen));

	FSmartObjectClaimHandle LeoBenchClaim;
	FString LeoBenchFail;
	TestFalse(TEXT("Leo hard-rejected from Workbench_Craft_01"), BenchAff->TryClaimAndOccupySlot(Leo, TEXT("work"), LeoBenchClaim, SlotTx, LeoBenchFail));
	TestEqual(TEXT("Rejection reason is Unauthorized_Profession_SmartObject"), LeoBenchFail, FString(TEXT("Unauthorized_Profession_SmartObject")));

	// Slot 6 prompt summaries MUST clearly distinguish authorized vs unauthorized profession status
	const TArray<FString> LeoAffordances = LeoAgent->GatherNearbySmartObjectAffordances(2000.0f, 8);
	const TArray<FString> OwenAffordances = OwenAgent->GatherNearbySmartObjectAffordances(2000.0f, 8);
	bool bLeoSawRestricted = false;
	for (const FString& Line : LeoAffordances)
	{
		if (Line.Contains(TEXT("Workbench_Craft_01")) && Line.Contains(TEXT("专职受限")) && Line.Contains(TEXT("无权操作")))
		{
			bLeoSawRestricted = true;
		}
	}
	bool bOwenSawAuthorized = false;
	for (const FString& Line : OwenAffordances)
	{
		if (Line.Contains(TEXT("Workbench_Craft_01")) && Line.Contains(TEXT("专职权限已认证")) && !Line.Contains(TEXT("无权操作")))
		{
			bOwenSawAuthorized = true;
		}
	}
	TestTrue(TEXT("Leo Slot 6 marks Workbench_Craft_01 as [专职受限...无权操作]"), bLeoSawRestricted);
	TestTrue(TEXT("Owen Slot 6 marks Workbench_Craft_01 as [专职权限已认证]"), bOwenSawAuthorized);

	// Owen claims Workbench -> succeeds AND auto-releases his previous Chair_Oak_01 claim!
	FSmartObjectClaimHandle OwenBenchClaim;
	FString OwenBenchFail;
	TestTrue(TEXT("Owen allowed to occupy Workbench_Craft_01"), BenchAff->TryClaimAndOccupySlot(Owen, TEXT("work"), OwenBenchClaim, SlotTx, OwenBenchFail));
	OwenAgent->BindActiveSmartObjectClaim(BenchAff, OwenBenchClaim, EEGA_NPCPosture::Working);
	TestEqual(TEXT("Owen posture is Working"), OwenAgent->GetReplicatedPosture(), EEGA_NPCPosture::Working);
	TestEqual(TEXT("Owen active SmartObjectId is Workbench_Craft_01"), OwenAgent->GetReplicatedActiveSmartObjectId(), FName(TEXT("Workbench_Craft_01")));
	TestFalse(TEXT("Owen auto-released Chair_Oak_01 when switching to Workbench_Craft_01"), ChairAff->IsOccupied());

	// 3) Courtyard Door open / close / locked gate
	FSmartObjectClaimHandle DoorClaim;
	FString DoorFail;
	TestFalse(TEXT("Door initially closed"), DoorAff->bIsOpen);
	TestTrue(TEXT("Door open succeeds when unlocked"), DoorAff->TryClaimAndOccupySlot(Leo, TEXT("open"), DoorClaim, SlotTx, DoorFail));
	TestTrue(TEXT("Door is now open"), DoorAff->bIsOpen);
	TestTrue(TEXT("Door close succeeds"), DoorAff->TryClaimAndOccupySlot(Leo, TEXT("close"), DoorClaim, SlotTx, DoorFail));
	TestFalse(TEXT("Door is now closed"), DoorAff->bIsOpen);

	TestTrue(TEXT("Zone 6 door lock pedestal locks door"), Arena->ExecuteShowcasePedestalAction(EEGA_PedestalActionType::ToggleZone6DoorLock, nullptr));
	TestTrue(TEXT("Door is now locked"), DoorAff->bIsLocked);
	// Epistemic anti-omniscience: distant NPCs MUST NOT see internal lock state in Slot 6 before physically trying the handle!
	const FString LockedDoorPromptSummary = DoorAff->DescribeAffordanceForPrompt(Owen, 450.0f);
	TestTrue(TEXT("Locked closed door appears visually closed in Slot 6"), LockedDoorPromptSummary.Contains(TEXT("已关闭")));
	TestFalse(TEXT("Locked door does NOT omnisciently leak [已上锁] to Slot 6"), LockedDoorPromptSummary.Contains(TEXT("已上锁")));
	TestFalse(TEXT("Door open blocked when locked"), DoorAff->TryClaimAndOccupySlot(Owen, TEXT("open"), DoorClaim, SlotTx, DoorFail));
	TestEqual(TEXT("Locked door reason is SmartObject_Door_Locked"), DoorFail, FString(TEXT("SmartObject_Door_Locked")));

	OwenAgent->ReleaseActiveSmartObjectClaim();

	// 4) Zone 2 pre-murder anti-spoiler check: neither Mara nor Guard Roderick holds Knowledge_MurderClue at spawn!
	if (AEGA_TavernNPCCharacter* Mara = Builder->GetWitnessMaraNPC(); IsValid(Mara) && IsValid(Mara->GetAgentComponent()))
	{
		TestFalse(TEXT("Mara does NOT hold Knowledge_MurderClue before murder triggers"),
			Mara->GetAgentComponent()->AuthorizedKnowledgeTags.HasTag(EGA_Tags::Knowledge_MurderClue));
	}
	if (AEGA_TavernNPCCharacter* Roderick = Builder->GetGuardRoderickNPC(); IsValid(Roderick) && IsValid(Roderick->GetAgentComponent()))
	{
		TestFalse(TEXT("Guard Roderick does NOT hold Knowledge_MurderClue before murder triggers"),
			Roderick->GetAgentComponent()->AuthorizedKnowledgeTags.HasTag(EGA_Tags::Knowledge_MurderClue));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_UniversalEmbodiedActionsAndMCPExtensibilityTest,
	"EmbodiedGameAgent.SmartObjects.UniversalActionsAndMCPExtensibility",
	EGA_SmartObjectTestUtils::TestFlags)

bool FEGA_UniversalEmbodiedActionsAndMCPExtensibilityTest::RunTest(const FString& Parameters)
{
	EGA_SmartObjectTestUtils::FEGA_ScopedSmartObjectTestWorld Rig;
	TestTrue(TEXT("Test world initialized"), Rig.Initialize());
	if (!Rig.TestWorld) return false;

	// 1) Verify ActionPlan synthesis for all 4 universal embodied verbs + Walk/Run gait speed control
	{
		FEGA_IntentPayloadBase MoveBase;
		MoveBase.ToolName = TEXT("MoveTo");
		MoveBase.ItemOrTargetId = TEXT("Door_Courtyard_01");
		MoveBase.ExtraPayloadJson = TEXT("{\"gait\":\"run\"}");
		const FEGA_QueuedActionPlan MovePlan = FEGA_ActionPlanBuilder::BuildPlanFromDispatchedIntent(
			EGA_Tags::StateTreeEvent_Intent_MoveTo,
			FInstancedStruct::Make(MoveBase));
		bool bFoundRunMoveStep = false;
		for (const FEGA_ActionStep& Step : MovePlan.Steps)
		{
			if (Step.StepType == EEGA_ActionStepType::MoveTo && Step.bOverrideMovementGait && Step.MovementGait == EEGA_MovementGait::Run)
			{
				bFoundRunMoveStep = true;
			}
		}
		TestTrue(TEXT("MoveTo(gait=run) synthesizes Run gait override step"), bFoundRunMoveStep);
	}

	{
		FEGA_IntentPayloadBase UseBase;
		UseBase.ToolName = TEXT("UseSmartObject");
		UseBase.ItemOrTargetId = TEXT("Chair_Oak_01");
		UseBase.ExtraPayloadJson = TEXT("{\"action\":\"sit\",\"gait\":\"walk\"}");
		const FEGA_QueuedActionPlan SitPlan = FEGA_ActionPlanBuilder::BuildPlanFromDispatchedIntent(
			EGA_Tags::StateTreeEvent_Intent_UseSmartObject,
			FInstancedStruct::Make(UseBase));
		TestTrue(TEXT("UseSmartObject(sit) has 3 steps (Resolve -> MoveTo -> ClaimAndUse)"), SitPlan.Steps.Num() == 3);
		if (SitPlan.Steps.Num() == 3)
		{
			TestEqual(TEXT("Step 2 is ClaimAndUseSmartObject"), SitPlan.Steps[2].StepType, EEGA_ActionStepType::ClaimAndUseSmartObject);
			TestEqual(TEXT("Step 2 action is sit"), SitPlan.Steps[2].RequestedSmartObjectAction, FName(TEXT("sit")));
		}

		FEGA_IntentPayloadBase StandBase;
		StandBase.ToolName = TEXT("UseSmartObject");
		StandBase.ItemOrTargetId = TEXT("Chair_Oak_01");
		StandBase.ExtraPayloadJson = TEXT("{\"action\":\"stand_up\"}");
		const FEGA_QueuedActionPlan StandPlan = FEGA_ActionPlanBuilder::BuildPlanFromDispatchedIntent(
			EGA_Tags::StateTreeEvent_Intent_UseSmartObject,
			FInstancedStruct::Make(StandBase));
		TestTrue(TEXT("UseSmartObject(stand_up) synthesizes ReleaseSmartObject -> SetPosture(Standing)"),
			StandPlan.Steps.Num() == 2
			&& StandPlan.Steps[0].StepType == EEGA_ActionStepType::ReleaseSmartObject
			&& StandPlan.Steps[1].StepType == EEGA_ActionStepType::SetPosture
			&& StandPlan.Steps[1].TargetPosture == EEGA_NPCPosture::Standing);
	}

	{
		FEGA_IntentPayloadBase TalkBase;
		TalkBase.ToolName = TEXT("TalkToNPC");
		TalkBase.ItemOrTargetId = TEXT("NPC_ApprenticeLeo");
		TalkBase.ExtraPayloadJson = TEXT("{\"topic\":\"今天工坊进度不错\"}");
		const FEGA_QueuedActionPlan TalkPlan = FEGA_ActionPlanBuilder::BuildPlanFromDispatchedIntent(
			EGA_Tags::StateTreeEvent_Intent_TalkToNPC,
			FInstancedStruct::Make(TalkBase));
		bool bHasSpeakStep = false;
		for (const FEGA_ActionStep& Step : TalkPlan.Steps)
		{
			if (Step.StepType == EEGA_ActionStepType::SpeakToPeerNPC && Step.SpokenMessageOrTopic.Contains(TEXT("工坊进度")))
			{
				bHasSpeakStep = true;
			}
		}
		TestTrue(TEXT("TalkToNPC synthesizes SpeakToPeerNPC step preserving topic"), bHasSpeakStep);
	}

	// Verify Walk / Run speed switching & restoration on AEGA_TavernNPCCharacter
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEGA_TavernNPCCharacter* TestChar = Rig.TestWorld->SpawnActor<AEGA_TavernNPCCharacter>(
		AEGA_TavernNPCCharacter::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	if (IsValid(TestChar) && IsValid(TestChar->GetAgentComponent()) && IsValid(TestChar->GetCharacterMovement()))
	{
		const float BaselineSpeed = TestChar->GetCharacterMovement()->MaxWalkSpeed;
		TestChar->GetAgentComponent()->SetMovementGaitAuthoritative(EEGA_MovementGait::Run);
		TestEqual(TEXT("Run gait raises MaxWalkSpeed to 480"), TestChar->GetCharacterMovement()->MaxWalkSpeed, 480.0f);
		TestChar->GetAgentComponent()->SetMovementGaitAuthoritative(EEGA_MovementGait::Walk);
		TestEqual(TEXT("Walk gait lowers MaxWalkSpeed to 180"), TestChar->GetCharacterMovement()->MaxWalkSpeed, 180.0f);
		TestChar->GetAgentComponent()->RestoreDefaultWalkSpeedAuthoritative();
		TestEqual(TEXT("RestoreDefaultWalkSpeedAuthoritative restores baseline"), TestChar->GetCharacterMovement()->MaxWalkSpeed, BaselineSpeed);
	}

	// 2) Verify Pluggable External MCP Tool Handler (`IEGA_MCPToolHandlerPort`) + `RegisterCapabilityBundle`
	UEGA_SkillDataAsset* CustomCookingSkill = NewObject<UEGA_SkillDataAsset>(GetTransientPackage());
	CustomCookingSkill->SkillTag = EGA_Tags::Skill_UniversalEmbodied;
	CustomCookingSkill->DisplayName = FText::FromString(TEXT("外部插件扩展技能: 烹饪"));
	CustomCookingSkill->SOPInstruction = TEXT("测试外部模块通过 RegisterCapabilityBundle 动态挂载自定义 MCP 工具。");

	FEGA_MCPToolSignature CookToolSig;
	CookToolSig.ToolName = TEXT("Cook_Stew");
	CookToolSig.Description = TEXT("外部餐厅插件注册的炖菜工具。");
	CookToolSig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_UseSmartObject;
	CookToolSig.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	CustomCookingSkill->ToolSignatures = { CookToolSig };

	UEGA_StubMCPToolHandler* Handler = NewObject<UEGA_StubMCPToolHandler>(GetTransientPackage());
	Handler->HandledToolName = TEXT("Cook_Stew");

	Rig.MCPBridgeSub->RegisterCapabilityBundle(CustomCookingSkill, Handler, /*bRegisterAsGlobalDynamicSkill=*/true);
	TestEqual(TEXT("MCPBridge registered 1 external tool handler"), Rig.MCPBridgeSub->GetRegisteredToolHandlerCount(), 1);

	FEGA_MCPToolCallPayload CookCall;
	CookCall.ToolName = TEXT("Cook_Stew");
	CookCall.TargetId = TEXT("Pot_01");
	const TArray<FEGA_MCPToolSignature> ActiveTools = { CookToolSig };

	// 2A) Custom handler rejects validation -> rejected + pushed to @Depth 0!
	Handler->bRejectValidation = true;
	Handler->CustomRejectionReason = TEXT("Missing_Cooking_Pot");
	const FEGA_SovereigntyArbitrationResult RejectedRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		TEXT("NPC_ChefTest"),
		TEXT("Player_1"),
		CookCall,
		ActiveTools,
		nullptr,
		TestChar);
	TestFalse(TEXT("Custom handler validation rejection blocks execution"), RejectedRes.bPermittedToExecute);
	TestTrue(TEXT("Rejection feedback mentions Missing_Cooking_Pot"), RejectedRes.DepthZeroRejectionFeedback.Contains(TEXT("Missing_Cooking_Pot")));

	// 2B) Custom handler injects custom ActionPlanSteps -> approved with custom steps!
	Handler->bRejectValidation = false;
	Handler->bExecuteSynchronously = false;
	Handler->InjectedCustomSteps = { FEGA_ActionPlanBuilder::MakeWaitStep(2.5f) };

	int32 ApprovedBroadcastCount = 0;
	int32 ReceivedStepCount = 0;
	FDelegateHandle ApprovedHandle = Rig.MCPBridgeSub->OnMCPIntentApproved.AddLambda(
		[&ApprovedBroadcastCount, &ReceivedStepCount](FName, FGameplayTag, const FInstancedStruct& Payload)
		{
			++ApprovedBroadcastCount;
			if (const FEGA_IntentPayloadBase* Base = Payload.GetPtr<FEGA_IntentPayloadBase>())
			{
				ReceivedStepCount = Base->ActionPlanSteps.Num();
			}
		});

	const FEGA_SovereigntyArbitrationResult CustomPlanRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		TEXT("NPC_ChefTest"),
		TEXT("Player_1"),
		CookCall,
		ActiveTools,
		nullptr,
		TestChar);
	TestTrue(TEXT("Custom handler plan injection approved"), CustomPlanRes.bPermittedToExecute);
	TestEqual(TEXT("OnMCPIntentApproved broadcast once"), ApprovedBroadcastCount, 1);
	TestEqual(TEXT("Custom handler injected 1 ActionPlanStep"), ReceivedStepCount, 1);

	// 2C) Custom handler executes synchronously -> approved, SyncExecuteCount == 1, NO duplicate StateTree broadcast!
	Handler->bExecuteSynchronously = true;
	const FEGA_SovereigntyArbitrationResult SyncRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		TEXT("NPC_ChefTest"),
		TEXT("Player_1"),
		CookCall,
		ActiveTools,
		nullptr,
		TestChar);
	TestTrue(TEXT("Custom handler synchronous execution approved"), SyncRes.bPermittedToExecute);
	TestEqual(TEXT("Handler executed synchronously once"), Handler->SyncExecuteCount, 1);
	TestEqual(TEXT("Synchronous execution did not broadcast redundant StateTree intent"), ApprovedBroadcastCount, 1);

	Rig.MCPBridgeSub->OnMCPIntentApproved.Remove(ApprovedHandle);

	// 3) Verify Slot 6 prompt assembly renders CurrentBodyPosture + NearbySmartObjects
	FEGA_PromptAssemblyContext PromptCtx;
	PromptCtx.CurrentLocationTag = EGA_Tags::Location_SmartObjectCourtyard;
	PromptCtx.CurrentPostureSummary = TEXT("Sitting(坐姿) | 正在占用SmartObject: Chair_Oak_01");
	PromptCtx.NearbyAffordanceSummaries = {
		TEXT("Chair_Oak_01 (橡木长椅, 0.5m): actions=[sit], status=[你正在使用中]"),
		TEXT("Workbench_Craft_01 (大师工匠台, 4.2m): actions=[use,work], status=[专职受限(需大师工匠资质)-你无权操作]")
	};
	PromptCtx.SanitizedSandwichPlayerInput = TEXT("去操作工匠台");

	const FEGA_FeatureConfig RealisticCfg = FEGA_FeatureConfig::MakeRealisticPreset();
	const FEGA_AssembledPromptBundle Assembled = FEGA_PromptAssembler::AssembleActorDialoguePrompt(PromptCtx, RealisticCfg);
	TestTrue(TEXT("Slot 6 includes CurrentBodyPosture"), Assembled.DynamicTurnSuffix.Contains(TEXT("[CurrentBodyPosture 当前姿态]: Sitting")));
	TestTrue(TEXT("Slot 6 includes NearbySmartObjects header"), Assembled.DynamicTurnSuffix.Contains(TEXT("[NearbySmartObjects 附近可交互物")));
	TestTrue(TEXT("Slot 6 includes restricted Workbench warning"), Assembled.DynamicTurnSuffix.Contains(TEXT("专职受限(需大师工匠资质)-你无权操作")));
	TestTrue(TEXT("Slot 1 includes Epistemic Grounding anti-hallucination rule"), Assembled.StaticCachePrefix.Contains(TEXT("[Epistemic Grounding 严禁无据脑补]")));
	TestTrue(TEXT("Slot 5 empty memory explicitly forbids inventing crimes"), Assembled.DynamicTurnSuffix.Contains(TEXT("严禁无中生有指控眼前人或脑补命案")));
	TestTrue(TEXT("Slot 6 empty appearance uses neutral worldview-agnostic label without hardcoded fantasy terms"),
		Assembled.DynamicTurnSuffix.Contains(TEXT("[InterlocutorAppearance]: Normal"))
		&& !Assembled.DynamicTurnSuffix.Contains(TEXT("兜帽"))
		&& !Assembled.DynamicTurnSuffix.Contains(TEXT("红斗篷")));

	// 4) Verify class-level proactive completion speech policy covers ALL physical embodied MCP plans
	{
		FEGA_IntentPayloadBase FetchBase;
		FetchBase.ToolName = TEXT("Fetch_Ale");
		FetchBase.ItemOrTargetId = TEXT("Ale_Mug");
		FetchBase.bProactiveSpeakOnFailure = true;
		FetchBase.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildFetchCellarAleSteps();
		const FEGA_QueuedActionPlan FetchPlan = FEGA_ActionPlanBuilder::BuildPlanFromDispatchedIntent(
			EGA_Tags::StateTreeEvent_Intent_LeadWay,
			FInstancedStruct::Make(FetchBase));
		TestTrue(TEXT("Fetch_Ale (DataAsset steps) triggers proactive completion speech"),
			FEGA_ActionPlanBuilder::ShouldProactivelySpeakOnCompletion(FetchPlan));

		FEGA_IntentPayloadBase SilentCustomBase = FetchBase;
		SilentCustomBase.ToolName = TEXT("Forge_Sword");
		SilentCustomBase.bProactiveSpeakOnFailure = false;
		const FEGA_QueuedActionPlan SilentCustomPlan = FEGA_ActionPlanBuilder::BuildPlanFromDispatchedIntent(
			EGA_Tags::StateTreeEvent_ActionPlan_Execute,
			FInstancedStruct::Make(SilentCustomBase));
		TestFalse(TEXT("Silent tool opting out via bProactiveSpeakOnFailure=false does NOT override emote with completion speech"),
			FEGA_ActionPlanBuilder::ShouldProactivelySpeakOnCompletion(SilentCustomPlan));

		FEGA_IntentPayloadBase UseChairBase;
		UseChairBase.ToolName = TEXT("UseSmartObject");
		UseChairBase.ItemOrTargetId = TEXT("Chair_Oak_01");
		UseChairBase.ExtraPayloadJson = TEXT("{\"action\":\"sit\"}");
		const FEGA_QueuedActionPlan UseChairPlan = FEGA_ActionPlanBuilder::BuildPlanFromDispatchedIntent(
			EGA_Tags::StateTreeEvent_Intent_UseSmartObject,
			FInstancedStruct::Make(UseChairBase));
		TestTrue(TEXT("UseSmartObject triggers proactive completion speech"),
			FEGA_ActionPlanBuilder::ShouldProactivelySpeakOnCompletion(UseChairPlan));

		FEGA_IntentPayloadBase TradeBase;
		TradeBase.ToolName = TEXT("TradeOffer");
		TradeBase.ItemOrTargetId = TEXT("Iron_Shield");
		const FEGA_QueuedActionPlan TradePlan = FEGA_ActionPlanBuilder::BuildPlanFromDispatchedIntent(
			EGA_Tags::StateTreeEvent_Intent_Trade,
			FInstancedStruct::Make(TradeBase));
		TestFalse(TEXT("Non-physical instant TradeOffer does NOT double-speak on completion"),
			FEGA_ActionPlanBuilder::ShouldProactivelySpeakOnCompletion(TradePlan));

		FEGA_QueuedActionPlan ReturnPlan;
		ReturnPlan.Priority = EEGA_ActionPlanPriority::High_MCP_Command;
		ReturnPlan.ActionName = TEXT("ReturnToWorkStation");
		ReturnPlan.Steps = { FEGA_ActionPlanBuilder::MakeMoveToStep() };
		TestFalse(TEXT("Synthetic ReturnToWorkStation does NOT double-speak after failure speech"),
			FEGA_ActionPlanBuilder::ShouldProactivelySpeakOnCompletion(ReturnPlan));

		const FEGA_QueuedActionPlan TomorrowPlan = FEGA_ActionPlanBuilder::BuildTomorrowGoalPlan(EGA_Tags::Goal_RestockGoods);
		TestFalse(TEXT("Autonomous Normal_TomorrowGoal does NOT speak to absent player"),
			FEGA_ActionPlanBuilder::ShouldProactivelySpeakOnCompletion(TomorrowPlan));

		FEGA_IntentPayloadBase FleeBase;
		FleeBase.ToolName = TEXT("FleeDanger");
		const FEGA_QueuedActionPlan FleePlan = FEGA_ActionPlanBuilder::BuildPlanFromDispatchedIntent(
			EGA_Tags::StateTreeEvent_Intent_Flee,
			FInstancedStruct::Make(FleeBase));
		TestFalse(TEXT("Panic Flee plan does NOT trigger polite completion speech"),
			FEGA_ActionPlanBuilder::ShouldProactivelySpeakOnCompletion(FleePlan));
	}

	// 5) Verify proactive system follow-up does NOT wrap system directives as fake player speech in Slot 8
	{
		FEGA_DialogueTurnRequest ProactiveReq;
		ProactiveReq.NPCId = TEXT("NPC_ProactiveAuditTest");
		ProactiveReq.SubjectKey = TEXT("Player");
		ProactiveReq.CurrentLocationTag = EGA_Tags::Location_SmartObjectCourtyard;
		ProactiveReq.RawPlayerInput = TEXT("系统不应把这句伪装成玩家原话");
		ProactiveReq.AdditionalDepthZero.CustomImperativeText = TEXT("[ActionSucceeded: UseSmartObject, Outcome: Door_Courtyard_01 已开启]");
		ProactiveReq.bIsProactiveSystemFollowup = true;

		FEGA_HarnessTurnResult ProactiveRes;
		Rig.HarnessSub->BeginAsyncPlayerDialogueTurn(ProactiveReq, FEGA_AsyncDialogueTurnCallbacks(), &ProactiveRes);
		TestTrue(TEXT("Proactive followup Slot 8 includes @Depth 0 Directive"),
			ProactiveRes.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("[@Depth 0 Directive]")));
		TestFalse(TEXT("Proactive followup Slot 8 does NOT wrap system text as fake player speech"),
			ProactiveRes.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("[InterlocutorUtterance]:")));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
