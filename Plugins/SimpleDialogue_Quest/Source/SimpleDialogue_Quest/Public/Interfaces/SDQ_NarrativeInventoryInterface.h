// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "GameplayTagContainer.h"
#include "SDQ_NarrativeInventoryInterface.generated.h"

UENUM(BlueprintType)
enum class ESDQ_InventoryTarget : uint8
{
	Player UMETA(DisplayName = "Player (Interactor)"),
	NPC UMETA(DisplayName = "NPC (Self)")
};

// This class does not need to be modified.
UINTERFACE(MinimalAPI, BlueprintType)
class USDQ_NarrativeInventoryInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * Interface for connecting the Narrative/Quest system with an Inventory & Economy system.
 * By using this interface, SimpleDialogue_Quest remains decoupled from any specific Inventory plugin.
 *
 * To use: Implement this interface in your PlayerController, Character, or a dedicated Pawn.
 */
class SIMPLEDIALOGUE_QUEST_API ISDQ_NarrativeInventoryInterface
{
	GENERATED_BODY()

public:
	/**
	 * Checks if the actor has a specific quantity of an item identified by a GameplayTag.
	 * @param ItemTag - The tag identifying the item.
	 * @param Quantity - The required amount.
	 * @return true if the actor has at least the required quantity.
	 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Inventory")
	bool SDQ_HasItem(FGameplayTag ItemTag, int32 Quantity) const;
	virtual bool SDQ_HasItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const { return false; }

	/**
	 * Adds a specific quantity of an item to the actor's inventory.
	 * @param ItemTag - The tag identifying the item to give.
	 * @param Quantity - The amount to give.
	 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Inventory")
	void SDQ_AddItem(FGameplayTag ItemTag, int32 Quantity);
	virtual void SDQ_AddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) {}

	/**
	 * Removes a specific quantity of an item from the actor's inventory.
	 * @param ItemTag - The tag identifying the item to remove.
	 * @param Quantity - The amount to remove.
	 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Inventory")
	void SDQ_RemoveItem(FGameplayTag ItemTag, int32 Quantity);
	virtual void SDQ_RemoveItem_Implementation(FGameplayTag ItemTag, int32 Quantity) {}

	/**
	 * Optional fallible add entry point. Defaults to preflight SDQ_CanAddItem + SDQ_AddItem for
	 * full backward compatibility with existing C++ and Blueprint implementations.
	 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Inventory")
	bool SDQ_TryAddItem(FGameplayTag ItemTag, int32 Quantity);
	virtual bool SDQ_TryAddItem_Implementation(FGameplayTag ItemTag, int32 Quantity)
	{
		if (!ItemTag.IsValid() || Quantity <= 0) return false;
		if (UObject* SelfObj = Cast<UObject>(this))
		{
			if (!Execute_SDQ_CanAddItem(SelfObj, ItemTag, Quantity)) return false;
			Execute_SDQ_AddItem(SelfObj, ItemTag, Quantity);
			return true;
		}
		if (!SDQ_CanAddItem_Implementation(ItemTag, Quantity)) return false;
		SDQ_AddItem_Implementation(ItemTag, Quantity);
		return true;
	}

	/**
	 * Optional fallible remove entry point. Defaults to preflight SDQ_HasItem + SDQ_RemoveItem
	 * and verifies decrement when SDQ_GetItemCount is implemented.
	 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Inventory")
	bool SDQ_TryRemoveItem(FGameplayTag ItemTag, int32 Quantity);
	virtual bool SDQ_TryRemoveItem_Implementation(FGameplayTag ItemTag, int32 Quantity)
	{
		if (!ItemTag.IsValid() || Quantity <= 0) return false;
		if (UObject* SelfObj = Cast<UObject>(this))
		{
			if (!Execute_SDQ_HasItem(SelfObj, ItemTag, Quantity)) return false;
			const int32 CountBefore = Execute_SDQ_GetItemCount(SelfObj, ItemTag);
			Execute_SDQ_RemoveItem(SelfObj, ItemTag, Quantity);
			if (CountBefore >= Quantity)
			{
				const int32 CountAfter = Execute_SDQ_GetItemCount(SelfObj, ItemTag);
				return CountAfter <= CountBefore - Quantity;
			}
			return true;
		}
		if (!SDQ_HasItem_Implementation(ItemTag, Quantity)) return false;
		const int32 CountBefore = SDQ_GetItemCount_Implementation(ItemTag);
		SDQ_RemoveItem_Implementation(ItemTag, Quantity);
		if (CountBefore >= Quantity)
		{
			const int32 CountAfter = SDQ_GetItemCount_Implementation(ItemTag);
			return CountAfter <= CountBefore - Quantity;
		}
		return true;
	}

	/**
	 * Checks if the inventory has enough space/capacity to add the specified quantity.
	 * Used for action execution preflight checks.
	 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Inventory")
	bool SDQ_CanAddItem(FGameplayTag ItemTag, int32 Quantity) const;
	virtual bool SDQ_CanAddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const { return true; }

	/**
	 * Gets the current count of a specific item in the inventory.
	 * Used for quest collect item objectives.
	 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Inventory")
	int32 SDQ_GetItemCount(FGameplayTag ItemTag) const;
	virtual int32 SDQ_GetItemCount_Implementation(FGameplayTag ItemTag) const { return 0; }

	/**
	 * Gets the current amount of money/currency.
	 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Economy")
	int64 SDQ_GetMoney() const;
	virtual int64 SDQ_GetMoney_Implementation() const { return 0; }

	/**
	 * Checks if the actor has at least the required amount of money/currency.
	 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Economy")
	bool SDQ_HasMoney(int64 Amount) const;
	virtual bool SDQ_HasMoney_Implementation(int64 Amount) const
	{
		if (const UObject* SelfObj = Cast<UObject>(this)) return Execute_SDQ_GetMoney(SelfObj) >= Amount;
		return SDQ_GetMoney_Implementation() >= Amount;
	}

	/**
	 * Modifies money/currency by Delta (positive = add, negative = remove).
	 * @return true if modification was successful.
	 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Economy")
	bool SDQ_ModifyMoney(int64 Delta);
	virtual bool SDQ_ModifyMoney_Implementation(int64 Delta) { return false; }

	/**
	 * 安全双路分发辅助函数：先校验 IsValid 与接口实现，再统一通过 Execute_* 分发至 C++ 或蓝图实现。
	 */
	static inline bool HasBlueprintImplementation(const UObject* O, FName FuncName)
	{
		if (!IsValid(O) || !O->GetClass()->ImplementsInterface(USDQ_NarrativeInventoryInterface::StaticClass())) return false;
		if (const UFunction* Func = O->FindFunction(FuncName)) return Func->Script.Num() > 0;
		return false;
	}

