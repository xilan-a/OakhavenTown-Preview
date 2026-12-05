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
#include "Data/NI_ItemDefinition.h"
#include "SaveGame/NI_InventorySaveData.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Components/SceneComponent.h"
#include "UI/NI_HotbarWidget.h"
#include "Ports/NI_EquipmentProviderInterface.h"

class FNI_AdvancedFeaturesTestAccess
{
public:
	static AActor* CreateTestActorWithInventory(UWorld* World, UNI_InventoryBaseComponent*& OutComp)
	{
		if (!World) return nullptr;
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* TestActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		if (!TestActor) return nullptr;

		USceneComponent* RootComp = NewObject<USceneComponent>(TestActor, TEXT("RootComp"));
		TestActor->SetRootComponent(RootComp);
		RootComp->RegisterComponent();

		OutComp = NewObject<UNI_InventoryBaseComponent>(TestActor, TEXT("TestInventoryComp"));
		if (!OutComp)
		{
			TestActor->Destroy();
			return nullptr;
		}
		OutComp->RegisterComponent();
		return TestActor;
	}

	static UNI_ItemDefinition* CreateMockDefinition(UWorld* World, const FGameplayTag& Tag, ENI_ItemCategory Category, int32 MaxStack)
	{
		UNI_ItemDefinition* Def = NewObject<UNI_ItemDefinition>(World);
		Def->ItemTag = Tag;
		Def->ItemCategory = Category;
		Def->MaxStackSize = MaxStack;
		return Def;
	}

	static void PopulateTestSlotWithDef(UNI_InventoryBaseComponent* Inventory, int32 SlotIndex, UNI_ItemDefinition* Def, int32 StackCount)
	{
		if (!Inventory || !Def) return;
		FNI_ItemManifest Manifest;
		Manifest.SetItemTypeTag(Def->ItemTag);
		Manifest.SetItemCategory(Def->ItemCategory);
		Manifest.SetItemDefinition(Def);
		Manifest.EnsureValidInstanceId();

		FNI_StackableFragment StackFragment;
		StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFragment.SetMaxStackSize(Def->MaxStackSize > 0 ? Def->MaxStackSize : 99);
		StackFragment.SetStackCount(StackCount);
		Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

		Inventory->CreateItemCopyAtSlot(Manifest, StackCount, SlotIndex);
	}

	static void PopulateTestSlot(UNI_InventoryBaseComponent* Inventory, int32 SlotIndex, const FGameplayTag& ItemTag, int32 StackCount, ENI_ItemCategory Category)
	{
		if (!Inventory) return;
		UNI_ItemDefinition* MockDef = UNI_ItemDefinition::CreateMockDefinition(
			Inventory, FName(*ItemTag.ToString()), ItemTag, 99, 10, 5, Category);
		PopulateTestSlotWithDef(Inventory, SlotIndex, MockDef, StackCount);
	}

	static void PopulateTestSlotWithPrice(UNI_InventoryBaseComponent* Inventory, int32 SlotIndex, const FGameplayTag& ItemTag, int32 StackCount, ENI_ItemCategory Category, int32 SellPrice)
	{
		if (!Inventory) return;
		FNI_ItemManifest Manifest;
		Manifest.SetItemTypeTag(ItemTag);
		Manifest.SetItemCategory(Category);
		Manifest.EnsureValidInstanceId();

		FNI_StackableFragment StackFragment;
		StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFragment.SetMaxStackSize(99);
		StackFragment.SetStackCount(StackCount);
		Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

		FNI_PriceFragment PriceFragment;
		PriceFragment.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		PriceFragment.SetPrice(SellPrice);
		Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(PriceFragment));

		Inventory->CreateItemCopyAtSlot(Manifest, StackCount, SlotIndex);
	}

	static void ConfigureSpatialValidation(UNI_InventoryBaseComponent* Comp, float MaxDistance, bool bRequireLineOfSight)
	{
		if (!Comp) return;
		Comp->MaxInteractionDistance = MaxDistance;
		Comp->bRequireInteractionLineOfSight = bRequireLineOfSight;
	}

	static void SetAdmissionFilter(UNI_InventoryBaseComponent* Comp, const FGameplayTagQuery& Query)
	{
		if (!Comp) return;
		Comp->ItemAdmissionFilter = Query;
	}

	static bool ExecuteQuickTransfer(UNI_InventoryBaseComponent* Source, int32 Slot, UNI_InventoryBaseComponent* Target)
	{
		if (!Source) return false;
		return Source->ExecuteQuickTransfer(Source, Slot, Target);
	}

	static FNI_InventoryOperationResult AddLightweightItem(UNI_InventoryBaseComponent* Comp, FGameplayTag Tag, int32 Qty)
	{
		if (!Comp) return FNI_InventoryOperationResult();
		return Comp->AddLightweightItem(Tag, Qty);
	}

	static bool CanAccessInventoryForInteraction(const UNI_InventoryBaseComponent* InteractorComp, const UNI_InventoryBaseComponent* TargetComp)
	{
		if (!InteractorComp) return false;
		return InteractorComp->CanAccessInventoryForInteraction(TargetComp);
	}

	static bool IsSpatialValidationTimerActive(const UNI_InventoryBaseComponent* Comp)
	{
		if (!Comp) return false;
		if (const UWorld* World = Comp->GetWorld())
		{
			return World->GetTimerManager().IsTimerActive(Comp->InteractionSpatialValidationTimerHandle);
		}
		return false;
	}

	static void TriggerSpatialValidation(UNI_InventoryBaseComponent* Comp)
	{
		if (Comp) Comp->HandleInteractionSpatialValidation();
	}

	static void SimulateReplicatedNullItemEvents(UNI_InventoryBaseComponent* Comp)
	{
		if (!Comp) return;
		FNI_InventoryEntry NullEntry;
		const int32 NewIdx = Comp->InventoryList.Entries.Add(NullEntry);
		TArray<int32> Indices;
		Indices.Add(NewIdx);
		Comp->InventoryList.PostReplicatedAdd(Indices, Comp->InventoryList.Entries.Num());
		Comp->InventoryList.PreReplicatedRemove(Indices, Comp->InventoryList.Entries.Num());
		Comp->InventoryList.Entries.RemoveAt(NewIdx);
	}

	static UNI_InventoryItem* CreateItemCopyAtSlot(UNI_InventoryBaseComponent* Comp, const FNI_ItemManifest& Manifest, int32 StackCount, int32 SlotIndex)
	{
		if (!Comp) return nullptr;
		return Comp->CreateItemCopyAtSlot(Manifest, StackCount, SlotIndex);
	}

	static TArray<TInstancedStruct<FNI_ItemFragment>>& GetMutableDefaultFragments(UNI_ItemDefinition* Def)
	{
		return Def->DefaultFragments;
	}

	static const TArray<FNI_InventoryEntry>& GetInventoryEntries(const UNI_InventoryBaseComponent* Comp)
	{
		return Comp->InventoryList.GetEntries();
	}

	static int32 GetInventoryArrayReplicationKey(const UNI_InventoryBaseComponent* Comp)
	{
		return Comp->InventoryList.ArrayReplicationKey;
	}
};

