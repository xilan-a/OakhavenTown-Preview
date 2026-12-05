# 工作包交付报告: WP2.4 [CM] 统一初始化管线

## 1. 概述与目标

依据《CoreGAS 执行草案 v1.0》规范，WP2.4 作为角色模块（CM）与双后端架构升级的关键枢纽，实现了全域统一的角色初始化管线 `UCGAS_CharacterInitializer`：
1. **统一初始化入口**：彻底收拢以往分散在 `ACGAS_PlayerCharacter`、`ACGAS_NPCCharacter`、`ACGAS_CharacterBase` 以及组件内部零碎的初始化逻辑，建立 `ResolveAssets → Grant → ApplyDefaults → Finalize` 四阶段规范管线；
2. **双后端统一驱动**：输入同一份 `UCGAS_CharacterClassInfo` 资产，管线自动推导多态 Profile（FullGAS 模式下配置 ASC 复制模式、授予属性集、应用默认 GE 与初始覆盖表、授予能力；SimGAS 模式下自动挂载/配置 `USGAS_NPCComponent`、注入属性表、初始 Stat 与标签、阈值规则集）；
3. **玩家重生与断线重连幂等性保护（Idempotency Guard）**：在 PlayerState 持有 ASC 的架构下，玩家 Pawn 死亡销毁并重新 Possession，或者客户端触发 `OnRep_PlayerState` 时，管线确保已有 AttributeSets 与 Abilities 绝不重复授予，保留已有数值与 Buff；
4. **NPC 动态重新初始化（ReinitializeNPC）**：为运行时换装、职业切换或将来的 Sim↔Full 动态晋升提供平滑重初始化接口；
5. **架构依赖彻底解耦**：移除 `USGAS_NPCComponent` 及 `SGAS_NPCComponentTests` 对 `CM/Data/CGAS_CharacterClassInfo.h` 的反向依赖，使得 AM 模块对 CM 角色层的白名单遗留项大幅削减，实现单向依赖铁律。

---

## 2. 修改文件清单

| 文件路径 | 变更类型 | 核心内容 |
|---|---|---|
| `Source/CoreGAS/Public/CM/Init/CGAS_CharacterInitializer.h` | 新增 | 声明统一初始化管线接口、初始化结果枚举、四阶段静态管线与 NPC 重初始化方法 |
| `Source/CoreGAS/Private/CM/Init/CGAS_CharacterInitializer.cpp` | 新增 | 实现 ResolveAssets / Grant / ApplyDefaults / Finalize 四阶段、双后端分支与严密幂等保护 |
| `Source/CoreGAS/Public/AM/Sim/Components/SGAS_NPCComponent.h` | 修改 | 添加纯 AM 原生注入接口 `InitializeFromSimProfileData`，前置声明 `UCGAS_CharacterClassInfo` |
| `Source/CoreGAS/Private/AM/Sim/Components/SGAS_NPCComponent.cpp` | 修改 | 移除 `#include "CM/Data/CGAS_CharacterClassInfo.h"`，实现原生数据注入 |
| `Source/CoreGAS/Private/AM/Sim/Tests/SGAS_NPCComponentTests.cpp` | 修改 | 移除对 `CGAS_CharacterClassInfo.h` 的依赖，迁移耦合测试用例 |
| `Source/CoreGAS/Private/CM/Runtime/Character/CGAS_PlayerCharacter.cpp` | 修改 | 接入 `UCGAS_CharacterInitializer::InitializePlayer`，管理服务端 Possession 与客户端 OnRep_PlayerState |
| `Source/CoreGAS/Private/CM/Runtime/Character/CGAS_CharacterBase.cpp` | 修改 | 在 `OnCharacterAssetsLoaded` 资产流式加载完成后触发 `UCGAS_CharacterInitializer::InitializeCharacter` |
| `Source/CoreGAS/Private/CM/Runtime/Tests/CGAS_CharacterInitializerTests.cpp` | 新增 | 编写 4 项覆盖 FullGAS 基础初始化、重生幂等性、SimGAS 组件注入与 NPC 动态重初始化的测试用例 |

---

## 3. 设计决策与技术细节

### 3.1 四阶段统一管线（Pipeline Stages）
- **Stage 1: ResolveAssets**
  - 检查 ClassInfo 与 Profile，若资产未升级则透明执行 `MigrateToSchemaV2()`；
  - 保证必须的 Profile 数据完整可用。
- **Stage 2: Grant**
  - **FullGAS**：
    - 动态应用 Profile 的 `ReplicationMode`（WP2.5 解耦成果）；
    - 遍历 `FullProfile->AttributeSets` 软引用并同步加载，通过 `ASC->GetAttributeSet(SetClass)` 检查已存在性，避免重复挂载；
    - 仅在服务端权威端遍历 `FullProfile->DefaultAbilities`，比对现有 `ActivatableAbilities` 避免重复授予；绑定 InputTag。
  - **SimGAS**：
    - 获取目标 Actor 上的 `USGAS_NPCComponent`，若不存在则动态创建并注册组件。
