# WP-4.3 规划与设计草案：差异检查与资产校验器 (Diff Checker & Validator)

> **任务标识**：WP-4.3 [ED]  
> **所属阶段**：阶段 4 - 工作台多态支持与模式专属体验  
> **创建日期**：2026-10-02  
> **状态**：规划中 (In Planning)  

---

## 1. 目标与背景

随着 WP-4.1 (Profile 多态对接与模式切换) 与 WP-4.2 (模拟预览与纯计算核心) 的顺利交付，CoreGAS 角色工作台已具备完整的架构分层多态支持。然而，由于 `FullGAS` 与 `SimulatedNPC` 两种模式使用截然不同的底层属性体系（GameplayAttribute vs SimStat）与标签逻辑（FGameplayTag 集合 vs 64位 TagMask 与阈值规则），策划在日常配置中容易产生配置失误：
1. **迟滞区间死锁 (Hysteresis Deadlock)**：在 Sim 模式下，若进入阈值与退出阈值逻辑颠倒（例如 `>= 200` 触发，却设置退出阈值为 `220`），将导致状态刚激活即退出，甚至形成高频抖动；
2. **废弃标签或空指针引用**：引用了已废弃（`bDeprecated`）的 Sim 标签，或在属性集中包含空指针、未注册属性；
3. **缺乏实时可视化反馈**：传统的 `IsDataValid` 仅在显式点击校验或保存资产时触发，策划在工作台编辑时无法实时感知配置合法性；
4. **差异缺乏直观对比**：策划在切换模式或调整大量属性后，无法快速了解相比磁盘或模式基准发生了哪些改动。

**WP-4.3 的核心任务**：
1. **深度增强 `UCGAS_CharacterClassInfo::IsDataValid`**：
   - 增加迟滞死锁/颠倒检测（Hysteresis Inversion Check）；
   - 增加废弃标签引用检测（Deprecated Tag Usage Warning）；
   - 增加 FullGAS 模式核心属性集完整性与属性真实性校验；
2. **工作台实时校验横幅 (`SCGAS_ValidationBanner`)**：
   - 在 `SCGAS_CharacterWorkbench` 顶部集成动态校验条；
   - 实时求值当前资产状态（Valid / Warning / Error），支持一键展开查看所有问题列表及定位建议；
3. **差异检查与变更审查 (`FCGAS_ClassInfoDiffChecker`)**：
   - 提供配置差异比较引擎，能够对比当前编辑状态与基准状态的字段增删改；
   - 在工作台提供“变更差异 (Diff)”检查按钮与对话框/浮层，列出被修改的属性、能力、标签与规则集；
4. **自动化测试与门禁验证**：
   - 编写 `CGAS_CharacterClassInfoValidationTests` 验证迟滞反转、废弃标签、空指针与有效配置；
   - 确保 `CheckDependencies.ps1` 门禁 0 违规，AM ↛ CM 铁律完好。

---

## 2. 详细技术方案设计

### 2.1 资产校验器深度升级 (`UCGAS_CharacterClassInfo::IsDataValid`)

```mermaid
flowchart TD
    Start["开始校验 IsDataValid"] --> CheckProfile{"Profile 是否存在?"}
    CheckProfile -- 否 --> ErrNoProfile["Error: 缺少 Profile"]
    CheckProfile -- 是 --> Mode{"RuntimeMode 判定"}

    Mode -- FullGAS --> FullCheck["FullGAS 检查"]
    FullCheck --> CheckSets["检查 AttributeSets 包含核心 4 套件且无 nullptr"]
    FullCheck --> CheckAttrs["检查 InitialAttributeOverrides 属性是否已注册"]
    FullCheck --> CheckAbilities["检查 DefaultAbilities 类有效性"]

    Mode -- SimulatedNPC --> SimCheck["SimulatedNPC 检查"]
    SimCheck --> CheckRegistry["检查 StatRegistry 与 TagRegistry"]
    SimCheck --> CheckOverrides["检查 InitialStatOverrides 在上限内"]
    SimCheck --> CheckTags["检查 InitialTags 是否在位图中 & 是否已废弃"]
    SimCheck --> CheckRules["检查 ThresholdRuleSets 迟滞逻辑与合法性"]

    CheckRules --> CheckHysteresis{"迟滞死锁校验"}
    CheckHysteresis -- "GTE/GT 且 Exit > Enter" --> ErrHyst1["Error: 迟滞区间颠倒死锁"]
    CheckHysteresis -- "LTE/LT 且 Exit < Enter" --> ErrHyst2["Error: 迟滞区间颠倒死锁"]
    CheckHysteresis -- "Enter == Exit" --> WarnHyst["Warning: 边界重合可能抖动"]
```

