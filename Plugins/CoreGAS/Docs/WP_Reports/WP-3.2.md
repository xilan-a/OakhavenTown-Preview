# WP-3.2 [AM] Sim Stat 定义资产化 交付报告

## 1. 工作包概述

- **工作包编号**：WP-3.2
- **所属阶段**：Phase 3 数据驱动与扩展
- **模块归属**：属性模块（AM）
- **核心目标**：
  1. 将 `USGAS_StatRegistry` 全面改造为以 `FSGAS_StatId`（GameplayTag 封装）为主键的数据驱动注册表资产；
  2. 扩展单条 Stat 配置项 `FSGAS_StatConfig`，新增 `StatId`、`bReplicateToClient`、`QuantizationBits`（0..8 位网络量化档位）与 `AttributeDefinition` 资产软引用；
  3. 保留并双向同步旧版 `StatConfigs`（基于 `ESGAS_Stat`），彻底保证既有测试与系统调用零破坏升级；
  4. 支持纯 Tag 定义任意新 Stat，无需修改任何 C++ 枚举即可完成全生命周期的配置、衰减计算与网络同步策略声明；
  5. 引入 `IsDataValid` 数据校验，自动拦截非法 StatId、DefaultValue > MaxValue 以及 QuantizationBits 越界；
  6. 新增 `FSGAS_StatRegistryIdAssetizationTest` 单元测试，全量 92 项测试全部通过（0 失败）。

---

## 2. 核心架构与修改清单

### 2.1 结构体扩展：`FSGAS_StatConfig`
- 文件路径：`AM/Sim/Data/SGAS_StatRegistry.h`
- 新增字段：
  - `StatId` (`FSGAS_StatId`，Tag 约束 `meta = (Categories = "Sim.Stat")`)；
  - `bReplicateToClient` (`bool`)：控制是否向客户端广播该属性；
  - `QuantizationBits` (`uint8`，范围 0..8)：量化压缩档位（0=不复制，8=全量字节复制）；
  - `AttributeDefinition` (`TSoftObjectPtr<UCGAS_AttributeDefinition>`）：与 WP-3.1 属性定义资产建立可选关联。

### 2.2 注册表资产改造：`USGAS_StatRegistry`
- 文件路径：`AM/Sim/Data/SGAS_StatRegistry.h` & `.cpp`
- 架构设计：
  - `IdStatConfigs` (`TMap<FSGAS_StatId, FSGAS_StatConfig>`)：主数据源，支持任意 `Sim.Stat.*` 标签；
  - `StatConfigs` (`TMap<ESGAS_Stat, FSGAS_StatConfig>`)：向下兼容层；
  - `SyncAndRebuildCache()`：自动将旧资产的 `StatConfigs` 迁移至 `IdStatConfigs`，并将 `IdStatConfigs` 中能对应旧枚举的项同步回 `StatConfigs`，构建快速 Tag 查找表；
  - 核心接口：
    - `GetConfigById(FSGAS_StatId)`
    - `HasStat(FSGAS_StatId)`
    - `GetDefaultValueById(FSGAS_StatId)`
    - `GetMaxValueById(FSGAS_StatId)`
    - `GetDecayPerMinuteById(FSGAS_StatId)`
    - `ShouldReplicate(FSGAS_StatId)`
    - `GetQuantizationBits(FSGAS_StatId)`
    - `GetAllStatIds(TArray<FSGAS_StatId>&)`
  - 数据校验：
    - `IsDataValid`：逐项校验 StatId 有效性、DefaultValue <= MaxValue、QuantizationBits <= 8 及标签唯一性。

---

## 3. 自动化测试与验证

### 3.1 单元测试套件：`SGAS_StatRegistryTests.cpp`
1. `FSGAS_StatRegistryLookupTest`（旧版枚举读取与反查兼容性验证）；
2. `FSGAS_StatRegistryFallbackTest`（未配置 Stat 的安全兜底单例验证）；
3. `FSGAS_StatRegistryIdAssetizationTest`（新版 StatId 资产化、纯 Tag 动态扩展、网络量化、双向同步与 DataValidation 拦截验证）。

### 3.2 验证结果
- **编译结果**：`Result: Succeeded`（零错误、零警告）；
- **单向依赖门禁**：`CheckDependencies.ps1` 扫描 64 个源码文件，0 违规，AM 保持完全独立；
- **自动化测试统计**：
  - 测试套件：`CoreGAS`
  - 成功数量（Success）：**92**
  - 失败数量（Fail）：**0**
  - 退出代码：`EXIT CODE: 0`

---

## 4. 交付总结

WP-3.2 将 Sim 属性彻底解耦自固定 C++ 枚举，策划可在编辑器中自由新增属性定义、调整衰减参数与配置网络量化级别，既保持了底层的极致性能（Packed Bytes），又获得了完整的数据驱动灵活性。
