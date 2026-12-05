# HomelandBuilder 演示关卡（L_HB_Showcase）全功能指南与使用手册

> **关卡资产路径**: `/HomelandBuilder/Maps/L_HB_Showcase`  
> **磁盘物理路径**: `Plugins/HomelandBuilder/Content/Maps/L_HB_Showcase.umap`  
> **设计目标**: 供任何下载集成 `HomelandBuilder` 插件的开发者开箱即用，全面了解并实测建造、农场、模板工程三大子系统的所有功能与网络交互。

---

## 1. 关卡总体布局与漫游指引

关卡采用 60m × 60m 的大型平整试炼场（带有天球大气、日光阴影与指数高度雾），整体划分为 **一个中心出发广场 + 三大功能体验区**：

```
                [ 区域 B: 农场种植与作物培育区 ]
                  - 4块耕作土壤 (BP_HBF_TestSoilActor)
                  - 幼苗/生长期/成熟期胡萝卜作物
                  - 天数版本推进与确定性收获掉落
                            ▲
                            │
                            │ (正前方)
                            │
[ 区域 A: 自由建造与吸附区 ]  ──┼──  [ 区域 C: 蓝图模板工程区 ]
 - 地皮边界 (BP_TestParcel) │      - 模板地皮 (BP_HBT_TemplateParcel)
 - 建造控制台 (BP_HB_BuildStation)  - 施工阶段展示 (BP_testConstructionStageActor)
 - 俯视会话/Ghost预览/吸附/撤销重做   - 完工交付展示 (BP_testCompleteActor)
                            │
                            │ (出生点)
                    [ 中心出生广场 ]
                 - APlayerStart 出生点
                 - Sign_MainHub 总览看板
```

---

## 2. 三大核心功能体验区详解

### 区域 A：自由建造与吸附区（Freeform Build & Snap Zone）
- **坐标位置**: `X = 500, Y = -1200`
- **核心 Actor 与资产**:
  1. `BP_TestParcelRuntimeActor`（标签: `Parcel_BuildZone`）：定义地皮的合法建造边界与归属权限，内部集成 `UHB_ParcelRegistry` 与 `UHB_BuildReplicationComponent`。
  2. `BP_HB_BuildStation`（标签: `BuildStation_Interactive`）：建造台交互物。
  3. `BP_HB_TestChair`（标签: `TestChair_Demo`）：预置摆放的可建造家具示例。
- **游玩与测试流程**:
  1. 玩家走向建造台，屏幕提示交互按键（按 **[F]** 键）。
  2. 系统无缝平滑切入俯视建造相机会话（`BP_HB_BuildCameraActor` / `CR_HB_BuildCameraRig`）。
  3. 弹出建造面板（`WBP_HB_BuildPanel`），在左侧条目中选择可放置物品。
  4. 鼠标在合法地皮内悬停，呈现绿色半透明预览 Ghost；按 **[R]** 键执行旋转，靠近已有网格或地面触发吸附；点击鼠标左键确认放置。
  5. 切换拆除模式（Demolish）拆除已放物体；按 **[Z]** / **[Y]**（或点击界面按钮）体验基于 `FHB_LayoutDelta` 的高保真撤销/重做（对象 ID 恒定，不破坏下游引用）。
  6. 按 **[Esc]** 退出建造模式，视角回归角色身旁。

---

### 区域 B：农场耕作与作物培育区（Farming & Agriculture Zone）
- **坐标位置**: `X = 1200, Y = 0`
- **核心 Actor 与资产**:
  1. `BP_TestParcelRuntimeActor`（标签: `Parcel_FarmZone`）：农田归属地皮。
  2. `BP_HBF_TestSoilActor`（标签: `Soil_01` 至 `Soil_04`）：2×2 耕作土壤矩阵，支持湿度、肥力与作物附着。
  3. `BP_HBF_TestPlant`（标签: `Plant_Seedling_Demo`）：幼苗生长期作物。
  4. `BP_HBF_Crop_Carrot`（标签: `Crop_Carrot_Growing`）：中度生长期胡萝卜。
  5. `BP_HBF_Crop_Carrot`（标签: `Crop_Carrot_Mature`）：成熟待收获胡萝卜。
- **游玩与测试流程**:
  1. 观察土壤与作物依附关系，每个 Soil Actor 上均挂接对应作物实体。
  2. 靠近成熟胡萝卜 `Crop_Carrot_Mature`，触发交互提示，按 **[F]** 执行收获（Harvest），作物完成采摘并由 `CalculateDeterministicYield` 算法产出确定性随机数量的果实道具。
  3. 可通过控制台执行天数推进命令（或调用 `UHBF_FarmingSubsystem::AdvanceDay`），观察生长期作物跨越日版本并逐渐成熟。

---

### 区域 C：蓝图模板工程建造区（Template Construction Zone）
- **坐标位置**: `X = 500, Y = 1200`
- **核心 Actor 与资产**:
  1. `BP_HBT_TemplateParcel`（标签: `TemplateParcel_Interactive`）：模板工程地皮，集成 `UHBT_OrderReplicationComponent`。
  2. `BP_testConstructionStageActor`（标签: `ConstructionStage_Demo`）：工程施工阶段临时表现（如脚手架/围挡）。
  3. `BP_testCompleteActor`（标签: `CompleteStage_Demo`）：工程完工阶段交付表现。
- **游玩与测试流程**:
  1. 走向模板地皮按 **[F]** 交互，调出模板工程交互面板（`WBP_HBT_TemplatePanel`）。
  2. 浏览工程目录（`DA_HBT_TestTempDef`），查看造价需求（金币/建材消耗）与工期。
  3. 点击确认下达建造订单，服务端通过幂等 `OrderId` 裁决扣款并进入施工状态，地皮生成施工脚手架。
  4. 体验订单取消退款机制（退款凭证保障全额补偿）与工期完成后的全量完工交付替换。

---

## 3. 开发者集成与开箱验证说明

1. **直接启动与 PIE 验证**:
   - 在虚幻编辑器 Content Browser 中展开 `HomelandBuilder Content -> Maps`；
   - 双击打开 `L_HB_Showcase` 地图；
   - 点击工具栏 **Play (PIE)** 即可直接出生并操控角色体验上述全部功能。
2. **多端联机测试**:
   - 在 Play 选项中设置 `Number of Players = 2`，`Net Mode = Play As Listen Server` 或 `Play As Client`；
   - 客户端与服务端可分别进入建造台、共同观察地皮物件同步与农田收获状态，验证权威服务端的网络复制。
3. **独立工程迁移**:
   - 本关卡内所有引用的核心蓝图、UI、相机、材质均严格封装在 `/HomelandBuilder/` 插件目录内，将本插件复制到任何 UE 5.9 项目均可无依赖直接启动该演示关卡。
