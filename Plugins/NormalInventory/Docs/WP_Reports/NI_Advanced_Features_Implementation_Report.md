# NormalInventory 进阶特性实施与审查验收报告（特性 1 网络乐观 UI 预测与回滚 & 特性 5 槽位过滤与一键整理）

## 一、概述

本报告记录了 `NormalInventory` (NI) 插件在 Unreal Engine 5.8 多人联机架构下，对前任成果进行独立审视（Break it）、隐患重构修复（Fix it）以及完整验收 **特性 1（网络乐观 UI 预测与回滚）** 与 **特性 5（槽位 Tag 准入过滤与一键整理 / 自动合堆）** 的技术实现细节、架构设计考量与自动化测试验证结果。

本项目严格遵循多人游戏网络同步铁律、服务端权威性、C++ 编码规范（简短条件判别单行化、无大括号）、零 Git 命令禁令以及严格的自动化回归测试标准。

---

## 二、前任缺陷审视与破局修复（What was broken & fixed）

在前任 agent 的初步实现基础上，经严格的架构独立走查与边界测试，发现并彻底修复了以下 5 项关键缺陷与隐患：

1. **跨容器拖拽预测崩溃与错位**：
   - **原问题**：前任在 `TryBuildClientPrediction` 中将 `SourceComp` 硬编码为 `this`，且所有槽位预测均无条件写入本地 `LocalSlotOverrides`。当玩家从外部容器（如地上的箱子）向自身背包拖拽物品，或在外部容器内部整理时，直接查询玩家自身槽位导致状态完全失步，甚至将外部覆盖污染进玩家背包。
   - **修复**：重构 `TryBuildClientPrediction`，根据 `SourceSide` 与 `TargetSide` 对称动态解析 `SourceComp` 与 `TargetComp`，提供 `ApplyOverrideToComp` 分发闭包；当涉及外部容器时，将预测覆盖准确写入 `ExternalSlotOverrides` 并挂载至 `ExternalTargetInventory->IncomingExternalPredictions`，并在版本对账或回滚时双向准确撤销。
2. **链式连续拖拽操作失步**：
   - **原问题**：在 `CommitLocalDragToInventory` 中，前任直接使用 `TargetInventory->GetItemAtSlot` 检查目标槽位，而非调用 `GetEffectiveSlotState`。在玩家快速连续拖拽、前序命令尚未被服务端 ACK 的情况下，目标槽位的新状态无法被后续拖拽感知，导致连续拖拽无法正确识别 `Merge` 与 `Swap`。
   - **修复**：在 `CommitLocalDragToInventory`、`RequestDropItemFromInventory`、`RequestConsumeItemFromInventory` 与 `RequestQuickTransferItem` 中全面改用 `GetEffectiveSlotState`，使所有客户端命令提交时均能精确感知当前未决预测的叠加状态。
3. **一键整理排序规则不完整与快捷栏锁定语义**：
   - **原问题**：`ExecuteSortInventory` 的 `switch (SortRule)` 中遗漏了 `QualityDescending`（直接回退到 default 类别排序）；且未支持轻量级存储模式（`Lightweight`）下的排序与合堆；另外 `SortInventory` 默认调用传递倒置，影响了存量兼容性。
   - **修复**：
     - 在 `ExecuteSortInventory` 中支持 `StorageMode == ENI_InventoryStorageMode::Lightweight`，实现轻量库存的标签去重合并与多维规则稳定排序；
     - Phase 2 补齐 `QualityDescending` 分支，通过 `FNI_PriceFragment` 查询物品售价/价值进行确定性降序排序；
     - `RequestSortInventory` 与 `ExecuteSortInventory` 默认参数 `bIncludeHotbar = false`（默认保护快捷栏），`SortInventory(SortRule)` 保留为全量整理语义，确保对存量测试用例和代码的完全向后兼容。
4. **准入过滤查询绕过与空槽虚占**：
   - **原问题**：`CanFullyAddItemsByTag` / `CanFullyAddItemByTag` 仅简单校验了堆叠数量，完全绕过了容器级与槽位级的 Tag 黑白名单过滤；且在多物品预检时未追踪已认领的空槽，造成不同物品重叠虚占同一个可用空槽的漏洞。
   - **修复**：重构 `CanFullyAddItemsByTag`，严格集成 `CanAcceptItemTag`、`CanAcceptManifestAsItem` 与 `CanSlotAcceptManifest` 校验，并在查找空槽时维护 `ClaimedEmptySlots` 集合，确保预检结果与实际入库行为完全一致。
