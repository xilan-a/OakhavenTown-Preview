# CoreGAS WP1.1 交付报告：生命值/资源的正确性与 Meta 属性

## 1. 概述与目标

WP1.1 为 CoreGAS 属性模块（AM）阶段 1 的核心止血工作包。其主要目标为：
1. 建立属性上限调整策略机制（`Keep` / `KeepRatio` / `FillDelta`），确保 `MaxHealth` / `MaxStamina` 变动时当前值合法缩放；
2. 引入规范的 Meta 属性 `IncomingDamage` 与 `IncomingHealing`（纯服务端瞬时通道，不复制），在 `PostGameplayEffectExecute` 中实现统一结算与伤害/治疗管线；
3. 建立服务端权威委托：`OnHealthChanged`、`OnOutOfHealth`（单次触发保护）、`OnMaxChanged`；
4. 强制 `MaxHealth` 下限 $\ge 1.0$，防止除以零或非法负数；
5. 提供示例 `GameplayEffect`（C++ 即时伤害与治疗效果）；
6. **【重大架构解耦】彻底消除 `CGAS_AttributeSet.cpp` 对角色模块 `CM/` 头文件的历史依赖**，将依赖检查白名单由 4 项缩减为 3 项。

---

## 2. 改动文件清单

| 文件路径 | 变更类型 | 说明 |
|---|---|---|
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Common/CGAS_AttributeTypes.h` | 新增 | 定义 `ECGAS_AttributeMaxChangePolicy`（Keep, KeepRatio, FillDelta） |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Common/CGAS_Tags.h` | 修改 | 新增 `SetByCaller.Damage` 与 `SetByCaller.Healing` 标签声明 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Common/CGAS_Tags.cpp` | 修改 | 注册 `SetByCaller.Damage` 与 `SetByCaller.Healing` 标签 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Full/CGAS_GameplayEffect_Damage.h` | 新增 | C++ 即时伤害效果类，提供 `MakeDamageSpec` 工厂方法 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Full/CGAS_GameplayEffect_Damage.cpp` | 新增 | 绑定 `IncomingDamage` 与 `SetByCaller.Damage` 动态修饰器 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Full/CGAS_GameplayEffect_Healing.h` | 新增 | C++ 即时治疗效果类，提供 `MakeHealingSpec` 工厂方法 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Full/CGAS_GameplayEffect_Healing.cpp` | 新增 | 绑定 `IncomingHealing` 与 `SetByCaller.Healing` 动态修饰器 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Full/CGAS_AttributeSet.h` | 修改 | 声明 Meta 属性、策略属性与访问器、3 类服务端权威事件委托 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Full/CGAS_AttributeSet.cpp` | 修改 | 实现属性策略缩放、伤害/治疗结算管线、单次致死广播，移除 CM 依赖 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/CM/Runtime/Components/CGAS_AbilitySystemComponent.h` | 修改 | 增加 `HandleDamageGameplayEvent` 声明与 `bDamageEventBound` 保护 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Components/CGAS_AbilitySystemComponent.cpp` | 修改 | 在 `InitAbilityActorInfo` 中订阅标准事件，桥接至 `ReceiveDamage` |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Full/Tests/CGAS_AttributeSetTests.cpp` | 新增 | 5 个全功能自动化测试用例，覆盖 WP1.1 所有验收项 |
| `Plugins/CoreGAS/Scripts/CheckDependencies.ps1` | 修改 | 移除 `CGAS_AttributeSet.cpp` 白名单条目 |

---

## 3. 设计决策与取舍

### 3.1 上限调整策略（MaxScalingPolicy）
- **枚举设计**：`ECGAS_AttributeMaxChangePolicy` 提供三种行为：
  - `Keep`：当前值保持不变，仅当超过新上限时截断（适合耐力等消耗型资源）；
  - `KeepRatio`：保持比例不变（例如 50/100 在上限扩至 200 后变为 100/200，适合生命值/护盾）；
  - `FillDelta`：获得等额增量提升（例如 50/100 在上限扩至 200 后变为 150/200，适合等级突破/升级即满血体验）。
- **生命周期覆盖**：不仅在 `PostAttributeChange` 中处理运行时 Buff/装备调整，还在 `PreAttributeChange` 与 `PreAttributeBaseChange` 中将 `MaxHealth` 严格截断至 $\ge 1.0f$，杜绝除零崩溃。

### 3.2 Meta 属性管道化结算
- `IncomingDamage` 与 `IncomingHealing` 声明为非同步属性（无 `ReplicatedUsing`），仅在服务端作为即时计算的输入管道。
- `PostGameplayEffectExecute` 集中计算：
  1. 读取并清零 Meta 数值；
  2. 结合当前生命计算最终 Health 并 Clamp 在 `[0, MaxHealth]`；
  3. 广播 `OnHealthChanged(Instigator, Causer, Spec, Magnitude, OldHealth, NewHealth)`；
  4. 恢复生命后自动重置 `bOutOfHealthBroadcasted` 标记，使得复活后再次致死能正确重新触发。

### 3.3 架构解耦（AM ↛ CM）
- **原问题**：旧版 `CGAS_AttributeSet.cpp` 直接 `#include "CM/Runtime/Components/CGAS_AbilitySystemComponent.h"` 并 Cast 调用 `ReceiveDamage`，违反单向依赖铁律。
- **解耦方案**：
  - `CGAS_AttributeSet` 仅面向基类 `UAbilitySystemComponent` 编程，通过标准 `TargetASC->HandleGameplayEvent(CGAS_Tags::Event::Damage::Received, &EventData)` 发送标准事件；
  - 角色层 `UCGAS_AbilitySystemComponent`（CM）作为消费者，在其 `InitAbilityActorInfo` 中自然监听该标准 Tag 事件，并转化为上层所需的 `FCGAS_DamageResolvedData` 广播 Native 委托与 Multicast RPC。
  - 此设计使 `CGAS_AttributeSet` 完全脱离角色层，AM 达到 100% 独立内聚。

