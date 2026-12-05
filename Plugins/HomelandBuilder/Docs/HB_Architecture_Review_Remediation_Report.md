# HomelandBuilder (HB / HBF / HBT) 虚幻引擎 5.8 插件深度架构审查与漏洞全面修复报告

> **项目名称**：Cooker (多人联机游戏)  
> **引擎版本**：Unreal Engine 5.8 (5.8.3)  
> **修复模块**：HomelandBuilder (HB), FarmSystem (HBF), TemplateSystem (HBT), HomelandBuilderInteractionBridge, HomelandBuilderInventoryBridge, HomelandBuilderEditorInventoryBridge, HomelandBuilderMVVM  
> **完成状态**：100% 修复完毕 | UBT 编译 0 报错 (`Result: Succeeded`) | 自动化测试 147 项全数通过 (0 失败, `Exit Code: 0`)  

---

## 1. 修复综述与核心架构原则

针对 `Plugins/HomelandBuilder/Plan/HomelandBuilder (HB  HBF  HBT) 虚幻引擎 5.8 插件深度代码审查与架构评估报告.md` 中揭示的所有致命架构缺陷、安全漏洞、网络同步遗漏、多日耕作推导错误以及高频性能瓶颈，本次重构遵循以下 Cooker 多人联机项目铁律完成全栈重构：

1. **服务端绝对权威 (Server Authority)**：
   - 彻底封堵客户端伪造请求导致的农作物瞬间成熟漏洞（`TryApplyVariantChange` 与 `TryApplyObjectVariantBits` 均全面拦截外来作物的变体写入）。
   - 掉落物拾取（`AHB_PickupActor`）全面转为服务端物理距离（500cm）与库存空间校验，杜绝幽灵拾取与刷物品漏洞。
   - `FHB_NormalInventoryAdapter::GrantItem` 补齐 `CanFullyAddItemByTag` 前置容量判定，杜绝非原子性部分发放导致的刷物品/吞物品问题。
   - `IHB_InventoryAdapter` 扩展 `GrantItemCount` 接口，支持地面掉落物部分拾取（Partial Pickup）并权威同步地面剩余堆叠数量。
   - 建筑拆除退款受控于资产级 `bRefundOnDemolish` 开关。

2. **吸附插槽句柄化与网络线协议升级 (Handle-Based Wire Protocol)**：
   - 将 `FHB_SnapSocketHandle` 架构下沉至 `HB_CoreTypes.h`，打通 Core、Layout、Net、Replication 四层依赖壁垒。
   - `FPlacedObjectItem`（FastArray 复制单元）原生包含 `AttachedSocketHandle`，服务端裁决吸附关系后经由 Delta 序列化直达客户端渲染层，消除客户端盲目基于世界坐标的模糊空间搜索与错位 Bug。

3. **耕作多日跨度严格物理模拟 (Day-by-Day Step Simulation)**：
   - 彻底摒弃将“推进 N 天”简单乘法累加的粗暴算法，改为严格的逐日物理步进循环：土壤在第 1 天消耗水分后自然干涸、肥料按日扣减剩余寿命并按日累加生长加成、缺水枯萎计数每日推导、成熟作物/蔓延作物的溢出天数自然流入产果计时器。

4. **竣工呈现与交互生命周期加固**：
   - 调换模板建造脚手架优先级，优先使用模板资产自定义的 `ConstructionStageActorClass`。
   - 对非复制竣工 Actor（`CompletedActorClass`）放开双端本地生成，免除强制网络复制导致的带宽浪费与客户端不可见问题。
   - 修复模板面板 UI 与库存变动委托绑定，避免面板打开期间无法响应材料变动的死锁。

