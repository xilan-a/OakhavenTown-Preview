# HomelandBuilder Showcase 展区建造模式功能修复与体验强化报告

## 1. 概述与任务背景

在演示关卡 `/HomelandBuilder/Maps/L_HB_Showcase` 的 **Zone A（自由建造展区）** 中，玩家与 `BP_HB_BuildStation`（基于 `AHB_BuildStationActor`）交互后进入建造模式（Build Session）。此前版本存在三大严重阻塞性问题：
1. **无 UI 显示可建造物品**：建造模式下屏幕无建造面板，或面板中无任何建筑构件条目；需求需要完整包含**地板、墙壁、墙饰、桌子、桌饰、天花板、天花板饰品**等 7 大类常用建筑构件选单及完整的建造/拆除体验；
2. **无法退出建造模式**：按键无响应，缺乏 UI 退出按钮与级联退出的健壮支持，导致玩家卡在建造模式无法返回第三人称漫游；
3. **无法移动视角**：相机无法通过 WASD 平移，无法通过 Q/E 顺逆时针旋转 90°，无法通过鼠标中键/右键拖拽自由旋转，无法通过鼠标滚轮缩放。

---

## 2. 根因剖析与架构分析

### 2.1 建造条目缺失与无 UI 的根因
- **缺少背包支持与无自动降级目录**：Showcase 地图采用轻量级独立游玩框架（`AHB_ShowcaseGameMode` + `AHB_DemoPC`），未挂载复杂的玩家背包系统组件（NormalInventory）。`UHB_BuildModeViewModel` 默认仅通过 `FHB_BridgeRegistry::GetInventoryAdapter()` 从玩家背包拉取物品条目，当背包不存在或为空时，UI 目录直接为 0。
- **缺乏基础建筑构件资产**：插件内原本未提供标准的地板、天花板、墙饰等 `UBuildingAssetDefinition` 资产，也没有配备对应的放置 Actor 类与 Snap 插槽配置。
- **缺少 UI 自动视口装配**：`AHB_DemoPC` 在进入建造模式时没有主动将 `WBP_HB_BuildPanel` 添加到屏幕，也没有将输入模式切换至 `FInputModeGameAndUI` 并开启鼠标指针。

### 2.2 无法退出建造模式的根因
- 退出逻辑原本分散在 UI 的 `CloseSessionButton` 与 IMC 绑定的 Enhanced Input Action。由于 UI 未自动弹出，UI 按钮无法点击；同时 `AHB_DemoPC` 默认没有加载包含 `IA_ExitBuildSession` 的 Input Mapping Context，导致键盘按 ESC 或右键取消无法路由到 `UHB_BuildModeSubsystem::HandleExitBuildSession`。
- 缺少级联退出机制：在有 Ghost 预览或拾起物状态下，一次退出操作直接被丢弃或报错。

### 2.3 视角无法移动的根因
- `UHB_BuildModeSubsystem::TickBuildCamera` 依赖 `CameraPanInput`、`CameraRotateInput`、`CameraZoomInput` 等由 Enhanced Input 触发累加的变量。当玩家控制器尚未绑定或 IMC 内无有效 Mapping 时，输入增量恒为 0，相机处于静止锁定状态。

---

## 3. 技术方案与实现细节

### 3.1 核心 GameplayTag 扩充与标准化
- 文件：`Plugins/HomelandBuilder/Source/HomelandBuilder/Public/Core/HB_Tags.h`、`Private/Core/HB_Tags.cpp`
- 添加了基础构件吸附表面 Tag：
  - `HB_Tags::Surface::Floor` (`HomelandBuilder.Surface.Floor`)
  - `HB_Tags::Surface::Ceiling` (`HomelandBuilder.Surface.Ceiling`)
- 严格遵循 Tag 分类限制与无硬编码约定。

