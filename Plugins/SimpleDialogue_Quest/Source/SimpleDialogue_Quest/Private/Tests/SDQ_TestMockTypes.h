// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/LocalPlayer.h"
#include "GameplayTagContainer.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "SDQ_TestMockTypes.generated.h"

/**
 * Lightweight transient mock inventory & economy component for SDQ automation tests.
 * Supports deterministic item counts, stack capacity limits, and int64 currency bounds.
 */
UCLASS(Transient, Hidden, NotBlueprintable)
class USDQ_TestInventoryComponent : public UActorComponent, public ISDQ_NarrativeInventoryInterface
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient, meta = (Categories = "Item,GameItems,Quest"))
	TMap<FGameplayTag, int32> Items;

	UPROPERTY(Transient)
	int64 Money = 0;

	UPROPERTY(Transient)
	int32 MaxPerItemCapacity = MAX_int32;

	virtual bool SDQ_HasItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const override
	{
		if (!ItemTag.IsValid() || Quantity <= 0) return false;
		return Items.FindRef(ItemTag) >= Quantity;
	}

	virtual int32 SDQ_GetItemCount_Implementation(FGameplayTag ItemTag) const override
	{
		if (!ItemTag.IsValid()) return 0;
		return Items.FindRef(ItemTag);
	}

	virtual bool SDQ_CanAddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const override
	{
		if (!ItemTag.IsValid() || Quantity <= 0) return false;
		const int64 Projected = static_cast<int64>(Items.FindRef(ItemTag)) + static_cast<int64>(Quantity);
		return Projected <= static_cast<int64>(MaxPerItemCapacity);
	}

	virtual void SDQ_AddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) override
	{
		if (!ItemTag.IsValid() || Quantity <= 0) return;
		if (!SDQ_CanAddItem_Implementation(ItemTag, Quantity)) return;
		Items.FindOrAdd(ItemTag) += Quantity;
	}

	virtual void SDQ_RemoveItem_Implementation(FGameplayTag ItemTag, int32 Quantity) override
	{
		if (!ItemTag.IsValid() || Quantity <= 0) return;
		int32* Existing = Items.Find(ItemTag);
		if (!Existing || *Existing < Quantity) return;
		*Existing -= Quantity;
		if (*Existing <= 0) Items.Remove(ItemTag);
	}

	virtual int64 SDQ_GetMoney_Implementation() const override
	{
		return Money;
	}

	virtual bool SDQ_ModifyMoney_Implementation(int64 Delta) override
	{
		if (Delta < 0 && Money < -Delta) return false;
		if (Delta > 0 && Money > MAX_int64 - Delta) return false;
		Money += Delta;
		return true;
	}
};

/**
 * Headless-safe ULocalPlayer subclass for split-screen save ID isolation tests
 * without requiring a Slate GameViewportClient in -NullRHI commandlet runs.
 */
UCLASS(Transient, Hidden, NotBlueprintable)
class USDQ_TestLocalPlayer : public ULocalPlayer
{
	GENERATED_BODY()

public:
	int32 OverrideLocalPlayerIndex = 0;

	virtual int32 GetLocalPlayerIndex() const override
	{
		return OverrideLocalPlayerIndex;
	}
};
