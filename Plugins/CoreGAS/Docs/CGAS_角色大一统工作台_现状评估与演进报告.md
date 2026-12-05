# CGAS 角色大一统工作台 —— 现状评估与演进路线报告

> 日期：2026-10-25 · 分支：fix/camera-overlap
> 范围：Plugins/CoreGAS（运行时 + CoreGASEditor 工作台）与 NormalInventory/SimpleDialogue_Quest/CoreCombat/主模块的耦合现状全量核查
> 结论先行：**工作台"壳子"已达到甚至超过 NIEditor 水平，但"大一统"的核心闭环（DA 关联 → 组件自动装配）一环都没接通——扩展点全部建好，全工程零实现。直观编辑（UI 预览/3D 预览）目前完全没有。**

---

## 一、三个核心问题的直接回答

### Q1：现在的 CGAS 工作台足够完善吗？

**壳子完善，内核空置。** 具体拆开看：

已经做得很好的部分（多数能力 NIEditor 都没有）：

| 能力 | 现状 |
|---|---|
| 工作台入口 | 双击 `UCGAS_CharacterClassInfo` 资产即拦截进入（`AssetDefinition_CGAS_CharacterClassInfo.cpp:26-48`），带 Factory 新建即套预设 |
| Hero 横幅 | 头像/显示名/头衔/运行模式胶囊/CharacterTag 胶囊（未绑定橙色告警）/阵营/语言切换 EN·中文 |
| 实时校验 | `IsDataValid` 级联（含关联子 DA）+ 每个 Provider 的 `ValidateSection`，三态横幅可展开逐条看 |
| Tag 注册卡片 | 分类下拉 + 后缀 → 直接写 `DefaultGameplayTags.ini`，且 AssetRegistry 全库查重防冲突 |
| Diff 工具 | 会话基线快照对比（模式/身份/关联 DA/属性集/GE/能力覆盖/Sim 配置/晋升档案 五列彩徽章视图） |
| 预设模板 | 8 个（3 玩家 + 5 NPC，含可晋升卫兵） |
| SimPreview | **离线推演沙盒**——0.1s 步长快进 +10s/+60s/+300s、7 项属性进度条、活跃标签胶囊墙、事件时间线。这是全项目第一个"编辑器内模拟预览"，方向完全正确 |
| 本地化/测试 | 全 UI 双语；14 个编辑器自动化测试 |

空置的部分——恰是"大一统"要装的内容：

1. **导航里三个专属分组 `PRESENTATION & VISUALS`、`AI & BEHAVIOR`、`GAMEPLAY EXTENSIONS` 全部是纯占位**（`SCGAS_CharacterWorkbench.cpp:2189-2208`），等待外部 Provider 填充，而目前**零外部使用者**（全项目 grep 只命中 CoreGASEditor 自身与测试 Mock）。
2. **DA 本体没有任何外观/对话/任务/库存/StateTree 字段**：`CGAS_CharacterClassInfo.h` 全文无 SkeletalMesh/AnimBP/物理资产；Dialogue/Quest/Inventory 关键字在 CoreGAS 源码里只出现在注释和测试 Mock 里。AvatarIcon 只是 UI 头像贴图，不是 3D 外观。
3. **没有组合/继承机制**（无 ParentClassInfo、无 preset 混入、无层级覆盖）——"商人模板 + 精英怪加成"这类需求目前做不了。
4. **两套 NPC 定义并行、互不相通**：主模块 `AC_NPCCharacter` 继承 CoreGAS 的 `ASGAS_NPCPawn`，但对话/StateTree/交互组件全是 C++ 构造函数硬编码（`C_NPCCharacter.cpp:67-70`）；而 DA 里精心设计的 `AssociatedDataAssets` 容器在 NPC 身上无人消费（`USGAS_NPCComponent::CharacterClassInfo` 属性目前零调用方）。**工作台里配的东西和场景里 NPC 实际用的东西是两条路。**
5. 玩家侧也没接上：`AC_PlayerCharacter` 继承的是 GASP 的 `AGASPCharacterExample`（`C_PlayerCharacter.h:32`），初始化走 BPL 旧入口 `InitializeCharacterClassInfo`——该入口读的是**已废弃的平铺字段**并直接操作 ASC（`CGAS_BlueprintFunctionLibrary.cpp:70-155`），**不经过新四阶段管线，FeatureInstaller 回调永远不会触发**。

