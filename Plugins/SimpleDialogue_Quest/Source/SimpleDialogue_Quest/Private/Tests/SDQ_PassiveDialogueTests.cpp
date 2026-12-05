// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SceneComponent.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PassiveDialogueComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "CoreGlobals.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "TimerManager.h"
#include "Types/SDQ_DialogueCondition.h"
#include "Types/SDQ_Tags.h"

namespace
{
	struct FSDQ_PassiveTestWorldScope
	{
		UWorld* World = nullptr;

		explicit FSDQ_PassiveTestWorldScope(const TCHAR* WorldName)
		{
			USDQ_DeveloperSettings::ClearRuntimeConfigOverride();
			World = UWorld::CreateWorld(EWorldType::Game, false, WorldName, GetTransientPackage());
			if (!World) return;
			World->TimeSeconds = 10.0;
			World->UnpausedTimeSeconds = 10.0;
			World->RealTimeSeconds = 10.0;
		}

		~FSDQ_PassiveTestWorldScope()
		{
			USDQ_DeveloperSettings::ClearRuntimeConfigOverride();
			if (World) World->DestroyWorld(true);
		}
	};

	void AdvanceTestWorldTime(UWorld* World, float TotalSeconds, float StepSeconds = 0.1f)
	{
		if (!World || TotalSeconds <= 0.f) return;

		// Prime pending timers in headless non-BegunPlay worlds so newly registered timers activate at current time.
		++GFrameCounter;
		World->GetTimerManager().Tick(0.0f);

		const float SafeStep = FMath::Max(0.02f, StepSeconds);
		float Remaining = TotalSeconds;
		while (Remaining > KINDA_SMALL_NUMBER)
		{
			const float Step = FMath::Min(SafeStep, Remaining);
			++GFrameCounter;
			World->TimeSeconds += Step;
			World->UnpausedTimeSeconds += Step;
			World->RealTimeSeconds += Step;
			World->GetTimerManager().Tick(Step);
			Remaining -= Step;
		}
	}

	APawn* SpawnTestPlayerPawn(
		UWorld* World,
		const FVector& Location,
		USDQ_PlayerQuestComponent*& OutPQC)
	{
		OutPQC = nullptr;
		if (!World) return nullptr;

		APawn* Pawn = World->SpawnActor<APawn>();
		if (!Pawn) return nullptr;

		USceneComponent* Root = NewObject<USceneComponent>(Pawn, TEXT("PlayerTestRoot"));
		Pawn->SetRootComponent(Root);
		Root->RegisterComponent();
		Pawn->SetActorLocation(Location);
		Pawn->SetRole(ROLE_Authority);

		OutPQC = NewObject<USDQ_PlayerQuestComponent>(Pawn, TEXT("PlayerQuestComponent"));
		if (!OutPQC) return nullptr;
		OutPQC->RegisterComponent();
		Pawn->AddOwnedComponent(OutPQC);
		return Pawn;
	}

	AActor* SpawnTestNPC(
		UWorld* World,
		const FVector& Location,
		USDQ_DialogueComponent*& OutDialogueComp,
		USDQ_PassiveDialogueComponent*& OutPassiveComp)
	{
		OutDialogueComp = nullptr;
		OutPassiveComp = nullptr;
		if (!World) return nullptr;

		AActor* NPC = World->SpawnActor<AActor>();
		if (!NPC) return nullptr;

		USceneComponent* Root = NewObject<USceneComponent>(NPC, TEXT("NPCTestRoot"));
		NPC->SetRootComponent(Root);
		Root->RegisterComponent();
		NPC->SetActorLocation(Location);
		NPC->SetRole(ROLE_Authority);

		OutDialogueComp = NewObject<USDQ_DialogueComponent>(NPC, TEXT("DialogueComponent"));
		if (!OutDialogueComp) return nullptr;
		OutDialogueComp->NPCTag = SDQ_Tags::NPC::Blacksmith;
		OutDialogueComp->RegisterComponent();
		NPC->AddOwnedComponent(OutDialogueComp);

		OutPassiveComp = NewObject<USDQ_PassiveDialogueComponent>(NPC, TEXT("PassiveDialogueComponent"));
		if (!OutPassiveComp) return nullptr;
		OutPassiveComp->RegisterComponent();
		NPC->AddOwnedComponent(OutPassiveComp);
		return NPC;
	}

	USDQ_DialogueAsset* MakeTestDialogueAsset(
		const TCHAR* AssetName,
		int32 Priority = 0,
		bool bPlayOnce = false,
		bool bMarkPlayedOnStart = false,
		ESDQ_DialoguePresentationMode PresentationMode = ESDQ_DialoguePresentationMode::Blocking)
	{
		USDQ_DialogueAsset* Asset = NewObject<USDQ_DialogueAsset>(GetTransientPackage(), AssetName);
		if (!Asset) return nullptr;

		Asset->DialogueGuid = FGuid::NewGuid();
		Asset->Priority = Priority;
		Asset->bPlayOnce = bPlayOnce;
		Asset->PresentationMode = PresentationMode;

		const FName StartNodeID(TEXT("StartNode"));
		FSDQ_DialogueNode StartNode;
		StartNode.NodeGuid = FGuid::NewGuid();
		StartNode.bAutoSkip = false;
		StartNode.bMarkAssetAsPlayed = bMarkPlayedOnStart;
		StartNode.DialogueText = FText::FromString(AssetName);

		FSDQ_DialogueOption StayOption;
		StayOption.OptionGuid = FGuid::NewGuid();
		StayOption.OptionText = FText::FromString(TEXT("Acknowledge"));
		StayOption.NextNodeID = NAME_None;
		StartNode.Options.Add(StayOption);

		Asset->GraphNodes.Add(StartNodeID, StartNode);
		Asset->StartNodeID = StartNodeID;
		return Asset;
	}
}

