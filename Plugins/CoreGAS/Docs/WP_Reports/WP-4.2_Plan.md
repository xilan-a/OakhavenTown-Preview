# CoreGAS 工作包实施计划：WP-4.2 [ED] 模拟预览 (Simulation Preview)

## 1. 目标与背景

根据《CoreGAS 执行草案 v1.0》阶段 4（编辑器与工作台深化）规划：
- **核心目标**：
  1. **纯计算核心抽象 (`FSGAS_SimCore`)**：将 Sim 状态模拟推进逻辑从依赖 Actor/UWorld 的 `USGAS_NPCComponent` 中剥离，提炼为无副作用、确定性、高吞吐的纯计算核心 `FSGAS_SimCore`，位于 AM 属性模块层；
  2. **离线轨迹与事件追踪 (`FSGAS_SimTrajectory`)**：支持从任意初始状态和配置出发，指定任意时长与时间步长进行离线连续推演，精准采集每一步的属性数值变化和阈值 Tag 状态跃迁事件；
  3. **工作台预览分区 (`SimPreview`)**：在 `SCGAS_CharacterWorkbench` 中为 `SimulatedNPC` 模式新增专属的“模拟预览”分区，提供快进推演按钮（+10s / +30s / +60s / +300s）、当前状态监控仪表板（数值与活跃标签）以及可追溯的时间线变迁日志；
  4. **全套自动化测试覆盖**：编写纯核心算法单测与工作台预览分区过滤单测，保障算法绝对正确，单向依赖门禁零违规。

---

## 2. 系统架构与关键设计

### 2.1 依赖与层级隔离（AM 与 CM）
- `FSGAS_SimCore`、`FSGAS_SimSnapshot`、`FSGAS_SimTrajectory` 归属于 **AM 属性模块**：
  - 源码位置：`Plugins/CoreGAS/Source/CoreGAS/Public/AM/Sim/Core/SGAS_SimCore.h`
  - 实现位置：`Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Core/SGAS_SimCore.cpp`
  - 严格不包含 CM 层的任何头文件，不依赖 `AActor` 或 `UWorld`；
- 工作台交互属于 **CM 编辑器模块 (`CoreGASEditor`)**：
  - 在 `SCGAS_CharacterWorkbench` 中读取 `UCGAS_SimProfile` 的配置，直接传递给 `FSGAS_SimCore::Simulate` 驱动预览视图。

### 2.2 核心数据结构与纯函数接口

```cpp
/** 单一时间点的模拟状态快照 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_SimSnapshot
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="SimGAS|Simulation")
    float Timestamp = 0.0f;

    UPROPERTY(BlueprintReadOnly, Category="SimGAS|Simulation")
    FSGAS_RuntimeStats Stats;

    UPROPERTY(BlueprintReadOnly, Category="SimGAS|Simulation")
    FSGAS_TagMask TagMask;

    /** 记录该时间步发生的变迁事件（如 "Hunger 100 -> 75", "Tag 'Sim.State.Hungry' Added"） */
    UPROPERTY(BlueprintReadOnly, Category="SimGAS|Simulation")
    TArray<FString> TransitionEvents;
};

/** 连续模拟的完整轨迹输出 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_SimTrajectory
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="SimGAS|Simulation")
    TArray<FSGAS_SimSnapshot> Snapshots;

    UPROPERTY(BlueprintReadOnly, Category="SimGAS|Simulation")
    float TotalSimulatedSeconds = 0.0f;

    UPROPERTY(BlueprintReadOnly, Category="SimGAS|Simulation")
    int32 TotalStepCount = 0;
};
```

`FSGAS_SimCore` 纯计算引擎：
- `Step`：推进单步，输入当前快照、DeltaSeconds、配置资产指针，输出更新后的快照；
- `Simulate`：从给定的初始属性和标签出发，循环推进至指定时长，返回轨迹数据。

### 2.3 工作台界面交互 (`SimPreview` 分区)
- **分区归属**：仅在 `RuntimeMode == SimulatedNPC` 时出现在工作台导航树中；在 `FullGAS` 模式下被干净过滤排除；
- **控制工具栏**：
  - 快速推演按钮组：`[+10s]`、`[+30s]`、`[+60s]`、`[+300s]`；
  - 重置按钮：`[重置到初始]`；
  - 环境全局因子微调：0.5x ~ 3.0x；
- **当前状态看版**：
  - 统计属性列表：各属性进度条、当前值 / 初始值、变化差值；
  - 活跃标签胶囊：绿色展示当前根据阈值规则持有的所有标签；
- **时间线变迁日志**：
  - 滚动列表以倒序/正序显示在推演过程中发生的每一个规则触发或 Tag 增删事件，带有精确时间戳。

---

## 3. 实施步骤

1. **第 1 步：实现 AM 层纯计算核心 (`SGAS_SimCore.h` / `SGAS_SimCore.cpp`)**
   - 实现包含迟滞规则、速率修正、互斥组冲突解析的纯计算逻辑；
   - 暴露 `Step` 与 `Simulate` 静态方法。
2. **第 2 步：升级工作台 `SCGAS_CharacterWorkbench`**
   - 增加 `SimPreview` 分区 ID；
   - 在 `GetVisibleSectionIdsForMode` 中配置：`SimulatedNPC` 模式包含 `SimPreview`，`FullGAS` 排除；
   - 实现 `BuildSimPreviewSection`，构建控制栏、状态看板与时间线日志列表；
   - 保存交互推演状态并在切换资产或重置模式时平滑重置。
3. **第 3 步：编写全套自动化测试**
   - 纯核心单步衰减测试；
   - 迟滞区间阈值触发测试；
   - 轨迹多步推演与事件记录测试；
   - 工作台 `SimPreview` 分区过滤测试。
4. **第 4 步：门禁扫描与双向交付文档**
   - 运行 `CheckDependencies.ps1` 确保零违规；
   - 运行虚幻全量自动化测试；
   - 双向同步生成 `WP-4.2.md` 交付报告。