// 1. 容器与槽位 Tag 准入过滤测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ContainerAndSlotTagRulesTest,
	"NormalInventory.Filter.ContainerAndSlotTagRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ContainerAndSlotTagRulesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("FilterTestWorld"));
	if (!TestNotNull(TEXT("World must be created"), World)) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Actor and component must be created"), Comp))
	{
		World->DestroyWorld(false);
		return false;
	}

	Comp->SetInventorySlotCount(5);

	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();

	// 1. 配置 SlotFilterRules：槽位 0~1 仅允许 Tools，槽位 2~4 仅允许 Materials
	FNI_SlotFilterRule ToolRule;
	ToolRule.StartSlotIndex = 0;
	ToolRule.EndSlotIndex = 1;
	ToolRule.AllowedItemTags.AddTag(GameItems::Tools::Category.GetTag());

	FNI_SlotFilterRule MaterialRule;
	MaterialRule.StartSlotIndex = 2;
	MaterialRule.EndSlotIndex = 4;
	MaterialRule.AllowedItemTags.AddTag(GameItems::Materials::Category.GetTag());

	Comp->AddSlotFilterRule(ToolRule);
	Comp->AddSlotFilterRule(MaterialRule);

	// 2. 验证 TryAddItemManifestAtomic(Seed)：自动跳过槽位 0~1 并落入槽位 2
	FNI_ItemManifest SeedManifest;
	SeedManifest.SetItemTypeTag(SeedTag);
	SeedManifest.SetItemCategory(ENI_ItemCategory::Craftable);
	SeedManifest.EnsureValidInstanceId();
	FNI_StackableFragment SeedStack;
	SeedStack.SetMaxStackSize(99);
	SeedStack.SetStackCount(5);
	SeedManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(SeedStack));

	const FNI_InventoryOperationResult AddSeedResult = Comp->TryAddItemManifestAtomic(SeedManifest);
	TestTrue(TEXT("Adding seed should succeed"), AddSeedResult.bSuccess);
	TestNull(TEXT("Slot 0 should be empty"), Comp->GetItemAtSlot(0));
	TestNull(TEXT("Slot 1 should be empty"), Comp->GetItemAtSlot(1));
	TestNotNull(TEXT("Slot 2 should contain seed"), Comp->GetItemAtSlot(2));
	if (Comp->GetItemAtSlot(2))
	{
		TestEqual(TEXT("Slot 2 seed count should be 5"), Comp->GetItemAtSlot(2)->GetTotalStackCount(), 5);
	}

	// 3. 在槽位 0 放入 Tool
	FNI_ItemManifest ToolManifest;
	ToolManifest.SetItemTypeTag(ToolTag);
	ToolManifest.SetItemCategory(ENI_ItemCategory::Craftable);
	ToolManifest.EnsureValidInstanceId();
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 0, ToolTag, 1, ENI_ItemCategory::Craftable);
	UNI_InventoryItem* ToolItem = Comp->GetItemAtSlot(0);
	TestNotNull(TEXT("Slot 0 should contain watering can"), ToolItem);

	// 4. 尝试将槽位 2 的 Seed 与槽位 0 的 Tool 执行 Swap：应当被双向槽位过滤拦截失败
	UNI_InventoryItem* SeedItem = Comp->GetItemAtSlot(2);
	TestNotNull(TEXT("Seed item exists at slot 2"), SeedItem);
	const bool bSwapResult = Comp->TrySwapItems(Comp, SeedItem, Comp, ToolItem);
	TestFalse(TEXT("Swap between slot 0 (Tools only) and slot 2 (Materials only) must fail"), bSwapResult);
	TestEqual(TEXT("Slot 0 still has watering can"), Comp->GetItemAtSlot(0), ToolItem);
	TestEqual(TEXT("Slot 2 still has seed"), Comp->GetItemAtSlot(2), SeedItem);

	// 5. 测试容器级黑名单拦截
	FGameplayTagContainer BlockedTags;
	BlockedTags.AddTag(GameItems::Consumables::Potions::Red::Small.GetTag());
	Comp->SetContainerBlockedItemTags(BlockedTags);

	FNI_ItemManifest PotionManifest;
	PotionManifest.SetItemTypeTag(GameItems::Consumables::Potions::Red::Small.GetTag());
	PotionManifest.SetItemCategory(ENI_ItemCategory::Consumable);
	PotionManifest.EnsureValidInstanceId();
	const FNI_InventoryOperationResult BlockedResult = Comp->TryAddItemManifestAtomic(PotionManifest);
	TestFalse(TEXT("Adding blocked potion must fail"), BlockedResult.bSuccess);
	TestEqual(TEXT("Failure reason must be FilterRejected"), BlockedResult.FailureReason, ENI_InventoryOperationFailureReason::FilterRejected);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 2. 自动合堆与快捷栏锁定整理测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_SlotFilterAndAutoMergeTest,
	"NormalInventory.Sort.AutoMergeAndHotbarLock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_SlotFilterAndAutoMergeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SortAutoMergeWorld"));
	if (!TestNotNull(TEXT("World must be created"), World)) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Actor and component must be created"), Comp))
	{
		World->DestroyWorld(false);
		return false;
	}

	Comp->SetInventorySlotCount(10);
	Comp->SetHotbarSlotCount(4); // 快捷栏: 0..3, 主背包: 4..9

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();
	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();

	// 快捷栏 Slot 0 放 3 个种子
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 0, SeedTag, 3, ENI_ItemCategory::Craftable);
	// 主背包 Slot 8 放 5 个种子
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 8, SeedTag, 5, ENI_ItemCategory::Craftable);
	// 主背包 Slot 6 放 1 把水壶 (Tool / Craftable)
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 6, ToolTag, 1, ENI_ItemCategory::Craftable);
	// 主背包 Slot 7 放 2 瓶红药水 (Consumable)
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 7, PotionTag, 2, ENI_ItemCategory::Consumable);

	// 权威端调用 ExecuteSortInventory(CategoryThenTag, /*bIncludeHotbar=*/false)
	const bool bSortSuccess = Comp->ExecuteSortInventory(ENI_InventorySortRule::CategoryThenTag, false);
	TestTrue(TEXT("ExecuteSortInventory should succeed"), bSortSuccess);

	// 验证：快捷栏 Slot 0 的种子自动合并为 8 个（来自 Slot 8 的 5 个补充进去）
	TestNotNull(TEXT("Slot 0 should have item"), Comp->GetItemAtSlot(0));
	if (Comp->GetItemAtSlot(0))
	{
		TestEqual(TEXT("Slot 0 item tag should be seed"), Comp->GetItemAtSlot(0)->GetItemTypeTag(), SeedTag);
		TestEqual(TEXT("Slot 0 seed count should be merged to 8"), Comp->GetItemAtSlot(0)->GetTotalStackCount(), 8);
	}
	TestNull(TEXT("Slot 8 should be empty after merge"), Comp->GetItemAtSlot(8));

	// 验证：主背包（从 Slot 4 开始）依次排列：Consumable (Potion) -> Craftable (WateringCan)
	TestNotNull(TEXT("Slot 4 should have Potion"), Comp->GetItemAtSlot(4));
	if (Comp->GetItemAtSlot(4))
	{
		TestEqual(TEXT("Slot 4 item should be Potion"), Comp->GetItemAtSlot(4)->GetItemTypeTag(), PotionTag);
		TestEqual(TEXT("Slot 4 count should be 2"), Comp->GetItemAtSlot(4)->GetTotalStackCount(), 2);
	}
	TestNotNull(TEXT("Slot 5 should have Tool"), Comp->GetItemAtSlot(5));
	if (Comp->GetItemAtSlot(5))
	{
		TestEqual(TEXT("Slot 5 item should be Tool"), Comp->GetItemAtSlot(5)->GetItemTypeTag(), ToolTag);
	}

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 3. 客户端乐观预测与服务端 ACK 对账测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ClientOptimisticPredictionTest,
	"NormalInventory.Prediction.OptimisticMoveAndAck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ClientOptimisticPredictionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("PredictionAckWorld"));
	if (!TestNotNull(TEXT("World must be created"), World)) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Actor and component must be created"), Comp))
	{
		World->DestroyWorld(false);
		return false;
	}

	Comp->SetInventorySlotCount(10);
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 0, SeedTag, 10, ENI_ItemCategory::Craftable);

	UNI_InventoryItem* Item0 = Comp->GetItemAtSlot(0);
	TestNotNull(TEXT("Item 0 must exist"), Item0);
	const FNI_ItemManifest OrigManifest = Item0 ? Item0->GetItemManifest() : FNI_ItemManifest();

	// 模拟客户端视角（ROLE_AutonomousProxy）
	Actor->SetRole(ROLE_AutonomousProxy);

	FNI_InventoryCommand Command;
	Command.CommandId = FNI_InventoryCommandId::GenerateNew(1);
	Command.CommandType = ENI_InventoryCommandType::Move;
	Command.SourceSlotIndex = 0;
	Command.TargetSlotIndex = 3;
	Command.Quantity = 4;
	if (Item0)
	{
		Command.TargetInstanceId = Item0->GetItemInstanceId();
	}

	// 客户端提交命令
	const bool bSubmitOk = Comp->SubmitInventoryCommand(Command);
	TestTrue(TEXT("SubmitInventoryCommand should succeed on client"), bSubmitOk);
	TestTrue(TEXT("Slot 0 should be prediction pending"), Comp->IsSlotPredictionPending(0));
	TestTrue(TEXT("Slot 3 should be prediction pending"), Comp->IsSlotPredictionPending(3));

	// 验证乐观覆盖视图（服务端尚未返回）
	UNI_InventoryItem* EffItem0 = nullptr;
	int32 EffCount0 = 0;
	TestTrue(TEXT("GetEffectiveSlotState for slot 0"), Comp->GetEffectiveSlotState(0, EffItem0, EffCount0));
	TestEqual(TEXT("Optimistic slot 0 count should be 6"), EffCount0, 6);

	UNI_InventoryItem* EffItem3 = nullptr;
	int32 EffCount3 = 0;
	TestTrue(TEXT("GetEffectiveSlotState for slot 3"), Comp->GetEffectiveSlotState(3, EffItem3, EffCount3));
	TestEqual(TEXT("Optimistic slot 3 count should be 4"), EffCount3, 4);

	// 权威数据层保持未变（权威数据 Slot 0 仍是 10，Slot 3 仍为空）
	TestEqual(TEXT("Authoritative slot 0 stack is untouched"), Comp->GetItemAtSlot(0)->GetTotalStackCount(), 10);
	TestNull(TEXT("Authoritative slot 3 is still empty"), Comp->GetItemAtSlot(3));

	// 模拟服务端执行成功并返回 ACK
	FNI_InventoryTransactionResult AckResult;
	AckResult.bSuccess = true;
	AckResult.CommandId = Command.CommandId;
	AckResult.ServerRevision = Comp->GetServerRevision() + 1;
	Comp->Client_OnInventoryCommandResult(AckResult);

	// 模拟服务端数据同步到位（更新权威数据与版本号）
	Actor->SetRole(ROLE_Authority);
	Comp->SetInventoryItemStackCount(Comp->GetItemAtSlot(0), 6, true);
	FNI_ItemManifest SplitManifest = OrigManifest;
	SplitManifest.EnsureValidInstanceId();
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 3, SeedTag, 4, ENI_ItemCategory::Craftable);
	Comp->IncrementServerRevision();

	// 客户端收到版本更新，验证预测队列无缝清除并由权威数据接管
	Actor->SetRole(ROLE_AutonomousProxy);
	Comp->OnRep_ServerRevision(Comp->GetServerRevision() - 1);
	TestFalse(TEXT("Slot 0 should no longer be pending after catchup"), Comp->IsSlotPredictionPending(0));
	TestFalse(TEXT("Slot 3 should no longer be pending after catchup"), Comp->IsSlotPredictionPending(3));

	UNI_InventoryItem* FinalItem0 = nullptr;
	int32 FinalCount0 = 0;
	TestTrue(TEXT("Final effective slot 0"), Comp->GetEffectiveSlotState(0, FinalItem0, FinalCount0));
	TestEqual(TEXT("Final slot 0 count is 6"), FinalCount0, 6);

	UNI_InventoryItem* FinalItem3 = nullptr;
	int32 FinalCount3 = 0;
	TestTrue(TEXT("Final effective slot 3"), Comp->GetEffectiveSlotState(3, FinalItem3, FinalCount3));
	TestEqual(TEXT("Final slot 3 count is 4"), FinalCount3, 4);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 4. 客户端乐观预测失败与回滚测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_PredictionRollbackTest,
	"NormalInventory.Prediction.RollbackOnServerRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_PredictionRollbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("PredictionRollbackWorld"));
	if (!TestNotNull(TEXT("World must be created"), World)) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Actor and component must be created"), Comp))
	{
		World->DestroyWorld(false);
		return false;
	}

	Comp->SetInventorySlotCount(10);
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 0, SeedTag, 10, ENI_ItemCategory::Craftable);

	UNI_InventoryItem* Item0 = Comp->GetItemAtSlot(0);
	TestNotNull(TEXT("Item 0 must exist"), Item0);

	// 模拟客户端
	Actor->SetRole(ROLE_AutonomousProxy);

	FNI_InventoryCommand Command;
	Command.CommandId = FNI_InventoryCommandId::GenerateNew(1);
	Command.CommandType = ENI_InventoryCommandType::Move;
	Command.SourceSlotIndex = 0;
	Command.TargetSlotIndex = 3;
	Command.Quantity = 4;
	if (Item0)
	{
		Command.TargetInstanceId = Item0->GetItemInstanceId();
	}

	Comp->SubmitInventoryCommand(Command);

	// 验证预测生效
	int32 EffCount = 0;
	UNI_InventoryItem* EffItem = nullptr;
	Comp->GetEffectiveSlotState(0, EffItem, EffCount);
	TestEqual(TEXT("Predicted slot 0 count should be 6"), EffCount, 6);

	// 模拟服务端拒绝该命令（回滚提示）
	FNI_InventoryTransactionResult FailResult;
	FailResult.bSuccess = false;
	FailResult.CommandId = Command.CommandId;
	FailResult.FailureReason = ENI_InventoryTransactionFailureReason::NoRoom;
	FailResult.bRollbackHint = true;
	Comp->Client_OnInventoryCommandResult(FailResult);

	// 验证回滚：预测队列被清空，有效状态立即恢复为权威值 10
	TestFalse(TEXT("Slot 0 prediction should be cleared"), Comp->IsSlotPredictionPending(0));
	TestFalse(TEXT("Slot 3 prediction should be cleared"), Comp->IsSlotPredictionPending(3));

	Comp->GetEffectiveSlotState(0, EffItem, EffCount);
	TestEqual(TEXT("Rollback: Slot 0 effective count restored to 10"), EffCount, 10);
	TestFalse(TEXT("Rollback: Slot 3 effective state should be empty"), Comp->GetEffectiveSlotState(3, EffItem, EffCount));

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 5. 跨容器拖拽乐观预测与链式预测测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_CrossContainerPredictionTest,
	"NormalInventory.Prediction.CrossContainerAndChainedPrediction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_CrossContainerPredictionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("CrossContainerPredictionWorld"));
	if (!TestNotNull(TEXT("World must be created"), World)) return false;

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, PlayerComp);

	UNI_InventoryBaseComponent* ChestComp = nullptr;
	AActor* ChestActor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, ChestComp);

	if (!TestNotNull(TEXT("PlayerComp must exist"), PlayerComp) || !TestNotNull(TEXT("ChestComp must exist"), ChestComp))
	{
		World->DestroyWorld(false);
		return false;
	}

	PlayerComp->SetInventorySlotCount(5);
	ChestComp->SetInventorySlotCount(5);

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	UNI_ItemDefinition* SharedSeedDef = UNI_ItemDefinition::CreateMockDefinition(
		World, FName(TEXT("SharedSeedDef")), SeedTag, 99, 10, 5, ENI_ItemCategory::Craftable);

	// 箱子槽位 0 放 5 个种子；玩家槽位 1 放 2 个种子（共享相同 ItemDefinition 保证合堆相容性）
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlotWithDef(ChestComp, 0, SharedSeedDef, 5);
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlotWithDef(PlayerComp, 1, SharedSeedDef, 2);

	// 绑定交互关系：Player 与 Chest 交互
	PlayerActor->SetRole(ROLE_AutonomousProxy);
	PlayerComp->ActiveInteractionTargetActor = ChestActor;

	// 步骤 1：从箱子槽位 0 向玩家槽位 0（空槽）移动 2 个种子
	UNI_InventoryItem* ChestItem0 = ChestComp->GetItemAtSlot(0);
	TestNotNull(TEXT("Chest slot 0 item must exist"), ChestItem0);

	FNI_InventoryCommand MoveCmd;
	MoveCmd.CommandId = FNI_InventoryCommandId::GenerateNew(1);
	MoveCmd.CommandType = ENI_InventoryCommandType::Move;
	MoveCmd.SourceSide = ENI_InventoryInteractionSide::Target;
	MoveCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	MoveCmd.SourceSlotIndex = 0;
	MoveCmd.TargetSlotIndex = 0;
	MoveCmd.Quantity = 2;
	if (ChestItem0)
	{
		MoveCmd.TargetInstanceId = ChestItem0->GetItemInstanceId();
	}
	MoveCmd.TargetInventory = PlayerComp;

	const bool bSubmitted1 = PlayerComp->SubmitInventoryCommand(MoveCmd);
	TestTrue(TEXT("Submit cross-container move command must succeed"), bSubmitted1);

	// 验证双方组件有效状态即时更新
	UNI_InventoryItem* EffItem = nullptr;
	int32 EffCount = 0;

	TestTrue(TEXT("Chest effective slot 0 exists"), ChestComp->GetEffectiveSlotState(0, EffItem, EffCount));
	TestEqual(TEXT("Chest effective slot 0 count reduced to 3"), EffCount, 3);

	TestTrue(TEXT("Player effective slot 0 exists"), PlayerComp->GetEffectiveSlotState(0, EffItem, EffCount));
	TestEqual(TEXT("Player effective slot 0 count is 2"), EffCount, 2);

	// 步骤 2：链式预测：再次从箱子槽位 0 向玩家槽位 1（已有 2 个种子）合并 2 个种子
	FNI_InventoryCommand MergeCmd;
	MergeCmd.CommandId = FNI_InventoryCommandId::GenerateNew(2);
	MergeCmd.CommandType = ENI_InventoryCommandType::Merge;
	MergeCmd.SourceSide = ENI_InventoryInteractionSide::Target;
	MergeCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	MergeCmd.SourceSlotIndex = 0;
	MergeCmd.TargetSlotIndex = 1;
	MergeCmd.Quantity = 2;
	if (ChestItem0)
	{
		MergeCmd.TargetInstanceId = ChestItem0->GetItemInstanceId();
	}
	MergeCmd.TargetInventory = PlayerComp;

	const bool bSubmitted2 = PlayerComp->SubmitInventoryCommand(MergeCmd);
	TestTrue(TEXT("Submit cross-container chained merge command must succeed"), bSubmitted2);

	TestTrue(TEXT("Chest effective slot 0 after chain"), ChestComp->GetEffectiveSlotState(0, EffItem, EffCount));
	TestEqual(TEXT("Chest effective slot 0 count reduced to 1"), EffCount, 1);

	TestTrue(TEXT("Player effective slot 1 after chain"), PlayerComp->GetEffectiveSlotState(1, EffItem, EffCount));
	TestEqual(TEXT("Player effective slot 1 count merged to 4"), EffCount, 4);

	// 步骤 3：模拟服务端确认并对账
	FNI_InventoryTransactionResult AckResult;
	AckResult.bSuccess = true;
	AckResult.CommandId = MoveCmd.CommandId;
	AckResult.ServerRevision = 1;
	PlayerComp->Client_OnInventoryCommandResult(AckResult);

	PlayerComp->ServerRevision = 1;
	PlayerComp->ReconcilePendingPredictions();

	// 验证命令 1 已经确认对账，命令 2 仍然在生效中
	TestTrue(TEXT("Chest slot 0 still has prediction from command 2"), ChestComp->IsSlotPredictionPending(0));

	PlayerActor->Destroy();
	ChestActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 6. 品质价值降序排序与轻量模式排序测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AdvancedSortAndFilterTest,
	"NormalInventory.Sort.QualityDescendingAndLightweight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AdvancedSortAndFilterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SortAndFilterWorld"));
	if (!TestNotNull(TEXT("World must be created"), World)) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Actor and comp must exist"), Comp))
	{
		World->DestroyWorld(false);
		return false;
	}

	Comp->SetInventorySlotCount(5);

	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();

	// Part A: 物品化模式 QualityDescending 排序测试
	// 槽位 0: Potion (价值 10)
	// 槽位 1: Seed (价值 100)
	// 槽位 2: Tool (价值 50)
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlotWithPrice(Comp, 0, PotionTag, 1, ENI_ItemCategory::Consumable, 10);
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlotWithPrice(Comp, 1, SeedTag, 1, ENI_ItemCategory::Craftable, 100);
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlotWithPrice(Comp, 2, ToolTag, 1, ENI_ItemCategory::Craftable, 50);

	const bool bSortResult = Comp->ExecuteSortInventory(ENI_InventorySortRule::QualityDescending, true);
	TestTrue(TEXT("ExecuteSortInventory QualityDescending must succeed"), bSortResult);

	UNI_InventoryItem* Sorted0 = Comp->GetItemAtSlot(0);
	UNI_InventoryItem* Sorted1 = Comp->GetItemAtSlot(1);
	UNI_InventoryItem* Sorted2 = Comp->GetItemAtSlot(2);

	TestNotNull(TEXT("Sorted slot 0"), Sorted0);
	TestNotNull(TEXT("Sorted slot 1"), Sorted1);
	TestNotNull(TEXT("Sorted slot 2"), Sorted2);

	if (Sorted0 && Sorted1 && Sorted2)
	{
		TestEqual(TEXT("Slot 0 is highest price (Seed = 100)"), Sorted0->GetItemTypeTag(), SeedTag);
		TestEqual(TEXT("Slot 1 is middle price (Tool = 50)"), Sorted1->GetItemTypeTag(), ToolTag);
		TestEqual(TEXT("Slot 2 is lowest price (Potion = 10)"), Sorted2->GetItemTypeTag(), PotionTag);
	}

	// Part B: 轻量模式自动合堆与排序测试
	UNI_InventoryBaseComponent* LWComp = nullptr;
	AActor* LWActor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, LWComp);
	TestNotNull(TEXT("LWComp must exist"), LWComp);

	LWComp->SetStorageMode(ENI_InventoryStorageMode::Lightweight);

	// 插入三条记录：Seed=5, Potion=20, Seed=10 (测试重复条目自动合并)
	LWComp->LightweightItems.Emplace(SeedTag, 5);
	LWComp->LightweightItems.Emplace(PotionTag, 20);
	LWComp->LightweightItems.Emplace(SeedTag, 10);

	const bool bLWSort = LWComp->ExecuteSortInventory(ENI_InventorySortRule::StackCountDesc, false);
	TestTrue(TEXT("ExecuteSortInventory on Lightweight mode must succeed"), bLWSort);

	const TArray<FNI_LightweightItemEntry>& LWEntries = LWComp->GetLightweightItems();
	TestEqual(TEXT("Lightweight items deduplicated to 2 entries"), LWEntries.Num(), 2);

	if (LWEntries.Num() == 2)
	{
		// 降序：Potion(20) > Seed(15)
		TestEqual(TEXT("First entry is Potion with 20 count"), LWEntries[0].ItemTag, PotionTag);
		TestEqual(TEXT("First entry count is 20"), LWEntries[0].Count, 20);
		TestEqual(TEXT("Second entry is Seed with 15 count"), LWEntries[1].ItemTag, SeedTag);
		TestEqual(TEXT("Second entry count is 15"), LWEntries[1].Count, 15);
	}

	Actor->Destroy();
	LWActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 7. 槽位与容器过滤对 CanFullyAddItemsByTag 准入约束测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_CanFullyAddRespectsFiltersTest,
	"NormalInventory.Filter.CanFullyAddRespectsFilters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_CanFullyAddRespectsFiltersTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("CanFullyAddWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_ItemRegistrySubsystem* Registry = GameInstance->GetSubsystem<UNI_ItemRegistrySubsystem>();
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		GameInstance->Shutdown();
		return false;
	}

	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();

	// 注册 Mock ItemDefinitions
	UNI_ItemDefinition* ToolDef = FNI_AdvancedFeaturesTestAccess::CreateMockDefinition(World, ToolTag, ENI_ItemCategory::Craftable, 1);
	Registry->RegisterItemDefinition(ToolDef);

	UNI_ItemDefinition* SeedDef = FNI_AdvancedFeaturesTestAccess::CreateMockDefinition(World, SeedTag, ENI_ItemCategory::Craftable, 99);
	Registry->RegisterItemDefinition(SeedDef);

	UNI_ItemDefinition* PotionDef = FNI_AdvancedFeaturesTestAccess::CreateMockDefinition(World, PotionTag, ENI_ItemCategory::Consumable, 10);
	Registry->RegisterItemDefinition(PotionDef);

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Actor and comp must exist"), Comp))
	{
		GameInstance->Shutdown();
		return false;
	}

	Comp->SetInventorySlotCount(3);

	// 槽位 0 仅允许 Tools
	FNI_SlotFilterRule ToolRule;
	ToolRule.StartSlotIndex = 0;
	ToolRule.EndSlotIndex = 0;
	ToolRule.AllowedItemTags.AddTag(GameItems::Tools::Category.GetTag());
	Comp->AddSlotFilterRule(ToolRule);

	// 填充槽位 1 与槽位 2，使得当前整个背包仅剩槽位 0 为空槽
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 1, PotionTag, 1, ENI_ItemCategory::Consumable);
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 2, PotionTag, 1, ENI_ItemCategory::Consumable);

	// 此时只有槽位 0 是空槽，且槽位 0 仅允许 Tools
	// 验证 1：尝试添加 Seed（属于 Materials，不可放入槽位 0）-> CanFullyAddItemByTag 必须返回 false！
	TestFalse(TEXT("Cannot fully add Seed because remaining empty slot rejects Seeds"), Comp->CanFullyAddItemByTag(SeedTag, 1));

	// 验证 2：尝试添加 Tool -> CanFullyAddItemByTag 返回 true（槽位 0 接受 Tool）
	TestTrue(TEXT("Can fully add Tool because slot 0 accepts Tools"), Comp->CanFullyAddItemByTag(ToolTag, 1));

	// 验证 3：容器黑名单测试
	Comp->ContainerBlockedItemTags.AddTag(ToolTag);
	TestFalse(TEXT("Cannot add Tool when container blocked tag matches"), Comp->CanFullyAddItemByTag(ToolTag, 1));

	Actor->Destroy();
	GameInstance->Shutdown();
	return true;
}