### Q2："DA 里关联后自动注册组件（如 NIComponent）"实现了吗？

**没有。机制全部就绪，但中间断了两环，链条从未通电。**

链条现状（✅ 已建 / ❌ 缺失）：

```
DA 关联库存 DA ──✅──> AssociatedDataAssets 容器（AssetClass 唯一键 + Scope + Bundle）
        │                （编辑器可增删改、级联校验、随 Bundle 预加载、FindAssociatedDataAsset<T>() 可查）
        ↓
   ❌ 环 1：没有任何"桥接模块"注册 FeatureInstaller
        │   （ICGAS_CharacterFeatureInstaller 接口已设计好：OnCharacterInitialized /
        │    OnCharacterPromotedToFull / OnCharacterDemotedToSim + 执行优先级，
        │    头文件注释甚至写好了蓝图："Appearance=10 -> Inventory=20 -> AI/StateTree=50"，
        │    Stage_Finalize 会遍历回调——但全工程零注册，唯一使用者是测试 Mock，
        │    Mock 名字就叫 InventoryModule/AppearanceModule）
        ↓
   ❌ 环 2：NormalInventory 侧没有"NPC 库存配置 DA"
        │   （现有 NPC 库存 = BP 手动挂组件，或 AC_NPCCharacter 里 TMap<FGameplayTag,int32> 兜底，
        │    没有任何"预填内容"资产类型，也没有给 NPC 配库存的编辑器工具）
        ↓
   运行时自动 NewObject<UNI_InventoryBaseComponent> 并装配 —— 从未发生
```

也就是说：你设想的"工作台关联 WeaponDA 就把 Item 注册为武器"那条链，在 NIEditor 侧是通的（CoreCombatEditor 注册了 `CCB.Combat` 分区，反射读写 Fragment，不依赖主模块）；**CGAS 侧的同名接口 `ICGAS_CharacterEditorSectionProvider` 一行对标代码都写了（连泛型模板 `TCGAS_AssociatedAssetSectionProvider<T>` 都备好了），但没有任何插件来用，运行时装配层更是完全空白。**

现状水平一句话：**编辑器耦合通道 = 高速公路修好但没车上路；运行时组件装配 = 图纸上画好了桥，一根梁都没吊。**

### Q3：能否有更直观的编辑模式（如工作台里直接显示背包 UI）？

**现状：完全没有。** 工作台可视化仅三样——36×36 头像 2D 图标、SimPreview 数值推演沙盒、TagBitGrid 64 位位图。NIEditor 也只有 2D 图标预览（`MakeIconPreviewWidget`）。没有任何 3D 预览、运行时 UI 预览、拖拽编辑。

可行性判断（按性价比排序，详见第四节 Phase 3）：

1. **库存"图标网格"编辑器视图**（低难度，收益立竿见影）：不需要复用游戏 UMG——用 Slate 直接按 NI 的槽位/Manifest 数据渲染成图标墙 + 数量角标，点选弹出条目详情。编辑的是"初始库存"数据，不是运行时组件。
2. **3D 角色预览**（中难度）：`AdvancedPreviewScene + SViewport` 是引擎标准件，把 DA 关联的 Mesh/AnimBP/名牌偏移 Fragment 直接可视化，顺带解决"外观字段无处安放"的直观性。
3. **游戏 UMG 沙盒内嵌**（中高难度，分两档）：
   - 只读档：编辑器里造隐藏 Preview World + 假 PlayerController，`CreateWidget(WBP_背包)` 后 `TakeWidget()` 嵌入工作台分区——技术可行（UMG 转 Slate 是公开路径），"所见即玩家所得"。
   - 交互档（拖拽移动物品）：需要把 Slate 输入事件桥回 UMG，成本陡增，建议二期再说。
4. **PIE 一键试穿**（低成本高价值）：按钮触发"在主测试地图按当前 DA spawn 一个角色 + 自动打开背包 UI"，借真实运行时做最终校验，绕开编辑器模拟的所有边角。

---

## 二、现状盘点（支撑上述结论的细节）

### 2.1 DA（UCGAS_CharacterClassInfo，Schema V3 "星型解耦"）三层结构

