# HomelandBuilder (HB / HBF / HBT) — 闭集目录大一统架构说明

## 1. 模块拓扑与职责边界 (Module Topology & Dependency DAG)

`HomelandBuilder` 插件涵盖三大核心业务域：
- **`HB`（自由建造系统）**：地皮网格/体素占地校验、插槽吸附（Snap）、俯视建造会话、Ghost 实时预览、ISM/Actor 双模渲染、增量命令复制与撤销/重做、灾难恢复存档。
- **`HBF`（FarmSystem 耕作系统）**：耕作土壤（干湿变体、室外淋雨判定、肥料保水/增产/加速）、多品类作物（基础、再生、果树、野生、藤蔓蔓延）、确定性日结算与客户端交互预测回滚。
- **`HBT`（TemplateSystem 模板建造系统）**：地皮模板下单、货币与多物品原子扣费、工期推进、取消按实付快照退款、施工脚手架与竣工实体/LevelInstance 切换。

插件严格遵循全项目大一统**三模块隔离与闭集目录架构（Closed-Set Folder Taxonomy）**，消除了早期拆散的 `HomelandBuilderMVVM`、`HomelandBuilderInventoryBridge`、`HomelandBuilderInteractionBridge`、`HomelandBuilderGameplayCameraBridge`、`HomelandBuilderEditorInventoryBridge` 五个碎片模块，收敛为以下三个标准模块（游戏工程特定的背包/交互/存档/事件桥接位于宿主工程 `Source/CookerBridge/{Public,Private}/HomelandBuilder/`，物品工作台扩展位于 `Source/CookerEditor/`）：

```mermaid
flowchart TD
    HB["HomelandBuilder (Runtime Core)"]
    HBEd["HomelandBuilderEditor (Editor Asset Definitions & Localization)"]
    HBLvl["HomelandBuilderLevel (UncookedOnly Showcase & QA Level)"]
    CB["CookerBridge (Game-Specific Inventory / Interaction / Save / Event Bridge)"]
    CEd["CookerEditor (Unified Item/NPC Workbench Sections)"]

    HBEd --> HB
    HBLvl --> HB
    CB --> HB
    CEd --> HB
    CEd --> HBEd
```

| 模块名 | 类型 (`Type`) | 加载阶段 (`LoadingPhase`) | 核心职责 |
|---|---|---|---|
| `HomelandBuilder` | `Runtime` | `Default` | 核心运行时模块：包含所有契约接口 (`Ports/`)、数据结构 (`Types/`)、数据资产 (`Data/`)、全局配置与功能开关中枢 (`Settings/`)、权威与表现子系统 (`Subsystems/`)、复制/渲染/吸附组件 (`Components/`)、场景实体 (`Actors/`)、俯视相机 (`Camera/`)、存档与灾难恢复 (`SaveGame/`)、放置规则与命令策略 (`Modules/`)、无状态纯函数算法 (`Solvers/`)、MVVM 视图与控件 (`UI/`) 以及核心自动化测试 (`Private/Tests/`)。 |
| `HomelandBuilderEditor` | `Editor` | `PostEngineInit` | 编辑器资产定义与本地化模块：提供 5 类核心 DataAsset 的 `UAssetDefinitionDefault` 资产注册与工厂 (`Workbench/HB_AssetDefinitionsEditor`, `Workbench/HB_AssetFactories`)、中英双语属性反射本地化表 (`Localization/`) 及编辑器自动化测试 (`Private/Tests/HB_AssetDefinitionTests.cpp`)。（注：跨插件物品工作台分栏 `Building` / `Farming` 与 Authoring 服务已统一收归 `Source/CookerEditor/`。） |
| `HomelandBuilderLevel` | `UncookedOnly` | `Default` | 独立演示与自动化验证关卡模块（不随 Shipping 包烘焙发布，且已在 `DefaultGame.ini` `DirectoriesToNeverCook` 排除）：提供与外部背包/交互解耦的内存态适配器 (`FHB_DemoStatefulAdapter`)、展示关卡 GameMode/Character/PC (`Framework/`)、展区标牌/状态机机关/演示土壤 (`Actors/`)、全功能 QA 控制台 (`UI/`)、演示原生 Tag (`Utils/`) 及关卡/资产自动化验证测试 (`Private/Tests/`)。 |

> **可裁剪性保证**：`HomelandBuilder` 核心运行时对 `HomelandBuilderEditor`、`HomelandBuilderLevel` 与 `CookerBridge` **零反向依赖**。在衍生项目投产打包时，`HomelandBuilderLevel`（`UncookedOnly`）与 `HomelandBuilderEditor`（`Editor`）不会进入 Shipping 包，完全不影响核心建造、耕作与模板建造运行。

