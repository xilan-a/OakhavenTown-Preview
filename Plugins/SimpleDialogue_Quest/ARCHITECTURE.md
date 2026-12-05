# SimpleDialogue_Quest (`SDQ`) — 架构与目录导航手册

> **插件定位**：Unreal Engine 5.9 多人联机叙事、分支对话与个人/世界双轨任务引擎。  
> **设计哲学**：服务端权威（Server-Authoritative）、按作用域隔离复制（`COND_OwnerOnly` 个人状态 vs `FFastArraySerializer` 世界状态）、零外部业务插件硬依赖（全接口契约驱动）。

---

## 1. 插件职责与核心定位（Overview）

`SimpleDialogue_Quest`（简称 `SDQ`）负责驱动游戏中的 NPC 主动/被动分支对话、选项显示与启用条件预检、对话动作批处理事务（`AbortBatch` 累积原子预检与补偿回滚）、NPC 好感度关系、叙事黑板（Flags/Ints）以及个人与世界两级任务状态机。

### 解决的核心问题
1. **双模式主动对话 + 独立被动强拉对话**：
   - **阻塞式交互对话**（`USDQ_DialogueWidget`）：锁定视角与移动、支持富文本标签栈安全打字机、`SDQ::FormatNarrativeTokens` 动态占位符解析与可滚动选项列表。
   - **非阻塞随行对话**（`USDQ_NonBlockingDialogueWidget` + MVVM ViewModel）：默认 `NonBlockingBreakDistance = 800cm`（玩家超出后自动**暂停**，非终止）、`NonBlockingResumeDistance = 650cm`（回近后展示恢复台词并续播）、无选项自动推进、以及服务端独立的单人独占锁 `USDQ_DialogueComponent::bExclusiveSingleInteractor`（与本地表现槽位解耦）。
   - **NPC 被动/强制触发对话**（`USDQ_PassiveDialogueComponent`）：与主动交互池 `AvailableDialogues` 物理隔离的独立 `PassiveDialogues` 候选池，无内置碰撞体强耦合，支持单人/全局冷却、可选视线遮挡检测（LOS）、`NonBlockingResumeDistance` 触发前安全校验、`OnCanTriggerTargetFilter` 硬过滤门禁以及 `WaitUntilFree` / `Skip` / `ForceInterrupt` 三种忙态仲裁策略。
2. **多人防作弊权威执行**：所有对话发起（`BeginAuthoritativeDialogueSession` / `BeginAuthoritativeDialogueSessionWithAsset`）、全套稳定 GUID 会话推进 RPC（`Server_NotifySelectOptionByGuid`、`Server_NotifyContinueDialogueByGuid`、`Server_NotifyPauseDialogueByGuid`、`Server_NotifyResumeDialogueByGuid`、`Server_NotifyEndDialogueByGuid` 等，均带 `WithValidation`）、好感度变更与任务推进均在服务端通过 `USDQ_PlayerQuestComponent` 校验对话上下文、会话 GUID、`ShowConditions + EnableConditions` 与交互距离，杜绝客户端伪造奖励、绕过锁定选项或跳关。
3. **双轨任务与阶段状态机**：
   - **个人任务（Personal Quests）**：由挂载在 `APlayerState` / `APlayerController` 上的 `USDQ_PlayerQuestComponent` 管理，使用 `COND_OwnerOnly` 仅向所属客户端复制，并通过 `FSDQ_QuestStateArray` (`FFastArraySerializer`) 实现增量同步。
   - **世界任务（World Quests）**：由挂载在 `AGameStateBase` 上的 `USDQ_WorldQuestComponent` 管理，使用 `FFastArraySerializer`（`FSDQ_QuestStateArray`）向全房间增量同步。
4. **跨流式与断线重连持久化**：`USDQ_NarrativeSubsystem` 维护跨 World Partition 流式卸载的 NPC 对话记忆缓存、离线玩家任务快照缓存（`CachedPlayerQuestData`）与轻量级 `FGuid -> Asset` 弱指针缓存索引（避免热路径 `TObjectIterator`），支持服务端权威事务式 `USDQ_SaveGame` 存读档与重连恢复。

