# NormalInventory (NI) — Architecture & Developer Navigation Guide

## 1. 3-Module Architecture Overview

`NormalInventory` (`NI`) is structured as a strict 3-module Unreal Engine 5.9 plugin designed for server-authoritative multiplayer inventory, 1D indexed slot storage (`Itemized` & `Lightweight` modes), equipment slots, external/portable container sessions, shops, and modular item authoring:

| Module | Type | Loading Phase | Purpose & Dependency / Strip-Out Contract |
|---|---|---|---|
| **`NormalInventory`** | `Runtime` | `Default` | **Single Production Runtime Core.** Contains all hexagonal ports (`Ports/`), value types & fragments (`Types/`), primary item definitions & runtime item UObjects (`Data/`), global configuration (`Settings/`), save/migration structs (`SaveGame/`), stateless solvers (`Solvers/`), GameInstance/World subsystems (`Subsystems/`), authoritative inventory, pickup, highlight & held-item components (`Components/`), world pickup/container actors (`Actors/`), and UMG widgets (`UI/`). Public dependencies: `Core`, `CoreUObject`, `DeveloperSettings`, `Engine`, `GameplayTags`, `NetCore`, `SlateCore`, `StructUtils`, `UMG`. Private dependencies: `AssetRegistry`, `Slate`, `InputCore`, **`GameplayAbilities`** (used by `FNI_GameplayEventConsumeModifier` to dispatch GAS gameplay events). Has **zero** dependencies on `ExampleInteraction`, `EnhancedInput`, `CoreGAS`, `CoreCombat`, `HomelandBuilder`, or `OmniCodex`. |
| **`NormalInventoryEditor`** | `Editor` | **`PostEngineInit`** | **Modular Item Definition Workbench & Bilingual Tooling.** Provides the custom `UNI_ItemDefinition` asset editor (`FNI_ItemDefinitionEditorToolkit`, `SNI_ItemDefinitionEditor`), external section plugin registry (`INI_ItemEditorSectionProvider`), and EN/ZH property localization (`FNI_EditorLoc`). Automatically excluded in packaged builds; can also be removed without affecting runtime `NormalInventory`. |
| **`NormalInventoryLevel`** | `Runtime` | `Default` | **Showcase Proving Grounds & Default `ExampleInteraction` Bridge.** Houses the interactive showcase level framework (`ANI_DemoGameMode`, `ANI_DemoCharacter`, `ANI_DemoPlayerController`), station signboards (`ANI_DemoStationSignActor` / `UNI_DemoSignboardWidget`), QA control center (`UNI_DemoControlCenterWidget`), and `ExampleInteraction` bridge components (`UNI_InventoryInteractionComponent`, `UNI_PickupInteractionComponent`). Depends on `NormalInventory`, `ExampleInteraction`, `GameplayAbilities`, `EnhancedInput`, and `ApplicationCore`. **Can be cleanly stripped from `NormalInventory.uplugin` in production projects** that implement their own project-level interaction bridge (at which point `ExampleInteraction` can also be removed from `.uplugin`). |

### Dependency Graph

```mermaid
flowchart TD
    NormalInventory["NormalInventory (Runtime Core - Depends on GameplayAbilities; Zero Project Plugin Coupling)"]
    NormalInventoryEditor["NormalInventoryEditor (Editor - PostEngineInit, Modular Item Workbench)"]
    NormalInventoryLevel["NormalInventoryLevel (Runtime - Showcase & EI Bridge, Strip-Out Ready)"]
    GameplayAbilities["GameplayAbilities (Engine Plugin - Required by Runtime Core)"]
    ExampleInteraction["ExampleInteraction (External Plugin - Required by NormalInventoryLevel)"]

    NormalInventory --> GameplayAbilities
    NormalInventoryEditor --> NormalInventory
    NormalInventoryLevel --> NormalInventory
    NormalInventoryLevel --> ExampleInteraction
    NormalInventoryLevel --> GameplayAbilities
```

---

## 2. Module Folder Layout

Every module organizes headers and sources cleanly under `Public/` and `Private/` (with automated test suites under `Private/Tests/`).

### 2.1 `Source/NormalInventory` (`Public/` & `Private/`)

