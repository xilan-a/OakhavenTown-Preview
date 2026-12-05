# OmniCodex (OC) — Architecture & Developer Navigation Guide

## 1. 2-Module Self-Contained Architecture Overview

`OmniCodex` (`OC`) is a general-purpose, server-authoritative encyclopedia / codex plugin for Unreal Engine 5.9. Both its runtime and editor modules maintain **zero** dependencies on external gameplay plugins (`NormalInventory`, `ExampleInteraction`, `SimpleDialogue_Quest`, `CoreCombat`, `CoreGAS`, `HomelandBuilder`, `GlobalWorldMap`, etc.). All cross-plugin orchestration and workbench UI integration live strictly above `OmniCodex` in the host project's bridge/editor modules (`CookerBridge` and `CookerEditor`).

| Module | Type | Loading Phase | Purpose & Strip-Out Contract |
|---|---|---|---|
| **`OmniCodex`** | `Runtime` | `Default` | **Single Production Runtime Core (`LogOmniCodex`).** Provides the hexagonal displayable port (`Ports/`), polymorphic `TInstancedStruct<FOC_CodexEntryFragment>` extensions (`Types/`), primary codex entry data assets (`Data/`), dual-core settings & preset hub (`Settings/`), versioned save container (`SaveGame/`), `UGameInstanceSubsystem` facts & AssetRegistry index (`Subsystems/`), server-authoritative `COND_OwnerOnly` network component (`Components/`), lighting-isolated async 3D preview stage (`Actors/`), and virtualized UMG entry widgets & view models (`UI/`). Uses UE 5.9 built-in `CoreUObject` `StructUtils/InstancedStruct.h` (`IWYUSupport.Full`). |
| **`OmniCodexEditor`** | `Editor` | `PostEngineInit` | **Self-Contained Asset Definitions & Bilingual Localization (`LogOmniCodexEditor`).** Registers `UAssetDefinition_OC_CodexEntryData` and `UAssetDefinition_OC_ConfigDataAsset` (`UAssetDefinitionDefault`) and manages strictly read-only EN/ZH editor localization (`FOC_EditorLoc`, LiveTable updates, culture & LiveCoding reload listeners). Depends only on `OmniCodex` and Unreal Engine editor modules (`AssetDefinition`, `UnrealEd`, `AssetRegistry`). Automatically excluded from packaged builds. |

### Unidirectional Dependency Graph

```mermaid
flowchart TD
    CookerBridge["Host: CookerBridge (Runtime Bridge: Inventory / World Events / Save Participant)"]
    CookerEditor["Host: CookerEditor (Editor Workbench Sections & Authoring Libraries)"]
    OmniCodexEditor["OmniCodexEditor (Editor: AssetDefinitions & Bilingual Localization)"]
    OmniCodex["OmniCodex (Runtime Core - Zero External Gameplay Dependency)"]

    CookerBridge --> OmniCodex
    CookerEditor --> OmniCodex
    CookerEditor --> OmniCodexEditor
    OmniCodexEditor --> OmniCodex
```

---

## 2. Closed-Set Folder Taxonomy

Every module in `OmniCodex` enforces the Closed-Set Folder Whitelist (`Ports/`, `Types/`, `Data/`, `Settings/`, `SaveGame/`, `AI/`, `Camera/`, `Subsystems/`, `Components/`, `Actors/`, `UI/`, `Tests/`) under `Public/` and `Private/`, omitting unused directories (`AI/`, `Camera/`) so zero empty folders exist on disk.

### 2.1 `Source/OmniCodex` (`Public/` & `Private/`)

