# OmniCodex (OC) — Automated Testing Guide (UE 5.9)

## 1. Running OmniCodex Automation Tests

All 20 OmniCodex automation tests (17 Runtime + 3 Editor) are registered under `EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter`.

Execute the headless test runner via `UnrealEditor-Cmd.exe` (only run when Unreal Editor is not locking binaries, or run directly inside the Editor Session Frontend `Window -> Test Automation`):

```bash
# Run all 20 OmniCodex Runtime + Editor tests
"<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" \
  "<ProjectRoot>/Cooker.uproject" \
  -ExecCmds="Automation RunTests OmniCodex; Quit" \
  -unattended -nopause -nullrhi -NoSplash -log -stdout \
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_omnicodex.log"
```

Targeted sub-filter examples:

- **Runtime core only (17 tests)**: `-ExecCmds="Automation RunTests OmniCodex.Data+OmniCodex.System+OmniCodex.Network+OmniCodex.Integration+OmniCodex.Preview+OmniCodex.Settings+OmniCodex.UI; Quit"`
- **Editor module only (3 tests)**: `-ExecCmds="Automation RunTests OmniCodex.Editor; Quit"`
- **Host DataAsset Hub & Workbench integration**: `-ExecCmds="Automation RunTests CookerEditor.DataAssetHub+CookerEditor.ItemWorkbench.CodexDualLinkAnd3DPreviewSync; Quit"`

---

## 2. Test Suite Matrix (20 Tests Total)

### 2.1 Runtime Tests — 17 Tests (`Plugins/OmniCodex/Source/OmniCodex/Private/Tests/OC_CodexSystemTests.cpp`)

All runtime tests run inside the RAII `FOC_ScopedCodexTestWorld` isolated fixture (GUID save-slot isolation, clean `GameInstance`/`World`/`WorldContext` teardown, and automatic runtime config override reset).

| # | Test Class | Filter Path | Coverage |
|---|---|---|---|
| 1 | `FOC_CodexStablePrimaryAssetIdTest` | `OmniCodex.Data.StablePrimaryAssetId` | Verifies `UOC_CodexEntryData::GetPrimaryAssetId()` returns `CodexEntry:<AssetName>`. |
| 2 | `FOC_CodexFirstAcquisitionIndexTest` | `OmniCodex.Data.FirstAcquisitionIndex` | Verifies `RelatedItemTag` and `bUnlockOnFirstAcquisition` metadata indexing in `UOC_CodexSubsystem`. |
| 3 | `FOC_CodexSystemUnlockTest` | `OmniCodex.System.UnlockLogic` | Verifies local tag validation, idempotent unlock, and unregistered tag rejection. |
| 4 | `FOC_CodexNetworkUnlockTest` | `OmniCodex.Network.UnlockLogic` | Verifies server-authoritative `GrantEntryToPlayer` and `OnRep_UnlockedEntries` synchronization. |
| 5 | `FOC_CodexSaveLoadTest` | `OmniCodex.System.SaveLoadCache` | Verifies disk serialization and restoration using an isolated GUID test slot. |
| 6 | `FOC_CodexClientSyncDenialTest` | `OmniCodex.Network.ClientSyncDenial` | Verifies `Server_SyncInitialUnlockedEntries` batch validation and unauthorized/unregistered tag denial. |
| 7 | `FOC_CodexIntegrationInteractionTest` | `OmniCodex.Integration.InteractionGrant` | Verifies `IOC_CodexDisplayableInterface` + `NotifyActorInteracted` server grant flow and unauthorized sync rejection. |
| 8 | `FOC_CodexOnRepPrunesLocalPollutionTest` | `OmniCodex.Network.OnRepPrunesLocalPollution` | Verifies `ReplaceUnlockedEntriesFromServer` prunes unauthoritative local tags upon replication. |
| 9 | `FOC_CodexFirstAcquisitionInventoryTest` | `OmniCodex.Network.FirstAcquisitionItemAcquired` | Verifies `NotifyItemAcquired` auto-unlock and `SetInventoryRestoreInProgress` suppression guard. |
| 10 | `FOC_CodexFragmentsTest` | `OmniCodex.Data.Fragments` | Verifies polymorphic `TInstancedStruct<FOC_CodexEntryFragment>` storage and `FindFragment<T>()` lookup for `FOC_CodexFragment_3DPreview` and `FOC_CodexFragment_Lore`. |
| 11 | `FOC_CodexPreviewStageAutoFramingTest` | `OmniCodex.Preview.AutoFraming` | Verifies `AOC_CodexPreviewStage` zero-Tick `CameraPivot`, real mesh (`/Engine/BasicShapes/Cube.Cube`) `UpdateAutoFraming()`, Channel-2 lighting isolation, `RotatePreview`/`ZoomPreview` clamping, and `ClearPreview()` light shutdown. |
| 12 | `FOC_CodexSettingsHubAndGatesTest` | `OmniCodex.Settings.DualCoreAndFeatureGates` | Verifies `UOC_DeveloperSettings` + `UOC_ConfigDataAsset` presets (`Realistic`, `Arcade`, `MinimalPerformance`), 4-tier `GetActiveConfig()` override priority & GC retention, and all feature-toggle gates (`bEnableCodexSystem`, `MaxUnlockedEntriesLimit`, persistence, first-acquisition, interaction unlock, RPC batch size, and preview stage scales). |
| 13 | `FOC_CodexListenServerRemoteFirstAcqIsolationTest` | `OmniCodex.Network.ListenServerRemoteFirstAcqIsolation` | Regression (`C-01`): verifies remote client `PC2` first-acquisition unlock on a ListenServer is isolated from the local host's `UOC_CodexSubsystem` progress. |
| 14 | `FOC_CodexServerRestoreEmptyAndVersionTest` | `OmniCodex.Network.ServerRestoreEmptyAndVersion` | Regression (`C-02`/`C-04`/`M-03`): verifies empty `ServerRestoreUnlockedEntries` increments `ReplicatedStateVersion` and prunes stale client caches without triggering redundant disk auto-save, plus re-entrant `SetInventoryRestoreInProgress` depth counting. |
| 15 | `FOC_CodexDataMetadataAndMigrationTest` | `OmniCodex.Data.MetadataAndPostLoadMigration` | Regression (`M-01`/`M-02`/`H-20`): verifies all 4 `OC_*` AssetRegistry tags, CDO `GetPrimaryAssetId()` fallback, `PostLoad` legacy `IconTexture -> IconThumbnail` migration with UI AssetBundle capture, `FindMutableFragment<T>()`, `FindOrLoadEntryDataByTag()`, and `GetEntryTagsByRelatedItem()`. |
| 16 | `FOC_CodexListObjectAndFilterTest` | `OmniCodex.UI.ListObjectAndVisibilityFilter` | Regression (`H-14`/`M-11`): verifies `UOC_CodexListObject::CreateCodexListObject` factory and `UOC_CodexEntryWidget::FilterVisibleListObjects` visibility filtering under `bShowLockedEntriesInUI`. |
| 17 | `FOC_CodexCategorySortAndResetBroadcastTest` | `OmniCodex.System.CategorySortAndResetBroadcast` | Regression (`H-04`/`H-05`): verifies deterministic lexicographical sorting in `QueryEntriesByCategory` and single-shot `OnCodexStateReset` broadcasting during `LoadCodexFromDisk`. |

