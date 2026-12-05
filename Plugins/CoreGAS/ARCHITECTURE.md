# CoreGAS (CGAS) — Architecture & Closed-Set Folder Taxonomy

## 1. Overview

`CoreGAS` (`CGAS`) is the unified Dual-Backend Character & Ability Architecture plugin for Unreal Engine 5.9. It provides a single star-topology data-driven contract (`UCGAS_CharacterClassInfo`, **Schema V4** — featuring `ArchetypeMode`, `PawnConfig`, `RandomGeneration`, `PersonaConfig`, `AssociatedDataAssets`, `CharacterFragments`, and polymorphic `UCGAS_BackendProfile`), a dual-core global configuration & feature-toggle hub (`UCGAS_DeveloperSettings` + `UCGAS_ConfigDataAsset`), and a unified character initialization pipeline (`UCGAS_CharacterInitializer`) across two complementary runtime backends:

1. **FullGAS (`ECGAS_CharacterRuntimeMode::FullGAS`)**: Full `UAbilitySystemComponent` (`UCGAS_AbilitySystemComponent`) + 8 modular `UAttributeSet`s (`UCGAS_VitalSet`, `UCGAS_ResourceSet`, `UCGAS_CombatSet`, `UCGAS_MovementSet`, `UCGAS_MetaSet`, `UCGAS_DailyEnergyAttributeSet`, `UCGAS_SurvivalAttributeSet`, and legacy compatibility `UCGAS_AttributeSet`) + `UGameplayAbility` / `UGameplayEffect` for Player Characters and Elite/Combat NPCs.
2. **SimGAS (`ECGAS_CharacterRuntimeMode::SimulatedNPC`)**: Ultra-lightweight `USGAS_NPCComponent` + centralized `USGAS_SimulationSubsystem` driving hundreds of ambient NPCs with 1-byte quantized stats (`FSGAS_RuntimeStats`, 32 slots), 64-bit tag bitmasks (`FSGAS_TagMask`), and threshold rule sets (`USGAS_StatThresholdRuleSet`), supporting seamless runtime promotion/demotion (`PromoteSimToFull` / `DemoteFullToSim`).

---

## 2. Module Topology

| Module | Type | LoadingPhase | TargetAllowList | Responsibility |
|---|---|---|---|---|
| `CoreGAS` | `Runtime` | `Default` | *(All)* | Core dual-backend runtime: Ports, Types, DataAssets (Schema V4), Settings Hub, SaveGame Persistence, Subsystems, Components, 8 AttributeSets, Base Actors, Lifecycle Modules, Solvers, and UMG/MVVM UI. Zero showcase/demo pollution. |
| `CoreGASEditor` | `Editor` | `Default` | `Editor` *(Editor module)* | Designer-facing `SCGAS_CharacterWorkbench` Slate workbench, embedded 3D preview viewport (`SCGAS_CharacterViewport`), extensible section provider registry (`ICoreGASEditorModule` / `ICGAS_CharacterEditorSectionProvider`), preset templates, diff viewer, detail customizations, asset definition/factory, Slate style set, and localization tables. |
| `CoreGASLevel` | `Runtime` | `Default` | `["Editor"]` | Physically isolated **8+1 zone (Zone 0~8)** Showcase & QA verification level (`L_CoreGAS_Showcase.umap`), procedural level architect, interactive 3D consoles, test dummies, zone rigs, crowd stress bench, and QA HUD. |

---

## 3. Closed-Set Whitelist Folder Taxonomy

Every directory under `Source/CoreGAS/` strictly conforms to the Closed-Set Whitelist Folder Taxonomy (`Ports/`, `Types/`, `Data/`, `Settings/`, `SaveGame/`, `AI/`, `Camera/`, `Subsystems/`, `Components/`, `Components/Submodules/`, `Actors/`, `Modules/`, `Solvers/`, `UI/`, `Private/Tests/`). Per the non-empty folder rule, `AI/` and `Camera/` are omitted on disk because `CoreGAS` contains no AI controllers/BT/StateTree nodes or camera/spring-arm modifiers.

### 3.1 `Source/CoreGAS` (`Public/` & `Private/`)

