# ST_EGA_NPCMaster

UE 5.9 StateTree 编辑器资产快照，用于离线阅读和源码审查。状态顺序、转换顺序、默认值和绑定均来自 UE MCP 读回。运行时传入的绑定值见文末的属性绑定表。

- 资产 `/EmbodiedGameAgent/AI/ST_EGA_NPCMaster.ST_EGA_NPCMaster`
- Schema `/Script/GameplayStateTreeModule.StateTreeAIComponentSchema`
- Schema 上下文 `Actor` 为 `/Script/Engine.Pawn`，`AIController` 为 `/Script/AIModule.AIController`，计划 Tick 策略为 `Allowed`
- 共 **16 个状态**、**17 个状态任务**、**24 个进入条件**、**40 条转换**、**43 个转换条件**、**4 个效用评分节点**和 **74 条属性绑定**
- 全局求值器 1 个，全局任务 0 个，全局任务完成策略 `Any`，编辑器扩展 0 个
- 根参数 为空。状态局部参数见各状态。

## 状态层级

下图保留编辑器中的子状态顺序。各父状态的选择方式和转换优先级见状态详情。

```text
Root
  State_Incapacitated
  State_System0_PanicFlee
    Panic_ResolveAndMove
    Panic_CrouchAndWait
  State_IgnoreQuarantine
  State_ExecuteActionPlan
  State_ActiveDialogue
  State_AwaitingDeliberation
  State_DailyAutonomousLife
    State_ExecuteTomorrowGoal
    State_WorkAtStation
      Work_MoveToStation
      Work_OccupyStation
    State_SocialGossipWalk
    State_RestOrEat
```

## 全局节点

### 求值器

1. **BrainEval** · `/Script/EmbodiedGameAgent.EGA_StateTreeEvaluator_AgentBrainBridge`
   - 节点 ID `dd3c6608-4ede-63cf-7095-1abcda4130db`
   - 表达式 `And`，缩进 `0`
   - 实例默认值 `Actor` = `None`，`DefaultSubjectKey` = `None`，`bIsInActiveDialogue` = `False`，`DialogueInterlocutorActor` = `None`，`bIsSubjectIgnored` = `False`，`bHasVisibleThreat` = `False`，`FearScore` = `0.000000`，`RespectScore` = `0.000000`，`DisgustScore` = `0.000000`，`AutonomousGoalTag` = `()`，`ThreatActor` = `None`，`SubjectTargetActor` = `None`，`AssignedWorkStationActor` = `None`，`LastFailureActionName` = ""，`LastFailureReason` = ""，`bHasExecutableActionPlan` = `False`，`bHasRunningHighPriorityActionPlan` = `False`，`bHasAssignedWorkStation` = `False`，`bIsInCombat` = `False`，`bIsTownGuard` = `False`，`bIsIncapacitated` = `False`，`bIsLateNightRestHours` = `False`，`CurrentHourOfDay` = `12.000000`，`bIsInActiveConversation` = `False`，`bIsInPlayerDialogue` = `False`，`bIsInPeerDialogue` = `False`，`bShouldYieldDialogueForTask` = `False`，`bIsAwaitingDeliberation` = `False`，`bHasPendingActionPlan` = `False`，`bHasOpenAgentTask` = `False`

## 状态详情

### Root

- 位置 `Root`，状态 ID `64f26cd1-4e5e-b395-5350-63bf76d0ac76`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `Any`，权重 `1`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnTick` | `GotoState` | `Root.State_Incapacitated` | `Critical` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 2 | `OnTick` | `GotoState` | `Root.State_System0_PanicFlee` | `Critical` | 是 | 关闭（0 + 0） | `Default` | — | 6 |
| 3 | `OnEvent` | `GotoState` | `Root.State_IgnoreQuarantine` | `High` | 是 | 关闭（0 + 0） | `Default` | `StateTreeEvent.EGA.System.IgnorePlayer` | 0 |
| 4 | `OnEvent` | `GotoState` | `Root.State_ExecuteActionPlan` | `High` | 是 | 关闭（0 + 0） | `Default` | `StateTreeEvent.EGA.ActionPlan.Execute` | 2 |

##### 转换 1 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `12aed64d-41a2-4d92-71ca-e09bfb814bdd`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

##### 转换 2 的条件

1. **EGA_StateTreeCondition_CheckBrainFloat** · `/Script/EmbodiedGameAgent.EGA_StateTreeCondition_CheckBrainFloat`
   - 节点 ID `fc700b46-4d3d-492e-1c93-cbb3b8a969e4`，实例结构 `EGA_StateTreeCondition_CheckBrainFloatInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `Actor` = `None`，`Metric` = `ParameterValue`，`LeftValue` = `0.000000`，`Operator` = `GreaterOrEqual`，`Threshold` = `85.000000`，`SubjectKey` = `None`，`bInvert` = `False`
2. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `99340896-48f9-314c-f3fd-a6a48e07b7f3`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`
3. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `ffbb77ba-45a7-7b10-318c-2b8407502549`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
4. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `e2a82b75-4942-fc21-6f62-2faec708c86e`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
5. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `33a927b3-4864-901e-8c20-3ea7ad66dbcb`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
6. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `104c05ff-4645-68c2-d2ff-85b572591ae2`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`

##### 转换 4 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `40902e47-47b7-558c-270c-8683df30a3d4`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
2. **EGA_StateTreeCondition_CheckBrainFloat** · `/Script/EmbodiedGameAgent.EGA_StateTreeCondition_CheckBrainFloat`
   - 节点 ID `223ca4d7-4804-d9f5-5d72-e39618cdb956`，实例结构 `EGA_StateTreeCondition_CheckBrainFloatInstanceData`
   - 表达式 `Or`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `Actor` = `None`，`Metric` = `ParameterValue`，`LeftValue` = `0.000000`，`Operator` = `Less`，`Threshold` = `85.000000`，`SubjectKey` = `None`，`bInvert` = `False`

### State_Incapacitated

- 位置 `Root.State_Incapacitated`，状态 ID `1408869b-44f8-381c-c05b-aa985c71f6be`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `Any`，权重 `1`

