# CoreGAS 工作包实施计划：WP-4.1 [ED] Workbench 适配 Schema V2

## 1. 目标与背景

根据《CoreGAS 执行草案 v1.0》第 3 节中关于阶段 4（编辑器与工作台深化）的规划：
- **WP-4.1 [ED] Workbench 适配 Schema V2**
  - **核心任务**：工作台全面适配 Schema V2 多态 Profile 架构（`UCGAS_FullProfile` / `UCGAS_SimProfile`）。
  - **消除灰显分支**：不再有 `NotApplicable` 灰显和“不适用提示”，根据运行模式动态仅呈现该模式下的专属分区。
  - **安全模式切换**：提供交互式模式切换卡片，在切换模式前弹出确认提示（"切换模式将重置另一模式的数据，是否继续？"），并在确认后进行对应 Profile 重建、旧数据清理、状态与导航即时重绘。
  - **数据绑定升级**：各面板直接绑定并编辑对应 Profile 的原生字段（如 `AttributeSets`、`DefaultAttributes`、`InitialAttributeOverrides`、`DefaultAbilities`、`StatRegistryOverride`、`InitialStatOverrides`、`InitialTags`、`ThresholdRuleSets`、`ReplicationMode` 等），并自动双向同步至兼容层。

---

## 2. 详细改造方案

### 2.1 导航栏与分区动态过滤 (`GetSections` / `RebuildNavigation`)
1. **分区定义与分组**：
   - 通用组（Base / System）：
     - `Overview`：核心身份、Schema 版本、运行模式选择卡片。
     - `Advanced`（System Info）：网络复制架构说明、资产拓扑、位图/复制诊断。
   - 完整 GAS 组（FullGAS）：
     - `GASAttributes`：属性集列表 (`AttributeSets`)、默认属性 GE (`DefaultAttributes`)、初始属性覆盖 (`InitialAttributeOverrides`)、核心属性快捷追加按钮。
     - `Abilities`：初始能力授予列表 (`DefaultAbilities`)。
   - 轻量 SimGAS 组（SimNPC）：
     - `SimStats`：属性表覆盖 (`StatRegistryOverride`)、差异初值覆盖 (`InitialStatOverrides`)、自动模拟开关 (`bAutoSimulate`) 以及共享 StatRegistry 属性表。
     - `SimTags`：初始状态标签 (`InitialTags`)、阈值规则集 (`ThresholdRuleSets`)、64位位图映射监控。
2. **过滤逻辑**：
   - 获取当前模式：`const ECGAS_CharacterRuntimeMode Mode = Info->GetRuntimeMode();`
   - 若 `Mode == ECGAS_CharacterRuntimeMode::FullGAS`：只添加 `BaseDefinition`、`FullGAS`、`System` 分组及其分区，绝不渲染 `SimNPC` 分组及子项。
   - 若 `Mode == ECGAS_CharacterRuntimeMode::SimulatedNPC`：只添加 `BaseDefinition`、`SimNPC`、`System` 分组及其分区，绝不渲染 `FullGAS` 分组及子项。
3. **状态计算解耦**：
   - 彻底移除 `ECGAS_WorkbenchSectionState::NotApplicable`；
   - 每个分区只在有效模式下计算 `Ready` / `Incomplete` / `Warning`。
4. **有效性重定向**：
   - 当模式切换后，若当前选中的 `SelectedSectionId` 不属于新模式的分区列表，自动回退到 `TEXT("Overview")`。

---

### 2.2 运行模式切换交互与安全确认
1. **模式选择卡片（Overview 面板）**：
   - 在 Overview 面板中提供醒目的模式切换卡片（FullGAS 卡片与 SimulatedNPC 卡片），展示当前选中高亮状态；
   - 点击非当前模式的卡片时触发 `SwitchRuntimeMode(NewMode)`。
