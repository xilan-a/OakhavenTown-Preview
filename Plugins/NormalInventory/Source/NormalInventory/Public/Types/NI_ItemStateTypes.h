// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "NI_ItemStateTypes.generated.h"

/** Defines how an item instance is expected to consume durability. */
UENUM(BlueprintType)
enum class ENI_DurabilityConsumptionMode : uint8
{
	Manual UMETA(DisplayName = "Manual"),
	PerUse UMETA(DisplayName = "Per Use"),
	OverTime UMETA(DisplayName = "Over Time")
};

/** Failure reasons shared by durability, magazine, and reload operations. */
UENUM(BlueprintType)
enum class ENI_ItemStateFailureReason : uint8
{
	None UMETA(DisplayName = "None"),
	NoAuthority UMETA(DisplayName = "No Authority"),
	InvalidItem UMETA(DisplayName = "Invalid Item"),
	RequiresItemizedInventory UMETA(DisplayName = "Requires Itemized Inventory"),
	MustBeSingleInstance UMETA(DisplayName = "Must Be Single Instance"),
	MissingDurability UMETA(DisplayName = "Missing Durability"),
	WrongDurabilityMode UMETA(DisplayName = "Wrong Durability Mode"),
	Depleted UMETA(DisplayName = "Depleted"),
	MissingMagazine UMETA(DisplayName = "Missing Magazine"),
	EmptyMagazine UMETA(DisplayName = "Empty Magazine"),
	InvalidAmmoTag UMETA(DisplayName = "Invalid Ammo Tag"),
	MagazineFull UMETA(DisplayName = "Magazine Full"),
	NoReserveAmmo UMETA(DisplayName = "No Reserve Ammo"),
	InvalidAmount UMETA(DisplayName = "Invalid Amount"),
	CommitFailed UMETA(DisplayName = "Commit Failed"),
	RollbackFailed UMETA(DisplayName = "Rollback Failed")
};

/** Result of one item use or durability-consumption transaction. */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_ItemUseResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	bool bSuccess = false;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	ENI_ItemStateFailureReason FailureReason = ENI_ItemStateFailureReason::None;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	int32 RoundsConsumed = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	float DurabilityConsumed = 0.0f;

	/** -1 when the item has no magazine fragment. */
	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	int32 RemainingRounds = -1;

	/** -1 when the item has no durability fragment. */
	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	float RemainingDurability = -1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	bool bItemRemoved = false;
};

/** Result of moving reserve ammunition into an item's magazine. */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_ItemReloadResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	bool bSuccess = false;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	ENI_ItemStateFailureReason FailureReason = ENI_ItemStateFailureReason::None;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	int32 RoundsLoaded = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	int32 CurrentRounds = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	int32 RemainingReserveRounds = 0;
};

/** Result of a use attempt that may replace an empty trigger pull with a reload. */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_ItemUseWithAutoReloadResult
{
	GENERATED_BODY()

	/** The original use result. Only bSuccess=true means gameplay use was committed. */
	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	FNI_ItemUseResult UseResult;

	/** True only when the original use failed because the magazine was empty. */
	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	bool bAutoReloadAttempted = false;

	/** Reload result when bAutoReloadAttempted is true. */
	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Item State")
	FNI_ItemReloadResult ReloadResult;
};
