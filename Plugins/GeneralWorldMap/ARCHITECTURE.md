# GeneralWorldMap (GWM) — Unified Plugin Architecture

## 1. Module Topology & Dependency DAG

`GeneralWorldMap` follows the **Closed-Set Folder Taxonomy** and **Three-Module Isolation Architecture** (aligned with `GeneralWorldMap.uplugin`):

```mermaid
flowchart TD
    GWM["GeneralWorldMap (Runtime, Default)"]
    GWMEd["GeneralWorldMapEditor (Editor, PostEngineInit)"]
    GWMLvl["GeneralWorldMapLevel (Runtime, Default — Showcase & QA)"]

    GWMEd --> GWM
    GWMLvl --> GWM
```

- **`GeneralWorldMap` (`Runtime`, `Default`)**: Pure runtime world map, minimap, compass bar, fog-of-war, POI registration, SaveGame persistence, dual-core feature settings, quest bridge, and tracking/visibility solvers. Zero dependencies on `GeneralWorldMapEditor`, `GeneralWorldMapLevel`, or UE Editor modules.
- **`GeneralWorldMapEditor` (`Editor`, `PostEngineInit`)**: Editor-only bilingual localization (`FGWM_EditorLoc` with `GConfig` persistence), asset definition (`UAssetDefinition_GWM_MapDataAsset`), asset factory (`UGWM_MapDataAssetFactory`), toolkit host (`FGWM_MapDataAssetEditorToolkit`), and unified Slate workbench (`SGWM_MapDataAssetEditor`).
- **`GeneralWorldMapLevel` (`Runtime`, `Default`)**: Self-contained 8-zone showcase level & QA testbed (`L_GWM_Showcase`), showcase-specific GameplayTags (`GWM_LevelTags`), procedural arena/tile/icon generator, interactive pedestals, runtime QA widgets, CJK font helpers, and full showcase automation tests.
  - *Packaging note*: `GeneralWorldMapLevel` is currently kept as a `Runtime` module because other project plugins reference its shared content font (`Font/NotoSansSC-Black_Font`) and showcase test classes; high-risk debug Server RPCs inside the module are gated with `#if !UE_BUILD_SHIPPING`. Once shared fonts are relocated to a common content plugin, `GeneralWorldMapLevel` can be restricted to developer/QA targets and excluded from Shipping cooking.

## 2. Closed-Set Directory Layout

All modules adhere to the closed-set directory whitelist enforced by `Scripts/Verify-GWMDependencies.ps1`:

- **Runtime Core (`GeneralWorldMap`)**:
  - `Public/`: `Interfaces/`, `Types/`, `Data/`, `SaveGame/`, `Settings/`, `Subsystems/`, `Components/`, `Actors/`, `Solvers/`, `UI/`
  - `Private/`: same as `Public/` plus `Tests/`
- **Editor Module (`GeneralWorldMapEditor`)**:
  - `Public/`: `Localization/`, `Workbench/`
  - `Private/`: `Localization/`, `Workbench/`, `Tests/`
- **Runtime Level Module (`GeneralWorldMapLevel`)**:
  - `Public/`: `Framework/`, `Actors/`, `UI/`, `Utils/`
  - `Private/`: `Framework/`, `Actors/`, `UI/`, `Utils/`, `Tests/`
- **Top-Level Tooling (`Scripts/`)**:
  - All plugin scripts (dependency verification and offline map art processing) reside at the plugin root under `Scripts/`, outside `Source/`.

### `Source/GeneralWorldMap` (Runtime Core)

| Directory | Responsibility | Files |
|---|---|---|
| `Public/` & `Private/` | Module entry point | `GeneralWorldMap.h`, `GeneralWorldMap.cpp`, `GeneralWorldMap.Build.cs` |
| `Public/Interfaces` | Pure interfaces (`UINTERFACE`) | `GWM_QuestPOIProviderInterface.h`, `GWM_TrackableTargetInterface.h`, `GWM_TrackingProviderInterface.h` |
| `Public/Types` & `Private/Types` | Data structs, enums, native GameplayTags | `GWM_MapData.h/.cpp`, `GWM_QuestPOIData.h`, `GWM_TrackingData.h`, `GWM_Tags.h/.cpp` |
| `Public/Data` & `Private/Data` | Domain `UPrimaryDataAsset` map configuration | `GWM_MapDataAsset.h/.cpp` |
| `Public/SaveGame` & `Private/SaveGame` | SaveGame objects (`USaveGame`) & serialization structs | `GWM_MapSaveData.h`, `GWM_SaveGame.h/.cpp` |
| `Public/Settings` & `Private/Settings` | Dual-core global config & feature toggle hub (`UDeveloperSettings` + `UPrimaryDataAsset`) | `GWM_ConfigDataAsset.h/.cpp`, `GWM_MapSettings.h/.cpp` |
| `Public/Subsystems` & `Private/Subsystems` | World subsystems for map management, quest bridge & target tracking | `GWM_MapManagerSubsystem.h/.cpp`, `GWM_QuestTrackingSubsystem.h/.cpp`, `GWM_TrackingSubsystem.h/.cpp` |
| `Public/Components` & `Private/Components` | Actor components for POIs and replicated player proxies | `GWM_MapPOIComponent.h/.cpp`, `GWM_MapPlayerProxyComponent.h/.cpp` |
| `Public/Actors` & `Private/Actors` | Map bake bounds tool & region unlock volume | `GWM_MapBakeBounds.h/.cpp`, `GWM_RegionUnlockVolume.h/.cpp` |
| `Public/Solvers` & `Private/Solvers` | Stateless tracking math & POI visibility queries | `GWM_TrackingMath.h/.cpp`, `GWM_VisibilityQuery.h/.cpp` |
| `Public/UI` & `Private/UI` | Core UMG widgets (`meta = (BindWidget)` enforced, zero `BindWidgetOptional`) | `GWM_WorldMapWidget.h/.cpp`, `GWM_MiniMapWidget.h/.cpp`, `GWM_CompassBarWidget.h/.cpp`, `GWM_MapTileWidget.h/.cpp`, `GWM_LegendWidget.h/.cpp`, `GWM_MarkerMenuWidget.h/.cpp`, `GWM_MarkerMenuItemWidget.h/.cpp`, `GWM_TrackingIndicatorWidget.h/.cpp` |
| `Private/Tests` | Core unit & automation tests (`#if WITH_DEV_AUTOMATION_TESTS`) & shared RAII fixtures | `GWM_MockQuestObjects.h`, `GWM_TestFixtures.h`, `GWM_MapManagerSubsystemTests.cpp`, `GWM_MapPlayerProxyComponentTests.cpp`, `GWM_QuestTrackingSubsystemTests.cpp`, `GWM_TrackingMathTests.cpp`, `GWM_TrackingSubsystemTests.cpp` |

