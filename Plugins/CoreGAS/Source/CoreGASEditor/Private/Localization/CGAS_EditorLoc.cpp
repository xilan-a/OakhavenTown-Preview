// Copyright Epic Games, Inc. All Rights Reserved.

#include "Localization/CGAS_EditorLoc.h"

#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Internationalization/TextLocalizationResource.h"
#include "Misc/ConfigCacheIni.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

#include "Data/CGAS_CharacterClassInfo.h"
#include "Modules/CGAS_BackendProfile.h"
#include "Data/SGAS_StatRegistry.h"
#include "CoreGASEditor.h"

FCGAS_EditorLoc::FOnLanguageChanged FCGAS_EditorLoc::OnLanguageChanged;
bool FCGAS_EditorLoc::bInitialized = false;
ECGAS_EditorLanguage FCGAS_EditorLoc::CurrentLanguage = ECGAS_EditorLanguage::FollowEditor;

void FCGAS_EditorLoc::InitializeIfNeeded()
{
	if (bInitialized) return;
	bInitialized = true;

	// Read persisted language selection from dedicated CoreGAS section in EditorPerProjectIni
	FString SavedLang;
	if (GConfig && (GConfig->GetString(TEXT("CoreGAS.Localization"), TEXT("EditorLanguage"), SavedLang, GEditorPerProjectIni)
		|| GConfig->GetString(TEXT("Editor.Localization"), TEXT("Language"), SavedLang, GEditorPerProjectIni)))
	{
		if (SavedLang.Equals(TEXT("English"), ESearchCase::IgnoreCase) || SavedLang.Equals(TEXT("en"), ESearchCase::IgnoreCase)) CurrentLanguage = ECGAS_EditorLanguage::English;
		else if (SavedLang.Equals(TEXT("Chinese"), ESearchCase::IgnoreCase) || SavedLang.Equals(TEXT("SimplifiedChinese"), ESearchCase::IgnoreCase) || SavedLang.StartsWith(TEXT("zh"), ESearchCase::IgnoreCase)) CurrentLanguage = ECGAS_EditorLanguage::Chinese;
		else CurrentLanguage = ECGAS_EditorLanguage::FollowEditor;
	}

	ApplyDetailsLocalization();
}

ECGAS_EditorLanguage FCGAS_EditorLoc::GetCurrentLanguage()
{
	InitializeIfNeeded();
	return CurrentLanguage;
}

