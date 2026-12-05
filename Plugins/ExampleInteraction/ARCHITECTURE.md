# ExampleInteraction (EI) — 架构说明 (UE 5.9 Closed-Set Architecture)

## 1. 模块边界与职责划分

`ExampleInteraction` (`EI`) 是项目中高度自洽、零外部玩法插件硬依赖的通用多人交互底座插件（支持跨平台与 Linux 专服构建），由三个模块组成：

| 模块名 | 类型 (`Type`) | 加载阶段 (`LoadingPhase`) | 核心职责 |
|---|---|---|---|
| `ExampleInteraction` | `Runtime` | `PreDefault` | 核心交互运行时：发起者感知检测/输入路由/单例浮窗 Presenter/服务端反作弊校验 (`UEI_InteractorComponent`)、轻量化 `USceneComponent` 交互目标与 7 阶段状态机 (`UEI_InteractableComponent`)、零组件开销纯接口协议 (`IEI_InteractableInterface`)、世界子系统 (`UEI_InteractionWorldSubsystem`)、双核项目设置 (`UEI_InteractionSettings` / `UEI_ConfigDataAsset`)、QTE 动画通知 (`UEI_AnimNotifyState_QTEWindow`) 与 C++ 提示 UI 基类 (`UEI_PromptUserWidget`)。 |
| `ExampleInteractionEditor` | `Editor` | `PostEngineInit` | 编辑器工作台扩展：通过 UE 5.9 `UAssetDefinition_EI_InteractionKey` (`UAssetDefinitionDefault`) 与 `UEI_InteractionKeyFactory` 将 `UEI_InteractionKey` 注册至根级 `Miscellaneous` 与 `Example Interaction Plugin` 菜单分类（`UEI_ConfigDataAsset` 遵循工程 9 核 DataAsset 约束，不注册 NewMenu `UFactory`，由 `CookerEditor` 统一浏览与编辑）。 |
| `ExampleInteractionLevel` | `Runtime` | `Default` | 靶场演示与端到端压力验证模块：提供可程序化生成的交互竞技场 (`AEI_LevelArenaBuilder`)、竞争 AI (`AEI_LevelRivalBotPawn`)、控制台 (`UEI_LevelControlCenterWidget`) 与遥测 HUD (`UEI_LevelTelemetryHUDWidget`)；测试地图路径 `/ExampleInteraction/Maps` 已在宿主 `Config/DefaultGame.ini` 的 `DirectoriesToNeverCook` 中排除打包。 |

---

## 2. 闭集目录分类树 (Closed-Set Folder Taxonomy)

插件严格遵循全项目闭集目录白名单（`Types/`, `Data/`, `Settings/`, `Ports/`, `Subsystems/`, `Components/`, `Actors/`, `Framework/`, `Animation/`, `UI/`, `Workbench/`, `Utils/`, `Tests/`），除模块入口头文件外，所有源码均归入标准闭集子目录，`Public` 与 `Private` 保持 1:1 镜像：