| Subdirectory | Responsibility | Key Classes & Headers |
|---|---|---|
| **`Ports/`** | Pure C++ hexagonal architecture ports (`CannotImplementInterfaceInBlueprint`) | `NI_EquipmentProviderInterface.h` (`INI_EquipmentProviderInterface`), `NI_ItemUseHandlerInterface.h` (`INI_ItemUseHandlerInterface`), `NI_InventoryInteractionAdapter.h` (`INI_InventoryInteractionAdapter`) |
| **`Types/`** | Pure structs, enums, native GameplayTags, fragments, manifests, FastArray entries, and command types | `NI_GameplayTags.h` (`GameItems::*`, `NI::*`, `Equipment::Slot::*`, `GameplayEvent::Potion::Heal`, `FragmentTags::*`), `NI_GridType.h`, `NI_EquipmentTypes.h`, `NI_InventoryCommandTypes.h` (`FNI_InventoryCommandId`, `FNI_InventoryCommand`, `ENI_InventoryCommandType`, `FNI_PredictedSlotOverride`, `FNI_PendingCommandPrediction`), `NI_InventoryData.h` (`FNI_InventoryEntry`, `FNI_InventoryFastArray`, `FNI_LightweightItemEntry`, `FNI_SlotFilterRule`, `ENI_InventoryStorageMode`), `NI_ItemFragment.h` (`FNI_ItemFragment` hierarchy), `NI_ItemInstanceId.h`, `NI_ItemManifest.h` (`FNI_ItemManifest`), `NI_ItemStateTypes.h` |
| **`Data/`** | Primary Data Assets (`UPrimaryDataAsset`) and runtime replicated `UObject` item instances | `NI_ItemDefinition.h` (`UNI_ItemDefinition`), `NI_InventoryItem.h` (`UNI_InventoryItem`) |
| **`Settings/`** | Dual-Core global configuration hub (`UDeveloperSettings` saved to `DefaultGame.ini` + optional `UPrimaryDataAsset`) & feature toggles | `NI_DeveloperSettings.h` (`UNI_DeveloperSettings`, alias `UNI_InventorySettings`), `NI_ConfigDataAsset.h` (`UNI_ConfigDataAsset`, `FNI_FeatureConfig`) |
| **`SaveGame/`** | Serialization structs, `USaveGame` containers, Lost & Found records, and schema migration helpers | `NI_SaveGame.h` (`UNI_SaveGame`), `NI_InventorySaveData.h` (`FNI_InventorySaveData`, `FNI_InventoryItemSaveData`, `FNI_LostAndFoundEntry`) |
| **`Solvers/`** | Stateless helpers for inventory lookup, widget clamping/grid math, async icon loading, and CJK-safe font resolution | `NI_InventoryStatics.h` (`UNI_InventoryStatics`), `NI_WidgetUtils.h` (`UNI_WidgetUtils`), `NI_InventoryIconLoader.h` (`NI_InventoryIconLoader`), `NI_FontUtils.h` (`FNI_FontUtils`) |
| **`Subsystems/`** | `UGameInstanceSubsystem` for O(1) item definition registry/preloading and `UWorldSubsystem` for world pickup persistence | `NI_ItemRegistrySubsystem.h` (`UNI_ItemRegistrySubsystem` : `UGameInstanceSubsystem`), `NI_PickupPersistenceSubsystem.h` (`UNI_PickupPersistenceSubsystem` : `UWorldSubsystem`) |
| **`Components/`** | Authoritative inventory container, world item payload, held-item visual attachment, and highlightable static mesh components | `NI_InventoryBaseComponent.h` (`UNI_InventoryBaseComponent`), `NI_ItemComponent.h` (`UNI_ItemComponent`), `NI_HeldItemVisualComponent.h` (`UNI_HeldItemVisualComponent`), `NI_HighLightStaticMesh.h` (`UNI_HighLightStaticMesh`) |
| **`Actors/`** | Runtime world pickup actors, world container/shop actors, and dynamic portable container actors | `NI_ItemBaseActor.h` (`ANI_ItemBaseActor`), `NI_InventoryInteractableActor.h` (`ANI_InventoryInteractableActor`), `NI_PortableContainerActor.h` (`ANI_PortableContainerActor`) |
| **`UI/`** | 1D-slot grid view, unified spatial backpack/container/shop widget, hotbar, equipment slot, hover drag preview, tooltip composite, and split/action popup UMG widgets | `NI_InventoryBaseWidget.h`, `NI_SpatialInventoryWidget.h` (hosts Player Backpack, External Container, and Shop views), `NI_InventoryGrid.h`, `NI_InventorySlot.h`, `NI_HotbarWidget.h`, `NI_EquipmentSlotWidget.h`, `NI_HoverItem.h`, `NI_ItemDescription.h`, `NI_ItemPopUp.h`, `NI_SlottedItems.h`, `NI_CompositeBase.h`, `NI_Composite.h`, `NI_Leaf.h`, `NI_Leaf_Image.h`, `NI_Leaf_LabeledValue.h`, `NI_Leaf_Text.h` |
| **`Tests/`** (`Private/Tests/` only) | Core runtime, settings/feature-toggle, replication, command idempotency, container/equipment, item state, save migration, hardening, and comprehensive review regression tests | `NI_AAA_ArchitectureTests.cpp`, `NI_SettingsAndFeatureToggleTests.cpp`, `NI_InventoryAutomationTests.cpp`, `NI_InventoryCommandIdempotencyTests.cpp`, `NI_ContainerAndEquipmentTests.cpp`, `NI_ItemStateAutomationTests.cpp`, `NI_InventorySaveMigrationTests.cpp`, `NI_ItemInstanceMigrationTests.cpp`, `NI_DataDrivenPickupAutomationTests.cpp`, `NI_AdvancedFeaturesTests.cpp`, `NI_DeepReviewFixAutomationTests.cpp`, `NI_DeepReviewHardeningTests.cpp`, `NI_ComprehensiveReviewFixTests.cpp` |

