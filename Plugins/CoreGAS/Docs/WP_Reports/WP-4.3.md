# CoreGAS 交付报告 — WP-4.3 [ED] 差异检查与资产校验器 (Diff Checker & Validator)

> **当前阶段**：阶段 4 - 工具链与编辑器集成 (Tooling & Editor)  
> **工作包编号**：WP-4.3  
> **状态**：✅ 已完成 (Completed)  
> **对应版本**：Unreal Engine 5.8 | CoreGAS Architecture v1.0  
> **测试状态**：106 / 106 全量通过 (100% Success, 0 Failures)  
> **架构门禁**：0 违规，0 白名单 (AM ↛ CM 绝对单向隔离)

---

## 一、 工作包核心目标与交付概述

根据《CoreGAS 执行草案 v1.0》与需求规范，WP-4.3 的核心目标是构建角色类资产的实时数据合规校验体系与变更差异审查系统，杜绝脏数据进入运行时，并为策划与设计师提供可视化的资产改动比对机制：

1. **资产校验器深度升级 (`UCGAS_CharacterClassInfo::IsDataValid`)**：
   - **FullGAS 模式**：强制校验 `AttributeSets` 列表非空，缺少核心 `UCGAS_VitalSet` 时触发警示，校验赋予能力及初始属性覆盖有效性；
   - **SimulatedNPC 模式**：深度检测迟滞防抖区间死锁/颠倒错误（GTE 模式下 Exit > Enter 或 LTE 模式下 Exit < Enter 直接报错 `Error` 并阻断保存；Enter == Exit 时发出高频抖动闪烁 `Warning`；校验使用废弃标签 `Warning`）。
2. **纯 C++ 差异比较器引擎 (`FCGAS_ClassInfoDiffChecker`)**：
   - 提供解耦纯算法比对，支持比对两个 `UCGAS_CharacterClassInfo` 实例之间的运行模式、AttributeSets、属性初始覆盖、赋予能力、Sim 属性表覆盖、Sim 初始属性覆盖、Sim 初始标签及状态机规则集。
3. **工作台差异查看器控件 (`SCGAS_ClassInfoDiffViewer`)**：
   - 纯 Slate 可视化多列列表，呈现 Category、ItemName、DiffType（新增/移除/修改状态徽章）、Baseline 值与 Current 当前值；
   - 支持一键刷新对比与“标记当前为新基准 (Accept Baseline)”。
4. **工作台实时校验横幅 (`SCGAS_ValidationBanner`)**：
   - 工作台顶部常驻状态看板：正常通过（绿色）、存在潜在风险（黄色）、校验严重未通过（红色）；
   - 支持点击展开/收起详细问题列表（列出各项 Issue 的等级图标与描述），支持手动一键重校验。

---

## 二、 交付源码清单

