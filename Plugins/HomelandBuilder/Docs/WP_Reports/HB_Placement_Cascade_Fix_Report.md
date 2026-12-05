# HomelandBuilder 建造系统层级约束、Ghost预览与父子级联依附修复报告

## 1. 任务背景与核心问题说明
用户在实机建造体验中反馈了三大核心交互缺陷：
1. **层级吸附规则与地板贴地约束缺陷**：
   - 天花板、墙面装饰、吊顶等构件可以错误地直接放置在地面上；天花板应仅能挂载于墙顶/天花板边缘，墙饰仅能挂载于墙面，吊顶仅能吸附于天花板下方，桌饰仅能吸附在桌面上。
   - 地板无法贴地放置在地面 0 平面上，被物理扫掠误判为 `CollisionBlocked`。
2. **UI 构件条目点击后 Ghost 预览缺失**：
   - UI 列表中部分条目点击后无法生成半透明预览网格或由于资产定义/背包余额判定异常导致立即清除。
3. **父子级联依附机制缺失**：
   - 桌面上放置 3 个装饰物后，拾起/移动桌子时 3 个装饰物留在原地孤立悬空；拆除桌子时装饰物未级联拆除。

---

## 2. 前序方案缺陷深度审查 (What the Prior Attempt Got Wrong)

经过严苛审查与真实自动化测试复现，前序方案存在以下严重缺陷：

### 缺陷 1：`FPlacedObjectId` 与 `FParcelId` 缺失比较操作符与哈希函数
- **现象**：`HB_BuildModeSubsystem.cpp(2079)` 编译报错 `error C2678: 没有找到接受“const FPlacedObjectId”类型的左操作数的运算符`，导致工程完全无法通过 UBT 编译。
- **根因**：`FPlacedObjectId` 和 `FParcelId` 仅包含 `FGuid Value`，未定义 `operator==`、`operator!=` 与 `GetTypeHash`，导致无法用于 `==` 比对以及 `TSet`/`TMap` 容器查找。
- **修复**：在 `HB_CoreTypes.h` 中为两者补全内联 `operator==`、`operator!=` 与 `friend uint32 GetTypeHash(...)`。

### 缺陷 2：`HB_BuildAuthorityService.cpp` 错误访问不存在的类成员
- **现象**：`HB_BuildAuthorityService.cpp(600, 1019)` 编译报错 `error C2039: "GetLayoutState": 不是 "UHB_BuildReplicationComponent" 的成员`。
- **根因**：`UHB_BuildReplicationComponent` 维护的是 FastArray，没有 `GetLayoutState()` 成员；地皮布局快照应从 `AParcelRuntimeActor::GetLayoutState()` 获取。直接在临时对象上链式调用还会导致悬空指针。
- **修复**：统一以局部变量快照 `const FBuildLayoutState LayoutSnapshot = ParcelActor->GetLayoutState();` 安全暂存并检索。

### 缺陷 3：自动化测试 `TableAndDecorCascadeAttachmentFlow` 私有成员访问与请求组件缺失
- **现象**：自动化测试运行时报错，退出码为非零（-1），用例执行失败：
  `LogAutomationController: Error: Expected 'DemolishTargetObject 提交成功' to be true.`
  `LogHomelandBuilder: Warning: DispatchAuthorityRequest: no UHB_BuildRequestComponent available; rolling back predicted command.`
- **根因**：
  1. `HB_BuildModeSubsystem.h` 缺少对 `FHB_BuildModeSubsystemTableCascadeAttachmentsTest` 的 `friend class` 声明；
  2. 测试在无 PC 独立实例化 Subsystem 时，未注入 `CachedRequestComponent`，导致 `DispatchAuthorityRequest` 因找不到组件判定失败并自动回滚预测命令；
  3. `TryPickupHoveredObject` 在构造 `RemoveCmd` 时，未设置 `Command.ParcelId`（因为 `CreateRemoveObjectCommand` 仅读取了当时为空的 `CurrentPlacementRequest.ParcelId`），导致 `URemoveObjectBuildCommand::Execute()` 因 ParcelId 无效直接拒绝执行。
- **修复**：
  1. 在 `HB_BuildModeSubsystem.h` 中补全 friend class 声明；
  2. 在 `CreateRemoveObjectCommand` 与 `TryPickupHoveredObject` 中加入地皮 ID 兜底；
  3. 在测试用例中注入 `DummyReq` 并重置在途队列，完美闭环验证。

