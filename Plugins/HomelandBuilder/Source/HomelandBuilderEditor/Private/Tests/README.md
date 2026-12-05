# HomelandBuilderEditor Automation Tests

本目录包含 `HomelandBuilderEditor` 模块的编辑器资产编排与工作台关联自动化测试（`HB_ItemAuthoringTests.cpp`、`HBF_FarmingItemAuthoringTests.cpp`）。

## 运行命令

```powershell
& "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" `
  "<ProjectRoot>/Cooker.uproject" `
  -ExecCmds="Automation RunTests HomelandBuilder.Editor+HomelandBuilderFarming.Editor; Quit" `
  -unattended -nopause -nullrhi -NoSplash -log -stdout `
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_hb_editor.log"
```