| 类别 | 模块 | 源码文件 | 说明 |
|---|---|---|---|
| **校验逻辑** | `CoreGAS` (CM) | [`CGAS_CharacterClassInfo.cpp`](file:///<ProjectRoot>/Plugins/CoreGAS/Source/CoreGAS/Private/CM/Data/CGAS_CharacterClassInfo.cpp) | 实现 FullGAS 属性集校验、迟滞反转死锁判定、废弃标签判定 |
| **差异比对** | `CoreGASEditor` (CM) | [`CGAS_CharacterClassInfoDiff.h`](file:///<ProjectRoot>/Plugins/CoreGAS/Source/CoreGASEditor/Private/CM/CharacterEditor/CGAS_CharacterClassInfoDiff.h) | 定义 `FCGAS_DiffEntry` 与 `FCGAS_ClassInfoDiffChecker` 类接口 |
| **差异比对** | `CoreGASEditor` (CM) | [`CGAS_CharacterClassInfoDiff.cpp`](file:///<ProjectRoot>/Plugins/CoreGAS/Source/CoreGASEditor/Private/CM/CharacterEditor/CGAS_CharacterClassInfoDiff.cpp) | 纯 C++ 实现全量字段差异对比算法 |
| **差异视图** | `CoreGASEditor` (CM) | [`SCGAS_ClassInfoDiffViewer.h`](file:///<ProjectRoot>/Plugins/CoreGAS/Source/CoreGASEditor/Private/CM/CharacterEditor/SCGAS_ClassInfoDiffViewer.h) | 声明 Slate 差异查看器组件与弹窗接口 |
| **差异视图** | `CoreGASEditor` (CM) | [`SCGAS_ClassInfoDiffViewer.cpp`](file:///<ProjectRoot>/Plugins/CoreGAS/Source/CoreGASEditor/Private/CM/CharacterEditor/SCGAS_ClassInfoDiffViewer.cpp) | 实现差异列表渲染、状态徽章、安全图标回退 |
| **工作台UI** | `CoreGASEditor` (CM) | [`SCGAS_CharacterWorkbench.h`](file:///<ProjectRoot>/Plugins/CoreGAS/Source/CoreGASEditor/Private/CM/CharacterEditor/SCGAS_CharacterWorkbench.h) | 增加校验横幅指针、基准快照 `BaselineSnapshot` 与事件声明 |
| **工作台UI** | `CoreGASEditor` (CM) | [`SCGAS_CharacterWorkbench.cpp`](file:///<ProjectRoot>/Plugins/CoreGAS/Source/CoreGASEditor/Private/CM/CharacterEditor/SCGAS_CharacterWorkbench.cpp) | 构造挂载校验横幅、挂接 HeroBanner 差异按钮、实时事件刷新 |
| **测试套件** | `CoreGAS` (CM) | [`CGAS_CharacterClassInfoSchemaTests.cpp`](file:///<ProjectRoot>/Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Tests/CGAS_CharacterClassInfoSchemaTests.cpp) | 新增 FullGAS 属性集与迟滞反转死锁检测单元测试 |
| **测试套件** | `CoreGASEditor` (CM) | [`CGAS_CharacterWorkbenchTests.cpp`](file:///<ProjectRoot>/Plugins/CoreGAS/Source/CoreGASEditor/Private/CM/Tests/CGAS_CharacterWorkbenchTests.cpp) | 新增差异比较引擎与 Diff Viewer 控件单元测试 |

---

## 三、 核心设计机制

### 1. 迟滞防抖区间死锁/颠倒检测算法 (Hysteresis Inversion Check)
在 SimulatedNPC 的状态推演中，迟滞区间（Hysteresis）是避免边界高频震荡的关键：
- **上界规则 (`>=` 或 `>`)**：进入阈值须大于退出阈值（即 `ExitThreshold <= EnterThreshold`）。若 `ExitThreshold > EnterThreshold`，数值达到进入阈值激活后因仍低于退出阈值被立即注销，形成瞬间死锁循环，判定为严重错误（`Error`）。
- **下界规则 (`<=` 或 `<`)**：进入阈值须小于退出阈值（即 `ExitThreshold >= EnterThreshold`）。若 `ExitThreshold < EnterThreshold`，同样构成瞬间震荡死锁，判定为严重错误（`Error`）。
- **零死区保护 (`ExitThreshold == EnterThreshold`)**：发出 `Warning` 提示未开启迟滞保护，警示高频状态闪烁风险。

### 2. 纯 Slate 差异对比多列视图
- `SCGAS_ClassInfoDiffViewer` 采用 `SListView<TSharedPtr<FCGAS_DiffEntry>>` 架构，表头分为类别（Category）、项名（Item Name）、状态（Status）、基准值（Baseline Value）和当前值（Current Value）。
- 状态列通过 `SCGAS_DiffTableRow` 渲染紧凑胶囊徽章：
  - `Added`（绿色）：`+ Added`
  - `Removed`（红色）：`- Removed`
  - `Modified`（琥珀橙）：`~ Modified`
- 界面在零改动时呈现友好的占位打勾提示，并支持模态或独立窗口打开。

### 3. `GetSafeBrush` 图标安全回退机制
针对 UE 5.8 无头自动化测试（NullRHI/Headless）环境下未加载全量 Slate 图标资源而可能产生的 `LogSlateStyle: Missing Resource` 警告，引入了 `GetSafeBrush` 封装：
```cpp
static const FSlateBrush* GetSafeBrush(const FName& BrushName)
{
    if (const FSlateBrush* Brush = FAppStyle::GetOptionalBrush(BrushName)) return Brush;
    if (const FSlateBrush* Fallback = FAppStyle::GetOptionalBrush(TEXT("Icons.Details"))) return Fallback;
    return FAppStyle::GetNoBrush();
}
```
保证了在有界面编辑器下呈现精准图标，在自动化命令行环境下静默兜底，实现测试日志 0 噪音。

---

## 四、 自动化测试与架构门禁结果

### 1. 架构单向依赖门禁
运行 `CheckDependencies.ps1` 校验结果：
```text
============================================================
   CoreGAS 模块单向依赖门禁检查 (WP0.4: AM ↛ CM)          
============================================================
扫描文件总数: 68
白名单遗留项: 0 (目标于 WP2.4 清零)
非法违规项:   0
============================================================
 门禁通过：AM 模块未引入任何未授权的 CM 角色层依赖！
============================================================
```

### 2. 自动化测试执行结果
执行命令：
`UnrealEditor-Cmd.exe Cooker.uproject -ExecCmds="Automation RunTests CoreGAS; Quit" -unattended -nopause -nullrhi -NoSplash -log -stdout`

- **总测试用例数**：106 项
- **通过数**：106 项
- **失败数**：0 项 (100% Pass)
- **WP-4.3 关键用例状态**：
  - `CoreGAS.Character.Validation.FullGASAttributeSets`：✅ **Success**
  - `CoreGAS.Character.Validation.HysteresisDeadlock`：✅ **Success**
  - `CoreGAS.Editor.DiffChecker.CompareAndDiffViewer`：✅ **Success**

---

## 五、 后续计划

根据《CoreGAS 执行草案 v1.0》排期：
- 下一工作包：**WP-4.4 [ED] 预设模板与工厂支持 (Preset Templates & Factory Support)**
- 重点推进角色资产快速创建模板、各类典型 NPC/Player 初始属性预设向导与一键工厂功能。
