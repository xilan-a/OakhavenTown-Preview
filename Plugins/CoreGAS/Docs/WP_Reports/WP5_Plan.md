# WP5 实施计划：高并发调度深化、模拟 LOD、客户端外推与 StateTree 动态晋升

> **版本**：v1.0  
> **制定日期**：2026-10-03  
> **任务范围**：WP5.1（事件驱动最小堆调度）、WP5.2（惰性求值）、WP5.3（模拟 LOD 与降频）、WP5.4（Sim↔Full 动态晋升与 StateTree 切换）、WP5.6（客户端外推）  
> **已排除项**：WP5.5（等待 WP0.5 压测基线后再实验）、WP5.7（已确认取消）  
> **架构边界铁律**：AM 模块为纯数值与调度核心，CM 模块负责角色装配与 StateTree 行为层，严守 `AM ↛ CM`。

---

## 一、 系统总体架构与协同流

WP5 的五大特性不是孤立的零散功能，而是一个高度协同的高性能 NPC 计算闭环：

```
┌─────────────────────────────────────────────────────────────────────────────┐
│                             AM 模块（底层数值与调度）                         │
├─────────────────────────────────────────────────────────────────────────────┤
│  [WP5.2 惰性求值]                [WP5.1 事件驱动调度]       [WP5.3 模拟 LOD] │
│  FSGAS_StatAnchor               USGAS_SimulationSubsystem  按玩家视距划分分级:│
│  (AnchorVal, SimTime, Rate)     Min-Heap 最小堆队列        • LOD0 (<20m):   │
│  公式: V(t) = V0 + R * (t - t0)   堆顶: 最早跨阈值时刻 Tnext   高精更新/动画驱动 │
│  被动查询时 O(1) 瞬时推算       无事件帧: O(1) 零遍历      • LOD1 (20-60m): │
│                                 事件到达: 按需触发唤醒       降频时间切片     │
│                                                           • LOD2 (>60m):   │
│                                                             转纯惰性求值+堆唤醒│
│  ------------------------------------------------------------------------   │
│  [WP5.6 客户端外推]                                                         │
│  FSGAS_ReplicatedStatExtrapolation (AnchorVal, RatePerSec, ServerTimestamp) │
│  服务端仅在 Rate 突变/外部冲击/跨阈值时同步一次，客户端本地帧插值，持续带宽趋近 0    │
└─────────────────────────────────────────────────────────────────────────────┘
                                       ▲
                                       │ 统一接口: ICGAS_AttributeSource
                                       ▼
┌─────────────────────────────────────────────────────────────────────────────┐
│                            CM 模块（角色装配与行为层）                        │
├─────────────────────────────────────────────────────────────────────────────┤
│  [WP5.4 Sim ↔ Full 动态晋升与降级]                                          │
│  • FCGAS_CharacterInitializer:                                              │
│    - PromoteSimToFull: 动态分配/挂载 ASC, 装配 AttributeSets, 迁移数值与Tags │
│    - DemoteFullToSim: 读取 ASC BaseValue 回写 NPCComponent, 销毁 ASC 释放内存│
│  • StateTree 深度整合:                                                      │
│    - FStateTreeTask_CGAS_PromoteDemote 状态机任务节点                        │
│    - 状态机条件判断 (进入战斗/警戒/交互) 触发 Transition 进行平滑状态与管线切换 │
└─────────────────────────────────────────────────────────────────────────────┘
```

---

## 二、 逐项详细设计方案

### 1. WP5.2: 惰性求值 (Lazy Evaluation)
- **数据结构**：
  - 定义 `FSGAS_StatAnchor`：
    ```cpp
    struct FSGAS_StatAnchor
    {
        float AnchorValue = 0.0f;
        float AnchorSimTime = 0.0f;
        float CurrentRatePerMinute = 0.0f;
        float MinValue = 0.0f;
        float MaxValue = 100.0f;
    };
    ```
- **核心算法**：
  - `Evaluate(CurrentSimTime)`：根据公式 $V(t) = \text{Clamp}(V_0 + R \times \frac{t - t_0}{60.0}, \text{Min}, \text{Max})$ 计算当前瞬时值；
  - **更新锚点时机**：仅当外部调用 `ApplyImpulse`、规则改变了衰减率、或发生了阈值越界时更新。
- **与 `ICGAS_AttributeSource` 的对接**：
  - 当外部系统（UI/AI/StateTree）调用 `GetAttributeValue` 时，调用 `Evaluate(Subsystem->GetSimTime())` 瞬时返回，NPC 在无人交互时完全不耗 CPU。

### 2. WP5.1: 事件驱动最小堆调度 (Event-Driven Min-Heap Scheduling)
- **预测跨阈值时间点**：
  - 对于带有 `FSGAS_ThresholdRule` 的 Stat，遍历其关注的所有阈值点 $Th$；
  - 若 $R < 0$ 且 $V_0 > Th$，则计算越界耗时：$\Delta t = \frac{V_0 - Th}{|R|} \times 60.0$；
  - 计算各规则中的最小时间点：$T_{next} = T_0 + \Delta t_{min}$。
- **最小堆设计**：
  - `TArray<FSGAS_ScheduledEvent>` 配合 `Algo::Heapify` / `Algo::PushHeap` / `Algo::PopHeap`；
  - 记录 `(TWeakObjectPtr<USGAS_NPCComponent> Component, float WakeSimTime, int32 StatIndex)`；
