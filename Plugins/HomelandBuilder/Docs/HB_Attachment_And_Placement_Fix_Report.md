# HomelandBuilder 建造系统吸附规则、预览可见性与父子依附联动修复报告

## 1. 概述与核心诉求
针对建造系统在展示与实际操作中暴露的三个核心缺陷，进行了深度的根因排查与闭环修复：
1. **吸附与放置规则（Snap & Placement Rules）**：
   - 天花板、墙饰、吊顶、桌饰等构件不能直接放置在地面，必须遵循各自吸附规则（天花板吸附在墙顶/天花板边缘，墙饰只能在墙面，吊顶只能在天花板下方，桌饰只能在桌面上）。
   - 地板构件必须可以贴地放置（此前由于地面碰撞体被误判为障碍物导致贴地放置失败）。
2. **UI 条目点击后预览缺失/不可见（Preview Mesh Visibility & Footprint）**：
   - 点击 UI 构件后 Ghost 预览正常生成并显示（包括尺寸缩放、地面对齐偏移与 CDO 网格匹配）。
3. **父子依附机制联动（Parent-Child Attachment Cascade）**：
   - 在桌子上放置 3 个装饰后，将桌子拿开（移动或拆除），3 个装饰必须随父物体联动（移动时预览随动并在放下时依次恢复；拆除时级联销毁并退还背包，绝不悬空停留在原处）。

---

## 2. 根因剖析（Root Cause Analysis）

### 2.1 地板贴地阻挡与吸附构件限制
- **地板被阻挡**：在 `ValidateFinePlacement` 中，粗测/精测射线与测试盒碰撞检测未区分“支撑地面”与“阻挡障碍”。对于薄板状地板构件（`BaseHalfZ <= 15cm`），当贴合地面放置时，测试盒底面与地面由于物理容差产生穿透交集，判定为 `CollisionBlocked`。
- **吸附规则控制**：天花板、墙饰、吊顶、桌饰等均配置了 `UHB_Rule_RequireSnap`，在 `ValidateAssetPlacementRules` 中若射线未击中提供对应 Socket 的宿主 Provider 时，会直接返回 `RuleRejected`，使得预览变红并禁止放置。

### 2.2 UI 条目点击后预览不可见
- **根因 1（背包状态拦截）**：`HB_NormalInventoryAdapter::CanAffordBuildingPlacement` 原实现中，当 `!Inv`（无建造背包，如纯展示关卡/沙盒模式）时强行返回 `false`。这导致 `UHB_BuildModeSubsystem::UpdatePreviewFromCursor` 首帧执行 `bCanAfford` 判定失败，立刻调用 `SetActiveAssetDefinition(nullptr)` 清空了激活资产并隐藏了 Ghost Preview。
- **根因 2（网格与变换未匹配 CDO）**：`AHB_GhostPreviewActor::RefreshMesh` 原来直接为所有资产挂载 100cm 立方体的默认网格，且锚点位于中心（导致半截埋入地下 50cm），未提取资产 `ActorClass` 蓝图 CDO 实际配置的静态网格、相对缩放和相对位移。

### 2.3 拆除与拾起时父子依附失效
- **根因（单在途命令互斥锁丢弃）**：`UHB_BuildModeSubsystem::SubmitCommand` 拥有硬性单在途命令守卫（`if (PendingCommands.Num() > 0) return false;`）。在原拆除逻辑中，试图在 `for` 循环中为每个依附子物体及父物体连续调用 `SubmitCommand`，导致第 1 个子命令发出后，后续所有拆除命令（包括父物体）均被静默拦截丢弃，状态彻底失步。移动拾起时同理，且 Ghost Preview 缺乏子物体的临时网格表现，放下时也无法保证原子恢复。

---

## 3. 核心修改与实现细节

### 3.1 自由放置放行与地面穿透剔除
1. **`HB_NormalInventoryAdapter.cpp`**：
   - 在 `CanAffordBuildingPlacement` 中判断 `if (!Inv) return true;`，在无建造背包上下文中放行自由建造，与 UI ViewModel 表现完全一致。
2. **`HB_PlacementValidation.cpp`**：
   - 针对 `ValidateFinePlacement`，引入向下支撑面探测射线 `HomelandBuilderGroundSupportTrace`，自动将支撑地板的地面 Actor（Terrain、展台 Podium、基础地面）加入 `QueryParams.AddIgnoredActor`。
   - 针对薄板地面构件（`BaseHalfZ <= 15.f`）增加测试盒底面 3cm 离地安全间隙（`GroundClearance`），避免贴地放置误触发物理碰撞阻挡。

