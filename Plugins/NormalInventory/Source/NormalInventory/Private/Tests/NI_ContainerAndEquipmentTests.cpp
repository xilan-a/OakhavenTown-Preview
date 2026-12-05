// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/NI_InventoryBaseComponent.h"
#include "Types/NI_EquipmentTypes.h"
#include "Types/NI_GameplayTags.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "Ports/NI_ItemUseHandlerInterface.h"
#include "Types/NI_ItemManifest.h"
#include "Types/NI_ItemFragment.h"
#include "SaveGame/NI_SaveGame.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace
{
AActor* CreateTestActorWithInventory(UWorld* World, UNI_InventoryBaseComponent*& OutComp)
{
	if (!World) return nullptr;
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* TestActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestActor) return nullptr;

	OutComp = NewObject<UNI_InventoryBaseComponent>(TestActor, TEXT("TestInventoryComp"));
	if (!OutComp)
	{
		TestActor->Destroy();
		return nullptr;
	}
	OutComp->RegisterComponent();
	return TestActor;
}

class FMockEquipmentProvider : public INI_EquipmentProviderInterface
{
public:
	TMap<FGameplayTag, FNI_ItemManifest> EquippedSlots;

	virtual bool CanEquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const override
	{
		(void)TargetActor;
		(void)Manifest;
		if (SlotTag.MatchesTag(Equipment::Slot::MainHand.GetTag()))
		{
			return true;
		}
		OutFailureTag = NI::Equipment::Failure::SlotMismatch.GetTag();
		return false;
	}

	virtual FNI_EquipmentOperationResult EquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest) override
	{
		(void)TargetActor;
		FNI_EquipmentOperationResult Result;
		Result.SlotTag = SlotTag;
		if (EquippedSlots.Contains(SlotTag))
		{
			Result.DisplacedManifest = EquippedSlots[SlotTag];
		}
		EquippedSlots.Add(SlotTag, Manifest);
		Result.bSuccess = true;
		return Result;
	}

	virtual FNI_EquipmentOperationResult UnequipItem(AActor* TargetActor, const FGameplayTag& SlotTag) override
	{
		(void)TargetActor;
		FNI_EquipmentOperationResult Result;
		Result.SlotTag = SlotTag;
		if (EquippedSlots.Contains(SlotTag))
		{
			Result.DisplacedManifest = EquippedSlots[SlotTag];
			EquippedSlots.Remove(SlotTag);
			Result.bSuccess = true;
		}
		return Result;
	}

	virtual bool GetEquippedItemManifest(AActor* TargetActor, const FGameplayTag& SlotTag, FNI_ItemManifest& OutManifest) const override
	{
		(void)TargetActor;
		if (const FNI_ItemManifest* Found = EquippedSlots.Find(SlotTag))
		{
			OutManifest = *Found;
			return true;
		}
		return false;
	}

	virtual void GetAllEquippedSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const override
	{
		(void)TargetActor;
		EquippedSlots.GetKeys(OutSlots);
	}
};
} // namespace

