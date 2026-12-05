# CoreGAS (CGAS) 插件 UE 5.8 深度审计全量缺陷修复实施方案

> **文档归档**：
> 1. 项目路径：`Plugins/CoreGAS/Docs/CGAS_Audit_Remediation_Plan.md`
> 2. 桌面归档：`<UserHome>\Desktop\UE_documentation\info_e90aff3e-eb7a-4b7a-89dd-9ff2da2df0d1\CGAS_Audit_Remediation_Plan.md`
> **审计源文件**：`<UserHome>\Desktop\cgas_ue58_plugin_audit_report.md`
> **执行标准**：服务端权威性保证、C++ 简短条件单行化规范、零硬编码、GameplayTag Category 约束校验、自动化测试 100% 保持通过。

---

## 一、 修复清单与责任模块映射表

| 编号 | 优先级 | 影响范围 / 定位 | 根因摘要 | 修复方案与工程落地细节 |
| :--- | :--- | :--- | :--- | :--- |
| **BUG-01** | **P0** | `AM/Full/CGAS_GameplayEffect_Damage.cpp`<br>`AM/Full/CGAS_GameplayEffect_Healing.cpp` | 伤害/治疗 GE 仅修改已废弃的 `UCGAS_AttributeSet` 属性，导致挂载 `VitalSet`+`MetaSet` 的 V2 角色无法收到伤害与治疗 | 引入 `UCGAS_MetaSet::GetIncomingDamageAttribute()` / `IncomingHealingAttribute()` 作为主通道，同时保留旧通道 Modifier 保证 100% 向后兼容 |
| **BUG-02** | **P0** | `CM/Data/CGAS_CharacterClassInfo.cpp`<br>`CM/CharacterEditor/CGAS_CharacterPresetTemplates.cpp` | Schema V2 迁移、重置及预设模板创建时默认属性集漏掉了 `UCGAS_MetaSet` | 在所有生成 FullProfile 核心属性集的位置补充注入 `UCGAS_MetaSet::StaticClass()` |
| **BUG-03** | **P0** | `CM/Runtime/UI/CGAS_ViewModelBase.h`<br>`CM/Runtime/UI/CGAS_ViewModelBase.cpp` | MVVM 视图模型在 `InitializeViewModel` 中只认 `UCGAS_AttributeSet`，V2 角色无法更新 UI | 优先检索并绑定 `UCGAS_VitalSet` 与 `UCGAS_ResourceSet`，若不存在再回退至旧版 `UCGAS_AttributeSet` |
| **BUG-04** | **P0** | `CM/Init/CGAS_CharacterInitializer.cpp`<br>`CM/CharacterEditor/CGAS_CharacterPresetTemplates.cpp` | `Stage_ApplyFullDefaults` 遍历写入属性未对上限（Max*）优先排序，导致预设角色出生耐力/生命被默认上限错误截断 | 在应用覆盖前使用 `StableSort` 将名称含 `Max` 的属性排在前面；在预设模板中调整顺序保证 `Max*` 优先注册 |
| **BUG-05** | **P0** | `AM/Sim/Subsystems/SGAS_SimulationSubsystem.h`<br>`AM/Sim/Subsystems/SGAS_SimulationSubsystem.cpp` | `ScheduleThresholdEvent` 中调用 `RemoveAllSwap` 破坏了二叉最小堆的不变量且未 `Heapify` | 引入 `Generation` 代数令牌进行惰性失效，或在必要交换后强制 `Heapify()`，消除乱序堆退化 |
| **BUG-06** | **P0** | `AM/Sim/Components/SGAS_NPCComponent.cpp` | `ComputeNextThresholdEventTime` 忽略比较运算符分支（>=, <=, >, <）、未读取 `GetExitThreshold()` 且忽略了整数量化累加步长 | 完整重写唤醒预测计算，根据当前是否激活与比较符号精确定位目标阈值及跨越所需时间 |
| **BUG-07** | **P0** | `CM/Runtime/Components/CGAS_AbilitySystemComponent.h`<br>`CM/Runtime/Components/CGAS_AbilitySystemComponent.cpp` | 1. `HandleDamageGameplayEvent` 仅读取旧版属性集；<br>2. `AttributeChangedNative` 委托从不广播；<br>3. `ResolveAttributeByTag` 堆内存高频分配 | 1. 优先读取 `VitalSet`；<br>2. 增加 `BindAttributeSourceDelegates()` 转发属性变更；<br>3. 使用直接 Tag 相等判断替代字符串堆分配与子串匹配 |
| **BUG-08** | **P0** | `CM/Init/CGAS_CharacterInitializer.cpp` | `PromoteSimToFull` / `DemoteFullToSim` 仅转移 Tag，未双向同步生命与精力比例，降级未清理 ActiveEffects 与 InitializedTag | 双向同步归一化生命/精力数值；降级时取消并清空技能、清空 Active GEs、重置 `CoreGAS.State.Initialized` 标签 |
| **BUG-09** | **P1** | `AM/Sim/Data/SGAS_StatTypes.h`<br>`AM/Sim/Data/SGAS_StatTypes.cpp` | `ESGAS_Stat` 枚举与 `FSGAS_StatId` 映射表中缺少 `Health`，导致 `Sim.Stat.Health` 门面操作恒失效 | 在 `ESGAS_Stat` 中增加 `Health` 槽位，并补齐 `FromLegacyEnum` / `ToLegacyEnum` 中对 `Sim.Stat.Health` 的双向解析 |
| **BUG-10** | **P1** | `AM/Full/CGAS_AttributeSet.cpp`<br>`CM/Runtime/Character/CGAS_PlayerState.cpp` | 构造函数若生成旧属性集，与 V2 拆分集并存时造成二次伤害结算 | 在 `UCGAS_AttributeSet::PostGameplayEffectExecute` 头部增加守卫：若 ASC 同时挂载了 `VitalSet` 与 `MetaSet`，让位给新架构直接 return |
| **BUG-11** | **P1** | `CM/CharacterEditor/SCGAS_CharacterWorkbench.h`<br>`CM/CharacterEditor/SCGAS_CharacterWorkbench.cpp` | 1. 快捷添加按钮填入旧属性；<br>2. `BuildValidationBanner` Slate 绘制 Lambda 中每帧调用 `IsDataValid` 与同步加载 | 1. 改为添加 `VitalSet` / `ResourceSet` 属性；<br>2. 缓存校验错误/警告计数，仅在 `RefreshValidation` 时计算更新，Slate Lambda 直接读取缓存 |
| **BUG-12** | **P1** | `AM/Sim/Components/SGAS_NPCComponent.h`<br>`AM/Sim/Components/SGAS_NPCComponent.cpp`<br>`AM/Sim/Subsystems/SGAS_SimulationSubsystem.cpp` | 1. `UpdateDebugStats` 每次属性变动均拼接 12 行字符串；<br>2. `RegisterComponent` 遍历所有桶及所有元素，批量生成呈 $O(N^2)$ | 1. 移除 `ApplyStatChange`、`OnRep`、`ApplyDecay` 中的自动拼接，改为显式刷新；<br>2. 组件记录 `RegisteredBucketIndex`，采用轮询入桶实现严格 $O(1)$ 注册与注销 |
| **BUG-13** | **P1** | `AM/Persist/CGAS_SaveGame.cpp`<br>`AM/Persist/SGAS_SaveGame.h` | `CaptureFromWorld` / `ApplyToWorld` 仅保存玩家控制器，漏存带 `SimNPCIdentifier` 的 NPC | 遍历世界中所有带有效 `SimNPCIdentifier` 的 `USGAS_NPCComponent` 一同存档与读档；将 `USGAS_SaveGame` 标记为 Deprecated |
| **BUG-14** | **P2** | `Common/CGAS_EditorLoc.cpp` | 残留外部插件配置键 `"NormalInventory.Localization"`；未本地化 `FullProfile` / `SimProfile` | 清理无关配置键；将 `UCGAS_FullProfile`、`UCGAS_SimProfile`、`USGAS_StatRegistry` 加入反射本地化列表 |
| **BUG-15** | **P2** | `CM/Showcase/CGAS_ShowcaseLibrary.cpp` | `GetCrowdBenchmarkStats` 用伪造公式计算耗时 | 改为直接读取 `SimSubsystem->GetLastFrameSimulationTimeMs()` 和真实活跃组件数 |
| **SEC-05** | **P1** | `AM/Full/CGAS_DamageExecutionCalculation.cpp` | 伤害计算器为半成品桩代码，未捕获攻防暴击，且指向旧属性 | 落地工业级双曲护甲减伤、暴击、无敌免疫，优先输出至 `MetaSet::IncomingDamage`，回退兼容旧架构 |
| **SEC-04** | **P1** | `AM/Full/CGAS_VitalSet.cpp`<br>`AM/Full/CGAS_ResourceSet.cpp`<br>`AM/Full/CGAS_AttributeSet.cpp` | `AdjustAttributeForMaxChange` 基于 `GetCurrentValue` 调整导致临时 Buff 烘焙进 `BaseValue` | 改为基于 `GetBaseValue` 调整，且仅在数值变动时才调用 `SetNumericAttributeBase` |

