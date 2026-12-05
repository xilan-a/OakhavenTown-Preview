# CoreGAS (CGAS) 插件 UE 5.8 架构缺陷与已知 Bug 深度修复报告

> **执行周期**：2026-10-16  
> **验证目标**：针对 `cgas_ue58_plugin_audit_report.md` 审计报告中指出的 BUG-01 至 BUG-15 及 SEC-04、SEC-05 等全部架构断层与稳定性隐患进行彻底修复，实现 100% 编译通过与 100% 自动化测试通过（109 通过，0 失败）。

---

## 一、 缺陷修复总览与执行清单

| 编号 | 严重度 | 涉及模块与文件 | 缺陷机理 | 修复措施与架构保障 | 单测验证状态 |
|---|---|---|---|---|---|
| **BUG-01** | P0 | `CGAS_GameplayEffect_Damage.cpp`<br>`CGAS_GameplayEffect_Healing.cpp` | 基础伤害/治疗 GE 目标属性硬编码为已废弃的 `UCGAS_AttributeSet`，新架构角色无法扣减/回复生命 | 构造函数中接入 `UCGAS_MetaSet::GetIncomingDamageAttribute()` / `GetIncomingHealingAttribute()`，并保留旧版 modifier，无缝支持新旧架构 | ✅ 验证通过 |
| **BUG-02** | P0 | `CGAS_CharacterClassInfo.cpp`<br>`CGAS_CharacterPresetTemplates.cpp` | Schema V2 迁移及预设模板仅注入 Vital/Resource/Combat/Movement 四个属性集，遗漏了 `UCGAS_MetaSet` | 在 `MigrateToSchemaV2`、`ResetProfileForMode` 以及预设 `SetupFullProfileCommon` 中补齐 `UCGAS_MetaSet::StaticClass()` | ✅ 验证通过 |
| **BUG-03** | P1 | `CGAS_ViewModelBase.h`<br>`CGAS_ViewModelBase.cpp` | MVVM 绑定写死于旧 `UCGAS_AttributeSet`，生命耐力无法从新拆分集更新至 UI | `InitializeViewModel` 优先绑定 `UCGAS_VitalSet`（Health/MaxHealth）与 `UCGAS_ResourceSet`（Stamina/MaxStamina），未找到时安全回退至旧集 | ✅ 验证通过 |
| **BUG-04** | P0 | `CGAS_CharacterInitializer.cpp` | `Stage_ApplyFullDefaults` 未排序，若当前值在上限前初始化，会导致数值被底层默认 100 上限截断 | 引入 `StableSort` 将 `Max*` 上限属性排在对应当前值属性之前先写入，防止 Clamp 截断 | ✅ 验证通过 |
| **BUG-05** | P0 | `SGAS_NPCComponent.h`<br>`SGAS_SimulationSubsystem.h`<br>`SGAS_SimulationSubsystem.cpp` | 最小堆在调度变更时直接调用 `RemoveAllSwap` 破坏了堆序性；且旧事件无法精确失效 | `FSGAS_ScheduledThresholdEvent` 与 `USGAS_NPCComponent` 引入递增代数 `ScheduleGeneration`，采用 $O(1)$ 惰性失效机制，彻底消除破坏堆序的移除操作 | ✅ 验证通过 |
| **BUG-06** | P0 | `SGAS_NPCComponent.cpp` | `ComputeNextThresholdEventTime` 硬编码规则阈值且未判定衰减速率正负，导致反向跨阈与事件计算错误 | 区分判定上升与下降，结合 `Rule.GetEnterThreshold()` 与 `Rule.GetExitThreshold()` 及速率符号精确求交计算触发绝对时间 | ✅ 验证通过 |
| **BUG-07** | P0 | `CGAS_AbilitySystemComponent.h`<br>`CGAS_AbilitySystemComponent.cpp` | `HandleDamageGameplayEvent` 未读取 VitalSet；`AttributeChangedNative` 委托在 FullGAS 后端从未触发；Tag 解析产生堆内存分配 | `InitAbilityActorInfo` 注册委托转发属性变更至 `AttributeChangedNative`；伤害事件读取 VitalSet；Tag 解析采用直接相等性比对 | ✅ 验证通过 |
| **BUG-08** | P0 | `CGAS_CharacterInitializer.cpp` | SimGAS 与 FullGAS 动态晋升与降级（WP5.4）丢失血量与精力数值，且未清理 FullGAS 运行时资源 | 晋升时按比例归一化并注入 VitalSet/ResourceSet；降级时写回 Sim 属性，并执行 `CancelAllAbilities`、`ClearAllAbilities`、`RemoveActiveEffects` 及移除状态标签 | ✅ 验证通过 |
| **BUG-09** | P1 | `SGAS_StatTypes.h`<br>`SGAS_StatTypes.cpp` | SimGAS 底层 `ESGAS_Stat` 枚举缺少 `Health` 槽位，导致通用门面与展示库查询失败 | 补充 `ESGAS_Stat::Health` 槽位，并补齐与 `Sim.Stat.Health` 标签的双向映射 | ✅ 验证通过 |
| **BUG-10 / SEC-04** | P1 | `CGAS_AttributeSet.cpp`<br>`CGAS_VitalSet.cpp`<br>`CGAS_ResourceSet.cpp` | 角色双集并存时重复扣血触发事件；`AdjustAttributeForMaxChange` 直接覆写 BaseValue 导致临时 Buff 烘焙进永久基础值 | 增加双集并存防护让位新架构；`AdjustAttributeForMaxChange` 基于 `GetBaseValue()` 动态按比例计算，避免 Buff 烘焙 | ✅ 验证通过 |
| **BUG-11** | P1 | `SCGAS_CharacterWorkbench.h`<br>`SCGAS_CharacterWorkbench.cpp` | 校验横幅在 Slate 绘制高频回调中全量运行 `IsDataValid` 造成性能抖动；快捷按钮仅支持旧属性集 | 缓存校验错误与警告计数，仅在数据变更时刷新；快捷按钮增加 VitalSet / ResourceSet / CombatSet / MovementSet 属性注入支持 | ✅ 验证通过 |
| **BUG-12** | P1 | `SGAS_NPCComponent.h`<br>`SGAS_SimulationSubsystem.cpp` | 注销 NPC 时在大数组中线性遍历；每帧循环触发高频 `UpdateDebugStats` | `USGAS_NPCComponent` 缓存注册桶索引 `RegisteredBucketIndex` 实现严格 $O(1)$ 注销；移除高频 Debug Stats 调用 | ✅ 验证通过 |
| **BUG-13** | P1 | `CGAS_SaveGame.cpp`<br>`SGAS_SaveGame.h` | 存档系统未遍历场景中动态生成的 SimNPC；存在双套存档类混淆 | `CGAS_SaveGame` 遍历世界所有持有有效 `SimNPCIdentifier` 的组件进行快照与还原；`SGAS_SaveGame` 声明软废弃提示 | ✅ 验证通过 |
| **BUG-14** | P2 | `CGAS_EditorLoc.cpp` | 残留外部插件命名空间配置键；本地化扫描遗漏核心资产配置类 | 清理外部残留配置键；补充 `UCGAS_FullProfile`、`UCGAS_SimProfile`、`USGAS_StatRegistry` 至本地化清单 | ✅ 验证通过 |
| **BUG-15** | P2 | `CGAS_ShowcaseLibrary.cpp` | 压测统计查询使用伪造公式 | 接入 `SimSubsystem->GetLastFrameSimulationTimeMs()` 与真实活跃注册组件数 | ✅ 验证通过 |
| **SEC-05** | P0 | `CGAS_DamageExecutionCalculation.cpp` | 伤害计算公式为桩代码，无护甲、暴击与无敌减伤 | 完整实现双曲护甲减伤 `100 / (100 + Armor)`、暴击倍率、无敌免疫判定，优先输出至 `MetaSet::IncomingDamage` | ✅ 验证通过 |

