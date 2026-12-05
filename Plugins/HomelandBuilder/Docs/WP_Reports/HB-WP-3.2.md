# HomelandBuilder (HB) 工作包交付报告：HB-WP3.2（Farm 时间版本与确定性产出）

> **工作包编号**：HB-WP3.2  
> **所属阶段**：阶段 3（Farm 与领域一致性深化）  
> **关联规范**：遵循《HB_HomelandBuilder_后续完善与执行草案.md》阶段 3 规划  
> **核心原则**：时间版本幂等推进 + 确定性随机收获掉落 + 地皮级别索引批处理  

---

## 1. 改动范围与文件清单

1. **时间版本与收获数据结构**：
   - `FarmSystem/Public/HBF_FarmingTypes.h`：
     - 定义 `FHBF_TimeVersion`（包含 `DayIndex`、`Season`、`WeatherVersion`，提供强等式比对操作符）。
     - 定义 `FHBF_HarvestDropResult`（结构化掉落项：`ItemTag` 与 `Quantity`）。
     - 定义 `FHBF_ObjectIdList`（地皮关联对象列表 USTRUCT 包装）。

2. **农场子系统时间版本与确定性实现**：
   - `FarmSystem/Public/HBF_FarmingSubsystem.h` & `FarmSystem/Private/HBF_FarmingSubsystem.cpp`：
     - 增加 `AdvanceDayWithVersion(const FHBF_TimeVersion& TimeVersion)`：
       - 记录 `LastProcessedTimeVersion`；
       - 若传入版本与上次完全相同，记录日志并直接返回 `false` 跳过，彻底消除“重试跨日调用导致作物二次生长、重复产果或双倍扣肥料”的风险。
     - 增加 `CalculateDeterministicYield(...)`：
       - 基于 `WorldSeed + PlantId + DayIndex + HarvestCount` 哈希生成确定性伪随机流 `FRandomStream`。
       - 计算每项产出的判定与倍率，保证同一植株同一天的掉落结果在客户端重试、预测比对和服务端重算中 100% 相同。
     - 增加地皮作物/土壤索引 `PlantsByParcel` 与 `SoilsByParcel`：
       - 在 `SetPlantData`、`RemovePlantData`、`SetSoilData`、`RemoveSoilData` 中维护索引映射；
       - 提供 `GetPlantsForParcel(ParcelId)` 与 `GetSoilsForParcel(ParcelId)`，使跨日批处理与地皮刷新支持局部 O(1) 取数，避免全局 O(N) 遍历。

3. **自动化测试**：
   - `FarmSystem/Private/Tests/HBF_DayVersionDeterminismTests.cpp`：
     - `HomelandBuilderFarming.DayVersion.IdempotentAdvancement`：验证时间版本推进的幂等拦截（重复提交 Day 1 直接忽略，提交 Day 2 正常推进）。
     - `HomelandBuilderFarming.Harvest.DeterministicYieldCalculation`：验证使用固定种子算出的掉落结果在多次独立调用中完全等价。
     - `HomelandBuilderFarming.Indexing.ParcelBatching`：验证地皮对作物增删索引的实时性与准确性。

---

## 2. 状态所有权与一致性

- **权威时钟源**：`FHBF_TimeVersion` 由项目日历/天气系统向 `UHBF_FarmingSubsystem` 传入，作为农场领域的权威时间快照。
- **确定性与无网络漂移**：掉落由服务端单向计算或纯数学推导，重试不会刷新随机池，保证了网络重试和掉线重连的绝对安全。
