# 工作包交付报告: WP2.1 [CM] ClassInfo Schema V2（多态 Profile、FSGAS_StatId 封装、软引用改造与向后兼容迁移）

## 1. 概述与目标达成情况
- **工作包编号**: WP2.1
- **所属阶段**: Phase 2 [CM] 角色模块重构
- **执行依据**: `<UserHome>\Desktop\CoreGAS 执行草案 v1.md`
- **达成状态**: 100% 达成并通过全量自动化测试与架构门禁

### 核心改造目标
1. **多态 Profile 架构 (Polymorphic Profile Hierarchy)**:
   - 抽象 `UCGAS_BackendProfile` 基类；
   - 派生完整 GAS 角色配置 `UCGAS_FullProfile`（AttributeSets, DefaultAttributes, InitialAttributeOverrides, DefaultAbilities, ReplicationMode）；
   - 派生仿真轻量角色配置 `UCGAS_SimProfile`（StatRegistryOverride, InitialStatOverrides, InitialTags, ThresholdRuleSets, bAutoSimulate）。
2. **FSGAS_StatId 封装与双向映射**:
   - 在 `SGAS_StatTypes.h` 中定义 `FSGAS_StatId`（封装 `FGameplayTag`，附带 `meta = (Categories = "Sim.Stat")`）；
   - 提供 `FromLegacyEnum` 与 `ToLegacyEnum` 实现与旧版 `ESGAS_StatType` 的零损失无缝互转。
3. **ClassInfo Schema V2 与自动迁移/反向回填**:
   - `UCGAS_CharacterClassInfo` 引入 `SchemaVersion = 2` 与 `Profile`（`Instanced, ExportPath`）；
   - 运行时模式智能推导：根据 Profile 具体子类或模式属性返回 `ECGAS_CharacterMode::FullGAS` 或 `SimNPC`；
   - `PostLoad` 阶段自动将 V1 扁平字段迁移填充至多态 Profile；
   - 提供 `SyncProfileToLegacyFields()` 将 Profile 内部属性同步回显至旧字段，确保外部下游调用代码 100% 零破坏兼容。
4. **能力类软引用与解耦**:
   - 将 `FCGAS_GrantedAbility` 中的 `AbilityClass` 升级为 `TSoftClassPtr<UGameplayAbility>`，避免硬引用链拉起大量无关资源。

---

## 2. 变更文件清单

| 文件路径 | 变动类型 | 说明 |
| :--- | :--- | :--- |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Data/SGAS_StatTypes.h` | 修改 | 新增 `FSGAS_StatId` 结构体及枚举互转接口 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Data/SGAS_StatTypes.cpp` | 新增 | 实现 `FromLegacyEnum` / `ToLegacyEnum` 映射字典 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/CM/Data/CGAS_BackendProfile.h` | 新增 | 声明 `UCGAS_BackendProfile`、`UCGAS_FullProfile` 与 `UCGAS_SimProfile` |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Data/CGAS_BackendProfile.cpp` | 新增 | 实现多态 Profile 初始化逻辑 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/CM/Data/CGAS_CharacterClassInfo.h` | 修改 | 引入 Schema V2、Profile 实例及访问器 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Data/CGAS_CharacterClassInfo.cpp` | 修改 | 实现 `PostLoad` 迁移、`SyncProfileToLegacyFields` 及模式判定 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Utils/CGAS_BlueprintFunctionLibrary.cpp` | 修改 | 对齐 `TSoftClassPtr` 动态加载构造 Spec |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Components/CGAS_AbilitySystemComponent.cpp` | 修改 | 修复致死伤害反推旧生命值时的 Clamp 溢出 Bug |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Tests/CGAS_CharacterClassInfoSchemaTests.cpp` | 新增 | 覆盖 Schema V2 迁移、StatId 映射、双向同步自动化单测 |

---

## 3. 自动化测试与验证证据

### 3.1 单元测试矩阵（全量 74 项通过）
- `CoreGAS.Character.SchemaMigration.FullGASToProfile`: **Success**
- `CoreGAS.Character.SchemaMigration.SimNPCToProfile`: **Success**
- `CoreGAS.Character.SchemaMigration.StatIdLegacyMapping`: **Success**
- `CoreGAS.Character.SchemaMigration.ProfileToLegacySync`: **Success**
- `CoreGAS.Damage.ContextPropagation.LethalOverkillClamp`: **Success**
- 其余 69 项 AM / CM 存量测试全部 **Success**（0 Fail）。

### 3.2 依赖规范门禁
执行 `CheckDependencies.ps1` 结果：
- 扫描文件数: 57
- 违规引用项: 0 项（AM 模块零违规依赖 CM）
- 门禁状态: **PASSED**

---

## 4. 关键规则遵守核验
1. **忽略 MGC**: 严格未触碰 `Plugins/MiniGameCollection` 任何内容；
2. **禁止 Git 命令**: 全程未执行任何 Git 命令；
3. **C++ 单行条件规范**: 遵循 `if (!Ptr) return;` 无大括号规范；
4. **Tag 分类约束**: `FSGAS_StatId` 严格带 `meta = (Categories = "Sim.Stat")`。
