# UDSController (`UDSC`) — Architecture & Closed-Set Standard

## 1. 模块拓扑（3-Module Split）

`UDSController` 遵循项目级三模块职责隔离标准，严禁跨层反向依赖：

```mermaid
flowchart TD
    UDSController["UDSController (Runtime / Default)<br/>核心类型、日历/气候数据资产、配置与开发者设置、世界控制与热源子系统、权威复制组件、床铺/预报 Actor、反射/概率求解器与运行时 UI 基类"]
    UDSControllerEditor["UDSControllerEditor (Editor / PostEngineInit)<br/>JSON/CSV 气候数据导入与烘焙函数库、Slate 环境工作台、实时视口预览、资产工厂与资产定义"]
    UDSControllerLevel["UDSControllerLevel (UncookedOnly / Default)<br/>8 区交互验证竞技场、GameMode/GameState/PlayerController、纯 C++ 验证 UI 与自动化场景测试"]

    UDSControllerEditor --> UDSController
    UDSControllerLevel --> UDSController
```

| 模块名 | 类型 (`Type`) | 加载阶段 (`LoadingPhase`) | 核心职责 |
|---|---|---|---|
| `UDSController` | `Runtime` | `Default` | 生产环境核心运行时：日历规则、气候概率引擎、双核配置（`UUDSC_DeveloperSettings` + `UUDSC_ConfigDataAsset`）与客户端画质偏好（`UUDSC_UserSettings`）、零硬依赖 UDS/UDW 反射桥接、服务端权威时间天气复制组件、空间热源子系统与热源组件、双端局部天气与热力学感知组件、床铺/预报场景 Actor、运行时预报与画质设置 UI 基类 |
| `UDSControllerEditor` | `Editor` | `PostEngineInit` | 编辑器工具链：`UUDSC_ClimateDataImporter`（Schema v2 / Legacy v1 JSON 导入与 DataTable 烘焙）、`Workbench/`（`SUDSC_Workbench` 环境工作台、参数面板、气候视图、预览会话、视口自动对焦、`UDSC_AssetFactories` 与 `UAssetDefinitionDefault` 资产打开路由） |
| `UDSControllerLevel` | `UncookedOnly` | `Default` | 独立演示与验收测试沙盒（`L_UDSC_Showcase`，不随打包发布）：8 大功能验证防区生成器（`AUDSC_LevelArenaBuilder`）、关卡专属 `GameMode` / `GameState` / `Character` / `PlayerController`、纯 C++ 控件树与 QA 压力测试 |

---

## 2. 闭集目录分类（Closed-Set Folder Taxonomy）

所有源码目录严格收敛至标准闭集白名单（`Types/`、`Data/`、`Settings/`、`Subsystems/`、`Components/`、`Actors/`、`Solvers/`、`UI/`、`Library/`、`Workbench/`、`Framework/`、`Utils/`、`Tests/`），已彻底清除 `Calendar/`、`Climate/`、`Control/`、`UDSCLevel/`、`Importer/`、`Importers/`、`AssetDefinitions/` 等旧自定义目录：

