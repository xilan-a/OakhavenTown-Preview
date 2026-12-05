# 工作包交付报告: WP2.2 [CM] 资产加载策略（PrimaryAssetType、AssetBundle 细粒度划分、异步流加载与角色就绪契约）

## 1. 概述与目标达成情况
- **工作包编号**: WP2.2
- **所属阶段**: Phase 2 [CM] 角色模块重构
- **执行依据**: `<UserHome>\Desktop\CoreGAS 执行草案 v1.md`
- **达成状态**: 100% 达成并通过全量自动化测试与架构门禁

### 核心改造目标
1. **PrimaryAssetType 明确定义**:
   - `UCGAS_CharacterClassInfo` 规范实现 `UPrimaryDataAsset`，定义主资产类型 `PrimaryAssetType = "CGAS_CharacterClass"`；
   - 重写 `GetPrimaryAssetId()`，保证在资产管理框架（AssetManager）中作为一等公民被精准识别与索引。
2. **多态 AssetBundle 细粒度划分**:
   - 定义标准的 Bundle 常量：`Server`、`Client`、`Sim`；
   - 在 `UCGAS_FullProfile` 与 `UCGAS_SimProfile` 实现 `UpdateAssetBundleData` 与 `GetAssetPathsForBundles`：
     - `Server` Bundle：覆盖服务端必需的 `AttributeSets`、`DefaultAttributes`、`DefaultAbilities`；
     - `Client` Bundle：覆盖客户端必需的 `AttributeSets`（支持客户端预测与属性本地读取）；
     - `Sim` Bundle：覆盖仿真 NPC 运行所需的 `StatRegistryOverride`、`ThresholdRuleSets`；
   - 杜绝打开 ClassInfo 资产时产生全量级联硬加载。
3. **安全健壮的流式加载工具 (`FCGAS_CharacterAssetLoader`)**:
   - 封装 `FStreamableManager`，自动适配 UE 5.8 `UAssetManager::IsInitialized()`；
   - 提供 `LoadClassInfoAsync` 双阶段异步解析：先异步加载 ClassInfo 本身，再解析 Profile 异步拉取所选 Bundle 资产；
   - 提供 `LoadClassInfoSync` 同步保底加载，保障编辑器和自动化测试环境在单帧内确定性运行。
4. **角色就绪契约 (`ACGAS_CharacterBase`)**:
   - 增加 `CharacterClassInfoSoft`（`TSoftObjectPtr<UCGAS_CharacterClassInfo>`）；
   - 增加 `bIsCharacterReady` 状态与 `IsCharacterReady()` 查询方法；
   - 增加 `FCGAS_OnCharacterReady` 动态多播委托（`OnCharacterReady`），并在资源加载完毕后触发，解决未就绪状态下的空指针和时序竞争问题。

---

## 2. 变更文件清单

| 文件路径 | 变动类型 | 说明 |
| :--- | :--- | :--- |
| `Plugins/CoreGAS/Source/CoreGAS/Public/CM/Data/CGAS_BackendProfile.h` | 修改 | 声明 Bundle 常量、`UpdateAssetBundleData` 与 `GetAssetPathsForBundles` |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Data/CGAS_BackendProfile.cpp` | 修改 | 实现 FullProfile 与 SimProfile 的 Bundle 注册与路径收集 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/CM/Data/CGAS_CharacterClassInfo.h` | 修改 | 声明 `PrimaryAssetType`、重写 `GetPrimaryAssetId`、暴露 `GetAssetBundleDataRef()` |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Data/CGAS_CharacterClassInfo.cpp` | 修改 | 实现主资产 ID 与多态 Bundle 转发 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/CM/Runtime/Asset/CGAS_CharacterAssetLoader.h` | 新增 | 异步/同步 ClassInfo 及其 Bundle 资源加载器头文件 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Asset/CGAS_CharacterAssetLoader.cpp` | 新增 | 异步流式加载句柄调度与 Fallback 管理实现 |
| `Plugins/CoreGAS/Source/CoreGAS/Public/CM/Runtime/Character/CGAS_CharacterBase.h` | 修改 | 引入软引用 ClassInfo、异步加载驱动、就绪标记与 `OnCharacterReady` 委托 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Character/CGAS_CharacterBase.cpp` | 修改 | 实现角色异步加载流与就绪状态切换 |
| `Plugins/CoreGAS/Source/CoreGAS/Private/CM/Runtime/Tests/CGAS_CharacterAssetLoadingTests.cpp` | 新增 | 覆盖 PrimaryAssetId、AssetBundle 注册、无级联硬加载及就绪契约自动化测试 |

---

## 3. 自动化测试与验证证据

### 3.1 单元测试矩阵（全量 78 项通过）
- `CoreGAS.Character.AssetLoading.PrimaryAssetId`: **Success**
- `CoreGAS.Character.AssetLoading.AssetBundleDataRegistration`: **Success**
- `CoreGAS.Character.AssetLoading.NoCascadingHardLoad`: **Success**
- `CoreGAS.Character.AssetLoading.CharacterReadinessContract`: **Success**
- 其余 74 项存量测试全部 **Success**（0 Fail）。

### 3.2 依赖规范门禁
执行 `CheckDependencies.ps1` 结果：
- 扫描文件数: 57
- 违规引用项: 0 项（AM 模块严格零违规依赖 CM）
- 门禁状态: **PASSED**

---

## 4. 关键规则遵守核验
1. **忽略 MGC**: 严格未修改或触碰 `Plugins/MiniGameCollection`；
2. **禁止 Git 命令**: 全程未执行任何 Git 命令；
3. **C++ 单行条件规范**: 遵循 `if (!Ptr) return;` 无大括号规范；
4. **多人同步与安全性**: 资源异步加载完成前角色保持 `bIsCharacterReady == false`，加载后平滑广播 `OnCharacterReady`。