### 2.2 Editor Tests — 3 Tests (`Plugins/OmniCodex/Source/OmniCodexEditor/Private/Tests/OC_AssetDefinitionTests.cpp`)

| # | Test Class | Filter Path | Coverage |
|---|---|---|---|
| 18 | `FOC_AssetDefinitionsSelfContainedTest` | `OmniCodex.Editor.AssetDefinitions.SelfContained` | Verifies `UAssetDefinition_OC_CodexEntryData` and `UAssetDefinition_OC_ConfigDataAsset` public overrides (`GetAssetClass`, `GetAssetColor`, `GetAssetCategories`), `UAssetDefinitionRegistry` resolution, and live EN/ZH `GetAssetDisplayName()` updates via `FOC_EditorLoc`. |
| 19 | `FOC_EditorLocFallbackAndBilingualTest` | `OmniCodex.Editor.Localization.BilingualAndFallbackChain` | Verifies interactive-Editor vs. Commandlet environment guard, `RowStruct` mismatch rejection, `FindRow` priority, 3-tier resolution (`DataTable -> Builtin -> FallbackEn`), empty-ZH fallback to EN, and `OnLanguageChanged` notifications (with automatic `GEditorPerProjectIni` restore). |
| 20 | `FOC_EditorLocDetailsAndShutdownTest` | `OmniCodex.Editor.Localization.DetailsLiveTableAndShutdown` | Verifies `ApplyDetailsLocalization()` consumes DataTable overrides, falls back to EN when ZH is empty, switches ZH <-> EN cleanly without source-hash mismatch, localizes plugin-scoped `Codex|Item` **without polluting global `"Codex"` root category**, and validates idempotent `Shutdown()` + clean re-initialization. |

### 2.3 Host Project Integration Tests (`Source/CookerEditor/Private/Tests/` & `Source/Cooker/SaveGame/Private/Tests/`)

Host-level bridging and workbench tests live in the project repository (outside `OmniCodex`):

- `CookerEditor.DataAssetHub.AssetDefinitionRegistryCoverage` (`CED_DataAssetRegistryTests.cpp`) — verifies every project/plugin `UDataAsset` (including `UOC_CodexEntryData` and `UOC_ConfigDataAsset`) has a single non-duplicate `UAssetDefinition`.
- `CookerEditor.DataAssetHub.FactoryMiscellaneousMenuAndCreateNewCoverage` (`CED_DataAssetFactoryTests.cpp`) — enforces the 9-class NewMenu `UFactory` whitelist (verifying `UOC_CodexEntryData` and `UOC_ConfigDataAsset` do **not** register redundant Content Browser Miscellaneous factories).
- `CookerEditor.ItemWorkbench.CodexDualLinkAnd3DPreviewSync` (`CED_CodexItemEditorTests.cpp`) — verifies host `FCED_CodexItemSection` & `FCED_ItemCodexAuthoringLibrary` linking and 3D preview sync.
- `C_SaveRestoreTests.cpp` — verifies unified host save/restore via `FCB_OCSaveParticipant` and `ServerRestoreUnlockedEntries`.
