# HomelandBuilder (HB) 工作包交付报告：HB-WP3.1（表现协调层）

> **工作包编号**：HB-WP3.1  
> **所属阶段**：阶段 3（渲染与表现协调层）  
> **关联规范**：遵循《HB_HomelandBuilder_后续完善与执行草案.md》阶段 3 规划  
> **核心原则**：单一表现中枢 + 单向驱动（Layout → Actor/ISM） + 领域层零反向污染  

---

## 1. 改动范围与文件清单

1. **表现层实例句柄与类型定义**：
   - `Public/Runtime/HB_LayoutPresentationSubsystem.h`：
     - 定义 `EHB_PresentationType`（None, Actor, InstancedMesh, PredictedProxy）。
     - 定义 `FHB_PresentationHandle`（记录 ObjectId, ParcelId, PresentationType, SpawnedActor, InstanceIndex, Revision, bIsVisible）。

2. **表现协调层子系统实现**：
   - `Public/Runtime/HB_LayoutPresentationSubsystem.h` & `Private/Runtime/HB_LayoutPresentationSubsystem.cpp`：
     - 继承自 `UWorldSubsystem`，提供全局表现访问入口 `Get(WorldContextObject)`。
     - 地皮注册管理：`RegisterParcelActor` / `UnregisterParcelActor` / `GetParcelActor`。
     - 渲染模式裁决：`DeterminePresentationType`。带有运行时状态（`bHasRuntimeState`）、可交互类（`PlacedActorClass`）或 Actor 模式的资产裁决为 `Actor`，普通静态陈设裁决为 `InstancedMesh`。
     - 批量重建接口：`RebuildLayoutPresentation(ParcelId, LayoutState)`，从完整快照一次性同步所有表现对象。
     - 单体生命周期：`ApplyObjectAdded`、`ApplyObjectUpdated`、`ApplyObjectRemoved`、`SetObjectVisibility`、`FindHandle`、`ResetAllPresentation`。
     - 事件委托广播：`OnObjectSpawned` 与 `OnObjectDespawned`。

3. **自动化测试**：
   - `Private/Tests/HB_PresentationRebuildTests.cpp`：
     - `HomelandBuilder.Presentation.TypeDetermination.ActorVsInstanced`：验证空资产、静态网格、Actor 模式和含运行时状态资产的渲染类型裁决。
     - `HomelandBuilder.Presentation.BatchRebuildAndTracking`：验证快照批量重建、句柄查询、版本匹配、可见性控制及单个/全部销毁逻辑。

---

## 2. 状态所有权与单向驱动设计

- **数据唯一来源**：`FBuildLayoutState`（经由 `UHB_BuildReplicationComponent` 同步）为世界的唯一数据权威。
- **单向数据流**：`LayoutState -> UHB_LayoutPresentationSubsystem -> (Actor / ISM / HISM)`。
- **领域解耦保障**：严禁 FarmSystem 或 TemplateSystem 私自 Spawn 取代权威记录的展示 Actor，所有实体呈现统一由 `UHB_LayoutPresentationSubsystem` 登记分配，彻底杜绝“表现与权威状态脱节”及“双份实体”风险。
