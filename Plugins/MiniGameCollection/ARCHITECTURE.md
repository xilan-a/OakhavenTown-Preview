# MiniGameCollection (MGC) — Architecture & Closed-Set Folder Taxonomy

## 1. Overview & Module Topology

`MiniGameCollection` (`MGC`) is a self-contained, server-authoritative multiplayer minigame framework and 8-game collection plugin for Unreal Engine 5.9. It is engineered with **zero hard C++ dependencies on project-specific gameplay plugins** (`ExampleInteraction`, `NormalInventory`, `CoreGAS`, `HomelandBuilder`), separating pure C++ deterministic rule solvers (`Solvers/` & `AI/`) from replicated world presentation (`Actors/`).

| Module | Type | LoadingPhase | Responsibility & Strip-Out Contract |
|---|---|---|---|
| **`MiniGameCollection`** | `Runtime` | `Default` | Core multiplayer room/seat/reconnection/settlement framework (`AMGC_RoomState`, `AMGC_GameModeBase`, `AMGC_GameStateBase`), dual-core global configuration hub (`UMGC_DeveloperSettings` + `UMGC_ConfigDataAsset` + `UMGC_MinigameSettings` in `Settings/`), and 8 built-in games (`FloorDisappear`, `Shooter`, `Chess`, `DouDiZhu`, `Blackjack`, `JokerPoker`, `PropHunt`, `SocialDeduction`). |
| **`MiniGameCollectionEditor`** | `Editor` | `PostEngineInit` | Custom Slate asset editor workbench (`FMGC_SettingsEditorToolkit` / `SMGC_SettingsEditor`) and `UAssetDefinition_MGC_Settings` for unified instanced section authoring on `UMGC_MinigameSettings`. Can be stripped in packaged builds automatically by UnrealBuildTool (`Type: Editor`). |

```mermaid
flowchart TD
    MiniGameCollection["MiniGameCollection (Runtime - Zero External Gameplay Dependency)"]
    MiniGameCollectionEditor["MiniGameCollectionEditor (Editor Workbench)"]

    MiniGameCollectionEditor --> MiniGameCollection
```

---

## 2. Closed-Set Whitelist Folder Taxonomy

Every directory under `Source/` strictly conforms to the Closed-Set Whitelist Folder Taxonomy. Ad-hoc top-level directories (such as `Framework/` or `Games/`) are prohibited. Only folders with active files are created on disk (no empty folders).

| Whitelist Folder | Allowed Scope & Responsibility | Status in `MGC` |
|---|---|---|
| **`Settings/`** | Unified configuration hub (`UDeveloperSettings` + `UPrimaryDataAsset` dual-core `UMGC_DeveloperSettings`, `UMGC_ConfigDataAsset`, `UMGC_MinigameSettings`) registered under `Project Settings -> Plugins -> MiniGameCollection`. | Active |
| **`Ports/`** | Cross-system decoupling contracts & `UInterface` definitions (`IMGC_ShooterCombatant`). | Active |
| **`Types/`** | Pure `USTRUCT`, `UENUM`, network payloads, delegates, and deterministic helpers. | Active |
| **`Data/`** | Non-global gameplay DataAssets (`UMGC_ShooterWeaponDef`) and legacy forwarding header. | Active |
| **`Modules/`** | Polymorphic `EditInlineNew` / `DefaultToInstanced` per-game setting sections (`UMGC_MinigameSettingSection` & subclasses). | Active |
| **`Solvers/`** | Stateless Blueprint Function Libraries & pure C++ deterministic rule/math engines. | Active |
| **`AI/`** | Bot / AI decision engines, Minimax / Alpha-Beta search (`FMGC_ChessAI`), BehaviorTree/StateTree tasks, and EQS contexts. | Active |
| **`Camera/`** | `APlayerCameraManager`, `UCameraModifier`, `UCameraShakeBase`, spring-arm/viewport offset calculators, and camera feedback structs. | Whitelisted (On-Demand) |
| **`SaveGame/`** | `USaveGame` subclasses, binary snapshot serializers, cross-session state persistence, and `CustomVersion` migration helpers. | Whitelisted (On-Demand) |
| **`Actors/`** | Gameplay Framework classes (`AGameModeBase`, `AGameStateBase`, `APlayerController`, `APlayerState`, `APawn`) & replicated world presentation actors. | Active |
| **`Tests/`** | Dev Automation Tests (`#if WITH_DEV_AUTOMATION_TESTS`, `Private/Tests/` only). | Active |