---

## 2. 闭集目录分类树 (Closed-Set Folder Taxonomy)

所有源码严格归入闭集白名单目录（`Ports/`、`Types/`、`Data/`、`Settings/`、`Subsystems/`、`Components/`、`Actors/`、`AI/`（按需，当前无 AI 类故不建空目录）、`Camera/`、`SaveGame/`、`Modules/`、`Solvers/`、`UI/`），`Public/` 与 `Private/` 保持 1:1 镜像对称：

```text
Plugins/HomelandBuilder/Source/
├── HomelandBuilder/
│   ├── HomelandBuilder.Build.cs
│   ├── Public/
│   │   ├── HomelandBuilder.h                                      # 模块入口 (FHB_Module)
│   │   ├── HomelandBuilderLog.h                                   # 统一日志分类 (LogHomelandBuilder)
│   │   ├── Ports/                                                 # 【跨系统/跨插件契约接口层】
│   │   │   ├── IHB_InteractionAdapter.h                           # 交互提示抑制与手持物品查询契约
│   │   │   ├── IHB_InventoryAdapter.h                             # 主背包/建造背包/模板资源读写契约
│   │   │   ├── IHB_ItemDefinition.h                               # 物品定义轻量查询契约
│   │   │   ├── IHB_SoilComponent.h                                # 土壤干湿变体、水壶、野生偏好与室内外查询契约 (IHB_SoilTarget)
│   │   │   ├── HB_PlacedActorInterface.h                          # 已放置实体布局回调与自定义状态序列化接口 (IHB_PlacedActorInterface)
│   │   │   └── HBT_TemplatePanelInterface.h                       # 模板面板绑定契约 (IHBT_TemplatePanelInterface)
│   │   ├── Types/                                                 # 【纯数据结构、枚举、网络载荷与原生 Tag】
│   │   │   ├── HB_CoreTypes.h                                     # FParcelId, FPlacedObjectId, EBuildRenderMode 等基础类型
│   │   │   ├── HB_LayoutTypes.h                                   # FPlacedObjectRecord, FBuildLayoutState, HB_PlacedObjectFlags, HB_WireLimits
│   │   │   ├── HB_ParcelTypes.h                                   # 地皮网格与边界配置结构（含 bLocked / LockExpiresAt）
│   │   │   ├── HB_SnapTypes.h                                     # 插槽定义与吸附求交结果结构
│   │   │   ├── HB_Tags.h                                          # 建造核心原生 GameplayTags
│   │   │   ├── HB_InfoMessageTags.h                               # 建造提示消息原生 GameplayTags
│   │   │   ├── HB_BuildCommandTypes.h                             # 客户端建造请求命令载荷与回执枚举
│   │   │   ├── HB_ReplicationTypes.h                              # FastArray 布局增量复制条目与容器
│   │   │   ├── HBF_FarmingTypes.h                                 # 土壤/作物运行时结构、季节枚举与肥料效果结构（注：物品肥料 Fragment 位于 CookerBridge/.../CB_HBFertilizerFragment.h）
│   │   │   └── HBT_TemplateTypes.h / HBT_Tags.h / HBT_InfoMessageTags.h
│   │   ├── Data/                                                  # 【纯业务数据资产 (UPrimaryDataAsset)】
│   │   │   ├── HB_AssetDefinitions.h                              # UBuildingAssetDefinition 可放置建筑定义资产
│   │   │   ├── HBF_PlantAssetDefinition.h                         # UHBF_PlantAssetDefinition 作物阶段与收获定义资产
│   │   │   ├── HBF_FarmingRegistry.h                              # UHBF_FarmingRegistry 作物与肥料效果注册表资产
│   │   │   └── HBT_TemplateAssetDefinition.h                      # UHBT_TemplateAssetDefinition 模板建造成本与工期定义资产
│   │   ├── Settings/                                              # 【全局配置与功能开关中枢 (UDeveloperSettings + UPrimaryDataAsset)】
│   │   │   ├── HB_ConfigDataAsset.h                               # UHB_ConfigDataAsset & FHB_FeatureConfig 六大子域开关/倍率预设资产
│   │   │   ├── HB_DeveloperSettings.h                             # UHB_DeveloperSettings 全局配置与按 GameInstance 隔离的运行时覆盖中枢
│   │   │   ├── HB_BuildModeSettings.h                             # UHB_BuildModeSettings 建造详细参数与资源表设置
│   │   │   └── HBF_FarmingSettings.h                              # UHBF_FarmingSettings 耕作注册表与水壶 Tag 设置
│   │   ├── Subsystems/                                            # 【全局/世界/本地玩家子系统层】
│   │   │   ├── HB_BridgeSubsystem.h                               # FHB_BridgeRegistry / UHB_BridgeSubsystem per-GI 适配器与配置隔离中心
│   │   │   ├── HB_BuildAssetRegistry.h                            # 建筑资产与 ItemTag 双向索引子系统
│   │   │   ├── HB_BuildAuthorityService.h                         # 服务端权威放置、拆除、拾起移动、撤销事务服务
│   │   │   ├── HB_BuildModeSubsystem.h                            # 本地玩家建造会话、Ghost 预览、相机与输入路由子系统
│   │   │   ├── HB_LayoutPresentationSubsystem.h                   # 客户端布局增量重建与 ISM/Actor 表现调度子系统
│   │   │   ├── HB_ParcelRegistry.h                                # 地皮 Actor 空间注册与寻址子系统
│   │   │   ├── HB_SnapRegistry.h                                  # 全局吸附插槽提供者注册与空间检索子系统
│   │   │   ├── HBF_FarmingSubsystem.h                             # 服务端权威耕作状态机与自然日推进子系统
│   │   │   ├── HBT_TemplateRegistry.h                             # 模板资产全局索引子系统
│   │   │   ├── HBT_TemplateAuthorityService.h                     # 服务端权威模板下单、扣费、完工与按实付快照取消退款事务服务
│   │   │   ├── HBT_TemplateParcelRegistry.h                       # 模板地皮注册子系统
│   │   │   └── HBT_TemplateSubsystem.h                            # 模板状态查询与日推进调度子系统
│   │   ├── Components/                                            # 【Actor 组件与内部状态机层】（注：ExampleInteraction 交互组件与 NormalInventory 适配器已收归 Source/CookerBridge/.../HomelandBuilder/）
│   │   │   ├── HB_BuildReplicationComponent.h                     # 地皮 FastArray 权威布局复制组件
│   │   │   ├── HB_BuildRequestComponent.h                         # 挂载于 PlayerController 的建造/耕作 Server RPC 通道组件
│   │   │   ├── HB_ActorLayoutRendererComponent.h                  # Actor 模式布局实例管理组件
│   │   │   ├── HB_InstancedLayoutRendererComponent.h              # HISM 批量网格与自定义浮点材质渲染组件
│   │   │   ├── HB_SnapProviderComponent.h / HB_SnapSocketMarkerComponent.h
│   │   │   ├── HBT_OrderReplicationComponent.h                    # 模板地皮订单复制与表现刷新组件
│   │   │   ├── HBT_TemplateRequestComponent.h                     # 挂载于 PlayerController 的模板订单 Server RPC 组件
│   │   │   └── HBT_BuildAreaComponent.h                           # 模板地皮包围盒区域与施工/竣工实体管理组件
│   │   ├── Actors/                                                # 【场景实体层】
│   │   │   ├── HB_ParcelRuntimeActor.h                            # 自由建造地皮运行时 Actor
│   │   │   ├── HB_BuildStationActor.h                             # 建造台 Actor
│   │   │   ├── HB_GhostPreviewActor.h                             # 放置预览 Ghost Actor
│   │   │   ├── HB_PlacedActorBase.h / HB_PlacedBuildingElements.h # 可放置建筑基类与 7 大标准建筑构件
│   │   │   ├── HB_PickupActor.h                                   # 世界可拾取物 Actor
│   │   │   ├── HBF_SoilActor.h / HBF_PlantActor.h / HBF_AdvanceDayConsole.h
│   │   │   └── HBT_TemplateParcelActor.h                          # 模板建造地皮 Actor
│   │   ├── Camera/                                                # 【建造俯视相机契约与实现层】
│   │   │   ├── IHB_CameraProvider.h                               # 建造俯视相机生命周期契约
│   │   │   └── HB_BuildCameraActor.h                              # 俯视建造相机 Actor (实现 IHB_CameraProvider)
│   │   ├── SaveGame/                                              # 【持久化存档、版本迁移与灾难恢复层】
│   │   │   ├── HB_BuildSaveData.h / HB_SaveGame.h / HB_SaveRecoveryTypes.h
│   │   │   ├── HB_LayoutMigration.h                               # 布局版本迁移纯函数工具
│   │   │   ├── HB_SaveRecovery.h                                  # 存档快照校验、CRC32 校验与灾难回滚求解器
│   │   │   ├── HBF_FarmingSaveData.h / HBF_SaveGame.h             # 耕作存档载荷与 SaveGame 对象
│   │   │   └── HBT_TemplateSaveData.h / HBT_SaveGame.h            # 模板订单存档载荷与 SaveGame 对象
│   │   ├── Modules/                                               # 【可插拔放置规则与可逆命令策略层】
│   │   │   ├── HB_BuildCommands.h                                 # 放置/拆除/移动可逆命令对象
│   │   │   ├── HB_PlacementRule.h                                 # UHB_PlacementRule 可实例化放置规则基类
│   │   │   ├── HB_Rule_RequireSnap.h                              # 插槽吸附必选规则
│   │   │   └── HB_Rule_TerrainSlope.h                             # 地形坡度限制规则
│   │   ├── Solvers/                                               # 【无状态纯函数算法库】（注：建造背包桥接 UCB_HBBuildBackpackBridge 已迁至 CookerBridge/.../CB_HomelandInventoryAdapter.h）
│   │   │   ├── HB_FootprintHelper.h                               # AABB 旋转、网格对齐与占地重叠数学计算
│   │   │   └── HB_PlacementValidation.h                           # 四阶段放置合法性纯函数校验管线
│   │   └── UI/                                                    # 【MVVM ViewModel 与 UMG Widget 基类层】
│   │       ├── HB_BuildModeViewModel.h / HB_AssetCatalogEntryViewModel.h
│   │       ├── HB_BuildPanelWidgetBase.h / HB_AssetCatalogEntryWidgetBase.h
│   │       ├── HBT_TemplateCatalogViewModel.h / HBT_TemplateEntryViewModel.h
│   │       └── HBT_TemplatePanelWidgetBase.h / HBT_TemplateEntryWidgetBase.h
│   └── Private/
│       ├── (与 Public/ 1:1 镜像的实现文件)
│       └── Tests/                                                 # 38 个文件（37 个核心建造/耕作/模板/配置中枢/MVVM/审计回归自动化测试 .cpp + HB_TestScaffolding.h）
├── HomelandBuilderEditor/
│   ├── HomelandBuilderEditor.Build.cs
│   ├── Public/
│   │   ├── HomelandBuilderEditor.h
│   │   ├── Workbench/      (HB_AssetDefinitionsEditor.h, HB_AssetFactories.h)
│   │   └── Localization/   (HB_EditorLocTypes.h, HB_EditorLoc.h)
│   └── Private/
│       ├── HomelandBuilderEditor.cpp
│       ├── Workbench/      (HB_AssetDefinitionsEditor.cpp, HB_AssetFactories.cpp)
│       ├── Localization/   (HB_EditorLoc.cpp)
│       └── Tests/          (HB_AssetDefinitionTests.cpp)
└── HomelandBuilderLevel/                                          # UncookedOnly（仅开发与自动化 QA 演示，不打入 Shipping 包）
    ├── HomelandBuilderLevel.Build.cs
    ├── Public/
    │   ├── HomelandBuilderLevelModule.h
    │   ├── Framework/      (HB_DemoGameMode.h, HB_DemoCharacter.h, HB_DemoPlayerController.h, HB_DemoStatefulAdapter.h)
    │   ├── Actors/         (HB_DemoSignboardActor.h, HB_DemoStatefulGadgetActor.h, HB_DemoSoilActors.h)
    │   ├── UI/             (HB_DemoControlCenterWidget.h)
    │   └── Utils/          (HB_DemoTags.h)
    └── Private/
        ├── HomelandBuilderLevelModule.cpp
        ├── Framework/      ...
        ├── Actors/         (HB_DemoSignboardActor.cpp, HB_DemoStatefulGadgetActor.cpp, HB_DemoSoilActors.cpp)
        ├── UI/             ...
        ├── Utils/          ...
        └── Tests/          (HB_DemoInfrastructureTests.cpp, HB_DemoDataAssetGeneratorTests.cpp, HB_DemoLevelGeneratorTests.cpp)
```

