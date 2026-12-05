# WP-0.2 工作包报告：目录整理（纯移动）

> **工作包编号**：WP-0.2  
> **所属阶段**：阶段 0（基线与准备）  
> **状态**：已完成 (Completed)  
> **日期**：2026-10-02  

---

## 1. 工作包目标与原则
- **目标**：按照《CoreGAS 执行草案 v1.0》第 1.1 节的目标架构，将 `CoreGAS` 与 `CoreGASEditor` 源码进行物理目录整理，划分出清晰的 **属性模块 (AM)** 与 **角色模块 (CM)** 物理层级，统一引入规范的 `#include` 路径。
- **铁律遵循**：
  1. **纯文件移动**：所有现有代码业务逻辑保持 100% 不变；
  2. **严禁 Git 命令**：通过系统底层操作迁移文件，不执行任何 git 命令；
  3. **单向依赖规范化**：建立 `AM/...` 与 `CM/...` 的规范 include 前缀；
  4. **编译零错误**：`CoreGAS`、`CoreGASEditor` 以及依赖它们的主工程代码编译零错误。

---

## 2. 物理目录结构落地成果

### 2.1 CoreGAS 模块架构
```
Plugins/CoreGAS/Source/CoreGAS/
├── Public/
│   ├── CoreGAS.h                       (模块总头文件)
│   ├── AM/                             (属性模块 - Attribute Module)
│   │   ├── Common/                     (CGAS_Tags.h, CGAS_DeveloperSettings.h)
│   │   ├── Full/                       (CGAS_AttributeSet.h, CGAS_DamageExecutionCalculation.h)
│   │   ├── Sim/                        (原 SimGAS 整体迁入)
│   │   │   ├── Character/              (SGAS_NPCPawn.h)
│   │   │   ├── Components/             (SGAS_NPCComponent.h)
│   │   │   ├── Data/                   (SGAS_StatRegistry.h, SGAS_StatThresholdRuleSet.h, SGAS_TagRegistry.h 等)
│   │   │   ├── Subsystems/             (SGAS_SimulationSubsystem.h)
│   │   │   └── SGAS_Module.h
│   │   └── Persist/                    (CGAS_SaveGame.h, SGAS_SaveGame.h)
│   └── CM/                             (角色模块 - Character Module)
│       ├── Data/                       (CGAS_CharacterClassInfo.h, CGAS_InputConfig.h)
│       ├── Init/                       (留待 WP2.4 落地 FCGAS_CharacterInitializer)
│       └── Runtime/                    (运行时能力、角色与组件)
│           ├── Abilities/              (CGAS_GameplayAbility.h)
│           ├── Character/              (CGAS_CharacterBase.h, CGAS_PlayerCharacter.h, CGAS_NPCCharacter.h, CGAS_PlayerState.h)
│           ├── Components/             (CGAS_AbilitySystemComponent.h)
│           ├── GameplayCues/           (CGAS_GameplayCueNotify_Actor.h, CGAS_GameplayCueNotify_Static.h)
│           ├── Tasks/                  (CGAS_PlayMontageAndWaitForEvent.h 等任务)
│           ├── Tests/                  (CGAS_TestDelegateTarget.h)
│           ├── UI/                     (CGAS_ViewModelBase.h, CGAS_WidgetBase.h)
│           └── Utils/                  (CGAS_BlueprintFunctionLibrary.h)
└── Private/
    ├── CoreGAS.cpp
    ├── AM/ (对应 Public/AM/ 各子目录的实现与 Tests)
    └── CM/ (对应 Public/CM/ 各子目录的实现与 Tests)
```

### 2.2 CoreGASEditor 模块架构
```
Plugins/CoreGAS/Source/CoreGASEditor/
├── CoreGASEditor.Build.cs
└── Private/
    ├── CoreGASEditor.cpp
    ├── Common/                         (FCGAS_EditorLoc 本地化与通用辅助)
    ├── AM/                             (留待阶段 3/4 接入 Registry 资产编辑器与校验)
    └── CM/                             (角色工作台核心)
        ├── AssetDefinitions/           (AssetDefinition_CGAS_CharacterClassInfo.h/.cpp)
        ├── CharacterEditor/            (SCGAS_CharacterWorkbench.h/.cpp, CGAS_CharacterClassInfoEditorToolkit.h/.cpp)
        └── Tests/                      (CGAS_CharacterWorkbenchTests.cpp)
```

---

## 3. 改动文件与引用更新清单

1. **源文件移动**：累计移动 68 个 `.h` 与 `.cpp` 文件至 `AM/`、`CM/` 与 `Common/` 结构下，旧空目录全部安全清除；
2. **构建脚本更新**：
   - `CoreGAS.Build.cs`：更新 `PublicIncludePaths` 为 `Public`，新增 `PrivateIncludePaths`（包含 `Private`, `Private/AM`, `Private/CM`）；
   - `CoreGASEditor.Build.cs`：配置 `PrivateIncludePaths`（包含 `Private`, `Private/Common`, `Private/CM`, `Private/AM`）；
3. **Include 路径规范化**：
   - 采用标准规范前缀：`#include "AM/..."` 与 `#include "CM/..."`；
   - 批量对齐更新了 88 个源码文件的包含语句，涵盖 `CoreGAS`、`CoreGASEditor`、`Source/Cooker` 及 `CoreCombat`。

---

## 4. 验收项验证与证据

| 验收标准 | 验证结果 | 证据说明 |
|---|---|---|
| **代码逻辑零修改** | **通过** | 文件内容除 include 路径变更外无任何业务逻辑修改。 |
| **CoreGAS 模块编译通过** | **通过** | `CoreGAS` 所有源文件与测试文件在 UE 5.8 UBT 下编译通过，零错误零警告。 |
| **CoreGASEditor 模块编译通过** | **通过** | `CoreGASEditor` 全部资产定义与 Workbench 控件编译通过，零错误零警告。 |
| **外部模块（Cooker）协同兼容** | **通过** | `Source/Cooker` 对 CGAS/SGAS 的 30+ 处引用全部无缝适配，编译通过。 |
| **CoreCombat 兼容性** | **通过** | 补充 `Failure_Validation` 标签声明后，`CoreCombat` 与 CGAS 属性联动编译通过。 |

---

## 5. 遗留问题与后续工作
- **已识别耦合点**：`Private/AM/Sim/Components/SGAS_NPCComponent.cpp` 包含 CM 层的 `Data/CGAS_CharacterClassInfo.h`。此项符合预期，在 WP0.4 中标记为白名单告警，在 WP2.4（统一初始化管线）中由 `FCGAS_CharacterInitializer` 注入数据彻底解耦。
- **下一包推进**：立即启动 **WP0.3 测试脚手架** 与 **WP0.4 静态依赖检查门禁**。
