# WP-0.4 工作包报告：依赖检查门禁脚本

> **工作包编号**：WP-0.4  
> **所属阶段**：阶段 0（基线与准备）  
> **状态**：已完成 (Completed)  
> **日期**：2026-10-02  

---

## 1. 工作包目标与架构铁律
- **目标**：建立静态依赖检查工具，实现 CI/提交前门禁自动化，强制锁定 **“CM → AM，AM 绝不 include CM 的任何头文件”** 核心铁律，从源头上杜绝模块间反向耦合继续扩散。
- **检查范围**：
  1. `CoreGAS/Public/AM` 与 `CoreGAS/Private/AM` 下所有 `.h` 和 `.cpp`；
  2. `CoreGASEditor/Private/AM` 下所有文件；
  3. 拦截任何形如 `#include "CM/..."`、`#include <CM/...>` 或包含 CM 类别的头文件。

---

## 2. 交付产物清单
- **门禁脚本**：
  - `Plugins/CoreGAS/Scripts/CheckDependencies.ps1`
- **重构过渡期白名单（排期表）**：
  脚本维护了历史耦合白名单，明确了后续各个阶段工作包的解耦排期：
  | 遗留文件 | 当前违规点 | 目标解耦工作包与方案 |
  |---|---|---|
  | `Private/AM/Full/CGAS_AttributeSet.cpp` | `#include "CM/.../CGAS_AbilitySystemComponent.h"` | **WP1.1**（生命值/伤害管线自闭环，改用 AttributeSet 自身委托与 Meta IncomingDamage） |
  | `Private/AM/Persist/CGAS_SaveGame.cpp` | `#include "CM/.../CGAS_CharacterBase.h"` | **WP3.3**（存档采用 `ICGAS_AttributeSource` 或通用 ASC 接口读取） |
  | `Private/AM/Sim/Components/SGAS_NPCComponent.cpp` | `#include "CM/.../CGAS_CharacterClassInfo.h"` | **WP2.4**（统一由 `FCGAS_CharacterInitializer` 注入配置，彻底切断反向 include） |
  | `Private/AM/Sim/Tests/SGAS_NPCComponentTests.cpp` | `#include "CM/.../CGAS_CharacterClassInfo.h"` | **WP2.4**（单元测试迁移到初始化管线工厂） |
- **文档归档**：
  - `Plugins/CoreGAS/Docs/WP_Reports/WP-0.4.md`
  - 同步至桌面：`<UserHome>\Desktop\UE_documentation\info_e90aff3e-eb7a-4b7a-89dd-9ff2da2df0d1\WP-0.4.md`

---

## 3. 验收项逐条验证证据

### 3.1 正向基线扫描（Pass 验证）
- **命令**：`powershell -ExecutionPolicy Bypass -File Plugins/CoreGAS/Scripts/CheckDependencies.ps1`
- **运行结果**：
  ```
  ============================================================
     CoreGAS 模块单向依赖门禁检查 (WP0.4: AM ↛ CM)          
  ============================================================
  插件根路径: <ProjectRoot>\Plugins\CoreGAS
  [白名单豁免 - 计划于 WP1.1 (生命值/伤害管线自闭环) 解耦] Source\CoreGAS\Private\AM\Full\CGAS_AttributeSet.cpp:5
     #include "CM/Runtime/Components/CGAS_AbilitySystemComponent.h"
  [白名单豁免 - 计划于 WP3.3 (存档采用 AttributeSource 或通用 ASC 解耦) 解耦] Source\CoreGAS\Private\AM\Persist\CGAS_SaveGame.cpp:7
     #include "CM/Runtime/Character/CGAS_CharacterBase.h"
  [白名单豁免 - 计划于 WP2.4 (FCGAS_CharacterInitializer 统一注入) 解耦] Source\CoreGAS\Private\AM\Sim\Components\SGAS_NPCComponent.cpp:5
     #include "CM/Data/CGAS_CharacterClassInfo.h"
  [白名单豁免 - 计划于 WP2.4 (测试对齐统一初始化管线) 解耦] Source\CoreGAS\Private\AM\Sim\Tests\SGAS_NPCComponentTests.cpp:8
     #include "CM/Data/CGAS_CharacterClassInfo.h"
  ------------------------------------------------------------
  扫描文件总数: 36
  白名单遗留项: 4 (目标于 WP2.4 清零)
  非法违规项:   0
  ============================================================
   门禁通过：AM 模块未引入任何未授权的 CM 角色层依赖！
  ============================================================
  Exit Code: 0
  ```

### 3.2 负向拦截验证（Fail 验证）
- **故意注入**：在 `Source/CoreGAS/Private/AM/Full/CGAS_DamageExecutionCalculation.cpp:4` 注入 `#include "CM/Data/CGAS_CharacterClassInfo.h"`。
- **拦截输出**：
  ```
  [依赖违规 - AM 包含 CM 头文件] Source\CoreGAS\Private\AM\Full\CGAS_DamageExecutionCalculation.cpp:4
     #include "CM/Data/CGAS_CharacterClassInfo.h"
  ------------------------------------------------------------
  扫描文件总数: 36
  白名单遗留项: 4 (目标于 WP2.4 清零)
  非法违规项:   1
  ============================================================
   门禁失败：检测到 1 处破坏单向依赖架构的非法包含！
   铁律规则：AM 模块是纯属性与模拟核心，绝不能依赖 CM 角色层！
  ============================================================
  Exit Code: 1
  ```
- **测试后状态**：测试注入已被立即撤销，脚本重回通过状态（Exit Code: 0）。

---

## 4. 结论与总结
阶段 0 的四个工作包：
1. **WP0.1 代码审计与文档对齐**（已完成）；
2. **WP0.2 目录整理纯移动**（已完成，AM 与 CM 目录分离并实现 include 规范化）；
3. **WP0.3 测试脚手架**（已完成，`FCGAS_TestWorldScope` 与 `FCGAS_TestScaffold` 生效）；
4. **WP0.4 依赖检查脚本**（已完成，拦截有效，白名单锁定）。

阶段 0 已全量通过验收，正式具备向 **阶段 1：属性模块止血（WP1.1）** 推进的全部基准条件。
