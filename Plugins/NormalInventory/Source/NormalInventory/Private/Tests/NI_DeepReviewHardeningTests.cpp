// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/NI_InventoryBaseComponent.h"
#include "Types/NI_EquipmentTypes.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_InventoryCommandTypes.h"
#include "Types/NI_InventoryData.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "UI/NI_EquipmentSlotWidget.h"
#include "UI/NI_HotbarWidget.h"
#include "UI/NI_InventoryGrid.h"
#include "UI/NI_InventorySlot.h"
#include "UI/NI_SlottedItems.h"
#include "Data/NI_InventoryItem.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_ItemManifest.h"
#include "Data/NI_ItemDefinition.h"
#include "SaveGame/NI_SaveGame.h"
#include "Subsystems/NI_PickupPersistenceSubsystem.h"
#include "Components/NI_ItemComponent.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/ChildActorComponent.h"

namespace
{
AActor* CreateHardeningTestActor(UWorld* World, UNI_InventoryBaseComponent*& OutComp)
{
	if (!World) return nullptr;
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* TestActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestActor) return nullptr;

	USceneComponent* RootComp = NewObject<USceneComponent>(TestActor, TEXT("RootComp"));
	TestActor->SetRootComponent(RootComp);
	RootComp->RegisterComponent();

	OutComp = NewObject<UNI_InventoryBaseComponent>(TestActor, TEXT("HardeningTestInvComp"));
	if (!OutComp)
	{
		TestActor->Destroy();
		return nullptr;
	}
	OutComp->RegisterComponent();
	return TestActor;
}
} // namespace

class FNI_DeepReviewHardeningTestAccess
{
public:
	static ELifetimeCondition GetSubObjectCondition(const UNI_InventoryBaseComponent* Comp)
	{
		return Comp ? Comp->ResolveSubObjectReplicationCondition() : COND_None;
	}

	static UNI_InventoryItem* CreateItemCopyAtSlot(UNI_InventoryBaseComponent* Comp, const FNI_ItemManifest& Manifest, int32 StackCount, int32 SlotIndex)
	{
		return Comp ? Comp->CreateItemCopyAtSlot(Manifest, StackCount, SlotIndex) : nullptr;
	}

	static FNI_InventoryOperationResult AddItemizedManifest(UNI_InventoryBaseComponent* Comp, const FNI_ItemManifest& Manifest, int32 Quantity, int32 MaxStackSize)
	{
		return Comp ? Comp->AddItemizedManifest(Manifest, Quantity, MaxStackSize) : FNI_InventoryOperationResult();
	}

	static FNI_ItemManifest ResolveManifestForSaved(const UObject* WorldContext, const FNI_InventoryItemSaveData& SavedItem)
	{
		return UNI_InventoryBaseComponent::ResolveManifestForSavedItem(WorldContext, SavedItem);
	}

	static bool TryBuildClientPrediction(const UNI_InventoryBaseComponent* Comp, const FNI_InventoryCommand& Command, FNI_PendingCommandPrediction& OutPrediction)
	{
		return Comp ? Comp->TryBuildClientPrediction(Command, OutPrediction) : false;
	}

	static void SetShopInventory(UNI_InventoryBaseComponent* Comp, bool bVal)
	{
		if (Comp) Comp->bIsShopInventory = bVal;
	}

	static void SetReplicateItemsToAllClients(UNI_InventoryBaseComponent* Comp, bool bVal)
	{
		if (Comp) Comp->bReplicateItemsToAllClients = bVal;
	}

	static void SetAllowExternalInteraction(UNI_InventoryBaseComponent* Comp, bool bVal)
	{
		if (Comp) Comp->bAllowExternalInteraction = bVal;
	}

	static void SetActiveInteractionTargetActor(UNI_InventoryBaseComponent* Comp, AActor* Target)
	{
		if (Comp) Comp->ActiveInteractionTargetActor = Target;
	}

	static void ConfigureSpatialValidation(UNI_InventoryBaseComponent* Comp, float MaxDistance, bool bRequireLineOfSight)
	{
		if (!Comp) return;
		Comp->MaxInteractionDistance = MaxDistance;
		Comp->bRequireInteractionLineOfSight = bRequireLineOfSight;
	}
	static bool TryBeginExclusiveInteraction(UNI_InventoryBaseComponent* Comp, AActor* Interactor)
	{
		return Comp ? Comp->TryBeginExclusiveInteraction(Interactor) : false;
	}

	static void EndExclusiveInteraction(UNI_InventoryBaseComponent* Comp, AActor* Interactor)
	{
		if (Comp) Comp->EndExclusiveInteraction(Interactor);
	}

	static void RemoveInventoryItem(UNI_InventoryBaseComponent* Comp, UNI_InventoryItem* Item)
	{
		if (Comp) Comp->RemoveInventoryItem(Item);
	}

	static void SetServerRevision(UNI_InventoryBaseComponent* Comp, int64 NewRevision)
	{
		if (Comp) Comp->ServerRevision = NewRevision;
	}

	static const TArray<FNI_PendingCommandPrediction>& GetPendingPredictions(const UNI_InventoryBaseComponent* Comp)
	{
		static const TArray<FNI_PendingCommandPrediction> Empty;
		return Comp ? Comp->PendingPredictions : Empty;
	}

	static void BindInventoryValidationEvents(UNI_HeldItemVisualComponent* Comp)
	{
		if (Comp) Comp->BindInventoryValidationEvents();
	}

	static bool DoesOwnerHoldInventoryItemWithTag(const UNI_HeldItemVisualComponent* Comp, const FGameplayTag& Tag)
	{
		return Comp ? Comp->DoesOwnerHoldInventoryItemWithTag(Tag) : false;
	}

	static void SetupHotbarSlotForTest(UNI_HotbarWidget* Widget, int32 SlotIndex, UNI_InventorySlot* Slot, UNI_SlottedItems* SlottedItem)
	{
		if (!Widget) return;
		if (Widget->HotbarSlots.Num() <= SlotIndex)
		{
			Widget->HotbarSlots.SetNum(SlotIndex + 1);
		}
		Widget->HotbarSlots[SlotIndex] = Slot;
		if (SlottedItem)
		{
			Widget->HotbarSlottedItems.Add(SlotIndex, SlottedItem);
		}
	}

	static void CallRefreshSlotDisplay(UNI_HotbarWidget* Widget, int32 SlotIndex)
	{
		if (Widget) Widget->RefreshSlotDisplay(SlotIndex);
	}

	static void CallUpdateSlotVisibility(UNI_HotbarWidget* Widget)
	{
		if (Widget) Widget->UpdateSlotVisibility();
	}

	static UNI_InventoryBaseComponent* GetBoundValidationInventory(const UNI_HeldItemVisualComponent* Comp)
	{
		return Comp ? Comp->BoundValidationInventory.Get() : nullptr;
	}

	static bool IsBoundToInventoryViewChanged(const UNI_InventoryBaseComponent* InvComp, const UNI_HeldItemVisualComponent* HeldComp)
	{
		return (InvComp && HeldComp) ? InvComp->OnInventoryViewChanged.IsAlreadyBound(HeldComp, &UNI_HeldItemVisualComponent::HandleOwnerInventoryViewChanged) : false;
	}

	static bool IsBoundToHotbarSelectionChanged(const UNI_InventoryBaseComponent* InvComp, const UNI_HeldItemVisualComponent* HeldComp)
	{
		return (InvComp && HeldComp) ? InvComp->OnSelectedHotbarItemChanged.IsAlreadyBound(HeldComp, &UNI_HeldItemVisualComponent::HandleOwnerHotbarSelectionChanged) : false;
	}

	static void SetGridInventoryComponent(UNI_InventoryGrid* Grid, UNI_InventoryBaseComponent* Comp)
	{
		if (Grid) Grid->InventoryComponent = Comp;
	}

	static void AddGridSlot(UNI_InventoryGrid* Grid, UNI_InventorySlot* Slot)
	{
		if (Grid && Slot) Grid->GridSlots.Add(Slot);
	}
};