```text
Plugins/ExampleInteraction/Source/
├── ExampleInteraction/
│   ├── Public/
│   │   ├── ExampleInteraction.h                       # 模块入口与统一日志诊断宏 (LogEI / EI_LOGS_LINE)
│   │   ├── Types/
│   │   │   └── EI_InteractableData.h                  # 纯 UENUM/USTRUCT 数据契约 (FEI_InteractableData, FEI_InteractionOption, FEI_InteractionQueryResult, FEI_RuntimeQTEParams, EEI_InteractionType, EEI_InteractionPhase, EEI_DetectionMode 等，含完整 operator== 与窗口区间校验)
│   │   ├── Data/
│   │   │   └── EI_InteractionKey.h                    # 交互按键主数据资产 (UEI_InteractionKey : UPrimaryDataAsset)
│   │   ├── Settings/
│   │   │   ├── EI_ConfigDataAsset.h                   # 6 大域全局功能开关/倍率与兜底字体配置 (FEI_FeatureConfig) 及预设资产 (UEI_ConfigDataAsset)
│   │   │   └── EI_InteractionSettings.h               # Project Settings -> Plugins -> ExampleInteraction 入口 (UEI_InteractionSettings / UEI_DeveloperSettings，支持 RuntimeOverride > OverrideConfigAsset > DefaultConfig > Legacy INI 优先级与惰性加载)
│   │   ├── Ports/
│   │   │   ├── EI_InteractableInterface.h             # 零组件开销交互契约接口 (IEI_InteractableInterface，原生虚表优先 + 蓝图覆盖混合派发)
│   │   │   └── EI_InteractionIndicatorInterface.h     # 浮窗 UI 指示器契约接口 (IEI_InteractionIndicatorInterface)
│   │   ├── Subsystems/
│   │   │   └── EI_InteractionWorldSubsystem.h         # 世界交互子系统（仅限 Game/PIE/GamePreview）：托管纯接口 Actor 服务端独占锁与冷却、AnimNotify QTE 每网格运行期状态、单机引用计数 QTE 全局时间膨胀栈及 OnActorDestroyed 自动回收
│   │   ├── Components/
│   │   │   ├── EI_InteractableComponent.h             # 轻量 USceneComponent 可交互物：7 阶段生命周期、瞬态 Notify QTE 覆盖层、量化进度同步、动画擦除与权威冷却
│   │   │   └── EI_InteractorComponent.h               # 发起者组件：多模式感知检测、单例 UWidgetComponent Presenter、EnhancedInput 路由与兜底 IMC、客户端预测与服务端权威反作弊校验
│   │   ├── Animation/
│   │   │   └── EI_AnimNotifyState_QTEWindow.h         # 无状态资产级蒙太奇分支点 QTE 窗口通知（运行期状态完全下沉至 UEI_InteractionWorldSubsystem）
│   │   └── UI/
│   │       └── EI_PromptUserWidget.h                  # C++ 交互浮窗基类（全 BindWidget 强绑定，零 BindWidgetOptional，零运行期字体资产篡改，零 UI 层 IMC 泄漏）
│   └── Private/
│       ├── ExampleInteraction.cpp
│       ├── Types/EI_InteractableData.cpp
│       ├── Data/EI_InteractionKey.cpp
│       ├── Settings/ (EI_ConfigDataAsset.cpp, EI_InteractionSettings.cpp)
│       ├── Ports/ (EI_InteractableInterface.cpp, EI_InteractionIndicatorInterface.cpp)
│       ├── Subsystems/EI_InteractionWorldSubsystem.cpp
│       ├── Components/
│       │   ├── EI_InteractableComponent.cpp
│       │   ├── EI_InteractorComponent.cpp
│       │   └── Submodules/                            # Interactor 纯 C++ 子模块 (DetectionPipeline / PromptPresenter / InputRouter / LocalRunner / ServerValidator)
│       ├── Animation/EI_AnimNotifyState_QTEWindow.cpp
│       ├── UI/EI_PromptUserWidget.cpp
│       └── Tests/                                     # 核心交互、双核配置与多人网络自动化测试套件
├── ExampleInteractionEditor/
│   ├── Public/
│   │   ├── ExampleInteractionEditor.h
│   │   └── Workbench/
│   │       ├── AssetDefinition_EI_InteractionKey.h    # UE 5.9 UAssetDefinitionDefault 资产定义
│   │       ├── EI_InteractionKeyAction.h              # 兼容转发头（旧 FAssetTypeActions_Base 已退役）
│   │       └── EI_InteractionKeyFactory.h             # UEI_InteractionKey 资产创建工厂
│   └── Private/
│       ├── ExampleInteractionEditor.cpp
│       └── Workbench/ (AssetDefinition_EI_InteractionKey.cpp, EI_InteractionKeyAction.cpp, EI_InteractionKeyFactory.cpp)
└── ExampleInteractionLevel/
    ├── Public/
    │   ├── ExampleInteractionLevelModule.h
    │   ├── Framework/ (EI_LevelGameMode.h, EI_LevelCharacter.h, EI_LevelPlayerController.h)
    │   ├── Actors/    (EI_LevelArenaBuilder.h, EI_LevelInteractableActor.h, EI_LevelPureInterfaceActor.h, EI_LevelHybridInterfaceActor.h, EI_LevelRivalBotPawn.h, EI_LevelGuideSignActor.h)
    │   ├── UI/        (EI_LevelControlCenterWidget.h, EI_LevelTelemetryHUDWidget.h)
    │   └── Utils/     (EI_LevelFontUtils.h, EI_LevelTags.h)
    └── Private/
        ├── ExampleInteractionLevelModule.cpp
        ├── Framework/ ...
        ├── Actors/    ...
        ├── UI/        ...
        ├── Utils/     ...
        └── Tests/     (EI_LevelTests.cpp, EI_LevelNetworkTests.cpp, EI_ChallengerTests.cpp)
```

---

## 3. 核心架构数据流与多人同步链路

```mermaid
flowchart TD
    subgraph Client["客户端 (AutonomousProxy / Local Player)"]
        Input["Enhanced Input / InteractionInput"] --> Interactor["UEI_InteractorComponent"]
        Interactor -->|Overlap + LoS + Cone + Hysteresis| Target["UEI_InteractableComponent (USceneComponent) / IEI_InteractableInterface"]
        Interactor -->|单例 Presenter 渲染| PromptUI["UEI_PromptUserWidget (BindWidget)"]
        Interactor -->|1. 客户端即时表现预测| Predicted["PredictInteract -> LocalPredictedPhase / OnPredictedInteract / EI_ExecutePredictedInteraction"]
        Interactor -->|2. Server RPC WithValidation| ServerRPC["Server_BeginInteractTarget / Server_InteractTarget / Server_CancelInteractTarget / Server_SyncInteractionProgress"]
    end

    subgraph Server["服务端权威 (Authority)"]
        ServerRPC --> AntiCheat["权威反作弊与限流校验：<br/>WithValidation / 滑动窗口限流 / 距离 / 视线遮挡 / 扇区角 / GameplayTag / 独占锁 / 持键与 QTE 窗口"]
        AntiCheat -->|校验通过| Execute["CommitInteraction -> OnInteract(bIsLocal=false)<br/>& IEI_InteractableInterface::EI_ExecuteInteraction"]
        AntiCheat -->|校验拒绝| Reject["Client_OnInteractionValidationResult / Client_OnInteractionValidated / Client_InteractionValidated<br/>仅非权威端回滚预测态并广播 OnInteractionDenied"]
        Execute --> Rep["属性复制 + FlushNetDormancy：<br/>InteractableData / bInteractionActive / CurrentPhase / OccupyingInteractor / ReplicatedInteractionPercentage"]
    end

    Rep --> ClientUI["客户端 UI 刷新与远端动画擦除同步"]
```

