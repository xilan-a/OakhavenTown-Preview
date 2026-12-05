# CoreGAS (CGAS) 架构与代码审计报告 (WP0.1)

> **版本**：v1.0  
> **日期**：2026-10-02  
> **依据**：《CoreGAS 执行草案 v1.0》阶段 0 / WP0.1 规范要求  
> **适用引擎**：Unreal Engine 5.8  

---

## 1. 架构定位与系统边界

### 1.1 总体定位
CoreGAS 是一个面向多人游戏的角色能力与属性综合框架，核心价值在于：
1. **双后端统一**：将重型全功能 GAS（**FullGAS**）与超轻量群体模拟（**SimGAS**）统一在同一套角色配置（ClassInfo）与统一读取门面（`ICGAS_AttributeSource`）之下。
2. **策划友好工作台**：提供所见即所得、支持动态本地化的专业编辑器工作台（`SCGAS_CharacterWorkbench`）。

### 1.2 逻辑分层（AM 与 CM）
为了防止系统耦合失控，系统明确划分为两个逻辑层：
- **属性模块 (AM - Attribute Module)**：
  - **职责**：“属性是什么、怎么变、怎么同步、怎么模拟”。
  - **涵盖范畴**：AttributeSet 家族、Meta 结算管线、Sim 模块（Stat/Tag/Rule/调度）、通用属性读取接口 `ICGAS_AttributeSource`、存档序列化。
- **角色模块 (CM - Character Module)**：
  - **职责**：“一个角色由什么构成、怎么被创建与初始化、怎么被编辑”。
  - **涵盖范畴**：`UCGAS_CharacterClassInfo` 与 BackendProfile（Full/Sim）、初始化管线 `FCGAS_CharacterInitializer`、ASC 封装与输入路由、Character 基类、角色工作台。

```
┌─────────────────────────────────────────────────────────────┐
│                    角色模块 (CM - Character Module)          │
│  UCGAS_CharacterClassInfo ──▶ BackendProfile (Full / Sim)   │
│                 │                                           │
│                 ▼                                           │
│  FCGAS_CharacterInitializer (唯一初始化管线)                │
└──────────────────────────┬──────────────────────────────────┘
                           │ 驱动与注入 (严格单向依赖)
                           ▼
┌─────────────────────────────────────────────────────────────┐
│                    属性模块 (AM - Attribute Module)          │
│  ┌─────────────────────────┐     ┌───────────────────────┐  │
│  │   FullGAS 属性/能力      │     │  SimGAS 群体模拟      │  │
│  │ UCGAS_AttributeSet 家族  │     │ USGAS_NPCComponent    │  │
│  │ Meta 伤害/治疗结算管线   │     │ USGAS_SimulationSubsys│  │
│  └────────────┬────────────┘     └───────────┬───────────┘  │
│               │                              │              │
│               └──────────────┬───────────────┘              │
│                              ▼                              │
│              ICGAS_AttributeSource (统一读取门面)           │
└──────────────────────────────┬──────────────────────────────┘
                               │
                               ▼
            UI / AI / 任务系统 / 外部逻辑 (读写解耦)
```

**依赖铁律**：`CM → AM`，**AM 绝不 include CM 的任何头文件**。

---

## 2. 核心类职责与现状审计

### 2.1 属性模块 (AM)

