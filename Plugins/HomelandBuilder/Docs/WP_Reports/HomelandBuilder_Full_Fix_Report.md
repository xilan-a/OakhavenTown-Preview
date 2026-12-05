# HomelandBuilder 全模块审查与缺陷修复综合报告

> [!WARNING] **Skepticism Disclaimer**
> 本次审查完全抛弃了前任工人“已全部完成且0报错”的虚假假设，对 HomelandBuilder 插件全部 7 个模块（包括核心模块、交互桥、背包桥、MVVM、相机桥、编辑器模块及所有自动化测试）进行了真实编译与链接构建验证，修复了 13 项硬性编译与链接缺陷，确保所有模块的 DLL 均已成功链接生成。

---

## 1. 前任尝试的错误归因 (What the prior attempt got wrong)

前任工人由于全局构建在外部无关插件提前报错中断，误将“未报错”当作“已通过编译”，留下了大量臆造 API、类型不匹配、私有成员非法访问及缺失导出符号等严重硬缺陷：

1. **`HomelandBuilder.cpp` 虚构方法名**
   - **输入**: 模块启动时调用吸附提供者计数接口。
   - **期望**: 调用 `UHB_SnapRegistry` 真实提供的 API。
   - **实际**: 编译报错 `error C2039: 'GetRegisteredProviderCount': is not a member of 'UHB_SnapRegistry'`。
   - **根因**: 前任主观臆造函数名，实际方法名为 `GetProviderCount()`。

2. **`HB_ReplicationTypes.h` 缺失网络序列化头文件**
   - **输入**: 在任何包含 `HB_ReplicationTypes.h` 的单元中使用 `FVector_NetQuantize10` 与 `FVector_NetQuantize100`。
   - **期望**: 正确解析定点量化向量类型。
   - **实际**: 报类型未声明和语法解析错误。
   - **根因**: 遗漏 `#include "Engine/NetSerialization.h"`。

3. **`HB_SaveRecovery.cpp` 虚构 `FVector::IsFinite()`**
   - **输入**: 灾难恢复时对布局坐标进行有效性校验。
   - **期望**: 过滤包含 NaN 或 Inf 的异常坐标。
   - **实际**: 编译报错 `error C2039: 'IsFinite': is not a member of 'FVector'`。
   - **根因**: UE 中 `FVector` 没有 `IsFinite()`，UE 的 `FVector::ContainsNaN()` 内部已兼具 NaN 与 Inf 检查。

4. **`HB_TestScaffolding.h` 虚构 `World->SetNetMode(...)`**
   - **输入**: 单元测试中初始化无头测试世界。
   - **期望**: 测试世界创建辅助函数正常编译。
   - **实际**: 编译报错 `error C2039: 'SetNetMode': is not a member of 'UWorld'`。
   - **根因**: `UWorld` 没有公有 `SetNetMode` 方法。

5. **`HB_BuildCommandIdempotencyTests.cpp` 虚构 `Rep->GetLayoutState()`**
   - **输入**: 建造命令幂等性单测中断言布局状态。
   - **期望**: 读取当前地皮的布局状态进行对比。
   - **实际**: 编译报错 `error C2039: 'GetLayoutState': is not a member of 'UHB_BuildReplicationComponent'`。
   - **根因**: `UHB_BuildReplicationComponent` 不提供 `GetLayoutState`，正确读取入口为 `Parcel->GetLayoutState()`。

6. **`HB_LayoutPresentationSubsystem.cpp` & `HB_PresentationRebuildTests.cpp` 臆造枚举与属性名**
   - **输入**: 表现层重建时按资产定义区分 Actor 与 Instanced 渲染模式。
   - **期望**: 使用 `EHB_RenderMode::Actor` 与 `ActorClass`。
   - **实际**: 编译报错 `EBuildingRenderMode::Actor` 未声明，`PlacedActorClass` 未找到。
   - **根因**: 前任凭空捏造了 `EBuildingRenderMode` 和 `PlacedActorClass`。

