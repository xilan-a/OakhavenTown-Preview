# CoreGAS (CGAS) 插件游戏逻辑全要素连通性独立复核与深度审计报告

> **审计对象**：CoreGAS 核心演示关卡 `/CoreGAS/Maps/L_CoreGAS_Showcase`（`Plugins/CoreGAS/Content/Maps/L_CoreGAS_Showcase.umap`）及配套资产与 C++ 架构  
> **审计方法**：通过 UE 5.8 原生 MCP 工具集（`AutomationTestToolset` / `SceneTools` / `ActorTools` / `BlueprintTools` / `ObjectTools`）对关卡 Actor 拓扑、图表 DSL、属性配置、网络同步与底层 C++ 实现进行 100% 独立复核与端到端链路溯源  
> **底层单测**：108 / 108 全部通过（100% Pass Rate，耗时 1.01s ~ 1.27s）  
> **核心审计结论**：⚠️ **底层 C++ 算法与单测体系工业级健全，但上层演示链路存在系统性断路与架构级错位：12 个控制台中 8 个完全断路、1 个严重错误分发；展区 17 个受试 NPC 因基类混淆与 ClassInfo 缺失全场失灵；C++ 静态库（UCGAS_ShowcaseLibrary）对 Zone 5/6 甚至存在功能定义真空；多人网络权威完全缺失。**

---