### 2.1 `Source/MiniGameCollection` (`Public/` & `Private/`)

```text
Plugins/MiniGameCollection/Source/MiniGameCollection/
├── MiniGameCollection.Build.cs
├── Public/
│   ├── MiniGameCollection.h                       # Module entry
│   ├── Settings/                                  # Dual-Core Global Config & Feature Toggle Hub
│   │   ├── MGC_ConfigDataAsset.h                  # FMGC_FeatureConfig & UMGC_ConfigDataAsset (Preset DataAsset)
│   │   ├── MGC_DeveloperSettings.h                # UMGC_DeveloperSettings (Project Settings -> Plugins -> MiniGameCollection)
│   │   └── MGC_MinigameSettings.h                 # UMGC_MinigameSettings (unified instanced section collection + EI reflection bridge)
│   ├── Ports/                                     # Cross-system decoupling contracts & UInterfaces
│   │   └── MGC_ShooterCombatant.h                 # IMGC_ShooterCombatant (decouples Shooter rules/hitscan from character implementation)
│   ├── Types/                                     # Pure USTRUCT, UENUM, network payloads, delegates & deterministic helpers
│   │   ├── MGC_Types.h                            # Room/Seat/Settlement types, delegates & MGC_ShuffleArray<T>
│   │   ├── MGC_CardTypes.h                        # Standard 52/54 playing card structs & deck builders
│   │   ├── MGC_BlackjackTypes.h                   # Blackjack phases & player view structs
│   │   ├── MGC_DDZTypes.h                         # DouDiZhu hand combo enums & play structs
│   │   ├── MGC_JPTypes.h                          # JokerPoker jokers, blinds, shop items & score breakdown structs
│   │   ├── MGC_ChessTypes.h                       # Chess pieces, moves, game-over reasons & soft mesh path table (MGC_ChessAssets)
│   │   ├── MGC_FloorTypes.h                       # FloorDisappear config, tile timeline & FMGC_TileTriggerNet payload
│   │   ├── MGC_PHTypes.h                          # PropHunt config, disguise info, whistle payload & ground-align math helpers
│   │   ├── MGC_ShooterTypes.h                     # Shooter weapon stats, fire commands, kill-feed & shot net payloads
│   │   └── MGC_SDTypes.h                          # SocialDeduction roles, phases, vote records & station delegates
│   ├── Data/                                      # Gameplay DataAssets & compatibility forwarding headers
│   │   ├── MGC_MinigameSettings.h                 # Forwarding header -> Settings/MGC_MinigameSettings.h
│   │   └── MGC_ShooterWeaponDef.h                 # UMGC_ShooterWeaponDef (weapon stats & visual asset definition)
│   ├── Modules/                                   # Polymorphic EditInlineNew / DefaultToInstanced setting sections
│   │   ├── MGC_MinigameSettingSection.h           # UMGC_MinigameSettingSection (abstract base section)
│   │   ├── MGC_BlackjackSettingSection.h          # UMGC_BlackjackSettingSection
│   │   ├── MGC_DDZSettingSection.h                # UMGC_DDZSettingSection
│   │   ├── MGC_JPSettingSection.h                 # UMGC_JPSettingSection
│   │   ├── MGC_ChessSettingSection.h              # UMGC_ChessSettingSection
│   │   ├── MGC_FloorSettingSection.h              # UMGC_FloorSettingSection
│   │   ├── MGC_PHSettingSection.h                 # UMGC_PHSettingSection
│   │   ├── MGC_ShooterSettingSection.h            # UMGC_ShooterSettingSection
│   │   └── MGC_SDSettingSection.h                 # UMGC_SDSettingSection
│   ├── AI/                                        # Bot / AI decision & game-tree search layer
│   │   └── MGC_ChessAI.h                          # FMGC_ChessAI (Minimax + Alpha-Beta pruning + positional board evaluation)
│   ├── Solvers/                                   # Stateless Blueprint Function Libraries & pure C++ rule/math engines
│   │   ├── MGC_InputLibrary.h                     # UMGC_InputLibrary (programmatic EnhancedInput contexts for Table/Card/Shooter/PH/SD)
│   │   ├── MGC_ReplayLibrary.h                    # UMGC_ReplayLibrary (DemoNetDriver recording & playback helpers)
│   │   ├── MGC_BlackjackRules.h                   # FMGC_BlackjackState (Soft/Hard Ace, S17 dealer, double, insurance)
│   │   ├── MGC_DDZRules.h                         # FMGC_DDZState (combo evaluation, bidding, bomb/spring multipliers)
│   │   ├── MGC_JPRules.h                          # FMGC_JPRules (poker hand evaluation, Joker chain scoring, shop/blind progression)
│   │   ├── MGC_ChessRules.h                       # FMGC_ChessRules (king-safety, castling, en passant, promotion)
│   │   ├── MGC_FloorGrid.h                        # FMGC_FloorGrid (deterministic octangular grid & spawn ring solver)
│   │   ├── MGC_FloorRules.h                       # FMGC_FloorRules (time-derived tile state machine & sudden-death ring shrink)
│   │   ├── MGC_PHRules.h                          # FMGC_PHRules (hiding/hunting phases, whistle scheduler, misfire penalty & HP scaling)
│   │   ├── MGC_ShooterDamageModel.h               # MGC_ShooterDamage (distance falloff, hit-zone multiplier, armor mitigation, ring DPS)
│   │   ├── MGC_ShooterLagCompensator.h            # FMGC_ShooterLagCompensator (250ms bounded historical snapshot interpolation & ray-AABB rewind)
│   │   ├── MGC_ShooterRules.h                     # FMGC_ShooterRules (round lifecycle, heavy-weapon team cap, ring damage & win conditions)
│   │   ├── MGC_ShooterWeaponInstance.h            # FMGC_ShooterWeaponInstance (server-authoritative fire rate, ammo, reload & deterministic pellet spread)
│   │   └── MGC_SDRules.h                          # FMGC_SDRules (role assignment, kill cooldown, task progress, sabotage countdown & plurality voting)
│   └── Actors/                                    # Gameplay Framework classes & replicated world presentation actors
│       ├── MGC_Arcade.h                           # AMGC_Arcade (walkable lobby arcade cabinet entry point)
│       ├── MGC_FloatingTextActor.h                # AMGC_FloatingTextActor (lightweight world-space feedback text)
│       ├── MGC_GameModeBase.h                     # AMGC_GameModeBase (authoritative room/seat/reconnect/auto-start/settlement orchestrator)
│       ├── MGC_GameStateBase.h                    # AMGC_GameStateBase (replicated Room pointer, countdown timer & unified MatchClock extrapolation)
│       ├── MGC_PlayerControllerBase.h             # AMGC_PlayerControllerBase (seat/ready/spectate RPCs)
│       ├── MGC_PlayerStart.h                      # AMGC_PlayerStart (seat-indexed & spectator spawn points)
│       ├── MGC_PlayerStateBase.h                  # AMGC_PlayerStateBase (replicated SeatIndex, bReady, bDisconnected)
│       ├── MGC_RoomState.h                        # AMGC_RoomState (seat slots, disconnect snapshots, phase guard & match settlement)
│       ├── MGC_TablePawn.h                        # AMGC_TablePawn (top-down camera pawn for board & card games)
│       ├── MGC_PlayingCardActor.h                 # AMGC_PlayingCardActor (3D playing card actor)
│       ├── MGC_BlackjackGameMode.h / PlayerController.h / Table.h
│       ├── MGC_DDZGameMode.h / PlayerController.h / PlayerState.h / Table.h
│       ├── MGC_JPGameMode.h / PlayerController.h / PlayerState.h / Table.h
│       ├── MGC_ChessBoardActor.h / GameMode.h / PlayerController.h / ShatterFxActor.h
│       ├── MGC_FloorArena.h / Character.h / GameMode.h / GameState.h / Tile.h
│       ├── MGC_PHCharacter.h / CountdownActor.h / GameMode.h / GameState.h / PlayerController.h / PlayerState.h / PropActor.h
│       ├── MGC_ShooterCharacter.h / GameMode.h / GameState.h / PlayerController.h / PlayerState.h / Projectile.h / ShotImpactFlash.h / ShrinkRingVisual.h
│       └── MGC_SDCharacter.h / GameMode.h / GameState.h / InteractiveActors.h / PlayerController.h / PlayerState.h
└── Private/
    ├── MiniGameCollection.cpp
    ├── Settings/
    ├── Modules/
    ├── AI/
    ├── Solvers/
    ├── Actors/
    └── Tests/                                     # 89 Dev Automation Tests (#if WITH_DEV_AUTOMATION_TESTS)
```

