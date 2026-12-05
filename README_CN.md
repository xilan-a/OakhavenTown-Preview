[English](README.md) | **简体中文**

# OakhavenTown Preview — Living Tavern World & Embodied LLM Agent Architecture (UE 5.9)

> **Public Engineering Showcase** · Unreal Engine 5.9 · C++20 · Server-Authoritative Multiplayer · Embodied Multi-Agent Simulation · 12 Modular Plugins

**OakhavenTown（橡木港）** 是一个基于 **Unreal Engine 5.9** 开发的开源架构预览与工程展示仓库，核心探索 **「酒馆经营 + 活态小镇生态 + 具身 LLM 多智能体（Embodied Game Agent）」** 的自下而上涌现式游戏架构。

本仓库聚焦**完全自研的 C++ 源码、模块化插件架构文档与实时运行截图**，供技术评审、架构交流与作品集预览使用。

---

## 🎯 项目初衷（Why OakhavenTown?）

传统 RPG 小镇与经营游戏里的 NPC 往往依赖自上而下的定时剧本与固定状态机——台词虽然丰富，却无法真正理解世界状态，也容易出现“口头答应交易但钱货未动”的割裂感。

**OakhavenTown** 试图用一套**世界观无关、服务端权威、先验真后发言**的具身认知架构解决这一问题：

1. **拒绝自上而下的定时剧本**：NPC 的每一次揽客、议价、借用工位、报案、传播传闻或自卫反击，都源于其真实的生理/经济属性（`SimGAS`）、有向社会关系网、主观情景记忆与环境感知。
2. **先验真、后发言的 ReAct 工具闭环**：NPC 通过完整的原生 MCP Toolset Schema 先调用只读 `Read` 工具查明事实，再调用权威 `Write/Execute` 工具改变游戏世界，待 C++ 网关返回真实执行结果后才生成台词与行动。
3. **三层解耦具身架构**：将**战略推理（ReAct）**、**战术规划（Replanning HTN + 一等任务图）**与**物理执行（6 态纯物理 StateTree）**彻底分层，兼顾开放智能与帧级运行稳定性。
4. **12 插件零硬耦合架构**：围绕酒馆、战斗、库存、交互、建造、农耕、天气热力学、对话任务、世界地图、图鉴、联机框架、棋牌小游戏与具身 AI，形成 12 个可独立剔除、遵循统一六边形端口与双核配置规范的 UE 5.9 C++ 插件。

---

## 📸 OakhavenTown 实机与场景截图（Screenshots）

> [!NOTE]
> **早期开发阶段说明（Work-in-Progress）**：本项目目前仍处于早期开发阶段，`OakhavenTown` 中尚未接入全部玩法与插件系统，当前 UI 也暂未进行深度美术与交互打磨。以下截图仅反映当前工程阶段进展，不代表最终品质。

### 城镇风光与动态天气（`L_OakhavenTown`）

### 1. 橡木港海湾码头、渔船与山城全景（`L_OakhavenTown` · 晴朗白昼）
碧蓝海湾、木栈渔船码头、海港市集与通往上城广场与山顶风车的立体地形层次：

![OakhavenTown Harbor & Overview](docs/images/oakhaven_harbor_overview.png)

### 2. 山顶可进入式开放风车磨坊（`Oakhaven_SM_Mill_Open` · 金色日落）
金色夕阳云霞与暖色门灯映照下的山顶地标，支持开合门交互、室内石磨坊工位、阁楼储物箱与旋转风叶：

![OakhavenTown Hilltop Windmill Sunset](docs/images/oakhaven_hilltop_windmill.png)

### 3. 上城市集喷泉广场（`UDSController` · 暴雨天气）
动态暴雨下的上城喷泉广场，清晰呈现斜落雨丝、石板地与喷泉边缘的雨滴溅射粒子、潮湿反光地面以及雨雾中透出暖光的镇民屋窗：

![OakhavenTown Market Plaza Rainstorm](docs/images/oakhaven_market_street.png)

### PIE 实机探索与昼夜变化