```text
Plugins/UDSController/
├── ARCHITECTURE.md
├── UDSController.uplugin
├── Config/
│   └── DefaultUDSController.ini              # 插件级 CoreRedirects（UDSController -> UDSControllerLevel）
├── Source/
│   ├── UDSController/                        # [模块 1] 核心运行时模块
│   │   ├── UDSController.Build.cs
│   │   ├── Public/
│   │   │   ├── UDSController.h
│   │   │   ├── Types/                        # 纯 USTRUCT / UENUM 定义
│   │   │   │   ├── UDSC_CalendarTypes.h
│   │   │   │   └── UDSC_ClimateTypes.h
│   │   │   ├── Data/                         # 运行时数据资产与客户端本地画质设置
│   │   │   │   ├── UDSC_CalendarConfigAsset.h
│   │   │   │   ├── UDSC_ClimateProfileAsset.h
│   │   │   │   ├── UDSC_SkyWeatherProfile.h
│   │   │   │   └── UDSC_UserSettings.h       # Config=GameUserSettings（仅客户端画质/无障碍/镜头热反馈上限）
│   │   │   ├── Settings/                     # 服务端权威全局功能开关、热力学平衡与预设数据资产
│   │   │   │   ├── UDSC_ConfigDataAsset.h
│   │   │   │   └── UDSC_DeveloperSettings.h
│   │   │   ├── Subsystems/                   # UWorldSubsystem
│   │   │   │   ├── UDSC_ControlSubsystem.h
│   │   │   │   └── UDSC_HeatSourceSubsystem.h
│   │   │   ├── Components/                   # UActorComponent / USceneComponent
│   │   │   │   ├── UDSC_HeatSourceComponent.h
│   │   │   │   ├── UDSC_TimeWeatherComponent.h
│   │   │   │   └── UDSC_WeatherSensorComponent.h
│   │   │   ├── Actors/                       # 运行时场景交互 Actor
│   │   │   │   ├── UDSC_BedActor.h
│   │   │   │   └── UDSC_CalendarForecastActor.h
│   │   │   ├── Solvers/                      # 纯数学/概率求解器与反射缓存绑定
│   │   │   │   ├── UDSC_ProfileBindings.h
│   │   │   │   ├── UDSC_ReflectionCache.h
│   │   │   │   └── UDSC_WeatherProbabilityEngine.h
│   │   │   └── UI/                           # UUserWidget 基类（强制 meta=(BindWidget)）
│   │   │       ├── UDSC_CalendarForecastWidget.h
│   │   │       └── UDSC_WeatherSettingsWidget.h
│   │   └── Private/
│   │       ├── UDSController.cpp
│   │       ├── Types/
│   │       │   ├── UDSC_CalendarTypes.cpp
│   │       │   └── UDSC_ClimateTypes.cpp
│   │       ├── Data/
│   │       │   ├── UDSC_CalendarConfigAsset.cpp
│   │       │   ├── UDSC_ClimateProfileAsset.cpp
│   │       │   ├── UDSC_SkyWeatherProfile.cpp
│   │       │   └── UDSC_UserSettings.cpp
│   │       ├── Settings/
│   │       │   ├── UDSC_ConfigDataAsset.cpp
│   │       │   └── UDSC_DeveloperSettings.cpp
│   │       ├── Subsystems/
│   │       │   ├── UDSC_ControlSubsystem.cpp
│   │       │   └── UDSC_HeatSourceSubsystem.cpp
│   │       ├── Components/
│   │       │   ├── UDSC_HeatSourceComponent.cpp
│   │       │   ├── UDSC_TimeWeatherComponent.cpp
│   │       │   └── UDSC_WeatherSensorComponent.cpp
│   │       ├── Actors/
│   │       │   ├── UDSC_BedActor.cpp
│   │       │   └── UDSC_CalendarForecastActor.cpp
│   │       ├── Solvers/
│   │       │   ├── UDSC_ProfileBindings.cpp
│   │       │   ├── UDSC_ReflectionCache.cpp
│   │       │   └── UDSC_WeatherProbabilityEngine.cpp
│   │       ├── UI/
│   │       │   ├── UDSC_CalendarForecastWidget.cpp
│   │       │   └── UDSC_WeatherSettingsWidget.cpp
│   │       └── Tests/                        # 核心运行时自动化测试（9 个测试套件文件）
│   │           ├── UDSC_AdversarialTests.cpp
│   │           ├── UDSC_BindingAuditTests.cpp
│   │           ├── UDSC_CalendarTests.cpp
│   │           ├── UDSC_ChallengerStressTests.cpp
│   │           ├── UDSC_ControlTests.cpp
│   │           ├── UDSC_ProbabilityTests.cpp
│   │           ├── UDSC_QualityPresetTests.cpp
│   │           ├── UDSC_ReflectionTests.cpp
│   │           └── UDSC_TimeWeatherComponentTests.cpp
│   │
│   ├── UDSControllerEditor/                  # [模块 2] 编辑器工作台与导入器模块
│   │   ├── UDSControllerEditor.Build.cs
│   │   ├── Public/
│   │   │   ├── UDSControllerEditor.h
│   │   │   └── Library/                      # 编辑器蓝图/Python 静态函数库
│   │   │       └── UDSC_ClimateDataImporter.h
│   │   └── Private/
│   │       ├── UDSControllerEditor.cpp
│   │       ├── Library/
│   │       │   └── UDSC_ClimateDataImporter.cpp
│   │       ├── Workbench/                    # Slate 工作台、预览会话、视口对焦、工厂与 AssetDefinition
│   │       │   ├── AssetDefinition_UDSC.h / .cpp
│   │       │   ├── SUDSC_ClimateViews.h / .cpp
│   │       │   ├── SUDSC_ParamPanel.h / .cpp
│   │       │   ├── SUDSC_Workbench.h / .cpp
│   │       │   ├── UDSC_AssetFactories.h / .cpp
│   │       │   ├── UDSC_PreviewSession.h / .cpp
│   │       │   ├── UDSC_ViewportFocus.h / .cpp
│   │       │   └── UDSC_WorkbenchCommon.h / .cpp
│   │       └── Tests/                        # 编辑器导入器与工作台自动化测试
│   │           ├── UDSC_EditorImporterTests.cpp
│   │           └── UDSC_WorkbenchTests.cpp
│   │
│   └── UDSControllerLevel/                   # [模块 3] 演示竞技场与场景测试模块（UncookedOnly）
│       ├── UDSControllerLevel.Build.cs
│       ├── Public/
│       │   ├── UDSControllerLevelModule.h
│       │   ├── Framework/                    # 演示关卡 GameMode / GameState / Character / PC
│       │   │   ├── UDSC_LevelCharacter.h
│       │   │   ├── UDSC_LevelGameMode.h
│       │   │   └── UDSC_LevelPlayerController.h
│       │   ├── Actors/                       # 竞技场构建器与交互基座/测试 Actor
│       │   │   ├── UDSC_LevelArenaBuilder.h
│       │   │   └── UDSC_LevelTestActors.h
│       │   ├── UI/                           # 演示关卡纯 C++ 控件与全屏控制中心
│   │   │   │   ├── UDSC_LevelControlCenterWidget.h
│   │   │   │   └── UDSC_LevelRuntimeWidgets.h
│   │   │   └── Utils/                        # 演示关卡字体与 3D 文本辅助工具
│   │   │       └── UDSC_LevelFontUtils.h
│   │   └── Private/
│   │       ├── UDSControllerLevelModule.cpp
│   │       ├── Framework/
│   │       │   ├── UDSC_LevelCharacter.cpp
│   │       │   ├── UDSC_LevelGameMode.cpp
│   │       │   └── UDSC_LevelPlayerController.cpp
│   │       ├── Actors/
│   │       │   ├── UDSC_LevelArenaBuilder.cpp
│   │       │   └── UDSC_LevelTestActors.cpp
│   │       ├── UI/
│   │       │   ├── UDSC_LevelControlCenterWidget.cpp
│   │       │   └── UDSC_LevelRuntimeWidgets.cpp
│   │       ├── Utils/
│   │       │   └── UDSC_LevelFontUtils.cpp
│   │       └── Tests/
│   │           └── UDSC_LevelTests.cpp
```

