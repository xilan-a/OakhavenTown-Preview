// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/NI_InventoryBaseComponent.h"
#include "Types/NI_ItemInstanceId.h"
#include "Types/NI_ItemManifest.h"
#include "Data/NI_InventoryItem.h"
#include "Types/NI_ItemFragment.h"
#include "Data/NI_ItemDefinition.h"
#include "SaveGame/NI_InventorySaveData.h"
#include "Types/NI_GameplayTags.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

// 1. 基础实例 ID 生成与序列化测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemInstanceIdBasicTest,
	"NormalInventory.Instance.IdBasic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ItemInstanceIdBasicTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FNI_ItemInstanceId DefaultId;
	TestFalse(TEXT("Default constructed ID should be invalid"), DefaultId.IsValid());

	FNI_ItemInstanceId IdA = FNI_ItemInstanceId::GenerateNew();
	FNI_ItemInstanceId IdB = FNI_ItemInstanceId::GenerateNew();

	TestTrue(TEXT("Generated ID A should be valid"), IdA.IsValid());
	TestTrue(TEXT("Generated ID B should be valid"), IdB.IsValid());
	TestTrue(TEXT("Distinct generated IDs should not equal"), IdA != IdB);

	const FString StrA = IdA.ToString();
	FNI_ItemInstanceId RestoredA = FNI_ItemInstanceId::FromString(StrA);
	TestTrue(TEXT("Restored ID from string should match original"), RestoredA == IdA);

	IdA.Invalidate();
	TestFalse(TEXT("Invalidated ID should not be valid"), IdA.IsValid());

	return true;
}

// 2. 堆叠相容性与状态哈希测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemStackCompatibilityTest,
	"NormalInventory.Instance.StackCompatibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ItemStackCompatibilityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag SwordTag = GameItems::Tools::WateringCan.GetTag();

	// 基础无状态 Manifest
	FNI_ItemManifest ManifestA;
	ManifestA.SetItemTypeTag(SwordTag);
	ManifestA.EnsureValidInstanceId();

	FNI_ItemManifest ManifestB;
	ManifestB.SetItemTypeTag(SwordTag);
	ManifestB.EnsureValidInstanceId();

	TestTrue(TEXT("Manifests with same tag and no mutable state should be stack compatible"),
		ManifestA.IsStackCompatibleWith(ManifestB));

	FNI_StackCompatibilityKey KeyA = ManifestA.BuildStackCompatibilityKey();
	FNI_StackCompatibilityKey KeyB = ManifestB.BuildStackCompatibilityKey();
	TestTrue(TEXT("Compatibility keys should match for identical definitions"), KeyA == KeyB);

	// 添加相同耐久度片段
	FNI_DurabilityFragment DurA;
	DurA.SetMaxDurability(100.f);
	DurA.SetCurrentDurability(100.f);
	ManifestA.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(DurA));

	FNI_DurabilityFragment DurB;
	DurB.SetMaxDurability(100.f);
	DurB.SetCurrentDurability(100.f);
	ManifestB.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(DurB));

	TestTrue(TEXT("Manifests with identical durability should be stack compatible"),
		ManifestA.IsStackCompatibleWith(ManifestB));

	// 修改 B 的当前耐久度（受损装备）
	FNI_DurabilityFragment* MutableDurB = ManifestB.GetMutableFragment<FNI_DurabilityFragment>();
	TestNotNull(TEXT("MutableDurB should be accessible"), MutableDurB);
	if (MutableDurB)
	{
		MutableDurB->SetCurrentDurability(50.f);
	}

	TestFalse(TEXT("Manifests with different durability must NOT be stack compatible"),
		ManifestA.IsStackCompatibleWith(ManifestB));

	FNI_StackCompatibilityKey KeyDamagedB = ManifestB.BuildStackCompatibilityKey();
	TestFalse(TEXT("Compatibility key of damaged item should not equal pristine item"),
		KeyA == KeyDamagedB);

	return true;
}

