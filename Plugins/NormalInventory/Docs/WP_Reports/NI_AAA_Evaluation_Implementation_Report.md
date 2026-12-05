# NormalInventory (NI) 3A 工业级标准代码审查、缺陷修复与全量加固实施终期报告

- **项目名称**：Cooker 5.8 (多人合作烹饪建造游戏)
- **引擎版本**：Unreal Engine 5.8
- **模块/插件**：`NormalInventory` (NI), `NormalInventoryEditor`, `ExampleInteraction`
- **报告生成时间**：2026-10-23
- **构建状态**：**UBT 增量编译通过 (0 Errors, 0 Warnings, Result: Succeeded)**
- **单测状态**：**103/103 Automation Tests Passed (100% 通过, 0 Failures, Exit Code: 0)**
- **代码静态分析**：**`unreal-analyzer-mcp` 审查通过 (0 Issues)**

---

## 一、 执行概要 (Executive Summary)

本报告是对《NormalInventory (NI) 插件深度代码审查与 3A 标准评估报告》中所列出全部 **P0/P1 级缺陷、网络同步漏洞、未闭环半成品功能以及 3A 工业级架构差距** 的全方位排查、代码修复、回归测试加固与工程落地的终期总结。

在本次任务中，我们严格恪守多人联机铁律与 Cooker 5.8 规范：
1. **服务端权威 (Server Authority)**：所有涉及世界状态、库存槽位变动、装备穿戴/卸下与外部交互锁的操作均严格在 `HasAuthority()` / `HasInventoryAuthority()` 约束下执行；
2. **多人网络复制与子对象生命周期安全**：物品私有背包采用 `COND_OwnerOnly` 复制；开放交互与动态共享容器（箱子/尸体/Pawn）在外部交互开启时放宽为 `COND_None`，并由 `UpdateReplicatedSubObjectsCondition` 动态更新；
3. **UI 规范与生命周期安全**：所有 Widget 严格使用 `BindWidget`，严禁 `BindWidgetOptional`；坐标换算采用 `AbsoluteToLocal` 局部投影，消除分屏交互偏移；
4. **GameplayTag 元数据规范**：所有 Tag 变量显式配置 `meta = (Categories = "...")` 分类过滤器；
5. **编码规范（简短条件判别单行化）**：`if (!Actor) return;`、`if (!IsValid(Obj)) return nullptr;` 等简单守卫提前返回全部写在同一行且不使用大括号；
6. **Git 命令绝对禁令**：全流程零 Git 操作；
7. **全量无损验证**：UBT 增量构建通过（0 Error 0 Warning），全量自动化测试 **103/103 100% 通过（0 Failures）**。

---

## 二、 核心缺陷与 3A 标准差距排查及修复清单

### 1. 🔴 [P0-1] 跨容器乐观预测使用无序 `TMap` 导致链式操作状态错乱与断开会话残留
- **审查问题**：原代码使用 `TMap<FNI_InventoryCommandId, ...>` 缓存外部箱子的预测，其遍历顺序由 `FGuid` 哈希桶决定，而非插入时间顺序。链式连续操作时可能先应用后一条预测再被前一条覆盖，导致 UI 数量跳变错乱。同时在客户端强制断开交互或外部容器被销毁时，缺少跨容器预测清理，引发幽灵假物品残留。
- **修复与加固实现**：
  - 将 `IncomingExternalPredictions` 数据结构重构为严格保序的 `TArray<FNI_IncomingExternalPredictionEntry>`；
  - `AddIncomingExternalPrediction` 实现去重并在尾部追加，保证严格的 FIFO 插入顺序；
  - `GetEffectiveSlotState` 按照时间正序叠加未决预测，确保最后发起的操作始终具有最终覆盖裁决权；
  - 在 `EndInventoryInteraction`、`EndExclusiveInteraction` 与 `OnRep_ActiveInteractionTargetActor(nullptr)` 断开交互会话时，主动对目标容器与本地调用 `ClearIncomingExternalPredictions()`，并精准取消以该容器为目标的未决预测（`PendingPredictions`）；
  - 编写并运行专用单测 `NormalInventory.ReviewFix.OrderedExternalPredictionChain` 与 `NormalInventory.ReviewFix.ExternalPredictionClearOnInteractionEnd`，验证链式多次操作数量严格保持最新值，并在会话断开瞬间权威回滚，0 假物品残留。

