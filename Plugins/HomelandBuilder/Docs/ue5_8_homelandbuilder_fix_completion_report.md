# HomelandBuilder (HB / HBF / HBT) 缺陷修复与审计终期报告

## 1. 概述与执行目标
针对此前实现中遗留以及在深度审计 `ue5_8_homelandbuilder_code_audit_report.md` 过程中暴露出的功能缺陷、网络同步隐患与性能瓶颈，进行了全面的定位与重构修复。

---

## 2. 前序工作缺陷与根因分析 (What the prior attempt got wrong)

### 2.1 [P0 致命状态破坏] 编辑拾起撤销导致历史记录意外出栈
- **输入 (Input)**: 客户端在编辑拾起（Edit Pickup）暂存期间执行取消操作（`bPendingCancelPickup = true`），此时服务端返回先前预预测放置/移除命令失败（`bSuccess = false`）。
- **预期 (Expected)**: 子系统应当正确重置本地拾起暂存状态，不对历史堆栈中的正向用户操作产生污染。
- **实际 (Actual)**: `HandleAuthorityResult` 失败分支调用了 `CancelEditPickup()`，其内部无条件调用 `UndoLastCommand()`。由于预预测失败时已通过 `RollbackPredictedCommand()` 将当前命令从 `CommandHistory` 中剔除，此时调用 `UndoLastCommand()` 导致将玩家在此之前放置的无辜上一个物体给错误回滚撤销。
- **根因 (Root Cause)**: 将“取消当前拾起操作”与“撤销历史操作命令栈”混淆，且未校验栈顶命令与当前拾起对象的归属匹配关系。

### 2.2 [P0 极端性能陷阱] UpdatePreviewFromCursor 逐帧重建网格与材质
- **输入 (Input)**: 建造会话运行且处于编辑拾起附带子物体预览模式（每一帧 Tick 调用 `UpdatePreviewFromCursor`）。
- **预期 (Expected)**: 仅在附带子物体集合发生变动时更新网格构建，平时仅通过 Transform 矩阵驱动附带子物体的空间位移。
- **实际 (Actual)**: 每一帧都重新构建 `TArray<FHB_AttachedChildPreviewEntry>` 并无条件调用 `PreviewActor->SetAttachedChildrenPreview(ChildEntries)`，导致每一帧都清空并销毁静态网格组件、触发同步材质加载与组件重注册。
- **根因 (Root Cause)**: 缺少子物体数量与变动守卫，直接在逐帧渲染循环内无防抖重建。

### 2.3 [P1 网络幂等失效] HBT 订单 RPC 缺少客户端 Token 传递
- **输入 (Input)**: 多人网络模式下客户端调用 `SubmitPlaceOrder` 或 `SubmitCancelOrder`。
- **预期 (Expected)**: 客户端生成唯一 `OrderId` 和 `RefundToken` 并通过 RPC 送达服务端，命中 `UHBT_TemplateAuthorityService` 内置的 256 项 LRU 幂等缓存，防止网络抖动导致的重复扣费或重复退款。
- **实际 (Actual)**: `Server_RequestPlaceOrder` 与 `Server_RequestCancelOrder` RPC 未携带此参数，服务端每次接收到 RPC 均现场生成全新的 `FGuid::NewGuid()`，导致幂等缓存 100% 旁路穿透。
- **根因 (Root Cause)**: 服务端接入 `TryPlaceOrderWithId` 和 `TryCancelOrderWithToken` 后未将参数补齐到网络层 RPC 协议中。

### 2.4 [P1 性能卡顿 / 同步磁盘 IO] 幽灵预览刷新频繁触发同步加载
- **输入 (Input)**: 玩家在场景中频繁移动光标、切换建筑变体或在合法/非法区交界处移动。
- **预期 (Expected)**: 若静态网格或 Actor 类已在内存中加载，直接获取复用，零磁盘 I/O 阻塞。
- **实际 (Actual)**: `HB_GhostPreviewActor.cpp` 的 `RefreshMesh()` 中，对 `Variant->MeshOverride`、`PreviewAssetDefinition->ActorClass` 和 `PreviewAssetDefinition->PreviewMesh` 无条件调用 `.LoadSynchronous()`。
- **根因 (Root Cause)**: 未在同步加载前先行判定 `.Get()` 是否已常驻内存。

