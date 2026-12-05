# MultiNetArch (`MNA`) — 工业级多人联机底座架构文档

`MultiNetArch`（前缀 `MNA`）是面向 Unreal Engine 5.9 的高内聚、零循环依赖多人联机基础设施插件，统一承载**双核全局配置中枢 (`Settings`)、持久身份鉴权与服务端签发重连令牌 (`Identity`)、商业级会话与加盐 BLAKE3 密码房管理 (`Session`)、权威大厅/房主 RBAC 权限/观战部署/3D 战术标点/强制暂停投票 (`Lobby`)、断线宽限期角色保留与状态快照 (`ReconnectGracePeriod`)、环形高频聊天总线与商业级内容审核 (`Chat` & `Moderation`)、双轨安全存档持久化 (`SaveGame`)、世界隔离弱网诊断 (`Diagnostics`) 以及零资产回退 UI 表现层 (`UI`)**。

---

## 1. 模块拓扑与外部依赖

- **核心模块**：`MultiNetArch` (`Runtime`, `LoadingPhase: Default`)
  - **公共依赖 (`PublicDependencyModuleNames`)**：
    - `Core`, `CoreUObject`, `Engine`, `NetCore`, `DeveloperSettings`, `GameplayTags`, `InputCore`, `EnhancedInput`, `UMG`, `OnlineSubsystem`, `OnlineSubsystemUtils`
  - **私有依赖 (`PrivateDependencyModuleNames`)**：
    - `Slate`, `SlateCore`, `CoreOnline`, `OnlineBase`, `Json`, `JsonUtilities`, `Projects`（编辑器构建下按 `Target.bBuildEditor` 追加 `UnrealEd` 用于 `EndPIE` 清理）
  - **内置词库打包策略**：`Resources/Lexicons/MNA_SensitiveLexicon_CN_EN.txt` 采用 `StagedFileType.UFS` 随 Pak 封装，防止明文篡改。
- **演示测试模块**：`MultiNetArchLevel` (`Runtime`, `LoadingPhase: Default`, `TargetConfigurationDenyList: ["Shipping"]`)
  - 仅用于开发与联机验收集成演示，正式 `Shipping` 构建中自动剔除。
- **零反向依赖原则**：`MultiNetArch` 不依赖主工程 `Cooker` 或任何业务插件（如 `NormalInventory`、`HomelandBuilder`、`CoreCombat`）。外部系统一律通过 `Ports/` 接口、`Settings/` 配置、`Subsystems/` 服务、`Components/` 挂载组件、`SaveGame/` 容器与动态多播委托接入。

---

## 2. 闭集目录结构 (Closed-Set Directory Whitelist)

插件严格遵循 **UE 5.9 插件大一统闭集目录规范**，标准一级子目录白名单如下（遵循**按需创建原则**——仅当插件内存在对应职责的代码文件时创建对应目录，严禁创建空文件夹）：

| 闭集目录 | 职责范畴 | 本插件状态 |
|---|---|---|
| `Ports/` | 纯抽象 `UInterface` 跨插件契约层 | 已启用 (`MNA_PlayerIdentityInterface.h`) |
| `Types/` | 纯枚举、结构体、`FFastArraySerializer` 与原生 `GameplayTags` | 已启用 (`MNA_Tags`, `MNA_IdentityTypes`, `MNA_SessionTypes`, `MNA_ChatTypes`) |
| `Settings/` | 全局配置与功能开关中枢 (`UDeveloperSettings` + `UPrimaryDataAsset`) | 已启用 (`MNA_ConfigDataAsset`, `MNA_DeveloperSettings`, `MNA_Settings`) |
| `SaveGame/` | `USaveGame` 派生类、会话名单快照与本地偏好持久化序列化层 | 已启用 (`MNA_SaveGame`) |
| `Subsystems/` | 引擎托管生命周期管理中心 (`UGameInstanceSubsystem` / `UWorldSubsystem`) | 已启用 (`MNA_IdentitySubsystem`, `MNA_SessionSubsystem`, `MNA_SaveGameSubsystem`, `MNA_NetDiagnosticsWorldSubsystem`) |
| `Components/` | Actor 挂载能力与网络复制组件 | 已启用 (`MNA_PlayerIdentityComponent`, `MNA_LobbyPlayerComponent`, `MNA_LobbyStateComponent`, `MNA_ChatStateComponent`, `MNA_ChatControllerComponent`) |
| `Actors/` | 场景与框架级 `AActor` / `AGameModeBase` | 已启用 (`MNA_MenuGameMode`, `MNA_WorldPingActor`) |
| `Solvers/` | 纯无状态静态算法与函数库 (`UBlueprintFunctionLibrary`) | 已启用 (`MNA_IdentityLibrary`, `MNA_NetDiagnosticsLibrary`) |
| `Moderation/` | 商业级内容审核、Aho-Corasick 敏感词引擎、字符白名单与防外链 | 已启用 (`MNA_ChatModerationLibrary`) |
| `UI/` | Slate 回退与 UMG 视图控件 (`UUserWidget`) | 已启用（11 组控件：ChatEntry/Chat/LobbyHUD/Scoreboard/ServerBrowser/MandatoryVote/HostAdmin/WorldPingOverlay/PingRadialWheel/SpectatorHUD/NetHealth） |
| `Data/` | 静态数据表/普通数据资产（不含全局 Settings） | 按需省略（全局配置已统一收敛至 `Settings/`） |
| `AI/` | 人工智能控制器、行为树/StateTree 节点与 EQS | 按需省略（纯网络底座无 AI 职责） |
| `Camera/` | 相机表现、镜头修饰与震动计算器 | 按需省略（纯网络底座无专用 Camera 类） |
| `Tests/` (`Private` 专属) | 自动化测试套件 (`WITH_DEV_AUTOMATION_TESTS`) | 已启用 (`MNA_MultiNetArchTests.cpp`, `MNA_ChatModerationTests.cpp`, `MNA_AdvancedFeaturesTests.cpp`) |

