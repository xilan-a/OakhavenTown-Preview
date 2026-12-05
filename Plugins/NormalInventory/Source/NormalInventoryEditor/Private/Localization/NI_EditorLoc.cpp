#include "Localization/NI_EditorLoc.h"

#include "Engine/DataTable.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Internationalization/TextLocalizationResource.h"
#include "Misc/ConfigCacheIni.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

#include "Data/NI_ItemDefinition.h"
#include "Types/NI_ItemFragment.h"
#include "NormalInventoryEditor.h"

FNI_EditorLoc::FOnLanguageChanged FNI_EditorLoc::OnLanguageChanged;
TStrongObjectPtr<UDataTable> FNI_EditorLoc::CachedDataTable;
bool FNI_EditorLoc::bInitialized = false;
bool FNI_EditorLoc::bAttemptedDataTableLoad = false;
ENI_EditorLanguage FNI_EditorLoc::CurrentLanguage = ENI_EditorLanguage::FollowEditor;
TOptional<bool> FNI_EditorLoc::LastAppliedDetailsUseChinese;
FDelegateHandle FNI_EditorLoc::CultureChangedHandle;

FString FNI_EditorLoc::GetDefaultAssetPath()
{
	return TEXT("/NormalInventory/Editor/Localization/DT_NI_EditorLoc");
}

bool FNI_EditorLoc::IsLocalizationAllowedForEnvironment(const bool bInIsRunningCommandlet, const bool bInIsEditor)
{
	return !bInIsRunningCommandlet && bInIsEditor;
}

void FNI_EditorLoc::InitializeIfNeeded()
{
	if (!IsLocalizationAllowedForEnvironment(IsRunningCommandlet(), GIsEditor)) return;
	if (bInitialized) return;
	bInitialized = true;

	// Read persisted language selection from EditorPerProjectUserSettings
	FString SavedLang;
	if (GConfig && (GConfig->GetString(TEXT("Editor.Localization"), TEXT("Language"), SavedLang, GEditorPerProjectIni)
		|| GConfig->GetString(TEXT("NormalInventory.Localization"), TEXT("EditorLanguage"), SavedLang, GEditorPerProjectIni)))
	{
		if (SavedLang.Equals(TEXT("English"), ESearchCase::IgnoreCase) || SavedLang.Equals(TEXT("en"), ESearchCase::IgnoreCase)) CurrentLanguage = ENI_EditorLanguage::English;
		else if (SavedLang.Equals(TEXT("Chinese"), ESearchCase::IgnoreCase) || SavedLang.Equals(TEXT("SimplifiedChinese"), ESearchCase::IgnoreCase) || SavedLang.StartsWith(TEXT("zh"), ESearchCase::IgnoreCase)) CurrentLanguage = ENI_EditorLanguage::Chinese;
		else CurrentLanguage = ENI_EditorLanguage::FollowEditor;
	}

	if (FInternationalization::IsAvailable() && !CultureChangedHandle.IsValid())
	{
		CultureChangedHandle = FInternationalization::Get().OnCultureChanged().AddStatic(&FNI_EditorLoc::HandleEditorCultureChanged);
	}

	EnsureLocalizationDataTable();
	ApplyDetailsLocalization();
}

void FNI_EditorLoc::Shutdown()
{
	if (CultureChangedHandle.IsValid() && FInternationalization::IsAvailable())
	{
		FInternationalization::Get().OnCultureChanged().Remove(CultureChangedHandle);
	}
	CultureChangedHandle.Reset();
	OnLanguageChanged.Clear();
	CachedDataTable.Reset();
	LastAppliedDetailsUseChinese.Reset();
	bAttemptedDataTableLoad = false;
	bInitialized = false;
	CurrentLanguage = ENI_EditorLanguage::FollowEditor;
}

void FNI_EditorLoc::HandleEditorCultureChanged()
{
	if (!IsLocalizationAllowedForEnvironment(IsRunningCommandlet(), GIsEditor)) return;
	if (CurrentLanguage != ENI_EditorLanguage::FollowEditor) return;

	ApplyDetailsLocalization();

	if (INormalInventoryEditorModule::IsAvailable())
	{
		INormalInventoryEditorModule::Get().BroadcastItemWorkbenchLanguageChanged();
	}

	OnLanguageChanged.Broadcast();
}

ENI_EditorLanguage FNI_EditorLoc::GetCurrentLanguage()
{
	InitializeIfNeeded();
	return CurrentLanguage;
}