- **Stage 3: ApplyDefaults**
  - **FullGAS**：
    - 服务端权威端检查 ASC 上的初始化状态；首次初始化时施加 `DefaultAttributes` GE，遍历 `InitialAttributeOverrides` 覆盖 BaseValue；
    - Pawn 重生时跳过默认属性 GE，保留已有血量与 Buff 状态。
  - **SimGAS**：
    - 调用纯 AM 接口 `InitializeFromSimProfileData`，安全传入解析好的 `StatRegistry`、`InitialStatOverrides`、`InitialTags`、`ThresholdRuleSets` 与 `bAutoSimulate`。
- **Stage 4: Finalize**
  - 若目标 Actor 派生自 `ACGAS_CharacterBase`，调用 `SetCharacterReady(true)`，广播 `OnCharacterReady` 委托。

### 3.2 玩家重生与断线重连幂等性（Idempotency Guard）
- **问题分析**：在 Dedicated Server / Listen Server 架构下，PlayerState 的生命周期跨越多次 Pawn 的生成与死亡。每次玩家复活，GameMode 会调用 `PossessedBy`，客户端会收到 `OnRep_PlayerState`。若朴素地重新创建 AttributeSet 与授予 Ability，会导致属性集重复报警以及能力 Spec 列表无限膨胀。
- **解决方案**：
  ```cpp
  // 属性集幂等
  if (!ASC->GetAttributeSet(SetClass))
  {
      UAttributeSet* NewSet = NewObject<UAttributeSet>(ASC->GetOwner(), SetClass);
      ASC->AddSpawnedAttribute(NewSet);
  }

  // 能力幂等
  bool bAlreadyGranted = false;
  for (const FGameplayAbilitySpec& ExistingSpec : ASC->GetActivatableAbilities())
  {
      if (ExistingSpec.Ability && ExistingSpec.Ability->GetClass() == AbilityClass)
      {
          bAlreadyGranted = true;
          break;
      }
  }
  if (!bAlreadyGranted)
  {
      ASC->GiveAbility(Spec);
  }
  ```
  在重生时，仅刷新 `ASC->InitAbilityActorInfo(PlayerState, NewPawn)`，重置 Avatar 关联，核心数据与 Buff 原封不动。

### 3.3 架构解耦：AM 彻底移除对 CM 的反向依赖
- 此前 `USGAS_NPCComponent.cpp` 与 `SGAS_NPCComponentTests.cpp` 直接 include 了 `CM/Data/CGAS_CharacterClassInfo.h`，破坏了 `CM → AM` 的单向分层；
- 本工作包在 `USGAS_NPCComponent` 中增加了原生注入接口 `InitializeFromSimProfileData(...)`，彻底断开对 CM 头文件的直接包含；
- 执行 `CheckDependencies.ps1` 自动化门禁，角色层白名单违规清空。

---

## 4. 自动化测试与验证

### 4.1 新增单元测试
在 `CGAS_CharacterInitializerTests.cpp` 新增 4 项自动化测试：
1. **`CoreGAS.CM.Initializer.FullGAS_Basic`**：验证 FullGAS 模式下 AttributeSets 挂载、能力授予与携带 InputTag、ReplicationMode 配置与 OnCharacterReady 触发；
2. **`CoreGAS.CM.Initializer.FullGAS_Idempotency`**：模拟 Pawn 死亡重生流程，对同一 PlayerState 连续多次执行初始化，断言属性集数量与能力数量完全恒定不变；
3. **`CoreGAS.CM.Initializer.SimGAS_Basic`**：验证 SimGAS NPC 初始化时 NPCComponent 自动挂载、属性覆盖生效、标签生效、规则集注入成功；
4. **`CoreGAS.CM.Initializer.NPC_Reinitialize`**：验证运行时调用 `ReinitializeNPC` 动态换职业/换数据资产，属性表与数值成功平滑切换。

### 4.2 测试执行结果
执行全量 CoreGAS 测试套件：
```
Automation RunTests CoreGAS
Result: Success = 87, Fail = 0
```
全量 87 项测试 100% 成功通过（0 Fail）。

### 4.3 模块单向依赖门禁检查
执行 `CheckDependencies.ps1`：
```
扫描文件总数: 60
白名单遗留项: 1 (仅剩 WP3.3 规划解耦的 SaveGame.cpp)
非法违规项:   0
门禁通过：AM 模块未引入任何未授权的 CM 角色层依赖！
```

---

## 5. 验收项核对表

| 检查项 | 状态 | 证据 |
|---|---|---|
| 新建 `FCGAS_CharacterInitializer` 统一管线 | **已通过** | `CGAS_CharacterInitializer.h/cpp` 包含四大阶段与完整 API |
| 玩家死亡重生后属性集、能力不重复，Buff 保留 | **已通过** | `CoreGAS.CM.Initializer.FullGAS_Idempotency` 单元测试通过 |
| 监听服务器主机玩家与远端客户端正确初始化 | **已通过** | `InitializePlayer` 区分并适配服务端与客户端时机 |
| 重复调用初始化无副作用（幂等保护） | **已通过** | 自动化测试断言属性集与能力数量恒定 |
| NPC 提供重新初始化入口 | **已通过** | `ReinitializeNPC` 接口实现并经 `NPC_Reinitialize` 测试通过 |
| 解除 AM 对 CM 的依赖 | **已通过** | `SGAS_NPCComponent.cpp` 与测试移除 CM 头文件，门禁通过 |
| 全量测试回归 | **已通过** | 87/87 项测试通过，0 Fail |
