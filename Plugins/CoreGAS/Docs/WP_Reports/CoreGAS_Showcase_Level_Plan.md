# CoreGAS 官方演示关卡全案规划文档 (L_CoreGAS_Showcase)

> **文档版本**：v1.0  
> **关卡路径**：`/CoreGAS/Maps/L_CoreGAS_Showcase`  
> **物理路径**：`Plugins/CoreGAS/Content/Maps/L_CoreGAS_Showcase.umap`  
> **设计基准**：严格参照 Unreal Engine 官方 Content Examples 展台规范与工业级分发展陈体验

---

## 一、 设计目标与用户体验旅程

### 1. 核心定位
任何虚幻引擎开发者或团队在引入 `CoreGAS` 插件后，只需在编辑器中打开 `L_CoreGAS_Showcase` 关卡并点击运行（PIE），即可：
1. **直观理解双层架构**：亲眼看到轻量 SimGAS（万级高并发）与原生 Full GAS（主角/近战高精度）的共存与无损互转；
2. **零门槛上手与交互**：每个展台配有清晰的 3D 说明面板、操作指示按钮（按 E/F 交互）与动态状态可视化反馈；
3. **清晰的代码与资产指引**：展板标明对应的 C++ 类、DataAsset 资产路径及 StateTree 任务节点，便于开发者“按图索骥”。

### 2. 空间布局与动线设计（Content Examples 经典回廊式）
整个展厅沿“中央指引大道”两侧展开，采用模块化展台（Podium）设计，地面带流光引导线与展台发光边界：

```
               [入口出发点: 1.0 欢迎大厅 & 双层架构全景图]
                                  │
         ┌────────────────────────┴────────────────────────┐
         │                                                 │
[展区 1: Sim 位图标签与属性]                     [展区 2: 阈值驱动与迟滞防抖]
   • 1.1 64位掩码微秒匹配                            • 2.1 属性跨越自动触发 Tag
   • 1.2 TagRegistry 统一注册                        • 2.2 Hysteresis 迟滞防抖
   • 1.3 StatRegistry 数据驱动                       • 2.3 实时扣血/加血交互台
         │                                                 │
[展区 3: 高并发调度与模拟 LOD]                   [展区 4: 动态晋升与降级 (WP5.4)]
   • 3.1 视距 LOD0/LOD1/LOD2 阵列                    • 4.1 靠近无损晋升 Full GAS
   • 3.2 WP5.1 事件驱动最小堆唤醒                    • 4.2 脱战降级回 SimGAS
   • 3.3 WP5.2 锚点瞬时惰性求值                      • 4.3 StateTree 节点控制演示
         │                                                 │
[展区 5: 网络外推与平滑 (WP5.6)]                 [展区 6: Full GAS 异步任务]
   • 5.1 锚点快照低频广播                            • 6.1 PlayMontageAndWaitForEvent
   • 5.2 客户端纯外推 60fps 丝滑血条                 • 6.2 WaitTargetDataWithTrace 射线
         │                                                 │
         └────────────────────────┬────────────────────────┘
                                  │
             [展区 7: 模块化存档恢复系统 (Save & Restore)]
                • 7.1 一键序列化全场 Sim/Full 状态
                • 7.2 场景被修改后一键热恢复与容错
```

---

## 二、 七大功能展区详细规划

### 1.0 欢迎大厅：CoreGAS 双层架构全景展厅
- **展台元素**：
  - 巨大全息说明墙（3D TextRender + 架构图平面）：
    - 阐释 **SimGAS (AM 模块)**：位图掩码 + 浮点属性 + 零 ASC 内存开销，服务于 10,000+ 离散 NPC；
    - 阐释 **Full GAS (CM 模块)**：Epic 原生 ASC + GameplayAbility + AttributeSet，服务于玩家与近战核心交互；
    - 强调 **单向依赖原则 (AM ↛ CM)**：保证底层架构高内聚低耦合。
  - 玩家出生点（PlayerStart）：面向主展台。

---

