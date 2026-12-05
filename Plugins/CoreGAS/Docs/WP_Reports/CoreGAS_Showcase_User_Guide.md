# CoreGAS 官方演示关卡用户指南与架构交互手册 (L_CoreGAS_Showcase)

> **适用版本**：Unreal Engine 5.9+  
> **关卡路径**：`/CoreGAS/Maps/L_CoreGAS_Showcase`  
> **物理位置**：`Plugins/CoreGAS/Content/Maps/L_CoreGAS_Showcase.umap`  
> **配套蓝图**：`Plugins/CoreGAS/Content/Showcase/`

---

## 一、 快速开始 (Quickstart)

1. 在虚幻引擎编辑器 Content Browser 中定位至：
   `/CoreGAS/Maps/L_CoreGAS_Showcase` 并双击打开；
2. 点击编辑器工具栏的 **Play (PIE)** 按钮运行；
3. 玩家将出生在南侧大厅迎宾点（`Showcase_PlayerStart`），视野正前方即可看到迎宾全景展板与通往各个功能展台的中央大道。

---

## 二、 展厅动线与展区交互导览

整个演示关卡按照 Unreal Engine 官方 **Content Examples** 展台标准进行分区布局：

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

### 展区 1：SimGAS 极速位图标签与属性系统 (西侧 Y = -1000)
- **展示对象**：`NPC_Zone1_SimGAS`、`Sign_Zone1_SimGAS`、`Console_Zone1_Tag`
- **核心机制**：
  - 采用 64-bit 原生整数位图掩码（`FSGAS_TagMask`），标签查询与匹配纯依赖位运算（AND / OR / XOR），时间复杂度严格为 $O(1)$，微秒级开销；
  - 结合 `DA_SGAS_TagRegistry_Default` 与 `DA_SGAS_StatRegistry_Default`，实现属性与标签的数据驱动资产化。
- **可玩交互**：
  - 走向 `Console_Zone1_Tag` 控制台，按提示触发；
  - 观察 `NPC_Zone1_SimGAS` 头顶文字，实时查看活跃标签的位掩码动态点亮。

---

### 展区 2：阈值驱动与迟滞防抖触发系统 (东侧 Y = -1000)
- **展示对象**：`NPC_Zone2_Threshold`、`Sign_Zone2_Threshold`、`Console_Zone2_Damage`、`Console_Zone2_Heal`
- **核心机制**：
  - **阈值自动触发**：当生命值跌破 30% 时，底层系统原子赋予 `Sim.State.Injured` 标签；
  - **迟滞防抖 (Hysteresis)**：设置低阈值 30%，高阈值 50%。血量降至 30% 激活虚弱，但回血必须越过 50% 才会解除，彻底杜绝浮点临界值反复震荡。
- **可玩交互**：
  - 靠近 `Console_Zone2_Damage`：每次交互给 NPC 造成 20 点伤害；
  - 靠近 `Console_Zone2_Heal`：每次交互给 NPC 恢复 20 点生命；
  - 观察头顶状态文字在 30% 和 50% 阈值间的防抖迟滞表现。

---

### 展区 3：大规模并发调度机制与模拟 LOD (西侧 Y = 0)
- **展示对象**：`NPC_Zone3_Near_LOD0`、`NPC_Zone3_Mid_LOD1`、`NPC_Zone3_Far_LOD2`、`Sign_Zone3_SchedulingLOD`
- **核心机制**：
  - **视距模拟分级 (LOD)**：
    - `LOD0_Full`（< 30m）：全频切片计算，最高反应精度；
    - `LOD1_Reduced`（30m ~ 100m）：降频每 3 轮切片计算一次，节约 66% CPU；
    - `LOD2_Dormant`（> 100m）：退出切片池，仅依赖最小堆事件唤醒。
  - **WP5.1 最小堆调度**：基于 $O(\log N)$ 最小堆精确预测最早穿越阈值时间，零轮询成本唤醒。