#### 进入条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `cfd1133a-45fc-c968-fff3-a09761daf104`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

#### 任务

1. **StopWhileIncapacitated** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_SetFocusAndStop`
   - 节点 ID `9d8c71a0-4b28-b412-8db2-938c2c12d14e`，实例结构 `EGA_StateTreeTask_SetFocusAndStopInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `Actor` = `None`，`FocusTargetActor` = `None`，`bAutoResolveFocusTarget` = `False`，`bStopMovement` = `True`，`bClearFocusOnExit` = `True`，`bFinishImmediately` = `False`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnTick` | `None` | — | `Critical` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 2 | `OnTick` | `GotoState` | `Root.State_DailyAutonomousLife` | `High` | 是 | 关闭（0 + 0） | `Default` | — | 1 |

##### 转换 1 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `edbbdc92-40e2-6df7-fe55-d481ed13c1d1`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

##### 转换 2 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `b67a22fb-4400-69ac-4e20-e1af3ec9b520`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`

### State_System0_PanicFlee

- 位置 `Root.State_System0_PanicFlee`，状态 ID `e8299cc7-4334-895f-a60f-d3ab4a175b30`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `Any`，权重 `1`

#### 进入条件

1. **EGA_StateTreeCondition_CheckBrainFloat** · `/Script/EmbodiedGameAgent.EGA_StateTreeCondition_CheckBrainFloat`
   - 节点 ID `7778022e-4956-71ba-335c-6aa3a1e36742`，实例结构 `EGA_StateTreeCondition_CheckBrainFloatInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `Actor` = `None`，`Metric` = `ParameterValue`，`LeftValue` = `0.000000`，`Operator` = `GreaterOrEqual`，`Threshold` = `85.000000`，`SubjectKey` = `None`，`bInvert` = `False`
2. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `97809a27-486d-e016-280c-fc90c202f35e`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`
3. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `13f6643c-4610-13ff-a0bd-018e639b6a3a`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
4. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `6aa530c3-4c65-1d48-efae-11a61f4c16a8`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
5. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `1542122e-413c-4657-55c8-a39b7478cab7`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
6. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `ecf01eb8-460e-0b78-9acb-a18718190913`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnTick` | `GotoState` | `Root.State_ActiveDialogue` | `Critical` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 2 | `OnTick` | `None` | — | `Critical` | 是 | 关闭（0 + 0） | `Default` | — | 6 |

##### 转换 1 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `9e0d27d5-4367-45a5-be6c-76ad7c038b9b`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

##### 转换 2 的条件

1. **EGA_StateTreeCondition_CheckBrainFloat** · `/Script/EmbodiedGameAgent.EGA_StateTreeCondition_CheckBrainFloat`
   - 节点 ID `5c78c933-469f-620e-6c96-e681a42aff5f`，实例结构 `EGA_StateTreeCondition_CheckBrainFloatInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `Actor` = `None`，`Metric` = `ParameterValue`，`LeftValue` = `0.000000`，`Operator` = `GreaterOrEqual`，`Threshold` = `85.000000`，`SubjectKey` = `None`，`bInvert` = `False`
2. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `5a65e26c-4e9c-075e-b012-d49d661439be`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`
3. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `994d3bb7-4551-bb1b-60de-6887f7465933`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
4. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `217e3d7f-47ee-1765-71d7-43a96084689e`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
5. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `cbb9df29-4484-79d9-5535-de99ad727701`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
6. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `6752b4ee-40e7-806d-94f8-6a92ca5a5891`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`

### Panic_ResolveAndMove

- 位置 `Root.State_System0_PanicFlee.Panic_ResolveAndMove`，状态 ID `535dcf35-460c-baa9-22ac-9d8c24e3f7e4`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `All`，权重 `1`

#### 任务

1. **ResolveIntentTarget** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_ResolveIntentTarget`
   - 节点 ID `f2583777-4411-8589-8762-1ba1647d1a99`，实例结构 `EGA_StateTreeTask_ResolveIntentTargetInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `Actor` = `None`，`TargetLookupKey` = `Flee`，`SearchRadiusCm` = `2400.000000`，`FleeDistanceCm` = `1100.000000`，`ResolvedTargetActor` = `None`，`ResolvedTargetLocation` = `(X=0.000000,Y=0.000000,Z=0.000000)`，`bFoundTarget` = `False`
2. **MoveToTarget** · `/Script/GameplayStateTreeModule.StateTreeMoveToTask`
   - 节点 ID `f0392b31-4c1f-0242-ed97-1b8d269e016f`，实例结构 `StateTreeMoveToTaskInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bSavedShouldCallTick` = `False`，`bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `AIController` = `None`，`Destination` = `(X=0.000000,Y=0.000000,Z=0.000000)`，`TargetActor` = `None`，`AcceptableRadius` = `120.000000`，`DestinationMoveTolerance` = `0.000000`，`FilterClass` = `None`，`bAllowStrafe` = `False`，`bAllowPartialPath` = `True`，`bTrackMovingGoal` = `False`，`bRequireNavigableEndLocation` = `False`，`bProjectGoalLocation` = `True`，`bReachTestIncludesAgentRadius` = `True`，`bReachTestIncludesGoalRadius` = `True`，`MoveToTask` = `None`，`TaskOwner` = `None`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnStateCompleted` | `GotoState` | `Root.State_System0_PanicFlee.Panic_CrouchAndWait` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 0 |

### Panic_CrouchAndWait

- 位置 `Root.State_System0_PanicFlee.Panic_CrouchAndWait`，状态 ID `26a21ced-461f-79df-e463-63b579682990`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `All`，权重 `1`

#### 任务

1. **PanicFleeAction** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_ExecuteSocialOrCombatAction`
   - 节点 ID `57a017da-4808-75ec-49fe-f4868736769e`，实例结构 `EGA_StateTreeTask_ExecuteSocialOrCombatActionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `Actor` = `None`，`ActionMode` = `FleeFromThreat`，`TargetActor` = `None`，`ExecutedActionSummary` = ""，`bActionSucceeded` = `False`
