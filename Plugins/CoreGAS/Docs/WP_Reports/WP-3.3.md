# WP-3.3 [AM] 存档与恢复交付报告

## 1. 工作包概述
- **工作包编号**：WP-3.3
- **所属层级**：属性模块 (AM) / 持久化 (Persist)
- **核心目标**：
  1. **FullGAS 纯净 BaseValue 序列化**：仅序列化属性 BaseValue，彻底杜绝将运行期临时 GameplayEffect (Buff/Debuff) 烘焙固化进持久化存档中；
  2. **SimGAS 纯 Tag 名解耦序列化**：以 `TArray<FGameplayTag>` 形式持久化激活标签，不再存储裸 `uint64` 位掩码；读档时依据当前 `TagRegistry` 动态重建位掩码；
  3. **废弃标签与版本变动平滑降级**：当存档中包含已在后续版本标记为 `bDeprecated` 或已删除的标签时，平滑忽略并输出警告日志；当标签在不同版本被赋予不同的位索引时，自动动态映射还原；
  4. **AM ↛ CM 架构解耦终章**：移除 `CGAS_SaveGame.cpp` 对 `CM/Runtime/Character/CGAS_CharacterBase.h` 的直接依赖，改用 `IAbilitySystemInterface` 与标准组件查询，使 `CheckDependencies.ps1` 门禁白名单完全清零（0 豁免、0 违规）。

---

## 2. 修改文件清单