### 严禁越界的职责边界（Non-Goals）
- **严禁直接依赖具体背包/经济/商店插件**：所有物品增删、金钱校验与商店打开必须且只能通过 `ISDQ_NarrativeInventoryInterface`、`ISDQ_NarrativeShopInterface` 与 `ISDQ_ItemAssetInterface` 契约接口调用。
- **严禁硬依赖地图插件**：小地图/世界地图任务标记颜色与序号查询通过 `Solvers/SDQ_QuestMapBridge.h` 的纯反射软桥接完成，不引入 `GeneralWorldMap` 模块依赖。
- **严禁核心运行时包含展示厅（Showcase）代码**：所有 `L_SDQ_ProvingGround` 验真展厅专用的 GameMode、Character、Pedestal、BoothSign、HUD 均物理隔离在独立的 `SimpleDialogue_QuestLevel` 模块中（且通过 `.uplugin` 的 `TargetAllowList: ["Editor"]` 隔离于非编辑器打包）。

---

## 2. 模块与目录拓扑树（Module & Directory Topology）

本插件严格遵循闭集目录架构（Golden Blueprint），划分为三大模块：

| 模块名 | 类型 (`HostType`) | 加载阶段 / 目标限制 | 核心职责 |
|---|---|---|---|
| `SimpleDialogue_Quest` | `Runtime` | `Default`（全平台） | 核心运行时：接口契约、类型反射、双核全局配置 (`Settings/`)、DataAsset (`USDQ_NPCDefinition` / `USDQ_ItemDefinition` / `USDQ_DialogueAsset` / `USDQ_QuestAsset`)、SaveGame (`SaveGame/`)、任务目标算子、子系统、主动/被动对话与任务组件、基础 Actor 与 UMG/MVVM UI |
| `SimpleDialogue_QuestEditor` | `Editor` | `PostEngineInit`（仅 Editor） | 编辑器工作台：对话/任务可视化节点图编辑器（`SDQ_AssetEditorToolkit`）、双向图投影与只读校验、资产工厂、缩略图渲染、中英本地化与辅助面板（Preview/Find/Validation） |
| `SimpleDialogue_QuestLevel` | `Runtime` | `Default`（`TargetAllowList: ["Editor"]`） | 独立演示与验真沙盒：承载 `/SimpleDialogue_Quest/SimpleDialogue_QuestLevel/Maps/L_SDQ_ProvingGround` 的展区生成器、交互基座、QA 遥测 HUD 与地图自检测试 |

> **闭集目录白名单（Closed-Set Taxonomy）**：主模块仅允许使用标准闭集目录（`Interfaces/`, `Types/`, `Settings/`, `Data/`, `SaveGame/`, `Modules/`, `Solvers/`, `Subsystems/`, `Components/`, `Actors/`, `UI/`, `AI/`, `Camera/` 等，按需创建非空目录；当前插件不含独立 AIController/BT/StateTree 与 Camera/SpringArm 实现，故不创建空置的 `AI/` 与 `Camera/` 目录）。`Content/` 目录同样严格遵循闭集分层：`/SimpleDialogue_Quest/UI/`（`Font/`, `Dialogue/`, `Quest/`）、`/SimpleDialogue_Quest/Settings/`、`/SimpleDialogue_Quest/SimpleDialogue_QuestLevel/`（`Materials/`, `Maps/`）。

### 完整目录结构树

