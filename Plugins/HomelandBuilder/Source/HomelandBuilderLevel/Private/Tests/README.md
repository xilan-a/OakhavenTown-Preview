# HomelandBuilderLevel Automation Tests

本目录包含 `HomelandBuilderLevel` 演示关卡模块的自动化测试与幂等资产/关卡生成器（`HB_DemoInfrastructureTests.cpp`、`HB_DemoDataAssetGeneratorTests.cpp`、`HB_DemoLevelGeneratorTests.cpp`）。

## 运行命令

```powershell
& "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" `
  "<ProjectRoot>/Cooker.uproject" `
  -ExecCmds="Automation RunTests HomelandBuilder.Demo; Quit" `
  -unattended -nopause -nullrhi -NoSplash -log -stdout `
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_hb_level.log"
```
