# CoreGAS Automation Testing Guide

## 1. Test Suites Overview

All `CoreGAS` automation tests are wrapped in `#if WITH_DEV_AUTOMATION_TESTS` and organized under each module's `Private/Tests/` directory:

| Module | Test File | Automation Filter Prefix | Coverage |
|---|---|---|---|
| `CoreGAS` | `Private/Tests/CGAS_AbilitySystemComponentTests.cpp` | `CoreGAS.AM.Runtime` | ASC InputTag routing, `SetReplicatedLooseTagCount`, `InitializeCharacterClassInfo` idempotency, `HandleDeath` / `HandleRespawn`, `AbilityTask_WaitDelay`, `VitalSet` / `ResourceSet` clamping |
| `CoreGAS` | `Private/Tests/CGAS_AttributeDefinitionTests.cpp` | `CoreGAS.AM.AttributeDefinitionTable` | `UCGAS_AttributeDefinitionTable` validation, duplicate/self-reference checks, Max-attribute auto-creation |
| `CoreGAS` | `Private/Tests/CGAS_CharacterModuleTests.cpp` | `CoreGAS.CharacterModule` | Schema V2/V3 migration, `UCGAS_CharacterInitializer` 4-stage pipeline, Player respawn idempotency, `PromoteSimToFull` / `DemoteFullToSim`, `ICGAS_CharacterFeatureInstaller`, `UCGAS_PersistenceLibrary`, `UCGAS_CharacterRegistrySubsystem` |
| `CoreGAS` | `Private/Tests/SGAS_SimTests.cpp` | `CoreGAS.AM.Sim` | `USGAS_StatRegistry`, `USGAS_TagRegistry` 64-bit mask, `USGAS_NPCComponent` stat clamping/thresholds, `USGAS_SimulationSubsystem` extrapolation, SimGAS save/load |
| `CoreGASEditor` | `Private/Tests/CGAS_EditorWorkbenchTests.cpp` | `CoreGAS.Editor.Workbench` | Character Workbench asset creation, mode switching (`ResetProfileForMode`), associated asset CRUD |
| `CoreGASLevel` | `Private/Tests/CGAS_ShowcaseTests.cpp` | `CoreGAS.Showcase` | Showcase level architect 6-zone procedural build, dummy presets, crowd rig stress spawning, QA test checklist |

---

## 2. Running Tests via CLI (Headless)

Run the full `CoreGAS` test suite (spanning `CoreGAS`, `CoreGASEditor`, and `CoreGASLevel`) from PowerShell or CMD:

```powershell
& "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" `
  "<ProjectRoot>/Cooker.uproject" `
  -ExecCmds="Automation RunTests CoreGAS; Quit" `
  -unattended -nopause -nullrhi -NoSplash -log -stdout `
  -ABSLOG="<ProjectRoot>/Saved/Logs/cgas_test_run.log"
```

To run a specific sub-suite only:

- **Runtime ASC & Attribute Sets**: `-ExecCmds="Automation RunTests CoreGAS.AM.Runtime; Quit"`
- **SimGAS Lightweight Backend**: `-ExecCmds="Automation RunTests CoreGAS.AM.Sim; Quit"`
- **Character Initializer & Profiles**: `-ExecCmds="Automation RunTests CoreGAS.CharacterModule; Quit"`
- **Editor Workbench**: `-ExecCmds="Automation RunTests CoreGAS.Editor.Workbench; Quit"`
- **Showcase Level & QA Suite**: `-ExecCmds="Automation RunTests CoreGAS.Showcase; Quit"`
