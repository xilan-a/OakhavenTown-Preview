# WP-4.2 交付报告：模拟预览 (Simulation Preview)

> **任务标识**：WP-4.2 [ED]  
> **所属阶段**：阶段 4 - 工作台多态支持与模式专属体验  
> **执行日期**：2026-10-02  
> **交付状态**：已交付 (Completed)  
> **测试状态**：103 / 103 通过 (0 失败)  
> **架构门禁**：AM ↛ CM 违规项 0，白名单 0  

---

## 1. 目标与背景

在 CoreGAS 架构中，NPC 的日常数值仿真推演依赖于 `USGAS_NPCComponent` 及 `USGAS_SimulationSubsystem`。在传统的游戏开发流程中，策划调整属性衰减率、阈值防抖区间或规则触发优先级时，往往需要启动 PIE 并在游戏世界中观察 NPC 的行为，调试链路冗长且难以复现边界状态。

**WP-4.2 的核心使命**：
1. **纯计算核心提炼 (`FSGAS_SimCore`)**：将数值步进、衰减计算、迟滞防抖与状态标签跃迁判定从具体 Actor / World 中完全解耦，提炼为无依赖、无副作用的纯计算数学模型，归属于 AM (Attribute Module) 层；
2. **时序轨迹离线推演 (`FSGAS_SimTrajectory`)**：支持从任意初始状态出发，指定时长与步长离线推演 NPC 数值走势，采集多帧快照与状态跃迁事件；
3. **工作台专属预览分区 (`SimPreview`)**：在 `SCGAS_CharacterWorkbench` 中为 `SimulatedNPC` 模式新增专属的“模拟预览”分区，与 `FullGAS` 模式实现严格的动态过滤隔离；提供步进快进控制、属性进度条与增量着色看板、活跃状态标签胶囊面板及时间线事件日志；
4. **单向依赖门禁与全量单测**：编写纯核心算法单测与工作台过滤测试，确保 100% 遵守 `CM → AM` 单向依赖铁律。

---

## 2. 核心架构设计与实现

### 2.1 纯计算核心 `FSGAS_SimCore`

位于 `AM/Sim/Core/SGAS_SimCore.h` 与 `SGAS_SimCore.cpp`，完全脱离虚幻世界的生命周期，具备如下核心方法：

```cpp
struct COREGAS_API FSGAS_SimCore
{
public:
    // 推进单一时间步长 (更新属性、应用亚整数累加器、推导状态标签)
    static void Step(
        FSGAS_SimSnapshot& InOutState,
        float DeltaSeconds,
        const USGAS_StatRegistry* StatRegistry,
        const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
        const USGAS_TagRegistry* TagRegistry,
        float GlobalRateFactor = 1.0f);

    // 离线批量连续推演，采集时序轨迹与跃迁事件
    static FSGAS_SimTrajectory Simulate(
        const FSGAS_SimSnapshot& InitialState,
        float TotalDuration,
        float StepInterval,
        const USGAS_StatRegistry* StatRegistry,
        const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
        const USGAS_TagRegistry* TagRegistry,
        float GlobalRateFactor = 1.0f);

    // 速率倍率计算 (支持外部环境倍率与标签规则叠乘)
    static float ComputeRateMultiplier(
        ESGAS_Stat Stat,
        const FSGAS_TagMask& TagMask,
        const USGAS_TagRegistry* TagRegistry,
        const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
        float GlobalRateFactor = 1.0f);

    // 迟滞防抖状态机推演 (EnterThreshold vs ExitThreshold)
    static bool ComputeRuleState(
        uint8 StatValue,
        const FSGAS_StatThreshold& Rule,
        bool bCurrentlyOn);
};
```

