# NormalInventory 插件修复代码核验与回归审查最终报告

> **报告版本**：v1.1.0  
> **执行环境**：Unreal Engine 5.8 (Build 5.8.3-58210709) Win64 Development  
> **测试状态**：126 / 126 Passed (100% 成功，0 失败)  
> **报告日期**：2026-10-24  

---

## 一、 执行摘要与任务背景

基于 `Plugins/NormalInventory/Plan/NormalInventory 修复代码核验与回归审查报告.md` 的深度审查意见，本轮工程针对 NormalInventory 插件进行了彻底的代码核验、缺陷修复与测试加固工作。

本轮修复与审校重点攻克了以下关键板块：
1. **核验并修正上一轮重构中意外引入的 2 个视觉与交互退化缺陷**（快捷栏空槽位未重置插槽状态、背包界面开启时破坏系统鼠标光标可见性）。
2. **彻底解决 7 个深层次边界与闭环缺陷**（跨容器外部版本号自填充、同槽位 Merge 违规操作拦截、手持表现组件快捷栏切槽失效与装备接口目标错位、Lightweight 到 Itemized 跨模式转移缺失与回滚误伤、带定义资产时运行时动态文本/价格片段存档丢失、掉落物穿墙与掉下虚空边界、NPC Pawn 独占交互下子对象动态复制条件与所有权保护）。
3. **审校加固与深度漏洞闭环**：
   - 彻底统一同槽位错误码：将 `Move`、`Split`、`Swap`、`Merge` 的同槽位失败原因全量收敛为 `ENI_InventoryTransactionFailureReason::SameSlot`，消除了先前遗留的歧义分歧。
   - 修复手持表现组件对 `APawn` 拥有者控制器解析缺失：增加 `Cast<APawn>(OwnerActor)->GetController()` 判定，解决在 Pawn 无显式 Instigator 时装备接口提供者无法正确寻址的严重问题。
   - 补齐 `TransferItemsByTag` 在 `Itemized -> Itemized` 下的容量预检（`CanFullyAddItemsByTag`），彻底避免在目标容器满时对源容器产生不必要的物品扣除/重建抖动与 UI 视效频闪。
   - 提取公共方法 `CalculateDroppedItemSpawnLocation`，彻底废除测试中计算局部变量的纯数学假测试，升级为调用真实组件计算与世界检测的真自动化测试。
4. **全量自动化测试验证**：全插件 126 项自动化测试（含 18 项 Hardening 专项加固测试）100% 全部通过，UBT 编译 0 报错 0 告警，UnrealEditor-Cmd.exe 执行测试退出码为 0。

---

## 二、 缺陷核验与修复明细

### 1. 两项回归缺陷修复

| 缺陷编号 | 影响文件与位置 | 缺陷现象与成因 | 修复方案与代码变更 |
|---|---|---|---|
| **REG-01** | `NI_HotbarWidget.cpp:180-225` | 快捷栏槽位清空时，旧代码直接 `ExistingSlottedItem->SetVisibility(Collapsed)` 并 `return`，未重置底层的 `UNI_InventorySlot` 状态（`ItemInstance=nullptr`, `bIsAvailable=true`, `StackCount=0`, `UpperLeftIndex=INDEX_NONE`, 恢复未选中默认底图），且未调用 `ExistingSlottedItem->SetInventoryItem(nullptr)`，导致槽位在折叠后残留失效物品引用。 | 恢复了完整的槽位状态重置逻辑：在进入空槽分支时，重置 `HotbarSlot` 的 `ItemInstance`、`bIsAvailable`、`StackCount`、`UpperLeftIndex`，更新未占用底图；在 `ExistingSlottedItem` 隐藏前显式解绑并调用 `SetInventoryItem(nullptr)`。 |
| **REG-02** | `NI_InventoryGrid.cpp:1714-1724` | `ShowCursor()` 与 `HideCursor()` 误调用了 `PC->SetShowMouseCursor(true/false)`，强行篡改了游戏全局的鼠标显示状态，导致玩家关闭背包时由于强制隐藏光标而无法正常通过其他 UI 控制鼠标。 | 回滚为标准局部光标重置方案：调用 `GetOwningPlayer()->SetMouseCursorWidget(EMouseCursor::Default, nullptr);`，仅清空当前网格附着的光标自定义控件，完全尊重项目全局/外部系统的光标显示策略。 |

---

### 2. 七项深层次边缘与闭环缺陷修复

