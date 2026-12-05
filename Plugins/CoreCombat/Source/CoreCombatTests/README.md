# CoreCombatTests Module

`CoreCombatTests` is the Editor-only verification, commandlet, and sandbox testing module for the `CoreCombat` plugin (`TargetAllowList: ["Editor"]`). It is stripped from Shipping and non-Editor builds.

## Directory Structure

Both `Public/` and `Private/` follow a strict closed-set directory layout:

- **`Commandlets/`**: Headless CLI commandlets for batch validation and TTK report generation (`UCCB_ValidateCommandlet`, `UCCB_TTKReportCommandlet`).
- **`Validation/`**: Asset validation rules (`FCCB_AssetValidator`) and test matrix / soak infrastructure types (`CCB_TestInfrastructureTypes.h`).
- **`Debug/`**: Network combat telemetry subsystem (`UCCB_NetDebugSubsystem`, `CCB_NetDebugTypes.h`) and 3D recoil/spread debug visualizer (`ACCB_RecoilSpreadVisualizer`).
- **`Stubs/`**: Deterministic test doubles for Ports A–E and kinematic movement (`CCB_PortStubs.h`, `CCB_StubKinematicMovement.h`).
- **`Sandbox/`**: In-world shooting range actors for interactive and automated verification (`ACCB_ShootingRangeManager`, `ACCB_ShootingTargetActor`, `ACCB_StressTestSwitch`).
- **`Private/Tests/`**: Unreal Automation Test suites (`CoreCombat.*`).

## Running Automation Tests & Commandlets

### Run All CoreCombat Automation Tests

```bash
"<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" \
  "<ProjectRoot>/Cooker.uproject" \
  -ExecCmds="Automation RunTests CoreCombat; Quit" \
  -unattended -nopause -nullrhi -NoSplash -log -stdout
```

### Run Asset Validation Commandlet

```bash
"<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" \
  "<ProjectRoot>/Cooker.uproject" \
  -run=CCB_Validate \
  -unattended -nopause -nullrhi -NoSplash -stdout
```

### Run TTK Report Commandlet

```bash
"<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" \
  "<ProjectRoot>/Cooker.uproject" \
  -run=CCB_TTKReport \
  -unattended -nopause -nullrhi -NoSplash -stdout
```
