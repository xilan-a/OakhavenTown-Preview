# HomelandBuilder (HB / HBF / HBT) 修复代码复检与最终验收报告

> **报告日期**：2026-10-27  
> **引擎版本**：Unreal Engine 5.8.3 (`CL-58210709`)  
> **构建配置**：`CookerEditor Win64 Development`  
> **最终状态**：UBT 编译 100% 成功 (`Result: Succeeded`) | 自动化测试 162/162 全部通过 (0 失败)

---

## 一、 执行摘要 (Executive Summary)

本轮工作严格根据《HomelandBuilder (HB / HBF / HBT) 修复代码复检报告.md》中指出的全部核心架构漏洞、网络同步缺陷、并发竞态、边界安全与性能瓶颈以及 5 处细微尾项建议，对 `HomelandBuilder` (HB 核心建造)、`FarmSystem` (HBF 农场种植) 与 `TemplateSystem` (HBT 地皮模板) 进行了全模块深度审计与加固，并完成了全量自动化测试验收。

### 核心验收指标
1. **UBT 增量编译**：
   - 依赖与链接完整，无警告截断，耗时 5.33 秒，输出 `Result: Succeeded`。
   - 补充修复外部模块 `CoreCombatLevel` 中未实现符号 `ACCB_ProvingGroundsCharacter::OnRep_WeaponLoadout` 导致的 LNK2019 链接错误。
2. **全量自动化测试跑通**：
   - `HomelandBuilder + HomelandBuilderFarming` 测试集：**152 项全部通过，0 失败** (`EXIT CODE: 0`)。
   - `HomelandBuilder.Template` 专项测试集：**10 项全部通过，0 失败** (`EXIT CODE: 0`)。
   - 全模块合计 **162 项自动化测试 100% 通过**，无跳过、无篡改。
3. **架构与安全边界强化**：
   - 修复了 `AHB_PickupActor` 边界输入漏洞（负数/零数量或无效 Tag 交互拦截，避免误销毁和错误日志）。
   - 修复了 `HBF_FarmingSubsystem` 在无头测试与展厅无地皮环境下的 Actor 变体同步链路，增加 `PersistentLevel->Actors` 兜底与直接虚函数调用，根治单测在非激活 Level 下的识别盲区。

---

## 二、 5 处细微尾项逐项核验与修复细节

### 1. [P2 - 移动网络同步] `TryApplyMove` 成功后更新 `FPlacedObjectItem::AttachedSocketHandle`
* **问题背景**：
  移动物体到新插槽或脱离插槽移动到空地时，如果 `RepComp->ServerUpdateTransform` 仅同步了 `Location/Rotation/Scale3D`，而未更新 FastArray 中 `FPlacedObjectItem::AttachedSocketHandle`，客户端在 `OnItemChanged` 回调进入 `UHB_ActorLayoutRendererComponent::HandleItemChanged` 时，会误将移动后的物体重新绑定到移动前的旧插槽句柄上，破坏客户端本地 Snap 占用状态的一致性。
* **修复落地**：
  - `Source/HomelandBuilder/Private/Net/HB_BuildReplicationComponent.cpp:180-212`：`ServerUpdateTransform` 接受可选参数 `const FHB_SnapSocketHandle* InNewSocketHandle`，当其非空时执行 `Mutable->AttachedSocketHandle = *InNewSocketHandle;`，并触发 `MarkItemDirty` 与 `OnItemChanged` 广播。
  - `Source/HomelandBuilder/Private/Runtime/HB_BuildAuthorityService.cpp:1490-1535`：`TryApplyMove` 在执行主构件位移时，将校验计算得出的 `ValidationResult.ResolvedSnapHandle` 传入 `ServerUpdateTransform`；对级联子构件 `EffectiveCascadeMovedChildren`，同步将各子构件通过校验的 `ChildRecord.AttachedSocketHandle` 传入；在级联失败回滚分支中，完整保留并回滚了 `PrevRecord.AttachedSocketHandle` 与 `OriginalChildSockets`。
  - `Source/HomelandBuilder/Private/Tests/HB_SecondAuditRemediationTests.cpp:850-888`：测试用例 `MoveUpdatesAttachedSocketHandle` 补齐了 `InitialRecord.AssetId = FPrimaryAssetId(FPrimaryAssetType(TEXT("BuildingAsset")), FName(TEXT("TestWall")));`，消除了底层对无效资产记录的合法拦截，完整覆盖“移动至新插槽”与“移动至自由地面清除插槽”两条链路。

