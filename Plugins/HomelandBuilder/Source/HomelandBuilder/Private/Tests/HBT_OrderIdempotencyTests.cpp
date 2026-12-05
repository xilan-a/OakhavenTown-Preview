// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HBT_TemplateTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/HBT_OrderReplicationComponent.h"

namespace
{
	static UWorld* CreateTestWorld()
	{
		return UWorld::CreateWorld(EWorldType::Game, false);
	}

	static AActor* SpawnOwner(UWorld* World)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	}

	static UHBT_OrderReplicationComponent* CreateComponent(UWorld* World, AActor* Owner)
	{
		UHBT_OrderReplicationComponent* Comp = NewObject<UHBT_OrderReplicationComponent>(Owner, TEXT("TestOrderRep"));
		Comp->RegisterComponent();
		return Comp;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBT_OrderTokensAndStateTest,
	"HomelandBuilder.Template.Order.TokensAndRepairState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBT_OrderTokensAndStateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	AActor* Owner = SpawnOwner(World);
	UHBT_OrderReplicationComponent* Comp = CreateComponent(World, Owner);

	const FGuid OrderGuid = FGuid::NewGuid();
	const FGuid PlayerGuid = FGuid::NewGuid();
	const FGuid PaymentGuid = FGuid::NewGuid();
	const FParcelId ParcelId(FGuid::NewGuid());

	FHBT_TemplateOrder Order;
	Order.OrderId = OrderGuid;
	Order.ParcelId = ParcelId;
	Order.PlayerPersistentId = PlayerGuid;
	Order.PaymentToken = PaymentGuid;
	Order.SchemaVersion = 1;
	Order.DaysTotal = 3;
	Order.DaysRemaining = 3;
	Order.State = EHBT_OrderState::Building;

	Comp->ServerSetOrder(Order);
	TestTrue(TEXT("Component has active order"), Comp->HasActiveOrder());
	TestEqual(TEXT("OrderId matches"), Comp->GetOrder().OrderId, OrderGuid);
	TestEqual(TEXT("PlayerPersistentId matches"), Comp->GetOrder().PlayerPersistentId, PlayerGuid);
	TestEqual(TEXT("PaymentToken matches"), Comp->GetOrder().PaymentToken, PaymentGuid);

	// Advance days
	Comp->ServerAdvanceDays(1);
	TestEqual(TEXT("Days remaining after 1 advance"), Comp->GetOrder().DaysRemaining, 2);

	Comp->ServerAdvanceDays(2);
	TestEqual(TEXT("Days remaining after complete"), Comp->GetOrder().DaysRemaining, 0);
	TestEqual(TEXT("State is completed"), Comp->GetOrder().State, EHBT_OrderState::Completed);

	// Transition to RepairNeeded and recover
	Order = Comp->GetOrder();
	Order.State = EHBT_OrderState::RepairNeeded;
	Comp->ServerSetOrder(Order);
	TestEqual(TEXT("State is RepairNeeded"), Comp->GetOrder().State, EHBT_OrderState::RepairNeeded);

	Order.State = EHBT_OrderState::Completed;
	Comp->ServerSetOrder(Order);
	TestEqual(TEXT("State restored to Completed"), Comp->GetOrder().State, EHBT_OrderState::Completed);

	// Clear order with refund token
	const FGuid RefundGuid = FGuid::NewGuid();
	Order = Comp->GetOrder();
	Order.RefundToken = RefundGuid;
	Order.bRefundProcessed = true;
	Comp->ServerSetOrder(Order);
	TestEqual(TEXT("RefundToken recorded"), Comp->GetOrder().RefundToken, RefundGuid);
	TestTrue(TEXT("Refund processed flag set"), Comp->GetOrder().bRefundProcessed);

	Comp->ServerClearOrder();
	TestFalse(TEXT("Component order cleared"), Comp->HasActiveOrder());

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