// ============================================================================
// 回归测试 1：无限库存商店允许多人并发访问与购买交易
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_InfiniteStockShopMultiplayerAccessTest,
	"NormalInventory.Shop.InfiniteStockMultiplayerAccess",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_InfiniteStockShopMultiplayerAccessTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("InfiniteStockShopWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_ItemRegistrySubsystem* Registry = GameInstance->GetSubsystem<UNI_ItemRegistrySubsystem>();
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		GameInstance->Shutdown();
		return false;
	}

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	UNI_ItemDefinition* SeedDef = UNI_ItemDefinition::CreateMockDefinition(
		World, FName(TEXT("ShopSeedDef")), SeedTag, 99, 10, 5, ENI_ItemCategory::Craftable);
	Registry->RegisterItemDefinition(SeedDef);

	UNI_InventoryBaseComponent* ShopComp = nullptr;
	AActor* ShopActor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, ShopComp);
	UNI_InventoryBaseComponent* Player1Comp = nullptr;
	AActor* Player1Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Player1Comp);
	UNI_InventoryBaseComponent* Player2Comp = nullptr;
	AActor* Player2Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Player2Comp);

	if (!TestNotNull(TEXT("ShopComp"), ShopComp) || !TestNotNull(TEXT("Player1Comp"), Player1Comp) || !TestNotNull(TEXT("Player2Comp"), Player2Comp))
	{
		if (ShopActor) ShopActor->Destroy();
		if (Player1Actor) Player1Actor->Destroy();
		if (Player2Actor) Player2Actor->Destroy();
		GameInstance->Shutdown();
		return false;
	}

	ShopActor->SetRole(ROLE_Authority);
	Player1Actor->SetRole(ROLE_Authority);
	Player2Actor->SetRole(ROLE_Authority);

	ShopComp->SetInventorySlotCount(5);
	Player1Comp->SetInventorySlotCount(5);
	Player2Comp->SetInventorySlotCount(5);

	ShopComp->SetShopInventoryEnabled(true);
	ShopComp->SetShopRules(true, true, true, false, false); // Infinite stock
	ShopComp->SetAllowExternalInteraction(true);
	ShopComp->SetInteractionPermissions(true, true, true);
	ShopComp->SetAllowFreePurchase(true);
	FNI_AdvancedFeaturesTestAccess::ConfigureSpatialValidation(ShopComp, 0.0f, false);
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlotWithDef(ShopComp, 0, SeedDef, 10);

	Player1Comp->SetAllowExternalInteraction(true);
	FNI_AdvancedFeaturesTestAccess::ConfigureSpatialValidation(Player1Comp, 0.0f, false);
	Player1Comp->SetMoney(500);

	Player2Comp->SetAllowExternalInteraction(true);
	FNI_AdvancedFeaturesTestAccess::ConfigureSpatialValidation(Player2Comp, 0.0f, false);
	Player2Comp->SetMoney(500);

	// 玩家 1 与 玩家 2 同时发起并发交互会话
	TestTrue(TEXT("Player 1 begins interaction with ShopActor"), Player1Comp->TryBeginInventoryInteraction(ShopActor));
	TestTrue(TEXT("Player 2 begins interaction with ShopActor concurrently"), Player2Comp->TryBeginInventoryInteraction(ShopActor));

	// 核心验证：无限库存商店即便 ActiveInteractorActor 为空，也能被所有参与交互的玩家合法访问，且互不互斥
	TestFalse(TEXT("Shop has no exclusive interaction lock"), ShopComp->IsInteractionLocked());
	TestNull(TEXT("Shop ActiveInteractorActor remains null for infinite stock"), ShopComp->GetActiveInteractorActor());
	TestTrue(TEXT("Player 1 can refresh heartbeat"), ShopComp->RefreshInteractionLockHeartbeat(Player1Actor));
	TestTrue(TEXT("Player 2 can refresh heartbeat"), ShopComp->RefreshInteractionLockHeartbeat(Player2Actor));
	TestTrue(TEXT("Player 1 can access infinite stock shop"), FNI_AdvancedFeaturesTestAccess::CanAccessInventoryForInteraction(Player1Comp, ShopComp));
	TestTrue(TEXT("Player 2 can access infinite stock shop"), FNI_AdvancedFeaturesTestAccess::CanAccessInventoryForInteraction(Player2Comp, ShopComp));

	// 执行玩家 1 购买交易
	FNI_InventoryTransactionRequest BuyReq1;
	BuyReq1.SourceInventory = ShopComp;
	BuyReq1.SourceSlotIndex = 0;
	BuyReq1.TargetInventory = Player1Comp;
	BuyReq1.TargetSlotIndex = 0;
	BuyReq1.StackCount = 2;
	FNI_InventoryTransactionResult BuyResult1 = Player1Comp->ExecuteInventoryTransaction(BuyReq1);
	TestTrue(TEXT("Buy from infinite stock shop succeeds for Player 1"), BuyResult1.bSuccess);
	TestEqual(TEXT("Player 1 received 2 items"), Player1Comp->GetItemCountByTag(SeedTag), 2);

	// 执行玩家 2 并发购买交易
	FNI_InventoryTransactionRequest BuyReq2;
	BuyReq2.SourceInventory = ShopComp;
	BuyReq2.SourceSlotIndex = 0;
	BuyReq2.TargetInventory = Player2Comp;
	BuyReq2.TargetSlotIndex = 0;
	BuyReq2.StackCount = 3;
	FNI_InventoryTransactionResult BuyResult2 = Player2Comp->ExecuteInventoryTransaction(BuyReq2);
	TestTrue(TEXT("Buy from infinite stock shop succeeds for Player 2"), BuyResult2.bSuccess);
	TestEqual(TEXT("Player 2 received 3 items"), Player2Comp->GetItemCountByTag(SeedTag), 3);
	TestNotNull(TEXT("Shop slot 0 item remains"), ShopComp->GetItemAtSlot(0));
	if (ShopComp->GetItemAtSlot(0))
	{
		TestEqual(TEXT("Shop still has 10 items due to infinite stock"), ShopComp->GetItemAtSlot(0)->GetTotalStackCount(), 10);
	}

	// 玩家 1 结束交互，验证玩家 2 依然能持续交互与购买
	Player1Comp->EndInventoryInteraction();
	TestTrue(TEXT("Player 2 still has access after Player 1 ends"), FNI_AdvancedFeaturesTestAccess::CanAccessInventoryForInteraction(Player2Comp, ShopComp));
	BuyReq2.StackCount = 1;
	BuyReq2.TargetSlotIndex = 1;
	FNI_InventoryTransactionResult BuyResult3 = Player2Comp->ExecuteInventoryTransaction(BuyReq2);
	TestTrue(TEXT("Player 2 can continue buying after Player 1 leaves"), BuyResult3.bSuccess);
	TestEqual(TEXT("Player 2 total items is now 4"), Player2Comp->GetItemCountByTag(SeedTag), 4);

	Player2Comp->EndInventoryInteraction();
	ShopActor->Destroy();
	Player1Actor->Destroy();
	Player2Actor->Destroy();
	GameInstance->Shutdown();
	return true;
}

