# CoreCombat (CCB) — Architecture & Developer Navigation Guide

## 1. 4-Module Architecture Overview

`CoreCombat` (`CCB`) is structured as a strict 4-module Unreal Engine 5.9 plugin designed for server-authoritative multiplayer combat with zero mandatory external framework dependencies in its runtime core:

| Module | Type | Loading Phase | Purpose & Strip-Out Contract |
|---|---|---|---|
| **`CoreCombat`** | `Runtime` | `Default` | **Single Production Runtime Module.** Contains all combat ports, types, data assets, deterministic math solvers, subsystems, components, actors, instanced modules, and UMG HUD widgets. Has **zero** dependencies on `GameplayAbilities`, `GameplayTasks`, `CoreGAS`, or `NormalInventory`. |
| **`CoreCombatTests`** | `UncookedOnly` | `Default` | **Automated Test & Range Sandbox Module.** Houses shooting range target actors, recoil/network visualizers, and the comprehensive automation test suite. Can be removed from `.uplugin` in production shipping builds without affecting `CoreCombat`. |
| **`CoreCombatEditor`** | `Editor` | `Default` | **Editor Workbench & Asset Tooling.** Integrates the Combat section into `NormalInventoryEditor`, provides bilingual property localization (`FCCB_EditorLoc`), and exposes Python/Blueprint asset authoring helpers (`UCCB_EditorAssetLibrary`). |
| **`CoreCombatLevel`** | `Runtime` | `Default` | **Proving Grounds & QA Exhibition Module.** Self-contained 8-Lab interactive proving grounds level builder, QA rigs, Slate Armory/Gunsmith/Rules overlay (`SCCB_CombatHubOverlay`), and optional `CoreGAS` dummy verification (`ACCB_GASCombatDummy`). Can be deleted when shipping a game that does not package the Proving Grounds map. |

### Dependency Graph

```mermaid
flowchart TD
    CoreCombat["CoreCombat (Runtime - Zero GAS Dependency)"]
    CoreCombatTests["CoreCombatTests (UncookedOnly)"]
    CoreCombatEditor["CoreCombatEditor (Editor)"]
    CoreCombatLevel["CoreCombatLevel (Runtime - Proving Grounds)"]

    CoreCombatTests --> CoreCombat
    CoreCombatEditor --> CoreCombat
    CoreCombatLevel --> CoreCombat
    CoreCombatLevel --> CoreCombatTests
```

---

## 2. Closed-Set Folder Taxonomy

Every module in `CoreCombat` enforces a strict closed-set folder whitelist under `Public/` and `Private/` (verified automatically by `Scripts/Verify-CCBDependencies.ps1`). Creating ad-hoc folders outside this taxonomy is forbidden.

### 2.1 `Source/CoreCombat` (`Public/` & `Private/`)

