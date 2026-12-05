# NormalInventory (NI) — Automation Testing Guide

## 1. Running Automation Tests via CLI (`UnrealEditor-Cmd.exe`)

All `NormalInventory` runtime, editor workbench, and showcase level verification tests are built with the Unreal Automation Testing framework (`#if WITH_DEV_AUTOMATION_TESTS`) and execute headlessly via `UnrealEditor-Cmd.exe` against transient worlds/packages **without mutating disk `.uasset`/`.umap` files**.

> **Note on Disk-Mutating Demo Asset/Map Generators:** The 3 procedural setup utilities that regenerate Demo `DataAsset`s, Blueprints, and `L_NormalInventory_Demo.umap` on disk are intentionally separated into the **`NormalInventoryTools.DemoLevel.*`** namespace with `EAutomationTestFlags::Disabled`. Running `Automation RunTests NormalInventory` will **never** invoke them or overwrite assets on disk.

### 1.1 Run All Read-Only `NormalInventory` Tests (Runtime + Editor + Level)

```bash
"<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" \
  "<ProjectRoot>/Cooker.uproject" \
  -ExecCmds="Automation RunTests NormalInventory; Quit" \
  -unattended -nopause -nullrhi -NoSplash -log -stdout \
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_ni_all.log"
```

### 1.2 Run Specific Test Sub-Suites

| Target Suite | Automation Filter Prefix | Command Snippet |
|---|---|---|
| **All Read-Only NormalInventory Suites** | `NormalInventory` | `-ExecCmds="Automation RunTests NormalInventory; Quit"` |
| **Core AAA Behavior & Security Suite** | `NormalInventory.AAA` | `-ExecCmds="Automation RunTests NormalInventory.AAA; Quit"` |
| **Settings & Feature Toggles Suite** | `NormalInventory.Settings` | `-ExecCmds="Automation RunTests NormalInventory.Settings; Quit"` |
| **Editor Workbench Suite Only** | `NormalInventory.Editor` | `-ExecCmds="Automation RunTests NormalInventory.Editor; Quit"` |
| **Read-Only Showcase Demo Level Suite** | `NormalInventory.DemoLevel` | `-ExecCmds="Automation RunTests NormalInventory.DemoLevel; Quit"` |
| **External Workbench Bridge Suites** | `CoreCombat.Editor.ItemWorkbench+HomelandBuilder.Editor.ItemWorkbench+OmniCodex.Editor.ItemWorkbench` | `-ExecCmds="Automation RunTests CoreCombat.Editor.ItemWorkbench+HomelandBuilder.Editor.ItemWorkbench+OmniCodex.Editor.ItemWorkbench; Quit"` |
| **Opt-In Demo Asset/Map Generators (Disk-Writing, Disabled by Default)** | `NormalInventoryTools.DemoLevel` | Explicitly run individual `NormalInventoryTools.DemoLevel.SetupItemDefinitions`, `SetupBlueprints`, or `SetupMap` from the Session Frontend when intentionally regenerating demo assets. |

### 1.3 Running Tests Inside the Unreal Editor UI

1. Open **Window -> Test Automation** (`Session Frontend -> Automation` tab).
2. Expand the **`NormalInventory`** category in the test tree.
3. Check **`NormalInventory`** (or specific sub-branches such as `NormalInventory.Editor` or `NormalInventory.DemoLevel`) and click **Start Tests**.

---

## 2. Test Suites & Coverage Matrix

### 2.1 `NormalInventory` Runtime Core Suite (`Source/NormalInventory/Private/Tests/`)

