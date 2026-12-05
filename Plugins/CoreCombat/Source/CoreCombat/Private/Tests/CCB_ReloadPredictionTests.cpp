// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/CCB_CombatComponent.h"
#include "GameFramework/Actor.h"
#include "Tests/CCB_ScopedTestWorld.h"

/**
 * 换弹本地预测生命周期：进入预测 → 服务器静默确认 → 权威完成 → 拒绝回滚 → 无预测时拒绝被忽略。
 * 纯状态机验证（无世界，兜底计时器路径被跳过）。
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ReloadPredictionLifecycleTest,
	"CoreCombat.Reload.PredictionLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ReloadPredictionLifecycleTest::RunTest(const FString& Parameters)
{
	FCCB_ScopedTestWorld TestWorld(TEXT("CCB_ReloadPredLifecycleWorld"));
	if (!TestNotNull(TEXT("TestWorld valid"), TestWorld.Get())) return false;

	AActor* DummyOwner = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("DummyOwner spawned"), DummyOwner)) return false;
	UCCB_CombatComponent* Comp = NewObject<UCCB_CombatComponent>(DummyOwner);
	Comp->RegisterComponent();

	// 初始：有效状态 = 复制值 = Ready
	TestEqual(TEXT("Initial effective state is Ready"),
		Comp->GetWeaponActionState(), ECCB_WeaponActionState::Ready);

	// 1) 进入预测：表现立即切换，复制值保持不动（客户端不得写复制属性）
	Comp->StartLocalReloadPrediction(2.0f);
	TestTrue(TEXT("Prediction active flag set"), Comp->bHasLocalPredictedAction);
	TestEqual(TEXT("Effective state is predicted Reloading"),
		Comp->GetWeaponActionState(), ECCB_WeaponActionState::Reloading);
	TestEqual(TEXT("Replicated member untouched by prediction"),
		Comp->WeaponActionState, ECCB_WeaponActionState::Ready);

	// 2) 服务器确认：复制值 → Reloading，OnRep 静默消费预测（不重复广播）
	Comp->WeaponActionState = ECCB_WeaponActionState::Reloading;
	Comp->OnRep_WeaponActionState(ECCB_WeaponActionState::Ready);
	TestFalse(TEXT("Prediction consumed on confirm"), Comp->bHasLocalPredictedAction);
	TestEqual(TEXT("Effective state follows replicated Reloading"),
		Comp->GetWeaponActionState(), ECCB_WeaponActionState::Reloading);

	// 3) 权威完成：复制值 → Ready，正常路径结束换弹
	Comp->WeaponActionState = ECCB_WeaponActionState::Ready;
	Comp->OnRep_WeaponActionState(ECCB_WeaponActionState::Reloading);
	TestEqual(TEXT("Effective state Ready after authoritative finish"),
		Comp->GetWeaponActionState(), ECCB_WeaponActionState::Ready);

	// 4) 拒绝回滚：再次预测后模拟收到 ClientReloadRejected
	Comp->StartLocalReloadPrediction(2.0f);
	TestTrue(TEXT("Second prediction active"), Comp->bHasLocalPredictedAction);
	Comp->ClientReloadRejected_Implementation(FText::FromString(TEXT("NoReserveAmmo")));
	TestFalse(TEXT("Prediction rolled back on rejection"), Comp->bHasLocalPredictedAction);
	TestEqual(TEXT("Effective state Ready after rejection rollback"),
		Comp->GetWeaponActionState(), ECCB_WeaponActionState::Ready);

	// 5) 无预测时收到拒绝：静默忽略，不崩溃不改状态
	Comp->ClientReloadRejected_Implementation(FText());
	TestEqual(TEXT("Ignored rejection keeps Ready"),
		Comp->GetWeaponActionState(), ECCB_WeaponActionState::Ready);

	return true;
}

/**
 * 换弹本地预测状态分歧：服务器进入不同状态（竞态 Cycling）时丢弃预测按权威广播；
 * 兜底超时回滚防卡死。
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ReloadPredictionDivergenceTest,
	"CoreCombat.Reload.PredictionDivergence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ReloadPredictionDivergenceTest::RunTest(const FString& Parameters)
{
	FCCB_ScopedTestWorld TestWorld(TEXT("CCB_ReloadPredDivergenceWorld"));
	if (!TestNotNull(TEXT("TestWorld valid"), TestWorld.Get())) return false;

	AActor* DummyOwner = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("DummyOwner spawned"), DummyOwner)) return false;
	UCCB_CombatComponent* Comp = NewObject<UCCB_CombatComponent>(DummyOwner);
	Comp->RegisterComponent();

	// 1) 预测 Reloading，服务器实际进入 Cycling → 预测失效，跟随权威状态
	Comp->StartLocalReloadPrediction(2.0f);
	Comp->WeaponActionState = ECCB_WeaponActionState::Cycling;
	Comp->OnRep_WeaponActionState(ECCB_WeaponActionState::Ready);
	TestFalse(TEXT("Prediction dropped on divergence"), Comp->bHasLocalPredictedAction);
	TestEqual(TEXT("Effective state follows authoritative Cycling"),
		Comp->GetWeaponActionState(), ECCB_WeaponActionState::Cycling);

	// 2) 兜底超时：预测未被确认/拒绝时回滚到 Ready
	Comp->WeaponActionState = ECCB_WeaponActionState::Ready;
	Comp->OnRep_WeaponActionState(ECCB_WeaponActionState::Cycling);
	Comp->StartLocalReloadPrediction(2.0f);
	Comp->HandleLocalReloadPredictionTimeout();
	TestFalse(TEXT("Fallback timeout rolls back prediction"), Comp->bHasLocalPredictedAction);
	TestEqual(TEXT("Effective Ready after fallback timeout"),
		Comp->GetWeaponActionState(), ECCB_WeaponActionState::Ready);

	// 3) 回滚幂等：无预测时再次回滚是安全 no-op
	Comp->RollbackLocalReloadPrediction();
	TestEqual(TEXT("Idempotent rollback keeps Ready"),
		Comp->GetWeaponActionState(), ECCB_WeaponActionState::Ready);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
