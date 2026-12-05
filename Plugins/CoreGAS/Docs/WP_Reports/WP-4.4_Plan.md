# CoreGAS 工作包实施计划：WP-4.4 [ED] 预设模板与工厂支持 (Preset Templates & Factory Support)

## 1. 目标与背景

在角色类资产（`UCGAS_CharacterClassInfo`）的研发流程中，从空白资产逐项手填属性集、属性覆盖数值、能力列表或 Sim 初始属性/规则不仅耗时，且容易出现遗漏导致资产校验失败（例如缺少 `VitalSet` 或缺少必要属性）。
为了提升策划与设计师的制作效能并建立标准化原型，WP-4.4 的核心任务是：
1. **统一预设模板库 (`FCGAS_CharacterPresetRegistry`)**：建立覆盖 FullGAS 与 SimulatedNPC 双模式的典型角色原型预设库；
2. **专属资产工厂 (`UCGAS_CharacterClassInfoFactory`)**：新建资产时自动填充标准化开箱即用模板，确保新建资产 100% 满足校验规则；
3. **工作台一键预设向导 (`SCGAS_PresetPickerDlg` / Workbench Integration)**：在 Overview 分区提供直观的预设选择与应用向导，支持快速覆盖或重设；
4. **自动化测试与门禁验证**：编写全量预设应用与数据合规测试，确保架构单向依赖门禁 0 违规。

---

## 2. 详细设计与实现方案

### 2.1 预设数据结构与注册中心 (`CGAS_CharacterPresetTemplates.h/.cpp`)
- **预设描述符 `FCGAS_CharacterPresetDescription`**：
  - `PresetId`：唯一标识符；
  - `DisplayName`：本地化显示名称；
  - `Description`：原型定位与特征说明；
  - `TargetMode`：目标运行模式（FullGAS / SimulatedNPC）；
  - `ApplyFunc`：纯函数应用回调。
- **内置典型预设清单**：
  1. `Player_Standard` (FullGAS 标准玩家)：VitalSet + ResourceSet + CombatSet + MovementSet，生命 100，耐力 100，移速 600；
  2. `Player_Tank` (FullGAS 重装坦克)：高血量 350，高防御 30，移速 450；
  3. `Player_Scout` (FullGAS 敏捷游侠)：低血量 80，高耐力 220，高攻击 40，移速 800；
  4. `NPC_Citizen` (SimNPC 城镇村民)：饥饿 100，精力 100，心情 80，开启自动模拟；
  5. `NPC_Guard` (SimNPC 城镇卫兵)：精力 100，自带 Brave 特性标签；
  6. `NPC_WildPrey` (SimNPC 胆小动物)：低精力 80，心情 50。

### 2.2 资产工厂 (`UCGAS_CharacterClassInfoFactory`)
- 继承自 `UFactory`，注册支持 `UCGAS_CharacterClassInfo`；
- `FactoryCreateNew` 自动应用 `Player_Standard` 预设，杜绝空配置无效资产；
- 支持在内容浏览器右键快速创建。

### 2.3 工作台预设向导与对话框 (`SCGAS_PresetPickerDlg`)
- 在工作台 `Overview` 面板增加“预设模板向导 (Preset Templates)”卡片；
- 提供“从预设生成 (Apply Template)”按钮；
- 弹出的预设向导面板中按运行模式分类展示卡片，支持实时预览属性清单与一键应用（含确认撤销事务）。

### 2.4 自动化测试用例
- `FCGAS_CharacterPresetRegistryTests`：验证预设库注册完备性，验证应用预设后的属性集、数值覆盖、初始标签及 `IsDataValid` 全量通过。

---

## 3. 验收标准
1. `CheckDependencies.ps1` 门禁 0 违规，AM ↛ CM 绝对纯净；
2. UBT 增量编译 0 警告，0 错误；
3. 全量自动化测试 100% 通过（新增预设测试用例通过）；
4. 双向归档交付文档 `WP-4.4.md`。