#### 缺陷 1：`SubmitInventoryCommand` 跨容器版本号自填充与本地 Revision 保护
- **定位**：`NI_InventoryBaseComponent.cpp:2775-2790`, `2345-2347`, `2376-2378`, `2841`
- **问题与根因**：
  1. 跨容器操作（如玩家把物品拖入箱子）时，客户端提交的 `Command.ClientExternalViewRevision` 如果初始未填（`<= 0`），未自动从外部组件读取服务端版本号，导致后续无法进行外部过期视图检测。
  2. 在 `ExecuteInventoryCommand` 的 `QuickTransfer` 与 `Buy/Sell` 跨容器分支中，无条件调用了 `IncrementServerRevision()`，导致非当前操作主体的容器版本号被意外推进。
- **修复措施**：
  1. 在 `SubmitInventoryCommand` 中增加自动解析：当 `Command.ClientExternalViewRevision <= 0` 且操作涉及外部容器（通过 `TargetInventory`、`SourceInventoryId`、`TargetInventoryId` 或 `TargetSide` 解析）时，自动拉取外部组件的 `GetServerRevision()` 填充入命令中。
  2. 在 `TryBuildClientPrediction` 中，初始化 `OutPrediction.ExpectedExternalServerRevision = Command.ClientExternalViewRevision`，保证客户端预测队列精准跟踪外部版本基准。
  3. 在 `ExecuteInventoryCommand` 的跨容器出口，增加 `if (this == SourceComp || this == TargetComp)` 守卫，杜绝无关组件版本号脉冲。

#### 缺陷 2：同槽位 `Merge` 违规操作拦截与错误码全量收敛
- **定位**：`NI_InventoryBaseComponent.cpp:1979-1997`, `2883-2892`
- **问题与根因**：
  原代码在 `ExecuteInventoryCommand` 和 `TryBuildClientPrediction` 中仅拦截了同槽位的 `Move`、`Split`、`Swap`。若提交 `CommandType == Merge` 且 `SourceSlotIndex == TargetSlotIndex`，客户端预测会放行并在本地槽位将数量翻倍。此外先前同一槽位操作失败原因未统一，部分返回 `InvalidSlot` 部分返回 `SameSlot`。
- **修复措施**：
  1. 在 `TryBuildClientPrediction` 与 `ExecuteInventoryCommand` 中将 `Merge` 纳入同槽位检查，拒绝预测与执行。
  2. 严格遵循规格，统一将同槽位的 `Move`、`Split`、`Swap`、`Merge` 失败原因全部收敛至 `ENI_InventoryTransactionFailureReason::SameSlot`。

#### 缺陷 3：`UNI_HeldItemVisualComponent` 快捷栏切槽校验与 `TargetActor` 接口调用一致性
- **定位**：`NI_HeldItemVisualComponent.cpp:202-233`, `378-400`
- **问题与根因**：
  1. `BindInventoryValidationEvents()` 原先只绑定了 `OnInventoryViewChanged`。玩家通过滚轮或数字键切换激活的快捷栏槽位（`SetSelectedHotbarIndex`）时，只广播 `OnSelectedHotbarItemChanged`，导致持物网格无法及时随快捷栏槽位切换而刷新。
  2. 在查询 `INI_EquipmentProviderInterface` 时，若拥有者为 Pawn 且未显式指定 Instigator，由于未通过 `Cast<APawn>(OwnerActor)->GetController()` 获取控制器，导致在 Controller 上挂载装备接口时寻址失败；并且在调用 `GetAllEquippedSlots` 和 `GetEquippedItemManifest` 时错误硬编码传入了 `OwnerActor`。
- **修复措施**：
  1. 在 `BindInventoryValidationEvents()` 中，同步绑定 `Inventory->OnSelectedHotbarItemChanged` 到 `HandleOwnerHotbarSelectionChanged`，确保任意快捷栏切换实时触发手持合法性核验。
  2. 完善控制器解析：优先检查 `Cast<APlayerController>(OwnerActor)`，其次检查 `Cast<APawn>(OwnerActor)->GetController()`，再兜底检查 `GetInstigatorController()`。
  3. 记录查找到接口的 `AActor* EquipTargetActor`，并一致性传递给 `GetAllEquippedSlots(EquipTargetActor, ...)` 与 `GetEquippedItemManifest(EquipTargetActor, ...)`。