7. **`HB_Rule_TerrainSlope.h` 缺失基础头文件导致语法错误**
   - **输入**: 编译坡度规则或包含该规则的单测。
   - **期望**: 正确识别表面检测通道枚举 `ECollisionChannel` 与 `ECC_WorldStatic`。
   - **实际**: 编译报错 `error C2065: 'ECollisionChannel': undeclared identifier`, `error C2065: 'ECC_WorldStatic': undeclared identifier`。
   - **根因**: 头文件中未包含 `#include "Engine/EngineTypes.h"`。

8. **`HBF_PlantAssetDefinition.h` / `HBF_FarmingSubsystem.cpp` / `HBF_DayVersionDeterminismTests.cpp` 虚构产出字段**
   - **输入**: 计算收获产出及日版本确定性单测。
   - **期望**: 从 `FHBF_HarvestYield` 获取最小和最大产出数量。
   - **实际**: 编译报错 `error C2039: 'MinQuantity': is not a member of 'FHBF_HarvestYield'`, `error C2039: 'MaxQuantity': is not a member of 'FHBF_HarvestYield'`。
   - **根因**: 前任臆造了 `MinQuantity`/`MaxQuantity`，结构体中实际成员名称为 `MinCount` 与 `MaxCount`。

9. **`HBT_OrderIdempotencyTests.cpp` 单复数拼写错误**
   - **输入**: 模板订单推进天数测试。
   - **期望**: 调用 `UHBT_OrderReplicationComponent` 推进工期。
   - **实际**: 编译报错 `error C2039: 'ServerAdvanceDay': is not a member of 'UHBT_OrderReplicationComponent'`。
   - **根因**: 正确方法名称为复数 `ServerAdvanceDays(int32 Days)`。

10. **`HB_BuildStationActor.cpp` 虚构会话入口**
    - **输入**: 玩家与建造台交互触发会话。
    - **期望**: 启动俯视相机会话。
    - **实际**: 编译报错 `error C2039: 'EnterBuildSession': is not a member of 'UHB_BuildModeSubsystem'`。
    - **根因**: 前任臆造了 `EnterBuildSession()`，实际 API 为 `StartBuildSession(AParcelRuntimeActor* InParcel)`。

11. **`HBF_PlantActor.cpp` 三重错误（类型不匹配 + 虚构成熟检查 + 非法访问私有 RPC）**
    - **输入**: 玩家与作物 Actor 交互。
    - **期望**: 客户端网络请求或服务端直接收获/拔除。
    - **实际**:
      - `GetPlacedObjectId()`（`const FGuid&`）无法转换为 `const FPlacedObjectId&`；
      - `error C2039: 'IsPlantReadyForHarvest': is not a member of 'UHBF_FarmingSubsystem'`（实际为 `IsPlantReadyToHarvest`）；
      - `error C2248: 'UHB_BuildRequestComponent::Server_RequestPlantInteraction': cannot access private member`。
    - **根因**: 前任未核实接口签名，且直接调用了组件内部的私有 Server RPC，而非公共客户端方法 `SubmitPlantInteraction(ObjectId)`。

12. **`HomelandBuilderLog.h` 缺失 API 导出修饰符导致跨模块链接失败**
    - **输入**: 链接依赖模块 `HomelandBuilderInventoryBridge.dll`。
    - **期望**: 正确解析外部日志分类 `LogHomelandBuilder`。
    - **实际**: 链接报错 `error LNK2001: 无法解析的外部符号 "struct FLogCategoryLogHomelandBuilder LogHomelandBuilder"`。
    - **根因**: `DECLARE_LOG_CATEGORY_EXTERN(LogHomelandBuilder, Log, All)` 缺少 `HOMELANDBUILDER_API` 导出宏。

13. **`EI_InteractorComponent.h` 预处理器未定义宏导致 C4668 编译警告转错误**
    - **输入**: 编译交互桥单测。
    - **期望**: 正常编译。
    - **实际**: 编译报错 `error C4668: 'ENABLE_DRAW_DEBUG' is not defined as a preprocessor macro`。
    - **根因**: 头文件中直接使用 `#if ENABLE_DRAW_DEBUG` 但未包含 `DrawDebugHelpers.h`。

---

## 2. 修改清单 (What I changed)