// 1. 验证 PassiveDialogues 触发成功后不会污染 DialogueComp->AvailableDialogues 主动交互池
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSDQ_PassiveDialogue_PoolIsolationTest,
	"SimpleDialogue_Quest.PassiveDialogue.PoolIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_PassiveDialogue_PoolIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FSDQ_PassiveTestWorldScope Scope(TEXT("TestWorld_SDQ_PassivePoolIsolation"));
	if (!TestNotNull(TEXT("World created"), Scope.World)) return false;

	USDQ_PlayerQuestComponent* PQC = nullptr;
	APawn* PlayerPawn = SpawnTestPlayerPawn(Scope.World, FVector::ZeroVector, PQC);
	USDQ_DialogueComponent* DialogueComp = nullptr;
	USDQ_PassiveDialogueComponent* PassiveComp = nullptr;
	AActor* NPC = SpawnTestNPC(Scope.World, FVector(150.f, 0.f, 0.f), DialogueComp, PassiveComp);
	if (!TestNotNull(TEXT("PlayerPawn created"), PlayerPawn) ||
		!TestNotNull(TEXT("PQC created"), PQC) ||
		!TestNotNull(TEXT("NPC created"), NPC) ||
		!TestNotNull(TEXT("DialogueComp created"), DialogueComp) ||
		!TestNotNull(TEXT("PassiveComp created"), PassiveComp)) return false;

	USDQ_DialogueAsset* ActiveAsset = MakeTestDialogueAsset(TEXT("DA_PassiveTest_ActiveCasual"), 10);
	USDQ_DialogueAsset* PassiveAsset = MakeTestDialogueAsset(TEXT("DA_PassiveTest_ForcedPassive"), 100);
	DialogueComp->AvailableDialogues = { ActiveAsset };
	PassiveComp->PassiveDialogues = { PassiveAsset };

	TestEqual(TEXT("Initial AvailableDialogues count is 1"), DialogueComp->AvailableDialogues.Num(), 1);
	TestEqual(TEXT("Initial GetBestDialogue returns active asset"), DialogueComp->GetBestDialogue(PlayerPawn), ActiveAsset);
	TestEqual(TEXT("SelectBestPassiveDialogue returns passive asset"), PassiveComp->SelectBestPassiveDialogue(PlayerPawn), PassiveAsset);

	const ESDQ_PassiveTriggerResult Result = PassiveComp->TryTriggerPassiveDialogue(PlayerPawn);
	TestEqual(TEXT("Passive dialogue triggered"), Result, ESDQ_PassiveTriggerResult::Triggered);
	TestEqual(TEXT("Authoritative session points to NPC DialogueComp"), PQC->GetActiveDialogueComponent(), DialogueComp);
	TestEqual(TEXT("Current dialogue on NPC is PassiveAsset"), DialogueComp->GetCurrentDialogue(), PassiveAsset);

	// 池隔离核心断言：即使 PassiveAsset 优先级更高（100 > 10），也绝不可混入 AvailableDialogues
	TestEqual(TEXT("AvailableDialogues count remains 1 during passive session"), DialogueComp->AvailableDialogues.Num(), 1);
	TestFalse(TEXT("AvailableDialogues does not contain PassiveAsset"), DialogueComp->AvailableDialogues.Contains(PassiveAsset));
	TestEqual(TEXT("GetBestDialogue still returns ActiveAsset"), DialogueComp->GetBestDialogue(PlayerPawn), ActiveAsset);

	DialogueComp->EndDialogue();
	TestNull(TEXT("Authoritative session cleared after EndDialogue"), PQC->GetActiveDialogueComponent());
	TestEqual(TEXT("AvailableDialogues count remains 1 after EndDialogue"), DialogueComp->AvailableDialogues.Num(), 1);
	TestEqual(TEXT("GetBestDialogue still returns ActiveAsset after EndDialogue"), DialogueComp->GetBestDialogue(PlayerPawn), ActiveAsset);
	return true;
}