### 2.2 `Source/NormalInventoryEditor` (`Public/` & `Private/`)

| Subdirectory | Responsibility | Key Classes & Files |
|---|---|---|
| **`Workbench/`** | Modular `UNI_ItemDefinition` editor toolkit, Slate workbench, property filter, and external section provider interface | `NI_ItemEditorSectionProvider.h` (`INI_ItemEditorSectionProvider`, `FNI_ItemEditorSectionContext`, `FNI_ItemEditorSectionStatus`, `ENI_ItemEditorSectionState`, `FNI_ItemEditorPropertyFilter`), `AssetDefinition_NI_ItemDefinition.h`, `NI_ItemDefinitionEditorToolkit.h`, `SNI_ItemDefinitionEditor.h` |
| **`Localization/`** | Bilingual EN/ZH property & category localization engine for the Item Workbench | `NI_EditorLoc.h` (`FNI_EditorLoc`), `NI_EditorLocTypes.h` (`ENI_EditorLanguage`, `FNI_EditorLocRow`) |
| **`Tests/`** (`Private/Tests/` only) | Editor workbench registration, section status, and toolkit lifecycle automation tests | `NI_ItemDefinitionEditorTests.cpp`, `NI_ItemDefinitionEditorToolkitTests.cpp` |

### 2.3 `Source/NormalInventoryLevel` (`Public/` & `Private/`)

| Subdirectory | Responsibility | Key Classes & Files |
|---|---|---|
| **`Framework/`** | Showcase level GameMode, Character, and PlayerController implementing `INI_EquipmentProviderInterface` and `INI_ItemUseHandlerInterface` | `NI_DemoGameMode.h` (`ANI_DemoGameMode`), `NI_DemoCharacter.h` (`ANI_DemoCharacter`), `NI_DemoPlayerController.h` (`ANI_DemoPlayerController`) |
| **`Actors/`** | In-world showcase station signboards (including `UNI_DemoSignboardWidget`) and `ExampleInteraction` bridge components for containers, shops, and floor pickups | `NI_DemoStationSignActor.h` (`ANI_DemoStationSignActor`, `UNI_DemoSignboardWidget`), `NI_InventoryInteractionComponent.h` (`UNI_InventoryInteractionComponent`), `NI_PickupInteractionComponent.h` (`UNI_PickupInteractionComponent`) |
| **`UI/`** | Showcase QA control center widget | `NI_DemoControlCenterWidget.h` (`UNI_DemoControlCenterWidget`) |
| **`Tests/`** (`Private/Tests/` only) | Read-only demo verification tests (`NormalInventory.DemoLevel.*`) and disabled opt-in asset/map generators (`NormalInventoryTools.DemoLevel.Setup*`) | `NI_DemoLevelAutomationTests.cpp` |

---

## 3. Storage Model, Multiplayer Authority & Optimistic Prediction Pipeline

### 3.1 1D Indexed Slot Model & Dual Storage Modes

`UNI_InventoryBaseComponent` operates on a **1D indexed slot array** (`InventorySlotCount`, zero-based `SlotIndex`, rendered visually into columns/rows by `UNI_InventoryGrid`) with two storage modes (`ENI_InventoryStorageMode`):