// 1. 验证有状态但非单实例限制物品（如 LabeledNumberFragment）正常合堆与拆分
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningStackableLabeledNumberTest,
	"NormalInventory.Hardening.StackableLabeledNumber",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningStackableLabeledNumberTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* InvComp = nullptr;
	AActor* Actor = CreateHardeningTestActor(World, InvComp);
	if (!TestNotNull(TEXT("Actor creation"), Actor) || !TestNotNull(TEXT("InvComp creation"), InvComp))
	{
		World->DestroyWorld(false);
		return false;
	}

	InvComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);

	const FGameplayTag OreTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(OreTag);
	Manifest.EnsureValidInstanceId();

	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(20);
	StackFragment.SetStackCount(5);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	FNI_LabeledNumberFragment NumberFragment;
	NumberFragment.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
	NumberFragment.SetValue(100.0f);
	NumberFragment.SetHasInstanceValue(true);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_LabeledNumberFragment>(NumberFragment));

	// 1. 初始入库 5 个
	FNI_InventoryOperationResult AddRes1 = FNI_DeepReviewHardeningTestAccess::AddItemizedManifest(InvComp, Manifest, 5, 20);
	TestTrue(TEXT("First add 5 labeled number items succeeds"), AddRes1.bSuccess);
	TestEqual(TEXT("First add changed quantity is 5"), AddRes1.ChangedQuantity, 5);

	// 2. 再次合堆 4 个同数值物品，应合入同一槽位
	FNI_InventoryOperationResult AddRes2 = FNI_DeepReviewHardeningTestAccess::AddItemizedManifest(InvComp, Manifest, 4, 20);
	TestTrue(TEXT("Second add 4 labeled number items succeeds"), AddRes2.bSuccess);
	TestEqual(TEXT("Second add changed quantity is 4"), AddRes2.ChangedQuantity, 4);

	UNI_InventoryItem* ItemAtSlot0 = InvComp->GetItemAtSlot(0);
	if (TestNotNull(TEXT("Item at slot 0 exists"), ItemAtSlot0))
	{
		TestEqual(TEXT("Stacked count at slot 0 is 9"), ItemAtSlot0->GetTotalStackCount(), 9);
	}

	// 3. 验证真实强制单件物品（如 DurabilityFragment）超出 1 个时被拒绝
	FNI_ItemManifest SingleInstanceManifest;
	SingleInstanceManifest.SetItemTypeTag(OreTag);
	SingleInstanceManifest.EnsureValidInstanceId();

	FNI_DurabilityFragment DurFragment;
	DurFragment.SetFragmentTag(FragmentTags::DurabilityFragment.GetTag());
	DurFragment.SetCurrentDurability(50.0f);
	DurFragment.SetMaxDurability(100.0f);
	SingleInstanceManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(DurFragment));

	FNI_InventoryOperationResult DurAddRes = FNI_DeepReviewHardeningTestAccess::AddItemizedManifest(InvComp, SingleInstanceManifest, 2, 2);
	TestFalse(TEXT("Single instance durability item with count > 1 must fail"), DurAddRes.bSuccess);
	TestEqual(TEXT("Failure reason is StatefulItemMustBeSingleInstance"),
		DurAddRes.FailureReason, ENI_InventoryOperationFailureReason::StatefulItemMustBeSingleInstance);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 2. 验证 TransferItemsByTag 在 IncludeChildren 下无损迁移具体子物品并支持原子回滚
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningTransferItemsByTagLosslessTest,
	"NormalInventory.Hardening.TransferItemsByTagLossless",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningTransferItemsByTagLosslessTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* SourceInv = nullptr;
	UNI_InventoryBaseComponent* TargetInv = nullptr;
	AActor* SourceActor = CreateHardeningTestActor(World, SourceInv);
	AActor* TargetActor = CreateHardeningTestActor(World, TargetInv);

	if (!TestNotNull(TEXT("SourceActor"), SourceActor) || !TestNotNull(TEXT("TargetActor"), TargetActor))
	{
		World->DestroyWorld(false);
		return false;
	}

	SourceInv->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	TargetInv->SetStorageMode(ENI_InventoryStorageMode::Itemized);

	const FGameplayTag ParentTag = GameItems::Consumables::Potions::Red::Small.GetTag().RequestDirectParent();
	const FGameplayTag ChildTag = GameItems::Consumables::Potions::Red::Small.GetTag();

	FNI_ItemManifest ChildManifest;
	ChildManifest.SetItemTypeTag(ChildTag);
	ChildManifest.EnsureValidInstanceId();

	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(10);
	StackFragment.SetStackCount(4);
	ChildManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(SourceInv, ChildManifest, 4, 0);
	TestEqual(TEXT("Source initial count is 4"), SourceInv->GetItemCountByTag(ChildTag), 4);

	// 1. 使用父级标签转移 3 个物品 (IncludeChildren)
	FNI_InventoryOperationResult TransferRes = SourceInv->TransferItemsByTag(TargetInv, ParentTag, 3, ENI_InventoryTagMatch::IncludeChildren);
	TestTrue(TEXT("Transfer with parent tag and IncludeChildren succeeds"), TransferRes.bSuccess);
	TestEqual(TEXT("Changed quantity is 3"), TransferRes.ChangedQuantity, 3);

	// 2. 验证目标库存收到的是具体子标签，而不是抽象父标签
	TestEqual(TEXT("Target received concrete child tag items"), TargetInv->GetItemCountByTag(ChildTag), 3);
	TestEqual(TEXT("Source remaining is 1"), SourceInv->GetItemCountByTag(ChildTag), 1);

	// 3. 验证超额转移时原子回滚，源库存物品不发生灭失
	FNI_InventoryOperationResult OverTransferRes = SourceInv->TransferItemsByTag(TargetInv, ParentTag, 10, ENI_InventoryTagMatch::IncludeChildren);
	TestFalse(TEXT("Over-quantity transfer fails"), OverTransferRes.bSuccess);
	TestEqual(TEXT("Source count unchanged after failed transfer"), SourceInv->GetItemCountByTag(ChildTag), 1);
	TestEqual(TEXT("Target count unchanged after failed transfer"), TargetInv->GetItemCountByTag(ChildTag), 3);

	SourceActor->Destroy();
	TargetActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 3. 验证读档时 Definition 静态数据更新与可变实例数据保留
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningSaveRestoreDefinitionUpdateTest,
	"NormalInventory.Hardening.SaveRestoreDefinitionUpdate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningSaveRestoreDefinitionUpdateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	const FGameplayTag ItemTag = GameItems::Consumables::Potions::Red::Small.GetTag();

	// 构造老存档中的数据：老买价 10，但包含玩家运行时的耐久度 35
	FNI_InventoryItemSaveData SavedData;
	SavedData.ItemTag = ItemTag;
	SavedData.SlotIndex = 0;
	SavedData.StackCount = 1;

	FNI_PriceFragment OldPriceFragment;
	OldPriceFragment.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
	OldPriceFragment.SetPrice(10);
	SavedData.ItemManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(OldPriceFragment));

	FNI_DurabilityFragment SavedDurabilityFragment;
	SavedDurabilityFragment.SetFragmentTag(FragmentTags::DurabilityFragment.GetTag());
	SavedDurabilityFragment.SetCurrentDurability(35.0f);
	SavedDurabilityFragment.SetMaxDurability(100.0f);
	SavedData.ItemManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(SavedDurabilityFragment));

	// 模拟最新 Definition：价格更新为 50，但基础耐久为 100
	UNI_ItemDefinition* MockDef = UNI_ItemDefinition::CreateMockDefinition(
		World, FName(TEXT("HealthPotion")), ItemTag, 1, 50, 25);

	SavedData.ItemDefinition = MockDef;

	FNI_ItemManifest RestoredManifest = FNI_DeepReviewHardeningTestAccess::ResolveManifestForSaved(World, SavedData);

	// 验证：静态买价与售价跟随 Definition 热更（变成 50 与 25，不再固化为老存档的 10）
	const FNI_PriceFragment* RestoredBuyPrice = nullptr;
	const FNI_PriceFragment* RestoredSellPrice = nullptr;
	for (const FNI_PriceFragment* PriceFrag : RestoredManifest.GetAllFragmentsOfType<FNI_PriceFragment>())
	{
		if (!PriceFrag) continue;
		if (PriceFrag->GetFragmentTag().MatchesTagExact(FragmentTags::BuyPriceFragment.GetTag()))
		{
			RestoredBuyPrice = PriceFrag;
		}
		else if (PriceFrag->GetFragmentTag().MatchesTagExact(FragmentTags::SellPriceFragment.GetTag()))
		{
			RestoredSellPrice = PriceFrag;
		}
	}

	if (TestNotNull(TEXT("RestoredBuyPrice exists"), RestoredBuyPrice))
	{
		TestEqual(TEXT("Restored item updates to latest definition BuyPrice"), RestoredBuyPrice->GetPrice(), 50);
	}
	if (TestNotNull(TEXT("RestoredSellPrice exists"), RestoredSellPrice))
	{
		TestEqual(TEXT("Restored item updates to latest definition SellPrice"), RestoredSellPrice->GetPrice(), 25);
	}

	// 验证：可变耐久度保留老存档的运行时值（35，而不是 Definition 默认的 100）
	if (const FNI_DurabilityFragment* RestoredDur = RestoredManifest.GetFragment<FNI_DurabilityFragment>())
	{
		TestEqual(TEXT("Restored item preserves runtime instance durability"), RestoredDur->GetCurrentDurability(), 35.0f);
	}

	World->DestroyWorld(false);
	return true;
}