```text
Plugins/SimpleDialogue_Quest/
├── SimpleDialogue_Quest.uplugin
├── ARCHITECTURE.md
├── Config/
│   ├── DefaultSimpleDialogue_Quest.ini               # 插件级配置与 CoreRedirects
│   └── Tags/
│       └── SDQDesignerTags.ini                       # 插件级 GameplayTags 注册表
├── Content/                                          # 闭集内容资产拓扑（零旧版残留）
│   ├── UI/
│   │   ├── Font/
│   │   │   ├── NotoSansSC-Black.uasset               # UFontFace 中文字库
│   │   │   └── NotoSansSC-Black_Font.uasset          # UFont 复合字体资产
│   │   ├── Dialogue/
│   │   │   ├── DT_DialogueTextStyles.uasset          # FRichTextStyleRow 富文本样式表
│   │   │   ├── WBP_DialogueWidget.uasset             # 阻塞式对话主面板 (Parent: USDQ_DialogueWidget)
│   │   │   ├── WBP_OptionWidget.uasset               # 阻塞式对话单条选项 (Parent: USDQ_DialogueOptionWidget)
│   │   │   ├── WBP_NonBlockingDialogueWidget.uasset  # 非阻塞随行对话主面板 (Parent: USDQ_NonBlockingDialogueWidget)
│   │   │   └── WBP_NonBlockingDialogueOptionWidget.uasset # 非阻塞随行对话选项 (Parent: USDQ_NonBlockingDialogueOptionWidget)
│   │   └── Quest/
│   │       ├── WBP_QuestListEntry.uasset             # 任务列表条目控件 (Parent: USDQ_QuestListEntryWidget)
│   │       ├── WBP_QuestJournalWidget.uasset         # 任务日志面板 (Parent: USDQ_QuestJournalWidget)
│   │       └── WBP_QuestTrackerWidget.uasset         # HUD 任务追踪浮窗 (Parent: USDQ_QuestTrackerWidget)
│   ├── Settings/
│   │   ├── DA_SDQ_Config_Realistic.uasset            # 写实模式全局配置预设 (USDQ_ConfigDataAsset)
│   │   ├── DA_SDQ_Config_Arcade.uasset               # 街机模式全局配置预设 (USDQ_ConfigDataAsset)
│   │   └── DA_SDQ_Config_Minimal.uasset              # 极简性能模式全局配置预设 (USDQ_ConfigDataAsset)
│   └── SimpleDialogue_QuestLevel/
│       ├── Materials/
│       │   └── M_SDQ_Master.uasset                   # 展厅通用动态着色母材质
│       └── Maps/
│           └── L_SDQ_ProvingGround.umap              # 全功能验真沙盒地图
└── Source/
    ├── SimpleDialogue_Quest/                         # [模块 1] 核心运行时 (Runtime)
    │   ├── SimpleDialogue_Quest.Build.cs
    │   ├── Public/
    │   │   ├── SimpleDialogue_Quest.h                # 模块入口、LogSDQ 与托管回退样式表
    │   │   ├── Interfaces/                           # 跨模块/跨插件解耦契约接口
    │   │   │   ├── SDQ_DialogueInputInterface.h      # 控制器对话输入模式与软聚焦契约
    │   │   │   ├── SDQ_DialogueInteractableInterface.h # 可对话/可交互实体契约
    │   │   │   ├── SDQ_ItemAssetInterface.h          # 外部物品 DataAsset 提取 ItemTag 契约
    │   │   │   ├── SDQ_NarrativeInventoryInterface.h # 玩家/NPC 背包与货币读写契约
    │   │   │   └── SDQ_NarrativeShopInterface.h      # 叙事触发打开商店契约
    │   │   ├── Types/                                # 结构体、枚举、原生 GameplayTags 与多态条件/动作
    │   │   │   ├── SDQ_Tags.h                        # UE_DECLARE_GAMEPLAY_TAG_EXTERN 原生标签集
    │   │   │   ├── SDQ_NarrativeTypes.h              # FSDQ_NarrativeExecutionContext / FSDQ_GraphCommentData / SDQ::FormatNarrativeTokens
    │   │   │   ├── SDQ_DialogueAction.h              # FSDQ_DialogueActionBase 派生动作结构体族 (TInstancedStruct)
    │   │   │   ├── SDQ_DialogueCondition.h           # FSDQ_DialogueConditionBase 派生条件结构体族 (TInstancedStruct)
    │   │   │   ├── SDQ_QuestState.h                  # ESDQ_QuestState / ESDQ_QuestScope
    │   │   │   └── SDQ_QuestTypes.h                  # FSDQ_QuestStageDef / FSDQ_QuestStateEntry / FFastArraySerializer
    │   │   ├── Settings/                             # 双核全局配置与功能开关中枢 (DeveloperSettings + ConfigDataAsset)
    │   │   │   ├── SDQ_ConfigDataAsset.h             # FSDQ_FeatureConfig 共享配置结构体 + USDQ_ConfigDataAsset 预设资产
    │   │   │   └── SDQ_DeveloperSettings.h           # USDQ_DeveloperSettings (按 PIE 隔离运行时覆盖 + TStrongObjectPtr)
    │   │   ├── Data/                                 # 纯静态数据资产
    │   │   │   ├── SDQ_NPCDefinition.h               # USDQ_NPCDefinition (NPC 身份数据资产)
    │   │   │   ├── SDQ_ItemDefinition.h              # USDQ_ItemDefinition (叙事物品定义数据资产，实现 ISDQ_ItemAssetInterface)
    │   │   │   ├── SDQ_DialogueAsset.h               # USDQ_DialogueAsset (对话节点图数据资产)
    │   │   │   └── SDQ_QuestAsset.h                  # USDQ_QuestAsset (任务阶段与转移图数据资产)
    │   │   ├── SaveGame/                             # 存档与持久化载体
    │   │   │   └── SDQ_SaveGame.h                    # USDQ_SaveGame / FSDQ_PlayerSaveData 存档对象
    │   │   ├── Modules/                              # 多态内联任务目标算子 (EditInlineNew UObject)
    │   │   │   ├── SDQ_QuestObjective.h              # USDQ_QuestObjective 抽象基类
    │   │   │   └── SDQ_QuestObjectives.h             # 到达地点/对话/收集物品/玩法事件/阅读对话目标实现
    │   │   ├── Solvers/                              # 纯静态无状态解析器与算法工具
    │   │   │   ├── SDQ_ItemAssetHelpers.h            # 物品资产与 ItemTag 解析辅助
    │   │   │   ├── SDQ_DialogueResolverHelpers.h     # 从任意 ContextObject 寻址 PlayerState/PQC/背包接口
    │   │   │   ├── SDQ_QuestMapBridge.h              # 零硬依赖反射桥接 GWM_QuestTrackingSubsystem
    │   │   │   └── SDQ_QuestStateSolvers.h           # PQC/WQC 共享的任务 GUID 归一化、服务器时间与存档快照算子
    │   │   ├── Subsystems/                           # 游戏实例子系统
    │   │   │   └── SDQ_NarrativeSubsystem.h          # USDQ_NarrativeSubsystem (全局叙事事件总线、事务存档与资产 GUID 缓存)
    │   │   ├── Components/                           # 核心业务组件
    │   │   │   ├── SDQ_DialogueComponent.h           # USDQ_DialogueComponent & FSDQ_ResolvedDialoguePath (对话状态机与 UI 驱动)
    │   │   │   ├── SDQ_PassiveDialogueComponent.h    # USDQ_PassiveDialogueComponent (独立被动池、冷却、LOS 与忙态策略)
    │   │   │   ├── SDQ_DialogueInteractionComponent.h# USDQ_DialogueInteractionComponent (交互路由组件)
    │   │   │   ├── SDQ_PlayerQuestComponent.h        # USDQ_PlayerQuestComponent (个人任务/好感/黑板/会话权威校验)
    │   │   │   └── SDQ_WorldQuestComponent.h         # USDQ_WorldQuestComponent (世界共享任务与全局黑板)
    │   │   ├── Actors/                               # 场景功能 Actor 与状态基类
    │   │   │   ├── SDQ_ExampleNPC.h                  # ASDQ_ExampleNPC (标准可对话 NPC 基类)
    │   │   │   ├── SDQ_QuestLocationVolume.h         # ASDQ_QuestLocationVolume (任务地点触发体积)
    │   │   │   ├── SDQ_GameState.h                   # ASDQ_GameState (内置 USDQ_WorldQuestComponent)
    │   │   │   └── SDQ_PlayerState.h                 # ASDQ_PlayerState (内置 USDQ_PlayerQuestComponent，支持 Seamless Travel)
    │   │   └── UI/                                   # UMG 控件与 MVVM ViewModels
    │   │       ├── SDQ_DialogueWidget.h              # 阻塞式对话主面板
    │   │       ├── SDQ_DialogueOptionWidget.h        # 阻塞式对话单条选项控件
    │   │       ├── SDQ_NonBlockingDialogueWidget.h   # 非阻塞随行对话面板
    │   │       ├── SDQ_NonBlockingDialogueOptionWidget.h
    │   │       ├── SDQ_NonBlockingDialogueViewModel.h
    │   │       ├── SDQ_NonBlockingDialogueOptionViewModel.h
    │   │       ├── SDQ_QuestJournalWidget.h          # 任务日志面板
    │   │       ├── SDQ_QuestListEntryWidget.h        # 任务列表条目控件 (实现 IUserObjectListEntry)
    │   │       ├── SDQ_QuestListObject.h             # ListView 任务条目数据包装器
    │   │       └── SDQ_QuestTrackerWidget.h          # HUD 任务追踪浮窗
    │   └── Private/
    │       ├── SimpleDialogue_Quest.cpp
    │       ├── Types/ ... (1:1 镜像实现)
    │       ├── Settings/ ...
    │       ├── Data/ ...
    │       ├── SaveGame/ ...
    │       ├── Modules/ ...
    │       ├── Solvers/ ...
    │       ├── Subsystems/ ...
    │       ├── Components/ ...
    │       ├── Actors/ ...
    │       ├── UI/ ...
    │       └── Tests/                                # 核心运行时自动化测试
    │           ├── SDQ_DialogueAssetTests.cpp
    │           ├── SDQ_DialogueComponentTests.cpp
    │           ├── SDQ_DialogueConditionTests.cpp
    │           ├── SDQ_NarrativeSubsystemTests.cpp
    │           ├── SDQ_PassiveDialogueTests.cpp      # 被动强拉对话、双池隔离、冷却与忙态策略单测
    │           ├── SDQ_QuestAssetTests.cpp
    │           ├── SDQ_QuestObjectiveTests.cpp
    │           ├── SDQ_QuestReviewFixTests.cpp
    │           ├── SDQ_QuestTypesTests.cpp
    │           ├── SDQ_RelationshipSubsystemTests.cpp
    │           └── SDQ_SettingsHubTests.cpp
    │
    ├── SimpleDialogue_QuestEditor/                   # [模块 2] 编辑器专用工作台 (Editor)
    │   ├── SimpleDialogue_QuestEditor.Build.cs
    │   ├── Public/
    │   │   ├── SimpleDialogue_QuestEditor.h
    │   │   ├── Localization/
    │   │   │   ├── SDQ_EditorLocTypes.h
    │   │   │   └── SDQ_EditorLoc.h                   # 编辑器双语词条表
    │   │   ├── Utils/
    │   │   │   └── SDQ_TagEditorUtilities.h          # GameplayTag 自动注册与校验辅助
    │   │   └── Workbench/
    │   │       ├── AssetDefinition_SDQ_DialogueAsset.h
    │   │       ├── AssetDefinition_SDQ_QuestAsset.h
    │   │       ├── SDQ_DialogueAssetFactory.h
    │   │       ├── SDQ_QuestAssetFactory.h
    │   │       └── SDQ_EditorGraphSchema.h
    │   └── Private/
    │       ├── SimpleDialogue_QuestEditor.cpp
    │       ├── Localization/
    │       │   └── SDQ_EditorLoc.cpp
    │       ├── Utils/
    │       │   └── SDQ_TagEditorUtilities.cpp
    │       ├── Workbench/
    │       │   ├── AssetDefinition_SDQ_DialogueAsset.cpp
    │       │   ├── AssetDefinition_SDQ_QuestAsset.cpp
    │       │   ├── SDQ_DialogueAssetFactory.cpp
    │       │   ├── SDQ_QuestAssetFactory.cpp
    │       │   ├── SDQ_EditorGraphSchema.cpp
    │       │   ├── SDQ_AssetEditorToolkit.h / .cpp   # 对话/任务双模式可视化节点编辑器
    │       │   ├── SDQ_DataAssetThumbnailRenderer.h / .cpp
    │       │   ├── SDQ_EditorGraph.h / .cpp
    │       │   ├── SDQ_EditorGraphProjection.h / .cpp# Graph <-> DataAsset 双向投影与只读校验引擎
    │       │   ├── SDQ_GraphEditorCommands.h / .cpp
    │       │   ├── SDQ_GraphNodeFactory.h
    │       │   ├── SGraphNode_SDQ.h / .cpp / _Dialogue.cpp / _Quest.cpp
    │       │   ├── Graph/                            # 连接线策略、自动布局与图搜索
    │       │   ├── Style/                            # 编辑器统一调色板与画刷样式
    │       │   └── Widgets/                          # 对话预览、图搜索与校验面板
    │       └── Tests/
    │           ├── SDQ_EditorProjectionTests.cpp
    │           └── SDQ_GraphEditorUXTests.cpp
    │
    └── SimpleDialogue_QuestLevel/                    # [模块 3] 独立演示与验真关卡模块 (Editor-only Runtime)
        ├── SimpleDialogue_QuestLevel.Build.cs
        ├── Public/
        │   ├── SimpleDialogue_QuestLevelModule.h
        │   ├── Framework/
        │   │   ├── SDQ_ShowcaseGameMode.h            # ASDQ_ShowcaseGameMode
        │   │   ├── SDQ_ShowcaseCharacter.h           # ASDQ_ShowcaseCharacter (内置测试背包/金币与射线交互)
        │   │   └── SDQ_ShowcasePlayerController.h    # ASDQ_ShowcasePlayerController & USDQ_ShowcaseQuestTrackerWidget
        │   ├── Actors/
        │   │   ├── SDQ_ShowcaseLevelBuilder.h        # ASDQ_ShowcaseLevelBuilder (全展区程序化布景器)
        │   │   ├── SDQ_ShowcaseNPC.h                 # ASDQ_ShowcaseNPC (3D 状态看板 + 650/800cm 距离环)
        │   │   ├── SDQ_ShowcaseActionPedestal.h      # ASDQ_ShowcaseActionPedestal (QA 测试终端基座)
        │   │   ├── SDQ_ShowcaseBoothSign.h           # ASDQ_ShowcaseBoothSign (展区说明看板)
        │   │   └── SDQ_ShowcaseLocationZone.h        # ASDQ_ShowcaseLocationZone (可视化任务触发区)
        │   ├── UI/
        │   │   └── SDQ_ShowcaseHUD.h                 # ASDQ_ShowcaseHUD (准星提示 + 操作指南 + 实时 QA 遥测面板)
        │   └── Utils/
        │       └── SDQ_ShowcaseFontUtils.h           # 中文字体、3D Widget 文本替换与动态材质工具
        └── Private/
            ├── SimpleDialogue_QuestLevelModule.cpp
            ├── Framework/ ...
            ├── Actors/ ...
            ├── UI/ ...
            ├── Utils/ ...
            └── Tests/
                └── SDQ_ShowcaseMapSetupTest.cpp      # L_SDQ_ProvingGround 自动布景与资产规格校验测试
```

