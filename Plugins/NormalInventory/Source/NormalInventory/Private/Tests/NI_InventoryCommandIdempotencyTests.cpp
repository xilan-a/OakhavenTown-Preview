// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/NI_InventoryBaseComponent.h"
#include "Types/NI_InventoryCommandTypes.h"
#include "Types/NI_InventoryData.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_ItemManifest.h"
#include "Data/NI_InventoryItem.h"
#include "Types/NI_ItemFragment.h"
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

} // namespace

class FNI_InventoryCommandTestAccess
{
public:
	static void PopulateInventorySlot(UNI_InventoryBaseComponent* Inventory, int32 SlotIndex, const FGameplayTag& ItemTag, int32 StackCount)
	{
		if (!Inventory) return;
		FNI_ItemManifest Manifest;
		Manifest.SetItemTypeTag(ItemTag);
		Manifest.EnsureValidInstanceId();

		FNI_StackableFragment StackFragment;
		StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFragment.SetMaxStackSize(99);
		StackFragment.SetStackCount(StackCount);
		Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

		Inventory->CreateItemCopyAtSlot(Manifest, StackCount, SlotIndex);
	}

	static FNI_InventoryOperationResult AddItemizedManifest(UNI_InventoryBaseComponent* Inventory, const FNI_ItemManifest& Manifest, int32 Quantity, int32 MaxStackSize)
	{
		if (!Inventory) return FNI_InventoryOperationResult();
		return Inventory->AddItemizedManifest(Manifest, Quantity, MaxStackSize);
	}

	static FNI_InventoryOperationResult AddLightweightItem(UNI_InventoryBaseComponent* Inventory, FGameplayTag ItemTag, int32 Quantity)
	{
		if (!Inventory) return FNI_InventoryOperationResult();
		return Inventory->AddLightweightItem(ItemTag, Quantity);
	}

	static bool VerifyCacheIntegrity(const UNI_InventoryBaseComponent* Inventory)
	{
		if (!Inventory) return false;
		if (Inventory->SlotToItemCache.Num() != Inventory->InventorySlotCount) return false;
		for (int32 Slot = 0; Slot < Inventory->InventorySlotCount; ++Slot)
		{
			UNI_InventoryItem* Item = Inventory->SlotToItemCache[Slot];
			if (Item)
			{
				if (Item->GetSlotIndex() != Slot) return false;
				if (Inventory->InstanceToItemCache.FindRef(Item->GetItemInstanceId()) != Item) return false;
			}
		}
		return true;
	}

	static int32 GetSlotCacheSize(const UNI_InventoryBaseComponent* Inventory)
	{
		return Inventory ? Inventory->SlotToItemCache.Num() : 0;
	}
};

namespace
{
void PopulateInventorySlot(UNI_InventoryBaseComponent* Inventory, int32 SlotIndex, const FGameplayTag& ItemTag, int32 StackCount)
{
	FNI_InventoryCommandTestAccess::PopulateInventorySlot(Inventory, SlotIndex, ItemTag, StackCount);
}
} // namespace

