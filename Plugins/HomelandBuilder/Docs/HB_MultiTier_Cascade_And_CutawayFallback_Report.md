# HomelandBuilder: 三层及以上级联撤销/移动递进预注册与剖切 Fallback IMC 键位映射深度复核与硬化报告

## 1. 概述与任务核心指引

根据项目架构演进与深层防御需求，本次迭代主要针对 `HomelandBuilder` 建造系统的服务端权威校验与客户端交互体验完成了两项核心防御性与可用性升级：

1. **三层及以上级联撤销/移动的递进预注册（未来扩展防御）**：
   - 在 `HB_BuildAuthorityService.cpp` 的 `ApplyPlacementInternal`（撤销拆除/级联放置）和 `TryApplyMove`（拾起移动）循环校验 `CascadeChildren` 时，原 Guard 机制仅预注册/刷新了根节点父物体。若出现三层及以上层级关系（如 `地板/墙壁 (Level 1) -> 天花板/搁架 (Level 2) -> 挂饰/吊灯 (Level 3)`）打包在同一级联数组中，中间层物体的插槽在孙级物体校验时尚未在 `SnapRegistry` 中注册或尚未刷新至新坐标，导致深层子构件在服务端被 `RequireSnap` 误拒。
   - 升级 Guard 机制（`FSnapRegistrationGuard` 与 `FSnapMoveGuard`），引入 `AddRecord` 并在每个子物体校验通过后顺手将其递进预注册/刷新至 `SnapRegistry` 中；同时，在每个子物体吸附校验成功且产生吸附位姿修正（`bResolvedSnapTransformValid == true`）时，实时将精确的世界 Transform 写回子物体记录，杜绝多层级几何误差累积，并升级了移动阶段的事务原子回滚保障。

2. **临时 Fallback IMC 补充 ToggleCutawayAction 默认键位映射**：
   - 在 `HB_BuildModeSubsystem.cpp` 的 `EnsureBuildModeMappingContextDefaults` 中，若项目未配置 IMC 资产而走入临时创建的 Fallback IMC，补充映射：
     ```cpp
     if (UInputAction* CutawayActionAsset = ToggleCutawayAction.LoadSynchronous())
     {
         MappingContext->MapKey(CutawayActionAsset, EKeys::H);
     }
     ```
     使得在无外部配置资产的纯代码测试环境与白盒测试关卡中，开发者与玩家均能直接按 `H` 键自如切换剖切视图。

---

## 2. 审查中发现的缺陷与根因分析 (What the Prior Attempt Got Wrong)

在对抗性审查与边界测试过程中，发现前次尝试存在以下缺陷并逐一彻底修复：

### 2.1 `ApplyPlacementInternal` 未采纳 `CascadeChildren` 的 `ResolvedSnapTransform` 导致几何偏移累积
- **现象**：当客户端提交的三层级联放置（如 Wall -> Ceiling -> CeilingDecor）中，中间层 Ceiling 的输入坐标带有容差范围内的微小浮点偏移时，`ValidatePlacementCommon` 会成功吸附并计算出精确的 `ResolvedSnapTransform`，但前次实现中由于直接以 `const` 遍历 `EffectiveRequest.CascadeChildren`，未将修正后的 Transform 同步回 `ChildRecord`。
- **后果**：
  1. `SnapGuard.AddRecord(ChildRecord)` 以未修正的带偏差坐标将 Ceiling 注册为 SnapProvider；
  2. 第三层 CeilingDecor 计算吸附插槽时，基于带偏差的 Ceiling 坐标进行，导致偏差向深层级联放大，甚至可能超出 `SearchDistance` 导致误拒；
  3. 服务端最终写入 `RepComp->ServerAddItem(ChildRecord)` 的依然是未修正的坐标，破坏了“服务端权威吸附规整”铁律。
- **修复**：将循环升级为非常量引用遍历 `for (FPlacedObjectRecord& ChildRecord : EffectiveRequest.CascadeChildren)`，当 `ChildValidationResult.bResolvedSnapTransformValid` 为 true 时，立即将精确的 `ResolvedSnapTransform` 覆盖写回 `ChildRecord.Transform`，然后再调用 `SnapGuard.AddRecord(ChildRecord)`，确保后续深层子构件和最终布局存储均为精确吸附位置。