| 文件路径 | 变更类型 | 核心内容说明 |
|---|---|---|
| `Plugins/CoreGAS/Source/CoreGAS/Public/AM/Persist/CGAS_SaveGame.h` | 结构升级 | 扩展 `FCGAS_AttributeSnapshot`，新增 `BaseAttributeValues`、`PersistentEffectClasses`、`SimStatValues`、`SimStateTags` 及 `LastSimTime` |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Persist/CGAS_SaveGame.cpp` | 逻辑重构 | 重写 `CaptureFromASC`/`ApplyToASC`；实现 `CaptureFromSimComponent`/`ApplyToSimComponent`；移除 CM 头文件依赖 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Tests/CGAS_SaveGameTests.cpp` | 测试补充 | 新增 `FCGAS_SaveGameFullBaseValueRoundtripTest` 自动化测试 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/AM/Sim/Tests/SGAS_SaveGameTests.cpp` | 测试补充 | 新增 `FSGAS_SaveGameTagRebuildAndMigrationTest` 自动化测试 |
| `Plugins/CoreGAS/Scripts/CheckDependencies.ps1` | 门禁维护 | 清空白名单表，实现永久 0 白名单豁免硬校验 |
| `Plugins/CoreCombat/Source/CCBCore/Public/Ports/CCB_PortA_StatSource.h` ~ `CCB_PortE_Events.h` | 编译兼容 | 修复 MinimalAPI UInterface 声明缺失 class 导致 UHT 阻断编译问题 |

---

## 3. 设计决策与技术细节

### 3.1 FullGAS: 仅捕获与应用 BaseValue
- **痛点**：若直接捕获 `ASC->GetNumericAttribute(Attribute)`，在角色受到临时持续性 Buff（如 +50 生命上限或 +20 移速）时存档，读档后这部分临时加成将作为基础值永久固化，造成属性无限膨胀。
- **解决方案**：
  - `CaptureFromASC` 严格调用 `ASC->GetNumericAttributeBase(Attribute)`，分别存入 `BaseAttributeValues` 映射表及向后兼容的标量字段；
  - `ApplyToASC` 仅调用 `ASC->SetNumericAttributeBase(Attribute, Val)`，恢复后依照最大生命/耐力上限对当前值做合法边界钳制。

### 3.2 SimGAS: 纯 Tag 列表序列化与位图动态重建
- **痛点**：若直接序列化 `uint64 TagMask`，一旦策划在 `USGAS_TagRegistry` 中调整位索引顺序或废弃标签，旧存档加载后将导致角色状态位错乱（例如饥饿位变成狂暴位）。
- **解决方案**：
  - `CaptureFromSimComponent` 通过 `Component->GetOwnedTagsContainer(OwnedContainer)` 导出纯 `FGameplayTag` 数组存入 `Snapshot.SimStateTags`；
  - `ApplyToSimComponent` 遍历 `SimStateTags`，以当前 `Component->TagRegistry` 动态查询 `GetBitIndex(Tag)`：
    - 若 `TagRegistry->IsTagDeprecated(Tag)`，平滑跳过并记录 Warning；
    - 若 `BitIndex == INDEX_NONE`（已删除的未知标签），平滑跳过并记录 Warning；
    - 有效位写入临时 `FSGAS_TagMask RebuiltMask`；
  - 最终调用 `Component->RestoreState(RestoredStats, RebuiltMask)` 一次性原子应用并触发必要广播。

### 3.3 AM 架构纯净性与依赖门禁清零
- 原实现包含：
  ```cpp
  #include "CM/Runtime/Character/CGAS_CharacterBase.h"
  Cast<ACGAS_CharacterBase>(Pawn)->GetAbilitySystemComponent();
  ```
- 改造为纯组件/接口标准范式：
  ```cpp
  if (const IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(TargetActor))
  {
      if (UAbilitySystemComponent* ASC = ASI->GetAbilitySystemComponent()) return ASC;
  }
  return TargetActor->FindComponentByClass<UAbilitySystemComponent>();
  ```
- `CheckDependencies.ps1` 校验结果：AM 模块 64 个源码文件无任何 CM 依赖，白名单正式归零！

---

## 4. 自动化测试与验收通过证据

### 4.1 全量测试结果
在 `UnrealEditor-Cmd.exe` 无头环境下执行全量测试：
```
Automation RunTests CoreGAS; Quit
Exit Code: 0
Result: Passes: 94, Fails: 0 (100% 通过)
```

### 4.2 专属验收测试
1. **`CoreGAS.SaveGame.FullBaseValueRoundtrip` (通过)**：
   - 初始 Health=75, MaxHealth=200;
   - 施加 Infinite 临时 GE Buff (+50 Health)，当前值升至 125，BaseValue 保持 75；
   - 捕获快照，断言快照记录 75.f；
   - 应用到全新 Actor，验证恢复后 BaseHealth 与 CurrentHealth 均为 75.f，临时 Buff 完全未被烘焙。
2. **`CoreGAS.SimGAS.SaveGame.TagRebuildAndMigration` (通过)**：
   - 配置 Alpha(Bit 3)、Beta(Bit 7)、Deprecated(Bit 11)；
   - 捕获 Alpha、Beta，并注入 Deprecated 与 Unregistered 标签模拟旧版本存档；
   - 目标 1（同版本 Registry）：正确还原 Alpha、Beta，成功平滑忽略 Deprecated 与 Unregistered；
   - 目标 2（新版本 Registry，Alpha 变迁为 Bit 14，Beta 变迁为 Bit 22）：成功通过 Tag 名动态解析至新位索引 14 与 22，完全克服跨版本位索引变更。

---

## 5. 门禁扫描证据
```
============================================================
   CoreGAS 模块单向依赖门禁检查 (WP0.4: AM ↛ CM)          
============================================================
插件根路径: <ProjectRoot>\Plugins\CoreGAS
------------------------------------------------------------
扫描文件总数: 64
白名单遗留项: 0 (目标于 WP2.4 清零)
非法违规项:   0
============================================================
 门禁通过：AM 模块未引入任何未授权的 CM 角色层依赖！
============================================================
```

---

## 6. 遗留问题与后续规划
- **遗留项**：无，WP-3.3 全部验收项 100% 达成。
- **下一阶段工作包**：**WP-3.4 [AM] Sim 规则扩展**：
  1. 速率修正规则（满足 Tag 条件时修改某 Stat 衰减倍率）；
  2. 事件冲击（`ApplySimImpulse(StatId, Delta, Source)`，带饱和 clamp）；
  3. 环境因素输入（`SetGlobalFactor(Tag, Value)`，规则可引用全局环境因子）。