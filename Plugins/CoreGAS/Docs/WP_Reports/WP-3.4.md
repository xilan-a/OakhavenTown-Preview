# WP-3.4 [AM] Sim 规则扩展交付报告

## 1. 工作包概述
- **工作包编号**：WP-3.4
- **所属层级**：属性模块 (AM) / 规则驱动模拟 (Sim)
- **核心目标**：
  1. **速率修正规则 (Rate Modifier Rules)**：支持基于 NPC 挂载的 `ConditionTag` 动态修正属性的衰减/恢复速率倍率（如饥饿状态下疲劳衰减加速 1.5 倍），支持同属性多规则链式叠乘；
  2. **全局环境因子联动 (Global Environmental Factors)**：在 `USGAS_SimulationSubsystem` 中建立集中式环境因子管理（如气温、客流拥挤度、营业压力），并在 `FSGAS_RateModifierRule` 中声明可选关联标签，实现环境对 NPC 模拟速率的全局调控；
  3. **即时数值冲击 (Event Impulse)**：实现 `ApplySimImpulse` 家族接口（含 StatId、GameplayTag 及 LegacyEnum 重载），支持服务端权威校验、0..MaxValue 饱和钳制、越界时余量清零，以及动态与原生双轨委托广播；
  4. **二分有向图环路检测 (Cycle Detection)**：在 `USGAS_StatThresholdRuleSet::IsDataValid` 中将“阈值规则 (Stat → Tag)”与“速率修正规则 (Tag → Stat)”抽象为二分有向图节点，采用 DFS 三色标记法递归探测反馈闭环，并在编辑期予以阻断。

---

## 2. 修改文件清单

| 文件路径 | 变更类型 | 核心内容说明 |
|---|---|---|
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Data/SGAS_ThresholdTypes.h` | 结构新增 | 新增 `FSGAS_RateModifierRule` 结构体，包含目标属性、条件标签、倍率、关联环境因子标签及合法性校验方法 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Data/SGAS_StatThresholdRuleSet.h` | 资产模型升级 | 新增 `ThresholdRules` 与 `RateModifierRules`，保留 `Rules` 保持向后兼容；声明 `PostLoad` 迁移与 `IsDataValid` |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Data/SGAS_StatThresholdRuleSet.cpp` | 校验实现 | `PostLoad` 实现旧版双向同步；`IsDataValid` 实现属性/标签二分有向图建模、DFS 环路探测与非法值拦截 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Subsystems/SGAS_SimulationSubsystem.h` | 接口新增 | 新增 `SetGlobalFactor`、`GetGlobalFactor`、`ClearGlobalFactor` 及环境因子变更委托 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Subsystems/SGAS_SimulationSubsystem.cpp` | 逻辑实现 | 维护 `GlobalFactors` 映射表，支持默认值回退与广播通知 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Components/SGAS_NPCComponent.h` | API 扩展 | 声明 `ApplySimImpulse` 家族函数、`ComputeRateMultiplier`、`FSGAS_OnSimImpulseApplied` 委托与测试友元 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Components/SGAS_NPCComponent.cpp` | 核心驱动 | 实现即时冲击与广播；实现环境因子倍率累乘；在 `BuildThresholdIndex` 中展平速率规则；在 `ApplyDecay` 中应用倍率 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Tests/SGAS_RuleExtensionTests.cpp` | 新增测试 | 新增 4 个专属自动化测试用例，覆盖速率修正、即时冲击、全局环境因子与环路校验 |

---

## 3. 设计决策与技术细节

### 3.1 速率修正与环境因子双轨融合计算
- **痛点**：传统模拟框架中，NPC 的衰减速率往往是写死或单一曲线，难以表达“处于寒冷状态且当前环境极度低温时，体温以 3 倍速度流失”等复杂的系统交互。
- **解决方案**：
  - 设计 `FSGAS_RateModifierRule`：
    - `TargetStat`：目标属性（如 Hunger、BodyTemperature）；
    - `ConditionTag`：NPC 需拥有的触发状态（如 `Sim.State.Freezing`）；
    - `RateMultiplier`：基础倍率（如 2.0f）；
    - `GlobalFactorTag`：关联环境因子标签（如 `Sim.Factor.Temperature`）。
  - `USGAS_NPCComponent::ComputeRateMultiplier` 算法：
    - 基础倍率起始为 1.0f；
    - 遍历组件已展平的 `FlattenedRateModifierRules`；
    - 当 NPC 具备该条件的 `ConditionTag` 时，基础倍率乘以 `Rule.RateMultiplier`；
    - 若指定了 `GlobalFactorTag`，向 `USGAS_SimulationSubsystem` 查询当前因子值（未设置默认回退 1.0f）并进行累乘；
    - 最终倍率下界限制为 0.0f（防止反向衰减导致逻辑混乱）。
  - 在 `ApplyDecay` 中：`Rate *= ComputeRateMultiplier(Stat)`，无缝驱动每分钟实际衰减步长。