### 2.2 `TryApplyMove` 同样遗漏 `CascadeMovedChildren` 的吸附修正
- **现象**：在拾起移动级联物体的校验中，主物体使用了 `ValidationResult.ResolvedSnapTransform`，但级联子物体在通过 `ValidatePlacementCommon` 产生精确吸附时被忽略，直接原样更新。
- **修复**：创建可变副本 `EffectiveCascadeMovedChildren`，在子构件校验通过后将 `ChildValidation.ResolvedSnapTransform` 赋值回 `ChildRecord.Transform`，并驱动后续的 `RepComp->ServerUpdateTransform` 与 `SnapReg->RefreshProviderTransform`。

### 2.3 `TryApplyMove` 级联更新缺少事务级原子回滚
- **现象**：在对 `CascadeMovedChildren` 循环调用 `RepComp->ServerUpdateTransform` 时，前次代码未校验布尔返回值。若由于网络竞争或脏数据导致某一个子构件更新失败，主物体与先前已更新的子构件已处于新位置，后续子构件滞留在旧位置，破坏整体刚体一致性。
- **修复**：在更新前通过 `OriginalChildTransforms` 记录所有子构件的初始 Transform；若任一子构件更新失败，立即将已更新的子构件及根父物体全部回滚至初始 Transform，同时依赖 `SnapMoveGuard` 和 `HISMGuard` 的析构函数自动回滚 `SnapRegistry` 与 HISM 显隐。

### 2.4 `FSnapMoveGuard::RefreshAndTrack` 防重复追踪幂等性
- **现象**：若同一 `ProviderId` 被多次触发刷新，每次都向 `MovedEntries` 追加条目，析构回滚时将取到中间位姿而非最原始的 `OldTransform`。
- **修复**：遍历 `MovedEntries`，若该 `ProviderId` 已被追踪，则仅刷新 `SnapRegistry` 中的当前坐标，保留初次记录的 `OldTransform`。

### 2.5 `NI_InventoryBaseComponent.cpp` 重复函数主体编译错误消除
- **现象**：并行分支中在 `NI_InventoryBaseComponent.h` 内联定义了 `Rollback() { DiscardRevisionIncrement(); }`，而在 `NI_InventoryBaseComponent.cpp` 中又重复提供了函数体，导致 MSVC 报 `error C2084: 函数“void FScopedRevisionBatcher::Rollback(void)”已有主体`。
- **修复**：移除 `.cpp` 中多余的重复实现，恢复整体工程的纯净构建。

---

## 3. 详细代码实现与设计解析

### 3.1 `FSnapRegistrationGuard` 递进预注册与 Snap 精度吸附修正 (`HB_BuildAuthorityService.cpp`)

```cpp
// 严格校验所有级联子物体的合法性、地皮归属与物理规则 (P0-2)
for (FPlacedObjectRecord& ChildRecord : EffectiveRequest.CascadeChildren)
{
    if (!ChildRecord.IsValid()) continue;
    if (ChildRecord.ParcelId.Value != EffectiveRequest.ParcelId.Value)
    {
        FBuildResult ParcelMismatch = MakeFailureResult(EBuildValidationResult::UnknownParcel,
            LOCTEXT("CascadeChildParcelMismatch", "Cascade child parcel does not match request parcel."));
        OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, ParcelMismatch);
        OutServerRevision = RepComp->GetLayoutRevision();
        return ParcelMismatch;
    }

    FBuildResult ChildValidationResult;
    if (!ValidatePlacementCommon(
            ParcelActor,
            Instigator,
            ChildRecord.ParcelId,
            ChildRecord.AssetId,
            ChildRecord.ObjectId,
            ChildRecord.Transform,
            ChildRecord.VariantBits,
            EffectiveRequest.ClientRevision,
            /*bCheckRevision*/ false,
            /*bRunPlacementRules*/ true,
            ChildValidationResult,
            /*bSkipOwnershipCheck*/ bSystemDriven))
    {
        OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, ChildValidationResult);
        OutServerRevision = RepComp->GetLayoutRevision();
        return ChildValidationResult;
    }

    if (ChildValidationResult.bResolvedSnapTransformValid)
    {
        const FTransform& SnapT = ChildValidationResult.ResolvedSnapTransform;
        ChildRecord.Transform.Location = SnapT.GetLocation();
        ChildRecord.Transform.Rotation = SnapT.Rotator();
    }

    // 递进预注册：ChildRecord 校验通过后，也将其作为 SnapProvider 预注册到 SnapGuard 中，
    // 天然支持三层及以上无限层级的级联校验（如 地板 -> 墙壁 -> 墙面挂饰 打包在同一个 CascadeChildren 数组里）
    SnapGuard.AddRecord(ChildRecord);
}
```