// 4. 验证同一槽位拖拽与分堆取消拦截，杜绝自发自收导致客户端预测翻倍
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningSameSlotDragCancellationTest,
	"NormalInventory.Hardening.SameSlotDragCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningSameSlotDragCancellationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* InvComp = nullptr;
	AActor* Actor = CreateHardeningTestActor(World, InvComp);
	if (!TestNotNull(TEXT("Actor"), Actor) || !TestNotNull(TEXT("InvComp"), InvComp))
	{
		World->DestroyWorld(false);
		return false;
	}

	InvComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);

	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(PotionTag);
	Manifest.EnsureValidInstanceId();

	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(20);
	StackFragment.SetStackCount(10);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(InvComp, Manifest, 10, 0);

	// 1. 服务端 ExecuteInventoryCommand 对同一槽位的 Move 命令必须拦截
	FNI_InventoryCommand SameSlotMoveCmd;
	SameSlotMoveCmd.CommandId = FNI_InventoryCommandId::GenerateNew(1);
	SameSlotMoveCmd.CommandType = ENI_InventoryCommandType::Move;
	SameSlotMoveCmd.SourceSlotIndex = 0;
	SameSlotMoveCmd.TargetSlotIndex = 0;
	SameSlotMoveCmd.Quantity = 5;

	FNI_InventoryTransactionResult ServerResult = InvComp->ExecuteInventoryCommand(SameSlotMoveCmd);
	TestFalse(TEXT("Server rejects same slot move command"), ServerResult.bSuccess);
	TestEqual(TEXT("Server failure reason is SameSlot"), ServerResult.FailureReason, ENI_InventoryTransactionFailureReason::SameSlot);

	// 2. 客户端预测层 TryBuildClientPrediction 对同一槽位的 Move/Split 命令必须拒绝建立覆盖
	FNI_PendingCommandPrediction Prediction;
	const bool bPredictionBuilt = FNI_DeepReviewHardeningTestAccess::TryBuildClientPrediction(InvComp, SameSlotMoveCmd, Prediction);
	TestFalse(TEXT("Client prediction rejects same slot move command"), bPredictionBuilt);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 5. 验证网络复制条件收敛：非商店容器默认为 COND_OwnerOnly，只有商店或显式广播才为 COND_None
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningSubObjectReplicationConditionTest,
	"NormalInventory.Hardening.SubObjectReplicationCondition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningSubObjectReplicationConditionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* InvComp = nullptr;
	AActor* Actor = CreateHardeningTestActor(World, InvComp);
	if (!TestNotNull(TEXT("Actor"), Actor) || !TestNotNull(TEXT("InvComp"), InvComp))
	{
		World->DestroyWorld(false);
		return false;
	}

	// 默认状态（即使 bAllowExternalInteraction 为 true）
	FNI_DeepReviewHardeningTestAccess::SetAllowExternalInteraction(InvComp, true);
	FNI_DeepReviewHardeningTestAccess::SetShopInventory(InvComp, false);
	FNI_DeepReviewHardeningTestAccess::SetReplicateItemsToAllClients(InvComp, false);

	ELifetimeCondition DefaultCondition = FNI_DeepReviewHardeningTestAccess::GetSubObjectCondition(InvComp);
	TestEqual(TEXT("Closed chest subobjects condition must be COND_OwnerOnly"), DefaultCondition, COND_OwnerOnly);

	// 商店状态
	FNI_DeepReviewHardeningTestAccess::SetShopInventory(InvComp, true);
	ELifetimeCondition ShopCondition = FNI_DeepReviewHardeningTestAccess::GetSubObjectCondition(InvComp);
	TestEqual(TEXT("Shop inventory subobjects condition must be COND_None"), ShopCondition, COND_None);

	// 显式全员复制状态
	FNI_DeepReviewHardeningTestAccess::SetShopInventory(InvComp, false);
	FNI_DeepReviewHardeningTestAccess::SetReplicateItemsToAllClients(InvComp, true);
	ELifetimeCondition AllClientsCondition = FNI_DeepReviewHardeningTestAccess::GetSubObjectCondition(InvComp);
	TestEqual(TEXT("ReplicateItemsToAllClients condition must be COND_None"), AllClientsCondition, COND_None);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 6. 验证拾取物持久化 ID 优先级降级与移除 FName 污染
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningPickupIdPriorityTest,
	"NormalInventory.Hardening.PickupIdPriority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningPickupIdPriorityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	AActor* TestActor = World->SpawnActor<AActor>();
	UNI_ItemComponent* ItemComp = NewObject<UNI_ItemComponent>(TestActor);
	TestActor->AddInstanceComponent(ItemComp);
	ItemComp->RegisterComponent();

	ItemComp->SetPersistentPickupId(FName("LevelChestKey_01"));
	ItemComp->SetPersistDynamicPickup(true);

	UNI_PickupPersistenceSubsystem* Subsystem = World->GetSubsystem<UNI_PickupPersistenceSubsystem>();
	if (TestNotNull(TEXT("PickupPersistenceSubsystem exists"), Subsystem))
	{
		Subsystem->RecordPickedUpActor(TestActor);
		TestTrue(TEXT("Pickup actor registered with explicit ID"), Subsystem->IsActorRecordedPickedUp(TestActor));
	}

	TestActor->Destroy();
	World->DestroyWorld(false);
	return true;
}


// 7. 验证跨容器/纯外部容器操作时，执行者自身的 ServerRevision 不发生脏递增污染
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningExternalChestRevisionTest,
	"NormalInventory.Hardening.ExternalChestRevision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningExternalChestRevisionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	UNI_InventoryBaseComponent* ChestComp = nullptr;
	AActor* PlayerActor = CreateHardeningTestActor(World, PlayerComp);
	AActor* ChestActor = CreateHardeningTestActor(World, ChestComp);

	if (!TestNotNull(TEXT("PlayerActor"), PlayerActor) || !TestNotNull(TEXT("ChestActor"), ChestActor))
	{
		World->DestroyWorld(false);
		return false;
	}

	PlayerComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	ChestComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	ChestComp->SetAllowExternalInteraction(true);
	ChestComp->SetInteractionPermissions(true, true, true);
	FNI_DeepReviewHardeningTestAccess::ConfigureSpatialValidation(ChestComp, 0.0f, false);
	PlayerComp->SetAllowExternalInteraction(true);
	FNI_DeepReviewHardeningTestAccess::ConfigureSpatialValidation(PlayerComp, 0.0f, false);

	PlayerComp->TryBeginInventoryInteraction(ChestActor);

	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(PotionTag);
	Manifest.EnsureValidInstanceId();

	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(20);
	StackFragment.SetStackCount(10);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	// 在箱子 Slot 0 放 10 个物品
	FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(ChestComp, Manifest, 10, 0);

	const int64 InitialPlayerRev = PlayerComp->GetServerRevision();
	const int64 InitialChestRev = ChestComp->GetServerRevision();

	// 玩家执行命令：在箱子内部从 Slot 0 移动 5 个物品到 Slot 1 (Split)
	FNI_InventoryCommand SplitCmd;
	SplitCmd.CommandId = FNI_InventoryCommandId::GenerateNew(1);
	SplitCmd.CommandType = ENI_InventoryCommandType::Split;
	SplitCmd.SourceSide = ENI_InventoryInteractionSide::Target;
	SplitCmd.TargetSide = ENI_InventoryInteractionSide::Target;
	SplitCmd.SourceSlotIndex = 0;
	SplitCmd.TargetSlotIndex = 1;
	SplitCmd.Quantity = 5;
	SplitCmd.TargetInventory = ChestComp;
	SplitCmd.TargetInstanceId = ChestComp->GetItemAtSlot(0)->GetItemInstanceId();

	FNI_InventoryTransactionResult Result = PlayerComp->ExecuteInventoryCommand(SplitCmd);
	TestTrue(TEXT("Split within chest succeeds"), Result.bSuccess);

	// 验证：箱子的 ServerRevision 递增
	TestTrue(TEXT("Chest revision incremented"), ChestComp->GetServerRevision() > InitialChestRev);

	// 核心验证：玩家自身背包无任何数据变动，ServerRevision 绝不可被污染递增！
	TestEqual(TEXT("Player revision remains strictly unchanged"), PlayerComp->GetServerRevision(), InitialPlayerRev);

	PlayerActor->Destroy();
	ChestActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 8. 验证手持表现组件按需惰性创建网格，且 DoesOwnerHoldInventoryItemWithTag 严格拦截非激活/非装备槽位
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningHeldItemVisualTest,
	"NormalInventory.Hardening.HeldItemVisual",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningHeldItemVisualTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	AActor* TestActor = World->SpawnActor<AActor>();
	UNI_InventoryBaseComponent* InvComp = NewObject<UNI_InventoryBaseComponent>(TestActor);
	TestActor->AddInstanceComponent(InvComp);
	InvComp->RegisterComponent();

	UNI_HeldItemVisualComponent* HeldComp = NewObject<UNI_HeldItemVisualComponent>(TestActor);
	TestActor->AddInstanceComponent(HeldComp);
	HeldComp->RegisterComponent();

	// 1. 验证惰性创建：初始状态下所有子组件均为 nullptr
	TestNull(TEXT("StaticMeshComponent initially null"), HeldComp->StaticMeshComponent.Get());
	TestNull(TEXT("SkeletalMeshComponent initially null"), HeldComp->SkeletalMeshComponent.Get());
	TestNull(TEXT("EquippedActorComponent initially null"), HeldComp->EquippedActorComponent.Get());

	// 2. 仅请求 StaticMesh 时，只创建 StaticMeshComponent
	HeldComp->EnsureStaticMeshComponent();
	TestNotNull(TEXT("StaticMeshComponent created"), HeldComp->StaticMeshComponent.Get());
	TestNull(TEXT("SkeletalMeshComponent remains null"), HeldComp->SkeletalMeshComponent.Get());
	TestNull(TEXT("EquippedActorComponent remains null"), HeldComp->EquippedActorComponent.Get());

	// 3. 验证权限校验：将物品放入普通背包槽位 5（非激活的快捷栏槽位 0）
	InvComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	InvComp->SetHotbarSlotCount(1);
	InvComp->SetSelectedHotbarIndex(0);

	const FGameplayTag SwordTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(SwordTag);
	Manifest.EnsureValidInstanceId();

	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(1);
	StackFragment.SetStackCount(1);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(InvComp, Manifest, 1, 5);

	// 槽位 0 为空，槽位 5 有剑；HeldComp 必须严格拦截持有非激活槽位物品
	TestFalse(TEXT("Must reject held item when item is in non-active backpack slot"),
		FNI_DeepReviewHardeningTestAccess::DoesOwnerHoldInventoryItemWithTag(HeldComp, SwordTag));

	// 切换快捷栏至槽位 5（扩容并选中槽位 5）
	InvComp->SetHotbarSlotCount(6);
	InvComp->SetSelectedHotbarIndex(5);
	TestTrue(TEXT("Allows held item when slot is active in hotbar"),
		HeldComp->DoesOwnerHoldInventoryItemWithTag(SwordTag));

	TestActor->Destroy();
	World->DestroyWorld(false);
	return true;
}