### 4. 第三人称城镇探索、实时 HUD 与 NPC 状态铭牌（`L_OakhavenTown` · 晴朗白昼）
第三人称穿行上城市集广场并远眺山顶风车，同屏展示顶部地标罗盘、小地图、快捷栏、实时体感温度/饱食度状态以及世界空间 NPC 状态铭牌（如「酒馆牌友·汤姆 · 常驻牌客 · 平静」）：

![OakhavenTown Gameplay & HUD](docs/images/oakhaven_gameplay_town_hud.jpg)

### 5. 魔菇海湾泻湖夜间探索（`UDSController` · 星空之夜）
夜间第三人称穿行荧光魔菇林与发光水晶群，展示动态星空昼夜循环、发光柳树景观与实时生存状态 HUD：

![OakhavenTown Mushroom Lagoon Night](docs/images/oakhaven_mushroom_lagoon_night.jpg)

### 6. 实机雷雨闪电瞬间（`UDSController` · PIE 实机）
上城喷泉广场 PIE 实机雷雨天气中抓拍的闪电光照瞬间，强光瞬间照亮山顶风车、市集摊位、发光喷泉与满屏斜落雨丝，同屏保留完整实时生存 HUD：

![OakhavenTown Lightning Rainstorm HUD](docs/images/oakhaven_lightning_rainstorm_hud.jpg)

### 核心玩法 UI 演示

### 7. 双栏储物箱・背包・装备栏与生存状态 HUD（`NormalInventory` · `UDSController` · `CoreGAS`）
实机展示容器储物箱与玩家背包双栏交互、分类筛选与一键整理、种田/采集全套工具（镐、斧、镰刀、锄头、水壶、钓竿）、主副手装备槽、快捷栏、小地图、顶部罗盘以及实时温度/淋湿/饱食度生存面板：

![OakhavenTown Inventory & Survival HUD](docs/images/oakhaven_inventory_survival_hud.jpg)

### 8. 全岛交互式世界地图与动态 POI 追踪系统（`GeneralWorldMap`）
完整呈现橡木港全岛地形与核心地标（西北渔港码头、橡木港家园 H12、风车山丘、城镇喷泉市集、魔菇海湾泻湖），支持左侧图例筛选、缩放平移、右键自定义标记与双击快速传送：

![OakhavenTown World Map & POI](docs/images/oakhaven_world_map_poi.jpg)

### 具身 LLM 多智能体沙盒（`EmbodiedGameAgent`）

> [!NOTE]
> `EmbodiedGameAgent`（`EGA`）目前仍处于早期开发、调试与持续优化阶段，以下沙盒场景、对话界面与智能体表现均为阶段性原型，不代表最终品质。

### 9. EGA 微型城镇空间拓扑与 SmartObject 布局（`L_EGA_MicroTown`）
用于具身多智能体沙盒测试的紧凑城镇布局（酒馆、铁匠铺、旅店、广场水井、市集摊位与公告栏）：

![OakhavenTown MicroTown Layout](docs/images/oakhaven_microtown_layout.png)

### 10. 具身 LLM 酒馆 NPC 实时自由对话（`EmbodiedGameAgent` · PIE 实机）
在 `L_EGA_MicroTown` 中与酒馆常客**醉汉布拉姆**展开无剧本 LLM 自由对话：顶部实时展示情绪与状态机遥测（`情绪: 愤怒 | LOD0 焦点对话 | State_ActiveDialogue | 敬重/恐惧/厌恶`）、支持底部自由发言与左侧 `Shift+1/2/3` 动态情境选项/买卖委托，背景中酒馆掌柜**老汤姆**正自主在灶台备餐：

![OakhavenTown Embodied LLM Tavern Dialogue](docs/images/oakhaven_ega_tavern_dialogue.jpg)

---

## 🏗️ 核心架构总览（Architecture）

### 1. 酒馆 + 活态小镇 + EGA 具身 LLM Agent 认知闭环