### 2.1 物理目录树

```text
Plugins/MultiNetArch/
├── MultiNetArch.uplugin                                  # 插件清单 (MultiNetArch + MultiNetArchLevel [Deny Shipping])
├── Config/
│   ├── DefaultEngine.ini                                 # [CoreRedirects] 历史类名重定向
│   ├── DefaultGame.ini                                   # [/Script/MultiNetArch.MNA_DeveloperSettings] 默认配置域
│   └── DefaultMultiNetArch.ini                           # 历史兼容占位说明
├── Resources/
│   └── Lexicons/
│       └── MNA_SensitiveLexicon_CN_EN.txt                # 内置 26,000+ 精校中英敏感词库 (StagedFileType.UFS)
├── Source/
│   ├── MultiNetArch/
│   │   ├── MultiNetArch.Build.cs
│   │   ├── Public/
│   │   │   ├── MultiNetArch.h                            # 模块入口与 LogMNA 声明
│   │   │   ├── Ports/                                    # [契约层] 纯抽象 UInterface
│   │   │   │   └── MNA_PlayerIdentityInterface.h         # IMNA_PlayerIdentityInterface (身份与断线快照扩展钩子)
│   │   │   ├── Types/                                    # [定义层] 枚举、结构体、网络序列化数组与原生 Tags
│   │   │   │   ├── MNA_Tags.h                            # MNA_Tags 原生 GameplayTags
│   │   │   │   ├── MNA_IdentityTypes.h                   # FMNA_PlayerIdentityData
│   │   │   │   ├── MNA_SessionTypes.h                    # 大厅阶段、权限角色、黑名单、3D标点样式、投票、重连快照、弱网指标
│   │   │   │   └── MNA_ChatTypes.h                       # FMNA_ChatMessageItem / FMNA_ChatMessageArray (FFastArraySerializer)
│   │   │   ├── Settings/                                 # [配置中枢层] UDeveloperSettings + UPrimaryDataAsset 双核配置
│   │   │   │   ├── MNA_ConfigDataAsset.h                 # FMNA_FeatureConfig (7大域72项配置 + 4套预设) & UMNA_ConfigDataAsset
│   │   │   │   ├── MNA_DeveloperSettings.h               # UMNA_DeveloperSettings (Project Settings -> Plugins -> MultiNetArch)
│   │   │   │   └── MNA_Settings.h                        # 历史兼容转发头 (using UMNA_Settings = UMNA_DeveloperSettings)
│   │   │   ├── SaveGame/                                 # [存档持久化层] USaveGame 容器与本地档案序列化
│   │   │   │   └── MNA_SaveGame.h                        # FMNA_SessionSaveData / UMNA_SaveGame / UMNA_ClientProfileSaveGame
│   │   │   ├── Subsystems/                               # [服务层] 引擎托管生命周期管理中心
│   │   │   │   ├── MNA_IdentitySubsystem.h               # UMNA_IdentitySubsystem (多开隔离 + 每实例服务端重连令牌缓存)
│   │   │   │   ├── MNA_SessionSubsystem.h                # UMNA_SessionSubsystem (World感知OSS、加盐BLAKE3密码校验、CSPRNG令牌签发与核验)
│   │   │   │   ├── MNA_SaveGameSubsystem.h               # UMNA_SaveGameSubsystem (白名单槽位、PIE隔离、异步串行写盘、.bak容错)
│   │   │   │   └── MNA_NetDiagnosticsWorldSubsystem.h    # UMNA_NetDiagnosticsWorldSubsystem (按世界隔离弱网模拟态并在Deinitialize复位NetDriver)
│   │   │   ├── Components/                               # [能力层] Actor 挂载组件
│   │   │   │   ├── MNA_PlayerIdentityComponent.h         # UMNA_PlayerIdentityComponent (挂载于 APlayerState，一次性锁定 StablePlayerId 与昵称)
│   │   │   │   ├── MNA_LobbyPlayerComponent.h            # UMNA_LobbyPlayerComponent (挂载于 APlayerState，准备/房主/AFK/观战/角色权限)
│   │   │   │   ├── MNA_LobbyStateComponent.h             # UMNA_LobbyStateComponent (挂载于 AGameStateBase，大厅/RBAC/3D标点/投票/观战/宽限期)
│   │   │   │   ├── MNA_ChatStateComponent.h              # UMNA_ChatStateComponent (挂载于 AGameStateBase，FFastArray 聊天广播与本地屏蔽)
│   │   │   │   └── MNA_ChatControllerComponent.h         # UMNA_ChatControllerComponent (挂载于 APlayerController，RPC/限流/指令路由/核心HUD管理)
│   │   │   ├── Actors/                                   # [实体层] 场景/框架 Actor
│   │   │   │   ├── MNA_MenuGameMode.h                    # AMNA_MenuGameMode (纯菜单关卡轻量级 GameMode，含可复制回退相机与生命周期桥接)
│   │   │   │   └── MNA_WorldPingActor.h                  # AMNA_WorldPingActor (3D 战术世界标点信标与距离名牌)
│   │   │   ├── Solvers/                                  # [算法层] 纯无状态静态函数库
│   │   │   │   ├── MNA_IdentityLibrary.h                 # UMNA_IdentityLibrary (多源身份解析、UTF-16安全截断、槽位白名单、GUID强校验)
│   │   │   │   └── MNA_NetDiagnosticsLibrary.h           # UMNA_NetDiagnosticsLibrary (弱网健康分级、UNetConnection采样与预设解析)
│   │   │   ├── Moderation/                               # [审核层] 商业级内容安全与防刷屏
│   │   │   │   └── MNA_ChatModerationLibrary.h           # UMNA_ChatModerationLibrary (Aho-Corasick 自动机、白名单、URL拦截与反刷屏)
│   │   │   └── UI/                                       # [表现层] 11 组零资产 Slate 回退与 UMG 视图组件
│   │   │       ├── MNA_ChatMessageEntryWidget.h          # 聊天单条消息控件 (强制 BindWidget + 纯 C++ 默认实现)
│   │   │       ├── MNA_ChatWidget.h                      # 多频道聊天面板 (事件驱动唤醒与平滑淡出)
│   │   │       ├── MNA_LobbyHUDWidget.h                  # 联机准备大厅 HUD
│   │   │       ├── MNA_ScoreboardWidget.h                # 按住 Tab 实时多人计分板
│   │   │       ├── MNA_ServerBrowserWidget.h             # 会话浏览器、过滤与密码房加入面板
│   │   │       ├── MNA_MandatoryVoteWidget.h             # 强制暂停阻塞投票模态弹窗
│   │   │       ├── MNA_HostAdminWidget.h                 # 房主/协管员实时权限、黑名单与房间设置管理面板
│   │   │       ├── MNA_WorldPingOverlayWidget.h          # 屏幕边缘 2D 离屏标点方向指示器
│   │   │       ├── MNA_PingRadialWheelWidget.h           # 5 扇区战术标点轮盘
│   │   │       ├── MNA_SpectatorHUDWidget.h              # 观战切换与晚加入待部署提示横幅
│   │   │       └── MNA_NetHealthWidget.h                 # 右上角自适应弱网信号与延迟告警角标
│   │   └── Private/
│   │       ├── MultiNetArch.cpp
│   │       ├── Types/ | Settings/ | SaveGame/ | Subsystems/ | Components/ | Actors/ | Solvers/ | Moderation/ | UI/
│   │       └── Tests/
│   │           ├── MNA_MultiNetArchTests.cpp             # 核心身份、会话、聊天、计分板、存档、投票、宽限期与房主权限测试
│   │           ├── MNA_ChatModerationTests.cpp           # 商业级敏感词、字符白名单、URL 与反刷屏测试
│   │           └── MNA_AdvancedFeaturesTests.cpp         # 3D标点、轮盘、观战部署与弱网诊断测试
│   └── MultiNetArchLevel/                                # [非 Shipping 演示验证模块] 10 站交互测试大厅与控制中心
│       ├── MultiNetArchLevel.Build.cs
│       └── Public/ & Private/ (Framework / Actors / UI / Tests/MNA_LevelTests.cpp)
```

