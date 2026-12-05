// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/NI_InventoryBaseComponent.h"
#include "Types/NI_EquipmentTypes.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_InventoryData.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "Types/NI_ItemManifest.h"
#include "Types/NI_ItemFragment.h"
#include "Data/NI_InventoryItem.h"
#include "UI/NI_EquipmentSlotWidget.h"
#include "UI/NI_InventoryGrid.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"

namespace
{
AActor* CreateTestActor(UWorld* World, UNI_InventoryBaseComponent*& OutComp)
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

class FMockAAAPerformanceEquipmentProvider : public INI_EquipmentProviderInterface
{
public:
	TMap<FGameplayTag, FNI_ItemManifest> EquippedSlots;

	virtual bool CanEquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const override
	{
		(void)TargetActor;
		(void)Manifest;
		if (SlotTag.MatchesTag(Equipment::Slot::MainHand.GetTag())) return true;
		OutFailureTag = NI::Equipment::Failure::SlotMismatch.GetTag();
		return false;
	}

	virtual FNI_EquipmentOperationResult EquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest) override
	{
		(void)TargetActor;
		FNI_EquipmentOperationResult Result;
		Result.SlotTag = SlotTag;
		if (EquippedSlots.Contains(SlotTag)) Result.DisplacedManifest = EquippedSlots[SlotTag];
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

// 1. [P0-1] 商店防越权交易与利用防护测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AAAShopExploitGuardsTest,
	"NormalInventory.AAA.ShopExploitGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AAAShopExploitGuardsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* ShopComp = nullptr;
	AActor* ShopActor = CreateTestActor(World, ShopComp);
	if (!ShopActor || !ShopComp)
	{
		World->DestroyWorld(false);
		return false;
	}

	ShopComp->SetShopInventoryEnabled(true);
	ShopComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);