	static inline bool SafeHasItem(const UObject* O, FGameplayTag ItemTag, int32 Quantity)
	{
		if (!IsValid(O) || !ItemTag.IsValid() || Quantity <= 0) return false;
		if (!O->GetClass()->ImplementsInterface(USDQ_NarrativeInventoryInterface::StaticClass())) return false;
		return Execute_SDQ_HasItem(O, ItemTag, Quantity);
	}

	static inline bool SafeAddItem(UObject* O, FGameplayTag ItemTag, int32 Quantity)
	{
		if (!IsValid(O) || !ItemTag.IsValid() || Quantity <= 0) return false;
		if (!O->GetClass()->ImplementsInterface(USDQ_NarrativeInventoryInterface::StaticClass())) return false;
		return Execute_SDQ_TryAddItem(O, ItemTag, Quantity);
	}

	static inline bool SafeRemoveItem(UObject* O, FGameplayTag ItemTag, int32 Quantity)
	{
		if (!IsValid(O) || !ItemTag.IsValid() || Quantity <= 0) return false;
		if (!O->GetClass()->ImplementsInterface(USDQ_NarrativeInventoryInterface::StaticClass())) return false;
		return Execute_SDQ_TryRemoveItem(O, ItemTag, Quantity);
	}

	static inline bool SafeCanAddItem(const UObject* O, FGameplayTag ItemTag, int32 Quantity)
	{
		if (!IsValid(O) || !ItemTag.IsValid() || Quantity <= 0) return false;
		if (!O->GetClass()->ImplementsInterface(USDQ_NarrativeInventoryInterface::StaticClass())) return false;
		return Execute_SDQ_CanAddItem(O, ItemTag, Quantity);
	}

	static inline int32 SafeGetItemCount(const UObject* O, FGameplayTag ItemTag)
	{
		if (!IsValid(O) || !ItemTag.IsValid()) return 0;
		if (!O->GetClass()->ImplementsInterface(USDQ_NarrativeInventoryInterface::StaticClass())) return 0;
		return Execute_SDQ_GetItemCount(O, ItemTag);
	}

	static inline int64 SafeGetMoney(const UObject* O)
	{
		if (!IsValid(O)) return 0;
		if (!O->GetClass()->ImplementsInterface(USDQ_NarrativeInventoryInterface::StaticClass())) return 0;
		return Execute_SDQ_GetMoney(O);
	}

	static inline bool SafeHasMoney(const UObject* O, int64 Amount)
	{
		if (!IsValid(O)) return false;
		if (!O->GetClass()->ImplementsInterface(USDQ_NarrativeInventoryInterface::StaticClass())) return false;
		return Execute_SDQ_HasMoney(O, Amount);
	}

	static inline bool SafeModifyMoney(UObject* O, int64 Delta)
	{
		if (!IsValid(O)) return false;
		if (!O->GetClass()->ImplementsInterface(USDQ_NarrativeInventoryInterface::StaticClass())) return false;
		return Execute_SDQ_ModifyMoney(O, Delta);
	}
};