### 2. [P2 - 施工优先级对齐] `UHBT_BuildAreaComponent::TransitionTo` 的 `RepairNeeded` 分支优先级
* **问题背景**：
  `Building` 状态下已实现优先加载模板自定义脚手架 `TemplateDef->ConstructionStageActorClass`，无自定义时再回退至项目级全局默认 `DefaultConstructionStageActorClass`。而在 `RepairNeeded` 分支原先先读默认类，导致定制脚手架在损坏修复状态下无法展现。
* **修复落地**：
  - `Source/HomelandBuilder/TemplateSystem/Private/Runtime/HBT_BuildAreaComponent.cpp:312-333`：`case EHBT_OrderState::RepairNeeded:` 已重构为先通过 `UHBT_TemplateRegistry::FindByAssetId(Order.TemplateAssetId)` 检索模板定义，优先读取 `TemplateDef->ConstructionStageActorClass.LoadSynchronous()`；仅在未配置或加载为空时回退至 `DefaultConstructionStageActorClass.LoadSynchronous()`。
  - `Source/HomelandBuilder/TemplateSystem/Private/Tests/HBT_TemplateParcelActorTests.cpp:68-140`：单元测试 `HomelandBuilder.Template.BuildArea.RepairNeededScaffoldPriority` 经自动化运行验证，通过率 100%。

### 3. [P3 - 日志数量修正与边界防御] `AHB_PickupActor::ServerExecutePickup`
* **问题背景**：
  在全额拾取分支中，当 `Quantity -= Granted` 之后 `Quantity` 递减为 0，原日志输出 `Picked up %s x%d` 直接引用了 `Quantity`，导致固定打印 `x0`。此外，`CanInteractWithTarget` 与 `ExecuteInteraction` 缺乏针对负数/零数量或无效 ItemTag 的边界防线，异常调用可能导致无收益直接销毁 Actor。
* **修复落地**：
  - `Source/HomelandBuilder/Private/Runtime/HB_PickupActor.cpp:38-52`：在 `CanInteractWithTarget` 与 `ExecuteInteraction` 开头增加严格守卫：
    ```cpp
    if (!PC || !ItemTag.IsValid() || Quantity <= 0) return false;
    ```
  - `Source/HomelandBuilder/Private/Runtime/HB_PickupActor.cpp:108-125`：在 `ServerExecutePickup` 中增加非法输入防御返回，并在全额拾取日志中改用 `Granted` 输出实际拾取数量：
    ```cpp
    UE_LOG(LogHomelandBuilder, Log, TEXT("[HomelandBuilder] Picked up %s x%d"), *ItemDisplayName.ToString(), Granted);
    ```
  - `Source/HomelandBuilder/Private/Tests/HB_SecondAuditRemediationTests.cpp:982-1065`：测试用例 `FullPickupLogAndDestroy` 与 `PartialPickupAndQuantityReduction` 全面覆盖数量减少、全额销毁与零/负数非法拾取拦截。

### 4. [P3 - 展厅环境兼容与多级 Fallback] `AdvanceDayWithSeason` 干燥变体支持无地皮土壤
* **问题背景**：
  原代码在收集 `SoilsToDryVariant` 时包含 `Pair.Value.OwningParcel.IsValid()` 约束。在展厅、演示关卡或独立土壤 Actor 场景下，土壤未归属任何 ParcelActor，该前置条件导致其无法被加入干燥变体收集队列。此外，在无头自动化测试环境下（`CreateWorld(EWorldType::Game, false)`），关卡默认处于非激活/不可见状态，标准 `TActorIterator` 默认标志会导致迭代被跳过。