2. **PanicHoldWait** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_WaitDuration`
   - 节点 ID `d62c9c66-4027-128c-4e5b-7a914ec91b0f`，实例结构 `EGA_StateTreeTask_WaitDurationInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `DurationSeconds` = `5.000000`，`RandomDeviationSeconds` = `0.000000`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnStateCompleted` | `GotoState` | `Root.State_DailyAutonomousLife` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 0 |

### State_IgnoreQuarantine

- 位置 `Root.State_IgnoreQuarantine`，状态 ID `bab1f1ef-4fa6-d976-ea05-c99d3bd2781f`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `All`，权重 `1`

#### 进入条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `8556c8da-40e1-9c38-e595-e9909a3f6deb`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`
2. **EGA_StateTreeCondition_CheckBrainFloat** · `/Script/EmbodiedGameAgent.EGA_StateTreeCondition_CheckBrainFloat`
   - 节点 ID `eaaca19c-48b5-42e1-28f1-938b076916f3`，实例结构 `EGA_StateTreeCondition_CheckBrainFloatInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `Actor` = `None`，`Metric` = `ParameterValue`，`LeftValue` = `0.000000`，`Operator` = `Less`，`Threshold` = `80.000000`，`SubjectKey` = `None`，`bInvert` = `False`

#### 任务

1. **ColdShoulder** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_ExecuteSocialOrCombatAction`
   - 节点 ID `a5b79f7c-40d5-274c-b3db-d780a5611e53`，实例结构 `EGA_StateTreeTask_ExecuteSocialOrCombatActionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `Actor` = `None`，`ActionMode` = `IgnorePlayerColdShoulder`，`TargetActor` = `None`，`ExecutedActionSummary` = ""，`bActionSucceeded` = `False`
2. **IgnoreHoldWait** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_WaitDuration`
   - 节点 ID `6b13b994-4290-5e10-10af-c88764ba15ca`，实例结构 `EGA_StateTreeTask_WaitDurationInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `DurationSeconds` = `5.000000`，`RandomDeviationSeconds` = `0.000000`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnTick` | `GotoState` | `Root.State_ActiveDialogue` | `High` | 是 | 关闭（0 + 0） | `Default` | — | 2 |
| 2 | `OnTick` | `GotoState` | `Root.State_DailyAutonomousLife` | `High` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 3 | `OnStateCompleted` | `GotoState` | `Root.State_DailyAutonomousLife` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 0 |

##### 转换 1 的条件

1. **EGA_StateTreeCondition_CheckBrainFloat** · `/Script/EmbodiedGameAgent.EGA_StateTreeCondition_CheckBrainFloat`
   - 节点 ID `477db7ff-45c2-1118-ac09-6a82c3222fec`，实例结构 `EGA_StateTreeCondition_CheckBrainFloatInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `Actor` = `None`，`Metric` = `ParameterValue`，`LeftValue` = `0.000000`，`Operator` = `GreaterOrEqual`，`Threshold` = `80.000000`，`SubjectKey` = `None`，`bInvert` = `False`
2. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `223b9cba-46d6-ccb4-f20a-e09eb07de931`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

##### 转换 2 的条件

1. **EGA_StateTreeCondition_CheckBrainFloat** · `/Script/EmbodiedGameAgent.EGA_StateTreeCondition_CheckBrainFloat`
   - 节点 ID `13a2f07a-4f01-0e14-a7f8-d28183f52df7`，实例结构 `EGA_StateTreeCondition_CheckBrainFloatInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `Actor` = `None`，`Metric` = `ParameterValue`，`LeftValue` = `0.000000`，`Operator` = `GreaterOrEqual`，`Threshold` = `80.000000`，`SubjectKey` = `None`，`bInvert` = `False`

### State_ExecuteActionPlan

- 位置 `Root.State_ExecuteActionPlan`，状态 ID `b74a476e-42de-a593-3fed-0f81a22d5906`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `Any`，权重 `1`

#### 进入条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `b1bc09fe-49b4-76b0-bab6-b2ab9f05f97c`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`
2. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `fb33b42f-4ac3-87d1-a6f5-349ec7137200`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`

#### 任务

1. **ExecuteActionPlanQueue** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_ExecuteActionQueue`
   - 节点 ID `fb0b4348-4730-d327-79f2-c1b9ac5e640b`，实例结构 `EGA_StateTreeTask_ExecuteActionQueueInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `Actor` = `None`，`LastCompletedActionName` = ""，`LastFailureReason` = ""，`bPlanSucceeded` = `False`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnTick` | `GotoState` | `Root.State_ActiveDialogue` | `Medium` | 是 | 关闭（0 + 0） | `Default` | — | 2 |
| 2 | `OnStateCompleted` | `GotoState` | `Root.State_AwaitingDeliberation` | `High` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 3 | `OnStateCompleted` | `GotoState` | `Root.State_ActiveDialogue` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 4 | `OnStateCompleted` | `GotoState` | `Root.State_DailyAutonomousLife` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 0 |

##### 转换 1 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `83aee9e1-408b-64e6-0ee2-03b4961fefbd`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`
2. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `ed747cad-4861-9b9d-9b10-e6882f597ed9`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`

##### 转换 2 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `c85cd06c-4d86-f50d-cf50-94a64d7f0aa9`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

##### 转换 3 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `0fa00599-4241-108b-9ef0-58aed3be3733`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

### State_ActiveDialogue

- 位置 `Root.State_ActiveDialogue`，状态 ID `8e8d1011-4ec5-3f99-6a4c-3db3279ffac1`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `Any`，权重 `1`

#### 进入条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `c426c6c1-4fce-f552-f3e8-e5bb25966e69`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`
2. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `db1fdb59-4c32-554f-1dba-83836d72fba5`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
3. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `29a59fb4-4552-0f3a-2f9b-fe82ef12ad26`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`

#### 任务

1. **FocusAndStopDialogue** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_SetFocusAndStop`
   - 节点 ID `b9ec1ad7-4f38-4cb7-4f65-d7bd9b136966`，实例结构 `EGA_StateTreeTask_SetFocusAndStopInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `Actor` = `None`，`FocusTargetActor` = `None`，`bAutoResolveFocusTarget` = `True`，`bStopMovement` = `True`，`bClearFocusOnExit` = `True`，`bFinishImmediately` = `False`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnTick` | `GotoState` | `Root.State_ExecuteActionPlan` | `High` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 2 | `OnTick` | `GotoState` | `Root.State_AwaitingDeliberation` | `High` | 是 | 关闭（0 + 0） | `Default` | — | 2 |
