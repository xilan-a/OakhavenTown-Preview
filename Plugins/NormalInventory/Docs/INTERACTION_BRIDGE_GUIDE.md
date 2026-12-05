# NormalInventory (NI) — External System & Interaction Bridge Guide

## 1. Design Philosophy: Unidirectional Dependency & Zero Project-Plugin Coupling

`NormalInventory` (`NI`) is engineered as a standalone, domain-agnostic inventory and item data foundation. Its runtime module (`NormalInventory`) depends on Unreal's engine plugin **`GameplayAbilities`** (privately, for `FNI_GameplayEventConsumeModifier`), and has **zero** compile-time dependencies on external project gameplay plugins (`ExampleInteraction`, `CoreCombat`, `CoreGAS`, `HomelandBuilder`, `OmniCodex`).

Whenever an external plugin or the host game module (`Cooker`) integrates with `NormalInventory`, dependencies **always point inward toward `NormalInventory`** (or toward `NormalInventoryEditor` for editor-only workbench extensions):

```mermaid
flowchart LR
    subgraph Core["NormalInventory Plugin"]
        NI["NormalInventory (Runtime Core)"]
        NIEd["NormalInventoryEditor (Editor Workbench - PostEngineInit)"]
        NILevel["NormalInventoryLevel (Showcase & Default EI Bridge)"]
    end

    GAS["GameplayAbilities (Engine Plugin)"]
    EI["ExampleInteraction"]
    CCB["CoreCombat / CoreCombatEditor"]
    HB["HomelandBuilder / HomelandBuilderEditor"]
    OC["OmniCodex / OmniCodexEditor"]
    Cooker["Host Game (Cooker / CookerEditor)"]

    NI --> GAS
    NILevel --> NI
    NILevel --> EI
    NILevel --> GAS
    CCB --> NI
    CCB --> NIEd
    HB --> NI
    HB --> NIEd
    OC --> NI
    OC --> NIEd
    Cooker --> NI
    Cooker --> NIEd
```

---

## 2. Bridging World Interaction (`ExampleInteraction` ↔ `NormalInventory`)

### 2.1 How `NormalInventoryLevel` Bridges `ExampleInteraction`

World actors in `NormalInventory` (`ANI_ItemBaseActor` for floor pickups, `ANI_InventoryInteractableActor` for chests/containers/shops) interact through the hexagonal port `INI_InventoryInteractionAdapter` (`Ports/NI_InventoryInteractionAdapter.h`).

In `NormalInventoryLevel` (or in your host game module if `NormalInventoryLevel` is stripped out for production), two `UEI_InteractableComponent` subclasses under `NormalInventoryLevel/Public/Actors/` implement the bridge:

- **`UNI_PickupInteractionComponent` (`Actors/NI_PickupInteractionComponent.h`)**:
  - Attaches to `ANI_ItemBaseActor`.
  - Reads item metadata and stack count from `UNI_ItemComponent` (`Components/NI_ItemComponent.h`) and handles local-only hover highlight (`if (!bIsLocal) return;`) via `UNI_HighLightStaticMesh` (`Components/NI_HighLightStaticMesh.h`).
  - On authoritative server interaction (`OnInteract` with `!bIsLocal && GetOwner()->HasAuthority()`), resolves the interactor's `UNI_InventoryBaseComponent` and delegates pickup to `InventoryComp->TryAddItem(ItemComp)`, which handles stack insertion, `UNI_PickupPersistenceSubsystem` persistence recording, and floor pickup actor cleanup.
- **`UNI_InventoryInteractionComponent` (`Actors/NI_InventoryInteractionComponent.h`)**:
  - Unified interaction component for both **Container/Chest** and **Shop** actors (`ANI_InventoryInteractableActor`).
  - In `BeginPlay()`, propagates `bEnableExternalInventoryInteraction`, `bMarkInventoryAsShop`, and shop rules when `bAutoConfigureShopInventory` is enabled.
  - On authoritative server interaction (`!bIsLocal && GetOwner()->HasAuthority()`), resolves the interactor's `UNI_InventoryBaseComponent` and calls `InteractorInventory->TryBeginInventoryInteraction(GetOwner())`, which establishes the exclusive lock/session, updates subobject replication conditions, and syncs the client UI (`UNI_SpatialInventoryWidget` in Container or Shop mode).

### 2.2 Compilable C++ Example: Custom Project Container Bridge