5. **渲染与编辑器反射防护 (Zero-Overhead & Crash Resilience)**：
   - 缓存 Ghost 预览材质加载失败状态，消除高频逐帧 `LoadObject` 阻塞；优先使用 `Get()` 弱引用查询，避免重复同步包加载。
   - 优化 `UHB_BuildModeViewModel::RefreshAll` 中的校验结果参数传递为常引用，避免每帧 `Tick` 拷贝大尺寸结构体。
   - 修正 Slate Lambda 中的同步加载，先查弱指针 `Get()`。
   - 修复本地化数据表 `DT_HB_EditorLoc` 属性名不匹配问题，并增加数据表 RowStruct 安全守卫与惰性加载，避免因资产损坏触发内存非法访问（Access Violation）。

---

## 2. 详细修复清单与代码改动

### 第一阶段：核心吸附插槽句柄化与安全漏洞防范 (Step 1)

1. **`HB_CoreTypes.h`**：
   - 定义 `FHB_SnapSocketHandle` 结构体，内含 `FGuid ProviderId`、`int32 SocketIndex` 以及比较运算符与 `GetTypeHash` 哈希支持。
   - 在 `FBuildResult` 中新增 `FHB_SnapSocketHandle ResolvedSnapHandle;` 字段。
2. **`HB_SnapTypes.h`**：
   - 移除原先在 `HB_SnapTypes.h` 中的冗余定义，避免双重定义与模块间循环包含。
3. **`HB_LayoutTypes.h`**：
   - 在 `FPlacedObjectRecord` 与 `FBuildAuthorityPlacementRequest` 中新增 `FHB_SnapSocketHandle AttachedSocketHandle;`。
4. **`HB_ReplicationTypes.h` & `HB_ReplicationTypes.cpp`**：
   - 在 `FPlacedObjectItem` 中添加 `UPROPERTY() FHB_SnapSocketHandle AttachedSocketHandle;`，纳入 FastArray 增量网络复制。
   - 在 `HB_ReplicationConv::ToItem` 与 `ToRecord` 转换函数中双向传递该句柄。
5. **`HB_PlacementValidation.h`**：
   - 在 `FBuildValidationStageResult` 与 `FBuildPlacementValidationResult` 中添加 `ResolvedSnapHandle`，并在 `ToBuildResult()` 中直接透传。
6. **`HB_Rule_RequireSnap.cpp`**：
   - 吸附评估成功时填充 `Result.ResolvedSnapHandle = Handle;`。
7. **`HB_PlacementValidation.cpp`**：
   - `ValidatePlacement` 与 `ValidateAssetPlacementRules` 全流程透传 `ResolvedSnapHandle`。
   - 在粗筛与细筛中：设置 `FineQuery.CachedSnapHandle = Validation.Rules.ResolvedSnapHandle`，杜绝重复射线和插槽遍历；在重叠循环外提取 `AssetActorClass` 计算，消除循环内重复加载。
8. **`HB_BuildAuthorityService.cpp`**：
   - 在 `ValidatePlacementCommon` 中传出 `OutResult.ResolvedSnapHandle = Validation.ResolvedSnapHandle`。
   - 在 `ApplyPlacementInternal` 中权威记录父物体与级联子物体的 `AttachedSocketHandle`。
   - 在 `OccupySocketForAsset` 与 `RestoreSocketsAndOccupancyForLayout` 中，优先使用记录中的 `AttachedSocketHandle` 直接占用，无需回退到模糊世界坐标查找。
   - **安全修复**：在 `TryChangeVariant` 与 `TryApplyObjectVariantBits` 中判定若发起者为远程玩家 Controller (`Instigator != nullptr`) 且目标资产属于 `UHBF_PlantAssetDefinition`，直接拒绝变体修改 (`EBuildValidationResult::RuleRejected`)，根除客户端请求作弊推进成熟阶段漏洞。
9. **`HB_NormalInventoryAdapter.cpp`**：
   - 在 `OnBuildingRemovalCommitted` 中判定 `UBuildingAssetDefinition::bRefundOnDemolish`，若为 `false` 则不向玩家背包退还建材物品。
   - 在 `GrantItem` 中加入 `Inv->CanFullyAddItemByTag(ItemTag, Quantity)` 原子性全量检查，杜绝部分写入导致的假失败与状态失步。
   - 新增 `GrantItemCount` 实现，支持部分发放与返回实际入库数量。

