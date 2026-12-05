# HomelandBuilder Showcase 演示关卡实机 4 大痛点专项修复报告

## 1. 概述与任务背景

在实机体验演示关卡 `/HomelandBuilder/Maps/L_HB_Showcase` 时，用户反馈了以下 4 项严重影响体验的缺陷：
1. **墙面挂饰不能放在墙面上**：瞄准墙面时 Ghost 预览与吸附规则被拒，无法落地；
2. **无论在何处按下 F 都会打开 Zone A 建造模式**：交互范围与目标检测失效，全地图任意地点按 F 误触发建造；
3. **桌子装饰放上去后，只占了位置但没有显示**：放置成功后占用插槽，但桌面看不到任何模型；
4. **Zone B（农耕展区）与 Zone C（模板建造展区）无法进行任何交互**：展区如同虚设，无法体验播种、浇水、推进天数及模板订单流程。

本报告对上述 4 项问题进行了由浅入深的根本原因分析，并在资产层与 C++ 源码层完成了精准修复。

---

## 2. 根因深度剖析与修复方案

### 问题 1：墙面挂饰不能放在墙面上

#### 根因剖析
1. **资产配置错误**：`/HomelandBuilder/Definitions/DA_HB_WallDecor` 的 `PlacementRules[0].AttachDirection` 之前为非法值 `(INVALID)` / `EHB_MAX`，导致点积匹配恒为 0，所有墙体 Socket 均被拒；
2. **贴地射线篡改 Z 坐标**：在 `UHB_BuildModeSubsystem::UpdatePreviewFromCursor` 中，代码在执行网格吸附时，无脑向下执行了 300cm 的地面校准射线，将瞄准在墙壁 Z=150 处的命中点强行篡改为了地面高度 Z=20。由于墙面 Socket 在 Z=170，高差达 150cm，直接超出了 `SearchDistance=150` 的判定阈值；
3. **缺少朝向同步**：`UpdatePreviewFromCursor` 命中 Socket 后只更新了 Location，未将 `PreviewRotation` 设为 `SocketWorld.Rotator()`，导致挂饰无法对齐墙面法线；
4. **地皮边界误拦截（Coarse Stage）**：墙壁如果贴近地皮边缘建造，挂饰厚度会轻微探出地皮多边形数厘米，被 `ValidateCoarsePlacement` 的 4 个矩形角点严格校验判定为 `OutOfBounds` 粗暴拦截。

#### 修复落地
- **资产修正**：通过 Monolith 将 `DA_HB_WallDecor` 的 `AttachDirection` 修正为 `AnyHorizontal` 并成功保存；
- **C++ 吸附链路优化 (`HB_BuildModeSubsystem.cpp`)**：
  - 判断当前资产是否带有 `UHB_Rule_RequireSnap` 附着规则；
  - 附着型构件跳过地面贴地射线强行压低 Z 轴的逻辑，直接使用准星在支撑面上的真实击中点进行 Socket 探测；
  - 成功命中 Socket 后，将 `PreviewRotation` 与 `RequestedTransform.Rotation` 同步设为 `SocketWorld.Rotator()`；
- **边界判定容差 (`HB_PlacementValidation.cpp`)**：
  - 附着型构件（带有 `RequireSnap` 规则）已由基座物理承载，放宽为仅判定其挂载中心点位于地皮内即可，避免边缘微小外凸被无辜拒绝。

---

### 问题 2：无论在何处按下 F 都会打开 Zone A 建造模式

#### 根因剖析
1. **蓝图硬编码输入残留**：此前在 `/HomelandBuilder/Game/BP_HB_DemoCharacter` 的 EventGraph 中，存在孤立的 `K2Node_InputKey_0` (F 键) 节点直接连接 `StartBuildSession`，玩家在关卡任意位置按下 F 都会强行打开 Zone A 建造；
2. **C++ 射线检测短路截断**：`AHB_DemoCharacter::PerformInteractionTrace` 在进行 `LineTraceSingleByChannel` 时，只要击中任何有碰撞的普通物体（如地面、底座），就会立即返回 `true`。调用方进入 `ResolveInteractableTarget` 发现不可交互直接返回空，导致后续的 Sweep 和 Overlap 完全被阻断。

