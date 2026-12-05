# CoreGAS 顶级官方演示关卡深度重构与全功能体验规范 (L_CoreGAS_Showcase v2.0)

> **重构目标**：对标 Unreal Engine 官方 Content Examples、Lyra 与 City Sample 的工业级关卡品质  
> **关卡路径**：`/CoreGAS/Maps/L_CoreGAS_Showcase`  
> **核心使命**：让任何初次下载插件的开发者，无需查阅文档，在关卡内 5 分钟内完整体验从微观位图、性格差异、StateTree 实战，到万人压测等全部 10 项核心技术。

---

## 一、 十大功能展区全面覆盖矩阵 (WP0 ~ WP5 全特性)

| 展区编号 | 展台主题 | 涵盖的技术底层与源码依据 | 现场硬核可玩互动设计 | 视听与反馈表现 |
| :--- | :--- | :--- | :--- | :--- |
| **0.0** | **迎宾中枢与架构全景** | `AM ↛ CM` 单向依赖铁律；SimGAS 与 Full GAS 双层分工。 | 宏大全息架构光幕，地面科技流光引导线引向两侧展台。 | 发光边缘展台，中央地面导览光环。 |
| **1.0** | **Sim 位图标签与极速位运算** | `FSGAS_TagMask` 64位掩码；位运算 AND/OR/XOR；`DA_SGAS_TagRegistry_Default` 单调递增位分配。 | 交互开关：一键施加/移除 `Sim.State.Injured`、`Sim.Buff.Speed`，观察微秒级位掩码二进制跳变。 | NPC 头顶 3D 位图指示灯，二进制位实时点亮/熄灭。 |
| **2.0** | **性格资产与迟滞防抖对比** | `DA_SGAS_Personality_Default`、`Tough`（硬汉）、`Picky`（娇气）；Hysteresis 30%~50% 区间。 | **三 NPC 同台受控**：一键扣除 50 HP，Picky 瞬间尖叫虚弱，Default 正常告警，Tough 毫无波澜！加血测试迟滞防抖。 | 头顶出现三种性格的动态心情标识与血条。 |
| **3.0** | **多态标签分发接口** | `ICGAS_GameplayTagAssetInterface`；统一穿透查询 Sim 位图与 Full GAS 标签。 | 模拟行为树装饰器（BT Decorator）向 NPC 发送统一 Tag 查询指令，展示两者透明兼容。 | 3D 浮动文字显示查询结果与命中源（来自 SimBitmap 还是 ASC）。 |
| **4.0** | **万级并发与万人压测竞技场** | `USGAS_SimulationSubsystem` 分桶平滑切片；`FSGAS_ScheduledSimEvent` 最小堆调度。 | **一键生成 1,000 / 5,000 / 10,000 NPC 阵列**！现场实时跳动性能仪表盘（FPS、SimTick 耗时、内存占用）。 | 广袤竞技场内海量 NPC 同频呼吸与阵列游弋，直观震撼。 |
| **5.0** | **模拟 LOD 视距降频阵列** | `ESGAS_SimLOD`（LOD0 全频 / LOD1 降频切片 / LOD2 最小堆休眠）；视距自适应补偿。 | 纵向排布由近及远的测试通道，玩家奔跑前后移动，NPC 动态切换绿(LOD0)、黄(LOD1)、灰(LOD2)。 | 动态视距锥形光圈提示。 |
| **6.0** | **Sim ↔ Full 动态晋升与 StateTree** | `CGAS_CharacterInitializer::PromoteSimToFull/DemoteFullToSim`；`UCGAS_StateTreePromotionLibrary`。 | **实战警戒光圈**：踏入光圈 NPC StateTree 切入战斗态，能量环爆发并动态晋升为 Full GAS；离开后自动脱战降级。 | 晋升时粒子光环升腾，降级时粒子消散，属性无损迁移。 |
| **7.0** | **客户端属性外推与平滑 (WP5.6)** | `FSGAS_ExtrapolatedStat` 锚点外推；`EvaluateClient` 纯数学本地推导。 | 模拟持续消耗精力，对比传统逐帧广播网络包（100包/秒）与锚点外推（1包/秒）的 60fps 平滑度对比。 | 悬浮示波器显示两者的带宽对比图与血条平滑曲线。 |
| **8.0** | **Full GAS 异步任务与技能连招** | `PlayMontageAndWaitForEvent`；`WaitTargetDataWithTrace` 射线预测与服务端校验。 | 交互攻击桩：玩家释放连招技能，触发预测目标射线锁定、蒙太奇播放与 GameplayEvent 异步等待。 | 目标锁定指示圈、命中火花与连招计数。 |
| **9.0** | **模块化存档恢复与自愈 (WP3)** | `UCGAS_SaveGame` + `UCGAS_SaveRestoreSubsystem`；快照序列化与 Tag 废弃自愈。 | 【保存快照】与【恢复状态】：随意肆意修改全场 NPC 状态（打残/施加各种标签），一键还原初始态。 | 场景自愈闪光特效，恢复成功 HUD 提示。 |

---

## 二、 工业级视听与材质系统升级

1. **科技感发光展台材质 (M_Showcase_Podium)**：
   - 黑色磨砂金属底板 + 边缘发光导光条（可通过材质参数动态改变发光颜色：科技蓝、警戒红、活力绿）；
2. **交互光圈材质 (M_Showcase_TriggerZone)**：
   - 带有平移波纹的菲涅尔发光环，踏入时从呼吸蓝平滑变色为炽热橙红；
3. **标准看板蓝图增强 (BP_Showcase_InfoBoard v2)**：
   - 带有半透明发光玻璃背板，TextRender 分为：
     - `Header`：橙色粗体大标题（例如 "02. 性格驱动与迟滞防抖"）
     - `Subtitle`：浅蓝技术术语（例如 "Data-Driven Personalities & Hysteresis"）
     - `Description`：白色清晰解析
     - `InteractionHint`：绿色按键交互提示（例如 "[E] 扣除 50 HP  [F] 恢复 30 HP"）
4. **可交互控制台蓝图增强 (BP_Showcase_Console v2)**：
   - 带有按键提示 3D Widget，玩家靠近自动显示浮动按键 `[E]`，按下触发音效与 3D 浮动文字反馈。
5. **NPC 演示实体 (BP_Showcase_NPC v2)**：
   - 配置完整的 SkeletalMesh（UE 人形骨骼或假人）；
   - 头顶集成包含血条进度、LOD 标识、当前形态（Sim/Full）、活跃标签列表的复合 3D UI。