void FNI_EditorLoc::SetLanguage(ENI_EditorLanguage NewLanguage)
{
	if (!IsLocalizationAllowedForEnvironment(IsRunningCommandlet(), GIsEditor)) return;
	InitializeIfNeeded();
	CurrentLanguage = NewLanguage;

	if (GConfig)
	{
		FString LangStr = TEXT("FollowEditor");
		if (CurrentLanguage == ENI_EditorLanguage::English) LangStr = TEXT("English");
		else if (CurrentLanguage == ENI_EditorLanguage::Chinese) LangStr = TEXT("Chinese");

		GConfig->SetString(TEXT("Editor.Localization"), TEXT("Language"), *LangStr, GEditorPerProjectIni);
		GConfig->SetString(TEXT("NormalInventory.Localization"), TEXT("EditorLanguage"), *LangStr, GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	ApplyDetailsLocalization();

	// 广播通知已加载的所有外部工作台扩展模块同步更新语言状态
	if (INormalInventoryEditorModule::IsAvailable())
	{
		INormalInventoryEditorModule::Get().BroadcastItemWorkbenchLanguageChanged();
	}

	OnLanguageChanged.Broadcast();
}

bool FNI_EditorLoc::ShouldUseChinese()
{
	if (IsLocalizationAllowedForEnvironment(IsRunningCommandlet(), GIsEditor))
	{
		InitializeIfNeeded();
	}

	if (CurrentLanguage == ENI_EditorLanguage::Chinese) return true;
	if (CurrentLanguage == ENI_EditorLanguage::English) return false;

	if (!FInternationalization::IsAvailable()) return false;
	const FString TwoLetter = FInternationalization::Get().GetCurrentCulture()->GetTwoLetterISOLanguageName();
	return TwoLetter.Equals(TEXT("zh"), ESearchCase::IgnoreCase);
}

static const TMap<FName, FNI_EditorLocRow>& GetBuiltinLocEntries()
{
	static TMap<FName, FNI_EditorLocRow> Entries;
	if (Entries.Num() > 0) return Entries;

	auto AddEntry = [&](const FName& Key, const FText& EnText, const FText& EnTip, const FText& ZhText, const FText& ZhTip)
	{
		FNI_EditorLocRow Row;
		Row.Text_En = EnText;
		Row.Tooltip_En = EnTip;
		Row.Text_Zh = ZhText;
		Row.Tooltip_Zh = ZhTip;
		Entries.Add(Key, Row);
	};

	// -------------------------------------------------------------
	// 1. Workbench Shell & Navigation
	// -------------------------------------------------------------
	AddEntry(TEXT("Title_ItemWorkbench"), INVTEXT("Item Workbench"), INVTEXT("Unified multi-plugin Item Definition Workbench"), INVTEXT("统一 Item 工作台"), INVTEXT("统一多插件 Item 资产配置工作台"));
	AddEntry(TEXT("Title_NoSelection"), INVTEXT("Select an ItemDefinition to start editing"), INVTEXT("Please open or select an item on the left to edit"), INVTEXT("请在左侧选择或打开一个物品定义进行编辑"), INVTEXT("在左侧列表选择或直接双击资产进行编辑"));
	AddEntry(TEXT("Search_Hint"), INVTEXT("Search sections..."), INVTEXT("Search workbench sections and properties"), INVTEXT("搜索属性或分区..."), INVTEXT("快速过滤左侧分区和配置项"));
	AddEntry(TEXT("Btn_Save"), INVTEXT("Save Item"), INVTEXT("Save current ItemDefinition asset to disk (Ctrl+S)"), INVTEXT("保存物品"), INVTEXT("保存当前物品定义资产到磁盘 (Ctrl+S)"));
	AddEntry(TEXT("Btn_Refresh"), INVTEXT("Refresh"), INVTEXT("Refresh current workbench section"), INVTEXT("刷新"), INVTEXT("刷新当前工作台分区页面"));
	AddEntry(TEXT("Status_Dirty"), INVTEXT("● Unsaved"), INVTEXT("Item has unsaved changes"), INVTEXT("● 未保存"), INVTEXT("当前物品存在未保存的修改"));
	AddEntry(TEXT("Status_Saved"), INVTEXT("✓ Saved"), INVTEXT("Item is saved"), INVTEXT("✓ 已保存"), INVTEXT("当前物品已保存"));
	AddEntry(TEXT("Status_Editable"), INVTEXT("Editable"), INVTEXT("Section is ready for editing"), INVTEXT("可编辑"), INVTEXT("当前分区可正常编辑配置"));
	AddEntry(TEXT("Status_ReadOnly"), INVTEXT("Read-Only"), INVTEXT("Opened in View mode; editing is disabled"), INVTEXT("只读查看"), INVTEXT("当前以只读查看模式打开，已禁用编辑"));
	AddEntry(TEXT("Status_ItemInvalid"), INVTEXT("ItemDefinition is invalid"), INVTEXT("Target ItemDefinition is invalid or expired"), INVTEXT("ItemDefinition 无效"), INVTEXT("目标物品定义资产无效或已失效"));
	AddEntry(TEXT("Status_ClassInvalid"), INVTEXT("DataAsset class is invalid or unloaded"), INVTEXT("The associated Blueprint or native DataAsset class is no longer valid"), INVTEXT("DataAsset 类无效或已卸载"), INVTEXT("关联的蓝图或原生 DataAsset 类已失效或被重新编译"));
	AddEntry(TEXT("Status_NoAsset"), INVTEXT("○ No Asset"), INVTEXT("No DataAsset associated with this section"), INVTEXT("○ 未关联资产"), INVTEXT("此分区尚未关联具体数据资产"));
	AddEntry(TEXT("Status_LinkedFmt"), INVTEXT("✓ {0}"), INVTEXT("Associated with asset {0}"), INVTEXT("✓ {0}"), INVTEXT("已关联数据资产 {0}"));
	AddEntry(TEXT("Btn_AddCustomDA"), INVTEXT("+ Add Associated DataAsset"), INVTEXT("Pick a DataAsset class to associate with this item (e.g. recipes, skill configs, etc.)"), INVTEXT("＋ 添加关联 DataAsset"), INVTEXT("选择一个 DataAsset 类与此物品关联（例如食谱、技能配置、附加数据等）"));
	AddEntry(TEXT("Dialog_PickDAClass"), INVTEXT("Pick DataAsset Class"), INVTEXT("Select a DataAsset class to associate with this item"), INVTEXT("选择关联的 DataAsset 类"), INVTEXT("选择一个 DataAsset 派生类以关联至当前物品"));
	AddEntry(TEXT("NavGroup_Core"), INVTEXT("CORE DEFINITION"), INVTEXT("Core item definition and physical presentation sections"), INVTEXT("核心定义"), INVTEXT("物品核心身份定义与世界表现分区"));
	AddEntry(TEXT("NavGroup_Modules"), INVTEXT("MODULE EXTENSIONS"), INVTEXT("Gameplay and plugin module sections"), INVTEXT("功能扩展"), INVTEXT("玩法与各业务插件扩展配置分区"));
	AddEntry(TEXT("NavGroup_CustomDA"), INVTEXT("ASSOCIATED ASSETS"), INVTEXT("Custom associated DataAssets dynamically linked to this item"), INVTEXT("关联数据资产"), INVTEXT("当前物品动态关联的自定义数据资产"));
	AddEntry(TEXT("NavGroup_Advanced"), INVTEXT("ADVANCED & DIAGNOSTICS"), INVTEXT("Raw property inspection and cross-asset diagnostics"), INVTEXT("高级与诊断"), INVTEXT("底层原始属性检视与跨资产冲突校验分区"));
	AddEntry(TEXT("Hero_ItemBadge"), INVTEXT("ITEM"), INVTEXT("Item Definition Asset"), INVTEXT("物品"), INVTEXT("物品定义资产"));
	AddEntry(TEXT("Hero_UnassignedTag"), INVTEXT("Unassigned ItemTag"), INVTEXT("No unique ItemTag assigned to this item yet"), INVTEXT("未分配 ItemTag"), INVTEXT("当前物品尚未分配唯一标签"));
	AddEntry(TEXT("EmptyDA_Title"), INVTEXT("No DataAsset Associated"), INVTEXT("No DataAsset is currently linked to this section"), INVTEXT("未关联数据资产"), INVTEXT("此分区当前尚未关联任何数据资产"));
	AddEntry(TEXT("EmptyDA_Desc"), INVTEXT("Select an existing asset above, or click below to create and link one immediately."), INVTEXT("Asset association guidance"), INVTEXT("请在上方资产选择器中选择已有资产，或点击下方按钮快速创建并绑定。"), INVTEXT("通过选择或新建建立资产关联"));
	AddEntry(TEXT("Btn_QuickCreateDA"), INVTEXT("+ Create & Link DataAsset"), INVTEXT("Create a new DataAsset of this type and link it immediately"), INVTEXT("＋ 快速创建并关联数据资产"), INVTEXT("一键新建该类型的全新资产并自动完成关联"));
	AddEntry(TEXT("Icon_TooltipFmt"), INVTEXT("Associated Asset Icon: {0}"), INVTEXT("Texture preview tooltip"), INVTEXT("关联资产图标：{0}"), INVTEXT("贴图预览提示"));
	AddEntry(TEXT("Icon_NoTooltip"), INVTEXT("No Icon configured"), INVTEXT("Empty icon tooltip"), INVTEXT("未配置图标 (Icon)"), INVTEXT("尚未配置图标贴图"));

	// -------------------------------------------------------------
	// 2. Toolbar Language Switcher
	// -------------------------------------------------------------
	AddEntry(TEXT("Toolbar_Language"), INVTEXT("Language"), INVTEXT("Select editor display language"), INVTEXT("语言"), INVTEXT("切换工作台显示语言"));
	AddEntry(TEXT("Toolbar_LangFollow"), INVTEXT("Follow Unreal Editor"), INVTEXT("Follow Unreal Editor culture setting"), INVTEXT("跟随编辑器"), INVTEXT("跟随当前虚幻编辑器界面语言设置"));
	AddEntry(TEXT("Toolbar_LangEn"), INVTEXT("English (英文)"), INVTEXT("Force English display"), INVTEXT("English (英文)"), INVTEXT("工作台界面强制显示为纯英文"));
	AddEntry(TEXT("Toolbar_LangZh"), INVTEXT("简体中文 (Chinese)"), INVTEXT("Force Simplified Chinese display"), INVTEXT("简体中文 (Chinese)"), INVTEXT("工作台界面强制显示为简体中文"));

	// -------------------------------------------------------------
	// 3. Section Titles & Descriptions
	// -------------------------------------------------------------
	AddEntry(TEXT("Section_Core"), INVTEXT("Basic Information"), INVTEXT("Core identity tag, category, UI icon and default fragments"), INVTEXT("基础信息"), INVTEXT("配置物品身份标签、分类、UI 图标以及默认片段。"));
	AddEntry(TEXT("Section_World"), INVTEXT("World & Handheld Presentation"), INVTEXT("Dropped items, handheld meshes, attach socket and pickup actors"), INVTEXT("世界与手持表现"), INVTEXT("配置掉落物、手持网格、附着插槽和可选装备 Actor。种子等纯库存 Item 可以不创建专用 Actor。"));
	AddEntry(TEXT("Section_Inventory"), INVTEXT("Inventory Behaviors"), INVTEXT("Stack limits, economy buy/sell prices, and behavior fragments"), INVTEXT("库存行为"), INVTEXT("配置堆叠上限、经济买卖价格，并可快捷添加堆叠/消耗/经济片段。纯展示物品可以保持默认配置。"));
	AddEntry(TEXT("Section_Advanced"), INVTEXT("Raw Definition Details"), INVTEXT("Inspect and edit all raw properties of the underlying ItemDefinition"), INVTEXT("高级与原始定义"), INVTEXT("查看底层 ItemDefinition 的所有原始属性与诊断信息。日常开发建议优先使用上方的业务功能页面。"));
	AddEntry(TEXT("Section_GenericDA_Fmt"), INVTEXT("DA: {0}"), INVTEXT("Custom associated DataAsset section"), INVTEXT("数据资产: {0}"), INVTEXT("自定义关联数据资产分区"));
	AddEntry(TEXT("Section_GenericDA_Desc"), INVTEXT("Custom associated DataAsset [{0}]. Create, associate, and edit all parameters of this DataAsset in-place."), INVTEXT("Custom DataAsset description"), INVTEXT("自定义关联数据资产 [{0}]。可在此直接新建、关联并编辑其全部参数。"), INVTEXT("自定义数据资产详情说明"));

	// -------------------------------------------------------------
	// 4. Core Section UI Elements (Tag Registration & Fragments)
	// -------------------------------------------------------------
	AddEntry(TEXT("Tag_RegistrationTitle"), INVTEXT("Quick ItemTag Registration (Format: GameItems.A.B)"), INVTEXT("Register a new GameplayTag according to project convention"), INVTEXT("一键注册 ItemTag（格式规范：GameItems.A.B）"), INVTEXT("按照规范层级快速注册新的物品标签并绑定"));
	AddEntry(TEXT("Tag_SubCategoryLabel"), INVTEXT("Subcategory (optional):"), INVTEXT("Subcategory suffix (e.g. Weapon.Sword)"), INVTEXT("小分类 (可选)："), INVTEXT("标签子分类（例如 Weapon.Sword）"));
	AddEntry(TEXT("Tag_ItemNameLabel"), INVTEXT("Tag Leaf Name:"), INVTEXT("English alphanumeric tag name (e.g. IronSword)"), INVTEXT("物品标签名 (英文字符)："), INVTEXT("英文字符的唯一标识名（例如 IronSword、HealingPotion）"));
	AddEntry(TEXT("Tag_SuffixHint"), INVTEXT("Enter item identifier B (e.g. Small, IronSword, Carrot)"), INVTEXT("Input identifier suffix"), INVTEXT("输入物品标识 B（如 Red.Small、IronSword、Seed.Carrot）"), INVTEXT("输入英文字母构成的标识符"));
	AddEntry(TEXT("Tag_NameHint"), INVTEXT("e.g. IronSword / HealingPotion"), INVTEXT("Tag leaf identifier"), INVTEXT("例如 IronSword、HealingPotion"), INVTEXT("英文字母与下划线组成的唯一标识符"));
	AddEntry(TEXT("Tag_PreviewTagFmt"), INVTEXT("Full Tag Preview: GameItems.{0}.{1}"), INVTEXT("Preview of full hierarchical tag"), INVTEXT("完整 Tag 预览：GameItems.{0}.{1}"), INVTEXT("即将注册生成的完整标签预览"));
	AddEntry(TEXT("Tag_ConflictError"), INVTEXT("Tag '{0}' already exists! Cannot register duplicate tag."), INVTEXT("Tag registration conflict"), INVTEXT("标签 '{0}' 已经存在！无法重复注册相同标签。"), INVTEXT("检测到相同标签已存在，请使用其他名称"));
	AddEntry(TEXT("Tag_OccupiedByOtherFmt"), INVTEXT("Tag '{0}' is already occupied by item asset [{1}]! Cannot register duplicate tag."), INVTEXT("Tag is used by another asset"), INVTEXT("标签 '{0}' 已被物品资产 [{1}] 占用！严禁重复注册。"), INVTEXT("该标签已被其他资产占用"));
	AddEntry(TEXT("Tag_AlreadyBound"), INVTEXT("Notice: Current item is already bound to this tag [{0}], no need to re-register."), INVTEXT("Tag already bound to current item"), INVTEXT("提示：当前物品已经绑定此标签 [{0}]，无需重复注册。"), INVTEXT("当前物品已拥有该标签"));
	AddEntry(TEXT("Tag_BoundExistingSuccess"), INVTEXT("Successfully bound existing unused tag: {0}"), INVTEXT("Existing unused GameplayTag bound to item"), INVTEXT("已成功绑定已有未使用标签：{0}"), INVTEXT("该标签已在项目中注册且未被其他物品占用，已自动绑定至当前物品"));
	AddEntry(TEXT("Tag_ErrEmptySuffix"), INVTEXT("Error: Please enter the identifier name (part B)!"), INVTEXT("Identifier suffix cannot be empty"), INVTEXT("错误：请输入后面的标识名称（B部分）！"), INVTEXT("标识名称不能为空"));
	AddEntry(TEXT("Tag_ErrInvalidItem"), INVTEXT("Error: Current ItemDefinition is invalid."), INVTEXT("Invalid item definition object"), INVTEXT("错误：当前 ItemDefinition 已失效"), INVTEXT("当前物品资产无效"));
	AddEntry(TEXT("Tag_RegisterSuccess"), INVTEXT("Successfully registered tag: {0}"), INVTEXT("Tag registration succeeded"), INVTEXT("成功规范注册并写入标签：{0}"), INVTEXT("标签已写入项目配置文件并赋予当前物品"));
	AddEntry(TEXT("Tag_AlreadyExistsErr"), INVTEXT("Error: Tag [{0}] is already registered in the project! Please choose another name."), INVTEXT("Tag already exists"), INVTEXT("错误：Tag [{0}] 已在项目中注册！无法重复注册，请更换名称。"), INVTEXT("该标签已被其他资产或配置文件占用"));
	AddEntry(TEXT("Tag_RegisterFailed"), INVTEXT("Registration Failed: Unable to write Tag [{0}] to config file"), INVTEXT("Failed to write to ini"), INVTEXT("注册失败：无法将 Tag [{0}] 写入配置文件"), INVTEXT("写入 DefaultGameplayTags.ini 失败"));
	AddEntry(TEXT("Tag_RequestFailed"), INVTEXT("Error: Tag [{0}] could not be retrieved from engine after writing"), INVTEXT("Failed to request tag"), INVTEXT("错误：Tag [{0}] 写入后无法在引擎中获取"), INVTEXT("引擎标签管理器未能检索到该标签"));
	AddEntry(TEXT("Tag_InvalidFormat"), INVTEXT("Invalid tag format! Letters, numbers, dots and underscores only."), INVTEXT("Tag format error"), INVTEXT("标签名格式不合法！请使用合法的 GameplayTag 标识字符。"), INVTEXT("请检查输入内容，确保符合 GameplayTag 命名规则"));
	AddEntry(TEXT("Btn_RegisterTag"), INVTEXT("Register & Assign Tag"), INVTEXT("Register new GameplayTag in config and assign to item"), INVTEXT("一键注册并应用 Tag"), INVTEXT("向系统注册新的 GameplayTag 并自动写入当前物品"));
	AddEntry(TEXT("QuickAddFragmentsTitle"), INVTEXT("Quick Add Fragments (Add directly to DefaultFragments):"), INVTEXT("Quickly append common fragments"), INVTEXT("常用片段快捷添加（一键添加至 DefaultFragments）："), INVTEXT("快捷向 DefaultFragments 添加常用结构体"));
	AddEntry(TEXT("Status_MissingTag"), INVTEXT("Missing unique ItemTag"), INVTEXT("ItemDefinition does not have a valid ItemTag"), INVTEXT("缺少唯一 ItemTag"), INVTEXT("当前物品尚未分配唯一标签"));
	AddEntry(TEXT("WorldInvalid"), INVTEXT("ItemDefinition has expired."), INVTEXT("ItemDefinition is no longer valid"), INVTEXT("ItemDefinition 已失效。"), INVTEXT("当前物品资产已失效"));
	AddEntry(TEXT("BehaviorsInvalid"), INVTEXT("ItemDefinition has expired."), INVTEXT("ItemDefinition is no longer valid"), INVTEXT("ItemDefinition 已失效。"), INVTEXT("当前物品资产已失效"));
	AddEntry(TEXT("AdvancedStatus_Unavailable"), INVTEXT("ItemDefinition is invalid"), INVTEXT("ItemDefinition is invalid or null"), INVTEXT("ItemDefinition 已失效"), INVTEXT("当前物品资产无效"));
	AddEntry(TEXT("AdvancedStatus_ConflictFmt"), INVTEXT("⚠️ Tag duplicate: conflicts with {0} asset(s)"), INVTEXT("Tag conflict detected"), INVTEXT("⚠️ Tag 重复：与 {0} 个资产冲突"), INVTEXT("检测到标签与其它物品资产重复"));
	AddEntry(TEXT("AdvancedStatus_NoConflict"), INVTEXT("No duplicate tag configuration"), INVTEXT("Tag is unique across project"), INVTEXT("无重复配置"), INVTEXT("当前标签在项目中保持唯一"));
	AddEntry(TEXT("Advanced_ConflictWarningFmt"), INVTEXT("⚠️ Diagnostic Warning: Current ItemTag [{0}] is duplicated across {1} item asset(s)!\nItemTag represents a unique item identity; duplicate tags cause lookup overwrite or unexpected stacking:"), INVTEXT("Tag conflict warning"), INVTEXT("⚠️ 诊断警告：当前 ItemTag [{0}] 与以下 {1} 个物品资产重复配置！\nItemTag 在库存中代表唯一物品身份，重复 Tag 将导致查找覆盖或预期外的拾取堆叠："), INVTEXT("请立即修改其中一个资产的标签"));
	AddEntry(TEXT("Advanced_ValidationTitle"), INVTEXT("Cross-Section Validation Diagnostics"), INVTEXT("Results collected from registered section validators"), INVTEXT("跨分区校验诊断"), INVTEXT("汇总各工作台分区提供者返回的资产校验结果"));
	AddEntry(TEXT("Advanced_ValidationClean"), INVTEXT("✓ All workbench section validations passed."), INVTEXT("No validation issues found"), INVTEXT("✓ 所有工作台分区校验通过。"), INVTEXT("未发现资产校验警告或错误"));
	AddEntry(TEXT("Advanced_RawPropertiesTitle"), INVTEXT("All Underlying ItemDefinition Properties"), INVTEXT("Full unfiltered Details view of the ItemDefinition asset"), INVTEXT("底层 ItemDefinition 全量原始属性"), INVTEXT("直接检视和编辑底层 ItemDefinition 资产的全部原始字段"));
	AddEntry(TEXT("Advanced_InfoFmt"), INVTEXT("Asset: {0}\nPrimary Asset ID: {1}\nItemTag: {2}\n\nItemDefinition only stores authoritative inventory data and lightweight links. Weapon, Plant, Codex, etc. parameters are preserved in their respective definitions. Detaching will not delete any assets."), INVTEXT("Asset information"), INVTEXT("资产：{0}\nPrimary Asset ID：{1}\nItemTag：{2}\n\nItemDefinition 只保存库存权威数据和轻量关联。Weapon、Plant、Codex 等参数仍保存在各自 Definition 中。解除关联不会自动删除任何资产。"), INVTEXT("底层资产基础信息"));
	AddEntry(TEXT("Btn_AddName"), INVTEXT("+ Item Name"), INVTEXT("Add TextFragment with ItemName tag to DefaultFragments"), INVTEXT("+ 名称文本"), INVTEXT("添加物品名称实例片段"));
	AddEntry(TEXT("Btn_AddFlavor"), INVTEXT("+ Description"), INVTEXT("Add TextFragment with FlavorText tag to DefaultFragments"), INVTEXT("+ 描述文本"), INVTEXT("添加背景描述文本实例片段"));
	AddEntry(TEXT("Btn_AddPrimaryStat"), INVTEXT("+ Primary Stat"), INVTEXT("Add LabeledNumberFragment with PrimaryStat tag to DefaultFragments"), INVTEXT("+ 主属性"), INVTEXT("添加主属性数值实例片段"));
	AddEntry(TEXT("Btn_AddDurability"), INVTEXT("+ Durability"), INVTEXT("Add DurabilityFragment to DefaultFragments"), INVTEXT("+ 耐久"), INVTEXT("添加耐久度实例片段"));
	AddEntry(TEXT("Btn_AddMagazine"), INVTEXT("+ Magazine"), INVTEXT("Add MagazineFragment to DefaultFragments"), INVTEXT("+ 弹匣"), INVTEXT("添加弹匣与供弹实例片段"));
	AddEntry(TEXT("Btn_AddStackable"), INVTEXT("+ Add Stackable"), INVTEXT("Add StackableFragment to DefaultFragments"), INVTEXT("+ 堆叠片段"), INVTEXT("添加堆叠实例片段"));
	AddEntry(TEXT("Btn_AddConsumable"), INVTEXT("+ Add Consumable"), INVTEXT("Add ConsumableFragment to DefaultFragments"), INVTEXT("+ 消耗效果片段"), INVTEXT("添加消耗效果实例片段"));
	AddEntry(TEXT("Btn_AddEconomy"), INVTEXT("+ Add Economy"), INVTEXT("Add EconomyFragment to DefaultFragments"), INVTEXT("+ 经济价值片段"), INVTEXT("添加经济价值实例片段"));
	AddEntry(TEXT("Btn_AddFragmentFmt"), INVTEXT("Add {0}"), INVTEXT("Add new fragment of this type"), INVTEXT("添加 {0}"), INVTEXT("向物品添加此类型的新实例片段"));
	AddEntry(TEXT("Btn_RemoveFragment"), INVTEXT("Remove"), INVTEXT("Remove this fragment from item"), INVTEXT("移除"), INVTEXT("从物品中移除此片段"));

	// -------------------------------------------------------------
	// 5. World Section UI Elements
	// -------------------------------------------------------------
	AddEntry(TEXT("Btn_UseGenericPickup"), INVTEXT("Use Generic Pickup Actor"), INVTEXT("Assign default ANI_ItemBaseActor as pickup actor class"), INVTEXT("使用通用 Pickup Actor"), INVTEXT("设置默认 ANI_ItemBaseActor 为拾取物实体类"));
	AddEntry(TEXT("Btn_InventoryOnly"), INVTEXT("Inventory Only (No World Actor)"), INVTEXT("Clear pickup actor class; item exists only in inventory"), INVTEXT("仅库存（无世界 Actor）"), INVTEXT("清除拾取物类，此物品仅存在于背包系统中"));

	// -------------------------------------------------------------
	// 6. Inventory Section UI Elements
	// -------------------------------------------------------------
	AddEntry(TEXT("Btn_ApplyStackablePreset"), INVTEXT("Enable Stacking (>1)"), INVTEXT("Set max stack size to 99"), INVTEXT("启用堆叠 (>1)"), INVTEXT("将堆叠上限设为 99"));
	AddEntry(TEXT("Btn_ApplyNonStackablePreset"), INVTEXT("Single Item (1)"), INVTEXT("Set max stack size to 1"), INVTEXT("单件不可堆叠 (1)"), INVTEXT("将堆叠上限设为 1"));

	// -------------------------------------------------------------
	// 7. Generic DA Section UI Elements
	// -------------------------------------------------------------
	AddEntry(TEXT("Status_CustomDALinked"), INVTEXT("Linked: {0}"), INVTEXT("DataAsset is linked"), INVTEXT("已关联: {0}"), INVTEXT("已成功关联数据资产"));
	AddEntry(TEXT("Status_CustomDANotLinked"), INVTEXT("Not linked"), INVTEXT("No DataAsset linked"), INVTEXT("未关联资产"), INVTEXT("尚未关联任何数据资产"));
	AddEntry(TEXT("Label_AssociateDA"), INVTEXT("Associated Asset:"), INVTEXT("Currently linked DataAsset"), INVTEXT("关联资产："), INVTEXT("当前关联的数据资产"));
	AddEntry(TEXT("GenericDANotLinkedHint"), INVTEXT("No DataAsset is currently associated.\nPlease select an existing asset above or click [Create & Link Asset]."), INVTEXT("Empty DataAsset association hint"), INVTEXT("当前尚未关联任何数据资产。\n请在上方选择已有资产，或点击【一键新建并关联】。"), INVTEXT("当前未配置数据资产，可通过选择或新建建立关联"));
	AddEntry(TEXT("GenericDALabelFmt"), INVTEXT("Link {0}:"), INVTEXT("DataAsset association label"), INVTEXT("关联 {0}："), INVTEXT("关联指定类型的数据资产"));
	AddEntry(TEXT("Btn_CreateAndLinkDA"), INVTEXT("Create & Link Asset"), INVTEXT("Create a new DataAsset of this type and link it to this item"), INVTEXT("一键新建并关联"), INVTEXT("创建该类型的全新数据资产并自动关联"));
	AddEntry(TEXT("Btn_OpenAsset"), INVTEXT("Open in Window"), INVTEXT("Open this DataAsset in its dedicated editor window"), INVTEXT("独立窗口打开"), INVTEXT("在独立资产编辑器窗口中打开该数据资产"));
	AddEntry(TEXT("Btn_RemoveAssociation"), INVTEXT("Remove Association"), INVTEXT("Remove this DataAsset association from the item"), INVTEXT("从物品中移除此关联项"), INVTEXT("从当前物品中移除该 DataAsset 关联项"));
	AddEntry(TEXT("CurrentStatusFormat"), INVTEXT("Status: {0}  {1}"), INVTEXT("Current section status format"), INVTEXT("状态：{0}  {1}"), INVTEXT("当前分区状态显示"));
	AddEntry(TEXT("NoSections"), INVTEXT("No Item editor sections available."), INVTEXT("No sections warning"), INVTEXT("没有可用的 Item 编辑分区。"), INVTEXT("未找到可编辑的分区"));

	// -------------------------------------------------------------
	// 8. Details Panel Properties & Tooltips (Namespaced + Fallback)
	// -------------------------------------------------------------
	AddEntry(TEXT("NI_ItemDefinition_MaxStackSize"), INVTEXT("Max Stack Size"), INVTEXT("Maximum quantity that can stack in a single slot (>1 enables automatic stacking)."), INVTEXT("最大堆叠数量"), INVTEXT("最大堆叠数量。大于 1 时会自动生成堆叠 Fragment，不需要在 DefaultFragments 中手动添加 StackableFragment。"));
	AddEntry(TEXT("NI_StackableFragment_MaxStackSize"), INVTEXT("Fragment Max Stack Size"), INVTEXT("Runtime stack capacity carried by this StackableFragment instance."), INVTEXT("片段最大堆叠数"), INVTEXT("此堆叠片段实例所承载的运行时最大堆叠上限。"));
	AddEntry(TEXT("Prop_ItemTag"), INVTEXT("Item Tag"), INVTEXT("Unique gameplay tag identifying this item definition. Used for lookup, stacking, and persistence."), INVTEXT("物品类型标签"), INVTEXT("物品类型标签。每个物品定义应使用唯一标签，系统会用它查找物品定义、堆叠同类物品并恢复存档。"));
	AddEntry(TEXT("Prop_ItemCategory"), INVTEXT("Item Category"), INVTEXT("Category used for inventory slot filtering, UI presentation, and game rules."), INVTEXT("物品分类"), INVTEXT("物品分类。用于背包格子过滤、UI 分类显示和规则判断；运行时 Manifest 会自动从这里同步。"));
	AddEntry(TEXT("Prop_MaxStackSize"), INVTEXT("Max Stack Size"), INVTEXT("Maximum quantity that can stack in a single slot (>1 enables automatic stacking)."), INVTEXT("最大堆叠数量"), INVTEXT("最大堆叠数量。大于 1 时会自动生成堆叠 Fragment，不需要在 DefaultFragments 中手动添加 StackableFragment。"));
	AddEntry(TEXT("Prop_BuyPrice"), INVTEXT("Buy Price"), INVTEXT("Base purchase price when buying this item from merchants (0 = free)."), INVTEXT("商店购买价格"), INVTEXT("商店购买价格。玩家从商人处购买该物品时，每个物品扣除的金额。0 表示免费或不计价。"));
	AddEntry(TEXT("Prop_SellPrice"), INVTEXT("Sell Price"), INVTEXT("Base sell price when selling this item to merchants (0 = unsellable/free)."), INVTEXT("商店出售价格"), INVTEXT("商店出售价格。玩家把该物品卖给商人时，每个物品获得的金额。0 表示不可产生收益或不计价。"));
	AddEntry(TEXT("Prop_DefaultFragments"), INVTEXT("Default Instance Fragments"), INVTEXT("Default instanced fragments configuring description, consumable effects, custom values, etc."), INVTEXT("默认实例片段"), INVTEXT("默认实例片段。这里只配置描述、图标、消耗效果、随机数值等实例化数据；物品标签、分类、拾取 Actor 和堆叠数量由 ItemDefinition 顶层字段自动生成。"));
	AddEntry(TEXT("Prop_Icon"), INVTEXT("Item UI Icon"), INVTEXT("2D texture icon displayed in inventory grids, hotbars, and inspection panels."), INVTEXT("物品 UI 图标"), INVTEXT("物品 UI 图标。用于背包格子、描述面板、快捷栏等 UI 显示。"));
	AddEntry(TEXT("Prop_WorldStaticMesh"), INVTEXT("World Static Mesh"), INVTEXT("Static mesh displayed when dropped in the world as a pickup."), INVTEXT("世界显示静态网格"), INVTEXT("世界显示静态网格。用于掉落物或世界表现需要静态网格资源的场景。"));
	AddEntry(TEXT("Prop_HandStaticMesh"), INVTEXT("Held Item Static Mesh"), INVTEXT("Static mesh attached to character hand socket when held by player or NPC."), INVTEXT("手持物品静态网格"), INVTEXT("手持物品静态网格。用于该物品被玩家或 NPC 持有时的显示，会自动附着到持有者 Mesh 的指定 Socket。"));
	AddEntry(TEXT("Prop_HandSkeletalMesh"), INVTEXT("Held Item Skeletal Mesh"), INVTEXT("Skeletal mesh attached to character hand socket when item requires its own skeleton/animations."), INVTEXT("手持物品骨骼网格"), INVTEXT("手持物品骨骼网格。仅当物品自身需要骨骼或动画时使用；这不是玩家或 NPC 的身体 Mesh。"));
	AddEntry(TEXT("Prop_AttachSocket"), INVTEXT("Attach Socket"), INVTEXT("Socket on character mesh to attach held item or weapon to. Defaults to hand_rSocket."), INVTEXT("手持附着插槽"), INVTEXT("手持物品或武器附着的骨骼插槽名称，默认为 hand_rSocket。"));
	AddEntry(TEXT("Prop_HeldRelativeTransform"), INVTEXT("Held Relative Transform"), INVTEXT("Relative transform offset applied to held item mesh relative to character socket."), INVTEXT("手持相对变换"), INVTEXT("手持物品网格相对于角色骨骼插槽的相对位置、旋转与缩放偏移。"));
	AddEntry(TEXT("Prop_PickupActorClass"), INVTEXT("Pickup Actor Class"), INVTEXT("Actor class spawned when item is dropped into the world (must derive from NI_ItemBaseActor)."), INVTEXT("拾取物 Actor 类"), INVTEXT("拾取物 Actor 类。只能选择 NI_ItemBaseActor 或其蓝图子类，用于物品被丢弃到世界中时生成实体。"));
	AddEntry(TEXT("Prop_EquippedActorClass"), INVTEXT("Equipped Actor Class"), INVTEXT("Actor class spawned and attached when equipped (for complex weapons/tools)."), INVTEXT("装备 Actor 类"), INVTEXT("装备 Actor 类。预留给需要生成独立装备 Actor 的物品使用，例如武器、工具或可穿戴物。"));

	// Categories (Workbench-scoped via IDetailCustomization, never written to global UObjectCategory)
	AddEntry(TEXT("Cat_Inventory"), INVTEXT("Inventory"), INVTEXT("General inventory properties"), INVTEXT("背包与物品"), INVTEXT("背包核心属性"));
	AddEntry(TEXT("Cat_Fragments"), INVTEXT("Fragments"), INVTEXT("Item instance fragments"), INVTEXT("实例片段"), INVTEXT("实例扩展数据片段"));
	AddEntry(TEXT("Cat_Economy"), INVTEXT("Economy"), INVTEXT("Merchant pricing"), INVTEXT("经济与价值"), INVTEXT("商人买卖价格"));
	AddEntry(TEXT("Cat_Assets"), INVTEXT("Visual Presentation"), INVTEXT("Meshes, icons and actor classes"), INVTEXT("世界与手持表现"), INVTEXT("网格模型、图标贴图与实体类"));
	AddEntry(TEXT("Cat_Inventory|Assets"), INVTEXT("Visual Presentation"), INVTEXT("Meshes, icons and actor classes"), INVTEXT("世界与手持表现"), INVTEXT("网格模型、图标贴图与实体类"));
	AddEntry(TEXT("Cat_Inventory|Economy"), INVTEXT("Economy"), INVTEXT("Merchant pricing"), INVTEXT("经济与价值"), INVTEXT("商人买卖价格"));
	AddEntry(TEXT("Cat_Inventory|Fragments"), INVTEXT("Fragments"), INVTEXT("Item instance fragments"), INVTEXT("实例片段"), INVTEXT("实例扩展数据片段"));
	AddEntry(TEXT("Cat_Inventory|Item"), INVTEXT("Item Identity"), INVTEXT("Item identity and classification"), INVTEXT("物品身份"), INVTEXT("物品身份与分类配置"));
	AddEntry(TEXT("Cat_Inventory|Filter"), INVTEXT("Filter Rules"), INVTEXT("Inventory filtering rules"), INVTEXT("过滤规则"), INVTEXT("物品过滤规则配置"));

	return Entries;
}

UDataTable* FNI_EditorLoc::EnsureLocalizationDataTable()
{
	if (!IsLocalizationAllowedForEnvironment(IsRunningCommandlet(), GIsEditor)) return nullptr;
	if (UDataTable* Existing = CachedDataTable.Get()) return Existing;
	if (bAttemptedDataTableLoad) return nullptr;

	bAttemptedDataTableLoad = true;
	const FString AssetPath = GetDefaultAssetPath();
	UDataTable* LoadedTable = LoadObject<UDataTable>(nullptr, *AssetPath, FStringView(), LOAD_Quiet | LOAD_NoWarn);
	if (IsValid(LoadedTable)) CachedDataTable.Reset(LoadedTable);
	return CachedDataTable.Get();
}

const FNI_EditorLocRow* FNI_EditorLoc::FindRow(const FName& Key)
{
	if (IsLocalizationAllowedForEnvironment(IsRunningCommandlet(), GIsEditor))
	{
		InitializeIfNeeded();
		if (UDataTable* Table = CachedDataTable.Get())
		{
			if (const FNI_EditorLocRow* Row = Table->FindRow<FNI_EditorLocRow>(Key, TEXT(""), false)) return Row;
		}
	}

	const TMap<FName, FNI_EditorLocRow>& Builtins = GetBuiltinLocEntries();
	return Builtins.Find(Key);
}

const FNI_EditorLocRow* FNI_EditorLoc::FindPropertyRow(const UStruct* Struct, const FProperty* Property)
{
	if (!Property) return nullptr;

	if (Struct)
	{
		const FName NamespacedKey(*FString::Printf(TEXT("%s_%s"), *Struct->GetName(), *Property->GetName()));
		if (const FNI_EditorLocRow* Row = FindRow(NamespacedKey)) return Row;
	}

	if (const UStruct* OwnerStruct = Property->GetOwnerStruct())
	{
		if (OwnerStruct != Struct)
		{
			const FName OwnerNamespacedKey(*FString::Printf(TEXT("%s_%s"), *OwnerStruct->GetName(), *Property->GetName()));
			if (const FNI_EditorLocRow* Row = FindRow(OwnerNamespacedKey)) return Row;
		}
	}

	const FName LegacyKey(*FString::Printf(TEXT("Prop_%s"), *Property->GetName()));
	return FindRow(LegacyKey);
}

FText FNI_EditorLoc::GetCategoryDisplayName(const FName CategoryName)
{
	if (CategoryName.IsNone()) return FText::GetEmpty();
	const FName CatKeyName(*FString::Printf(TEXT("Cat_%s"), *CategoryName.ToString()));
	return GetText(CatKeyName, FText::GetEmpty());
}

FText FNI_EditorLoc::GetText(const FName& Key, const FText& FallbackEn)
{
	const FNI_EditorLocRow* Row = FindRow(Key);
	if (!Row) return FallbackEn;

	const bool bZh = ShouldUseChinese();
	if (bZh)
	{
		if (!Row->Text_Zh.IsEmpty()) return Row->Text_Zh;
	}
	else
	{
		if (!Row->Text_En.IsEmpty()) return Row->Text_En;
	}

	return FallbackEn.IsEmpty() ? (bZh ? Row->Text_Zh : Row->Text_En) : FallbackEn;
}

FText FNI_EditorLoc::GetTooltip(const FName& Key, const FText& FallbackEn)
{
	const FNI_EditorLocRow* Row = FindRow(Key);
	if (!Row) return FallbackEn;

	const bool bZh = ShouldUseChinese();
	if (bZh)
	{
		if (!Row->Tooltip_Zh.IsEmpty()) return Row->Tooltip_Zh;
	}
	else
	{
		if (!Row->Tooltip_En.IsEmpty()) return Row->Tooltip_En;
	}

	return FallbackEn.IsEmpty() ? (bZh ? Row->Tooltip_Zh : Row->Tooltip_En) : FallbackEn;
}

void FNI_EditorLoc::ApplyDetailsLocalization()
{
	if (!IsLocalizationAllowedForEnvironment(IsRunningCommandlet(), GIsEditor)) return;

	const bool bZh = ShouldUseChinese();
	if (LastAppliedDetailsUseChinese.IsSet() && LastAppliedDetailsUseChinese.GetValue() == bZh) return;
	LastAppliedDetailsUseChinese = bZh;

	FTextLocalizationResource LocResource;

	// Reflect over UNI_ItemDefinition and core Fragment structs (read-only metadata access; never mutates FProperty metadata)
	const TArray<UStruct*> StructsToLocalize = {
		UNI_ItemDefinition::StaticClass(),
		FNI_ItemFragment::StaticStruct(),
		FNI_StackableFragment::StaticStruct(),
		FNI_ConsumableFragment::StaticStruct(),
		FNI_PriceFragment::StaticStruct(),
		FNI_DurabilityFragment::StaticStruct(),
		FNI_MagazineFragment::StaticStruct(),
		FNI_AssociatedDataAssetsFragment::StaticStruct(),
		FNI_AssociatedDataAssetEntry::StaticStruct()
	};

	for (UStruct* Struct : StructsToLocalize)
	{
		if (!Struct) continue;

		for (TFieldIterator<FProperty> PropIt(Struct, EFieldIteratorFlags::ExcludeSuper); PropIt; ++PropIt)
		{
			FProperty* Prop = *PropIt;
			if (!Prop) continue;

			const FNI_EditorLocRow* Row = FindPropertyRow(Struct, Prop);
			if (!Row) continue;

			const FString DisplayNameStr = (bZh ? Row->Text_Zh : Row->Text_En).ToString();
			const FString ToolTipStr = (bZh ? Row->Tooltip_Zh : Row->Tooltip_En).ToString();
			if (DisplayNameStr.IsEmpty()) continue;

			// Compute exact native SourceStrings matching UE 5.9 FField::GetDisplayNameText / GetToolTipText
			const FString GroupKey = Prop->GetFullGroupName(false);
			const FString* MetaDisplayName = Prop->FindMetaData(TEXT("DisplayName"));
			const FString NativeDisplaySource = (MetaDisplayName && !MetaDisplayName->IsEmpty())
				? *MetaDisplayName
				: FName::NameToDisplayString(Prop->GetName(), Prop->IsA<FBoolProperty>());

			LocResource.AddEntry(TEXT("UObjectDisplayNames"), GroupKey, NativeDisplaySource, DisplayNameStr, 0);
			if (!ToolTipStr.IsEmpty())
			{
				const FString NativeToolTipSource = Prop->GetMetaData(TEXT("Tooltip"));
				if (!NativeToolTipSource.IsEmpty())
				{
					LocResource.AddEntry(TEXT("UObjectToolTips"), GroupKey, NativeToolTipSource, ToolTipStr, 0);
				}
				const FString NativeShortToolTipSource = Prop->GetMetaData(TEXT("ShortTooltip"));
				if (!NativeShortToolTipSource.IsEmpty())
				{
					LocResource.AddEntry(TEXT("UObjectShortTooltips"), GroupKey, NativeShortToolTipSource, ToolTipStr, 0);
				}
			}
		}
	}

	if (!LocResource.IsEmpty())
	{
		FTextLocalizationManager::Get().UpdateFromLocalizationResource(LocResource);
	}
}