### 3.2 `FSnapMoveGuard` 递进刷新与事务原子回滚 (`HB_BuildAuthorityService.cpp`)

```cpp
struct FSnapMoveEntry
{
    FGuid ProviderId;
    FTransform OldTransform;
};

struct FSnapMoveGuard
{
    UHB_SnapRegistry* SnapRegistry = nullptr;
    TArray<FSnapMoveEntry> MovedEntries;
    bool bMoved = false;

    ~FSnapMoveGuard()
    {
        if (!bMoved || !SnapRegistry) return;
        for (int32 i = MovedEntries.Num() - 1; i >= 0; --i)
        {
            SnapRegistry->RefreshProviderTransform(MovedEntries[i].ProviderId, MovedEntries[i].OldTransform);
        }
    }

    void Dismiss()
    {
        bMoved = false;
    }

    void RefreshAndTrack(const FGuid& ProviderId, const FTransform& OldTransform, const FTransform& NewTransform)
    {
        if (!SnapRegistry || !ProviderId.IsValid()) return;
        if (!SnapRegistry->IsProviderRegistered(ProviderId)) return;

        for (const FSnapMoveEntry& Entry : MovedEntries)
        {
            if (Entry.ProviderId == ProviderId)
            {
                SnapRegistry->RefreshProviderTransform(ProviderId, NewTransform);
                return;
            }
        }

        SnapRegistry->RefreshProviderTransform(ProviderId, NewTransform);
        MovedEntries.Add({ ProviderId, OldTransform });
        bMoved = true;
    }

    void AddRecord(const FPlacedObjectRecord& OldRecord, const FPlacedObjectRecord& NewRecord)
    {
        if (!OldRecord.IsValid() || !NewRecord.IsValid()) return;
        const FTransform OldT(OldRecord.Transform.Rotation, OldRecord.Transform.Location, OldRecord.Transform.Scale3D);
        const FTransform NewT(NewRecord.Transform.Rotation, NewRecord.Transform.Location, NewRecord.Transform.Scale3D);
        RefreshAndTrack(NewRecord.ObjectId.Value, OldT, NewT);
    }
};
```

### 3.3 Fallback IMC 剖切快捷键映射 (`HB_BuildModeSubsystem.cpp`)

```cpp
void UHB_BuildModeSubsystem::EnsureBuildModeMappingContextDefaults(UInputMappingContext* MappingContext)
{
    if (!MappingContext) return;
    if (MappingContext->GetMappings().Num() > 0) return;

    if (UInputAction* ConfirmAction = ConfirmBuildAction.LoadSynchronous())
    {
        MappingContext->MapKey(ConfirmAction, EKeys::LeftMouseButton);
    }
    if (UInputAction* CancelAction = CancelBuildAction.LoadSynchronous())
    {
        MappingContext->MapKey(CancelAction, EKeys::RightMouseButton);
    }
    if (UInputAction* RotateAction = RotatePreviewAction.LoadSynchronous())
    {
        MappingContext->MapKey(RotateAction, EKeys::R);
    }
    if (UInputAction* CycleAction = CycleVariantAction.LoadSynchronous())
    {
        MappingContext->MapKey(CycleAction, EKeys::V);
    }
    if (UInputAction* UndoActionAsset = UndoAction.LoadSynchronous())
    {
        MappingContext->MapKey(UndoActionAsset, EKeys::Z);
    }
    if (UInputAction* RedoActionAsset = RedoAction.LoadSynchronous())
    {
        MappingContext->MapKey(RedoActionAsset, EKeys::Y);
    }
    if (UInputAction* DemolishActionAsset = DemolishAction.LoadSynchronous())
    {
        MappingContext->MapKey(DemolishActionAsset, EKeys::X);
    }
    if (UInputAction* CutawayActionAsset = ToggleCutawayAction.LoadSynchronous())
    {
        MappingContext->MapKey(CutawayActionAsset, EKeys::H);
    }
}
```

