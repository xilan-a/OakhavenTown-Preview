// Copyright @Xilan

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_ItemComponent.h"
#include "Types/NI_GameplayTags.h"
#include "Data/NI_InventoryItem.h"
#include "Data/NI_ItemDefinition.h"
#include "Types/NI_ItemFragment.h"
#include "Misc/AutomationTest.h"
#include "SaveGame/NI_SaveGame.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Actor.h"

namespace
{
UNI_InventoryBaseComponent* NewLightweightInventory()
{
	UNI_InventoryBaseComponent* Inventory =
		NewObject<UNI_InventoryBaseComponent>();
	Inventory->SetStorageMode(ENI_InventoryStorageMode::Lightweight);
	return Inventory;
}

UNI_InventoryBaseComponent* NewItemizedInventory()
{
	UNI_InventoryBaseComponent* Inventory =
		NewObject<UNI_InventoryBaseComponent>();
	Inventory->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	return Inventory;
}

/** 创建一个"挂在 Actor 上"的 Itemized 库存，让 ResolveInteractionActor / GetOwner 有真实返回值。 */
UNI_InventoryBaseComponent* NewItemizedInventoryWithOwner(AActor*& OutOwner)
{
	OutOwner = NewObject<AActor>();
	UNI_InventoryBaseComponent* Inventory =
		NewObject<UNI_InventoryBaseComponent>(OutOwner);
	Inventory->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	return Inventory;
}

UNI_ItemComponent* NewItemComponent(FGameplayTag ItemTag)
{
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(ItemTag);

	UNI_ItemComponent* ItemComponent = NewObject<UNI_ItemComponent>();
	ItemComponent->InitItemManifest(MoveTemp(Manifest));
	return ItemComponent;
}

UNI_ItemComponent* NewStackableItemComponent(FGameplayTag ItemTag,
	int32 StackCount, int32 MaxStackSize)
{
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(ItemTag);

	FNI_StackableFragment Stackable;
	Stackable.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	Stackable.SetMaxStackSize(FMath::Max(1, MaxStackSize));
	Stackable.SetStackCount(FMath::Clamp(StackCount, 1,
		Stackable.GetMaxStackSize()));
	Manifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(
			Stackable));

	UNI_ItemComponent* ItemComponent = NewObject<UNI_ItemComponent>();
	ItemComponent->InitItemManifest(MoveTemp(Manifest));
	return ItemComponent;
}

template <typename TActor>
TActor* SpawnBoxActor(UWorld* World, const FVector& Location,
	const FVector& Extent)
{
	if (!IsValid(World))
	{
		return nullptr;
	}

	TActor* Actor = World->SpawnActor<TActor>();
	if (!IsValid(Actor))
	{
		return nullptr;
	}

	UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
	Actor->SetRootComponent(Box);
	Actor->AddInstanceComponent(Box);
	Box->SetBoxExtent(Extent);
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Box->RegisterComponent();
	Actor->SetActorLocation(Location);
	return Actor;
}

void AddSingleItem(UNI_InventoryBaseComponent* Inventory, FGameplayTag ItemTag)
{
	Inventory->TryAddItem(NewItemComponent(ItemTag));
}
}

/**
 * 测试辅助：NI_审查 Issue 3 之后 CanAccessInventoryForInteraction 只在调用方确实持有
 * 目标库存的交互锁时才允许访问。在没有真实 Actor 的单元测试里手动建立这组状态：
 *   - 两侧都打开 bAllowExternalInteraction / bAllowActorInteraction。
 *   - 调用方的 ActiveInteractionTargetActor / CachedInteractionTargetInventory 指向 Target.Owner。
 *   - Target 的 ActiveInteractorActor 被设置为 Caller.Owner。
 * 该类放在 file scope（非匿名命名空间）以匹配 UNI_InventoryBaseComponent 头文件里声明的 friend。
 */
class FNI_InventoryTestAccess
{
public:
	static void EstablishInteraction(UNI_InventoryBaseComponent* Caller,
		AActor* CallerOwner,
		UNI_InventoryBaseComponent* Target,
		AActor* TargetOwner)
	{
		if (!IsValid(Caller) || !IsValid(Target) || !IsValid(CallerOwner) ||
			!IsValid(TargetOwner))
		{
			return;
		}
		Caller->bAllowExternalInteraction = true;
		Target->bAllowExternalInteraction = true;
		Target->bAllowPlayerInteraction = true;
		Target->bAllowNpcInteraction = true;
		Target->bAllowActorInteraction = true;
		// 该 helper 服务于无 UWorld 的纯逻辑测试；空间验证由独立的真实 World
		// 测试覆盖，避免这些交易测试因没有碰撞世界而得到无关失败。
		Target->MaxInteractionDistance = 0.0f;
		Target->bRequireInteractionLineOfSight = false;

		Caller->ActiveInteractionTargetActor = TargetOwner;
		Caller->CachedInteractionTargetInventory = Target;
		Target->ActiveInteractorActor = CallerOwner;
	}

	static void ConfigureSpatialValidation(
		UNI_InventoryBaseComponent* Inventory, float MaxDistance,
		bool bRequireLineOfSight,
		ECollisionChannel TraceChannel = ECC_Visibility)
	{
		if (!IsValid(Inventory))
		{
			return;
		}

		Inventory->MaxInteractionDistance = FMath::Max(0.0f, MaxDistance);
		Inventory->bRequireInteractionLineOfSight = bRequireLineOfSight;
		Inventory->InteractionLineOfSightTraceChannel = TraceChannel;
	}

	/** 给 mock UNI_ItemDefinition 注入 ItemTag / BuyPrice / SellPrice。 */
	static void ApplyDefinitionFields(UNI_ItemDefinition* Def,
		const FGameplayTag& Tag, int32 BuyPrice, int32 SellPrice)
	{
		if (!IsValid(Def))
		{
			return;
		}
		Def->ItemTag = Tag;
		Def->BuyPrice = BuyPrice;
		Def->SellPrice = SellPrice;
		// MaxStackSize 保持默认 1 即可，测试用例都按 1 个堆叠操作。
	}

	static void ApplyDefinitionPresentationFields(
		UNI_ItemDefinition* Def,
		int32 MaxStackSize,
		UTexture2D* Icon)
	{
		if (!IsValid(Def))
		{
			return;
		}

		Def->MaxStackSize = MaxStackSize;
		Def->Icon = Icon;
	}

	static void SetSlotLimits(UNI_InventoryBaseComponent* Inventory, int32 Min, int32 Max)
	{
		if (IsValid(Inventory))
		{
			Inventory->MinSlotCount = Min;
			Inventory->MaxSlotCount = Max;
		}
	}
};

/**
 * 构造一个带 Mock UNI_ItemDefinition 的 ItemComponent。
 * Shop 测试里走 IsItemNonSellable / ResolveTransactionUnitPrice 的 Manifest 回退路径，
 * 不需要注册到 Registry（自动化测试里一般没有 GameInstance）。
 */
static UNI_ItemComponent* NewItemComponentWithPricedDefinition(
	FGameplayTag ItemTag, int32 BuyPrice, int32 SellPrice)
{
	UNI_ItemDefinition* MockDef = NewObject<UNI_ItemDefinition>();
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(ItemTag);
	Manifest.SetItemDefinition(MockDef);

	UNI_ItemComponent* ItemComponent = NewObject<UNI_ItemComponent>();
	ItemComponent->InitItemManifest(MoveTemp(Manifest));
	FNI_InventoryTestAccess::ApplyDefinitionFields(MockDef, ItemTag, BuyPrice,
		SellPrice);
	return ItemComponent;
}