// 2. 验证 Priority 择优、bPlayOnce 过滤与 TryTriggerSpecificDialogue 指定特定资产触发
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSDQ_PassiveDialogue_PriorityAndSpecificAssetTest,
	"SimpleDialogue_Quest.PassiveDialogue.PriorityAndSpecificAsset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_PassiveDialogue_PriorityAndSpecificAssetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FSDQ_PassiveTestWorldScope Scope(TEXT("TestWorld_SDQ_PassivePriorityAndSpecific"));
	if (!TestNotNull(TEXT("World created"), Scope.World)) return false;

	USDQ_PlayerQuestComponent* PQC = nullptr;
	APawn* PlayerPawn = SpawnTestPlayerPawn(Scope.World, FVector::ZeroVector, PQC);
	USDQ_DialogueComponent* DialogueComp = nullptr;
	USDQ_PassiveDialogueComponent* PassiveComp = nullptr;
	AActor* NPC = SpawnTestNPC(Scope.World, FVector(120.f, 0.f, 0.f), DialogueComp, PassiveComp);
	if (!TestNotNull(TEXT("PlayerPawn created"), PlayerPawn) ||
		!TestNotNull(TEXT("PQC created"), PQC) ||
		!TestNotNull(TEXT("NPC created"), NPC) ||
		!TestNotNull(TEXT("DialogueComp created"), DialogueComp) ||
		!TestNotNull(TEXT("PassiveComp created"), PassiveComp)) return false;

	USDQ_DialogueAsset* LowPriorityAsset = MakeTestDialogueAsset(TEXT("DA_PassiveTest_LowPrio"), 5, false, false);
	USDQ_DialogueAsset* HighPriorityOnceAsset = MakeTestDialogueAsset(TEXT("DA_PassiveTest_HighPrioOnce"), 50, true, true);
	USDQ_DialogueAsset* SpecificAsset = MakeTestDialogueAsset(TEXT("DA_PassiveTest_SpecificOnly"), -20, false, false);

	USDQ_NPCDefinition* BlacksmithDef = NewObject<USDQ_NPCDefinition>(GetTransientPackage(), TEXT("NPCDef_PassiveSpecific"));
	BlacksmithDef->NPCTag = SDQ_Tags::NPC::Blacksmith;
	FSDQ_Condition_Relationship RelCond;
	RelCond.NPCDef = BlacksmithDef;
	RelCond.RequiredValue = 50;
	RelCond.CompareOp = ESDQ_CompareOp::GreaterThanOrEqualTo;
	SpecificAsset->AvailabilityConditions.Add(FInstancedStruct::Make<FSDQ_Condition_Relationship>(RelCond));

	PassiveComp->PassiveDialogues = { LowPriorityAsset, HighPriorityOnceAsset };

	TestEqual(TEXT("Highest priority passive dialogue selected first"),
		PassiveComp->SelectBestPassiveDialogue(PlayerPawn),
		HighPriorityOnceAsset);

	const ESDQ_PassiveTriggerResult FirstResult = PassiveComp->TryTriggerPassiveDialogue(PlayerPawn);
	TestEqual(TEXT("First trigger succeeds"), FirstResult, ESDQ_PassiveTriggerResult::Triggered);
	TestEqual(TEXT("HighPriorityOnceAsset started"), DialogueComp->GetCurrentDialogue(), HighPriorityOnceAsset);
	TestTrue(TEXT("HighPriorityOnceAsset marked as played on PQC"),
		PQC->HasPlayedDialogue(HighPriorityOnceAsset->GetStableDialogueGuid()));

	DialogueComp->EndDialogue();

	// HighPriorityOnceAsset 已触发且 bPlayOnce=true，再次选择应自动回落到 LowPriorityAsset
	TestEqual(TEXT("Played bPlayOnce asset filtered out; LowPriorityAsset selected next"),
		PassiveComp->SelectBestPassiveDialogue(PlayerPawn),
		LowPriorityAsset);

	const ESDQ_PassiveTriggerResult SecondResult = PassiveComp->TryTriggerPassiveDialogue(PlayerPawn, true);
	TestEqual(TEXT("Second trigger with bypass cooldown succeeds"), SecondResult, ESDQ_PassiveTriggerResult::Triggered);
	TestEqual(TEXT("LowPriorityAsset started"), DialogueComp->GetCurrentDialogue(), LowPriorityAsset);

	DialogueComp->EndDialogue();

	// 指定未在 PassiveDialogues 列表中的 SpecificAsset：开启条件评估时因好感度不足（0 < 50）被拒绝；关闭条件评估时强制触发成功
	const ESDQ_PassiveTriggerResult SpecificCondFail =
		PassiveComp->TryTriggerSpecificDialogue(PlayerPawn, SpecificAsset, true, true);
	TestEqual(TEXT("Specific dialogue rejected when unsatisfied condition is evaluated"),
		SpecificCondFail,
		ESDQ_PassiveTriggerResult::RejectedNoValidDialogue);

	const ESDQ_PassiveTriggerResult SpecificBypassCond =
		PassiveComp->TryTriggerSpecificDialogue(PlayerPawn, SpecificAsset, false, true);
	TestEqual(TEXT("Specific dialogue triggers when bEvaluateConditions is false"),
		SpecificBypassCond,
		ESDQ_PassiveTriggerResult::Triggered);
	TestEqual(TEXT("SpecificAsset is active"), DialogueComp->GetCurrentDialogue(), SpecificAsset);
	TestFalse(TEXT("SpecificAsset is not added to AvailableDialogues"),
		DialogueComp->AvailableDialogues.Contains(SpecificAsset));

	DialogueComp->EndDialogue();
	return true;
}