- **可玩交互**：
  - 玩家站在不同距离观察 3 个 NPC，NPC 头顶文字实时显示各自当前的模拟 LOD 等级。

---

### 展区 4：Sim ↔ Full GAS 动态晋升与降级 (东侧 Y = 0)
- **展示对象**：`NPC_Zone4_Promotion`、`Sign_Zone4_Promotion`、`TriggerZone_Zone4_Promotion`
- **核心机制**：
  - **无损形态转换**：利用 `CGAS_CharacterInitializer::PromoteSimToFull` 与 `DemoteFullToSim`，实现轻量 SimGAS（万级常态）与重度 Full GAS（战斗近战）的双向无损切换；
  - **StateTree 驱动**：在状态机进入战斗状态时调用 `PromoteToFullGAS`，脱战后调用 `DemoteToSimGAS`。
- **可玩交互**：
  - 玩家踏入发光光圈 `TriggerZone_Zone4_Promotion`：
    - NPC 瞬间触发晋升为 Full GAS 战斗实体，激活 ASC、AttributeSet 并准备释放技能；
  - 玩家走出光圈：NPC 平稳降级回纯位图 SimGAS，释放所有运行时技能负载。

---

### 展区 5：客户端属性外推与平滑 (西侧 Y = 1000)
- **展示对象**：`NPC_Zone5_Extrapolation`、`Sign_Zone5_Extrapolation`
- **核心机制**：
  - 服务端无需逐帧广播属性值，仅在属性变化率或锚点变动时同步一次 `FSGAS_ExtrapolatedStat`；
  - 客户端基于本地渲染时间瞬时计算平滑属性，极低带宽下实现 60fps 丝滑血条。

---

### 展区 6：Full GAS 异步任务与技能工作台 (东侧 Y = 1000)
- **展示对象**：`NPC_Zone6_Combat`、`Sign_Zone6_GASTasks`、`Console_Zone6_Attack`
- **核心机制**：
  - 演示 `PlayMontageAndWaitForEvent`：保障前置动态委托绑定，杜绝动画事件丢失；
  - 演示 `WaitTargetDataWithTrace`：客户端射线预测瞄准，服务端空间几何边界校验。
- **可玩交互**：
  - 走到 `Console_Zone6_Attack`，触发对演示角色的技能攻击与事件等待连招。

---

### 展区 7：模块化存档恢复系统 (中央终点 Y = 2000)
- **展示对象**：`NPC_Zone7_SaveTarget`、`Sign_Zone7_SaveRestore`、`Console_Zone7_Save`、`Console_Zone7_Load`
- **核心机制**：
  - `UCGAS_SaveGame` 与 `UCGAS_SaveRestoreSubsystem`：
    - 一键捕获：自动收集场景中全部 Sim NPC 位图标签、属性快照及 Full GAS 动态状态；
    - 容错反序列化：配置更新或 Tag 废弃时自愈恢复，杜绝崩档。
- **可玩交互**：
  - 先去展区 1 或 2 改变 NPC 状态，走向 `Console_Zone7_Save` 保存快照；
  - 随意再次修改血量或状态，走向 `Console_Zone7_Load` 点击还原，NPC 状态瞬间恢复！

---

## 三、 核心资产清单

| 资产路径 | 类型 | 功能说明 |
| :--- | :--- | :--- |
| `/CoreGAS/Maps/L_CoreGAS_Showcase` | Level | 演示关卡主体 |
| `/CoreGAS/Showcase/BP_Showcase_InfoBoard` | Blueprint | 3D TextRender 展板，包含编号、标题与机制说明 |
| `/CoreGAS/Showcase/BP_Showcase_Console` | Blueprint | 交互控制台，带碰撞盒与交互事件触发 |
| `/CoreGAS/Showcase/BP_Showcase_TriggerZone` | Blueprint | 区域光圈，触发动态晋升与降级 |
| `/CoreGAS/Showcase/BP_Showcase_NPC` | Blueprint | 派生自 `CGAS_NPCCharacter`，自带头顶 3D Debug UI |