// 1. 容器自包含防御测试：严防将容器自身放入容器内部
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ContainerSelfNestingRejectionTest,
	"NormalInventory.Container.SelfNestingRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ContainerSelfNestingRejectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	const FNI_ItemInstanceId ContainerId = FNI_ItemInstanceId::GenerateNew();
	Comp->SetContainerItemInstanceId(ContainerId);

	// 构造相同 InstanceId 的物品 Manifest
	FNI_ItemManifest SelfManifest;
	SelfManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
	SelfManifest.SetInstanceId(ContainerId);

	TestFalse(TEXT("Container must reject manifest carrying its own InstanceId"),
		Comp->CanAcceptManifestAsItem(SelfManifest));

	const FNI_InventoryOperationResult Result = Comp->TryAddItemManifestAtomic(SelfManifest);
	TestFalse(TEXT("Atomic add must fail when attempting self-nesting"), Result.bSuccess);
	TestEqual(TEXT("Failure reason must be InvalidTarget"), Result.FailureReason, ENI_InventoryOperationFailureReason::InvalidTarget);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 2. 独占锁心跳维持测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_InteractionLockHeartbeatTest,
	"NormalInventory.Interaction.LockHeartbeat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_InteractionLockHeartbeatTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* ContainerActor = CreateTestActorWithInventory(World, Comp);
	if (!ContainerActor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	FActorSpawnParameters SpawnParams;
	AActor* InteractorA = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	AActor* InteractorB = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);

	Comp->SetAllowExternalInteraction(true);
	Comp->SetInteractionLockTimeout(true, 10.0f);

	// InteractorA 成功加锁
	TestTrue(TEXT("Interactor A should begin interaction"), Comp->TryBeginInventoryInteraction(InteractorA));
	TestTrue(TEXT("Inventory should be locked"), Comp->IsInteractionLocked());
	TestEqual(TEXT("Active interactor must be Interactor A"), Comp->GetActiveInteractorActor(), InteractorA);

	// InteractorB 尝试刷新心跳应被拒绝
	TestFalse(TEXT("Non-interactor B should fail to refresh heartbeat"), Comp->RefreshInteractionLockHeartbeat(InteractorB));

	// InteractorA 刷新心跳应成功
	TestTrue(TEXT("Holder A should successfully refresh heartbeat"), Comp->RefreshInteractionLockHeartbeat(InteractorA));

	Comp->EndInventoryInteraction();
	TestFalse(TEXT("Inventory should be unlocked after end"), Comp->IsInteractionLocked());

	InteractorA->Destroy();
	InteractorB->Destroy();
	ContainerActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 3. 解耦装备 Provider 接口契约测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_EquipmentProviderMockTest,
	"NormalInventory.Equipment.ProviderMock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_EquipmentProviderMockTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FMockEquipmentProvider Provider;
	const FGameplayTag MainHandSlot = Equipment::Slot::MainHand.GetTag();
	const FGameplayTag OffHandSlot = Equipment::Slot::OffHand.GetTag();

	FNI_ItemManifest SwordManifest;
	SwordManifest.SetItemTypeTag(GameItems::Tools::WateringCan.GetTag());
	SwordManifest.EnsureValidInstanceId();

	FGameplayTag FailTag;
	TestTrue(TEXT("Provider should allow equipping in MainHand"),
		Provider.CanEquipItem(nullptr, MainHandSlot, SwordManifest, FailTag));

	TestFalse(TEXT("Provider should deny equipping in OffHand"),
		Provider.CanEquipItem(nullptr, OffHandSlot, SwordManifest, FailTag));

	const FNI_EquipmentOperationResult EquipResult = Provider.EquipItem(nullptr, MainHandSlot, SwordManifest);
	TestTrue(TEXT("Equip result must succeed"), EquipResult.bSuccess);

	FNI_ItemManifest OutManifest;
	TestTrue(TEXT("Should retrieve equipped item manifest"), Provider.GetEquippedItemManifest(nullptr, MainHandSlot, OutManifest));
	TestEqual(TEXT("Retrieved instance ID should match"), OutManifest.GetInstanceId(), SwordManifest.GetInstanceId());

	const FNI_EquipmentOperationResult UnequipResult = Provider.UnequipItem(nullptr, MainHandSlot);
	TestTrue(TEXT("Unequip result must succeed"), UnequipResult.bSuccess);
	TestEqual(TEXT("Displaced manifest must match"), UnequipResult.DisplacedManifest.GetInstanceId(), SwordManifest.GetInstanceId());
	TestFalse(TEXT("Slot should now be empty"), Provider.GetEquippedItemManifest(nullptr, MainHandSlot, OutManifest));

	return true;
}

