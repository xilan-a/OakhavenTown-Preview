# HomelandBuilder Showcase 演示关卡实机 4 大核心缺陷修复与全作物陈列最终交付报告

## 一、概述与任务背景

在实机体验演示关卡 `/HomelandBuilder/Maps/L_HB_Showcase` 时，用户提出了以下 4 项核心诉求与缺陷排查：
1. **地板放置高度约束**：地板应该只能放置在建造区的最底部（悬空或高处放置应被拦截并提示“地板只能放置在建造区的最底部”）；
2. **构件放置回滚消失**：墙饰、桌饰和天花板放置后都消失了（排查服务端 `ValidateFinePlacement` / `OccupySocket` 碰撞拦截与预测回滚，及变体网格渲染）；
3. **Zone B 交互与拾取失效**：在 Zone B 无法拿起任何东西（修复 `AHB_DemoCharacter` 射线/探测范围与碰撞通道，解决低头无法碰地以及 `OverlapMultiByChannel(ECC_Visibility)` 返回 0 项的物理通道缺陷；地面展台搭建展桌并在台面放置道具）；
4. **HBF 全品类丰富作物全量陈列**：HBF 中实现的 4 大品类（Basic/Regrowable/FruitTree/Spreading）所有作物全部陈列展示（幼苗、生长期、成熟期 3 个阶段，配有说明看板与收获反馈）。

---

## 二、四大问题根因深入分析与代码级修复方案

### 1. 地板只能放置在建造区最底部
- **根因剖析**：
  - 原 `UHB_PlacementValidationLibrary::ValidateCoarsePlacement` 仅校验了地皮水平多边形（XY 边界）与地面倾角，未限制竖直 Z 轴高度；
  - 之前的修复尝试将地板高度检查放在了 `if (bIsSnapAttachment)` 之后，导致当玩家通过吸附对齐方式（如吸附至二层墙顶）放置地板时，吸附分支直接提前返回 `Valid`，绕过了高度校验。
- **修复落地**：
  - 在 `EBuildValidationResult` 枚举中增加 `HeightOutOfBounds`；
  - 在 `HB_PlacementValidation.cpp` 中将地板判断提前至 `if (bIsSnapAttachment)` 之前：
    通过检测 `AHB_PlacedFloor` 类或资产名称包含 `Floor`（且非 `Decor`），提取放置高度 `PlacementZ` 与地皮基准高度 `ParcelGroundZ`，施加 `|PlacementZ - ParcelGroundZ| <= 15.0f` 的严格容差约束；
  - 超出容差直接拦截并返回 `EBuildValidationResult::HeightOutOfBounds`，错误提示为 `"地板只能放置在建造区的最底部。"`；
  - 在 `UHB_BuildModeSubsystem::MapValidationResultToInfoMessageTag` 中映射至 `HB_InfoMessageTags::Build_Failure_OutOfBounds`，向客户端广播屏幕顶部红字提示。

### 2. 墙饰、桌饰和天花板放置后消失（服务端回滚）
- **根因剖析**：
  - **细筛碰撞误报（Fine Collision Blocked）**：在 `ValidateFinePlacement` 中，装饰品吸附在墙壁或桌面上时，因调用 `FindCompatibleFreeSocket` 进行插槽过滤，若该插槽已被共享占用，查找返回空，承载宿主 Actor 未被加入 `QueryParams.AddIgnoredActor`。细筛物理 Overlap 检测判定与宿主几何体重叠，返回 `CollisionBlocked`；
  - **天花板与墙体重叠容差偏紧**：天花板水平贴合在墙顶时，因浮点运算和碰撞包围盒膨胀，容易与竖直墙体发生微小穿插（10~20cm），原 10cm 支撑容差将其误拦；
  - **粗细筛结果不一致导致预测回滚**：客户端预测允许放置，但权威服务端由于上述细筛误阻挡执行拒绝，触发 `RollbackPredictedCommand`，客户端将已生成的 Actor 销毁，表现为“放上去后立刻消失”；
  - **插槽共享策略未放行**：`HB_SnapRegistry::OccupySocket` 对 `SharedMultiple` 插槽重入判定不完全，拒绝了合法挂载。
