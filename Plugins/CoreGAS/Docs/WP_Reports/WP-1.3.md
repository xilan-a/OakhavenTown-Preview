# WP1.3 交付验收报告：[AM] Sim 标签注册表：显式位索引与校验

## 1. 概述
依据《CoreGAS 执行草案 v1.md》WP1.3 规划，我们彻底消除了原 SimGAS 中“数组下标即位索引”的脆弱性，建立了显式位索引数据结构 `FSGAS_TagBinding`，升级了 `FSGAS_TagMask` 为面向未来的完备位图封装，引入了 `IsDataValid` 四类致命错误拦截，并实现了基于标签继承链的父标签 O(1) 预计算查询体系。

---

## 2. 核心架构与技术实现

### 2.1 显式位索引结构 (`AM/Sim/Data/SGAS_TagTypes.h`)
- **`FSGAS_TagBinding`**：
  - `Tag`：GameplayTag，绑定作用域限定于 `Sim.*`；
  - `Bit`：`uint8`（范围 0..63），显式声明每个 Tag 在 64 位位图中的绝对位置，杜绝资产重排序导致的位移错乱；
  - `ExclusiveGroup`：`FName` 互斥组标识，为 WP1.4 状态互斥机制奠定数据基石；
  - `bDeprecated`：废弃标记，用于平滑过渡过时状态。

### 2.2 扩展 `FSGAS_TagMask`
- 采用面向多字扩展的高级封装接口，包括：
  - `Has(uint8 BitIndex)` / `Add(uint8 BitIndex)` / `Remove(uint8 BitIndex)` / `Count()` / `IsEmpty()`；
  - 集合运算：`Combine`（并集）、`Intersect`（交集）、`Difference`（差集）、`HasAny`、`HasAll`；
  - 与 `USGAS_TagRegistry` 的双向映射：`ToTagContainer(Registry)` 与 `FromTagContainer(Container, Registry)`；
  - 基于标签的便捷操作：`HasTag(Tag, Registry)`、`AddTag(Tag, Registry)`、`RemoveTag(Tag, Registry)`；
  - 消除 64 位废弃警告，全面采用 UE 5.8 `FMath::CountBits64`。

### 2.3 `USGAS_TagRegistry` 运行时升级 (`AM/Sim/Data/SGAS_TagRegistry.h/cpp`)
- **O(1) 运行时哈希缓存**：
  - `TagToFastBitMap`（`TMap<FGameplayTag, uint8>`）与 `FastBitToTagMap`（`TMap<uint8, FGameplayTag>`）取代原线性遍历；
  - 保留向后兼容字段 `TagToBitIndex` 与 `BitToTag`，杜绝任何外部现有调用破坏；
- **旧资产平滑自动迁移**：
  - `PostLoad` 与 `PostInitProperties` 均具备迁移守卫：若 `TagBindings` 为空但定义了 `ScannedRoots`，自动收集所有 Sim 标签按字典序生成 `Bit = Index` 的绑定列表，保证旧资产语义 100% 保持不变；
- **父标签预计算查询 (Parent Tag Query)**：
  - 在 `RebuildRuntimeCache` 中向上遍历每个已注册标签的全部直接父节点（通过 `RequestGameplayTagDirectParent`），预生成 `PrecomputedParentMasks`；
  - 调用 `GetMaskForTagOrParent(ParentTag)` 可直接获取命中该父标签及所有子孙标签的位掩码，使得运行时检测例如 `Sim.State` 或 `Sim.Trait` 仅需 1 条 CPU 位与（bitwise AND）指令。
- **资产合法性校验 `IsDataValid`**：
  - 拦截 4 类致命错误与废弃项警告：
    1. **位重复 (Duplicate Bit)**：多个条目分配了相同的位索引；
    2. **标签重复 (Duplicate Tag)**：同一标签在列表中重复配置；
    3. **位越界 (Bit >= 64)**：分配的位索引超过掩码上限；
    4. **非 Sim.* 标签 (Non-Sim Tag)**：分配了不属于 `Sim.*` 根域的非法标签；
    5. **废弃警告 (Deprecated Tag Warning)**：产生明确的资产 Warning 提示。

---

## 3. 自动化测试套件 (`CoreGAS.SimGAS.Tag`)
在 `SGAS_TagRegistryTests.cpp` 中实现了 6 个专项测试用例，涵盖基础位运算、高级集合运算、显式绑定、父标签层次查询、旧语义兼容重建以及 `IsDataValid` 错误拦截，**6 个测试 100% 通过（Exit Code: 0）**：
1. **`CoreGAS.SimGAS.TagMask.BitOps`**：验证 64 位掩码底层置位、清除、测试与越界保护；
2. **`CoreGAS.SimGAS.TagMask.SetOperations`**：验证 `Combine`、`Intersect`、`Difference`、`Count`、`ToTagContainer` 与 `FromTagContainer` 双向转换；
3. **`CoreGAS.SimGAS.TagRegistry.DataValidation`**：验证 `IsDataValid` 对合法配置返回 Valid，并准确拦截位重复、标签重复、位越界、非 Sim 标签及触发废弃警告；
4. **`CoreGAS.SimGAS.TagRegistry.ExplicitBindings`**：验证显式指定位（如 5、19、42）的 O(1) 准确查找、反向查找、互斥组掩码提取与废弃状态识别；
5. **`CoreGAS.SimGAS.TagRegistry.ParentQuery`**：验证父标签预计算机制，查询 `Sim.Trait`、`Sim.State` 以及全局根 `Sim` 的层级命中正确性；
6. **`CoreGAS.SimGAS.TagRegistry.Rebuild`**：验证扫描根字典序自动填充的稳定性与旧资产向后兼容语义。

---

## 4. 回归与架构门禁验证
- **构建结果**：`CookerEditor Win64 Development` 编译构建成功（0 Error，0 Warning）；
- **测试通过率**：
  - `CoreGAS.SimGAS.Tag`：6/6（100% 成功，Exit Code: 0）
  - `CoreGAS.AttributeSet`（含 `AttributeSetSplit`）：10/10（100% 成功，Exit Code: 0）
- **架构依赖门禁**：运行 `CheckDependencies.ps1`，扫描 54 个文件，**非法违规项: 0**。