```mermaid
flowchart TD
    Player["玩家 / 联机客户端 (Server-Authoritative)"]
    Town["OakhavenTown 活态世界\n(酒馆 / 铁匠铺 / 旅店 / 公告栏 / 牌桌 / 采集)"]

    subgraph EGA["EmbodiedGameAgent (三层解耦具身认知架构)"]
        S1["System 1 快速评估 / 向量检索\n(潜台词 / 情绪 / 相关性门控)"]
        S2["System 2 战略层 ReAct 脑\n(交互脑 <=5步 · 自主规划脑 <=3步)"]
        HTN["战术层 Replanning HTN\n(一等公民 FEGA_AgentTask + C++ 不变量哨兵)"]
        ST["物理神经层 ST_EGA_NPCMaster\n(6态纯物理 StateTree: 昏迷/战斗/对话/思考/执行/日常)"]
        Fog["三层主观认知账本 (Anti-Omniscience)\n静态常识 · 视距内亲眼观测 · 按Trust折算传闻"]
        Contract["双轨契约与防伪核销\nFEGA_BilateralProposal + WorldActionReceipt"]
        Toolset["原生 ToolsetRegistry (三层正交 MCP 工具集)\nTier1 公民基础 · Tier2 职业裁剪 · Tier3 SmartObject热挂载"]
    end

    subgraph SimGAS["CoreGAS / SimGAS 社会仿真底座"]
        Rel["统一有向社会关系网\n(Affinity / Trust / Fear / DebtCoins + 惰性衰减)"]
        Attr["生理与经济属性\n(体力 / 饥饿 / 体温 / 资金 / 昏迷态平权)"]
    end

    Player <-->|"对话 / 双边签字 / 交互"| Town
    Town -->|"感官转译 (视距/遮挡过滤)"| Fog
    Fog --> S1 --> S2
    S2 <-->|"Read 验真 / Write 权威执行"| Toolset
    Toolset --> Contract
    Contract -->|"原子回执核销"| Town
    S2 -->|"提交/修订任务图"| HTN
    HTN -->|"物理导航/占用/对话动作"| ST
    ST -->|"具身表现与世界状态变更"| Town
    Toolset <-->|"IEGA_SocialGraphPort"| Rel
    Town <-->|"状态驱动与阈值唤醒"| Attr
    Attr -->|"生理/经济动机唤醒"| S2
```

### 2. 12 自研插件零硬耦合拓扑（Hexagonal Ports & Dual-Core Settings）

所有业务插件之间**严禁直接互相引用**，遵循统一的 **A~E 五分剥离拓扑**（`Runtime` / `Tests` / `Editor` / `Level`）与 **双核配置中枢**（`U<P>_DeveloperSettings` + `U<P>_ConfigDataAsset`）：

```mermaid
flowchart LR
    subgraph Host["业务场景层 (OakhavenTown)"]
        OT["OakhavenTown Module\n小镇导演 / 主权工具处理器 / 生存采集 / 棋牌桌 / 集成测试"]
    end

    subgraph Core["AI 与社会模拟核心"]
        EGA["EmbodiedGameAgent\n具身认知 / MCP Toolsets / 记忆"]
        CGAS["CoreGAS + SimGAS\nGAS 属性技能 / 社会关系图"]
        SDQ["SimpleDialogue_Quest\n对话树 / 动态任务板"]
    end

    subgraph Gameplay["生存・经营・交互・联机生态"]
        NI["NormalInventory\n物品 / 容器 / 装备"]
        EI["ExampleInteraction\n统一交互检测与提示"]
        HB["HomelandBuilder\n建造 / 农耕 / 模板订单"]
        UDSC["UDSController\n时钟 / 气候 / 热力学"]
        CCB["CoreCombat\n弹道 / 延迟补偿 / 手感"]
        GWM["GeneralWorldMap\n世界地图 / 罗盘 / POI"]
        OC["OmniCodex\n图鉴解锁与展示"]
        MNA["MultiNetArch\n联机大厅 / 身份 / 投票"]
        MGC["MiniGameCollection\n棋牌席位与结算框架"]
    end

    OT --> EGA
    OT --> CGAS
    OT --> NI
    OT --> EI
    OT --> HB
    OT --> UDSC
    OT --> GWM
    OT --> MGC
```