#### 迟滞防抖校验数学准则：
- **上界型（`>=` 或 `>`）**：
  - 正常预期：`EnterThreshold >= ExitThreshold`（例如：数值升到 200 激活标签，降到 180 解除）；
  - 颠倒异常：`ExitThreshold > EnterThreshold`（例如数值升到 200 激活，但由于 200 < 220 立即被判定为解除）。**严格判定为 Error**；
- **下界型（`<=` 或 `<`）**：
  - 正常预期：`EnterThreshold <= ExitThreshold`（例如：数值降到 30 激活饥饿标签，升到 50 解除）；
  - 颠倒异常：`ExitThreshold < EnterThreshold`（例如数值降到 30 激活，但由于 30 > 20 立即被判定为解除）。**严格判定为 Error**；
- **重合（`EnterThreshold == ExitThreshold`）**：
  - 若未开启防抖区间，给出 Warning：“阈值紧贴，边界悬停时可能引发高频状态闪烁”。

---

### 2.2 工作台实时校验状态横幅 (`SCGAS_ValidationBanner`)

在 `SCGAS_CharacterWorkbench.cpp` 的顶部导航下方放置轻量化横幅：
- **绿色盾牌 (Valid)**：`✔ 配置完备，无发现错误或潜在隐患`；
- **黄色告警 (Warning)**：`⚠ 发现 N 项潜在隐患 (点击展开查看)`；
- **红色告警 (Error)**：`✖ 发现 N 项配置错误 (保存或实机运行可能崩溃)`；
- 点击横幅弹出带有行号与具体字段建议的富文本弹窗/详情列表。

---

### 2.3 差异检查器 (`FCGAS_ClassInfoDiffChecker`)

工作台提供独立差异分析工具：
- 支持对比 `UCGAS_CharacterClassInfo` 的当前修改与磁盘已保存对象；
- 支持列出：
  - 运行时模式变更（`FullGAS` ↔ `SimulatedNPC`）；
  - 属性覆盖增删改（Attribute Overrides / Stat Overrides）；
  - 能力与规则集增删；
- 采用 Slate 表格直观展示：`[字段名] [旧值] -> [新值]`。

---

## 3. 实施步骤

1. **第 1 步：增强 `CGAS_CharacterClassInfo.cpp` 的 `IsDataValid`**：
   - 补全 FullGAS 核心套件与属性合法性校验；
   - 补全 SimulatedNPC 迟滞区间颠倒检测与废弃标签预警；
2. **第 2 步：实现差异比较器 `CGAS_CharacterClassInfoDiff`**：
   - 编写轻量纯函数比较类，输出 `TArray<FCGAS_DiffEntry>`；
3. **第 3 步：在工作台集成实时校验横幅与差异面板**：
   - 在 `SCGAS_CharacterWorkbench` 增加实时校验求值、横幅控件与差异审查入口；
4. **第 4 步：编写自动化单元测试**：
   - 编写 `CGAS_CharacterClassInfoValidationTests.cpp`（覆盖迟滞反转、废弃标签、空指针与有效性）；
   - 编写差异比较单测；
5. **第 5 步：编译、依赖门禁检查与全量测试**：
   - 验证 UBT 编译 0 报错；
   - 运行 `CheckDependencies.ps1` 确保门禁通过；
   - 运行全量测试确保用例全部通过；
6. **第 6 步：双向输出交付报告 `WP-4.3.md`**。