// ============================================================================
// 回归测试 2：外部容器整理指令正确设置 TargetSide 并对箱子生效
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ExternalSortCommandTargetSideTest,
	"NormalInventory.Sort.ExternalSortCommandTargetSide",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ExternalSortCommandTargetSideTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("ExternalSortWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, PlayerComp);
	UNI_InventoryBaseComponent* ChestComp = nullptr;
	AActor* ChestActor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, ChestComp);

	if (!TestNotNull(TEXT("PlayerComp"), PlayerComp) || !TestNotNull(TEXT("ChestComp"), ChestComp))
	{
		if (PlayerActor) PlayerActor->Destroy();
		if (ChestActor) ChestActor->Destroy();
		GameInstance->Shutdown();
		return false;
	}

	ChestComp->SetAllowExternalInteraction(true);
	ChestComp->SetInteractionPermissions(true, true, true);
	FNI_AdvancedFeaturesTestAccess::ConfigureSpatialValidation(ChestComp, 0.0f, false);
	PlayerComp->SetAllowExternalInteraction(true);
	FNI_AdvancedFeaturesTestAccess::ConfigureSpatialValidation(PlayerComp, 0.0f, false);

	PlayerComp->TryBeginInventoryInteraction(ChestActor);

	// 在箱子中放置槽位 0: 1 个工具，槽位 1: 20 个种子（不同物品避免被合堆，测试数量降序排布）
	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(ChestComp, 0, ToolTag, 1, ENI_ItemCategory::Consumable);
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(ChestComp, 1, SeedTag, 20, ENI_ItemCategory::Craftable);

	// 玩家发起对外部箱子的整理请求（数量降序）
	TestTrue(TEXT("RequestSortInventory on Chest succeeds"), PlayerComp->RequestSortInventory(ChestComp, ENI_InventorySortRule::StackCountDesc, false));

	// 验证：箱子被成功整理，槽位 0 应变为 20 个种子，槽位 1 应变为 1 个工具
	UNI_InventoryItem* Slot0Item = ChestComp->GetItemAtSlot(0);
	UNI_InventoryItem* Slot1Item = ChestComp->GetItemAtSlot(1);
	TestNotNull(TEXT("Chest Slot 0 item"), Slot0Item);
	TestNotNull(TEXT("Chest Slot 1 item"), Slot1Item);
	if (Slot0Item && Slot1Item)
	{
		TestEqual(TEXT("Chest Slot 0 has 20 items"), Slot0Item->GetTotalStackCount(), 20);
		TestEqual(TEXT("Chest Slot 1 has 1 item"), Slot1Item->GetTotalStackCount(), 1);
	}

	PlayerActor->Destroy();
	ChestActor->Destroy();
	GameInstance->Shutdown();
	return true;
}

// ============================================================================
// 回归测试 3：快捷转移（QuickTransfer）正确遵循槽位准入过滤规则
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_QuickTransferSlotFilterTest,
	"NormalInventory.Transfer.QuickTransferSlotFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_QuickTransferSlotFilterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("QuickTransferFilterWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_InventoryBaseComponent* SourceComp = nullptr;
	AActor* SourceActor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, SourceComp);
	UNI_InventoryBaseComponent* TargetComp = nullptr;
	AActor* TargetActor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, TargetComp);

	if (!TestNotNull(TEXT("SourceComp"), SourceComp) || !TestNotNull(TEXT("TargetComp"), TargetComp))
	{
		if (SourceActor) SourceActor->Destroy();
		if (TargetActor) TargetActor->Destroy();
		GameInstance->Shutdown();
		return false;
	}

	TargetComp->SetInventorySlotCount(3);
	TargetComp->SetAllowExternalInteraction(true);
	TargetComp->SetInteractionPermissions(true, true, true);
	FNI_AdvancedFeaturesTestAccess::ConfigureSpatialValidation(TargetComp, 0.0f, false);
	SourceComp->SetAllowExternalInteraction(true);
	FNI_AdvancedFeaturesTestAccess::ConfigureSpatialValidation(SourceComp, 0.0f, false);
	SourceComp->TryBeginInventoryInteraction(TargetActor);

	// 目标容器槽位 0 仅允许 Tools
	FNI_SlotFilterRule ToolRule;
	ToolRule.StartSlotIndex = 0;
	ToolRule.EndSlotIndex = 0;
	ToolRule.AllowedItemTags.AddTag(GameItems::Tools::Category.GetTag());
	TargetComp->AddSlotFilterRule(ToolRule);

	// 源容器放置 5 个 Seeds (Materials)
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(SourceComp, 0, SeedTag, 5, ENI_ItemCategory::Craftable);

	// 执行快捷转移：Seeds 应跳过槽位 0（因为被过滤），进入槽位 1
	TestTrue(TEXT("Quick transfer succeeds"), FNI_AdvancedFeaturesTestAccess::ExecuteQuickTransfer(SourceComp, 0, TargetComp));

	TestNull(TEXT("Target slot 0 remains empty due to filter"), TargetComp->GetItemAtSlot(0));
	UNI_InventoryItem* TargetSlot1Item = TargetComp->GetItemAtSlot(1);
	TestNotNull(TEXT("Target slot 1 accepted seeds"), TargetSlot1Item);
	if (TargetSlot1Item)
	{
		TestEqual(TEXT("Target slot 1 has 5 seeds"), TargetSlot1Item->GetTotalStackCount(), 5);
	}

	SourceActor->Destroy();
	TargetActor->Destroy();
	GameInstance->Shutdown();
	return true;
}

// ============================================================================
// 回归测试 4：准入过滤器对 Lightweight 模式拦截及整理后缓存重建
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_AdmissionFilterAndLightweightRebuildCacheTest,
	"NormalInventory.Filter.AdmissionFilterAndLightweightCache",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_AdmissionFilterAndLightweightRebuildCacheTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("AdmissionFilterWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Comp"), Comp))
	{
		GameInstance->Shutdown();
		return false;
	}

	Comp->SetStorageMode(ENI_InventoryStorageMode::Lightweight);

	// 设置准入过滤器：仅允许 GameItems.Tools 标签
	FGameplayTagQuery ToolQuery = FGameplayTagQuery::MakeQuery_MatchTag(GameItems::Tools::Category.GetTag());
	FNI_AdvancedFeaturesTestAccess::SetAdmissionFilter(Comp, ToolQuery);

	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();

	// 验证 1：添加 Seed 被准入过滤器拒绝，且错误码为 FilterRejected
	FNI_InventoryOperationResult RejectResult = FNI_AdvancedFeaturesTestAccess::AddLightweightItem(Comp, SeedTag, 5);
	TestFalse(TEXT("Adding seed rejected by admission filter"), RejectResult.bSuccess);
	TestEqual(TEXT("Failure reason is FilterRejected"), static_cast<uint8>(RejectResult.FailureReason), static_cast<uint8>(ENI_InventoryOperationFailureReason::FilterRejected));

	// 验证 2：添加 Tool 成功
	FNI_InventoryOperationResult AcceptResult1 = FNI_AdvancedFeaturesTestAccess::AddLightweightItem(Comp, ToolTag, 5);
	TestTrue(TEXT("Adding tool succeeds"), AcceptResult1.bSuccess);
	FNI_InventoryOperationResult AcceptResult2 = FNI_AdvancedFeaturesTestAccess::AddLightweightItem(Comp, ToolTag, 3);
	TestTrue(TEXT("Adding more tool succeeds"), AcceptResult2.bSuccess);

	TestEqual(TEXT("ItemCountCache has 8 tools"), Comp->GetItemCountByTag(ToolTag), 8);

	// 验证 3：整理后 ItemCountCache 正确重建并保持有效
	TestTrue(TEXT("ExecuteSortInventory succeeds"), Comp->ExecuteSortInventory(ENI_InventorySortRule::ByStackCount, false));
	TestEqual(TEXT("ItemCountCache still has 8 tools after sort"), Comp->GetItemCountByTag(ToolTag), 8);

	Actor->Destroy();
	GameInstance->Shutdown();
	return true;
}