// 3. 验证当帧冷却写入（防 1-RTT 竞态与结束死循环）、bBypassCooldown 与 ResetCooldowns()
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSDQ_PassiveDialogue_CooldownAndResetTest,
	"SimpleDialogue_Quest.PassiveDialogue.CooldownAndReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_PassiveDialogue_CooldownAndResetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FSDQ_PassiveTestWorldScope Scope(TEXT("TestWorld_SDQ_PassiveCooldown"));
	if (!TestNotNull(TEXT("World created"), Scope.World)) return false;

	USDQ_PlayerQuestComponent* PQC = nullptr;
	APawn* PlayerPawn = SpawnTestPlayerPawn(Scope.World, FVector::ZeroVector, PQC);
	USDQ_DialogueComponent* DialogueComp = nullptr;
	USDQ_PassiveDialogueComponent* PassiveComp = nullptr;
	AActor* NPC = SpawnTestNPC(Scope.World, FVector(100.f, 0.f, 0.f), DialogueComp, PassiveComp);
	if (!TestNotNull(TEXT("PlayerPawn created"), PlayerPawn) ||
		!TestNotNull(TEXT("PQC created"), PQC) ||
		!TestNotNull(TEXT("NPC created"), NPC) ||
		!TestNotNull(TEXT("DialogueComp created"), DialogueComp) ||
		!TestNotNull(TEXT("PassiveComp created"), PassiveComp)) return false;

	USDQ_DialogueAsset* PassiveAsset = MakeTestDialogueAsset(TEXT("DA_PassiveTest_Cooldown"), 10);
	PassiveComp->PassiveDialogues = { PassiveAsset };
	PassiveComp->PerPlayerCooldownSeconds = 5.0f;

	TestFalse(TEXT("Player is not on cooldown initially"), PassiveComp->IsPlayerOnCooldown(PlayerPawn));
	TestTrue(TEXT("CanTriggerPassiveDialogue is true initially"), PassiveComp->CanTriggerPassiveDialogue(PlayerPawn, false));

	const ESDQ_PassiveTriggerResult FirstTrigger = PassiveComp->TryTriggerPassiveDialogue(PlayerPawn);
	TestEqual(TEXT("First trigger returns Triggered"), FirstTrigger, ESDQ_PassiveTriggerResult::Triggered);
	TestTrue(TEXT("Cooldown recorded immediately on trigger frame"), PassiveComp->IsPlayerOnCooldown(PlayerPawn));

	// 玩家立刻关闭对话后同帧/冷却期内再次触发，必须返回 RejectedOnCooldown 防止死循环
	DialogueComp->EndDialogue();
	AdvanceTestWorldTime(Scope.World, 1.0f);

	TestTrue(TEXT("Player still on cooldown at +1.0s"), PassiveComp->IsPlayerOnCooldown(PlayerPawn));
	TestFalse(TEXT("CanTriggerPassiveDialogue respects cooldown"), PassiveComp->CanTriggerPassiveDialogue(PlayerPawn, false));
	TestTrue(TEXT("CanTriggerPassiveDialogue with bIgnoreCooldown=true returns true"),
		PassiveComp->CanTriggerPassiveDialogue(PlayerPawn, true));

	const ESDQ_PassiveTriggerResult CooldownReject = PassiveComp->TryTriggerPassiveDialogue(PlayerPawn, false);
	TestEqual(TEXT("Immediate re-trigger returns RejectedOnCooldown"),
		CooldownReject,
		ESDQ_PassiveTriggerResult::RejectedOnCooldown);
	TestNull(TEXT("No session started while on cooldown"), PQC->GetActiveDialogueComponent());

	// bBypassCooldown = true 允许绕过冷却立即触发
	const ESDQ_PassiveTriggerResult BypassTrigger = PassiveComp->TryTriggerPassiveDialogue(PlayerPawn, true);
	TestEqual(TEXT("Bypass cooldown triggers immediately"), BypassTrigger, ESDQ_PassiveTriggerResult::Triggered);
	DialogueComp->EndDialogue();

	// ResetCooldowns() 清空冷却后无需 bypass 即可触发
	TestEqual(TEXT("Still on cooldown before ResetCooldowns"),
		PassiveComp->TryTriggerPassiveDialogue(PlayerPawn, false),
		ESDQ_PassiveTriggerResult::RejectedOnCooldown);
	PassiveComp->ResetCooldowns();
	TestFalse(TEXT("Cooldown cleared after ResetCooldowns"), PassiveComp->IsPlayerOnCooldown(PlayerPawn));
	TestEqual(TEXT("Trigger succeeds after ResetCooldowns"),
		PassiveComp->TryTriggerPassiveDialogue(PlayerPawn, false),
		ESDQ_PassiveTriggerResult::Triggered);

	DialogueComp->EndDialogue();

	// 自然流逝超过 PerPlayerCooldownSeconds (5.0s) 后自动解除冷却
	AdvanceTestWorldTime(Scope.World, 5.5f);
	TestFalse(TEXT("Cooldown naturally expires after 5.5s"), PassiveComp->IsPlayerOnCooldown(PlayerPawn));
	TestEqual(TEXT("Trigger succeeds after natural cooldown expiry"),
		PassiveComp->TryTriggerPassiveDialogue(PlayerPawn, false),
		ESDQ_PassiveTriggerResult::Triggered);

	DialogueComp->EndDialogue();
	return true;
}