| Subdirectory | Responsibility | Key Classes & Headers |
|---|---|---|
| *(Root)* | Module lifecycle & dedicated log category | `OmniCodex.h` (`LogOmniCodex`, `FOmniCodexModule`) |
| **`Ports/`** | Hexagonal architecture port & cross-plugin display contract | `OC_CodexDisplayableInterface.h` (`IOC_CodexDisplayableInterface`) |
| **`Types/`** | Polymorphic `FInstancedStruct` fragments, index wrappers, and native GameplayTags | `OC_CodexFragments.h` (`FOC_CodexEntryFragment`, `FOC_CodexFragment_3DPreview`, `FOC_CodexFragment_Lore`, `FOC_CodexEntryArray`, `FOC_CodexEntryAssetPathArray`, `OmniCodexTags::TAG_Codex_Root`) |
| **`Data/`** | Primary Data Assets (`UPrimaryDataAsset`) for codex entries with `FindFragment<T>()` / `FindMutableFragment<T>()` and stable `CodexEntry:<AssetName>` primary IDs | `OC_CodexEntryData.h` (`UOC_CodexEntryData`) |
| **`Settings/`** | Dual-Core Global Configuration & Feature-Toggle Hub (`Project Settings -> Plugins -> OmniCodex`) returning safe by-value `FOC_FeatureConfig` with GC-safe `TStrongObjectPtr` overrides & `FWorldDelegates::OnPIEEnded` / `OnEnginePreExit` cleanup | `OC_DeveloperSettings.h` (`UOC_DeveloperSettings`), `OC_ConfigDataAsset.h` (`UOC_ConfigDataAsset`, `FOC_FeatureConfig` across `01_RegistryAndUnlock`..`05_UIPresentation`, `MakeRealisticPreset`, `MakeArcadePreset`, `MakeMinimalPerformancePreset`) |
| **`SaveGame/`** | Versioned local save persistence container (`SaveVersion`, `OwnerPlayerId`, `UnlockedFactsContainer`) | `OC_CodexSaveGame.h` (`UOC_CodexSaveGame`) |
| **`Subsystems/`** | `UGameInstanceSubsystem` managing `IAssetRegistry` metadata indexing (`IsGathering()` / `OnKnownGathersComplete()` + dynamic add/update/remove/rename), on-demand loading (`FindEntryDataByTag` / `FindOrLoadEntryDataByTag` / `GetEntryTagsByRelatedItem`), and delta/reset state delegates (`OnCodexEntryStateChanged`, `OnCodexEntryStateUpdated`, `OnCodexStateReset`) | `OC_CodexSubsystem.h` (`UOC_CodexSubsystem`) |
| **`Components/`** | PlayerController-attached server-authoritative unlock & `COND_OwnerOnly` replication component with private `UnlockedEntries`, `ReplicatedStateVersion`, `ServerRestoreUnlockedEntries`, and re-entrant `InventoryRestoreDepth` | `OC_CodexNetworkComponent.h` (`UOC_CodexNetworkComponent`) |
| **`Actors/`** | Zero-Tick `CameraPivot` 3D studio inspection stage with Channel-2 + `ViewLightingChannels` dual lighting isolation (lights off when idle), `PRM_UseShowOnlyList`, async `RequestAsyncLoad` with request-ID cancellation, and `CaptureSceneDeferred()` | `AOC_CodexPreviewStage.h` (`AOC_CodexPreviewStage`) |
| **`UI/`** | Virtualized `IUserObjectListEntry` widget (`BindWidget` enforced, live `OnCodexEntryStateUpdated`/`OnCodexStateReset` refresh, cancellable async icon streaming, `FilterVisibleListObjects()`) and Blueprint-constructible list ViewModel | `OC_CodexEntryWidget.h` (`UOC_CodexEntryWidget`), `OC_CodexListObject.h` (`UOC_CodexListObject`, `CreateCodexListObject`) |
| **`Tests/`** (`Private/Tests/` only) | Runtime unit, settings hub, replication, anti-cheat validation, fragment, and 3D preview automation tests | `OC_CodexSystemTests.cpp`, `OC_CodexTestTypes.h` (`UOC_CodexEntryDataMock`, `AOC_TestDisplayableActor`) |

### 2.2 `Source/OmniCodexEditor` (`Public/` & `Private/`)

| Subdirectory | Responsibility | Key Classes & Files |
|---|---|---|
| *(Root)* | Editor module lifecycle (`StartupModule` -> `InitializeIfNeeded()`, `ShutdownModule` -> `Shutdown()`) & log category | `OmniCodexEditor.h` (`LogOmniCodexEditor`, `FOmniCodexEditorModule`) |
| **`Workbench/`** | Self-contained UE 5.9 `UAssetDefinitionDefault` asset definitions for `UOC_CodexEntryData` and `UOC_ConfigDataAsset` (display names driven by `FOC_EditorLoc`; omits Content Browser NewMenu `UFactory` to comply with host DataAsset Hub policy) | `AssetDefinition_OC_CodexEntryData.h` (`UAssetDefinition_OC_CodexEntryData`, `UAssetDefinition_OC_ConfigDataAsset`) |
| **`Localization/`** | Strictly read-only startup lookup of `DT_OC_EditorLoc` (`RowStruct` validated, `TStrongObjectPtr` + single-attempt cache), explicit opt-in authoring helper (`CreateOrUpdateLocalizationDataTableAsset()`), non-mutating `FTextLocalizationManager` LiveTable updates scoped to plugin categories (`Codex|Item`, `Codex|Extensions`, `OmniCodex|*`, never overriding global `"Codex"`), and culture/LiveCoding reload listeners | `OC_EditorLoc.h` (`FOC_EditorLoc`), `OC_EditorLocTypes.h` (`EOC_EditorLanguage`, `FOC_EditorLocRow`) |
| **`Tests/`** (`Private/Tests/` only) | Editor automation tests for AssetDefinitions, `UAssetDefinitionRegistry` lookup, bilingual fallback chain, LiveTable non-pollution, and `Shutdown()` cleanup | `OC_AssetDefinitionTests.cpp` |

---

## 3. Multiplayer Authority, Save Isolation & Delta Synchronization Pipeline