- **子系统主循环逻辑**：
  - 若 `CurrentSimTime < Heap[0].WakeSimTime`，本帧直接跳过；
  - 若已超时，弹出堆顶实体，将其推进至当前时间，结算迟滞判定，广播 `OnSimTagChanged`，重新计算该实体的下一个 $T_{next}$ 并重新推入堆。

### 3. WP5.3: 模拟 LOD 与视距降频 (Simulation LOD & Distance Throttling)
- **LOD 划分准则**：
  - 维护由近及远的 3 级距离配置（可在 Subsystem 配置，默认 2000cm / 6000cm）：
    - **LOD 0 (近身 < 20m)**：高精分桶更新，处理微小状态变化；
    - **LOD 1 (中距 20m ~ 60m)**：大幅降频（如每 5 秒分桶一次）；
    - **LOD 2 (远距 > 60m / 视锥外)**：完全休眠周期性分桶，完全转交 **WP5.1 堆唤醒 + WP5.2 惰性求值**，CPU 开销接近 0。
- **基于 LocalPlayer 的动态分级计算**：
  - 每隔指定间隔（如 1 秒）对世界中的 NPC 按照与最近 PlayerController 的平方距离分配 LOD 层级。

### 4. WP5.6: 客户端外推 (Client-Side Extrapolation)
- **复制结构体**：
  - 定义 `FSGAS_ReplicatedStatExtrapolation`：
    ```cpp
    USTRUCT()
    struct FSGAS_ReplicatedStatExtrapolation
    {
        GENERATED_BODY()
        UPROPERTY()
        FSGAS_StatId StatId;
        UPROPERTY()
        float AnchorValue = 0.0f;
        UPROPERTY()
        float RatePerMinute = 0.0f;
        UPROPERTY()
        float ServerSimTime = 0.0f;
    };
    ```
- **服务端同步机制**：
  - 属性标记 `UPROPERTY(ReplicatedUsing=OnRep_ExtrapolatedStats)`；
  - 仅在数值受到外部剧烈冲击（Impulse）、速率发生阶跃变化或触及上限/下限时，服务端才复制新的锚点；
- **客户端外推读取**：
  - 客户端通过 `ICGAS_AttributeSource` 读取时，根据当前客户端接收的本地时钟差平滑外推，实现 0 网络同步高帧率平滑渲染。

### 5. WP5.4: Sim ↔ Full 动态晋升与 StateTree 深度整合
- **晋升管线 (`FCGAS_CharacterInitializer::PromoteSimToFull`)**：
  1. 获取或动态创建目标 Actor 上的 `UCGAS_AbilitySystemComponent`；
  2. 根据指定的 `UCGAS_FullProfile`，调用 `InitAbilityActorInfo` 并动态挂载对应的 AttributeSets（Vital/Resource/Combat）；
  3. 将 `USGAS_NPCComponent` 中的 Stat 当前值按定义映射转换为 AttributeSet 的 BaseValue；
  4. 将 64 位 TagMask 转换为 ASC 的 `FGameplayTagContainer` 并赋予；
  5. 挂起 `USGAS_NPCComponent` 的主动模拟。
- **降级管线 (`FCGAS_CharacterInitializer::DemoteFullToSim`)**：
  1. 从 ASC AttributeSet 中提取最新 BaseValue，回写至 `USGAS_NPCComponent`；
  2. 提取 ASC 中的状态 Tag，反查映射并重设 64 位 TagMask；
  3. 卸载/休眠 ASC 与 AttributeSets，释放重量级内存；
  4. 恢复 `USGAS_NPCComponent` 的轻量模拟。
- **StateTree 任务与节点支持**：
  - 编写 `FStateTreeTask_CGAS_PromoteDemote`（或 BlueprintNativeEvent 支撑），使策划可在 StateTree 的状态进入（EnterState）与退出（ExitState）时，通过 Transition 一键触发模式晋升与降级。

---

## 三、 分步实施流程路线

1. **Step 1: AM 核心增强（WP5.2 + WP5.1 + WP5.3 + WP5.6）**
   - 在 `SGAS_NPCComponent` 中实现 `FSGAS_StatAnchor` 与惰性求值；
   - 在 `SGAS_SimulationSubsystem` 中搭建最小堆事件队列与视距 LOD 分桶；
   - 在 `SGAS_NPCComponent` 中实现外推数据复制与客户端推导；
2. **Step 2: CM 动态晋升管线（WP5.4）**
   - 在 `FCGAS_CharacterInitializer` 补充 `PromoteSimToFull` 与 `DemoteFullToSim`；
   - 提供 StateTree 状态切换辅助 Task 与 Blueprint 蓝图库函数；
3. **Step 3: 架构门禁与自动化测试**
   - 运行 `CheckDependencies.ps1` 确保 AM ↛ CM 零违规；
   - 编写 `WP5_Tests` 覆盖惰性求值、事件堆调度、视距 LOD、客户端外推以及动态晋升生命周期；
   - 确保全量测试 100% 通过。
4. **Step 4: 交付与文档归档**
   - 生成 `WP5.md` 并双向归档至桌面 Session 目录。