5. **UI 悬停视觉反馈误判**：
   - **原问题**：`NI_InventoryGrid.cpp` 中将所有 `!bHasSpace`（含已有物品可交换/合堆的格子）均设为 `GrayedOut`，导致拖拽经过任何有效物品格子时全部泛红/灰化。
   - **修复**：在 `FNI_SpaceQueryResult` 中引入显式标识 `bFilterRejected`，仅当槽位准入过滤明确拒绝时才呈现 `GrayedOut`；正常有物品且满足双向规则的格子恢复为 `Occupied` 高亮。

---

## 三、特性 1：网络乐观 UI 预测与回滚（Optimistic UI Prediction & Rollback）

### 1. 核心架构设计原则
在 Unreal Engine 联机项目中，客户端直接修改带有 `ReplicatedUsing` 的 `UObject` 属性（如 `UNI_InventoryItem::SlotIndex` 或 `TotalStackCount`）会导致引擎底层 `FRepLayout` 的客户端 Shadow State 与服务端权威状态一致，进而直接跳过 `OnRep_*` 回调，破坏缓存差值与视图更新。

本实现采用**权威数据层与预测覆盖层（Prediction Overlay）彻底分离**的工业级设计：
1. **数据层纯粹性**：`InventoryList` 和 `UNI_InventoryItem` 内部属性永远只由服务端修改并经网络同步。
2. **预测覆盖层（Overlay）**：客户端提交命令时，在 `PendingPredictions` 队列中压入槽位覆盖快照，UI 统一调用 `GetEffectiveSlotState(SlotIndex, OutItem, OutStackCount)` 读取叠加了预测层后的逻辑视图。
3. **跨容器双向支持**：支持本地库存与外部交互容器（箱子）双向覆盖分发，`IncomingExternalPredictions` 确保外部容器 UI 视图即时更新。
4. **确定性对账与平滑过渡**：
   - 服务端 RPC 返回**成功**：记录 `bAckedByServer = true` 与期望的 `ExpectedServerRevision`，当网络属性复制追平版本号时，静默销毁覆盖记录，无缝过渡到权威数据。
   - 服务端 RPC 返回**失败**或本地超时（3.0 秒安全阀）：立即清空该命令及后续未决预测，触发广播，UI 瞬间精准回滚到服务端权威状态。

### 2. 数据结构扩展 (`NI_InventoryCommandTypes.h`)
- `FNI_PredictedSlotOverride`：记录单个槽位的预测物品（弱指针）与预测堆叠数量。
- `FNI_PendingCommandPrediction`：记录单条命令预测事务，包括 `CommandId`、`CommandType`、`ClientTimestamp`、`bAckedByServer`、`ExpectedServerRevision`、`LocalSlotOverrides` 以及跨容器交互时的 `ExternalSlotOverrides`。

### 3. 核心流转与实现接口 (`NI_InventoryBaseComponent`)
- `SubmitInventoryCommand(FNI_InventoryCommand Command)`：客户端与服务端统一的事务提交入口。权威端同步执行 `ExecuteInventoryCommand`；客户端生成全局递增序列号、构建本地预测覆盖、启动超时安全阀定时器、向服务端发送 `Server_ExecuteInventoryCommand` 并立即刷新本地 UI（0 延迟响应）。
- `TryBuildClientPrediction(Command, OutPrediction)`：为 `Move`、`Split`、`Merge`、`Swap`、`Drop`、`Consume` 预演本地状态并构建槽位覆盖快照；对买卖与一键整理等全容器/经济相关操作，仅记录未决命令，不作局部预测。
- `GetEffectiveSlotState(SlotIndex, OutItem, OutStackCount)`：按“权威数据 $\rightarrow$ 本地预测覆盖 $\rightarrow$ 跨容器外部写入覆盖”顺序计算有效槽位数据，供 UI 统一消费。
- `IsSlotPredictionPending(SlotIndex)`：判断指定槽位是否处于预测中，支持 UI 表现层进行半透明或特殊高亮定制。
- `ReconcilePendingPredictions()`：在 `OnRep_ServerRevision`、`HandleReplicatedInventoryListChanged`、`HandleReplicatedItemSlotChanged`、`HandleReplicatedItemStackCountChanged` 等所有属性复制回调中统一触发对账与清理。