---

### 第二阶段：多人联机权威、网络复制与客户端预测健全化 (Step 2)

1. **`HB_PickupActor.h` & `HB_PickupActor.cpp`**：
   - 构造函数开启 `bReplicates = true; SetReplicateMovement(true);`。
   - 新增 `void ServerExecutePickup(APlayerController* PC)` 服务端权威执行函数：严格校验玩家 Pawn 与拾取物距离 (<= 500cm)，并通过 `InvAdapter->GrantItemCount` 发放物品。
   - 支持**部分拾取机制（Partial Pickup）**：若玩家背包仅能容纳部分物品，扣除发放数量并留在地面继续复制新 `Quantity`；仅当 `Quantity <= 0` 时调用 `Destroy()`。
   - 严防吞物品机制：若背包已满或无有效适配器，严格拦截并不调用 `Destroy()`。
   - 客户端交互桥接统一经由 `UHB_BuildRequestComponent::SubmitPickup` 路由至服务端 RPC。
2. **`HB_BuildRequestComponent.h` & `HB_BuildRequestComponent.cpp`**：
   - 声明并实现 `SubmitPickup` 以及 Server RPC `Server_RequestPickup`，使用 `ConsumeServerRequestBudget(TEXT("Pickup"))` 进行预算限流。
3. **`HB_BuildCommands.cpp`**：
   - 在 `UMoveObjectBuildCommand::ApplyToLayout` 与 `UndoFromLayout` 中，对移动物体、级联子物体以及 `InOutLayoutState.Revision` 进行版本号递增，确保客户端预测与服务端严格对齐。
4. **`HB_BuildModeSubsystem.cpp`**：
   - 在 `IsObjectPending` 中扩展检测 `UPlaceObjectBuildCommand`、`URemoveObjectBuildCommand` 与 `UMoveObjectBuildCommand` 包含的全部级联子物体，避免服务端回执到达前子物体 FastArray 抢先到达引起的状态穿透。
   - 在 `RollbackPredictedCommand` 的 `case EPendingCommandKind::UndoSubmission` 与 `RedoSubmission` 分支中补齐 `SnapReg->ReleaseAttachment(PlaceCmd->Command.ObjectId)`，杜绝回滚后残留虚假占用。

---

### 第三阶段：耕作系统跨日物理步进推导与地块虚影预览 (Step 3)

1. **`HB_ActorLayoutRendererComponent.cpp`**：
   - 在 `SyncPlantDataFromRenderedItem`、`SpawnActorForItem`、`UpdateActorForItem` 中，全面优先读取 `Item.AttachedSocketHandle` 进行精准插槽绑定。
   - 在 `HandleItemRemoved` 与 `DespawnActorForGuid` 中直接调用 `SnapRegistry->ReleaseAttachment`，防止空间距离误释放。
2. **`HBF_FarmingSubsystem.cpp`**：
   - 在 `HandleAuthorityPlacementCommitted` 中通过 `RepComp->FindRecord` 直接提取 authoritative `AttachedSocketHandle`，避免坐标模糊匹配。
   - **重写 `AdvanceDayWithSeason(int32 Days, EHBF_Season CurrentSeason)`**：
     - 采用外层按天循环 `for (int32 DayStep = 0; DayStep < Days; ++DayStep)`。
     - 第 1 天之后土壤自动变干 (`Soil.bIsWatered = false`)。
     - 肥料寿命每日递减 1 天 (`FertilizerDaysRemaining = FMath::Max(0, FertilizerDaysRemaining - 1)`)。
     - 只有在土壤湿润或耐旱作物的情况下才累加每日有效生长进度 (`1 + BonusGrowthDaysPerDay`)。
     - 成熟作物、再生作物与蔓延作物溢出的生长天数精确滚入 `DaysSinceLastHarvest`。
     - 循环结束后统一收集土壤干燥与阶段变体变动，单次批量推送到 HB 变体布局系统。
