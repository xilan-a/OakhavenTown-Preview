# CoreGAS 工作包实施计划：P1 运行时调试工具集 与 P2 标签注册表 64 位网格面板

> **任务标识**：WP-4.5 [全局] (原草案 WP4.6) & WP-4.6 [ED] (原草案 WP4.3)  
> **所属阶段**：收官增强阶段 - 调试工具集与资产可视化  
> **日期**：2026-10-02  
> **设计原则**：严格遵守 `AM ↛ CM` 单向依赖铁律；条件编译安全包裹；0 硬编码。  

---

## 1. 任务背景与目标

依据《CoreGAS 执行草案 v1.0》的规划与最新审计结果，为了补齐运行时调试与资产可视化能力，本次实施包含两项重点任务：

### 任务 P1（原草案 WP4.6）：运行时调试工具集 (Runtime Debugging Suite)
1. **控制台指令集 (`cgas.sim.*`)**：
   - `cgas.sim.dump [ActorName]`：控制台打印指定或全部 SimulatedNPC 的完整快照（包含 8 大属性值、亚整数累加器浮点余量、激活标签掩码及最后模拟时刻）；
   - `cgas.sim.setstat <ActorName> <StatName> <Value>`：动态设置指定 NPC 的某项属性数值（0~255），即时验证阈值跃迁与迟滞防抖反应；
   - `cgas.sim.timescale <Scale>`：动态调节当前世界 `USGAS_SimulationSubsystem` 的全局时钟倍率（支持 0 暂停、1 原速、2~10 倍速）。
2. **Gameplay Debugger Category (`CoreGAS`)**：
   - 派生自 `FGameplayDebuggerCategory`，受 `#if WITH_GAMEPLAY_DEBUGGER` 保护；
   - 调试模式激活（按 `'` 键）且选中角色时，在画面上动态呈现其 `ICGAS_AttributeSource` 的数据：
     - 若为 `FullGAS`：打印当前模式、Vital 属性实时值与上限、以及激活的 ASC GameplayTags；
     - 若为 `SimulatedNPC`：打印当前模式、各项 Sim Stat 实时值、归一化百分比条、激活的 SimTagMask 以及最近跃迁事件。

### 任务 P2（原草案 WP4.3）：标签注册表 64 位网格可视化编辑器 (TagRegistry 64-Bit Grid Editor)
1. **资产 Details 定制器 (`FSGAS_TagRegistryDetailsCustomization`)**：
   - 为 `USGAS_TagRegistry` 资产注册专门的 `IDetailCustomization`；
   - 在属性面板顶部插入自定义的 **64 位分配网格面板 (`SSGAS_TagBitGrid`)**。
2. **64 位可视化占用网格 (`SSGAS_TagBitGrid`)**：
   - 以 8 行 × 8 列网格呈现 0~63 全部位索引；
   - 状态色彩辨识：
     - **空闲位 (Unused)**：暗灰色，标明位序号与 `Empty`；
     - **已占用位 (Allocated)**：主题青/蓝色，显示位序号、Tag 短名，附带互斥组（ExclusiveGroup）指示；
     - **废弃位 (Deprecated)**：橙黄色，提示废弃状态；
     - **位冲突 (Conflict / Duplicate)**：醒目红色背景，立即警示位重复分配。
   - 交互与导航：
     - 鼠标悬浮展示 Rich Tooltip（完整 Tag 名称、ExclusiveGroup、十六进制掩码 `0x1 << N`、使用状态）；
     - 顶部状态栏汇总“已占用 N 位 / 剩余 M 位 / 冲突 X 处”。

---

## 2. 架构设计与依赖隔离

### 2.1 P1 运行时调试工具架构
- **控制台命令模块**：放置在 `CoreGAS/Private/AM/Sim/Subsystems/SGAS_SimConsoleCommands.h/.cpp`（归属于 AM 层，仅依赖 SimGAS 数据与子系统）；
- **Gameplay Debugger 类别**：放置在 `CoreGAS/Private/CM/Runtime/Debugger/CGAS_GameplayDebuggerCategory.h/.cpp`（归属于 CM 运行时层，可通过 `ICGAS_AttributeSource` 读取两端数据，不破坏 AM ↛ CM 门禁）；
- **模块加载集成**：在 `CoreGASModule.cpp` 的 `StartupModule` 与 `ShutdownModule` 中受 `#if WITH_GAMEPLAY_DEBUGGER` 保护注册与注销。

### 2.2 P2 标签注册表网格架构
- **Details 定制器**：放置在 `CoreGASEditor/Private/AM/Customizations/SGAS_TagRegistryDetailsCustomization.h/.cpp`（归属于 AM 编辑器定制层，仅依赖 `USGAS_TagRegistry`，不引入任何 CM 依赖）；
- **Slate 控件**：`SSGAS_TagBitGrid.h/.cpp`，纯 Slate 交互控件；
- **编辑器模块注册**：在 `CoreGASEditorModule.cpp` 的 `StartupModule` 中向 `FPropertyEditorModule` 注册 `USGAS_TagRegistry::StaticClass()` 的定制器。

---

## 3. 实施步骤

1. **Step 1 (P1-A 控制台命令)**：实现 `SGAS_SimConsoleCommands`，注册 `cgas.sim.dump`、`cgas.sim.setstat`、`cgas.sim.timescale`。
2. **Step 2 (P1-B Gameplay Debugger)**：在 `CoreGAS.Build.cs` 引入 `GameplayDebugger` 条件依赖，实现 `FCGAS_GameplayDebuggerCategory` 并在模块启动时注册。
3. **Step 3 (P2-A 网格控件)**：编写 `SSGAS_TagBitGrid`，支持 8x8 布局、状态着色、Tooltip 与统计汇总。
4. **Step 4 (P2-B 资产定制器)**：编写 `FSGAS_TagRegistryDetailsCustomization`，在 `CoreGASEditorModule` 注册。
5. **Step 5 (测试与门禁验证)**：编写自动化测试，验证控制台命令与网格数据映射；执行 `CheckDependencies.ps1` 确保 AM ↛ CM 0 违规；运行全量测试验证 100% 通过。
