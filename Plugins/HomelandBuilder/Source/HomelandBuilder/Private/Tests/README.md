# HomelandBuilder Core Automation Tests

本目录包含 `HomelandBuilder` 核心模块的 37 个自动化测试文件（涵盖自由建造、吸附、布局复制、灾难恢复、农田耕作、模板建造、MVVM 视图模型、建造背包桥接与交互回滚）。

## 运行命令

```powershell
& "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" `
  "<ProjectRoot>/Cooker.uproject" `
  -ExecCmds="Automation RunTests HomelandBuilder+HomelandBuilderFarming; Quit" `
  -unattended -nopause -nullrhi -NoSplash -log -stdout `
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_hb_core.log"
```
