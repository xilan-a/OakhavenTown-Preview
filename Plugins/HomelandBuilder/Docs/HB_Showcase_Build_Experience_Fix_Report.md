# HomelandBuilder 演示关卡建造体验综合修复报告

## 1. 任务背景与核心痛点

在 `/HomelandBuilder/Maps/L_HB_Showcase` 演示关卡中，玩家在与建造台（`BP_HB_BuildStation`）交互并进入建造模式时，存在以下 5 大核心体验痛点：
1. **地皮错位与绑定丢失**：`Parcel_BuildZone` 位于原点 `(0, 0, 0)`，与底座平台（`Podium_ZoneA_Build`，位置 `[500, -1200, 20]`）严重脱节，且建造台未绑定该地皮。
2. **全屏黑色底片遮挡视野**：打开建造面板时，界面存在黑灰色全屏底片遮罩（`IMG_Backdrop`），阻挡玩家对 3D 建造场景的观察。
3. **边界外 Ghost 预览异常变绿**：建筑物 Ghost 在移出建造区边界后，预览状态依然显示为绿色（合法）。
4. **左键点击无法放置建筑物**：玩家在任何位置点击左键放置建筑物，命令均被服务端拒绝并回滚。
5. **缺少建造成功/失败反馈**：放置成功或失败时，HUD 及建造面板缺少明确的文字提示。

---

## 2. 根本原因深度分析

1. **痛点 1 & 4（地皮脱节与放置命令拒绝）**：
   - `AHB_BuildStationActor::ExecuteInteraction` 历史代码中硬编码调用 `BMS->StartBuildSession(nullptr)`，未暴露任何目标地皮（`TargetParcel`）属性。
   - 关卡中 `Parcel_BuildZone` 没有被指派给建造台，且未对齐到展台底座上。
   - 导致 `UHB_BuildModeSubsystem` 在启动会话时 `CurrentParcel` 为空，服务端权威校验（`HB_BuildAuthorityService`）因缺失地皮上下文而拒绝放置命令，触发客户端预测回滚。
2. **痛点 2（UI 全屏底片遮挡）**：
   - `WBP_HB_BuildPanel` 根部的 `CanvasPanel_0` 下挂载了 `IMG_Backdrop`（`UImage` 控件），其 Anchor 设为铺满全屏 `(0, 0, 1920, 1080)`，Tint 为半透明黑灰色，遮挡了 3D 世界视角。
3. **痛点 3（边界外 Ghost 仍然变绿）**：
   - `HB_PlacementValidation.cpp` 中的 `ValidateCoarsePlacement` 逻辑：当未闭合或点数 < 3 时，直接提前返回 `EBuildValidationResult::Valid` 并放行；此外，由于建造会话未绑定地皮，地皮边界为空，粗筛阶段直接跳过，导致无论移动到何处 Ghost 预览都显示绿色合法。
4. **痛点 5（缺少成功/失败文字反馈）**：
   - 架构中缺失专用于放置成功的 GameplayTag，仅有失败 Tag。
   - `HB_BuildPanelWidgetBase` 未订阅 `UHB_BuildModeSubsystem::OnInfoMessageRequested`，且其内部绑定的 `FailureMessageText` 没有根据当前 ViewModel 状态自动刷新，导致成功与失败原因无法呈现在建造面板上。

---

## 3. 详细修复措施与代码实现

### 3.1 资产层面修复
1. **移除 UI 底片遮罩**：
   - 使用 MCP 工具 `UMGToolSet.RemoveWidget` 从 `/HomelandBuilder/UI/WBP_HB_BuildPanel` 中彻底移除 `IMG_Backdrop` 控件。
   - 调用 `AssetTools.save_assets` 持久化保存修改后的 `WBP_HB_BuildPanel.uasset`。
2. **关卡地皮与软引用持久化**：
   - 编写并执行自动化测试 `HomelandBuilder.Showcase.EditorSetupAndResave`，完成以下关卡持久化更新：
     - 将 `Parcel_BuildZone` 精准移动至 `(500, -1200, 20)`，与展台底座 `Podium_ZoneA_Build` 顶面对齐；
     - 分配有效 GUID 与 `ParcelPersistentId = Parcel_BuildZone`；
     - 配置闭合四角边界多边形：`[(-600,-600), (600,-600), (600,600), (-600,600)]`，形成 12m×12m 边界；
     - 将 `BP_HB_BuildStation` 的 `TargetParcel` 软引用指向 `Parcel_BuildZone`；
     - 保存关卡 Package。

### 3.2 C++ 核心逻辑强化
1. **Tag 字典扩展 (`HB_InfoMessageTags.h/cpp`)**：
   - 增加 `Build_Success_Placed`（Tag: `InfoMessage.Build.Success.Placed`, "建造成功！"）。
2. **建造台地皮绑定与自动寻址 (`HB_BuildStationActor.h/cpp`)**：
   - 新增 `TargetParcel`（`TSoftObjectPtr<AParcelRuntimeActor>`）属性及 Getter/Setter。
   - 在 `ExecuteInteraction` 中优先使用 `TargetParcel`；若未配置，则自动遍历并解析 30 米范围内的最近地皮，传递给 `BMS->StartBuildSession(ResolvedParcel)`。