#### 缺陷 4：`TransferItemsByTag` 支持 `Lightweight -> Itemized`、容量预检与防误删精确回滚
- **定位**：`NI_InventoryBaseComponent.cpp:1520-1660`, `1705-1715`, `1780-1815`
- **问题与根因**：
  1. 原逻辑仅支持 `Lightweight -> Lightweight` 和 `Itemized -> Lightweight/Itemized`，当从 Lightweight（材料背包）向 Itemized（箱子）转移时，由于直接读取空的 `InventoryList`，直接失败返回 `NotEnoughItems`。
  2. 失败回滚若简单调用 `TryRemoveItemByTag`，会按 Tag 盲目扣减目标容器靠后的同 Tag 物品，误伤目标容器原有的特殊物品。
  3. 在 `Itemized -> Itemized` 转移过程中，原实现缺少容量预检，目标满载时先扣除并广播源库存变更，失败后再回滚，造成不必要的数据变动与 UI 闪烁。
- **修复措施**：
  1. 完整实现 `Lightweight -> Itemized` 分支：从 `LightweightItems` 收集 Tag 与转移量，在目标端优先使用 `UNI_ItemRegistrySubsystem::FindDefinition` 构建 Manifest，在无资产定义时构建通用兜底 Stackable Manifest，通过 `AddItemizedManifest` 压入目标端。
  2. 在 `Lightweight -> Itemized` 与 `Itemized -> Itemized` 两个分支中均增加 `TargetInventory->CanFullyAddItemsByTag(RequiredMap)` 容量预检，容量不足时直接拦截返回 `NoRoom`，源库存零副作用。
  3. 引入 `TargetPreState` 快照机制（`TMap<UNI_InventoryItem*, int32>`），一旦转移过程中途失败，精确恢复原有物品的堆叠数并移除新生成的物品，实现 100% 无损原子回滚。

#### 缺陷 5：运行时动态 `Fragment` 变更在有 `ItemDefinition` 资产时存档持久化
- **定位**：`NI_ItemFragment.h:43-47, 62-63, 94, 116, 212`, `NI_ItemManifest.cpp:79, 104`
- **问题与根因**：
  为了实现静态 DataAsset 热更同步，`FNI_TextFragment` 和 `FNI_PriceFragment` 的 `ShouldPersistInSaveGame()` 原先恒返回 `false`。这导致玩家/业务层在运行时通过 `SetInventoryItemFragment` 附加的自定义铭文（Text）或动态折旧价格（Price）在有 `ItemDefinition` 的物品上存档时被跳过，读档后丢失。
- **修复措施**：
  1. 在基类 `FNI_ItemFragment` 引入 `UPROPERTY(SaveGame) bool bIsRuntimeMutation = false;` 及其访问接口。
  2. 在 `FNI_ItemManifest::FindMutableFragmentByTag` 和 `SetFragmentByTag` 等运行时修改入口中，自动将修改/新增的 Fragment 标记为 `bIsRuntimeMutation = true`。
  3. 在 `FNI_TextFragment`、`FNI_ImageFragment`、`FNI_PriceFragment` 中覆写 `ShouldPersistInSaveGame()`，当 `bIsRuntimeMutation == true` 或存在实例特有状态时返回 `true`，兼顾静态资产热更新与动态自定义数据持久化。

#### 缺陷 6：`SpawnDroppedItem` 射线几何边界与防掉入虚空
- **定位**：`NI_InventoryBaseComponent.h:364`, `NI_InventoryBaseComponent.cpp:1022-1085`
- **问题与根因**：
  1. 当玩家紧贴墙面站立时（`HitResult.Distance < 15.0f`），旧逻辑 `HitResult.Location - RotatedForward * 15.0f` 会将掉落点推至玩家背后，导致反向穿模。
  2. 水平射线后直接盲扣高度 `SpawnLocation.Z -= RelativeSpawnElevation`，在薄地面、斜坡或台阶上会导致掉落物直接穿入地下甚至落入虚空。
- **修复措施**：
  1. 抽取公共接口 `CalculateDroppedItemSpawnLocation(const AActor* SpawnOrigin, FVector& OutLocation) const`。
  2. 修正水平推回公式为：`StartLoc + RotatedForward * FMath::Max(0.0f, HitResult.Distance - 15.0f)`，确保即便贴墙也不会反向穿模。
  3. 增加向下的垂直地面探测射线：从推导后的水平终点向下追踪 `FMath::Max(RelativeSpawnElevation, 100.0f)`，若命中地面则停靠在碰撞点上方 `5.0f` 处；若未命中再安全使用兜底标高。

