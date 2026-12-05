# ExampleInteraction Core Automation Test Suite

This directory contains unit, regression, coverage, and real-network multiplayer automation tests for the `ExampleInteraction` runtime module (and `#if WITH_EDITOR` reflection checks for `ExampleInteractionEditor`):

- `EI_InteractionTests.cpp`: Single-world unit and behavioral tests covering all interaction modes (`Press` / `Hold` / `PressAndHold` / `HoldWithDecay` / `Mash` / `TimedWindow`), phase lifecycles (`Aligning` / `Starting` / `ActiveLoop` / `Completing` / `Aborting` / `Cooldown`), pure `IEI_InteractableInterface` targets, GameplayTag filtering, multi-action `InteractionOptions`, animation scrubbing, and stateless `UEI_AnimNotifyState_QTEWindow` isolation.
- `EI_CoreNetworkTests.cpp`: Single-world replication metadata (`CPF_Net` / `RepNotify`), `ReplicatedKeyFlags` bitmask, dynamic key reconstruction, `SimulatedProxy` `OnRep` time synchronization, local prediction protection, prompt lock-state UI evaluation, and `HoldWithDecay` relay handover tests.
- `EI_NetworkChallengeTests.cpp` (`#if WITH_EDITOR` only): Real `UE::Net::FTestWorlds` (1 Server + 2 Clients) multiplayer tests covering owning-client rejection isolation, non-owner isolation, cooldown preservation (`CORE-P1-18`), `Completing` anti-replay (`CORE-P0-04`), null `Interactable` bypass rejection (`CORE-P0-05`), forged `ActionOptionTag` / `EITT_TimedFail` rejection (`CORE-P0-06`), `bStartWithInteractionActive=false` activation sync (`CORE-P0-09`), and `bIsExclusivelyOccupied` multi-client sync (`CORE-P0-11`).
- `EI_LevelFixRegressionTests.cpp`: Regression tests for Notify QTE commit protection, prompt focus/warmup anti-flicker, bystander progress isolation, persistent exclusive occupancy, high-frequency server progress stepping, and Mash sync anti-cheat.
- `EI_SettingsTests.cpp`: RAII-isolated tests for `FEI_FeatureConfig` defaults, 3-tier priority resolution (`RuntimeOverride > OverrideConfigAsset > DefaultConfig`), and `UEI_InteractionWorldSubsystem` lifetime.
- `EI_CoverageExpansionTests.cpp`: Expanded coverage for `EI_QueryInteractTarget`, `UEI_PromptUserWidget` full lifecycle, `UEI_InteractionWorldSubsystem` multi-world isolation & TimeDilation stack, `UEI_AnimNotifyState_QTEWindow` hot-toggle cleanup, `UEI_InteractableComponent` timers/concurrency, `FEI_FeatureConfig` toggles, and (`#if WITH_EDITOR`) `ExampleInteractionEditor` registration.
- `EI_TestInteractionObjects.h`: Transient hidden test-only UObjects/Actors (`UCLASS(NotBlueprintable, Hidden, HideDropdown, Transient)`). Shared `FEI_InteractionTestHelper` is centralized in `Public/Tests/EI_InteractionTestHelper.h`.

## Headless CLI Execution

```bash
"<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" \
  "<ProjectRoot>/Cooker.uproject" \
  -ExecCmds="Automation RunTests ExampleInteraction; Quit" \
  -unattended -nopause -nullrhi -NoSplash -log -stdout \
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_ei.log"
```
