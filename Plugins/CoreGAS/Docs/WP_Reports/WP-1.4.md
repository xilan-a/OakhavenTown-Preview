# WP1.4 交付验收报告：[AM] Sim 标签：来源计数与互斥

## 1. 概述
依据《CoreGAS 执行草案 v1.md》WP1.4 规范，针对原 SimGAS 中标签仅有单一开关状态、多系统施加同一标签时出现“一处移除则全盘失效”以及互斥状态冲突的问题，重构了 Sim 状态标签的生命周期管理：
1. 建立了多来源语义化引用计数体系（`FSGAS_TagSources` 与 `FSGAS_TagSource`）；
2. 实现了基于互斥组的冲突裁决策略（`ESGAS_ExclusiveGroupPolicy`：Override 覆盖 vs Reject 拒绝）；
3. 扩展了服务端与客户端双端感知委托（`OnSimTagChanged` 动态与原生双委托）；
4. 恪守网络优化铁律：来源计数仅在服务端本地维护，网络复制仅同步 64 位整型掩码。

---

## 2. 核心架构与技术实现

### 2.1 来源计数数据结构 (`AM/Sim/Data/SGAS_TagTypes.h`)
- **`ESGAS_ExclusiveGroupPolicy`**：
  - `Override`：新标签加入时自动注销并清空同互斥组内其它所有激活标签的全部来源；
  - `Reject`：同互斥组内若已有任意激活标签，则拒绝新标签的加入申请。
- **`FSGAS_TagSource`**：
  - 支持 `TWeakObjectPtr<const UObject>` 弱引用对象源（如 GE、Actor、Component、Buff）；
  - 支持 `FName` 语义名来源（如 `InitialTags`、`SaveGame`、`RuleSet`）；
  - 提供散列（`GetTypeHash`）与全等比较算子，支持在 `TMap` 中高效作为键。
- **`FSGAS_TagSources`**：
  - 维护 `TMap<FSGAS_TagSource, int32> SourceCounts` 来源细分计数；
  - 维护 `TotalCount` 总引用计数，只有当引用计数在 `0 -> 1` 或 `1 -> 0` 翻转时才驱动底层的 `FSGAS_TagMask` 位图修改。

### 2.2 服务端组件接口与状态裁决 (`AM/Sim/Components/SGAS_NPCComponent.h/cpp`)
- **来源管理接口**：
  - `AddSimTag(Tag, Source)`：支持互斥组策略校验与冲突拦截，仅在首次激活时修改位图并广播变更；
  - `RemoveSimTag(Tag, Source)`：支持细分来源递减，当且仅当总计数归零时清除位图；
  - `ClearSimTagAllSources(Tag)`：强制清空指定标签的所有来源（常用于互斥组覆盖）；
  - `RemoveAllTagsFromSource(Source)`：注销特定来源施加的所有标签（常用于状态机退出或 Buff 卸载）；
  - 保留兼容型无 Source 的 `AddSimTag(Tag)` / `RemoveSimTag(Tag)` 重载，默认绑定 `FName(TEXT("Default"))`。
- **双端变化感知委托**：
  - 声明动态多播委托 `FOnSimTagChangedDynamic` 与原生高效委托 `FOnSimTagChangedNative`（`OnSimTagChanged` / `OnSimTagChangedNative`）；
  - 服务端在 `AddSimTag` / `RemoveSimTag` 翻转时实时广播；
  - 客户端在 `OnRep_ActiveTagMask` 中，对比历史掩码（`HistoricalTagMask`）与最新复制掩码的差异，通过 `BroadcastTagDiffs` 触发精准的增删事件。
- **系统内置源集成**：
  - `BeginPlay` 阶段初始化使用 `FSGAS_TagSource(FName(TEXT("InitialTags")))` 语义源注入；
  - `RestoreState` 存档恢复阶段采用 `FSGAS_TagSource(FName(TEXT("SaveGame")))` 重构来源表；
  - 规则集阈值评估（`EvaluateThresholdsForStat` 与 `EvaluateAllThresholds`）采用 `FSGAS_TagSource(FName(TEXT("ThresholdRuleSet")))`，保证条件满足与失活时的幂等增减。

---

## 3. 自动化测试套件 (`CoreGAS.SimGAS.NPCComponent`)
在 `SGAS_NPCComponentTests.cpp` 中新增并强化了 3 个专项测试用例，配合原有 6 个用例组成完备的 9 项验证，**100% 成功通过（Exit Code: 0）**：
1. **`CoreGAS.SimGAS.NPCComponent.TagSourceCounting`**：
   - 验证多来源（SourceA、SourceB）同时施加同一 Tag；
   - 移除 SourceA 后，Tag 依然保持激活状态（来源计数为 1）；
   - 再次移除 SourceB 后，Tag 正确失效并从位图中清除；
   - 验证 `ClearSimTagAllSources` 强制清空以及 `RemoveAllTagsFromSource` 批量清理特定来源。
2. **`CoreGAS.SimGAS.NPCComponent.ExclusiveGroup`**：
   - 验证同组标签下的 `Override` 策略：后施加的同组标签强行覆盖并清除原标签；
   - 验证同组标签下的 `Reject` 策略：同组已有激活标签时，拒绝后续同组标签施加；当旧标签被移除后，新标签方可成功施加。
3. **`CoreGAS.SimGAS.NPCComponent.OnSimTagChangedDelegates`**：
   - 验证服务端 `AddSimTag` / `RemoveSimTag` 触发动态与原生委托；
   - 验证客户端模拟模式下，写入新掩码并触发 `OnRep_ActiveTagMask` 时，双委托能够准确捕获状态位变更（`bAdded=true` 与 `bAdded=false`）。

---

## 4. 回归与架构门禁验证
- **构建结果**：`CookerEditor Win64 Development` 编译构建成功（0 Error，0 Warning）；
- **测试通过率**：
  - `CoreGAS.SimGAS.NPCComponent`：9/9（100% 成功，Exit Code: 0）
  - `CoreGAS.SimGAS.Tag`：6/6（100% 成功，Exit Code: 0）
- **架构依赖门禁**：运行 `CheckDependencies.ps1`，扫描 54 个文件，**非法违规项: 0**。