| 3 | `OnTick` | `GotoState` | `Root.State_DailyAutonomousLife` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 1 |

##### 转换 1 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `6dc43336-41ab-8ae4-40a0-a9a33c2a1e44`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

##### 转换 2 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `59a26e32-49ab-d035-c1b6-a0b0a842d43b`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
2. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `2c0007d6-48c3-602e-063d-b69bb4ec6190`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

##### 转换 3 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `3adc7f16-4cbb-1b0d-2452-e2a13fb76106`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`

### State_AwaitingDeliberation

- 位置 `Root.State_AwaitingDeliberation`，状态 ID `915e4fbe-495b-d1bc-9bf5-adbc81ad6e42`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `Any`，权重 `1`

#### 进入条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `d3e33fee-4bbf-a4c8-fd93-f880c5437ae4`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`
2. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `208360f8-4a12-a3a6-33eb-3a8ce95a00b8`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
3. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `98c693ef-475b-0869-f973-c8bc3cfa7c8f`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`

#### 任务

1. **AwaitDeliberationInPlace** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_AwaitDeliberation`
   - 节点 ID `2675430d-493d-421e-d931-53881f6084fc`，实例结构 `EGA_StateTreeTask_AwaitDeliberationInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `Actor` = `None`，`MaxWatchdogSeconds` = `25.000000`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnTick` | `GotoState` | `Root.State_ActiveDialogue` | `High` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 2 | `OnTick` | `GotoState` | `Root.State_ExecuteActionPlan` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 2 |
| 3 | `OnStateCompleted` | `GotoState` | `Root.State_ActiveDialogue` | `High` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 4 | `OnStateCompleted` | `GotoState` | `Root.State_ExecuteActionPlan` | `High` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 5 | `OnStateCompleted` | `GotoState` | `Root.State_DailyAutonomousLife` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 0 |

##### 转换 1 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `608fd520-4249-11e4-c4f6-c593ef1d5866`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

##### 转换 2 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `8e452f5a-453b-ec77-0fbc-b4ac7ecb87c1`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
2. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `071f486f-47e2-af56-bb24-d1a733b56475`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

##### 转换 3 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `7be4a5d4-45fb-dfd0-a2f7-0b9afa43c962`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

##### 转换 4 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `fa6cf9d7-4bee-51c8-6ee3-19adc99efb67`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

### State_DailyAutonomousLife

- 位置 `Root.State_DailyAutonomousLife`，状态 ID `ed0cc899-4c5a-42ca-c28c-8c81665c17ee`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenWithHighestUtility`，任务完成策略 `Any`，权重 `1`
- 自定义 Tick `0.15000000596046448`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnTick` | `GotoState` | `Root.State_ActiveDialogue` | `Medium` | 是 | 关闭（0 + 0） | `Default` | — | 2 |
| 2 | `OnTick` | `GotoState` | `Root.State_AwaitingDeliberation` | `Medium` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 3 | `OnTick` | `GotoState` | `Root.State_ExecuteActionPlan` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 1 |

##### 转换 1 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `7dadccbb-49b8-2e64-969b-2eb9de82d3dd`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`
2. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `382ebe34-4de9-52f4-b37d-59909d49750c`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`

##### 转换 2 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `0c91b833-4c39-6b56-3d4d-4183132e7d5c`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

##### 转换 3 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `9fd972be-4616-263b-b5ca-d9adcdd542bf`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

### State_ExecuteTomorrowGoal

- 位置 `Root.State_DailyAutonomousLife.State_ExecuteTomorrowGoal`，状态 ID `c1d4ea5e-420f-299c-6ada-0d8c34379c66`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `Any`，权重 `1`

#### 进入条件

1. **EGA_StateTreeCondition_HasAutonomousGoal** · `/Script/EmbodiedGameAgent.EGA_StateTreeCondition_HasAutonomousGoal`
   - 节点 ID `70c6a1bf-4bc5-3992-2888-17afb501061a`，实例结构 `EGA_StateTreeCondition_HasAutonomousGoalInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `Actor` = `None`，`ExpectedGoalTag` = `()`，`BoundGoalTag` = `()`，`bInvert` = `False`
2. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `81a9cc41-40f3-6ef6-6cc7-c1b02765d91e`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
3. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `7e9576f9-4de1-b23d-6d3c-b4b3d3120416`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`

#### 任务

1. **EnqueueTomorrowGoalPlan** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_EnqueueTomorrowGoalPlan`
   - 节点 ID `7f9d00af-4fcd-558c-268c-cb93485fc33a`，实例结构 `EGA_StateTreeTask_EnqueueTomorrowGoalPlanInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `Actor` = `None`，`EnqueuedGoalTag` = `()`

#### 效用评分

1. **Utility_TomorrowGoal** · `/Script/EmbodiedGameAgent.EGA_StateTreeConsideration_DailyLifeUtility`
   - 节点 ID `3ecf5a20-4ff6-d437-5b96-7c8639f7e913`，实例结构 `EGA_StateTreeConsideration_DailyLifeUtilityInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`
   - 实例默认值 `Actor` = `None`，`Axis` = `AutonomousTomorrowGoal`，`MinGossipMemoryImportance` = `60.000000`，`GossipPeerSearchRadiusCm` = `5000.000000`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnStateSucceeded` | `GotoState` | `Root.State_ExecuteActionPlan` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 0 |
| 2 | `OnStateFailed` | `GotoState` | `Root.State_DailyAutonomousLife` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 0 |

### State_WorkAtStation