---

## 3. 核心架构与数据流图

### 3.1 分层依赖流向

```mermaid
flowchart TD
    UI["UI/ (11 Core Widgets)"]
    Comp["Components/ (LobbyState, LobbyPlayer, ChatState, ChatController, PlayerIdentity)"]
    Sub["Subsystems/ (Session, Identity, SaveGame, NetDiagnosticsWorld)"]
    Actors["Actors/ (MNA_MenuGameMode, MNA_WorldPingActor)"]
    Mod["Moderation/ (MNA_ChatModerationLibrary)"]
    Solvers["Solvers/ (MNA_IdentityLibrary, MNA_NetDiagnosticsLibrary)"]
    Save["SaveGame/ (MNA_SaveGame, MNA_ClientProfileSaveGame)"]
    Settings["Settings/ (MNA_DeveloperSettings, MNA_ConfigDataAsset, FMNA_FeatureConfig)"]
    Types["Types/ (MNA_Tags, MNA_IdentityTypes, MNA_SessionTypes, MNA_ChatTypes)"]
    Ports["Ports/ (IMNA_PlayerIdentityInterface)"]

    UI --> Comp
    UI --> Sub
    UI --> Solvers
    UI --> Settings
    Actors --> Comp
    Actors --> Solvers
    Comp --> Sub
    Comp --> Mod
    Comp --> Solvers
    Comp --> Save
    Comp --> Settings
    Sub --> Solvers
    Sub --> Save
    Sub --> Settings
    Mod --> Settings
    Save --> Solvers
    Save --> Settings
    Solvers --> Sub
    Solvers --> Mod
    Solvers --> Settings
    Solvers --> Types
    Solvers --> Ports
    Settings --> Types
```