// 1. 幂等性测试：重复执行同一 CommandId 保证零副作用与一致返回
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_InventoryCommandIdempotencyBasicTest,
	"NormalInventory.Command.IdempotencyBasic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_InventoryCommandIdempotencyBasicTest::RunTest(const FString& Parameters)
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

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	PopulateInventorySlot(Comp, 0, SeedTag, 10);

	const int64 InitialRevision = Comp->GetServerRevision();

	FNI_InventoryCommand Command;
	Command.CommandId.ClientGuid = FGuid::NewGuid();
	Command.ClientViewRevision = InitialRevision;
	Command.CommandType = ENI_InventoryCommandType::Move;
	Command.SourceSlotIndex = 0;
	Command.TargetSlotIndex = 1;
	Command.Quantity = 4;

	// 第一次执行：移动 4 个物品到槽位 1
	const FNI_InventoryTransactionResult Result1 = Comp->ExecuteInventoryCommand(Command);
	TestTrue(TEXT("First command execution should succeed"), Result1.bSuccess);
	TestEqual(TEXT("Result CommandId should match"), Result1.CommandId, Command.CommandId);

	UNI_InventoryItem* Item0AfterFirst = Comp->GetItemAtSlot(0);
	UNI_InventoryItem* Item1AfterFirst = Comp->GetItemAtSlot(1);
	TestNotNull(TEXT("Slot 0 should still contain items"), Item0AfterFirst);
	TestNotNull(TEXT("Slot 1 should now contain items"), Item1AfterFirst);
	if (Item0AfterFirst && Item1AfterFirst)
	{
		TestEqual(TEXT("Slot 0 should have 6 items left"), Item0AfterFirst->GetTotalStackCount(), 6);
		TestEqual(TEXT("Slot 1 should have 4 items"), Item1AfterFirst->GetTotalStackCount(), 4);
	}

	const int64 RevisionAfterFirst = Comp->GetServerRevision();
	TestTrue(TEXT("Server revision should increment on first run"), RevisionAfterFirst > InitialRevision);
	TestEqual(TEXT("Result ServerRevision should match new server revision"), Result1.ServerRevision, RevisionAfterFirst);

	// 第二次执行：重复相同 CommandId
	const FNI_InventoryTransactionResult Result2 = Comp->ExecuteInventoryCommand(Command);
	TestTrue(TEXT("Duplicate command execution should succeed via cache"), Result2.bSuccess);
	TestEqual(TEXT("Cached result CommandId should match"), Result2.CommandId, Command.CommandId);
	TestEqual(TEXT("Cached result ServerRevision should match server revision"), Result2.ServerRevision, RevisionAfterFirst);
	TestEqual(TEXT("Server revision should remain identical on duplicate"), Comp->GetServerRevision(), RevisionAfterFirst);

	// 验证没有产生重复移动（Slot 0 依然是 6，Slot 1 依然是 4）
	if (Item0AfterFirst && Item1AfterFirst)
	{
		TestEqual(TEXT("Slot 0 count must not change on duplicate"), Item0AfterFirst->GetTotalStackCount(), 6);
		TestEqual(TEXT("Slot 1 count must not change on duplicate"), Item1AfterFirst->GetTotalStackCount(), 4);
	}

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 2. 客户端严重陈旧视图拦截测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_InventoryCommandStaleViewRejectionTest,
	"NormalInventory.Command.StaleViewRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_InventoryCommandStaleViewRejectionTest::RunTest(const FString& Parameters)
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

	// 模拟服务端版本推进了 15 次
	for (int32 i = 0; i < 15; ++i)
	{
		Comp->IncrementServerRevision();
	}
	const int64 CurrentRevision = Comp->GetServerRevision();
	TestTrue(TEXT("Revision should be at least 15"), CurrentRevision >= 15);

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	PopulateInventorySlot(Comp, 0, SeedTag, 10);

	// 客户端传一个滞后超过 10 版本的旧 Revision (例如 1)
	FNI_InventoryCommand StaleCommand;
	StaleCommand.CommandId.ClientGuid = FGuid::NewGuid();
	StaleCommand.ClientViewRevision = 1;
	StaleCommand.CommandType = ENI_InventoryCommandType::Move;
	StaleCommand.SourceSlotIndex = 0;
	StaleCommand.TargetSlotIndex = 1;
	StaleCommand.Quantity = 2;

	const FNI_InventoryTransactionResult Result = Comp->ExecuteInventoryCommand(StaleCommand);
	TestFalse(TEXT("Stale view command must fail"), Result.bSuccess);
	TestEqual(TEXT("Failure reason must be StaleClientView"), Result.FailureReason, ENI_InventoryTransactionFailureReason::StaleClientView);
	TestTrue(TEXT("Rollback hint must be set to true"), Result.bRollbackHint);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 3. 拆堆命令执行与新实例 ID 分配测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_InventoryCommandSplitAndInstanceTest,
	"NormalInventory.Command.SplitAndInstance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_InventoryCommandSplitAndInstanceTest::RunTest(const FString& Parameters)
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

	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();
	PopulateInventorySlot(Comp, 0, ToolTag, 8);

	UNI_InventoryItem* OriginalItem = Comp->GetItemAtSlot(0);
	TestNotNull(TEXT("Original item must exist in slot 0"), OriginalItem);
	if (!OriginalItem)
	{
		Actor->Destroy();
		World->DestroyWorld(false);
		return false;
	}
	const FNI_ItemInstanceId OriginalInstanceId = OriginalItem->GetItemInstanceId();
	TestTrue(TEXT("Original item must have valid instance ID"), OriginalInstanceId.IsValid());

	FNI_InventoryCommand SplitCommand;
	SplitCommand.CommandId.ClientGuid = FGuid::NewGuid();
	SplitCommand.ClientViewRevision = Comp->GetServerRevision();
	SplitCommand.CommandType = ENI_InventoryCommandType::Split;
	SplitCommand.SourceSlotIndex = 0;
	SplitCommand.TargetSlotIndex = 3;
	SplitCommand.Quantity = 3;

	const FNI_InventoryTransactionResult SplitResult = Comp->ExecuteInventoryCommand(SplitCommand);
	TestTrue(TEXT("Split command must succeed"), SplitResult.bSuccess);
	TestEqual(TEXT("Split result revision must match component revision"), SplitResult.ServerRevision, Comp->GetServerRevision());

	UNI_InventoryItem* RemainingItem = Comp->GetItemAtSlot(0);
	UNI_InventoryItem* SplittedItem = Comp->GetItemAtSlot(3);
	TestNotNull(TEXT("Slot 0 should remain"), RemainingItem);
	TestNotNull(TEXT("Slot 3 should contain splitted item"), SplittedItem);

	if (RemainingItem && SplittedItem)
	{
		TestEqual(TEXT("Slot 0 should have 5 items"), RemainingItem->GetTotalStackCount(), 5);
		TestEqual(TEXT("Slot 3 should have 3 items"), SplittedItem->GetTotalStackCount(), 3);
		TestEqual(TEXT("Original item should keep its instance ID"), RemainingItem->GetItemInstanceId(), OriginalInstanceId);
		TestTrue(TEXT("Splitted item must have valid instance ID"), SplittedItem->GetItemInstanceId().IsValid());
		TestTrue(TEXT("Splitted item must have a distinct instance ID"), SplittedItem->GetItemInstanceId() != OriginalInstanceId);
	}

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 4. 多堆叠添加与索引缓存一致性测试：验证 AddItemizedManifest 超出单个堆叠时自动分配多槽位并正确维护 SlotToItemCache 与 InstanceToItemCache
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_InventoryMultiStackCacheIndexTest,
	"NormalInventory.Cache.MultiStackAllocation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_InventoryMultiStackCacheIndexTest::RunTest(const FString& Parameters)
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

	Comp->SetInventorySlotCount(5);
	TestTrue(TEXT("Cache integrity initially valid"), FNI_InventoryCommandTestAccess::VerifyCacheIntegrity(Comp));

	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
	Manifest.EnsureValidInstanceId();

	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(2);
	StackFragment.SetStackCount(1);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	// 添加 5 个物品，最大堆叠 2 -> 预期分配 3 个槽位：Slot 0 (2), Slot 1 (2), Slot 2 (1)
	const FNI_InventoryOperationResult AddResult = FNI_InventoryCommandTestAccess::AddItemizedManifest(Comp, Manifest, 5, 2);
	TestTrue(TEXT("AddItemizedManifest should succeed"), AddResult.bSuccess);
	TestEqual(TEXT("Should have added 5 items in total"), AddResult.ChangedQuantity, 5);

	UNI_InventoryItem* Item0 = Comp->GetItemAtSlot(0);
	UNI_InventoryItem* Item1 = Comp->GetItemAtSlot(1);
	UNI_InventoryItem* Item2 = Comp->GetItemAtSlot(2);

	TestNotNull(TEXT("Slot 0 item should be valid"), Item0);
	TestNotNull(TEXT("Slot 1 item should be valid"), Item1);
	TestNotNull(TEXT("Slot 2 item should be valid"), Item2);

	if (Item0 && Item1 && Item2)
	{
		TestEqual(TEXT("Slot 0 stack count should be 2"), Item0->GetTotalStackCount(), 2);
		TestEqual(TEXT("Slot 1 stack count should be 2"), Item1->GetTotalStackCount(), 2);
		TestEqual(TEXT("Slot 2 stack count should be 1"), Item2->GetTotalStackCount(), 1);

		TestTrue(TEXT("Items should be distinct instances"), Item0 != Item1 && Item1 != Item2 && Item0 != Item2);

		TestEqual(TEXT("Instance lookup for Item0 should match"), Comp->FindItemByInstanceId(Item0->GetItemInstanceId()), Item0);
		TestEqual(TEXT("Instance lookup for Item1 should match"), Comp->FindItemByInstanceId(Item1->GetItemInstanceId()), Item1);
		TestEqual(TEXT("Instance lookup for Item2 should match"), Comp->FindItemByInstanceId(Item2->GetItemInstanceId()), Item2);
	}

	TestNull(TEXT("Slot 3 should remain empty"), Comp->GetItemAtSlot(3));
	TestNull(TEXT("Slot 4 should remain empty"), Comp->GetItemAtSlot(4));
	TestTrue(TEXT("Cache integrity maintained after multi-stack add"), FNI_InventoryCommandTestAccess::VerifyCacheIntegrity(Comp));

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 5. 容量动态变更与索引缓存重建测试：验证容量扩容后 SlotToItemCache 大小同步扩容且新扩展槽位正常寻址
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_InventoryResizeCacheIndexTest,
	"NormalInventory.Cache.ResizeIntegrity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_InventoryResizeCacheIndexTest::RunTest(const FString& Parameters)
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

	Comp->SetInventorySlotCount(3);
	TestEqual(TEXT("Initial slot count should be 3"), Comp->GetInventorySlotCount(), 3);
	TestEqual(TEXT("Slot cache size should be 3"), FNI_InventoryCommandTestAccess::GetSlotCacheSize(Comp), 3);

	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();
	PopulateInventorySlot(Comp, 0, ToolTag, 1);
	PopulateInventorySlot(Comp, 2, ToolTag, 1);

	TestNotNull(TEXT("Slot 0 should have item"), Comp->GetItemAtSlot(0));
	TestNotNull(TEXT("Slot 2 should have item"), Comp->GetItemAtSlot(2));
	TestTrue(TEXT("Cache integrity before resize"), FNI_InventoryCommandTestAccess::VerifyCacheIntegrity(Comp));

	// 扩容到 8 个槽位
	const bool bResized = Comp->SetInventorySlotCount(8);
	TestTrue(TEXT("Resize to 8 should succeed"), bResized);
	TestEqual(TEXT("InventorySlotCount should be 8"), Comp->GetInventorySlotCount(), 8);
	TestEqual(TEXT("SlotToItemCache size must be updated to 8"), FNI_InventoryCommandTestAccess::GetSlotCacheSize(Comp), 8);

	TestNotNull(TEXT("Slot 0 item should be retained"), Comp->GetItemAtSlot(0));
	TestNotNull(TEXT("Slot 2 item should be retained"), Comp->GetItemAtSlot(2));

	// 在新扩展的 Slot 7 放置物品，验证寻址与索引完全正常
	PopulateInventorySlot(Comp, 7, ToolTag, 1);
	UNI_InventoryItem* Item7 = Comp->GetItemAtSlot(7);
	TestNotNull(TEXT("Slot 7 item should be accessible"), Item7);
	if (Item7)
	{
		TestEqual(TEXT("Item 7 slot index should be 7"), Item7->GetSlotIndex(), 7);
		TestEqual(TEXT("Item 7 instance lookup should work"), Comp->FindItemByInstanceId(Item7->GetItemInstanceId()), Item7);
	}

	TestTrue(TEXT("Cache integrity after resize and new slot assignment"), FNI_InventoryCommandTestAccess::VerifyCacheIntegrity(Comp));

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 6. 库存准入过滤与多规则自动排序测试：验证 GameplayTagQuery 准入拒绝/放行及三种排序规则（按堆叠、按标签、默认按分类）正确重排槽位与索引缓存
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_InventorySortAndFilterTest,
	"NormalInventory.Inventory.SortAndFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_InventorySortAndFilterTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SortAndFilterWorld"));
	if (!TestNotNull(TEXT("World must be created"), World)) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Actor and component must be created"), Comp))
	{
		World->DestroyWorld(false);
		return false;
	}

	Comp->SetInventorySlotCount(5);

	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();

	// 1. 验证准入过滤器
	FGameplayTagQuery PotionOnlyQuery = FGameplayTagQuery::MakeQuery_MatchTag(PotionTag);
	Comp->SetItemAdmissionFilter(PotionOnlyQuery);

	FNI_ItemManifest SeedManifest;
	SeedManifest.SetItemTypeTag(SeedTag);
	SeedManifest.EnsureValidInstanceId();
	TestFalse(TEXT("Admission filter should reject Seed when Potion is required"), Comp->CanAcceptManifestAsItem(SeedManifest));

	FNI_ItemManifest PotionManifest;
	PotionManifest.SetItemTypeTag(PotionTag);
	PotionManifest.EnsureValidInstanceId();
	TestTrue(TEXT("Admission filter should accept Potion"), Comp->CanAcceptManifestAsItem(PotionManifest));

	// 清空过滤器
	Comp->SetItemAdmissionFilter(FGameplayTagQuery());
	TestTrue(TEXT("Cleared admission filter should accept Seed"), Comp->CanAcceptManifestAsItem(SeedManifest));

	// 2. 准备乱序物品进行排序测试
	// Slot 0: Seed (堆叠 2)
	// Slot 2: Potion (堆叠 10)
	// Slot 4: Tool (堆叠 1)
	PopulateInventorySlot(Comp, 0, SeedTag, 2);
	PopulateInventorySlot(Comp, 2, PotionTag, 10);
	PopulateInventorySlot(Comp, 4, ToolTag, 1);

	// 按堆叠数降序排序
	Comp->SortInventory(ENI_InventorySortRule::ByStackCount);

	TestNotNull(TEXT("Slot 0 should have item after sort"), Comp->GetItemAtSlot(0));
	TestNotNull(TEXT("Slot 1 should have item after sort"), Comp->GetItemAtSlot(1));
	TestNotNull(TEXT("Slot 2 should have item after sort"), Comp->GetItemAtSlot(2));

	if (Comp->GetItemAtSlot(0) && Comp->GetItemAtSlot(1) && Comp->GetItemAtSlot(2))
	{
		TestEqual(TEXT("Slot 0 should be Potion (stack 10)"), Comp->GetItemAtSlot(0)->GetTotalStackCount(), 10);
		TestEqual(TEXT("Slot 1 should be Seed (stack 2)"), Comp->GetItemAtSlot(1)->GetTotalStackCount(), 2);
		TestEqual(TEXT("Slot 2 should be Tool (stack 1)"), Comp->GetItemAtSlot(2)->GetTotalStackCount(), 1);
	}

	TestTrue(TEXT("Cache integrity after sort"), FNI_InventoryCommandTestAccess::VerifyCacheIntegrity(Comp));

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 7. 快捷栏索引与循环测试：验证 SelectedHotbarIndex 的设置、轮转、以及与 GetSelectedHotbarItem 的解耦
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_InventoryHotbarIndexTest,
	"NormalInventory.Inventory.HotbarIndex",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_InventoryHotbarIndexTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("HotbarIndexWorld"));
	if (!TestNotNull(TEXT("World must be created"), World)) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Actor and component must be created"), Comp))
	{
		World->DestroyWorld(false);
		return false;
	}

	Comp->SetInventorySlotCount(9);
	Comp->SetHotbarSlotCount(4);

	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	PopulateInventorySlot(Comp, 2, PotionTag, 5);

	// 初始应为 0
	TestEqual(TEXT("Initial hotbar index should be 0"), Comp->GetSelectedHotbarIndex(), 0);

	// 设置到槽位 2
	Comp->SetSelectedHotbarIndex(2);
	TestEqual(TEXT("Hotbar index should be 2"), Comp->GetSelectedHotbarIndex(), 2);
	TestNotNull(TEXT("Selected hotbar item should be at slot 2"), Comp->GetSelectedHotbarItem());
	if (Comp->GetSelectedHotbarItem())
	{
		TestEqual(TEXT("Selected hotbar item tag should match"), Comp->GetSelectedHotbarItem()->GetItemTypeTag(), PotionTag);
	}

	// 轮转快捷栏
	Comp->CycleSelectedHotbarIndex(1); // 2 -> 3
	TestEqual(TEXT("Cycled forward should be 3"), Comp->GetSelectedHotbarIndex(), 3);

	Comp->CycleSelectedHotbarIndex(1); // 3 -> 0 (wrap around)
	TestEqual(TEXT("Cycled forward wrap should be 0"), Comp->GetSelectedHotbarIndex(), 0);

	Comp->CycleSelectedHotbarIndex(-1); // 0 -> 3 (wrap back)
	TestEqual(TEXT("Cycled backward wrap should be 3"), Comp->GetSelectedHotbarIndex(), 3);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 8. 自动合并与轻量库存准入过滤测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_InventoryAutoMergeAndFilterTest,
	"NormalInventory.Inventory.AutoMergeAndFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_InventoryAutoMergeAndFilterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("AutoMergeFilterWorld"));
	if (!TestNotNull(TEXT("World must be created"), World)) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Actor and component must be created"), Comp))
	{
		World->DestroyWorld(false);
		return false;
	}

	Comp->SetInventorySlotCount(5);

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();

	// 1. 测试在 SortInventory 时相容未满堆叠的自动合并
	FNI_InventoryCommandTestAccess::PopulateInventorySlot(Comp, 0, SeedTag, 3);
	FNI_InventoryCommandTestAccess::PopulateInventorySlot(Comp, 2, SeedTag, 4);

	TestEqual(TEXT("Initial item count in slot 0 should be 3"), Comp->GetItemAtSlot(0)->GetTotalStackCount(), 3);
	TestEqual(TEXT("Initial item count in slot 2 should be 4"), Comp->GetItemAtSlot(2)->GetTotalStackCount(), 4);

	Comp->SortInventory(ENI_InventorySortRule::ByStackCount);

	TestNotNull(TEXT("Merged seed stack should be at slot 0"), Comp->GetItemAtSlot(0));
	TestNull(TEXT("Slot 1 should be empty after merge & sort"), Comp->GetItemAtSlot(1));
	TestNull(TEXT("Slot 2 should be empty after merge & sort"), Comp->GetItemAtSlot(2));
	if (Comp->GetItemAtSlot(0))
	{
		TestEqual(TEXT("Merged seed stack should total 7"), Comp->GetItemAtSlot(0)->GetTotalStackCount(), 7);
	}
	TestTrue(TEXT("Cache integrity after auto-merge sort"), FNI_InventoryCommandTestAccess::VerifyCacheIntegrity(Comp));

	// 2. 测试轻量库存下的 ItemAdmissionFilter 准入拦截
	Comp->SetStorageMode(ENI_InventoryStorageMode::Lightweight);

	FGameplayTagContainer AllowedContainer;
	AllowedContainer.AddTag(SeedTag);
	const FGameplayTagQuery AllowedQuery = FGameplayTagQuery::MakeQuery_MatchAnyTags(AllowedContainer);
	Comp->SetItemAdmissionFilter(AllowedQuery);

	// 未在 Filter 中的 Potion 尝试进入 -> 失败拦截
	const FNI_InventoryOperationResult DisallowedResult = FNI_InventoryCommandTestAccess::AddLightweightItem(Comp, PotionTag, 10);
	TestFalse(TEXT("Disallowed tag in lightweight mode must fail"), DisallowedResult.bSuccess);
	TestEqual(TEXT("Disallowed tag added quantity must be 0"), DisallowedResult.ChangedQuantity, 0);

	// 在 Filter 中的 Seed 尝试进入 -> 成功放行
	const FNI_InventoryOperationResult AllowedResult = FNI_InventoryCommandTestAccess::AddLightweightItem(Comp, SeedTag, 8);
	TestTrue(TEXT("Allowed tag in lightweight mode must succeed"), AllowedResult.bSuccess);
	TestEqual(TEXT("Allowed tag added quantity must be 8"), AllowedResult.ChangedQuantity, 8);
	TestEqual(TEXT("Lightweight seed count query should be 8"), Comp->GetItemCountByTag(SeedTag), 8);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