void FCGAS_EditorLoc::SetLanguage(ECGAS_EditorLanguage NewLanguage)
{
	InitializeIfNeeded();
	CurrentLanguage = NewLanguage;

	if (GConfig)
	{
		FString LangStr = TEXT("FollowEditor");
		if (CurrentLanguage == ECGAS_EditorLanguage::English) LangStr = TEXT("English");
		else if (CurrentLanguage == ECGAS_EditorLanguage::Chinese) LangStr = TEXT("Chinese");

		GConfig->SetString(TEXT("CoreGAS.Localization"), TEXT("EditorLanguage"), *LangStr, GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	ApplyDetailsLocalization();
	OnLanguageChanged.Broadcast();

	if (ICoreGASEditorModule::IsAvailable())
	{
		ICoreGASEditorModule::Get().BroadcastWorkbenchLanguageChanged();
	}
}

bool FCGAS_EditorLoc::ShouldUseChinese()
{
	InitializeIfNeeded();

	if (CurrentLanguage == ECGAS_EditorLanguage::Chinese) return true;
	if (CurrentLanguage == ECGAS_EditorLanguage::English) return false;

	// Follow Unreal Editor culture
	const FString TwoLetter = FInternationalization::Get().GetCurrentCulture()->GetTwoLetterISOLanguageName();
	return TwoLetter.Equals(TEXT("zh"), ESearchCase::IgnoreCase);
}

static const TMap<FName, FCGAS_EditorLocRow>& GetBuiltinLocEntries()
{
	static TMap<FName, FCGAS_EditorLocRow> Entries;
	if (Entries.Num() > 0) return Entries;

	auto AddEntry = [&](const FName& Key, const FText& EnText, const FText& EnTip, const FText& ZhText, const FText& ZhTip)
	{
		Entries.Add(Key, FCGAS_EditorLocRow(EnText, EnTip, ZhText, ZhTip));
	};

	// 1. Hero Banner
	AddEntry(TEXT("Hero_CharBadge"), INVTEXT("CHARACTER"), INVTEXT("Character Class Configuration Asset"), INVTEXT("角色"), INVTEXT("角色职业配置数据资产"));
	AddEntry(TEXT("Hero_ModeFullGAS"), INVTEXT("FullGAS"), INVTEXT("Full GAS Character Mode"), INVTEXT("完整 GAS"), INVTEXT("完整 GAS 角色模式"));
	AddEntry(TEXT("Hero_ModeSimulatedNPC"), INVTEXT("SimulatedNPC"), INVTEXT("Lightweight SimGAS NPC Mode"), INVTEXT("轻量 NPC"), INVTEXT("轻量 SimGAS NPC 模式"));
	AddEntry(TEXT("Hero_Unassigned"), INVTEXT("Unassigned"), INVTEXT("Unassigned character class"), INVTEXT("未命名角色"), INVTEXT("未指定角色名称"));
	AddEntry(TEXT("Hero_ArchConcrete"), INVTEXT("Concrete Character"), INVTEXT("Deterministic concrete character archetype"), INVTEXT("具体角色"), INVTEXT("确定性具体角色配置"));
	AddEntry(TEXT("Hero_ArchRandom"), INVTEXT("🎲 Random Template"), INVTEXT("Seed-driven randomized NPC template"), INVTEXT("🎲 随机角色模板"), INVTEXT("确定性随机种子驱动的角色模板"));
	AddEntry(TEXT("Hero_TagUnset"), INVTEXT("⚠ Unassigned CharacterTag"), INVTEXT("CharacterTag is not assigned"), INVTEXT("⚠ 未绑定 CharacterTag"), INVTEXT("尚未绑定唯一身份标签"));
	AddEntry(TEXT("Hero_Viewport_Tip"), INVTEXT("Toggle right-hand persistent 3D Pawn Viewport pane"), INVTEXT("Toggle right-hand persistent 3D Pawn Viewport pane"), INVTEXT("展开或折叠右侧常驻 3D 视口预览区"), INVTEXT("展开或折叠右侧常驻 3D 视口预览区"));
	AddEntry(TEXT("Hero_Btn_ViewportOn"), INVTEXT("3D Viewport (Expanded)"), INVTEXT("Collapse 3D Viewport"), INVTEXT("3D 视口 (已展开)"), INVTEXT("点击折叠右侧 3D 视口"));
	AddEntry(TEXT("Hero_Btn_ViewportOff"), INVTEXT("3D Viewport (Collapsed)"), INVTEXT("Expand 3D Viewport"), INVTEXT("3D 视口 (已折叠)"), INVTEXT("点击展开右侧 3D 视口"));
	AddEntry(TEXT("Hero_Diff_Tip"), INVTEXT("Open visual diff viewer to compare changes against baseline snapshot"), INVTEXT("Open visual diff viewer to compare changes against baseline snapshot"), INVTEXT("打开可视化差异对比窗口，与基线快照比对所有修改"), INVTEXT("打开可视化差异对比窗口，与基线快照比对所有修改"));
	AddEntry(TEXT("Hero_Btn_Diff"), INVTEXT("Diff"), INVTEXT("Compare against baseline snapshot"), INVTEXT("差异对比"), INVTEXT("对比当前资产与基线快照"));

	// 2. Navigation Groups
	AddEntry(TEXT("NavGroup_Base"), INVTEXT("BASE DEFINITION"), INVTEXT("Core character definitions"), INVTEXT("基础定义"), INVTEXT("角色核心身份定义与全局生命周期"));
	AddEntry(TEXT("NavGroup_FullGAS"), INVTEXT("FULL GAS SETUP"), INVTEXT("Full Ability System setup"), INVTEXT("完整 GAS 配置"), INVTEXT("完整能力系统属性集与技能配置"));
	AddEntry(TEXT("NavGroup_SimNPC"), INVTEXT("SIM NPC SETUP"), INVTEXT("Lightweight simulated NPC setup"), INVTEXT("轻量 NPC 配置"), INVTEXT("轻量模拟 NPC 属性表与紧凑位图配置"));
	AddEntry(TEXT("NavGroup_Visuals"), INVTEXT("PRESENTATION & VISUALS"), INVTEXT("Pawn appearance, skeletal mesh, animations, and sockets"), INVTEXT("外观与表现"), INVTEXT("模型、动画蓝图、挂载插槽与碰撞移动配置"));
	AddEntry(TEXT("NavGroup_AI"), INVTEXT("AI & BEHAVIOR"), INVTEXT("AI decision making, StateTree, and perception"), INVTEXT("AI 与行为决策"), INVTEXT("StateTree、感知与行为扩展配置"));
	AddEntry(TEXT("NavGroup_Extensions"), INVTEXT("GAMEPLAY EXTENSIONS"), INVTEXT("Modular external plugin gameplay extensions"), INVTEXT("玩法模块扩展"), INVTEXT("外部插件注册的专属业务配置页"));
	AddEntry(TEXT("NavGroup_Assoc"), INVTEXT("ASSOCIATED DATA ASSETS"), INVTEXT("Dynamically associated external DataAssets"), INVTEXT("关联数据资产"), INVTEXT("动态关联的外部子系统 DataAsset 列表"));
	AddEntry(TEXT("NavGroup_System"), INVTEXT("SYSTEM & DIAGNOSTICS"), INVTEXT("System and replication diagnostics"), INVTEXT("系统与诊断"), INVTEXT("多人网络同步模式与系统诊断"));

	// 3. Navigation Items
	AddEntry(TEXT("Nav_Overview"), INVTEXT("Overview"), INVTEXT("Core identity, runtime mode, and class configuration"), INVTEXT("角色概览"), INVTEXT("角色核心身份、运行模式与全局生命周期配置"));
	AddEntry(TEXT("Nav_PersonaBio"), INVTEXT("Persona & Bio"), INVTEXT("RPG character persona: surname/given name, gender, age, height (cm), weight (kg), personality tags, and biography"), INVTEXT("角色设定与档案"), INVTEXT("RPG 角色人设：姓名、性别、年龄、身高(cm)、体重(kg)、性格标签与人物传记"));
	AddEntry(TEXT("Nav_PawnConfig"), INVTEXT("Pawn & Appearance"), INVTEXT("Lightweight Pawn class, SkeletalMesh, AnimClass, sockets, collision, and FloatingPawnMovement"), INVTEXT("Pawn 实体与外观"), INVTEXT("轻量化 Pawn 类、骨骼网格体、动画蓝图、插槽挂件、球体碰撞与移动参数"));
	AddEntry(TEXT("Nav_RandomTemplate"), INVTEXT("Random Template"), INVTEXT("Weighted mesh pool, scale range, and randomized attribute/ability/tag pools"), INVTEXT("随机角色模板"), INVTEXT("加权网格体池、体型缩放区间、随机属性区间与随机能力/标签池"));
	AddEntry(TEXT("Nav_GASAttributes"), INVTEXT("GAS Attributes"), INVTEXT("AttributeSet class and initial base values overrides"), INVTEXT("GAS 属性集"), INVTEXT("AttributeSet 属性集与角色基础属性初值覆盖"));
	AddEntry(TEXT("Nav_Abilities"), INVTEXT("Abilities"), INVTEXT("GameplayAbilities granted upon initialization"), INVTEXT("初始能力集"), INVTEXT("角色生成初始化时赋予的 GameplayAbility 列表"));
	AddEntry(TEXT("Nav_SimStats"), INVTEXT("SimStats"), INVTEXT("Shared StatRegistry template and per-character overrides"), INVTEXT("模拟属性"), INVTEXT("全局共享 StatRegistry 模板与个体差异覆盖"));
	AddEntry(TEXT("Nav_SimTags"), INVTEXT("SimTags"), INVTEXT("Compact 64-bit bitmap tags for lightweight NPC states"), INVTEXT("模拟标签"), INVTEXT("轻量 NPC 状态用的 64 位紧凑网络位图标签"));
	AddEntry(TEXT("Nav_SimPreview"), INVTEXT("Sim Preview"), INVTEXT("Offline pure simulation step-through, fast-forwarding, and event timeline"), INVTEXT("模拟推演沙盒"), INVTEXT("离线纯 C++ 属性衰减推演、快进与状态跃迁时序日志"));
	AddEntry(TEXT("Nav_SystemInfo"), INVTEXT("System Info"), INVTEXT("Network replication mode, bandwidth cost, and diagnostics"), INVTEXT("系统诊断"), INVTEXT("多人网络同步模式、带宽开销评估与系统诊断"));

	// 4. Status Indicator
	AddEntry(TEXT("Status_Ready"), INVTEXT("Ready"), INVTEXT("Configuration is complete and valid"), INVTEXT("已就绪"), INVTEXT("当前配置完整有效"));
	AddEntry(TEXT("Status_Incomplete"), INVTEXT("Incomplete"), INVTEXT("Configuration requires attention or is empty"), INVTEXT("待完善"), INVTEXT("当前配置为空或需要注意"));
	AddEntry(TEXT("Status_NotApplicable"), INVTEXT("— Not applicable for SimNPC"), INVTEXT("Not applicable in SimulatedNPC runtime mode"), INVTEXT("— 轻量 NPC 模式不适用"), INVTEXT("当前处于轻量 NPC 模式，此项配置不生效"));
	AddEntry(TEXT("Status_Invalid"), INVTEXT("Invalid Asset"), INVTEXT("Target asset is invalid"), INVTEXT("资产无效"), INVTEXT("目标数据资产无效"));

	// 5. Section Headers
	AddEntry(TEXT("Section_Overview_Title"), INVTEXT("OVERVIEW"), INVTEXT("Core Overview"), INVTEXT("角色概览"), INVTEXT("角色核心身份与运行模式"));
	AddEntry(TEXT("Section_Overview_Desc"), INVTEXT("Core character identity, runtime mode, and global lifecycle configuration."), INVTEXT(""), INVTEXT("角色基础身份、运行模式与全局生命周期配置。"), INVTEXT(""));
	AddEntry(TEXT("Section_PersonaBio_Title"), INVTEXT("PERSONA & BIOGRAPHY"), INVTEXT("RPG Persona & Biography"), INVTEXT("角色设定与档案 (RPG Persona)"), INVTEXT("角色姓名、生理特征、性格标签与生平背景"));
	AddEntry(TEXT("Section_PersonaBio_Desc"), INVTEXT("RPG character surname/given name, gender, age, height (cm) with 3D mesh scale linkage, weight (kg), personality tags, and biography."), INVTEXT(""), INVTEXT("配置角色姓氏/名字、性别、年龄、身高(cm，支持自动折算联动 3D 模型缩放)、体重(kg)、性格特质标签与人物生平传记。"), INVTEXT(""));
	AddEntry(TEXT("Section_PawnConfig_Title"), INVTEXT("PAWN & APPEARANCE"), INVTEXT("Pawn Entity & Appearance"), INVTEXT("Pawn 实体与外观"), INVTEXT("轻量级 Pawn 类、模型、动画、挂件与移动参数"));
	AddEntry(TEXT("Section_PawnConfig_Desc"), INVTEXT("Lightweight Pawn class, SkeletalMesh, AnimClass, socket attachments, sphere collision, and FloatingPawnMovement setup."), INVTEXT(""), INVTEXT("配置轻量化 Pawn 类、骨骼网格体、动画蓝图、插槽挂件、碰撞半径与移动参数。"), INVTEXT(""));
	AddEntry(TEXT("Section_RandomTemplate_Title"), INVTEXT("RANDOM NPC TEMPLATE"), INVTEXT("Random NPC Template"), INVTEXT("随机角色模板"), INVTEXT("确定性种子驱动的外观、人设与属性随机池"));
	AddEntry(TEXT("Section_RandomTemplate_Desc"), INVTEXT("Weighted mesh pool, uniform scale range, optional socket attachments, and randomized attribute/ability/tag pools."), INVTEXT(""), INVTEXT("配置加权骨骼网格体池、体型缩放区间、可选挂件池以及随机属性/能力/标签抽取池。"), INVTEXT(""));
	AddEntry(TEXT("Section_GASAttributes_Title"), INVTEXT("GAS ATTRIBUTES"), INVTEXT("GAS Attributes"), INVTEXT("GAS 属性定义"), INVTEXT("GAS 属性集与初值覆盖"));
	AddEntry(TEXT("Section_GASAttributes_Desc"), INVTEXT("Core AttributeSet specification and designer-authored base value overrides."), INVTEXT(""), INVTEXT("核心 AttributeSet 属性集配置与策划基础属性初值覆盖。"), INVTEXT(""));
	AddEntry(TEXT("Section_Abilities_Title"), INVTEXT("STARTUP ABILITIES"), INVTEXT("Startup Abilities"), INVTEXT("初始能力集"), INVTEXT("初始化自动激活的能力集合"));
	AddEntry(TEXT("Section_Abilities_Desc"), INVTEXT("GameplayAbilities granted automatically upon character initialization."), INVTEXT(""), INVTEXT("角色生成并初始化时自动赋予激活的 GameplayAbility 列表。"), INVTEXT(""));
	AddEntry(TEXT("Section_SimStats_Title"), INVTEXT("SIMULATION STATS"), INVTEXT("Simulation Stats"), INVTEXT("NPC 模拟属性配置"), INVTEXT("NPC 属性表与初值覆盖"));
	AddEntry(TEXT("Section_SimStats_Desc"), INVTEXT("StatRegistry definition and per-character initial value overrides for simulated NPCs."), INVTEXT(""), INVTEXT("轻量 NPC 的属性注册表与个体差异初始数值覆盖。"), INVTEXT(""));
	AddEntry(TEXT("Section_SimTags_Title"), INVTEXT("SIMULATION TAGS"), INVTEXT("Simulation Tags"), INVTEXT("NPC 模拟标签与位图"), INVTEXT("NPC 初始状态标签"));
	AddEntry(TEXT("Section_SimTags_Desc"), INVTEXT("Compact 64-bit bitmap tags for lightweight NPC states and network replication."), INVTEXT(""), INVTEXT("用于轻量 NPC 状态与多人网络同步的 64 位紧凑压缩位图标签。"), INVTEXT(""));
	AddEntry(TEXT("Section_SimPreview_Title"), INVTEXT("SIMULATION PREVIEW & TRAJECTORY"), INVTEXT("Simulation Preview Sandbox"), INVTEXT("离线模拟推演沙盒"), INVTEXT("脱离关卡实时预览属性衰减与阈值跃迁"));
	AddEntry(TEXT("Section_SimPreview_Desc"), INVTEXT("Offline pure simulation step-through, fast-forwarding, and event timeline."), INVTEXT(""), INVTEXT("离线纯 C++ 模拟单步推演、时间快进与阈值事件时间线。"), INVTEXT(""));
	AddEntry(TEXT("Section_System_Title"), INVTEXT("SYSTEM & DIAGNOSTICS"), INVTEXT("System Diagnostics"), INVTEXT("系统与网络诊断"), INVTEXT("网络同步与开销分析"));
	AddEntry(TEXT("Section_System_Desc"), INVTEXT("Network replication architecture, bandwidth evaluation, and asset status."), INVTEXT(""), INVTEXT("多人网络同步架构、带宽消耗评估与资产状态诊断。"), INVTEXT(""));

	// 6. Notices and Banners
	AddEntry(TEXT("SimMode_Warning_Title"), INVTEXT("⚠️ Mode Notice"), INVTEXT(""), INVTEXT("⚠️ 运行模式提示"), INVTEXT(""));
	AddEntry(TEXT("SimMode_Warning_Desc"), INVTEXT("This character is configured as [SimulatedNPC]. GAS Attributes and Abilities are not loaded at runtime. NPC uses 64-bit compact bitmap and server tick decay."), INVTEXT(""), INVTEXT("当前角色配置为 [SimulatedNPC] 轻量 NPC 模式。运行时不会加载 GAS 属性集与能力，而是采用 64 位紧凑位图与服务端周期衰减。"), INVTEXT(""));
	AddEntry(TEXT("SimStats_Registry_Missing"), INVTEXT("⚠️ Notice: No StatRegistry override specified. Using Project Settings default."), INVTEXT(""), INVTEXT("⚠️ 提示：未指定独立的属性表覆盖，运行时将使用 Project Settings 中的全局默认表。"), INVTEXT(""));
	AddEntry(TEXT("SimStats_Registry_Ok"), INVTEXT("✓ Using StatRegistry: {0}"), INVTEXT(""), INVTEXT("✓ 正在使用属性表：{0}"), INVTEXT(""));
	AddEntry(TEXT("SimTags_Bitmap_Status"), INVTEXT("64-Bit Network Bitmap Status"), INVTEXT(""), INVTEXT("64 位网络位图映射状态"), INVTEXT(""));
	AddEntry(TEXT("SimTags_Bitmap_Info"), INVTEXT("Configured {0} of 64 bits in the registry. Unmapped tags will not replicate over the network."), INVTEXT(""), INVTEXT("注册表中已映射 {0} / 64 个位。未映射位图的 Tag 将无法通过轻量网络广播。"), INVTEXT(""));
	AddEntry(TEXT("System_SyncCard_Title"), INVTEXT("Multiplayer Replication Architecture"), INVTEXT(""), INVTEXT("多人游戏网络同步架构"), INVTEXT(""));
	AddEntry(TEXT("System_FullGAS_Info"), INVTEXT("• FullGAS: Uses full AbilitySystemComponent (ASC), replicated attributes and active gameplay effects. Typical bandwidth: ~100 B/s per actor."), INVTEXT(""), INVTEXT("• FullGAS：使用完整 AbilitySystemComponent (ASC)，复制属性与活跃 GameplayEffect。典型带宽开销：每个 Actor 约 100 字节/秒。"), INVTEXT(""));
	AddEntry(TEXT("System_SimGAS_Info"), INVTEXT("• SimulatedNPC: Uses SGAS 64-bit bitmask and server-only tick simulation. Low network footprint. Typical bandwidth: ~4 B/s per actor."), INVTEXT(""), INVTEXT("• SimulatedNPC：使用 SGAS 64 位位图与纯服务端周期衰减，极低网络负载。典型带宽开销：每个 Actor 约 4 字节/秒。"), INVTEXT(""));
	AddEntry(TEXT("System_AssetCard_Title"), INVTEXT("Asset Information"), INVTEXT(""), INVTEXT("资产状态信息"), INVTEXT(""));
	AddEntry(TEXT("System_AssetPath_Label"), INVTEXT("Package: {0}"), INVTEXT(""), INVTEXT("资源包路径：{0}"), INVTEXT(""));
	AddEntry(TEXT("System_AssetClass_Label"), INVTEXT("Native Class: {0}"), INVTEXT(""), INVTEXT("原生 C++ 类：{0}"), INVTEXT(""));

	// 7. Toolbar & Actions
	AddEntry(TEXT("Toolbar_Language"), INVTEXT("Language"), INVTEXT("Select workbench display language"), INVTEXT("语言"), INVTEXT("切换工作台显示语言"));
	AddEntry(TEXT("Toolbar_LangFollow"), INVTEXT("Follow Unreal Editor"), INVTEXT("Follow current Unreal Editor culture setting"), INVTEXT("跟随编辑器"), INVTEXT("跟随当前虚幻编辑器界面语言设置"));
	AddEntry(TEXT("Toolbar_LangEn"), INVTEXT("English (英文)"), INVTEXT("Force English display"), INVTEXT("English (英文)"), INVTEXT("强制使用英文显示"));
	AddEntry(TEXT("Toolbar_LangZh"), INVTEXT("简体中文 (Chinese)"), INVTEXT("Force Simplified Chinese display"), INVTEXT("简体中文 (Chinese)"), INVTEXT("强制使用简体中文显示"));
	AddEntry(TEXT("Btn_ExpandAll"), INVTEXT("Expand All"), INVTEXT("Expand all category groups"), INVTEXT("展开全部"), INVTEXT("展开所有属性分类组"));
	AddEntry(TEXT("Btn_CollapseAll"), INVTEXT("Collapse All"), INVTEXT("Collapse all category groups"), INVTEXT("折叠全部"), INVTEXT("折叠所有属性分类组"));

	// 8. Properties & Categories (Schema V1 & Common)
	AddEntry(TEXT("Prop_RuntimeMode"), INVTEXT("Runtime Mode"), INVTEXT("Selects which pages and runtime consumer are relevant in Character Workbench."), INVTEXT("角色运行模式"), INVTEXT("决定角色的运行时能力架构：FullGAS（完整能力系统）或 SimulatedNPC（轻量模拟系统）。"));
	AddEntry(TEXT("Prop_DefaultAttributes"), INVTEXT("Default Attributes Class"), INVTEXT("Base gameplay effect used for system/global defaults."), INVTEXT("默认属性集基础 GE"), INVTEXT("用于系统/全局默认数值的基础 GameplayEffect 类，初始属性覆盖表随后生效。"));
	AddEntry(TEXT("Prop_InitialAttributeOverrides"), INVTEXT("Initial Attribute Overrides"), INVTEXT("Designer-friendly per-character attribute base values."), INVTEXT("初始属性覆盖表"), INVTEXT("针对此角色的基础数值覆盖（生命值、体力、移速等），在基础 GE 之后执行。"));
	AddEntry(TEXT("Prop_DefaultAbilities"), INVTEXT("Default Abilities"), INVTEXT("Default abilities granted to the character on initialization."), INVTEXT("默认赋予能力集"), INVTEXT("角色生成初始化时自动赋予激活的 GameplayAbility 列表。"));
	AddEntry(TEXT("Prop_SimStatRegistryOverride"), INVTEXT("SimStat Registry Override"), INVTEXT("Optional per-archetype stat metadata/default table. Null uses CoreGAS project settings."), INVTEXT("NPC 属性表（可选覆盖）"), INVTEXT("轻量 NPC 使用的属性注册表；留空时使用 Project Settings 中的全局默认表。"));
	AddEntry(TEXT("Prop_SimInitialStatOverrides"), INVTEXT("Sim Initial Stat Overrides"), INVTEXT("Per-archetype initial values applied after the selected StatRegistry defaults."), INVTEXT("NPC 初始属性覆盖"), INVTEXT("针对当前 NPC 类型的模拟属性初始值覆盖（如饱食度、体力等）。"));
	AddEntry(TEXT("Prop_SimInitialTags"), INVTEXT("Sim Initial Tags"), INVTEXT("Human-facing starter tags. Runtime converts these to the internal bitmap."), INVTEXT("NPC 初始状态标签"), INVTEXT("轻量 NPC 初始拥有的状态标签，运行时自动映射为 64 位压缩位图。"));
	AddEntry(TEXT("Prop_SimThresholdRuleSets"), INVTEXT("Sim Threshold Rule Sets"), INVTEXT("Personality/threshold bundles evaluated by SimGAS on the server."), INVTEXT("NPC 阈值规则集"), INVTEXT("模拟属性跨越特定阈值时触发的行为或标签规则集。"));
	AddEntry(TEXT("Prop_bSimAutoSimulate"), INVTEXT("Auto Simulate"), INVTEXT("Whether the NPC stats are simulated automatically on the server tick."), INVTEXT("启用自动模拟衰减"), INVTEXT("是否由 SGAS 权威子系统在服务端自动进行周期衰减和更新。"));

	// Schema V2 Polymorphic Backend Profiles
	AddEntry(TEXT("Prop_AttributeSets"), INVTEXT("Attribute Sets"), INVTEXT("AttributeSet classes granted to this character."), INVTEXT("属性集列表"), INVTEXT("授予该角色的 AttributeSet 属性集类列表（Vital, Resource, Combat, Movement 等）。"));
	AddEntry(TEXT("Prop_ReplicationMode"), INVTEXT("Replication Mode"), INVTEXT("ASC network replication mode (Mixed for players, Minimal for NPCs)."), INVTEXT("网络复制模式"), INVTEXT("ASC 网络复制模式（玩家推荐 Mixed，战斗 NPC 可选 Minimal 以降低带宽）。"));
	AddEntry(TEXT("Prop_StatRegistryOverride"), INVTEXT("Stat Registry Override"), INVTEXT("Optional per-archetype stat metadata/default table. Null uses CoreGAS project settings."), INVTEXT("NPC 属性表覆盖"), INVTEXT("轻量 NPC 使用的属性注册表；留空时使用 Project Settings 中的全局默认表。"));
	AddEntry(TEXT("Prop_InitialStatOverrides"), INVTEXT("Initial Stat Overrides"), INVTEXT("Per-archetype initial values applied after the selected StatRegistry defaults."), INVTEXT("NPC 初始属性覆盖"), INVTEXT("针对当前 NPC 类型的模拟属性初始值覆盖（如饱食度、体力等，支持 FGameplayTag: Sim.Stat.*）。"));
	AddEntry(TEXT("Prop_InitialTags"), INVTEXT("Initial Tags"), INVTEXT("Human-facing starter tags. Runtime converts these to the internal bitmap."), INVTEXT("NPC 初始状态标签"), INVTEXT("轻量 NPC 初始拥有的状态标签，运行时自动映射为 64 位压缩位图。"));
	AddEntry(TEXT("Prop_ThresholdRuleSets"), INVTEXT("Threshold Rule Sets"), INVTEXT("Personality/threshold bundles evaluated by SimGAS on the server."), INVTEXT("NPC 阈值规则集"), INVTEXT("模拟属性跨越特定阈值时触发的行为或标签规则集资产列表。"));
	AddEntry(TEXT("Prop_bAutoSimulate"), INVTEXT("Auto Simulate"), INVTEXT("Whether the NPC stats are simulated automatically on the server tick."), INVTEXT("自动模拟属性衰减"), INVTEXT("是否由 SGAS 权威子系统在服务端自动进行周期衰减和更新。"));

	// Schema V3 Identity, Association & Promotion
	AddEntry(TEXT("Prop_CharacterTag"), INVTEXT("Character Tag"), INVTEXT("Global unique character identity gameplay tag (Characters.<Category>.<SubGroup>.<Name>)."), INVTEXT("角色唯一标签"), INVTEXT("角色全局唯一标识标签 (规范格式: Characters.<Category>.<SubGroup>.<Name>)。"));
	AddEntry(TEXT("Prop_CharacterDisplayName"), INVTEXT("Character Display Name"), INVTEXT("In-game display name for UI nameplates, dialogue, and compendium."), INVTEXT("角色显示名称"), INVTEXT("角色游戏内显示名称（支持本地化，用于 UI 名牌、对话气泡、图鉴）。"));
	AddEntry(TEXT("Prop_CharacterTitle"), INVTEXT("Character Title"), INVTEXT("Character title or occupational description."), INVTEXT("角色称号/职能"), INVTEXT("角色称号或职能描述（如“铁匠铺老板”、“王城守卫”）。"));
	AddEntry(TEXT("Prop_AvatarIcon"), INVTEXT("Avatar Icon"), INVTEXT("2D avatar texture for UI portraits, party frames, and dialogue bubbles."), INVTEXT("角色头像贴图"), INVTEXT("角色 2D 头像贴图（用于名牌、组队头像框、对话头像等）。"));
	AddEntry(TEXT("Prop_FactionTag"), INVTEXT("Faction Tag"), INVTEXT("Faction gameplay tag (e.g., Faction.Player, Faction.Hostile)."), INVTEXT("所属阵营标签"), INVTEXT("角色所属阵营标签（如 Faction.Player, Faction.Hostile, Faction.Neutral）。"));
	AddEntry(TEXT("Prop_AssociatedDataAssets"), INVTEXT("Associated Data Assets"), INVTEXT("Decoupled external subsystem data assets associated with this character."), INVTEXT("关联数据资产列表"), INVTEXT("星型解耦：关联此角色的外部子系统业务数据资产清单（背包、外观、AI等）。"));
	AddEntry(TEXT("Prop_CharacterFragments"), INVTEXT("Character Fragments"), INVTEXT("Inline polymorph character fragments providing lightweight modular configurations."), INVTEXT("角色内联片段"), INVTEXT("轻量内联扩展片段列表（TInstancedStruct），用于挂载零散模块配置。"));
	AddEntry(TEXT("Prop_bSupportsPromotionToFullGAS"), INVTEXT("Support FullGAS Promotion"), INVTEXT("Whether this lightweight NPC supports runtime dynamic promotion to FullGAS upon combat or interaction."), INVTEXT("支持动态晋升至 FullGAS"), INVTEXT("是否允许该轻量 NPC 在战斗或特定交互下动态晋升为 FullGAS 架构。"));
	AddEntry(TEXT("Prop_PromotionFullProfile"), INVTEXT("Promotion FullGAS Profile"), INVTEXT("FullGAS combat profile used when promoted from SimGAS."), INVTEXT("晋升后 FullGAS 战斗配置"), INVTEXT("当轻量 NPC 触发动态晋升至 FullGAS 时所采用的完整战斗与技能配置。"));

	AddEntry(TEXT("Prop_Attribute"), INVTEXT("Attribute"), INVTEXT("Gameplay attribute to override."), INVTEXT("目标属性"), INVTEXT("选择已经挂到角色 ASC 的属性。"));
	AddEntry(TEXT("Prop_InitialValue"), INVTEXT("Initial Value"), INVTEXT("Base value override for the attribute."), INVTEXT("覆盖初始值"), INVTEXT("覆盖该属性的 Base Value，支持按等级配置。"));
	AddEntry(TEXT("Prop_AbilityClass"), INVTEXT("Ability Class"), INVTEXT("Ability class to grant."), INVTEXT("能力类"), INVTEXT("需要赋予的角色能力类。"));
	AddEntry(TEXT("Prop_InputTag"), INVTEXT("Input Tag"), INVTEXT("Input tag to bind to this ability."), INVTEXT("输入绑定标签"), INVTEXT("用于触发该能力的输入标签（如 Input.LMB）。"));
	AddEntry(TEXT("Prop_AbilityLevel"), INVTEXT("Ability Level"), INVTEXT("Level of the ability to grant."), INVTEXT("能力等级"), INVTEXT("赋予该能力时的初始等级。"));

	// Schema V4 Persona, PawnConfig & RandomTemplate properties
	AddEntry(TEXT("Prop_ArchetypeMode"), INVTEXT("Archetype Mode"), INVTEXT("Concrete character vs seed-driven random template."), INVTEXT("角色构建模式"), INVTEXT("选择具体角色（确定性配置）或随机角色模板（确定性随机种子生成）。"));
	AddEntry(TEXT("Prop_MeshScaleMode"), INVTEXT("Mesh Scale Mode"), INVTEXT("Determines how 3D skeletal mesh scale is resolved in RandomTemplate mode."), INVTEXT("体型缩放来源模式"), INVTEXT("决定随机模板模式下 3D 网格体缩放的来源策略（自动兼容/缩放区间/身高折算/固定）。"));
	AddEntry(TEXT("Prop_SchemaVersion"), INVTEXT("Schema Version"), INVTEXT("Data asset schema version."), INVTEXT("数据结构版本"), INVTEXT("当前角色定义资产的 Schema 版本号。"));
	AddEntry(TEXT("Prop_Surname"), INVTEXT("Surname"), INVTEXT("Character family name / surname."), INVTEXT("姓氏"), INVTEXT("角色姓氏。"));
	AddEntry(TEXT("Prop_GivenName"), INVTEXT("Given Name"), INVTEXT("Character given / first name."), INVTEXT("名字"), INVTEXT("角色名字。"));
	AddEntry(TEXT("Prop_FullNameOverride"), INVTEXT("Full Name Override"), INVTEXT("Explicit full name overriding surname + given name."), INVTEXT("完整姓名覆盖"), INVTEXT("若非空则优先作为完整姓名，否则自动拼接姓氏与名字。"));
	AddEntry(TEXT("Prop_bSpaceBetweenNameParts"), INVTEXT("Space Between Name Parts"), INVTEXT("Insert space between surname and given name."), INVTEXT("姓与名之间插入空格"), INVTEXT("西式姓名勾选插入空格，中式姓名默认不加空格。"));
	AddEntry(TEXT("Prop_Nickname"), INVTEXT("Nickname"), INVTEXT("Character nickname or epithet."), INVTEXT("绰号/外号"), INVTEXT("角色外号、尊称或别名。"));
	AddEntry(TEXT("Prop_Gender"), INVTEXT("Gender"), INVTEXT("Character gender."), INVTEXT("性别"), INVTEXT("角色生理性别。"));
	AddEntry(TEXT("Prop_Age"), INVTEXT("Age"), INVTEXT("Character age in years."), INVTEXT("年龄"), INVTEXT("角色年龄（岁）。"));
	AddEntry(TEXT("Prop_HeightCm"), INVTEXT("Height (cm)"), INVTEXT("Character height in centimeters."), INVTEXT("身高 (cm)"), INVTEXT("角色身高（厘米）。"));
	AddEntry(TEXT("Prop_ReferenceHeightCm"), INVTEXT("Reference Height (cm)"), INVTEXT("Base reference height for 1.0x skeletal mesh scale."), INVTEXT("模型基准身高 (cm)"), INVTEXT("1.0 倍模型缩放对应的基准身高（厘米）。"));
	AddEntry(TEXT("Prop_bLinkHeightToMeshScale"), INVTEXT("Link Height to 3D Scale"), INVTEXT("Automatically compute uniform 3D mesh scale from HeightCm / ReferenceHeightCm."), INVTEXT("身高联动 3D 体型缩放"), INVTEXT("勾选后按身高/基准身高自动计算骨骼网格体等比缩放。"));
	AddEntry(TEXT("Prop_WeightKg"), INVTEXT("Weight (kg)"), INVTEXT("Character weight in kilograms."), INVTEXT("体重 (kg)"), INVTEXT("角色体重（千克）。"));
	AddEntry(TEXT("Prop_Occupation"), INVTEXT("Occupation"), INVTEXT("Character occupation or social role."), INVTEXT("职业/社会身份"), INVTEXT("角色职业或社会身份描述。"));
	AddEntry(TEXT("Prop_OriginPlace"), INVTEXT("Origin Place"), INVTEXT("Character hometown or origin."), INVTEXT("出身地/籍贯"), INVTEXT("角色出身地或籍贯。"));
	AddEntry(TEXT("Prop_PersonalityTags"), INVTEXT("Personality Tags"), INVTEXT("Fixed personality and character trait tags."), INVTEXT("性格与特质标签"), INVTEXT("角色固定性格特质 GameplayTag 集合。"));
	AddEntry(TEXT("Prop_VoiceStyleTag"), INVTEXT("Voice Style Tag"), INVTEXT("Voice tone / audio style tag."), INVTEXT("声线风格标签"), INVTEXT("角色语调或配音声线风格标签。"));
	AddEntry(TEXT("Prop_Biography"), INVTEXT("Biography"), INVTEXT("Character background story and biography."), INVTEXT("人物生平传记"), INVTEXT("角色背景故事与生平传记（支持多行）。"));

	// Category localization keys (using normalized '_' separator for '|' subcategories)
	AddEntry(TEXT("Cat_CoreGAS"), INVTEXT("CoreGAS"), INVTEXT("CoreGAS"), INVTEXT("CoreGAS 核心配置"), INVTEXT(""));
	AddEntry(TEXT("Cat_CoreGAS_Character"), INVTEXT("CoreGAS | Character"), INVTEXT("Character"), INVTEXT("CoreGAS | 角色配置"), INVTEXT(""));
	AddEntry(TEXT("Cat_CoreGAS_Identity"), INVTEXT("CoreGAS | Identity"), INVTEXT("Identity"), INVTEXT("CoreGAS | 角色身份"), INVTEXT(""));
	AddEntry(TEXT("Cat_CoreGAS_Extensions"), INVTEXT("CoreGAS | Extensions"), INVTEXT("Extensions"), INVTEXT("CoreGAS | 扩展资产"), INVTEXT(""));
	AddEntry(TEXT("Cat_CoreGAS_Defaults"), INVTEXT("CoreGAS | Defaults"), INVTEXT("Defaults"), INVTEXT("CoreGAS | 默认能力与属性"), INVTEXT(""));
	AddEntry(TEXT("Cat_CoreGAS_Attributes"), INVTEXT("CoreGAS | Attributes"), INVTEXT("Attributes"), INVTEXT("CoreGAS | 属性数值"), INVTEXT(""));
	AddEntry(TEXT("Cat_CoreGAS_FullGAS"), INVTEXT("CoreGAS | FullGAS"), INVTEXT("FullGAS"), INVTEXT("CoreGAS | 完整 GAS"), INVTEXT(""));
	AddEntry(TEXT("Cat_CoreGAS_SimNPC"), INVTEXT("CoreGAS | SimNPC"), INVTEXT("SimNPC"), INVTEXT("CoreGAS | 轻量 NPC 模拟"), INVTEXT(""));
	AddEntry(TEXT("Cat_CoreGAS_Pawn"), INVTEXT("CoreGAS | Pawn"), INVTEXT("Pawn"), INVTEXT("CoreGAS | Pawn 外观移动"), INVTEXT(""));
	AddEntry(TEXT("Cat_CoreGAS_Persona"), INVTEXT("CoreGAS | Persona"), INVTEXT("Persona"), INVTEXT("CoreGAS | 角色设定档案"), INVTEXT(""));
	AddEntry(TEXT("Cat_CoreGAS_RandomTemplate"), INVTEXT("CoreGAS | RandomTemplate"), INVTEXT("RandomTemplate"), INVTEXT("CoreGAS | 随机模板"), INVTEXT(""));

	// 9. Workbench Cards, Mode Switcher, Viewport, Presets, Diff & Validation
	AddEntry(TEXT("Dialog_SwitchMode_Title"), INVTEXT("Confirm Runtime Mode Switch"), INVTEXT(""), INVTEXT("确认切换运行模式"), INVTEXT(""));
	AddEntry(TEXT("Dialog_SwitchMode_Confirm"), INVTEXT("Switching runtime mode will discard current profile data and reset to target mode defaults.\n\nDo you want to continue?"), INVTEXT(""), INVTEXT("切换角色运行模式将丢弃当前模式的所有专属配置数据，并重置为目标模式的默认配置。\n\n是否确定要继续切换？"), INVTEXT(""));
	AddEntry(TEXT("Overview_ArchetypeSwitch_Title"), INVTEXT("Character Archetype Authoring Mode"), INVTEXT(""), INVTEXT("角色构建模式 (Concrete vs Random Template)"), INVTEXT(""));
	AddEntry(TEXT("Overview_Concrete_CardDesc"), INVTEXT("Deterministic character setup with fixed skeletal mesh, scale, attributes, and abilities for named characters."), INVTEXT(""), INVTEXT("确定性角色配置：直接放置于关卡或作为具名角色生成，使用固定的骨骼网格体、缩放、初始属性与能力列表。"), INVTEXT(""));
	AddEntry(TEXT("Overview_Random_CardDesc"), INVTEXT("Seed-driven randomized template for spawners and ambient crowds. Replicates only a 4-byte seed for deterministic parity across server and clients."), INVTEXT(""), INVTEXT("用于刷怪笼/野生小怪/群演 NPC 生成：基于确定性 RandomSeed 随机抽取网格体、体型缩放、挂件池、属性区间与能力/Tag 池，主客端仅同步 4B 种子即可完全一致还原。"), INVTEXT(""));
	AddEntry(TEXT("Arch_SwitchToConcrete"), INVTEXT("Switch to Concrete Character"), INVTEXT(""), INVTEXT("切换为具体角色"), INVTEXT(""));
	AddEntry(TEXT("Arch_SwitchToRandom"), INVTEXT("Switch to Random Template"), INVTEXT(""), INVTEXT("切换为随机模板"), INVTEXT(""));
	AddEntry(TEXT("Overview_ModeSwitch_Title"), INVTEXT("Runtime Execution Architecture & Profile"), INVTEXT(""), INVTEXT("运行时执行架构与多态 Profile"), INVTEXT(""));
	AddEntry(TEXT("Overview_FullGAS_CardDesc"), INVTEXT("Uses full AbilitySystemComponent (ASC), replicated attribute sets (Vital, Resource, Combat, Movement, Meta), and startup abilities. Designed for players and combat NPCs."), INVTEXT(""), INVTEXT("使用完整 AbilitySystemComponent (ASC)、网络复制属性集与初始技能，适用于玩家与重度战斗 NPC。"), INVTEXT(""));
	AddEntry(TEXT("Overview_SimGAS_CardDesc"), INVTEXT("Uses compact 64-bit bitmap tags and server-side decay simulation (~4 B/s network replication). Designed for ambient and life-simulation NPCs."), INVTEXT(""), INVTEXT("使用 64 位紧凑位图标签与服务端切片衰减模拟（约 4 B/s 极低带宽），适用于大量生活模拟 NPC。"), INVTEXT(""));
	AddEntry(TEXT("Mode_Active"), INVTEXT("✓ Active"), INVTEXT(""), INVTEXT("✓ 当前激活"), INVTEXT(""));
	AddEntry(TEXT("Mode_SwitchPrompt"), INVTEXT("Click to Switch"), INVTEXT(""), INVTEXT("点击切换"), INVTEXT(""));
	AddEntry(TEXT("Mode_CurrentlyActive"), INVTEXT("Currently Active"), INVTEXT(""), INVTEXT("当前已激活"), INVTEXT(""));
	AddEntry(TEXT("Mode_SwitchToFull"), INVTEXT("Switch to FullGAS"), INVTEXT(""), INVTEXT("切换为 FullGAS"), INVTEXT(""));
	AddEntry(TEXT("Mode_SwitchToSim"), INVTEXT("Switch to SimulatedNPC"), INVTEXT(""), INVTEXT("切换为 SimulatedNPC"), INVTEXT(""));
	AddEntry(TEXT("Mode_Full"), INVTEXT("FullGAS"), INVTEXT(""), INVTEXT("完整 GAS"), INVTEXT(""));
	AddEntry(TEXT("Mode_Sim"), INVTEXT("SimNPC"), INVTEXT(""), INVTEXT("轻量 NPC"), INVTEXT(""));

	AddEntry(TEXT("PickDAClass_Title"), INVTEXT("Select DataAsset Class to Associate"), INVTEXT(""), INVTEXT("选择要关联的 DataAsset 类型"), INVTEXT(""));
	AddEntry(TEXT("Btn_AddAssocDA"), INVTEXT("+ Add Associated DataAsset"), INVTEXT(""), INVTEXT("+ 添加关联 DataAsset"), INVTEXT(""));
	AddEntry(TEXT("Btn_AddAssocDA_Tip"), INVTEXT("Associate an external plugin DataAsset (inventory, dialogue, interaction, etc.)"), INVTEXT("Associate an external plugin DataAsset (inventory, dialogue, interaction, etc.)"), INVTEXT("关联外部插件的数据资产（如背包、交互、对话等）"), INVTEXT("关联外部插件的数据资产（如背包、交互、对话等）"));
	AddEntry(TEXT("Card_Tag_Title"), INVTEXT("Unique Identity GameplayTag & Conflict Scan"), INVTEXT(""), INVTEXT("GameplayTag 唯一身份标识与冲突自检"), INVTEXT(""));
	AddEntry(TEXT("Card_Tag_Desc"), INVTEXT("Each character definition must bind a globally unique CharacterTag (e.g., Characters.NPC.Merchant) used as the decoupled index key across external plugins."), INVTEXT(""), INVTEXT("每个角色资产必须绑定唯一的全局身份标签 (CharacterTag，如 Characters.NPC.Merchant)。外部插件均以此 Tag 作为星型解耦索引。"), INVTEXT(""));
	AddEntry(TEXT("Card_Tag_Current"), INVTEXT("Current Binding:"), INVTEXT(""), INVTEXT("当前绑定:"), INVTEXT(""));
	AddEntry(TEXT("Card_Tag_None"), INVTEXT("(Unassigned — enter or register a tag below)"), INVTEXT(""), INVTEXT("（未配置，请在下方快速输入或注册）"), INVTEXT(""));
	AddEntry(TEXT("TagInput_Hint"), INVTEXT("Enter new Tag (e.g., Characters.NPC.Merchant)"), INVTEXT(""), INVTEXT("输入新 Tag (例如 Characters.NPC.Merchant)"), INVTEXT(""));
	AddEntry(TEXT("Btn_RegisterTag"), INVTEXT("Bind & Register Tag"), INVTEXT(""), INVTEXT("绑定并注册此 Tag"), INVTEXT(""));
	AddEntry(TEXT("Tag_ConflictErr"), INVTEXT("Registration failed: Tag [{0}] is already used by asset [{1}]!"), INVTEXT(""), INVTEXT("注册失败：Tag [{0}] 已被资产 [{1}] 占用！"), INVTEXT(""));
	AddEntry(TEXT("Tag_Success"), INVTEXT("Bound CharacterTag: {0}"), INVTEXT(""), INVTEXT("成功绑定 CharacterTag: {0}"), INVTEXT(""));

	AddEntry(TEXT("Card_Preset_Title"), INVTEXT("Archetype Preset Templates"), INVTEXT(""), INVTEXT("角色原型预设模板"), INVTEXT(""));
	AddEntry(TEXT("Card_Preset_Desc"), INVTEXT("Initialize or reconfigure character with industry-standard archetypes (Player, Tank, Scout, NPC Citizen, Guard, Wildlife)."), INVTEXT(""), INVTEXT("一键套用开箱即用的标准角色原型预设（玩家、重装、游侠、平民、卫兵、可晋升卫兵、野生动物等）。"), INVTEXT(""));
	AddEntry(TEXT("Btn_ApplyPreset_Tip"), INVTEXT("Open the archetype template wizard to preview and apply presets"), INVTEXT("Open the archetype template wizard to preview and apply presets"), INVTEXT("打开角色预设模板向导，预览并一键应用配置"), INVTEXT("打开角色预设模板向导，预览并一键应用配置"));
	AddEntry(TEXT("Btn_OpenPresetPicker"), INVTEXT("Apply Archetype Preset..."), INVTEXT(""), INVTEXT("应用角色预设模板..."), INVTEXT(""));

	AddEntry(TEXT("Persona_SummaryFallback"), INVTEXT("Configure character name, gender, age, height (cm), weight (kg), and biography. Enable bLinkHeightToMeshScale to scale the 3D skeletal mesh automatically."), INVTEXT(""), INVTEXT("配置角色姓名、性别、年龄、身高(cm)、体重(kg)与人物生平。勾选 bLinkHeightToMeshScale 可按 身高/基准身高 自动缩放 3D 骨骼网格体。"), INVTEXT(""));
	AddEntry(TEXT("Persona_Btn_GoRandomPool"), INVTEXT("🎲 Configure Random Persona Pools"), INVTEXT(""), INVTEXT("🎲 配置随机姓名/年龄/身高池"), INVTEXT(""));
	AddEntry(TEXT("PawnConfig_ArchitectureHint"), INVTEXT("Lightweight APawn (ASGAS_NPCPawn = SphereCollision + SkeletalMesh + FloatingPawnMovement) is used by default. Mesh, animation, sockets, and collision changes sync immediately to the 3D Viewport."), INVTEXT(""), INVTEXT("当前工程默认采用轻量化 APawn (ASGAS_NPCPawn = SphereCollision + SkeletalMesh + FloatingPawnMovement) 替代重型 ACharacter。下方配置的网格体、动画、挂件与碰撞半径将实时同步至右侧 3D 视口预览。"), INVTEXT(""));
	AddEntry(TEXT("PawnConfig_Btn_RefreshViewport"), INVTEXT("🔄 Refresh 3D Viewport"), INVTEXT(""), INVTEXT("🔄 刷新 3D 视口"), INVTEXT(""));
	AddEntry(TEXT("Random_PreviewHint"), INVTEXT("Click Roll Seed to preview randomized appearance, scale, and attributes in the 3D Viewport."), INVTEXT(""), INVTEXT("点击右侧 Roll 按钮可在 3D 视口中实时测试不同随机种子的抽样结果。"), INVTEXT(""));
	AddEntry(TEXT("Random_Btn_RollPreview"), INVTEXT("🎲 Roll Seed Preview"), INVTEXT(""), INVTEXT("🎲 随机抽样演练 (Roll Seed)"), INVTEXT(""));
	AddEntry(TEXT("Random_AppearanceHeader"), INVTEXT("[Appearance & Scale Random Pools] Weighted meshes, scale range, optional attachments, and persona pools (RandomGeneration):"), INVTEXT(""), INVTEXT("[外观与人设随机池] 加权骨骼网格体池、体型缩放区间、可选挂件与随机人设池 (RandomGeneration):"), INVTEXT(""));
	AddEntry(TEXT("Random_FullGASHeader"), INVTEXT("[FullGAS Random Pools] Attribute value ranges (bRandomizeInRange) and weighted random ability pool (FullProfile):"), INVTEXT(""), INVTEXT("[FullGAS 数值与技能随机池] 初始属性区间 (勾选 bRandomizeInRange) 与加权随机能力池 (FullProfile):"), INVTEXT(""));
	AddEntry(TEXT("Random_SimGASHeader"), INVTEXT("[SimulatedNPC Random Pools] Stat value ranges and weighted SimTag pool (SimProfile):"), INVTEXT(""), INVTEXT("[SimulatedNPC 属性与标签随机池] 模拟属性随机区间与加权 SimTag 抽取池 (SimProfile):"), INVTEXT(""));
	AddEntry(TEXT("System_ReplicationSettings"), INVTEXT("GAS Replication Mode (FullProfile)"), INVTEXT(""), INVTEXT("GAS 网络复制模式 (FullProfile)"), INVTEXT(""));
	AddEntry(TEXT("Profile_NotInitialized_Title"), INVTEXT("Profile Subobject Not Initialized"), INVTEXT(""), INVTEXT("后端配置子对象尚未初始化"), INVTEXT(""));
	AddEntry(TEXT("Profile_NotInitialized_Desc"), INVTEXT("Click the button below to create and initialize the profile subobject inside an undoable transaction."), INVTEXT(""), INVTEXT("点击下方按钮在可撤销事务中创建并初始化对应配置子对象（只读浏览不会静默写入资产）。"), INVTEXT(""));
	AddEntry(TEXT("Profile_Btn_Initialize"), INVTEXT("+ Initialize Profile Subobject"), INVTEXT(""), INVTEXT("+ 初始化配置子对象"), INVTEXT(""));

	// 3D Viewport
	AddEntry(TEXT("Viewport_Header"), INVTEXT("Pawn 3D Viewport Preview"), INVTEXT(""), INVTEXT("Pawn 3D 视口预览"), INVTEXT(""));
	AddEntry(TEXT("Viewport_Btn_Focus"), INVTEXT("Focus"), INVTEXT("Reset camera focus to Pawn center"), INVTEXT("聚焦"), INVTEXT("重置相机聚焦到 Pawn 中心"));
	AddEntry(TEXT("Viewport_Focus_Tip"), INVTEXT("Reset camera focus to Pawn center"), INVTEXT("Reset camera focus to Pawn center"), INVTEXT("重置相机聚焦到 Pawn 中心"), INVTEXT("重置相机聚焦到 Pawn 中心"));
	AddEntry(TEXT("Viewport_Collision_Tip"), INVTEXT("Show or hide lightweight Pawn root collision sphere wireframe"), INVTEXT("Show or hide lightweight Pawn root collision sphere wireframe"), INVTEXT("显示或隐藏轻量级 Pawn 根碰撞球线框"), INVTEXT("显示或隐藏轻量级 Pawn 根碰撞球线框"));
	AddEntry(TEXT("Viewport_Btn_ColOn"), INVTEXT("● Collision"), INVTEXT(""), INVTEXT("● 碰撞球"), INVTEXT(""));
	AddEntry(TEXT("Viewport_Btn_ColOff"), INVTEXT("○ Collision"), INVTEXT(""), INVTEXT("○ 碰撞球"), INVTEXT(""));
	AddEntry(TEXT("Viewport_Anim_Tip"), INVTEXT("Play or pause preview animation"), INVTEXT("Play or pause preview animation"), INVTEXT("播放或暂停预览动画"), INVTEXT("播放或暂停预览动画"));
	AddEntry(TEXT("Viewport_Btn_AnimPlay"), INVTEXT("▶ Anim"), INVTEXT(""), INVTEXT("▶ 动画"), INVTEXT(""));
	AddEntry(TEXT("Viewport_Btn_AnimPause"), INVTEXT("⏸ Anim"), INVTEXT(""), INVTEXT("⏸ 动画"), INVTEXT(""));
	AddEntry(TEXT("Viewport_Roll_Tip"), INVTEXT("Roll a new deterministic seed and preview randomized appearance, scale, and attributes"), INVTEXT("Roll a new deterministic seed and preview randomized appearance, scale, and attributes"), INVTEXT("生成新的确定性随机种子 (Seed) 并在 3D 视口中预览随机外观、体型与属性"), INVTEXT("生成新的确定性随机种子 (Seed) 并在 3D 视口中预览随机外观、体型与属性"));
	AddEntry(TEXT("Viewport_Roll_DisabledTip"), INVTEXT("Only available in Random Template mode. Switch Archetype Mode in Overview to preview random seeds."), INVTEXT("Only available in Random Template mode. Switch Archetype Mode in Overview to preview random seeds."), INVTEXT("仅在「随机角色模板 (RandomTemplate)」模式下可用。请先在角色概览页切换构建模式。"), INVTEXT("仅在「随机角色模板 (RandomTemplate)」模式下可用。请先在角色概览页切换构建模式。"));
	AddEntry(TEXT("Viewport_Btn_Roll"), INVTEXT("🎲 Roll Seed"), INVTEXT(""), INVTEXT("🎲 随机测试"), INVTEXT(""));

	// Preset Picker & Templates
	AddEntry(TEXT("Preset_WinTitle"), INVTEXT("Apply Character Preset Archetype"), INVTEXT(""), INVTEXT("应用角色原型预设模板"), INVTEXT(""));
	AddEntry(TEXT("Preset_Dlg_Title"), INVTEXT("Character Preset Archetype Wizard"), INVTEXT(""), INVTEXT("角色原型预设向导"), INVTEXT(""));
	AddEntry(TEXT("Preset_Btn_Apply"), INVTEXT("Apply Preset"), INVTEXT(""), INVTEXT("应用预设"), INVTEXT(""));
	AddEntry(TEXT("Preset_Btn_Cancel"), INVTEXT("Cancel"), INVTEXT(""), INVTEXT("取消"), INVTEXT(""));
	AddEntry(TEXT("Preset_NoneSelected"), INVTEXT("Select a preset archetype"), INVTEXT(""), INVTEXT("请选择一个角色原型预设"), INVTEXT(""));
	AddEntry(TEXT("Preset_Detail_ModeFull"), INVTEXT("Target Architecture: FullGAS (Gameplay Ability System)"), INVTEXT(""), INVTEXT("目标架构：FullGAS（完整能力系统）"), INVTEXT(""));
	AddEntry(TEXT("Preset_Detail_ModeSim"), INVTEXT("Target Architecture: SimulatedNPC (Data-Driven Simulation)"), INVTEXT(""), INVTEXT("目标架构：SimulatedNPC（轻量数据驱动模拟）"), INVTEXT(""));
	AddEntry(TEXT("Preset_F_Sets"), INVTEXT("Attribute Sets:"), INVTEXT(""), INVTEXT("属性集:"), INVTEXT(""));
	AddEntry(TEXT("Preset_F_Overrides"), INVTEXT("Key Attributes:"), INVTEXT(""), INVTEXT("关键初始属性:"), INVTEXT(""));
	AddEntry(TEXT("Preset_F_Validation"), INVTEXT("Data Validation:"), INVTEXT(""), INVTEXT("校验合规性:"), INVTEXT(""));
	AddEntry(TEXT("Preset_F_ValDesc"), INVTEXT("100% compliant with FullGAS schema (5 core sets incl. MetaSet)"), INVTEXT(""), INVTEXT("100% 符合 FullGAS 规范（含 MetaSet 共 5 套核心属性集）"), INVTEXT(""));
	AddEntry(TEXT("Preset_F_SimNeeds"), INVTEXT("Initial Stats:"), INVTEXT(""), INVTEXT("初始模拟属性:"), INVTEXT(""));
	AddEntry(TEXT("Preset_F_SimTags"), INVTEXT("Initial Tags:"), INVTEXT(""), INVTEXT("初始状态标签:"), INVTEXT(""));
	AddEntry(TEXT("Preset_F_SimEngine"), INVTEXT("Auto-Simulate:"), INVTEXT(""), INVTEXT("自动模拟衰减:"), INVTEXT(""));
	AddEntry(TEXT("Preset_F_Promotion"), INVTEXT("FullGAS Promotion:"), INVTEXT(""), INVTEXT("动态晋升战斗:"), INVTEXT(""));
	AddEntry(TEXT("Preset_F_AutoSimOn"), INVTEXT("Enabled (bAutoSimulate = true)"), INVTEXT(""), INVTEXT("已启用 (bAutoSimulate = true)"), INVTEXT(""));
	AddEntry(TEXT("Preset_F_AutoSimOff"), INVTEXT("Disabled (bAutoSimulate = false)"), INVTEXT(""), INVTEXT("已禁用 (bAutoSimulate = false)"), INVTEXT(""));
	AddEntry(TEXT("Preset_Confirm_Apply"), INVTEXT("Applying archetype template '{0}' will configure and overwrite existing profile settings. Do you want to proceed?"), INVTEXT(""), INVTEXT("应用原型预设“{0}”将覆盖当前角色的 Profile 配置数据。\n\n是否确定继续？"), INVTEXT(""));
	AddEntry(TEXT("Tx_ApplyPreset"), INVTEXT("Apply Character Preset {0}"), INVTEXT(""), INVTEXT("应用角色预设 {0}"), INVTEXT(""));
	AddEntry(TEXT("Preset_Cat_FullGAS"), INVTEXT("FullGAS (Core Archetypes)"), INVTEXT(""), INVTEXT("FullGAS（核心战斗原型）"), INVTEXT(""));
	AddEntry(TEXT("Preset_Cat_SimNPC"), INVTEXT("SimulatedNPC (Lightweight)"), INVTEXT(""), INVTEXT("SimulatedNPC（轻量模拟原型）"), INVTEXT(""));
	AddEntry(TEXT("Preset_PlayerStd_Name"), INVTEXT("Standard Player Character"), INVTEXT(""), INVTEXT("标准玩家角色"), INVTEXT(""));
	AddEntry(TEXT("Preset_PlayerStd_Desc"), INVTEXT("Balanced player character with standard health (100), stamina (100), combat armor (5), and movement speed (600)."), INVTEXT(""), INVTEXT("均衡型标准玩家原型：生命 100、耐力 100、攻击 15、护甲 5、移速 600。"), INVTEXT(""));
	AddEntry(TEXT("Preset_PlayerTank_Name"), INVTEXT("Heavy Defender (Tank)"), INVTEXT(""), INVTEXT("重装守卫 / 坦克"), INVTEXT(""));
	AddEntry(TEXT("Preset_PlayerTank_Desc"), INVTEXT("High survivability character with elevated health (350), fortified armor (30), higher damage (25), but lower movement speed (450)."), INVTEXT(""), INVTEXT("高生存重装原型：生命 350、耐力 80、攻击 25、护甲 30、移速 450。"), INVTEXT(""));
	AddEntry(TEXT("Preset_PlayerScout_Name"), INVTEXT("Agile Scout (Ranger)"), INVTEXT(""), INVTEXT("敏捷游侠 / 刺客"), INVTEXT(""));
	AddEntry(TEXT("Preset_PlayerScout_Desc"), INVTEXT("Fast and lethal archetype with lower health (80), expansive stamina (220), high burst damage (40), and agile movement (800)."), INVTEXT(""), INVTEXT("高机动高爆发原型：生命 80、耐力 220、攻击 40、护甲 2、移速 800。"), INVTEXT(""));
	AddEntry(TEXT("Preset_NPCCitizen_Name"), INVTEXT("Town Citizen (Peaceful NPC)"), INVTEXT(""), INVTEXT("城镇平民 / 村民"), INVTEXT(""));
	AddEntry(TEXT("Preset_NPCCitizen_Desc"), INVTEXT("Standard civilian NPC driven by Hunger, Energy, and Mood needs. Pre-configured with active simulation enabled."), INVTEXT(""), INVTEXT("标准城镇平民 NPC：由饥饿、精力、心情驱动，开启自动模拟衰减。"), INVTEXT(""));
	AddEntry(TEXT("Preset_NPCGuard_Name"), INVTEXT("Town Sentinel (Guard)"), INVTEXT(""), INVTEXT("城镇卫兵 / 哨兵"), INVTEXT(""));
	AddEntry(TEXT("Preset_NPCGuard_Desc"), INVTEXT("Armed city defender with maximum energy and courage traits, monitoring perimeter security."), INVTEXT(""), INVTEXT("城镇巡逻卫兵：满精力与勇敢特质，负责城镇外围警戒。"), INVTEXT(""));
	AddEntry(TEXT("Preset_NPCWildPrey_Name"), INVTEXT("Wild Animal (Prey)"), INVTEXT(""), INVTEXT("野生动物 / 猎物"), INVTEXT(""));
	AddEntry(TEXT("Preset_NPCWildPrey_Desc"), INVTEXT("Docile wildlife sensitive to environment, with natural hunger/energy decay and skittish temperament."), INVTEXT(""), INVTEXT("温顺胆小的野生动物：带自然饥饿/精力衰减与胆小特质。"), INVTEXT(""));
	AddEntry(TEXT("Preset_NPCMerchant_Name"), INVTEXT("Town Merchant"), INVTEXT(""), INVTEXT("城镇商人"), INVTEXT(""));
	AddEntry(TEXT("Preset_NPCMerchant_Desc"), INVTEXT("Town merchant with fixed daily presence, disabled automatic decay, and merchant identity tags."), INVTEXT(""), INVTEXT("城镇固定商人：禁用自动属性衰减，携带商人身份标签。"), INVTEXT(""));
	AddEntry(TEXT("Preset_NPCPromotableGuard_Name"), INVTEXT("Promotable Guard (Sim + FullGAS Combat)"), INVTEXT(""), INVTEXT("可晋升战斗卫兵 (Sim + FullGAS)"), INVTEXT(""));
	AddEntry(TEXT("Preset_NPCPromotableGuard_Desc"), INVTEXT("Patrols at lightweight SimNPC 2Hz by default; instantly promotes to 66Hz FullGAS with pre-equipped combat attributes upon attack."), INVTEXT(""), INVTEXT("平时以轻量 SimNPC 2Hz 巡逻，受击或接敌时动态晋升为 66Hz FullGAS 战斗形态（HP=500, 攻击=40, 护甲=25）。"), INVTEXT(""));

	// Diff Viewer
	AddEntry(TEXT("Diff_Win_Title"), INVTEXT("Asset Diff Viewer - {0}"), INVTEXT(""), INVTEXT("资产差异对比 - {0}"), INVTEXT(""));
	AddEntry(TEXT("Diff_Refresh_Tip"), INVTEXT("Re-compare current editing asset with baseline snapshot"), INVTEXT("Re-compare current editing asset with baseline snapshot"), INVTEXT("重新比对当前编辑资产与基线快照"), INVTEXT("重新比对当前编辑资产与基线快照"));
	AddEntry(TEXT("Diff_Btn_Refresh"), INVTEXT("Refresh"), INVTEXT(""), INVTEXT("刷新"), INVTEXT(""));
	AddEntry(TEXT("Diff_Accept_Tip"), INVTEXT("Set current values as the new baseline snapshot"), INVTEXT("Set current values as the new baseline snapshot"), INVTEXT("将当前资产状态接受为新的基线快照"), INVTEXT("将当前资产状态接受为新的基线快照"));
	AddEntry(TEXT("Diff_Btn_Accept"), INVTEXT("Accept Baseline"), INVTEXT(""), INVTEXT("接受为新基线"), INVTEXT(""));
	AddEntry(TEXT("Diff_Col_Cat"), INVTEXT("Category"), INVTEXT(""), INVTEXT("分类"), INVTEXT(""));
	AddEntry(TEXT("Diff_Col_Item"), INVTEXT("Item Name"), INVTEXT(""), INVTEXT("字段 / 条目"), INVTEXT(""));
	AddEntry(TEXT("Diff_Col_Type"), INVTEXT("Status"), INVTEXT(""), INVTEXT("变更类型"), INVTEXT(""));
	AddEntry(TEXT("Diff_Col_Baseline"), INVTEXT("Baseline Value"), INVTEXT(""), INVTEXT("基线值"), INVTEXT(""));
	AddEntry(TEXT("Diff_Col_Current"), INVTEXT("Current Value"), INVTEXT(""), INVTEXT("当前值"), INVTEXT(""));
	AddEntry(TEXT("Diff_Empty_Notice"), INVTEXT("No differences detected. Current asset matches baseline."), INVTEXT(""), INVTEXT("未检测到任何差异，当前资产与基线完全一致。"), INVTEXT(""));
	AddEntry(TEXT("Diff_Summary_Identical"), INVTEXT("Asset Snapshot: Identical (0 Changes)"), INVTEXT(""), INVTEXT("资产快照对比：完全一致（0 项变更）"), INVTEXT(""));
	AddEntry(TEXT("Diff_Summary_Changed"), INVTEXT("Asset Snapshot: {0} Difference(s) Found"), INVTEXT(""), INVTEXT("资产快照对比：检测到 {0} 处变更"), INVTEXT(""));
	AddEntry(TEXT("Diff_Type_Added"), INVTEXT("+ Added"), INVTEXT(""), INVTEXT("+ 新增"), INVTEXT(""));
	AddEntry(TEXT("Diff_Type_Removed"), INVTEXT("- Removed"), INVTEXT(""), INVTEXT("- 移除"), INVTEXT(""));
	AddEntry(TEXT("Diff_Type_Modified"), INVTEXT("~ Modified"), INVTEXT(""), INVTEXT("~ 修改"), INVTEXT(""));

	// Validation Banner
	AddEntry(TEXT("Val_StatusInitial"), INVTEXT("Asset validation initializing..."), INVTEXT(""), INVTEXT("正在初始化资产数据校验..."), INVTEXT(""));
	AddEntry(TEXT("Val_Toggle_Tip"), INVTEXT("Toggle validation issue details"), INVTEXT("Toggle validation issue details"), INVTEXT("展开或折叠数据校验明细列表"), INVTEXT("展开或折叠数据校验明细列表"));
	AddEntry(TEXT("Val_Btn_Collapse"), INVTEXT("Collapse Details"), INVTEXT(""), INVTEXT("收起明细"), INVTEXT(""));
	AddEntry(TEXT("Val_Btn_Expand"), INVTEXT("Details"), INVTEXT(""), INVTEXT("查看明细"), INVTEXT(""));
	AddEntry(TEXT("Val_Recheck_Tip"), INVTEXT("Run asset data validation again"), INVTEXT("Run asset data validation again"), INVTEXT("重新执行资产数据完整性校验"), INVTEXT("重新执行资产数据完整性校验"));
	AddEntry(TEXT("Val_StatusErrors"), INVTEXT("Validation Failed: {0} Error(s), {1} Warning(s) found"), INVTEXT(""), INVTEXT("校验失败：发现 {0} 个错误、{1} 个警告"), INVTEXT(""));
	AddEntry(TEXT("Val_StatusWarnings"), INVTEXT("Validation Warning: {0} Potential issue(s) detected"), INVTEXT(""), INVTEXT("校验警告：发现 {0} 个潜在问题"), INVTEXT(""));
	AddEntry(TEXT("Val_StatusPassed"), INVTEXT("Asset Valid: Configuration and schema integrity verified"), INVTEXT(""), INVTEXT("校验通过：配置与数据结构完整性验证无误"), INVTEXT(""));

	AddEntry(TEXT("SimStats_PerChar_Title"), INVTEXT("[Per-Character] NPC Initial Overrides & Simulation Settings:"), INVTEXT(""), INVTEXT("【角色专属】NPC 差异初值覆盖与衰减设置："), INVTEXT(""));
	AddEntry(TEXT("SimStats_Shared_Title"), INVTEXT("[Shared Registry] Global Defaults, Max Values & Decay Rates (Stat Registry):"), INVTEXT(""), INVTEXT("【共享属性表】全局默认值、最大值与每分钟衰减率（Stat Registry）："), INVTEXT(""));

	AddEntry(TEXT("Sandbox_AccumulatedTime_Label"), INVTEXT("⏱ Elapsed Sim Time:"), INVTEXT(""), INVTEXT("⏱ 累计推演时长:"), INVTEXT(""));
	AddEntry(TEXT("Sandbox_AccumulatedTime_Format"), INVTEXT("+{0} s"), INVTEXT(""), INVTEXT("+{0} 秒"), INVTEXT(""));
	AddEntry(TEXT("Sandbox_Btn_10s_Tip"), INVTEXT("Fast-forward simulation by 10s"), INVTEXT("Fast-forward simulation by 10s"), INVTEXT("快进模拟 10 秒"), INVTEXT("快进模拟 10 秒"));
	AddEntry(TEXT("Sandbox_Btn_30s_Tip"), INVTEXT("Fast-forward simulation by 30s"), INVTEXT("Fast-forward simulation by 30s"), INVTEXT("快进模拟 30 秒"), INVTEXT("快进模拟 30 秒"));
	AddEntry(TEXT("Sandbox_Btn_60s_Tip"), INVTEXT("Fast-forward simulation by 60s (1m)"), INVTEXT("Fast-forward simulation by 60s (1m)"), INVTEXT("快进模拟 60 秒 (1分钟)"), INVTEXT("快进模拟 60 秒 (1分钟)"));
	AddEntry(TEXT("Sandbox_Btn_300s_Tip"), INVTEXT("Fast-forward simulation by 300s (5m)"), INVTEXT("Fast-forward simulation by 300s (5m)"), INVTEXT("快进模拟 300 秒 (5分钟)"), INVTEXT("快进模拟 300 秒 (5分钟)"));
	AddEntry(TEXT("Sandbox_Btn_Reset"), INVTEXT("↺ Reset to Initial"), INVTEXT(""), INVTEXT("↺ 重置到初值"), INVTEXT(""));
	AddEntry(TEXT("Sandbox_Btn_Reset_Tip"), INVTEXT("Clear simulation history and reset to character initial stats and tags"), INVTEXT("Clear simulation history and reset to character initial stats and tags"), INVTEXT("清除模拟推演记录，重置回角色初始属性与标签状态"), INVTEXT("清除模拟推演记录，重置回角色初始属性与标签状态"));

	AddEntry(TEXT("Sandbox_RealTimeStats_Title"), INVTEXT("📊 Real-Time Stats"), INVTEXT(""), INVTEXT("📊 当前属性状态看板 (Real-Time Stats)"), INVTEXT(""));
	AddEntry(TEXT("Sandbox_ActiveTags_Title"), INVTEXT("🏷 Active Status Tags"), INVTEXT(""), INVTEXT("🏷 活跃状态标签 (Active Status Tags)"), INVTEXT(""));
	AddEntry(TEXT("Sandbox_NoActiveTags"), INVTEXT("(No active simulation tags)"), INVTEXT(""), INVTEXT("（当前无激活的模拟状态标签）"), INVTEXT(""));
	AddEntry(TEXT("Sandbox_TimelineLog_Title"), INVTEXT("📜 Timeline Log"), INVTEXT(""), INVTEXT("📜 状态跃迁时序日志 (Timeline Log)"), INVTEXT(""));

	AddEntry(TEXT("Topology_FullGAS"),
		INVTEXT("• Asset Path: {0}\n• Primary Asset ID: {1}\n• Polymorphic Profile: UCGAS_FullProfile (Schema V4)\n\n[FullGAS Architecture Topology]\n• Attribute Sets: Vital, Resource, Combat, Movement, and Meta sets modularly granted.\n• Base GE & Overrides: DefaultAttributes sets baseline; InitialAttributeOverrides customizes per-character values.\n• Granted Abilities: DefaultAbilities registered to ASC with input bindings.\n• Network Cost: Mixed replication mode (~100 B/s per actor), with Minimal mode available for combat NPCs."),
		INVTEXT(""),
		INVTEXT("• 资产对象路径：{0}\n• Primary Asset ID：{1}\n• 当前多态 Profile：UCGAS_FullProfile (Schema V4)\n\n【FullGAS 运行时网络拓扑】\n• 属性集拆分：Vital (生命/护盾), Resource (耐力), Combat (战斗), Movement (移速), Meta (结算) 按需挂载。\n• 基础 GE 与覆盖：DefaultAttributes 提供基础属性；InitialAttributeOverrides 覆盖个体数值。\n• 能力清单：DefaultAbilities 权威授予并在 ASC 初始化时自动注册与输入绑定。\n• 网络同步开销：Mixed 模式下仅属性与部分 GE 同步（单 Actor ~100 B/s），支持 NPC Minimal 模式进一步降耗。"),
		INVTEXT(""));

	AddEntry(TEXT("Topology_SimGAS"),
		INVTEXT("• Asset Path: {0}\n• Primary Asset ID: {1}\n• Polymorphic Profile: UCGAS_SimProfile (Schema V4)\n\n[SimGAS Architecture Topology]\n• Shared Registry: StatRegistry provides shared metadata and base decay rates.\n• 64-Bit Bitmap: Runtime auto-compressed bitmap ({2} / 64 bits mapped), synchronizing only 64-bit mask.\n• Server Simulation: Time-sliced sub-stepped decay in USGAS_SimulationSubsystem (~4 B/s bandwidth).\n• Rule Engine: Threshold state changes, rate modifiers, global factors, and event impulses."),
		INVTEXT(""),
		INVTEXT("• 资产对象路径：{0}\n• Primary Asset ID：{1}\n• 当前多态 Profile：UCGAS_SimProfile (Schema V4)\n\n【SimGAS 运行时网络拓扑】\n• 共享属性表：StatRegistry 集中提供全局属性元数据与基础衰减速率。\n• 64 位压缩位图：底层运行时自动映射压缩实现（当前已映射 {2} / 64 个位），网络仅同步 64-bit 掩码。\n• 模拟衰减：由 USGAS_SimulationSubsystem 时间切片分桶驱动，单 Actor 仅 ~4 B/s 带宽。\n• 规则引擎：支持阈值状态转移、速率修正、环境因子与事件冲击。"),
		INVTEXT(""));

	return Entries;
}

const FCGAS_EditorLocRow* FCGAS_EditorLoc::FindRow(const FName& Key)
{
	const TMap<FName, FCGAS_EditorLocRow>& Entries = GetBuiltinLocEntries();
	return Entries.Find(Key);
}

FText FCGAS_EditorLoc::GetText(const FName& Key, const FText& FallbackEn)
{
	InitializeIfNeeded();
	const FCGAS_EditorLocRow* Row = FindRow(Key);
	if (!Row) return FallbackEn;

	const bool bZh = ShouldUseChinese();
	const FText& Chosen = bZh ? Row->Text_Zh : Row->Text_En;
	return Chosen.IsEmpty() ? FallbackEn : Chosen;
}

FText FCGAS_EditorLoc::GetTooltip(const FName& Key, const FText& FallbackEn)
{
	InitializeIfNeeded();
	const FCGAS_EditorLocRow* Row = FindRow(Key);
	if (!Row) return FallbackEn;

	const bool bZh = ShouldUseChinese();
	const FText& Chosen = bZh ? Row->Tooltip_Zh : Row->Tooltip_En;
	return Chosen.IsEmpty() ? FallbackEn : Chosen;
}

void FCGAS_EditorLoc::ApplyDetailsLocalization()
{
	const bool bZh = ShouldUseChinese();
	FTextLocalizationResource LocResource;

	TArray<UStruct*> StructsToLocalize = {
		UCGAS_CharacterClassInfo::StaticClass(),
		UCGAS_FullProfile::StaticClass(),
		UCGAS_SimProfile::StaticClass(),
		USGAS_StatRegistry::StaticClass(),
		FCGAS_InitialAttributeOverride::StaticStruct(),
		FCGAS_GrantedAbility::StaticStruct(),
		FCGAS_AssociatedDataAssetEntry::StaticStruct(),
		FCGAS_CharacterPersonaConfig::StaticStruct(),
		FCGAS_WeightedPersonalityTagEntry::StaticStruct(),
		FCGAS_PawnConfig::StaticStruct(),
		FCGAS_RandomGenerationConfig::StaticStruct(),
		FCGAS_WeightedMeshEntry::StaticStruct(),
		FCGAS_SocketAttachmentEntry::StaticStruct(),
		FCGAS_WeightedAbilityEntry::StaticStruct(),
		FCGAS_SimStatRange::StaticStruct(),
		FCGAS_WeightedSimTagEntry::StaticStruct()
	};

	for (UStruct* Struct : StructsToLocalize)
	{
		if (!Struct) continue;

		for (TFieldIterator<FProperty> PropIt(Struct); PropIt; ++PropIt)
		{
			FProperty* Prop = *PropIt;
			if (!Prop) continue;

			const FName PropKeyName = FName(*FString::Printf(TEXT("Prop_%s"), *Prop->GetName()));
			const FCGAS_EditorLocRow* Row = FindRow(PropKeyName);
			if (!Row) continue;

			const FString DisplayNameStr = (bZh ? Row->Text_Zh : Row->Text_En).ToString();
			const FString ToolTipStr = (bZh ? Row->Tooltip_Zh : Row->Tooltip_En).ToString();
			if (DisplayNameStr.IsEmpty()) continue;

			Prop->SetMetaData(TEXT("DisplayName"), *DisplayNameStr);
			if (!ToolTipStr.IsEmpty()) Prop->SetMetaData(TEXT("ToolTip"), *ToolTipStr);

			const FString GroupKey = Prop->GetFullGroupName(false);
			LocResource.AddEntry(TEXT("UObjectDisplayNames"), GroupKey, Prop->GetName(), DisplayNameStr, 0);
			if (!ToolTipStr.IsEmpty())
			{
				LocResource.AddEntry(TEXT("UObjectToolTips"), GroupKey, Prop->GetName(), ToolTipStr, 0);
				LocResource.AddEntry(TEXT("UObjectShortTooltips"), GroupKey, Prop->GetName(), ToolTipStr, 0);
			}
		}
	}

	static const TArray<FName> Categories = {
		TEXT("CoreGAS"),
		TEXT("CoreGAS|Character"),
		TEXT("CoreGAS|Identity"),
		TEXT("CoreGAS|Extensions"),
		TEXT("CoreGAS|Defaults"),
		TEXT("CoreGAS|Attributes"),
		TEXT("CoreGAS|FullGAS"),
		TEXT("CoreGAS|SimNPC"),
		TEXT("CoreGAS|Pawn"),
		TEXT("CoreGAS|Persona"),
		TEXT("CoreGAS|RandomTemplate")
	};

	for (const FName& CatName : Categories)
	{
		FString NormalizedCat = CatName.ToString();
		NormalizedCat.ReplaceInline(TEXT("|"), TEXT("_"));
		const FName CatKeyName = FName(*FString::Printf(TEXT("Cat_%s"), *NormalizedCat));
		const FCGAS_EditorLocRow* Row = FindRow(CatKeyName);
		if (!Row) continue;

		const FString CatDisplayStr = (bZh ? Row->Text_Zh : Row->Text_En).ToString();
		if (!CatDisplayStr.IsEmpty())
		{
			LocResource.AddEntry(TEXT("UObjectCategory"), CatName.ToString(), CatName.ToString(), CatDisplayStr, 0);
		}
	}

	if (!LocResource.IsEmpty())
	{
		FTextLocalizationManager::Get().UpdateFromLocalizationResource(LocResource);
	}
}