---

## 3. 核心架构契约与网络同步铁律

1. **服务端权威与单向状态流（`UUDSC_TimeWeatherComponent`）**：
   - 挂载于 `AGameStateBase`，所有日期推进（`ServerAdvanceToNextDay`）、日历初始化（`ServerInitializeCalendar`）、天气抽样（`UUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity`）、多源暂停令牌（`ServerSetClockPaused` / `ServerClearAllPauseReasons`）与存档捕获/恢复（`CaptureSaveState` / `ApplySaveState`）**仅在 `HasAuthority()` 下执行**。
   - 权威状态聚合于 `UPROPERTY(ReplicatedUsing=OnRep_State) FUDSC_TimeWeatherState State`（含可复制的 `TimeJumpSerial` 跳时序列号），配置资产（`CalendarConfig`、`ClimateProfile`、`VisualProfile`）通过 `ReplicatedUsing=OnRep_ConfigAssets` 同步。
   - 驱动 UDS 时采用**连续平滑推进架构**（`ConfigureSkyContinuousTime` 开启 `AnimateTimeOfDay = true` 并精确同步 `FullDayRealSeconds`/`TimeSpeed`），常规步进允许 12 UDS 单位（≈7.2 游戏分钟）平滑容差纠偏，显式跳时通过递增 `TimeJumpSerial` 强制双端瞬时对齐；**关卡中放置的 UDS 蓝图应关闭自身网络复制**，避免与 `UUDSC_TimeWeatherComponent` 抢夺天空时间。
   - 客户端在首次 `OnRep_State` 时抑制增量事件（`OnHourChanged`/`OnDayAdvanced`/`OnClockStopTimeReached`）以防晚加入者收到虚假历史风暴，并支持延迟绑定 `WeatherActor` 时的挂起天气自动重放。
