// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HB_CoreTypes.h"
#include "Types/HB_ParcelTypes.h"
#include "Types/HBT_TemplateTypes.h"
#include "Engine/World.h"
#include "Components/HBT_OrderReplicationComponent.h"
#include "Actors/HBT_TemplateParcelActor.h"
#include "Subsystems/HBT_TemplateParcelRegistry.h"
#include "Subsystems/HBT_TemplateSubsystem.h"

namespace
{
	UWorld* CreateGameWorld()
	{
		// 使用 Game 世界类型，AdvanceDays 走 HasAuthority 路径（NM_Standalone == auth）。
		return UWorld::CreateWorld(EWorldType::Game, false);
	}

	AHBT_TemplateParcelActor* SpawnTestParcel(UWorld* World, const FParcelId& InParcelId)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AHBT_TemplateParcelActor* Parcel = World->SpawnActor<AHBT_TemplateParcelActor>(
			AHBT_TemplateParcelActor::StaticClass(), FTransform::Identity, Params);
		FParcelDefinition Def;
		Def.ParcelId = InParcelId;
		Parcel->SetParcelDefinition(Def);
		return Parcel;
	}

	UHBT_OrderReplicationComponent* AttachOrderComp(AHBT_TemplateParcelActor* Parcel)
	{
		return Parcel ? Parcel->FindComponentByClass<UHBT_OrderReplicationComponent>() : nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBT_TemplateSubsystemAdvanceDaysTest,
	"HomelandBuilder.Template.Subsystem.AdvanceDaysCompletesBuildingOrders",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBT_TemplateSubsystemAdvanceDaysTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = CreateGameWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}

	UHBT_TemplateSubsystem* TemplateSub = World->GetSubsystem<UHBT_TemplateSubsystem>();
	if (!TestNotNull(TEXT("TemplateSubsystem"), TemplateSub))
	{
		World->DestroyWorld(false);
		return false;
	}

	UHBT_TemplateParcelRegistry* ParcelReg = UHBT_TemplateParcelRegistry::Get(World);
	TestNotNull(TEXT("TemplateParcelRegistry"), ParcelReg);

	// Parcel A：DaysRemaining=2，期望 AdvanceDays(1) 后 DaysRemaining=1，再 AdvanceDays(2) 进入 Completed。
	AHBT_TemplateParcelActor* ParcelA = SpawnTestParcel(World, FParcelId(FGuid::NewGuid()));
	UHBT_OrderReplicationComponent* CompA = AttachOrderComp(ParcelA);

	// Parcel B：None，AdvanceDays 不应影响。
	AHBT_TemplateParcelActor* ParcelB = SpawnTestParcel(World, FParcelId(FGuid::NewGuid()));
	UHBT_OrderReplicationComponent* CompB = AttachOrderComp(ParcelB);

	// 测试世界不会自动 BeginPlay -> Parcel.RegisterParcel；这里手动注册到 ParcelRegistry。
	if (ParcelReg)
	{
		ParcelReg->RegisterParcel(ParcelA);
		ParcelReg->RegisterParcel(ParcelB);
	}

	{
		FHBT_TemplateOrder Order;
		Order.ParcelId = ParcelA->GetParcelDefinition().ParcelId;
		Order.TemplateAssetId = FPrimaryAssetId(FName(TEXT("HBT_TemplateAssetDefinition")), FName(TEXT("DA_TestTemplate")));
		Order.State = EHBT_OrderState::Building;
		Order.DaysTotal = 2;
		Order.DaysRemaining = 2;
		CompA->ServerSetOrder(Order);
	}

	int32 BroadcastDays = 0;
	int32 BroadcastCompleted = 0;
	const FDelegateHandle Handle = TemplateSub->OnTemplatesAdvancedNative.AddLambda(
		[&](int32 Days, int32 Completed)
		{
			BroadcastDays += Days;
			BroadcastCompleted += Completed;
		});

	// 步骤 1：AdvanceDays(1)，A 应 -1 至 1（仍 Building），B 不变；Completed=0
	const int32 Done1 = TemplateSub->AdvanceDays(1);
	TestEqual(TEXT("AdvanceDays(1) -> 0 completed"), Done1, 0);
	TestEqual(TEXT("CompA DaysRemaining=1"), CompA->GetOrder().DaysRemaining, 1);
	TestEqual(TEXT("CompA still Building"), static_cast<int32>(CompA->GetOrder().State), static_cast<int32>(EHBT_OrderState::Building));
	TestEqual(TEXT("CompB still None"), static_cast<int32>(CompB->GetOrder().State), static_cast<int32>(EHBT_OrderState::None));

	// 步骤 2：AdvanceDays(2)，A 进入 Completed
	const int32 Done2 = TemplateSub->AdvanceDays(2);
	TestEqual(TEXT("AdvanceDays(2) -> 1 completed"), Done2, 1);
	TestEqual(TEXT("CompA DaysRemaining=0"), CompA->GetOrder().DaysRemaining, 0);
	TestEqual(TEXT("CompA Completed"), static_cast<int32>(CompA->GetOrder().State), static_cast<int32>(EHBT_OrderState::Completed));

	// 多播：Days = 1 + 2 = 3, Completed = 0 + 1 = 1
	TestEqual(TEXT("Broadcast Days sum"), BroadcastDays, 3);
	TestEqual(TEXT("Broadcast Completed sum"), BroadcastCompleted, 1);

	TemplateSub->OnTemplatesAdvancedNative.Remove(Handle);

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
