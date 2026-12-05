# HomelandBuilder 插件完全独立自包含架构与演示关卡集成报告

## 一、 核心设计目标

为了确保 **HomelandBuilder** 插件具备**完全的独立性、自包含性与即插即用（Plug & Play）能力**，任何第三方团队将本插件放入全新的纯净 Unreal Engine 5.8 项目后，均无需依赖任何外部工程代码或资产，即可直接打开并运行演示关卡 `L_HB_Showcase`。

本轮升级全面达成了以下标准：
1. **0 外部工程依赖（Zero Project Dependency）**：关卡及所有演示构件完全移除了对 `/Game/0_Cooker/`、`/GASP/`、`/Game/StylizedKitchen/` 等工程资产的软硬件引用；
2. **专属模块化 GameFolder**：在 `/HomelandBuilder/Game/` 下构建了演示专用的 GameMode、PlayerController 与 Character 蓝图体系；
3. **极简即插即用交互模式**：角色自带按 `F` 键交互与射线检测逻辑，直接激活建造会话；
4. **易替换性设计**：`GameFolder` 结构清晰解耦，第三方项目只需切换 GameMode 或继承 Character 即可在 1 分钟内完成与自身玩法架构的对接。

---

## 二、 资产自包含镜像（Art & Assets）

所有在演示关卡 `L_HB_Showcase` 中使用的静态网格、材质与骨骼角色资产均已通过官方原生 AssetTools 完整复制到插件内部，并完成了全关卡重定向。

### 1. 静态网格镜像清单 (`/HomelandBuilder/Art/Meshes/`)
| 原外部资产路径 | 插件自包含镜像路径 | 用途 |
|---|---|---|
| `/GASP/GASP/Props/Meshes/Box` | `/HomelandBuilder/Art/Meshes/SM_HB_Box` | 建造区/模板区测试木箱 |
| `/GASP/GASP/Props/Meshes/Barrel` | `/HomelandBuilder/Art/Meshes/SM_HB_Barrel` | 建造区木桶装饰 |
| `/Game/StylizedKitchen/Meshes/SM_TableMin` | `/HomelandBuilder/Art/Meshes/SM_HB_TableMin` | 建造台/规划台桌面构件 |
| `/Game/StylizedKitchen/Meshes/SM_FlowerPot_01~07` | `/HomelandBuilder/Art/Meshes/SM_HB_FlowerPot_01~07` | 展台绿化与景观花盆 |
| `/Game/StylizedKitchen/Meshes/SM_Kitchen` | `/HomelandBuilder/Art/Meshes/SM_HB_Kitchen` | 农耕区土壤示意台面 |
| `/Game/StylizedKitchen/Meshes/SM_Shower_Curtain` | `/HomelandBuilder/Art/Meshes/SM_HB_Shower_Curtain` | 模板竣工完成品演示构件 |
| `/Game/LevelPrototyping/Interactable/Door/Meshes/SM_DoorFrame_Edge` | `/HomelandBuilder/Art/Meshes/SM_HB_DoorFrame_Edge` | 模板施工中状态演示构件 |

### 2. 材质镜像清单 (`/HomelandBuilder/Art/Materials/`)
| 原外部材质路径 | 插件自包含镜像路径 | 应用对象 |
|---|---|---|
| `/GASP/GASPExtras/LevelPrototyping/Materials/MI_Grid_WorldAligned` | `/HomelandBuilder/Art/Materials/MI_HB_Grid_WorldAligned` | 关卡世界对齐网格主地面 |
| `/GASP/GASPExtras/LevelPrototyping/Materials/MI_Solid_Blue` | `/HomelandBuilder/Art/Materials/MI_HB_Solid_Blue` | 自由建造区科技蓝底座 |
| `/Game/StylizedKitchen/Materials/MI_Bathroom_Floor_Tiles` | `/HomelandBuilder/Art/Materials/MI_HB_Bathroom_Floor_Tiles` | 中央观展大道高级地砖 |
| `/Game/StylizedKitchen/Materials/MI_Grass` | `/HomelandBuilder/Art/Materials/MI_HB_Grass` | 农耕展区草地底座 |
| `/Game/StylizedKitchen/Materials/MI_CounterTop_A` | `/HomelandBuilder/Art/Materials/MI_HB_CounterTop_A` | 模板区大理石展台与迎宾屏风 |

### 3. 角色与动画镜像清单 (`/HomelandBuilder/Art/Characters/`)
| 资产类型 | 插件自包含路径 | 说明 |
|---|---|---|
| 骨骼网格体 (SkeletalMesh) | `/HomelandBuilder/Art/Characters/SK_HB_Mannequin` | 纯净官方小白人模型 |
| 动画蓝图 (AnimBlueprint) | `/HomelandBuilder/Art/Characters/ABP_HB_Character` | 基础第三人称走跑跳动画状态机 |

---

## 三、 演示专用的 GameFolder 体系

在 `/HomelandBuilder/Game/` 下建立了三个核心资产：

```
Plugins/HomelandBuilder/Content/Game/
├── BP_HB_DemoGM         (AGameModeBase 派生，演示专用游戏模式)
├── BP_HB_DemoPC         (APlayerController 派生，演示专用控制器)
└── BP_HB_DemoCharacter  (ACharacter 派生，官方标准第三人称演示角色)
```

### 1. BP_HB_DemoGM 配置
- **父类**：`AGameModeBase`（纯原生，无工程依赖）
- **DefaultPawnClass**：`/HomelandBuilder/Game/BP_HB_DemoCharacter.BP_HB_DemoCharacter_C`
- **PlayerControllerClass**：`/HomelandBuilder/Game/BP_HB_DemoPC.BP_HB_DemoPC_C`