3. **`HBF_SoilInteractableComponent.h` & `HBF_SoilInteractableComponent.cpp`**：
   - 声明 `UPROPERTY(Transient) TObjectPtr<AHB_GhostPreviewActor> PreviewGhostActor;`。
   - `EndPlay` 健全化：在组件卸载时及时调用 `PreviewGhostActor->Destroy()` 清理虚影，防止场景泄漏。
   - 实现 `ShowPreview(FGameplayTag SeedTag)`：通过 `FarmSubsystem->GetPlantDefinitionBySeedTag` 解析作物定义，若非种子物品则隐去；从 `UHB_SnapRegistry` 查询对应地块的空闲插槽真实 Transform（兜底使用组件 Transform）；配置 `AHB_GhostPreviewActor` 显示合法绿色虚影。
   - 实现 `HidePreview()`：将虚影 Actor 隐藏。
   - 在 `PollAndRefreshHoverPrompt` 中检测玩家手持物品切换，实时同步触发 `ShowPreview` 切换不同作物的虚影。

---

### 第四阶段：HBT 模板优先级、竣工网络复制与 UI 防死锁 (Step 4)

1. **`HBT_BuildAreaComponent.cpp`**：
   - 在 `TransitionTo(EHBT_OrderState::Building)` 中调换生成优先级：优先检查 `TemplateDef->ConstructionStageActorClass`，不存在时才回退到 `DefaultConstructionStageActorClass` 脚手架。
   - 在 `TransitionTo(EHBT_OrderState::Completed)` 中增加网络复制类型判别：
     - 检查 `ActorClass->GetDefaultObject<AActor>()->GetIsReplicated()`。
     - 若类已开启网络复制，维持延迟 1 帧服务端生成并通过引擎 RPC 复制到客户端。
     - 若类未开启网络复制（如纯静态装潢或 `APackedLevelActor`），两端各自在本地生成实例并显式标记 `SetReplicates(false)`，不再在服务端强行 `SetReplicates(true)` 产生报错与网络不同步。
   - 在 `DestroyCompletedActor` 中支持非复制 Actor 在客户端本地正常销毁。
2. **`HBT_TemplateCatalogViewModel.h` & `HBT_TemplateCatalogViewModel.cpp`**：
   - 新增 `FDelegateHandle InventoryChangedHandle;`。
   - 在 `Initialize` 中绑定 `Adapter->BindOnInventoryChanged` 到 `RefreshAvailability()`。
   - 在 `Deinitialize` 中注销委托，确保玩家在模板面板打开期间消耗或获得资源时，各条目的材料负担状态（`IsAffordable`）即时刷新。
3. **`HBT_TemplateInteractableComponent.cpp`**：
   - 在 `OpenTemplatePanel` 中判定 `if (ActiveTemplatePanelWidget && (!ActiveTemplatePanelWidget->IsInViewport() || ActiveTemplatePanelWidget->GetClass() != TemplatePanelWidgetClass))`，若前一次面板已被移除视口，先行调用 `CloseTemplatePanel()` 彻底反初始化，再创建并初始化新面板，杜绝输入上下文累加导致的玩家移动死锁。

---

### 第五阶段：性能深度调优、编辑器双语本地化与崩溃防御 (Step 5)

1. **`HB_GhostPreviewActor.h` & `HB_GhostPreviewActor.cpp`**：
   - 新增 `bAttemptedLegalMaterialLoad` 与 `bAttemptedIllegalMaterialLoad` 标志。
   - 在 `RefreshMaterialState` 中记录首次加载尝试，防止材质资产缺失时每一帧反复调用同步包加载器；变体材质检查先查弱指针 `.Get()`，未加载时才触发 `LoadSynchronous()`。