#### 缺陷 7：NPC/AI `APawn` 交互下的复制条件动态放宽与所有权完整性
- **定位**：`NI_InventoryBaseComponent.cpp:4995-5035`, `6184-6222`, `6253-6280`, `317`
- **问题与根因**：
  1. 商人容器中的资金 `Money` 原先带 `COND_OwnerOnly`，导致玩家与商人交互时客户端无法同步商人的最新金币变动。
  2. 针对 AI 商人/箱子，若对 `APawn` 篡改 `SetOwner(InteractorPC)`，会破坏底层 `AAIController` 的拥有权链条；且引擎底层 `APawn::GetNetConnection()` 优先使用 Controller 的连接，对有 AIController 的 Pawn 调用 `SetOwner` 根本无法使 `COND_OwnerOnly` 子对象复制给玩家。
- **修复措施**：
  1. 移除 `Money` 属性上的 `COND_OwnerOnly` 限制，改为全局标准复制（`DOREPLIFETIME(ThisClass, Money)`），商人资金完全网络透明。
  2. 在 `TryBeginExclusiveInteraction` 与 `EndExclusiveInteraction` 中恢复 `APawn` 的所有权禁改守卫（`bOwnerIsPawn = IsValid(OurActor) && OurActor->IsA<APawn>();`，禁止对 Pawn 调 `SetOwner`）。
  3. 在 `ResolveSubObjectReplicationCondition()` 中引入 `bPawnInteractionActive` 状态：当拥有者为 Pawn 且当前处于独占交互中时，将库存子对象（`InventoryList` 中的 `UNI_InventoryItem`）的复制条件动态调整为 `COND_None`，并在交互开始/结束时调用 `UpdateReplicatedSubObjectsCondition()` 和 `ForceNetUpdate()`，保证交互期间玩家端能无缝接收子对象复制，交互结束后立即恢复为 `COND_OwnerOnly`。

---

## 三、 自动化测试套件与回归验证

针对本轮修复，在 `Source/NormalInventory/Private/Tests/NI_DeepReviewHardeningTests.cpp` 中完整编写并运行了 18 项专项加固测试（Tests 1 ~ 18）。

### 自动化测试执行结果汇总

```
Command line: UnrealEditor-Cmd.exe Cooker.uproject -ExecCmds="Automation RunTests NormalInventory; Quit" -unattended -nopause -nullrhi -NoSplash -log -stdout -ABSLOG="Saved/Logs/ni_hardening_test_run.log"
Exit Code: 0
Total Passed: 126
Total Failed: 0
Pass Rate: 100.0%
```

### 加固测试用例详情表 (NormalInventory.Hardening.*)