#### 修复落地
- **蓝图节点清理**：使用 Monolith 从 `BP_HB_DemoCharacter` 中彻底清除了硬编码的 F 键输入及 `StartBuildSession` 调用链，编译并保存；
- **C++ 交互管线重构 (`HB_DemoCharacter.cpp`)**：
  - `PerformInteractionTrace` 重构为专属寻找 `IHB_InteractableTarget`：
    - 阶段 1：视线多重 LineTrace（`LineTraceMultiByChannel`），遍历命中物，只有当命中对象真正实现了 `IHB_InteractableTarget` 时才返回 true；
    - 阶段 2：前向球形 Sweep 探测（方便低头看矮桌/农田）；
    - 阶段 3：近身 Overlap 范围探测；
  - 杜绝了空地或看地面时的误触发，只有在真正准星瞄准或靠近建造台/土壤/模板地皮时，才会触发对应交互。

---

### 问题 3：桌子装饰放上去后，只占了位置但没有显示

#### 根因剖析
1. **插槽物理高度严重悬空**：`AHB_PlacedTable` 中定义的桌面插槽 `TableCenter.LocalOffset` 为 `FVector(0.0f, 0.0f, 75.0f)`。然而桌面网格 `SM_HB_TableMin` 顶面的真实物理高度仅为 `Z = 48.4cm`。插槽高出桌面达 26.6cm，导致花盆生成在半空中；
2. **微小构件尺寸与缩放保护缺失**：`SM_HB_FlowerPot_01` 自身高度仅为 17.7cm，若 `Item.Scale3D` 接近 0 或未正确初始化，生成的 Actor 尺寸会接近 0；且生成时未显式强制启用 MeshComponent 的可见性。

#### 修复落地
- **物理高度对齐 (`HB_PlacedBuildingElements.cpp`)**：
  - 将 `AHB_PlacedTable` 的 `Table_Top_Center`、`Table_Top_Left`、`Table_Top_Right` 插槽高度由 `75.0f` 精准修正为贴紧桌面的 **`49.0f`**；
- **渲染生成与缩放兜底 (`HB_ActorLayoutRendererComponent.cpp`)**：
  - `MakeActorTransform` 增加安全缩放保护：当 `Scale3D.IsNearlyZero()` 时自动兜底为 `FVector::OneVector`；
  - `SpawnActorForItem` 中显式调用 `SetActorHiddenInGame(false)` 与 `RootMesh->SetVisibility(true)`，并追加详细的生成日志打点。

---

### 问题 4：Zone B 与 Zone C 展厅无法进行任何交互

#### 根因剖析
1. **Zone C 模板展区**：
   - `AHBT_TemplateParcelActor` 的 `ExecuteInteraction` 仅广播了委托，而蓝图子类中没有任何逻辑弹出 UI；
   - `ParcelBoxComponent` 默认未开启空气墙时碰撞为 `NoCollision`，导致视线射线直接穿透地皮打在地面上，无法被光标检测；
2. **Zone B 农耕展区**：
   - 关卡中手动放置的胡萝卜作物（`Crop_Carrot_Mature` 等）缺少 `PlacedObjectId`，在 `AHBF_PlantActor::CanInteractWithTarget` 中直接返回 false；
   - 土壤 `BP_HBF_TestSoilActor` 没有实现 `IHB_InteractableTarget`；
   - 关卡缺少可直接按 F 推进游戏天数的交互装置，玩家无法直观推进生长周期。

#### 修复落地
- **Zone C 原生面板弹出与碰撞开启 (`HBT_TemplateParcelActor.cpp`)**：
  - `ParcelBoxComponent` 开启 `QueryOnly`，设置 `ECC_Visibility` 通道响应为 `Block`，保证光标瞄准地皮时能稳定高亮并显示交互提示；
  - `ExecuteInteraction` 在本地玩家交互时原生动态加载并创建 `/HomelandBuilder/UI/WBP_HBT_TemplatePanel`，调用 `InitializePanel(PC, this)` 并 `AddToViewport(100)`，切换输入模式并显示鼠标；