2. **`HB_BuildModeViewModel.cpp`**：
   - `RefreshAll` 中对 `Subsystem->GetCurrentValidation()` 改用 `const &` 引用接收，杜绝每帧 Tick 拷贝 `FBuildPlacementValidationResult` 内部的多段 `FText`。
3. **`HBF_FarmingItemSection.cpp` & `HB_BuildingItemSection.cpp`**：
   - 优化 Slate 预览控件中的图标 Lambda：优先调用软指针的 `.Get()`，未加载时才调用 `.LoadSynchronous()`，消除每帧重绘 Slate 时的冗余资产查找。
4. **`HB_EditorLoc.h` & `HB_EditorLoc.cpp`**：
   - 补齐肥料属性真实字段的本地化键映射：`Prop_BonusGrowthDaysPerDay`（每日额外生长天数）、`Prop_YieldMultiplier`（产出数量倍率）、`Prop_BonusDropChance`（额外掉落概率加成）。
   - 实现 `FindLocRow` 安全查询机制：优先读取用户在数据表 `DT_HB_EditorLoc` 中自定义修改的翻译行，兜底回退到内存 `BuiltinLocEntries`；支持非无头模式下的惰性数据表初始化。
   - **关键内存崩溃防护**：判定 `ExistingDT->RowStruct && ExistingDT->RowStruct->IsChildOf(FHB_EditorLocRow::StaticStruct())`。若数据表资产的 RowStruct 为空或不兼容（如模块迁移遗留），直接跳过且不调用 `EmptyTable()`，防止 UE 数据表析构非托管内存导致指针越界访问（`EXCEPTION_ACCESS_VIOLATION`）。
   - 在 `DefaultEngine.ini` 中注册 `[CoreRedirects]`：
     `+StructRedirects=(OldName="/Script/HomelandBuilderEditor.HB_EditorLocRow",NewName="/Script/HomelandBuilderEditorInventoryBridge.HB_EditorLocRow")`。
5. **`HB_SnapRegistry.cpp`**：
   - 在 `FindBestCompatibleSocket` 中补充 `if (bCheckOccupancy && IsSocketLocked(CandidateHandle)) continue;` 锁状态校验。
   - 在 `QueryFreeSockets` 中新增包围球半径粗筛：`if (bUseRadius && ProviderDistSq > CombinedRadius * CombinedRadius) continue;`，并补充插槽锁定判定，显著提升全图蔓延与自然生成作物的检索性能。

---

## 3. 验证记录

### 3.1 编译器全量静态验证 (UBT Compilation)
- **编译命令**：
  ```powershell
  & "<UE5_EngineRoot>/Engine/Build/BatchFiles/Build.bat" CookerEditor Win64 Development -Project="<ProjectRoot>/Cooker.uproject" -WaitMutex -FromMsBuild
  ```
- **编译结果**：`Result: Succeeded`
- **产物状态**：
  - `UnrealEditor-HomelandBuilder.dll`
  - `UnrealEditor-HomelandBuilderInventoryBridge.dll`
  - `UnrealEditor-HomelandBuilderEditorInventoryBridge.dll`
  - `UnrealEditor-HomelandBuilderInteractionBridge.dll`
  - `UnrealEditor-HomelandBuilderMVVM.dll`
  全部编译并链接成功，0 错误，0 警告。

### 3.2 自动化测试集全量执行 (Automation Tests)
- **执行命令**：
  ```powershell
  & "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "<ProjectRoot>/Cooker.uproject" -ExecCmds="Automation RunTests HomelandBuilder+HomelandBuilderFarming; Quit" -unattended -nopause -nullrhi -NoSplash -NoAssetRegistryCache -log -stdout -ABSLOG="<ProjectRoot>/Saved/Logs/test_run.log"
  ```
