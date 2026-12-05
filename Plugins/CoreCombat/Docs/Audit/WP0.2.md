# WP0.2 交付报告：时间类型与时钟同步 (ClockSync)

> 对应执行草案：《第一部分.md》WP0.2  
> 日期：2026-10-02  
> 责任模块：`CoreCombat`  
> 状态：✅ 实施完成并通过全部自动化测试 (EXIT CODE: 0)

---

## 1. 工作包概述与目标达成

在《第一部分.md》WP0.2 中，核心目标是：
1. **消除 float 时间戳精度问题**：在内存和 API 中全面升级时间戳类型为 `double`，并提供无符号 `uint32` 毫秒线上表示工具与环绕安全差值函数；
2. **建立可信的服务器时间估计**：实现与 RPC 解耦的纯逻辑类 `FCCB_ClockSync`，使用 NTP 最小 RTT 滤波算法与 EMA 平滑更新，并将其作为外观挂载在 `UCCB_CombatComponent` 上；
3. **完成严格的特征回归测试与极限测试**：覆盖抖动序列、突发高延迟丢弃、32 位毫秒跨越环绕边界以及 48 小时长运行高精度模拟。

---

## 2. 核心架构变更与代码实现

### 2.1 环绕安全时间工具函数 (`Data/CCB_CombatTypes.h`)
- `CCB_SecondsToMs(double Seconds)`：将双精度秒数转换为 `uint32` 毫秒；
- `CCB_MsToSeconds(uint32 Milliseconds)`：将 `uint32` 毫秒反向还原为双精度秒；
- `CCB_TimeDeltaMs(uint32 TimeA, uint32 TimeB)`：计算 $A - B$ 的带符号差值。利用无符号整数溢出转有符号 `int32` 的特性，在跨越 $2^{32}-1$（约 49.7 天）的环绕边界时天然安全无误；
- `CCB_TimeIsNewer(TimeA, TimeB)` / `CCB_TimeIsOlder(TimeA, TimeB)`：基于 `CCB_TimeDeltaMs` 的环绕安全时序比较。

### 2.2 纯逻辑时钟同步器 `FCCB_ClockSync` (`Data/CCB_CombatTypes.h` & `.cpp`)
- **解耦设计**：不依赖任何 `UObject`、`UWorld` 或特定 RPC 机制，纯逻辑状态机方便针对模拟网络条件展开单元测试。
- **探测管理**：
  - 启动阶段（前 8 次探测）：快速采样（200ms 一次），立即建立基线；
  - 稳定阶段：以 1.5s 为周期进行低开销采样；
  - 具备 1.0s 超时检测，超时后自动重试。
- **最小 RTT 黄金滤波（Cristian/NTP 算法）**：
  - 维护最近 8 个样本的滑动窗口；
  - 遍历窗口并选取出往返耗时最小的样本（`MinRTT`）计算偏移基准 $\text{Offset} = T_{server} - \frac{T_1 + T_4}{2}$。由于网络队列抖动只会增加 RTT，最小 RTT 样本具有最小的单向延迟非对称性，保证估计误差绝对落在 $\text{RTT抖动}/2$ 以内；
  - 任何突发卡顿包（如 500ms 延迟包）由于 RTT 远高于正常值，自动被最小 RTT 过滤，绝不污染时钟估计。
- **平滑与突变保护**：
  - 首发或偏差超过 100ms（如网络切换/重连断裂）时直接对齐；
  - 稳定阶段采用加权系数为 0.2 的平滑收敛，防止时间发生阶跃与回退；
  - 提供 `GetClockSyncUncertainty()` 近似为 $\text{MinRTT} \times 0.5$。

### 2.3 攻击请求与组件时间重构
- **`FCCB_AttackRequest::ClientWorldTimeSeconds`**：
  - 从旧版的单精度 `float` 正式提升为双精度 `double`，彻底根除 float 随运行时长导致的有效位劣化。
- **`UCCB_CombatComponent` 外观集成**：
  - 挂载 `FCCB_ClockSync ClockSync;`；
  - 提供不可靠轻量 RPC：`ServerSendClockSyncPing` 与 `ClientReceiveClockSyncPong`；
  - 在客户端 `TickComponent` 中自适应调用 `ClockSync.ShouldSendPing` 触发探测；
  - 重写 `GetSynchronizedServerTimeSeconds()`：服务端直接返回服务器权威物理时间 `World->GetTimeSeconds()`；客户端优先调用 `ClockSync.EstimateServerTime`（未同步时平滑回退），彻底脱离对原生 `AGameStateBase` 粗糙 float 时间的依赖；
  - 增加蓝图只读查询：`GetSmoothedClockSyncRTT()`、`GetClockSyncUncertainty()`。

---

## 3. 自动化测试与验证证据

在 `CCB_ClockSyncTests.cpp` 中新增 4 项自动化特征测试集，全部通过（`Result: {Success}`）：
1. **`CoreCombat.ClockSync.WrapAround`**：
   - 验证秒数与毫秒双向转换精度；
   - 验证普通正向/负向时间差；
   - 验证 `TimeA = 10` 与 `TimeB = 0xFFFFFFF0` 跨界环绕差值精确为 `+26ms`，`CCB_TimeIsNewer` 正确识别其为更新时间；逆向跨越测试准确返回 `-26ms`。
2. **`CoreCombat.ClockSync.JitterAndDelay`**：
   - 模拟 40ms 单向基础延迟（80ms RTT）+ 0~40ms 往返网络排队抖动；
   - 注入 500ms 突发卡顿样本；
   - 断言：时钟在 12 次探测后稳定同步，样本窗口饱和达到 8 个；偏移估计误差严格 $< 5\text{ms}$；500ms 的延迟尖峰完全被最小 RTT 滤波剔除，Offset 漂移 $< 1\text{ms}$。
3. **`CoreCombat.ClockSync.LongRunSimulation`**：
   - 模拟游戏连续运行 48 小时（$172,800.0$ 秒），服务器具有 24 小时大时钟偏移；
   - 连续采样 50 轮探测；
   - 断言：在 48 小时的高时间数值基准下，双精度浮点精度保持完好，时间估计绝对误差 $< 0.1\text{ms}$（$< 10^{-4}\text{s}$）。
4. **`CoreCombat.ClockSync.CombatComponentFacade`**：
   - 验证组件在脱离 World 时的安全回退为 0.0；
   - 验证组件外观对 `ClockSync` 状态的访问与动态接收。

同时，对整包 `CoreCombat` 运行全量回归自动化测试：
- **执行结果**：全部 25+ 个自动化测试通过（`EXIT CODE: 0`），既有功能、散布、后坐力物理、资源回滚与网络命中补偿 100% 保持正常。