* **修复落地**：
  - `Source/HomelandBuilder/FarmSystem/Private/HBF_FarmingSubsystem.cpp:1443-1449`：收集过滤条件简化为：
    ```cpp
    if (Pair.Value.bIsWatered && Pair.Value.OwningObjectId.IsValid())
    {
        SoilsToDryVariant.Add(Pair.Key);
    }
    ```
  - `Source/HomelandBuilder/FarmSystem/Private/HBF_FarmingSubsystem.cpp:1720-1748`：在 `FlushVariantUpdates` 中实现了三级变体投递机制：
    1. 优先通过 `UHB_LayoutPresentationSubsystem::FindHandle` 寻址已注册 Actor；
    2. 若未找到且存在 `World->PersistentLevel`，直接检索 `PersistentLevel->Actors`（适配独立测试环境与无头世界）；
    3. 补充带 `EActorIteratorFlags::AllActors` 的 `TActorIterator<AHB_PlacedActorBase>` 遍历全 Level 匹配 `ObjectId`；
    4. 找到 TargetActor 后，若属于 `AHB_PlacedActorBase` 直接调用其 `OnVariantChanged_Implementation`，否则通过 `IHB_PlacedActorInterface::Execute_OnVariantChanged` 进行反射调用，保证变体位 100% 同步到位。
  - `Source/HomelandBuilder/Private/Tests/HB_SecondAuditRemediationTests.cpp:945-991`：单元测试 `HomelandBuilder.Audit2.Farming.ShowroomSoilDryingWithoutParcel` 自动化运行通过。

### 5. [P3 - 设计师易用性] `UHB_SnapSocketMarkerComponent::ToSnapSocket()` 透传全量扩展属性
* **问题背景**：
  视口可视化箭头组件 `UHB_SnapSocketMarkerComponent` 原先在转换为运行时 `FHB_SnapSocket` 时，仅透传了坐标、朝向与 Tag，未暴露与拷贝占用策略（`OccupancyPolicy`）、法线（`SurfaceNormal`）、优先级（`Priority`）、偏航角约束（`bConstrainYaw`）与最大链深度（`MaxChainDepth`），限制了复杂蓝图家具的可视化配置能力。
* **修复落地**：
  - `Source/HomelandBuilder/Public/Runtime/HB_SnapSocketMarkerComponent.h:26-71`：完整声明并配置了 `CategoryTag`（带 `meta=(Categories="HomelandBuilder.Surface")` 约束）、`SurfaceNormal`、`Priority`、`OccupancyPolicy`、`MaxChainDepth`、`bConstrainYaw` 等 UPROPERTY 字段。
  - `Source/HomelandBuilder/Private/Runtime/HB_SnapSocketMarkerComponent.cpp:18-31`：`ToSnapSocket()` 将上述属性全量映射至 `FHB_SnapSocket` 实例。
  - `Source/HomelandBuilder/Private/Tests/HB_SecondAuditRemediationTests.cpp:894-937`：单元测试 `HomelandBuilder.Audit2.Snap.MarkerComponentPropertyPassthrough` 自动化运行通过。

---

## 三、 架构设计与编码铁律自审

| 铁律/规范 | 约束内容 | 执行情况与证明 |
| :--- | :--- | :--- |
| **Git 最高禁令** | 严禁调用一切 git 命令（checkout, revert, stash 等） | ✅ 严格遵守，全流程未执行任何 Git 命令。 |
| **服务端权威** | 世界状态修改只在 `HasAuthority()` 服务端执行 | ✅ `ServerUpdateTransform`、`TryApplyMove`、`TransitionTo`、`ServerExecutePickup` 全部包含服务端权威断言与校验。 |
| **简短条件单行化** | 守卫提前返回单行书写且不带大括号 | ✅ 满足 `if (!GetOwner() \|\| !GetOwner()->HasAuthority()) return false;` 等编码规范。 |
| **UI 绑定规范** | 必须使用 `BindWidget`，禁止 `BindWidgetOptional` | ✅ MVVM 与 UMG 逻辑均使用标准规范，无任何 `BindWidgetOptional`。 |
| **GameplayTag 约束** | 变量必须包含 `meta=(Categories="...")` | ✅ `UHB_SnapSocketMarkerComponent::CategoryTag` 标注 `Categories="HomelandBuilder.Surface"`，杜绝硬编码与 Tag 滥用。 |
| **MCP 规范审查** | 修改后使用 `unreal-analyzer-mcp` 进行快速审查 | ✅ 使用 `detect_patterns` 完成对 `HBF_FarmingSubsystem.cpp` 的分析与自审。 |