```cpp
// MyProjectInventoryInteractionComponent.h
#pragma once

#include "CoreMinimal.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Ports/NI_InventoryInteractionAdapter.h"
#include "MyProjectInventoryInteractionComponent.generated.h"

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class UMyProjectInventoryInteractionComponent : public UEI_InteractableComponent, public INI_InventoryInteractionAdapter
{
	GENERATED_BODY()

public:
	//~ Begin INI_InventoryInteractionAdapter
	virtual bool IsInteractionActive() const override { return UEI_InteractableComponent::IsInteractionActive(); }
	virtual void SetInteractionActiveAuthority(bool bActive) override { UEI_InteractableComponent::SetInteractionActiveAuthority(bActive); }
	virtual float GetInteractionPriority() const override { return static_cast<float>(UEI_InteractableComponent::GetInteractionPriority()); }
	//~ End INI_InventoryInteractionAdapter

	virtual void BeginPlay() override
	{
		Super::BeginPlay();
		OnInteract.AddUniqueDynamic(this, &ThisClass::HandleInteract);
	}

protected:
	UFUNCTION()
	void HandleInteract(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal)
	{
		if (bIsLocal) return; // Authoritative mutations execute on server only
		if (!GetOwner() || !GetOwner()->HasAuthority()) return;
		if (!IsValid(Interactor)) return;

		AActor* InteractorActor = Interactor->GetOwner();
		if (!IsValid(InteractorActor)) return;

		UNI_InventoryBaseComponent* InteractorInv = InteractorActor->FindComponentByClass<UNI_InventoryBaseComponent>();
		if (!IsValid(InteractorInv))
		{
			if (APawn* Pawn = Cast<APawn>(InteractorActor))
			{
				if (APlayerController* PC = Cast<APlayerController>(Pawn->GetController()))
				{
					InteractorInv = PC->FindComponentByClass<UNI_InventoryBaseComponent>();
				}
			}
		}
		if (!IsValid(InteractorInv)) return;

		InteractorInv->TryBeginInventoryInteraction(GetOwner());
	}
};
```

---

## 3. Bridging Equipment & Item Use (`INI_EquipmentProviderInterface` & `INI_ItemUseHandlerInterface`)

Both `INI_EquipmentProviderInterface` (`Ports/NI_EquipmentProviderInterface.h`) and `INI_ItemUseHandlerInterface` (`Ports/NI_ItemUseHandlerInterface.h`) are **pure C++ interfaces** (`meta = (CannotImplementInterfaceInBlueprint)`). Do **not** append `_Implementation` to their method names.

When a player equips, unequips, or uses an item through `UNI_InventoryBaseComponent`, the inventory component resolves the provider via `UNI_InventoryStatics::ResolveEquipmentProvider` / `ResolveItemUseHandler` across the owner chain (`Pawn`, `PlayerController`, components).

### 3.1 Compilable C++ Example: Implementing Both Pure C++ Ports on a Character

