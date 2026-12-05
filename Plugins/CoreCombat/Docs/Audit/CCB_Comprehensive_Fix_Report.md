# CoreCombat (CCB) 综合修复与验收完成报告

## 1. 概述与核心变更

本项目针对 CoreCombat 插件中的关键逻辑缺陷、网络同步不同步、射击被误拒、靶场假人/靶标无模型受击穿透、以及展示厅关卡（`L_CCB_Showcase`）中展台强行抢枪、管理器刷屏报警等问题进行了全链路的修复与重构。

### 修改文件及要点：
1. **`CCB_CombatComponent.h` / `.cpp`**:
   - 暴露 `IsInputHeld()` 及 `GetLocalHeldInputTag()` 查询接口；
   - 增加 `ServerSetWeaponDefinition(UCCB_WeaponDefinition*)` Reliable Server RPC，确保客户端拾取/切换武器时权威数据在服务端即时同步；
   - 修复 `AttackInputPressed`：增加防重入守卫，避免同帧/高频重复压入开火会话；
   - 修复 `ValidateServerRequest`：
     - 连发模式下，豁免后续子弹（`ShotIndexInSession > 0`）的时钟冷却硬限制（该射速已由 `ServerFireRateValidator` 令牌桶保护），点射增加 0.05s 网络抖动容差；
     - 彻底清除历史遗留的 350.0f / 60.0f / 0.5f 硬编码下限，恢复纯数学动态容差计算；
     - 第三人称视角角度校验修正：比对 Controller ControlRotation 与 Actor Eyes Viewpoint，消除第三人称 Dot 误拒。
2. **`CCB_SimulationLibrary.h` / `.cpp`**:
   - `HandleShowcasePrimaryAttack` 增加严格的按键按压与释放边缘检测，彻底消除每帧 60 次重置开火会话的 RPC 风暴；
   - 修正第三人称开火 `AimOrigin`：采用 Owner Eyes Viewpoint 替代纯 Camera Component Location，与服务端权威 Eyes Viewpoint 保持空间对齐。
3. **`CCB_CombatTypes.h`**:
   - 还原纯数学动态容差模型：
     - `ComputeDynamicOriginTolerance`: `BaseOriginToleranceCm + HorizontalSpeedCmPerSec * Max(RTTSeconds + OriginLatencyMarginSeconds, 0.0f)`；
     - `ComputeDynamicRequestAgeLimit`: `Min(MaxRewindSeconds, RTT * 1.5f + OriginLatencyMarginSeconds)`。
4. **`ACCB_ShootingTargetActor.h` / `.cpp`**:
   - 继承并实现 `ICCB_DamageReceiver`（Port B `ReceiveDamage`），并重写 `TakeDamage` 兜底；
   - 构造函数动态创建并挂载可视化的圆柱体网格（Cylinder Mesh）；
   - 为碰撞体显式配置 `SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block)`，彻底杜绝子弹穿透。
5. **`ACCB_CombatDummy.h` / `.cpp`**:
   - `CurrentHealth` 添加 `ReplicatedUsing = OnRep_CurrentHealth` 及 `GetLifetimeReplicatedProps`；
   - 添加 `MulticastPlayHitFeedback` NetMulticast RPC，将受击闪烁、跳字广播至全客户端；
   - 为胶囊体与 SkeletalMesh 开启 `CombatTraceChannel` 阻挡。
6. **`ACCB_ShootingRangeManager.h` / `.cpp`**:
   - 补全 `USceneComponent` 根组件，设置 `bAlwaysRelevant = true`（同时在构造函数与 `BeginPlay` 中强制保证）；
   - `BeginPlay` 中通过 `GetAllActorsOfClass` 自动检索场景中所有 `ACCB_ShootingTargetActor` 并注册命中与统计回调。
7. **`BP_CCB_WeaponPedestal` 蓝图**:
   - 移除 `OnComponentBeginOverlap(InteractionBox)` 强行吸附换枪的逻辑连线，改为由玩家主动瞄准展台并按 F 键通过射线交互进行换枪；
   - 重新编译并保存至资产文件。
8. **关卡 `L_CCB_Showcase`**:
   - 为场景中存量的 `CCB_ShootingRangeManager_0` 实例补全 SceneComponent 根节点并保存关卡资产，彻底消除每网络 Tick 的 `has no root component in AActor::IsNetRelevantFor` 刷屏警报。

---

## 2. 自动化测试与验证记录

### 自动化测试运行（Automation Tests）
- `CoreCombat.ClockSync.CombatComponentFacade` -> **Success**
- `CoreCombat.Dummy.PresentationDefaults` -> **Success**
- `CoreCombat.FireMode.Auto` -> **Success**
- `CoreCombat.FireMode.Burst` -> **Success**
- `CoreCombat.FireMode.Semi` -> **Success**
- `CoreCombat.FireRate.LegitimateTraffic` -> **Success**
- `CoreCombat.Ports.Contract.PortB_Damage` -> **Success**
- `CoreCombat.ShootingRange.HitAndDamageFeedback` -> **Success**
- `CoreCombat.ShootingRange.StopwatchTTKAndDPS` -> **Success**

### PIE 运行时日志核对
- 关卡启动后，`LogNet` 关于 `CCB_ShootingRangeManager_0 has no root component in AActor::IsNetRelevantFor` 的刷屏警告已**彻底归零（0 Warning）**；
- HUD 正确生成：`[CCB_FIRE_LOG][HUD] Successfully created and added WBP_CCB_PlayerHUD for BP_CCB_Character_C_0`；
- 所有 C++ 模块均通过 UBT 增量编译并生成成功（Result: Succeeded）。