### 3.2 即时属性冲击 (Event Impulse) 的服务端权威与余量一致性
- **痛点**：排队超时、突发惊吓等离散事件需要瞬间扣除或增加属性，直接修改可能导致绕过最大值钳制或导致浮点衰减累加器出现跳跃抖动。
- **解决方案**：
  - `ApplySimImpulse` 严格要求服务端权威（`GetOwnerRole() == ROLE_Authority`）；
  - 数值进行严谨的 `[0, MaxValue]` 钳制；
  - **边界清零机制**：当冲击导致属性触及下界 0 或上界 MaxValue 时，同步清空 `DecayAccumulator` 余量，防止残留的小数在下一帧触发反弹跳变；
  - 广播带有多来源标记（`FSGAS_TagSource`）的事件，供任务系统、对话系统和 UI 动效精准感知。

### 3.3 二分有向图 DFS 环路检测 (Cycle Detection)
- **痛点**：策划可能配置相互反馈的规则（如“饥饿达到 200 挂载 饥饿标签” + “饥饿标签使 饥饿衰减加速 2.0 倍”），形成恶性失控正反馈甚至逻辑震荡。
- **解决方案**：
  - 在 `USGAS_StatThresholdRuleSet::IsDataValid` 中建立二分有向图模型：
    - 阈值规则生成有向边：`Stat:Sim.Stat.Hunger -> Tag:Sim.State.Hungry`；
    - 速率修正规则生成有向边：`Tag:Sim.State.Hungry -> Stat:Sim.Stat.Hunger`；
  - 采用标准 DFS 三色标记算法（0=未访问，1=访问中，2=已完成）：
    - 递归遍历各连通分量，若在探索路径中遇见状态为 1 的节点，说明存在有向回边；
    - 截取当前遍历路径生成完整的环路描述字符串（如 `Stat:Sim.Stat.Hunger -> Tag:Sim.State.Hungry -> Stat:Sim.Stat.Hunger`）；
    - 向数据验证上下文输出清晰明确的错误（`Context.AddError`）并返回 `EDataValidationResult::Invalid`，在编辑期彻底阻断问题资产落盘。

---

## 4. 自动化测试与验收通过证据

### 4.1 全量测试结果
在 `UnrealEditor-Cmd.exe` 无头环境下执行全量测试：
```
Automation RunTests CoreGAS; Quit
Exit Code: 0
Total Passed: 98, Total Failed: 0 (100% 通过)
```

### 4.2 WP-3.4 专属验收测试明细
1. **`CoreGAS.SimGAS.Rules.RateModifier` (通过)**：
   - 验证无标签时衰减倍率为 1.0f，每秒衰减 1 点（100 -> 99）；
   - 挂载条件标签后，倍率动态更新为 2.0f，每秒衰减 2 点（99 -> 97）；
   - 移除条件标签后，倍率平滑恢复为 1.0f，衰减速度恢复为 1 点/秒（97 -> 96）。
2. **`CoreGAS.SimGAS.Rules.EventImpulse` (通过)**：
   - 验证 -20 冲击直接修改属性至 80，并正确触发包含 Delta、NewValue 与 SourceName 的委托广播；
   - 验证下界超量扣除饱和钳制至 0；
   - 验证上界超量增加饱和钳制至 255；
   - 验证 `ApplySimImpulseByTag` 与 `ApplySimImpulseByEnum` 快捷包装调用正确性。
3. **`CoreGAS.SimGAS.Rules.GlobalFactor` (通过)**：
   - 验证子系统全局因子的设置、读取、覆盖与清除；
   - 验证 NPC 组件倍率联动计算：`RateMultiplier (2.0) * GlobalFactor (1.5) = 3.0f`；
   - 验证动态更新环境因子至 2.0f 实时产生 `4.0f` 倍率；清除因子后正确恢复至默认基准。
4. **`CoreGAS.SimGAS.Rules.DataValidationAndCycles` (通过)**：
   - 验证正常无环依赖规则（Hunger -> Hungry, Hungry -> Mood）通过校验（`Valid`）；
   - 验证正反馈环路依赖（Hunger -> Hungry -> Hunger）被成功检测并拦截（`Invalid`）；
   - 验证非法负倍率规则被拦截（`Invalid`）。

---

## 5. 门禁扫描证据
```
============================================================
   CoreGAS 模块单向依赖门禁检查 (WP0.4: AM ↛ CM)          
============================================================
插件根路径: <ProjectRoot>\Plugins\CoreGAS
------------------------------------------------------------
扫描文件总数: 65
白名单遗留项: 0 (目标于 WP2.4 清零)
非法违规项:   0
============================================================
 门禁通过：AM 模块未引入任何未授权的 CM 角色层依赖！
============================================================
```

---

## 6. 阶段总结与后续规划
至此，**Phase 3（数据驱动与扩展）**全部工作包已 100% 交付完毕：
- **WP-3.1 [AM] 标签体系升级与互斥组**：已完成；
- **WP-3.2 [AM] 阈值规则扩展 (迟滞与多规则)**：已完成；
- **WP-3.3 [AM] 存档与恢复**：已完成；
- **WP-3.4 [AM] Sim 规则扩展 (速率修正/事件冲击/环境因子/环路检测)**：已完成。

接下来将进入 **Phase 4（编辑器与工作台深化）**：
- **WP-4.1 [ED] 角色工作台 Workbench 升级与 Schema V2 适配**；
- **WP-4.2 [ED] 属性与规则可视化编辑与诊断**。