---

## 3. 核心数据流与权威链路（Authority & Data Flow）

```mermaid
sequenceDiagram
    participant Client as 客户端 (PlayerController / UI)
    participant NPC as NPC (USDQ_DialogueComponent / PassiveComp)
    participant PQC as 服务端权威 (USDQ_PlayerQuestComponent)
    participant WQC as 世界任务组件 (USDQ_WorldQuestComponent)
    participant Inv as 外部系统 (ISDQ_NarrativeInventoryInterface)

    Client->>PQC: 交互请求 / BeginAuthoritativeDialogueSession(NPC, Interactor)
    Note over NPC,PQC: 或由服务端 USDQ_PassiveDialogueComponent 校验冷却/LOS/过滤钩子后发起 BeginAuthoritativeDialogueSessionWithAsset
    PQC->>PQC: 校验距离、服务端独占锁 (bExclusiveSingleInteractor / ActiveExclusiveInteractor) 与入口条件
    PQC-->>Client: Client_StartDialogueSessionByGuid / Client_StartPassiveDialogueSessionByGuid (StartNodeGuid, SessionGuid)
    Client->>NPC: 渲染当前节点文本 (FormatNarrativeTokens + 富文本打字机) 与可见选项
    Client->>PQC: Server_NotifySelectOptionByGuid(DialogueComp, SessionGuid, ExpectedSourceNodeGuid, OptionGuid)
    PQC->>PQC: 校验 WithValidation、SessionGuid、可见选项集、ShowConditions 与 EnableConditions
    PQC->>PQC: Pass 1: 累积预检全部 AbortBatch 动作 (背包净增减/总扣款/前置条件)
    alt 预检失败或服务端执行失败
        PQC->>PQC: 保持会话停留在当前节点并回滚/不推进 (不发送 Accept RPC)
    else 预检全部通过
        PQC->>Inv: Pass 2: 执行 Authority 域动作 (扣钱/给物品/加好感/设黑板/改任务)
        PQC->>WQC: (若为世界范围动作) 更新世界任务或世界黑板
        PQC->>PQC: 推进服务端会话至 PresentedNodeGuid 并记录已读 GUID
        PQC-->>Client: Client_AcceptDialogueOptionByGuid (执行 OwningClient 域动作并呈现目标节点)
        PQC-->>Client: COND_OwnerOnly / FastArray 增量复制最新任务、好感与黑板状态
    end
```