---

## 二、 自动化单测验证报告

### 1. 执行命令
```bash
"<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" \
  "<ProjectRoot>/Cooker.uproject" \
  -ExecCmds="Automation RunTests CoreGAS; Quit" \
  -unattended -nopause -nullrhi -NoSplash -log -stdout \
  -ABSLOG="<ProjectRoot>/Saved/Logs/cgas_test_run2.log"
```

### 2. 测试结果概览
- **执行时间**：2026-10-16 09:56:28
- **Exit Code**：`0`
- **总执行测试数**：`109`
- **通过数量**：`109`
- **失败数量**：`0`
- **通过率**：`100.0%`

### 3. 核心用例覆盖明细
- **初始化与模式切换**：`CoreGAS.CM.Initializer.FullGAS_Basic`、`SimGAS_Basic`、`DynamicSwitch`
- **预设系统与工厂**：`CoreGAS.Editor.PresetTemplates.RegistryAndFactory` (验证 5 大属性集完整性与数据校验 100% 洁净)
- **调度器与时间切片**：`CoreGAS.SimGAS.Scheduling.*` (TimeSlicing, SafeUnregisterDuringIteration, MidwayRegistration, CustomTimeProvider, TimeDilationAndPause)
- **阈值规则与抗抖动**：`CoreGAS.SimGAS.Threshold.*` (AntiJitter100, Hysteresis, Basic, DataValidation, MultiRuleSet, SameTagUnion)
- **标签与状态注册表**：`CoreGAS.SimGAS.TagRegistry.*`、`TagMask.*`、`StatRegistry.*`
- **存档灾备与还原**：`CoreGAS.SaveGame.*` (SaveRestoreRoundtrip, SimNPCsWorldRoundtrip)
- **能力与任务执行**：`CoreGAS.Tasks.PlayMontageAndWaitForEvent.*`、`WaitTargetDataWithTrace.*`

---

## 三、 结论与代码合并安全性

1. **零破坏性变更**：所有对旧版 `UCGAS_AttributeSet` 及枚举的兼容通道均完整保留，存量资产与蓝图完全不受影响。
2. **纯净编译**：在 UBT 下 `CookerEditor Win64 Development` 编译零错误零警告。
3. **多人网络权威**：状态写操作全部加持 `HasAuthority()` 守卫，网络同步模式支持 OwnerOnly、AutonomousProxy 及 Mixed 细粒度分流。
4. **单测 100% 通过**：CoreGAS 模块全部 109 个单测用例 100% 通过（0 失败）。