---

## 二、 实施顺序规划

1. **第一批次：底层数据类型与枚举补全 (BUG-09)**
   - `SGAS_StatTypes.h`: 增加 `ESGAS_Stat::Health`
   - `SGAS_StatTypes.cpp`: 增加 `Sim.Stat.Health` 映射

2. **第二批次：FullGAS 战斗与属性集管线贯通 (BUG-01, BUG-02, BUG-10, SEC-05, SEC-04)**
   - `CGAS_GameplayEffect_Damage.cpp` / `CGAS_GameplayEffect_Healing.cpp`
   - `CGAS_CharacterClassInfo.cpp` / `CGAS_CharacterPresetTemplates.cpp`
   - `CGAS_AttributeSet.cpp` / `CGAS_VitalSet.cpp` / `CGAS_ResourceSet.cpp`
   - `CGAS_DamageExecutionCalculation.cpp`

3. **第三批次：ASC 与门面接口、角色初始化与双态转换 (BUG-04, BUG-07, BUG-08, BUG-03)**
   - `CGAS_AbilitySystemComponent.h` / `CGAS_AbilitySystemComponent.cpp`
   - `CGAS_CharacterInitializer.cpp`
   - `CGAS_ViewModelBase.h` / `CGAS_ViewModelBase.cpp`

4. **第四批次：SimGAS 最小堆调度与性能优化 (BUG-05, BUG-06, BUG-12)**
   - `SGAS_NPCComponent.h` / `SGAS_NPCComponent.cpp`
   - `SGAS_SimulationSubsystem.h` / `SGAS_SimulationSubsystem.cpp`

5. **第五批次：存档、展示库与编辑器工作台优化 (BUG-11, BUG-13, BUG-14, BUG-15)**
   - `CGAS_SaveGame.cpp` / `SGAS_SaveGame.h`
   - `CGAS_ShowcaseLibrary.cpp`
   - `CGAS_EditorLoc.cpp`
   - `SCGAS_CharacterWorkbench.h` / `SCGAS_CharacterWorkbench.cpp`

6. **第六批次：全量编译构建与自动化单测回归 (100% 通过)**
   - 运行编译命令验证零警告编译通过
   - 执行 `Automation RunTests CoreGAS` 确保全部单测 100% 通过
