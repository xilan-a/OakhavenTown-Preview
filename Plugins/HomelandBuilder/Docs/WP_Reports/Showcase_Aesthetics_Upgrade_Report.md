# HomelandBuilder 演示关卡（L_HB_Showcase）美化与展馆升级专项报告

> **报告时间**: 2026-10-04  
> **会话 ID**: `c410d60d-4a20-4730-bd76-c432a1f3b0f2`  
> **关卡路径**: `/HomelandBuilder/Maps/L_HB_Showcase` (`Plugins/HomelandBuilder/Content/Maps/L_HB_Showcase.umap`)

---

## 1. 升级背景与改造目标

用户反馈当前演示关卡虽然具备了各展区对象，但“**太简陋了，美化一下**”。
经过审美与美术资产梳理，原场景存在如下视觉痛点：
1. **材质单一**：大地面与展台均为默认纯灰白棋盘格，极度缺乏质感；
2. **光照扁平**：仅有一盏硬光太阳，缺少展区局部聚光与通道氛围地灯，立体感薄弱；
3. **陈列空旷**：各展区仅有孤立的交互 Actor，缺少环境道具烘托工坊、田园与工程的叙事感；
4. **缺乏迎宾仪式感**：出生点直接面对空地，缺乏景深层次与视觉焦点。

---

## 2. 全方位展馆美化方案落地

本次升级引入了 3A 级展馆陈列设计，关卡 Actor 数量从 40 个扩展至 **68 个精美构件**，全方位提升视觉与沉浸体验：

### 2.1 高级材质体系置换
- **总地面（Floor_Showcase）**: 赋予高科技对齐网格材质 `/GASP/GASPExtras/LevelPrototyping/Materials/MI_Grid_WorldAligned`，彻底告别空旷灰白。
- **中央迎宾大道（Walkway_Central）**: 赋予高档卫浴地砖材质 `/Game/StylizedKitchen/Materials/MI_Bathroom_Floor_Tiles`，形成清爽大气的迎宾主轴。
- **建造展台（Podium_ZoneA_Build）**: 赋予深蓝工业科技材质 `/GASP/GASPExtras/LevelPrototyping/Materials/MI_Solid_Blue`。
- **农耕展台（Podium_ZoneB_Farm）**: 赋予嫩绿草地材质 `/Game/StylizedKitchen/Materials/MI_Grass`，形成鲜活的草甸田园基座。
- **模板工程展台（Podium_ZoneC_Template）**: 赋予优雅大理石台面材质 `/Game/StylizedKitchen/Materials/MI_CounterTop_A`。

### 2.2 剧场级局部聚光与迎宾光道
- **展区 A 顶部暖白聚光射灯（Light_ZoneA_BuildSpot）**: 强度 12,000，俯照建造台与积木组件，呈现高光质感。
- **展区 B 顶部暖金自然射灯（Light_ZoneB_FarmSpot）**: 强度 15,000，照亮 4 块土壤与作物，烘托丰收暖意。
- **展区 C 顶部冷白科技射灯（Light_ZoneC_TemplateSpot）**: 强度 15,000，聚焦展示蓝图工程模型与交付成果。
- **迎宾大道地灯组（PathLight_L1~L4, R1~R4）**: 8 盏柔和暖黄微光点光源沿主干道两侧对称排布，指引行动动线。

### 2.3 丰富的主题化环境道具陈列
- **建造工坊区**:
  - 摆放堆叠木箱（`Box_Build_01`、`Box_Build_02`）与建材木桶（`Barrel_Build_01`），营造建材仓储氛围；
  - 预置吸附拼装积木块（`SnapDemo_Cube_01` 与 `02`）。
- **田园农耕区**:
  - 四周环绕 4 盆造型各异的精美景观绿植（`SM_FlowerPot_01`, `03`, `05`, `07`）；
  - 侧边摆放储水木桶（`Barrel_Farm_Water`）与收成木箱（`Box_Farm_Harvest`）。
- **模板工程区**:
  - 设立工程蓝图规划台（`Table_Template_Planner`）；
  - 摆放工程材料箱堆（`Box_Template_01`、`Box_Template_02`）。
- **迎宾广场与影壁景墙**:
  - 玩家出生点与主干道入口/出口对称立起 4 尊大型景观盆栽（`SM_FlowerPot_02`, `04`，2 倍放大）；
  - 在总览主看板后方构筑长 8m、高 3m 的典雅大理石影壁景墙（`Entrance_BackdropWall`），作为关卡核心视觉锚点。

---

## 3. 磁盘持久化与重载验证

- 全量 68 个 Actor 已通过 `save_packages` 写入 `Plugins/HomelandBuilder/Content/Maps/L_HB_Showcase.umap`；
- 执行 `load_level` 卸载并重新从磁盘载入，再次通过 `get_level_actors` 检查，**68 个对象 100% 完整保留**，材质、光照与层级无任何丢失。
