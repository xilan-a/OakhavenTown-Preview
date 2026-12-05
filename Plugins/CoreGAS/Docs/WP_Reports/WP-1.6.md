# 工单交付报告：WP1.6 [AM] Sim 调度：时间切片与 SimTime

## 1. 概述
- **工单编号**：WP-1.6
- **模块归属**：属性模块（Attribute Module, AM - SimGAS 模拟子系统）
- **核心目标**：实现时间切片分桶调度（Time-Sliced Bucketing）、连续独立时钟（SimTime）、外部时钟源注入（ISGAS_TimeProvider）、暂停与时间膨胀倍速（TimeDilation）、迭代防重入延迟注销（PendingUnregisters）以及 CPU Profiler 性能追踪。
- **执行状态**：**100% 交付完成**，41/41 项测试全部通过（41 passed, 0 failed, Exit Code: 0），单向依赖 0 违规。

---

## 2. 核心架构与技术实现

### 2.1 外部时间提供者接口 (`ISGAS_TimeProvider`) 与通用实现
- **文件路径**：
  - `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Subsystems/SGAS_TimeProvider.h`
- **设计要点**：
  1. 采用 `UINTERFACE(BlueprintType)` / `ISGAS_TimeProvider`，暴露 `GetSimTimeSeconds`（`BlueprintNativeEvent`），允许外部系统（如昼夜系统、经营时段系统）注入时间基准；
  2. 提供内联开箱即用的轻量类 `USGAS_SimpleTimeProvider`，支持蓝图与测试随时动态调节当前模拟时间。

### 2.2 时间切片与负载均衡分桶调度 (`USGAS_SimulationSubsystem`)
- **文件路径**：
  - `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Subsystems/SGAS_SimulationSubsystem.h`
  - `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Subsystems/SGAS_SimulationSubsystem.cpp`
- **核心逻辑**：
  1. **负载均衡分桶**：默认划分 $K=10$ 个时间切片桶（`SlicedBuckets`）。注册组件时自动寻找当前有效数量最少的桶放入，使多 NPC 分布均匀；
  2. **高频切片驱动**：Ticker 调度周期为 `DefaultSimulationInterval / K`（即 1.0s / 10 = 0.1s），每次 Tick 只推进一个桶的 NPC，单帧开销降低为全量的 $1/K$；
  3. **SimTime 连续推进**：支持 `SetTimeDilation(float)`、`SetPaused(bool)` 以及外部时间源。当暂停时时钟保持静止，倍速时按倍率加速；
  4. **迭代防重入与延迟注销**：在切片或全量遍历时设置 `bIsIterating = true`。如果组件在属性变更事件回调中销毁或注销，自动暂存至 `PendingUnregisters`，在当前轮次安全清除，彻底杜绝迭代器失效崩溃；
  5. **性能剖析埋点**：嵌入 `TRACE_CPUPROFILER_EVENT_SCOPE(SGAS_TickSimulationSliced)` 与毫秒耗时统计（`LastFrameSimulationTimeMs`、`LastFrameProcessedCount`）。

### 2.3 NPC 组件时间对齐与时钟推进 (`USGAS_NPCComponent`)
- **文件路径**：
  - `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Components/SGAS_NPCComponent.h`
  - `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Components/SGAS_NPCComponent.cpp`
- **技术突破**：
  1. **合法时间起点保障**：`LastSimTime` 初始哨兵值设为 `-1.0`，在 `AdvanceSimulation` 和 `RegisterComponent` 中严格使用 `LastSimTime < 0.0` 进行初始化判定，确保系统时间起点 `0.0` 为合法有效时间戳；
  2. **中途注册历史隔离**：新 NPC 注册时自动同步 `LastSimTime = CurrentSimTime`，杜绝中途生成的 NPC 追赶历史时间跨度的衰减。

---

## 3. 自动化测试与验证

### 3.1 专项自动化测试集 (`SGAS_SimulationSubsystemTests.cpp`)
针对 WP1.6 新增 5 大全功能专项测试用例，覆盖率 100%：
1. `CoreGAS.SimGAS.Scheduling.TimeSlicing`：
   - 验证 50 个组件负载均衡注册至 10 个桶（每桶 5 个）；
   - 验证单次切片仅处理 5 个组件（1/10）；
   - 验证两轮切片（20 次切片，SimTime 前进 2.0s）后所有组件均完成周期衰减。
2. `CoreGAS.SimGAS.Scheduling.TimeDilationAndPause`：
   - 验证暂停模式下 SimTime 保持 0.0，组件属性无损冻结；
   - 验证 2.0x 膨胀模式下 10 秒真实时间推进 20 秒 SimTime，饥饿精准下降 20；
   - 验证 0.5x 减速模式下 10 秒真实时间推进 5 秒 SimTime，饥饿精准下降 5。
3. `CoreGAS.SimGAS.Scheduling.CustomTimeProvider`：
   - 注入 `USGAS_SimpleTimeProvider`，动态设置外部时间 100.0s 与 130.0s，验证子系统与组件自适应同步衰减 30 秒。
4. `CoreGAS.SimGAS.Scheduling.MidwayRegistration`：
   - 先行推进 50 秒后动态生成新组件，验证新组件时间戳对齐 50s 且饥饿为 100，后续 10 秒仅衰减 10 秒，未追赶历史时间。
5. `CoreGAS.SimGAS.Scheduling.SafeUnregisterDuringIteration`：
   - 在属性变更委托中自发调用注销，验证迭代期间不崩溃，循环结束后组件总数安全由 10 变为 9，且后续停止衰减。

### 3.2 测试执行结果
```
Command: Automation RunTests CoreGAS.SimGAS; Quit
Success: 41
Fail: 0
Exit Code: 0
```

---

## 4. 架构规范与单向依赖门禁
- **AM ↛ CM 单向依赖检查**：
  - 运行 `CheckDependencies.ps1`；
  - 扫描文件数：56 个；
  - 违规项：**0**；
  - 严格保持 `CM → AM` 单向依赖。
- **C++ 规范**：严格执行简短守卫提前返回单行化（如 `if (!Component) return;`）；
- **网络权威性**：所有状态写操作严格受 `ROLE_Authority` 保护。

---

## 5. 变更文件清单

| 文件路径 | 状态 | 职责说明 |
|---|---|---|
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Subsystems/SGAS_TimeProvider.h` | 新增 | 外部时钟源接口 `ISGAS_TimeProvider` 与 `USGAS_SimpleTimeProvider` |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Subsystems/SGAS_SimulationSubsystem.h` | 修改 | 时间切片分桶、SimTime 时钟、外部提供者及性能追踪 API |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Subsystems/SGAS_SimulationSubsystem.cpp` | 修改 | 分桶调度、负载均衡注册、安全延迟注销及切片 Tick 驱动实现 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Components/SGAS_NPCComponent.h` | 修改 | `LastSimTime` 哨兵值由 0.0 调整为 -1.0 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Components/SGAS_NPCComponent.cpp` | 修改 | `AdvanceSimulation` 修复未初始化判断为 `< 0.0` |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Tests/SGAS_SimulationSubsystemTests.cpp` | 修改 | 新增 5 项时间切片、膨胀暂停、外部时钟及安全注销专项测试 |