- **Module Root**: `CoreGAS.Build.cs`, `Public/CoreGAS.h`, `Public/CoreGASModule.h` *(legacy include forwarder)*, `Private/CoreGAS.cpp`
- **`Ports/`** — Zero-coupling cross-plugin contracts & interfaces:
  - `ICGAS_AttributeSource` (`CGAS_AttributeSourceInterface.h`): Unified attribute/stat query & native event subscription port implemented by both `UCGAS_AbilitySystemComponent` and `USGAS_NPCComponent`.
  - `ISGAS_TimeProvider` & `USGAS_SimpleTimeProvider` (`SGAS_TimeProvider.h`): External simulation clock injection interface.
- **`Types/`** — Lightweight `USTRUCT`, `UENUM`, and native GameplayTag definitions:
  - `CGAS_Tags` (`Input.*`, `Event.Damage.*`, `State.*`, `SetByCaller.*`, `Attribute.*`, `Sim.*`, `Persistence.*`)
  - `CGAS_AttributeMacros`, `CGAS_AttributeTypes`, `CGAS_GameplayEffectContext`
  - `SGAS_StatTypes`, `SGAS_TagTypes`, `SGAS_ThresholdTypes`
- **`Data/`** — Designer-authored `UDataAsset` and `UPrimaryDataAsset`:
  - `UCGAS_CharacterClassInfo` (**Schema V4** `UPrimaryDataAsset` hub featuring `ArchetypeMode`, `PawnConfig`, `RandomGeneration`, `PersonaConfig`, `AssociatedDataAssets`, `CharacterFragments`, and polymorphic `Profile`)
  - `UCGAS_AttributeDefinition`, `UCGAS_AttributeRegistry`, `UCGAS_InputConfig`
  - `USGAS_StatRegistry`, `USGAS_TagRegistry`, `USGAS_StatThresholdRuleSet`
- **`Settings/`** — Dual-Core Global Configuration & Feature-Toggle Hub (`Project Settings -> Plugins -> CoreGAS`):
  - `UCGAS_DeveloperSettings` (`UDeveloperSettings`: registered under `Project` / `Plugins` / `CoreGAS`, providing inline `DefaultConfig`, `OverrideConfigAsset` preset binding, and runtime override injection)
  - `UCGAS_ConfigDataAsset` (`UPrimaryDataAsset`: shares `FCGAS_FeatureConfig` across **7 categories** — `01_Defaults`, `02_CombatAndExecution`, `03_CharacterAndPromotion`, `04_SimGASSimulation`, `05_TargetValidation`, `06_Persistence`, `07_SurvivalAndEnergy` — with `MakeRealisticPreset`, `MakeArcadePreset`, and `MakeMinimalPerformancePreset` factories)
- **`SaveGame/`** — Persistence & Cross-Backend State Snapshot Serialization (`USaveGame`):
  - `UCGAS_SaveGame` (`FCGAS_AttributeSnapshot`, `FCGAS_SaveEntry`, `FCGAS_PersistentEffectEntry`: BaseValue-only FullGAS persistence and tag-name-decoupled SimGAS snapshot capture/restore)
  - `USGAS_SaveGame` (`FSGAS_NPCSaveEntry`: legacy SimGAS NPC persistence compatibility container)
- **`Subsystems/`** — Engine/World/GameInstance Subsystems:
  - `USGAS_SimulationSubsystem` (`UTickableWorldSubsystem`: centralized time-sliced tick, min-heap threshold event scheduler, and distance-based SimLOD driver for all `USGAS_NPCComponent` instances)
- **`Components/`** — Actor-mounted components:
  - `UCGAS_AbilitySystemComponent` (InputTag routing, adaptive replication mode, attribute change native delegates, damage multicast RPC)
  - `USGAS_NPCComponent` (Replicated 1-byte stat array, 64-bit tag mask, threshold compiler, client extrapolation anchors, FullGAS promotion/demotion bridge)
  - **`Components/Submodules/`** — Modular GAS `UAttributeSet`s (all **8** sets):
    - `UCGAS_VitalSet`, `UCGAS_ResourceSet`, `UCGAS_CombatSet`, `UCGAS_MovementSet`, `UCGAS_MetaSet`
    - `UCGAS_DailyEnergyAttributeSet`, `UCGAS_SurvivalAttributeSet`
    - `UCGAS_AttributeSet` *(legacy compatibility set)*