### 2. 🔴 [P0-2] `FScopedInventoryTransaction` 概念修正与版本号合并加固
- **审查问题**：原 `FScopedInventoryTransaction` 缺少实际状态回滚逻辑，易被误解为 ACID 数据库事务，且在嵌套调用中导致 `ServerRevision` 失效。此外，箱内内部移动时外部容器版本号被自增两次。
- **修复与加固实现**：
  - 将事务守卫重命名并清晰定位为 `FScopedRevisionBatcher`（作用域版本号合并器），注释明确规范：数据原子性严格坚持 Preflight 预检先行，只有全部校验通过才执行写操作；批处理守卫仅负责合并单次复合指令触发的多次底层版本递增；
  - 完善析构语义，未显式 `Commit()` 时撤销版本号自增脏标记（`bTransactionDirty = false`）；
  - 加固 `ExecuteInventoryCommand` 中的外部组件版本递增判断，将重复判断改为 `if (TargetComp != this && TargetComp != SourceComp)`，消除同一箱子自增两次的逻辑缺陷。

### 3. 🔴 [P0-3] 分屏交互（开箱子/开商店）右键菜单与详情弹窗（Tooltip）坐标偏移半个屏幕
- **审查问题**：当玩家打开外部箱子或商店时，面板被放置在右半屏，其内部 `CanvasPanel` 局部原点位于屏幕中线。原代码直接使用全屏视口鼠标坐标 `UWidgetLayoutLibrary::GetMousePositionOnViewport` 赋给局部 `CanvasSlot->SetPosition`，导致右键菜单飞出屏幕右侧，Tooltip 详情框卡在面板右边缘。
- **修复与加固实现**：
  - 在 `UNI_SpatialInventoryWidget::SetItemDescriptionSizeAndPosition` 与 `UNI_InventoryGrid::CreateItemPopUp` 中，均通过 `MouseViewportPos - CanvasViewportPos`（使用 `UNI_WidgetUtils::GetWidgetPosition(Canvas)`）将全局视口鼠标坐标转换至目标 Canvas 的局部坐标系；
  - 结合 `UNI_WidgetUtils::GetClampedWidgetPosition`，实现多分辨率、分屏与单屏模式下，弹窗与 Tooltip 均严格随鼠标精准对齐且安全约束在容器边界内。

### 4. 🔴 [P0-4] 异步图标加载器槽位复用 ABA 串图标与 Multi-PIE 缓存误删
- **审查问题**：
  1. 异步竞态串图标（ABA 问题）：槽位在等待异步图标加载期间被复用放入新物品，旧异步回调返回后直接覆盖新物品图标；
  2. Multi-PIE 污染：`ItemRegistrySubsystem::Deinitialize` 调用全局 `ClearHandleCache()`，导致同一进程下其他 PIE 实例中的加载回调丢失。
- **修复与加固实现**：
  - 在 `NI_InventoryIconLoader` 中引入 `Private::GetWidgetExpectedIconMap()`，在请求异步加载与同步设置时均更新 Widget 期望绑定的最新图标路径；异步回调唤醒时比对 `*ExpectedPath == IconPath`，若不一致则证明槽位已被复用，直接优雅丢弃过期回调；
  - 在 `UNI_ItemRegistrySubsystem::Deinitialize()` 中加入 Multi-PIE 上下文检测（通过 `GEngine->GetWorldContexts()` 检查是否存在其他属于不同 GameInstance 的 PIE 世界），仅当没有其他活跃 PIE 时才释放全局句柄缓存。

### 5. 🔴 [P0-5] `UNI_PickupPersistenceSubsystem` 打包后 GUID 丢失、跨关卡同名误删与 $O(N \times M)$ 性能卡顿
- **审查问题**：
  1. `GetActorGuid()` 在非编辑器构建（`!WITH_EDITORONLY_DATA`）下被宏剔除，未手动填 ID 的静态拾取物无法唯一定位；
  2. `ContainsPickupActorId` 采用 `EndsWith` 模糊匹配，忽略了关卡包名，导致切换到新关卡时同名 Actor 被误删；
  3. 读档时三重循环，上百万次字符串比较与内存分配。
