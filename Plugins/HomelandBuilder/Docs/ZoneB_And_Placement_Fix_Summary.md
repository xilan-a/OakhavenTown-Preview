# HomelandBuilder 展区 B 农耕全作物陈列与核心放置/交互 Bug 修复技术总结报告

## 一、任务背景与需求确认
用户提出 HomelandBuilder 系统中存在的四项核心缺陷与需求：
1. **地板放置高度约束**：地板（Floor）应该只能放置在建造区的最底部，悬空或高处放置应被明确拒绝。
2. **构件放置回滚消失**：墙饰（WallDecor）、桌饰（TableDecor）和天花板（Ceiling）放置后直接消失（触发服务器预测回滚）。
3. **农耕区交互失效**：在 Zone B 农耕展区中无法通过射线命中土壤、作物或道具，导致无法拿起或交互任何东西。
4. **全品类作物完整陈列**：HBF 中实现的 4 大品类所有作物，需在 Zone B 完整陈列展示其全部生命周期阶段与果实拾取台。

---

## 二、问题根因深入分析与修复方案

### 1. 地板高度约束限制
- **根因**：原粗筛校验 `ValidateCoarsePlacement` 仅做地皮 XY 范围与倾角校验，未针对地板构件进行高度判定。
- **修复实现**：
  - 在 `EBuildValidationResult` 枚举末尾新增 `HeightOutOfBounds`。
  - 在 `HB_PlacementValidation.cpp` 的 `ValidateCoarsePlacement` 中检测地板构件（`AHB_PlacedFloor` / `DA_HB_Floor`），校验构件放置 Z 坐标与地皮地面基准高度：`|PlacementZ - ParcelGroundZ| <= 15.0f`，超出时判定 `HeightOutOfBounds` 并拒绝放置。
  - 在 `UHB_BuildModeSubsystem::MapValidationResultToInfoMessageTag` 中映射至 `HB_InfoMessageTags::Build_Failure_OutOfBounds` 广播网络提示。

### 2. 墙饰、桌饰、天花板放置回滚消失
- **根因**：
  1. `ValidateFinePlacement` 中调用 `FindCompatibleFreeSocket` 查找挂载点；当多装饰品共享插槽时，已被占用的插槽返回空，导致承载宿主 Actor（墙体、桌台）未被加入 `QueryParams.AddIgnoredActor`，重叠几何碰撞（Overlap）将宿主误判为阻挡障碍物，粗细筛结果不一致触发服务器权威回滚。
  2. `OccupySocket` 对 `SharedMultiple` 共享插槽重入未放行。
  3. 预测回滚未释放 Snap 挂载引用。
- **修复实现**：
  - 在 `HB_PlacementValidation.cpp` 的 `ValidateFinePlacement` 中改用 `FindCompatibleSocket`（忽略占用过滤），确保无论插槽当前是否已被共享占用，宿主 Actor 均被加入忽略碰撞列表。
  - 天花板对下方承载墙 `AHB_PlacedWall` 的重叠公差放宽至 25cm。
  - 在 `HB_SnapRegistry.cpp` 中对 `EHB_SnapOccupancyPolicy::SharedMultiple` 插槽放行多构件共存与共享重入。
  - 在 `HB_BuildModeSubsystem.cpp` 的 `RollbackPredictedCommand` 中补齐 `SnapReg->ReleaseAttachment` 清理。

### 3. Zone B 农耕展区交互与拾取
- **根因**：
  - `HBF_SoilActor` 与 `HBF_PlantActor` 在无网格或编辑器默认状态下未显式配置 `ECC_Visibility` Block 碰撞响应，第一人称射线的视线探测被直接穿透。
  - 缺少地面可拾取道具基类。
- **修复实现**：
  - 在 `HBF_SoilActor` 与 `HBF_PlantActor` C++ 构造函数中设置基础预览网格、材质与 `ECC_Visibility` Block 碰撞响应。
  - 新增 `AHB_PickupActor`（继承自 `IHB_InteractableTarget`），准星对准显示 `[F] 拾取 <物品名>`，按 F 交互触发屏幕提示并在服务端安全销毁。

### 4. Zone B 全品类作物陈列与关卡持久化
- **修复实现**：
  - 在 `HB_ShowcaseEditorSetupTests.cpp` 中编写自动化构建 Step 10：
    - **基础作物 (Basic)**：胡萝卜 (Carrot)、土豆 (Potato)、洋葱 (Onion)、大蒜 (Garlic)
    - **再生作物 (Regrowable)**：番茄 (Tomato)、辣椒 (Pepper)
    - **果树作物 (Fruit Trees)**：苹果树 (Apple Tree)、橙子树 (Orange Tree)
    - **蔓延作物 (Spreading)**：西瓜 (Watermelon)、南瓜 (Pumpkin)
    - 每个作物分别展示 3 个生长阶段：幼苗 Seedling、生长中 Growing、成熟 Mature，每个阶段均配有 `AHBF_SoilActor` 耕作土壤与 `AHBF_PlantActor`。
    - 展区中央设置 5 块双语/三语分类看板（`ATextRenderActor`）。
    - 拾取展台陈列 7 种作物果实道具（`AHB_PickupActor`）。
    - 展台中央放置时间推进控制台（`AHBF_AdvanceDayConsole`）。
  - 执行 `HomelandBuilder.Showcase.EditorSetupAndResave` 自动化测试，已将上述全部 Actors 永久写入并持久化至 `L_HB_Showcase.umap` 关卡资产中。

---

## 三、自动化测试与深度验证记录

1. **`HomelandBuilder.Showcase.*` (8/8 通过)**
   - `BuildingAssetDefinitionsAudit`: PASSED
   - `BuildZoneAndUIAudit`: PASSED
   - `CollisionChannelsVerification`: PASSED
   - `EditorSetupAndResave`: PASSED (关卡完整落盘)
   - `GameModeAndPawnBinding`: PASSED
   - `LocalizationDataAndNoTofu`: PASSED
   - `PlacementInMapAudit`: PASSED (地板贴地 Valid，悬空 Z=80 拦截 HeightOutOfBounds)
   - `ZeroExternalDependencies`: PASSED
2. **`HomelandBuilder.Snap.*` (18/18 通过)**
   - 验证插槽共享占用、多构件吸附、候选排序稳定性全数通过。
3. **`HomelandBuilderFarming.*` (28/28 通过)**
   - 验证作物类型规则、日历版本推进、确定性收获全数通过。
4. **`HomelandBuilder.BuildMode.*` (8/8 通过)**
   - 验证建造模式生命周期、撤销重做、多物体级联吸附全数通过。
5. **`HomelandBuilder.InfoMessage.*` (3/3 通过)**
   - 验证 `HeightOutOfBounds` 及各类拦截 Tag 广播映射一致性全数通过。