- **`Actors/`** — Base Gameplay Framework actors:
  - `ACGAS_CharacterBase`, `ACGAS_PlayerCharacter`, `ACGAS_NPCCharacter`, `ACGAS_PlayerState`, `ACGAS_GameplayCueNotify_Actor`, `ASGAS_NPCPawn`
- **`Modules/`** — Cohesive feature pipelines, polymorphic backend profiles, abilities, effects, cues, ability tasks & debugger:
  - `UCGAS_CharacterInitializer` (4-stage idempotent initialization pipeline, deterministic `EvaluateCharacterTemplate`, `PromoteSimToFull` / `DemoteFullToSim`, `ICGAS_CharacterFeatureInstaller` registry)
  - `UCGAS_BackendProfile`, `UCGAS_FullProfile`, `UCGAS_SimProfile`
  - `UCGAS_AbilitySystemGlobals`, `UCGAS_GameplayAbility`, `UCGAS_GameplayCueNotify_Static`, `UCGAS_GameplayEffect_Damage`, `UCGAS_GameplayEffect_Healing`
  - `UCGAS_PlayMontageAndWaitForEvent` (with Private helper `CGAS_PlayMontageAndWaitForEventInternal.h`), `UCGAS_WaitAttributeChangeRatio`, `UCGAS_WaitCooldownChange`, `UCGAS_AsyncTaskCooldownChanged`, `UCGAS_WaitTargetDataWithTrace`
  - `FCGAS_GameplayDebuggerCategory` (`Private/Modules/CGAS_GameplayDebuggerCategory.h/.cpp`, compiled under `WITH_GAMEPLAY_DEBUGGER`)
- **`Solvers/`** — Stateless Blueprint Function Libraries, asset loader, offline sim core & custom execution calculations:
  - `UCGAS_DamageExecutionCalculation`, `UCGAS_HealingExecutionCalculation`
  - `UCGAS_AttributeLibrary`, `UCGAS_BlueprintFunctionLibrary`, `FCGAS_CharacterAssetLoader` (`CGAS_CharacterAssetLoader.h/.cpp`), `UCGAS_StateTreePromotionLibrary`, `FSGAS_SimCore` (`SGAS_SimCore.h/.cpp`)
- **`UI/`** — Runtime UMG Widgets & MVVM ViewModels:
  - `UCGAS_WidgetBase`, `UCGAS_ViewModelBase`
- **`Private/Tests/`** — Dev Automation Tests (`#if WITH_DEV_AUTOMATION_TESTS`, 28 files):
  - Shared test utilities: `CGAS_TestScaffold.h`, `CGAS_TestDelegateTarget.h`
  - FullGAS / Data / Init / Settings / SaveGame suites: `CGAS_ScaffoldTests.cpp`, `CGAS_AbilitySystemComponentTests.cpp`, `CGAS_AttributeDefinitionTests.cpp`, `CGAS_AttributeSetSplitTests.cpp`, `CGAS_AttributeSetTests.cpp`, `CGAS_AttributeSourceTests.cpp`, `CGAS_CharacterAssetLoadingTests.cpp`, `CGAS_CharacterBaseInterfaceTests.cpp`, `CGAS_CharacterClassInfoSchemaTests.cpp`, `CGAS_CharacterInitializerTests.cpp`, `CGAS_DamageContextTests.cpp`, `CGAS_PlayMontageAndWaitForEventTests.cpp`, `CGAS_SaveGameTests.cpp`, `CGAS_SettingsHubTests.cpp`, `CGAS_WaitTargetDataWithTraceTests.cpp`
  - SimGAS suites: `SGAS_M1ChallengeTests.cpp`, `SGAS_NPCComponentTests.cpp`, `SGAS_NPCPawnTests.cpp`, `SGAS_RuleExtensionTests.cpp`, `SGAS_RuntimeStatsTests.cpp`, `SGAS_SaveGameTests.cpp`, `SGAS_SimCoreTests.cpp`, `SGAS_SimulationSubsystemTests.cpp`, `SGAS_StatRegistryTests.cpp`, `SGAS_StatThresholdTests.cpp`, `SGAS_TagRegistryTests.cpp`

### 3.2 `Source/CoreGASEditor` (`Public/` & `Private/`)

