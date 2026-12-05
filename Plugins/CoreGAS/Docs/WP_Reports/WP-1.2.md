# WP1.2 交付验收报告：[AM] AttributeSet 拆分与管线重构

## 1. 概述
依据《CoreGAS 执行草案 v1.md》WP1.2 规划，我们完成了对单体臃肿 `UCGAS_AttributeSet` 的解耦与拆分，建立了高内聚、低耦合的细粒度 AttributeSet 家族体系，并实现针对性网络同步复制优化与伤害/治疗/位移管线协同。

---

## 2. 核心架构与拆分设计

### 2.1 公共宏层 (`AM/Common/CGAS_AttributeMacros.h`)
- 提取并统一定义了 `ATTRIBUTE_ACCESSORS(ClassName, PropertyName)` 宏，统一全插件 AttributeSet 的 Getter/Setter/Init 接口命名与签名风格；
- 完全与具体类解耦，杜绝各 Set 头文件中的冗余代码。

### 2.2 细粒度 AttributeSet 家族 (`AM/Full/`)
1. **`UCGAS_VitalSet` (生命与护盾)**
   - 属性：`Health`, `MaxHealth`, `Shield`, `MaxShield`；
   - 机制：
     - `MaxHealth` 强制下限 $\ge 1.0$；
     - 支持 `ECGAS_AttributeMaxChangePolicy`（Keep / KeepRatio / FillDelta）；
     - 权威委托：`OnHealthChanged`, `OnOutOfHealth`（带单次致死保护与重置）, `OnMaxChanged`；
     - 包含服务端校验与客户端 `OnRep` 回调。
2. **`UCGAS_ResourceSet` (玩家行动资源 - OwnerOnly 网络复制)**
   - 属性：`Stamina`, `MaxStamina`, `StaminaRegenRate`；
   - 机制：
     - 网络同步严格配置为 `COND_OwnerOnly`，杜绝跨客户端无谓的广播带宽消耗；
     - 支持耐力上限缩放策略与变动委托。
3. **`UCGAS_CombatSet` (战斗数值)**
   - 属性：`Armor`, `AttackPower`, `CriticalRate`, `CriticalDamageMultiplier`；
   - 机制：
     - `Armor` $\ge 0$；
     - `AttackPower` $\ge 0$；
     - `CriticalRate` 严格截断于 $[0.0, 1.0]$；
     - `CriticalDamageMultiplier` $\ge 1.0$。
4. **`UCGAS_MovementSet` (角色移速与组件驱动)**
   - 属性：`MoveSpeed`；
   - 机制：
     - 服务端：在 `PostAttributeChange` 中直接获取拥有者 `ACharacter` 的 `UCharacterMovementComponent` 并同步设置 `MaxWalkSpeed = NewValue`；
     - 客户端：在 `OnRep_MoveSpeed` 中双向驱动客户端本地 `MaxWalkSpeed`，确保模拟与预测平滑一致。
5. **`UCGAS_MetaSet` (瞬态结算 Meta 属性)**
   - 属性：`IncomingDamage`, `IncomingHealing`（非同步）；
   - 机制：
     - 在 `PostGameplayEffectExecute` 中拦截结算；
     - 伤害优先消耗 `UCGAS_VitalSet::Shield`，溢出部分扣除 `Health`；
     - 治疗仅恢复 `Health` 至 `MaxHealth`；
     - 死亡时单次触发致死广播与 `HandleGameplayEvent(CGAS_Tags::Event::Damage::Received)`，彻底不依赖 CM 角色层。
6. **`UCGAS_AttributeSet` (兼容层)**
   - 标记为 `UE_DEPRECATED(5.8, "请使用细粒度 Set: VitalSet, ResourceSet, CombatSet, MovementSet, MetaSet")`；
   - 内部重构对齐 `CGAS_AttributeMacros.h`，保证既有代码完全后向兼容。

---

## 3. 自动化测试套件 (`CoreGAS.AttributeSetSplit`)
在 `CGAS_AttributeSetSplitTests.cpp` 中实现了 5 个专属覆盖测试，均已无头运行并通过：
1. **`CoreGAS.AttributeSetSplit.IndividualGrant`**：验证各 Set 可按需独立赋予 ASC，互不干扰；
2. **`CoreGAS.AttributeSetSplit.VitalAndMetaPipeline`**：验证护盾吸收优先扣除、超额扣除生命值、过量治疗截断、死亡事件单次触发；
3. **`CoreGAS.AttributeSetSplit.MovementSpeedLinkage`**：验证移速属性变动自动同步驱动 `UCharacterMovementComponent::MaxWalkSpeed`，负值截断为 0；
4. **`CoreGAS.AttributeSetSplit.ResourceOwnerOnly`**：通过反射与 `GetLifetimeReplicatedProps` 验证 `ResourceSet` 属性的同步条件严格为 `COND_OwnerOnly`；
5. **`CoreGAS.AttributeSetSplit.CombatCalculations`**：验证暴击率、暴击倍率、护甲等战斗数值的范围保护与边界截断。

---

## 4. 验证与门禁检查
- **构建结果**：`CookerEditor Win64 Development` 编译构建成功（0 Error）；
- **测试通过率**：
  - `CoreGAS.AttributeSetSplit`：5/5（100% 成功，Exit Code: 0）
  - `CoreGAS.AttributeSet`：5/5（100% 成功，Exit Code: 0）
- **架构依赖门禁**：运行 `CheckDependencies.ps1`，扫描 54 个文件，**非法违规项: 0**。