// 4. 验证 BusyPolicy = Skip 不打断当前对话会话，切换 ForceInterrupt 后成功接管权威会话
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSDQ_PassiveDialogue_BusyPolicySkipAndInterruptTest,
	"SimpleDialogue_Quest.PassiveDialogue.BusyPolicySkipAndInterrupt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_PassiveDialogue_BusyPolicySkipAndInterruptTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FSDQ_PassiveTestWorldScope Scope(TEXT("TestWorld_SDQ_PassiveSkipInterrupt"));
	if (!TestNotNull(TEXT("World created"), Scope.World)) return false;

	USDQ_PlayerQuestComponent* PQC = nullptr;
	APawn* PlayerPawn = SpawnTestPlayerPawn(Scope.World, FVector::ZeroVector, PQC);

	USDQ_DialogueComponent* DialogueCompA = nullptr;
	USDQ_PassiveDialogueComponent* PassiveCompA = nullptr;
	AActor* NPC_A = SpawnTestNPC(Scope.World, FVector(100.f, -100.f, 0.f), DialogueCompA, PassiveCompA);

	USDQ_DialogueComponent* DialogueCompB = nullptr;
	USDQ_PassiveDialogueComponent* PassiveCompB = nullptr;
	AActor* NPC_B = SpawnTestNPC(Scope.World, FVector(100.f, 100.f, 0.f), DialogueCompB, PassiveCompB);

	if (!TestNotNull(TEXT("PlayerPawn created"), PlayerPawn) ||
		!TestNotNull(TEXT("PQC created"), PQC) ||
		!TestNotNull(TEXT("NPC_A created"), NPC_A) ||
		!TestNotNull(TEXT("NPC_B created"), NPC_B)) return false;

	USDQ_DialogueAsset* ActiveAssetA = MakeTestDialogueAsset(TEXT("DA_PassiveTest_NPC_A_Active"), 10);
	USDQ_DialogueAsset* PassiveAssetB = MakeTestDialogueAsset(TEXT("DA_PassiveTest_NPC_B_Passive"), 20);
	DialogueCompA->AvailableDialogues = { ActiveAssetA };
	PassiveCompB->PassiveDialogues = { PassiveAssetB };

	// 玩家先与 NPC_A 建立权威对话会话
	TestTrue(TEXT("Player starts authoritative dialogue with NPC_A"),
		PQC->BeginAuthoritativeDialogueSession(DialogueCompA, PlayerPawn));
	TestEqual(TEXT("Active speaker is NPC_A"), PQC->GetActiveDialogueSpeaker(), NPC_A);
	TestEqual(TEXT("NPC_A current dialogue is ActiveAssetA"), DialogueCompA->GetCurrentDialogue(), ActiveAssetA);

	// NPC_B 在 BusyPolicy = Skip 下触发：必须返回 RejectedBusySkipped 且绝不打断 NPC_A
	PassiveCompB->BusyPolicy = ESDQ_PassiveBusyPolicy::Skip;
	const ESDQ_PassiveTriggerResult SkipResult = PassiveCompB->TryTriggerPassiveDialogue(PlayerPawn);
	TestEqual(TEXT("Skip policy returns RejectedBusySkipped"), SkipResult, ESDQ_PassiveTriggerResult::RejectedBusySkipped);
	TestFalse(TEXT("Skip policy does not enqueue pending request"), PassiveCompB->HasPendingRequestForPlayer(PlayerPawn));
	TestEqual(TEXT("NPC_A remains active dialogue component"), PQC->GetActiveDialogueComponent(), DialogueCompA);
	TestEqual(TEXT("NPC_A current dialogue uninterrupted"), DialogueCompA->GetCurrentDialogue(), ActiveAssetA);
	TestNull(TEXT("NPC_B did not start dialogue"), DialogueCompB->GetCurrentDialogue());

	// 切换 NPC_B 为 BusyPolicy = ForceInterrupt：成功打断 NPC_A 并接管玩家权威会话
	PassiveCompB->BusyPolicy = ESDQ_PassiveBusyPolicy::ForceInterrupt;
	const ESDQ_PassiveTriggerResult InterruptResult = PassiveCompB->TryTriggerPassiveDialogue(PlayerPawn);
	TestEqual(TEXT("ForceInterrupt policy returns Triggered"), InterruptResult, ESDQ_PassiveTriggerResult::Triggered);
	TestEqual(TEXT("NPC_B takes over active dialogue session"), PQC->GetActiveDialogueComponent(), DialogueCompB);
	TestEqual(TEXT("Active speaker switched to NPC_B"), PQC->GetActiveDialogueSpeaker(), NPC_B);
	TestEqual(TEXT("NPC_B current dialogue is PassiveAssetB"), DialogueCompB->GetCurrentDialogue(), PassiveAssetB);
	TestNull(TEXT("NPC_A previous dialogue cleanly ended"), DialogueCompA->GetCurrentDialogue());

	DialogueCompB->EndDialogue();
	return true;
}