### 3.2 Ghost 预览网格提取与子物体随动表现
1. **`HB_GhostPreviewActor.h` / `.cpp`**：
   - 深度重构 `RefreshMesh()`：优先从 `PreviewAssetDefinition->ActorClass` 的 CDO 深度检索默认 `UStaticMeshComponent`，直接复用其静态网格、`RelativeScale3D`、`RelativeLocation` 与 `RelativeRotation`；若无 CDO 网格则根据 `FootprintSize` 自动等比缩放基础形状并贴地偏移（下底面精准对齐 Z=0）。
   - 增加 `FHB_GhostChildPreviewEntry` 结构体及 `SetAttachedChildrenPreview` / `ClearAttachedChildrenPreview` 接口，在移动带有依附物的父物体时，动态生成子预览组件，并在合法/非法状态切换时同步着色半透明材质。

### 3.3 原子级联命令与排队调度队列
1. **`HB_BuildCommands.h` / `.cpp`**：
   - 在 `URemoveObjectBuildCommand` 中新增 `CascadeRemovedChildren` 数组。
   - `ApplyToLayout`：单次原子操作中级联移除父基座与所有依附子物体；
   - `UndoFromLayout`：单次原子操作中级联恢复父基座与所有依附子物体。
2. **`HB_BuildModeSubsystem.h` / `.cpp`**：
   - **拆除 (`DemolishTargetObject`)**：收集父物体所有附着子物体并打包至单个 `URemoveObjectBuildCommand` 的 `CascadeRemovedChildren` 中，只提交 1 条父级移除命令，服务端权威系统自动原子执行级联拆除。
   - **拾起移动 (`TryPickupHoveredObject`)**：同理打包单条移除命令；并在 `UpdatePreviewFromCursor` 中将缓存的 `PickupAttachedChildren` 转换为 `FHB_GhostChildPreviewEntry` 传递给 Ghost 预览，实现桌子携带 3 个盆栽实时随动预览。
   - **放下确认 (`HandleConfirmBuild`)**：放下父基座时将子物体生成 `UPlaceObjectBuildCommand` 存入 `DeferredChildPlaceCommands`。
   - **回执调度 (`HandleAuthorityResult`)**：父基座成功落位收到权威回执后，按序逐一出队提交子命令，严格遵守单在途命令锁。
   - **取消拾起 (`CancelEditPickup`)**：单次调用 `UndoLastCommand()`，原子撤销并还原父子所有构件，同时清理 Ghost 子预览组件。

---

## 4. 验证记录

### 4.1 UBT C++ 编译
- **编译结果**：通过（`Result: Succeeded`，28 个编译动作 0 错误 0 警告）。

### 4.2 自动化测试套件（Automation Tests）
- **测试结果**：共执行 117 个测试用例，**117 个全部通过（Fail count: 0）**。
- **重点覆盖用例**：
  1. `HomelandBuilder.Showcase.BuildingAssetDefinitionsAudit` — 构件资产定义合规性审计【通过】
  2. `HomelandBuilder.Showcase.PlacementInMapAudit` — 关卡放置与吸附规则审计【通过】
  3. `HomelandBuilder.Showcase.BuildZoneAndUIAudit` — 建造区域与 UI 交互审计【通过】
  4. `HomelandBuilder.Placement.Validation.MediumAllowsFreePlacementWhenNoSocketRequested` — 自由放置验证【通过】
  5. `HomelandBuilder.Snap.Registry.*` — 吸附注册表查询、占用与释放测试【全量通过】
  6. `HomelandBuilder.Snap.Rule.RequireSnap.*` — 吸附规则严格拦截与插槽匹配【全量通过】
  7. `HomelandBuilder.Layout.Delta.UndoRedoPreservesObjectIdentity` — 增量撤销重做对象一致性【通过】
  8. `HomelandBuilder.Presentation.BatchRebuildAndTracking` — 展示层批量重建与跟踪【通过】
  9. `HomelandBuilder.Preview.GhostFootprintUsesAssetFootprintSize` — 预览尺寸匹配资产占地测试【通过】

---

## 5. 结论
吸附规则判定、贴地放置检测、UI 点击后的 Ghost 预览生成与尺寸对齐、以及移动与拆除时的父子级联依附均已全链路修复并通过自动化测试闭环验证。