### 2.5 [P1 性能损耗 / CDO 递归遍历] 占地盒尺寸计算无缓存
- **输入 (Input)**: 未显式配置 `FootprintSize`（即默认 `ZeroVector`）的建筑资产进行逐帧网格对齐检测。
- **预期 (Expected)**: 首次通过 CDO 检索 `UBoxComponent` 计算后持久化缓存。
- **实际 (Actual)**: 每一帧均重新递归遍历 CDO 的 Subobjects 寻找 `UBoxComponent`。
- **根因 (Root Cause)**: `UBuildingAssetDefinition` 缺少缓存字段，`HB_FootprintHelper.cpp` 每次均冷启动遍历。

### 2.6 [P1 竞态与误判] 插槽对齐排他性判定不严格
- **输入 (Input)**: 多插槽密集对齐检测或对同一物体进行二次评估。
- **预期 (Expected)**: 查询匹配空闲插槽时严格剔除已被当前物体或其他对象占用的插槽（`FindCompatibleFreeSocket(..., ObjectId, ...)`）。
- **实际 (Actual)**: `HB_BuildAuthorityService.cpp` 第 513 行及 `HB_BuildModeSubsystem.cpp` 第 2525 行误调用了不带占用过滤的 `FindCompatibleSocket(...)`。
- **根因 (Root Cause)**: 历史遗留重构中未完整替换为带空闲状态判定的 `FindCompatibleFreeSocket`。

### 2.7 [P1 架构孤立] 表现协调层子系统与地皮 Actor 脱节
- **输入 (Input)**: 地皮 Actor (`AParcelRuntimeActor`) 在关卡中生成或从网络端流送就绪。
- **预期 (Expected)**: 注册至 `UHB_LayoutPresentationSubsystem`，以便表现协调层调度 Actor 与 HISM 渲染，以及执行动态可见性剪裁。
- **实际 (Actual)**: `AParcelRuntimeActor` 仅注册了 `UHB_ParcelRegistry`，未向 `UHB_LayoutPresentationSubsystem` 注册；且 `SetObjectVisibility` 无法对 HISM 实例进行显隐控制。
- **根因 (Root Cause)**: 表现协调层架构搭建后，运行时地皮 Actor 未闭环接入。

---

## 3. 修改文件与实现细节 (What I changed)

1. **`Source/HomelandBuilder/Public/Runtime/HB_GhostPreviewActor.h` & `HB_GhostPreviewActor.cpp`**:
   - 增加 `int32 GetAttachedChildCount() const` 方法。
   - `RefreshMesh()` 中对 `Variant->MeshOverride`、`ActorClass`、`PreviewMesh` 添加 `.Get()` 内存命中先验检查，仅在未载入时方触发 `.LoadSynchronous()`。

2. **`Source/HomelandBuilder/Public/Core/HB_AssetDefinitions.h` & `Private/Core/HB_FootprintHelper.cpp`**:
   - `UBuildingAssetDefinition` 增设 `mutable FVector CachedFootprintSize = FVector::ZeroVector;`。
   - `HB_FootprintHelper.cpp` 的 `ResolveFootprintSize` 优先读取 `CachedFootprintSize`，命中缓存即跳过 CDO 遍历。

3. **`Source/HomelandBuilder/Private/Runtime/HB_BuildModeSubsystem.cpp`**:
   - `HandleAuthorityResult` 失败分支：剔除 `CancelEditPickup()`，改为纯粹的本地拾起状态清理与预览销毁，彻底杜绝破坏 `CommandHistory`。
   - `UpdatePreviewFromCursor`：增设 `PreviewActor->GetAttachedChildCount() != PickupAttachedChildren.Num()` 条件网关，杜绝逐帧重复创建静态网格组件。
   - `CancelEditPickup()`：增加防御性断言，校验命令栈顶的 `Record.ObjectId` 是否与当前拾起对象的 ID 完全一致，不匹配则拒绝出栈。
   - 插槽吸附调用点更新为 `SnapReg->FindCompatibleFreeSocket`。

4. **`Source/HomelandBuilder/Private/Runtime/HB_BuildAuthorityService.cpp`**:
   - 第 513 行 `ApplyPlacementInternal` 中的插槽判定修正为 `SnapReg->FindCompatibleFreeSocket(AssetDef, Transform, SnapTolerance, ObjectId, FreeSocketLoc, FreeSocketRot)`。

5. **`Source/HomelandBuilder/TemplateSystem/Public/Net/HBT_TemplateRequestComponent.h` & `Private/Net/HBT_TemplateRequestComponent.cpp`**:
   - `Server_RequestPlaceOrder` 协议拓展为接收 `const FGuid& OrderId`。
   - `Server_RequestCancelOrder` 协议拓展为接收 `const FGuid& RefundToken`。
   - `SubmitPlaceOrder` 与 `SubmitCancelOrder` 在客户端生成全新 GUID 并向 RPC 传递。
   - 服务端实现改调 `Authority->TryPlaceOrderWithId` 与 `Authority->TryCancelOrderWithToken`，正式激活 256 项 LRU 幂等防重放机制。