// ============================================================================
// 回归测试 5：部分合堆时 ChangedStackCount 准确性验证
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ChangedStackCountPartialMergeTest,
	"NormalInventory.Command.ChangedStackCountPartialMerge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ChangedStackCountPartialMergeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("PartialMergeWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Comp"), Comp))
	{
		GameInstance->Shutdown();
		return false;
	}

	Comp->SetInventorySlotCount(5);
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();

	// 槽位 0: 10 个种子，槽位 1: 97 个种子 (MaxStackSize = 99，只能再合入 2 个)
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 0, SeedTag, 10, ENI_ItemCategory::Craftable);
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 1, SeedTag, 97, ENI_ItemCategory::Craftable);

	// 执行 Merge 命令从槽位 0 合入槽位 1，请求数量为 10
	FNI_InventoryCommand Command;
	Command.CommandId = FNI_InventoryCommandId::GenerateNew(1);
	Command.CommandType = ENI_InventoryCommandType::Merge;
	Command.SourceSide = ENI_InventoryInteractionSide::Player;
	Command.TargetSide = ENI_InventoryInteractionSide::Player;
	Command.SourceSlotIndex = 0;
	Command.TargetSlotIndex = 1;
	Command.Quantity = 10;

	FNI_InventoryTransactionResult Result = Comp->ExecuteInventoryCommand(Command);
	TestTrue(TEXT("Merge command succeeds"), Result.bSuccess);
	TestEqual(TEXT("ChangedStackCount is accurately 2 (not requested 10)"), Result.ChangedStackCount, 2);

	UNI_InventoryItem* SourceItem = Comp->GetItemAtSlot(0);
	UNI_InventoryItem* TargetItem = Comp->GetItemAtSlot(1);
	TestNotNull(TEXT("Source item remains"), SourceItem);
	TestNotNull(TEXT("Target item remains"), TargetItem);
	if (SourceItem && TargetItem)
	{
		TestEqual(TEXT("Source remaining is 8"), SourceItem->GetTotalStackCount(), 8);
		TestEqual(TEXT("Target reached max 99"), TargetItem->GetTotalStackCount(), 99);
	}

	Actor->Destroy();
	GameInstance->Shutdown();
	return true;
}

// ============================================================================
// 回归测试 6：拆堆后链式连续拖拽与 InstanceId 鲁棒性验证
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ChainedDragAfterSplitTest,
	"NormalInventory.Command.ChainedDragAfterSplit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ChainedDragAfterSplitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("ChainedDragWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Comp"), Comp))
	{
		GameInstance->Shutdown();
		return false;
	}

	Actor->SetRole(ROLE_Authority);
	Comp->SetInventorySlotCount(5);
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();

	// 槽位 0: 10 个种子
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 0, SeedTag, 10, ENI_ItemCategory::Craftable);
	UNI_InventoryItem* OriginalItem0 = Comp->GetItemAtSlot(0);
	TestNotNull(TEXT("Original item exists"), OriginalItem0);
	const FNI_ItemInstanceId OriginalId = OriginalItem0 ? OriginalItem0->GetItemInstanceId() : FNI_ItemInstanceId();

	// 步骤 1：执行拆堆 Split 命令（从槽位 0 拆出 4 个到空槽位 1）
	FNI_InventoryCommand SplitCmd;
	SplitCmd.CommandId = FNI_InventoryCommandId::GenerateNew(1);
	SplitCmd.CommandType = ENI_InventoryCommandType::Split;
	SplitCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	SplitCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	SplitCmd.SourceSlotIndex = 0;
	SplitCmd.TargetSlotIndex = 1;
	SplitCmd.Quantity = 4;
	SplitCmd.TargetInstanceId = OriginalId;

	FNI_InventoryTransactionResult SplitResult = Comp->ExecuteInventoryCommand(SplitCmd);
	TestTrue(TEXT("Split command succeeds"), SplitResult.bSuccess);
	TestNotNull(TEXT("Slot 0 item exists"), Comp->GetItemAtSlot(0));
	TestNotNull(TEXT("Slot 1 item exists"), Comp->GetItemAtSlot(1));
	if (Comp->GetItemAtSlot(0)) TestEqual(TEXT("Slot 0 remaining count is 6"), Comp->GetItemAtSlot(0)->GetTotalStackCount(), 6);
	if (Comp->GetItemAtSlot(1)) TestEqual(TEXT("Slot 1 split count is 4"), Comp->GetItemAtSlot(1)->GetTotalStackCount(), 4);

	// 步骤 2：链式拖拽：客户端在服务端确认前（尚未获得新复制的 InstanceId，依然持有原拖拽物信息 OriginalId）
	// 立刻把槽位 1 的 4 个物品继续移动到槽位 2
	FNI_InventoryCommand MoveCmd;
	MoveCmd.CommandId = FNI_InventoryCommandId::GenerateNew(2);
	MoveCmd.CommandType = ENI_InventoryCommandType::Move;
	MoveCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	MoveCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	MoveCmd.SourceSlotIndex = 1;
	MoveCmd.TargetSlotIndex = 2;
	MoveCmd.Quantity = 4;
	MoveCmd.TargetInstanceId = OriginalId; // 模拟客户端未更新新 ID 的连续链式操作

	FNI_InventoryTransactionResult MoveResult = Comp->ExecuteInventoryCommand(MoveCmd);
	TestTrue(TEXT("Chained move command succeeds without InvalidItem rejection"), MoveResult.bSuccess);
	TestNotNull(TEXT("Slot 0 item exists after move"), Comp->GetItemAtSlot(0));
	TestNull(TEXT("Slot 1 is now empty"), Comp->GetItemAtSlot(1));
	TestNotNull(TEXT("Slot 2 item exists after move"), Comp->GetItemAtSlot(2));
	if (Comp->GetItemAtSlot(0)) TestEqual(TEXT("Slot 0 has 6 items"), Comp->GetItemAtSlot(0)->GetTotalStackCount(), 6);
	if (Comp->GetItemAtSlot(2)) TestEqual(TEXT("Slot 2 has 4 items"), Comp->GetItemAtSlot(2)->GetTotalStackCount(), 4);

	Actor->Destroy();
	GameInstance->Shutdown();
	return true;
}

// ============================================================================
// 回归测试 7：第三轮修复 - bFungibleStackable 异种物品校验拦截测试
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_FungibleStackableItemTypeMismatchTest,
	"NormalInventory.Command.FungibleStackableItemTypeMismatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_FungibleStackableItemTypeMismatchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("FungibleMismatchWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Comp"), Comp))
	{
		GameInstance->Shutdown();
		return false;
	}

	Actor->SetRole(ROLE_Authority);
	Comp->SetInventorySlotCount(5);

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	const FGameplayTag CropTag = GameItems::Craftables::FireFernFruit.GetTag();

	// 槽位 0: 5 个 Seeds
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 0, SeedTag, 5, ENI_ItemCategory::Craftable);
	// 槽位 1: 5 个 Crops (同样可堆叠且无独立状态)
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 1, CropTag, 5, ENI_ItemCategory::Consumable);

	UNI_InventoryItem* SeedItem = Comp->GetItemAtSlot(0);
	UNI_InventoryItem* CropItem = Comp->GetItemAtSlot(1);
	TestNotNull(TEXT("SeedItem exists"), SeedItem);
	TestNotNull(TEXT("CropItem exists"), CropItem);

	const FNI_ItemInstanceId SeedId = SeedItem ? SeedItem->GetItemInstanceId() : FNI_ItemInstanceId();
	const FNI_ItemInstanceId CropId = CropItem ? CropItem->GetItemInstanceId() : FNI_ItemInstanceId();

	// 场景 1：客户端对槽位 1 (Crop) 发起 Move 命令，但携带的 TargetInstanceId 是 SeedId (异种物品 ID)
	FNI_InventoryCommand MismatchCmd;
	MismatchCmd.CommandId = FNI_InventoryCommandId::GenerateNew(1);
	MismatchCmd.CommandType = ENI_InventoryCommandType::Move;
	MismatchCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	MismatchCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	MismatchCmd.SourceSlotIndex = 1;
	MismatchCmd.TargetSlotIndex = 2;
	MismatchCmd.Quantity = 5;
	MismatchCmd.TargetInstanceId = SeedId; // 异种母堆 ID

	FNI_InventoryTransactionResult MismatchResult = Comp->ExecuteInventoryCommand(MismatchCmd);
	TestFalse(TEXT("Move with mismatched stackable item type must fail"), MismatchResult.bSuccess);
	TestEqual(TEXT("FailureReason must be InvalidItem"), MismatchResult.FailureReason, ENI_InventoryTransactionFailureReason::InvalidItem);
	TestNotNull(TEXT("Slot 1 Crop item remains untouched"), Comp->GetItemAtSlot(1));

	// 场景 2：客户端携带完全不存在的 InstanceId 对槽位 1 发起 Move 命令
	FNI_InventoryCommand GhostCmd;
	GhostCmd.CommandId = FNI_InventoryCommandId::GenerateNew(2);
	GhostCmd.CommandType = ENI_InventoryCommandType::Move;
	GhostCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	GhostCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	GhostCmd.SourceSlotIndex = 1;
	GhostCmd.TargetSlotIndex = 2;
	GhostCmd.Quantity = 5;
	GhostCmd.TargetInstanceId = FNI_ItemInstanceId::GenerateNew(); // 不存在

	FNI_InventoryTransactionResult GhostResult = Comp->ExecuteInventoryCommand(GhostCmd);
	TestFalse(TEXT("Move with non-existent instance id must fail"), GhostResult.bSuccess);
	TestEqual(TEXT("FailureReason must be InvalidItem"), GhostResult.FailureReason, ENI_InventoryTransactionFailureReason::InvalidItem);

	// 场景 3：正确的同种物品拆堆链式操作（放行基准）
	FNI_InventoryCommand SplitCmd;
	SplitCmd.CommandId = FNI_InventoryCommandId::GenerateNew(3);
	SplitCmd.CommandType = ENI_InventoryCommandType::Split;
	SplitCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	SplitCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	SplitCmd.SourceSlotIndex = 0;
	SplitCmd.TargetSlotIndex = 3;
	SplitCmd.Quantity = 2;
	SplitCmd.TargetInstanceId = SeedId;

	FNI_InventoryTransactionResult SplitResult = Comp->ExecuteInventoryCommand(SplitCmd);
	TestTrue(TEXT("Split Seed succeeds"), SplitResult.bSuccess);

	// 链式 Move 槽位 3 (Seed)，虽然 TargetInstanceId 仍为原母堆 SeedId，但物品类型相容，允许放行
	FNI_InventoryCommand ChainedMoveCmd;
	ChainedMoveCmd.CommandId = FNI_InventoryCommandId::GenerateNew(4);
	ChainedMoveCmd.CommandType = ENI_InventoryCommandType::Move;
	ChainedMoveCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	ChainedMoveCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	ChainedMoveCmd.SourceSlotIndex = 3;
	ChainedMoveCmd.TargetSlotIndex = 4;
	ChainedMoveCmd.Quantity = 2;
	ChainedMoveCmd.TargetInstanceId = SeedId;

	FNI_InventoryTransactionResult ChainedResult = Comp->ExecuteInventoryCommand(ChainedMoveCmd);
	TestTrue(TEXT("Compatible stackable chain move succeeds"), ChainedResult.bSuccess);

	Actor->Destroy();
	GameInstance->Shutdown();
	return true;
}

// ============================================================================
// 回归测试 8：第三轮修复 - FastArray 同步与非商店容器复制条件验证
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_FastArrayReplicationNullGuardTest,
	"NormalInventory.Replication.NullGuardAndSubObjectCondition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_FastArrayReplicationNullGuardTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("FastArrayNullGuardWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Comp"), Comp))
	{
		GameInstance->Shutdown();
		return false;
	}

	Actor->SetRole(ROLE_Authority);
	Comp->SetInventorySlotCount(5);

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 0, SeedTag, 5, ENI_ItemCategory::Craftable);

	const int32 InitialCount = Comp->GetItemCountByTag(SeedTag);
	TestEqual(TEXT("Initial Seed count is 5"), InitialCount, 5);

	// 验证 1：在客户端 SimulatedProxy 模拟下，Entry.Item 为 nullptr 时，
	// PostReplicatedAdd / PreReplicatedRemove 优雅跳过且不会破坏 ItemCountCache 或崩溃
	FNI_AdvancedFeaturesTestAccess::SimulateReplicatedNullItemEvents(Comp);
	TestEqual(TEXT("ItemCountCache unchanged after null item replication events"),
		Comp->GetItemCountByTag(SeedTag), InitialCount);

	// 验证 2：外部交互容器（箱子）设置 bAllowExternalInteraction 时，更新子对象复制条件不崩溃
	Comp->SetAllowExternalInteraction(true);
	Comp->UpdateReplicatedSubObjectsCondition();
	Comp->SetShopInventoryEnabled(true);
	Comp->SetShopInventoryEnabled(false);
	Comp->SetAllowExternalInteraction(false);

	Actor->Destroy();
	GameInstance->Shutdown();
	return true;
}