| Test File | Automation Scope | Key Verification Coverage |
|---|---|---|
| `NI_AAA_ArchitectureTests.cpp` | `NormalInventory.AAA.*` | Authoritative shop exploit guards, chest interaction lock/timeout/disconnect release, `FNI_SlotFilterRule` enforcement, equipped item state, `ServerRevision` tracking, FastArray remove-swap consistency, and buy/sell/end-interaction command flows. |
| `NI_SettingsAndFeatureToggleTests.cpp` | `NormalInventory.Settings.*` | `UNI_DeveloperSettings` / `UNI_ConfigDataAsset` override priority (`RuntimeOverride > OverrideConfigAsset > DefaultConfig`) and `FNI_FeatureConfig` toggle enforcement. |
| `NI_InventoryAutomationTests.cpp` | `NormalInventory.Inventory.*` | 1D indexed slot storage (`Itemized` & `Lightweight` modes), stacking/splitting/merging, slot removal, capacity resizing, shop rules, spatial distance/LOS security, and world pickups. |
| `NI_InventoryCommandIdempotencyTests.cpp` | `NormalInventory.Command.*` | `FNI_InventoryCommandId` monotonic idempotency ledger, duplicate command rejection, split/instance isolation, optimistic client prediction (`PendingPredictions`), and rejection rollback reconciliation. |
| `NI_ContainerAndEquipmentTests.cpp` | `NormalInventory.Container.*` / `NormalInventory.Interaction.*` / `NormalInventory.Equipment.*` | Cross-container transfers, exclusive container interaction sessions (`TryBeginInventoryInteraction` / `EndInventoryInteraction`), portable container open/close, and pure C++ `INI_EquipmentProviderInterface` equip/unequip workflows. |
| `NI_ItemStateAutomationTests.cpp` | `NormalInventory.Inventory.ItemState.*` | Per-instance mutable state (`FNI_DurabilityFragment` `Manual`/`PerUse`/`OverTime` decay, `FNI_MagazineFragment` & auto-reload, equipped item state sync, stack compatibility isolation). |
| `NI_InventorySaveMigrationTests.cpp` | `NormalInventory.Save.*` | `FNI_InventorySaveData`, `FNI_InventoryItemSaveData`, `FNI_LostAndFoundEntry`, and `UNI_SaveGame` round-trip serialization, schema migration, and Lost & Found recovery. |
| `NI_ItemInstanceMigrationTests.cpp` | `NormalInventory.Instance.*` | Deterministic `FNI_ItemInstanceId` preservation across container transfers, splits, and save/load cycles. |
| `NI_DataDrivenPickupAutomationTests.cpp` | `NormalInventory.Authoring.*` | `UNI_ItemDefinition` authoring, `ANI_ItemBaseActor` data-driven mesh/manifest initialization, and `UNI_PickupPersistenceSubsystem` (both net-startup pickups and explicitly opted-in dynamic pickups via `SetPersistDynamicPickup`). |
| `NI_AdvancedFeaturesTests.cpp` | `NormalInventory.Filter.*` / sort / prediction / shop / quick transfer | `FNI_SlotFilterRule` tag/category/query filtering, deterministic inventory sorting (`ENI_InventorySortRule`), cross-container prediction, shop transactions, and quick-transfer behavior. |
| `NI_DeepReviewFixAutomationTests.cpp` | `NormalInventory.DeepReview.*` | Regression coverage for deep-review container, equipment, UI, and persistence fixes. |
| `NI_DeepReviewHardeningTests.cpp` | `NormalInventory.Hardening.*` | Boundary hardening for stack compatibility, durability isolation, held-item visuals (`UNI_HeldItemVisualComponent`), shrink preflight, and transaction rollback. |
| `NI_ComprehensiveReviewFixTests.cpp` | `NormalInventory.ComprehensiveReview.*` | Comprehensive regression suite covering P0/P1 multiplayer security, portable container lock/nesting guards, shop buy/sell math, ListenServer/DedicatedServer notification routing, optimistic prediction cleanup, and data/subsystem fixes. |

### 2.2 `NormalInventoryEditor` Workbench Suite (`Source/NormalInventoryEditor/Private/Tests/`)