### 网络同步契约
1. **个人叙事状态（`USDQ_PlayerQuestComponent`）**：
   - `ActivePersonalQuests`（`FSDQ_QuestStateArray`）、`CompletedPersonalQuests`、`TrackedQuest`、`TrackedQuestGuid`、`NPCRelationships`、`PlayedDialogueGuids`、`NarrativeFlags`、`NarrativeInts`、`ReadOptionGuids` 全部采用 `DOREPLIFETIME_CONDITION(..., COND_OwnerOnly)`，仅同步给当前所属客户端，确保跨玩家隐私隔离与带宽最小化。
2. **世界共享状态（`USDQ_WorldQuestComponent`）**：
   - 挂载于 `AGameStateBase`，`ActiveQuests` 采用 `FFastArraySerializer`（`FSDQ_QuestStateArray`）实现单条目脏标记增量同步，全房间玩家共享；构造函数与 `OnRegister` 初始化 `OwningComponent` 以保证 JIP 首包安全重建目标。
3. **服务端会话与客户端表现解耦**：
   - 服务端仅使用 `USDQ_DialogueComponent::ActiveExclusiveInteractor` 管理 `bExclusiveSingleInteractor` 独占锁，不向非本地控制器的本地表现字段（`CurrentDialogue` / `ActiveDialogueWidget` / Tick）写入状态；所有客户端 UI 输入模式、光标与软聚焦操作均守卫 `PC->IsLocalController()`。