### 2.0 展区 1：SimGAS 极速位图标签与属性系统 (Sim Tag Masks & Attributes)
- **展台编号**：`1.1`, `1.2`, `1.3`
- **展示内容**：
  - **1.1 位图掩码匹配**：展板显示 64-bit 二进制动态变换，展示包含（HasTag）、匹配任意（MatchesAny）、匹配全部（MatchesAll）的微秒级位运算开销对比；
  - **1.2 TagRegistry 资产**：展板指向 `/CoreGAS/SimGAS/Registry/DA_SGAS_TagRegistry_Default`，演示 GameplayTag 与单调递增位索引的显式绑定；
  - **1.3 StatRegistry 属性资产**：展板指向 `/CoreGAS/SimGAS/Registry/DA_SGAS_StatRegistry_Default`，演示数据驱动属性（Health, Hunger, Energy）的定义与资产化。
- **互动机制**：
  - 提供 3 个交互开关，玩家触发可对测试 NPC 施加或清除特定 Sim 标签，NPC 头顶的 3D Debug 标识实时变色刷新。

---

### 3.0 展区 2：阈值驱动与迟滞防抖触发系统 (Hysteresis & Threshold Rules)
- **展台编号**：`2.1`, `2.2`
- **展示内容**：
  - **阈值规则自动触发**：当生命值低于 30% 时，底层系统自动原子追加 `Sim.State.Injured` 标签，无需高层轮询；
  - **迟滞防抖（Hysteresis）**：设置 LowThreshold = 30%，HighThreshold = 50%。血量降至 30% 激活受伤状态，但必须回血超过 50% 才会解除，彻底杜绝临界值反复震荡。
- **互动机制**：
  - 展台放置两个交互按钮：【伤害 -20 HP】与【治疗 +20 HP】；
  - 观察测试 NPC 随着 HP 的变动，头顶状态标签何时点亮、何时因迟滞防抖保持稳定。

---

### 4.0 展区 3：大规模并发调度机制 (WP5.1 最小堆 & WP5.3 视距模拟 LOD)
- **展台编号**：`3.1`, `3.2`
- **展示内容**：
  - **视距模拟 LOD 分级**：
    - `LOD0`（<30m）：全频 Tick，反应最高精度；
    - `LOD1`（30m~100m）：3 轮切片计算一次，节省 66% CPU；
    - `LOD2`（>100m）：完全退出切片池，仅依赖最小堆事件唤醒。
  - **WP5.1 最小堆与 WP5.2 锚点惰性求值**：展示属性如何通过 $Value = AnchorValue + Rate \times \Delta t$ 瞬时数学推导，并在预测穿越阈值时精准入堆唤醒。
- **互动机制**：
  - 纵向排布一列测试 NPC 阵列，玩家靠近与后退时，NPC 头顶的 3D 文字实时显示其当前所在的 LOD 级别（绿色 LOD0、黄色 LOD1、灰色 LOD2）。

---

### 5.0 展区 4：动态晋升与降级 (WP5.4 Sim ↔ Full GAS & StateTree 驱动)
- **展台编号**：`4.1`, `4.2`
- **展示内容**：
  - **形态升降级流程**：
    - Sim 状态：纯 NPCComponent，无 ASC，无技能开销；
    - 晋升触发：调用 `CGAS_CharacterInitializer::PromoteSimToFull`，属性与标签无损同步至 AttributeSet 与 ASC；
    - 降级触发：调用 `DemoteFullToSim`，状态写回并释放战斗资源。
  - **StateTree 任务支持**：展示 `UCGAS_StateTreePromotionLibrary` 在行为树或 StateTree 状态流转中的零代码嵌入。
- **互动机制**：
  - 展台设有【战斗区域 (Trigger Zone)】：
    - 玩家踏入光圈时，NPC 瞬间触发晋升，脚底升起 Full GAS 能量光环，释放防御技能；
    - 玩家退出光圈后，NPC 5 秒后自动平稳降级为 SimGAS 形态，能量光环收回。

---

### 6.0 展区 5：网络复制与客户端外推 (WP5.6 Client Extrapolation)
- **展台编号**：`5.1`
- **展示内容**：
  - **低带宽高性能同步**：服务端仅在锚点或变化率改变时发送一次 `FSGAS_ExtrapolatedStat`，客户端在本地以 60fps 实时纯数学推导，极大节约多人网络下 NPC 属性复制带宽。