---

## 4. 验收项逐条测试证据

运行引擎自动化测试：
`UnrealEditor-Cmd.exe Cooker.uproject -ExecCmds="Automation RunTests CoreGAS.AttributeSet; Quit"`

### 测试结果概览
- **自动化测试用例数**：5
- **通过数**：5 (100%)
- **失败数**：0

### 逐项测试记录与日志证据

1. **`CoreGAS.AttributeSet.MaxHealthLowerBound` [通过]**
   - **验证点**：测试输入非法负数或零上限时，`MaxHealth` 强制下限 $\ge 1.0f$；`Health` 超限或负数时自动截断在 `[0, MaxHealth]`。
   - **日志**：`Result={Success} Name={MaxHealthLowerBound} Path={CoreGAS.AttributeSet.MaxHealthLowerBound}`

2. **`CoreGAS.AttributeSet.MaxScalingPolicies` [通过]**
   - **验证点**：
     - `Keep` 模式：上限 100 增至 200，生命保持 50 不变；
     - `KeepRatio` 模式：上限 100 增至 200，生命按 50% 缩放至 100；上限 200 降至 80，生命缩放至 40；
     - `FillDelta` 模式：上限 100 增至 200 (+100)，生命由 50 变为 150。
   - **日志**：`Result={Success} Name={MaxScalingPolicies} Path={CoreGAS.AttributeSet.MaxScalingPolicies}`

3. **`CoreGAS.AttributeSet.DamagePipeline` [通过]**
   - **验证点**：通过 `UCGAS_GameplayEffect_Damage` 施加 35 点伤害，Health 减少至 65，`IncomingDamage` 被清零，`OnHealthChanged` 权威广播 1 次，携带正确 Instigator 与数值；过量致死伤害（150 点）将生命值精准截断至 0 而非负数。
   - **日志**：`Result={Success} Name={DamagePipeline} Path={CoreGAS.AttributeSet.DamagePipeline}`

4. **`CoreGAS.AttributeSet.SingleOutOfHealthTrigger` [通过]**
   - **验证点**：非致死伤害不触发 `OnOutOfHealth`；致死瞬间触发且仅触发 1 次，并赋予 `State.Dead` 标签；角色死亡后继续施加过量伤害不重复触发；通过治疗恢复生命后，再次受到致死伤害可正常触发第 2 次。
   - **日志**：`Result={Success} Name={SingleOutOfHealthTrigger} Path={CoreGAS.AttributeSet.SingleOutOfHealthTrigger}`

5. **`CoreGAS.AttributeSet.HealingPipeline` [通过]**
   - **验证点**：通过 `UCGAS_GameplayEffect_Healing` 施加 40 点治疗，生命值由 30 恢复至 70，`IncomingHealing` 清零，`OnHealthChanged` 广播负 Magnitude (-40)；过量治疗（100 点）精准截断至 `MaxHealth` (100)。
   - **日志**：`Result={Success} Name={HealingPipeline} Path={CoreGAS.AttributeSet.HealingPipeline}`

---

## 5. 依赖门禁检查验证

执行门禁脚本：`powershell -ExecutionPolicy Bypass -File Plugins/CoreGAS/Scripts/CheckDependencies.ps1`

```
============================================================
   CoreGAS 模块单向依赖门禁检查 (WP0.4: AM ↛ CM)          
============================================================
插件根路径: <ProjectRoot>\Plugins\CoreGAS
[白名单豁免 - 计划于 WP3.3 (存档采用 AttributeSource 或通用 ASC 解耦) 解耦] Source\CoreGAS\Private\AM\Persist\CGAS_SaveGame.cpp:7
   #include "CM/Runtime/Character/CGAS_CharacterBase.h"
[白名单豁免 - 计划于 WP2.4 (FCGAS_CharacterInitializer 统一注入) 解耦] Source\CoreGAS\Private\AM\Sim\Components\SGAS_NPCComponent.cpp:5
   #include "CM/Data/CGAS_CharacterClassInfo.h"
[白名单豁免 - 计划于 WP2.4 (测试对齐统一初始化管线) 解耦] Source\CoreGAS\Private\AM\Sim\Tests\SGAS_NPCComponentTests.cpp:8
   #include "CM/Data/CGAS_CharacterClassInfo.h"
------------------------------------------------------------
扫描文件总数: 42
白名单遗留项: 3 (目标于 WP2.4 清零)
非法违规项:   0
============================================================
 门禁通过：AM 模块未引入任何未授权的 CM 角色层依赖！
============================================================
```

白名单成功由 4 项减少至 3 项（`CGAS_AttributeSet.cpp` 完全移除）。

---

## 6. 后续排期与衔接

WP1.1 已完整交付，下一阶段工作包为：
- **WP1.2 [AM] AttributeSet 拆分**：
  - 将庞大的 `UCGAS_AttributeSet` 拆分为领域内聚的集合：
    - `UCGAS_VitalSet`（Health, MaxHealth, Shield）
    - `UCGAS_ResourceSet`（Stamina, MaxStamina）
    - `UCGAS_CombatSet`（Armor, AttackPower 等）
    - `UCGAS_MovementSet`（MoveSpeed 与 CharacterMovementComponent 联动）
    - `UCGAS_MetaSet`（IncomingDamage, IncomingHealing）
  - 保留 `UCGAS_AttributeSet` 作为 Deprecated 兼容层；
  - 抽取宏定义至 `AM/Common/CGAS_AttributeMacros.h`；
  - 评估 `COND_OwnerOnly` 复制优化。