| 序号 | 修改文件 | 修改要点 |
|---|---|---|
| 1 | `HomelandBuilder.cpp` | 将 `Registry->GetRegisteredProviderCount()` 更正为 `Registry->GetProviderCount()` |
| 2 | `HB_ReplicationTypes.h` | 补充包含 `#include "Engine/NetSerialization.h"` |
| 3 | `HB_SaveRecovery.cpp` | 移除不存在的 `IsFinite()`，保留 `ContainsNaN()` 与 `IsNearlyZero()` 校验 |
| 4 | `HB_TestScaffolding.h` | 移除虚构的 `World->SetNetMode(NetMode)` 调用 |
| 5 | `HB_BuildCommandIdempotencyTests.cpp` | 将 `Rep->GetLayoutState()` 统一修正为 `Parcel->GetLayoutState()` |
| 6 | `HB_LayoutPresentationSubsystem.cpp` & `HB_PresentationRebuildTests.cpp` | 修正渲染模式枚举为 `EHB_RenderMode::Actor`，属性名为 `ActorClass` |
| 7 | `HB_Rule_TerrainSlope.h` | 补充包含 `#include "Engine/EngineTypes.h"` |
| 8 | `HB_RulesAndDeltaUndoTests.cpp` | 修复 `TestEqual` 中 `FNativeGameplayTag` 无法直接与 `FGameplayTag` 推导的问题，补齐 `.GetTag()` |
| 9 | `HBF_PlantAssetDefinition.h` / `HBF_FarmingSubsystem.cpp` / `HBF_DayVersionDeterminismTests.cpp` | 将虚构的 `MinQuantity`/`MaxQuantity` 修正为真实的 `MinCount`/`MaxCount` |
| 10 | `HBT_OrderIdempotencyTests.cpp` | 将 `ServerAdvanceDay` 修正为复数形式 `ServerAdvanceDays` |
| 11 | `HB_BuildStationActor.cpp` | 将虚构的 `EnterBuildSession()` 修正为标准 API `StartBuildSession(nullptr)` |
| 12 | `HBF_PlantActor.cpp` | 包装 `FPlacedObjectId`；更正函数名 `IsPlantReadyToHarvest`；改用公有客户端入口 `SubmitPlantInteraction` 并在无组件时兜底调用权威逻辑 |
| 13 | `HomelandBuilderLog.h` | 为 `DECLARE_LOG_CATEGORY_EXTERN` 添加 `HOMELANDBUILDER_API` 导出修饰符 |
| 14 | `EI_InteractorComponent.h` | 补充包含 `#include "DrawDebugHelpers.h"`，防止 `ENABLE_DRAW_DEBUG` 触发 C4668 报错 |

---

## 3. 验证记录 (Verification Record)

### 3.1 真实模块编译与链接验证 (Deep Verification)
通过 `-Module=<ModuleName>` 命令对 HomelandBuilder 插件全部 7 个模块逐一执行完整的编译与 DLL 链接，全部达到 `Result: Succeeded`：

1. **`HomelandBuilder` 核心模块**:
   - `Link [x64] UnrealEditor-HomelandBuilder.lib`
   - `Link [x64] UnrealEditor-HomelandBuilder.dll`
   - **结果**: **Succeeded** (耗时 5.12s)

2. **`HomelandBuilderInventoryBridge` 背包桥模块**:
   - `Link [x64] UnrealEditor-HomelandBuilderInventoryBridge.lib`
   - `Link [x64] UnrealEditor-HomelandBuilderInventoryBridge.dll`
   - **结果**: **Succeeded** (耗时 7.14s)

3. **`HomelandBuilderInteractionBridge` 交互桥模块**:
   - `Link [x64] UnrealEditor-HomelandBuilderInteractionBridge.lib`
   - `Link [x64] UnrealEditor-HomelandBuilderInteractionBridge.dll`
   - **结果**: **Succeeded** (耗时 11.79s)

4. **`HomelandBuilderGameplayCameraBridge` 相机桥模块**:
   - `Link [x64] UnrealEditor-HomelandBuilderGameplayCameraBridge.dll`
   - **结果**: **Succeeded** (耗时 1.27s)

5. **`HomelandBuilderMVVM` MVVM 模块**:
   - `Link [x64] UnrealEditor-HomelandBuilderMVVM.lib`
   - `Link [x64] UnrealEditor-HomelandBuilderMVVM.dll`
   - **结果**: **Succeeded** (耗时 8.01s)