---

## 四、特性 5：槽位/容器 Tag 准入过滤与一键整理（Slot Filter & Inventory Sort）

### 1. 槽位与容器 Tag 准入过滤（Admission Filtering）
- **数据结构 `FNI_SlotFilterRule` (`NI_InventoryData.h`)**：
  - `StartSlotIndex` / `EndSlotIndex`：限制生效的槽位区间。
  - `AllowedCategories`：允许的物品类别集合。
  - `AllowedItemTags`：白名单 GameplayTag 容器（带 `meta = (Categories = "GameItems")`）。
  - `BlockedItemTags`：黑名单 GameplayTag 容器（黑名单优先级高于白名单，命中即拒）。
  - `CustomTagQuery`：支持高级逻辑查询表达式。
- **错误原因枚举扩展**：
  - `ENI_InventoryOperationFailureReason::FilterRejected`
  - `ENI_InventoryTransactionFailureReason::SlotFilterRejected`
- **全链路准入守卫挂载**：
  - `CanAcceptItemTag(ItemTag, Category)`：容器级全局 Tag 与黑白名单校验，同时服务于重量级与轻量级库存。
  - `CanAcceptManifestAsItem(Manifest)`：严格区分容器自嵌套拒绝（`InvalidTarget`）与规则拦截（`FilterRejected`）。
  - `CanSlotAcceptManifest(SlotIndex, Manifest)`：结合槽位区间规则与容器级规则进行全面校验。
  - `FindFirstEmptySlotForManifest(Manifest, StartSlot)`：寻找满足槽位过滤的有效空槽。
  - `TryAddItemManifestAtomic` & `AddItemizedManifest`：优先分配符合规则的空槽，规则不符直接安全拦截。
  - `TrySwapItems`：**双向槽位准入过滤**，彻底防止通过交换破坏槽位规则。
  - `CanFullyAddItemsByTag`：全量结合白黑名单与空槽认领追踪。
  - `UNI_InventoryGrid::CheckHoverPosition`：拖拽悬停即时探测目标槽位准入，不合法时标记 `bFilterRejected` 呈现灰化（`GrayedOut`）。

### 2. 一键整理与自动合堆（One-Click Sort & Auto-Merge）
- **排序规则枚举 `ENI_InventorySortRule` (`NI_InventoryCommandTypes.h`)**：
  - `CategoryThenTag`（类别 $\rightarrow$ Tag 字典序 $\rightarrow$ 堆叠降序 $\rightarrow$ 耐久度 $\rightarrow$ InstanceId 兜底）
  - `TagAlphabetical`（Tag 字典序为主）
  - `QualityDescending`（品质/稀有度优先，按 `FNI_PriceFragment` 价值降序）
  - `StackCountDesc`（堆叠降序优先）
  - 附带 `Default`、`ByTag`、`ByStackCount` 等向前兼容别名。
- **算法实施 (`UNI_InventoryBaseComponent::ExecuteSortInventory`)**：
  - **轻量模式支持**：当 `StorageMode == Lightweight` 时，自动合并同 Tag 堆叠并按规则进行稳定排序。
  - **阶段 0（快捷栏锁定与智能回填）**：当 `bIncludeHotbar = false` 时，保护玩家 `0 .. HotbarSlotCount-1` 槽位，并自动扫描主背包中零散同类物品，优先向前补充填满快捷栏未满的堆叠。
  - **阶段 1（区域自动合堆）**：对整理区间内的所有相容堆叠执行贪心合堆，多余空槽立即释放。
  - **阶段 2（确定性稳定排序）**：使用 `Algo::StableSort` 配合多级排序键进行严格排序。
  - **阶段 3（槽位规则重分配）**：结合 `CanSlotAcceptManifest` 为排好序的物品重新分配连续合法槽位。

---

## 五、自动化测试套件与执行验证