- 位置 `Root.State_DailyAutonomousLife.State_WorkAtStation`，状态 ID `24a43e2c-4b42-f23e-f443-61bf4c6694af`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `Any`，权重 `1`
- 局部参数 `RoutineStationActor`，类型 `Object`，默认值 `None`，参数 ID `452edec2-420f-84eb-d6ba-c4ba468a1da2`

#### 进入条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `edf218c6-44d4-6a9c-876b-47b27952cf5b`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`
2. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `98263758-4904-f31c-d8e6-a0ad149872b3`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
3. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `420fd15e-4027-3f0b-ffde-cd80979cafe8`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`
4. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `166533f3-4a5a-2b19-01af-d2a0d9a2aad7`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `False`

#### 效用评分

1. **Utility_WorkAtStation** · `/Script/EmbodiedGameAgent.EGA_StateTreeConsideration_DailyLifeUtility`
   - 节点 ID `abacf14e-4b08-18c4-cd75-539db43330d8`，实例结构 `EGA_StateTreeConsideration_DailyLifeUtilityInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`
   - 实例默认值 `Actor` = `None`，`Axis` = `WorkAtAssignedStation`，`MinGossipMemoryImportance` = `60.000000`，`GossipPeerSearchRadiusCm` = `5000.000000`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnTick` | `GotoState` | `Root.State_DailyAutonomousLife.State_RestOrEat` | `High` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 2 | `OnTick` | `GotoState` | `Root.State_DailyAutonomousLife.State_RestOrEat` | `High` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 3 | `OnTick` | `GotoState` | `Root.State_DailyAutonomousLife` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 4 | `OnTick` | `GotoState` | `Root.State_DailyAutonomousLife` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 1 |

##### 转换 1 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `aafcdc02-40cd-3c3d-51c2-f6b96fc4cb02`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

##### 转换 2 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `8ddf6867-430f-904d-50fd-54a4d225c03b`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

##### 转换 3 的条件

1. **EGA_StateTreeCondition_HasAutonomousGoal** · `/Script/EmbodiedGameAgent.EGA_StateTreeCondition_HasAutonomousGoal`
   - 节点 ID `fb4dddc4-48dd-e29b-a717-d2b6c840b5d5`，实例结构 `EGA_StateTreeCondition_HasAutonomousGoalInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `Actor` = `None`，`ExpectedGoalTag` = `()`，`BoundGoalTag` = `()`，`bInvert` = `False`

##### 转换 4 的条件

1. **StateTreeCompareBoolCondition** · `/Script/StateTreeModule.StateTreeCompareBoolCondition`
   - 节点 ID `0ad21015-4375-5ed0-ecc4-aea93dd4d909`，实例结构 `StateTreeCompareBoolConditionInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bInvert` = `False`，`Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `bLeft` = `False`，`bRight` = `True`

### Work_MoveToStation

- 位置 `Root.State_DailyAutonomousLife.State_WorkAtStation.Work_MoveToStation`，状态 ID `15c36550-411a-6fc1-49ad-8eaa3e636ead`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `All`，权重 `1`

#### 任务

1. **ResolveIntentTarget** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_ResolveIntentTarget`
   - 节点 ID `57e20744-4dc4-8cb2-1e5a-849ba133ccee`，实例结构 `EGA_StateTreeTask_ResolveIntentTargetInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `Actor` = `None`，`TargetLookupKey` = `WorkStation`，`SearchRadiusCm` = `4000.000000`，`FleeDistanceCm` = `1100.000000`，`ResolvedTargetActor` = `None`，`ResolvedTargetLocation` = `(X=0.000000,Y=0.000000,Z=0.000000)`，`bFoundTarget` = `False`
2. **MoveToTarget** · `/Script/GameplayStateTreeModule.StateTreeMoveToTask`
   - 节点 ID `39f3ee99-4861-33f3-3e92-16903c7f784e`，实例结构 `StateTreeMoveToTaskInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bSavedShouldCallTick` = `False`，`bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `AIController` = `None`，`Destination` = `(X=0.000000,Y=0.000000,Z=0.000000)`，`TargetActor` = `None`，`AcceptableRadius` = `120.000000`，`DestinationMoveTolerance` = `0.000000`，`FilterClass` = `None`，`bAllowStrafe` = `False`，`bAllowPartialPath` = `True`，`bTrackMovingGoal` = `False`，`bRequireNavigableEndLocation` = `False`，`bProjectGoalLocation` = `True`，`bReachTestIncludesAgentRadius` = `True`，`bReachTestIncludesGoalRadius` = `True`，`MoveToTask` = `None`，`TaskOwner` = `None`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnStateSucceeded` | `GotoState` | `Root.State_DailyAutonomousLife.State_WorkAtStation.Work_OccupyStation` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 0 |
| 2 | `OnStateFailed` | `GotoState` | `Root.State_DailyAutonomousLife.State_RestOrEat` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 0 |

### Work_OccupyStation

- 位置 `Root.State_DailyAutonomousLife.State_WorkAtStation.Work_OccupyStation`，状态 ID `302c91c9-4494-09fa-f4b2-089096bfb3c3`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `Any`，权重 `1`

#### 任务

1. **OccupyWorkStation** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_WorkSmartObjectStation`
   - 节点 ID `b3722556-487f-b8be-3e4f-cbad908cb95c`，实例结构 `EGA_StateTreeTask_WorkSmartObjectStationInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `Actor` = `None`，`StationActor` = `None`，`PreferredStationId` = `None`，`MaxOccupyDistanceCm` = `350.000000`，`WorkDurationSeconds` = `0.000000`，`bCompleteImmediately` = `False`，`OccupiedStationActor` = `None`，`bIsOccupyingStation` = `False`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnStateCompleted` | `GotoState` | `Root.State_DailyAutonomousLife` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 0 |

### State_SocialGossipWalk

- 位置 `Root.State_DailyAutonomousLife.State_SocialGossipWalk`，状态 ID `ca17447e-4a4a-eb33-c511-bbad3e885761`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `Any`，权重 `1`

#### 任务

1. **SocialGossipWalk** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_SocialGossipWalk`
   - 节点 ID `52fb781e-44c6-2985-7c72-e5aa91d80f06`，实例结构 `EGA_StateTreeTask_SocialGossipWalkInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `Actor` = `None`，`MinGossipImportance` = `60.000000`，`PeerSearchRadiusCm` = `5000.000000`，`AcceptableRadiusCm` = `180.000000`，`CooldownSeconds` = `12.000000`，`TargetPeerActor` = `None`，`TransferredMemoryCount` = `0`

#### 效用评分

1. **Utility_SocialGossipWalk** · `/Script/EmbodiedGameAgent.EGA_StateTreeConsideration_DailyLifeUtility`
   - 节点 ID `3d3a9018-41e5-a7de-5ade-f688437e237b`，实例结构 `EGA_StateTreeConsideration_DailyLifeUtilityInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`
   - 实例默认值 `Actor` = `None`，`Axis` = `SocialGossipWalk`，`MinGossipMemoryImportance` = `60.000000`，`GossipPeerSearchRadiusCm` = `5000.000000`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnStateCompleted` | `GotoState` | `Root.State_DailyAutonomousLife` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 0 |

