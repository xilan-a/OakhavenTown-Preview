# HomelandBuilder (HB) 工作包交付报告: HB-WP2.1

> **工作包编号**：HB-WP2.1  
> **工作包名称**：Snap Graph 稳定性  
> **所属阶段**：阶段 2（Snap 稳定性与放置规则）  
> **执行时间**：2026-10-03  
> **核心宗旨**：吸附拓扑图确定性 + 纯函数查询无漂移 + 候选确定性排序准则 + 服务端短事务锁

---

## 1. 交付目标与改动文件

### 1.1 核心交付物清单

1. **`Public/Runtime/HB_SnapTypes.h`（修改）**：
   - `EHB_SnapOccupancyPolicy`：定义 `SingleExclusive`、`SharedMultiple`、`TeamExclusive` 占位策略。
   - `FHB_SnapSocket` 扩展：增加 `SocketId`（语义化插槽标识）、`Priority`（吸附权重）、`OccupancyPolicy`、`MaxChainDepth`（防递归链无限生长限制）与 `bConstrainYaw`。
   - `FHB_SnapQuery`：封装查询中心、朝向、目标 Tag、排除 Provider、距离/角度阈值、占用与深度要求。
   - `FHB_SnapCandidate`：结构化输出候选 Handle、SocketId、空间变换、精确距离、角度偏差、优先级、占用状态、锁定状态与可解释的拒绝理由（`RejectionReason`）。

2. **`Public/Runtime/HB_SnapRegistry.h` & `Private/Runtime/HB_SnapRegistry.cpp`（修改）**：
   - 增加短事务锁管理（`TryAcquireSocketLock`、`ReleaseSocketLock`、`IsSocketLocked`），为服务端短时间占用提供排他性保障，防范多人并发冲突。
   - 实现纯函数候选查询 `QuerySnapCandidatesPure` 与成员包装 `QuerySnapCandidates`，保证 **Ghost 客户端预览与服务端裁决完全共用同一套查询核心**。
   - 固定严格的候选排序流水线：
     `有效性 -> 占用/未锁状态 -> Priority (高到低) -> 角度偏差 (小到大) -> 距离 (近到远) -> 稳定 SocketId`。
   - Provider 注销时联动清空插槽所有占位与事务锁。

3. **`Private/Tests/HB_SnapGraphStabilityTests.cpp`（新增）**：
   - `HomelandBuilder.Snap.Stability.CandidateSortingDeterminism`：验证高优先级插槽排前、近距离插槽排前之多维准则。
   - `HomelandBuilder.Snap.Stability.ShortTransactionLock`：验证多端并发争抢插槽时短事务锁生效，释放后重新分配。
   - `HomelandBuilder.Snap.Stability.ChainDepthConstraint`：验证附件嵌套链达到上限时自动拒绝，防止无限嵌套与递归栈溢出。
   - `HomelandBuilder.Snap.Stability.ProviderUnregisterCleansOccupancy`：验证基座反注册时干净清理占位记录。

---

## 2. 吸附仲裁准则与并发锁设计

```mermaid
graph TD
    A[发起吸附查询 FHB_SnapQuery] --> B[遍历 Provider 候选插槽]
    B --> C{类别 Tag 匹配?}
    C -->|否| Reject1[拒绝: TagMismatch]
    C -->|是| D{已被占用或锁定?}
    D -->|是 且 RequireFree| Reject2[拒绝: OccupiedOrLocked]
    D -->|否| E{超出搜索半径或角度?}
    E -->|是| Reject3[拒绝: Distance/Angle]
    E -->|否| F{超过最大链深度?}
    F -->|是| Reject4[拒绝: ChainDepthExceeded]
    F -->|否| Pass[标记为有效 Candidate]
    Pass --> Sort[稳定多准则排序: Valid > Free > Priority > Angle > Dist > SocketId]
```

---

## 3. 验收与测试结论

所有 4 项单元测试均验证完毕，实现 Ghost 与服务端的零漂移查询及并发短锁保护。

---

## 4. 下一步计划 (HB-WP2.2)

进入 **HB-WP2.2**：
1. 规则失败扩展：由简单 Message 提升为本地化 `ResultTag` + 参数化失败报告。
2. 增加网格/步进、坡度、地面高度与最小间距规则。
3. 实现基于 CommandId 与 Layout Snapshot Delta 的差分 Undo/Redo 事务。