### `Source/GeneralWorldMapEditor` (Editor)

| Directory | Responsibility | Files |
|---|---|---|
| `Public/` & `Private/` | Editor module entry point & workbench factory API | `GeneralWorldMapEditor.h`, `GeneralWorldMapEditor.cpp`, `GeneralWorldMapEditor.Build.cs` |
| `Public/Localization` & `Private/Localization` | DLL-exported bilingual editor localization & `GConfig` preference persistence | `GWM_EditorLoc.h`, `GWM_EditorLoc.cpp` |
| `Private/Workbench` | `UGWM_MapDataAsset` AssetDefinition, Factory, Toolkit host & Slate 6-section workbench | `AssetDefinition_GWM_MapDataAsset.h/.cpp`, `GWM_AssetFactories.h/.cpp`, `GWM_MapDataAssetEditorToolkit.h/.cpp`, `SGWM_MapDataAssetEditor.h/.cpp` |

### `Source/GeneralWorldMapLevel` (Showcase & QA Level)

| Directory | Responsibility | Files |
|---|---|---|
| `Public/` & `Private/` | Level module entry point | `GeneralWorldMapLevelModule.h`, `GeneralWorldMapLevelModule.cpp`, `GeneralWorldMapLevel.Build.cs` |
| `Public/Framework` & `Private/Framework` | Showcase GameMode, Character & PlayerController | `GWM_LevelGameMode.h/.cpp`, `GWM_LevelCharacter.h/.cpp`, `GWM_LevelPlayerController.h/.cpp` |
| `Public/Actors` & `Private/Actors` | 8-zone procedural arena builder & interactive QA test actors | `GWM_LevelArenaBuilder.h/.cpp`, `GWM_LevelTestActors.h/.cpp` |
| `Public/UI` & `Private/UI` | Showcase HUD, runtime map widgets & QA control center | `GWM_LevelControlCenterWidget.h/.cpp`, `GWM_LevelRuntimeWidgets.h/.cpp` |
| `Public/Utils` & `Private/Utils` | Showcase native GameplayTags & CJK 3D/Slate font helpers | `GWM_LevelTags.h/.cpp`, `GWM_LevelFontUtils.h/.cpp` |
| `Private/Tests` | Modular showcase & multiplayer replication test suite (`#if WITH_DEV_AUTOMATION_TESTS`) & RAII fixture | `GWM_LevelTestFixture.h`, `GWM_LevelArenaAndActorsTests.cpp`, `GWM_LevelFrameworkAndRPCTests.cpp`, `GWM_LevelUIAndRegressionTests.cpp` |

### `Scripts/` (Plugin Tooling & Offline Art Pipeline)

| File | Responsibility |
|---|---|
| `Scripts/Verify-GWMDependencies.ps1` | Enforces closed-set directories, module DAG isolation, Runtime `Build.cs` Editor-module exclusion, Public-includes-Private guard, zero `BindWidgetOptional`, and automation test guards (`-SelfTest` runs negative & positive checks). |
| `Scripts/process_map_art.py` | Offline map stylization pipeline (EXR height hillshade, neighbor-stitched tile padding, road/water/building/forest/explorable mask compositing, Unicode-safe I/O). |
| `Scripts/map_art_profile_openworld.json` | Default open-world map stylization profile consumed by `process_map_art.py`. |

## 3. CoreRedirects & Asset Compatibility

Plugin-scoped `[CoreRedirects]` for renamed settings/SaveGame classes, classes/enums migrated from `/Script/GeneralWorldMap` to `/Script/GeneralWorldMapLevel`, and content folder migrations (`PackageRedirects`) are maintained in `Config/DefaultGeneralWorldMap.ini`. Project-level settings overrides (`[/Script/GeneralWorldMap.GWM_MapSettings]`) live in the host project's `Config/DefaultGame.ini`.
