// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_ItemComponent.h"
#include "SaveGame/NI_InventorySaveData.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_ItemManifest.h"
#include "Data/NI_InventoryItem.h"
#include "Types/NI_ItemFragment.h"
#include "SaveGame/NI_SaveGame.h"
#include "Subsystems/NI_PickupPersistenceSubsystem.h"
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

// 1. 无法识别的损坏物品优雅降级进入 LostAndFound 测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_SaveRestoreLostAndFoundTest,
	"NormalInventory.Save.LostAndFoundRestoration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_SaveRestoreLostAndFoundTest::RunTest(const FString& Parameters)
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

	FNI_InventorySaveData SaveData;
	SaveData.InventoryId = Comp->GetResolvedInventoryPersistentId();
	SaveData.InventorySlotCount = 10;
	SaveData.ServerRevision = 3;

	// 条目 1：有效物品（种子）
	FNI_InventoryItemSaveData ValidItem;
	ValidItem.SlotIndex = 0;
	ValidItem.StackCount = 2;
	ValidItem.ItemTag = GameItems::Materials::Seed.GetTag();
	ValidItem.ItemManifest.SetItemTypeTag(ValidItem.ItemTag);
	ValidItem.ItemManifest.EnsureValidInstanceId();
	SaveData.Items.Add(ValidItem);

	// 条目 2：未知/下架资产（保留有效 Tag 但使用不存在的定义且 Manifest 为空）
	FNI_InventoryItemSaveData CorruptedItem;
	CorruptedItem.SlotIndex = 1;
	CorruptedItem.StackCount = 1;
	CorruptedItem.ItemTag = GameItems::Materials::Seed.GetTag();
	CorruptedItem.ItemDefinition = TSoftObjectPtr<UNI_ItemDefinition>(FSoftObjectPath(TEXT("/Game/Items/DA_NonExistentItem.DA_NonExistentItem")));
	CorruptedItem.ItemManifest = FNI_ItemManifest();
	SaveData.Items.Add(CorruptedItem);

	UNI_SaveGame* SaveGame = NewObject<UNI_SaveGame>();
	SaveGame->Inventories.Add(SaveData);

	FNI_SaveRestoreReport Report;
	const bool bApplied = SaveGame->ApplyToInventoryWithReport(Comp, Report);

	// 验证有效物品正常入库
	TestNotNull(TEXT("Valid item must be restored at slot 0"), Comp->GetItemAtSlot(0));

	// 验证损坏物品未破坏槽位 1，而是被安全移入 LostAndFoundItems
	TestNull(TEXT("Slot 1 should be empty"), Comp->GetItemAtSlot(1));
	const TArray<FNI_LostAndFoundEntry>& LostList = Comp->GetLostAndFoundItems();
	TestEqual(TEXT("LostAndFound should have captured 1 missing item"), LostList.Num(), 1);
	if (LostList.Num() > 0)
	{
		TestEqual(TEXT("Lost item saved slot should match"), LostList[0].SavedSlotIndex, 1);
	}

	// 验证修复后的 Report 准确性：虽然由于损坏物品导致整体返回 false，但 ItemsSuccessfullyRestored 准确为 1（非 0）
	TestFalse(TEXT("Apply should return false when items failed/lost"), bApplied);
	TestEqual(TEXT("Report TotalItemsRequested should be 2"), Report.TotalItemsRequested, 2);
	TestEqual(TEXT("Report ItemsSuccessfullyRestored must accurately be 1"), Report.ItemsSuccessfullyRestored, 1);
	TestEqual(TEXT("Report LostAndFoundEntriesAdded must be 1"), Report.LostAndFoundEntriesAdded, 1);

	Actor->Destroy();
	World->DestroyWorld(false);
	return true;
}

// 3. 设计时稳定 PersistentPickupId 场景抑制测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_PersistentPickupIdSuppressionTest,
	"NormalInventory.Save.PersistentPickupIdSuppression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_PersistentPickupIdSuppressionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	AActor* PickupActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!PickupActor)
	{
		World->DestroyWorld(false);
		return false;
	}

	UNI_ItemComponent* ItemComp = NewObject<UNI_ItemComponent>(PickupActor, TEXT("TestItemComp"));
	ItemComp->RegisterComponent();
	const FName StableId = FName("Pickup_TutorialSword_01");
	ItemComp->SetPersistentPickupId(StableId);
	ItemComp->SetPersistDynamicPickup(true);

	const FString GeneratedId = UNI_PickupPersistenceSubsystem::MakePickupActorPersistentId(PickupActor);
	TestTrue(TEXT("Generated persistent ID must contain configured StableId"),
		GeneratedId.Contains(StableId.ToString()));

	UNI_PickupPersistenceSubsystem* Subsystem = World->GetSubsystem<UNI_PickupPersistenceSubsystem>();
	TestNotNull(TEXT("Pickup persistence subsystem must exist"), Subsystem);
	if (Subsystem)
	{
		TestFalse(TEXT("Initially actor should not be marked picked up"),
			Subsystem->IsActorRecordedPickedUp(PickupActor));

		Subsystem->RecordPickedUpActor(PickupActor);

		TestTrue(TEXT("Actor must be recorded as picked up via its stable ID"),
			Subsystem->IsActorRecordedPickedUp(PickupActor));
	}

	PickupActor->Destroy();
	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
