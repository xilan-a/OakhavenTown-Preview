# WP-P1 & WP-P2 交付报告：运行时调试工具集与标签注册表 64 位网格可视化编辑器

> **状态**：已交付 (Completed)  
> **执行日期**：2026-10-03  
> **对应草案**：`CoreGAS 执行草案 v1.0` - WP4.6（P1 运行时调试工具集）与 WP4.3（P2 标签注册表网格可视化）  
> **测试结果**：108 / 108 通过 (100% Pass)  
> **架构门禁**：AM ↛ CM 违规 0 项，白名单 0 项  

---

## 一、 任务概述

本交付包聚焦于《CoreGAS 执行草案 v1.0》遗留的两个最高价值交互与调试功能项：
1. **P1（原 WP4.6）运行时调试工具集 (Runtime Debugging Suite)**：
   - 提供直观的控制台运维/调试指令：`cgas.sim.dump`、`cgas.sim.setstat`、`cgas.sim.timescale`；
   - 接入虚幻引擎原生 **Gameplay Debugger** 框架，注册 `CoreGAS` 分类，可在运行时通过选定 Actor 实时呈现实体类型（FullGAS / SimulatedNPC）、属性数值条、归一化进度与 64 位激活状态标签。
2. **P2（原 WP4.3）标签注册表 64 位网格可视化编辑器 (TagRegistry 64-Bit Grid Editor)**：
   - 针对 `USGAS_TagRegistry` 数据资产定制属性面板 `FSGAS_TagRegistryDetailsCustomization`；
   - 实现高性能 Slate 8x8 网格控件 `SSGAS_TagBitGrid`，以直观色彩展现 0~63 位占用状态、空闲位、互斥组高亮、废弃标记以及位冲突警告，并提供悬浮 Rich Tooltip。

---

## 二、 详细设计与核心落地

### 1. P1: 控制台指令实现 (`SGAS_SimulationSubsystem.cpp`)

在 `USGAS_SimulationSubsystem` 中暴露三项静态与成员命令：
- **`cgas.sim.dump`**：
  - 语法：`cgas.sim.dump [ActorName]`
  - 功能：输出当前世界所有已注册 NPC 组件的详细快照。如果不带参数，列出所有实体摘要；指定实体名时，输出其全部数值属性（Raw/Normalized/Max）、64 位掩码与已激活标签字面量。
- **`cgas.sim.setstat`**：
  - 语法：`cgas.sim.setstat <ActorName> <StatName> <Value>`
  - 功能：支持直接在运行时修改指定 SimulatedNPC 对象的指定属性值（经 `USGAS_StatRegistry` 解析 StatId），便于快速平衡与测试属性联动。
- **`cgas.sim.timescale`**：
  - 语法：`cgas.sim.timescale <Scale>`
  - 功能：调节模拟子系统的独立时钟缩放。支持设置为 `0.0` 实现子系统单独逻辑暂停，或任意倍率慢速/加速模拟。

### 2. P1: Gameplay Debugger Category (`CGAS_GameplayDebuggerCategory`)

- **类设计**：派生自 `FGameplayDebuggerCategory`，实现 `CollectData` 与 `DrawData`；
- **自适应数据采集**：
  - **FullGAS 模式**：通过 `UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent` 获取 ASC，采集全部 Attributes（Base/Current）与 Owned Gameplay Tags；
  - **SimulatedNPC 模式**：通过 `USGAS_NPCComponent` 获取 64 位掩码与数值数组，由关联的 `USGAS_TagRegistry` 与 `USGAS_StatRegistry` 反查标签字面量，计算当前值/最大值与百分比；
- **可视化呈现**：
  - 采用多列与高对比度色彩格式化输出；
  - 绘制动态数值进度条，直观反映饱腹感、体力、生命值等状态。
- **生命周期注册**：
  - 在 `CoreGAS.cpp` 模块启动时通过 `IGameplayDebugger::RegisterCategory` 注册（类别名 `CoreGAS`，开启状态为 `EGameplayDebuggerCategoryState::EnabledInGameAndSimulate`）；
  - 模块卸载时自动注销。

### 3. P2: 64 位网格控件 (`SSGAS_TagBitGrid`)

- **8x8 网格布局**：
  - 将 64 位分为 8 行 × 8 列。每一格代表一个 BitIndex（0 ~ 63）；
  - 采用自适应 Slate 边框与圆角卡片渲染，标注绝对索引（00..63）。
- **位状态分类与色彩体系**：
  - **空闲位 (Free)**：深灰半透明 (`#1A1A1A`)，显示浅灰位索引；
  - **正常占用 (Occupied)**：明亮绿色 (`#2E7D32`)，表示有效且激活的标签绑定；
  - **互斥组占用 (Mutual Exclusion Group)**：高饱和琥珀橙色 (`#EF6C00`)，便于设计师排查互斥集合；
  - **已废弃 (Deprecated)**：低饱和灰紫色 (`#5C6BC0`)，提示处于弃用迁移期；
  - **位冲突警告 (Conflict)**：高亮危险鲜红色 (`#D32F2F`)，当多个不同标签绑定到相同 BitIndex 时立即报警。
- **Rich Tooltip 交互**：
  - 悬停任意位格即可查看包含位索引、标签全名、所属互斥组、废弃状态、子标签掩码的详细卡片。

### 4. P2: 资产面板定制 (`FSGAS_TagRegistryDetailsCustomization`)

- 在 `CoreGASEditor.cpp` 中通过 `PropertyEditorModule.RegisterCustomClassLayout(USGAS_TagRegistry::StaticClass()->GetFName(), ...)` 注入；
- 在默认属性面板最顶层插入“64 位标签掩码分配图谱 (64-Bit Tag Mask Grid)”分类：
  - 包含控件使用指南、色卡图例（空闲/占用/互斥/废弃/冲突）；
  - 实时嵌入 `SSGAS_TagBitGrid`，并在属性变更（`OnPropertyValueChanged`）时自动同步重绘。