```cpp
// MyCharacter.h
#pragma once

#include "CoreMinimal.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "GameFramework/Character.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "Ports/NI_ItemUseHandlerInterface.h"
#include "Types/NI_EquipmentTypes.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_ItemManifest.h"
#include "MyCharacter.generated.h"

UCLASS()
class AMyCharacter : public ACharacter, public INI_EquipmentProviderInterface, public INI_ItemUseHandlerInterface
{
	GENERATED_BODY()

public:
	//~ Begin INI_EquipmentProviderInterface
	virtual bool CanEquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const override
	{
		if (!SlotTag.IsValid() || !Manifest.GetItemTypeTag().IsValid())
		{
			OutFailureTag = NI::Equipment::Failure::SlotMismatch.GetTag();
			return false;
		}
		return SlotTag.MatchesTagExact(Equipment::Slot::MainHand.GetTag());
	}

	virtual FNI_EquipmentOperationResult EquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest) override
	{
		FNI_EquipmentOperationResult Result;
		Result.SlotTag = SlotTag;
		if (!HasAuthority()) return Result;

		if (const FNI_ItemManifest* Existing = EquippedSlots.Find(SlotTag))
		{
			Result.DisplacedManifest = *Existing;
		}

		EquippedSlots.Add(SlotTag, Manifest);
		if (SlotTag.MatchesTagExact(Equipment::Slot::MainHand.GetTag()))
		{
			if (UNI_HeldItemVisualComponent* HeldVisual = FindComponentByClass<UNI_HeldItemVisualComponent>())
			{
				HeldVisual->SetHeldItemTag(Manifest.GetItemTypeTag());
			}
		}

		Result.bSuccess = true;
		return Result;
	}

	virtual FNI_EquipmentOperationResult UnequipItem(AActor* TargetActor, const FGameplayTag& SlotTag) override
	{
		FNI_EquipmentOperationResult Result;
		Result.SlotTag = SlotTag;
		if (!HasAuthority()) return Result;

		if (FNI_ItemManifest Existing; EquippedSlots.RemoveAndCopyValue(SlotTag, Existing))
		{
			Result.DisplacedManifest = Existing;
			if (SlotTag.MatchesTagExact(Equipment::Slot::MainHand.GetTag()))
			{
				if (UNI_HeldItemVisualComponent* HeldVisual = FindComponentByClass<UNI_HeldItemVisualComponent>())
				{
					HeldVisual->ClearHeldItem();
				}
			}
			Result.bSuccess = true;
		}
		return Result;
	}

	virtual bool GetEquippedItemManifest(AActor* TargetActor, const FGameplayTag& SlotTag, FNI_ItemManifest& OutManifest) const override
	{
		const FNI_ItemManifest* Found = EquippedSlots.Find(SlotTag);
		if (!Found) return false;
		OutManifest = *Found;
		return true;
	}

	virtual void GetAllEquippedSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const override
	{
		EquippedSlots.GetKeys(OutSlots);
	}

	virtual void GetSupportedEquipmentSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const override
	{
		OutSlots = { Equipment::Slot::MainHand.GetTag() };
	}
	//~ End INI_EquipmentProviderInterface

	//~ Begin INI_ItemUseHandlerInterface
	virtual bool CanUseItem(AActor* User, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const override
	{
		if (!Manifest.GetItemTypeTag().IsValid())
		{
			OutFailureTag = NI::ItemUse::Failure::NotConsumable.GetTag();
			return false;
		}
		return Manifest.GetFragmentOfType<FNI_ConsumableFragment>() != nullptr;
	}

	virtual bool UseItem(AActor* User, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) override
	{
		if (!HasAuthority()) return false;
		if (!CanUseItem(User, Manifest, OutFailureTag)) return false;
		// Execute custom consumption logic or delegate to a non-const copy of FNI_ConsumableFragment::OnConsume
		return true;
	}
	//~ End INI_ItemUseHandlerInterface

private:
	UPROPERTY(Transient, meta = (Categories = "Equipment.Slot"))
	TMap<FGameplayTag, FNI_ItemManifest> EquippedSlots;
};
```

---

## 4. Bridging External Gameplay Domains (`CoreCombat`, `HomelandBuilder`, `OmniCodex`)

### 4.1 `CoreCombat` (`CCB`) Ammunition & Weapon Resource Bridge

`CoreCombat` queries magazine and reserve ammunition through `ICCB_CombatResourceProvider` (`UCCB_InventoryResourceBridge`). In `CoreCombatEditor`, `FCCB_CombatItemEditorSection` (`Plugins/CoreCombat/Source/CoreCombatEditor/Public/Workbench/CCB_CombatItemEditorSection.h`) inspects `UNI_ItemDefinition` and `FNI_ItemFragment` (`#include "Data/NI_ItemDefinition.h"`, `#include "Types/NI_ItemFragment.h"`) to bind weapon definitions and ammo tags without coupling `NormalInventory` to combat rules.

### 4.2 `HomelandBuilder` (`HB` / `HBF` / `HBT`) Building Backpack & Farming Bridge

`HomelandBuilder` defines its own abstract `IHB_InventoryAdapter` port and implements `FHB_NormalInventoryAdapter` (`Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Components/Submodules/HB_NormalInventoryAdapter.cpp`) and `UHB_BuildBackpackBridge` (`Private/Solvers/HB_BuildBackpackBridge.cpp`):

- Resolves the dedicated `BuildingBackpack` (`UNI_InventoryBaseComponent` in `Lightweight` storage mode with explicit `PersistentInventoryId`) separately from the player's main `Itemized` inventory.
- Defines domain-specific fragments such as `FHBF_FertilizerFragment : public FNI_ItemFragment` (`Plugins/HomelandBuilder/Source/HomelandBuilder/Public/Types/HBF_FertilizerFragment.h`) by inheriting directly from `FNI_ItemFragment` (`#include "Types/NI_ItemFragment.h"`).
- Executes atomic material deductions and cancellation refunds for template construction orders (`UHBT_TemplateAuthorityService`).

### 4.3 `OmniCodex` (`OC`) Item Subclass & Discovery Bridge

In `Source/Cooker/CookerGameItem/C_GameItem.h`, the host project subclasses `UNI_InventoryItem` (`#include "Data/NI_InventoryItem.h"`) and implements `IOC_CodexDisplayableInterface`:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Data/NI_InventoryItem.h"
#include "OC_CodexDisplayableInterface.h"
#include "C_GameItem.generated.h"