// 4. Milestone 1 Challenger 压力与边界测试 (Empty Container Client Load, 12-Slot Persistence, Interaction Distance/LOS Early Exit, PendingPredictions Count)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_Milestone1ChallengerStressTest,
	"NormalInventory.Challenger.Milestone1Stress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_Milestone1ChallengerStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("ChallengerM1World"));
	if (!TestNotNull(TEXT("World"), World)) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Actor"), Actor) || !TestNotNull(TEXT("Comp"), Comp))
	{
		if (Actor) Actor->Destroy();
		World->DestroyWorld(false);
		return false;
	}

	// -------------------------------------------------------------------------
	// 验证 1: Empty container loaded on client
	// -------------------------------------------------------------------------
	Actor->SetRole(ROLE_SimulatedProxy);
	TestFalse(TEXT("Client proxy does not have authority"), Actor->HasAuthority());

	// 模拟 Client BeginPlay
	Actor->DispatchBeginPlay();
	TestEqual(TEXT("Empty container on client has 0 entries"), Comp->GetAllInventoryItems().Num(), 0);
	TestTrue(TEXT("Clamped slot count on client is valid (> 0)"), Comp->GetInventorySlotCount() > 0);
	TestTrue(TEXT("Empty container has room"), Comp->GetAllInventoryItems().Num() < Comp->GetInventorySlotCount());
	TestNull(TEXT("Querying slot 0 returns nullptr"), Comp->GetItemAtSlot(0));

	// -------------------------------------------------------------------------
	// 验证 2: 12-slot container saved, reloaded and preserved across BeginPlay
	// -------------------------------------------------------------------------
	Actor->SetRole(ROLE_Authority);
	TestTrue(TEXT("Restored authority for server setup"), Actor->HasAuthority());

	// 配置 12 格容器
	FProperty* InitialSlotProp = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("InitialSlotCount"));
	FProperty* SlotCountProp = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("InventorySlotCount"));
	TestNotNull(TEXT("InitialSlotCount property found"), InitialSlotProp);
	TestNotNull(TEXT("InventorySlotCount property found"), SlotCountProp);
	if (InitialSlotProp && SlotCountProp)
	{
		*InitialSlotProp->ContainerPtrToValuePtr<int32>(Comp) = 12;
		*SlotCountProp->ContainerPtrToValuePtr<int32>(Comp) = 12;
	}

	Comp->SetPersistentInventoryId(TEXT("Test_12Slot_Chest"));
	TestEqual(TEXT("Comp has 12 slots configured"), Comp->GetInventorySlotCount(), 12);

	// 捕获存档
	const FNI_InventorySaveData SaveData = Comp->CaptureInventorySaveData();
	TestEqual(TEXT("Captured SaveData records 12 slots"), SaveData.InventorySlotCount, 12);

	// 在新组件上应用存档（新组件初始为默认 40 格）
	UNI_InventoryBaseComponent* RestoredComp = nullptr;
	AActor* RestoredActor = CreateTestActorWithInventory(World, RestoredComp);
	if (TestNotNull(TEXT("RestoredComp"), RestoredComp))
	{
		RestoredComp->ApplyInventorySaveData(SaveData);
		TestEqual(TEXT("ApplyInventorySaveData restores 12 slots"), RestoredComp->GetInventorySlotCount(), 12);

		// 模拟 Server BeginPlay（之前版本因 InitialSlotCount 未同步会被覆盖回 40）
		RestoredActor->DispatchBeginPlay();
		TestEqual(TEXT("Server BeginPlay preserves 12 slots after save load"), RestoredComp->GetInventorySlotCount(), 12);

		// 模拟 Client 视角加载相同容器槽位设置
		UNI_InventoryBaseComponent* ClientComp = nullptr;
		AActor* ClientActor = CreateTestActorWithInventory(World, ClientComp);
		if (TestNotNull(TEXT("ClientComp"), ClientComp))
		{
			ClientActor->SetRole(ROLE_SimulatedProxy);
			if (SlotCountProp)
			{
				*SlotCountProp->ContainerPtrToValuePtr<int32>(ClientComp) = 12;
			}
			ClientActor->DispatchBeginPlay();
			TestEqual(TEXT("Client preserves 12 slots on BeginPlay"), ClientComp->GetInventorySlotCount(), 12);
			ClientActor->Destroy();
		}

		RestoredActor->Destroy();
	}

	// -------------------------------------------------------------------------
	// 验证 3: Client calling SetMaxInteractionDistance & SetRequireInteractionLineOfSight early exits
	// -------------------------------------------------------------------------
	Actor->SetRole(ROLE_Authority);
	Comp->SetMaxInteractionDistance(300.0f);
	Comp->SetRequireInteractionLineOfSight(true);

	// 切到 Client
	Actor->SetRole(ROLE_AutonomousProxy);
	TestFalse(TEXT("Actor is client proxy"), Actor->HasAuthority());

	// 客户端调用修改接口
	Comp->SetMaxInteractionDistance(999.0f);
	Comp->SetRequireInteractionLineOfSight(false);

	// 反射读取底层字段验证未被修改
	FProperty* DistProp = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("MaxInteractionDistance"));
	FProperty* LosProp = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("bRequireInteractionLineOfSight"));
	TestNotNull(TEXT("DistProp found"), DistProp);
	TestNotNull(TEXT("LosProp found"), LosProp);
	if (DistProp && LosProp)
	{
		const float ActualDist = *DistProp->ContainerPtrToValuePtr<float>(Comp);
		const bool ActualLos = *LosProp->ContainerPtrToValuePtr<bool>(Comp);
		TestEqual(TEXT("MaxInteractionDistance untouched by client call"), ActualDist, 300.0f);
		TestEqual(TEXT("bRequireInteractionLineOfSight untouched by client call"), ActualLos, true);
	}

	// -------------------------------------------------------------------------
	// 验证 4: GetPendingPredictionsCount() returns valid counts
	// -------------------------------------------------------------------------
	TestEqual(TEXT("Pending predictions initially 0"), Comp->GetPendingPredictionsCount(), 0);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