---

## 📂 仓库目录与源码导航（Repository Structure）

本仓库包含 **1 个小镇展示主模块 + 12 个完全自研 UE 5.9 插件的完整 C++ 源码与架构文档**（共 2,050+ 个源码/文档文件）：

### 1. OakhavenTown 核心模块
- [`Source/OakhavenTown/`](Source/OakhavenTown/)
  - **AI 城镇导演与主权网关**：[`CB_EGATownDirectorWorldSubsystem.h`](Source/OakhavenTown/Public/Subsystems/CB_EGATownDirectorWorldSubsystem.h)、[`CB_EGAWorldSovereigntyToolHandler.h`](Source/OakhavenTown/Public/Subsystems/CB_EGAWorldSovereigntyToolHandler.h)
  - **小镇角色与交互**：[`CB_EGATownNPCCharacter.h`](Source/OakhavenTown/Public/Actors/CB_EGATownNPCCharacter.h)、[`CB_EGAPlayerSessionComponent.h`](Source/OakhavenTown/Public/Components/CB_EGAPlayerSessionComponent.h)、[`CB_EGADialogueInteractableComponent.h`](Source/OakhavenTown/Public/Components/CB_EGADialogueInteractableComponent.h)
  - **生存采集与智能家具**：[`C_ChoppableTreeSubsystem.h`](Source/OakhavenTown/Public/Subsystems/C_ChoppableTreeSubsystem.h)、[`C_MineableRockSubsystem.h`](Source/OakhavenTown/Public/Subsystems/C_MineableRockSubsystem.h)、[`C_SmartFurnitureActors.h`](Source/OakhavenTown/Public/Actors/C_SmartFurnitureActors.h)、[`SOakhavenNoticeBoardOverlay.h`](Source/OakhavenTown/Public/UI/SOakhavenNoticeBoardOverlay.h)
  - **酒馆棋牌桌系统**：[`C_CardGameTableActor.h`](Source/OakhavenTown/Public/Actors/C_CardGameTableActor.h)、[`C_CardGameDDZMode.h`](Source/OakhavenTown/Public/Solvers/C_CardGameDDZMode.h)、[`C_CardGameDDZBotSolver.h`](Source/OakhavenTown/Public/Solvers/C_CardGameDDZBotSolver.h)
  - **自动化集成测试**：[`C_EGAV2LivingWorldIntegrationTests.cpp`](Source/OakhavenTown/Private/Tests/C_EGAV2LivingWorldIntegrationTests.cpp)、[`C_MicroTownGameplayAuditSimTest.cpp`](Source/OakhavenTown/Private/Tests/C_MicroTownGameplayAuditSimTest.cpp)、[`C_OakhavenSurvivalTests.cpp`](Source/OakhavenTown/Private/Tests/C_OakhavenSurvivalTests.cpp)

### 2. 12 个自研 UE 5.9 插件（含完整 `Source/` 与 `ARCHITECTURE.md`）