### 3.2 双核全局配置与功能开关中枢 (`Settings/`)

- **`UMNA_DeveloperSettings`**：严格注册至 `Project Settings -> Plugins -> MultiNetArch` (`ContainerName="Project"`, `CategoryName="Plugins"`, `SectionName="MultiNetArch"`, `Config=Game` 对应 `Config/DefaultGame.ini`)；编辑器下自动监听 `FEditorDelegates::EndPIE` 清理运行时覆写，并对缺失覆盖资产做已尝试路径缓存防重复 `LoadSynchronous()`。
- **`UMNA_ConfigDataAsset` (`UPrimaryDataAsset`)**：持有 `FMNA_FeatureConfig Config`，内置 4 套工厂预设（`MakeDefaultPreset` / `MakeMinimalPreset` / `MakeCompetitivePreset` / `MakeCoopCasualPreset`），支持运行时通过 `UMNA_DeveloperSettings::SetRuntimeConfigOverride` / `SetRuntimeFeatureConfigOverride` 动态切换，且仅在词库相关字段变化时触发敏感词自动机重载。
- **7 大功能域 72 项配置全链路真实接线 (`UMNA_DeveloperSettings::GetActiveConfig()`)**：
  1. `01_Identity`（6 项）：`bEnablePersistentIdentity`、`bEnablePIEInstanceIdentityIsolation`、`bEnableReconnectTokenVerification`、`bEnableNicknameSanitization`、`MaxNicknameLength`、`DefaultNicknamePrefix`。
  2. `02_SessionAndLobby`（15 项）：`DefaultLobbyMapPath`、`DefaultGameMapPath`、`PlayGameModeClassPath`、`DefaultLobbyMaxPlayers`、`DefaultLobbyModeTag`、`bEnableMatchRosterLock`、`bEnableSessionBanEnforcement`、`bEnableLobbyReadyCheckGate`、`bHostImplicitlyReady`、`LobbyReadyCountdownSeconds`、`LobbyCountdownDurationScale`、`bAutoStartCountdownWhenAllReady`、`bEnableAFKStatusToggle`、`bEnableSpectatorSystem`、`bHoldLateJoinersInSpectator`。
  3. `03_ReconnectGrace`（5 项）：`bEnableReconnectGracePeriod`、`ReconnectGracePeriodSeconds`、`ReconnectGraceDurationScale`、`MaxConcurrentDisconnectedPawns`、`bEnableReconnectGameplaySnapshot`、`bAutoSerializePlayerStateOnReconnect`（注：含快照自动序列化双开关共 6 项）。
  4. `04_WorldPingAndVote`（16 项）：`bEnableWorldPingSystem`、`bAutoSpawnWorldPingActors`、`bEnableWorldPingOffScreenIndicator`、`bEnableWorldPingRadialWheel`、`WorldPingEdgeMarginPx`、`WorldPingRadialDeadzonePx`、`WorldPingTypeStyles`、`DefaultWorldPingDurationSeconds`、`WorldPingDurationScale`、`WorldPingMaxTraceDistance`、`MaxActiveWorldPings`、`bEnableCollectiveVoteSystem`、`bEnableVoteKick`、`DefaultVoteDurationSeconds`、`VoteDurationScale`、`bEnableMandatoryBlockingVote`、`bPauseWorldDuringMandatoryVote`（共 17 项）。
  5. `05_ChatAndModeration`（25 项）：`bEnableChatSystem`、`bEnableSlashCommands`、`bEnableWhisperCommand`、`bEnableRollCommand`、`MaxChatHistoryCapacity`、`MaxChatMessageLength`、`MaxChatMessageLines`、`DefaultChatChannelTag`、`bEnableCharsetWhitelist`、`bBlockChatUrls`、`bEnableChatRateLimiting`、`ChatRateLimitBurstCapacity`、`ChatRateLimitRefillRatePerSecond`、`bEnableProfanityFilter`、`bEnableBuiltInSensitiveLexicon`、`bRejectMessagesWithSensitiveWords`、`BlockedProfanityWords`、`AllowlistedWords`、`ExternalSensitiveLexiconPath`（默认置空）、`ProfanityMaskString`、`bApplyModerationToNicknames`、`bEnableSpamDuplicateDetection`、`DuplicateMessageWindowSeconds`、`MaxIdenticalMessagesInWindow`、`FloodMessageCount`、`FloodWindowSeconds`、`MaxRepeatedCharRun`、`bEnableSpamAutoMute`、`SpamStrikesBeforeAutoMute`、`SpamAutoMuteBaseSeconds`。
  6. `06_PersistenceAndUI`（15 项）：`bEnableClientProfilePersistence`、`bEnableSessionSavePersistence`、`bEnableLobbyHUD`、`bEnableScoreboardUI`、`ScoreboardPingRefreshIntervalSeconds`、`ScoreboardGoodPingThresholdMs`、`ScoreboardFairPingThresholdMs`、`ChatWidgetFadeDelayScale`、`bEnableNetHealthIndicator`、`bAlwaysShowNetHealthIndicator`、`NetWarningPingMs`、`NetCriticalPingMs`、`NetWarningJitterMs`、`NetWarningPacketLossPercent`、`NetCriticalPacketLossPercent`。
  7. `07_HostAuthority`（5 项）：`bEnableHostAuthority`、`bAllowModeratorRole`、`bRestrictSettingsChangesToHost`、`bPersistHostBans`、`DefaultHostMuteSeconds`。