## 目录
1. [执行前置声明与宣誓](#一-执行前置声明与宣誓)
2. [前期调查结论复核与批判性纠错 (Prior Investigation Audit)](#二-前期调查结论复核与批判性纠错)
3. [维度一：关卡配置与 GameMode / PlayerController / PlayerSpawn 链路完整性](#三-维度一关卡配置与-gamemode--playercontroller--playerspawn-链路完整性)
4. [维度二：12 个控制台实例与 ConsoleId 路由分发逻辑连通性](#四-维度二12-个控制台实例与-consoleid-路由分发逻辑连通性)
5. [维度三：各展区受试对象与功能库 UCGAS_ShowcaseLibrary 端到端连通性](#五-维度三各展区受试对象与功能库-ucgas_showcaselibrary-端到端连通性)
6. [维度四：多人模式与网络同步机制深入审计](#六-维度四多人模式与网络同步机制深入审计)
7. [维度五：自动化测试套件 (108项) 覆盖盲区与实测核验](#七-维度五自动化测试套件-108项-覆盖盲区与实测核验)
8. [架构错位根因剖析与工程重构落地指南](#八-架构错位根因剖析与工程重构落地指南)
9. [未竟问题与后续关注点 (Remaining Questions & Gaps)](#九-未竟问题与后续关注点)

---

## 一、 执行前置声明与宣誓

本报告在执行前严格宣誓遵守项目最高权限规则：
1. **强制联网与真实查询**：所有结论均基于本地 UE 5.8 编辑器（PID 20328）实时运行状态、MCP 工具反射取值与 C++ 源码静态语法树，严禁虚构。
2. **自审与去主观化**：不作橡皮图章，对前序调查中的每一个论点进行逐行代码和逐个 Actor 实例的逆向校验，明确界定已知事实与推断边界。
3. **多人网络铁律**：以服务端权威（Server Authority）为唯一准则检验所有交互操作与状态复制。
4. **规范与禁令遵守**：严禁执行任何 Git 命令，严禁终止 UE 编辑器进程，采用无侵入式只读审查。

---

## 二、 前期调查结论复核与批判性纠错

经独立审查，前序调查报告整体指出了关键问题的大方向，但在**架构根因**、**C++ 库功能完备性**及**玩家框架血统**上存在数处关键误判与盲区：

| 审查项 | 前序报告主张 | 实际代码与资产实测发现 | 纠错与深化判定 |
|:---|:---|:---|:---|
| **Zone 5/6 控制台断路根因** | 仅认为是 `BP_Showcase_Console` 蓝图漏连了分支 | 经查 `CGAS_ShowcaseLibrary.h/.cpp`，**C++ 库中根本没有声明或实现任何关于 Zone 5 (外推) 与 Zone 6 (LOD) 的展示函数！** | 🚨 **严重遗漏**：不仅是蓝图漏连，而是 **C++ 演示底层缺失**，即便蓝图想调也无函数可用。 |
| **NPC 缺少组件的架构根因** | 认为是受试 NPC 派生自 `ACGAS_NPCCharacter`，单纯“忘记挂载 `USGAS_NPCComponent`” | `BP_Showcase_NPC` 是 FullGAS 角色；CGAS 架构中轻量 Sim 角色是 `ASGAS_NPCPawn` (`BP_SGAS_TestNPC`)；或者通过 `CharacterClassInfoSoft` 动态驱动 `Stage_GrantSimGAS` 挂载。当前所有 17 个 NPC 的 `CharacterClassInfoSoft` 全部为 `None`！ | 💡 **架构级错位**：并非单纯漏加组件，而是展区把“未配置 ClassInfo 的 FullGAS Mannequin”错误地摆放在了应测试“轻量 SimGAS”的展台上。 |
| **玩家 Pawn 角色血统** | 仅指出 `InputActionJump` 与 `E` 键引脚悬空 | 经查 `BP_CoreGAS_Player` 的父类是原生 `/Script/Engine.Character`，**根本没有继承 CoreGAS 的 `ACGAS_PlayerCharacter`**，且 `BP_CoreGAS_GM` 的 PlayerState 也是原生 `PlayerState`（非 `ACGAS_PlayerState`）！ | 🚨 **深度断链**：玩家端完全处于裸跑状态，未接入 CoreGAS GAS 体系，无法拥有 ASC 或响应 GAS 属性。 |
| **控制台交互方式** | 提到玩家按 E 无法触发按键交互 | 经查 `BP_Showcase_Console` 的触发机制其实是 `EventActorBeginOverlap`（玩家走入碰撞体即自动触发），按 E 未连线并未直接导致控制台不触发，而是控制台自身采用了非预期的 Overlap 踩踏式触发。 | ⚠️ **因果澄清**：控制台失灵是内部 `ConsoleId` 字符串匹配分支断路，而非被玩家按 E 阻断。 |

---

## 三、 维度一：关卡配置与 GameMode / PlayerController / PlayerSpawn 链路完整性

### 1. 关卡与 GameMode 绑定（核验通过）
- **关卡资产**：`/CoreGAS/Maps/L_CoreGAS_Showcase.umap`
- **WorldSettings 反射**：
  ```json
  "DefaultGameMode": "/CoreGAS/Game/BP_CoreGAS_GM.BP_CoreGAS_GM_C"
  ```
  关卡显式指定专属 GameMode，未回退至 Engine 默认值。

### 2. GameMode 拓扑链路（表面正常，底层断层）
- `BP_CoreGAS_GM.Default__BP_CoreGAS_GM_C` 属性：
  ```json
  {
    "DefaultPawnClass": "/CoreGAS/Game/BP_CoreGAS_Player.BP_CoreGAS_Player_C",
    "PlayerControllerClass": "/CoreGAS/Game/BP_CoreGAS_PC.BP_CoreGAS_PC_C",
    "GameStateClass": "/Script/Engine.GameStateBase",
    "PlayerStateClass": "/Script/Engine.PlayerState"
  }
  ```
- **核心断裂点**：
  1. **PlayerState 断层**：CoreGAS C++ 框架中，玩家 ASC 严格架构在 `ACGAS_PlayerState` 上（见 `CGAS_PlayerCharacter.h` 第 8 行批注：`ASC and AttributeSet live on the PlayerState`）。然而 `BP_CoreGAS_GM` 却使用了引擎原生 `/Script/Engine.PlayerState`！
  2. **Player Pawn 孤立**：`BP_CoreGAS_Player` 父类为 `/Script/Engine.Character`，未派生自 `ACGAS_PlayerCharacter`，导致玩家 Pawn 身上既没有 ASC，也无法通过 `OnRep_PlayerState` 建立 AbilityActorInfo 绑定。

### 3. PlayerController 与 Player 输入链路
- `BP_CoreGAS_PC:EventGraph`：
  ```lisp
  (event EventBeginPlay
    (Input|SetInputMode_GameOnly self false))
  ```
  未加载任何 Enhanced Input Mapping Context（如项目内的 `IMC_CoreGAS` 或 `IMC_CoreGAS_Player`）。
- `BP_CoreGAS_Player:EventGraph`：
  - 仅 MoveForward/Right、Turn/Look Rate 连线生效；
  - `(event InputActionJump (Key))`：悬空，空格无反应；
  - `(event E (Key))`：悬空，键盘 E 无任何事件分发。

### 4. PlayerStart 出生点（核验通过）
- `PlayerStart_0` 位于 `(X=0.0, Y=-300.0, Z=100.0)`，Yaw=90 度，直面中央展台大道，空间无碰撞穿模。

---

## 四、 维度二：12 个控制台实例与 ConsoleId 路由分发逻辑连通性

### 1. 控制台基类 `BP_Showcase_Console` 蓝图图表逆向
逆向获取到的实际 DSL 路由逻辑：
```lisp
(event Custom|Interact
  (bind _consoleid (Variables|Showcase|GetConsoleId))
  (if (not (|GetbIsBusy))
    (|SetbIsBusy true)
    (Development|PrintString (Variables|Showcase|GetConsoleId))
    (if (Utilities|String|Contains _consoleid "1000")
      (bind _returnvalue (CoreGAS|Showcase|Crowd|生成高并发压测NPC阵列 1000 "0, 4500, 0"))
      (Development|PrintString (Utilities|String|ToString(Integer) _returnvalue))
      (elif (Utilities|String|Contains _consoleid "Clear")
        (CoreGAS|Showcase|Crowd|清理高并发压测NPC)
        (elif (Utilities|String|Contains _consoleid "Save")
          (CoreGAS|Showcase|SaveRestore|演示全场快照保存 "ShowcaseSlot")
          (elif (Utilities|String|Contains _consoleid "Load")
            (CoreGAS|Showcase|SaveRestore|演示全场快照恢复 "ShowcaseSlot")))))
    (Utilities|FlowControl|Delay 1.0)
    (|SetbIsBusy false)))
```

### 2. 关卡全部 12 个控制台实机连通性矩阵

| 实例 ID | 关卡 Label | 属性 ConsoleId | 所属展区 | 预期交互功能 | 实际执行路径 | 致命故障原因 |
|:---|:---|:---|:---|:---|:---|:---|
| `Console_10` | `Console_Zone1_TagToggle` | `Zone1_TagToggle` | Zone 1 (位图标签) | 翻转受试 NPC 标签 | 仅 PrintString，无分发 | ❌ 蓝图无对应分支 |
| `Console_11` | `Console_Zone3_AttrDamage` | `Zone3_AttrDamage` | Zone 3 (多态属性) | 接口统一扣减 NPC 血量 | 仅 PrintString，无分发 | ❌ 蓝图无对应分支 |
| `Console_12` | `Console_Zone5_Extrapolation` | `Console_Zone5_Extrapolation` | Zone 5 (外推平滑) | 时间切片多项式平滑对比 | 仅 PrintString，无分发 | ❌ 蓝图无分支 **且 C++ 无函数** |
| `Console_13` | `Console_Zone7_Save` | `Zone7_Save` | Zone 7 (快照保存) | 全场 NPC 状态保存 | 进入 `Contains("Save")` | ⚠️ C++ 捕获 0 个 NPC |
| `Console_14` | `Console_Zone7_Load` | `Zone7_Load` | Zone 7 (快照恢复) | 全场 NPC 状态恢复 | 进入 `Contains("Load")` | ⚠️ C++ 恢复 0 个 NPC |
| `Console_15` | `Console_Zone2_Hunger` | `Zone2_Hunger` | Zone 2 (性格冲击) | 饱食度冲击 -30 | 仅 PrintString，无分发 | ❌ 蓝图无对应分支 |
| `Console_16` | `Console_Zone4_Promote` | `Zone4_Promote` | Zone 4 (动态晋升) | SimGAS -> FullGAS 晋升 | 仅 PrintString，无分发 | ❌ 蓝图无对应分支 |
| `Console_17` | `Console_Zone6_LOD` | `Console_Zone6_LOD` | Zone 6 (LOD降频) | 视距降频调度演示 | 仅 PrintString，无分发 | ❌ 蓝图无分支 **且 C++ 无函数** |
| `Console_18` | `Console_Crowd_1000` | `Crowd1000` | 北区 (万人压测) | 生成 1,000 轻量 NPC | 命中 `Contains("1000")` | ✅ 正常生成 1,000 NPC |
| `Console_19` | `Console_Crowd_5000` | `Crowd5000` | 北区 (万人压测) | 生成 5,000 轻量 NPC | 仅 PrintString，无分发 | ❌ 蓝图无对应分支 |
| `Console_20` | `Console_Crowd_10000` | `Crowd10000` | 北区 (万人压测) | 生成 10,000 轻量 NPC | **误入 `Contains("1000")`** | 🚨 **严重 Bug：硬编码传入 1000** |
| `Console_21` | `Console_Crowd_Clear` | `CrowdClear` | 北区 (万人压测) | 清理所有压测 NPC | 命中 `Contains("Clear")` | ✅ 正常清理 |

### 3. 控制台数据结构设计缺陷
- **缺失目标句柄 (`TargetActor`)**：通过 `BlueprintTools.list_variables` 查得 `BP_Showcase_Console` 仅有 `ConsoleId` (String) 和 `bIsBusy` (Boolean) 两个变量。
- **调用断层**：`UCGAS_ShowcaseLibrary` 中的 `ApplyShowcaseAttributeDelta`、`ToggleShowcaseTag`、`DemonstratePromotion` 均强制要求传入 `AActor* TargetActor`。控制台既无暴露可配置的 TargetActor 引用，也无按 Tag/Class 自动搜寻目标的代码，导致即使修复分支也无法向 C++ 传参。

---

## 五、 维度三：各展区受试对象与功能库 UCGAS_ShowcaseLibrary 端到端连通性

### 1. 关卡 17 个受试 NPC 实机配置核验
通过 MCP 检索场景内所有 NPC 实例（`BP_Showcase_NPC_C_10` ~ `BP_Showcase_NPC_C_26`）：
```
NPC_Zone1_BitmapDemo (C_10) -> ['CollisionCylinder', 'Arrow', 'CharMoveComp', 'CharacterMesh0', 'AbilitySystemComponent', 'DebugText']
NPC_Zone3_SimSource  (C_11) -> ['CollisionCylinder', 'Arrow', 'CharMoveComp', 'CharacterMesh0', 'AbilitySystemComponent', 'DebugText']
NPC_Zone3_FullSource (C_12) -> ['CollisionCylinder', 'Arrow', 'CharMoveComp', 'CharacterMesh0', 'AbilitySystemComponent', 'DebugText']
NPC_Zone5_StepSync   (C_13) -> ['CollisionCylinder', 'Arrow', 'CharMoveComp', 'CharacterMesh0', 'AbilitySystemComponent', 'DebugText']
NPC_Zone5_PolySmooth (C_14) -> ['CollisionCylinder', 'Arrow', 'CharMoveComp', 'CharacterMesh0', 'AbilitySystemComponent', 'DebugText']
NPC_Zone7_Subject1   (C_15) -> ['CollisionCylinder', 'Arrow', 'CharMoveComp', 'CharacterMesh0', 'AbilitySystemComponent', 'DebugText']
NPC_Zone7_Subject2   (C_16) -> ['CollisionCylinder', 'Arrow', 'CharMoveComp', 'CharacterMesh0', 'AbilitySystemComponent', 'DebugText']
NPC_Zone2_Tough      (C_17) -> ['CollisionCylinder', 'Arrow', 'CharMoveComp', 'CharacterMesh0', 'AbilitySystemComponent', 'DebugText']
NPC_Zone2_Default    (C_18) -> ['CollisionCylinder', 'Arrow', 'CharMoveComp', 'CharacterMesh0', 'AbilitySystemComponent', 'DebugText']
NPC_Zone2_Picky      (C_19) -> ['CollisionCylinder', 'Arrow', 'CharMoveComp', 'CharacterMesh0', 'AbilitySystemComponent', 'DebugText']
NPC_Zone4_PromotionTarget (C_20) -> ['CollisionCylinder', 'Arrow', 'CharMoveComp', 'CharacterMesh0', 'AbilitySystemComponent', 'DebugText']
NPC_Zone6_LOD0_A~B   (C_21~22) -> 同上
NPC_Zone6_LOD1_A~B   (C_23~24) -> 同上
NPC_Zone6_LOD2_A~B   (C_25~26) -> 同上
```

### 2. 连锁失效深度溯源
经查 `CGAS_ShowcaseLibrary.cpp`，所有展台 API 均直连 `USGAS_NPCComponent`：
1. **`ApplyShowcaseAttributeDelta` (第 107 行)**：
   ```cpp
   USGAS_NPCComponent* NPCComp = TargetActor->FindComponentByClass<USGAS_NPCComponent>();
   if (!NPCComp) return 0.0f; // 判空直接返回 0
   ```
2. **`ToggleShowcaseTag` (第 129 行)**：
   ```cpp
   USGAS_NPCComponent* NPCComp = TargetActor->FindComponentByClass<USGAS_NPCComponent>();
   if (!NPCComp) return false; // 判空直接返回 false
   ```
3. **`DemonstratePromotion` (第 156 行 -> `CGAS_CharacterInitializer.cpp:278`)**：
   ```cpp
   USGAS_NPCComponent* NPCComp = TargetActor->FindComponentByClass<USGAS_NPCComponent>();
   if (!NPCComp) return ECGAS_InitResult::Failed_MissingProfile; // 晋升阻断
   ```
4. **`DemonstrateSave` (第 199 行)**：
   ```cpp
   for (TActorIterator<AActor> It(World); It; ++It) {
       if (USGAS_NPCComponent* NPCComp = Actor->FindComponentByClass<USGAS_NPCComponent>()) {
           CapturedCount++;
       }
   }
   // 遍历结果 CapturedCount == 0，保存空存档
   ```
5. **`DemonstrateLoad` (第 237 行)**：同理，全场遍历匹配为 0，还原数量为 0。

### 3. 性格模型 DataAsset 悬空
- 磁盘资产已就绪：
  - `/CoreGAS/SimGAS/Rule/DA_SGAS_Personality_Tough.uasset`
  - `/CoreGAS/SimGAS/Rule/DA_SGAS_Personality_Default.uasset`
  - `/CoreGAS/SimGAS/Rule/DA_SGAS_Personality_Picky.uasset`
- 实机状态：`NPC_Zone2_Tough` (C_17)、`Default` (C_18)、`Picky` (C_19) 的 `characterClassInfoSoft` 均为 `"None"`，且无 `USGAS_NPCComponent`，这些性格规则资产完全未被引用或加载。

### 4. 区域触发光圈 `BP_Showcase_TriggerZone` 假死
- 关卡存在实例 `BP_Showcase_TriggerZone_C_1`（位于 Zone 4 动态晋升展台）。
- 读取其 `EventGraph` DSL：
  ```lisp
  (event EventBeginPlay)
  (event Collision|EventActorBeginOverlap (OtherActor))
  (event EventTick (DeltaSeconds))
  ```
  `EventActorBeginOverlap` 没有任何连线，玩家或 NPC 踏入光圈无任何反应。

---

## 六、 维度四：多人模式与网络同步机制深入审计

### 1. 控制台 Server 权威性缺失（多人致命漏洞）
- `BP_Showcase_Console` 的 CDO 属性中：`bReplicates = false`。
- 控制台在 `EventActorBeginOverlap` 中直接调用 `Interact`，**完全没有 `HasAuthority()` 判定**。
- **多人模式灾难**：
  - 若客户端 Pawn 走入控制台，客户端将在本地直接执行 `SpawnCrowdBenchmark`，在 Client World 中生成 1,000 个纯本地 Pawn；服务端对此一无所知；
  - 随后若客户端触发 `ClearCrowdBenchmark`，客户端本地销毁 Pawn，导致严重的双端状态撕裂；
  - 客户端触发 `DemonstrateSave` 将直接尝试向客户端本地磁盘写盘。

### 2. 轻量 NPC 复制设计 vs 展台 NPC
- **压测 NPC (`ASGAS_NPCPawn`) 网络机制（优秀）**：
  - `bReplicates = true`，`SetReplicateMovement(true)`；
  - 针对 200~1000 规模专门降低同步频次：`SetNetUpdateFrequency(2.f)`，`SetMinNetUpdateFrequency(1.f)`；
  - `USGAS_NPCComponent` 采用 Push Model 脏标记复制（`SetIsReplicatedByDefault(true)`）。
- **展台受试 NPC (`BP_Showcase_NPC`) 缺陷**：
  - 缺乏 `USGAS_NPCComponent`，不仅单机功能全灭，在多人模式下也无法验证从轻量位图外推到 ASC 复制的切换。

---

## 七、 维度五：自动化测试套件 (108项) 覆盖盲区与实测核验

### 1. 全量自动化测试实测结果
通过 `AutomationTestToolset.RunTestsByFilter("StartsWith:CoreGAS")` 现场执行全量单测：
- **总测试数**：108
- **通过 (Success)**：108
- **失败 (Fail)**：0
- **通过率**：100.0%
- **耗时**：1.009s

### 2. 108 项单测分类详目

| 测试模块前缀 | 用例数 | 覆盖核心内容 |
|:---|:---:|:---|
| `CoreGAS.SimGAS.*` | 39 | 属性衰减 (Decay)、阈值规则 (Threshold)、标签掩码 (TagMask/TagRegistry)、组件调度 (Scheduling)、存档 (SaveGame)、运行时属性 (RuntimeStats) |
| `CoreGAS.Character.*` | 10 | 资产异步加载 (AssetLoading)、版本自愈迁移 (SchemaMigration)、配置校验 (Validation) |
| `CoreGAS.Editor.*` | 10 | 角色工作台 (CharacterWorkbench)、Diff 比对 (DiffChecker)、预设模板 (PresetTemplates)、SimCore 调试 |
| `CoreGAS.SaveGame.*` | 7 | ASC 属性捕获与还原、脏条目清理、多版本回环兼容 (FullBaseValueRoundtrip) |
| `CoreGAS.AttributeSet.*` | 5 | 伤害管线 (DamagePipeline)、治疗管线、最大生命下限与缩放规则 |
| `CoreGAS.AttributeSetSplit.*` | 5 | 战斗计算拆分、移速联动、资源 OwnerOnly 复制 |
| `CoreGAS.ASC.*` | 5 | 服务端权威守卫 (AuthorityGuards)、伤害安全、标签计数、幂等初始化 |
| `CoreGAS.CM.*` | 6 | 初始化管线 (Initializer)、输入路由 (InputRouting)、网络复制 (Replication) |
| `CoreGAS.AttributeSource.*` | 4 | FullGAS 与 SimGAS 统一接口多态查询 |
| `CoreGAS.AM.*` | 3 | 属性定义格式化与夹紧 (FormatAndClamp)、注册表查找过滤 |
| `CoreGAS.Tasks.*` | 3 | 蒙太奇播放等待、射线目标数据等待 (WaitTargetDataWithTrace) |
| `CoreGAS.Baseline / Damage` | 2 | 基础设施脚手架、上下文传播 |
| `CoreGAS.NPCCharacter.*` | 1 | GameplayTagAssetInterface 位图优先分发测试 |

### 3. 测试覆盖盲区判定
108 项单测高度证明了 **CoreGAS 的 C++ 底层、数学模型、GAS 分离架构与规则引擎具备极佳的工程鲁棒性**。但其测试范围**全部局限于纯 C++ 单元与无头虚拟场景**，对以下内容存在 **0% 覆盖盲区**：
1. 关卡内的 Actor 挂载拓扑与引用完整性；
2. 蓝图图表执行流与字符串参数匹配；
3. 控制台 Overlap 交互链路；
4. `UCGAS_ShowcaseLibrary` 的端到端可用性。

---

## 八、 架构错位根因剖析与工程重构落地指南

### 1. 核心根因：双体系混淆
CoreGAS 插件设计了两种 NPC 架构形态：
1. **轻量模拟形态 (SimGAS)**：基类为 `ASGAS_NPCPawn`，用于万人压测和城镇模拟，原生携带 `USGAS_NPCComponent`；
2. **完整战斗形态 (FullGAS)**：基类为 `ACGAS_NPCCharacter`，原生携带 `AbilitySystemComponent` 和 `AttributeSetBase`，设计初衷是接收 `CharacterClassInfo` 并由 `UCGAS_CharacterInitializer` 赋予具体配置。

**展区搭建人员的致命失误**：
在搭建 `L_CoreGAS_Showcase` 展台时，将基于 `ACGAS_NPCCharacter` 的 `BP_Showcase_NPC` 部署到了**所有**展位上（包括用于展示 SimGAS 位图标签的 Zone 1、展示性格饱食度的 Zone 2 等），但既没有给它们挂载 `USGAS_NPCComponent`，也没有配置 `CharacterClassInfo`。而 `UCGAS_ShowcaseLibrary` 中的演示函数全部按 `USGAS_NPCComponent` 编写，最终导致全场演示瘫痪。

### 2. 建议整改实施方案（P0 ~ P2）

#### 【P0 级：重构 `BP_Showcase_Console` 交互与路由】
1. **添加 `TargetActor` 变量**：在 `BP_Showcase_Console` 中增加 `TargetActor (AActor Object Reference, Instance Editable)`，允许关卡设计师在放置控制台时吸取对应展台的受试 NPC。
2. **重构分支路由**：废弃 `String Contains` 模糊包含，改用精确匹配：
   - `"Zone1_TagToggle"` -> 检查 `TargetActor`，调用 `UCGAS_ShowcaseLibrary::ToggleShowcaseTag(TargetActor, Sim.Trait.Cowardly)`；
   - `"Zone2_Hunger"` -> 调用 `UCGAS_ShowcaseLibrary::ApplyShowcaseAttributeDelta(TargetActor, Sim.Stat.Hunger, -30.0f)`；
   - `"Zone3_AttrDamage"` -> 调用 `UCGAS_ShowcaseLibrary::ApplyShowcaseAttributeDelta(TargetActor, Sim.Stat.Health, -25.0f)`；
   - `"Zone4_Promote"` -> 调用 `UCGAS_ShowcaseLibrary::DemonstratePromotion(TargetActor)`；
   - `"Crowd1000"` -> 调用 `SpawnCrowdBenchmark(1000)`；
   - `"Crowd5000"` -> 调用 `SpawnCrowdBenchmark(5000)`；
   - `"Crowd10000"` -> 调用 `SpawnCrowdBenchmark(10000)`（彻底修复生成 1,000 的错误）；
   - `"CrowdClear"` -> 调用 `ClearCrowdBenchmark()`。
3. **多人权威守卫**：在 `EventActorBeginOverlap` 入口增加 `Switch Has Authority`，只有权威端执行生成、快照写盘或状态变更。

#### 【P0 级：受试 NPC 组件与 ClassInfo 补全】
1. **方案 A（快捷兼容方案）**：在 `BP_Showcase_NPC` 的组件面板中直接添加 `USGAS_NPCComponent`，并配置默认的 `TagRegistry`（`DA_SGAS_TagRegistry_Default`）与 `StatRegistry`（`DA_SGAS_StatRegistry_Default`）。
2. **方案 B（规范架构方案）**：
   - 制作 `DA_CGAS_ClassInfo_SimDefault` 等 ClassInfo 数据资产；
   - 在关卡中为 `NPC_Zone2_Tough` 赋予引用了 `DA_SGAS_Personality_Tough` 的 ClassInfo；为 `NPC_Zone2_Picky` 赋予 `DA_SGAS_Personality_Picky`；
   - 让 `ACGAS_CharacterBase::StartLoadingCharacterClass` 按照官方管线动态初始化 `USGAS_NPCComponent`。

#### 【P1 级：C++ 补全 Zone 5 / Zone 6 展示接口】
在 `UCGAS_ShowcaseLibrary` 中新增补全：
1. `DemonstrateExtrapolation(AActor* StepSyncActor, AActor* PolySmoothActor)`：演示时间切片多项式平滑外推对比；
2. `DemonstrateLODTick(UObject* WorldContextObject, float LODDistanceBias)`：演示并发模拟 LOD 视距降频队列调度。

#### 【P1 级：玩家框架与输入连通】
1. 将 `BP_CoreGAS_Player` 的父类重定向为 `ACGAS_PlayerCharacter`；
2. 将 `BP_CoreGAS_GM` 的 `PlayerStateClass` 指定为 `ACGAS_PlayerState`；
3. 将 `BP_CoreGAS_Player` 中的 `InputActionJump` 连接至 Character 的 `Jump` 函数；
4. 将按键 `E` 连通至射线拾取/交互接口。

---

## 九、 未竟问题与后续关注点 (Remaining Questions & Gaps)

1. **头顶 3D 文字更新机制 (`DebugText`)**：
   - 当前 17 个受试 NPC 上均挂载了 `TextRenderComponent`（`DebugText`），但无论是 C++ 还是蓝图均未发现动态更新其 Text 的逻辑（例如实时显示生命值、饱食度或当前标签）。需在后续将 `FSGAS_OnStatChanged` 和 `FSGAS_OnTagChanged` 委托绑定到 `DebugText` 的文本刷新上，使展台效果直观可视化。
2. **Enhanced Input 资产规范整合**：
   - 插件 Content 目录下已存在 `IA_CoreGAS_Jump`、`IA_Interact` 及 `IMC_CoreGAS`，但目前代码与蓝图均使用 UE4 时代的旧轴映射与直接键盘按键事件。后续建议统一接入 Enhanced Input 体系。
3. **多人独立客户端压测验证**：
   - 虽然单测覆盖了 `Replication` 与 `PushModel`，但在实际拥有 1 个 Server + 2 个 Client 的 PIE 模式下，针对万人压测 Actor 渲染与 LOD 外推平滑的实际网络开销，仍需在修复控制台权威性后进行真机联机实测。