```mermaid
flowchart TD
    subgraph External["Host Project Layer (CookerBridge / Blueprints)"]
        Interact["World Interaction (NotifyActorInteracted)"]
        ItemAcquire["Item Acquisition (NotifyItemAcquired)"]
        DirectGrant["World Event / Quest Grant (GrantEntryToPlayer)"]
        HostSave["Unified Host Save Restore (FCB_OCSaveParticipant -> ServerRestoreUnlockedEntries)"]
    end

    subgraph Server["Server Authority (HasAuthority() on PlayerController)"]
        NetComp["UOC_CodexNetworkComponent"]
        Validate["Validate TAG_Codex_Root, Registered Entry & FOC_FeatureConfig"]
        Mutate["Update Private UnlockedEntries + O(1) Lookup + ++ReplicatedStateVersion (COND_OwnerOnly)"]
        Interact --> NetComp
        ItemAcquire -->|InventoryRestoreDepth == 0| NetComp
        DirectGrant --> NetComp
        HostSave --> NetComp
        NetComp --> Validate --> Mutate
    end

    subgraph Client["Owning Client / Standalone Presentation"]
        OnRep["OnRep_UnlockedEntries / OnRep_ReplicatedStateVersion"]
        Delta["UOC_CodexSubsystem::ReplaceUnlockedEntriesFromServer (Set Delta Calculation)"]
        Broadcast["Broadcast OnCodexEntryStateUpdated(Tag, bUnlocked) / OnCodexStateReset / OnCodexEntryStateChanged"]
        UI["UOC_CodexEntryWidget (Live Refresh) & AOC_CodexPreviewStage (Async Streaming)"]
        Mutate --> OnRep --> Delta --> Broadcast --> UI
    end
```

### Core Multiplayer, Persistence & Performance Guarantees

1. **Per-Player Server Authority (`HasAuthority()`)**:
   - All authoritative unlocks (`ServerUnlockEntry`, `NotifyActorInteracted`, `NotifyItemAcquired`, `ServerRestoreUnlockedEntries`, `GrantEntryToPlayer`) execute exclusively on the authoritative server and deduplicate against the **per-player component's own** `UnlockedEntries` state—never reading shared `UGameInstanceSubsystem` state on ListenServer/DedicatedServer.
   - `Server_SyncInitialUnlockedEntries` is gated by `bEnableClientInitialSync` and a per-connection one-shot guard (`bHasProcessedInitialSync`); `_Validate` bounds payload size (`MaxClientSyncBatchSize`) to block packet bombs without disconnecting legitimate players over stale tags, while `_Implementation` filters invalid/unregistered tags and enforces `TAG_Codex_Root`.
2. **Owner-Only Replication & Empty-State Reconciliation (`COND_OwnerOnly`)**:
   - `UOC_CodexNetworkComponent::UnlockedEntries` (private, exposed via `GetUnlockedEntries()` / `HasUnlockedEntry()`) and `ReplicatedStateVersion` replicate strictly via `COND_OwnerOnly`. Incrementing `ReplicatedStateVersion` guarantees that restoring an empty codex save still triggers `OnRep_ReplicatedStateVersion()` on remote `NM_Client` peers to prune stale local presentation caches.
3. **Single-Track Persistence Safety**:
   - Dedicated servers (`NM_DedicatedServer`) skip local disk save/load in `UOC_CodexSubsystem`.
   - When integrated with a host unified save pipeline (such as `CookerBridge`'s `FCB_OCSaveParticipant`), disable OmniCodex's standalone disk persistence in `Config/DefaultGame.ini` (`bEnableDiskPersistence=False`, `bAutoLoadOnInitialize=False`) and restore server state through `ServerRestoreUnlockedEntries(SavedTags, false)`.
4. **Zero-Load AssetRegistry Indexing & Deterministic Queries**:
   - `UOC_CodexSubsystem` indexes `OC_EntryTag`, `OC_CategoryTag`, `OC_RelatedItemTag`, and `OC_UnlockOnFirstAcquisition` from `IAssetRegistry` metadata without synchronous startup asset loads, listening to `OnKnownGathersComplete()` and live asset add/update/remove/rename events.
   - On-demand resolution uses `FindEntryDataByTag` / `FindOrLoadEntryDataByTag` and `GetEntryTagsByRelatedItem`, while `QueryEntriesByCategory` returns deterministically sorted results cached in `UPROPERTY()` containers.
5. **Isolated 3D Studio Rendering & Zero-Hitch Streaming**:
   - `AOC_CodexPreviewStage` is non-replicated, skips rendering on dedicated servers, isolates its 3-point lights and preview meshes onto Lighting Channel 2 + `ViewLightingChannels` (with lights disabled when idle or cleared and world environment ShowFlags turned off), replaces `USpringArmComponent` with a zero-Tick `CameraPivot`, streams `PreviewMesh` / `IdleAnimation` asynchronously with `PreviewRequestId` cancellation, and uses `CaptureSceneDeferred()`.

---

## 4. External Bridging & Automated Testing Guides

- **External System Bridging Guide**: See [Docs/INTERACTION_BRIDGE_GUIDE.md](Docs/INTERACTION_BRIDGE_GUIDE.md) for UE 5.9 `CookerBridge` integration patterns (inventory, world events, unified save participant, 3D preview stage, and `DefaultGame.ini` configuration).
- **Automated Testing Guide**: See [Docs/AUTOMATION_TESTING_GUIDE.md](Docs/AUTOMATION_TESTING_GUIDE.md) for UE 5.9 headless CLI execution commands and the complete runtime/editor test suite matrix.