| Subdirectory | Responsibility | Key Classes & Headers |
|---|---|---|
| **`Ports/`** | Hexagonal architecture ports & receiver interfaces (Ports A–F) | `CCB_PortA_Equipment.h`, `CCB_PortB_Damage.h`, `CCB_PortC_Resource.h`, `CCB_PortD_Gating.h`, `CCB_PortE_Feedback.h`, `CCB_PortF_Team.h`, `CCB_PortResolver.h`, `CCB_ResourceProvider.h`, `CCB_ImpactReceiver.h`, `CCB_CombatMovementStateProvider.h` |
| **`Types/`** | Pure structs, enums, native GameplayTags, and collision channels | `CCB_Tags.h`, `CCB_CombatTypes.h`, `CCB_StatTypes.h`, `CCB_ActionTypes.h`, `CCB_FireModeTypes.h`, `CCB_BallisticsTypes.h`, `CCB_MeleeTypes.h`, `CCB_MeleeComboTypes.h`, `CCB_ThrowableTypes.h`, `CCB_UseActionTypes.h`, `CCB_LagCompensationTypes.h`, `CCB_SuppressionTypes.h`, `CCB_DirectionalHitReactionTypes.h`, `CCB_DownedCombatTypes.h`, `CCB_AimAssistTypes.h`, `CCB_WeaponRuntimeState.h`, `CCB_CollisionChannels.h` |
| **`Data/`** | Primary Data Assets & Designer-tunable tables | `CCB_WeaponDefinition.h`, `CCB_WeaponArchetype.h`, `CCB_AttackDefinition.h`, `CCB_AttachmentDefinition.h`, `CCB_CombatRuleSet.h`, `CCB_GuardProfile.h`, `CCB_BallisticMaterialTable.h`, `CCB_SurfaceImpactTable.h`, `CCB_CameraFeedbackProfile.h`, `CCB_CombatCharacterProfile.h` |
| **`Settings/`** | Dual-Core Global Configuration Hub (`UDeveloperSettings` + `UPrimaryDataAsset` + Feature Toggles) | `CCB_DeveloperSettings.h` (`UCCB_DeveloperSettings`), `CCB_ConfigDataAsset.h` (`UCCB_ConfigDataAsset`, `FCCB_FeatureConfig`), `CCB_CombatSettings.h` |
| **`Solvers/`** | Stateless, deterministic math & rule solvers (100% unit-testable without a `UWorld`) | `CCB_DamageCalculation.h` (`FCCB_DamageCalculator`), `CCB_PenetrationSolver.h`, `CCB_DefenseSolver.h`, `CCB_LagCompensationSolver.h`, `CCB_SpreadModel.h`, `CCB_StatResolver.h`, `CCB_AttachmentRules.h`, `CCB_WeaponMechanicsSolvers.h`, `CCB_MeleeComboSolver.h`, `CCB_ThrowableSolver.h`, `CCB_DeployableSolvers.h`, `CCB_UseActionSolver.h`, `CCB_AimAssistLibrary.h`, `CCB_SimulationLibrary.h`, `CCB_VersionTypes.h` |
| **`Subsystems/`** | World & Engine subsystems | `CCB_BallisticsSubsystem.h`, `CCB_LagCompensationSubsystem.h`, `CCB_ProjectilePoolSubsystem.h`, `CCB_RulesetSubsystem.h`, `CCB_CombatTelemetrySubsystem.h` |
| **`Components/`** | Actor components attached to Pawns/Characters/Targets | `CCB_CombatComponent.h`, `CCB_HitReactionComponent.h`, `CCB_StateTagsComponent.h`, `CCB_DownedStateComponent.h`, `CCB_SuppressionComponent.h`, `CCB_AimAssistComponent.h`, `CCB_LagCompTargetComponent.h`, `CCB_InventoryResourceBridge.h`, `CCB_DefaultPortAdapters.h` |
| **`Components/Submodules/`** | Internal state machines & ledgers owned by `UCCB_CombatComponent` | `CCB_ActionStateMachine.h`, `CCB_FireModeStateMachine.h`, `CCB_PredictionLedger.h`, `CCB_MeleeWindowExecutor.h`, `CCB_HistoricalTargetTrack.h` |
| **`Actors/`** | Runtime world actors | `CCB_Projectile.h`, `CCB_Deployable.h`, `CCB_CombatDummy.h`, `CCB_PlayerController.h` |
| **`Modules/`** | Instanced attack pipeline modules (`Validation`, `Cost`, `Targeting`, `Effect`, `Presentation`) | `CCB_AttackModules.h`, `CCB_BuiltinModules.h` |
| **`AI/`** | AI combat controllers, perception bridges, and tactical decision tasks (created on-demand) | Reserved in Closed-Set Whitelist (`AI/`) |
| **`Camera/`** | Camera recoil springs, view kick, and camera feedback receivers | `CCB_CameraFeedbackReceiver.h` (`ICCB_CameraFeedbackReceiver`), `CCB_ViewKick.h` (`FCCB_ViewKick`) |
| **`SaveGame/`** | Archive custom versions and binary save/load state blobs | `CCB_CustomVersion.h` (`FCCBCustomVersion`), `CCB_WeaponStateBlob.h` (`FCCB_WeaponStateBlob`) |
| **`UI/`** | Runtime UMG combat status & weapon HUD widgets | `CCB_WeaponHUDWidget.h`, `CCB_CombatStatusWidget.h` |

### 2.2 `Source/CoreCombatTests` (`Public/` & `Private/`)

| Subdirectory | Responsibility | Key Classes & Files |
|---|---|---|
| **`Sandbox/`** | Reusable shooting range managers, animated targets, and stress switches | `CCB_ShootingRangeManager.h`, `CCB_ShootingTargetActor.h`, `CCB_StressTestSwitch.h` |
| **`Debug/`** | Recoil/spread visualizers and network debug types | `CCB_RecoilSpreadVisualizer.h`, `CCB_NetDebugTypes.h` |
| **`Tests/`** (`Private/Tests/` only) | Unit, network, solver, and integration automation tests | `CCB_CombatComponentTests.cpp`, `CCB_CombatNetworkTests.cpp`, `CCB_LagCompensationTests.cpp`, `CCB_BallisticsSolverTests.cpp`, `CCB_CombatMechanicsSolversTests.cpp`, `CCB_PortsContractTests.cpp`, etc. |

### 2.3 `Source/CoreCombatEditor` (`Public/` & `Private/`)

| Subdirectory | Responsibility | Key Classes & Files |
|---|---|---|
| **`Library/`** | Blueprint/Python asset authoring function library | `CCB_EditorAssetLibrary.h` |
| **`Workbench/`** | `NormalInventoryEditor` Combat section provider & validation policy | `CCB_CombatItemEditorSection.h` |
| **`Localization/`** | Bilingual EN/ZH property & category localization engine | `CCB_EditorLoc.h`, `CCB_EditorLocTypes.h` |
| **`Tests/`** (`Private/Tests/` only) | Editor workbench automation tests | `CCB_CombatItemEditorTests.cpp` |