### 3.3 会话认证与断线宽限期重连 (`ReconnectGracePeriod`) 时序

- **密码房防 Pass-the-Hash**：会话元数据仅广播布尔标记 `MNA_HAS_PWD`（严禁广播任何密码哈希）；服务端为每会话生成 256-bit CSPRNG 随机盐并用 `FBlake3` 存储摘要，客户端以 URL 编码提交 `?MNAPwd=...`，服务端解码后执行常量时间摘要比对。
- **重连令牌防伪造**：服务端通过 `UMNA_SessionSubsystem::IssueReconnectToken_Authority(StableId)` 签发 256-bit CSPRNG 令牌并仅存储加盐摘要；客户端按 `GameInstance` 隔离缓存（`UMNA_IdentitySubsystem::CacheServerReconnectToken`），重连时按 UE `ParseOption` 语法拼接 `?StableId=...?MNAToken=...`（使用 `?` 分隔，绝不使用 `&`），`EvaluatePreLogin` 仅采信 `VerifyReconnectToken_Authority` 常量时间核验结果；且 `UMNA_PlayerIdentityComponent` 对平台 `UniqueNetId` 与已验证 `StablePlayerId` 实施一次性永久锁定。

当客户端意外断线时，默认 UE 流程会在 `UWorld::DestroyActor(PlayerController)` -> `APlayerController::Destroyed()` -> `PawnLeavingGame()` 中直接销毁该玩家的 `APawn`（且早于 `AGameModeBase::Logout` 的部分回调或自定义钩子）。`UMNA_LobbyStateComponent` 同时通过 `World->AddOnActorDestroyedHandler`（在 `ThisActor->Destroyed()` 执行前拦截远端 `PlayerController` 销毁）与 `HandleGameModePreLogout_Authority` 双重防线提前执行 `UnPossess()`，实现原角色在世界中的无损冻结保留与重连原地接管：