> **宿主工程桥接层 (`Source/CookerBridge/{Public,Private}/HomelandBuilder/`)**：
> - `CB_HBFertilizerFragment.{h,cpp}`：NormalInventory 物品肥料 Fragment（原 `HBF_FertilizerFragment`）。
> - `CB_HBInteractableComponents.{h,cpp}`：合并后的建造台/土壤/作物/模板 4 类 ExampleInteraction 桥接组件（原 `Components/*InteractableComponent`）。
> - `CB_HomelandInventoryAdapter.{h,cpp}`：NormalInventory 适配器实现、`UCB_HBInventoryListenerHelper` 与 `UCB_HBBuildBackpackBridge`（原 `HB_NormalInventoryAdapter` / `HB_InventoryListenerHelper` / `HB_BuildBackpackBridge`）。
> - `CB_HomelandInteractionAdapter.{h,cpp}`、`CB_HBSaveParticipant.{h,cpp}`、`CB_HomelandEventBridgeSubsystem.{h,cpp}` 及 `CB_HomelandBuilderBridgeTests.cpp`。

---

## 3. 多人权威数据流与客户端预测对账链路

```mermaid
flowchart TD
    subgraph Client["客户端 (LocalPlayer / AutonomousProxy)"]
        BM["UHB_BuildModeSubsystem<br/>(俯视相机 / Ghost 预览 / 本地校验)"] -->|提交请求 CommandId| Req["UHB_BuildRequestComponent / UHBT_TemplateRequestComponent"]
        SoilUI["UCB_HBSoilInteractableComponent (CookerBridge)<br/>(客户端乐观预测湿润/播种表现)"] -->|Server RPC| Req
    end

    subgraph Server["服务端权威 (Authority — HomelandBuilder Core)"]
        Req -->|WithValidation + 令牌桶限流| Auth["UHB_BuildAuthorityService / UHBF_FarmingSubsystem / UHBT_TemplateAuthorityService"]
        Auth -->|1. 幂等去重 CommandId & 边界/占地/规则复核| Port["IHB_InventoryAdapter 契约端口<br/>(由 FHB_BridgeRegistry / UHB_BridgeSubsystem 按 GI 解析)"]
        Port -->|2. 权威扣除/退还资源| BridgeImpl["CookerBridge 实现层<br/>(FCB_HomelandInventoryAdapter / UCB_HBBuildBackpackBridge)"]
        BridgeImpl --> Mutate["更新权威状态 & 单调递增 Revision"]
        Mutate --> Rep["UHB_BuildReplicationComponent (FFastArraySerializer)<br/>& UHBT_OrderReplicationComponent"]
        Auth -->|Client RPC 回执| Ack["Client_NotifyPlacementResult / 预测确认或回滚"]
    end

    Rep --> Pres["UHB_LayoutPresentationSubsystem<br/>(HISM 批量实例与 AHB_PlacedActorBase 增量同步)"]
    Ack --> SoilUI
```