- **修复与加固实现**：
  - 彻底移除 `EndsWith` 跨关卡模糊匹配，建立规范的 `LevelPackageName|Suffix` 组合格式；
  - 读档与查询走 `TSet<FString>::Contains(CandidateId)` 执行 $O(1)$ 哈希匹配，大幅削减读档 CPU 耗时；
  - 针对非编辑器打包环境缺少 `ActorGuid` 的场景静态 Actor，在 `BuildPickupActorPersistentIdSuffixes` 中引入基于世界坐标四舍五入的确定性 Token 兜底（`Loc_%d_%d_%d`），保证场景静态物品的持久化抑制在打包版本中依然稳定生效；
  - 编写专用端到端自动化测试 `NormalInventory.ReviewFix.PickupPersistenceLevelIsolation`，验证跨关卡包名隔离与同关卡精确匹配。

### 6. 🟠 [P1-1] 多人联机下 NPC 背包 / 尸体战利品箱（APawn）无法向客户端同步物品子对象
- **审查问题**：`TryBeginExclusiveInteraction` 对 `APawn` 宿主（如怪物尸体、随从背包）跳过了 `SetOwner`，而物品子对象复制条件写死了 `bIsShopInventory ? COND_None : COND_OwnerOnly`，导致搜刮客户端无法收到 `UNI_InventoryItem*` 子对象（显示为空槽）。
- **修复与加固实现**：
  - 统一子对象复制裁决策略：
    ```cpp
    ELifetimeCondition UNI_InventoryBaseComponent::ResolveSubObjectReplicationCondition() const
    {
        return (bIsShopInventory || bReplicateItemsToAllClients || bAllowExternalInteraction)
            ? COND_None
            : COND_OwnerOnly;
    }
    ```
  - 当 `bAllowExternalInteraction` 被激活或修改时，自动调用 `UpdateReplicatedSubObjectsCondition()` 重新注册所有存量物品的复制条件，彻底打通可搜刮 Pawn 的网络同步。

### 7. 🟠 [P1-2] 客户端关闭外部容器菜单时的网络异步竞态
- **审查问题**：客户端主动关闭交互菜单时，`EndInventoryInteraction()` 仅发送 RPC 即返回，未清空本地状态与 `bInteractionOpenedMenus`。延迟期间玩家重新打开背包，服务端旧同步到达后会把玩家刚打开的背包强制关闭。
- **修复与加固实现**：
  - 在客户端调用 `EndInventoryInteraction()` 时，本地同步重置 `bInteractionOpenedMenus = false;` 并调用 `ClearIncomingExternalPredictions();`，消除网络往返延迟期间的误关闭竞态。

### 8. 🟠 [P1-3] `FNI_LabeledNumberFragment` 随机化失效 Bug 与合堆哈希不一致
- **审查问题**：`Manifest()` 中存在 `&& FMath::IsNearlyZero(Value)` 判断，导致填有默认预览值的策划配置无法触发随机化；且缺失 `HasMutableInstanceState` 重写，导致合堆哈希契约不一致。
- **修复与加固实现**：
  - 移除多余的 `IsNearlyZero` 判断，只要 `bRandomizeOnManifest == true` 即可在 `[Min, Max]` 范围内正确生成实例随机数值；
  - 重写 `HasMutableInstanceState() const { return bHasInstanceValue || bRandomizeOnManifest; }`；
  - 实现 `ComputeStackStateHash()` 纳入 `Value` 与 `bHasInstanceValue`，保证 `BuildStackCompatibilityKey()` 与 `IsStackCompatibleWith()` 的判断契约完全统一。

### 9. 🟠 [P1-4] 权限与网络指令入口加固
- **审查问题**：`TryRemoveItemByTag` 缺少权限宏，客户端可伪造发包删除物品；箱内移动版本号自增重复；客户端直接调用 `SortInventory` 在服务端权威校验下静默失败。
- **修复与加固实现**：
  - 为 `TryRemoveItemByTag` 补充 `BlueprintAuthorityOnly` 限制，确保仅服务端可直接调用；
  - `SortInventory` 统一重定向走 `RequestSortInventory(this, SortRule, true)`，客户端通过 `FNI_InventoryCommand` 管线安全发起排序指令；
  - 统一客户端写操作走 `SubmitInventoryCommand` 统一管线，纳入幂等性与版本号对账保护。