### 核心工程不变量与多人同步铁律
1. **服务端权威**：所有世界状态变更仅在 `HasAuthority()` 分支（`OnInteract` 中 `bIsLocal == false` 或 `EI_ExecuteInteraction`）执行；所有 Server RPC 具备 `WithValidation`、参数边界校验与限流保护，且禁止客户端以 `Interactable == nullptr` 降级绕过带组件 Actor 的权威校验。
2. **预测态与权威态解耦**：客户端预测写入独立非复制 `LocalPredictedPhase`（`GetVisualPhase()`），不污染服务端复制权威 `CurrentPhase`；校验拒绝回调仅在 `!HasAuthority()` 回滚客户端预测态，避免 ListenServer 误清权威冷却。
3. **轻量化组件与单例 UI Presenter**：`UEI_InteractableComponent` 继承自轻量级 `USceneComponent`（而非沉重的 `UWidgetComponent`），交互提示由本地 `UEI_InteractorComponent` 持有的单个瞬态 `InteractionPromptPresenter` (`UWidgetComponent`) 统一渲染，显著降低海量世界交互物的物理与渲染代理开销。
4. **双模目标与世界子系统托管**：
   - 带组件 Actor 由 `UEI_InteractableComponent` 驱动完整 7 阶段状态机、独占锁与瞬态 QTE 覆盖层（严禁为瞬态 QTE 覆写复制字段 `InteractableData`）。
   - 纯接口 Actor（仅实现 `IEI_InteractableInterface`）的客户端检测由瞬态 `AutoBridge` 桥接，服务端并发占用锁与冷却时间由 `UEI_InteractionWorldSubsystem` 集中托管，并在 `OnActorDestroyed` / 世界卸载时自动清理。
5. **无状态 AnimNotify QTE 与引用计数时间膨胀栈**：`UEI_AnimNotifyState_QTEWindow` 不持有任何运行期可变成员，按 `(USkeletalMeshComponent, NotifyInstance)` 将状态与持久化绑定目标下沉至 `UEI_InteractionWorldSubsystem`；全局时间膨胀仅在 `NM_Standalone` 通过引用计数栈生效，Actor 销毁或热关开关时强制归还。
6. **双核配置与惰性加载**：`UEI_InteractionSettings` 按 `RuntimeOverride > OverrideConfigAsset > DefaultConfig > Legacy INI` 优先级提供配置，严禁在 `PreDefault` CDO `PostInitProperties` 中触发同步磁盘加载；兜底中文字体通过 `FEI_FeatureConfig::FallbackChineseFont` 配置，严禁运行期修改磁盘 `UFont` 资产。

---

## 4. 外部系统桥接指南 (External Bridging)

`ExampleInteraction` 对宿主工程与具体玩法插件（如 `Cooker`、`NormalInventory`、`HomelandBuilder`、`MiniGameCollection`）保持零代码耦合。外部系统遵循单向依赖原则，通过模块依赖引入 `ExampleInteraction`：

- **标准头文件引用路径**：
  - `#include "Types/EI_InteractableData.h"`
  - `#include "Data/EI_InteractionKey.h"`
  - `#include "Settings/EI_ConfigDataAsset.h"`
  - `#include "Settings/EI_InteractionSettings.h"`
  - `#include "Ports/EI_InteractableInterface.h"`
  - `#include "Ports/EI_InteractionIndicatorInterface.h"`
  - `#include "Subsystems/EI_InteractionWorldSubsystem.h"`
  - `#include "Components/EI_InteractableComponent.h"`
  - `#include "Components/EI_InteractorComponent.h"`
  - `#include "Animation/EI_AnimNotifyState_QTEWindow.h"`
  - `#include "UI/EI_PromptUserWidget.h"`
- **宿主工程现存桥接与集成点**：
  - `Source/CookerBridge`：统一跨插件桥接模块，集中承载 `ExampleInteraction` 与 `HomelandBuilder`（耕作/建造台/模板）、`NormalInventory`（容器/拾取/商店）、`Cooker` 业务交互组件间的适配逻辑。
  - `Source/CookerEditor`：通过 `SCED_CookerDataAndSettingsHub` 集成 `UEI_InteractionSettings`、`UEI_ConfigDataAsset` 与 `UEI_InteractionKey` 的数据资产浏览与配置审计。
  - `Config/DefaultGame.ini`：`[/Script/ExampleInteraction.EI_InteractionSettings]` 持久化项目级默认交互键 `DefaultInteractionKey=/Game/0_Cooker/Input/EIK_Interact.EIK_Interact`。
