# HomelandBuilder 演示关卡（L_HB_Showcase）展区完整性与持久化修复报告

> **报告时间**: 2026-10-04  
> **会话 ID**: `c410d60d-4a20-4730-bd76-c432a1f3b0f2`  
> **关卡路径**: `/HomelandBuilder/Maps/L_HB_Showcase` (`Plugins/HomelandBuilder/Content/Maps/L_HB_Showcase.umap`)

---

## 1. 现象与根因诊断 (Root Cause Analysis)

### 现象
用户在虚幻编辑器中打开 `L_HB_Showcase` 关卡，反馈“**只看到了一个展区**”。

### 根因锁定
在初始搭建时，编辑器曾打开其他插件的关卡（`L_NI_Showcase`）。在首次执行关卡切换与 Actor 生成时，由于上一次关卡包未完全卸载，部分农场与模板 Actor 被错误派生到了被废弃的上下文；随后在执行重新加载时被丢弃，导致最初持久化写入磁盘的 `L_HB_Showcase.umap` 中仅包含自由建造区的 Actor（共 20 个对象，含 10 个引擎系统对象）。

---

## 2. 补全与升级实施 (What was done)

为彻底解决视觉扁平、缺乏层次与展区缺失问题，对关卡进行了系统化升级，增设独立展台基座（Podium）与中央大道，并补齐全部 40 个 Actor：

### 1. 架构与基座体系
- **`Floor_Showcase`**: 60m × 60m 基础大平板 (`[0, 0, 0]`)
- **`Walkway_Central`**: 从玩家出生点延伸至各大展区的中央导引主干道 (`[-500, 0, 5]`)
- **三大独立抬高展台（高出地面 20cm，极具展示感）**:
  - `Podium_ZoneA_Build`: 12m × 12m 建造展台 (`[500, -1200, 10]`)
  - `Podium_ZoneB_Farm`: 14m × 14m 农耕展台 (`[1400, 0, 10]`)
  - `Podium_ZoneC_Template`: 14m × 14m 模板工程展台 (`[500, 1200, 10]`)

### 2. 展区 A：自由建造与吸附区 (Freeform Build & Snap)
- `Parcel_BuildZone`: 地皮边界 Actor
- `BuildStation_Interactive`: 建造控制台（按 F 启动俯视建造相机会话）
- `TestChair_Demo`: 示例家具
- `SnapDemo_Cube_01` & `SnapDemo_Cube_02`: 预置紧密对齐的积木块，展示网格与 Socket 吸附拼装
- `Sign_BuildZone`: 高空说明看板

### 3. 区域 B：农场耕作与作物系统 (Farm & Agriculture System)
- `Parcel_FarmZone`: 农田地皮边界 Actor (`[1400, 0, 20]`)
- `Soil_01` 至 `Soil_04`: 4 块耕作土壤（2×2 矩阵）
- `Plant_Seedling_Demo`: 幼苗期作物（置于 Soil_01）
- `Crop_Carrot_Growing`: 生长期胡萝卜（置于 Soil_02）
- `Crop_Carrot_Mature`: 成熟期待采摘胡萝卜（置于 Soil_03，靠近按 F 即可直接收获采摘）
- `Sign_FarmZone`: 农耕区说明看板

### 4. 区域 C：蓝图模板工程建造区 (Template Construction System)
- `TemplateParcel_Interactive`: 模板工程地皮 Actor (`[500, 1200, 25]`)
- `ConstructionStage_Demo`: 施工阶段临时脚手架/围挡展示 Actor
- `CompleteStage_Demo`: 完工交付成品大楼展示 Actor
- `Sign_TemplateZone`: 模板工程说明看板

### 5. 中心出发广场 (Hub)
- `PlayerStart_Showcase`: 玩家出生点 (`[-1500, 0, 100]`)，正向面向各大展区
- `Sign_MainHub`: 中央迎宾与功能概览总看板

---

## 3. 严格保存与磁盘重新载入校验 (Verification & Guarantee)

1. **`save_packages` 写入磁盘**: 成功将 40 个 Actor 全量写入 `L_HB_Showcase.umap`。
2. **模拟用户重开（`load_level` 重新加载）**:
   - 关闭并重新从磁盘载入 `L_HB_Showcase.umap`；
   - 调用 `get_level_actors` 核实，**40 个 Actor 100% 完整保留在场**。
3. **真实 PIE 冒烟测试 (`run_pie_smoke`)**:
   - 5 秒真机运行，玩家角色顺利生成；
   - **0 运行时错误，0 Accessed None，0 引擎警告**。