// 3. 背包拆堆生成独立 InstanceId 与寻址测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemInstanceInventoryLookupTest,
	"NormalInventory.Instance.InventoryLookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ItemInstanceInventoryLookupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("NIInstanceTestWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_InventoryBaseComponent* InvComp = NewObject<UNI_InventoryBaseComponent>(World);
	TestNotNull(TEXT("InventoryComponent"), InvComp);
	if (!InvComp)
	{
		GameInstance->Shutdown();
		return false;
	}

	InvComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	InvComp->SetInventorySlotCount(10);

	const FGameplayTag PotionTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	FNI_ItemManifest PotionManifest;
	PotionManifest.SetItemTypeTag(PotionTag);
	PotionManifest.EnsureValidInstanceId();

	FNI_StackableFragment StackFrag;
	StackFrag.SetMaxStackSize(10);
	StackFrag.SetStackCount(10);
	PotionManifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

	// 在 Slot 0 放入该物品
	UNI_InventoryItem* Item0 = InvComp->CreateItemCopyAtSlot(PotionManifest, 10, 0);
	TestNotNull(TEXT("Item0 created"), Item0);
	if (!Item0)
	{
		GameInstance->Shutdown();
		return false;
	}

	const FNI_ItemInstanceId Id0 = Item0->GetItemInstanceId();
	TestTrue(TEXT("Item0 should have valid instance ID"), Id0.IsValid());

	// 通过 ID 寻址
	UNI_InventoryItem* FoundItem = InvComp->FindItemByInstanceId(Id0);
	TestEqual(TEXT("FindItemByInstanceId should return Item0"), FoundItem, Item0);
	TestEqual(TEXT("FindSlotByInstanceId should return Slot 0"), InvComp->FindSlotByInstanceId(Id0), 0);

	// 在 Slot 1 放入副本（模拟拆堆创建新槽位）
	UNI_InventoryItem* Item1 = InvComp->CreateItemCopyAtSlot(Item0->GetItemManifest(), 5, 1);
	TestNotNull(TEXT("Item1 created"), Item1);
	if (Item1)
	{
		const FNI_ItemInstanceId Id1 = Item1->GetItemInstanceId();
		TestTrue(TEXT("Item1 should have valid instance ID"), Id1.IsValid());
		TestTrue(TEXT("Split copy must have a distinct instance ID from original"), Id0 != Id1);
		TestEqual(TEXT("FindSlotByInstanceId for Id1 should return 1"), InvComp->FindSlotByInstanceId(Id1), 1);
	}

	GameInstance->Shutdown();
	return true;
}

// 4. 存档恢复时 InstanceId 的保留与平滑迁移测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemInstanceSaveMigrationTest,
	"NormalInventory.Instance.SaveMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ItemInstanceSaveMigrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("NISaveMigrationWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_InventoryBaseComponent* InvComp = NewObject<UNI_InventoryBaseComponent>(World);
	TestNotNull(TEXT("InvComp"), InvComp);
	if (!InvComp)
	{
		GameInstance->Shutdown();
		return false;
	}

	InvComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	InvComp->SetInventorySlotCount(5);

	// 模拟已存在 InstanceId 的存档项
	const FNI_ItemInstanceId ExistingId = FNI_ItemInstanceId::GenerateNew();
	FNI_InventoryItemSaveData NewStyleSavedItem;
	NewStyleSavedItem.SlotIndex = 0;
	NewStyleSavedItem.StackCount = 1;
	NewStyleSavedItem.ItemTag = GameItems::Materials::Seed.GetTag();
	NewStyleSavedItem.ItemManifest.SetItemTypeTag(NewStyleSavedItem.ItemTag);
	NewStyleSavedItem.ItemManifest.SetInstanceId(ExistingId);

	// 模拟旧版本无 InstanceId 的存档项
	FNI_InventoryItemSaveData OldStyleSavedItem;
	OldStyleSavedItem.SlotIndex = 1;
	OldStyleSavedItem.StackCount = 1;
	OldStyleSavedItem.ItemTag = GameItems::Craftables::FireFernFruit.GetTag();
	OldStyleSavedItem.ItemManifest.SetItemTypeTag(OldStyleSavedItem.ItemTag);
	// 保持 InstanceId 为默认空值

	FNI_InventorySaveData SaveData;
	SaveData.InventoryId = FName("TestSaveInventory");
	SaveData.bUsesExplicitInventoryId = true;
	SaveData.StorageMode = ENI_InventoryStorageMode::Itemized;
	SaveData.InventorySlotCount = 5;
	SaveData.Items.Add(NewStyleSavedItem);
	SaveData.Items.Add(OldStyleSavedItem);

	const bool bApplied = InvComp->ApplyInventorySaveData(SaveData);
	TestTrue(TEXT("ApplyInventorySaveData should succeed"), bApplied);

	UNI_InventoryItem* RestoredItem0 = InvComp->GetItemAtSlot(0);
	TestNotNull(TEXT("RestoredItem0 should exist"), RestoredItem0);
	if (RestoredItem0)
	{
		TestEqual(TEXT("RestoredItem0 should strictly preserve original InstanceId"),
			RestoredItem0->GetItemInstanceId(), ExistingId);
	}

	UNI_InventoryItem* RestoredItem1 = InvComp->GetItemAtSlot(1);
	TestNotNull(TEXT("RestoredItem1 should exist"), RestoredItem1);
	if (RestoredItem1)
	{
		TestTrue(TEXT("RestoredItem1 from legacy save should be auto-assigned a valid InstanceId"),
			RestoredItem1->GetItemInstanceId().IsValid());
		TestTrue(TEXT("Auto-assigned InstanceId should not collide with ExistingId"),
			RestoredItem1->GetItemInstanceId() != ExistingId);
	}

	GameInstance->Shutdown();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