- **互动机制**：
  - 展台模拟一个属性持续匀速下降（如耐力消耗）的 NPC，对比“传统服务端每帧广播”与“CoreGAS 锚点外推”的网络包频率与平滑度。

---

### 7.0 展区 6：Full GAS 异步任务与技能工作台 (Tasks & Gameplay Abilities)
- **展台编号**：`6.1`, `6.2`
- **展示内容**：
  - **`PlayMontageAndWaitForEvent`**：展示安全的前置委托绑定、动画播放与 GameplayEvent 异步等待；
  - **`WaitTargetDataWithTrace`**：展示客户端射线预测瞄准与服务端空间边界合法性校验。
- **互动机制**：
  - 提供攻击交互桩，玩家可点击释放技能，触发带有目标检测与蒙太奇事件等待的完整连招。

---

### 8.0 展区 7：模块化存档恢复系统 (SaveGame & Restorer)
- **展台编号**：`7.1`
- **展示内容**：
  - **`UCGAS_SaveGame` 与 `UCGAS_SaveRestoreSubsystem`**：
    - 一键序列化：自动收集场景中全部 Sim NPC 位图标签、属性快照及 Full GAS 动态状态；
    - 容错反序列化：即便配置更新，也能跳过废弃 Tag 并无损装载有效数据。
- **互动机制**：
  - 设有两个控制台：【快速保存快照 (Save)】与【快速还原状态 (Load)】；
  - 玩家随意修改展区 NPC 状态后，点击 Load 瞬间恢复初始快照。

---

## 三、 演示关卡配套资产与构建清单

| 资产类型 | 资产路径 | 作用描述 |
| :--- | :--- | :--- |
| **关卡主资产** | `/CoreGAS/Maps/L_CoreGAS_Showcase` | 演示关卡主体 |
| **展台地基 BP** | `/CoreGAS/Showcase/BP_Showcase_Podium` | 标准化展示底座，具备发光边缘与标题 TextRender |
| **交互控制台 BP** | `/CoreGAS/Showcase/BP_Showcase_Console` | 带按键提示、音效与交互事件触发器的控制台 |
| **展示指示面板 BP** | `/CoreGAS/Showcase/BP_Showcase_InfoBoard` | 3D TextRender 说明板（编号、功能、操作说明） |
| **区域触发光圈 BP** | `/CoreGAS/Showcase/BP_Showcase_TriggerZone` | 踏入/离开触发晋升与状态变迁的视觉光圈 |
| **演示 NPC 蓝图** | `/CoreGAS/Showcase/BP_Showcase_NPC` | 派生自 `ACGAS_NPCCharacter`，配置头顶 3D Debug UI |
| **展示 GameMode** | `/CoreGAS/Showcase/BP_Showcase_GameMode` | 配置 Showcase 关卡的默认 Pawn、Controller 与 HUD |

---

## 四、 实施执行步骤

1. **第 1 步：创建 Showcase 目录与辅助 Actor 蓝图类**：
   - 建立 `/CoreGAS/Showcase/` 目录；
   - 创建 `BP_Showcase_InfoBoard`、`BP_Showcase_Console`、`BP_Showcase_TriggerZone`；
2. **第 2 步：创建演示 NPC 蓝图与头顶 Debug UI**：
   - 继承 `ACGAS_NPCCharacter` 创建可演示动态升降级与位图标签可视化的 `BP_Showcase_NPC`；
3. **第 3 步：生成并搭建 `L_CoreGAS_Showcase` 关卡**：
   - 建立场景天光、定向光、灰色网格地面；
   - 依据规划排布 7 大展区底座、说明展板与交互控制台；
4. **第 4 步：连通所有交互逻辑与状态驱动**：
   - 编写控制台交互回调（扣血/加血/切换LOD/保存/加载）；
5. **第 5 步：验收测试与文档归档**：
   - 启动 PIE 或自动化验证，确保所有交互顺畅且符合官方示例规范。