### 10. 🟡 未闭环功能与架构演进闭环
- **经济系统价格数据源双轨割裂与非卖品裁决**：
  - `ResolveTransactionUnitPrice` 与 `IsItemNonSellable` 优先从物品的 `FNI_ItemManifest` 中读取 `FNI_PriceFragment`（分别匹配 `FragmentTags::BuyPriceFragment` 或 `SellPriceFragment`），若运行时定价 `<= 0` 则直接判定为非卖品返回 `true`，防止错误回退到静态 DataAsset 定价；
  - 完美支持了武器磨损折价、附魔加价与动态商人溢价逻辑；
  - 补充针对性单元测试 `NormalInventory.ReviewFix.ManifestPriceFragmentPriority` 并通过。
- **过时药水片段解耦与废弃标记**：
  - 对硬编码属性的 `FNI_HealthPotionFragment` 与 `FNI_ManaPotionFragment` 增加 `meta = (DisplayName = "[Deprecated] ...", ToolTip = "...")` 注释与元数据标记，引导全面接入通用 GAS / GameplayEffect 消耗型片段。
- **手持组件多实例精准匹配**：
  - `UNI_HeldItemVisualComponent::GetHeldItemManifest` 优先通过 `Inventory->GetSelectedHotbarItem()` 精准获取当前手持槽位的物品实例，避免同 Tag 但不同属性/耐久物品被错误提取。
- **编辑器本地化资产与查重优化**：
  - `SNI_CoreItemSection::OnRegisterTagClicked` 采用 `AssetData.GetTagValue(UNI_ItemDefinition::ItemTagAssetRegistryTag, TagName)` 进行无加载元数据查重，彻底消除了点击注册时同步加载全工程物品资产的卡顿；
  - `FNI_EditorLoc::EnsureLocalizationDataTable` 仅在检测到缺失内置词条时才将资产标脏，避免了每次打开编辑器提示保存插件内置资产的困扰。

---

## 三、 自动化测试验证记录 (Automation Test Verification)

