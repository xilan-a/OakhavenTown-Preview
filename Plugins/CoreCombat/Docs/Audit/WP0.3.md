# WP0.3 审计报告：全自动逐发上报与射速令牌桶校验

> 对应执行草案：《第一部分.md》WP0.3  
> 日期：2026-10-02  
> 责任模块：`CoreCombat`  
> 状态：审计完成，进入特征测试与实现

---

## 1. 现状代码审计

### 1.1 现状开火网络同步机制
- **客户端行为**：
  - 客户端在 `AttackInputPressed` 时调用 `ServerStartAttack` 发送第一发。
  - 本地启动定时器 `LocalAutomaticAttackTimer`，每隔冷却时间调用 `HandleLocalAutomaticAttack` 执行本地预测 `PredictLocalAttack`。
  - 启动定时器 `LocalAimSampleTimer`（50ms 周期），通过不可靠 RPC `ServerUpdateHeldAim` 向服务端发送当前瞄准原点与方向，服务端缓存为 `LatestServerHeldRequest`。
- **服务端行为**：
  - 服务端在 `ServerStartAttack` 后启动定时器 `ServerAutomaticAttackTimer`。
  - 服务端定时器每次到期时，读取 `LatestServerHeldRequest`，由服务端代发一发并推进 `NextServerHeldShotIndex`，调用 `ProcessServerAttack`。
  - 客户端松开按键时发送 `ServerStopAttack` 清理服务端定时器。

### 1.2 现状缺陷分析
1. **弹道与视角脱节**：服务端续射是在服务端定时器 tick 时读取最近一次网络收到的瞄准样本。在存在网络延迟与抖动时，客户端本地预测的第 $N$ 发与服务端实际裁决的第 $N$ 发使用的不是同一时间戳或视角，导致弹道偏离（尤其是在快速拉枪或移动时）。
2. **缺乏丢包鲁棒性与确定性**：服务端代替客户端发弹，若客户端卡顿或由于弹药已尽在本地停止，服务端可能多射或少射。
3. **缺乏防作弊射速校验**：完全没有针对客户端开火频率的校验机制，恶意客户端可通过加速变速齿轮快速发包而服务端无法察觉。

---

## 2. WP0.3 重构设计

### 2.1 纯逻辑射速与令牌桶校验器 (`FCCB_FireRateValidator`)
为了便于纯函数和单元测试验证，将校验逻辑抽取为纯逻辑结构体：
- **层 1：单发间隔校验**：
  - 检查客户端相邻两发的上报时间戳：
    $$\Delta T_{\text{client}} = T_{\text{curr}} - T_{\text{prev}} \ge \text{CycleTime} \times (1 - \text{IntervalTolerance})$$
    其中默认单发容差为 $10\%$。
- **层 2：服务端接收令牌桶**：
  - 采用服务端单调物理时钟驱动：
    $$\text{RefillRate} = \frac{\text{RPM}}{60} \times (1 + \text{RateTolerance})$$
    默认允许 $5\%$ 的网络到达抖动宽限。
  - 突发容量上限：$\text{BurstCapacity} = \text{MaxBatchSize} + 2 = 10$，用于吸收 UDP 批包集中到达的突发。
  - 每次处理新发消耗 1.0 令牌。若令牌不足，则判定为超速并拒绝。
- **作弊判定统计**：
  - 连续超速违规计数累计达到阈值（如连续 5 发）时，标记 `bSuspectedSpeedHack = true`。

### 2.2 全自动逐发上报协议（不可靠 RPC + 冗余批包）
- **客户端行为**：
  - 客户端本地预测生成的每一发记录为 `FCCB_AttackRequest`，放入待确认队列 `UnconfirmedShots`。
  - 批发送调度：每 $\le 4$ 发或每 $\le 50\text{ms}$，发送不可靠批包 RPC `ServerSubmitShotBatch(FireSessionId, ShotBatch)`。
  - 冗余保证：每包携带最近若干发未确认请求（最多 8 发），只要 8 发中任意一包成功到达，即可完整补齐丢包。
  - 服务端回传已确认序号 `AckedShotIndex`，客户端收到后从队列中剔除已确认项。
- **服务端去重与会话管理**：
  - 服务端按 `ShotIndexInSession` 去重，记录 `ProcessedShotIndices` 或最大连续已处理序号。
  - 客户端通过可靠 RPC `ServerStartAttack` 开启会话，`ServerStopAttack` 结束会话；若客户端异常中断，服务端根据超时（$2 \times \text{CycleSeconds} + 0.5\text{s}$）自动回收会话。
- **彻底移除旧路径**：
  - 彻底删除 `ServerAutomaticAttackTimer`、`HandleServerAutomaticAttack`、`ScheduleServerAutomaticAttack` 及 `ServerUpdateHeldAim`。

---

## 3. 验收条件
1. **单元测试通过**：
   - 令牌桶在 600、900、1200 RPM 下，正常批到达与抖动流量**零误拒**；
   - 1.3× 速度的外挂流量被稳定拦截（拒绝率 $\ge 90\%$，且标记加速外挂）；
2. **构建与回归测试**：
   - 移除定时器续射后，全自动射击与单发点射行为完全受客户端上报与服务端逐发校验驱动；
   - `CoreCombat` 全套自动化测试全绿。
