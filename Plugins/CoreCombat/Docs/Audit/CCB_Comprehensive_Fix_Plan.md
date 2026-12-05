# CCB (CoreCombat) 与 L_CCB_Showcase 全面修复计划及根因分析

**Session ID**: a58e7449-12da-4ad7-8e4f-f9bf225f4790  
**日期**: 2026-10-05  

---

## 1. 根因分析与问题清单

### 问题 1: 自动连发被 Cooldown 逻辑秒杀 (Fatal)
- **根因**: `CCB_CombatComponent.cpp:ValidateServerRequest` 将当前服务器物理时钟 `ServerTime` 与 `LastAttackTimeByTag` 对比：`if (ServerTime < *LastTime + CooldownSeconds)`。批包（`ServerSubmitShotBatch`）或同一物理帧处理的连续子弹在服务器物理时钟上间隔极小，导致第 1 发及后续所有子弹均被无情判定为 `Cooldown active` 拦截。
- **修复**: 在 `ValidateServerRequest` 中，对 `Request.FireSessionId != 0 && Request.ShotIndexInSession > 0` 的连发请求豁免单发物理时钟冷却；单发点射增加网络抖动时间容差。

### 问题 2: 输入轮询与按键边缘检测缺失导致的 RPC 风暴 (Fatal)
- **根因**: 蓝图每 Tick 调用 `HandleShowcasePrimaryAttack`，传入当前键位状态。原 C++ 只要为 true 就每 Tick 执行 `CombatComp->AttackInputPressed(...)`（生成新 SessionId、重置待确认队列、发 `ServerStartAttack`）；只要松开就每 Tick 调用 `AttackInputReleased(...)`。每秒 60 次重置导致连发彻底断流。
- **修复**: 在 `UCCB_CombatComponent` 中暴露 `IsInputHeld()`，并在 `HandleShowcasePrimaryAttack` 中增加边缘检测与防抖逻辑。同时在 `AttackInputPressed` 中阻止对相同 InputTag 的重复触发。

### 问题 3: 武器更换客户端单边执行，服务端权威不同步 (Fatal)
- **根因**: 客户端与展台交互调用 `SetWeaponDefinition` 时仅设置了 `LocalWeaponDefinition`，没有向服务器发送 Server RPC。服务器上的权威武器依然是 Unarmed，导致后续射击被拒。
- **修复**: 在 `UCCB_CombatComponent` 增加 `ServerSetWeaponDefinition` Reliable Server RPC，客户端换枪时向服务端同步权威武器状态。

### 问题 4: 瞄准角度在第三人称相机下的误拒 (Major)
- **根因**: 服务器通过 `EyeRotation.Vector()`（角色胶囊朝向或未同步控制旋转）与客户端相机方向 `AimDirection` 做点积。第三人称下自由转动视角时，身体朝向与视线夹角常大于 90 度，原代码将容差上限强行 Clamp 在 90 度，导致 Dot < 0 时必定产生 `AngleError`。
- **修复**: 放宽 Clamp 上限至 180 度；比对 Pawn 控制旋转与 Actor 旋转，取最优 Dot；允许第三人称视角配置大角度容差。

### 问题 5: 靶标与假人碰撞完全无视 CombatTraceChannel (Fatal)
- **根因**: `ACCB_ShootingTargetActor` 与 `ACCB_CombatDummy` 碰撞通道使用 Pawn 预设，未对 `CCB_Collision::GetCombatTraceChannel()`（ECC_GameTraceChannel3）设置 Block，射线直接穿透。
- **修复**: 在构造函数中为碰撞胶囊和网格体显式设置 `SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block)`。

### 问题 6: ACCB_ShootingTargetActor 隐形且无法承受伤害 (Fatal)
- **根因**: 仅有空胶囊体，无任何可视化 Mesh；未实现 `ICCB_DamageReceiver`（Port B），且未重写 `TakeDamage`。
- **修复**: 添加可视网格体组件；实现 `ICCB_DamageReceiver` 与 `TakeDamage`，路由至 `ApplyHit`。

### 问题 7: ACCB_CombatDummy 多人网络不同步 (Major)
- **根因**: `CurrentHealth` 未进行网络复制，受击闪烁与飘字仅在服务端单边执行。
- **修复**: `CurrentHealth` 添加 `ReplicatedUsing = OnRep_CurrentHealth`；受击特效通过 Multicast RPC 广播至所有客户端。

### 问题 8: ACCB_ShootingRangeManager 报头警告与孤立状态 (Major)
- **根因**: `bReplicates = true` 但无 RootComponent，每网络 Tick 刷屏报警；`BeginPlay` 未自动检索并注册场景靶标。
- **修复**: 补全 RootComponent 并设 `bAlwaysRelevant = true`；在 `BeginPlay` 中自动查找场景内的标靶并绑定委托。

---

## 2. 实施步骤

1. 修改 `CCB_CombatComponent.h` 与 `CCB_CombatComponent.cpp`
2. 修改 `CCB_SimulationLibrary.h` 与 `CCB_SimulationLibrary.cpp`
3. 修改 `CCB_ShootingTargetActor.h` 与 `CCB_ShootingTargetActor.cpp`
4. 修改 `CCB_CombatDummy.h` 与 `CCB_CombatDummy.cpp`
5. 修改 `CCB_ShootingRangeManager.h` 与 `CCB_ShootingRangeManager.cpp`
6. 审查与编译验证
7. 关卡 Actor 与蓝图设置修复