// 5. 验证 BusyPolicy = WaitUntilFree 入队等待，并在结束与 NPC_A 的对话且推进 World Timer 后自动启动且清空队列
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSDQ_PassiveDialogue_BusyPolicyWaitUntilFreeTest,
	"SimpleDialogue_Quest.PassiveDialogue.BusyPolicyWaitUntilFree",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_PassiveDialogue_BusyPolicyWaitUntilFreeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FSDQ_PassiveTestWorldScope Scope(TEXT("TestWorld_SDQ_PassiveWaitUntilFree"));
	if (!TestNotNull(TEXT("World created"), Scope.World)) return false;

	USDQ_PlayerQuestComponent* PQC = nullptr;
	APawn* PlayerPawn = SpawnTestPlayerPawn(Scope.World, FVector::ZeroVector, PQC);

	USDQ_DialogueComponent* DialogueCompA = nullptr;
	USDQ_PassiveDialogueComponent* PassiveCompA = nullptr;
	AActor* NPC_A = SpawnTestNPC(Scope.World, FVector(120.f, -80.f, 0.f), DialogueCompA, PassiveCompA);

	USDQ_DialogueComponent* DialogueCompB = nullptr;
	USDQ_PassiveDialogueComponent* PassiveCompB = nullptr;
	AActor* NPC_B = SpawnTestNPC(Scope.World, FVector(120.f, 80.f, 0.f), DialogueCompB, PassiveCompB);

	if (!TestNotNull(TEXT("PlayerPawn created"), PlayerPawn) ||
		!TestNotNull(TEXT("PQC created"), PQC) ||
		!TestNotNull(TEXT("NPC_A created"), NPC_A) ||
		!TestNotNull(TEXT("NPC_B created"), NPC_B)) return false;

	USDQ_DialogueAsset* ActiveAssetA = MakeTestDialogueAsset(TEXT("DA_PassiveTest_Wait_NPCA"), 10);
	USDQ_DialogueAsset* PassiveAssetB = MakeTestDialogueAsset(TEXT("DA_PassiveTest_Wait_NPCB"), 30);
	DialogueCompA->AvailableDialogues = { ActiveAssetA };
	PassiveCompB->PassiveDialogues = { PassiveAssetB };
	PassiveCompB->BusyPolicy = ESDQ_PassiveBusyPolicy::WaitUntilFree;

	TestTrue(TEXT("Player starts active dialogue with NPC_A"),
		PQC->BeginAuthoritativeDialogueSession(DialogueCompA, PlayerPawn));

	const ESDQ_PassiveTriggerResult QueueResult = PassiveCompB->TryTriggerPassiveDialogue(PlayerPawn);
	TestEqual(TEXT("WaitUntilFree returns QueuedWaitingForFree while player is busy"),
		QueueResult,
		ESDQ_PassiveTriggerResult::QueuedWaitingForFree);
	TestTrue(TEXT("HasPendingRequestForPlayer is true after queueing"),
		PassiveCompB->HasPendingRequestForPlayer(PlayerPawn));
	TestEqual(TEXT("NPC_A dialogue is not interrupted while queued"),
		PQC->GetActiveDialogueComponent(),
		DialogueCompA);

	// 玩家仍在与 NPC_A 对话期间推进 Timer，NPC_B 继续安静排队不抢占
	AdvanceTestWorldTime(Scope.World, 0.5f);
	TestEqual(TEXT("NPC_A still owns session while player has not ended dialogue"),
		PQC->GetActiveDialogueComponent(),
		DialogueCompA);
	TestTrue(TEXT("Request remains pending while player is still busy"),
		PassiveCompB->HasPendingRequestForPlayer(PlayerPawn));

	// 玩家结束与 NPC_A 的对话并推进 World Timer，NPC_B 自动接续启动且队列清空
	DialogueCompA->EndDialogue();
	TestNull(TEXT("Session free immediately after NPC_A EndDialogue"), PQC->GetActiveDialogueComponent());

	AdvanceTestWorldTime(Scope.World, 0.5f);

	TestEqual(TEXT("NPC_B passive dialogue automatically started after timer tick"),
		PQC->GetActiveDialogueComponent(),
		DialogueCompB);
	TestEqual(TEXT("NPC_B is playing PassiveAssetB"), DialogueCompB->GetCurrentDialogue(), PassiveAssetB);
	TestFalse(TEXT("Pending request cleared once NPC_B dialogue starts"),
		PassiveCompB->HasPendingRequestForPlayer(PlayerPawn));

	DialogueCompB->EndDialogue();
	return true;
}