| 层 | 内容 | 状态 |
|---|---|---|
| Identity | CharacterTag（全库查重）/ DisplayName / Title / AvatarIcon / FactionTag | ✅ 完整 |
| Extensions | **AssociatedDataAssets**（AssetClass 唯一键 + SoftObject + Scope=Always/FullGASOnly/SimNPCOnly + BundleGroup）+ **CharacterFragments**（TInstancedStruct，目前仅 1 个示例 NameplateOffset） | ✅ 容器就绪 / ❌ 无真实消费者 |
| Profile | 二选一后端：`UCGAS_FullProfile`（5 属性集/GE/等级曲线覆盖/能力+InputTag/复制模式）或 `UCGAS_SimProfile`（StatRegistry/初值/标签/阈值规则/**晋升 FullProfile**） | ✅ 完整且双向迁移（Promote/Demote 数值按比例换算） |

明确**不在** DA 里的：Mesh/动画蓝图/物理资产（外观）、对话、任务、库存、StateTree 资产、输入配置（InputConfig 是独立 DA，未关联）。

### 2.2 运行时初始化管线（四阶段，幂等）

`Stage_ResolveAssets → Stage_GrantFullGAS/GrantSimGAS → Stage_ApplyFullDefaults/ApplySimDefaults → Stage_Finalize`（`CGAS_CharacterInitializer.cpp:74-394`）。Finalize 阶段会：置 Ready 标签、**遍历 ICGAS_CharacterFeatureInstaller 回调**、广播 OnCharacterInitializedNative。Sim 分支已示范过"动态装配"该长什么样——按需 `NewObject<USGAS_NPCComponent>` 挂到任意 Actor（:266-279），晋升时动态创建 ASC（:421-427）。**说明给 NPC 动态挂库存/对话组件的技术路径在插件内部已有先例，缺的只是对外接口被用起来。**

AssociatedDataAssets 的运行时待遇：进 AssetBundle 打包（编辑器侧 `UpdateAssetBundleData`）→ 随角色按 Bundle 预加载（`CGAS_CharacterAssetLoader` 两级异步）→ 理论上可 `FindAssociatedDataAsset<T>()` 查询。**实际读取者只有一个 StatRegistry 解析路径，且主要被编辑器工作台调用。**

### 2.3 与 NIEditor 生态成熟度对比

| 维度 | NIEditor（Item 工作台） | CGAS 角色工作台 |
|---|---|---|
| Section 扩展接口 | `INI_ItemEditorSectionProvider` | `ICGAS_CharacterEditorSectionProvider`（注释明言对标前者） |
| 外部使用者 | **5 个**：CoreCombat、HomelandBuilder（建造/农耕两分区）、OmniCodex、主模块餐厅页 | **0 个** |
| 关联 DA 通道 | `FNI_AssociatedDataAssetsFragment` + 动态 CustomDA 页 + Create & Link / Open / Remove | `AssociatedDataAssets` + 动态 DA.<类名> 页 + 泛型模板基类（体验对齐） |
| 解耦手法典范 | CoreCombatEditor 纯反射读写主模块 Fragment 的 `WeaponDefinition` 属性，**不依赖主模块**；运行时 Fragment 解析 + ItemTag 映射兜底 | 尚无对手戏 |
| 预览 | 2D 图标 | 2D 头像 + **SimPreview 推演沙盒**（领先） |
| Diff/预设/本地化/测试 | 无 Diff | **全有**（领先） |

壳子层面 CGAS 工作台反而是更强的那个；差距全部在"有没有人用"和"运行时是否闭环"。

---

## 三、差距清单（按"大一统工作台"目标逐项对照）

| 目标能力 | 现状 | 差距定性 |
|---|---|---|
| 基础属性（Full GAS） | ✅ 属性集/GE/曲线覆盖/能力 | 无 |
| 大规模 NPC 模拟（Sim 后端）+ 晋升 | ✅ 完整（含存档、StateTree 晋升函数库） | 无 |
| 外观（Mesh/AnimBP/物理资产） | ❌ DA 无字段，靠 BP 子类手配 | 缺字段 + 缺装配 + 缺预览 |
| 库存（NI） | ❌ NPC 只能 BP 手挂组件或 TMap 兜底 | 缺配置 DA + 缺桥接 Installer + 缺编辑工具 |
| 对话（SDQ） | ❌ 需要 `USDQ_DialogueComponent` + `USDQ_DialogueInteractionComponent` 两个组件，目前 C++ 硬编码 | 缺 DA 关联语义 + 缺桥接 Installer |
| 任务 | ❌ 无任何接触 | 同上 |
| StateTree | ⚠️ CoreGAS 只提供"晋升开关函数库"；NPC 的 StateTree 挂接在主模块 C++ 里 | 缺 DA 字段 + 缺桥接 Installer |
| 组件自动装配 | ⚠️ FeatureInstaller 接口 + 优先级设计齐全，零注册 | **核心断点** |
| 组合/继承（模板混入） | ❌ 无 | 架构空缺 |
| 可视化编辑（UI/3D 预览） | ❌ 无（仅 SimPreview 数值沙盒） | 体验空缺 |
| NPC 生成器 | ⚠️ 仅餐厅顾客专用 spawner | 通用化缺口 |

---

## 四、演进路线建议

### Phase 1 —— 打通装配闭环（"大一统"的生死线）

原则：**CoreGAS 永不反向依赖业务插件**（沿用星型解耦模型与 CoreCombat 反射先例）。桥接代码放主模块或各业务插件的 Editor/Runtime 模块。

1. **做第一个 FeatureInstaller：库存桥**（建议放主模块或 NormalInventory 的桥模块）
   - 定义 `UNI_NPCInventoryProfile`（UPrimaryDataAsset）：初始条目（Item DA + 数量）、容量、是否商店模式。
   - 工作台里经 `AssociatedDataAssets` 关联它 → 泛型模板 `TCGAS_AssociatedAssetSectionProvider<UNI_NPCInventoryProfile>` 一行注册专属分区。
   - Installer（服务端权威，`HasAuthority()` 门）：`NewObject<UNI_InventoryBaseComponent>(Owner)` → `RegisterComponent` → 按 Profile 预填。多人注意点见 4.1。
2. **对话桥**：关联 `USDQ_NPCDefinition` / 对话资产 → Installer 自动挂 `USDQ_DialogueComponent` + `USDQ_DialogueInteractionComponent` 并填 NPCTag。这一步完成后，主模块 `AC_NPCCharacter` 的硬编码组装即可改为 DA 驱动。
3. **StateTree 桥**：SimProfile 或 Fragment 里加 StateTree 资产软引用 → Installer 挂 `UStateTreeComponent`。
4. **外观桥**：新增 `FCGAS_AppearanceFragment`（Mesh/AnimBP/物理资产/材质覆盖软引用）→ Installer 在服务端与客户端各自应用 `GetMesh()->SetSkeletalMesh(...)`（外观非权威状态，两端各配）。填满 `PRESENTATION & VISUALS` 分组。
5. **统一玩家入口**：把 `C_PlayerCharacter` 从 BPL 废弃字段路径迁到 `StartLoadingCharacterClass → CharacterInitializer` 管线，让 FeatureInstaller 对玩家同样生效（否则"玩家/NPC 一体化工作台"名不副实）。

> 做完 1-2 就已经能回答你最初的问题："DA 里关联后自动注册 NIComponent"——是的，从此成立。

### Phase 2 —— 编辑器生态与模板

- 依葫芦画瓢补齐各业务分区 Provider（对话预览节点列表、任务列表、StateTree 只读结构视图）。
- 预设模板从"属性预设"升级为"整角色预设"（商人=外观+库存+对话+StateTree 一键套）——依赖 Phase 1 的 Fragment 扩容。
- 引入**模板继承/混入**（ParentClassInfo 或 Preset Override 层），解决"精英怪=基础怪+加成"。

### Phase 3 —— 直观编辑（回答 Q3 的落地）

按第四节 Q3 的性价比顺序：

1. **库存图标网格分区**（Slate 图标墙 + 数量角标 + 点选详情；编辑 `UNI_NPCInventoryProfile`）。
2. **3D 角色预览**（AdvancedPreviewScene + SViewport；外观 Fragment 所见即所得；NameplateOffset Fragment 可在预览里可视化名牌位置）。
3. **UMG 沙盒内嵌（只读先行）**：隐藏 Preview World + 假 PC + `CreateWidget(游戏背包 WBP)->TakeWidget()` 嵌入工作台，"玩家看到什么我编辑时就看到什么"。交互（拖拽）二期。
4. **PIE 一键试穿**：按当前 DA 在 `Lvl_ThirdPerson` spawn 角色 + 自动开背包（遵守关卡铁律：默认主测试地图，绝不去大厅）。
5. 远期：把 SimPreview 的"推演"思想扩展到经济——库存 DA 配好后模拟 NPC 一天消耗/补货曲线。

### 4.1 工程红线（多人铁律相关）

- **动态组件复制**：对已上网的 Actor 运行时 `NewObject + RegisterComponent` 的复制组件，late-join 与重连场景有边角。NPC 装配发生在服务端 spawn 初始化期（FeatureInstaller 恰好在此回调），风险可控；但若追求绝对稳，可改"**预挂组件集合 + DA 开关激活**"（C++ 基类把可选组件全 CreateDefaultSubobject，DA 决定 Activate/Deactivate）——两条路都成立，建议 NPC 用动态装配（省内存，规模 200+），玩家用预挂。
- 所有 Installer 写操作 `HasAuthority()` 门；NPC 库存若需同步给客户端（商店浏览），走 NI 组件自身复制 + OwnerOnly 区分。
- 编辑器模块依赖方向：桥接 Provider/Installer 所在模块依赖 CoreGAS(CoreGASEditor)，反向禁止——与 MGC 插件"零项目系统引用"铁律同源。

---

## 五、总评

CGAS 工作台目前是一个**完成度很高的"空壳大厅"**：壳（布局/校验/Diff/预设/本地化/测试）达到甚至超过了 NIEditor 的水准，SimPreview 更是全项目首创的编辑器内推演范式；星型解耦的中枢 DA 和两后端（Full/Sim + 晋升）也是对的架构。但"大一统"的全部价值在**星臂**——外观、库存、对话、任务、StateTree 的关联与装配——而这部分现状是：**DA 容器空置、FeatureInstaller 零注册、三个专属导航组零填充、NPC 实际组装还写死在主模块 C++ 里、玩家入口还在废弃 API 上。**

用一句话回答你的三连问：
1. **完善吗？** 壳完善、芯未装——离"大一统工作台"差整整一个装配层 + 生态层。
2. **自动注册组件实现了吗？** 没有——接口全建好，一次都没被调用过；NIComponent 自动装配需要"桥接 Installer + NPC 库存配置 DA"两块新砖。
3. **直观编辑可行吗？** 完全可行且有清晰的性价比赛道——图标网格（快赢）→ 3D 预览 → UMG 沙盒只读 → 拖拽交互（远期）；SimPreview 已证明了"编辑器内模拟"在这套代码里的可行性。

建议把 Phase 1 的"库存桥 + 对话桥"作为下一个工作包立项：它们是验证整个星型模型能否通电的最小闭环，也是策划侧感知最强的一步。

---

## 附录：关键文件索引

| 主题 | 文件 |
|---|---|
| 工作台主面板 | `Plugins/CoreGAS/Source/CoreGASEditor/Private/CM/CharacterEditor/SCGAS_CharacterWorkbench.cpp` |
| 编辑器扩展接口 | `.../CoreGASEditor/Public/CharacterEditor/CGAS_CharacterEditorSectionProvider.h` |
| 模块注册 API | `.../CoreGASEditor/Public/CoreGASEditor.h`（RegisterCharacterEditorSection） |
| DA 定义 | `Plugins/CoreGAS/Source/CoreGAS/Public/CM/Data/CGAS_CharacterClassInfo.h` |
| 后端 Profile | `.../Public/CM/Data/CGAS_BackendProfile.h`（Full/Sim/晋升） |
| 初始化管线 + FeatureInstaller | `.../Public/CM/Init/CGAS_CharacterInitializer.h`（注释里有装配优先级蓝图） |
| 旧入口（玩家在用） | `.../Private/CM/Runtime/Utils/CGAS_BlueprintFunctionLibrary.cpp:70` |
| SimPreview 推演核心 | `.../Public/AM/Sim/Core/SGAS_SimCore.h` |
| NI 参考接口 | `Plugins/NormalInventory/Source/NormalInventoryEditor/Public/ItemEditor/NI_ItemEditorSectionProvider.h` |
| 武器耦合典范 | `Plugins/CoreCombat/Source/CoreCombatEditor/Private/ItemEditor/CCB_CombatItemEditorSection.cpp`（反射解耦） |
| NPC 硬编码组装现状 | `Source/Cooker/Private/Characters/C_NPCCharacter.cpp:67-70` |
| SDQ 挂接组件 | `Plugins/SimpleDialogue_Quest/.../SDQ_DialogueComponent.h` + `SDQ_DialogueInteractionComponent.h` |