| 插件 | 核心职责 | 架构文档 | 源码目录 |
|---|---|---|---|
| **EmbodiedGameAgent** (`EGA`) | 具身 LLM 多智能体框架：ReAct + Replanning HTN + 6 态 StateTree、原生 MCP ToolsetRegistry、防透视认知账本、双边契约与回执核销、SQLite 情景记忆 | [ARCHITECTURE.md](Plugins/EmbodiedGameAgent/ARCHITECTURE.md) | [Source/](Plugins/EmbodiedGameAgent/Source/) |
| **CoreGAS** (`CGAS`/`SGAS`) | GAS 扩展 + SimGAS 社会模拟底座：统一有向关系图、生理/经济属性、离线模拟与跨插件时间源 | [ARCHITECTURE.md](Plugins/CoreGAS/ARCHITECTURE.md) | [Source/](Plugins/CoreGAS/Source/) |
| **CoreCombat** (`CCB`) | 服务端权威战斗框架：弹道/命中区域、延迟补偿、近战窗口、格挡招架、受击反馈与手感解算器 | [ARCHITECTURE.md](Plugins/CoreCombat/ARCHITECTURE.md) | [Source/](Plugins/CoreCombat/Source/) |
| **NormalInventory** (`NI`) | 模块化联机库存系统：原子交易、容器持久化、装备视觉、便携背包与分层存档 | [ARCHITECTURE.md](Plugins/NormalInventory/ARCHITECTURE.md) | [Source/](Plugins/NormalInventory/Source/) |
| **ExampleInteraction** (`EI`) | 统一交互框架：近距离/射线聚焦仲裁、长按/点按交互与多源 UI 提示协调 | [ARCHITECTURE.md](Plugins/ExampleInteraction/ARCHITECTURE.md) | [Source/](Plugins/ExampleInteraction/Source/) |
| **HomelandBuilder** (`HB`/`HBF`/`HBT`) | 家园建造与农耕框架：俯视建造会话、权威网格吸附、地块注册、作物生长与蓝图模板订单 | [ARCHITECTURE.md](Plugins/HomelandBuilder/ARCHITECTURE.md) | [Source/](Plugins/HomelandBuilder/Source/) |
| **UDSController** (`UDSC`) | 权威时钟・气候与热力学控制层：昼夜循环、局部热源、体感温度与湿冷/中暑解算 | [ARCHITECTURE.md](Plugins/UDSController/ARCHITECTURE.md) | [Source/](Plugins/UDSController/Source/) |
| **SimpleDialogue_Quest** (`SDQ`) | 叙事对话与动态任务板系统：多分支对话解析、玩家/世界双轨任务与事件转发 | [ARCHITECTURE.md](Plugins/SimpleDialogue_Quest/ARCHITECTURE.md) | [Source/](Plugins/SimpleDialogue_Quest/Source/) |
| **GeneralWorldMap** (`GWM`) | 通用世界地图与导航罗盘：动态 NPC/任务 POI 追踪、缩放平移与快速传送 | [ARCHITECTURE.md](Plugins/GeneralWorldMap/ARCHITECTURE.md) | [Source/](Plugins/GeneralWorldMap/Source/) |
| **OmniCodex** (`OC`) | 跨系统通用图鉴框架：网络同步解锁计数、条目元数据与 3D 预览舞台 | [ARCHITECTURE.md](Plugins/OmniCodex/ARCHITECTURE.md) | [Source/](Plugins/OmniCodex/Source/) |
| **MultiNetArch** (`MNA`) | 多人联机架构层：稳定玩家身份、大厅状态机、聊天同步、投票与计分板 | [ARCHITECTURE.md](Plugins/MultiNetArch/ARCHITECTURE.md) | [Source/](Plugins/MultiNetArch/Source/) |
| **MiniGameCollection** (`MGC`) | 嵌入式小游戏框架：房间/席位管理、棋牌规则解算器、Bot AI 与跨图幂等结算 | [ARCHITECTURE.md](Plugins/MiniGameCollection/ARCHITECTURE.md) | [Source/](Plugins/MiniGameCollection/Source/) |

---

## 🔒 版权与资产说明（Notice & Disclaimer）

- **纯自研源码公开展示**：本仓库仅收录完全自研的 Unreal Engine 5.9 C++ 源码（`Source/OakhavenTown` 与上述 12 个自研插件）、架构设计文档与实机截图，**不包含**任何第三方商业/Fab/Marketplace 美术资产（`.uasset` / `.umap` / 贴图 / 模型 / 音效）、第三方引擎插件源码（如 GASP / Ultra Dynamic Sky）或本地私密配置文件与 API 密钥。
- **无法直接双击运行工程**：由于刻意剥离了第三方美术资产包与主工程私有资源，本仓库用于**代码阅读、架构审阅与技术展示**，不作为可直接编译打包的完整游戏分发包。
- **版权声明**：除另有说明外，本仓库中所有自研源码、架构设计与文档均保留所有权利（All Rights Reserved），仅限公开阅览与技术评审用途。