// 6. 验证 NonBlocking 被动对话超出 NonBlockingResumeDistance 时返回 RejectedOutOfRange，以及 CancelPendingRequestsForPlayer 取消排队
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSDQ_PassiveDialogue_NonBlockingRangeAndCancelTest,
	"SimpleDialogue_Quest.PassiveDialogue.NonBlockingRangeAndCancel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_PassiveDialogue_NonBlockingRangeAndCancelTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FSDQ_PassiveTestWorldScope Scope(TEXT("TestWorld_SDQ_PassiveNonBlockingRangeCancel"));
	if (!TestNotNull(TEXT("World created"), Scope.World)) return false;

	USDQ_PlayerQuestComponent* PQC = nullptr;
	APawn* PlayerPawn = SpawnTestPlayerPawn(Scope.World, FVector(900.f, 0.f, 0.f), PQC);

	USDQ_DialogueComponent* DialogueCompA = nullptr;
	USDQ_PassiveDialogueComponent* PassiveCompA = nullptr;
	AActor* NPC_A = SpawnTestNPC(Scope.World, FVector(500.f, 0.f, 0.f), DialogueCompA, PassiveCompA);

	USDQ_DialogueComponent* DialogueCompB = nullptr;
	USDQ_PassiveDialogueComponent* PassiveCompB = nullptr;
	AActor* NPC_B = SpawnTestNPC(Scope.World, FVector::ZeroVector, DialogueCompB, PassiveCompB);

	if (!TestNotNull(TEXT("PlayerPawn created"), PlayerPawn) ||
		!TestNotNull(TEXT("PQC created"), PQC) ||
		!TestNotNull(TEXT("NPC_A created"), NPC_A) ||
		!TestNotNull(TEXT("NPC_B created"), NPC_B)) return false;

	USDQ_DialogueAsset* ActiveAssetA = MakeTestDialogueAsset(TEXT("DA_PassiveTest_Range_ActiveA"), 10);
	DialogueCompA->AvailableDialogues = { ActiveAssetA };

	USDQ_DialogueAsset* NonBlockingAssetB = MakeTestDialogueAsset(
		TEXT("DA_PassiveTest_Range_NonBlockingB"),
		20,
		false,
		false,
		ESDQ_DialoguePresentationMode::NonBlocking);
	NonBlockingAssetB->NonBlockingBreakDistance = 800.f;
	NonBlockingAssetB->NonBlockingResumeDistance = 650.f;
	PassiveCompB->PassiveDialogues = { NonBlockingAssetB };
	PassiveCompB->MaxTriggerDistance = 0.0f;

	// 玩家位于 900cm > NonBlockingResumeDistance (650cm)，必须返回 RejectedOutOfRange
	const ESDQ_PassiveTriggerResult OutOfRangeResult = PassiveCompB->TryTriggerPassiveDialogue(PlayerPawn);
	TestEqual(TEXT("NonBlocking passive dialogue beyond NonBlockingResumeDistance returns RejectedOutOfRange"),
		OutOfRangeResult,
		ESDQ_PassiveTriggerResult::RejectedOutOfRange);
	TestNull(TEXT("No session started when out of NonBlocking resume range"), PQC->GetActiveDialogueComponent());

	// 玩家走近至 500cm <= 650cm 后正常触发 NonBlocking 被动对话
	PlayerPawn->SetActorLocation(FVector(500.f, 0.f, 0.f));
	const ESDQ_PassiveTriggerResult InRangeResult = PassiveCompB->TryTriggerPassiveDialogue(PlayerPawn);
	TestEqual(TEXT("NonBlocking passive dialogue within NonBlockingResumeDistance triggers"),
		InRangeResult,
		ESDQ_PassiveTriggerResult::Triggered);
	TestEqual(TEXT("NonBlockingAssetB is active on NPC_B"), DialogueCompB->GetCurrentDialogue(), NonBlockingAssetB);
	TestTrue(TEXT("Active session is in NonBlocking mode"), DialogueCompB->IsCurrentDialogueNonBlocking());

	DialogueCompB->EndDialogue();
	PassiveCompB->ResetCooldowns();

	// 验证 CancelPendingRequestsForPlayer 取消排队请求后，结束当前对话不会再拉起已取消的请求
	PassiveCompB->BusyPolicy = ESDQ_PassiveBusyPolicy::WaitUntilFree;
	TestTrue(TEXT("Player starts blocking dialogue with NPC_A"),
		PQC->BeginAuthoritativeDialogueSession(DialogueCompA, PlayerPawn));

	TestEqual(TEXT("NPC_B request is queued while player talks to NPC_A"),
		PassiveCompB->TryTriggerPassiveDialogue(PlayerPawn),
		ESDQ_PassiveTriggerResult::QueuedWaitingForFree);
	TestTrue(TEXT("Pending request exists before cancel"), PassiveCompB->HasPendingRequestForPlayer(PlayerPawn));

	PassiveCompB->CancelPendingRequestsForPlayer(PlayerPawn);
	TestFalse(TEXT("Pending request removed immediately by CancelPendingRequestsForPlayer"),
		PassiveCompB->HasPendingRequestForPlayer(PlayerPawn));

	DialogueCompA->EndDialogue();
	AdvanceTestWorldTime(Scope.World, 0.5f);
	TestNull(TEXT("Cancelled passive request does not start after NPC_A dialogue ends"),
		PQC->GetActiveDialogueComponent());
	TestNull(TEXT("NPC_B current dialogue remains null after cancel"), DialogueCompB->GetCurrentDialogue());
	return true;
}