	FNI_ItemManifest ShopItemManifest;
	ShopItemManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
	ShopItemManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
	FNI_StackableFragment StackFrag;
	StackFrag.SetStackCount(5);
	StackFrag.SetMaxStackSize(99);
	ShopItemManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));
	ShopComp->TryAddItemManifestAtomic(ShopItemManifest);

	UNI_InventoryItem* ShopItem = ShopComp->GetItemAtSlot(0);
	TestNotNull(TEXT("Shop must have item in slot 0"), ShopItem);

	// 1) 直接通过 Server RPC 丢弃商店物品应被直接阻断
	ShopComp->Server_DropItem(ShopItem, 1);
	TestEqual(TEXT("Server_DropItem on shop must be ignored; stack count unchanged"),
		ShopComp->GetItemCountByTag(GameItems::Materials::Seed.GetTag()), 5);

	// 2) 直接通过 Server RPC 消费商店物品应被直接阻断
	ShopComp->Server_ConsumeItem(ShopItem);
	TestEqual(TEXT("Server_ConsumeItem on shop must be ignored; stack count unchanged"),
		ShopComp->GetItemCountByTag(GameItems::Materials::Seed.GetTag()), 5);

	// 3) RequestDropItemFromInventory 针对商店组件应返回 false
	TestFalse(TEXT("RequestDropItemFromInventory must fail on shop component"),
		ShopComp->RequestDropItemFromInventory(ShopComp, 0, 1));

	// 4) RequestConsumeItemFromInventory 针对商店组件应返回 false
	TestFalse(TEXT("RequestConsumeItemFromInventory must fail on shop component"),
		ShopComp->RequestConsumeItemFromInventory(ShopComp, 0));

	// 5) 恶意客户端构造同容器商店 Drop 命令，必须被 ExecuteInventoryCommand 拦截
	FNI_InventoryCommand MaliciousDropCmd;
	MaliciousDropCmd.CommandType = ENI_InventoryCommandType::Drop;
	MaliciousDropCmd.SourceSlotIndex = 0;
	MaliciousDropCmd.Quantity = 1;
	MaliciousDropCmd.TargetInventory = ShopComp;
	MaliciousDropCmd.TargetInventoryId = ShopComp->GetPersistentInventoryId();
	MaliciousDropCmd.SourceInventoryId = ShopComp->GetPersistentInventoryId();
	if (ShopItem) MaliciousDropCmd.TargetInstanceId = ShopItem->GetItemInstanceId();

	const FNI_InventoryTransactionResult DropResult = ShopComp->ExecuteInventoryCommand(MaliciousDropCmd);
	TestFalse(TEXT("Shop drop command must fail"), DropResult.bSuccess);
	TestEqual(TEXT("Failure reason must be InvalidShop"),
		DropResult.FailureReason, ENI_InventoryTransactionFailureReason::InvalidShop);

	// 6) 恶意客户端构造同容器商店 Move/Swap 内部调整，必须被阻断
	FNI_InventoryCommand MaliciousMoveCmd;
	MaliciousMoveCmd.CommandType = ENI_InventoryCommandType::Move;
	MaliciousMoveCmd.SourceSlotIndex = 0;
	MaliciousMoveCmd.TargetSlotIndex = 1;
	MaliciousMoveCmd.Quantity = 1;
	MaliciousMoveCmd.TargetInventory = ShopComp;
	MaliciousMoveCmd.TargetInventoryId = ShopComp->GetPersistentInventoryId();
	MaliciousMoveCmd.SourceInventoryId = ShopComp->GetPersistentInventoryId();
	if (ShopItem) MaliciousMoveCmd.TargetInstanceId = ShopItem->GetItemInstanceId();

	const FNI_InventoryTransactionResult MoveResult = ShopComp->ExecuteInventoryCommand(MaliciousMoveCmd);
	TestFalse(TEXT("Internal shop move command must fail"), MoveResult.bSuccess);
	TestEqual(TEXT("Failure reason must be InvalidShop"),
		MoveResult.FailureReason, ENI_InventoryTransactionFailureReason::InvalidShop);

	// 7) 快捷转移 (QuickTransfer) 针对商店必须被阻止
	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = CreateTestActor(World, PlayerComp);
	if (PlayerActor && PlayerComp)
	{
		PlayerComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
		TestFalse(TEXT("RequestQuickTransferItem from shop must be rejected"),
			ShopComp->RequestQuickTransferItem(ShopComp, 0));
		TestFalse(TEXT("RequestQuickTransferItem to shop must be rejected"),
			PlayerComp->RequestQuickTransferItem(PlayerComp, 0));
		PlayerActor->Destroy();
	}

	ShopActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 2. [P0-2] 箱子独占交互者异常销毁与死锁释放测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AAAChestDeadlockReleaseTest,
	"NormalInventory.AAA.ChestDeadlockRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AAAChestDeadlockReleaseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* ChestComp = nullptr;
	AActor* ChestActor = CreateTestActor(World, ChestComp);
	if (!ChestActor || !ChestComp)
	{
		World->DestroyWorld(false);
		return false;
	}

	ChestComp->SetAllowExternalInteraction(true);
	ChestComp->SetInteractionLockTimeout(true, 10.0f);

	FActorSpawnParameters SpawnParams;
	AActor* InteractorA = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	AActor* InteractorB = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);

	// Interactor A 成功打开并持有独占锁
	TestTrue(TEXT("Interactor A begins interaction"), ChestComp->TryBeginInventoryInteraction(InteractorA));
	TestTrue(TEXT("Chest is locked"), ChestComp->IsInteractionLocked());
	TestEqual(TEXT("Active interactor is A"), ChestComp->GetActiveInteractorActor(), InteractorA);

	// 模拟 Interactor A 发生断线/死亡被销毁
	InteractorA->Destroy();

	// 调用 EndExclusiveInteraction (传入 nullptr 兜底)
	ChestComp->EndExclusiveInteraction(nullptr);

	// 锁必须被彻底清除，不能发生死锁
	TestFalse(TEXT("Chest lock must be completely cleared after interactor destroyed"), ChestComp->IsInteractionLocked());
	TestNull(TEXT("Active interactor pointer must be reset to null"), ChestComp->GetActiveInteractorActor());

	// 此时新的 Interactor B 必须能够顺利开始交互
	TestTrue(TEXT("Interactor B can now successfully interact"), ChestComp->TryBeginInventoryInteraction(InteractorB));
	TestTrue(TEXT("Chest is locked by Interactor B"), ChestComp->IsInteractionLocked());
	TestEqual(TEXT("Active interactor is B"), ChestComp->GetActiveInteractorActor(), InteractorB);

	ChestActor->Destroy();
	if (IsValid(InteractorB)) InteractorB->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 3. [P0-3, P0-4] 过滤规则与网络复制准入测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AAAFilterRulesTest,
	"NormalInventory.AAA.FilterRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AAAFilterRulesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActor(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	// 容器级别白名单过滤
	FGameplayTagContainer AllowedContainer;
	AllowedContainer.AddTag(GameItems::Materials::Seed.GetTag());
	Comp->SetContainerAllowedItemTags(AllowedContainer);

	FNI_ItemManifest AllowedManifest;
	AllowedManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());

	FNI_ItemManifest BlockedManifest;
	BlockedManifest.SetItemTypeTag(GameItems::Craftables::FireFernFruit.GetTag());

	TestTrue(TEXT("Allowed tag must be accepted by container"), Comp->CanAcceptManifestAsItem(AllowedManifest));
	TestFalse(TEXT("Unlisted tag must be rejected by container"), Comp->CanAcceptManifestAsItem(BlockedManifest));

	// 槽位级别规则过滤
	Comp->SetContainerAllowedItemTags(FGameplayTagContainer()); // 清空容器级别限制
	FNI_SlotFilterRule Rule;
	Rule.StartSlotIndex = 0;
	Rule.EndSlotIndex = 0;
	Rule.AllowedItemTags.AddTag(GameItems::Craftables::FireFernFruit.GetTag());
	Comp->AddSlotFilterRule(Rule);

	TestTrue(TEXT("Slot 0 accepts FireFernFruit"), Comp->CanSlotAcceptManifest(0, BlockedManifest));
	TestFalse(TEXT("Slot 0 rejects Seed"), Comp->CanSlotAcceptManifest(0, AllowedManifest));

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 4. [P1-1] 装备状态原子修改、备弹装填与耐久损耗测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AAAEquippedItemStateTest,
	"NormalInventory.AAA.EquippedItemState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AAAEquippedItemStateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* PlayerActor = CreateTestActor(World, Comp);
	if (!PlayerActor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	Comp->SetStorageMode(ENI_InventoryStorageMode::Itemized);

	FMockAAAPerformanceEquipmentProvider MockProvider;
	Comp->SetOverrideEquipmentProvider(&MockProvider);

	// 1) 构造武器装备：包含 10 发弹匣与 100 耐久度
	FNI_ItemManifest WeaponManifest;
	WeaponManifest.SetItemTypeTag(GameItems::Tools::WateringCan.GetTag());
	WeaponManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());

	FNI_MagazineFragment MagFrag;
	MagFrag.SetMagazineCapacity(10);
	MagFrag.SetRoundsInMagazine(10);
	MagFrag.SetRoundsPerUse(1);
	MagFrag.SetAmmoItemTag(GameItems::Materials::Seed.GetTag());
	WeaponManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_MagazineFragment>(MagFrag));

	FNI_DurabilityFragment DurFrag;
	DurFrag.SetConsumptionMode(ENI_DurabilityConsumptionMode::PerUse);
	DurFrag.SetMaxDurability(100.0f);
	DurFrag.SetCurrentDurability(100.0f);
	DurFrag.SetDurabilityPerUse(5.0f);
	WeaponManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(DurFrag));

	MockProvider.EquipItem(PlayerActor, Equipment::Slot::MainHand.GetTag(), WeaponManifest);

	// 2) 提交装备使用：消耗 1 发子弹和 5 点耐久
	FNI_ItemUseResult UseResult = Comp->CommitEquippedItemUse(
		PlayerActor, Equipment::Slot::MainHand.GetTag(), true, true);
	TestTrue(TEXT("CommitEquippedItemUse must succeed"), UseResult.bSuccess);
	TestEqual(TEXT("RoundsConsumed must be 1"), UseResult.RoundsConsumed, 1);
	TestEqual(TEXT("RemainingRounds must be 9"), UseResult.RemainingRounds, 9);
	TestEqual(TEXT("RemainingDurability must be 95.0f"), UseResult.RemainingDurability, 95.0f);

	// 3) 备弹装填：向背包补充 20 发 Seed 弹药，然后装填主手武器
	FNI_ItemManifest ReserveAmmoManifest;
	ReserveAmmoManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
	ReserveAmmoManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
	FNI_StackableFragment AmmoStackFrag;
	AmmoStackFrag.SetStackCount(20);
	AmmoStackFrag.SetMaxStackSize(99);
	ReserveAmmoManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(AmmoStackFrag));
	Comp->TryAddItemManifestAtomic(ReserveAmmoManifest);
	TestEqual(TEXT("Inventory should have 20 ammo reserve"),
		Comp->GetItemCountByTag(GameItems::Materials::Seed.GetTag()), 20);

	FNI_ItemReloadResult ReloadResult = Comp->ReloadEquippedItemMagazine(
		PlayerActor, Equipment::Slot::MainHand.GetTag(), -1);
	TestTrue(TEXT("ReloadEquippedItemMagazine must succeed"), ReloadResult.bSuccess);
	TestEqual(TEXT("RoundsLoaded must be 1 to fill 9->10"), ReloadResult.RoundsLoaded, 1);
	TestEqual(TEXT("CurrentRounds must be restored to 10"), ReloadResult.CurrentRounds, 10);
	TestEqual(TEXT("RemainingReserveRounds in inventory must be 19"), ReloadResult.RemainingReserveRounds, 19);
	TestEqual(TEXT("Inventory count after reload must be 19"),
		Comp->GetItemCountByTag(GameItems::Materials::Seed.GetTag()), 19);

	// 4) 手动耐久度损耗测试
	FNI_ItemManifest ArmorManifest;
	ArmorManifest.SetItemTypeTag(GameItems::Craftables::LuminDaisy.GetTag());
	ArmorManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());

	FNI_DurabilityFragment ManualDurFrag;
	ManualDurFrag.SetConsumptionMode(ENI_DurabilityConsumptionMode::Manual);
	ManualDurFrag.SetMaxDurability(50.0f);
	ManualDurFrag.SetCurrentDurability(50.0f);
	ArmorManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(ManualDurFrag));

	MockProvider.EquipItem(PlayerActor, Equipment::Slot::MainHand.GetTag(), ArmorManifest);

	FNI_ItemUseResult ArmorLossResult = Comp->ApplyEquippedItemDurabilityLoss(
		PlayerActor, Equipment::Slot::MainHand.GetTag(), 15.0f);
	TestTrue(TEXT("ApplyEquippedItemDurabilityLoss must succeed"), ArmorLossResult.bSuccess);
	TestEqual(TEXT("DurabilityConsumed must be 15.0f"), ArmorLossResult.DurabilityConsumed, 15.0f);
	TestEqual(TEXT("RemainingDurability must be 35.0f"), ArmorLossResult.RemainingDurability, 35.0f);

	// 5) 持续性耐久度损耗 (OverTime) 测试
	FNI_ItemManifest TorchManifest;
	TorchManifest.SetItemTypeTag(GameItems::Tools::WateringCan.GetTag());
	TorchManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());

	FNI_DurabilityFragment OverTimeDurFrag;
	OverTimeDurFrag.SetConsumptionMode(ENI_DurabilityConsumptionMode::OverTime);
	OverTimeDurFrag.SetMaxDurability(10.0f);
	OverTimeDurFrag.SetCurrentDurability(10.0f);
	OverTimeDurFrag.SetDurabilityPerSecond(2.0f);
	TorchManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(OverTimeDurFrag));

	MockProvider.EquipItem(PlayerActor, Equipment::Slot::MainHand.GetTag(), TorchManifest);

	const int64 RevBeforeOverTime = Comp->GetServerRevision();
	FNI_ItemUseResult OverTimeResult = Comp->ConsumeEquippedItemDurabilityOverTime(
		PlayerActor, Equipment::Slot::MainHand.GetTag(), 2.0f);
	TestTrue(TEXT("ConsumeEquippedItemDurabilityOverTime must succeed"), OverTimeResult.bSuccess);
	TestEqual(TEXT("DurabilityConsumed must be 4.0f"), OverTimeResult.DurabilityConsumed, 4.0f);
	TestEqual(TEXT("RemainingDurability must be 6.0f"), OverTimeResult.RemainingDurability, 6.0f);
	TestTrue(TEXT("ServerRevision must increment on OverTime durability loss"),
		Comp->GetServerRevision() > RevBeforeOverTime);

	Comp->SetOverrideEquipmentProvider(nullptr);
	PlayerActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 5. [P1-3] ServerRevision 追踪与智能 StaleView 放行测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AAARevisionTrackingTest,
	"NormalInventory.AAA.RevisionTracking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AAARevisionTrackingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActor(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	// 1) 金币变动必须递增 ServerRevision
	const int64 Rev0 = Comp->GetServerRevision();
	Comp->SetMoney(100);
	TestTrue(TEXT("SetMoney must increment ServerRevision"), Comp->GetServerRevision() > Rev0);

	// 2) 轻量级存储移除物品必须递增 ServerRevision
	Comp->SetStorageMode(ENI_InventoryStorageMode::Lightweight);
	Comp->TryAddItemByTag(GameItems::Materials::Seed.GetTag(), 10);
	const int64 Rev1 = Comp->GetServerRevision();
	Comp->TryRemoveItemByTag(GameItems::Materials::Seed.GetTag(), 5);
	TestTrue(TEXT("TryRemoveItemByTag in lightweight mode must increment ServerRevision"),
		Comp->GetServerRevision() > Rev1);

	// 3) 智能 StaleView 放行检查：
	// 切换为 Itemized，放置一件唯一物品在槽位 0
	Comp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	FNI_ItemManifest SingleSeedManifest;
	SingleSeedManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
	SingleSeedManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
	FNI_StackableFragment SingleStackFrag;
	SingleStackFrag.SetStackCount(1);
	SingleStackFrag.SetMaxStackSize(99);
	SingleSeedManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(SingleStackFrag));
	Comp->TryAddItemManifestAtomic(SingleSeedManifest);
	UNI_InventoryItem* TargetItem = Comp->GetItemAtSlot(0);
	TestNotNull(TEXT("Target item must exist at slot 0"), TargetItem);

	const FNI_ItemInstanceId TargetInstanceId = TargetItem ? TargetItem->GetItemInstanceId() : FNI_ItemInstanceId();
	const int64 OldClientRev = Comp->GetServerRevision();

	// 模拟外部并发操作使得 ServerRevision 飞速前进 15 次
	for (int32 i = 0; i < 15; ++i)
	{
		Comp->IncrementServerRevision();
	}

	TestTrue(TEXT("Revision difference exceeds threshold (> 10)"),
		(Comp->GetServerRevision() - OldClientRev) > 10);

	// 构造命令：ClientViewRevision 为陈旧版本，但携带合法的 TargetInstanceId，且物品仍在槽位 0
	FNI_InventoryCommand MoveCmd;
	MoveCmd.CommandType = ENI_InventoryCommandType::Move;
	MoveCmd.SourceSlotIndex = 0;
	MoveCmd.TargetSlotIndex = 1;
	MoveCmd.Quantity = 1;
	MoveCmd.ClientViewRevision = OldClientRev;
	MoveCmd.TargetInstanceId = TargetInstanceId;
	MoveCmd.SourceInventoryId = Comp->GetPersistentInventoryId();
	MoveCmd.TargetInventoryId = Comp->GetPersistentInventoryId();

	const FNI_InventoryTransactionResult Result = Comp->ExecuteInventoryCommand(MoveCmd);
	TestTrue(TEXT("Command must bypass StaleClientView check when TargetInstanceId matches intact item"),
		Result.bSuccess);

	// 4) 验证通过网络 RPC Server_ExecuteInventoryCommand 同样享受智能 StaleView 放行
	for (int32 i = 0; i < 15; ++i)
	{
		Comp->IncrementServerRevision();
	}
	const int64 RpcOldRev = Comp->GetServerRevision() - 12;
	FNI_InventoryCommand RpcMoveCmd;
	RpcMoveCmd.CommandType = ENI_InventoryCommandType::Move;
	RpcMoveCmd.SourceSlotIndex = 1;
	RpcMoveCmd.TargetSlotIndex = 2;
	RpcMoveCmd.Quantity = 1;
	RpcMoveCmd.ClientViewRevision = RpcOldRev;
	RpcMoveCmd.TargetInstanceId = TargetInstanceId;
	RpcMoveCmd.SourceInventoryId = Comp->GetPersistentInventoryId();
	RpcMoveCmd.TargetInventoryId = Comp->GetPersistentInventoryId();

	Comp->Server_ExecuteInventoryCommand(RpcMoveCmd);
	TestEqual(TEXT("Item must be at slot 2 after RPC move with stale view bypass"),
		Comp->GetItemAtSlot(2), TargetItem);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 6. [P2-4] FastArray RemoveEntry O(1) 交换移除测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AAAFastArrayRemoveSwapTest,
	"NormalInventory.AAA.FastArrayRemoveSwap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AAAFastArrayRemoveSwapTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActor(World, Comp);
	if (!Actor || !Comp)
	{
		World->DestroyWorld(false);
		return false;
	}

	FNI_InventoryFastArray Array;
	Array.SetOwnerComponent(Comp);

	UNI_InventoryItem* ItemA = NewObject<UNI_InventoryItem>(Comp);
	UNI_InventoryItem* ItemB = NewObject<UNI_InventoryItem>(Comp);
	UNI_InventoryItem* ItemC = NewObject<UNI_InventoryItem>(Comp);

	Array.AddEntry(ItemA);
	Array.AddEntry(ItemB);
	Array.AddEntry(ItemC);

	TestEqual(TEXT("FastArray should have 3 items"), Array.GetAllItems().Num(), 3);

	Array.RemoveEntry(ItemA);
	TestEqual(TEXT("FastArray should have 2 items after RemoveEntry"), Array.GetAllItems().Num(), 2);
	TestEqual(TEXT("Index 0 should be swapped with ItemC"), Array.GetAllItems()[0], ItemC);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 7. [P2-7] ItemManifest 单次初始化与幂等性保障测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AAAItemManifestSingleExecutionTest,
	"NormalInventory.AAA.ItemManifestSingleExecution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AAAItemManifestSingleExecutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
	FNI_StackableFragment StackFrag;
	StackFrag.SetMaxStackSize(99);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

	TestFalse(TEXT("Manifest should initially not have manifested"), Manifest.HasManifested());

	UNI_InventoryItem* Item1 = Manifest.Manifest(World);
	TestNotNull(TEXT("Item1 manifested"), Item1);
	TestTrue(TEXT("Manifest must be marked as manifested"), Manifest.HasManifested());

	const int32 FragmentCount = Manifest.GetFragments().Num();

	// 再次调用 Manifest 不得重复初始化或产生副作用
	UNI_InventoryItem* Item2 = Manifest.Manifest(World);
	TestNotNull(TEXT("Item2 manifested"), Item2);
	TestEqual(TEXT("Fragment count must remain unchanged"), Manifest.GetFragments().Num(), FragmentCount);

	World->DestroyWorld(false);
	return true;
}

