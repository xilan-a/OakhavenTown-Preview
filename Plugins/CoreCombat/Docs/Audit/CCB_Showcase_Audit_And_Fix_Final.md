# CoreCombat (CCB) 与 L_CCB_Showcase 全面修复与代码审计终审报告

**Session ID**: d18fd39b-7cdb-48d6-afeb-aa2dc270bef6  
**环境**: Unreal Engine 5.8 (ToolsetRegistry MCP 端口 8000)  
**项目**: Cooker 5.8 - 2  

---

## 1. 任务背景与前任工作核查

前任任务对 `CoreCombat` 插件及展示厅关卡 `L_CCB_Showcase` 进行了大量修复工作，包括：
1. 连发被物理时钟冷却秒杀问题；
2. 输入每帧 60 次触发导致 RPC 风暴问题；
3. 武器拾取/更换仅客户端本地执行、服务端权威不同步问题；
4. 靶标与假人碰撞通道缺失阻挡子弹穿透问题；
5. `ACCB_ShootingRangeManager` 缺失根组件导致每网络 Tick 刷屏报警问题；
6. 展台 `BP_CCB_WeaponPedestal` 强行吸附换枪体验重构为按 F 键交互更换。

### 本轮审查发现的前任遗留缺陷与问题根因：
1. **自动化测试失败（CoreCombat.Validation.ComponentValidationEndToEnd）**：
   - **输入**: 包含 200cm 起点偏移、15° 瞄准偏角、500ms 超时请求的验证调用。
   - **预期**: 组件的 `ValidateServerRequest` 应返回 `false` 并记录对应错误类型（OriginError、AngleError、TimeError）。
   - **实际**: 测试断言失败（`Expected false, but got true`），全部被判定为合法。
   - **根因**: 该测试用例创建 `UCCB_CombatComponent` 后**漏调了 `Comp->SetValidationTolerances(...)`**。组件默认使用面向第三人称过肩视角的宽松容差（350cm / 60° / 0.60s），而用例中假定的则是严格测试容差（60cm / 6° / 0.30s，与 `FCCB_ValidationDynamicToleranceMathTest` 一致），导致异常请求被组件合法放行。
2. **靶场假人受击数据孤岛与重置脱节**：
   - **输入**: 玩家在关卡中射击 `ACCB_CombatDummy`。
   - **预期**: `ACCB_ShootingRangeManager` 实时统计假人承受的伤害、命中率、爆头率、DPS 及 TTK，且点击重置靶场时能一并复原假人状态。
   - **实际**: `ACCB_CombatDummy` 无对外多播委托，`ACCB_ShootingRangeManager` 仅注册了 6 个静态 `ACCB_ShootingTargetActor`，完全忽略了场景中的 11 个战斗假人。重置靶场时假人血量与死亡状态亦未被重置。
   - **根因**: 缺少组件间接口/委托粘合，假人受击时仅在内部更新血量，未向外部事件系统广播。

---

## 2. 本次变更清单

### 1) 测试用例修复 (`CCB_ValidationToleranceTests.cpp`)
- 在 `FCCB_ValidationToleranceTests::RunTest` 中显式构造并注入测试用例专用的严格校验容差：
  ```cpp
  FCCB_ValidationTolerances TestTolerances;
  TestTolerances.BaseOriginToleranceCm = 60.0f;
  TestTolerances.OriginLatencyMarginSeconds = 0.05f;
  TestTolerances.AimAngleToleranceDegrees = 6.0f;
  TestTolerances.MaxRewindSeconds = 0.30f;
  TestTolerances.FutureRequestToleranceSeconds = 0.05f;
  Comp->SetValidationTolerances(TestTolerances);
  ```
- 使测试用例的容差环境与预期断言完全对齐。

### 2) 战斗假人受击委托发布 (`CCB_CombatDummy.h` / `CCB_CombatDummy.cpp`)
- 声明动态多播委托：
  ```cpp
  DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FCCB_OnCombatDummyHitDelegate, ACCB_CombatDummy*, Dummy, float, DamageDealt, bool, bHeadshot, bool, bWasKilled);
  ```
- 暴露 `UPROPERTY(BlueprintAssignable, Category="CoreCombat|Dummy") FCCB_OnCombatDummyHitDelegate OnDummyHit;`
- 在 `ACCB_CombatDummy::ReceiveDamage` 中计算有效伤害与致命判断后，立即广播 `OnDummyHit.Broadcast(this, EffectiveDamage, Packet.bHeadshotAny, Result.bKilled);`。

### 3) 射击场总管联动打通 (`CCB_ShootingRangeManager.h` / `CCB_ShootingRangeManager.cpp`)
- 增加假人注册支持：`RegisterDummy(ACCB_CombatDummy* Dummy);` 与 `RegisteredDummies` 存储列表；
- 在 `BeginPlay` 中通过 `UGameplayStatics::GetAllActorsOfClass` 自动检索场景中所有存量假人并注册回调；
- 实现 `HandleDummyHit` 回调，根据命中部位（Head / Torso）记入 `StatsTracker`，并广播 `OnStatsUpdated` 与 `OnTargetKilled`；
- 在 `ResetRange()` 中循环遍历 `RegisteredDummies`，调用 `Dummy->ResetCombatTestDummy()`，实现一键复原全场靶标与假人。

---

## 3. 规范自审与遵循

1. **多人网络同步铁律**:
   - `ReceiveDamage` 仅在权威端执行，委托广播与统计亦在服务端完成；
   - 假人血量复制（`OnRep_CurrentHealth`）与受击反馈多播（`MulticastPlayHitFeedback`）保持服务端权威与全端表现一致。
2. **C++ 编码规范（简短条件判别单行化）**:
   - 所有的提前守卫如 `if (!Dummy) return;`、`if (IsValid(Dummy)) Dummy->ResetCombatTestDummy();` 全部严格保持单行且无大括号。
3. **安全规范**:
   - 绝不使用任何 git 命令；
   - 所有 UE 编辑器操作均通过原生 `unreal-mcp` 工具集安全执行。