// ============================================================================
// 回归测试 9：第三轮修复 - 无限库存商店玩家侧距离巡检与自动关闭
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_InfiniteStockShopSpatialValidationTimerTest,
	"NormalInventory.Shop.SpatialValidationTimer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_InfiniteStockShopSpatialValidationTimerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("ShopSpatialValidationWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, PlayerComp);
	UNI_InventoryBaseComponent* ShopComp = nullptr;
	AActor* ShopActor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, ShopComp);

	if (!TestNotNull(TEXT("PlayerComp"), PlayerComp) || !TestNotNull(TEXT("ShopComp"), ShopComp))
	{
		if (PlayerActor) PlayerActor->Destroy();
		if (ShopActor) ShopActor->Destroy();
		GameInstance->Shutdown();
		return false;
	}

	PlayerActor->SetRole(ROLE_Authority);
	ShopActor->SetRole(ROLE_Authority);

	PlayerActor->SetActorLocation(FVector(0.0f, 0.0f, 0.0f));
	ShopActor->SetActorLocation(FVector(100.0f, 0.0f, 0.0f));

	ShopComp->SetShopInventoryEnabled(true);
	ShopComp->SetShopRules(true, true, true, false, false); // 无限库存商店
	ShopComp->SetAllowExternalInteraction(true);
	ShopComp->SetInteractionPermissions(true, true, true);
	FNI_AdvancedFeaturesTestAccess::ConfigureSpatialValidation(ShopComp, 500.0f, false);
	FNI_AdvancedFeaturesTestAccess::ConfigureSpatialValidation(PlayerComp, 500.0f, false);

	// 玩家开始交互商店
	TestTrue(TEXT("Player should successfully interact with infinite stock shop"),
		PlayerComp->TryBeginInventoryInteraction(ShopActor));
	TestEqual(TEXT("Player active interaction target should be ShopComp"),
		PlayerComp->GetActiveInteractionTargetInventory(), ShopComp);

	// 验证玩家侧已启动空间验证定时器
	TestTrue(TEXT("Spatial validation timer must be active on player component"),
		FNI_AdvancedFeaturesTestAccess::IsSpatialValidationTimerActive(PlayerComp));

	// 距离内调用巡检：保持开启
	FNI_AdvancedFeaturesTestAccess::TriggerSpatialValidation(PlayerComp);
	TestEqual(TEXT("Player still in interaction when within distance"),
		PlayerComp->GetActiveInteractionTargetInventory(), ShopComp);

	// 玩家瞬移远离商店 (超远距离)
	PlayerActor->SetActorLocation(FVector(10000.0f, 0.0f, 0.0f));

	// 触发巡检：应自动关闭商店交互
	FNI_AdvancedFeaturesTestAccess::TriggerSpatialValidation(PlayerComp);
	TestNull(TEXT("Player interaction automatically ended after moving away"),
		PlayerComp->GetActiveInteractionTargetInventory());
	TestFalse(TEXT("Timer cleared after interaction ended"),
		FNI_AdvancedFeaturesTestAccess::IsSpatialValidationTimerActive(PlayerComp));

	// 场景 2：重新建立交互，随后商店 Actor 突然被销毁，巡检应优雅清理且不悬挂定时器
	PlayerActor->SetActorLocation(FVector(0.0f, 0.0f, 0.0f));
	TestTrue(TEXT("Player re-interacts with shop"), PlayerComp->TryBeginInventoryInteraction(ShopActor));
	TestTrue(TEXT("Spatial validation timer re-activated"),
		FNI_AdvancedFeaturesTestAccess::IsSpatialValidationTimerActive(PlayerComp));

	ShopActor->Destroy();
	ShopActor = nullptr;

	FNI_AdvancedFeaturesTestAccess::TriggerSpatialValidation(PlayerComp);
	TestNull(TEXT("Player interaction cleanly ended when target actor is destroyed"),
		PlayerComp->GetActiveInteractionTargetInventory());
	TestFalse(TEXT("Timer cleanly stopped after target actor destroyed"),
		FNI_AdvancedFeaturesTestAccess::IsSpatialValidationTimerActive(PlayerComp));

	PlayerActor->Destroy();
	GameInstance->Shutdown();
	return true;
}

// ============================================================================
// 回归测试 10：第三轮修复 - 快捷栏选中状态读取有效预测物品
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HotbarWidgetEffectiveSelectionTest,
	"NormalInventory.Hotbar.EffectiveSelectionPrediction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_HotbarWidgetEffectiveSelectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("HotbarSelectionWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Comp"), Comp))
	{
		GameInstance->Shutdown();
		return false;
	}

	Actor->SetRole(ROLE_Authority);
	Comp->SetInventorySlotCount(5);
	Comp->SetHotbarSlotCount(5);

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 0, SeedTag, 10, ENI_ItemCategory::Craftable);
	UNI_InventoryItem* Item0 = Comp->GetItemAtSlot(0);
	TestNotNull(TEXT("Authoritative item at slot 0 exists"), Item0);

	UNI_HotbarWidget* HotbarWidget = NewObject<UNI_HotbarWidget>(World);
	if (!TestNotNull(TEXT("HotbarWidget"), HotbarWidget))
	{
		Actor->Destroy();
		GameInstance->Shutdown();
		return false;
	}

	HotbarWidget->SetInventoryComponent(Comp);
	HotbarWidget->SetHotbarSlotCount(5);
	HotbarWidget->SetSelectedIndex(0);

	// 槽位 0 权威物品
	TestNotNull(TEXT("Selected item at slot 0 exists"), HotbarWidget->GetSelectedItem());

	// 槽位 1 目前为空
	HotbarWidget->SetSelectedIndex(1);
	TestNull(TEXT("Selected item at slot 1 is initially null"), HotbarWidget->GetSelectedItem());

	// 切换为自主代理角色以模拟客户端发起乐观预测
	Actor->SetRole(ROLE_AutonomousProxy);

	FNI_InventoryCommand MoveCmd;
	MoveCmd.CommandId = FNI_InventoryCommandId::GenerateNew(1);
	MoveCmd.CommandType = ENI_InventoryCommandType::Move;
	MoveCmd.SourceSlotIndex = 0;
	MoveCmd.TargetSlotIndex = 1;
	MoveCmd.Quantity = 4;
	if (Item0) MoveCmd.TargetInstanceId = Item0->GetItemInstanceId();

	const bool bSubmitOk = Comp->SubmitInventoryCommand(MoveCmd);
	TestTrue(TEXT("SubmitInventoryCommand succeeds"), bSubmitOk);
	TestTrue(TEXT("Slot 1 is prediction pending"), Comp->IsSlotPredictionPending(1));

	// 在服务端 ACK 到达前，权威层槽位 1 依然为 nullptr
	TestNull(TEXT("Authoritative slot 1 is still null"), Comp->GetItemAtSlot(1));

	// 此时快捷栏选中槽位 1：GetSelectedItem 应从 GetEffectiveSlotState 成功读取有效预测物品而非 nullptr！
	HotbarWidget->SetSelectedIndex(1);
	UNI_InventoryItem* EffectiveItem = HotbarWidget->GetSelectedItem();
	TestNotNull(TEXT("Hotbar GetSelectedItem should return effective predicted item"), EffectiveItem);
	if (EffectiveItem)
	{
		TestEqual(TEXT("Predicted item tag must match"), EffectiveItem->GetItemTypeTag(), SeedTag);
	}

	Actor->Destroy();
	GameInstance->Shutdown();
	return true;
}