| 类名 | 路径现状 | 核心职责 | 当前实现与已知问题 |
|---|---|---|---|
| `UCGAS_AttributeSet` | `Source/CoreGAS/Public/Attributes/` | 基础属性集合 | 当前包含 `Health`, `MaxHealth`, `Stamina`, `MaxStamina` 以及 Meta 属性 `Damage`。**已知问题**：缺少原设计规划的 `Armor` 与 `MoveSpeed`；MaxHealth 上限变动时缺乏与当前 Health 的自适应联动。需在 WP1.1/WP1.2 拆分为 Vital/Resource/Combat/Movement 等细分 Set。 |
| `UCGAS_DamageExecutionCalculation` | `Source/CoreGAS/Public/Calculations/` | 伤害 Execution | 实现基于 CaptureDef 的伤害计算与 Damage Meta 属性注入。逻辑完整，后续需对接 IncomingDamage 统一管线。 |
| `USGAS_StatRegistry` | `Source/CoreGAS/SimGAS/Public/Data/` | Sim 属性定义表 | 使用 `TMap<ESGAS_Stat, FSGAS_StatConfig>` 存储初始值与衰减速率。**已知问题**：以 `ESGAS_Stat` 硬编码枚举为 Key，限制了扩展性；后续需迁移为 `FSGAS_StatId`（Tag 封装）。 |
| `USGAS_TagRegistry` | `Source/CoreGAS/SimGAS/Public/Data/` | 64 位 Sim 状态位映射 | 管理 FGameplayTag 与 uint64 位索引的映射。**已知问题**：当前以 `TagToBitArray` 数组下标隐式作为 Bit 索引；线性搜索查找 Bit；缺乏互斥组支持；缺乏非法 Tag 校验。 |
| `USGAS_StatThresholdRuleSet` | `Source/CoreGAS/SimGAS/Public/Data/` | 阈值规则集 | 评估 Stat 比较条件并输出增删 Tag。**已知问题**：缺乏迟滞区间（Hysteresis），数值在阈值抖动时会导致 Tag 频繁开关；每帧全量评估开销大。 |
| `USGAS_NPCComponent` | `Source/CoreGAS/SimGAS/Public/Components/` | NPC 模拟组件 | 承载 64 位 uint64 状态位图和 8 项 Stat uint8。**已知严重问题**：`SGAS_NPCComponent.cpp` 直接包含 CM 层的 `Data/CGAS_CharacterClassInfo.h` 并反向读取配置，严重破坏单向依赖铁律！函数命名为 `ApplyDecay` 而非草案初稿的 `AdvanceSimulation`。 |
| `USGAS_SimulationSubsystem` | `Source/CoreGAS/SimGAS/Public/Subsystems/` | Sim 统一调度器 | 注册并轮询所有活跃的 NPCComponent，每固定间隔驱动 `ApplyDecay`。**已知问题**：全量轮询，大体量时有帧尖峰；缺乏时间切片（Time-slicing）和独立的 SimTime 时钟。 |
| `UCGAS_SaveGame` / `USGAS_SaveGame` | `Source/CoreGAS/Public/Save/` | 存档对象 | 分别存储玩家能力属性与 Sim 状态。**已知问题**：SimGAS 存档存的是 uint64 位掩码而非 Tag 名，TagRegistry 顺序变动将导致旧存档错位损坏。 |

### 2.2 角色模块 (CM)

| 类名 | 路径现状 | 核心职责 | 当前实现与已知问题 |
|---|---|---|---|
| `UCGAS_CharacterClassInfo` | `Source/CoreGAS/Public/Data/` | 角色职业与配置定义 | 聚合属性定义、初始能力、Full 与 Sim 配置。**已知问题**：Schema V1 采用扁平结构，导致 Full/Sim 配置混杂在同一对象中；未采用 Instanced 多态 Profile；引用均为强引用指针。 |
| `ACGAS_CharacterBase` / `ACGAS_PlayerCharacter` / `ACGAS_NPCCharacter` | `Source/CoreGAS/Public/Character/` | 角色 Actor 基类 | 实现 ASC 挂载、输入绑定、初始化触发。**已知问题**：初始化逻辑分散在 Actor、PlayerState 与 NPCComponent 中，缺乏统一管线；玩家死亡重生存在重复授予 Set 的隐患。 |
| `ACGAS_PlayerState` | `Source/CoreGAS/Public/Character/` | 玩家网络状态 | 承载客户端预测玩家的 ASC 与 AttributeSet。网络同步健全。 |
| `UCGAS_AbilitySystemComponent` | `Source/CoreGAS/Public/Components/` | ASC 定制扩展 | 提供 Tag-to-Input 路由、能力激活辅助。**已知问题**：`ProcessAbilityInput` 在遍历 ActivatableAbilities 时未加 `ABILITYLIST_SCOPE_LOCK`；输入路由未明确区分 Press / Hold / Release。 |
| `SCGAS_CharacterWorkbench` | `Source/CoreGASEditor/Private/CharacterEditor/` | 角色工作台 Slate 控件 | 提供配置编辑、模式感知、本地化切换、诊断指示。**已知问题**：当前仍存在“未激活模式的灰显警告”，待 Schema V2 多态 Profile 落地后重构为动态面板切换。 |
| `FCGAS_EditorLoc` | `Source/CoreGASEditor/Private/CharacterEditor/` | 编辑器本地化子系统 | 提供中英切换、细节面板属性名动态注入（LiveTable）。功能健全。 |

---

## 3. 代码与文档出入逐条对照表 (Diff Matrix)