### State_RestOrEat

- 位置 `Root.State_DailyAutonomousLife.State_RestOrEat`，状态 ID `582e7dc9-451b-61f2-afc0-59a940e4d75b`
- 类型 `State`，启用 是，选择方式 `TrySelectChildrenInOrder`，任务完成策略 `All`，权重 `1`

#### 任务

1. **RestStopAndClearFocus** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_SetFocusAndStop`
   - 节点 ID `e13f2a33-49e5-de5c-6df5-d984c936f826`，实例结构 `EGA_StateTreeTask_SetFocusAndStopInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `Actor` = `None`，`FocusTargetActor` = `None`，`bAutoResolveFocusTarget` = `False`，`bStopMovement` = `True`，`bClearFocusOnExit` = `True`，`bFinishImmediately` = `True`
2. **RestCycleWait** · `/Script/EmbodiedGameAgent.EGA_StateTreeTask_WaitDuration`
   - 节点 ID `2132bd60-4824-6ecf-3fee-7c82e60179c7`，实例结构 `EGA_StateTreeTask_WaitDurationInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `bTaskEnabled` = `True`，`bHasTaskCompletionDelegateDispatcher` = `False`，`TransitionHandlingPriority` = `Normal`，`bConsideredForCompletion` = `True`，`bCanEditConsideredForCompletion` = `True`
   - 实例默认值 `DurationSeconds` = `3.000000`，`RandomDeviationSeconds` = `0.400000`

#### 效用评分

1. **Utility_RestOrIdleWatch** · `/Script/EmbodiedGameAgent.EGA_StateTreeConsideration_DailyLifeUtility`
   - 节点 ID `0998f5ca-49c6-552c-0417-b686aad3e78e`，实例结构 `EGA_StateTreeConsideration_DailyLifeUtilityInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`
   - 实例默认值 `Actor` = `None`，`Axis` = `RestOrIdleWatch`，`MinGossipMemoryImportance` = `60.000000`，`GossipPeerSearchRadiusCm` = `5000.000000`

#### 转换

| 序号 | 触发 | 类型 | 目标状态 | 优先级 | 启用 | 延迟（基础 + 随机幅度，秒） | 目标重入 | 事件 / 载荷 | 条件数 |
| ---: | --- | --- | --- | --- | --- | --- | --- | --- | ---: |
| 1 | `OnTick` | `GotoState` | `Root.State_DailyAutonomousLife` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 1 |
| 2 | `OnStateCompleted` | `GotoState` | `Root.State_DailyAutonomousLife` | `Normal` | 是 | 关闭（0 + 0） | `Default` | — | 0 |

##### 转换 1 的条件

1. **EGA_StateTreeCondition_HasAutonomousGoal** · `/Script/EmbodiedGameAgent.EGA_StateTreeCondition_HasAutonomousGoal`
   - 节点 ID `8eaaa073-44b7-9586-338b-c79a2bc7aaea`，实例结构 `EGA_StateTreeCondition_HasAutonomousGoalInstanceData`
   - 表达式 `And`，缩进 `0`
   - 节点设置 `Operand` = `And`，`DeltaIndent` = `0`，`EvaluationMode` = `Evaluated`
   - 实例默认值 `Actor` = `None`，`ExpectedGoalTag` = `()`，`BoundGoalTag` = `()`，`bInvert` = `False`

## 属性绑定

节点编号与上面的列表一致，转换条件通过状态名、转换编号和条件编号定位。

| 序号 | 来源节点 | 来源字段 | 目标节点 | 目标字段 |
| ---: | --- | --- | --- | --- |
| 1 | 全局求值器 1 / BrainEval | `bIsIncapacitated` | State_Incapacitated / 进入条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 2 | 全局求值器 1 / BrainEval | `bIsIncapacitated` | State_Incapacitated / 转换 1 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 3 | 全局求值器 1 / BrainEval | `bIsIncapacitated` | State_Incapacitated / 转换 2 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 4 | 全局求值器 1 / BrainEval | `FearScore` | State_System0_PanicFlee / 进入条件 1 / EGA_StateTreeCondition_CheckBrainFloat | `LeftValue` |
| 5 | 全局求值器 1 / BrainEval | `bHasVisibleThreat` | State_System0_PanicFlee / 进入条件 2 / StateTreeCompareBoolCondition | `bLeft` |
| 6 | 全局求值器 1 / BrainEval | `bIsInActiveDialogue` | State_System0_PanicFlee / 进入条件 3 / StateTreeCompareBoolCondition | `bLeft` |
| 7 | 全局求值器 1 / BrainEval | `bIsInCombat` | State_System0_PanicFlee / 进入条件 4 / StateTreeCompareBoolCondition | `bLeft` |
| 8 | 全局求值器 1 / BrainEval | `bIsTownGuard` | State_System0_PanicFlee / 进入条件 5 / StateTreeCompareBoolCondition | `bLeft` |
| 9 | 全局求值器 1 / BrainEval | `bIsIncapacitated` | State_System0_PanicFlee / 进入条件 6 / StateTreeCompareBoolCondition | `bLeft` |
| 10 | 全局求值器 1 / BrainEval | `bIsInActiveDialogue` | State_System0_PanicFlee / 转换 1 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 11 | 全局求值器 1 / BrainEval | `FearScore` | State_System0_PanicFlee / 转换 2 / 条件 1 / EGA_StateTreeCondition_CheckBrainFloat | `LeftValue` |
| 12 | 全局求值器 1 / BrainEval | `bHasVisibleThreat` | State_System0_PanicFlee / 转换 2 / 条件 2 / StateTreeCompareBoolCondition | `bLeft` |
| 13 | 全局求值器 1 / BrainEval | `bIsInActiveDialogue` | State_System0_PanicFlee / 转换 2 / 条件 3 / StateTreeCompareBoolCondition | `bLeft` |
| 14 | 全局求值器 1 / BrainEval | `bIsInCombat` | State_System0_PanicFlee / 转换 2 / 条件 4 / StateTreeCompareBoolCondition | `bLeft` |
| 15 | 全局求值器 1 / BrainEval | `bIsTownGuard` | State_System0_PanicFlee / 转换 2 / 条件 5 / StateTreeCompareBoolCondition | `bLeft` |
| 16 | 全局求值器 1 / BrainEval | `bIsIncapacitated` | State_System0_PanicFlee / 转换 2 / 条件 6 / StateTreeCompareBoolCondition | `bLeft` |
| 17 | Panic_ResolveAndMove / 任务 1 / ResolveIntentTarget | `ResolvedTargetLocation` | Panic_ResolveAndMove / 任务 2 / MoveToTarget | `Destination` |
| 18 | 全局求值器 1 / BrainEval | `ThreatActor` | Panic_CrouchAndWait / 任务 1 / PanicFleeAction | `TargetActor` |
| 19 | 全局求值器 1 / BrainEval | `bIsSubjectIgnored` | State_IgnoreQuarantine / 进入条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 20 | 全局求值器 1 / BrainEval | `FearScore` | State_IgnoreQuarantine / 进入条件 2 / EGA_StateTreeCondition_CheckBrainFloat | `LeftValue` |
| 21 | 全局求值器 1 / BrainEval | `SubjectTargetActor` | State_IgnoreQuarantine / 任务 1 / ColdShoulder | `TargetActor` |
| 22 | 全局求值器 1 / BrainEval | `FearScore` | State_IgnoreQuarantine / 转换 1 / 条件 1 / EGA_StateTreeCondition_CheckBrainFloat | `LeftValue` |
| 23 | 全局求值器 1 / BrainEval | `bIsInActiveConversation` | State_IgnoreQuarantine / 转换 1 / 条件 2 / StateTreeCompareBoolCondition | `bLeft` |
| 24 | 全局求值器 1 / BrainEval | `FearScore` | State_IgnoreQuarantine / 转换 2 / 条件 1 / EGA_StateTreeCondition_CheckBrainFloat | `LeftValue` |
| 25 | 全局求值器 1 / BrainEval | `bHasPendingActionPlan` | State_ExecuteActionPlan / 进入条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 26 | 全局求值器 1 / BrainEval | `bIsIncapacitated` | State_ExecuteActionPlan / 进入条件 2 / StateTreeCompareBoolCondition | `bLeft` |
| 27 | 全局求值器 1 / BrainEval | `bIsInActiveConversation` | State_ExecuteActionPlan / 转换 1 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 28 | 全局求值器 1 / BrainEval | `bHasRunningHighPriorityActionPlan` | State_ExecuteActionPlan / 转换 1 / 条件 2 / StateTreeCompareBoolCondition | `bLeft` |
| 29 | 全局求值器 1 / BrainEval | `bIsAwaitingDeliberation` | State_ExecuteActionPlan / 转换 2 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 30 | 全局求值器 1 / BrainEval | `bIsInActiveConversation` | State_ExecuteActionPlan / 转换 3 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 31 | 全局求值器 1 / BrainEval | `bIsInActiveConversation` | State_ActiveDialogue / 进入条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 32 | 全局求值器 1 / BrainEval | `bIsIncapacitated` | State_ActiveDialogue / 进入条件 2 / StateTreeCompareBoolCondition | `bLeft` |
| 33 | 全局求值器 1 / BrainEval | `bHasPendingActionPlan` | State_ActiveDialogue / 进入条件 3 / StateTreeCompareBoolCondition | `bLeft` |
| 34 | 全局求值器 1 / BrainEval | `DialogueInterlocutorActor` | State_ActiveDialogue / 任务 1 / FocusAndStopDialogue | `FocusTargetActor` |
| 35 | 全局求值器 1 / BrainEval | `bHasPendingActionPlan` | State_ActiveDialogue / 转换 1 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 36 | 全局求值器 1 / BrainEval | `bIsInActiveConversation` | State_ActiveDialogue / 转换 2 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 37 | 全局求值器 1 / BrainEval | `bIsAwaitingDeliberation` | State_ActiveDialogue / 转换 2 / 条件 2 / StateTreeCompareBoolCondition | `bLeft` |
| 38 | 全局求值器 1 / BrainEval | `bIsInActiveConversation` | State_ActiveDialogue / 转换 3 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 39 | 全局求值器 1 / BrainEval | `bIsAwaitingDeliberation` | State_AwaitingDeliberation / 进入条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 40 | 全局求值器 1 / BrainEval | `bIsInActiveConversation` | State_AwaitingDeliberation / 进入条件 2 / StateTreeCompareBoolCondition | `bLeft` |
| 41 | 全局求值器 1 / BrainEval | `bIsIncapacitated` | State_AwaitingDeliberation / 进入条件 3 / StateTreeCompareBoolCondition | `bLeft` |
| 42 | 全局求值器 1 / BrainEval | `bIsInActiveConversation` | State_AwaitingDeliberation / 转换 1 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 43 | 全局求值器 1 / BrainEval | `bIsAwaitingDeliberation` | State_AwaitingDeliberation / 转换 2 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 44 | 全局求值器 1 / BrainEval | `bHasPendingActionPlan` | State_AwaitingDeliberation / 转换 2 / 条件 2 / StateTreeCompareBoolCondition | `bLeft` |
| 45 | 全局求值器 1 / BrainEval | `bIsInActiveConversation` | State_AwaitingDeliberation / 转换 3 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 46 | 全局求值器 1 / BrainEval | `bHasPendingActionPlan` | State_AwaitingDeliberation / 转换 4 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 47 | 全局求值器 1 / BrainEval | `bIsInActiveConversation` | State_DailyAutonomousLife / 转换 1 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 48 | 全局求值器 1 / BrainEval | `bHasPendingActionPlan` | State_DailyAutonomousLife / 转换 1 / 条件 2 / StateTreeCompareBoolCondition | `bLeft` |
| 49 | 全局求值器 1 / BrainEval | `bIsAwaitingDeliberation` | State_DailyAutonomousLife / 转换 2 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 50 | 全局求值器 1 / BrainEval | `bHasPendingActionPlan` | State_DailyAutonomousLife / 转换 3 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 51 | 全局求值器 1 / BrainEval | `AutonomousGoalTag` | State_ExecuteTomorrowGoal / 进入条件 1 / EGA_StateTreeCondition_HasAutonomousGoal | `BoundGoalTag` |
| 52 | 全局求值器 1 / BrainEval | `bIsIncapacitated` | State_ExecuteTomorrowGoal / 进入条件 2 / StateTreeCompareBoolCondition | `bLeft` |
| 53 | 全局求值器 1 / BrainEval | `bIsInCombat` | State_ExecuteTomorrowGoal / 进入条件 3 / StateTreeCompareBoolCondition | `bLeft` |
| 54 | 全局求值器 1 / BrainEval | `bHasAssignedWorkStation` | State_WorkAtStation / 进入条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 55 | 全局求值器 1 / BrainEval | `bIsIncapacitated` | State_WorkAtStation / 进入条件 2 / StateTreeCompareBoolCondition | `bLeft` |
| 56 | 全局求值器 1 / BrainEval | `bIsInCombat` | State_WorkAtStation / 进入条件 3 / StateTreeCompareBoolCondition | `bLeft` |
| 57 | 全局求值器 1 / BrainEval | `bHasOpenAgentTask` | State_WorkAtStation / 进入条件 4 / StateTreeCompareBoolCondition | `bLeft` |
| 58 | 全局求值器 1 / BrainEval | `bIsIncapacitated` | State_WorkAtStation / 转换 1 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 59 | 全局求值器 1 / BrainEval | `bIsInCombat` | State_WorkAtStation / 转换 2 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 60 | 全局求值器 1 / BrainEval | `AutonomousGoalTag` | State_WorkAtStation / 转换 3 / 条件 1 / EGA_StateTreeCondition_HasAutonomousGoal | `BoundGoalTag` |
| 61 | 全局求值器 1 / BrainEval | `bIsLateNightRestHours` | State_WorkAtStation / 转换 4 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 62 | Work_MoveToStation / 任务 1 / ResolveIntentTarget | `ResolvedTargetLocation` | Work_MoveToStation / 任务 2 / MoveToTarget | `Destination` |
| 63 | State_WorkAtStation / 状态参数 | `RoutineStationActor` | Work_MoveToStation / 任务 1 / ResolveIntentTarget | `ResolvedTargetActor` |
| 64 | State_WorkAtStation / 状态参数 | `RoutineStationActor` | Work_OccupyStation / 任务 1 / OccupyWorkStation | `StationActor` |
| 65 | 全局求值器 1 / BrainEval | `AutonomousGoalTag` | State_RestOrEat / 转换 1 / 条件 1 / EGA_StateTreeCondition_HasAutonomousGoal | `BoundGoalTag` |
| 66 | 全局求值器 1 / BrainEval | `bIsIncapacitated` | Root / 转换 1 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 67 | 全局求值器 1 / BrainEval | `FearScore` | Root / 转换 2 / 条件 1 / EGA_StateTreeCondition_CheckBrainFloat | `LeftValue` |
| 68 | 全局求值器 1 / BrainEval | `bHasVisibleThreat` | Root / 转换 2 / 条件 2 / StateTreeCompareBoolCondition | `bLeft` |
| 69 | 全局求值器 1 / BrainEval | `bIsInActiveDialogue` | Root / 转换 2 / 条件 3 / StateTreeCompareBoolCondition | `bLeft` |
| 70 | 全局求值器 1 / BrainEval | `bIsInCombat` | Root / 转换 2 / 条件 4 / StateTreeCompareBoolCondition | `bLeft` |
| 71 | 全局求值器 1 / BrainEval | `bIsTownGuard` | Root / 转换 2 / 条件 5 / StateTreeCompareBoolCondition | `bLeft` |
| 72 | 全局求值器 1 / BrainEval | `bIsIncapacitated` | Root / 转换 2 / 条件 6 / StateTreeCompareBoolCondition | `bLeft` |
| 73 | 全局求值器 1 / BrainEval | `bHasVisibleThreat` | Root / 转换 4 / 条件 1 / StateTreeCompareBoolCondition | `bLeft` |
| 74 | 全局求值器 1 / BrainEval | `FearScore` | Root / 转换 4 / 条件 2 / EGA_StateTreeCondition_CheckBrainFloat | `LeftValue` |

## 源码入口

- [EGA_StateTreeTasks.h](Source/EmbodiedGameAgent/Public/AI/EGA_StateTreeTasks.h) 定义 EGA 求值器、任务、条件和效用评分的结构与实例数据。
- [EGA_StateTreeTasks.cpp](Source/EmbodiedGameAgent/Private/AI/EGA_StateTreeTasks.cpp) 实现节点行为。
- [EGA_StateTreeEmbodimentClosedLoopTests.cpp](Source/EmbodiedGameAgentTests/Private/Tests/EGA_StateTreeEmbodimentClosedLoopTests.cpp) 包含使用该资产的具身闭环测试。
- [Oakhaven NPC](../../Source/OakhavenTown/Private/Actors/CB_EGATownNPCCharacter.cpp) 引用此资产作为默认 StateTree。
