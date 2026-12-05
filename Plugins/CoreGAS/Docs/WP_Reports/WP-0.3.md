# WP-0.3 工作包报告：测试脚手架基线

> **工作包编号**：WP-0.3  
> **所属阶段**：阶段 0（基线与准备）  
> **状态**：已完成 (Completed)  
> **日期**：2026-10-02  

---

## 1. 工作包目标与任务回顾
- **目标**：为 CoreGAS 建立标准化的自动化测试辅助脚手架，消除各个单元测试中重复编写 World 构造与销毁、ASC 挂载与初始化的模板代码，并提供临时数据资产与模拟组件的轻量构造能力。
- **任务**：
  1. 封装 RAII 风格的 `FCGAS_TestWorldScope`，确保自动化测试退出时 100% 自动安全释放临时世界，防止内存与句柄泄漏；
  2. 实现 `FCGAS_TestScaffold` 辅助工厂套件，支持单行生成带权威权限、注册 ASC 与属性集的测试 Actor（`CreateActorWithASC`）；
  3. 支持在内存中安全构造临时 `UCGAS_CharacterClassInfo`、`USGAS_StatRegistry` 与 `USGAS_TagRegistry` 数据资产；
  4. 支持为测试 Actor 挂载并注册 `USGAS_NPCComponent`；
  5. 编写并提供示例自动化测试 `CoreGAS.Baseline.Scaffold`，验证脚手架生命周期与工厂全流程。

---

## 2. 交付产物清单
- **核心头文件**：
  - `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Tests/CGAS_TestScaffold.h`
    - `FCGAS_TestWorldScope`（RAII 临时 Game/PIE World 管理）
    - `FCGAS_TestActorWithASC`（Actor + ASC + AttributeSet 组合上下文）
    - `FCGAS_TestScaffold::CreateActorWithASC`
    - `FCGAS_TestScaffold::CreateTransientClassInfo`
    - `FCGAS_TestScaffold::CreateTransientStatRegistry`
    - `FCGAS_TestScaffold::CreateTransientTagRegistry`
    - `FCGAS_TestScaffold::AddSimNPCComponent`
- **基线验证测试**：
  - `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Tests/CGAS_ScaffoldTests.cpp`
    - 测试用例：`CoreGAS.Baseline.Scaffold`
- **文档归档**：
  - `Plugins/CoreGAS/Docs/WP_Reports/WP-0.3.md`
  - 同步至桌面：`<UserHome>\Desktop\UE_documentation\info_e90aff3e-eb7a-4b7a-89dd-9ff2da2df0d1\WP-0.3.md`

---

## 3. 设计决策与代码规范

1. **RAII Scope 设计**：
   - 测试常常因提前 return（如断言失败）而遗留孤儿 World。`FCGAS_TestWorldScope` 在析构函数中自动执行 `World->DestroyWorld(false)`，确保任何路径退出均能彻底清理现场。
2. **所有代码符合项目 C++ 规范**：
   - 严格落实“简短条件守卫单行化”原则，所有提前返回（如 `if (!World) return Context;`）均无大括号单行书写；
   - 整套脚手架由 `#if WITH_DEV_AUTOMATION_TESTS` 全包裹，绝不污染 Shipping 构建。

---

## 4. 验收项验证证据

| 验收标准 | 验证结果 | 证据说明 |
|---|---|---|
| **World 自动生命周期** | **通过** | `FCGAS_TestWorldScope` 成功构造 Game 类型世界并在作用域结束时自动析构销毁。 |
| **ASC 测试 Actor 构造** | **通过** | `CreateActorWithASC` 成功赋予 Authority、注册 ASC、初始化 ActorInfo 并挂载 AttributeSet。 |
| **临时 DataAsset 构造** | **通过** | `CreateTransientClassInfo`、`CreateTransientStatRegistry` 与 `CreateTransientTagRegistry` 均在 TransientPackage 下有效生成。 |
| **Sim 组件挂载** | **通过** | `AddSimNPCComponent` 成功为 Actor 注册组件并绑定 Owner。 |
| **示例自动化测试** | **通过** | `CoreGAS.Baseline.Scaffold` 测试代码已注册并随模块编译。 |
