# MiniGameCollection (MGC) — External Bridging & Automated Testing Guide

## 1. Zero-Dependency Bridging Guide (`MiniGameCollectionBridge` Pattern)

`MiniGameCollection` (`MGC`) has **zero hard C++ dependencies** on other gameplay plugins. When integrating `MGC` into a host project (such as `Cooker`), follow these bridging patterns in the host game module or a dedicated project-side bridge:

### 1.1 Economy & Inventory Reward Bridging (`OnRewardsRequested`)
When a match finishes with `EMGC_MatchOutcome::Completed`, `AMGC_GameModeBase::SettleMatch` assigns a monotonic `MatchId` and broadcasts `AMGC_GameModeBase::OnRewardsRequested(const FMGC_MatchResult& Result)` (or invokes the Blueprint-overridable `HandleGrantRewards`).

To grant currency or items (e.g. into `NormalInventory`):
1. Bind a subsystem or GameMode listener to `AMGC_GameModeBase::OnRewardsRequested` (or `AMGC_RoomState::OnMatchSettled`).
2. Iterate `Result.PlayerResults`:
   - `Entry.Player` (`AMGC_PlayerStateBase*`), `Entry.SeatIndex`, `Entry.Rank`, `Entry.Score`, `Entry.bWinner`.
3. Persist or grant rewards keyed by `(Result.MatchId, Entry.Player->GetUniqueId())` to guarantee idempotency.

### 1.2 Interaction System Bridging (`ExampleInteraction`)
`AMGC_Arcade` and `AMGC_SDInteractiveActors` (`AMGC_SDTaskStation`, `AMGC_SDCorpseActor`, `AMGC_SDEmergencyButton`, `AMGC_SDReactorStation`) automatically bridge with `ExampleInteraction` (`UEI_InteractableComponent`) at runtime via reflection helpers in `UMGC_MinigameSettings`:
- `UMGC_MinigameSettings::ResolveEIInteractableClass()`
- `UMGC_MinigameSettings::ConfigureEIInteractable(...)`
- `UMGC_MinigameSettings::UpgradeEIInteractableIfNeeded(...)`
- `UMGC_MinigameSettings::BindEIOnInteractDelegate(...)`
- `UMGC_MinigameSettings::ResolveInteractableTraceChannel(TEXT("InteractableActor"))`

If `ExampleInteraction` is enabled in the project, interactive prompts and `OnInteract` delegates work out of the box; if `ExampleInteraction` is absent, `MGC` gracefully falls back to `USceneComponent` without compile or load errors.

### 1.3 Custom Character / Combatant Bridging (`IMGC_ShooterCombatant`)
To use a custom project character (e.g. GASP or GAS character) in `Shooter`:
1. Implement `IMGC_ShooterCombatant` (`#include "Ports/MGC_ShooterCombatant.h"`) on your character class.
2. Assign your character Blueprint/class to `UMGC_ShooterSettingSection::PawnClassOverride` inside `/MiniGameCollection/Settings/DA_MGC_Settings`.

### 1.4 Lobby Travel Configuration
Configure the return-to-lobby URL in `Config/DefaultGame.ini`:
```ini
[MiniGameCollection]
DefaultLobbyTravelURL=/Game/0_Cooker/Maps/L_Lobby?game=/Game/0_Cooker/Game/BP_C_GM.BP_C_GM_C
```
Or override `DefaultLobbyTravelURL` directly in `/MiniGameCollection/Settings/DA_MGC_Settings`.

---

## 2. Running Automated Tests

All 88 unit and integration tests reside in `Plugins/MiniGameCollection/Source/MiniGameCollection/Private/Tests/` and are guarded by `#if WITH_DEV_AUTOMATION_TESTS`.

### 2.1 Run Full MGC Test Suite via CLI
```powershell
& "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" `
  "<ProjectRoot>/Cooker.uproject" `
  -ExecCmds="Automation RunTests MiniGameCollection; Quit" `
  -unattended -nopause -nullrhi -NoSplash -log -stdout `
  -ABSLOG="<ProjectRoot>/Saved/Logs/mgc_test_run.log"
```

### 2.2 Test Suite Prefixes by Domain
| Test Prefix | File | Coverage |
|---|---|---|
| `MiniGameCollection.Framework` | `MGC_FrameworkTests.cpp`, `MGC_MinigameSettingsTests.cpp` | Seat assignment/release, ready flow, disconnect snapshot & reconnect rebind, phase guard, settlement & reward `MatchId`, countdown timer, `TablePawn` hierarchy, spectator start routing, card input context, arcade radius sync, settings collection |
| `MiniGameCollection.Floor` | `MGC_FloorGridTests.cpp`, `MGC_FloorRulesTests.cpp` | Octangular grid layout, countdown/grace phases, time-derived tile states, dynamic delay, tie-group ranking, sudden-death ring shrink, disconnect fall handling, `AMGC_FloorTile` geometry, `AMGC_FloorGameState` clock gate |
| `MiniGameCollection.Shooter` | `MGC_ShooterTests.cpp`, `MGC_MinigameSettingsTests.cpp` | Semi/Auto/Burst fire modes, reload & bloom, hit-zone & armor damage model, 250ms lag-compensator interpolation & ray-box rewind, round flow, heavy-weapon cap, ring shrink DPS |
| `MiniGameCollection.Chess` | `MGC_ChessTests.cpp` | Initial setup, piece movement, king-safety pins, castling, en passant, promotion, checkmate/stalemate/50-move/insufficient-material, Minimax AI, `AMGC_ChessBoardActor` two-step click & resign |
| `MiniGameCollection.Cards` | `MGC_CardRulesTests.cpp` | DouDiZhu combo evaluation & bidding/playing state machine; Blackjack soft/hard Ace, natural blackjack, split/double/insurance, dealer S17 |
| `MiniGameCollection.JokerPoker` | `MGC_JokerPokerTests.cpp` | Poker hand recognition, 15 built-in Jokers, blind progression, shop purchase/reroll/pack opening, multiplayer rank grouping |
| `MiniGameCollection.PropHunt` | `MGC_PropHuntTests.cpp` | Hiding/hunting phase flow, whistle cadence & replay gate, hunter misfire penalty & self-kill floor, prop morph HP clamping, ground-align math |
| `MiniGameCollection.SocialDeduction` | `MGC_SocialDeductionTests.cpp` | Role assignment, kill cooldown, task progress win, reactor sabotage countdown, plurality voting & tie handling, disconnect seat removal |