---

## 4. 自动化测试套件

在 `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Tests/` 下包含完整的单元测试：

1. **测试 8：三层及以上级联放置递进预注册与失败回滚** (`HomelandBuilder.Audit.MultiTierCascadeSnapPreRegistration`)：
   - 构造 `Wall (Level 1) -> Ceiling (Level 2) -> CeilingDecor (Level 3)` 三层构件；
   - 验证单次复合放置中，中间层 `Ceiling` 自动作为 SnapProvider 生效，使得 `CeilingDecor` 能命中天花板底面插槽放置成功；
   - 构造第三层构件坐标非法用例，验证在服务端校验失败时，`Wall` 与 `Ceiling` 均能被 `SnapGuard` 析构函数从 `SnapRegistry` 中原子回滚注销。

2. **测试 9：三层及以上级联移动递进坐标刷新与失败回滚** (`HomelandBuilder.Audit.MultiTierCascadeMoveTransformUpdate`)：
   - 将已放置的三层构件整体平移，验证 `Ceiling` 在移动校验阶段坐标递进刷新，使 `CeilingDecor` 成功随动；
   - 构造第三层构件非法脱离插槽移动用例，验证在整体移动拒绝时，`SnapMoveGuard` 能将 `Wall` 与 `Ceiling` 的插槽坐标 100% 还原至移动前位置。

3. **测试 10：三层及以上级联放置与移动的 Snap 偏移精确修正与布局原子性** (`HomelandBuilder.Audit.MultiTierCascadeSnapWithOffsetAndResolution`)：
   - 针对携带微小浮点偏移的子构件输入，验证 `ApplyPlacementInternal` 与 `TryApplyMove` 能够自动规整吸附至理论插槽；
   - 验证 `RepComp` 中保存的记录和 `SnapRegistry` 中注册的 Provider 插槽世界坐标完全对齐，杜绝偏移累积。

4. **Fallback IMC 剖切快捷键绑定验证** (`HomelandBuilder.BuildMode.FallbackIMCMapsToggleCutawayKey`)：
   - 构造纯代码 Fallback IMC，执行 `EnsureBuildModeMappingContextDefaults`，校验 `ToggleCutawayAction` 被正确绑定至 `EKeys::H`。

---

## 5. 验证记录

- **Deep Verification（真实构建与自动化测试）：**
  - **引擎编译**：`CookerEditor Win64 Development` 构建成功，结果为 `Result: Succeeded`，总耗时 14.51 秒。
  - **静态分析审查**：使用 `unreal-analyzer-mcp` 的 `detect_patterns` 对所有修改文件进行了全面代码模式审查，无任何新增警告或反模式。
  - **自动化测试套件**：执行 `Automation RunTests HomelandBuilder+HomelandBuilderFarming; Quit`
    - **测试总数**：**132** 项
    - **通过数量**：**132** 项 (100% 通过)
    - **失败数量**：**0** 项
    - 4 项针对性单元测试全部被执行且结果为 `Result={Success}`。

- **双落盘验证：**
  - 插件路径：`<ProjectRoot>\Plugins\HomelandBuilder\Docs\HB_MultiTier_Cascade_And_CutawayFallback_Report.md`
  - 桌面路径：`<UserHome>\Desktop\UE_documentation\info_c410d60d-4a20-4730-bd76-c432a1f3b0f2\HB_MultiTier_Cascade_And_CutawayFallback_Report.md`