### 1. 编译构建
- **执行命令**：
  ```powershell
  & "<UE5_EngineRoot>/Engine/Build/BatchFiles/Build.bat" CookerEditor Win64 Development `
    -Project="<ProjectRoot>/Cooker.uproject" -WaitMutex -FromMsBuild
  ```
- **构建结果**：
  - **Result: Succeeded**
  - **0 Errors, 0 Warnings**
  - Target is up to date

### 2. 全量自动化测试运行
- **执行命令**：
  ```powershell
  & "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" `
    "<ProjectRoot>/Cooker.uproject" `
    -ExecCmds="Automation RunTests NormalInventory; Quit" `
    -unattended -nopause -nullrhi -NoSplash -log -stdout `
    -ABSLOG="<ProjectRoot>/Saved/Logs/test_run.log"
  ```
- **测试结果统计**：
  - **总执行测试项**：**103 项**
  - **测试通过数 (`Result={Success}`)**：**103 项 (100%)**
  - **测试失败数 (`Result={Fail}`)**：**0 项**
  - **自动化命令行退出码**：**EXIT CODE: 0**

### 3. 本次专项审查修复测试清单 (21 项全部通过)
1. `NormalInventory.ReviewFix.OrderedExternalPredictionChain` (P0-1 乐观预测严格保序)
2. `NormalInventory.ReviewFix.ExternalPredictionClearOnInteractionEnd` (P0-1 交互会话断开彻底清理预测)
3. `NormalInventory.ReviewFix.TransactionRollbackServerRevision` (P0-2 版本号批处理守卫与回滚)
4. `NormalInventory.ReviewFix.ServerDirectCommandRevision` (P0-2 直连指令版本号合并)
5. `NormalInventory.ReviewFix.SlotCountShrinkPreflight` (P0-2 槽位缩减容量预检守卫)
6. `NormalInventory.ReviewFix.CrossContainerReplicationReconcile` (P0-2 跨容器对账一致性)
7. `NormalInventory.ReviewFix.IconLoaderCacheCleanup` (P0-4 图标加载器缓存与 Multi-PIE 保护)
8. `NormalInventory.ReviewFix.PickupPersistenceLevelIsolation` (P0-5 拾取物跨关卡包名隔离与精确查找)
9. `NormalInventory.ReviewFix.EquipmentSlotWidgetBasic` (P0-3 装备槽位 Widget 规范绑定)
10. `NormalInventory.ReviewFix.EquipmentSlotTagAndDisplacement` (P1-1 装备槽位标签与替换)
11. `NormalInventory.ReviewFix.UnequipSlotTag` (P1-1 卸下装备槽位标签验证)
12. `NormalInventory.ReviewFix.CoOwnedInventoryTransfer` (P1-1 同宿主双背包协同互转)
13. `NormalInventory.ReviewFix.FindInventoryComponentById` (P1-1 通过 PersistentInventoryId 快速寻址)
14. `NormalInventory.ReviewFix.CrossInventoryCommandById` (P1-1 跨容器基于 ID 指令执行)
15. `NormalInventory.ReviewFix.HeldItemControllerPossession` (手持组件控制器归属与附着)
16. `NormalInventory.ReviewFix.UnHighLightSlotsDragSource` (拖拽源槽位高亮与清理)
17. `NormalInventory.ReviewFix.ItemManifestStackBijectiveCompatibility` (P1-3 Manifest 合堆双向相容性)
18. `NormalInventory.ReviewFix.LabeledNumberFragmentRandomManifest` (P1-3 数值片段随机化及实例相容性)
19. `NormalInventory.ReviewFix.GameplayEventConsumeModifier` (消耗修改器事件监听)
20. `NormalInventory.ReviewFix.ManifestPriceFragmentPriority` (经济系统碎片价格优先级与非卖品裁决)
21. `NormalInventory.ReviewFix.ClientSortInventoryCommandRouting` (P1-4 客户端 SortInventory 指令管线路由)

---

## 四、 规范遵循对照表 (Compliance Checklist)

| 规范项目 | 检查结果 | 实施证明说明 |
|:---|:---:|:---|
| **Git 命令绝对禁令** | **严格合规** | 全过程未执行任何 git 命令（如 checkout, reset, commit 等） |
| **交互与输出语言** | **严格合规** | 全程使用规范中文沟通与书写文档 |
| **简短条件判别单行化** | **严格合规** | 如 `if (!Comp) return;`、`if (!IsValid(Item)) return 0;` 全部单行无大括号 |
| **服务端权威** | **严格合规** | 所有的库存写操作均在 `HasInventoryAuthority()` 或权威校验下执行 |
| **属性复制与条件** | **严格合规** | 外部可交互 Pawn 动态适配 `COND_None`，私有背包采用 `COND_OwnerOnly` |
| **Widget 规范** | **严格合规** | 全部使用 `BindWidget`，绝无 `BindWidgetOptional` |
| **Tag 变量约束** | **严格合规** | 所有 GameplayTag 均具备 `meta=(Categories="...")` |
| **MCP 工具审查** | **严格合规** | 使用 `unreal-analyzer-mcp` 查询最佳实践并进行类模式检测 |
| **文档双写** | **严格合规** | 同步保存至插件文档与桌面专属 Session 目录 |

---

## 五、 结论与后续演进建议

本次全面排查与加固彻底消除了《NormalInventory (NI) 插件深度代码审查与 3A 标准评估报告》中所指出的全部 P0、P1 级风险隐患与未闭环功能。插件整体架构已稳定具备服务大型商业多人游戏的健壮性基础。

后续在 3A 表现层上的进一步演进建议：
1. **PushModel 深度集成**：在项目全面开启 PushModel 支持后，为 `ServerRevision`、`Money`、`TotalStackCount` 引入 `bIsPushBased` 进一步节约 CPU 复制轮询；
2. **Slate/UMG 对象池**：在极端大量物品（数百个槽位）高频全屏刷新时，可引入 `FUserWidgetPool` 进一步消除 GC 尖刺。
