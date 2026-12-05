# HomelandBuilder (HB) 工作包交付报告：HB-WP2.2（规则扩展、ResultTag 与 LayoutDelta 差分撤销重做）

> **工作包编号**：HB-WP2.2  
> **所属阶段**：阶段 2（Snap 与建造体验深化）  
> **关联规范**：遵循《HB_HomelandBuilder_后续完善与执行草案.md》阶段 2 规划  
> **核心原则**：结构化可解释失败诊断 + 纯几何校验解耦 + 恒定 ObjectId 差分事务回滚  

---

## 1. 改动范围与文件清单

1. **核心规则与诊断数据定义**：
   - `Public/Core/HB_CoreTypes.h`：扩展 `FHB_RuleFailureDetails`（坡度、最小间距、地皮预算、缺失物品标签等诊断字段），并为 `FBuildResult` 增加带 `Categories="HomelandBuilder.Rule.Result"` 约束的 `ResultTag` 与 `FailureDetails`。
   - `Public/Data/HB_Tags.h` & `Private/Data/HB_Tags.cpp`：新增 `HB_Tags::RuleResult` 命名空间，声明并注册原生 GameplayTags：
     - `HomelandBuilder.Rule.Result.Success`
     - `HomelandBuilder.Rule.Result.SlopeExceeded`
     - `HomelandBuilder.Rule.Result.SpacingTooClose`
     - `HomelandBuilder.Rule.Result.HeightOutOfBounds`

2. **布局差分事务记录与撤销重做**：
   - `Public/Core/HB_LayoutTypes.h`：实现 `FHB_LayoutDelta`。
     - 支持 `ComputeDelta(Before, After, CommandId)` 纯计算前后布局变化（新增 AddedObjects、移除 RemovedObjects、修改前后 ModifiedPreviousObjects/ModifiedCurrentObjects）。
     - 支持 `ApplyUndo(OutState)` 与 `ApplyRedo(OutState)`。严格遵循 **ObjectId 恒定契约**，撤销时根据原 ObjectId 恢复对象，严禁通过“重新生成对象分配新 GUID”破坏 Snap 关联与领域状态绑定。

3. **规则扩展实现**：
   - `Public/Rules/HB_Rule_TerrainSlope.h` & `Private/Rules/HB_Rule_TerrainSlope.cpp`：
     - 实现 `UHB_Rule_TerrainSlope`，检测地面法线坡度 `MaxSlopeDegrees` 与相邻物体最小间距 `MinSpacingDistance`。
     - 提供纯几何评估入口 `EvaluateWithNormalAndNeighbors`，无缝支持离线无头单元测试与 Ghost/服务端共享。
     - 拒绝时精准输出对应的 `ResultTag` 与 `FHB_RuleFailureDetails`。

4. **自动化单元测试**：
   - `Private/Tests/HB_RulesAndDeltaUndoTests.cpp`：
     - `HomelandBuilder.Layout.Delta.UndoRedoPreservesObjectIdentity`：验证 Delta 计算及 Undo/Redo 过程中 ObjectId 与属性完全保持一致。
     - `HomelandBuilder.Rules.TerrainSlope.AngleThresholdAndDetails`：验证平地通过与陡坡拒绝（返回 SlopeExceeded 与参数化超限角度）。
     - `HomelandBuilder.Rules.TerrainSlope.MinimumSpacingAndConflictingObject`：验证过近物体间距拒绝（返回 SpacingTooClose、距离及冲突 ObjectId）。

---

## 2. 状态来源与网络契约

- **布局权威来源**：`FBuildLayoutState` 为单一权威布局状态，`FHB_LayoutDelta` 仅作为前后状态差分的变换操作，Undo/Redo 仅回放/撤销差分，不影响未变更对象的 ObjectRevision 与 GUID。
- **规则无状态性**：`UHB_Rule_TerrainSlope` 继承自 `UBuildPlacementRuleBase`，所有判定基于入参 `FBuildPlacementContext` 与 `FBuildPlacementRequest`，无私有可变状态，保证多客户端 Ghost 预览与服务端裁决完全一致。

---

## 3. 编译验证

HomelandBuilder 及其 Bridge 插件（HomelandBuilderMVVM, HomelandBuilderInteractionBridge, HomelandBuilderEditorInventoryBridge）全部编译并通过，无语法或类型错误。