2. **配置单一事实源与客户端/服务端隔离（`UUDSC_DeveloperSettings` vs `UUDSC_UserSettings`）**：
   - `FUDSC_FeatureConfig`（由 `UUDSC_DeveloperSettings` / `UUDSC_ConfigDataAsset` 托管）作为**服务端权威玩法与 15 项热力学平衡参数的唯一真相源**，默认采用插件中立标签（`UDSC.Sky` / `UDSC.Weather` / `UDSC.KeepEnvironment`）与空 JSON 路径，由宿主工程在 `DefaultGame.ini` 覆盖；支持按 `UWorld` 隔离的运行时覆写（`GetActiveConfigForWorld` / `SetWorldRuntimeConfigOverride`）并在模块卸载时释放强引用，严禁在 `PostInitProperties` 中同步加载覆盖资产。
   - `UUDSC_UserSettings` 使用 `Config=GameUserSettings`（不标 `DefaultConfig`），仅保存客户端本地画质、无障碍与镜头冷热反馈上限，落盘至 `GameUserSettings.ini`（`SaveUserSettings()`），永不污染 `Game.ini`。
3. **睡眠与床铺交互闭环（`AUDSC_BedActor` & `UUDSC_TimeWeatherComponent`）**：
   - `AUDSC_BedActor` 零编译期依赖桥接 `ExampleInteraction`（服务端监听 `OnInteract`、客户端预测路由至控制器 RPC，统一采用 `FStructOnScope` 安全参数帧与 `InteractionPriority` 属性写入），服务端权威追踪每位玩家的睡眠意愿与绑定床位，退场清理时通过 `ExcludedPlayerState` 排除正在登出的玩家，跨天唤醒时仅将绑定了有效床位的玩家传送至安全唤醒点并同步客户端朝向（`ClientSetRotation`）。
4. **零硬依赖反射桥接（`FUDSC_ReflectionCache` & `FUDSC_ProfileBindings`）**：
   - 插件不直接 `#include` 任何 Ultra Dynamic Sky (`UDS`) 或 Ultra Dynamic Weather (`UDW`) 蓝图/C++ 头文件，而是通过 `FUDSC_ReflectionCache`（子类优先解析、`GetAuthoredNameForField` 打包安全、编辑器蓝图重编译失效与模块卸载清理、`FCriticalSection` 线程保护）调用；`UUDSC_WeatherProbabilityEngine` 对外部 JSON 采用零拷贝 `TSharedPtr<const FUDSC_ParsedClimateData>` `FRWLock` 内存缓存（支持 Pak/IoStore 打包路径并在 `ShutdownModule()` 清理）。
   - `FUDSC_ProfileBindings` 将 `UUDSC_SkyWeatherProfile` 的 27 项环境参数及其刷新函数声明式绑定到 UDS/UDW 反射目标，由 `UDSC_BindingAuditTests` 自动守护，供运行时 `UUDSC_ControlSubsystem` 与编辑器 `Workbench/`（`FUDSC_PreviewSession`、`SUDSC_Workbench`）共用。
   - `UUDSC_ControlSubsystem` 在抑制冲突关卡光源前校验目标具备真实天空/光照能力（`HasRealSkyOrLightCapability`），并按组件级隔离仅关闭冲突的光照/大气/雾/云组件而不禁用宿主 Actor 碰撞。