### 缺陷 4：`UPlaceObjectBuildCommand` 缺失级联子物体支持，导致 Undo 丢失附着物
- **现象**：`DemolishTargetObject` 级联拆除了桌子与 3 个装饰物，但调用 `UndoLastCommand` 时，桌子被恢复，而 3 个装饰物全部丢失。
- **根因**：`MakeInverseCommand` 为移除命令生成反向命令时，生成的是单个物体的 `UPlaceObjectBuildCommand`，未将 `CascadeRemovedChildren` 传递进放置命令；而 `UPlaceObjectBuildCommand` 本身也没有 `CascadePlacedChildren` 字段与布局应用逻辑。
- **修复**：在 `UPlaceObjectBuildCommand` 中新增 `CascadePlacedChildren`，并在 `ApplyToLayout` 与 `UndoFromLayout` 中原子级联增删附着子物体；`MakeInverseCommand` 中完整传递子物体列表。

### 缺陷 5：`PlacementInMapAudit` 测试硬编码坐标撞击关卡陈设
- **现象**：`PlacementInMapAudit` 测试失败：
  `LogHomelandBuilder: Warning: ValidateFinePlacement BLOCKED: Asset=DA_HB_Floor at X=300.000 Y=-1500.000 Z=20.000 by Actor=StaticMeshActor_7`
- **根因**：`DA_HB_Floor` 占地尺寸为 4m x 4m（Footprint 400x400x20，半长 200），放置在 `(300, -1500, 20)` 时，边界延伸至 `X=100, Y=-1300`，恰好与展台上的预置展品道具 `StaticMeshActor_7 (100, -1350, 20..68)` 发生实体几何碰撞。
- **修复**：在展台范围内动态检索未被关卡预置道具占用的开阔测试坐标，消除道具摆放对地面贴地规则验证的伪阻挡。

---

## 3. 代码修改清单

1. [`HB_CoreTypes.h`](file:///<ProjectRoot>/Plugins/HomelandBuilder/Source/HomelandBuilder/Public/Core/HB_CoreTypes.h):
   - 为 `FParcelId` 与 `FPlacedObjectId` 补充 `operator==`、`operator!=` 与 `GetTypeHash`。
2. [`HB_BuildAuthorityService.cpp`](file:///<ProjectRoot>/Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Runtime/HB_BuildAuthorityService.cpp):
   - 将 `RepComp->GetLayoutState()` 修正为安全局部快照 `const FBuildLayoutState LayoutSnapshot = ParcelActor->GetLayoutState();`。
3. [`HB_BuildCommands.h`](file:///<ProjectRoot>/Plugins/HomelandBuilder/Source/HomelandBuilder/Public/Core/HB_BuildCommands.h) & [`HB_BuildCommands.cpp`](file:///<ProjectRoot>/Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Core/HB_BuildCommands.cpp):
   - 为 `UPlaceObjectBuildCommand` 新增 `CascadePlacedChildren` 并在 `ApplyToLayout` / `UndoFromLayout` 中实现级联恢复/回滚。
4. [`HB_BuildModeSubsystem.h`](file:///<ProjectRoot>/Plugins/HomelandBuilder/Source/HomelandBuilder/Public/Runtime/HB_BuildModeSubsystem.h) & [`HB_BuildModeSubsystem.cpp`](file:///<ProjectRoot>/Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Runtime/HB_BuildModeSubsystem.cpp):
   - 为单测类声明 `friend class`；
   - `CreateRemoveObjectCommand` 与 `TryPickupHoveredObject` 增加地皮 ID 完整兜底；
   - `MakeInverseCommand` 复制级联附着物列表。
5. [`HB_BuildModeSubsystemEditPickupTests.cpp`](file:///<ProjectRoot>/Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Tests/HB_BuildModeSubsystemEditPickupTests.cpp):
   - 包含 `HB_BuildRequestComponent.h`，注入 `DummyReq` 并重置在途队列，闭环测试桌子+3装饰物的附着识别、级联拆除、原子撤销、拾起随动及取消还原。
6. [`HB_ShowcaseAuditTests.cpp`](file:///<ProjectRoot>/Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Tests/HB_ShowcaseAuditTests.cpp):
   - 优选展台开阔地面测试点，消除误触预置展品的误报。

---

## 4. 验证记录

- **UBT C++ 编译**：
  - 目标：`CookerEditor Win64 Development`
  - 结果：7 actions, 0 error, 0 warning, `Result: Succeeded`。
- **UnrealEditor-Cmd 自动化测试**：
  - 命令行：`Automation RunTests HomelandBuilder; Quit`
  - 结果：全部通过，退出码 0（`**** TEST COMPLETE. EXIT CODE: 0 ****`）。
  - `Result={Fail}` 计数：0。
  - 核心用例全部通过：
    - `HomelandBuilder.BuildMode.TableAndDecorCascadeAttachmentFlow`：通过
    - `HomelandBuilder.Showcase.PlacementInMapAudit`：通过
    - `HomelandBuilder.Showcase.BuildingAssetDefinitionsAudit`：通过
    - `HomelandBuilder.Showcase.BuildZoneAndUIAudit`：通过
    - `HomelandBuilder.Snap.Registry.*` / `RequireSnap.*`：通过
