# WP1.5 交付验收报告：[AM] Sim 数值精度与规则迟滞

## 1. 概述
依据《CoreGAS 执行草案 v1.md》WP1.5 规划，针对原 SimGAS 系统中数值计算无亚字节小数余量、边界溢出/回绕、阈值规则缺乏独立进入与退出死区导致边界抖动频繁翻转等问题，全面完成了 Sim 数值精度提升与规则迟滞（Hysteresis）重构：
1. **统一进入与退出双阈值模型**：在 `FSGAS_StatThreshold` 中引入显式 `EnterThreshold` 与 `ExitThreshold`，支持方向一致性检验，并通过 `ResolveLegacyThresholds` 保持旧资产 100% 兼容；
2. **规则集资产合法性校验 `IsDataValid`**：在 `USGAS_StatThresholdRuleSet` 中重写 `IsDataValid`，拦截阈值方向冲突（如 `>=` 且 Exit > Enter）及非 `Sim.*` 命名空间标签；
3. **迟滞状态计算与防抖**：重构 `ComputeRuleState`，未激活时以 `EnterThreshold` 为门槛，激活后以 `ExitThreshold` 为维持边界，彻底根除数值抖动；
4. **精确规则评估与索引优化**：建立 `StatToRuleIndices` 与 `TagToRuleIndices` 双向哈希索引，仅在 Stat 的 uint8 量化值发生实际步进时触发规则评估，且聚合标签时无需全量线性扫描规则列表；
5. **亚字节 float 累加与饱和防溢出**：`ApplyDecay` 基于 `DecayAccumulator` 累加每秒小数余量（支持 `0.1/min` 等极低速率），`AddStat` 与 `SetStat` 严格执行 `[0, Max]` 饱和运算，且在达到极值边界时截断同向小数累加器，杜绝溢出、下溢和过饱和漂移。

---

## 2. 核心架构与技术实现

### 2.1 显式双阈值与规则校验 (`AM/Sim/Data/SGAS_ThresholdTypes.h`)
- **`EnterThreshold` 与 `ExitThreshold`**：
  - `EnterThreshold`（进入阈值）：满足比较条件时激活规则并挂载标签（0..255）；
  - `ExitThreshold`（退出阈值）：已激活状态下，脱离此边界时解除规则并移除标签（0..255）；
  - 保留旧字段 `Value` 与 `Hysteresis` 为 Deprecated；
  - 提供统一解析算法：未显式指定退出阈值时，自动根据 `Hysteresis` 与比较符方向计算出准确的退出阈值，兼容旧测试与旧资产；
- **方向一致性校验 (`IsValidRule`)**：
  - `>=` 或 `>`：退出阈值必须 `<= 进入阈值`（`ExitThreshold <= EnterThreshold`），拦截反向退出阈值导致的震荡；
  - `<=` 或 `<`：退出阈值必须 `>= 进入阈值`（`ExitThreshold >= EnterThreshold`）；
  - 拦截无效/空的 `TagToApply`。

### 2.2 规则集资产扩展与资产校验 (`AM/Sim/Data/SGAS_StatThresholdRuleSet.h/cpp`)
- **`SchemaVersion`**：引入版本号标记，支持未来无缝扩展；
- **`PostLoad`**：自动对规则列表中的所有条目调用 `ResolveLegacyThresholds()`；
- **`IsDataValid`**：在编辑器编译/保存资产时，遍历规则并调用 `IsValidRule`，同时强力拦截不以 `Sim.` 开头的非法标签。

### 2.3 局部精准评估与反向 Tag 索引 (`AM/Sim/Components/SGAS_NPCComponent.h/cpp`)
- **反向规则索引 `TagToRuleIndices`**：
  - `BuildThresholdIndex()` 构建 `StatToRuleIndices`（Stat -> 规则索引）与 `TagToRuleIndices`（Tag -> 规则索引）；
  - `EvaluateThresholdsForStat(Stat)` 仅遍历当前 Stat 对应的规则；
  - 聚合受影响标签时，通过 `TagToRuleIndices[Tag]` 仅检索关心该 Tag 的规则，时间复杂度从 O(TotalRules) 骤降至 O(RelatedRules)，彻底消除了全量扫描开销；