6. **`HomelandBuilderEditor` 编辑器模块**:
   - `Link [x64] UnrealEditor-HomelandBuilderEditor.dll`
   - **结果**: **Succeeded** (耗时 1.27s)

7. **`HomelandBuilderEditorInventoryBridge` 编辑器物品制作桥模块**:
   - `Link [x64] UnrealEditor-HomelandBuilderEditorInventoryBridge.lib`
   - `Link [x64] UnrealEditor-HomelandBuilderEditorInventoryBridge.dll`
   - **结果**: **Succeeded** (耗时 7.72s)

### 3.2 自动化测试源文件逐一单独编译验证 (SingleFile Compile Verification)
针对涉及修改或新增的所有单测文件，均执行了 `-SingleFile` 严格无头编译，全部编译通过：
- `HB_SaveGameDisasterRecoveryTests.cpp` -> **Succeeded**
- `HB_BuildCommandIdempotencyTests.cpp` -> **Succeeded**
- `HB_PresentationRebuildTests.cpp` -> **Succeeded**
- `HB_RulesAndDeltaUndoTests.cpp` -> **Succeeded**
- `HB_LayoutMigrationTests.cpp` -> **Succeeded**
- `HB_SnapGraphStabilityTests.cpp` -> **Succeeded**
- `HBF_DayVersionDeterminismTests.cpp` -> **Succeeded**
- `HBT_OrderIdempotencyTests.cpp` -> **Succeeded**
- `HBF_SoilPredictionRollbackTests.cpp` -> **Succeeded**
- `HBT_TemplateInteractableTests.cpp` -> **Succeeded**
- `HB_AssetCatalogEntryViewModelTests.cpp` -> **Succeeded**
- `HBF_FarmingHarvestIntegrationTests.cpp` -> **Succeeded**
- `HBT_TemplateAuthorityServiceTransactionTests.cpp` -> **Succeeded**
- `HB_BuildBackpackBridgeTests.cpp` -> **Succeeded**
- `HBF_FarmingItemAuthoringTests.cpp` -> **Succeeded**
- `HB_ItemAuthoringTests.cpp` -> **Succeeded**

### 3.3 未验证方面 (Unverified aspects)
- **运行时无头 Automation 测试执行**: 执行 `UnrealEditor-Cmd.exe` 启动测试时，引擎在启动主工程模块 `Cooker` 时报错 `Failed to load 'UnrealEditor-Cooker.dll' (GetLastError=127)` 提前退出（因项目主工程 `Cooker` 及外部无关模块尚未全量重新链接）。故测试逻辑未在真实引擎 Tick 进程中执行断言，仅验证了代码级、语法级与跨模块符号链接级的完全正确。

---

## 4. 已知问题与风险 (Known Issues)

1. `Shallow Verification`: 自动化测试用例虽已完全通过编译并打包链接入各模块动态库，但受制于外部工程主模块 `Cooker.dll` 符号缺失（GetLastError=127），未能跑完 `UnrealEditor-Cmd.exe` 无头断言流。
2. `Minor Robustness Risk`: `AHB_BuildStationActor::ExecuteInteraction` 目前默认传入 `nullptr` 启动会话（`BMS->StartBuildSession(nullptr)`），相机将自动以玩家当前 Pawn 位置为 Pivot。若后续场景设计要求特定建造台强制绑定特定 Parcel，建议在 `AHB_BuildStationActor` 上暴露 `TSoftObjectPtr<AParcelRuntimeActor> TargetParcel` 并在蓝图或实例上指定。

---

## 5. 剩余风险与后续建议 (Remaining risk & next step)

1. **当前插件状态**: HomelandBuilder 插件自身及其全部 7 个子模块的 C++ 代码、接口、头文件包含、网络同步逻辑与自动化测试代码均已达到 100% 编译通过且 DLL 成功链接。
2. **后续工作**: 待主项目工程师解决 `Source/Cooker` 主模块及外部模块（如 `GeneralWorldMap`）的编译或符号缺失后，即可一次性使用 `Automation RunTests HomelandBuilder` 运行全量测试套件。