// 8. [P2-3] 装备槽 Widget 悬停委托与交互测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AAAEquipmentWidgetDelegatesTest,
	"NormalInventory.AAA.EquipmentWidgetDelegates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AAAEquipmentWidgetDelegatesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_EquipmentSlotWidget* Widget = NewObject<UNI_EquipmentSlotWidget>(World);
	if (!TestNotNull(TEXT("EquipmentSlotWidget must be valid"), Widget))
	{
		World->DestroyWorld(false);
		return false;
	}

	const FGameplayTag MainHandTag = Equipment::Slot::MainHand.GetTag();
	Widget->SetEquipmentSlotTag(MainHandTag);

	bool bHoverFired = false;
	FGameplayTag HoveredTag;
	Widget->OnEquipmentSlotHoveredNative.AddLambda([&bHoverFired, &HoveredTag](const FGameplayTag& Tag)
	{
		bHoverFired = true;
		HoveredTag = Tag;
	});

	bool bUnhoverFired = false;
	FGameplayTag UnhoveredTag;
	Widget->OnEquipmentSlotUnhoveredNative.AddLambda([&bUnhoverFired, &UnhoveredTag](const FGameplayTag& Tag)
	{
		bUnhoverFired = true;
		UnhoveredTag = Tag;
	});

	FGeometry DummyGeometry;
	FPointerEvent DummyEvent;
	Widget->NativeOnMouseEnter(DummyGeometry, DummyEvent);
	TestTrue(TEXT("OnEquipmentSlotHovered must fire on mouse enter"), bHoverFired);
	TestEqual(TEXT("Hovered slot tag must match MainHand"), HoveredTag, MainHandTag);

	Widget->NativeOnMouseLeave(DummyEvent);
	TestTrue(TEXT("OnEquipmentSlotUnhovered must fire on mouse leave"), bUnhoverFired);
	TestEqual(TEXT("Unhovered slot tag must match MainHand"), UnhoveredTag, MainHandTag);

	World->DestroyWorld(false);
	return true;
}