#### 关键数学与逻辑实现：
- **亚整数衰减累加器 (Sub-byte Accumulator)**：NPC 属性存储在 1 字节无符号整数（0~255）中，直接按每秒浮点累加会丢失精度。`FSGAS_SimSnapshot` 自带 `Accumulators` 数组，在每次步进中累加浮点增量，只有跨越整数边界时才对字节属性执行增减，保证极慢速率衰减的长期数值守恒；
- **迟滞防抖数学模型 (Hysteresis Deadband)**：当规则未激活时，仅当数值满足 `EnterThreshold` 时触发激活；当规则已激活时，处于 `[EnterThreshold, ExitThreshold]` 区间内时保持激活状态，直到数值突破 `ExitThreshold` 才解除激活，彻底杜绝边界频繁闪烁；
- **互斥组与冲突仲裁**：在 `Step` 计算末尾，根据 `TagRegistry` 的互斥组掩码（ExclusiveGroup Mask）对处于同一组的标签按优先级仲裁，确保同一时刻同一组内仅有最高优先级的状态标签处于激活状态。

---

### 2.2 工作台专属分区 `SimPreview`

在 `SCGAS_CharacterWorkbench` 中深度集成了 `SimPreview` 分区，具备如下核心特性：

1. **分区分流与模式过滤**：
   - 在 `GetVisibleSectionIdsForMode` 中：
     - `SimulatedNPC` 模式：包含 `Overview`, `SimStats`, `SimTags`, `SimPreview`, `Advanced`；
     - `FullGAS` 模式：包含 `Overview`, `GASAttributes`, `Abilities`, `Advanced`，**`SimPreview` 分区被干净过滤排除**，绝不呈现未定义或不可用的控件。
2. **预览状态动态初始化**：
   - 工作台跟踪 `PreviewBaselineState`（初始基准）与 `PreviewCurrentState`（推演当前快照）；
   - 从 `UCGAS_CharacterClassInfo` 的 `SimProfile`（或向后兼容字段）加载策划配置的初值、覆盖值及初始标签，并在切换模式或重置时自动对齐。
3. **交互推演控制条**：
   - 提供快速推演按钮：`+10s`、`+30s`、`+60s`、`+300s (5min)`；
   - 提供重置按钮：`重置 (Reset)`，即时恢复为基准状态；
   - 状态面板显示推演累计时长与推进步数。
4. **属性监控看板 (Stat Inspector)**：
   - 列表展示所有 8 项核心 Sim Stat；
   - 动态百分比进度条，清晰展示当前属性余量；
   - 增量数值对比标签：相比初始值增加时显示绿色 `(+N)`，减少时显示橙红色 `(-N)`，无变化时显示灰色 `(0)`。
5. **活跃状态标签与时间线日志**：
   - 使用 `SWrapBox` 流式胶囊展示当前状态掩码中激活的所有 GameplayTag；
   - 右侧面板以可滚动的 `SScrollBox` 呈现推演时间线日志，格式化输出如 `[10.0s] 状态跃迁: 标签 Sim.Trait.Brave 激活 (Hunger <= 30)`。

---

## 3. 代码审查与规范自审

依据最高权限规范：
1. **简短条件判别单行化**：全量代码均遵循 `if (!Obj) return;`、`if (!TestNotNull(...)) return false;` 等单行守卫写法，保持代码清爽；
2. **单向门禁保障 (AM ↛ CM)**：
   - `FSGAS_SimCore` 归属于 AM 层，仅依赖 `SGAS_StatTypes.h`、`SGAS_StatRegistry.h`、`SGAS_TagRegistry.h`、`SGAS_ThresholdTypes.h`，完全不包含任何 CM（角色层）头文件；
   - `CheckDependencies.ps1` 校验结果为 0 违规，0 白名单；
3. **零硬编码与多语言支持**：工作台所有 UI 文本均采用 `INVTEXT` 或 `FCGAS_EditorLoc` 本地化管理，颜色均取自 `FAppStyle` 与 `FCGAS_EditorStyle`；
4. **无副作用纯推演**：工作台的推演全部发生在内存中的独立快照结构体上，不修改原数据资产，策划需主动在对应属性/规则分区保存配置，杜绝推演污染资产数据。