---

## 三、 架构规范与单向依赖门禁

1. **AM ↛ CM 边界检查**：
   - 彻底清除 AM 内部对 CM 的跨层引用；
   - 经 `Plugins/CoreGAS/Scripts/CheckDependencies.ps1` 自动化扫描 72 个源码文件：
     - **违规项**：0
     - **白名单项**：0
     - **结论**：AM 模块为纯净属性与离线模拟核心，架构单向流动严格保持。
2. **C++ 单行守卫规范**：
   - 严格遵循 `if (!Obj) return;` 无大括号紧凑单行格式，降低认知负担与代码行数。
3. **多人游戏兼容性**：
   - 调试控制台命令仅在服务端权威生效；
   - Gameplay Debugger 仅在拥有本地视角的环境中安全执行只读采集，不污染客户端预测与网络快照。

---

## 四、 自动化测试验证

在 `CGAS_CharacterWorkbenchTests.cpp` 中追加自动化测试用例 `FCGAS_DebugAndGridToolsTests`（测试路径：`CoreGAS.Editor.DebugAndGridTools.ConsoleAndBitGrid`），涵盖：
1. **SimulationSubsystem 组件获取与遍历安全**；
2. **TimeScale 调节与 0 倍速暂停测试**；
3. **SetStat 动态属性修改断言**；
4. **Dump 指令安全触发测试**；
5. **SSGAS_TagBitGrid 64 位多状态模型解析与位占用/互斥组/废弃状态映射断言**。

### 测试执行结果

```bash
& "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" \
  "<ProjectRoot>/Cooker.uproject" \
  -ExecCmds="Automation RunTests CoreGAS; Quit" \
  -unattended -nopause -nullrhi -NoSplash -log -stdout \
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_run.log"
```

- **测试结果**：`Success: 108, Fail: 0`
- **通过率**：**100%**
- **用例涵盖**：新增用例 `CoreGAS.Editor.DebugAndGridTools.ConsoleAndBitGrid` 顺利通过，无任何崩溃或断言失败。

---

## 五、 交付文件变更清单

| 文件路径 | 模块 | 变更类型 | 说明 |
|---|---|---|---|
| `Plugins/CoreGAS/Source/CoreGAS/CoreGAS.Build.cs` | CoreGAS | 修改 | 条件引入 `GameplayDebugger` 依赖模块 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Subsystems/SGAS_SimulationSubsystem.h` | CoreGAS (AM) | 修改 | 增加调试与控制台方法声明 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Subsystems/SGAS_SimulationSubsystem.cpp` | CoreGAS (AM) | 修改 | 实现 `cgas.sim.*` 控制台命令与组件遍历，移除跨层包含 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Debugger/CGAS_GameplayDebuggerCategory.h` | CoreGAS (CM) | 新增 | Gameplay Debugger 类别声明 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Debugger/CGAS_GameplayDebuggerCategory.cpp` | CoreGAS (CM) | 新增 | Gameplay Debugger 数据采集与排版绘制 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CoreGAS.cpp` | CoreGAS | 修改 | 注册与注销 `CoreGAS` Gameplay Debugger Category |
| `Plugins/CoreGAS/Source/CoreGASEditor/CoreGASEditor.Build.cs` | CoreGASEditor | 修改 | 补齐 `Private/AM` 包含路径以支持网格定制器 |
| `Plugins/CoreGAS/Source/CoreGASEditor/Private/AM/Customizations/SSGAS_TagBitGrid.h` | CoreGASEditor (AM) | 新增 | 8x8 64 位网格 Slate 控件声明 |
| `Plugins/CoreGAS/Source/CoreGASEditor/Private/AM/Customizations/SSGAS_TagBitGrid.cpp` | CoreGASEditor (AM) | 新增 | 64 位状态色彩分级、绘制与 Tooltip 逻辑 |
| `Plugins/CoreGAS/Source/CoreGASEditor/Private/AM/Customizations/SGAS_TagRegistryDetailsCustomization.h` | CoreGASEditor (AM) | 新增 | TagRegistry 详情面板定制器声明 |
| `Plugins/CoreGAS/Source/CoreGASEditor/Private/AM/Customizations/SGAS_TagRegistryDetailsCustomization.cpp` | CoreGASEditor (AM) | 新增 | 详情面板图例注入与网格嵌入 |
| `Plugins/CoreGAS/Source/CoreGASEditor/Private/CoreGASEditor.cpp` | CoreGASEditor | 修改 | 注册 TagRegistry CustomClassLayout |
| `Plugins/CoreGAS/Source/CoreGASEditor/Private/CM/Tests/CGAS_CharacterWorkbenchTests.cpp` | CoreGASEditor (CM) | 修改 | 新增 `DebugAndGridTools` 自动化测试用例 |
| `Plugins/CoreCombat/Source/CoreCombat/Public/CCB_ShotgunTypes.h` | CoreCombat | 修复 | 对齐 UHT 类型规范 (`int32 Seed`) |
| `Plugins/CoreCombat/Source/CoreCombat/Private/CCB_ShotgunTypes.cpp` | CoreCombat | 修复 | 对应函数签名同步修改 |
| `Plugins/CoreGAS/Docs/WP_Reports/WP-P1_P2.md` | Docs | 新增 | 本交付报告 |

至此，《CoreGAS 执行草案 v1.0》所规划的全部工作包（WP0.1 ~ WP4.6 及 P1/P2 扩展项）均已 100% 落地、构建无误并通过自动化验证！
