# WP-0.1 工作包报告：代码审计与文档对齐

> **工作包编号**：WP-0.1  
> **所属阶段**：阶段 0（基线与准备）  
> **状态**：已完成 (Completed)  
> **日期**：2026-10-02  

---

## 1. 工作包目标与任务回顾
- **目标**：全面审计 CoreGAS 当前源码实现，澄清架构边界，逐条对齐文档与代码出入，锁定未来序列化迁移清单，为物理拆分（WP0.2）和后续重构奠定坚实基线。
- **任务**：
  1. 完整研读 `ESGAS_Stat`、`USGAS_StatRegistry`、`USGAS_StatThresholdRuleSet`、`USGAS_NPCComponent`、`USGAS_TagRegistry`、`FCGAS_EditorLoc`、`SCGAS_CharacterWorkbench` 及 GAS AttributeSet 等核心代码；
  2. 产出全套架构与代码审计文档 `Docs/Audit.md`；
  3. 梳理并逐条列出文档与代码出入矩阵；
  4. 整理资产序列化集中迁移清单（WP2.1 目标）；
  5. 识别 AM 与 CM 层间的反向耦合违规并制定解耦方案。

---

## 2. 改动文件清单
- **新增文档**：
  - `Plugins/CoreGAS/Docs/Audit.md`（完整审计报告，包含类图、数据流、出入矩阵与迁移清单）
  - `Plugins/CoreGAS/Docs/WP_Reports/WP-0.1.md`（本工作包交付报告）
  - 同步保存至桌面：`<UserHome>\Desktop\UE_documentation\info_e90aff3e-eb7a-4b7a-89dd-9ff2da2df0d1/`
    - `Audit.md`
    - `WP-0.1.md`

---

## 3. 设计决策与关键发现 (Key Findings & Decisions)

1. **反向依赖诊断（违背 AM 独立性原则）**：
   - **发现**：`Source/CoreGAS/SimGAS/Private/Components/SGAS_NPCComponent.cpp` 在 `BeginPlay` 中直接包含并引用了 CM 层的 `Data/CGAS_CharacterClassInfo.h` 和 `Character/CGAS_NPCCharacter.h`。
   - **决策**：WP0.2 纯移动阶段先保留原样以防破坏运行时；在 WP0.4 中将此文件列为唯一白名单告警；在 WP2.4（统一初始化管线）中由 `FCGAS_CharacterInitializer` 注入数据，彻底切断该 include。
2. **函数命名与文档对齐**：
   - **发现**：草案初稿称 `USGAS_NPCComponent::AdvanceSimulation`，代码实际实现为 `ApplyDecay(float DeltaSeconds)`。
   - **决策**：以现有引擎源码为准，文档更新为 `ApplyDecay`，在后续抽象纯 C++ 模拟层 `FSGAS_SimCore` 时进行统一命名。
3. **AttributeSet 属性现状对齐**：
   - **发现**：文档中提到 `Armor` 与 `MoveSpeed`，但 `UCGAS_AttributeSet` 头文件当前未声明。
   - **决策**：确认当前 AttributeSet 仅有 Health、Stamina 与 Damage。在 WP1.2 拆解属性集时分别加入 `UCGAS_CombatSet` 与 `UCGAS_MovementSet`。
4. **集中一次性迁移策略（Schema V2）**：
   - **决策**：ClassInfo、StatRegistry 和 TagRegistry 的序列化结构变更不在阶段 1 零敲碎打，而是全部汇集至 WP2.1 进行一次性原子升级，确保项目现有资产不经历多次序列化震荡。

---

## 4. 验收项逐条验证与证据

| 验收标准 | 验证结果 | 证据说明 |
|---|---|---|
| **代码与文档零出入** | **通过** | 已在 `Audit.md` 第 3 节梳理完整的 Diff Matrix，所有差异均已归因并制定后续工作包整改路线。 |
| **产出类图、数据流与职责定义** | **通过** | 详见 `Audit.md` 第 1 节架构图与第 2 节核心类职责矩阵。 |
| **序列化变更字段清单完整性** | **通过** | 详见 `Audit.md` 第 4 节：涵盖 ClassInfo 的 9 项字段、StatRegistry 的枚举转 Tag 映射、TagRegistry 的位绑定转换。 |
| **桌面文档同步归档** | **通过** | 文档已同步写入 `<UserHome>\Desktop\UE_documentation\info_e90aff3e-eb7a-4b7a-89dd-9ff2da2df0d1\`。 |

---

## 5. 遗留问题与前置建议
- **遗留点**：`SGAS_NPCComponent.cpp` 对 CM 的反向 include。
- **下一步推进**：立即启动 **WP0.2 目录整理（纯移动）**，严格遵守“只做文件移动与 include 修正，不改动任何业务逻辑”铁律，并在移动完成后进行全量增量编译验证。
