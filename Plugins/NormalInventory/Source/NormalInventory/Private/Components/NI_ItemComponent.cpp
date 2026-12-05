// Copyright @Xilan

#include "Components/NI_ItemComponent.h"
#include "GameFramework/Actor.h"
#include "Data/NI_ItemDefinition.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_GameplayTags.h"
#include "Net/UnrealNetwork.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Subsystems/NI_PickupPersistenceSubsystem.h"

UNI_ItemComponent::UNI_ItemComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	PickupMessage = TEXT("Pick up something");
}

void UNI_ItemComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* OwnerActor = GetOwner();
	if (IsValid(OwnerActor) && !bHasInitialSpawnLocation)
	{
		InitialSpawnLocation = OwnerActor->GetActorLocation();
		bHasInitialSpawnLocation = true;
	}

	if (!IsValid(OwnerActor)) return;
	if (!OwnerActor->HasAuthority())
	{
		if (ItemManifest.GetItemTypeTag().IsValid()) ItemManifestChanged.Broadcast();
		return;
	}

	if (UWorld* World = OwnerActor->GetWorld())
	{
		if (UNI_PickupPersistenceSubsystem* PickupPersistence =
			World->GetSubsystem<UNI_PickupPersistenceSubsystem>())
		{
			if (PickupPersistence->IsActorRecordedPickedUp(OwnerActor))
			{
				OwnerActor->Destroy();
				return;
			}

			const int32 RemainingQty = PickupPersistence->GetRemainingPickupQuantity(OwnerActor);
			if (RemainingQty > 0)
			{
				int32 MaxAllowedStack = RemainingQty;
				if (ItemManifest.GetItemTypeTag().IsValid())
				{
					if (ItemManifest.RequiresSingleInstanceStack())
					{
						MaxAllowedStack = 1;
					}
					else if (const FNI_StackableFragment* StackFrag = ItemManifest.GetFragment<FNI_StackableFragment>())
					{
						MaxAllowedStack = FMath::Max(1, StackFrag->GetMaxStackSize());
					}
					else if (const UNI_ItemDefinition* Def = ItemManifest.GetItemDefinition().LoadSynchronous())
					{
						MaxAllowedStack = FMath::Max(1, Def->GetMaxStackSize());
					}
				}
				const int32 ClampedRemaining = FMath::Clamp(RemainingQty, 1, FMath::Max(1, MaxAllowedStack));
				SetPickupQuantity(ClampedRemaining);
				if (ItemManifest.GetItemTypeTag().IsValid())
				{
					if (FNI_StackableFragment* Stackable = ItemManifest.GetMutableFragmentNoMutationMark<FNI_StackableFragment>())
					{
						Stackable->SetStackCount(ClampedRemaining);
					}
					ItemManifest.SetTotalStackCount(ClampedRemaining);
				}
			}
		}
	}

	if (!ItemManifest.GetItemTypeTag().IsValid() && !ItemDefinition.IsNull())
	{
		if (const UNI_ItemDefinition* Definition = ItemDefinition.LoadSynchronous())
		{
			const int32 SafePickupQuantity = FMath::Clamp(
				GetPickupQuantity(), 1, Definition->GetMaxStackSize());
			PickupQuantity = SafePickupQuantity;
			ItemManifest = Definition->BuildManifest(SafePickupQuantity);
		}
	}
	else if (ItemManifest.GetItemTypeTag().IsValid())
	{
		const UNI_ItemDefinition* Definition = !ItemManifest.GetItemDefinition().IsNull()
			? ItemManifest.GetItemDefinition().LoadSynchronous()
			: (!ItemDefinition.IsNull() ? ItemDefinition.LoadSynchronous() : UNI_ItemRegistrySubsystem::FindDefinition(this, ItemManifest.GetItemTypeTag()));
		if (IsValid(Definition))
		{
			if (ItemManifest.GetItemDefinition().IsNull())
			{
				ItemManifest.SetItemDefinition(const_cast<UNI_ItemDefinition*>(Definition));
			}
			const FNI_ItemManifest DefManifest = Definition->BuildManifest(1);
			if (!ItemManifest.GetFragment<FNI_ContainerFragment>())
			{
				if (const FNI_ContainerFragment* DefContainer = DefManifest.GetFragment<FNI_ContainerFragment>())
				{
					ItemManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_ContainerFragment>(*DefContainer));
				}
			}
			if (!ItemManifest.GetFragment<FNI_ImageFragment>())
			{
				if (const FNI_ImageFragment* DefImage = DefManifest.GetFragment<FNI_ImageFragment>())
				{
					ItemManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_ImageFragment>(*DefImage));
				}
			}
			if (!ItemManifest.FindFragmentByTag(FragmentTags::ItemNameFragment.GetTag()))
			{
				if (const FNI_TextFragment* DefName = DefManifest.GetFragmentByTag<FNI_TextFragment>(FragmentTags::ItemNameFragment.GetTag()))
				{
					ItemManifest.SetFragmentByTag(FragmentTags::ItemNameFragment.GetTag(),
						TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(*DefName), true, false);
				}
			}
		}

		int32 MaxAllowedStack = 1;
		if (!ItemManifest.RequiresSingleInstanceStack())
		{
			if (const FNI_StackableFragment* StackFrag = ItemManifest.GetFragment<FNI_StackableFragment>())
			{
				MaxAllowedStack = FMath::Max(1, StackFrag->GetMaxStackSize());
			}
			else if (IsValid(Definition))
			{
				MaxAllowedStack = FMath::Max(1, Definition->GetMaxStackSize());
			}
			else
			{
				MaxAllowedStack = FMath::Max(1, GetPickupQuantity());
			}
		}
		const int32 SafePickupQuantity = FMath::Clamp(GetPickupQuantity(), 1, MaxAllowedStack);
		PickupQuantity = SafePickupQuantity;
		if (ItemManifest.GetTotalStackCount() != SafePickupQuantity)
		{
			if (FNI_StackableFragment* Stackable = ItemManifest.GetMutableFragmentNoMutationMark<FNI_StackableFragment>())
			{
				Stackable->SetStackCount(SafePickupQuantity);
			}
			ItemManifest.SetTotalStackCount(SafePickupQuantity);
		}
	}

	ItemManifestChanged.Broadcast();
}

void UNI_ItemComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ThisClass, ItemManifest);
	DOREPLIFETIME(ThisClass, PickupQuantity);
}

void UNI_ItemComponent::SetPickupQuantity(int32 InQuantity)
{
	if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor) && !OwnerActor->HasAuthority()) return;
	PickupQuantity = FMath::Max(1, InQuantity);
}

void UNI_ItemComponent::InitItemManifest(FNI_ItemManifest CopyOfManifest)
{
	if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor) && !OwnerActor->HasAuthority()) return;
	ItemManifest = MoveTemp(CopyOfManifest);
	PickupQuantity = FMath::Max(1, ItemManifest.GetTotalStackCount());
	ItemManifestChanged.Broadcast();
}

void UNI_ItemComponent::OnRep_ItemManifest()
{
	ItemManifestChanged.Broadcast();
}

void UNI_ItemComponent::Pickup()
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return;

	if (UWorld* World = OwnerActor->GetWorld())
	{
		if (UNI_PickupPersistenceSubsystem* PickupPersistence =
			World->GetSubsystem<UNI_PickupPersistenceSubsystem>())
		{
			PickupPersistence->RecordPickedUpActor(OwnerActor);
		}
	}

	OwnerActor->Destroy();
}