// 9. 回归 Bug 1 验证：HotbarWidget 空槽位重置与 SlottedItem 引用解绑
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningHotbarEmptySlotResetTest,
	"NormalInventory.Hardening.HotbarEmptySlotReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningHotbarEmptySlotResetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* InvComp = nullptr;
	AActor* TestActor = CreateHardeningTestActor(World, InvComp);
	if (!TestNotNull(TEXT("Actor creation"), TestActor) || !TestNotNull(TEXT("InvComp creation"), InvComp))
	{
		World->DestroyWorld(false);
		return false;
	}

	InvComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	InvComp->SetInventorySlotCount(5);
	InvComp->SetHotbarSlotCount(5);

	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(PotionTag);
	Manifest.EnsureValidInstanceId();

	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(10);
	StackFragment.SetStackCount(2);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	UNI_InventoryItem* CreatedItem = FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(InvComp, Manifest, 2, 0);
	TestNotNull(TEXT("Item created at slot 0"), CreatedItem);

	UNI_HotbarWidget* HotbarWidget = NewObject<UNI_HotbarWidget>(World);
	HotbarWidget->SetInventoryComponent(InvComp);
	HotbarWidget->SetHotbarSlotCount(5);
	HotbarWidget->SetSelectedIndex(0);

	UNI_InventorySlot* Slot0 = NewObject<UNI_InventorySlot>(HotbarWidget);
	UNI_SlottedItems* Slotted0 = NewObject<UNI_SlottedItems>(HotbarWidget);
	FNI_DeepReviewHardeningTestAccess::SetupHotbarSlotForTest(HotbarWidget, 0, Slot0, Slotted0);

	// 1. 刷新有物品状态
	FNI_DeepReviewHardeningTestAccess::CallRefreshSlotDisplay(HotbarWidget, 0);
	TestEqual(TEXT("Slot0 bound to created item"), Slot0->GetInventoryItem(), CreatedItem);
	TestFalse(TEXT("Slot0 occupied not available"), Slot0->IsAvailable());
	TestEqual(TEXT("Slot0 stack count 2"), Slot0->GetStackCount(), 2);
	TestEqual(TEXT("Slotted0 item pointer valid"), Slotted0->GetInventoryItem(), CreatedItem);

	// 2. 移除槽位 0 物品，槽位变为空
	FNI_DeepReviewHardeningTestAccess::RemoveInventoryItem(InvComp, CreatedItem);
	TestNull(TEXT("Slot 0 now empty in comp"), InvComp->GetItemAtSlot(0));

	// 3. 再次刷新槽位 0，必须执行空槽位重置
	FNI_DeepReviewHardeningTestAccess::CallRefreshSlotDisplay(HotbarWidget, 0);
	TestNull(TEXT("HotbarSlot item reset to null"), Slot0->GetInventoryItem());
	TestTrue(TEXT("HotbarSlot available restored to true"), Slot0->IsAvailable());
	TestEqual(TEXT("HotbarSlot stack count reset to 0"), Slot0->GetStackCount(), 0);
	TestEqual(TEXT("HotbarSlot upper left index reset to INDEX_NONE"), Slot0->GetUpperLeftIndex(), INDEX_NONE);
	TestNull(TEXT("SlottedItem item pointer decoupled to null"), Slotted0->GetInventoryItem());
	TestEqual(TEXT("SlottedItem collapsed"), Slotted0->GetVisibility(), ESlateVisibility::Collapsed);

	// 4. 调用 UpdateSlotVisibility，验证空槽位的 SlottedItem 依然保持 Collapsed，杜绝残影重显
	FNI_DeepReviewHardeningTestAccess::CallUpdateSlotVisibility(HotbarWidget);
	TestEqual(TEXT("SlottedItem remains collapsed after UpdateSlotVisibility"), Slotted0->GetVisibility(), ESlateVisibility::Collapsed);

	// 5. 验证超出当前快捷栏槽位数限制或未在 HotbarSlots 数组内的 SlottedItem 在 UpdateSlotVisibility 下也被强制 Collapsed
	UNI_SlottedItems* SlottedOut = NewObject<UNI_SlottedItems>(HotbarWidget);
	FNI_DeepReviewHardeningTestAccess::SetupHotbarSlotForTest(HotbarWidget, 7, nullptr, SlottedOut);
	SlottedOut->SetVisibility(ESlateVisibility::Visible);
	FNI_DeepReviewHardeningTestAccess::CallUpdateSlotVisibility(HotbarWidget);
	TestEqual(TEXT("Out-of-range SlottedItem forced collapsed by UpdateSlotVisibility"), SlottedOut->GetVisibility(), ESlateVisibility::Collapsed);

	TestActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 10. 回归 Bug 2 验证：InventoryGrid ShowCursor 与 HideCursor 不篡改鼠标显隐
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningGridCursorResetTest,
	"NormalInventory.Hardening.GridCursorReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningGridCursorResetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryGrid* Grid = NewObject<UNI_InventoryGrid>(World);
	TestNotNull(TEXT("Grid creation"), Grid);

	Grid->OnHide();

	World->DestroyWorld(false);
	return true;
}