5. **局部天气、室内遮挡与空间热源系统（`UUDSC_WeatherSensorComponent`、`UUDSC_HeatSourceComponent`、`UUDSC_HeatSourceSubsystem`）**：
   - `UUDSC_WeatherSensorComponent` 挂载于玩家 `APawn` / `ACharacter` 或环境对象，支持双端本地挂载非复制 `Actor_Weather_Status` 辅助组件、基于真实流逝时间推进 `ThermalStress` 并按变更阈值触发 `ForceNetUpdate()`、通过两阶段回调（`OnSynchronizeWetness` + `OnSynchronizeEffectiveTemperature`，兼容旧 `OnSynchronizeThermalInputs`）对接外部属性系统避免 GE 双重叠加，并在本地控制 Pawn 相机上按需创建/挂载/清理 `ThermalPostProcessMID` 后处理材质。
   - `UUDSC_HeatSourceComponent` 挂载于篝火、火把、炉灶等场景热源，将复制状态收敛为单一原子结构体 `FUDSC_HeatSourceNetState`，支持淋雨压制、按热源自身世界坐标采样遮蔽与持续淋雨熄灭归零，并在服务端与客户端同步注册至 `UUDSC_HeatSourceSubsystem`。
6. **UI 强绑定规范**：
   - `UUDSC_CalendarForecastWidget` 与 `UUDSC_WeatherSettingsWidget` 全部采用 `UPROPERTY(meta=(BindWidget))`，严禁使用 `BindWidgetOptional`，并通过幂等 `BindWidgetControlEvents()`、`Escape` 键处理与 `OnRequestClose` 委托支持外部控制器托管生命周期。

---

## 4. CoreRedirects 迁移映射

所有从 `/Script/UDSController` 拆分至 `/Script/UDSControllerLevel`（`UncookedOnly` 模块）的反射类型均在以下两处登记（`Config/DefaultEngine.ini` 仅登记宿主 `Cooker -> UDSController` 的迁移重定向，不登记 `UDSControllerLevel`）：

1. `FUDSControllerModule::StartupModule()`（包裹于 `#if WITH_EDITORONLY_DATA`，与 `UDSControllerLevel` 的 `UncookedOnly` 生命周期一致，通过 `FCoreRedirects::AddRedirectList` 注册以兼容 UE 5.9 忽略插件 `Default<Plugin>.ini` `[CoreRedirects]` 的行为）
2. `Plugins/UDSController/Config/DefaultUDSController.ini`

- **Classes (`19`)**：`UDSC_LevelArenaBuilder`, `UDSC_LevelWeatherStatusComponent`, `UDSC_LevelCharacter`, `UDSC_LevelControlCenterWidget`, `UDSC_LevelGameState`, `UDSC_LevelGameMode`, `UDSC_LevelPlayerController`, `UDSC_LevelHUDWidget`, `UDSC_LevelCalendarForecastWidget`, `UDSC_LevelWeatherSettingsWidget`, `UDSC_LevelInteractPedestal`, `UDSC_LevelTeleportPillar`, `UDSC_LevelSignboard`, `UDSC_LevelCalendarForecastActor`, `UDSC_LevelClockEventTower`, `UDSC_LevelShelterPavilion`, `UDSC_LevelCropPlotActor`, `UDSC_LevelThermalPadActor`, `UDSC_LevelMockEnvironmentActor`
- **Enums (`1`)**：`EUDSC_PedestalActionType`