// 9. [Regression Fix 1] 商店 Buy / Sell 指令放行与防作弊校验测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AAAShopBuySellCommandsTest,
	"NormalInventory.AAA.ShopBuySellCommands",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AAAShopBuySellCommandsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* ShopComp = nullptr;
	AActor* ShopActor = CreateTestActor(World, ShopComp);
	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = CreateTestActor(World, PlayerComp);

	if (!ShopActor || !ShopComp || !PlayerActor || !PlayerComp)
	{
		if (ShopActor) ShopActor->Destroy();
		if (PlayerActor) PlayerActor->Destroy();
		World->DestroyWorld(false);
		return false;
	}

	ShopComp->SetShopInventoryEnabled(true);
	ShopComp->SetPersistentInventoryId(TEXT("TestShopInv"));
	ShopComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	ShopComp->SetShopRules(true, true, false, true, true);
	ShopComp->SetAllowExternalInteraction(true);
	ShopComp->SetInteractionPermissions(true, true, true);

	PlayerComp->SetPersistentInventoryId(TEXT("TestPlayerInv"));
	PlayerComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);

	// 1) 恶意客户端构造同容器商店 Buy 命令 (SourceComp == TargetComp)，在白名单内但因同容器被阻断且返回 InvalidInventory
	FNI_InventoryCommand SameShopBuyCmd;
	SameShopBuyCmd.CommandType = ENI_InventoryCommandType::Buy;
	SameShopBuyCmd.SourceSlotIndex = 0;
	SameShopBuyCmd.TargetSlotIndex = 1;
	SameShopBuyCmd.Quantity = 1;
	SameShopBuyCmd.TargetInventory = ShopComp;
	SameShopBuyCmd.TargetInventoryId = TEXT("TestShopInv");
	SameShopBuyCmd.SourceInventoryId = TEXT("TestShopInv");

	const FNI_InventoryTransactionResult SameShopBuyResult = ShopComp->ExecuteInventoryCommand(SameShopBuyCmd);
	TestFalse(TEXT("Same-shop Buy command must fail"), SameShopBuyResult.bSuccess);
	TestEqual(TEXT("Same-shop Buy failure reason must be InvalidShop"),
		SameShopBuyResult.FailureReason, ENI_InventoryTransactionFailureReason::InvalidShop);

	// 2) 恶意客户端构造同容器商店 Sell 命令，必须被判定为 InvalidShop
	FNI_InventoryCommand SameShopSellCmd;
	SameShopSellCmd.CommandType = ENI_InventoryCommandType::Sell;
	SameShopSellCmd.SourceSlotIndex = 0;
	SameShopSellCmd.TargetSlotIndex = 1;
	SameShopSellCmd.Quantity = 1;
	SameShopSellCmd.TargetInventory = ShopComp;
	SameShopSellCmd.TargetInventoryId = TEXT("TestShopInv");
	SameShopSellCmd.SourceInventoryId = TEXT("TestShopInv");

	const FNI_InventoryTransactionResult SameShopSellResult = ShopComp->ExecuteInventoryCommand(SameShopSellCmd);
	TestFalse(TEXT("Same-shop Sell command must fail"), SameShopSellResult.bSuccess);
	TestEqual(TEXT("Same-shop Sell failure reason must be InvalidShop"),
		SameShopSellResult.FailureReason, ENI_InventoryTransactionFailureReason::InvalidShop);

	// 建立玩家与商店的合法交互关系
	TestTrue(TEXT("Player should successfully interact with shop"),
		PlayerComp->TryBeginInventoryInteraction(ShopActor));

	// 3) 商店命令白名单校验：对商店执行 Equip 命令必须被拦截且返回 CommandTypeUnsupported
	FNI_InventoryCommand ShopEquipCmd;
	ShopEquipCmd.CommandType = ENI_InventoryCommandType::Equip;
	ShopEquipCmd.SourceSide = ENI_InventoryInteractionSide::Target;
	ShopEquipCmd.SourceInventoryId = TEXT("TestShopInv");
	ShopEquipCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	ShopEquipCmd.TargetInventoryId = TEXT("TestPlayerInv");
	ShopEquipCmd.TargetInventory = PlayerComp;
	ShopEquipCmd.SourceSlotIndex = 0;

	const FNI_InventoryTransactionResult ShopEquipResult = PlayerComp->ExecuteInventoryCommand(ShopEquipCmd);
	TestFalse(TEXT("Shop Equip command must fail"), ShopEquipResult.bSuccess);
	TestEqual(TEXT("Shop Equip failure reason must be CommandTypeUnsupported"),
		ShopEquipResult.FailureReason, ENI_InventoryTransactionFailureReason::CommandTypeUnsupported);

	// 4) 非商店容器之间的 Buy/Sell 必须被拦截且返回 InvalidShop（防止被误当作 Move 执行）
	UNI_InventoryBaseComponent* NormalChestComp = nullptr;
	AActor* NormalChestActor = CreateTestActor(World, NormalChestComp);
	if (NormalChestActor && NormalChestComp)
	{
		NormalChestComp->SetPersistentInventoryId(TEXT("TestNormalChest"));
		NormalChestComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
		NormalChestComp->SetAllowExternalInteraction(true);
		NormalChestComp->SetInteractionPermissions(true, true, true);

		PlayerComp->TryBeginInventoryInteraction(NormalChestActor);

		FNI_InventoryCommand NonShopBuyCmd;
		NonShopBuyCmd.CommandType = ENI_InventoryCommandType::Buy;
		NonShopBuyCmd.SourceSide = ENI_InventoryInteractionSide::Target;
		NonShopBuyCmd.SourceInventoryId = TEXT("TestNormalChest");
		NonShopBuyCmd.TargetSide = ENI_InventoryInteractionSide::Player;
		NonShopBuyCmd.TargetInventoryId = TEXT("TestPlayerInv");
		NonShopBuyCmd.TargetInventory = PlayerComp;
		NonShopBuyCmd.SourceSlotIndex = 0;
		NonShopBuyCmd.TargetSlotIndex = 0;

		const FNI_InventoryTransactionResult NonShopBuyResult = PlayerComp->ExecuteInventoryCommand(NonShopBuyCmd);
		TestFalse(TEXT("Non-shop Buy command must fail"), NonShopBuyResult.bSuccess);
		TestEqual(TEXT("Non-shop Buy failure reason must be InvalidShop"),
			NonShopBuyResult.FailureReason, ENI_InventoryTransactionFailureReason::InvalidShop);

		FNI_InventoryCommand NonShopSellCmd;
		NonShopSellCmd.CommandType = ENI_InventoryCommandType::Sell;
		NonShopSellCmd.SourceSide = ENI_InventoryInteractionSide::Player;
		NonShopSellCmd.SourceInventoryId = TEXT("TestPlayerInv");
		NonShopSellCmd.TargetSide = ENI_InventoryInteractionSide::Target;
		NonShopSellCmd.TargetInventoryId = TEXT("TestNormalChest");
		NonShopSellCmd.TargetInventory = NormalChestComp;
		NonShopSellCmd.SourceSlotIndex = 0;
		NonShopSellCmd.TargetSlotIndex = 0;

		const FNI_InventoryTransactionResult NonShopSellResult = PlayerComp->ExecuteInventoryCommand(NonShopSellCmd);
		TestFalse(TEXT("Non-shop Sell command must fail"), NonShopSellResult.bSuccess);
		TestEqual(TEXT("Non-shop Sell failure reason must be InvalidShop"),
			NonShopSellResult.FailureReason, ENI_InventoryTransactionFailureReason::InvalidShop);

		PlayerComp->EndInventoryInteraction();
		NormalChestActor->Destroy();
	}

	// 重新建立玩家与商店的合法交互关系
	TestTrue(TEXT("Player should re-establish interaction with shop"),
		PlayerComp->TryBeginInventoryInteraction(ShopActor));

	// 5) 向商店注入带买卖价格的种子道具，向玩家注入初始金钱，测试真实端到端 Buy / Sell 指令
	FNI_ItemManifest SeedManifest;
	SeedManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
	SeedManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
	FNI_StackableFragment StackFrag;
	StackFrag.SetStackCount(5);
	StackFrag.SetMaxStackSize(99);
	SeedManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));
	FNI_PriceFragment BuyPriceFrag;
	BuyPriceFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
	BuyPriceFrag.SetPrice(10);
	SeedManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPriceFrag));
	FNI_PriceFragment SellPriceFrag;
	SellPriceFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
	SellPriceFrag.SetPrice(5);
	SeedManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPriceFrag));
	ShopComp->TryAddItemManifestAtomic(SeedManifest);

	PlayerComp->SetMoney(100);
	TestEqual(TEXT("Initial player money must be 100"), PlayerComp->GetMoney(), 100);
	TestEqual(TEXT("Initial shop seed count must be 5"), ShopComp->GetItemCountByTag(GameItems::Materials::Seed.GetTag()), 5);

	// 6) 执行合法 Buy 指令：玩家从商店购买 2 个种子，单价 10，总价 20
	FNI_InventoryCommand ValidBuyCmd;
	ValidBuyCmd.CommandType = ENI_InventoryCommandType::Buy;
	ValidBuyCmd.SourceSide = ENI_InventoryInteractionSide::Target;
	ValidBuyCmd.SourceInventoryId = TEXT("TestShopInv");
	ValidBuyCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	ValidBuyCmd.TargetInventoryId = TEXT("TestPlayerInv");
	ValidBuyCmd.TargetInventory = PlayerComp;
	ValidBuyCmd.SourceSlotIndex = 0;
	ValidBuyCmd.TargetSlotIndex = 0;
	ValidBuyCmd.Quantity = 2;

	const FNI_InventoryTransactionResult ValidBuyResult = PlayerComp->ExecuteInventoryCommand(ValidBuyCmd);
	TestTrue(TEXT("End-to-end Buy command must succeed"), ValidBuyResult.bSuccess);
	TestEqual(TEXT("Player money must decrease by 20"), PlayerComp->GetMoney(), 80);
	TestEqual(TEXT("Shop money must increase by 20"), ShopComp->GetMoney(), 20);
	TestEqual(TEXT("Player must have 2 seeds"), PlayerComp->GetItemCountByTag(GameItems::Materials::Seed.GetTag()), 2);
	TestEqual(TEXT("Shop must have 3 seeds remaining"), ShopComp->GetItemCountByTag(GameItems::Materials::Seed.GetTag()), 3);

	// 7) 执行合法 Sell 指令：玩家向商店卖出 1 个种子，单价 5，总价 5
	FNI_InventoryCommand ValidSellCmd;
	ValidSellCmd.CommandType = ENI_InventoryCommandType::Sell;
	ValidSellCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	ValidSellCmd.SourceInventoryId = TEXT("TestPlayerInv");
	ValidSellCmd.TargetSide = ENI_InventoryInteractionSide::Target;
	ValidSellCmd.TargetInventoryId = TEXT("TestShopInv");
	ValidSellCmd.TargetInventory = ShopComp;
	ValidSellCmd.SourceSlotIndex = 0;
	ValidSellCmd.TargetSlotIndex = 0;
	ValidSellCmd.Quantity = 1;

	const FNI_InventoryTransactionResult ValidSellResult = PlayerComp->ExecuteInventoryCommand(ValidSellCmd);
	TestTrue(TEXT("End-to-end Sell command must succeed"), ValidSellResult.bSuccess);
	TestEqual(TEXT("Player money must increase by 5"), PlayerComp->GetMoney(), 85);
	TestEqual(TEXT("Shop money must decrease by 5"), ShopComp->GetMoney(), 15);
	TestEqual(TEXT("Player must have 1 seed remaining"), PlayerComp->GetItemCountByTag(GameItems::Materials::Seed.GetTag()), 1);
	TestEqual(TEXT("Shop must have 4 seeds"), ShopComp->GetItemCountByTag(GameItems::Materials::Seed.GetTag()), 4);

	ShopActor->Destroy();
	PlayerActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 10. [Regression Fix 2] EndInventoryInteraction 菜单关闭状态流转测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AAAEndInteractionMenuClosingTest,
	"NormalInventory.AAA.EndInteractionMenuClosing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AAAEndInteractionMenuClosingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = CreateTestActor(World, PlayerComp);
	UNI_InventoryBaseComponent* TargetComp = nullptr;
	AActor* TargetActor = CreateTestActor(World, TargetComp);
	if (!PlayerActor || !PlayerComp || !TargetActor || !TargetComp)
	{
		if (PlayerActor) PlayerActor->Destroy();
		if (TargetActor) TargetActor->Destroy();
		World->DestroyWorld(false);
		return false;
	}

	TargetComp->SetAllowExternalInteraction(true);
	TargetComp->SetInteractionPermissions(true, true, true);
	PlayerComp->TryBeginInventoryInteraction(TargetActor);

	PlayerComp->bInteractionOpenedMenus = true;
	TestTrue(TEXT("bInteractionOpenedMenus must initially be true"), PlayerComp->bInteractionOpenedMenus);

	PlayerComp->EndInventoryInteraction();

	TestFalse(TEXT("bInteractionOpenedMenus must be cleared to false on EndInventoryInteraction"),
		PlayerComp->bInteractionOpenedMenus);

	TargetActor->Destroy();
	PlayerActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 11. [Regression Fix 4] UNI_InventoryGrid::OnInventoryMenuToggled 隐藏页签防重算测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AAAInventoryGridHiddenTabToggleTest,
	"NormalInventory.AAA.InventoryGridHiddenTabToggle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AAAInventoryGridHiddenTabToggleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	UNI_InventoryGrid* Grid = NewObject<UNI_InventoryGrid>(World);
	if (!TestNotNull(TEXT("InventoryGrid must be valid"), Grid))
	{
		World->DestroyWorld(false);
		return false;
	}

	Grid->SetVisibility(ESlateVisibility::Collapsed);
	TestFalse(TEXT("Grid must not be visible when collapsed"), Grid->IsVisible());

	Grid->OnInventoryMenuToggled(true);

	TestEqual(TEXT("Grid visibility must remain Collapsed on menu open"),
		Grid->GetVisibility(), ESlateVisibility::Collapsed);

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