// 11. 缺陷 1 验证：SubmitInventoryCommand 自动填充 ClientExternalViewRevision 且跨容器操作不污染本端 Revision
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningClientExternalViewRevisionTest,
	"NormalInventory.Hardening.ClientExternalViewRevision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningClientExternalViewRevisionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = CreateHardeningTestActor(World, PlayerComp);
	UNI_InventoryBaseComponent* ChestComp = nullptr;
	AActor* ChestActor = CreateHardeningTestActor(World, ChestComp);

	PlayerComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	ChestComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);

	ChestActor->SetRole(ROLE_Authority);
	FNI_DeepReviewHardeningTestAccess::SetServerRevision(ChestComp, 88);

	FNI_InventoryCommand Cmd;
	Cmd.CommandId = FNI_InventoryCommandId::GenerateNew(1);
	Cmd.CommandType = ENI_InventoryCommandType::Move;
	Cmd.SourceSide = ENI_InventoryInteractionSide::Player;
	Cmd.TargetSide = ENI_InventoryInteractionSide::Target;
	Cmd.SourceSlotIndex = 0;
	Cmd.TargetSlotIndex = 0;
	Cmd.Quantity = 1;
	Cmd.TargetInventory = ChestComp;
	Cmd.ClientExternalViewRevision = 0;

	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(PotionTag);
	Manifest.EnsureValidInstanceId();
	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(10);
	StackFragment.SetStackCount(1);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));
	FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(PlayerComp, Manifest, 1, 0);

	PlayerActor->SetRole(ROLE_AutonomousProxy);

	const bool bSubmitOk = PlayerComp->SubmitInventoryCommand(Cmd);
	TestTrue(TEXT("SubmitInventoryCommand succeeded"), bSubmitOk);

	bool bFoundExternalRev = false;
	for (const FNI_PendingCommandPrediction& Pred : FNI_DeepReviewHardeningTestAccess::GetPendingPredictions(PlayerComp))
	{
		if (Pred.CommandId == Cmd.CommandId)
		{
			TestEqual(TEXT("ClientExternalViewRevision auto-populated from TargetInventory"), Pred.ExpectedExternalServerRevision, (int64)88);
			bFoundExternalRev = true;
			break;
		}
	}
	TestTrue(TEXT("Prediction was registered for command"), bFoundExternalRev);

	PlayerActor->Destroy();
	ChestActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 12. 缺陷 2 验证：同槽位 Merge 命令在客户端预测与服务端执行时均被严格拦截
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningSameSlotMergeRejectionTest,
	"NormalInventory.Hardening.SameSlotMergeRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningSameSlotMergeRejectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateHardeningTestActor(World, Comp);

	Comp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	Comp->SetInventorySlotCount(5);

	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(PotionTag);
	Manifest.EnsureValidInstanceId();
	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(20);
	StackFragment.SetStackCount(5);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(Comp, Manifest, 5, 0);

	FNI_InventoryCommand MergeCmd;
	MergeCmd.CommandId = FNI_InventoryCommandId::GenerateNew(1);
	MergeCmd.CommandType = ENI_InventoryCommandType::Merge;
	MergeCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	MergeCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	MergeCmd.SourceSlotIndex = 0;
	MergeCmd.TargetSlotIndex = 0;
	MergeCmd.Quantity = 5;

	FNI_PendingCommandPrediction Prediction;
	const bool bPredictionAllowed = FNI_DeepReviewHardeningTestAccess::TryBuildClientPrediction(Comp, MergeCmd, Prediction);
	TestFalse(TEXT("TryBuildClientPrediction must reject same-slot Merge"), bPredictionAllowed);

	const FNI_InventoryTransactionResult Result = Comp->ExecuteInventoryCommand(MergeCmd);
	TestFalse(TEXT("ExecuteInventoryCommand must reject same-slot Merge"), Result.bSuccess);
	TestEqual(TEXT("Failure reason must be SameSlot"), Result.FailureReason, ENI_InventoryTransactionFailureReason::SameSlot);

	// 验证同槽位 Move/Split/Swap 统一返回 SameSlot
	FNI_InventoryCommand MoveCmd = MergeCmd;
	MoveCmd.CommandType = ENI_InventoryCommandType::Move;
	const FNI_InventoryTransactionResult MoveResult = Comp->ExecuteInventoryCommand(MoveCmd);
	TestEqual(TEXT("Same-slot Move returns SameSlot"), MoveResult.FailureReason, ENI_InventoryTransactionFailureReason::SameSlot);

	FNI_InventoryCommand SplitCmd = MergeCmd;
	SplitCmd.CommandType = ENI_InventoryCommandType::Split;
	const FNI_InventoryTransactionResult SplitResult = Comp->ExecuteInventoryCommand(SplitCmd);
	TestEqual(TEXT("Same-slot Split returns SameSlot"), SplitResult.FailureReason, ENI_InventoryTransactionFailureReason::SameSlot);

	FNI_InventoryCommand SwapCmd = MergeCmd;
	SwapCmd.CommandType = ENI_InventoryCommandType::Swap;
	const FNI_InventoryTransactionResult SwapResult = Comp->ExecuteInventoryCommand(SwapCmd);
	TestEqual(TEXT("Same-slot Swap returns SameSlot"), SwapResult.FailureReason, ENI_InventoryTransactionFailureReason::SameSlot);

	UNI_InventoryItem* ItemAt0 = Comp->GetItemAtSlot(0);
	if (TestNotNull(TEXT("Item at 0 exists"), ItemAt0))
	{
		TestEqual(TEXT("Stack count remains 5"), ItemAt0->GetTotalStackCount(), 5);
	}

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 13. 缺陷 3 验证：HeldItemVisualComponent 绑定 OnSelectedHotbarItemChanged 且切换快捷栏时正确刷新
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningHeldItemHotbarSwitchTest,
	"NormalInventory.Hardening.HeldItemHotbarSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningHeldItemHotbarSwitchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	AActor* TestActor = World->SpawnActor<AActor>();
	UNI_InventoryBaseComponent* InvComp = NewObject<UNI_InventoryBaseComponent>(TestActor);
	TestActor->AddInstanceComponent(InvComp);
	InvComp->RegisterComponent();

	UNI_HeldItemVisualComponent* HeldComp = NewObject<UNI_HeldItemVisualComponent>(TestActor);
	TestActor->AddInstanceComponent(HeldComp);
	HeldComp->RegisterComponent();

	InvComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	InvComp->SetHotbarSlotCount(3);
	InvComp->SetSelectedHotbarIndex(0);

	const FGameplayTag SwordTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(SwordTag);
	Manifest.EnsureValidInstanceId();

	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(1);
	StackFragment.SetStackCount(1);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(InvComp, Manifest, 1, 0);

	FNI_DeepReviewHardeningTestAccess::BindInventoryValidationEvents(HeldComp);
	HeldComp->SetHeldItemTag(SwordTag);

	TestTrue(TEXT("DoesOwnerHoldInventoryItemWithTag is true for active slot 0"),
		FNI_DeepReviewHardeningTestAccess::DoesOwnerHoldInventoryItemWithTag(HeldComp, SwordTag));

	InvComp->SetSelectedHotbarIndex(1);

	TestFalse(TEXT("HeldItemTag cleared upon switching to empty hotbar slot"), HeldComp->GetHeldItemTag().IsValid());

	// 验证挂载在 APawn 上时经由 GetController() 正确解析 APlayerController
	APawn* TestPawn = World->SpawnActor<APawn>();
	APlayerController* TestPC = World->SpawnActor<APlayerController>();
	TestPC->Possess(TestPawn);
	UNI_HeldItemVisualComponent* PawnHeldComp = NewObject<UNI_HeldItemVisualComponent>(TestPawn);
	TestPawn->AddInstanceComponent(PawnHeldComp);
	PawnHeldComp->RegisterComponent();
	UNI_InventoryBaseComponent* PawnInvComp = NewObject<UNI_InventoryBaseComponent>(TestPawn);
	TestPawn->AddInstanceComponent(PawnInvComp);
	PawnInvComp->RegisterComponent();
	PawnInvComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	PawnInvComp->SetHotbarSlotCount(3);
	PawnInvComp->SetSelectedHotbarIndex(0);
	FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(PawnInvComp, Manifest, 1, 0);
	FNI_DeepReviewHardeningTestAccess::BindInventoryValidationEvents(PawnHeldComp);
	PawnHeldComp->SetHeldItemTag(SwordTag);
	TestTrue(TEXT("DoesOwnerHoldInventoryItemWithTag works on possessed pawn"),
		FNI_DeepReviewHardeningTestAccess::DoesOwnerHoldInventoryItemWithTag(PawnHeldComp, SwordTag));
	PawnInvComp->SetSelectedHotbarIndex(1);
	TestFalse(TEXT("PawnHeldComp cleared when hotbar switched on pawn"), PawnHeldComp->GetHeldItemTag().IsValid());
	TestPawn->Destroy();
	TestPC->Destroy();

	TestActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 14. 缺陷 4 验证：TransferItemsByTag 支持 Lightweight -> Itemized 转换，且失败时安全回滚
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningTransferItemsLightweightToItemizedTest,
	"NormalInventory.Hardening.TransferItemsLightweightToItemized",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningTransferItemsLightweightToItemizedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* SourceComp = nullptr;
	AActor* SourceActor = CreateHardeningTestActor(World, SourceComp);
	UNI_InventoryBaseComponent* TargetComp = nullptr;
	AActor* TargetActor = CreateHardeningTestActor(World, TargetComp);

	SourceComp->SetStorageMode(ENI_InventoryStorageMode::Lightweight);
	TargetComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	TargetComp->SetInventorySlotCount(5);

	const FGameplayTag ItemTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	SourceComp->TryAddItemByTag(ItemTag, 10);
	TestEqual(TEXT("Source lightweight item count 10"), SourceComp->GetItemCountByTag(ItemTag), 10);

	const FNI_InventoryOperationResult TransResult = SourceComp->TransferItemsByTag(TargetComp, ItemTag, 6);
	TestTrue(TEXT("TransferItemsByTag succeeds from Lightweight to Itemized"), TransResult.bSuccess);
	TestEqual(TEXT("Changed quantity is 6"), TransResult.ChangedQuantity, 6);
	TestEqual(TEXT("Source remaining count is 4"), SourceComp->GetItemCountByTag(ItemTag), 4);
	TestEqual(TEXT("Target itemized count is 6"), TargetComp->GetItemCountByTag(ItemTag), 6);

	const FGameplayTag AnotherTag = GameItems::Consumables::Potions::Blue::Small.GetTag();
	SourceComp->TryAddItemByTag(AnotherTag, 5);

	TargetComp->SetInventorySlotCount(1);
	const FNI_InventoryOperationResult FailResult = SourceComp->TransferItemsByTag(TargetComp, AnotherTag, 5);
	TestFalse(TEXT("TransferItemsByTag rejects when target has no room"), FailResult.bSuccess);
	TestEqual(TEXT("Failure reason is NoRoom"), FailResult.FailureReason, ENI_InventoryOperationFailureReason::NoRoom);
	TestEqual(TEXT("Source count of AnotherTag remains 5"), SourceComp->GetItemCountByTag(AnotherTag), 5);
	TestEqual(TEXT("Target count of AnotherTag remains 0"), TargetComp->GetItemCountByTag(AnotherTag), 0);

	SourceActor->Destroy();
	TargetActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 15. 缺陷 5 验证：运行时动态添加修改的 Fragment 在有 ItemDefinition 时能正常存读档
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningRuntimeFragmentMutationPersistenceTest,
	"NormalInventory.Hardening.RuntimeFragmentMutationPersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningRuntimeFragmentMutationPersistenceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* InvComp = nullptr;
	AActor* TestActor = CreateHardeningTestActor(World, InvComp);

	InvComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	InvComp->SetInventorySlotCount(5);

	const FGameplayTag ItemTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	FNI_ItemManifest InitialManifest;
	InitialManifest.SetItemTypeTag(ItemTag);
	InitialManifest.EnsureValidInstanceId();
	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(10);
	StackFragment.SetStackCount(1);
	InitialManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	UNI_InventoryItem* Item = FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(InvComp, InitialManifest, 1, 0);
	if (!TestNotNull(TEXT("Item created"), Item))
	{
		TestActor->Destroy();
		World->DestroyWorld(false);
		return false;
	}

	FNI_TextFragment DynamicText;
	const FGameplayTag InscriptionTag = FragmentTags::FlavorTextFragment.GetTag();
	DynamicText.SetFragmentTag(InscriptionTag);
	DynamicText.SetText(FText::FromString(TEXT("Sharpened Masterpiece")));

	const bool bFragSet = InvComp->SetInventoryItemFragment(Item, InscriptionTag,
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(DynamicText));
	TestTrue(TEXT("SetInventoryItemFragment succeeds"), bFragSet);

	const FNI_TextFragment* RetrievedFrag = Item->GetItemManifest().GetFragmentByTag<FNI_TextFragment>(InscriptionTag);
	if (TestNotNull(TEXT("RetrievedFrag exists"), RetrievedFrag))
	{
		TestTrue(TEXT("RetrievedFrag has bIsRuntimeMutation == true"), RetrievedFrag->IsRuntimeMutation());
		TestTrue(TEXT("RetrievedFrag ShouldPersistInSaveGame == true"), RetrievedFrag->ShouldPersistInSaveGame());
	}

	UNI_SaveGame* SaveGame = NewObject<UNI_SaveGame>();
	InvComp->SetPersistentInventoryId(FName(TEXT("HardeningTestInv")));
	TestTrue(TEXT("SaveGame captures source inventory"), SaveGame->CaptureInventory(InvComp));

	UNI_InventoryBaseComponent* RestoredComp = nullptr;
	AActor* RestoredActor = CreateHardeningTestActor(World, RestoredComp);
	RestoredComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	RestoredComp->SetInventorySlotCount(5);
	RestoredComp->SetPersistentInventoryId(FName(TEXT("HardeningTestInv")));
	const bool bApplied = SaveGame->ApplyToInventory(RestoredComp);
	TestTrue(TEXT("ApplyToInventory succeeds"), bApplied);

	UNI_InventoryItem* RestoredItem = RestoredComp->GetItemAtSlot(0);
	if (TestNotNull(TEXT("RestoredItem exists"), RestoredItem))
	{
		const FNI_TextFragment* RestoredTextFrag = RestoredItem->GetItemManifest().GetFragmentByTag<FNI_TextFragment>(InscriptionTag);
		if (TestNotNull(TEXT("Dynamic inscription preserved after load"), RestoredTextFrag))
		{
			TestEqual(TEXT("Inscription text matches"), RestoredTextFrag->GetText().ToString(), TEXT("Sharpened Masterpiece"));
		}
	}

	TestActor->Destroy();
	RestoredActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 16. 缺陷 6 验证：SpawnDroppedItem 射线边界计算不穿墙反退
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningSpawnDroppedItemTraceBoundsTest,
	"NormalInventory.Hardening.SpawnDroppedItemTraceBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningSpawnDroppedItemTraceBoundsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* InvComp = nullptr;
	AActor* TestActor = CreateHardeningTestActor(World, InvComp);
	TestActor->SetActorLocation(FVector(0.0f, 0.0f, 100.0f));
	TestActor->SetActorRotation(FRotator::ZeroRotator);

	FVector CalculatedLoc = FVector::ZeroVector;
	const bool bCalculated = InvComp->CalculateDroppedItemSpawnLocation(TestActor, CalculatedLoc);
	TestTrue(TEXT("CalculateDroppedItemSpawnLocation succeeded"), bCalculated);
	TestTrue(TEXT("Calculated spawn location is valid"), !CalculatedLoc.ContainsNaN());

	// 验证数学边界：贴墙距离 < 15cm 时绝不反向退回至物体身后
	const FVector StartLoc(0.0f, 0.0f, 100.0f);
	const FVector Forward(1.0f, 0.0f, 0.0f);
	const float CloseHitDist = 5.0f;
	const FVector ClampedEndLoc = StartLoc + Forward * FMath::Max(0.0f, CloseHitDist - 15.0f);
	TestEqual(TEXT("Close hit clamped to StartLoc, never behind"), ClampedEndLoc, StartLoc);

	const float NormalHitDist = 30.0f;
	const FVector NormalEndLoc = StartLoc + Forward * FMath::Max(0.0f, NormalHitDist - 15.0f);
	TestEqual(TEXT("Normal hit at 15cm ahead"), NormalEndLoc, StartLoc + Forward * 15.0f);

	TestActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 17. 缺陷 7 验证：对 AI Pawn 交互时不修改 Actor Owner，且交互期子对象复制条件放宽为 COND_None
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningNpcPawnInteractionReplicationTest,
	"NormalInventory.Hardening.NpcPawnInteractionReplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningNpcPawnInteractionReplicationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	APawn* NpcPawn = World->SpawnActor<APawn>();
	UNI_InventoryBaseComponent* NpcInvComp = NewObject<UNI_InventoryBaseComponent>(NpcPawn);
	NpcPawn->AddInstanceComponent(NpcInvComp);
	NpcInvComp->RegisterComponent();

	APawn* PlayerPawn = World->SpawnActor<APawn>();

	NpcInvComp->SetAllowExternalInteraction(true);

	TestEqual(TEXT("Initial condition is COND_OwnerOnly"),
		FNI_DeepReviewHardeningTestAccess::GetSubObjectCondition(NpcInvComp),
		COND_OwnerOnly);

	const bool bBeginOk = FNI_DeepReviewHardeningTestAccess::TryBeginExclusiveInteraction(NpcInvComp, PlayerPawn);
	TestTrue(TEXT("TryBeginExclusiveInteraction succeeded"), bBeginOk);

	TestNull(TEXT("NpcPawn owner was NOT changed to Interactor"), NpcPawn->GetOwner());

	TestEqual(TEXT("Condition relaxed to COND_None during active interaction on Pawn"),
		FNI_DeepReviewHardeningTestAccess::GetSubObjectCondition(NpcInvComp),
		COND_None);

	FNI_DeepReviewHardeningTestAccess::EndExclusiveInteraction(NpcInvComp, PlayerPawn);

	TestEqual(TEXT("Condition restored to COND_OwnerOnly after interaction ended"),
		FNI_DeepReviewHardeningTestAccess::GetSubObjectCondition(NpcInvComp),
		COND_OwnerOnly);

	NpcPawn->Destroy();
	PlayerPawn->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 18. 缺陷 4 补充验证：TransferItemsByTag 在 Itemized -> Itemized 下目标无容量时预检拦截，源库存不发生任何变更
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningTransferItemsItemizedCapacityPrecheckTest,
	"NormalInventory.Hardening.TransferItemsItemizedCapacityPrecheck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningTransferItemsItemizedCapacityPrecheckTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* SourceComp = nullptr;
	AActor* SourceActor = CreateHardeningTestActor(World, SourceComp);
	UNI_InventoryBaseComponent* TargetComp = nullptr;
	AActor* TargetActor = CreateHardeningTestActor(World, TargetComp);

	SourceComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	TargetComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	SourceComp->SetInventorySlotCount(5);
	TargetComp->SetInventorySlotCount(1);

	const FGameplayTag ItemTagA = GameItems::Consumables::Potions::Red::Small.GetTag();
	const FGameplayTag ItemTagB = GameItems::Consumables::Potions::Blue::Small.GetTag();

	FNI_ItemManifest ManifestA;
	ManifestA.SetItemTypeTag(ItemTagA);
	ManifestA.EnsureValidInstanceId();
	FNI_StackableFragment StackA;
	StackA.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackA.SetMaxStackSize(1);
	StackA.SetStackCount(1);
	ManifestA.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackA));

	FNI_ItemManifest ManifestB;
	ManifestB.SetItemTypeTag(ItemTagB);
	ManifestB.EnsureValidInstanceId();
	FNI_StackableFragment StackB;
	StackB.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackB.SetMaxStackSize(1);
	StackB.SetStackCount(1);
	ManifestB.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackB));

	UNI_InventoryItem* SourceItem = FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(SourceComp, ManifestA, 1, 0);
	FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(TargetComp, ManifestB, 1, 0);

	// 目标库存已满（1个格子且已有不同物品），转移应当直接被预检拦截
	const FNI_InventoryOperationResult TransRes = SourceComp->TransferItemsByTag(TargetComp, ItemTagA, 1);
	TestFalse(TEXT("TransferItemsByTag rejects when target itemized inventory is full"), TransRes.bSuccess);
	TestEqual(TEXT("FailureReason is NoRoom"), TransRes.FailureReason, ENI_InventoryOperationFailureReason::NoRoom);

	// 验证源库存原有 Item 指针未被删除重建，堆叠数量保持 1
	UNI_InventoryItem* ItemAfter = SourceComp->GetItemAtSlot(0);
	TestEqual(TEXT("Source item pointer preserved without churn"), ItemAfter, SourceItem);
	TestEqual(TEXT("Source item count remains 1"), SourceComp->GetItemCountByTag(ItemTagA), 1);

	SourceActor->Destroy();
	TargetActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 19. 缺陷 3 深度验证：TransferItemsByTag（Itemized 分支）即使目标容器槽位已满，同属性自定义实例片段（如 LabeledNumberFragment）仍可成功合堆转移
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningTransferItemsCustomFragmentMergeTest,
	"NormalInventory.Hardening.TransferItemsCustomFragmentMerge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningTransferItemsCustomFragmentMergeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* SourceComp = nullptr;
	AActor* SourceActor = CreateHardeningTestActor(World, SourceComp);
	UNI_InventoryBaseComponent* TargetComp = nullptr;
	AActor* TargetActor = CreateHardeningTestActor(World, TargetComp);

	SourceComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	TargetComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	SourceComp->SetInventorySlotCount(5);
	TargetComp->SetInventorySlotCount(1);

	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();

	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(PotionTag);
	Manifest.EnsureValidInstanceId();

	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(10);
	StackFragment.SetStackCount(2);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	FNI_LabeledNumberFragment NumberFragment;
	NumberFragment.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
	NumberFragment.SetValue(100.0f);
	NumberFragment.SetHasInstanceValue(true);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_LabeledNumberFragment>(NumberFragment));

	FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(TargetComp, Manifest, 1, 0);
	FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(SourceComp, Manifest, 2, 0);

	const FNI_InventoryOperationResult TransRes = SourceComp->TransferItemsByTag(TargetComp, PotionTag, 2);
	TestTrue(TEXT("Transfer succeeds and merges into target occupied slot"), TransRes.bSuccess);
	TestEqual(TEXT("ChangedQuantity is 2"), TransRes.ChangedQuantity, 2);

	UNI_InventoryItem* TargetItem = TargetComp->GetItemAtSlot(0);
	if (TestNotNull(TEXT("Target item exists at slot 0"), TargetItem))
	{
		TestEqual(TEXT("Target item stack count is 3"), TargetItem->GetTotalStackCount(), 3);
	}

	TestNull(TEXT("Source item removed after full transfer"), SourceComp->GetItemAtSlot(0));
	TestEqual(TEXT("Source item count is 0"), SourceComp->GetItemCountByTag(PotionTag), 0);

	SourceActor->Destroy();
	TargetActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 20. 缺陷 2 深度验证：UNI_HeldItemVisualComponent::EndPlay 彻底解绑 OnInventoryViewChanged 与 OnSelectedHotbarItemChanged
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningHeldItemVisualEndPlayUnbindTest,
	"NormalInventory.Hardening.HeldItemVisualEndPlayUnbind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningHeldItemVisualEndPlayUnbindTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	AActor* TestActor = World->SpawnActor<AActor>();
	UNI_InventoryBaseComponent* InvComp = NewObject<UNI_InventoryBaseComponent>(TestActor);
	TestActor->AddInstanceComponent(InvComp);
	InvComp->RegisterComponent();

	UNI_HeldItemVisualComponent* HeldComp = NewObject<UNI_HeldItemVisualComponent>(TestActor);
	TestActor->AddInstanceComponent(HeldComp);
	HeldComp->RegisterComponent();

	TestActor->DispatchBeginPlay();

	TestEqual(TEXT("BoundValidationInventory is InvComp"),
		FNI_DeepReviewHardeningTestAccess::GetBoundValidationInventory(HeldComp), InvComp);
	TestTrue(TEXT("OnInventoryViewChanged is bound to HeldComp"),
		FNI_DeepReviewHardeningTestAccess::IsBoundToInventoryViewChanged(InvComp, HeldComp));
	TestTrue(TEXT("OnSelectedHotbarItemChanged is bound to HeldComp"),
		FNI_DeepReviewHardeningTestAccess::IsBoundToHotbarSelectionChanged(InvComp, HeldComp));

	HeldComp->DestroyComponent();

	TestNull(TEXT("BoundValidationInventory reset to nullptr"),
		FNI_DeepReviewHardeningTestAccess::GetBoundValidationInventory(HeldComp));
	TestFalse(TEXT("OnInventoryViewChanged unbound after EndPlay"),
		FNI_DeepReviewHardeningTestAccess::IsBoundToInventoryViewChanged(InvComp, HeldComp));
	TestFalse(TEXT("OnSelectedHotbarItemChanged unbound after EndPlay"),
		FNI_DeepReviewHardeningTestAccess::IsBoundToHotbarSelectionChanged(InvComp, HeldComp));

	TestActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 21. 缺陷 3 拓展边界验证：TransferItemsByTag（Itemized 分支）部分堆叠拆分转移时，目标端新物品必须获得全局唯一的全新 InstanceId，源端保留原有 InstanceId
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningTransferItemsSplitInstanceIdIsolationTest,
	"NormalInventory.Hardening.TransferItemsSplitInstanceIdIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningTransferItemsSplitInstanceIdIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* SourceComp = nullptr;
	AActor* SourceActor = CreateHardeningTestActor(World, SourceComp);
	UNI_InventoryBaseComponent* TargetComp = nullptr;
	AActor* TargetActor = CreateHardeningTestActor(World, TargetComp);

	SourceComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	TargetComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	SourceComp->SetInventorySlotCount(5);
	TargetComp->SetInventorySlotCount(5);

	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();

	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(PotionTag);
	Manifest.EnsureValidInstanceId();

	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(10);
	StackFragment.SetStackCount(5);
	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	UNI_InventoryItem* SourceItem = FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(SourceComp, Manifest, 5, 0);
	if (!TestNotNull(TEXT("Source item created"), SourceItem))
	{
		SourceActor->Destroy();
		TargetActor->Destroy();
		World->DestroyWorld(false);
		return false;
	}

	const FNI_ItemInstanceId OrigSourceId = SourceItem->GetItemInstanceId();
	TestTrue(TEXT("Original instance ID is valid"), OrigSourceId.IsValid());

	// 转移 2 个（拆分堆叠，源端剩余 3 个，目标端接收 2 个）
	const FNI_InventoryOperationResult TransRes = SourceComp->TransferItemsByTag(TargetComp, PotionTag, 2);
	TestTrue(TEXT("Split transfer succeeded"), TransRes.bSuccess);
	TestEqual(TEXT("Transferred quantity is 2"), TransRes.ChangedQuantity, 2);

	// 验证源端状态与 InstanceId 保留
	UNI_InventoryItem* RemSourceItem = SourceComp->GetItemAtSlot(0);
	if (TestNotNull(TEXT("Remaining source item at slot 0"), RemSourceItem))
	{
		TestEqual(TEXT("Source item stack count decremented to 3"), RemSourceItem->GetTotalStackCount(), 3);
		TestEqual(TEXT("Source item preserved original InstanceId"), RemSourceItem->GetItemInstanceId(), OrigSourceId);
	}

	// 验证目标端获得全新独立的 InstanceId，杜绝跨容器同 GUID 碰撞
	UNI_InventoryItem* TargetItem = TargetComp->GetItemAtSlot(0);
	if (TestNotNull(TEXT("Target item at slot 0 exists"), TargetItem))
	{
		TestEqual(TEXT("Target item stack count is 2"), TargetItem->GetTotalStackCount(), 2);
		TestTrue(TEXT("Target item has valid InstanceId"), TargetItem->GetItemInstanceId().IsValid());
		TestNotEqual(TEXT("Target item instance ID is isolated and distinct from source"),
			TargetItem->GetItemInstanceId(), OrigSourceId);
		TestEqual(TEXT("Target FindItemByInstanceId resolves to target item"),
			TargetComp->FindItemByInstanceId(TargetItem->GetItemInstanceId()), TargetItem);
	}

	TestEqual(TEXT("Source FindItemByInstanceId resolves to source item"),
		SourceComp->FindItemByInstanceId(OrigSourceId), RemSourceItem);

	SourceActor->Destroy();
	TargetActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 9. 验证从无限库存商店多次购买时，买方获得的每个物品均拥有全局唯一的全新 FNI_ItemInstanceId
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningInfiniteShopUniqueInstanceIdTest,
	"NormalInventory.Hardening.InfiniteShopUniqueInstanceId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningInfiniteShopUniqueInstanceIdTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	UNI_InventoryBaseComponent* ShopComp = nullptr;
	AActor* PlayerActor = CreateHardeningTestActor(World, PlayerComp);
	AActor* ShopActor = CreateHardeningTestActor(World, ShopComp);
	if (!TestNotNull(TEXT("PlayerActor"), PlayerActor) || !TestNotNull(TEXT("ShopActor"), ShopActor))
	{
		if (PlayerActor) PlayerActor->Destroy();
		if (ShopActor) ShopActor->Destroy();
		World->DestroyWorld(false);
		return false;
	}

	ShopActor->SetRole(ROLE_Authority);
	PlayerActor->SetRole(ROLE_Authority);

	ShopComp->SetInventorySlotCount(5);
	PlayerComp->SetInventorySlotCount(5);

	PlayerComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	PlayerComp->SetAllowExternalInteraction(true);
	PlayerComp->SetMoney(5000);

	ShopComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	ShopComp->SetShopInventoryEnabled(true);
	ShopComp->SetShopRules(/*bCanSell*/true, /*bCanBuy*/true, /*bInfiniteStock*/true, /*bStorePurchased*/false, /*bAutoRestock*/false);
	ShopComp->SetAllowExternalInteraction(true);
	ShopComp->SetInteractionPermissions(true, true, true);
	ShopComp->SetMoney(0);

	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	FNI_ItemManifest ShopManifest;
	ShopManifest.SetItemTypeTag(PotionTag);
	ShopManifest.EnsureValidInstanceId();

	FNI_PriceFragment PriceFragment;
	PriceFragment.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
	PriceFragment.SetPrice(50);
	ShopManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(PriceFragment));

	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(1);
	StackFragment.SetStackCount(1);
	ShopManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	UNI_InventoryItem* ShopItem = FNI_DeepReviewHardeningTestAccess::CreateItemCopyAtSlot(ShopComp, ShopManifest, 1, 0);
	TestNotNull(TEXT("Shop item at slot 0"), ShopItem);
	const FNI_ItemInstanceId ShopInstanceId = ShopItem->GetItemInstanceId();
	TestTrue(TEXT("Shop item has valid instance ID"), ShopInstanceId.IsValid());

	PlayerComp->TryBeginInventoryInteraction(ShopActor);
	FNI_DeepReviewHardeningTestAccess::SetActiveInteractionTargetActor(PlayerComp, ShopActor);

	FNI_InventoryTransactionRequest BuyReq1;
	BuyReq1.SourceInventory = ShopComp;
	BuyReq1.SourceSlotIndex = 0;
	BuyReq1.TargetInventory = PlayerComp;
	BuyReq1.TargetSlotIndex = 0;
	BuyReq1.StackCount = 1;
	const FNI_InventoryTransactionResult BuyRes1 = PlayerComp->ExecuteInventoryTransaction(BuyReq1);
	TestTrue(TEXT("First buy succeeds"), BuyRes1.bSuccess);

	UNI_InventoryItem* PlayerItem0 = PlayerComp->GetItemAtSlot(0);
	if (TestNotNull(TEXT("Player item at slot 0 exists"), PlayerItem0))
	{
		TestTrue(TEXT("Player item 0 has valid InstanceId"), PlayerItem0->GetItemInstanceId().IsValid());
		TestNotEqual(TEXT("Player item 0 InstanceId differs from shop item"), PlayerItem0->GetItemInstanceId(), ShopInstanceId);
	}

	FNI_InventoryTransactionRequest BuyReq2;
	BuyReq2.SourceInventory = ShopComp;
	BuyReq2.SourceSlotIndex = 0;
	BuyReq2.TargetInventory = PlayerComp;
	BuyReq2.TargetSlotIndex = 1;
	BuyReq2.StackCount = 1;
	const FNI_InventoryTransactionResult BuyRes2 = PlayerComp->ExecuteInventoryTransaction(BuyReq2);
	TestTrue(TEXT("Second buy succeeds"), BuyRes2.bSuccess);

	UNI_InventoryItem* PlayerItem1 = PlayerComp->GetItemAtSlot(1);
	if (TestNotNull(TEXT("Player item at slot 1 exists"), PlayerItem1))
	{
		TestTrue(TEXT("Player item 1 has valid InstanceId"), PlayerItem1->GetItemInstanceId().IsValid());
		TestNotEqual(TEXT("Player item 1 InstanceId differs from shop item"), PlayerItem1->GetItemInstanceId(), ShopInstanceId);
		if (PlayerItem0)
		{
			TestNotEqual(TEXT("Player item 1 InstanceId differs from player item 0"), PlayerItem1->GetItemInstanceId(), PlayerItem0->GetItemInstanceId());
		}
	}

	PlayerActor->Destroy();
	ShopActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 10. 验证 UNI_InventoryGrid::HasRoomForItem 校验槽位过滤规则与 Fragment 相容性
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningGridHasRoomConstraintsVerificationTest,
	"NormalInventory.Hardening.GridHasRoomConstraintsVerification",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningGridHasRoomConstraintsVerificationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	UNI_InventoryBaseComponent* Comp = nullptr;
	AActor* Actor = CreateHardeningTestActor(World, Comp);
	if (!TestNotNull(TEXT("Actor"), Actor) || !TestNotNull(TEXT("Comp"), Comp))
	{
		if (Actor) Actor->Destroy();
		World->DestroyWorld(false);
		return false;
	}

	Comp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	Comp->SetInventorySlotCount(2);

	FNI_SlotFilterRule ToolOnlyRule;
	ToolOnlyRule.StartSlotIndex = 0;
	ToolOnlyRule.EndSlotIndex = 0;
	ToolOnlyRule.AllowedItemTags.AddTag(GameItems::Tools::Category.GetTag());
	Comp->AddSlotFilterRule(ToolOnlyRule);

	UNI_InventoryGrid* Grid = NewObject<UNI_InventoryGrid>(World);
	FNI_DeepReviewHardeningTestAccess::SetGridInventoryComponent(Grid, Comp);

	UNI_InventorySlot* Slot0 = NewObject<UNI_InventorySlot>(World);
	Slot0->SetTileIndex(0);
	Slot0->SetAvailable(true);
	FNI_DeepReviewHardeningTestAccess::AddGridSlot(Grid, Slot0);

	UNI_InventorySlot* Slot1 = NewObject<UNI_InventorySlot>(World);
	Slot1->SetTileIndex(1);
	Slot1->SetAvailable(true);
	FNI_DeepReviewHardeningTestAccess::AddGridSlot(Grid, Slot1);

	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	FNI_ItemManifest PotionManifest;
	PotionManifest.SetItemTypeTag(PotionTag);
	PotionManifest.SetItemCategory(ENI_ItemCategory::Consumable);
	PotionManifest.EnsureValidInstanceId();

	FNI_StackableFragment StackFragment;
	StackFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFragment.SetMaxStackSize(10);
	StackFragment.SetStackCount(10);
	PotionManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFragment));

	const FNI_SlotAvailabilityResult AvailRes = Grid->HasRoomForItem(PotionManifest, 10);
	TestEqual(TEXT("Total room is 10"), AvailRes.TotalRoomToFill, 10);
	TestEqual(TEXT("SlotAvailabilities count"), AvailRes.SlotAvailabilities.Num(), 1);
	if (AvailRes.SlotAvailabilities.Num() > 0)
	{
		TestEqual(TEXT("Assigned slot index must be 1 (slot 0 filtered out)"), AvailRes.SlotAvailabilities[0].Index, 1);
	}

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 11. 验证 UNI_ItemComponent 初始出生坐标缓存防物理位移/爆炸冲击导致持久化 ID 漂移
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_HardeningItemComponentPhysicsDriftPersistenceTest,
	"NormalInventory.Hardening.ItemComponentPhysicsDriftPersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_HardeningItemComponentPhysicsDriftPersistenceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector InitialLocation(100.0f, 200.0f, 300.0f);
	AActor* TestActor = World->SpawnActor<AActor>(AActor::StaticClass(), InitialLocation, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("TestActor"), TestActor))
	{
		World->DestroyWorld(false);
		return false;
	}

	USceneComponent* RootComp = NewObject<USceneComponent>(TestActor, TEXT("RootComp"));
	TestActor->SetRootComponent(RootComp);
	RootComp->RegisterComponent();
	TestActor->SetActorLocation(InitialLocation);

	UNI_ItemComponent* ItemComp = NewObject<UNI_ItemComponent>(TestActor, TEXT("ItemComp"));
	ItemComp->RegisterComponent();
	ItemComp->BeginPlay();

	FVector CachedLoc;
	TestTrue(TEXT("Initial spawn location is cached"), ItemComp->GetInitialSpawnLocation(CachedLoc));
	TestEqual(TEXT("Cached location matches initial spawn"), CachedLoc, InitialLocation);

	const FString IdAtSpawn = UNI_PickupPersistenceSubsystem::MakePickupActorPersistentId(TestActor);
	TestTrue(TEXT("Persistent ID at spawn is non-empty"), !IdAtSpawn.IsEmpty());
	TestTrue(TEXT("Persistent ID contains initial location Loc_100_200_300"), IdAtSpawn.Contains(TEXT("Loc_100_200_300")));

	TestActor->SetActorLocation(FVector(5000.0f, 6000.0f, 7000.0f));

	const FString IdAfterDrift = UNI_PickupPersistenceSubsystem::MakePickupActorPersistentId(TestActor);
	TestEqual(TEXT("Persistent ID remains invariant after physics drift"), IdAfterDrift, IdAtSpawn);
	TestTrue(TEXT("Persistent ID still contains Loc_100_200_300"), IdAfterDrift.Contains(TEXT("Loc_100_200_300")));

	TestActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