### 3.2 7 大放置物 Actor 类与标准化 Snap 插槽
- 文件：`Plugins/HomelandBuilder/Source/HomelandBuilder/Public/Runtime/HB_PlacedBuildingElements.h`、`Private/Runtime/HB_PlacedBuildingElements.cpp`
- 实现 7 种专有 Actor 类（继承自 `AHB_PlacedActorBase`），全部内置 `UHB_SnapProviderComponent`：
  1. `AHB_PlacedFloor`：地板构件，预置 `Floor_Center` 插槽及 4 边缘插槽（+X, -X, +Y, -Y）；
  2. `AHB_PlacedWall`：墙壁构件，预置 `Slot_Wall_Bottom/Left/Right/Top`、`Wall_Front/Back` 插槽及顶部天花板插槽 `Wall_Top_Ceiling`；
  3. `AHB_PlacedWallDecor`：墙壁饰品构件，预置挂接插槽；
  4. `AHB_PlacedTable`：桌子构件，预置桌面中心、左右插槽（`Table_Top_Center/Left/Right`）及 4 方向座椅插槽（`Table_Seat_Front/Back/Left/Right`）；
  5. `AHB_PlacedTableDecor`：桌饰构件（如绿植、台灯），预置底座吸附插槽；
  6. `AHB_PlacedCeiling`：天花板构件，预置中心吊灯插槽（`Ceiling_Lamp_Center`）及 4 边缘天花板/墙接合插槽；
  7. `AHB_PlacedCeilingDecor`：天花板吊饰构件，预置吸附顶部插槽。
- 所有静态网格引用均使用 `/Engine/BasicShapes/` 或 `/HomelandBuilder/Art/`，保持插件零外部依赖。

### 3.3 7 大建筑构件 DataAsset 创建与落盘
- 路径：`/HomelandBuilder/Definitions/`
  - `DA_HB_Floor.uasset` (地板，Cube 400x400x20，RenderMode=Actor)
  - `DA_HB_Wall.uasset` (墙壁，Cube 400x20x300，RenderMode=Actor)
  - `DA_HB_WallDecor.uasset` (墙饰，SM_HB_Box 60x20x60，RenderMode=Actor)
  - `DA_HB_Table.uasset` (桌子，SM_HB_TableMin 120x80x75，RenderMode=Actor)
  - `DA_HB_TableDecor.uasset` (桌饰，SM_HB_FlowerPot_01 30x30x40，RenderMode=Actor)
  - `DA_HB_Ceiling.uasset` (天花板，Cube 400x400x20，RenderMode=Actor)
  - `DA_HB_CeilingDecor.uasset` (天花板饰品，Cone 40x40x50，RenderMode=Actor)
- 通过 MCP `DataAssetTools` 与 `ObjectTools` 创建并持久化落盘，配置完整的 `FootprintSize`、`SocketTags` 及 `AllowedSocketTags`。

### 3.4 资产注册表查询与 ViewModel 动态目录填充
- 文件：`HB_BuildAssetRegistry.h` & `.cpp`
  - 增加 `GetAllBuildingAssetDefinitions()` 接口，统一拉取已注册的建筑资产列表。
- 文件：`HB_BuildModeViewModel.h` & `.cpp`
  - 增加 `PopulateCatalogFromAssetRegistry()` 方法：当玩家未挂载背包时，自动从注册表拉取所有建筑资产；若注册表为空，自动 fallback 到 7 大建筑构件硬编码软引用；将每个资产条目的初始数量设置为 99（满足 `IsAvailable()` 条件），并触发 `OnCatalogChanged` 委托重建 UI 网格。
- 文件：`HB_BuildPanelWidgetBase.cpp`
  - 在 `BindToLocalPlayerSubsystem` 中，检测到无背包可用时自动触发 `TargetViewModel->PopulateCatalogFromAssetRegistry()`。

