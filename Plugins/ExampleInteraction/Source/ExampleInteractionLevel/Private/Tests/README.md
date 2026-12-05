# ExampleInteractionLevel Integration & Arena Automation Test Suite

All automation tests in this module are unified under the `ExampleInteraction.Level.*` prefix so a single filter executes 100% of level integration, network simulation, and challenger coverage:

- `EI_LevelTests.cpp` (`ExampleInteraction.Level.*`): Arena builder (`AEI_LevelArenaBuilder`), pure/hybrid interface actors, rival bot disconnect release, control center non-self-canceling (`LVL-P0-01`), QTE failure guard (`LVL-P1-04`), QTE destroy time-dilation cleanup (`LVL-P1-05`), D1 shelf occlusion & CameraProximity aiming, C1 alignment grounding, dual-endpoint LoS fallback, F1 persistent occupancy, and font integrity tests.
- `EI_LevelNetworkTests.cpp` (`ExampleInteraction.Level.Network.*`): Single-world reflection (`CPF_Net` / `RepNotify` / `FUNC_NetServer` / `FUNC_NetClient`), `OnRep_*` synchronization, telemetry RPC routing, server-authority exploit injection, perception sync RPC, and local non-replicated static geometry generation tests. (Note: true multi-world 1 Server + 2 Clients `UE::Net::FTestWorlds` tests live in the core `ExampleInteraction` module's `EI_NetworkChallengeTests.cpp` under `#if WITH_EDITOR`.)
- `EI_ChallengerTests.cpp` (`ExampleInteraction.Level.Challenger.*`): F1 occupancy lock isolation under bystander interference and value-typed `Multicast_StartSimulatedNotifyQTE` / B4 shared-instance `Multicast_StartNotifyQTE` replication tests.

## Headless CLI Execution

```bash
"<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" \
  "<ProjectRoot>/Cooker.uproject" \
  -ExecCmds="Automation RunTests ExampleInteraction.Level; Quit" \
  -unattended -nopause -nullrhi -NoSplash -log -stdout \
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_ei_level.log"
```