- **测试通过率**：
  - `Result={Success}` 数量：**147**
  - `Result={Fail}` 数量：**0**
  - 测试退出代码：`0` (`**** TEST COMPLETE. EXIT CODE: 0 ****`)
- **关键覆盖测试用例**：
  - `HomelandBuilder.Audit2.Pickup.ReplicationAndAuthorityDistance` (通过：覆盖网络复制、移动复制、500cm距离校验、背包空间不足拦截防吞物品、背包发放成功拾取销毁)
  - `HomelandBuilder.Audit2.Pickup.PartialPickupAndQuantityReduction` (通过：覆盖部分拾取数量减少、地面剩余物堆叠留存与最终完全拾取销毁)
  - `HomelandBuilderFarming.Soil.MultiSocketInteractionAndFertilizerRetention` (通过)
  - `HomelandBuilderFarming.Soil.RefreshSoilRegistrationRetainsWateringCanTag` (通过)
  - `HomelandBuilderFarming.Weather.AutoWaterOnlyAffectsOutdoorSoil` (通过)
  - `HomelandBuilderFarming.Prediction.SoilPredictionRollback` (通过)
  - `HomelandBuilderFarming.Prediction.SoilPredictionRollbackAfterHoverEnded` (通过)
  - `HomelandBuilderFarming.Network.PlantInteractionUsesStableObjectId` (通过)
  - `HomelandBuilderFarming.Harvest.RegrowDaysCalculatedFromRegressStage` (通过)
  - `HomelandBuilderFarming.Harvest.FruitTreeCycleAndSeasonalProduction` (通过)
  - `HomelandBuilderFarming.Harvest.SpreadingVineGrowthAndAdjacentFruitProduction` (通过)
  - `HomelandBuilderFarming.Calendar.AdvanceDayConsumesWaterAndDecaysFertilizer` (通过)
  - `HomelandBuilderFarming.Calendar.AdvanceDayDroughtRuleAndWither` (通过)
  - `HomelandBuilder.Audit.*` (全部 20+ 项级联吸附、移动更新与碰撞校验通过)

---

## 4. 修复前后代码与架构对比矩阵