/** 把带定价的 Mock ItemDefinition 的物品塞进库存。 */
static void AddPricedItem(UNI_InventoryBaseComponent* Inventory,
	FGameplayTag ItemTag, int32 BuyPrice, int32 SellPrice)
{
	Inventory->TryAddItem(
		NewItemComponentWithPricedDefinition(ItemTag, BuyPrice, SellPrice));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_LightweightInventoryTagOpsTest,
	"NormalInventory.Inventory.LightweightTagOperations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_LightweightInventoryTagOpsTest::RunTest(const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	UNI_InventoryBaseComponent* Inventory = NewLightweightInventory();

	const FNI_InventoryOperationResult AddResult =
		Inventory->TryAddItemByTag(ItemTag, 5);
	TestTrue(TEXT("Adding lightweight items succeeds"), AddResult.bSuccess);
	TestEqual(TEXT("Exact count after add"),
		Inventory->GetItemCountByTag(ItemTag), 5);
	TestTrue(TEXT("HasItemByTag respects quantity"),
		Inventory->HasItemByTag(ItemTag, 3));

	const FNI_InventoryOperationResult RemoveResult =
		Inventory->TryRemoveItemByTag(ItemTag, 2);
	TestTrue(TEXT("Removing available items succeeds"), RemoveResult.bSuccess);
	TestEqual(TEXT("Exact count after remove"),
		Inventory->GetItemCountByTag(ItemTag), 3);

	const FNI_InventoryOperationResult TooManyResult =
		Inventory->TryRemoveItemByTag(ItemTag, 10);
	TestFalse(TEXT("Removing unavailable items fails"), TooManyResult.bSuccess);
	TestEqual(TEXT("Failed remove leaves count unchanged"),
		Inventory->GetItemCountByTag(ItemTag), 3);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_LightweightInventoryTagMatchTest,
	"NormalInventory.Inventory.TagMatchModes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_LightweightInventoryTagMatchTest::RunTest(const FString& Parameters)
{
	const FGameplayTag ChildTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	const FGameplayTag ParentTag =
		GameItems::Consumables::Potions::Red::Small.GetTag().RequestDirectParent();
	TestTrue(TEXT("Test tags are registered"),
		ChildTag.IsValid() && ParentTag.IsValid());
	if (!ChildTag.IsValid() || !ParentTag.IsValid())
	{
		return true;
	}

	UNI_InventoryBaseComponent* Inventory = NewLightweightInventory();
	Inventory->TryAddItemByTag(ChildTag, 4);

	TestEqual(TEXT("Exact parent query excludes child"),
		Inventory->GetItemCountByTag(ParentTag, ENI_InventoryTagMatch::Exact),
		0);
	TestEqual(TEXT("IncludeChildren parent query includes child"),
		Inventory->GetItemCountByTag(ParentTag,
			ENI_InventoryTagMatch::IncludeChildren),
		4);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_LightweightInventoryTransferTest,
	"NormalInventory.Inventory.LightweightTransfer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_LightweightInventoryTransferTest::RunTest(const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Blue::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	UNI_InventoryBaseComponent* Source = NewLightweightInventory();
	UNI_InventoryBaseComponent* Target = NewLightweightInventory();
	Source->TryAddItemByTag(ItemTag, 5);

	const FNI_InventoryOperationResult TransferResult =
		Source->TransferItemsByTag(Target, ItemTag, 3);
	TestTrue(TEXT("Transfer succeeds"), TransferResult.bSuccess);
	TestEqual(TEXT("Source count after transfer"),
		Source->GetItemCountByTag(ItemTag), 2);
	TestEqual(TEXT("Target count after transfer"),
		Target->GetItemCountByTag(ItemTag), 3);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemizedInventoryMissingDefinitionTest,
	"NormalInventory.Inventory.ItemizedMissingDefinition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemizedInventoryMissingDefinitionTest::RunTest(
	const FString& Parameters)
{
	const FGameplayTag NonInventoryTag =
		NI::Equipment::Failure::SlotMismatch.GetTag();
	TestTrue(TEXT("Non-inventory test tag is registered"),
		NonInventoryTag.IsValid());
	if (!NonInventoryTag.IsValid())
	{
		return true;
	}

	UNI_InventoryBaseComponent* Inventory =
		NewObject<UNI_InventoryBaseComponent>();
	Inventory->SetStorageMode(ENI_InventoryStorageMode::Itemized);

	const FNI_InventoryOperationResult Result =
		Inventory->TryAddItemByTag(NonInventoryTag, 1);
	TestFalse(TEXT("Adding without definition fails"), Result.bSuccess);
	TestEqual(TEXT("Failure reason is missing definition"),
		static_cast<uint8>(Result.FailureReason),
		static_cast<uint8>(ENI_InventoryOperationFailureReason::DefinitionMissing));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_InventorySaveGameRoundTripTest,
	"NormalInventory.Inventory.Persistence.SaveGameRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_InventorySaveGameRoundTripTest::RunTest(const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	UNI_InventoryBaseComponent* Source = NewItemizedInventory();
	Source->SetPersistentInventoryId(FName(TEXT("TestChest_A")));
	TestTrue(TEXT("Dynamic source slot count is accepted"),
		Source->SetInventorySlotCount(12));
	AddSingleItem(Source, ItemTag);

	UNI_InventoryItem* SourceItem = Source->GetItemAtSlot(0);
	TestNotNull(TEXT("Source item exists before save"), SourceItem);
	if (!IsValid(SourceItem))
	{
		return true;
	}

	SourceItem->SetSlotIndex(4);
	SourceItem->SetTotalStackCount(6);

	UNI_SaveGame* SaveGame = NewObject<UNI_SaveGame>();
	TestTrue(TEXT("SaveGame captures source inventory"),
		SaveGame->CaptureInventory(Source));

	FNI_InventorySaveData SavedInventory;
	TestTrue(TEXT("Saved inventory is addressable by persistent id"),
		SaveGame->FindInventoryData(FName(TEXT("TestChest_A")),
			SavedInventory));
	TestEqual(TEXT("Saved dynamic slot count"), SavedInventory.InventorySlotCount,
		12);
	TestEqual(TEXT("One item is saved"), SavedInventory.Items.Num(), 1);
	if (SavedInventory.Items.Num() != 1)
	{
		return true;
	}

	TestEqual(TEXT("Saved item slot index"), SavedInventory.Items[0].SlotIndex,
		4);
	TestEqual(TEXT("Saved item stack count"), SavedInventory.Items[0].StackCount,
		6);

	UNI_InventoryBaseComponent* Target = NewItemizedInventory();
	Target->SetPersistentInventoryId(FName(TEXT("TestChest_A")));
	TestTrue(TEXT("SaveGame applies to target inventory"),
		SaveGame->ApplyToInventory(Target));

	TestEqual(TEXT("Restored dynamic slot count"),
		Target->GetInventorySlotCount(), 12);
	UNI_InventoryItem* RestoredItem = Target->GetItemAtSlot(4);
	TestNotNull(TEXT("Restored item is in saved slot"), RestoredItem);
	if (IsValid(RestoredItem))
	{
		TestEqual(TEXT("Restored item tag"), RestoredItem->GetItemTypeTag(),
			ItemTag);
		TestEqual(TEXT("Restored stack count"),
			RestoredItem->GetTotalStackCount(), 6);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_LegacyManifestDefinitionDefaultsRestoreTest,
	"NormalInventory.Inventory.Persistence.LegacyManifestDefinitionDefaultsRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_LegacyManifestDefinitionDefaultsRestoreTest::RunTest(
	const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	UNI_ItemDefinition* MockDefinition = NewObject<UNI_ItemDefinition>();
	FNI_InventoryTestAccess::ApplyDefinitionFields(
		MockDefinition, ItemTag, 0, 0);
	FNI_InventoryTestAccess::ApplyDefinitionPresentationFields(
		MockDefinition, 8, nullptr);

	FNI_ItemManifest LegacyManifest;
	LegacyManifest.SetItemTypeTag(ItemTag);
	LegacyManifest.SetItemDefinition(MockDefinition);

	FNI_InventoryItemSaveData SavedItem;
	SavedItem.ItemTag = ItemTag;
	SavedItem.ItemDefinition = MockDefinition;
	SavedItem.ItemManifest = LegacyManifest;
	SavedItem.SlotIndex = 2;
	SavedItem.StackCount = 4;

	FNI_InventorySaveData SaveData;
	SaveData.InventoryId = FName(TEXT("LegacyManifestInventory"));
	SaveData.StorageMode = ENI_InventoryStorageMode::Itemized;
	SaveData.InventorySlotCount = 5;
	SaveData.Items.Add(SavedItem);

	UNI_InventoryBaseComponent* Target = NewItemizedInventory();
	Target->SetPersistentInventoryId(FName(TEXT("LegacyManifestInventory")));
	TestTrue(TEXT("Legacy manifest save data applies"),
		Target->ApplyInventorySaveData(SaveData));

	UNI_InventoryItem* RestoredItem = Target->GetItemAtSlot(2);
	TestNotNull(TEXT("Restored legacy item exists"), RestoredItem);
	if (IsValid(RestoredItem))
	{
		const FNI_StackableFragment* Stackable =
			RestoredItem->GetItemManifest().GetFragment<FNI_StackableFragment>();
		TestNotNull(TEXT("Definition defaults restore stackable fragment"),
			Stackable);
		if (Stackable)
		{
			TestEqual(TEXT("Definition max stack is preserved"),
				Stackable->GetMaxStackSize(), 8);
			TestEqual(TEXT("Saved stack count is preserved in fragment"),
				Stackable->GetStackCount(), 4);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_SaveGamePIEPathFallbackTest,
	"NormalInventory.SaveGame.PIEPathFallbackMatchesNonExplicitInventory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_SaveGamePIEPathFallbackTest::RunTest(const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	const FName OwnerName = MakeUniqueObjectName(
		GetTransientPackage(), AActor::StaticClass(),
		FName(TEXT("NIPathFallbackOwner")));
	AActor* Owner = NewObject<AActor>(GetTransientPackage(), OwnerName);
	UNI_InventoryBaseComponent* Target =
		NewObject<UNI_InventoryBaseComponent>(
			Owner, FName(TEXT("PathFallbackInventory")));
	Target->SetStorageMode(ENI_InventoryStorageMode::Itemized);

	const FString OwnerPath = Owner->GetPathName();
	const FString OwnerNameString = OwnerName.ToString();
	const FString FakePIEOwnerPath = OwnerPath.Replace(
		*OwnerNameString,
		*FString::Printf(TEXT("UEDPIE_0_%s"), *OwnerNameString));

	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(ItemTag);

	FNI_InventoryItemSaveData SavedItem;
	SavedItem.ItemTag = ItemTag;
	SavedItem.ItemManifest = Manifest;
	SavedItem.SlotIndex = 0;
	SavedItem.StackCount = 1;

	FNI_InventorySaveData SaveData;
	SaveData.InventoryId = FName(*FString::Printf(
		TEXT("%s.%s"), *FakePIEOwnerPath, *Target->GetName()));
	SaveData.bUsesExplicitInventoryId = false;
	SaveData.OwnerActorPath = FakePIEOwnerPath;
	SaveData.ComponentName = Target->GetFName();
	SaveData.StorageMode = ENI_InventoryStorageMode::Itemized;
	SaveData.InventorySlotCount = 3;
	SaveData.Items.Add(SavedItem);

	UNI_SaveGame* SaveGame = NewObject<UNI_SaveGame>();
	SaveGame->Inventories.Add(SaveData);

	TestTrue(TEXT("Non-explicit inventory matches fake PIE path"),
		SaveGame->ApplyToInventory(Target));
	TestNotNull(TEXT("Item restored through PIE path fallback"),
		Target->GetItemAtSlot(0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemRuntimeFragmentMutationTest,
	"NormalInventory.Inventory.Item.RuntimeFragmentMutationPersists",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemRuntimeFragmentMutationTest::RunTest(const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	const FGameplayTag FragmentTag = FragmentTags::FlavorTextFragment.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	TestTrue(TEXT("Test fragment tag is registered"), FragmentTag.IsValid());
	if (!ItemTag.IsValid() || !FragmentTag.IsValid())
	{
		return true;
	}

	UNI_InventoryBaseComponent* Source = NewItemizedInventory();
	Source->SetPersistentInventoryId(FName(TEXT("RuntimeFragmentChest")));
	AddSingleItem(Source, ItemTag);

	UNI_InventoryItem* SourceItem = Source->GetItemAtSlot(0);
	TestNotNull(TEXT("Source item exists"), SourceItem);
	if (!IsValid(SourceItem))
	{
		return true;
	}

	FNI_TextFragment FirstText;
	FirstText.SetFragmentTag(FragmentTag);
	FirstText.SetText(FText::FromString(TEXT("Chipped")));
	TestTrue(TEXT("Runtime fragment can be added"),
		Source->SetInventoryItemFragment(SourceItem, FragmentTag,
			TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(
				FirstText)));

	FNI_TextFragment ReplacedText;
	ReplacedText.SetFragmentTag(FragmentTag);
	ReplacedText.SetText(FText::FromString(TEXT("Sharpened")));
	TestTrue(TEXT("Runtime fragment can be replaced"),
		Source->SetInventoryItemFragment(SourceItem, FragmentTag,
			TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(
				ReplacedText)));

	const FNI_TextFragment* StoredText =
		SourceItem->GetItemManifest().GetFragmentByTag<FNI_TextFragment>(
			FragmentTag);
	TestNotNull(TEXT("Runtime fragment exists after replace"), StoredText);
	if (StoredText)
	{
		TestEqual(TEXT("Runtime fragment stores latest text"),
			StoredText->GetText().ToString(), FString(TEXT("Sharpened")));
	}

	int32 MatchingTextFragments = 0;
	for (const FNI_TextFragment* TextFragment :
		SourceItem->GetItemManifest().GetAllFragmentsOfType<FNI_TextFragment>())
	{
		if (TextFragment &&
			TextFragment->GetFragmentTag().MatchesTagExact(FragmentTag))
		{
			++MatchingTextFragments;
		}
	}
	TestEqual(TEXT("Replacing by FragmentTag does not duplicate fragments"),
		MatchingTextFragments, 1);

	UNI_SaveGame* SaveGame = NewObject<UNI_SaveGame>();
	TestTrue(TEXT("SaveGame captures mutated fragment"),
		SaveGame->CaptureInventory(Source));

	UNI_InventoryBaseComponent* Target = NewItemizedInventory();
	Target->SetPersistentInventoryId(FName(TEXT("RuntimeFragmentChest")));
	TestTrue(TEXT("SaveGame restores mutated fragment"),
		SaveGame->ApplyToInventory(Target));

	UNI_InventoryItem* RestoredItem = Target->GetItemAtSlot(0);
	TestNotNull(TEXT("Restored item exists"), RestoredItem);
	if (IsValid(RestoredItem))
	{
		const FNI_TextFragment* RestoredText =
			RestoredItem->GetItemManifest().GetFragmentByTag<FNI_TextFragment>(
				FragmentTag);
		TestNotNull(TEXT("Restored item keeps runtime fragment"),
			RestoredText);
		if (RestoredText)
		{
			TestEqual(TEXT("Restored runtime fragment keeps latest text"),
				RestoredText->GetText().ToString(),
				FString(TEXT("Sharpened")));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ShopTransactionBuyInfiniteStockTest,
	"NormalInventory.Inventory.Shop.BuyInfiniteStock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ShopTransactionBuyInfiniteStockTest::RunTest(
	const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	AActor* PlayerOwner = nullptr;
	AActor* ShopOwner = nullptr;
	UNI_InventoryBaseComponent* PlayerInventory =
		NewItemizedInventoryWithOwner(PlayerOwner);
	PlayerInventory->SetMoney(200);
	UNI_InventoryBaseComponent* ShopInventory =
		NewItemizedInventoryWithOwner(ShopOwner);
	ShopInventory->SetMoney(0);
	ShopInventory->SetShopInventoryEnabled(true);
	ShopInventory->SetShopRules(true, true, true, false, false);
	AddPricedItem(ShopInventory, ItemTag, /*Buy*/50, /*Sell*/10);
	FNI_InventoryTestAccess::EstablishInteraction(
		PlayerInventory, PlayerOwner, ShopInventory, ShopOwner);

	FNI_InventoryTransactionRequest Request;
	Request.SourceInventory = ShopInventory;
	Request.SourceSlotIndex = 0;
	Request.TargetInventory = PlayerInventory;
	Request.TargetSlotIndex = 0;
	Request.StackCount = 1;

	const FNI_InventoryTransactionResult Result =
		PlayerInventory->ExecuteInventoryTransaction(Request);

	TestTrue(TEXT("Buying from shop succeeds"), Result.bSuccess);
	TestEqual(TEXT("Transaction type is buy"),
		static_cast<uint8>(Result.TransactionType),
		static_cast<uint8>(ENI_InventoryTransactionType::Buy));
	// Issue 6 回归断言：价格真的从玩家扣到商店，不是 0 元免费交易。
	TestEqual(TEXT("Player money after buy"), PlayerInventory->GetMoney(), 150);
	TestEqual(TEXT("Shop money after buy"), ShopInventory->GetMoney(), 50);
	TestEqual(TEXT("Unit price matches definition"), Result.UnitPrice, 50);
	TestEqual(TEXT("Total price matches stack * unit"), Result.TotalPrice, 50);
	TestNotNull(TEXT("Player receives item"), PlayerInventory->GetItemAtSlot(0));
	TestNotNull(TEXT("Infinite shop keeps stock"), ShopInventory->GetItemAtSlot(0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ShopTransactionBuyFiniteStockTest,
	"NormalInventory.Inventory.Shop.BuyFiniteStock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ShopTransactionBuyFiniteStockTest::RunTest(
	const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Blue::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	AActor* PlayerOwner = nullptr;
	AActor* ShopOwner = nullptr;
	UNI_InventoryBaseComponent* PlayerInventory =
		NewItemizedInventoryWithOwner(PlayerOwner);
	PlayerInventory->SetMoney(100);
	UNI_InventoryBaseComponent* ShopInventory =
		NewItemizedInventoryWithOwner(ShopOwner);
	ShopInventory->SetMoney(20);
	ShopInventory->SetShopInventoryEnabled(true);
	ShopInventory->SetShopRules(true, true, false, false, false);
	AddPricedItem(ShopInventory, ItemTag, /*Buy*/30, /*Sell*/5);
	FNI_InventoryTestAccess::EstablishInteraction(
		PlayerInventory, PlayerOwner, ShopInventory, ShopOwner);

	FNI_InventoryTransactionRequest Request;
	Request.SourceInventory = ShopInventory;
	Request.SourceSlotIndex = 0;
	Request.TargetInventory = PlayerInventory;
	Request.TargetSlotIndex = 0;
	Request.StackCount = 1;

	const FNI_InventoryTransactionResult Result =
		PlayerInventory->ExecuteInventoryTransaction(Request);

	TestTrue(TEXT("Buying finite stock succeeds"), Result.bSuccess);
	TestEqual(TEXT("Player money after finite buy"),
		PlayerInventory->GetMoney(), 70);
	TestEqual(TEXT("Shop money after finite buy"), ShopInventory->GetMoney(), 50);
	TestNotNull(TEXT("Player receives finite stock item"),
		PlayerInventory->GetItemAtSlot(0));
	TestNull(TEXT("Finite shop stock is consumed"),
		ShopInventory->GetItemAtSlot(0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ShopTransactionSellNoStoreTest,
	"NormalInventory.Inventory.Shop.SellNoStore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ShopTransactionSellNoStoreTest::RunTest(
	const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	AActor* PlayerOwner = nullptr;
	AActor* ShopOwner = nullptr;
	UNI_InventoryBaseComponent* PlayerInventory =
		NewItemizedInventoryWithOwner(PlayerOwner);
	PlayerInventory->SetMoney(0);
	UNI_InventoryBaseComponent* ShopInventory =
		NewItemizedInventoryWithOwner(ShopOwner);
	ShopInventory->SetMoney(100);
	ShopInventory->SetShopInventoryEnabled(true);
	ShopInventory->SetShopRules(true, true, true, false, /*bRequiresMoneyToBuyFromPlayers*/ true);
	AddPricedItem(PlayerInventory, ItemTag, /*Buy*/50, /*Sell*/20);
	FNI_InventoryTestAccess::EstablishInteraction(
		PlayerInventory, PlayerOwner, ShopInventory, ShopOwner);

	FNI_InventoryTransactionRequest Request;
	Request.SourceInventory = PlayerInventory;
	Request.SourceSlotIndex = 0;
	Request.TargetInventory = ShopInventory;
	Request.TargetSlotIndex = 0;
	Request.StackCount = 1;

	const FNI_InventoryTransactionResult Result =
		PlayerInventory->ExecuteInventoryTransaction(Request);

	TestTrue(TEXT("Selling to shop succeeds"), Result.bSuccess);
	TestEqual(TEXT("Transaction type is sell"),
		static_cast<uint8>(Result.TransactionType),
		static_cast<uint8>(ENI_InventoryTransactionType::Sell));
	TestEqual(TEXT("Player money after sell"), PlayerInventory->GetMoney(), 20);
	TestEqual(TEXT("Shop money after sell"), ShopInventory->GetMoney(), 80);
	TestNull(TEXT("Sold item leaves player inventory"),
		PlayerInventory->GetItemAtSlot(0));
	TestNull(TEXT("No-store shop does not keep sold item"),
		ShopInventory->GetItemAtSlot(0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ShopTransactionRejectSellDisabledTest,
	"NormalInventory.Inventory.Shop.RejectSellDisabled",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ShopTransactionRejectSellDisabledTest::RunTest(
	const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	AActor* PlayerOwner = nullptr;
	AActor* ShopOwner = nullptr;
	UNI_InventoryBaseComponent* PlayerInventory =
		NewItemizedInventoryWithOwner(PlayerOwner);
	UNI_InventoryBaseComponent* ShopInventory =
		NewItemizedInventoryWithOwner(ShopOwner);
	ShopInventory->SetShopInventoryEnabled(true);
	ShopInventory->SetShopRules(true, false, true, false, false);
	AddSingleItem(PlayerInventory, ItemTag);
	FNI_InventoryTestAccess::EstablishInteraction(
		PlayerInventory, PlayerOwner, ShopInventory, ShopOwner);

	FNI_InventoryTransactionRequest Request;
	Request.SourceInventory = PlayerInventory;
	Request.SourceSlotIndex = 0;
	Request.TargetInventory = ShopInventory;
	Request.TargetSlotIndex = 0;
	Request.StackCount = 1;

	const FNI_InventoryTransactionResult Result =
		PlayerInventory->ExecuteInventoryTransaction(Request);

	TestFalse(TEXT("Shop rejects player sale when buying disabled"),
		Result.bSuccess);
	TestEqual(TEXT("Failure reason is shop does not buy"),
		static_cast<uint8>(Result.FailureReason),
		static_cast<uint8>(
			ENI_InventoryTransactionFailureReason::ShopDoesNotBuy));
	TestNotNull(TEXT("Rejected sale keeps item in player inventory"),
		PlayerInventory->GetItemAtSlot(0));

	return true;
}

// ============================================================================
// Issue 6 回归测试：商店找不到 ItemDefinition 时不能变成 0 元交易。
// 本用例直接构造一个注册过但没有对应 UNI_ItemDefinition 的 Tag，走到购买分支后
// 应该被 IsItemNonSellable 拦下（FailureReason = NonSellable）。
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ShopTransactionMissingDefinitionTest,
	"NormalInventory.Inventory.Shop.MissingDefinitionRejected",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ShopTransactionMissingDefinitionTest::RunTest(
	const FString& Parameters)
{
	// NI::Equipment::Failure::SlotMismatch 是本插件自带定义但没有 UNI_ItemDefinition 的 tag，
	// 正好模拟 "Tag 有效但 Registry 没有定义" 的场景。
	const FGameplayTag MissingDefTag =
		NI::Equipment::Failure::SlotMismatch.GetTag();
	TestTrue(TEXT("Test tag is registered"), MissingDefTag.IsValid());
	if (!MissingDefTag.IsValid())
	{
		return true;
	}

	AActor* PlayerOwner = nullptr;
	AActor* ShopOwner = nullptr;
	UNI_InventoryBaseComponent* PlayerInventory =
		NewItemizedInventoryWithOwner(PlayerOwner);
	PlayerInventory->SetMoney(1000);
	UNI_InventoryBaseComponent* ShopInventory =
		NewItemizedInventoryWithOwner(ShopOwner);
	ShopInventory->SetShopInventoryEnabled(true);
	ShopInventory->SetShopRules(true, true, true, false, false);

	// 用带 MissingDefTag 的 ItemComponent + TryAddItem 把物品塞进 ShopInventory，
	// 绕过 TryAddItemByTag 的 Definition 查找失败路径，模拟资产被误放置但 Registry 查不到定义。
	ShopInventory->TryAddItem(NewItemComponent(MissingDefTag));
	TestNotNull(TEXT("Shop has seeded missing-def item"),
		ShopInventory->GetItemAtSlot(0));
	if (!ShopInventory->GetItemAtSlot(0))
	{
		return true;
	}

	FNI_InventoryTestAccess::EstablishInteraction(
		PlayerInventory, PlayerOwner, ShopInventory, ShopOwner);

	const int32 MoneyBefore = PlayerInventory->GetMoney();

	FNI_InventoryTransactionRequest Request;
	Request.SourceInventory = ShopInventory;
	Request.SourceSlotIndex = 0;
	Request.TargetInventory = PlayerInventory;
	Request.TargetSlotIndex = 0;
	Request.StackCount = 1;

	const FNI_InventoryTransactionResult Result =
		PlayerInventory->ExecuteInventoryTransaction(Request);

	TestFalse(TEXT("Missing-definition buy is rejected"), Result.bSuccess);
	TestEqual(TEXT("Failure reason is NonSellable"),
		static_cast<uint8>(Result.FailureReason),
		static_cast<uint8>(
			ENI_InventoryTransactionFailureReason::NonSellable));
	TestEqual(TEXT("Player money unchanged"), PlayerInventory->GetMoney(),
		MoneyBefore);
	TestNull(TEXT("Player did not receive item"),
		PlayerInventory->GetItemAtSlot(0));

	return true;
}

// ============================================================================
// Issue 1 回归测试：Server_DropItem / Server_ConsumeItem 必须校验传入的 Item
// 确实属于本库存，客户端伪造的指针不应生效。
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ServerRpcRejectsForeignItemTest,
	"NormalInventory.Inventory.ServerRpcRejectsForeignItem",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ServerRpcRejectsForeignItemTest::RunTest(const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	UNI_InventoryBaseComponent* OwnInventory = NewItemizedInventory();
	UNI_InventoryBaseComponent* ForeignInventory = NewItemizedInventory();
	AddSingleItem(ForeignInventory, ItemTag);
	UNI_InventoryItem* ForeignItem = ForeignInventory->GetItemAtSlot(0);
	TestNotNull(TEXT("Foreign inventory has item"), ForeignItem);
	if (!IsValid(ForeignItem))
	{
		return true;
	}

	// 模拟客户端伪造的指针：调用 OwnInventory 的 Server_* 路径把 ForeignItem 传进去。
	// 因为测试环境没有真正的网络，直接调 *_Implementation 等价于 authority 侧收到 RPC 后的处理。
	OwnInventory->Server_ConsumeItem_Implementation(ForeignItem);

	TestNotNull(TEXT("Foreign inventory still owns the item"),
		ForeignInventory->GetItemAtSlot(0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_LegacyClientMintRpcSurfaceRemovedTest,
	"NormalInventory.Inventory.Security.LegacyClientMintRpcSurfaceRemoved",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_LegacyClientMintRpcSurfaceRemovedTest::RunTest(
	const FString& Parameters)
{
	(void)Parameters;

	TestNull(TEXT("Server_AddNewItem RPC is absent from reflection"),
		UNI_InventoryBaseComponent::StaticClass()->FindFunctionByName(
			FName(TEXT("Server_AddNewItem"))));
	TestNull(TEXT("Server_AddStacksToItem RPC is absent from reflection"),
		UNI_InventoryBaseComponent::StaticClass()->FindFunctionByName(
			FName(TEXT("Server_AddStacksToItem"))));

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}

	APawn* Pawn = World->SpawnActor<APawn>();
	UNI_InventoryBaseComponent* Inventory =
		NewObject<UNI_InventoryBaseComponent>(Pawn);
	Inventory->RegisterComponent();
	Pawn->AddInstanceComponent(Inventory);

	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		World->DestroyWorld(false);
		return true;
	}

	Pawn->SetRole(ROLE_AutonomousProxy);
	const FNI_InventoryOperationResult ClientResult = Inventory->TryAddItem(
		NewStackableItemComponent(ItemTag, 7, 20));
	TestFalse(TEXT("Client direct TryAddItem is rejected"),
		ClientResult.bSuccess);
	TestEqual(TEXT("Client direct TryAddItem reports NoAuthority"),
		static_cast<uint8>(ClientResult.FailureReason),
		static_cast<uint8>(ENI_InventoryOperationFailureReason::NoAuthority));
	TestEqual(TEXT("Client direct TryAddItem does not mint items"),
		Inventory->GetItemCountByTag(ItemTag), 0);

	Pawn->SetRole(ROLE_Authority);
	const FNI_InventoryOperationResult AuthorityResult = Inventory->TryAddItem(
		NewStackableItemComponent(ItemTag, 7, 20));
	TestTrue(TEXT("Trusted authority pickup path still succeeds"),
		AuthorityResult.bSuccess);
	TestEqual(TEXT("Authority uses the manifest's trusted stack count"),
		Inventory->GetItemCountByTag(ItemTag), 7);

	World->DestroyWorld(false);
	return true;
}

// Issue 2（Money / InventoryList / LightweightItems COND_OwnerOnly）没有覆盖到单测里：
// 在无 AActor Outer / 无 NetDriver 的 NewObject 实例上调 GetLifetimeReplicatedProps 会
// 走进 RegisterReplicatedLifetimeProperty 的 assert 路径（UnrealNetwork.cpp 内部 check），
// 因此该覆盖由 source-level code review + PIE 网络会话人工验证承担，不在 automation 里回归。

// ============================================================================
// Issue 3 回归测试：CanAccessInventoryForInteraction 遇到 !bAllowExternalInteraction 的
// 外部库存应返回 false，而不是之前被误写的 true。
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_CanAccessInventoryRespectsExternalFlagTest,
	"NormalInventory.Inventory.CanAccessRespectsExternalFlag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_CanAccessInventoryRespectsExternalFlagTest::RunTest(
	const FString& Parameters)
{
	UNI_InventoryBaseComponent* Self = NewItemizedInventory();
	UNI_InventoryBaseComponent* External = NewItemizedInventory();

	TestTrue(TEXT("Accessing self is always allowed"),
		Self->CanAccessInventoryForInteraction(Self));

	External->SetInteractionPermissions(true, true, true);
	External->SetAllowExternalInteraction(false);

	TestFalse(TEXT("External inventory with external-interaction disabled denies access"),
		Self->CanAccessInventoryForInteraction(External));

	return true;
}

// ============================================================================
// Issue 4 回归测试：TryBeginInventoryInteraction 在目标无效时返回 false，
// 调用方不应该广播 "打开成功"。
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_TryBeginInventoryInteractionFailsWhenLockedTest,
	"NormalInventory.Inventory.TryBeginInteractionRejectsInvalidTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_TryBeginInventoryInteractionFailsWhenLockedTest::RunTest(
	const FString& Parameters)
{
	UNI_InventoryBaseComponent* Caller = NewItemizedInventory();

	// nullptr 目标 / 无法解析到 UNI_InventoryBaseComponent 的 Actor 都应该返回 false；
	// 之前 BeginInventoryInteraction 返回 void，调用方无法感知失败。
	TestFalse(TEXT("TryBegin with nullptr target returns false"),
		Caller->TryBeginInventoryInteraction(nullptr));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_InteractionSpatialAuthorizationTest,
	"NormalInventory.Inventory.Security.InteractionSpatialAuthorization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_InteractionSpatialAuthorizationTest::RunTest(
	const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}

	APlayerController* PlayerController =
		World->SpawnActor<APlayerController>();
	APawn* PlayerPawn = SpawnBoxActor<APawn>(World, FVector::ZeroVector,
		FVector(25.0f));
	AActor* ChestActor = SpawnBoxActor<AActor>(World,
		FVector(1000.0f, 0.0f, 0.0f), FVector(25.0f));
	if (!TestNotNull(TEXT("PlayerController"), PlayerController) ||
		!TestNotNull(TEXT("PlayerPawn"), PlayerPawn) ||
		!TestNotNull(TEXT("ChestActor"), ChestActor))
	{
		World->DestroyWorld(false);
		return false;
	}

	PlayerController->Possess(PlayerPawn);
	UNI_InventoryBaseComponent* PlayerInventory =
		NewObject<UNI_InventoryBaseComponent>(PlayerPawn);
	UNI_InventoryBaseComponent* ChestInventory =
		NewObject<UNI_InventoryBaseComponent>(ChestActor);
	PlayerInventory->RegisterComponent();
	ChestInventory->RegisterComponent();
	PlayerPawn->AddInstanceComponent(PlayerInventory);
	ChestActor->AddInstanceComponent(ChestInventory);
	ChestInventory->SetInteractionPermissions(true, true, true);
	ChestInventory->SetAllowExternalInteraction(true);
	FNI_InventoryTestAccess::ConfigureSpatialValidation(
		ChestInventory, 450.0f, true);

	TestFalse(TEXT("Server rejects a remote inventory begin request"),
		PlayerInventory->TryBeginInventoryInteraction(ChestActor));
	TestFalse(TEXT("Rejected remote begin does not lock the chest"),
		ChestInventory->IsInteractionLocked());

	ChestActor->SetActorLocation(FVector(300.0f, 0.0f, 0.0f));
	AActor* Blocker = SpawnBoxActor<AActor>(World,
		FVector(150.0f, 0.0f, 0.0f), FVector(25.0f, 25.0f, 100.0f));
	if (!TestNotNull(TEXT("Line-of-sight blocker"), Blocker))
	{
		World->DestroyWorld(false);
		return false;
	}
	TestFalse(TEXT("Server rejects inventory interaction through a blocker"),
		PlayerInventory->TryBeginInventoryInteraction(ChestActor));

	if (UPrimitiveComponent* BlockerRoot =
		Cast<UPrimitiveComponent>(Blocker->GetRootComponent()))
	{
		BlockerRoot->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	TestTrue(TEXT("Server accepts an in-range unobstructed interaction"),
		PlayerInventory->TryBeginInventoryInteraction(ChestActor));
	TestTrue(TEXT("Accepted interaction temporarily assigns chest ownership"),
		ChestActor->GetOwner() == PlayerController);

	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (ItemTag.IsValid())
	{
		ChestInventory->TryAddItem(
			NewStackableItemComponent(ItemTag, 1, 20));
		PlayerPawn->SetActorLocation(FVector(1000.0f, 0.0f, 0.0f));

		FNI_InventoryTransactionRequest Request;
		Request.SourceInventory = ChestInventory;
		Request.SourceSlotIndex = 0;
		Request.TargetInventory = PlayerInventory;
		Request.TargetSlotIndex = 0;
		Request.StackCount = 1;
		const FNI_InventoryTransactionResult Result =
			PlayerInventory->ExecuteInventoryTransaction(Request);

		TestFalse(TEXT("Moving out of range invalidates the active session"),
			Result.bSuccess);
		TestEqual(TEXT("Out-of-range transfer reports InteractionRequired"),
			static_cast<uint8>(Result.FailureReason),
			static_cast<uint8>(
				ENI_InventoryTransactionFailureReason::InteractionRequired));
		TestNotNull(TEXT("Rejected transfer leaves the chest item in place"),
			ChestInventory->GetItemAtSlot(0));
		TestNull(TEXT("Rejected transfer does not mint an item for the player"),
			PlayerInventory->GetItemAtSlot(0));
	}

	TestFalse(TEXT("Spatial failure immediately clears the player session"),
		PlayerInventory->HasActiveInventoryInteraction());
	TestFalse(TEXT("Spatial failure immediately releases the chest lock"),
		ChestInventory->IsInteractionLocked());
	TestNull(TEXT("Spatial failure restores the chest's original owner"),
		ChestActor->GetOwner());

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_CrossPlayerTransferRejectedTest,
	"NormalInventory.Inventory.Security.CrossPlayerTransferRejected",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_CrossPlayerTransferRejectedTest::RunTest(
	const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}

	APawn* VictimPawn = World->SpawnActor<APawn>();
	APawn* AttackerPawn = World->SpawnActor<APawn>();
	UNI_InventoryBaseComponent* VictimInventory =
		NewObject<UNI_InventoryBaseComponent>(VictimPawn);
	UNI_InventoryBaseComponent* AttackerInventory =
		NewObject<UNI_InventoryBaseComponent>(AttackerPawn);
	VictimInventory->RegisterComponent();
	AttackerInventory->RegisterComponent();
	VictimPawn->AddInstanceComponent(VictimInventory);
	AttackerPawn->AddInstanceComponent(AttackerInventory);
	VictimInventory->SetInteractionPermissions(true, true, true);
	VictimInventory->SetAllowExternalInteraction(true);

	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		World->DestroyWorld(false);
		return true;
	}
	VictimInventory->TryAddItem(
		NewStackableItemComponent(ItemTag, 1, 20));

	FNI_InventoryTransactionRequest Request;
	Request.SourceInventory = VictimInventory;
	Request.SourceSlotIndex = 0;
	Request.TargetInventory = AttackerInventory;
	Request.TargetSlotIndex = 0;
	Request.StackCount = 1;
	const FNI_InventoryTransactionResult Result =
		AttackerInventory->ExecuteInventoryTransaction(Request);

	TestFalse(TEXT("Attacker cannot transfer from another player's inventory"),
		Result.bSuccess);
	TestEqual(TEXT("Cross-player transfer requires an authorized interaction"),
		static_cast<uint8>(Result.FailureReason),
		static_cast<uint8>(
			ENI_InventoryTransactionFailureReason::InteractionRequired));
	TestNotNull(TEXT("Victim keeps the item after the rejected transfer"),
		VictimInventory->GetItemAtSlot(0));
	TestNull(TEXT("Attacker receives no item after the rejected transfer"),
		AttackerInventory->GetItemAtSlot(0));

	World->DestroyWorld(false);
	return true;
}

// ============================================================================
// 2026-05-14 P2 回归测试：服务端消费入口必须校验 FNI_ConsumableFragment 才扣物品。
// 之前 ConsumeInventoryItemInternal 不论是否存在 fragment 都会扣堆叠，导致非消耗品
// 也能被 Server_ConsumeItem / RequestConsumeItemFromInventory 删掉。
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ServerConsumeItemRejectsNonConsumableTest,
	"NormalInventory.Inventory.ConsumeRejectsNonConsumable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ServerConsumeItemRejectsNonConsumableTest::RunTest(
	const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	// 默认 ItemComponent / TryAddItem 路径不会注入 FNI_ConsumableFragment，
	// 这里塞进去的物品就是 "tag valid 但 fragment 缺失" 的非 Consumable。
	UNI_InventoryBaseComponent* Inventory = NewItemizedInventory();
	AddSingleItem(Inventory, ItemTag);
	UNI_InventoryItem* Item = Inventory->GetItemAtSlot(0);
	TestNotNull(TEXT("Non-Consumable item exists"), Item);
	if (!IsValid(Item))
	{
		return true;
	}
	const int32 StackBefore = Item->GetTotalStackCount();
	TestTrue(TEXT("Item starts with at least 1 stack"), StackBefore >= 1);

	// 直接调 Server RPC 的 _Implementation 绕过本地客户端 UI 校验。
	Inventory->Server_ConsumeItem_Implementation(Item);

	TestEqual(TEXT("Non-Consumable stack unchanged after Server_ConsumeItem"),
		Item->GetTotalStackCount(), StackBefore);
	TestNotNull(TEXT("Non-Consumable still in slot after Server_ConsumeItem"),
		Inventory->GetItemAtSlot(0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_RequestConsumeItemRejectsNonConsumableTest,
	"NormalInventory.Inventory.RequestConsumeRejectsNonConsumable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_RequestConsumeItemRejectsNonConsumableTest::RunTest(
	const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	// 模拟 chest / shop 走 RequestConsumeItemFromInventory 的路径：caller (玩家库存) 已经
	// 通过 EstablishInteraction 取得 Target 的交互锁，再调 RequestConsumeItemFromInventory
	// 让它消费 Target 上的物品。Target 上的物品是非 Consumable，应该被拒绝。
	AActor* CallerOwner = nullptr;
	AActor* TargetOwner = nullptr;
	UNI_InventoryBaseComponent* Caller =
		NewItemizedInventoryWithOwner(CallerOwner);
	UNI_InventoryBaseComponent* Target =
		NewItemizedInventoryWithOwner(TargetOwner);
	AddSingleItem(Target, ItemTag);
	UNI_InventoryItem* Item = Target->GetItemAtSlot(0);
	TestNotNull(TEXT("Target has non-Consumable item"), Item);
	if (!IsValid(Item))
	{
		return true;
	}
	const int32 StackBefore = Item->GetTotalStackCount();

	FNI_InventoryTestAccess::EstablishInteraction(Caller, CallerOwner, Target,
		TargetOwner);

	const bool bResult =
		Caller->RequestConsumeItemFromInventory(Target, /*SourceSlotIndex=*/0);
	TestFalse(TEXT("RequestConsumeItemFromInventory returns false for non-Consumable"),
		bResult);
	TestEqual(TEXT("Non-Consumable stack unchanged after RequestConsume"),
		Item->GetTotalStackCount(), StackBefore);
	TestNotNull(TEXT("Non-Consumable still in target slot after RequestConsume"),
		Target->GetItemAtSlot(0));

	return true;
}

// ============================================================================
// 2026-05-21 P2 补充测试：容量类 modifier 在达到上限时让 Consume 失败，且不减少物品堆叠。
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ConsumeModifierFailureRetainsItemTest,
	"NormalInventory.Inventory.ConsumeModifierFailureRetainsItem",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ConsumeModifierFailureRetainsItemTest::RunTest(
	const FString& Parameters)
{
	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	UNI_InventoryBaseComponent* Inventory = NewItemizedInventory();
	// 默认 Slot 数量设置为 10
	Inventory->SetInventorySlotCount(10);
	// 将最大格子数量也设为 10，以便我们加 Delta 时一定会超出上限而失败
	FNI_InventoryTestAccess::SetSlotLimits(Inventory, 1, 10);

	AddSingleItem(Inventory, ItemTag);
	UNI_InventoryItem* Item = Inventory->GetItemAtSlot(0);
	TestNotNull(TEXT("Item exists"), Item);
	if (!IsValid(Item))
	{
		return true;
	}

	// 动态注入 FNI_ConsumableFragment 并带有 FNI_InventorySlotConsumeModifier (Value = 1)
	FNI_ItemManifest& Manifest = Item->GetItemManifestMutable();

	FNI_ConsumableFragment ConsumableFragment;
	FNI_InventorySlotConsumeModifier SlotModifier;
	// 增加 1 个格子，这会导致 10 + 1 = 11，超过 MaxSlotCount (10)
	SlotModifier.SetValue(1.0f);

	ConsumableFragment.ConsumeModifiers.Add(TInstancedStruct<FNI_ConsumeModifier>::Make<FNI_InventorySlotConsumeModifier>(SlotModifier));

	Manifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_ConsumableFragment>(ConsumableFragment));

	const int32 StackBefore = Item->GetTotalStackCount();

	// 尝试消费，由于 Slot 数量超出上限，OnConsume 会返回 false，从而消费失败
	Inventory->Server_ConsumeItem_Implementation(Item);

	TestEqual(TEXT("Item stack count remains unchanged on consume failure"),
		Item->GetTotalStackCount(), StackBefore);
	TestNotNull(TEXT("Item still exists in slot on consume failure"),
		Inventory->GetItemAtSlot(0));

	UNI_InventoryBaseComponent* ShrinkInventory = NewItemizedInventory();
	ShrinkInventory->SetInventorySlotCount(2);
	FNI_InventoryTestAccess::SetSlotLimits(ShrinkInventory, 1, 10);
	AddSingleItem(ShrinkInventory, ItemTag);
	AddSingleItem(ShrinkInventory, ItemTag);

	UNI_InventoryItem* ShrinkItem = ShrinkInventory->GetItemAtSlot(0);
	TestNotNull(TEXT("Shrink test item exists"), ShrinkItem);
	if (!IsValid(ShrinkItem))
	{
		return true;
	}

	FNI_ConsumableFragment ShrinkConsumableFragment;
	FNI_InventorySlotConsumeModifier ShrinkSlotModifier;
	ShrinkSlotModifier.SetValue(-1.0f);
	ShrinkConsumableFragment.ConsumeModifiers.Add(
		TInstancedStruct<FNI_ConsumeModifier>::Make<FNI_InventorySlotConsumeModifier>(
			ShrinkSlotModifier));
	ShrinkItem->GetItemManifestMutable().GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_ConsumableFragment>(
			ShrinkConsumableFragment));

	const int32 ShrinkStackBefore = ShrinkItem->GetTotalStackCount();
	ShrinkInventory->Server_ConsumeItem_Implementation(ShrinkItem);

	TestEqual(TEXT("Slot count remains unchanged when shrink would strand items"),
		ShrinkInventory->GetInventorySlotCount(), 2);
	TestEqual(TEXT("Shrink item stack remains unchanged on failed slot shrink"),
		ShrinkItem->GetTotalStackCount(), ShrinkStackBefore);
	TestNotNull(TEXT("Second occupied slot still exists after failed slot shrink"),
		ShrinkInventory->GetItemAtSlot(1));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemStackFragmentCompatibilityTest,
	"NormalInventory.Inventory.Stack.FragmentCompatibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemStackFragmentCompatibilityTest::RunTest(const FString& Parameters)
{
	const FGameplayTag ItemTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	UNI_InventoryBaseComponent* Inventory = NewItemizedInventory();
	Inventory->SetInventorySlotCount(5);

	UNI_ItemDefinition* DefA = NewObject<UNI_ItemDefinition>();
	FNI_InventoryTestAccess::ApplyDefinitionFields(DefA, ItemTag, 0, 0);
	DefA->MaxStackSize = 5;

	FNI_ItemManifest ManifestA;
	ManifestA.SetItemTypeTag(ItemTag);
	ManifestA.SetItemDefinition(DefA);

	FNI_StackableFragment StackA;
	StackA.SetMaxStackSize(5);
	StackA.SetStackCount(1);
	ManifestA.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackA));

	FNI_TextFragment TextA;
	TextA.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
	TextA.SetText(FText::FromString(TEXT("FlavorA")));
	ManifestA.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(TextA));

	UNI_ItemComponent* CompA = NewObject<UNI_ItemComponent>();
	CompA->InitItemManifest(ManifestA);
	Inventory->TryAddItem(CompA);

	UNI_ItemDefinition* DefB = NewObject<UNI_ItemDefinition>();
	FNI_InventoryTestAccess::ApplyDefinitionFields(DefB, ItemTag, 0, 0);
	DefB->MaxStackSize = 5;

	FNI_ItemManifest ManifestB;
	ManifestB.SetItemTypeTag(ItemTag);
	ManifestB.SetItemDefinition(DefB);

	FNI_StackableFragment StackB;
	StackB.SetMaxStackSize(5);
	StackB.SetStackCount(1);
	ManifestB.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackB));

	FNI_TextFragment TextB;
	TextB.SetFragmentTag(FragmentTags::ItemNameFragment.GetTag());
	TextB.SetText(FText::FromString(TEXT("FlavorB")));
	ManifestB.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(TextB));

	UNI_ItemComponent* CompB = NewObject<UNI_ItemComponent>();
	CompB->InitItemManifest(ManifestB);

	Inventory->TryAddItem(CompB);

	TestNotNull(TEXT("Slot 0 exists"), Inventory->GetItemAtSlot(0));
	TestNotNull(TEXT("Slot 1 exists (did not merge due to fragment diff)"), Inventory->GetItemAtSlot(1));
	if (Inventory->GetItemAtSlot(0) && Inventory->GetItemAtSlot(1))
	{
		TestEqual(TEXT("Slot 0 quantity remains 1"), Inventory->GetItemAtSlot(0)->GetTotalStackCount(), 1);
		TestEqual(TEXT("Slot 1 quantity is 1"), Inventory->GetItemAtSlot(1)->GetTotalStackCount(), 1);
	}

	UNI_ItemComponent* CompC = NewObject<UNI_ItemComponent>();
	CompC->InitItemManifest(ManifestB);
	Inventory->TryAddItem(CompC);

	TestEqual(TEXT("Slot 1 quantity is now 2 (merged successfully)"), Inventory->GetItemAtSlot(1)->GetTotalStackCount(), 2);
	TestNull(TEXT("Slot 2 remains empty"), Inventory->GetItemAtSlot(2));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ShopZeroPriceTransactionTest,
	"NormalInventory.Inventory.Shop.ZeroPriceTransaction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ShopZeroPriceTransactionTest::RunTest(const FString& Parameters)
{
	const FGameplayTag ItemTag = GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		return true;
	}

	AActor* PlayerOwner = nullptr;
	AActor* ShopOwner = nullptr;
	UNI_InventoryBaseComponent* PlayerInventory = NewItemizedInventoryWithOwner(PlayerOwner);
	PlayerInventory->SetMoney(1000);
	UNI_InventoryBaseComponent* ShopInventory = NewItemizedInventoryWithOwner(ShopOwner);
	ShopInventory->SetShopInventoryEnabled(true);
	ShopInventory->SetShopRules(true, true, true, false, false);
	FNI_InventoryTestAccess::EstablishInteraction(PlayerInventory, PlayerOwner, ShopInventory, ShopOwner);

	AddPricedItem(ShopInventory, ItemTag, 0, 100);
	TestNotNull(TEXT("Shop has priced item"), ShopInventory->GetItemAtSlot(0));

	FNI_InventoryTransactionRequest BuyRequest;
	BuyRequest.SourceInventory = ShopInventory;
	BuyRequest.SourceSlotIndex = 0;
	BuyRequest.TargetInventory = PlayerInventory;
	BuyRequest.TargetSlotIndex = 0;
	BuyRequest.StackCount = 1;

	FNI_InventoryTransactionResult BuyResult = PlayerInventory->ExecuteInventoryTransaction(BuyRequest);
	TestFalse(TEXT("Zero buy price purchase is rejected by default"), BuyResult.bSuccess);
	TestEqual(TEXT("Failure reason is NoBuyPrice"),
		static_cast<uint8>(BuyResult.FailureReason),
		static_cast<uint8>(ENI_InventoryTransactionFailureReason::NoBuyPrice));
	TestEqual(TEXT("Player money remains 1000"), PlayerInventory->GetMoney(), 1000);

	ShopOwner->SetRole(ROLE_SimulatedProxy);
	ShopInventory->SetAllowFreePurchase(true);
	BuyResult = PlayerInventory->ExecuteInventoryTransaction(BuyRequest);
	TestFalse(TEXT("Non-authority SetAllowFreePurchase should not enable free purchase"), BuyResult.bSuccess);

	ShopOwner->SetRole(ROLE_Authority);
	ShopInventory->SetAllowFreePurchase(true);
	BuyResult = PlayerInventory->ExecuteInventoryTransaction(BuyRequest);
	TestTrue(TEXT("Zero buy price purchase is allowed when AllowFreePurchase is enabled"), BuyResult.bSuccess);

	ShopInventory->RemoveInventoryItem(ShopInventory->GetItemAtSlot(0));
	PlayerInventory->RemoveInventoryItem(PlayerInventory->GetItemAtSlot(0));

	AddPricedItem(PlayerInventory, ItemTag, 100, 0);
	TestNotNull(TEXT("Player has priced item"), PlayerInventory->GetItemAtSlot(0));

	FNI_InventoryTransactionRequest SellRequest;
	SellRequest.SourceInventory = PlayerInventory;
	SellRequest.SourceSlotIndex = 0;
	SellRequest.TargetInventory = ShopInventory;
	SellRequest.TargetSlotIndex = 0;
	SellRequest.StackCount = 1;

	FNI_InventoryTransactionResult SellResult = PlayerInventory->ExecuteInventoryTransaction(SellRequest);
	TestFalse(TEXT("Zero sell price sale is rejected by default"), SellResult.bSuccess);
	TestEqual(TEXT("Failure reason is NoSellPrice"),
		static_cast<uint8>(SellResult.FailureReason),
		static_cast<uint8>(ENI_InventoryTransactionFailureReason::NoSellPrice));
	TestNotNull(TEXT("Player retains the item"), PlayerInventory->GetItemAtSlot(0));

	ShopOwner->SetRole(ROLE_SimulatedProxy);
	ShopInventory->SetAllowZeroPriceSale(true);
	SellResult = PlayerInventory->ExecuteInventoryTransaction(SellRequest);
	TestFalse(TEXT("Non-authority SetAllowZeroPriceSale should not enable zero price sale"), SellResult.bSuccess);

	ShopOwner->SetRole(ROLE_Authority);
	ShopInventory->SetAllowZeroPriceSale(true);
	SellResult = PlayerInventory->ExecuteInventoryTransaction(SellRequest);
	TestTrue(TEXT("Zero sell price sale is allowed when AllowZeroPriceSale is enabled"), SellResult.bSuccess);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_SetStorageModeAuthorityTest,
	"NormalInventory.Inventory.Storage.SetStorageModeAuthority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_SetStorageModeAuthorityTest::RunTest(const FString& Parameters)
{
	AActor* TestOwner = NewObject<AActor>();
	UNI_InventoryBaseComponent* Inventory = NewObject<UNI_InventoryBaseComponent>(TestOwner);

	Inventory->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	TestEqual(TEXT("Default storage mode is Itemized"),
		static_cast<uint8>(Inventory->GetStorageMode()),
		static_cast<uint8>(ENI_InventoryStorageMode::Itemized));

	TestOwner->SetRole(ROLE_SimulatedProxy);
	TestOwner->SetReplicates(true);

	Inventory->SetStorageMode(ENI_InventoryStorageMode::Lightweight);
	TestEqual(TEXT("Non-authority call to SetStorageMode should do nothing"),
		static_cast<uint8>(Inventory->GetStorageMode()),
		static_cast<uint8>(ENI_InventoryStorageMode::Itemized));

	TestOwner->SetRole(ROLE_Authority);
	Inventory->SetStorageMode(ENI_InventoryStorageMode::Lightweight);
	TestEqual(TEXT("Authority call to SetStorageMode should succeed"),
		static_cast<uint8>(Inventory->GetStorageMode()),
		static_cast<uint8>(ENI_InventoryStorageMode::Lightweight));

	Inventory->OnRep_StorageMode();

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ClientDirectMoneyCapacitySetFailsTest,
	"NormalInventory.Inventory.ClientDirectMoneyCapacitySetFails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ClientDirectMoneyCapacitySetFailsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	APawn* Pawn = World->SpawnActor<APawn>();
	UNI_InventoryBaseComponent* Inventory = NewObject<UNI_InventoryBaseComponent>(Pawn);
	Inventory->RegisterComponent();

	// 1. 在服务端（HasAuthority 为 true），可以成功设置金钱和容量
	Inventory->SetMoney(500);
	TestEqual(TEXT("Server can set money"), Inventory->GetMoney(), 500);

	Inventory->SetInventorySlotCount(20);
	TestEqual(TEXT("Server can set slot count"), Inventory->GetInventorySlotCount(), 20);

	// 2. 模拟为客户端：设置 LocalRole 为 ROLE_AutonomousProxy
	Pawn->SetRole(ROLE_AutonomousProxy);

	// 此时 HasAuthority 应为 false
	TestFalse(TEXT("Pawn HasAuthority is false on client role"), Pawn->HasAuthority());

	// 客户端直接尝试改钱 (SetMoney / AddMoney) 应该完全不起作用
	Inventory->SetMoney(9999);
	TestEqual(TEXT("Client direct SetMoney should fail to change money"), Inventory->GetMoney(), 500);

	Inventory->AddMoney(1000);
	TestEqual(TEXT("Client direct AddMoney should fail to change money"), Inventory->GetMoney(), 500);

	// 客户端直接尝试修改背包容量应该完全不起作用
	Inventory->SetInventorySlotCount(50);
	TestEqual(TEXT("Client direct SetInventorySlotCount should fail"), Inventory->GetInventorySlotCount(), 20);

	Inventory->AddInventorySlots(10);
	TestEqual(TEXT("Client direct AddInventorySlots should fail"), Inventory->GetInventorySlotCount(), 20);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ClientDirectAddItemByTagFailsTest,
	"NormalInventory.Inventory.ClientDirectAddItemByTagFails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ClientDirectAddItemByTagFailsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}

	APawn* Pawn = World->SpawnActor<APawn>();
	UNI_InventoryBaseComponent* Inventory =
		NewObject<UNI_InventoryBaseComponent>(Pawn);
	Inventory->RegisterComponent();
	Inventory->SetStorageMode(ENI_InventoryStorageMode::Lightweight);

	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());
	if (!ItemTag.IsValid())
	{
		World->DestroyWorld(false);
		return true;
	}

	Pawn->SetRole(ROLE_AutonomousProxy);
	TestFalse(TEXT("Pawn HasAuthority is false on client role"),
		Pawn->HasAuthority());

	const FNI_InventoryOperationResult ClientResult =
		Inventory->TryAddItemByTag(ItemTag, 3);
	TestFalse(TEXT("Owning client direct TryAddItemByTag is rejected"),
		ClientResult.bSuccess);
	TestEqual(TEXT("Direct client add failure reason is NoAuthority"),
		static_cast<uint8>(ClientResult.FailureReason),
		static_cast<uint8>(ENI_InventoryOperationFailureReason::NoAuthority));
	TestEqual(TEXT("Direct client add does not change item count"),
		Inventory->GetItemCountByTag(ItemTag), 0);

	Pawn->SetRole(ROLE_Authority);

	const FNI_InventoryOperationResult AuthorityResult =
		Inventory->TryAddItemByTag(ItemTag, 3);
	TestTrue(TEXT("Authority trusted grant path still works"),
		AuthorityResult.bSuccess);
	TestEqual(TEXT("Authority add changes item count"),
		Inventory->GetItemCountByTag(ItemTag), 3);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemDefinitionBuildManifestPresentationFragmentsTest,
	"NormalInventory.Inventory.ItemDefinition.BuildManifestPresentationFragments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemDefinitionBuildManifestPresentationFragmentsTest::RunTest(
	const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());

	UNI_ItemDefinition* Definition = NewObject<UNI_ItemDefinition>();
	UTexture2D* Icon = NewObject<UTexture2D>();
	FNI_InventoryTestAccess::ApplyDefinitionFields(
		Definition,
		ItemTag,
		0,
		0);
	FNI_InventoryTestAccess::ApplyDefinitionPresentationFields(
		Definition,
		5,
		Icon);

	const FNI_ItemManifest Manifest = Definition->BuildManifest(3);
	const FNI_ImageFragment* ImageFragment =
		Manifest.GetFragment<FNI_ImageFragment>();
	const FNI_StackableFragment* StackableFragment =
		Manifest.GetFragment<FNI_StackableFragment>();

	TestNotNull(TEXT("BuildManifest injects image fragment from Definition.Icon"),
		ImageFragment);
	if (ImageFragment)
	{
		TestTrue(TEXT("Image fragment has standard tag"),
			ImageFragment->GetFragmentTag().MatchesTagExact(
				FragmentTags::ImageFragment.GetTag()));
		TestEqual(TEXT("Image fragment uses Definition.Icon"),
			ImageFragment->GetIconSoft().Get(),
			Icon);
	}

	TestNotNull(TEXT("BuildManifest injects stackable fragment from MaxStackSize"),
		StackableFragment);
	if (StackableFragment)
	{
		TestTrue(TEXT("Stackable fragment has standard tag"),
			StackableFragment->GetFragmentTag().MatchesTagExact(
				FragmentTags::StackableFragment.GetTag()));
		TestEqual(TEXT("Stackable max stack from Definition"),
			StackableFragment->GetMaxStackSize(),
			5);
		TestEqual(TEXT("Stackable count from requested stack"),
			StackableFragment->GetStackCount(),
			3);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_SelectedHotbarFallbackUsesInventoryListTest,
	"NormalInventory.Inventory.Hotbar.SelectedFallbackUsesInventoryList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_SelectedHotbarFallbackUsesInventoryListTest::RunTest(
	const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}

	APawn* Pawn = World->SpawnActor<APawn>();
	UNI_InventoryBaseComponent* Inventory =
		NewObject<UNI_InventoryBaseComponent>(Pawn);
	Inventory->RegisterComponent();
	Inventory->SetStorageMode(ENI_InventoryStorageMode::Itemized);

	const FGameplayTag ItemTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	UNI_ItemComponent* ItemComponent = NewItemComponent(ItemTag);
	const FNI_InventoryOperationResult AddResult =
		Inventory->TryAddItem(ItemComponent);
	TestTrue(TEXT("Item can be added to authority inventory"), AddResult.bSuccess);

	UNI_InventoryItem* SelectedItem = Inventory->GetSelectedHotbarItem();
	TestNotNull(TEXT("Selected hotbar item falls back to inventory list without UI grid"),
		SelectedItem);
	if (SelectedItem)
	{
		TestTrue(TEXT("Selected item tag matches added item"),
			SelectedItem->GetItemTypeTag().MatchesTagExact(ItemTag));

		const FNI_InventoryOperationResult RemoveResult =
			Inventory->TryRemoveItemInstanceStack(SelectedItem, 1);
		TestTrue(TEXT("Selected item can be removed through public API"),
			RemoveResult.bSuccess);
		TestNull(TEXT("Selected hotbar item clears after selected item removal"),
			Inventory->GetSelectedHotbarItem());
	}

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_MultiplayerOwnerOnlyAndInteractionIsolationTest,
	"NormalInventory.Inventory.Multiplayer.OwnerOnlyAndInteractionIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_MultiplayerOwnerOnlyAndInteractionIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	// 创建两个 PlayerController 作为两端玩家的代表
	APlayerController* PC_A = World->SpawnActor<APlayerController>();
	APlayerController* PC_B = World->SpawnActor<APlayerController>();

	APawn* Pawn_A = World->SpawnActor<APawn>();
	APawn* Pawn_B = World->SpawnActor<APawn>();

	Pawn_A->SetOwner(PC_A);
	Pawn_B->SetOwner(PC_B);

	UNI_InventoryBaseComponent* Inventory_A = NewObject<UNI_InventoryBaseComponent>(Pawn_A);
	UNI_InventoryBaseComponent* Inventory_B = NewObject<UNI_InventoryBaseComponent>(Pawn_B);

	Inventory_A->RegisterComponent();
	Inventory_B->RegisterComponent();

	// 1. 验证没有进行交互建立时，B 无法访问 A 的库存
	TestFalse(TEXT("Player B cannot access Player A's inventory when no interaction is active"),
		Inventory_B->CanAccessInventoryForInteraction(Inventory_A));

	// 2. 模拟 A 开启了与某个第三方的交互（比如场景中的箱子 Chest）
	AActor* Chest = World->SpawnActor<APawn>(); // 模拟箱子
	UNI_InventoryBaseComponent* ChestInventory = NewObject<UNI_InventoryBaseComponent>(Chest);
	ChestInventory->RegisterComponent();

	ChestInventory->SetInteractionPermissions(true, true, true);
	ChestInventory->SetAllowExternalInteraction(true);

	// A 与 Chest 开始交互
	Inventory_A->BeginInventoryInteraction(Chest);

	// A 可以访问 ChestInventory
	TestTrue(TEXT("Player A can access Chest inventory during active interaction"),
		Inventory_A->CanAccessInventoryForInteraction(ChestInventory));

	// 但是玩家 B 并没有与 Chest 交互，B 应该无法访问 ChestInventory
	TestFalse(TEXT("Player B cannot access Chest inventory when they have no active interaction"),
		Inventory_B->CanAccessInventoryForInteraction(ChestInventory));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ExternalInventoryTemporaryOwnerTest,
	"NormalInventory.Inventory.Multiplayer.ExternalInventoryTemporaryOwner",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ExternalInventoryTemporaryOwnerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}

	APlayerController* PlayerController = World->SpawnActor<APlayerController>();
	APawn* PlayerPawn = World->SpawnActor<APawn>();
	AActor* ChestActor = World->SpawnActor<AActor>();
	AActor* OriginalOwner = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("PlayerController"), PlayerController) ||
		!TestNotNull(TEXT("PlayerPawn"), PlayerPawn) ||
		!TestNotNull(TEXT("ChestActor"), ChestActor) ||
		!TestNotNull(TEXT("OriginalOwner"), OriginalOwner))
	{
		World->DestroyWorld(false);
		return false;
	}

	PlayerController->Possess(PlayerPawn);
	PlayerPawn->SetOwner(PlayerController);
	ChestActor->SetOwner(OriginalOwner);

	UNI_InventoryBaseComponent* PlayerInventory =
		NewObject<UNI_InventoryBaseComponent>(PlayerPawn);
	UNI_InventoryBaseComponent* ChestInventory =
		NewObject<UNI_InventoryBaseComponent>(ChestActor);
	if (!TestNotNull(TEXT("PlayerInventory"), PlayerInventory) ||
		!TestNotNull(TEXT("ChestInventory"), ChestInventory))
	{
		World->DestroyWorld(false);
		return false;
	}

	PlayerInventory->RegisterComponent();
	ChestInventory->RegisterComponent();
	PlayerPawn->AddInstanceComponent(PlayerInventory);
	ChestActor->AddInstanceComponent(ChestInventory);

	ChestInventory->SetInteractionPermissions(true, true, true);
	ChestInventory->SetAllowExternalInteraction(true);

	TestTrue(TEXT("Player can begin external inventory interaction"),
		PlayerInventory->TryBeginInventoryInteraction(ChestActor));
	TestTrue(TEXT("External inventory owner is temporarily assigned to the player's controller"),
		ChestActor->GetOwner() == PlayerController);
	TestTrue(TEXT("Player can access the chest while interaction lock is active"),
		PlayerInventory->CanAccessInventoryForInteraction(ChestInventory));

	PlayerInventory->EndInventoryInteraction();
	TestTrue(TEXT("External inventory owner is restored when interaction ends"),
		ChestActor->GetOwner() == OriginalOwner);
	TestFalse(TEXT("Player cannot access the chest after interaction ends"),
		PlayerInventory->CanAccessInventoryForInteraction(ChestInventory));

	World->DestroyWorld(false);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_SaveGameCaptureClearsStaleInventoriesTest,
	"NormalInventory.SaveGame.CaptureFromWorldClearsStaleInventories",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_SaveGameCaptureClearsStaleInventoriesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}

	UNI_SaveGame* Save = NewObject<UNI_SaveGame>(GEngine);
	if (!TestNotNull(TEXT("SaveGame"), Save))
	{
		World->DestroyWorld(false);
		return false;
	}

	FNI_InventorySaveData StaleInventory;
	StaleInventory.InventoryId = FName(TEXT("StaleInventory"));
	Save->Inventories.Add(StaleInventory);

	const int32 CapturedCount = Save->CaptureInventoriesFromWorld(World, false);
	TestEqual(TEXT("No inventories captured"), CapturedCount, 0);
	TestEqual(TEXT("Stale inventory data cleared"), Save->Inventories.Num(), 0);

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