| 序号 | 模块与类 | 原文档/草案表述 | 实际代码现状 | 影响与整改计划 |
|---|---|---|---|---|
| **1** | `UCGAS_AttributeSet` | 文档写有 `Armor`、`MoveSpeed` | 代码中仅有 `Health`, `MaxHealth`, `Stamina`, `MaxStamina`, `Damage` | **WP1.2 解决**：拆分为 `UCGAS_CombatSet`（添加 Armor）与 `UCGAS_MovementSet`（添加 MoveSpeed 并与 CMC 联动）。 |
| **2** | `USGAS_NPCComponent` | 草案提及 `AdvanceSimulation` | 实际代码函数名为 `ApplyDecay(float DeltaSeconds)` | **文档对齐**：代码使用 `ApplyDecay`，后续引入 `FSGAS_SimCore` 纯函数抽象时统一命名。 |
| **3** | `USGAS_NPCComponent` 依赖违规 | AM 绝不 include CM | `SGAS_NPCComponent.cpp` 第 92-107 行 `#include "Data/CGAS_CharacterClassInfo.h"` 并直接读取其配置 | **WP2.4 解决**：坚决切断该 include。由 CM 的 `FCGAS_CharacterInitializer` 读取 ClassInfo 后向 NPCComponent 注入初始值与规则。 |
| **4** | `ESGAS_Stat` | 草案提及可扩展的属性标识 | 代码中为固定 C++ 枚举 `ESGAS_Stat` (Hunger, Thirst, Energy 等 7 种) | **WP2.1 解决**：替换为 `FSGAS_StatId`（FGameplayTag 封装），旧枚举标记为 Deprecated。 |
| **5** | `USGAS_TagRegistry` | 64 位高效状态映射 | 代码以 `TArray<FGameplayTag> TagToBitArray` 数组下标作为位索引，`RegisterTag` 动态 append | **WP1.3 解决**：结构改为 `TArray<FSGAS_TagBinding>`，显式包含 `Bit(0..63)`、`ExclusiveGroup`，并在 `PostLoad` 校验与构建哈希查找表。 |
| **6** | `USGAS_StatThresholdRuleSet` | 规则评估 | 只有单一 `Threshold` 阈值与比较操作 | **WP1.5 解决**：扩展为 `EnterThreshold` 与 `ExitThreshold` 迟滞区间，防止边界抖动。 |
| **7** | `UCGAS_CharacterClassInfo` | 支持 Full 与 Sim 配置 | 采用扁平结构，通过 `RuntimeMode` 枚举判定，非当前模式字段在工作台内灰显显示 | **WP2.1 解决**：重构为 Schema V2 多态 `UCGAS_BackendProfile`（`UCGAS_FullProfile` 与 `UCGAS_SimProfile`）。 |

---

## 4. 资产序列化变更清单 (WP2.1 集中迁移清单)

为贯彻“**不破坏现有资产、一次性集中迁移**”铁律，所有导致序列化结构变动的字段在 WP2.1 中统一升级，旧字段保留为 `UPROPERTY(meta=(DeprecatedProperty))` 并在 `PostLoad` 中平滑迁移：

### 4.1 `UCGAS_CharacterClassInfo` 迁移表
| 原字段 (Deprecated) | 原类型 | 目标字段 (Schema V2) | 目标位置 | 迁移与转换规则 |
|---|---|---|---|---|
| `DefaultAttributes` | `TSubclassOf<UAttributeSet>` | `AttributeSets` | `UCGAS_FullProfile` | 若非空则迁移至 FullProfile 的 `TArray<TSoftClassPtr<UAttributeSet>>` |
| `InitialAttributeOverrides` | `TMap<FGameplayAttribute, float>` | `InitialAttributeOverrides` | `UCGAS_FullProfile` | 直接复制键值对到 FullProfile |
| `DefaultAbilities` | `TArray<FCGAS_GameplayAbilityConfig>` | `Abilities` | `UCGAS_FullProfile` | 转换为软引用结构并迁移至 FullProfile |
| `SimStatRegistryOverride` | `TObjectPtr<USGAS_StatRegistry>` | `StatRegistryOverride` | `UCGAS_SimProfile` | 迁移至 SimProfile 的 `TSoftObjectPtr` |
| `SimInitialStatOverrides` | `TMap<ESGAS_Stat, uint8>` | `InitialStatOverrides` | `UCGAS_SimProfile` | 枚举 Key 转换为对应的 `FSGAS_StatId` Tag |
| `SimInitialTags` | `FGameplayTagContainer` | `InitialTags` | `UCGAS_SimProfile` | 直接复制 Tag 容器 |
| `SimThresholdRuleSets` | `TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>` | `ThresholdRuleSets` | `UCGAS_SimProfile` | 迁移至 SimProfile 的软引用数组 |
| `bSimAutoSimulate` | `bool` | `bAutoSimulate` | `UCGAS_SimProfile` | 复制布尔值 |
| `RuntimeMode` | `ECGAS_CharacterRuntimeMode` | `Profile` (Polymorphic) | `UCGAS_CharacterClassInfo` | 根据原枚举值创建对应的 `UCGAS_FullProfile` 或 `UCGAS_SimProfile` 实例 |