| Test File | Automation Scope | Key Verification Coverage |
|---|---|---|
| `NI_ItemDefinitionEditorTests.cpp` | `NormalInventory.Editor.ItemDefinition.*` | `UNI_ItemDefinition` default fragment authoring, primary asset IDs, and `INI_ItemEditorSectionProvider` registration/sorting. |
| `NI_ItemDefinitionEditorToolkitTests.cpp` | `NormalInventory.Editor.ItemWorkbench.*` | `SNI_ItemDefinitionEditor` Slate workbench construction, section status evaluation (`Ready`, `Incomplete`, `Warning`, `Unavailable`), property filtering, and EN/ZH language toggle broadcasting (`OnItemWorkbenchLanguageChanged`). |

### 2.3 `NormalInventoryLevel` Showcase & Interaction Bridge Suite (`Source/NormalInventoryLevel/Private/Tests/`)

| Test File | Automation Scope | Key Verification Coverage |
|---|---|---|
| `NI_DemoLevelAutomationTests.cpp` | `NormalInventory.DemoLevel.*` *(read-only)* | `Milestone2Challenger`, `Milestone3Challenger`, `Milestone4Challenger`, `WidgetEmpiricalChallenge`, `BugFixesRegression`, and `MultiplayerAndControlFixes` — covering showcase stations, `UNI_PickupInteractionComponent` / `UNI_InventoryInteractionComponent` (`ExampleInteraction` bridge), `ANI_DemoCharacter` equipment/use ports, and `UNI_DemoControlCenterWidget` QA actions. |
| `NI_DemoLevelAutomationTests.cpp` | `NormalInventoryTools.DemoLevel.Setup*` *(disabled opt-in)* | `SetupItemDefinitions`, `SetupBlueprints`, and `SetupMap` — offline asset/map generators excluded from `NormalInventory` test runs so automated test suites never mutate disk assets. |

---

## 3. Authoring Guidelines & Common Pitfalls for `NormalInventory` Tests

1. **Wrap Entire Test Files in `#if WITH_DEV_AUTOMATION_TESTS`**:
   - Every test `.cpp` file under `Private/Tests/` must wrap all test declarations and helpers inside `#if WITH_DEV_AUTOMATION_TESTS ... #endif` so Shipping and Test packages compile cleanly without automation dependencies.
2. **Use Native Registered GameplayTags (`Types/NI_GameplayTags.h`)**:
   - Never hardcode string literals in `FGameplayTag::RequestGameplayTag(...)` inside tests; unregistered tags collapse to `EmptyTag` and collide in `TMap<FGameplayTag, ...>`. Always reference native tags declared in `Types/NI_GameplayTags.h` (e.g., `GameItems::Tools::Torch`, `GameItems::Equipment::Weapons::Axe`, `GameplayEvent::Potion::Heal`, `FragmentTags::DurabilityFragment`).
3. **Correct Subsystem Outer & Lookup API**:
   - `UNI_ItemRegistrySubsystem` is a **`UGameInstanceSubsystem`** (NOT `UEngineSubsystem`). Access it via `UNI_ItemRegistrySubsystem::Get(WorldContext)` (or `GameInstance->GetSubsystem<UNI_ItemRegistrySubsystem>()`).
   - `UNI_PickupPersistenceSubsystem` is a **`UWorldSubsystem`**, accessed via `World->GetSubsystem<UNI_PickupPersistenceSubsystem>()`.
4. **Explicit Derived Template Parameter on `TInstancedStruct::Make`**:
   - When constructing `FNI_ItemFragment` instances inside `TInstancedStruct<FNI_ItemFragment>`, always pass the derived fragment type explicitly:
     ```cpp
     TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(DurFrag);
     ```
     Omitting `<FNI_DurabilityFragment>` slices the struct to the base `FNI_ItemFragment` and causes `GetPtr<FNI_DurabilityFragment>()` to return `nullptr` at runtime.
5. **Keep Tests Read-Only & Preserve CRLF Line Endings**:
   - Tests registered under `NormalInventory.*` must never write to disk packages or mutate editor levels; any asset/map generator must live outside `NormalInventory.*` with `EAutomationTestFlags::Disabled`.
   - All new or modified test files must retain Windows `CRLF` line endings.