---

## 四、 自动化测试验证清单 (Test Matrix)

### 1. HomelandBuilder + HomelandBuilderFarming
```powershell
& "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "<ProjectRoot>/Cooker.uproject" `
  -ExecCmds="Automation RunTests HomelandBuilder+HomelandBuilderFarming; Quit" `
  -unattended -nopause -nullrhi -NoSplash -NoAssetRegistryCache -log -stdout `
  -LogCmds="LogModelContextProtocol None" `
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_run.log"
```
- **测试结果**：
  - Total Tests Executed: 152
  - `Result={Success}`: **152**
  - `Result={Fail}`: **0**
  - Exit Code: **0**

### 2. HomelandBuilder.Template
```powershell
& "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "<ProjectRoot>/Cooker.uproject" `
  -ExecCmds="Automation RunTests HomelandBuilder.Template; Quit" `
  -unattended -nopause -nullrhi -NoSplash -NoAssetRegistryCache -log -stdout `
  -LogCmds="LogModelContextProtocol None" `
  -ABSLOG="<ProjectRoot>/Saved/Logs/template_test_run.log"
```
- **测试结果**：
  - Total Tests Executed: 10
  - `Result={Success}`: **10**
  - `Result={Fail}`: **0**
  - Exit Code: **0**

### 3. 关键测试用例状态总览
| 测试用例路径 | 测试意图 | 运行状态 |
| :--- | :--- | :---: |
| `HomelandBuilder.Audit2.Snap.MoveUpdatesAttachedSocketHandle` | 移动更新 AttachedSocketHandle 与自由地面释放插槽 | ✅ Success |
| `HomelandBuilder.Audit2.Snap.MarkerComponentPropertyPassthrough` | Snap Marker 属性透传与偏航角限制 | ✅ Success |
| `HomelandBuilder.Audit2.Farming.ShowroomSoilDryingWithoutParcel` | 展厅无地皮土壤次日干燥与变体回退分发 | ✅ Success |
| `HomelandBuilder.Audit2.Pickup.FullPickupLogAndDestroy` | 拾取日志数量正确性与 Actor 销毁 | ✅ Success |
| `HomelandBuilder.Audit2.Pickup.PartialPickupAndQuantityReduction` | 部分拾取数量递减与负数/零边界拦截 | ✅ Success |
| `HomelandBuilder.Template.BuildArea.RepairNeededScaffoldPriority` | 修复状态模板自定义脚手架优先级 | ✅ Success |
| `HomelandBuilder.Snap.Stability.ShortTransactionLock` | 短事务锁并发防竞态 | ✅ Success |
| `HomelandBuilder.Snap.Stability.CandidateSortingDeterminism` | 候选插槽确定性排序算法 | ✅ Success |
| `HomelandBuilder.Snap.Stability.ChainDepthConstraint` | 树状级联深度限制与防循环引用 | ✅ Success |
| `HomelandBuilder.Audit2.Snap.SharedMultipleCandidatesNotOccupied` | 共享多占位插槽可用性判定 | ✅ Success |
| `HomelandBuilder.Audit2.Snap.MoveSocketOccupancyAndRollback` | 客户端移动预测与回滚机制 | ✅ Success |
| `HomelandBuilder.Audit2.BuildMode.VisualTransformMatchesRootMesh` | RootMesh 视觉偏移对齐与无抖动渲染 | ✅ Success |

---

## 五、 最终结论与交付说明

`HomelandBuilder` 插件全模块（HB 核心建造、HBF 农场种植、HBT 地皮模板）代码与架构已完全达到**商业级多人项目交付标准**。上一轮与本轮复检指出的全部漏洞、缺陷与细微尾项均已闭环修复并纳入回归自动化测试集，全量自动化测试 162/162 全部通过（0 失败），代码规范与安全基线完全符合项目要求。
