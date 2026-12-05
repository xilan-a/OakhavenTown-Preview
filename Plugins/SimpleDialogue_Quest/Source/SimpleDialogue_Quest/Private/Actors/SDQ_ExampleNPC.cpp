// Copyright @Xilan

#include "Actors/SDQ_ExampleNPC.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_DialogueInteractionComponent.h"
#include "Net/UnrealNetwork.h"

ASDQ_ExampleNPC::ASDQ_ExampleNPC()
{
	PrimaryActorTick.bCanEverTick = false;
	DialogueComponent = CreateDefaultSubobject<USDQ_DialogueComponent>(TEXT("DialogueComponent"));
	DialogueInteractionComponent = CreateDefaultSubobject<USDQ_DialogueInteractionComponent>(TEXT("DialogueInteractionComponent"));
	if (USceneComponent* RootScene = GetRootComponent())
	{
		DialogueInteractionComponent->SetupAttachment(RootScene);
	}
	SyncNPCTagToDialogueComponent();
}

void ASDQ_ExampleNPC::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASDQ_ExampleNPC, NPCTag);
	DOREPLIFETIME(ASDQ_ExampleNPC, ReplicatedNPCInventory);
}

void ASDQ_ExampleNPC::SyncNPCTagToDialogueComponent()
{
	if (!DialogueComponent) return;
	if (NPCTag.IsValid()) DialogueComponent->NPCTag = NPCTag;
	else if (DialogueComponent->NPCTag.IsValid()) NPCTag = DialogueComponent->NPCTag;
}

void ASDQ_ExampleNPC::SyncReplicatedInventoryFromMap()
{
	ReplicatedNPCInventory.Reset();
	ReplicatedNPCInventory.Reserve(NPCInventory.Num());
	for (const TPair<FGameplayTag, int32>& Pair : NPCInventory)
	{
		if (!Pair.Key.IsValid() || Pair.Value <= 0) continue;
		FSDQ_ExampleNPCInventoryEntry& Entry = ReplicatedNPCInventory.AddDefaulted_GetRef();
		Entry.ItemTag = Pair.Key;
		Entry.Quantity = Pair.Value;
	}
}

void ASDQ_ExampleNPC::OnRep_NPCTag()
{
	SyncNPCTagToDialogueComponent();
}

void ASDQ_ExampleNPC::OnRep_ReplicatedNPCInventory()
{
	NPCInventory.Reset();
	for (const FSDQ_ExampleNPCInventoryEntry& Entry : ReplicatedNPCInventory)
	{
		if (!Entry.ItemTag.IsValid() || Entry.Quantity <= 0) continue;
		NPCInventory.Add(Entry.ItemTag, Entry.Quantity);
	}
}

void ASDQ_ExampleNPC::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SyncNPCTagToDialogueComponent();
}

void ASDQ_ExampleNPC::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	SyncNPCTagToDialogueComponent();
}

void ASDQ_ExampleNPC::BeginPlay()
{
	SyncNPCTagToDialogueComponent();
	Super::BeginPlay();

	if (HasAuthority()) SyncReplicatedInventoryFromMap();
	if (IsValid(DialogueComponent)) DialogueComponent->RestoreDialogueStateFromSubsystem();
}

bool ASDQ_ExampleNPC::SDQ_CanStartDialogue_Implementation(AActor* Interactor) const
{
	if (!IsValid(DialogueInteractionComponent)) return false;
	return ISDQ_DialogueInteractableInterface::Execute_SDQ_CanStartDialogue(DialogueInteractionComponent, Interactor);
}

void ASDQ_ExampleNPC::SDQ_StartDialogue_Implementation(AActor* Interactor)
{
	if (!IsValid(DialogueInteractionComponent)) return;
	DialogueInteractionComponent->TriggerDialogue(Interactor);
}

FText ASDQ_ExampleNPC::SDQ_GetDialogueInteractionHint_Implementation(AActor* Interactor) const
{
	if (IsValid(DialogueInteractionComponent)) return ISDQ_DialogueInteractableInterface::Execute_SDQ_GetDialogueInteractionHint(DialogueInteractionComponent, Interactor);
	return NSLOCTEXT("SDQ_Narrative", "DefaultTalkHint", "Talk");
}

bool ASDQ_ExampleNPC::SDQ_HasItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const
{
	if (!ItemTag.IsValid() || Quantity <= 0) return false;
	const int32* FoundQuantity = NPCInventory.Find(ItemTag);
	return FoundQuantity && (*FoundQuantity >= Quantity);
}

bool ASDQ_ExampleNPC::SDQ_CanAddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const
{
	if (!ItemTag.IsValid() || Quantity <= 0) return false;
	const int32 Existing = SDQ_GetItemCount_Implementation(ItemTag);
	const int64 NewQuantity = static_cast<int64>(Existing) + static_cast<int64>(Quantity);
	return NewQuantity <= MAX_int32;
}

void ASDQ_ExampleNPC::SDQ_AddItem_Implementation(FGameplayTag ItemTag, int32 Quantity)
{
	SDQ_TryAddItem_Implementation(ItemTag, Quantity);
}

bool ASDQ_ExampleNPC::SDQ_TryAddItem_Implementation(FGameplayTag ItemTag, int32 Quantity)
{
	if (!HasAuthority()) return false;
	if (!ItemTag.IsValid() || Quantity <= 0) return false;

	int32& CurrentQuantity = NPCInventory.FindOrAdd(ItemTag, 0);
	const int64 NewQuantity = static_cast<int64>(CurrentQuantity) + static_cast<int64>(Quantity);
	if (NewQuantity > MAX_int32) return false;

	CurrentQuantity = static_cast<int32>(NewQuantity);
	SyncReplicatedInventoryFromMap();
	ForceNetUpdate();
	return true;
}

void ASDQ_ExampleNPC::SDQ_RemoveItem_Implementation(FGameplayTag ItemTag, int32 Quantity)
{
	SDQ_TryRemoveItem_Implementation(ItemTag, Quantity);
}

bool ASDQ_ExampleNPC::SDQ_TryRemoveItem_Implementation(FGameplayTag ItemTag, int32 Quantity)
{
	if (!HasAuthority()) return false;
	if (!ItemTag.IsValid() || Quantity <= 0) return false;

	int32* CurrentQuantity = NPCInventory.Find(ItemTag);
	if (!CurrentQuantity || *CurrentQuantity < Quantity) return false;

	*CurrentQuantity -= Quantity;
	if (*CurrentQuantity <= 0) NPCInventory.Remove(ItemTag);
	SyncReplicatedInventoryFromMap();
	ForceNetUpdate();
	return true;
}

int32 ASDQ_ExampleNPC::SDQ_GetItemCount_Implementation(FGameplayTag ItemTag) const
{
	if (!ItemTag.IsValid()) return 0;
	if (const int32* FoundQuantity = NPCInventory.Find(ItemTag)) return *FoundQuantity;
	return 0;
}
