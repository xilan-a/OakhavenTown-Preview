# WP-3.1 [AM] 属性定义资产 UCGAS_AttributeDefinition 与 UCGAS_AttributeRegistry 交付报告

## 1. 工作包概述

- **工作包编号**：WP-3.1
- **所属阶段**：Phase 3 数据驱动与扩展
- **模块归属**：属性模块（AM）
- **核心目标**：
  1. 引入属性核心数据驱动资产 `UCGAS_AttributeDefinition` (PrimaryDataAsset)，定义属性全局 Tag、展示文本、数值范围、截断规则与适用后端；
  2. 引入属性定义注册表 `UCGAS_AttributeRegistry` (PrimaryDataAsset)，提供全局属性定义汇总与 O(1) 快速哈希缓存；
  3. 支持按后端模式（FullGAS / SimGAS / Both）对属性进行分类与筛选；
  4. 强化数据资产校验机制 (`IsDataValid`)，自动拦截空 Tag、Min > Max、Default 超出边界以及重复注册的 AttrId；
  5. 在 `UCGAS_AttributeLibrary` 拓展面向蓝图与 UI 的通用格式化与数值截断函数；
  6. 补充 3 项针对性单元测试，全量 91 项测试全部通过（0 失败）。

---

## 2. 核心架构与修改清单

### 2.1 枚举扩展：`CGAS_AttributeTypes.h`
新增以下通用属性枚举支持：
- `ECGAS_AttributeBackend`：`Full` (FullGAS 专属)、`Sim` (SimGAS 专属)、`Both` (双后端通用)；
- `ECGAS_AttributeFormat`：`Integer` (整数)、`Percentage` (百分比)、`OneDecimal` (一位小数)、`TwoDecimals` (两位小数)、`RawFloat` (原始浮点)；
- `ECGAS_AttributeClampPolicy`：`None`、`ClampMin`、`ClampMax`、`ClampBoth`；
- `ECGAS_AttributeRepCondition`：`None` (不复制)、`Replicated` (全局复制)、`OwnerOnly` (仅拥有者复制)。

### 2.2 属性定义资产：`UCGAS_AttributeDefinition`
- 文件路径：`AM/Common/CGAS_AttributeDefinition.h` & `.cpp`
- 核心字段：
  - `AttrId` (`FGameplayTag`, 约束分类 `meta = (Categories = "Attribute,CGAS.Attr,Sim.Stat")`)；
  - `DisplayName` / `Description` (`FText` 本地化文案)；
  - `Icon` (`TSoftObjectPtr<UTexture2D>`)；
  - `Format` (`ECGAS_AttributeFormat`)；
  - `bShowInUI` (`bool`)；
  - `CategoryTag` (`FGameplayTag`, 约束分类 `meta = (Categories = "Attribute.Category,CGAS.AttrCategory")`)；
  - `Backend` (`ECGAS_AttributeBackend`)；
  - `DefaultValue` / `MinValue` / `MaxValue` (`float`)；
  - `ClampPolicy` (`ECGAS_AttributeClampPolicy`)；
  - `OnMaxChangedPolicy` (`ECGAS_AttributeMaxChangePolicy`)；
  - `ReplicationCondition` (`ECGAS_AttributeRepCondition`)。
- 关键方法：
  - `FormatValue(float Value)`：根据 Format 规则输出本地化数字文本；
  - `ClampValue(float Value)`：根据 ClampPolicy 截断数值；
  - `CalculateNormalized(float CurrentValue, float InMaxValue)`：返回 0.0f ~ 1.0f 归一化比例；
  - `IsDataValid`：严格校验 AttrId 有效性及 Min/Max/Default 数值范围逻辑。

### 2.3 属性注册表：`UCGAS_AttributeRegistry`
- 文件路径：`AM/Common/CGAS_AttributeRegistry.h` & `.cpp`
- 核心功能：
  - `Definitions` 资产集合；
  - `RebuildRuntimeCache()`：在 `PostLoad`、`PostInitProperties` 及编辑器属性变动时构建 `TagToDefinitionMap` O(1) 查找表；
  - `FindDefinition(AttrId)`、`GetDefaultValue`、`ClampValue`、`FormatValue`；
  - `GetDefinitionsByBackend(Backend, OutDefs)`：支持按后端模式进行智能匹配与过滤；
  - `IsDataValid`：检测列表内空指针、非法 Tag、重复注册的 AttrId 并级联校验各定义资产。

### 2.4 函数库扩充：`UCGAS_AttributeLibrary`
- 在 `CGAS_AttributeLibrary.h` & `.cpp` 中补充：
  - `FormatAttributeValue`
  - `ClampAttributeValue`
  - `GetAttributeDefaultValue`

---

## 3. 自动化测试与验证

### 3.1 单元测试套件：`CGAS_AttributeDefinitionTests.cpp`
1. `FCGAS_AttributeDefinitionFormatAndClampTest`（数值截断、归一化与各格式化输出校验）；
2. `FCGAS_AttributeDefinitionValidationTest`（空 Tag 拦截、Min > Max 拦截、Default 越界拦截校验）；
3. `FCGAS_AttributeRegistryLookupTest`（快速检索、多后端过滤、重复 Tag 拦截校验）。

### 3.2 验证结果
- **编译结果**：`Result: Succeeded`（零错误、零新警告）；
- **单向依赖门禁**：`CheckDependencies.ps1` 扫描 64 个源码文件，0 违规，AM 保持独立；
- **自动化测试统计**：
  - 测试套件：`CoreGAS`
  - 成功数量（Success）：**91**
  - 失败数量（Fail）：**0**
  - 退出代码：`EXIT CODE: 0`

---

## 4. 交付总结

WP-3.1 成功建立了属性的数据驱动根基，统一了属性的元数据、数值约束与格式化表现，消除了 UI 与逻辑层对具体数值格式的硬编码。后续可直接在此基础上推进 **WP-3.2 Sim Stat 定义资产化**。