### 2.2 `Source/MiniGameCollectionEditor` (`Public/` & `Private/`)

```text
Plugins/MiniGameCollection/Source/MiniGameCollectionEditor/
├── MiniGameCollectionEditor.Build.cs
├── Public/
│   ├── MiniGameCollectionEditor.h
│   └── Workbench/
│       ├── AssetDefinition_MGC_Settings.h         # UAssetDefinition_MGC_Settings
│       ├── MGC_SettingsEditorToolkit.h            # FMGC_SettingsEditorToolkit
│       └── SMGC_SettingsEditor.h                  # SMGC_SettingsEditor Slate workbench
└── Private/
    ├── MiniGameCollectionEditor.cpp
    └── Workbench/
        ├── AssetDefinition_MGC_Settings.cpp
        ├── MGC_SettingsEditorToolkit.cpp
        └── SMGC_SettingsEditor.cpp
```

---

## 3. Multiplayer Authority, Secret Isolation & Clock Synchronization

```mermaid
flowchart TD
    subgraph Client["Client (AutonomousProxy / SimulatedProxy)"]
        Input["Enhanced Input (UMGC_InputLibrary)"] --> PC["AMGC_*PlayerController (Server RPC Intent Only)"]
        GSClient["AMGC_GameStateBase::GetSyncedMatchTime()"] --> Visuals["Deterministic Local Extrapolation (Tiles / ShrinkRing / Timers)"]
        PSOwner["COND_OwnerOnly Private State"] --> SecretUI["Private Hand Cards (DDZ) / Secret Role & Impostors (SD)"]
    end

    subgraph Server["Server Authority (HasAuthority())"]
        PC --> GM["AMGC_*GameMode (Inherits AMGC_GameModeBase)"]
        GM --> Solver["Pure C++ Rule Solver (FMGC_*Rules / FMGC_*State)"]
        Solver --> GSServer["AMGC_GameStateBase::SyncMatchClock() & Event Streams"]
        Solver --> PSOwnerServer["Write COND_OwnerOnly Properties (HandIds / SecretRole)"]
        Solver --> Settle["AMGC_GameModeBase::SettleMatch() -> OnRewardsRequested -> CloseRoom()"]
    end

    GSServer -->|ReplicatedUsing=OnRep_MatchClock| GSClient
    PSOwnerServer -->|DOREPLIFETIME_CONDITION COND_OwnerOnly| PSOwner
```