- **Zone B 作文收获兜底与农耕闭环 (`HBF_PlantActor.cpp`, `HBF_SoilActor`, `HBF_AdvanceDayConsole`)**：
  - 在 `AHBF_PlantActor` 中增加关卡静态陈列作物的收获兜底：成熟作物走近按 F 直接收获，屏幕提示收获成果；生长期作物按 F 观察生长状态；
  - 新增 `AHBF_SoilActor`（实现 `IHB_InteractableTarget`）：未种植时按 F 播种胡萝卜，已种植时按 F 浇水润土；
  - 新增 `AHBF_AdvanceDayConsole`（实现 `IHB_InteractableTarget`）：玩家走近按 F 交互即可推进 1 个游戏日（`AdvanceDay(1)`），并实时刷新屏幕提示与作物生长。

---

## 3. 修改文件清单

| 文件路径 | 修改类型 | 职责说明 |
|---|---|---|
| `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Game/HB_DemoCharacter.cpp` | 修复 | `PerformInteractionTrace` 穿透优化，专属匹配 `IHB_InteractableTarget` |
| `Plugins/HomelandBuilder/Content/Game/BP_HB_DemoCharacter.uasset` | 修复 | 彻底移除硬编码按 F 打开 Zone A 建造的蓝图节点 |
| `Plugins/HomelandBuilder/Content/Definitions/DA_HB_WallDecor.uasset` | 修复 | 将 `AttachDirection` 修正为合法的 `AnyHorizontal` |
| `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Definitions/HB_PlacedBuildingElements.cpp` | 修复 | 修正桌面插槽高度为 49.0cm（紧贴桌面） |
| `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Rendering/HB_ActorLayoutRendererComponent.cpp` | 修复 | `MakeActorTransform` SafeScale 兜底与强制网格可见性 |
| `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Runtime/HB_BuildModeSubsystem.cpp` | 修复 | `UpdatePreviewFromCursor` 针对 Snap 构件使用真实击中点，并同步 Socket 旋转 |
| `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Rules/HB_PlacementValidation.cpp` | 修复 | `ValidateCoarsePlacement` 针对附着构件放宽边界判定 |
| `Plugins/HomelandBuilder/Source/HomelandBuilder/TemplateSystem/Private/Runtime/HBT_TemplateParcelActor.cpp` | 修复 | 开启 Visibility 碰撞阻挡，`ExecuteInteraction` 原生弹出模板面板 |
| `Plugins/HomelandBuilder/Source/HomelandBuilder/FarmSystem/Private/HBF_PlantActor.cpp` | 修复 | 支持关卡静态放置成熟作物的直接收获与生长观察 |
| `Plugins/HomelandBuilder/Source/HomelandBuilder/FarmSystem/Public/HBF_SoilActor.h` / `.cpp` | 新增 | 展厅可交互土壤基类，支持按 F 播种胡萝卜与浇水润土 |
| `Plugins/HomelandBuilder/Source/HomelandBuilder/FarmSystem/Public/HBF_AdvanceDayConsole.h` / `.cpp` | 新增 | 展厅时间推进控制台，按 F 推进 1 个游戏日驱动作物演进 |

---

## 4. 交付与后续验证指引

1. **重新启动编辑器**：由于当前运行的编辑器锁定了 `UnrealEditor-HomelandBuilder.dll`，重启编辑器后，所有新增类（`AHBF_SoilActor` 与 `AHBF_AdvanceDayConsole`）及更新类将完整加载生效；
2. **实机验收路径**：
   - 进入关卡 `/HomelandBuilder/Maps/L_HB_Showcase` 并点击 PIE 运行；
   - **空地按 F**：确认在任何非交互物前按 F 不会误打开 Zone A 建造；
   - **Zone A**：靠近建造台按 F 启动建造模式，放置墙体后选择“墙面挂饰”，直接对准墙面，挂饰精准吸附贴合墙面法线并成功放置；放置桌子后选择“桌面盆栽”，盆栽紧贴桌面生成并清晰可见；
   - **Zone B**：靠近土壤按 F 进行播种与浇水，靠近成熟胡萝卜按 F 触发收获，靠近推进天数控制台按 F 推进作物生长周期；
   - **Zone C**：准星瞄准模板地皮，屏幕出现 `[F] 交互: 建造模板` 提示，按下 F 顺利弹出 `WBP_HBT_TemplatePanel` 模板订单面板。