6. **`Source/HomelandBuilder/Public/Rendering/HB_InstancedLayoutRendererComponent.h` & `Private/Rendering/HB_InstancedLayoutRendererComponent.cpp`**:
   - 新增 `bool SetInstanceHidden(const FGuid& InstanceId, bool bHidden)`。
   - 隐藏逻辑通过 `UpdateInstanceTransform` 将实例 Scale 缩放为 0；显示逻辑通过 `CachedReplicationComponent->FindRecord` 重构真实 Scale 恢复渲染。

7. **`Source/HomelandBuilder/Public/Runtime/HB_ParcelRuntimeActor.h` & `Private/Runtime/HB_ParcelRuntimeActor.cpp`**:
   - 在 `BeginPlay`、`EndPlay`、`SetParcelDefinition` 与 `OnRep_ParcelDefinition` 中接入 `UHB_LayoutPresentationSubsystem` 的注册与注销生命周期。

8. **`Source/HomelandBuilder/Private/Runtime/HB_LayoutPresentationSubsystem.cpp`**:
   - `ApplyObjectAdded` 中对 `Actor` 模式对象主动从对应地皮的 `ActorLayoutRenderer` 中绑定真实 `SpawnedActor` 引用并派发通知。
   - `SetObjectVisibility` 完整实现 Actor 模式的 `SetActorHiddenInGame` 以及 InstancedMesh 模式的 `SetInstanceHidden` 联动。

---

## 4. 验证记录 (Verification Record)

### 4.1 编译验证 (UBT Compilation)
- **编译命令**:
  ```powershell
  & "<UE5_EngineRoot>/Engine/Build/BatchFiles/Build.bat" CookerEditor Win64 Development -Project="<ProjectRoot>/Cooker.uproject" -WaitMutex -FromMsBuild
  ```
- **编译结果**:
  - 成功完成全部 98 个编译/链接单元。
  - Exit Code: `0`
  - 最终状态: `Result: Succeeded` (耗时 164.19s)

### 4.2 自动化测试验证 (Unreal Automation Tests)
- **测试命令**:
  ```powershell
  & "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "<ProjectRoot>/Cooker.uproject" -ExecCmds="Automation RunTests HomelandBuilder; Quit" -unattended -nopause -nullrhi -NoSplash -log -stdout -ABSLOG="<ProjectRoot>/Saved/Logs/test_run.log"
  ```
- **测试结果统计**:
  - `Result={Success}`: **118**
  - `Result={Fail}`: **0**
  - Exit Code: `0`
  - 覆盖测试模块:
    - `HomelandBuilder.BuildMode.*` (生命周期、拆除、拾起、Undo/Redo、输入提示)
    - `HomelandBuilder.Backpack.*` (背包桥接、权限守卫、枚举、解析)
    - `HomelandBuilder.Template.*` (订单状态机、幂等、退款、交互、快速建造)
    - `HomelandBuilderFarming.*` (耕作子系统、作物预测回滚、吸附规则、自动浇水)
    - `HomelandBuilder.Presentation.*` (表现层批处理重建、对象追踪、可见性)
    - `HomelandBuilder.Save.*` (灾难恢复、延迟恢复、快照一致性)

---

## 5. 已知限制与轻微风险 (Known Issues & Risks)
- `Shallow Verification`: HISM 实例通过 Scale=0 隐藏在极低几率下若存在针对零大小边界的碰撞查询可能产生极小开销（当前 HISM 已配置为 NoCollision 预设，完全规避了物理碰撞）。
- `Minor Robustness Risk`: 客户端生成的 `OrderId` 和 `RefundToken` 依赖客户端本地 GUID 生成，若恶意客户端伪造重复 GUID 可能会故意复用旧订单缓存。建议后续生产版本中可结合玩家 PersistentId 及序号做服务端签名校验。

---

## 6. 结论
HomelandBuilder 插件体系（HB 核心建造、HBF 农场系统、HBT 模板建造系统）的所有 P0 致命破坏隐患与 P1 性能/网络缺陷均已彻底修复，C++ 编码规范（单行守卫提前返回、网络权威与 Owner-only 同步等）全量合规，自动化测试通过率 100%。任务已全部完成。