- **`Itemized`**: Stores per-slot `FNI_InventoryEntry` records in `FNI_InventoryFastArray` (`InventoryList`), each referencing a replicated `UNI_InventoryItem` subobject holding an `FNI_ItemManifest` (fragments for stackability, durability, magazine, container payload, price, consumable modifiers, visual/description metadata) and `FNI_ItemInstanceId`. Supports slot filter rules (`FNI_SlotFilterRule`), durability/ammo instance isolation, and hotbar selection (`SelectedHotbarIndex`).
- **`Lightweight`**: Stores compact `(FGameplayTag, int32 Count)` entries in `TArray<FNI_LightweightItemEntry>` (`LightweightItems`) for bulk crafting/building materials that do not require per-instance fragments or `UObject` subobjects.

### 3.2 Unified Command, Optimistic Prediction & Reconcile Pipeline

```mermaid
flowchart TD
    subgraph Client["Autonomous Client / UI Layer"]
        UIAction["Move / Split / Merge / Swap / Drop / Consume / Equip / Unequip / Buy / Sell / QuickTransfer / Sort"]
        GenCmd["SubmitInventoryCommand() -> Mint FNI_InventoryCommandId (SequenceNumber + ClientGuid)"]
        Optimistic["Apply Local Optimistic Snapshot (PendingPredictions / GetEffectiveSlotState)"]
        SendRPC["Server_ExecuteInventoryCommand(FNI_InventoryCommand)"]
        UIAction --> GenCmd --> Optimistic --> SendRPC
    end

    subgraph Server["Server Authority (HasAuthority())"]
        Idempotency["Command Idempotency Ledger Check (FNI_InventoryCommandId)"]
        Validate["Ownership, Interaction Lock, Distance/LOS, Slot Filter, Stack, Currency & Shop Rules"]
        Mutate["ExecuteInventoryCommand() -> Mutate FNI_InventoryFastArray / Replicated Subobjects & Increment ServerRevision"]
        ResultRPC["Client_OnInventoryCommandResult(FNI_InventoryTransactionResult)"]
        FastArrayRep["FastArray Delta Replication + Replicated Subobjects (COND_OwnerOnly / Active Interaction Session)"]
        SendRPC --> Idempotency
        Idempotency -->|New Command| Validate
        Idempotency -->|Duplicate Retry| ResultRPC
        Validate -->|Valid| Mutate
        Validate -->|Invalid| ResultRPC
        Mutate --> ResultRPC
        Mutate --> FastArrayRep
    end

    subgraph Reconcile["Client Reconcile & Presentation"]
        Prune["ReconcilePendingPredictions() -> Confirm or Rollback Rejected Slot Overrides"]
        RefreshUI["Broadcast OnInventoryViewChanged & OnInventoryTransactionCompleted -> Refresh UMG Grid / Hotbar / Equipment"]
        ResultRPC --> Prune --> RefreshUI
        FastArrayRep --> RefreshUI
    end
```

### Core Multiplayer Guarantees & Real RPC Surface

1. **Server Authority (`HasAuthority()`)**:
   - All authoritative mutations (`ExecuteInventoryCommand`, `TryAddItem`, `TryAddItemManifestAtomic`, `ApplyInventorySaveData`, equipment swaps, shop transactions, portable container open/close) execute strictly on the server.
   - Core client-to-server RPCs on `UNI_InventoryBaseComponent`:
     - `Server_ExecuteInventoryCommand(const FNI_InventoryCommand&)` (unified transactional command path covering `Move`, `Split`, `Merge`, `Swap`, `Drop`, `Consume`, `Equip`, `Unequip`, `Buy`, `Sell`, `QuickTransfer`, `Sort`, `Custom`)
     - `Server_DropItem`, `Server_ConsumeItem`, `Server_SetSelectedHotbarIndex`, `Server_SortInventory`, `Server_RefreshInteractionLockHeartbeat`, `Server_OpenItemContainer`, `Server_EndInventoryInteraction`
   - Server-to-client feedback RPCs:
     - `Client_OnInventoryCommandResult(const FNI_InventoryTransactionResult&)`, `Client_SyncInteractionSession(...)`, `Client_NoRoomInInventory()`, `Client_NotifyItemPickedUp(...)`.