| 审查缺陷项 | 修复前表现 | 修复后状态 | 关联文件 |
|---|---|---|---|
| **吸附句柄类型割裂** | `FHB_SnapSocketHandle` 定义在 `HB_SnapTypes.h`，导致 Layout/Replication 无法感知 | 下沉至 `HB_CoreTypes.h`，贯穿 PlacementRequest、LayoutRecord、FastArray Item 全流程 | `HB_CoreTypes.h`, `HB_SnapTypes.h`, `HB_LayoutTypes.h`, `HB_ReplicationTypes.h` |
| **客户端坐标模糊吸附** | 客户端渲染层基于 Actor 距离进行猜测性吸附，经常发生错位与抢槽 | Wire 协议直接下发 `AttachedSocketHandle`，客户端直连精准插槽 | `HB_ReplicationConv.cpp`, `HB_ActorLayoutRendererComponent.cpp` |
| **农作物成熟外挂漏洞** | 客户端可通过 `ServerUpdateTransform` 或变体 RPC 将幼苗变体改成成熟期直接收获 | `TryChangeVariant` 与 `TryApplyObjectVariantBits` 双重拦截任何对 PlantAssetDefinition 变体的手动修改 | `HB_BuildAuthorityService.cpp` |
| **掉落物刷道具与吞物品漏洞** | `AHB_PickupActor` 未开启网络复制且无距离与库存预检；部分放入导致地面物品保留同时背包增加物品（刷物品） | 开启网络复制与移动复制，Server RPC 严格限制 500cm；支持 `GrantItemCount` 原子与部分发放，严格计算堆叠递减 | `HB_PickupActor.cpp`, `HB_NormalInventoryAdapter.cpp`, `IHB_InventoryAdapter.h` |
| **预测移动版本号不同步** | `UMoveObjectBuildCommand` 预测应用未更新 Revision | 级联子物体及总布局 Revision 均严格自增，解决 Reconcile 抖动 | `HB_BuildCommands.cpp`, `HB_BuildModeSubsystem.cpp` |
| **跨日推进逻辑失真** | 推进 3 天直接视为 3 天全部浇水，且 1 天寿命肥料生效 3 天 | 严格逐日步进推导，第 1 天后土壤变干，肥料按日扣减，溢出天数滚入下次产果 | `HBF_FarmingSubsystem.cpp` |
| **地块虚影功能缺失** | `ShowPreview`/`HidePreview` 仅留空 TODO | 完整实现 `AHB_GhostPreviewActor` 创建、插槽变换同步、状态染色与生命周期清理 | `HBF_SoilInteractableComponent.cpp` |
| **HBT 施工脚手架错位** | 优先读取全局默认脚手架，导致模板专属施工外观被吞 | 调换优先级，优先使用模板资产自身的 `ConstructionStageActorClass` | `HBT_BuildAreaComponent.cpp` |
| **HBT 静态竣工建筑联机丢失** | 仅服务端 Spawn，若未勾选复制则强开复制且客户端丢失 | 判别 CDO 复制属性，未开启复制的建筑由各端本地生成与销毁 | `HBT_BuildAreaComponent.cpp` |
| **模板面板材料变化死锁** | ViewModel 仅监听金钱，不监听背包变动 | 补充 `BindOnInventoryChanged` 监听，材料变化即时刷新负担状态 | `HBT_TemplateCatalogViewModel.cpp` |
| **重复交互输入模式残留** | 视口关闭面板后未反初始化指针，导致输入计数累加 | 增加面板有效性校验，视口外面板强制销毁并重新建立 | `HBT_TemplateInteractableComponent.cpp` |
| **虚影材质逐帧同步加载** | 材质缺失时每帧执行 `LoadObject` 造成严重卡顿 | 增加尝试缓存，单次失败后停止重试；先查 `.Get()` 弱引用 | `HB_GhostPreviewActor.cpp` |
| **ViewModel 逐帧结构体拷贝** | `RefreshAll` 每帧值拷贝 `FBuildPlacementValidationResult` | 改用 `const &` 常量引用传递，消除垃圾回收与内存开销 | `HB_BuildModeViewModel.cpp` |
| **Slate 图标每帧阻塞加载** | Slate 绘制 Lambda 中直接调用 `LoadSynchronous()` | 优先读取 `.Get()`，避免每帧触发资产包索引检索 | `HBF_FarmingItemSection.cpp`, `HB_BuildingItemSection.cpp` |
| **肥料本地化无法匹配** | 本地化键与真实属性名 `BonusGrowthDaysPerDay` 等完全脱节 | 补齐真实键值对，Details 面板与双语翻译完美匹配 | `HB_EditorLoc.cpp` |
| **DT_HB_EditorLoc 内存访问越界** | 反射数据表 RowStruct 不兼容导致执行 `EmptyTable` 崩溃 | 严格校验 RowStruct 类型匹配，损坏资产跳过访问安全回退内置字典 | `HB_EditorLoc.cpp`, `DefaultEngine.ini` |
| **全局插槽检索性能** | `QueryFreeSockets` 全世界遍历所有基座 | 增加 Provider 级包围球快速剔除与锁定过滤 | `HB_SnapRegistry.cpp` |

---

## 5. 结论与交付确认

HomelandBuilder 插件全部子系统（HB 建造核心、HBF 农场系统、HBT 模板订单系统、各交互与背包桥接模块）的所有代码与架构缺陷已完成修复与加固。
代码设计完全符合 Unreal Engine 5.8 官方规范与多人联机服务端权威标准，经 UBT 编译（`Result: Succeeded`）与全量 147 项自动化测试验证（`147 passed, 0 failed, Exit Code: 0`），功能完整无回归。