1. **Server Authority (`HasAuthority()`)**:
   - All game rule instances (`FMGC_FloorRules`, `FMGC_ShooterRules`, `FMGC_ChessRules`, `FMGC_DDZState`, `FMGC_BlackjackState`, `FMGC_JPRules`, `FMGC_PHRules`, `FMGC_SDRules`) live exclusively on the server (`GameMode` or authoritative `Table`/`Board` actor). Clients only send player intents via `Server` RPCs.
2. **Information Hiding & Anti-Cheat**:
   - **DouDiZhu**: `AMGC_DDZPlayerState::HandIds` is replicated with `COND_OwnerOnly`; other clients only know `HandCount`.
   - **Blackjack**: The dealer's hole card is excluded from `AMGC_BlackjackTable::RepDealerCards` until `bRepDealerHoleRevealed` becomes `true`.
   - **SocialDeduction**: `AMGC_SDPlayerState::SecretRole` and `KnownImpostorSeats` are replicated with `COND_OwnerOnly`; `KnownImpostorSeats` is populated only for Impostors. Pre-reveal ballots never enter any replicated property until `AMGC_SDGameState::PublishVotes` is called.
3. **Unified MatchClock Extrapolation (`AMGC_GameStateBase`)**:
   - `AMGC_GameStateBase` provides centralized `SyncMatchClock(float)` and `GetSyncedMatchTime() const` with a first-packet guard (`bClockReceived`), eliminating clock code duplication across `Floor`, `PropHunt`, `Shooter`, and `SocialDeduction`.

---

## 4. External Bridging & Automated Testing

See [Docs/MGC_BRIDGE_AND_TESTING_GUIDE.md](file:///<ProjectRoot>/Plugins/MiniGameCollection/Docs/MGC_BRIDGE_AND_TESTING_GUIDE.md) for:
- How to bridge `MiniGameCollection` with external interaction (`ExampleInteraction`), economy/inventory (`NormalInventory`), and character systems without introducing hard C++ dependencies.
- How to run the 89 automated tests via `UnrealEditor-Cmd.exe`.