// 7. 验证禁用开关、无效目标、MaxTriggerDistance、OnCanTriggerTargetFilter 原生过滤钩子及队列超时过期
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSDQ_PassiveDialogue_GuardsAndTargetFilterTest,
	"SimpleDialogue_Quest.PassiveDialogue.GuardsAndTargetFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_PassiveDialogue_GuardsAndTargetFilterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FSDQ_PassiveTestWorldScope Scope(TEXT("TestWorld_SDQ_PassiveGuardsFilter"));
	if (!TestNotNull(TEXT("World created"), Scope.World)) return false;

	USDQ_PlayerQuestComponent* PQC = nullptr;
	APawn* PlayerPawn = SpawnTestPlayerPawn(Scope.World, FVector(700.f, 0.f, 0.f), PQC);
	USDQ_DialogueComponent* DialogueComp = nullptr;
	USDQ_PassiveDialogueComponent* PassiveComp = nullptr;
	AActor* NPC = SpawnTestNPC(Scope.World, FVector::ZeroVector, DialogueComp, PassiveComp);
	if (!TestNotNull(TEXT("PlayerPawn created"), PlayerPawn) ||
		!TestNotNull(TEXT("PQC created"), PQC) ||
		!TestNotNull(TEXT("NPC created"), NPC)) return false;

	USDQ_DialogueAsset* BlockingAsset = MakeTestDialogueAsset(TEXT("DA_PassiveTest_GuardsBlocking"), 10);
	PassiveComp->PassiveDialogues = { BlockingAsset };

	// 1) 组件禁用守卫
	PassiveComp->bEnablePassiveDialogue = false;
	TestEqual(TEXT("Disabled component returns RejectedDisabled"),
		PassiveComp->TryTriggerPassiveDialogue(PlayerPawn),
		ESDQ_PassiveTriggerResult::RejectedDisabled);
	PassiveComp->bEnablePassiveDialogue = true;

	// 2) 空目标或无 PQC 的普通 Actor 返回 RejectedInvalidTarget
	TestEqual(TEXT("Null target returns RejectedInvalidTarget"),
		PassiveComp->TryTriggerPassiveDialogue(nullptr),
		ESDQ_PassiveTriggerResult::RejectedInvalidTarget);

	AActor* PlainActor = Scope.World->SpawnActor<AActor>();
	TestEqual(TEXT("Actor without PQC returns RejectedInvalidTarget"),
		PassiveComp->TryTriggerPassiveDialogue(PlainActor),
		ESDQ_PassiveTriggerResult::RejectedInvalidTarget);

	// 3) MaxTriggerDistance 距离阈值守卫（Player 在 700cm > 400cm）
	PassiveComp->MaxTriggerDistance = 400.f;
	TestEqual(TEXT("Blocking dialogue beyond MaxTriggerDistance returns RejectedOutOfRange"),
		PassiveComp->TryTriggerPassiveDialogue(PlayerPawn),
		ESDQ_PassiveTriggerResult::RejectedOutOfRange);
	PassiveComp->MaxTriggerDistance = 0.f;

	// 4) OnCanTriggerTargetFilter 原生钩子返回 false 时走 BusyPolicy，以及队列超时过期
	bool bAllowTarget = false;
	PassiveComp->OnCanTriggerTargetFilter.BindLambda([&bAllowTarget](AActor* TargetActor) -> bool
	{
		(void)TargetActor;
		return bAllowTarget;
	});

	PassiveComp->BusyPolicy = ESDQ_PassiveBusyPolicy::WaitUntilFree;
	PassiveComp->MaxQueueWaitSeconds = 1.0f;
	TestEqual(TEXT("Filter returning false under WaitUntilFree queues request"),
		PassiveComp->TryTriggerPassiveDialogue(PlayerPawn),
		ESDQ_PassiveTriggerResult::QueuedWaitingForFree);
	TestTrue(TEXT("Request queued by target filter"), PassiveComp->HasPendingRequestForPlayer(PlayerPawn));

	// 推进 1.5s > MaxQueueWaitSeconds (1.0s)，队列请求应自动超时移除
	AdvanceTestWorldTime(Scope.World, 1.5f);
	TestFalse(TEXT("Queued request expired after MaxQueueWaitSeconds"),
		PassiveComp->HasPendingRequestForPlayer(PlayerPawn));

	// 再次入队并在未超时（0.3s）内放开过滤钩子，应自动拉起对话
	PassiveComp->MaxQueueWaitSeconds = 10.0f;
	TestEqual(TEXT("Re-queued while filter is false"),
		PassiveComp->TryTriggerPassiveDialogue(PlayerPawn),
		ESDQ_PassiveTriggerResult::QueuedWaitingForFree);
	bAllowTarget = true;
	AdvanceTestWorldTime(Scope.World, 0.5f);
	TestEqual(TEXT("Dialogue started once OnCanTriggerTargetFilter returns true"),
		PQC->GetActiveDialogueComponent(),
		DialogueComp);

	DialogueComp->EndDialogue();
	PassiveComp->OnCanTriggerTargetFilter.Unbind();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
