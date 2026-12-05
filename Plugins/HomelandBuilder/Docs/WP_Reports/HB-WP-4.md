# HomelandBuilder (HB) 工作包交付报告：HB-WP4（两阶段存档、流送恢复与异常修复）

> **工作包编号**：HB-WP4  
> **所属阶段**：阶段 4（存档、流送恢复与工具链）  
> **关联规范**：遵循《HB_HomelandBuilder_后续完善与执行草案.md》阶段 4 规划  
> **核心原则**：两阶段恢复（权威校验清洗 -> 表现层单向重建） + 坏数据容错报告 + 控制台调试工具链  

---

## 1. 改动范围与文件清单

1. **坏数据与损坏报告模型**：
   - `Public/Save/HB_SaveRecoveryTypes.h`：
     - 定义 `FHB_CorruptionReport`（记录 `ParcelId`、`TotalRecordsInspected`、`CorruptedRecordsSkipped`、`DuplicateObjectIdsRepaired`、`InvalidTransformsRepaired`、`UnresolvedAssetIdsDropped` 及详细诊断日志 `IssuesLog`）。

2. **两阶段存档恢复与数据清洗**：
   - `Public/Save/HB_SaveRecovery.h` & `Private/Save/HB_SaveRecovery.cpp`：
     - 实现 `FHB_SaveRecovery::SanitizeParcelSaveEntry`：
       - 第一阶段清洗：自动检测并修复 NaN/Inf 坐标、旋转和非正常缩放；剔除无效/空资产 ID；为重复或空的 `FPlacedObjectId` 重新分配唯一 GUID，消除对象冲突。
       - 隔离损坏：单条损坏记录不阻塞整块地皮的正常加载。
     - 实现 `FHB_SaveRecovery::RebuildPresentationForParcel`：
       - 第二阶段重建：在服务端权威数据（FastArray）加载并校验完毕后，经由表现协调层（`UHB_LayoutPresentationSubsystem`）一次性拉起客户端渲染表现。

3. **控制台调试工具链**：
   - `Private/HomelandBuilder.cpp`：
     - 注册 `hb.dump_layout`：输出当前世界所有已注册地皮的修订号、物体清单及 Transform 摘要。
     - 注册 `hb.dump_snap`：输出 SnapRegistry 内部注册的基座 Provider 数量及当前占用状态。
     - 注册 `hb.dump_orders`：输出模板地皮的活跃订单状态、工期进度、OrderId 及支付凭证。

4. **自动化测试**：
   - `Private/Tests/HB_SaveGameDisasterRecoveryTests.cpp`：
     - `HomelandBuilder.SaveGame.Recovery.SanitizeCorruptedRecords`：验证坏数据（NaN 坐标、空资产、重复 GUID、零缩放）被逐项清洗与修复，且有效数据完整保留。
     - `HomelandBuilder.SaveGame.Recovery.TwoStagePresentationRebuild`：验证权威快照导入后两阶段拉起表现协调层的全流程。

---

## 2. 状态恢复顺序保障

严格确保以下两阶段物理生命周期：
1. **权威恢复阶段（服务端）**：
   `ParcelDefinition -> BuildReplication (FastArray) -> SnapRegistry -> DomainState (Farm/Template)`
2. **表现重建阶段（客户端/表现层）**：
   由 `UHB_LayoutPresentationSubsystem` 监听到布局事件或显式调用 `RebuildPresentationForParcel` 后，根据最新权威记录生成对应 Actor 或 InstancedMesh，彻底避免“表现先于权威生成”、“重复生成”与“幽灵对象”问题。