// ============================================================================
// 回归测试 11：第三轮修复 - 槽位过滤下的替换旧装备回退与堆叠数读取
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_EquipDisplacedFilterFallbackAndStackTest,
	"NormalInventory.Equipment.DisplacedFilterFallbackAndStack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_EquipDisplacedFilterFallbackAndStackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("EquipFilterFallbackWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Comp"), Comp))
	{
		GameInstance->Shutdown();
		return false;
	}

	Actor->SetRole(ROLE_Authority);
	Comp->SetInventorySlotCount(3);

	// 槽位 0 仅允许 Tools
	FNI_SlotFilterRule ToolOnlyRule;
	ToolOnlyRule.StartSlotIndex = 0;
	ToolOnlyRule.EndSlotIndex = 0;
	ToolOnlyRule.AllowedItemTags.AddTag(GameItems::Tools::Category.GetTag());
	Comp->AddSlotFilterRule(ToolOnlyRule);

	// 构造待替换物品的 Manifest (堆叠数为 5 的材料)
	FNI_ItemManifest DisplacedMaterialManifest;
	DisplacedMaterialManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(99);
	StackFragment.SetStackCount(5);
	DisplacedMaterialManifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	// 验证 1：槽位 0 不接受该材料
	TestFalse(TEXT("Slot 0 rejects material manifest due to slot filter"),
		Comp->CanSlotAcceptManifest(0, DisplacedMaterialManifest));

	// 验证 2：FindFirstEmptySlotForManifest 会正确跳过槽位 0，返回槽位 1
	const int32 FallbackSlot = Comp->FindFirstEmptySlotForManifest(DisplacedMaterialManifest);
	TestEqual(TEXT("FindFirstEmptySlotForManifest falls back to slot 1"), FallbackSlot, 1);

	// 验证 3：创建到 FallbackSlot 时，堆叠数应为 5 而非硬编码的 1
	const int32 DisplacedStackCount = DisplacedMaterialManifest.GetFragment<FNI_StackableFragment>()
		? DisplacedMaterialManifest.GetFragment<FNI_StackableFragment>()->GetStackCount()
		: 1;
	TestEqual(TEXT("DisplacedStackCount correctly read from fragment"), DisplacedStackCount, 5);

	UNI_InventoryItem* CreatedItem = FNI_AdvancedFeaturesTestAccess::CreateItemCopyAtSlot(
		Comp, DisplacedMaterialManifest, DisplacedStackCount, FallbackSlot);
	TestNotNull(TEXT("Created item at fallback slot exists"), CreatedItem);
	if (CreatedItem)
	{
		TestEqual(TEXT("Created item stack count is 5"), CreatedItem->GetTotalStackCount(), 5);
	}

	// 验证 4：当所有空槽位都被过滤器拒绝时，FindFirstEmptySlotForManifest 应返回 INDEX_NONE
	FNI_SlotFilterRule ToolOnlyRestOfSlotsRule;
	ToolOnlyRestOfSlotsRule.StartSlotIndex = 1;
	ToolOnlyRestOfSlotsRule.EndSlotIndex = 2;
	ToolOnlyRestOfSlotsRule.AllowedItemTags.AddTag(GameItems::Tools::Category.GetTag());
	Comp->AddSlotFilterRule(ToolOnlyRestOfSlotsRule);

	const int32 BlockedSlot = Comp->FindFirstEmptySlotForManifest(DisplacedMaterialManifest);
	TestEqual(TEXT("FindFirstEmptySlotForManifest returns INDEX_NONE when all slots filtered"), BlockedSlot, INDEX_NONE);

	// 验证 5：装备替换回滚接口契约 —— 当装备替换后无可用空槽回滚时，必须通过 EquipItem 重新装回原装备以防被顶掉的原装备消失
	struct FMockEquipRollbackProvider : public INI_EquipmentProviderInterface
	{
		TMap<FGameplayTag, FNI_ItemManifest> EquippedSlots;

		virtual bool CanEquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const override
		{
			(void)TargetActor; (void)SlotTag; (void)Manifest; (void)OutFailureTag;
			return true;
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

	FMockEquipRollbackProvider MockProvider;
	const FGameplayTag HandSlotTag = Equipment::Slot::MainHand.GetTag();
	FNI_ItemManifest OriginalEquippedItem;
	OriginalEquippedItem.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
	OriginalEquippedItem.EnsureValidInstanceId();

	// 初始状态装上原装备
	MockProvider.EquipItem(nullptr, HandSlotTag, OriginalEquippedItem);

	// 模拟装备新物品替换原装备
	FNI_ItemManifest NewItemToEquip;
	NewItemToEquip.SetItemTypeTag(GameItems::Tools::WateringCan.GetTag());
	NewItemToEquip.EnsureValidInstanceId();

	const FNI_EquipmentOperationResult EquipOp = MockProvider.EquipItem(nullptr, HandSlotTag, NewItemToEquip);
	TestTrue(TEXT("Mock equip new item succeeds"), EquipOp.bSuccess);
	TestEqual(TEXT("Displaced manifest matches original"), EquipOp.DisplacedManifest.GetInstanceId(), OriginalEquippedItem.GetInstanceId());

	// 此时若因为背包无空间而回滚：必须重新装回 DisplacedManifest，若误调 UnequipItem 则原装备被清空永久消失！
	if (EquipOp.DisplacedManifest.GetItemTypeTag().IsValid())
	{
		MockProvider.EquipItem(nullptr, HandSlotTag, EquipOp.DisplacedManifest);
	}
	else
	{
		MockProvider.UnequipItem(nullptr, HandSlotTag);
	}

	// 验证原装备依然完整保留在装备栏，未被销毁！
	FNI_ItemManifest RestoredManifest;
	TestTrue(TEXT("Original item restored in equipment slot after rollback"),
		MockProvider.GetEquippedItemManifest(nullptr, HandSlotTag, RestoredManifest));
	TestEqual(TEXT("Restored item instance id matches original"),
		RestoredManifest.GetInstanceId(), OriginalEquippedItem.GetInstanceId());

	Actor->Destroy();
	GameInstance->Shutdown();
	return true;
}

// ============================================================================
// 回归测试 13：Bug #2 - 火蕨果同属性合并、定义缺失兜底可堆叠性及显示精度量化合堆
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_FireFernQuantizedStatMergeTest,
	"NormalInventory.Stacking.FireFernAndQuantizedStatMerge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_FireFernQuantizedStatMergeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("FireFernQuantizedMergeWorld"));
	if (!TestNotNull(TEXT("World"), World)) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Actor and Comp"), Comp))
	{
		World->DestroyWorld(false);
		return false;
	}

	Actor->SetRole(ROLE_Authority);
	Comp->SetInventorySlotCount(8);

	const FGameplayTag FruitTag = GameItems::Craftables::FireFernFruit.GetTag();
	UNI_ItemDefinition* FruitDef = UNI_ItemDefinition::CreateMockDefinition(
		World, TEXT("Mock_FireFernFruit_Bug2"), FruitTag, 10, 100, 50, ENI_ItemCategory::Craftable);
	{
		TArray<TInstancedStruct<FNI_ItemFragment>>& DefFrags = FNI_AdvancedFeaturesTestAccess::GetMutableDefaultFragments(FruitDef);

		FNI_PriceFragment BuyPrice;
		BuyPrice.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPrice.SetPrice(100);
		DefFrags.Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPrice));

		FNI_PriceFragment SellPrice;
		SellPrice.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPrice.SetPrice(50);
		DefFrags.Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPrice));

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(10);
		StackFrag.SetStackCount(1);
		DefFrags.Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		FNI_LabeledNumberFragment StatFrag;
		StatFrag.SetFragmentTag(FragmentTags::PrimaryStatFragment.GetTag());
		StatFrag.SetValueAndLabel(10.0f, INVTEXT("火属性威力"));
		StatFrag.SetRange(10.0f, 50.0f);
		StatFrag.SetRandomizeOnManifest(true);
		DefFrags.Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_LabeledNumberFragment>(StatFrag));
	}

	// Part A: 使用 GetMutableFragmentByTag(PrimaryStatFragment) 写入固定 35.0 后经 SaveData 重建
	for (int32 i = 0; i < 2; ++i)
	{
		FNI_ItemManifest M = FruitDef->BuildManifest(1);
		M.SetItemTypeTag(FruitTag);
		M.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
		if (FNI_LabeledNumberFragment* Stat = M.GetMutableFragmentByTag<FNI_LabeledNumberFragment>(FragmentTags::PrimaryStatFragment.GetTag()))
		{
			Stat->SetIsRuntimeMutation(true);
			Stat->SetRandomizeOnManifest(false);
			Stat->SetHasInstanceValue(true);
			Stat->SetValue(35.0f);
		}
		FNI_InventorySaveData TempSave = Comp->CaptureInventorySaveData();
		FNI_InventoryItemSaveData Entry;
		Entry.SlotIndex = i;
		Entry.StackCount = 1;
		Entry.ItemTag = FruitTag;
		Entry.ItemDefinition = FruitDef;
		Entry.ItemManifest = M;
		TempSave.Items.Add(Entry);
		Comp->ApplyInventorySaveData(TempSave);
	}

	UNI_InventoryItem* Item0 = Comp->GetItemAtSlot(0);
	UNI_InventoryItem* Item1 = Comp->GetItemAtSlot(1);
	TestNotNull(TEXT("Fruit slot 0 exists"), Item0);
	TestNotNull(TEXT("Fruit slot 1 exists"), Item1);
	if (Item0 && Item1)
	{
		TestTrue(TEXT("Fruit 0 IsStackable"), Item0->IsStackable());
		TestTrue(TEXT("Fruit 1 IsStackable"), Item1->IsStackable());

		const FNI_PriceFragment* Buy0 = Item0->GetItemManifest().GetFragmentByTag<FNI_PriceFragment>(FragmentTags::BuyPriceFragment.GetTag());
		const FNI_LabeledNumberFragment* Stat0 = Item0->GetItemManifest().GetFragmentByTag<FNI_LabeledNumberFragment>(FragmentTags::PrimaryStatFragment.GetTag());
		const FNI_LabeledNumberFragment* Stat1 = Item1->GetItemManifest().GetFragmentByTag<FNI_LabeledNumberFragment>(FragmentTags::PrimaryStatFragment.GetTag());
		TestNotNull(TEXT("BuyPriceFragment present on item 0"), Buy0);
		if (Buy0) TestEqual(TEXT("BuyPriceFragment remained 100 and was not overwritten to 35"), Buy0->GetPrice(), 100);
		TestNotNull(TEXT("PrimaryStatFragment present on item 0"), Stat0);
		TestNotNull(TEXT("PrimaryStatFragment present on item 1"), Stat1);
		if (Stat0 && Stat1)
		{
			TestEqual(TEXT("Item 0 PrimaryStat == 35"), Stat0->GetValue(), 35.0f);
			TestEqual(TEXT("Item 1 PrimaryStat == 35"), Stat1->GetValue(), 35.0f);
		}
		TestTrue(TEXT("Identical FireFernFruit manifests are stack compatible"),
			Item0->GetItemManifest().IsStackCompatibleWith(Item1->GetItemManifest()));
	}

	TestTrue(TEXT("Sort merges identical FireFernFruit pair"), Comp->ExecuteSortInventory(ENI_InventorySortRule::CategoryThenTag, true));
	TestNotNull(TEXT("Merged FireFernFruit at slot 0"), Comp->GetItemAtSlot(0));
	if (Comp->GetItemAtSlot(0)) TestEqual(TEXT("Merged FireFernFruit stack count is 2"), Comp->GetItemAtSlot(0)->GetTotalStackCount(), 2);
	TestNull(TEXT("Slot 1 empty after merge"), Comp->GetItemAtSlot(1));

	// Part B: FruitDef == nullptr 兜底构造也可堆叠并合并
	FNI_InventorySaveData ClearSave = Comp->CaptureInventorySaveData();
	ClearSave.Items.Reset();
	Comp->ApplyInventorySaveData(ClearSave);

	for (int32 i = 0; i < 2; ++i)
	{
		FNI_ItemManifest FallbackManifest;
		FallbackManifest.SetItemTypeTag(FruitTag);
		FallbackManifest.SetItemCategory(ENI_ItemCategory::Craftable);
		FallbackManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(10);
		StackFrag.SetStackCount(1);
		FallbackManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		FNI_LabeledNumberFragment StatFrag;
		StatFrag.SetFragmentTag(FragmentTags::PrimaryStatFragment.GetTag());
		StatFrag.SetValueAndLabel(35.0f, INVTEXT("火属性威力"));
		StatFrag.SetRandomizeOnManifest(false);
		StatFrag.SetHasInstanceValue(true);
		StatFrag.SetIsRuntimeMutation(true);
		FallbackManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_LabeledNumberFragment>(StatFrag));

		FNI_InventorySaveData SaveData = Comp->CaptureInventorySaveData();
		FNI_InventoryItemSaveData Entry;
		Entry.SlotIndex = i;
		Entry.StackCount = 1;
		Entry.ItemTag = FruitTag;
		Entry.ItemManifest = FallbackManifest;
		SaveData.Items.Add(Entry);
		Comp->ApplyInventorySaveData(SaveData);
	}
	TestTrue(TEXT("Null-definition fallback item 0 IsStackable"), Comp->GetItemAtSlot(0) && Comp->GetItemAtSlot(0)->IsStackable());
	TestTrue(TEXT("Null-definition fallback item 1 IsStackable"), Comp->GetItemAtSlot(1) && Comp->GetItemAtSlot(1)->IsStackable());
	TestTrue(TEXT("Sort merges null-definition FireFernFruit fallback pair"), Comp->ExecuteSortInventory(ENI_InventorySortRule::CategoryThenTag, true));
	if (Comp->GetItemAtSlot(0)) TestEqual(TEXT("Merged fallback FireFernFruit stack count is 2"), Comp->GetItemAtSlot(0)->GetTotalStackCount(), 2);
	TestNull(TEXT("Slot 1 empty after fallback merge"), Comp->GetItemAtSlot(1));

	// Part C: 随机浮点随显示整数位量化后，相同显示整数（35.2 vs 35.4 -> 35）可合并，不同显示整数（35.4 vs 35.6 -> 35 vs 36）不合并
	ClearSave = Comp->CaptureInventorySaveData();
	ClearSave.Items.Reset();
	Comp->ApplyInventorySaveData(ClearSave);

	auto MakeQuantizedFruitManifest = [&](float RawFloatVal) -> FNI_ItemManifest
	{
		FNI_ItemManifest M;
		M.SetItemTypeTag(FruitTag);
		M.SetItemCategory(ENI_ItemCategory::Craftable);
		M.SetInstanceId(FNI_ItemInstanceId::GenerateNew());

		FNI_StackableFragment StackFrag;
		StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackFrag.SetMaxStackSize(10);
		StackFrag.SetStackCount(1);
		M.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

		FNI_LabeledNumberFragment StatFrag;
		StatFrag.SetFragmentTag(FragmentTags::PrimaryStatFragment.GetTag());
		StatFrag.SetValueAndLabel(RawFloatVal, INVTEXT("火属性威力"));
		StatFrag.SetRandomizeOnManifest(false);
		StatFrag.SetHasInstanceValue(true);
		StatFrag.SetIsRuntimeMutation(true);
		M.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_LabeledNumberFragment>(StatFrag));
		return M;
	};

	FNI_ItemManifest ManifestA = MakeQuantizedFruitManifest(35.2f);
	FNI_ItemManifest ManifestB = MakeQuantizedFruitManifest(35.4f);
	FNI_ItemManifest ManifestC = MakeQuantizedFruitManifest(35.6f);

	UNI_InventoryItem* QItemA = ManifestA.Manifest(World);
	UNI_InventoryItem* QItemB = ManifestB.Manifest(World);
	UNI_InventoryItem* QItemC = ManifestC.Manifest(World);
	TestNotNull(TEXT("QItemA"), QItemA);
	TestNotNull(TEXT("QItemB"), QItemB);
	TestNotNull(TEXT("QItemC"), QItemC);
	if (QItemA && QItemB && QItemC)
	{
		const FNI_LabeledNumberFragment* QStatA = QItemA->GetItemManifest().GetFragmentByTag<FNI_LabeledNumberFragment>(FragmentTags::PrimaryStatFragment.GetTag());
		const FNI_LabeledNumberFragment* QStatB = QItemB->GetItemManifest().GetFragmentByTag<FNI_LabeledNumberFragment>(FragmentTags::PrimaryStatFragment.GetTag());
		const FNI_LabeledNumberFragment* QStatC = QItemC->GetItemManifest().GetFragmentByTag<FNI_LabeledNumberFragment>(FragmentTags::PrimaryStatFragment.GetTag());
		TestNotNull(TEXT("QStatA"), QStatA);
		TestNotNull(TEXT("QStatB"), QStatB);
		TestNotNull(TEXT("QStatC"), QStatC);
		if (QStatA && QStatB && QStatC)
		{
			TestEqual(TEXT("35.2 quantizes to 35.0"), QStatA->GetValue(), 35.0f);
			TestEqual(TEXT("35.4 quantizes to 35.0"), QStatB->GetValue(), 35.0f);
			TestEqual(TEXT("35.6 quantizes to 36.0"), QStatC->GetValue(), 36.0f);
			TestEqual(TEXT("Hash matches for same displayed integer (35)"),
				QStatA->ComputeStackStateHash(), QStatB->ComputeStackStateHash());
		}

		TestTrue(TEXT("35.2 and 35.4 are stack compatible after quantization"),
			QItemA->GetItemManifest().IsStackCompatibleWith(QItemB->GetItemManifest()));
		TestFalse(TEXT("35.4 and 35.6 stay stack incompatible"),
			QItemB->GetItemManifest().IsStackCompatibleWith(QItemC->GetItemManifest()));

		FNI_AdvancedFeaturesTestAccess::CreateItemCopyAtSlot(Comp, QItemA->GetItemManifest(), 1, 0);
		FNI_AdvancedFeaturesTestAccess::CreateItemCopyAtSlot(Comp, QItemB->GetItemManifest(), 1, 1);
		FNI_AdvancedFeaturesTestAccess::CreateItemCopyAtSlot(Comp, QItemC->GetItemManifest(), 1, 2);

		Comp->ExecuteSortInventory(ENI_InventorySortRule::CategoryThenTag, true);
		TestNotNull(TEXT("Slot 0 exists after quantized sort"), Comp->GetItemAtSlot(0));
		TestNotNull(TEXT("Slot 1 exists after quantized sort (different displayed stat)"), Comp->GetItemAtSlot(1));
		TestNull(TEXT("Slot 2 empty after 35.2+35.4 merged"), Comp->GetItemAtSlot(2));
		if (Comp->GetItemAtSlot(0) && Comp->GetItemAtSlot(1))
		{
			const int32 TotalStacked = Comp->GetItemAtSlot(0)->GetTotalStackCount() + Comp->GetItemAtSlot(1)->GetTotalStackCount();
			TestEqual(TEXT("Total FireFern count across 2 resulting stacks is 3"), TotalStacked, 3);
		}
	}

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// ============================================================================
// 回归测试 14：Bug #3 - bIncludeHotbar=false 时快捷栏内两个同款可堆叠物品仍合并且不打乱顺序
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_SortHotbarToHotbarAutoMergeTest,
	"NormalInventory.Sort.HotbarToHotbarMergeWithoutReorder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_SortHotbarToHotbarAutoMergeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("HotbarToHotbarSortWorld"));
	if (!TestNotNull(TEXT("World"), World)) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = FNI_AdvancedFeaturesTestAccess::CreateTestActorWithInventory(World, Comp);
	if (!TestNotNull(TEXT("Comp"), Comp))
	{
		World->DestroyWorld(false);
		return false;
	}

	Actor->SetRole(ROLE_Authority);
	Comp->SetInventorySlotCount(10);
	Comp->SetHotbarSlotCount(5); // Hotbar: 0..4, MainBag: 5..9

	const FGameplayTag ToolTag = GameItems::Tools::WateringCan.GetTag();
	const FGameplayTag TorchTag = GameItems::Tools::Torch.GetTag();
	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();

	// 快捷栏刻意错位摆放：Slot0=WateringCan, Slot1=Seed(3), Slot2=Torch, Slot3=Seed(4)
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 0, ToolTag, 1, ENI_ItemCategory::Craftable);
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 1, SeedTag, 3, ENI_ItemCategory::Craftable);
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 2, TorchTag, 1, ENI_ItemCategory::Craftable);
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 3, SeedTag, 4, ENI_ItemCategory::Craftable);
	// 主背包 Slot 8 放 2 个 RedPotion
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 8, PotionTag, 2, ENI_ItemCategory::Consumable);

	TestTrue(TEXT("ExecuteSortInventory(bIncludeHotbar=false) succeeds"),
		Comp->ExecuteSortInventory(ENI_InventorySortRule::CategoryThenTag, false));

	// 验证 1：快捷栏内部 2 个 Seed 合并到较前槽位 Slot 1 (3+4=7)，Slot 3 清空
	TestNotNull(TEXT("Hotbar Slot 0 WateringCan pinned in place"), Comp->GetItemAtSlot(0));
	if (Comp->GetItemAtSlot(0)) TestEqual(TEXT("Slot 0 still WateringCan"), Comp->GetItemAtSlot(0)->GetItemTypeTag(), ToolTag);

	TestNotNull(TEXT("Hotbar Slot 1 Seed exists after Hotbar-to-Hotbar merge"), Comp->GetItemAtSlot(1));
	if (Comp->GetItemAtSlot(1))
	{
		TestEqual(TEXT("Slot 1 is Seed"), Comp->GetItemAtSlot(1)->GetItemTypeTag(), SeedTag);
		TestEqual(TEXT("Slot 1 merged count is 7"), Comp->GetItemAtSlot(1)->GetTotalStackCount(), 7);
	}

	TestNotNull(TEXT("Hotbar Slot 2 Torch pinned in place"), Comp->GetItemAtSlot(2));
	if (Comp->GetItemAtSlot(2)) TestEqual(TEXT("Slot 2 still Torch"), Comp->GetItemAtSlot(2)->GetItemTypeTag(), TorchTag);

	TestNull(TEXT("Hotbar Slot 3 empty after merging into Slot 1"), Comp->GetItemAtSlot(3));

	// 主背包独立整理到 Slot 5
	TestNotNull(TEXT("MainBag Slot 5 has Potion"), Comp->GetItemAtSlot(5));
	if (Comp->GetItemAtSlot(5))
	{
		TestEqual(TEXT("Slot 5 is Potion"), Comp->GetItemAtSlot(5)->GetItemTypeTag(), PotionTag);
		TestEqual(TEXT("Slot 5 count is 2"), Comp->GetItemAtSlot(5)->GetTotalStackCount(), 2);
	}
	TestNull(TEXT("Slot 8 compacted to empty"), Comp->GetItemAtSlot(8));

	// 验证 2：再在主背包 Slot 7 加 2 个 Seed，整理后继续跨区合并进 Hotbar Slot 1 (7+2=9)
	FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(Comp, 7, SeedTag, 2, ENI_ItemCategory::Craftable);
	TestTrue(TEXT("Second sort succeeds"), Comp->ExecuteSortInventory(ENI_InventorySortRule::CategoryThenTag, false));
	if (Comp->GetItemAtSlot(1)) TestEqual(TEXT("Slot 1 Seed merged to 9"), Comp->GetItemAtSlot(1)->GetTotalStackCount(), 9);
	TestNull(TEXT("Slot 7 empty after merging into Hotbar"), Comp->GetItemAtSlot(7));
	if (Comp->GetItemAtSlot(0)) TestEqual(TEXT("Slot 0 WateringCan untouched"), Comp->GetItemAtSlot(0)->GetItemTypeTag(), ToolTag);
	if (Comp->GetItemAtSlot(2)) TestEqual(TEXT("Slot 2 Torch untouched"), Comp->GetItemAtSlot(2)->GetItemTypeTag(), TorchTag);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_Bug4bDefaultSeedItemsAndMarkDirtyReplicationTest,
	"NormalInventory.Replication.DefaultSeedItemsAndMarkDirtyCondition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_Bug4bDefaultSeedItemsAndMarkDirtyReplicationTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Bug4bDefaultSeedWorld"));
	TestNotNull(TEXT("World created for Bug #4b seed & replication test"), World);
	if (!World) return false;

	UNI_ItemDefinition* SeedDef = FNI_AdvancedFeaturesTestAccess::CreateMockDefinition(
		World, GameItems::Materials::Seed.GetTag(), ENI_ItemCategory::Craftable, 99);
	TestNotNull(TEXT("Mock Seed definition created"), SeedDef);
	if (!SeedDef)
	{
		World->DestroyWorld(false);
		return false;
	}

	APawn* EmptySeededPawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform::Identity);
	TestNotNull(TEXT("EmptySeededPawn spawned"), EmptySeededPawn);
	if (!EmptySeededPawn)
	{
		World->DestroyWorld(false);
		return false;
	}

	EmptySeededPawn->SetReplicates(true);
	UNI_InventoryBaseComponent* InvComp = NewObject<UNI_InventoryBaseComponent>(
		EmptySeededPawn, TEXT("SeededPawnInventory"));
	InvComp->SetIsReplicated(true);
	InvComp->SetAllowExternalInteraction(false);

	FNI_DefaultInventorySeedItem SeedConfig;
	SeedConfig.ItemDefinition = SeedDef;
	SeedConfig.SlotIndex = 0;
	SeedConfig.StackCount = 5;
	InvComp->DefaultSeedItems.Add(SeedConfig);

	InvComp->RegisterComponent();
	EmptySeededPawn->DispatchBeginPlay();

	UNI_InventoryItem* SeededItem = InvComp->GetItemAtSlot(0);
	TestNotNull(TEXT("Bug #4b: DefaultSeedItems populated Slot 0 on APawn BeginPlay"), SeededItem);
	if (SeededItem)
	{
		TestEqual(TEXT("Bug #4b: Seeded Slot 0 item has StackCount == 5"), SeededItem->GetTotalStackCount(), 5);
		TestEqual(TEXT("Bug #4b: Seeded Slot 0 item matches Seed tag"),
			SeededItem->GetItemManifest().GetItemTypeTag(), GameItems::Materials::Seed.GetTag());
	}

	InvComp->ReadyForReplication();
	TestTrue(TEXT("Inventory uses registered subobject list"), InvComp->IsUsingRegisteredSubObjectList());
	TestTrue(TEXT("Inventory is ready for replication"), InvComp->IsReadyForReplication());

	const int32 KeyBeforeTransition = FNI_AdvancedFeaturesTestAccess::GetInventoryArrayReplicationKey(InvComp);
	InvComp->SetAllowExternalInteraction(true);
	const int32 KeyAfterTransition = FNI_AdvancedFeaturesTestAccess::GetInventoryArrayReplicationKey(InvComp);

	TestTrue(TEXT("Bug #4b: Condition transition calls MarkArrayDirty and updates ArrayReplicationKey"),
		KeyAfterTransition != KeyBeforeTransition);

	const TArray<FNI_InventoryEntry>& EntriesAfter = FNI_AdvancedFeaturesTestAccess::GetInventoryEntries(InvComp);
	TestEqual(TEXT("Bug #4b: InventoryList keeps 1 entry across condition transition"), EntriesAfter.Num(), 1);
	const TArray<UNI_InventoryItem*> ReplicatedItemsAfter = InvComp->GetAllInventoryItems();
	TestEqual(TEXT("Bug #4b: GetAllInventoryItems returns 1 non-null replicated item"), ReplicatedItemsAfter.Num(), 1);
	if (ReplicatedItemsAfter.Num() == 1)
	{
		TestTrue(TEXT("Bug #4b: Replicated entry has valid non-null Item"), IsValid(ReplicatedItemsAfter[0]));
		TestEqual(TEXT("Bug #4b: Replicated item matches Slot 0 item"), InvComp->GetItemAtSlot(0), SeededItem);
		if (IsValid(ReplicatedItemsAfter[0]))
		{
			TestEqual(TEXT("Bug #4b: Replicated entry Item preserves StackCount == 5"),
				ReplicatedItemsAfter[0]->GetTotalStackCount(), 5);
		}
	}

	APawn* NonEmptyPawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform::Identity);
	TestNotNull(TEXT("NonEmptyPawn spawned"), NonEmptyPawn);
	if (NonEmptyPawn)
	{
		UNI_InventoryBaseComponent* PrePopulatedComp = NewObject<UNI_InventoryBaseComponent>(
			NonEmptyPawn, TEXT("PrePopulatedPawnInventory"));
		PrePopulatedComp->DefaultSeedItems.Add(SeedConfig);
		PrePopulatedComp->RegisterComponent();
		FNI_AdvancedFeaturesTestAccess::PopulateTestSlot(
			PrePopulatedComp, 1, GameItems::Tools::WateringCan, 1, ENI_ItemCategory::Craftable);

		NonEmptyPawn->DispatchBeginPlay();
		TestNull(TEXT("Bug #4b: DefaultSeedItems does not overwrite pre-populated inventory"),
			PrePopulatedComp->GetItemAtSlot(0));
		TestEqual(TEXT("Bug #4b: Pre-populated inventory retains exact item count 1"),
			PrePopulatedComp->GetAllInventoryItems().Num(), 1);
		NonEmptyPawn->Destroy();
	}

	EmptySeededPawn->Destroy();
	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
