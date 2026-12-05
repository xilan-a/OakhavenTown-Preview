// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HB_CoreTypes.h"
#include "Types/HBT_TemplateTypes.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/HBT_OrderReplicationComponent.h"
#include "SaveGame/HBT_SaveGame.h"

namespace
{
	// 简易的"Authority-allowed"承载 Actor：
	//  - GetWorld() 已确保具备 NetMode；
	//  - HasAuthority() 默认在 Standalone Game 世界中返回 true（ROLE_Authority）。
	UWorld* CreateTestWorld()
	{
		return UWorld::CreateWorld(EWorldType::Game, false);
	}

	AActor* SpawnAuthorityOwner(UWorld* World)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
		return Actor;
	}

	UHBT_OrderReplicationComponent* CreateAndAttach(UWorld* World, AActor* OwnerActor)
	{
		UHBT_OrderReplicationComponent* Comp = NewObject<UHBT_OrderReplicationComponent>(OwnerActor, UHBT_OrderReplicationComponent::StaticClass(), TEXT("OrderRep"));
		Comp->RegisterComponent();
		return Comp;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBT_OrderReplicationServerWriteTest,
	"HomelandBuilder.Template.OrderReplication.ServerWriteAndAdvance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBT_OrderReplicationServerWriteTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = CreateTestWorld();
	if (!TestNotNull(TEXT("TestWorld"), World))
	{
		return false;
	}

	AActor* OwnerActor = SpawnAuthorityOwner(World);
	if (!TestNotNull(TEXT("OwnerActor"), OwnerActor))
	{
		World->DestroyWorld(false);
		return false;
	}

	UHBT_OrderReplicationComponent* Comp = CreateAndAttach(World, OwnerActor);
	TestNotNull(TEXT("OrderRep allocated"), Comp);
	TestFalse(TEXT("Initial HasActiveOrder false"), Comp->HasActiveOrder());

	int32 BroadcastCount = 0;
	const FDelegateHandle Handle = Comp->OnOrderChangedNative.AddLambda(
		[&BroadcastCount](UHBT_OrderReplicationComponent*, const FHBT_TemplateOrder&)
		{
			++BroadcastCount;
		});

	// 1) ServerSetOrder Building, DaysRemaining=3
	FHBT_TemplateOrder NewOrder;
	NewOrder.ParcelId = FParcelId(FGuid::NewGuid());
	NewOrder.TemplateAssetId = FPrimaryAssetId(FName(TEXT("HBT_TemplateAssetDefinition")), FName(TEXT("DA_X")));
	NewOrder.OwnerPlayerId = FName(TEXT("TestPlayer"));
	NewOrder.State = EHBT_OrderState::Building;
	NewOrder.DaysRemaining = 3;
	NewOrder.DaysTotal = 3;

	const bool bSet = Comp->ServerSetOrder(NewOrder);
	TestTrue(TEXT("ServerSetOrder returns true"), bSet);
	TestTrue(TEXT("HasActiveOrder after set"), Comp->HasActiveOrder());
	TestEqual(TEXT("OrderState=Building"), static_cast<int32>(Comp->GetOrder().State), static_cast<int32>(EHBT_OrderState::Building));
	TestEqual(TEXT("DaysRemaining=3"), Comp->GetOrder().DaysRemaining, 3);
	TestEqual(TEXT("Broadcast count after set"), BroadcastCount, 1);

	// 2) ServerAdvanceDays(1) -> DaysRemaining=2
	TestTrue(TEXT("Advance 1 day"), Comp->ServerAdvanceDays(1));
	TestEqual(TEXT("DaysRemaining=2"), Comp->GetOrder().DaysRemaining, 2);
	TestEqual(TEXT("State remains Building"), static_cast<int32>(Comp->GetOrder().State), static_cast<int32>(EHBT_OrderState::Building));
	TestEqual(TEXT("Broadcast count=2"), BroadcastCount, 2);

	// 3) Advance 5 days -> 归零 + Completed
	TestTrue(TEXT("Advance 5 days"), Comp->ServerAdvanceDays(5));
	TestEqual(TEXT("DaysRemaining=0"), Comp->GetOrder().DaysRemaining, 0);
	TestEqual(TEXT("State=Completed"), static_cast<int32>(Comp->GetOrder().State), static_cast<int32>(EHBT_OrderState::Completed));
	TestEqual(TEXT("Broadcast count=3"), BroadcastCount, 3);

	// 4) Completed 状态再 AdvanceDays 不应触发变化
	TestFalse(TEXT("Advance on Completed -> no change"), Comp->ServerAdvanceDays(1));
	TestEqual(TEXT("Broadcast count unchanged"), BroadcastCount, 3);

	// 5) ServerClearOrder -> None
	TestTrue(TEXT("ServerClearOrder ok"), Comp->ServerClearOrder());
	TestFalse(TEXT("HasActiveOrder after clear"), Comp->HasActiveOrder());
	TestEqual(TEXT("State=None"), static_cast<int32>(Comp->GetOrder().State), static_cast<int32>(EHBT_OrderState::None));
	TestEqual(TEXT("Broadcast count=4"), BroadcastCount, 4);

	// 6) 再次 ServerClearOrder（已是 None）-> 不触发
	TestFalse(TEXT("Re-clear no-op"), Comp->ServerClearOrder());

	Comp->OnOrderChangedNative.Remove(Handle);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBT_OrderReplicationCompleteImmediatelyTest,
	"HomelandBuilder.Template.OrderReplication.CompleteImmediately",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBT_OrderReplicationCompleteImmediatelyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = CreateTestWorld();
	if (!TestNotNull(TEXT("TestWorld"), World))
	{
		return false;
	}

	AActor* OwnerActor = SpawnAuthorityOwner(World);
	UHBT_OrderReplicationComponent* Comp = CreateAndAttach(World, OwnerActor);

	// State==None -> CompleteImmediately 应返回 false
	TestFalse(TEXT("Complete on None no-op"), Comp->ServerCompleteImmediately());

	FHBT_TemplateOrder Order;
	Order.ParcelId = FParcelId(FGuid::NewGuid());
	Order.TemplateAssetId = FPrimaryAssetId(FName(TEXT("HBT_TemplateAssetDefinition")), FName(TEXT("DA_X")));
	Order.State = EHBT_OrderState::Building;
	Order.DaysTotal = 5;
	Order.DaysRemaining = 5;
	Comp->ServerSetOrder(Order);

	TestTrue(TEXT("Complete from Building works"), Comp->ServerCompleteImmediately());
	TestEqual(TEXT("DaysRemaining=0"), Comp->GetOrder().DaysRemaining, 0);
	TestEqual(TEXT("State=Completed"), static_cast<int32>(Comp->GetOrder().State), static_cast<int32>(EHBT_OrderState::Completed));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBT_SaveGameCaptureFromWorldClearsStaleOrdersTest,
	"HomelandBuilder.Template.SaveGame.CaptureFromWorldClearsStaleOrders",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBT_SaveGameCaptureFromWorldClearsStaleOrdersTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}

	UHBT_SaveGame* Save = NewObject<UHBT_SaveGame>(GEngine);
	if (!TestNotNull(TEXT("SaveGame"), Save))
	{
		World->DestroyWorld(false);
		return false;
	}

	FHBT_OrderSaveEntry StaleEntry;
	StaleEntry.ParcelId = FParcelId(FGuid::NewGuid());
	Save->Orders.Add(StaleEntry);

	const int32 CapturedCount = Save->CaptureFromWorld(World);
	TestEqual(TEXT("No template parcels captured"), CapturedCount, 0);
	TestEqual(TEXT("Stale template orders cleared"), Save->Orders.Num(), 0);

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
