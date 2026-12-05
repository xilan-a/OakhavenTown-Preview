# 工作包交付报告: WP2.3 [AM] 统一读取门面 `ICGAS_AttributeSource`（抹平后端差异、统一数值/归一化/状态标签读取、蓝图函数库门面）

## 1. 概述与目标达成情况
- **工作包编号**: WP2.3
- **所属阶段**: Phase 2 [CM] 角色模块重构 / [AM] 跨端统一抽象
- **执行依据**: `<UserHome>\Desktop\CoreGAS 执行草案 v1.md`
- **达成状态**: 100% 达成并通过全量自动化测试与架构门禁

### 核心改造目标
1. **统一读取门面接口 (`ICGAS_AttributeSource`)**:
   - 在 `AM/Common/CGAS_AttributeSourceInterface.h` 定义纯解耦的 `UInterface` / `ICGAS_AttributeSource`；
   - 彻底抹平 FullGAS (ASC + AttributeSets) 与 SimGAS (NPCComponent 位图与数值表) 的后端差异；
   - 核心契约包含：
     - `GetAttributeValue(FGameplayTag AttrId, float& OutValue)`：读取当前属性绝对值；
     - `GetAttributeNormalized(FGameplayTag AttrId, float& OutNormalized)`：读取 0.0f ~ 1.0f 归一化比例；
     - `HasStateTag(FGameplayTag Tag)`：统一查询角色是否处于指定状态标签；
     - `GetOnAttributeChangedNative()` / `GetOnStateTagChangedNative()`：暴露标准的原生委托供监听。
2. **FullGAS 后端无缝适配 (`UCGAS_AbilitySystemComponent`)**:
   - `UCGAS_AbilitySystemComponent` 继承并实现 `ICGAS_AttributeSource`；
   - 提供 `ResolveAttributeByTag`，将 GameplayTag（如 `Attribute.Vital.Health`、`Sim.Stat.Health`）自动映射至 `UCGAS_VitalSet`、`UCGAS_ResourceSet`、`UCGAS_CombatSet`、`UCGAS_MovementSet` 的 `FGameplayAttribute` 及其配套 Max 属性；
   - 支持动态反射遍历 `SpawnedAttributes` 作为通用属性兜底；
   - 在 `OnTagUpdated` 中统一广播 `StateTagChangedNative`。
3. **SimGAS NPC 后端原生接入 (`USGAS_NPCComponent`)**:
   - `USGAS_NPCComponent` 继承并实现 `ICGAS_AttributeSource`；
   - 通过 `FSGAS_StatId` 解析 Tag 映射至 `ESGAS_Stat`，返回 0..255 原始值与基于 Registry 的归一化浮点；
   - 状态标签直接通过 `HasTag` 走底层 64 位图与位掩码做 O(1) 瞬时查询；
   - 在属性变更及 Tag 变更广播点同步触发 `AttributeChangedNative` 和 `StateTagChangedNative`。
4. **统一门面蓝图函数库 (`UCGAS_AttributeLibrary`)**:
   - 提供 `FindAttributeSource(AActor* TargetActor)`：按 `Actor -> Component -> PlayerState -> ASC` 的顺序多态智能解析；
   - 暴露 `GetAttributeValue`、`GetAttributeNormalized`、`HasStateTag` 静态纯函数，UI 和 AI 行为树无需再关心目标是玩家、战斗 NPC 还是轻量仿真顾客。
5. **编译期安全 NativeGameplayTags 补充**:
   - 在 `CGAS_Tags.h` / `.cpp` 中补充 `Attribute::*` 与 `Sim::*` 的原生静态标签注册，彻底消除未注册 Tag 导致 EmptyTag 的运行时隐患。

---

## 2. 变更文件清单

| 文件路径 | 变动类型 | 说明 |
| :--- | :--- | :--- |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Common/CGAS_AttributeSourceInterface.h` | 新增 | 统一读取门面接口定义及原生/动态委托声明 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Common/CGAS_AttributeLibrary.h` | 新增 | 蓝图统一属性访问库头文件 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Common/CGAS_AttributeLibrary.cpp` | 新增 | 属性源解析与统一读取分发实现（纯 AM 依赖） |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Common/CGAS_Tags.h` | 修改 | 声明 `Attribute::*` 与 `Sim::*` 编译期安全原生标签 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Common/CGAS_Tags.cpp` | 修改 | 静态定义与注册原生标签 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Data/SGAS_StatTypes.h` | 修改 | `FSGAS_StatId` 增加 `GetTag()` 访问器与隐式转换操作符 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Components/SGAS_NPCComponent.h` | 修改 | 继承 `ICGAS_AttributeSource` 并声明接口方法 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Components/SGAS_NPCComponent.cpp` | 修改 | 实现 Sim 后端属性与标签读取，并在变更点触发门面委托 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/CM/Runtime/Components/CGAS_AbilitySystemComponent.h` | 修改 | 继承 `ICGAS_AttributeSource` 并声明属性映射接口 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Components/CGAS_AbilitySystemComponent.cpp` | 修改 | 实现 FullGAS 后端 Tag 到 Attribute 的解析、绝对值/归一化读取与事件广播 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Tests/CGAS_AttributeSourceTests.cpp` | 新增 | 覆盖 FullGAS 读取、SimGAS 读取、状态事件及蓝图库多态解析自动化测试 |

---

## 3. 自动化测试与验证证据

### 3.1 单元测试矩阵（全量 82 项通过）
- `CoreGAS.AttributeSource.FullGAS.VitalSetRead`: **Success**
- `CoreGAS.AttributeSource.FullGAS.TagsAndEvents`: **Success**
- `CoreGAS.AttributeSource.SimGAS.StatRead`: **Success**
- `CoreGAS.AttributeSource.Library.PolymorphicResolution`: **Success**
- 其余 78 项存量测试全部 **Success**（0 Fail）。

### 3.2 依赖规范门禁
执行 `CheckDependencies.ps1` 结果：
- 扫描文件数: 60
- 违规引用项: 0 项（AM 模块零违规依赖 CM）
- 门禁状态: **PASSED**

---

## 4. 关键规则遵守核验
1. **忽略 MGC**: 严格未修改或触碰 `Plugins/MiniGameCollection`；
2. **禁止 Git 命令**: 全程未执行任何 Git 命令；
3. **C++ 单行条件规范**: 遵循 `if (!Ptr) return;` 无大括号规范；
4. **单向依赖安全**: `AM/Common/CGAS_AttributeLibrary.cpp` 仅依赖引擎标准基础类型，绝不引用 CM 头文件。