3. **建造子系统上下文强化与成功通知 (`HB_BuildModeSubsystem.cpp`)**：
   - 在 `StartBuildSession` 中增加兜底逻辑：若传入地皮为空，自动寻址最近地皮并执行 `SetParcelActorContext`。
   - 在 `HandleAuthorityResult` 成功确认放置的分支，触发广播 `RequestInfoMessage(HB_InfoMessageTags::Build_Success_Placed)`。
5. **粗筛边界严格校验与通用兼容 (`HB_PlacementValidation.cpp`)**：
   - 在 `ValidateCoarsePlacement` 中建立严密的分流判别：
     - **地皮建造模式**（请求或上下文包含 `ParcelId`）：严格校验地皮匹配；要求地皮边界点数 ≥ 3 且闭合（否则报 `OutOfBounds`）；校验建筑物全部脚印点是否包含于多边形内，若超出边界立即返回 `OutOfBounds` 并变红阻断；
     - **自由放置模式**（农场系统等无地皮场景）：边界未定义时跳过粗筛，返回 `Valid`，平滑兼容农场作物的自由摆放。
   - 守卫条件全部遵循单行无括号代码规范。
6. **UI 文字反馈驱动 (`HB_BuildPanelWidgetBase.h/cpp`)**：
   - 在 `BindToLocalPlayerSubsystem` 中绑定 `OnInfoMessageRequested`，收到 `Build_Success_Placed` 时激活 2.0 秒反馈计时器；
   - 在 `NativeTick` 中实时刷新：
     - `ActiveAssetText`：显示当前选中建筑物名称；
     - `FailureMessageText`：若在成功计时内显示绿色 `✓ 建造成功！`；若不可放置则显示红色失败原因；无错误且无成功提示时自动隐藏；
     - `BudgetText` / `BudgetBar` / `UndoButton` / `RedoButton` / `SessionModeText` 状态逐帧驱动。

---

## 4. 验证记录

### 4.1 编译验证
- 执行构建命令：`Build.bat CookerEditor Win64 Development`
- 构建结果：`Result: Succeeded`，生成全部插件 DLL 及主模块可执行文件。

### 4.2 自动化测试结果
1. **关卡重存与配置自动化测试**：
   - `HomelandBuilder.Showcase.EditorSetupAndResave`：`Result={Success}`（通过）。
2. **Showcase 体验审计测试套件**：
   - `HomelandBuilder.Showcase.BuildZoneAndUIAudit`：`Result={Success}`（通过）。
   - `HomelandBuilder.Showcase.CollisionChannelsVerification`：`Result={Success}`（通过）。
   - `HomelandBuilder.Showcase.GameModeAndPawnBinding`：`Result={Success}`（通过）。
   - `HomelandBuilder.Showcase.LocalizationDataAndNoTofu`：`Result={Success}`（通过）。
   - `HomelandBuilder.Showcase.ZeroExternalDependencies`：`Result={Success}`（通过）。
3. **BuildMode 测试套件**：
   - `HomelandBuilder.BuildMode.*`：7 项测试全过（`Result={Success}`）。
4. **农场无地皮兼容性测试**：
   - `HomelandBuilderFarming.Placement.PlantPlacementOverSoilProvider`：`Result={Success}`（通过）。

全部关联测试用例通过率 **100%**。

---

## 5. 修改文件清单

| 序号 | 文件路径 | 变更内容说明 |
|:---:|:---|:---|
| 1 | `Plugins/HomelandBuilder/Source/HomelandBuilder/Public/HUD/HB_InfoMessageTags.h` | 声明 `Build_Success_Placed` GameplayTag |
| 2 | `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/HUD/HB_InfoMessageTags.cpp` | 定义 `Build_Success_Placed` 及其注释说明 |
| 3 | `Plugins/HomelandBuilder/Source/HomelandBuilder/Public/Runtime/HB_BuildStationActor.h` | 增加 `TargetParcel` 属性与 Getter/Setter |
| 4 | `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Runtime/HB_BuildStationActor.cpp` | `ExecuteInteraction` 传递解析后的地皮 |
| 5 | `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Runtime/HB_BuildModeSubsystem.cpp` | 放置成功触发反馈通知，地皮兜底寻址 |
| 6 | `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Rules/HB_PlacementValidation.cpp` | 粗筛严格多边形范围校验，兼顾自由摆放 |
| 7 | `Plugins/HomelandBuilder/Source/HomelandBuilderMVVM/Public/UI/HB_BuildPanelWidgetBase.h` | 增加成功提示计时器与消息订阅接口 |
| 8 | `Plugins/HomelandBuilder/Source/HomelandBuilderMVVM/Private/UI/HB_BuildPanelWidgetBase.cpp` | 逐帧刷新反馈文本、成功绿字/失败红字 |
| 9 | `Plugins/HomelandBuilder/Source/HomelandBuilderEditor/Private/Tests/HB_ShowcaseEditorSetupTests.cpp` | 增加步骤 9 自动更新并保存关卡地皮与软引用 |
| 10 | `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Tests/HB_ShowcaseAuditTests.cpp` | 增加用例 4 单测覆盖遮罩检测与地皮粗筛规则 |
| 11 | `Plugins/HomelandBuilder/Content/UI/WBP_HB_BuildPanel.uasset` | 移除全屏遮罩 `IMG_Backdrop` 控件 |
| 12 | `Plugins/HomelandBuilder/Content/Maps/L_HB_Showcase.umap` | 地皮移动到底座中心，闭合边界，软引用绑定 |