### 2.4 `Source/CoreCombatLevel` (`Public/` & `Private/`)

| Subdirectory | Responsibility | Key Classes & Files |
|---|---|---|
| **`Framework/`** | Proving Grounds GameMode, Character, PlayerController, and ResourceProvider | `CCB_ProvingGroundsGameMode.h`, `CCB_ProvingGroundsCharacter.h`, `CCB_ProvingGroundsPlayerController.h`, `CCB_ProvingGroundsResourceProvider.h` |
| **`Actors/`** | Procedural 8-Lab Builder, Zone triggers, and interactive QA stations | `CCB_ProvingGroundsBuilder.h`, `CCB_ProvingGroundsManager.h`, `CCB_ExhibitionZoneActor.h`, `CCB_AttachmentModBench.h`, `CCB_RecoilPatternBoard.h`, `CCB_RicochetTestRig.h`, `CCB_ParryAttackBot.h`, `CCB_ActionInterruptTester.h`, `CCB_DeployableTestActor.h`, `CCB_GASCombatDummy.h` |
| **`UI/`** | Canvas debug HUD and full-screen Slate Armory/Gunsmith/Rules overlay | `CCB_LevelDebugHUD.h`, `SCCB_CombatHubOverlay.h` |
| **`Utils/`** | Transient weapon/attachment catalog, Chinese font helpers, and material utils | `CCB_ProvingGroundsCatalog.h`, `CCB_LevelFontUtils.h`, `CCB_LevelVisualUtils.h` |
| **`Tests/`** (`Private/Tests/` only) | Proving Grounds level & station automation tests | `CCB_ProvingGroundsTests.cpp` |

---

## 3. Multiplayer Authority, Prediction & Lag Compensation

1. **Server Authority (`HasAuthority()`)**:
   - All weapon state transitions (`FCCB_WeaponPublicState`), attachment mutations, ammo deductions, damage calculations, and hit confirmations execute authoritatively on the server.
   - Anti-cheat validation in `UCCB_CombatComponent` rejects tampered requests (`TimeError`, `OriginError`, `AngleError`, `FireRateError`, `RevisionMismatch`).
2. **Client Prediction & Reconcile (`FCCB_PredictionLedger`)**:
   - Autonomous proxies record speculative shots and ammo deductions in `FCCB_PredictionLedger` (`Components/Submodules/CCB_PredictionLedger.h`).
   - When the server acknowledges or rejects a sequence number (`FCCB_AttackResult`), the ledger prunes acknowledged entries and reconciles local ammo/recoil without visual stutter.
3. **Server-Side Lag Compensation (`UCCB_LagCompensationSubsystem`)**:
   - Targets with `UCCB_LagCompTargetComponent` record bounded transform/hitbox history in `FCCB_HistoricalTargetTrack`.
   - During server hitscan resolution, `FCCB_LagCompensationSolver` rewinds target bounds to the shooter's synchronized timestamp (`ClientWorldTimeSeconds`, clamped by `MaxRewindSeconds`) to perform deterministic ray-box intersection.

---

## 4. Hexagonal Ports Contract (Ports A–F)

`CoreCombat` communicates with outer character/inventory/attribute systems exclusively through six lightweight interfaces (`Public/Ports/`), resolved via `FCCB_PortResolver`:

- **Port A (`ICCB_EquipmentPort`)**: Equips/unequips `UCCB_WeaponDefinition` and notifies attachment state changes.
- **Port B (`ICCB_DamageReceiver`)**: Receives `FCCB_DamagePacket` (base damage, poise damage, bone/headshot flags, hit result) and returns `FCCB_DamageResult` (`bApplied`, `ActualDamage`, `bKilled`).
- **Port C (`ICCB_CombatResourceProvider` / `ICCB_ResourceProvider`)**: Queries and commits magazine ammo, reserve ammo, and stamina (`CanAfford`, `CommitCost`, `RollbackCost` via `FCCB_ResourceReceipt`).
- **Port D (`ICCB_ActionGatingPort`)**: Queries external movement/posture/status tags that block firing, aiming, or sprinting.
- **Port E (`ICCB_FeedbackPort` / `ICCB_CameraFeedbackReceiver`)**: Routes camera recoil, screen shake, hit markers, and surface impact VFX/SFX.
- **Port F (`ICCB_TeamAffiliationPort`)**: Resolves team IDs and friendly-fire rules in conjunction with `UCCB_RulesetSubsystem`.

For integrating `CoreCombat` with Unreal's Gameplay Ability System (`GameplayAbilities` / `CoreGAS`), see [Docs/GAS_BRIDGE_GUIDE.md](file:///<ProjectRoot>/Plugins/CoreCombat/Docs/GAS_BRIDGE_GUIDE.md).