---

## 4. 对外契约与跨插件桥接指南（External Contracts & Bridging Guide）

外部模块（如主模块 `Cooker`、`CookerBridge`）接入 `SDQ` 时，只需在 Build.cs 中依赖 `"SimpleDialogue_Quest"`，严禁依赖 `"SimpleDialogue_QuestLevel"` 或 `"SimpleDialogue_QuestEditor"`。

### 常用头文件引入速查表

| 业务场景 | 标准 `#include` 路径 |
|---|---|
| 外部角色/控制器实现背包与金币读写 | `#include "Interfaces/SDQ_NarrativeInventoryInterface.h"` |
| 外部控制器接管对话输入模式切换 | `#include "Interfaces/SDQ_DialogueInputInterface.h"` |
| 外部 NPC 实现对话交互入口 | `#include "Interfaces/SDQ_DialogueInteractableInterface.h"` |
| 外部 NPC 实现商店打开回调 | `#include "Interfaces/SDQ_NarrativeShopInterface.h"` |
| 访问 NPC 对话组件与 `FSDQ_ResolvedDialoguePath` | `#include "Components/SDQ_DialogueComponent.h"` |
| 访问 NPC 被动/强制触发对话组件 | `#include "Components/SDQ_PassiveDialogueComponent.h"` |
| 访问玩家个人任务/好感度/黑板组件 | `#include "Components/SDQ_PlayerQuestComponent.h"` |
| 访问世界全局任务组件 | `#include "Components/SDQ_WorldQuestComponent.h"` |
| 访问全局叙事事件总线、存档与 GUID 缓存 | `#include "Subsystems/SDQ_NarrativeSubsystem.h"` |
| 派生自定义对话动作 (`FSDQ_DialogueActionBase`) | `#include "Types/SDQ_DialogueAction.h"` |
| 派生自定义对话条件 (`FSDQ_DialogueConditionBase`) | `#include "Types/SDQ_DialogueCondition.h"` |
| 使用动态叙事文本占位符格式化 | `#include "Types/SDQ_NarrativeTypes.h"` |
| 访问全局配置与功能开关中枢 | `#include "Settings/SDQ_DeveloperSettings.h"` / `#include "Settings/SDQ_ConfigDataAsset.h"` |
| 引用对话/任务/NPC/物品数据资产 | `#include "Data/SDQ_DialogueAsset.h"` / `#include "Data/SDQ_QuestAsset.h"` / `#include "Data/SDQ_NPCDefinition.h"` / `#include "Data/SDQ_ItemDefinition.h"` |
| 引用存档结构与持久化载体 | `#include "SaveGame/SDQ_SaveGame.h"` |
| 派生或挂载游戏状态/玩家状态基类 | `#include "Actors/SDQ_GameState.h"` / `#include "Actors/SDQ_PlayerState.h"` |
| 挂载或扩展对话/任务 UI 控件 | `#include "UI/SDQ_DialogueWidget.h"` / `#include "UI/SDQ_QuestJournalWidget.h"` / `#include "UI/SDQ_QuestListEntryWidget.h"` / `#include "UI/SDQ_QuestTrackerWidget.h"` |

### 外部接入三步法
1. **挂载核心组件**：
   - 在项目的 `APlayerState`（或 `APlayerController`）构造函数中创建 `USDQ_PlayerQuestComponent`。
   - 在项目的 `AGameStateBase` 构造函数中创建 `USDQ_WorldQuestComponent`（或直接继承 `ASDQ_GameState`）。
2. **实现解耦接口**：
   - 在玩家控制器或角色上实现 `ISDQ_NarrativeInventoryInterface`（对接项目背包如 `NormalInventory`）与 `ISDQ_DialogueInputInterface`。
   - 在 NPC 上挂载 `USDQ_DialogueComponent`（按需加挂 `USDQ_PassiveDialogueComponent`）并实现 `ISDQ_DialogueInteractableInterface`（在服务端调用 `PQC->BeginAuthoritativeDialogueSession(DialogueComp, Interactor)`）。
3. **广播玩法事件驱动任务目标**：
   - 当外部系统在服务端发生击杀、采集、制作等事件时，调用 `USDQ_NarrativeSubsystem::BroadcastNarrativeEvent(Instigator, EventTag, TargetTag, Count)` 即可自动驱动所有匹配的个人与世界任务目标推进。