### 3.5 Demo 玩家控制器 UI 自动装配与生命周期管理
- 文件：`HB_DemoPC.h` & `HB_DemoPC.cpp`
  - 订阅 `UHB_BuildModeSubsystem::OnBuildSessionStateChanged`（使用 `AddUObject` 与 `RemoveAll` 原生多播委托绑定机制）。
  - **进入建造会话**：
    - 动态创建 `WBP_HB_BuildPanel`（软类路径 `/HomelandBuilder/UI/WBP_HB_BuildPanel`，如不存在则 fallback 至 `UHB_BuildPanelWidgetBase`）；
    - 添加到视口（ZOrder 50）；
    - 设置输入模式为 `FInputModeGameAndUI`（锁定鼠标到视口，非捕获时不隐藏光标）；
    - `bShowMouseCursor = true`。
  - **退出建造会话**：
    - 从视口移除并销毁 Build Panel；
    - 恢复输入模式为 `FInputModeGameOnly`；
    - `bShowMouseCursor = false`。

### 3.6 输入映射运行时兜底、双重输入采样与级联退出
- 文件：`HB_BuildModeSubsystem.h` & `HB_BuildModeSubsystem.cpp`
  - **动态 Mapping 补充**（`EnsureBuildModeMappingContextDefaults` 与 `EnsureSessionMappingContextDefaults`）：
    - 在启动建造会话时，若当前 IMC 未配置键位，动态添加：
      - WASD 平移相机（含 Swizzle YXZ 与 Negate 修饰器）；
      - Q / E 逆时针/顺时针步进旋转 90°；
      - 鼠标中键 / 右键拖拽旋转视角；
      - 鼠标滚轮缩放；
      - ESC 退出建造模式；
      - 鼠标左键确认放置；
      - 鼠标右键取消/退出；
      - R 旋转 Ghost 90°；
      - V 切换变体；
      - Z 撤销；
      - Y 重做；
      - X 拆除模式切换。
  - **实时按键轮询兜底**（`TickBuildCamera`）：
    - 在相机 Tick 中直接检测 `PC->IsInputKeyDown(EKeys::W/A/S/D)` 与中键/右键拖拽增量，确保即使增强输入未激活也能流畅移动和旋转；
    - 轮询检测 `PC->WasInputKeyJustPressed(EKeys::Escape)`，直接调用 `HandleExitBuildSession()`。
  - **级联退出**（`HandleExitBuildSession`）：
    - 若处于编辑拾起状态（`bIsEditingPickup`），优先取消拾起；
    - 若处于 Ghost 预览状态，优先取消 Ghost 预览；
    - 若处于空闲状态，直接调用 `EndBuildSession()` 退出会话。

---

## 4. 自动化测试与验证记录

通过 MCP `AutomationTestToolset` 进行了严格的自动化回归测试，验证结果如下：