2. **Command Idempotency (`FNI_InventoryCommandId`)**:
   - Client-initiated commands mint an `FNI_InventoryCommandId` (`int64 SequenceNumber` + `FGuid ClientGuid`).
   - The server caches recently executed command IDs in a bounded ledger so duplicate retries never double-execute trades, splits, drops, or purchases.
3. **Optimistic Client Prediction & Rollback Reconcile**:
   - Autonomous clients apply speculative slot overrides (`FNI_PendingCommandPrediction` / `FNI_PredictedSlotOverride`) read via `GetEffectiveSlotState()` for immediate drag-and-drop responsiveness.
   - Incoming `Client_OnInventoryCommandResult` and `ServerRevision` updates drive `ReconcilePendingPredictions()` to prune confirmed predictions or cleanly roll back rejected changes.
4. **Privacy, Exclusive Container Sessions & Replicated Subobjects**:
   - Player inventories replicate private contents strictly to their owning connection; external containers (chests, storage racks, portable bags, shops) manage interaction sessions via `InteractorInventory->TryBeginInventoryInteraction(TargetActor)` / `EndInventoryInteraction()`, enforcing spatial range, LOS, exclusive lock lease + heartbeat timeout (non-shop containers), and dynamic subobject replication conditions (`UpdateReplicatedSubObjectsCondition`).

---

## 4. Hexagonal Ports Contract (`Public/Ports/`)

`NormalInventory` decouples its core container runtime from character equipment visuals, custom item consumption effects, and world interaction frameworks via three **pure C++** hexagonal ports (`meta = (CannotImplementInterfaceInBlueprint)`):

- **`INI_EquipmentProviderInterface` (`Ports/NI_EquipmentProviderInterface.h`)**:
  - Pure virtual C++ contract implemented by the owning Character, Pawn, PlayerController, or component:
    - `CanEquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const`
    - `EquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest)` -> `FNI_EquipmentOperationResult`
    - `UnequipItem(AActor* TargetActor, const FGameplayTag& SlotTag)` -> `FNI_EquipmentOperationResult`
    - `GetEquippedItemManifest(AActor* TargetActor, const FGameplayTag& SlotTag, FNI_ItemManifest& OutManifest) const`
    - `GetAllEquippedSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const`
    - `GetSupportedEquipmentSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const` (default falls back to `GetAllEquippedSlots`)
- **`INI_ItemUseHandlerInterface` (`Ports/NI_ItemUseHandlerInterface.h`)**:
  - Pure virtual C++ contract for custom item consumption/activation:
    - `CanUseItem(AActor* User, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const`
    - `UseItem(AActor* User, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag)`
- **`INI_InventoryInteractionAdapter` (`Ports/NI_InventoryInteractionAdapter.h`)**:
  - Pure virtual C++ contract abstracting world interaction availability and priority so `NormalInventory` actors (`ANI_ItemBaseActor`, `ANI_InventoryInteractableActor`) never depend on `ExampleInteraction`:
    - `IsInteractionActive() const`
    - `SetInteractionActiveAuthority(bool bActive)`
    - `GetInteractionPriority() const`

For complete compilable C++ integration patterns bridging `NormalInventory` with `ExampleInteraction`, `CoreCombat`, `HomelandBuilder`, `OmniCodex`, and the `NormalInventoryEditor` Item Workbench, see [Docs/INTERACTION_BRIDGE_GUIDE.md](file:///<ProjectRoot>/Plugins/NormalInventory/Docs/INTERACTION_BRIDGE_GUIDE.md).

---

## 5. Automated Testing Quick Start

Run all read-only `NormalInventory` automation test suites via `UnrealEditor-Cmd.exe` (disk-writing demo asset/map generators live separately under `NormalInventoryTools.DemoLevel.Setup*` with `EAutomationTestFlags::Disabled` and are never executed by `NormalInventory`):

```bash
"<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" \
  "<ProjectRoot>/Cooker.uproject" \
  -ExecCmds="Automation RunTests NormalInventory; Quit" \
  -unattended -nopause -nullrhi -NoSplash -log -stdout \
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_ni.log"
```

For detailed test suite breakdowns (`NormalInventory`, `NormalInventory.Editor`, `NormalInventory.DemoLevel`, opt-in `NormalInventoryTools.DemoLevel`), CLI filters, and test authoring rules, see [Docs/AUTOMATION_TESTING_GUIDE.md](file:///<ProjectRoot>/Plugins/NormalInventory/Docs/AUTOMATION_TESTING_GUIDE.md).