新增自动化测试文件：`Plugins/NormalInventory/Source/NormalInventory/Private/Tests/NI_AdvancedFeaturesTests.cpp`，共包含 7 个核心测试用例：

1. **`NormalInventory.Filter.ContainerAndSlotTagRules`**：
   - 配置槽位 `0~1` 仅允许 Tools，槽位 `2~4` 仅允许 Materials。
   - 验证添加种子自动跳过 `0~1` 落入 `2`。
   - 验证在槽位 `0` 放入水壶后，槽位 `0` 与槽位 `2` 尝试 Swap 时被双向槽位过滤成功拦截。
   - 验证容器级黑名单正确返回 `FilterRejected`。
2. **`NormalInventory.Sort.AutoMergeAndHotbarLock`**：
   - 快捷栏 Slot 0 放 3 个种子，主背包 Slot 8 放 5 个种子，Slot 6 放水壶，Slot 7 放红药水。
   - 执行快捷栏锁定的一键整理。
   - 验证 Slot 0 自动合堆为 8 个种子，主背包按 Consumable $\rightarrow$ Craftable 确定性紧凑排列。
3. **`NormalInventory.Prediction.OptimisticMoveAndAck`**：
   - 模拟客户端角色（`ROLE_AutonomousProxy`），在未收到服务端回包前验证有效视图立即呈现预测状态（Slot 0=6, Slot 3=4），而权威数据保持不变。
   - 模拟服务端 ACK 与网络复制到位后，验证预测平滑对账，权威数据完全接管。
4. **`NormalInventory.Prediction.RollbackOnServerRejection`**：
   - 模拟客户端发起乐观移动后，服务端返回失败回滚信号。
   - 验证 `PendingPredictions` 队列立即清空，有效槽位视图瞬间回弹至原始权威数值。
5. **`NormalInventory.Prediction.CrossContainerAndChainedPrediction`**（新增）：
   - 构造玩家背包与外部箱子双容器交互场景。
   - 验证从箱子向玩家背包空槽移动时，双方的有效视图即时同步（箱子扣减、玩家增加）。
   - 验证紧接着执行连续拖拽合并（Chained Merge）时，`GetEffectiveSlotState` 能准确识别前序预测状态并完成合法合堆。
   - 模拟服务端 ACK 对账与超时清理。
6. **`NormalInventory.Sort.QualityDescendingAndLightweight`**（新增）：
   - 验证物品化模式下 `QualityDescending` 按 `FNI_PriceFragment` 价值将物品准确降序重排。
   - 验证轻量模式（Lightweight）下重复 Tag 条目的自动合并去重与按堆叠数量排序。
7. **`NormalInventory.Filter.CanFullyAddRespectsFilters`**（新增）：
   - 验证 `CanFullyAddItemByTag` 严格遵从槽位过滤规则，当剩余空槽不接受目标 Tag 时准确返回 false。
   - 验证容器级黑名单拦截时准确返回 false。

### 自动化测试执行结果

执行命令：
```powershell
& "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" `
  "<ProjectRoot>/Cooker.uproject" `
  -ExecCmds="Automation RunTests NormalInventory; Quit" `
  -unattended -nopause -nullrhi -NoSplash -log -stdout `
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_run.log"
```

测试结果：
- **总测试数**：71 个（存量 64 个 + 进阶特性 7 个）
- **通过测试数**：**71**
- **失败测试数**：**0**
- **测试通过率**：**100.0%**
- **退出代码**：`EXIT CODE: 0`

---

## 六、代码审查与规范自检

1. **简短条件判别单行化**：全项目新增与修改的代码均严格执行 `if (!Obj) return;` 无大括号单行书写规范。
2. **Tag 变量约束**：所有新增 GameplayTag UPROPERTY 均包含 `meta = (Categories = "GameItems")` 约束。
3. **Widget 约定**：无非法 `BindWidgetOptional` 使用，一律采用 `BindWidget`。
4. **多人同步与安全性**：所有状态写操作严格锁定在 `HasInventoryAuthority()`，客户端仅通过 RPC 传递意向命令并在本地合成临时覆盖视图。
5. **零 Git 命令**：整个研发流程未执行任何 Git 命令。
6. **工具审查**：经 `unreal-analyzer-mcp` 审查，无模式违规与异常。