---

## 4. 常用寻址速查表

| 子系统 / 组件 | 标准头文件包含路径 | 运行时获取方式 |
|---|---|---|
| `UHB_DeveloperSettings` | `#include "Settings/HB_DeveloperSettings.h"` | `UHB_DeveloperSettings::Get()` / `UHB_DeveloperSettings::GetActiveConfig(WorldContext)` |
| `UHB_BuildModeSubsystem` | `#include "Subsystems/HB_BuildModeSubsystem.h"` | `LocalPlayer->GetSubsystem<UHB_BuildModeSubsystem>()` |
| `UHB_BuildAuthorityService` | `#include "Subsystems/HB_BuildAuthorityService.h"` | `UHB_BuildAuthorityService::Get(WorldContext)` |
| `UHB_BuildAssetRegistry` | `#include "Subsystems/HB_BuildAssetRegistry.h"` | `UHB_BuildAssetRegistry::Get(WorldContext)` |
| `UHB_ParcelRegistry` | `#include "Subsystems/HB_ParcelRegistry.h"` | `UHB_ParcelRegistry::Get(WorldContext)` |
| `UHBF_FarmingSubsystem` | `#include "Subsystems/HBF_FarmingSubsystem.h"` | `World->GetSubsystem<UHBF_FarmingSubsystem>()` |
| `UHBT_TemplateSubsystem` | `#include "Subsystems/HBT_TemplateSubsystem.h"` | `UHBT_TemplateSubsystem::Get(WorldContext)` |
| `UHBT_TemplateAuthorityService` | `#include "Subsystems/HBT_TemplateAuthorityService.h"` | `UHBT_TemplateAuthorityService::Get(WorldContext)` |
| `FHB_BridgeRegistry` | `#include "Subsystems/HB_BridgeSubsystem.h"` | `FHB_BridgeRegistry::GetInventoryAdapter(WorldContext)` / `GetInteractionAdapter(WorldContext)` |
| `UCB_HBBuildBackpackBridge` *(CookerBridge)* | `#include "HomelandBuilder/CB_HomelandInventoryAdapter.h"` | `UCB_HBBuildBackpackBridge::ResolveBuildingInventory(PC)` |