```mermaid
sequenceDiagram
    participant Client as 客户端 (Client)
    participant GM as AGameModeBase (Server)
    participant LobbyState as UMNA_LobbyStateComponent (GameState)
    participant Pawn as 玩家原角色 (APawn)
    participant Scoreboard as UMNA_ScoreboardWidget (All Clients)

    Note over Client,Pawn: 玩家正常联机游玩中 (Possessed)
    Client-xGM: 意外断线 (Logout 触发)
    GM->>LobbyState: PreserveDisconnectedPlayerPawn_Authority(ExitingController)
    LobbyState->>Pawn: StopMovementImmediately() + ExitingController->UnPossess()
    LobbyState->>LobbyState: 记录 FMNA_DisconnectedPawnRecord (Transform, ControlRot, RemainingGraceSeconds=60s)
    LobbyState-->>Scoreboard: 复制 ActiveDisconnectedRecords -> 显示 [Offline] [断线保留 60s]

    alt 宽限期内客户端重连成功 (PostLogin / ServerRegisterClientIdentity)
        Client->>GM: 重新连接通过 PreLogin 白名单 (?StableId=...?MNAToken=...)
        GM->>LobbyState: TryRestoreDisconnectedPlayerPawn_Authority(ReconnectingPC)
        LobbyState->>LobbyState: 销毁登录时临时生成的默认冗余 Pawn (若有)
        LobbyState->>Pawn: ReconnectingPC->Possess(PreservedPawn) + 恢复视角旋转与状态快照
        LobbyState-->>Scoreboard: 移除断线保留记录，广播 OnDisconnectedGraceRestored
    else 宽限期超时 (RemainingGraceSeconds <= 0) 或被房主封禁 (Ban)
        LobbyState->>Pawn: PreservedPawn->Destroy()
        LobbyState-->>Scoreboard: 移除断线保留记录，广播 OnDisconnectedGraceExpired
    end
```

---

## 4. 外部系统桥接指南 (External Bridging Guide)

### 4.1 挂载核心组件
- **`AGameStateBase` 派生类构造函数**：
  ```cpp
  LobbyState = CreateDefaultSubobject<UMNA_LobbyStateComponent>(TEXT("LobbyState"));
  ChatState = CreateDefaultSubobject<UMNA_ChatStateComponent>(TEXT("ChatState"));
  ```
- **`APlayerState` 派生类构造函数及无缝切换复制**：
  ```cpp
  PlayerIdentityComponent = CreateDefaultSubobject<UMNA_PlayerIdentityComponent>(TEXT("PlayerIdentityComponent"));
  LobbyPlayerComponent = CreateDefaultSubobject<UMNA_LobbyPlayerComponent>(TEXT("LobbyPlayerComponent"));
  // 在 CopyProperties(APlayerState* TargetPS) 中调用：
  TargetPS->PlayerIdentityComponent->CopyPropertiesFrom_Authority(PlayerIdentityComponent);
  TargetPS->LobbyPlayerComponent->CopyPropertiesFrom_Authority(LobbyPlayerComponent);
  ```
- **`APlayerController` 派生类构造函数**：
  ```cpp
  ChatControllerComponent = CreateDefaultSubobject<UMNA_ChatControllerComponent>(TEXT("ChatControllerComponent"));
  ```
- **存档桥接 (`SaveGame/MNA_SaveGame.h`)**：
  ```cpp
  #include "SaveGame/MNA_SaveGame.h"
  ```