UCLASS(Blueprintable, BlueprintType)
class COOKER_API UC_GameItem : public UNI_InventoryItem, public IOC_CodexDisplayableInterface
{
	GENERATED_BODY()
	// Associates OmniCodex entry metadata with runtime inventory items
};
```

---

## 5. Extending the Modular Item Workbench (`INI_ItemEditorSectionProvider`)

`NormalInventoryEditor` (`LoadingPhase = PostEngineInit`) provides a pluggable multi-section workbench for `UNI_ItemDefinition` assets. External editor modules (`CookerEditor`, `CoreCombatEditor`, `HomelandBuilderEditor`, `OmniCodexEditor`) register custom domain tabs by implementing `INI_ItemEditorSectionProvider` (`#include "Workbench/NI_ItemEditorSectionProvider.h"`).

`ENI_ItemEditorSectionState` defines four status badges (`NI_ItemEditorSectionProvider.h`): **`Ready`**, **`Incomplete`**, **`Warning`**, and **`Unavailable`**.

### 5.1 Registered Workbench Section Providers Across the Project

| Editor Module | Provider Class | Section ID | Sort Order | Purpose |
|---|---|---|---|---|
| `CoreCombatEditor` | `FCCB_CombatItemEditorSection` | `CCB.Combat` | `100` | Weapon definition linking, attack input bindings, and ammo consumer inspection |
| `CookerEditor` | `FC_RestaurantItemEditorSection` | `Cooker.Restaurant` | `200` | Dish & ingredient fragment authoring (`FC_RtDishFragment`, `FC_RtIngredientFragment`) |
| `HomelandBuilderEditor` | `FHB_BuildingItemSectionProvider` | `HB.BuildingAndTemplate` | `250` | Building asset (`UBuildingAssetDefinition`) and template linkage |
| `HomelandBuilderEditor` | `FHBF_FarmingItemSectionProvider` | `Farming` | `300` | Seed-to-plant (`UHBF_PlantAssetDefinition`) and fertilizer fragment authoring |
| `OmniCodexEditor` | `FOC_CodexItemEditorSectionProvider` | `OC.Codex` | `400` | One-click `UOC_CodexEntryData` generation and duplicate-link prevention |

### 5.2 Compilable C++ Example: Registering a Custom Workbench Section Provider

```cpp
// 1. Implement INI_ItemEditorSectionProvider
#pragma once

#include "CoreMinimal.h"
#include "Widgets/Text/STextBlock.h"
#include "Workbench/NI_ItemEditorSectionProvider.h"

class FMyCustomItemEditorSection final : public INI_ItemEditorSectionProvider
{
public:
	virtual FName GetSectionId() const override { return TEXT("MyModule.CustomSection"); }
	virtual FText GetDisplayName() const override { return INVTEXT("Custom Domain"); }
	virtual FText GetDescription() const override { return INVTEXT("Domain-specific item settings."); }
	virtual int32 GetSortOrder() const override { return 350; }

	// Optional: suppress generic associated-asset tabs for DataAsset classes handled here
	virtual void GetHandledAssetClasses(TArray<TSubclassOf<UDataAsset>>& OutClasses) const override {}

	// Optional: participate in unified UNI_ItemDefinition data validation
	virtual void ValidateSection(const UNI_ItemDefinition* InItemDef, FDataValidationContext& ValidationContext) const override {}

	virtual FNI_ItemEditorSectionStatus GetStatus(const FNI_ItemEditorSectionContext& Context) const override
	{
		FNI_ItemEditorSectionStatus Status;
		Status.State = Context.ItemDefinition.IsValid()
			? ENI_ItemEditorSectionState::Ready
			: ENI_ItemEditorSectionState::Unavailable;
		return Status;
	}

	virtual TSharedRef<SWidget> BuildSectionWidget(const FNI_ItemEditorSectionContext& Context) override
	{
		return SNew(STextBlock).Text(INVTEXT("Custom Workbench Section Content"));
	}
};

// 2. Register in your Editor Module's StartupModule() and unregister in ShutdownModule():
#include "NormalInventoryEditor.h"

void FMyCustomEditorModule::StartupModule()
{
	SectionProvider = MakeShared<FMyCustomItemEditorSection>();
	INormalInventoryEditorModule::Get().RegisterItemEditorSection(SectionProvider.ToSharedRef());
}

void FMyCustomEditorModule::ShutdownModule()
{
	if (INormalInventoryEditorModule::IsAvailable() && SectionProvider.IsValid())
	{
		INormalInventoryEditorModule::Get().UnregisterItemEditorSection(SectionProvider->GetSectionId());
	}
	SectionProvider.Reset();
}
```