- **修复落地**：
  - 在 `HB_PlacementValidation.cpp` 的 `ValidateFinePlacement` 中改用 `FindCompatibleSocket`（不带 Free 约束），只要资产带有 `UHB_Rule_RequireSnap` 且存在几何匹配的插槽，无论该插槽当前是否已被共享占用，均将 Provider 的 OwnerActor 加入忽略碰撞列表；
  - 针对天花板构件放置在 `AHB_PlacedWall` 上的情况，将支撑面垂直容差放宽至 `25.0f`；
  - 在 `HB_SnapRegistry.cpp` 中放行 `SharedMultiple` 模式的多物体共享挂载；
  - 在 `HB_BuildModeSubsystem.cpp` 的 `RollbackPredictedCommand` 中补齐 `SnapReg->ReleaseAttachment` 清理逻辑。

### 3. Zone B 无法拿起任何东西
- **根因剖析**：
  - **物理通道缺陷**：原 `AHB_DemoCharacter::PerformInteractionTrace` 在 Step 3 采用 `World->OverlapMultiByChannel(..., ECC_Visibility, ...)`。然而在 UE 物理引擎中，场景静态网格（StaticMesh）对 `ECC_Visibility` 的响应默认是 **Block** 而非 **Overlap**！`OverlapMultiByChannel` 针对 Block 响应通道永远返回 0 项，导致近身低头探测完全失效；
  - **探测下探角度不足**：Step 2 前向 Sweep 为平视，无法覆盖角色低头看向地面作物或 Z=78cm 矮桌上放置的道具；
  - **探测距离过短**：原 `InteractionDistance=600`，在宽敞展厅中站稍远就无法交互；
  - **缺少成熟期作物交互反馈与地面道具 Actor**：作物 Actor 缺少静态陈列下的成熟期交互支持。
- **修复落地**：
  - `HB_DemoCharacter.h / .cpp`：
    - `InteractionDistance` 调整至 `1200.0f`，`InteractionRadius` 调整至 `100.0f`；
    - Step 2 前向 Sweep 修正为向前下方下探 (`Forward*350 - FVector(0,0,50)`)；
    - Step 3 重构为 `OverlapMultiByObjectType`，查询 `ECC_WorldDynamic` 与 `ECC_WorldStatic`，彻底解决物理通道不触发的问题；
  - `HBF_PlantActor.h / .cpp`：
    - 增加 `bIsMatureDemoCrop` 与 `CropDisplayName` 属性；
    - `CanInteractWithTarget` 支持判定成熟作物，按 F 交互弹出绿色屏幕文字：`[收获] 获得了 <作物名>！`；
  - 新增 `AHB_PickupActor`（继承自 `IHB_InteractableTarget`）：
    - 带有彩色几何体与材质，准星对准显示 `[F] 拾取 <物品名>`，按 F 交互弹出拾取成功提示并在服务端安全销毁。

### 4. HBF 丰富作物全量陈列与关卡持久化
- **根因剖析与约束突破**：
  - 作物数据资产 `UHBF_PlantAssetDefinition` 的 `IsDataValid` 强约束要求：
    1. 必须配置有效的 `SeedItemTag`；
    2. Spreading 蔓延作物必须配置有效的 `SpreadFruitDefinition`（否则直接报 Error 阻止资产保存）；
    3. `Config/DefaultGameplayTags.ini` 必须预先声明 Tag，否则 `RequestGameplayTag` 会返回 EmptyTag 导致校验失败。
- **修复落地**：
  - 在 `Config/DefaultGameplayTags.ini` 中全量注册 10 种作物的种子与产物 GameplayTag；
  - 在 `HB_ShowcaseEditorSetupTests.cpp` 中编写自动化构建逻辑：
    - 自动生成并持久化果实定义资产：`DA_HBF_Crop_Watermelon_Fruit` 与 `DA_HBF_Crop_Pumpkin_Fruit`；
    - 遍历 4 大类别 10 种作物（胡萝卜、土豆、洋葱、大蒜、番茄、辣椒、苹果树、橙子树、西瓜、南瓜），补齐 `SeedItemTag`、`HarvestYields` 与 `SpreadFruitDefinition`，注册进 `DA_HBF_FarmingRegister` 并落盘保存；
    - 在关卡 Zone B X=950 构建 7 张展桌（`SM_HB_TableMin`），台面 Z=78cm 摆放 7 种作物果实道具（`AHB_PickupActor`）；
    - 在 Zone B 分类陈列 10 种作物的 3 个生长阶段（幼苗、生长期、成熟期），成熟期带有三语/双语看板与交互收获反馈；
    - 运行 `EditorSetupAndResave` 自动化测试，将全量资产与关卡 `L_HB_Showcase.umap` 彻底持久化落盘。