---

## 4. 自动化测试验证

全工程通过 `UnrealEditor-Cmd.exe` 执行自动化测试，全量通过，零失败：

```
LogAutomationCommandLine: Display: Found 103 automation tests based on 'CoreGAS'
...
LogAutomationCommandLine: Display: **** TEST COMPLETE. EXIT CODE: 0 ****
Success Count: 103, Fail Count: 0
```

### 重点测试覆盖：

| 测试用例路径 | 测试目标 | 结果 |
|---|---|:---:|
| `CoreGAS.Editor.SimCore.StepDecay` | 验证纯核心单步时间步进与属性衰减数学计算 | **Success** |
| `CoreGAS.Editor.SimCore.HysteresisThreshold` | 验证迟滞区间的激活、死区保持与脱离解除状态机 | **Success** |
| `CoreGAS.Editor.SimCore.TrajectorySimulate` | 验证连续 10 秒离线推演、快照采样与状态跃迁事件记录 | **Success** |
| `CoreGAS.Editor.CharacterWorkbench.SectionFiltering` | 验证 `SimPreview` 在 SimulatedNPC 下可见且在 FullGAS 下绝对排除 | **Success** |
| `CoreGAS.Editor.CharacterWorkbench.ModeSwitchReset` | 验证双向模式切换与专属 Profile 重置 | **Success** |
| `CoreGAS.Editor.CharacterWorkbench.SaveableObjects` | 验证工作台多对象追踪与保存链 | **Success** |
| `CoreGAS.SimGAS.*` (全部 35 项) | 验证运行时衰减、调度、标签掩码、阈值防抖 | **Success** |

---

## 5. 交付文件清单

| 文件路径 | 模块 | 变更类型 | 说明 |
|---|---|:---:|---|
| `Source/CoreGAS/Public/AM/Sim/Core/SGAS_SimCore.h` | CoreGAS (AM) | 新增 | 纯计算核心、快照与时序轨迹接口声明 |
| `Source/CoreGAS/Private/AM/Sim/Core/SGAS_SimCore.cpp` | CoreGAS (AM) | 新增 | 纯计算核心的算法实现 (衰减/迟滞/互斥组推演) |
| `Source/CoreGASEditor/Private/CM/CharacterEditor/SCGAS_CharacterWorkbench.h` | CoreGASEditor (CM) | 修改 | 声明 SimPreview 分区 ID、控件与预览状态变量 |
| `Source/CoreGASEditor/Private/CM/CharacterEditor/SCGAS_CharacterWorkbench.cpp` | CoreGASEditor (CM) | 修改 | 实现分区注册、过滤、推演交互控件与实时看板渲染 |
| `Source/CoreGASEditor/Private/CM/Tests/CGAS_CharacterWorkbenchTests.cpp` | CoreGASEditor (CM) | 修改 | 扩展自动化测试 (StepDecay, Hysteresis, Trajectory, Filtering) |
| `Docs/WP_Reports/WP-4.2_Plan.md` | CoreGAS | 新增 | WP-4.2 架构设计与执行计划书 |
| `Docs/WP_Reports/WP-4.2.md` | CoreGAS | 新增 | WP-4.2 交付验收报告 |

---

## 6. 后续演进建议 (下一阶段：WP-4.3)

根据《CoreGAS 执行草案 v1.0》的规划，阶段 4 的下一个任务为 **WP-4.3 [ED] 差异检查与资产校验器 (Diff Checker & Validator)**：
- 为资产编辑器集成实时与保存期校验器，检查 `SimulatedNPC` 模式下引用的属性与标签是否在对应注册表中注册；
- 校验阈值规则中的 `EnterThreshold` 与 `ExitThreshold` 迟滞逻辑合法性（防止进入退出死锁）；
- 为策划提供直观的配置差分与问题修复指引。