- **Module Root**: `CoreGASEditor.Build.cs`, `Public/CoreGASEditor.h` (`ICoreGASEditorModule`), `Private/CoreGASEditor.cpp`
- **`Public/Workbench/`** — Cross-plugin Workbench extension contracts:
  - `CGAS_CharacterEditorSectionProvider.h` (`ICGAS_CharacterEditorSectionProvider`, `TCGAS_AssociatedAssetSectionProvider<T>`, `FCGAS_CharacterEditorSectionContext`, `CGAS_CharacterEditorUI`)
- **`Private/Workbench/`** — Character Workbench, 3D Viewport & authoring tools:
  - `SCGAS_CharacterWorkbench`, `SCGAS_CharacterViewport`, `AssetDefinition_CGAS_CharacterClassInfo`, `CGAS_CharacterClassInfoEditorToolkit`, `CGAS_CharacterClassInfoFactory`, `CGAS_CharacterClassInfoDiff`, `SCGAS_ClassInfoDiffViewer`, `CGAS_CharacterPresetTemplates`, `SCGAS_PresetPickerDlg`, `CGAS_EditorStyle`, `SGAS_TagRegistryDetailsCustomization`, `SSGAS_TagBitGrid`
- **`Private/Localization/`** — Editor bilingual localization:
  - `CGAS_EditorLoc` (`CGAS_EditorLoc.h/.cpp`), `CGAS_EditorLocTypes.h`
- **`Private/Tests/`** — Editor automation test suite:
  - `CGAS_CharacterWorkbenchTests.cpp`

### 3.3 `Source/CoreGASLevel` (`Public/` & `Private/`, `"TargetAllowList": ["Editor"]`)

- **Module Root**: `CoreGASLevel.Build.cs`, `Public/CoreGASLevelModule.h`, `Private/CoreGASLevelModule.cpp`
- **Showcase Map**: `/CoreGAS/Maps/L_CoreGAS_Showcase.umap` (**8+1 zones, Zone 0~8**: Zone 0 Central Hub, Zone 1~7 feature verification zones, Zone 8 24-item QA Automation Dashboard)
- **`Framework/`** — `ACGAS_ShowcaseGameMode`, `ACGAS_ShowcasePlayerController`, `ACGAS_ShowcaseCharacter`
- **`Actors/`** — `ACGAS_ShowcaseLevelArchitect`, `ACGAS_ShowcaseConsole`, `ACGAS_ShowcaseDummy`, `ACGAS_ShowcaseFloorPlate`, `ACGAS_ShowcaseSignboard`, `CGAS_ShowcaseZoneRigs` (`ACGAS_ShowcaseTelemetryWall`, `ACGAS_ShowcaseTeleporter`, `ACGAS_ShowcaseBlockerWall`, `ACGAS_ShowcaseCrowdRig`)
- **`UI/`** — `SCGAS_ShowcaseConsoleUI`, `SCGAS_ShowcaseHUD`
- **`Utils/`** — `CGAS_ShowcaseFontUtils`, `CGAS_ShowcaseTypes.h`
- **`Private/Tests/`** — `CGAS_TestScaffold.h`, `CGAS_M2ChallengeTests.cpp`, `CGAS_M3ChallengeTests.cpp`, `CGAS_ShowcaseConsoleUITests.cpp`

---

## 4. Network Authority & Replication Rules

1. **Server Authority**: All attribute mutations, ability grants, tag mutations, dynamic promotion/demotion, and SimGAS stat/tag updates execute strictly under `HasAuthority()`.
2. **Adaptive Replication Mode**: `UCGAS_AbilitySystemComponent::ApplyProfileReplicationMode` configures `Full` / `Mixed` / `Minimal` replication from `UCGAS_FullProfile` (defaulting to `Mixed` for Player-controlled avatars and `Minimal` for AI/NPCs).
3. **Idempotent Initialization**: `UCGAS_CharacterInitializer` guards default attribute application with `State.Initialized` and deduplicates granted `FGameplayAbilitySpec`s by `(AbilityClass, SourceObject, InputTag)` so respawn and reconnection never duplicate abilities or overwrite active buffs.
4. **Deterministic RandomTemplate Sync**: For `ECGAS_CharacterArchetypeMode::RandomTemplate` characters, only the server generates the non-zero `RandomSeed` and replicates `(ClassInfo, RandomSeed)` to clients; both sides evaluate the identical `FRandomStream(Seed)` via `UCGAS_CharacterInitializer::EvaluateCharacterTemplate`.