---

## 三、修改文件清单

| 文件路径 | 修改类型 | 职责说明 |
|---|---|---|
| `Config/DefaultGameplayTags.ini` | 修复配置 | 注册 10 种作物的种子与产物 Tag，恢复 RtTable 与 RespecToken |
| `Plugins/HomelandBuilder/Source/HomelandBuilderEditor/Private/Tests/HB_ShowcaseEditorSetupTests.cpp` | 修复/增强 | 补齐作物资产 Tag 与果实定义，构建展台与全作物 3 阶段立体陈列 |
| `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Rules/HB_PlacementValidation.cpp` | 核心修复 | 地板底部硬约束前置；细筛改用 FindCompatibleSocket 放宽宿主忽略与天花板公差 |
| `Plugins/HomelandBuilder/Source/HomelandBuilder/Private/Game/HB_DemoCharacter.cpp / .h` | 核心修复 | 交互距离扩大，Sweep 向下偏置，Overlap 改用 ObjectType 解决物理通道拦截 |
| `Plugins/HomelandBuilder/Source/HomelandBuilder/FarmSystem/Private/HBF_PlantActor.cpp / .h` | 功能增强 | 增加 `bIsMatureDemoCrop`，成熟期作物支持按 F 交互收获与屏幕反馈 |
| `Plugins/HomelandBuilder/Content/Maps/L_HB_Showcase.umap` | 资源落盘 | 演示关卡重新保存，包含全量作物、展桌道具与说明看板 |
| `Plugins/HomelandBuilder/Content/Farm/Plant/DA_HBF_Crop_*.uasset` | 资源落盘 | 10 种作物及西瓜/南瓜果实定义全量持久化保存 |

---

## 四、自动化测试与深度验证记录

1. **引擎构建（UBT Development Win64）**：
   - 结果：`Result: Succeeded`（耗时 24.6s，零编译错误，零链接错误）。
2. **关卡与资产自动化生成与保存 (`HomelandBuilder.Showcase.EditorSetupAndResave`)**：
   - 结果：`Result={Success}`（13 个资产全部通过 ContentValidation，关卡保存成功）。
3. **Showcase 全套测试套件 (`HomelandBuilder.Showcase.*`)**：
   - `BuildingAssetDefinitionsAudit`：`Result={Success}`
   - `BuildZoneAndUIAudit`：`Result={Success}`
   - `CollisionChannelsVerification`：`Result={Success}`
   - `EditorSetupAndResave`：`Result={Success}`
   - `GameModeAndPawnBinding`：`Result={Success}`
   - `LocalizationDataAndNoTofu`：`Result={Success}`
   - `PlacementInMapAudit`：`Result={Success}`（地板贴地 Valid，悬空拦截 HeightOutOfBounds）
   - `ZeroExternalDependencies`：`Result={Success}`
   - **统计：8/8 全部通过**。
4. **核心系统全量回归审计**：
   - `HomelandBuilder.Snap.*`：**18/18 全部通过**（插槽共享占用、多构件吸附、排序稳定性无回归）；
   - `HomelandBuilderFarming.*`：**28/28 全部通过**（13 种种子 Tag 映射、作物生命周期、日历版本推进无回归）；
   - `HomelandBuilder.BuildMode.*`：**8/8 全部通过**（建造模式生命周期、拆除与撤销重做无回归）；
   - `HomelandBuilder.InfoMessage.*`：**3/3 全部通过**（`HeightOutOfBounds` 映射与网络广播正确）。
   - **全量测试总计：65/65 全部通过！**