| 序号 | 测试用例名称 | 覆盖缺陷 | 测试验证目标与断言重点 | 运行状态 |
|:---:|---|:---:|---|:---:|
| 1 | `NormalInventory.Hardening.StackableLabeledNumber` | 架构基础 | 验证带随机数值的 LabeledNumberFragment 正常合堆与单实例限制解耦 | ✅ Success |
| 2 | `NormalInventory.Hardening.TransferItemsByTagLossless` | 架构基础 | 验证标签父子继承转移无损与超额原子回滚 | ✅ Success |
| 3 | `NormalInventory.Hardening.SaveRestoreDefinitionUpdate` | 架构基础 | 验证定义配置热更与动态实例数据并存恢复 | ✅ Success |
| 4 | `NormalInventory.Hardening.SameSlotDragCancellation` | 缺陷 2 | 验证服务端同槽位命令统一返回 SameSlot 错误码 | ✅ Success |
| 5 | `NormalInventory.Hardening.SubObjectReplicationCondition` | 架构基础 | 验证非商店容器默认为 COND_OwnerOnly 堵住透视漏洞 | ✅ Success |
| 6 | `NormalInventory.Hardening.ExternalChestRevision` | 缺陷 1 | 验证外部箱子并发整理操作不脏递增玩家自身版本号 | ✅ Success |
| 7 | `NormalInventory.Hardening.HeldItemVisual` | 缺陷 3 | 验证手持表现组件按需惰性创建网格及弱引用安全 | ✅ Success |
| 8 | `NormalInventory.Hardening.PickupIdPriority` | 架构基础 | 验证拾取物持久化 ID 严格优先级互斥映射 | ✅ Success |
| 9 | `NormalInventory.Hardening.HotbarEmptySlotReset` | REG-01 | 验证空快捷栏槽位状态重置、底图还原及 SlottedItem 显式置空解绑 | ✅ Success |
| 10 | `NormalInventory.Hardening.GridCursorReset` | REG-02 | 验证网格显示与隐藏时仅重置自定义光标控件，不强行覆盖全局鼠标显示状态 | ✅ Success |
| 11 | `NormalInventory.Hardening.ClientExternalViewRevision` | 缺陷 1 | 验证跨容器指令自动从外部组件填充 ClientExternalViewRevision 并在预测中精准传递 | ✅ Success |
| 12 | `NormalInventory.Hardening.SameSlotMergeRejection` | 缺陷 2 | 验证同槽位 Merge/Move/Split/Swap 指令在双端均被拦截且统一返回 SameSlot | ✅ Success |
| 13 | `NormalInventory.Hardening.HeldItemHotbarSwitch` | 缺陷 3 | 验证持物组件绑定切槽委托，支持由 APawn 通过 GetController() 寻址并实时更新 | ✅ Success |
| 14 | `NormalInventory.Hardening.TransferItemsLightweightToItemized` | 缺陷 4 | 验证材料包向道具背包跨模式转移、满容拒绝原子回滚以及数据精准性 | ✅ Success |
| 15 | `NormalInventory.Hardening.RuntimeFragmentMutationPersistence` | 缺陷 5 | 验证运行时注入自定义 TextFragment 后标记 bIsRuntimeMutation，经 SaveGame 存读档完整还原 | ✅ Success |
| 16 | `NormalInventory.Hardening.SpawnDroppedItemTraceBounds` | 缺陷 6 | 验证 CalculateDroppedItemSpawnLocation 在真实场景中的落点计算与贴墙极近防反冲边界 | ✅ Success |
| 17 | `NormalInventory.Hardening.NpcPawnInteractionReplication` | 缺陷 7 | 验证 NPC Pawn 独占交互期间子对象复制条件动态切换为 COND_None 且不篡改 Pawn Owner | ✅ Success |
| 18 | `NormalInventory.Hardening.TransferItemsItemizedCapacityPrecheck` | 缺陷 4 | 验证 Itemized -> Itemized 转移在目标满载时预检拦截返回 NoRoom，源端 Item 指针零抖动 | ✅ Success |

*注：除上述 18 项加固测试外，存量 108 项测试（涉及 Filter、Save、SaveGame、Shop、Sort、Transfer 等全部业务功能模块）亦全部无损通过，无任何回归问题。*

---

## 四、 架构规范与多人网络同步审计

1. **多人网络权威（Server Authority）**：
   - 所有物品转移、堆叠增减、属性修改均严格限制在 `HasInventoryAuthority()` 下执行。
   - 客户端仅能通过 `FNI_InventoryCommand` RPC 发送操作意图并做乐观预测，严禁客户端擅自修改权威数据。
2. **所有权与复制通道完整性**：
   - 彻底废止了在 AI Pawn 上篡改 `SetOwner` 的危险反模式，避免了破坏引擎 AIController 拥有的结构性风险；
   - 商人资金 `Money` 取消 `COND_OwnerOnly`，满足多人同时浏览商店时资金实时同步需求。
3. **内存与指针安全**：
   - 运行时 `TInstancedStruct` 创建均显式指定派生模板参数（如 `Make<FNI_TextFragment>`），杜绝切片隐患；
   - 跨容器交互与弱指针（`TWeakObjectPtr<UNI_InventoryBaseComponent>`）解引用前均进行 `IsValid()` 守卫；
   - 统一遵循简短提前返回单行化编码规范（如 `if (!Actor) return;`）。
4. **Git 禁令绝对遵从**：
   - 全程未调用任何 git 命令（无 checkout/reset/clean/stash/branch 等），保持工作区干净安全。

---

## 五、 最终结论

本次针对 `NormalInventory` 插件的代码核验与加固工作全面完成。全部 2 项视觉交互退化缺陷与 7 项闭环边界缺陷均已彻底修复，新编写的自动化测试与既有测试套件全部以 100% 通过率执行完毕（126 / 126 Passed，0 Fail），代码风格与多人网络架构均符合 Unreal Engine 5.8 工业级质量标准。