2. **确认对话框与数据重置**：
   - 弹出模态对话框 `FMessageDialog::Open(EAppMsgType::YesNo, ...)`：
     - 中文提示：“切换角色运行模式将丢弃当前模式的所有专属配置数据，并重置为目标模式的初始配置。是否确定继续？”
     - 英文提示：“Switching runtime mode will discard current profile data and reset to target mode defaults. Do you want to continue?”
   - 若用户取消，则不做任何改动；
   - 若用户确认：
     - 开启事务 `FScopedTransaction`；
     - 标记对象修改 `Info->Modify()`；
     - 若切换至 FullGAS：
       - 创建/重置 `UCGAS_FullProfile`（`Info->GetOrCreateFullProfile()`）；
       - 清空 Sim 相关字段；
       - `Info->SyncProfileToLegacyFields()`；
     - 若切换至 SimulatedNPC：
       - 创建/重置 `UCGAS_SimProfile`（`Info->GetOrCreateSimProfile()`）；
       - 清空 Full 相关字段；
       - `Info->SyncProfileToLegacyFields()`；
     - `Info->PostEditChange()` 与 `Info->MarkPackageDirty()`；
     - 调整当前选中分区并调用 `RebuildNavigation()`，无缝重绘界面。

---

### 2.3 各分区直接绑定 Profile 与资产追踪
1. **`GASAttributes` 分区**：
   - 获取 `UCGAS_FullProfile* FullProfile = Info->GetOrCreateFullProfile();`
   - `TrackEditingObject(FullProfile);`
   - 过滤显示属性：`{ TEXT("AttributeSets"), TEXT("DefaultAttributes"), TEXT("InitialAttributeOverrides") }`；
   - `AddCoreAttributeGroup` 改为直接修改 `FullProfile->InitialAttributeOverrides`，再同步至 Info。
2. **`Abilities` 分区**：
   - 获取 `FullProfile` 并调用 `TrackEditingObject(FullProfile)`；
   - 过滤显示属性：`{ TEXT("DefaultAbilities") }`。
3. **`SimStats` 分区**：
   - 获取 `UCGAS_SimProfile* SimProfile = Info->GetOrCreateSimProfile();`
   - `TrackEditingObject(SimProfile);`
   - 过滤显示属性：`{ TEXT("StatRegistryOverride"), TEXT("InitialStatOverrides"), TEXT("bAutoSimulate") }`；
   - 下半部分共享属性表依然指向解析出的 `USGAS_StatRegistry`。
4. **`SimTags` 分区**：
   - 获取 `SimProfile` 并调用 `TrackEditingObject(SimProfile)`；
   - 过滤显示属性：`{ TEXT("InitialTags"), TEXT("ThresholdRuleSets") }`。
5. **`Advanced` 分区**：
   - 若 FullGAS：展示 `FullProfile->ReplicationMode` 以及网络复制/带宽评估与资产诊断；
   - 若 SimGAS：展示 64 位压缩位图监控、无网络复制额外开销评估与资产诊断。

---

### 2.4 自动化测试
在 `CGAS_CharacterWorkbenchTests.cpp` 中新增：
1. `FCGAS_CharacterWorkbenchSectionFilteringTest`：
   - 验证在 FullGAS 模式下，获取的分区列表仅包含 Full 相关的分区，不包含 SimStats 和 SimTags；
   - 验证在 SimulatedNPC 模式下，获取的分区列表仅包含 Sim 相关的分区，不包含 GASAttributes 和 Abilities；
   - 验证所有分区的状态中均不存在 `NotApplicable`。
2. `FCGAS_CharacterWorkbenchModeSwitchResetTest`：
   - 构造初始包含数据和 Profile 的 ClassInfo；
   - 模拟执行切换模式与数据重置逻辑，验证切换为 Sim 后 Full 数据被清理且创建了合法 SimProfile；
   - 再次模拟切换为 Full，验证 Sim 数据被清理且创建了合法 FullProfile。

---

## 3. 验收标准
1. **无灰显**：全界面消除 `NotApplicable` 灰显及不适用警告横幅；
2. **纯净显示**：Full 模式完全看不到 Sim 配置，Sim 模式完全看不到 Full 配置；
3. **安全切换**：切换模式提示对话框并重置数据；
4. **测试绿灯**：所有相关自动化测试 100% 通过；
5. **依赖合规**：CheckDependencies.ps1 保持 0 违规。