### 4.2 `USGAS_StatRegistry` 迁移表
| 原字段 (Deprecated) | 原类型 | 目标字段 | 目标类型 | 迁移与转换规则 |
|---|---|---|---|---|
| `StatConfigs` | `TMap<ESGAS_Stat, FSGAS_StatConfig>` | `Configs` | `TMap<FSGAS_StatId, FSGAS_StatConfig>` | 枚举键按映射表（如 `Hunger` -> `Sim.Stat.Hunger`）转换为 Tag 键 |

### 4.3 `USGAS_TagRegistry` 迁移表
| 原字段 (Deprecated) | 原类型 | 目标字段 | 目标类型 | 迁移与转换规则 |
|---|---|---|---|---|
| `TagToBitArray` | `TArray<FGameplayTag>` | `TagBindings` | `TArray<FSGAS_TagBinding>` | 按原数组下标 `Index` 自动生成 `Bit = Index` 的 `FSGAS_TagBinding` 条目，确保旧资产位索引 100% 不变 |

---

## 5. 依赖架构专项审计与解耦方案

### 5.1 当前违规现状
在 `Source/CoreGAS/SimGAS/Private/Components/SGAS_NPCComponent.cpp` 中：
```cpp
// 违规代码片段 (AM 包含 CM 头文件)
#include "Data/CGAS_CharacterClassInfo.h"
#include "Character/CGAS_NPCCharacter.h"

void USGAS_NPCComponent::BeginPlay()
{
    Super::BeginPlay();
    ...
    if (ACGAS_NPCCharacter* NPCChar = Cast<ACGAS_NPCCharacter>(GetOwner()))
    {
        if (NPCChar->CharacterClassInfo)
        {
            // 直接读取 CM 层 ClassInfo
            if (NPCChar->CharacterClassInfo->SimStatRegistryOverride) ...
            ...
        }
    }
}
```

### 5.2 解耦实施路线
1. **WP0.2（目录整理阶段）**：作为纯文件移动阶段，暂保留原逻辑保证编译通过，但在头文件和报告中明确标记该违规点。
2. **WP0.4（依赖检查脚本）**：建立扫描工具，并将 `SGAS_NPCComponent.cpp` 记录为当前唯一待整改豁免项。
3. **WP2.4（统一初始化管线）**：
   - 在 `USGAS_NPCComponent` 中公开初始化 API：
     ```cpp
     void InitializeFromConfig(USGAS_StatRegistry* InRegistry, 
                              const TMap<FSGAS_StatId, uint8>& InOverrides, 
                              const FGameplayTagContainer& InTags, 
                              const TArray<USGAS_StatThresholdRuleSet*>& InRules, 
                              bool bInAutoSimulate);
     ```
   - 切断 `SGAS_NPCComponent.cpp` 对 `CGAS_CharacterClassInfo.h` 和 `CGAS_NPCCharacter.h` 的 include。
   - 由 CM 层的 `FCGAS_CharacterInitializer` 在角色生成/初始化时调用上述 API 注入数据。
   - 移除 WP0.4 的豁免，AM 目录实现 100% 纯净度。

---

## 6. 审计结论与阶段 0 执行指引

1. **审计结论**：当前 CoreGAS 架构基本健全，但 AM 与 CM 的边界未在物理目录与依赖上严格隔离，SimGAS 存在与 CM 的反向耦合点，底层数据结构存在扩展性与抗震性缺陷（枚举硬编码与隐式位索引）。
2. **执行下一步**：
   - 提交 `Docs/WP_Reports/WP-0.1.md` 报告；
   - 立即启动 **WP0.2 目录整理（纯移动）**，将源码划分为 `AM/` 与 `CM/` 物理目录，更新所有相关 `#include` 与 `.Build.cs`，完成增量编译零错误验证。