| 测试用例分类 | 测试项路径 | 测试结果 | 说明 |
|---|---|---|---|
| **插件外部依赖零污染** | `HomelandBuilder.Showcase.ZeroExternalDependencies` | **Success** | 插件内无任何指向 `/Game/` 的外部硬引用 |
| **Showcase 展区与绑定** | `HomelandBuilder.Showcase.GameModeAndPawnBinding` | **Success** | Showcase GameMode 与 Pawn 正常绑定 |
| **碰撞通道与资产保存** | `HomelandBuilder.Showcase.CollisionChannelsVerification` | **Success** | 建造与吸附碰撞通道正确 |
| **UI 输入提示规范** | `HomelandBuilder.BuildPanel.InputHints.CondensesWASD` | **Success** | WASD 输入提示自动凝聚 |
| **UI 退出键提示合并** | `HomelandBuilder.BuildPanel.InputHints.JoinsCancelKeys` | **Success** | 取消与退出键提示格式正确 |
| **UI 滚轮提示格式** | `HomelandBuilder.BuildPanel.InputHints.UsesFriendlyMouseWheel` | **Success** | 滚轮缩放提示正确 |
| **建造会话生命周期** | `HomelandBuilder.BuildMode.BuildSessionLifecycleNoCrashWithoutPC` | **Success** | 无 PC 边界异常处理安全 |
| **拆除模式动作切换** | `HomelandBuilder.BuildMode.DemolishActionTogglesModeAndStopClearsIt` | **Success** | 拆除切换与停止工作正常 |
| **光标下拾取拆除目标** | `HomelandBuilder.BuildMode.DemolishUnderCursorPicksClosestObjectInXY` | **Success** | 拆除射线与距离检测正确 |
| **拾起编辑退款放置** | `HomelandBuilder.BuildMode.EditPickupAllowsPendingRefundPlacement` | **Success** | 编辑拾起放置与退款正确 |
| **拾起编辑状态默认值** | `HomelandBuilder.BuildMode.EditPickupStateDefaultsAndCancelIsNoOp` | **Success** | 编辑取消无副作用 |
| **结束会话清理历史** | `HomelandBuilder.BuildMode.EndSessionClearsCommandHistory` | **Success** | 退出会话干净清理命令栈 |
| **命令撤销权威同步** | `HomelandBuilder.BuildMode.UndoSendsInverseAndRollsBackWithoutAuthority` | **Success** | 无权威时撤销回滚正确 |
| **目录项视图模型边界** | `HomelandBuilder.UI.AssetCatalogEntryViewModelQuantityClampsAndAvailability` | **Success** | 数量夹紧与可用性判断正确 |
| **吸附系统全量测试** | `HomelandBuilder.Snap.*` (21 项) | **全部 21 项 Success** | 插槽注册、吸附判断、拓扑稳定性全部通过 |

---

## 5. 交付产物清单

1. **C++ 源码修改与新增**：
   - `Plugins/HomelandBuilder/Source/HomelandBuilder/Public/Core/HB_Tags.h`
   - `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Core/HB_Tags.cpp`
   - `Plugins/HomelandBuilder/Source/HomelandBuilder/Public/Runtime/HB_PlacedBuildingElements.h`
   - `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Runtime/HB_PlacedBuildingElements.cpp`
   - `Plugins/HomelandBuilder/Source/HomelandBuilder/Public/Runtime/HB_BuildAssetRegistry.h`
   - `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Runtime/HB_BuildAssetRegistry.cpp`
   - `Plugins/HomelandBuilder/Source/HomelandBuilder/Public/UI/HB_BuildModeViewModel.h`
   - `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/UI/HB_BuildModeViewModel.cpp`
   - `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/UI/HB_BuildPanelWidgetBase.cpp`
   - `Plugins/HomelandBuilder/Source/HomelandBuilder/Public/Showcase/HB_DemoPC.h`
   - `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Showcase/HB_DemoPC.cpp`
   - `Plugins/HomelandBuilder/Source/HomelandBuilder/Public/Subsystems/HB_BuildModeSubsystem.h`
   - `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Subsystems/HB_BuildModeSubsystem.cpp`
2. **数据资产**：
   - `/HomelandBuilder/Definitions/DA_HB_Floor.uasset`
   - `/HomelandBuilder/Definitions/DA_HB_Wall.uasset`
   - `/HomelandBuilder/Definitions/DA_HB_WallDecor.uasset`
   - `/HomelandBuilder/Definitions/DA_HB_Table.uasset`
   - `/HomelandBuilder/Definitions/DA_HB_TableDecor.uasset`
   - `/HomelandBuilder/Definitions/DA_HB_Ceiling.uasset`
   - `/HomelandBuilder/Definitions/DA_HB_CeilingDecor.uasset`
3. **技术文档**：
   - `Plugins/HomelandBuilder/Docs/HB_Showcase_BuildMode_Fix_Report.md`
   - `<UserHome>/Desktop/UE_documentation/info_863df1e7-30ac-490f-9d99-20c102b63ed1/HB_Showcase_BuildMode_Fix_Report.md`
