// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "GameFramework/Character.h"
#include "Interfaces/SDQ_DialogueInteractableInterface.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "SDQ_ExampleNPC.generated.h"

class USDQ_DialogueComponent;
class USDQ_DialogueInteractionComponent;

USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_ExampleNPCInventoryEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC Info|Inventory", meta = (Categories = "Item,GameItems,Quest"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC Info|Inventory", meta = (ClampMin = "0"))
	int32 Quantity = 0;
};

UCLASS()
class SIMPLEDIALOGUE_QUEST_API ASDQ_ExampleNPC : public ACharacter, public ISDQ_DialogueInteractableInterface, public ISDQ_NarrativeInventoryInterface
{
	GENERATED_BODY()

public:
	ASDQ_ExampleNPC();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** ISDQ_DialogueInteractableInterface Implementation */
	virtual bool SDQ_CanStartDialogue_Implementation(AActor* Interactor) const override;
	virtual void SDQ_StartDialogue_Implementation(AActor* Interactor) override;
	virtual FText SDQ_GetDialogueInteractionHint_Implementation(AActor* Interactor) const override;

	/** Non-shadowing C++ convenience helpers dispatching through UE interface execution */
	bool CanStartDialogue(AActor* Interactor) const
	{
		return ISDQ_DialogueInteractableInterface::Execute_SDQ_CanStartDialogue(const_cast<ASDQ_ExampleNPC*>(this), Interactor);
	}
	void StartDialogue(AActor* Interactor)
	{
		ISDQ_DialogueInteractableInterface::Execute_SDQ_StartDialogue(this, Interactor);
	}
	FText GetDialogueInteractionHint(AActor* Interactor) const
	{
		return ISDQ_DialogueInteractableInterface::Execute_SDQ_GetDialogueInteractionHint(const_cast<ASDQ_ExampleNPC*>(this), Interactor);
	}

	/** Returns the NPC's unique identifying tag. */
	UFUNCTION(BlueprintPure, Category = "NPC Info")
	const FGameplayTag& GetNPCTag() const { return NPCTag; }

	/** ISDQ_NarrativeInventoryInterface Implementation */
	virtual bool SDQ_HasItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const override;
	virtual bool SDQ_CanAddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const override;
	virtual void SDQ_AddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) override;
	virtual bool SDQ_TryAddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) override;
	virtual void SDQ_RemoveItem_Implementation(FGameplayTag ItemTag, int32 Quantity) override;
	virtual bool SDQ_TryRemoveItem_Implementation(FGameplayTag ItemTag, int32 Quantity) override;
	virtual int32 SDQ_GetItemCount_Implementation(FGameplayTag ItemTag) const override;

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostInitializeComponents() override;

protected:
	virtual void BeginPlay() override;

	void SyncNPCTagToDialogueComponent();
	void SyncReplicatedInventoryFromMap();

	UFUNCTION()
	void OnRep_NPCTag();

	UFUNCTION()
	void OnRep_ReplicatedNPCInventory();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USDQ_DialogueComponent> DialogueComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USDQ_DialogueInteractionComponent> DialogueInteractionComponent;

	/** Unique tag identifying this NPC, used for Relationship system */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_NPCTag, Category = "NPC Info", meta = (Categories = "NPC"))
	FGameplayTag NPCTag;

	/** Fallback inventory used only when this NPC has no external inventory component. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC Info|Inventory", meta = (Categories = "Item,GameItems,Quest"))
	TMap<FGameplayTag, int32> NPCInventory;

	/** Replicated mirror of NPCInventory for multiplayer client condition/UI visibility. */
	UPROPERTY(ReplicatedUsing = OnRep_ReplicatedNPCInventory)
	TArray<FSDQ_ExampleNPCInventoryEntry> ReplicatedNPCInventory;
};
