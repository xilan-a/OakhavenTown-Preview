// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "NI_GridType.generated.h"

class UNI_InventoryItem;

UENUM(BlueprintType)
enum class ENI_ItemCategory : uint8
{
	Consumable,
	Craftable,
	BuildAsset,
	None
};

UENUM(BlueprintType)
enum class ENI_ItemQuality : uint8
{
	Common = 0 UMETA(DisplayName = "Common"),
	Uncommon = 1 UMETA(DisplayName = "Uncommon"),
	Rare = 2 UMETA(DisplayName = "Rare"),
	Epic = 3 UMETA(DisplayName = "Epic"),
	Legendary = 4 UMETA(DisplayName = "Legendary"),
	Mythic = 5 UMETA(DisplayName = "Mythic")
};

USTRUCT()
struct FNI_SlotAvailability
{
	GENERATED_BODY()

	FNI_SlotAvailability() {}
	FNI_SlotAvailability(int32 ItemIndex, int32 Room, bool bHasItem) :Index(ItemIndex), AmountToFill(Room), bItemAtIndex(bHasItem) {}

	int32 Index{ INDEX_NONE };
	int32 AmountToFill{ 0 };
	bool bItemAtIndex{ false };
};

USTRUCT()
struct FNI_SlotAvailabilityResult
{
	GENERATED_BODY()

	FNI_SlotAvailabilityResult() {}

	TWeakObjectPtr<UNI_InventoryItem> Item;
	int32 TotalRoomToFill{ 0 };
	int32 Remainder{ 0 };
	bool bStackable{ false };
	TArray<FNI_SlotAvailability> SlotAvailabilities;
};

USTRUCT(BlueprintType)
struct FNI_TileParameters
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Inventory",
		meta = (ToolTip = "格子坐标。用于把鼠标或 Canvas 位置转换为库存网格中的行列坐标。"))
	FIntPoint TileCoordinats{};

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Inventory",
		meta = (ToolTip = "格子一维索引。由行列坐标换算得到，用于访问库存 Slot。"))
	int32 TileIndex{ INDEX_NONE };
};

USTRUCT()
struct FNI_SpaceQueryResult
{
	GENERATED_BODY()

	bool bHasSpace{ false };

	bool bFilterRejected{ false };

	TWeakObjectPtr<UNI_InventoryItem> ValidItem = nullptr;

	int32 UpperLeftIndex{ INDEX_NONE };
};