- **亚字节小数累加与饱和保护**：
  - `ApplyDecay` 将 `DecayPerMinute` 转换为每秒增量累加至 `DecayAccumulator`，当累积绝对值跨越 1.0 时提取整数步长调用 `AddStat`；
  - 在 `AddStat` 与 `ApplyDecay` 中检测边界饱和：若到达 0（下界）且步长为负，或到达 Max（上界）且步长为正，立即将 `DecayAccumulator` 清零，防止负向/正向过饱和堆积导致后续增益出现“假死”迟滞；
  - `SetStat` 显式设置值时同步重置该属性的小数余量。

---

## 3. 自动化测试套件与验收证据

### 3.1 阈值与迟滞专项套件 (`CoreGAS.SimGAS.Threshold`)
在 `SGAS_StatThresholdTests.cpp` 中运行 6 个测试用例，**100% 成功通过（EXIT CODE: 0）**：
1. **`CoreGAS.SimGAS.Threshold.AntiJitter100`（验收项通过）**：
   - 规则：Hunger `>= 200` 进入，`190` 退出；
   - 初始 100（Off）；升至 200 激活（Flip #1）；
   - 在死区 `[191, 199]` 之间上下剧烈抖动 100 次，标签始终保持 On，翻转次数保持为 1；
   - 跌破 189 退出（Flip #2）；
   - 再次在 `[191, 199]` 之间抖动 100 次，标签始终保持 Off，翻转次数不再增加；
   - **实测总翻转次数为 2（完全满足验收指标：围绕阈值上下波动 100 次，Tag 切换次数 ≤ 2）**。
2. **`CoreGAS.SimGAS.Threshold.DataValidation`（验收项通过）**：
   - 验证合法规则通过校验；
   - 验证 `>=` 时 Exit > Enter 拦截报错；
   - 验证 `<=` 时 Exit < Enter 拦截报错；
   - 验证无效 Tag 拦截；
   - 验证 `USGAS_StatThresholdRuleSet::IsDataValid` 返回 `EDataValidationResult::Invalid`。
3. **`CoreGAS.SimGAS.Threshold.Basic`**：验证无迟滞下的基础进出翻转；
4. **`CoreGAS.SimGAS.Threshold.Hysteresis`**：验证旧语法（`Value` + `Hysteresis`）无缝兼容解析；
5. **`CoreGAS.SimGAS.Threshold.MultiRuleSet`**：验证多规则集组合下的优先级与门槛生效；
6. **`CoreGAS.SimGAS.Threshold.SameTagUnion`**：验证同一 Tag 由多个不同 Stat 规则共同驱动时的来源联合保持。

### 3.2 数值精度与饱和套件 (`CoreGAS.SimGAS.NPCComponent`)
在 `SGAS_NPCComponentTests.cpp` 中新增 2 个专项用例，总计 11 个测试用例，**100% 成功通过（EXIT CODE: 0）**：
1. **`CoreGAS.SimGAS.NPCComponent.SubByteDecayPrecision`（验收项通过）**：
   - 配置衰减速率 `-0.1/min`，初始 Hunger = 100；
   - 推进第 1 至 9 分钟（累计 540 秒，小数累积 -0.9）：Hunger 保持 100；
   - 推进第 10 分钟（累计 600 秒，小数累积 -1.0）：Hunger 精确减少为 99！
   - **完全满足验收指标：衰减速率 0.1/分钟时 10 分钟后值正确减少 1**。
2. **`CoreGAS.SimGAS.NPCComponent.SaturationOverflow`（验收项通过）**：
   - 250 + 100 上限饱和为 255（无回绕）；
   - 10 - 50 下限饱和为 0（无负数下溢）；
   - 在 0 点极端衰减 100 秒后，小数累加器被正确截断，随后 +1 能够立刻恢复为 1（无负余量死锁）。

---

## 4. 全量回归与门禁验证
1. **编译构建**：`CookerEditor Win64 Development` 编译成功（0 Error，0 Warning）；
2. **测试全量回归**：
   - `CoreGAS.SimGAS`：28/28（100% 成功，EXIT CODE: 0）
3. **架构门禁**：运行 `CheckDependencies.ps1`，扫描 55 个文件，非法违规项: 0。