### 2. BP_HB_DemoCharacter 交互能力
- **移动与视角**：WASD 移动，鼠标控制摄像机俯仰与水平旋转，空格键跳跃；
- **交互逻辑（按 F 键）**：
  - 角色蓝图事件图表包含原生的 `F` 按键事件；
  - 按下 `F` 时，角色直接获取 `UHB_BuildModeSubsystem`（本地玩家子系统），调用 `StartBuildSession(nullptr)` 启动建造模式；
  - 屏幕打印友好调试提示：`[HomelandBuilder Demo] Key F pressed: Launching Build Session...`。
- **与工作台交互**：关卡中的 `BP_HB_BuildStation`（AHB_BuildStationActor）继承了 `IHB_InteractableTarget`，任何外部交互插件（如 ExampleInteraction 或 GAS）只需调用其 `ExecuteInteraction` 即可无缝触发同样流程。

### 3. 快速替换指南（第三方项目接入）
如果第三方项目需要接入自己的角色或游戏模式：
- **方案 A（最快）：只换角色**
  - 打开 `BP_HB_DemoGM`，将 `DefaultPawnClass` 改为项目自己的角色蓝图；
  - 在项目角色的交互事件（或按键事件）中添加节点：`Get HB Build Mode Subsystem -> StartBuildSession` 即可。
- **方案 B：全盘替换**
  - 在 WorldSettings 中将 GameMode Override 直接换成项目自有的 GameMode；
  - HomelandBuilder 的所有子系统（`UHB_BuildModeSubsystem`、`UHB_BuildAuthorityService`、`UHB_ParcelRegistry` 等）均为引擎原生 Subsystem，开箱自动注册生效，无需任何手动注入。

---

## 四、 资产依赖审计（Asset Dependency Audit）

对关卡 `/HomelandBuilder/Maps/L_HB_Showcase` 进行完整的依赖关系递归分析，结果如下：

```json
{
  "total_dependencies": 34,
  "external_project_dependencies": 0,
  "dependencies": [
    "/Script/NavigationSystem",
    "/Engine/BasicShapes/Cube",
    "/Engine/BasicShapes/Plane",
    "/Engine/EngineMaterials/WorldGridMaterial",
    "/Engine/EditorResources/LightIcons/S_LightError",
    "/Script/HomelandBuilder",
    "/HomelandBuilder/Blueprints/Blueprints/BP_TestParcelRuntimeActor",
    "/HomelandBuilder/Blueprints/BP_HB_BuildStation",
    "/HomelandBuilder/Templates/BP_HBT_TemplateParcel",
    "/HomelandBuilder/Definitions/BP_HB_TestChair",
    "/HomelandBuilder/Definitions/Cube2",
    "/HomelandBuilder/Farm/BP_HBF_TestSoilActor",
    "/HomelandBuilder/Templates/BP_testCompleteActor",
    "/HomelandBuilder/Templates/BP_testConstructionStageActor",
    "/HomelandBuilder/Farm/Plant/BP_HBF_Crop_Carrot",
    "/HomelandBuilder/Farm/Plant/BP_HBF_TestPlant",
    "/HomelandBuilder/Art/Meshes/SM_HB_Box",
    "/HomelandBuilder/Art/Meshes/SM_HB_Barrel",
    "/HomelandBuilder/Art/Meshes/SM_HB_TableMin",
    "/HomelandBuilder/Art/Meshes/SM_HB_FlowerPot_01",
    "/HomelandBuilder/Art/Meshes/SM_HB_FlowerPot_02",
    "/HomelandBuilder/Art/Meshes/SM_HB_FlowerPot_03",
    "/HomelandBuilder/Art/Meshes/SM_HB_FlowerPot_04",
    "/HomelandBuilder/Art/Meshes/SM_HB_FlowerPot_05",
    "/HomelandBuilder/Art/Meshes/SM_HB_FlowerPot_07",
    "/HomelandBuilder/Art/Meshes/SM_HB_Kitchen",
    "/HomelandBuilder/Art/Meshes/SM_HB_Shower_Curtain",
    "/HomelandBuilder/Art/Meshes/SM_HB_DoorFrame_Edge",
    "/HomelandBuilder/Art/Materials/MI_HB_Grid_WorldAligned",
    "/HomelandBuilder/Art/Materials/MI_HB_Solid_Blue",
    "/HomelandBuilder/Art/Materials/MI_HB_Bathroom_Floor_Tiles",
    "/HomelandBuilder/Art/Materials/MI_HB_Grass",
    "/HomelandBuilder/Art/Materials/MI_HB_CounterTop_A",
    "/HomelandBuilder/Game/BP_HB_DemoGM"
  ]
}
```

**审计结论**：
- **外部项目依赖项：0 项**；
- 关卡完全自包含在 `/Engine/` 与 `/HomelandBuilder/` 命名空间之内。

---

## 五、 PIE 冒烟测试验证记录

- **测试关卡**：`/HomelandBuilder/Maps/L_HB_Showcase`
- **Session ID**：`pie_smoke_1_064308`
- **持续时间**：3.02 秒真实运行帧
- **运行时身份捕获**：
  - 生成 Pawn：`BP_HB_DemoCharacter_C_0`
  - 使用骨骼组件：`CharacterMesh0`
  - 绑定动画蓝图：`/HomelandBuilder/Art/Characters/ABP_HB_Character.ABP_HB_Character_C`
- **运行质量统计**：
  - Blueprint Runtime Error：`0`
  - Accessed None：`0`
  - 警告与错误：`0`
  - 判定结果：**`ok: true (PASSED)`**
