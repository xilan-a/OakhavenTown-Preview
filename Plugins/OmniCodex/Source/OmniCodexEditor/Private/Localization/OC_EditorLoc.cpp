// Copyright Cooker Project. All Rights Reserved.

#include "Localization/OC_EditorLoc.h"

#include "Actors/AOC_CodexPreviewStage.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Data/OC_CodexEntryData.h"
#include "Engine/DataTable.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Internationalization/TextLocalizationResource.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/PackageName.h"
#include "OmniCodexEditor.h"
#include "Settings/OC_ConfigDataAsset.h"
#include "Settings/OC_DeveloperSettings.h"
#include "Types/OC_CodexFragments.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

FOC_EditorLoc::FOnLanguageChanged FOC_EditorLoc::OnLanguageChanged;
TMap<FName, FOC_EditorLocRow> FOC_EditorLoc::BuiltinLocEntries;
TStrongObjectPtr<UDataTable> FOC_EditorLoc::CachedDataTable;
#if WITH_DEV_AUTOMATION_TESTS
TStrongObjectPtr<UDataTable> FOC_EditorLoc::TestOverrideDataTable;
#endif
EOC_EditorLanguage FOC_EditorLoc::CurrentLanguage = EOC_EditorLanguage::FollowEditor;
bool FOC_EditorLoc::bInitialized = false;
bool FOC_EditorLoc::bAttemptedLoadDataTable = false;
FDelegateHandle FOC_EditorLoc::CultureChangedHandle;
FDelegateHandle FOC_EditorLoc::ReloadCompleteHandle;

namespace OC_EditorLocInternal
{
	static FText ResolveRowValue(const FOC_EditorLocRow& Row, const bool bUseChinese, const bool bIsTooltip)
	{
		const FText& Primary = bUseChinese
			? (bIsTooltip ? Row.Tooltip_Zh : Row.Text_Zh)
			: (bIsTooltip ? Row.Tooltip_En : Row.Text_En);
		if (!Primary.IsEmpty()) return Primary;

		// Fall back to English when Chinese translation is empty (L-08)
		const FText& EnglishFallback = bIsTooltip ? Row.Tooltip_En : Row.Text_En;
		if (!EnglishFallback.IsEmpty()) return EnglishFallback;

		return FText::GetEmpty();
	}

	static EOC_EditorLanguage ParseLanguageString(const FString& LangStr)
	{
		if (LangStr.Equals(TEXT("English"), ESearchCase::IgnoreCase) || LangStr.Equals(TEXT("en"), ESearchCase::IgnoreCase)) return EOC_EditorLanguage::English;
		if (LangStr.Equals(TEXT("Chinese"), ESearchCase::IgnoreCase)
			|| LangStr.Equals(TEXT("SimplifiedChinese"), ESearchCase::IgnoreCase)
			|| LangStr.StartsWith(TEXT("zh"), ESearchCase::IgnoreCase)) return EOC_EditorLanguage::SimplifiedChinese;
		return EOC_EditorLanguage::FollowEditor;
	}

	static UDataTable* FindOrReadExistingDataTable(const FString& AssetPath)
	{
		if (AssetPath.IsEmpty()) return nullptr;

		const FString PackagePath = FPackageName::ObjectPathToPackageName(AssetPath);
		const FString ObjectName = FPackageName::GetShortName(AssetPath);
		const FString QualifiedPath = AssetPath.Contains(TEXT("."))
			? AssetPath
			: FString::Printf(TEXT("%s.%s"), *PackagePath, *ObjectName);

		if (UDataTable* InMemoryTable = FindObject<UDataTable>(nullptr, *QualifiedPath)) return InMemoryTable;
		if (PackagePath.IsEmpty() || !FPackageName::DoesPackageExist(PackagePath)) return nullptr;

		return LoadObject<UDataTable>(nullptr, *AssetPath, FStringView(), LOAD_Quiet | LOAD_NoWarn);
	}
}

FString FOC_EditorLoc::GetDefaultAssetPath()
{
	FString ConfiguredPath;
	if (GConfig && GConfig->GetString(TEXT("OmniCodex.Localization"), TEXT("DataTableAssetPath"), ConfiguredPath, GEditorIni) && !ConfiguredPath.IsEmpty()) return ConfiguredPath;
	return TEXT("/OmniCodex/Editor/Localization/DT_OC_EditorLoc");
}

bool FOC_EditorLoc::IsLocalizationAllowedForEnvironment(const bool bInIsRunningCommandlet, const bool bInIsEditor)
{
	return !bInIsRunningCommandlet && bInIsEditor;
}

bool FOC_EditorLoc::IsValidLocalizationDataTable(const UDataTable* DataTable)
{
	return IsValid(DataTable) && DataTable->GetRowStruct() == FOC_EditorLocRow::StaticStruct();
}

bool FOC_EditorLoc::IsInitialized()
{
	return bInitialized;
}

void FOC_EditorLoc::RefreshLanguageFromConfig()
{
	CurrentLanguage = EOC_EditorLanguage::FollowEditor;
	FString LangStr;
	if (GConfig && (GConfig->GetString(TEXT("Editor.Localization"), TEXT("Language"), LangStr, GEditorPerProjectIni)
		|| GConfig->GetString(TEXT("OmniCodex.Localization"), TEXT("EditorLanguage"), LangStr, GEditorPerProjectIni)))
	{
		CurrentLanguage = OC_EditorLocInternal::ParseLanguageString(LangStr);
	}
}

EOC_EditorLanguage FOC_EditorLoc::GetCurrentLanguage()
{
	InitializeIfNeeded();
	return CurrentLanguage;
}

void FOC_EditorLoc::SetLanguage(const EOC_EditorLanguage NewLanguage)
{
	InitializeIfNeeded();
	CurrentLanguage = NewLanguage;

	if (GConfig)
	{
		FString Val = TEXT("FollowEditor");
		if (CurrentLanguage == EOC_EditorLanguage::English) Val = TEXT("English");
		else if (CurrentLanguage == EOC_EditorLanguage::SimplifiedChinese) Val = TEXT("SimplifiedChinese");

		GConfig->SetString(TEXT("Editor.Localization"), TEXT("Language"), *Val, GEditorPerProjectIni);
		GConfig->SetString(TEXT("OmniCodex.Localization"), TEXT("EditorLanguage"), *Val, GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	ApplyDetailsLocalization();
	OnLanguageChanged.Broadcast();
}

bool FOC_EditorLoc::ShouldUseChinese()
{
	InitializeIfNeeded();
	if (CurrentLanguage == EOC_EditorLanguage::SimplifiedChinese) return true;
	if (CurrentLanguage == EOC_EditorLanguage::English) return false;

	if (!FInternationalization::IsAvailable()) return false;
	const FString TwoLetter = FInternationalization::Get().GetCurrentCulture()->GetTwoLetterISOLanguageName();
	return TwoLetter.Equals(TEXT("zh"), ESearchCase::IgnoreCase);
}

void FOC_EditorLoc::OnGlobalLanguageChanged()
{
	InitializeIfNeeded();
	RefreshLanguageFromConfig();
	ApplyDetailsLocalization();
	OnLanguageChanged.Broadcast();
}

void FOC_EditorLoc::HandleEditorCultureChanged()
{
	if (!IsLocalizationAllowedForEnvironment(IsRunningCommandlet(), GIsEditor)) return;
	if (CurrentLanguage != EOC_EditorLanguage::FollowEditor) return;

	ApplyDetailsLocalization();
	OnLanguageChanged.Broadcast();
}

void FOC_EditorLoc::HandleReloadComplete(const EReloadCompleteReason Reason)
{
	(void)Reason;
	if (!IsLocalizationAllowedForEnvironment(IsRunningCommandlet(), GIsEditor)) return;

	ApplyDetailsLocalization();
}

void FOC_EditorLoc::PopulateBuiltinEntries()
{
	if (BuiltinLocEntries.Num() > 0) return;

	auto AddEntry = [](const FName& Key, const FText& TextEn, const FText& TipEn, const FText& TextZh, const FText& TipZh)
	{
		FOC_EditorLocRow Row;
		Row.Text_En = TextEn;
		Row.Tooltip_En = TipEn;
		Row.Text_Zh = TextZh;
		Row.Tooltip_Zh = TipZh;
		BuiltinLocEntries.Add(Key, MoveTemp(Row));
	};

	// 1. Class & Struct Display Names
	AddEntry(TEXT("Class_UOC_CodexEntryData"), INVTEXT("Codex Entry Data"), INVTEXT("Static metadata asset for a single OmniCodex encyclopedia entry."), INVTEXT("图鉴条目数据"), INVTEXT("单个 OmniCodex 百科图鉴条目的静态配置数据资产。"));
	AddEntry(TEXT("Class_UOC_ConfigDataAsset"), INVTEXT("OmniCodex Config Preset"), INVTEXT("Data-driven feature toggle and tuning preset for OmniCodex."), INVTEXT("图鉴全局预设配置"), INVTEXT("OmniCodex 图鉴系统的数据驱动功能开关与全局参数预设资产。"));
	AddEntry(TEXT("Class_UOC_DeveloperSettings"), INVTEXT("OmniCodex"), INVTEXT("Project-wide settings hub for the OmniCodex plugin."), INVTEXT("OmniCodex 图鉴系统"), INVTEXT("OmniCodex 图鉴插件的项目级全局设置中枢。"));
	AddEntry(TEXT("Class_AOC_CodexPreviewStage"), INVTEXT("Codex 3D Preview Stage"), INVTEXT("Isolated 3D studio inspection stage actor for Codex entries."), INVTEXT("图鉴 3D 展示台"), INVTEXT("用于图鉴条目 3D 模型独立预览的隔离摄影棚 Actor。"));
	AddEntry(TEXT("Struct_FOC_CodexFragment_3DPreview"), INVTEXT("3D Model Preview Fragment"), INVTEXT("Configures 3D preview mesh, idle animation, and inspection framing."), INVTEXT("3D 模型预览片段"), INVTEXT("配置图鉴条目的 3D 预览网格体、待机动画与相机自动构图参数。"));
	AddEntry(TEXT("Struct_FOC_CodexFragment_Lore"), INVTEXT("Lore Fragment"), INVTEXT("Extended background narrative and mastery unlock stage."), INVTEXT("背景故事片段"), INVTEXT("图鉴条目的扩展背景故事与熟练度解锁阶段配置。"));

	// 2. Properties - UOC_CodexEntryData
	AddEntry(TEXT("Prop_EntryTag"), INVTEXT("Entry Tag"), INVTEXT("Unique GameplayTag identifying this codex entry."), INVTEXT("图鉴条目标签"), INVTEXT("唯一标识该图鉴条目的 GameplayTag。"));
	AddEntry(TEXT("Prop_CategoryTag"), INVTEXT("Category Tag"), INVTEXT("Category tag used for codex filtering."), INVTEXT("图鉴分类标签"), INVTEXT("图鉴筛选与分类使用的 GameplayTag。"));
	AddEntry(TEXT("Prop_RelatedItemTag"), INVTEXT("Related Item Tag"), INVTEXT("Optional item identity associated with this entry."), INVTEXT("关联物品标签"), INVTEXT("与此图鉴条目关联的背包物品 ItemTag。"));
	AddEntry(TEXT("Prop_bUnlockOnFirstAcquisition"), INVTEXT("Unlock On Acquisition"), INVTEXT("Automatically unlock entry when related item is acquired."), INVTEXT("首次获得时自动解锁"), INVTEXT("当玩家首次获得该关联物品时，是否自动在图鉴中解锁该条目。"));
	AddEntry(TEXT("Prop_DisplayName"), INVTEXT("Display Name"), INVTEXT("Title of the codex entry displayed in UI."), INVTEXT("显示名称"), INVTEXT("图鉴界面中展示的条目名称。"));
	AddEntry(TEXT("Prop_DescriptionText"), INVTEXT("Description"), INVTEXT("Lore background and descriptive text."), INVTEXT("背景描述文本"), INVTEXT("图鉴条目的详细背景故事与说明文本。"));
	AddEntry(TEXT("Prop_IconThumbnail"), INVTEXT("Icon Thumbnail"), INVTEXT("2D texture icon representing this entry."), INVTEXT("图鉴图标缩略图"), INVTEXT("在图鉴列表和详情界面中展示的图标贴图。"));
	AddEntry(TEXT("Prop_Fragments"), INVTEXT("Fragments"), INVTEXT("Extensible polymorphic data fragments."), INVTEXT("扩展数据片段"), INVTEXT("多态扩展数据片段（如 3D 模型预览、进阶背景故事等）。"));

	// 3. Properties - Polymorphic Fragments
	AddEntry(TEXT("Prop_PreviewMesh"), INVTEXT("Preview Mesh"), INVTEXT("Soft reference to static or skeletal mesh displayed on the 3D stage."), INVTEXT("预览网格体"), INVTEXT("在 3D 展示台中呈现的静态或骨骼网格体软引用。"));
	AddEntry(TEXT("Prop_IdleAnimation"), INVTEXT("Idle Animation"), INVTEXT("Optional idle animation played for skeletal preview meshes."), INVTEXT("待机动画"), INVTEXT("骨骼网格体在 3D 展示台上播放的可选待机动画。"));
	AddEntry(TEXT("Prop_RelativeTransformOffset"), INVTEXT("Relative Transform Offset"), INVTEXT("Relative transform offset applied to the preview mesh on the stage."), INVTEXT("相对变换偏移"), INVTEXT("应用于展台预览网格体的局部位置、旋转与缩放偏移。"));
	AddEntry(TEXT("Prop_DefaultCameraDistanceMultiplier"), INVTEXT("Camera Distance Multiplier"), INVTEXT("Multiplier applied to auto-framing camera distance."), INVTEXT("默认相机距离倍率"), INVTEXT("应用于 3D 展台自动构图相机距离的缩放倍率。"));
	AddEntry(TEXT("Prop_InitialRotation"), INVTEXT("Initial Rotation"), INVTEXT("Initial inspection orbit rotation for the preview mesh."), INVTEXT("初始旋转"), INVTEXT("3D 展示台加载条目时的初始观察旋转角度。"));
	AddEntry(TEXT("Prop_ExtendedLoreText"), INVTEXT("Extended Lore Text"), INVTEXT("Detailed background story revealed as mastery progresses."), INVTEXT("扩展背景故事"), INVTEXT("随图鉴熟练度推进解锁的详尽背景故事文本。"));
	AddEntry(TEXT("Prop_UnlockMasteryStage"), INVTEXT("Unlock Mastery Stage"), INVTEXT("Mastery stage required before this lore fragment is revealed."), INVTEXT("解锁熟练度阶段"), INVTEXT("揭示此背景故事片段所需的图鉴熟练度阶段阈值。"));

	// 4. Properties - Settings & Preview Stage
	AddEntry(TEXT("Prop_PresetDisplayName"), INVTEXT("Preset Display Name"), INVTEXT("Human-readable label for this OmniCodex configuration preset."), INVTEXT("预设展示名称"), INVTEXT("该 OmniCodex 配置预设的可读展示名称。"));
	AddEntry(TEXT("Prop_OverrideConfigAsset"), INVTEXT("Override Config Preset Asset"), INVTEXT("Optional UOC_ConfigDataAsset preset overriding inline DefaultConfig."), INVTEXT("覆盖预设配置资产"), INVTEXT("可选的 UOC_ConfigDataAsset 预设覆盖；指定后优先于内联默认配置生效。"));
	AddEntry(TEXT("Prop_DefaultConfig"), INVTEXT("Default Config"), INVTEXT("Inline global feature toggles and tuning parameters."), INVTEXT("默认内联配置"), INVTEXT("无需创建预设资产即可直接调节的全局功能开关与倍率参数。"));
	AddEntry(TEXT("Prop_DefaultArmLength"), INVTEXT("Default Arm Length"), INVTEXT("Default camera inspection distance before auto-framing."), INVTEXT("默认相机距离"), INVTEXT("自动构图前 3D 展示台的默认相机距离。"));
	AddEntry(TEXT("Prop_MinArmLength"), INVTEXT("Min Arm Length"), INVTEXT("Minimum allowed camera inspection distance."), INVTEXT("最小相机距离"), INVTEXT("3D 展示台允许缩放的最小相机距离。"));
	AddEntry(TEXT("Prop_MaxArmLength"), INVTEXT("Max Arm Length"), INVTEXT("Maximum allowed camera inspection distance."), INVTEXT("最大相机距离"), INVTEXT("3D 展示台允许缩放的最大相机距离。"));

	// 5. Plugin-Scoped Categories (never override generic global root category "Codex")
	AddEntry(TEXT("Cat_Codex|Item"), INVTEXT("Item Link"), INVTEXT("Item binding and first-acquisition unlock rules."), INVTEXT("图鉴与物品"), INVTEXT("物品绑定与首次获得自动解锁规则。"));
	AddEntry(TEXT("Cat_Codex|Extensions"), INVTEXT("Extensions"), INVTEXT("Polymorphic codex fragments."), INVTEXT("图鉴扩展片段"), INVTEXT("多态图鉴扩展配置片段。"));
	AddEntry(TEXT("Cat_OmniCodex|Settings"), INVTEXT("OmniCodex Settings"), INVTEXT("OmniCodex global configuration and presets."), INVTEXT("图鉴设置"), INVTEXT("OmniCodex 全局配置与预设接口。"));
	AddEntry(TEXT("Cat_OmniCodex|Preview"), INVTEXT("OmniCodex Preview"), INVTEXT("OmniCodex 3D studio inspection stage controls."), INVTEXT("图鉴 3D 预览"), INVTEXT("OmniCodex 3D 展示台预览与构图控制。"));
	AddEntry(TEXT("Cat_OmniCodex|Runtime"), INVTEXT("OmniCodex Runtime"), INVTEXT("OmniCodex runtime subsystem queries and unlocks."), INVTEXT("图鉴运行时"), INVTEXT("OmniCodex 运行时查询与解锁接口。"));
	AddEntry(TEXT("Cat_OmniCodex|Network"), INVTEXT("OmniCodex Network"), INVTEXT("Server-authoritative codex replication APIs."), INVTEXT("图鉴网络同步"), INVTEXT("服务端权威图鉴网络同步接口。"));
	AddEntry(TEXT("Cat_OmniCodex|Save"), INVTEXT("OmniCodex Save"), INVTEXT("OmniCodex disk persistence APIs."), INVTEXT("图鉴存档"), INVTEXT("OmniCodex 磁盘存档读写接口。"));
	AddEntry(TEXT("Cat_OmniCodex|Delegates"), INVTEXT("OmniCodex Delegates"), INVTEXT("OmniCodex state change events."), INVTEXT("图鉴事件委托"), INVTEXT("OmniCodex 图鉴状态变更通知委托。"));
}

UDataTable* FOC_EditorLoc::EnsureLocalizationDataTable()
{
	if (!IsLocalizationAllowedForEnvironment(IsRunningCommandlet(), GIsEditor)) return nullptr;
	if (UDataTable* Existing = CachedDataTable.Get()) return Existing;
	if (bAttemptedLoadDataTable) return nullptr;

	bAttemptedLoadDataTable = true;
	const FString AssetPath = GetDefaultAssetPath();
	UDataTable* LoadedTable = OC_EditorLocInternal::FindOrReadExistingDataTable(AssetPath);
	if (!IsValid(LoadedTable)) return nullptr;

	if (!IsValidLocalizationDataTable(LoadedTable))
	{
		UE_LOG(LogOmniCodexEditor, Warning,
			TEXT("OmniCodex localization DataTable '%s' uses unexpected RowStruct '%s' (expected '%s'); ignoring asset."),
			*AssetPath,
			*GetNameSafe(LoadedTable->GetRowStruct()),
			*FOC_EditorLocRow::StaticStruct()->GetName());
		return nullptr;
	}

	CachedDataTable.Reset(LoadedTable);
	return CachedDataTable.Get();
}

UDataTable* FOC_EditorLoc::CreateOrUpdateLocalizationDataTableAsset()
{
	if (!IsLocalizationAllowedForEnvironment(IsRunningCommandlet(), GIsEditor)) return nullptr;

	PopulateBuiltinEntries();
	const FString AssetPath = GetDefaultAssetPath();
	if (AssetPath.IsEmpty()) return nullptr;

	UDataTable* ExistingDT = OC_EditorLocInternal::FindOrReadExistingDataTable(AssetPath);
	if (IsValid(ExistingDT))
	{
		if (!IsValidLocalizationDataTable(ExistingDT))
		{
			UE_LOG(LogOmniCodexEditor, Error,
				TEXT("Cannot update localization DataTable '%s': RowStruct '%s' does not match '%s'."),
				*AssetPath,
				*GetNameSafe(ExistingDT->GetRowStruct()),
				*FOC_EditorLocRow::StaticStruct()->GetName());
			return nullptr;
		}

		bool bModified = false;
		for (const TPair<FName, FOC_EditorLocRow>& Kvp : BuiltinLocEntries)
		{
			if (ExistingDT->FindRow<FOC_EditorLocRow>(Kvp.Key, TEXT(""), false)) continue;
			if (!bModified)
			{
				ExistingDT->Modify();
				bModified = true;
			}
			ExistingDT->AddRow(Kvp.Key, Kvp.Value);
		}
		if (bModified) ExistingDT->MarkPackageDirty();

		CachedDataTable.Reset(ExistingDT);
		bAttemptedLoadDataTable = true;
		return ExistingDT;
	}

	const FString PackagePath = FPackageName::ObjectPathToPackageName(AssetPath);
	const FString AssetName = FPackageName::GetShortName(AssetPath);
	if (PackagePath.IsEmpty() || AssetName.IsEmpty()) return nullptr;

	UPackage* Package = CreatePackage(*PackagePath);
	if (!Package) return nullptr;

	UDataTable* NewTable = NewObject<UDataTable>(Package, FName(*AssetName), RF_Public | RF_Standalone | RF_Transactional);
	if (!NewTable) return nullptr;

	NewTable->RowStruct = FOC_EditorLocRow::StaticStruct();
	NewTable->Modify();
	for (const TPair<FName, FOC_EditorLocRow>& Kvp : BuiltinLocEntries)
	{
		NewTable->AddRow(Kvp.Key, Kvp.Value);
	}

	FAssetRegistryModule::AssetCreated(NewTable);
	NewTable->MarkPackageDirty();

	CachedDataTable.Reset(NewTable);
	bAttemptedLoadDataTable = true;
	return NewTable;
}

void FOC_EditorLoc::ReloadLocalizationDataTable()
{
	CachedDataTable.Reset();
	bAttemptedLoadDataTable = false;
	EnsureLocalizationDataTable();
	ApplyDetailsLocalization();
}

UDataTable* FOC_EditorLoc::ResolveActiveDataTable()
{
#if WITH_DEV_AUTOMATION_TESTS
	if (UDataTable* TestTable = TestOverrideDataTable.Get())
	{
		if (IsValidLocalizationDataTable(TestTable)) return TestTable;
	}
#endif
	return EnsureLocalizationDataTable();
}

const FOC_EditorLocRow* FOC_EditorLoc::FindRow(const FName& Key)
{
	InitializeIfNeeded();
	if (Key.IsNone()) return nullptr;

	if (UDataTable* ActiveTable = ResolveActiveDataTable())
	{
		if (const FOC_EditorLocRow* Row = ActiveTable->FindRow<FOC_EditorLocRow>(Key, TEXT(""), false)) return Row;
	}

	return BuiltinLocEntries.Find(Key);
}

FText FOC_EditorLoc::ResolveLocalizedText(const FName& Key, const bool bUseChinese, const bool bIsTooltip, const FText& FallbackEn)
{
	InitializeIfNeeded();
	if (Key.IsNone()) return FallbackEn;

	const FOC_EditorLocRow* Row = FindRow(Key);
	if (Row)
	{
		const FText RowText = OC_EditorLocInternal::ResolveRowValue(*Row, bUseChinese, bIsTooltip);
		if (!RowText.IsEmpty()) return RowText;
	}

	if (const FOC_EditorLocRow* BuiltinRow = BuiltinLocEntries.Find(Key); BuiltinRow && BuiltinRow != Row)
	{
		const FText BuiltinText = OC_EditorLocInternal::ResolveRowValue(*BuiltinRow, bUseChinese, bIsTooltip);
		if (!BuiltinText.IsEmpty()) return BuiltinText;
	}

	return FallbackEn;
}

FText FOC_EditorLoc::ResolvePropertyLocalizedText(const UStruct* Struct, const FProperty* Property, const bool bUseChinese, const bool bIsTooltip)
{
	if (!Property) return FText::GetEmpty();

	if (Struct)
	{
		const FName NamespacedKey(*FString::Printf(TEXT("%s_%s"), *Struct->GetName(), *Property->GetName()));
		const FText NamespacedText = ResolveLocalizedText(NamespacedKey, bUseChinese, bIsTooltip, FText::GetEmpty());
		if (!NamespacedText.IsEmpty()) return NamespacedText;
	}

	if (const UStruct* OwnerStruct = Property->GetOwnerStruct())
	{
		if (OwnerStruct != Struct)
		{
			const FName OwnerNamespacedKey(*FString::Printf(TEXT("%s_%s"), *OwnerStruct->GetName(), *Property->GetName()));
			const FText OwnerText = ResolveLocalizedText(OwnerNamespacedKey, bUseChinese, bIsTooltip, FText::GetEmpty());
			if (!OwnerText.IsEmpty()) return OwnerText;
		}
	}

	const FName LegacyKey(*FString::Printf(TEXT("Prop_%s"), *Property->GetName()));
	return ResolveLocalizedText(LegacyKey, bUseChinese, bIsTooltip, FText::GetEmpty());
}

void FOC_EditorLoc::ApplyDetailsLocalization()
{
	if (!IsLocalizationAllowedForEnvironment(IsRunningCommandlet(), GIsEditor)) return;

	PopulateBuiltinEntries();
	const bool bZh = ShouldUseChinese();
	FTextLocalizationResource LocResource;

	struct FLocalizedStructSpec
	{
		UStruct* Struct;
		FName TypeLocKey;
	};

	const FLocalizedStructSpec StructSpecs[] = {
		{ UOC_CodexEntryData::StaticClass(), TEXT("Class_UOC_CodexEntryData") },
		{ UOC_ConfigDataAsset::StaticClass(), TEXT("Class_UOC_ConfigDataAsset") },
		{ UOC_DeveloperSettings::StaticClass(), TEXT("Class_UOC_DeveloperSettings") },
		{ AOC_CodexPreviewStage::StaticClass(), TEXT("Class_AOC_CodexPreviewStage") },
		{ FOC_CodexFragment_3DPreview::StaticStruct(), TEXT("Struct_FOC_CodexFragment_3DPreview") },
		{ FOC_CodexFragment_Lore::StaticStruct(), TEXT("Struct_FOC_CodexFragment_Lore") }
	};

	// Read-only metadata inspection (never mutates UClass/UStruct/FProperty MetaData so SourceString hashes stay stable across language toggles)
	for (const FLocalizedStructSpec& Spec : StructSpecs)
	{
		UStruct* Struct = Spec.Struct;
		if (!Struct) continue;

		const FString StructKey = Struct->GetFullGroupName(false);
		const FString StructDisplayStr = ResolveLocalizedText(Spec.TypeLocKey, bZh, false, FText::GetEmpty()).ToString();
		if (!StructDisplayStr.IsEmpty())
		{
			const FString* MetaDisplayName = Struct->FindMetaData(TEXT("DisplayName"));
			const FString NativeStructDisplaySource = (MetaDisplayName && !MetaDisplayName->IsEmpty())
				? *MetaDisplayName
				: FName::NameToDisplayString(Struct->GetName(), false);
			LocResource.AddEntry(TEXT("UObjectDisplayNames"), StructKey, NativeStructDisplaySource, StructDisplayStr, 0);
		}

		const FString StructToolTipStr = ResolveLocalizedText(Spec.TypeLocKey, bZh, true, FText::GetEmpty()).ToString();
		if (!StructToolTipStr.IsEmpty())
		{
			const FString NativeToolTipSource = Struct->GetMetaData(TEXT("Tooltip"));
			if (!NativeToolTipSource.IsEmpty())
			{
				LocResource.AddEntry(TEXT("UObjectToolTips"), StructKey, NativeToolTipSource, StructToolTipStr, 0);
			}
			const FString NativeShortToolTipSource = Struct->GetMetaData(TEXT("ShortTooltip"));
			if (!NativeShortToolTipSource.IsEmpty())
			{
				LocResource.AddEntry(TEXT("UObjectShortTooltips"), StructKey, NativeShortToolTipSource, StructToolTipStr, 0);
			}
		}

		for (TFieldIterator<FProperty> PropIt(Struct, EFieldIteratorFlags::ExcludeSuper); PropIt; ++PropIt)
		{
			FProperty* Prop = *PropIt;
			if (!Prop) continue;

			const FString DisplayNameStr = ResolvePropertyLocalizedText(Struct, Prop, bZh, false).ToString();
			const FString ToolTipStr = ResolvePropertyLocalizedText(Struct, Prop, bZh, true).ToString();
			if (DisplayNameStr.IsEmpty() && ToolTipStr.IsEmpty()) continue;

			const FString GroupKey = Prop->GetFullGroupName(false);
			if (!DisplayNameStr.IsEmpty())
			{
				const FString* MetaDisplayName = Prop->FindMetaData(TEXT("DisplayName"));
				const FString NativeDisplaySource = (MetaDisplayName && !MetaDisplayName->IsEmpty())
					? *MetaDisplayName
					: FName::NameToDisplayString(Prop->GetName(), Prop->IsA<FBoolProperty>());
				LocResource.AddEntry(TEXT("UObjectDisplayNames"), GroupKey, NativeDisplaySource, DisplayNameStr, 0);
			}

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

	// Only localize plugin-scoped categories; never override the shared global "Codex" root category (H-16)
	static const FName PluginScopedCategories[] = {
		TEXT("Codex|Item"),
		TEXT("Codex|Extensions"),
		TEXT("OmniCodex|Settings"),
		TEXT("OmniCodex|Preview"),
		TEXT("OmniCodex|Runtime"),
		TEXT("OmniCodex|Network"),
		TEXT("OmniCodex|Save"),
		TEXT("OmniCodex|Delegates")
	};

	for (const FName& CatName : PluginScopedCategories)
	{
		const FName CatKeyName(*FString::Printf(TEXT("Cat_%s"), *CatName.ToString()));
		const FString CatDisplayStr = ResolveLocalizedText(CatKeyName, bZh, false, FText::GetEmpty()).ToString();
		if (CatDisplayStr.IsEmpty()) continue;

		const FString NativeCatStr = CatName.ToString();
		LocResource.AddEntry(TEXT("UObjectCategory"), NativeCatStr, NativeCatStr, CatDisplayStr, 0);
	}

	if (!LocResource.IsEmpty())
	{
		FTextLocalizationManager::Get().UpdateFromLocalizationResource(LocResource);
	}
}

void FOC_EditorLoc::InitializeIfNeeded()
{
	if (bInitialized) return;
	bInitialized = true;

	PopulateBuiltinEntries();
	if (!IsLocalizationAllowedForEnvironment(IsRunningCommandlet(), GIsEditor)) return;

	RefreshLanguageFromConfig();

	if (FInternationalization::IsAvailable() && !CultureChangedHandle.IsValid())
	{
		CultureChangedHandle = FInternationalization::Get().OnCultureChanged().AddStatic(&FOC_EditorLoc::HandleEditorCultureChanged);
	}

	if (!ReloadCompleteHandle.IsValid())
	{
		ReloadCompleteHandle = FCoreUObjectDelegates::ReloadCompleteDelegate.AddStatic(&FOC_EditorLoc::HandleReloadComplete);
	}

	EnsureLocalizationDataTable();
	ApplyDetailsLocalization();
}

void FOC_EditorLoc::Shutdown()
{
	if (CultureChangedHandle.IsValid() && FInternationalization::IsAvailable())
	{
		FInternationalization::Get().OnCultureChanged().Remove(CultureChangedHandle);
	}
	CultureChangedHandle.Reset();

	if (ReloadCompleteHandle.IsValid())
	{
		FCoreUObjectDelegates::ReloadCompleteDelegate.Remove(ReloadCompleteHandle);
	}
	ReloadCompleteHandle.Reset();

	OnLanguageChanged.Clear();
	CachedDataTable.Reset();
#if WITH_DEV_AUTOMATION_TESTS
	TestOverrideDataTable.Reset();
#endif
	BuiltinLocEntries.Reset();
	CurrentLanguage = EOC_EditorLanguage::FollowEditor;
	bAttemptedLoadDataTable = false;
	bInitialized = false;
}

FText FOC_EditorLoc::GetText(const FName& Key, const FText& FallbackEn)
{
	const bool bUseChinese = ShouldUseChinese();
	return ResolveLocalizedText(Key, bUseChinese, false, FallbackEn);
}

FText FOC_EditorLoc::GetTooltip(const FName& Key, const FText& FallbackEn)
{
	const bool bUseChinese = ShouldUseChinese();
	return ResolveLocalizedText(Key, bUseChinese, true, FallbackEn);
}

#if WITH_DEV_AUTOMATION_TESTS
bool FOC_EditorLoc::SetDataTableOverrideForTest(UDataTable* InTestTable)
{
	if (!InTestTable)
	{
		TestOverrideDataTable.Reset();
		return true;
	}

	if (!IsValidLocalizationDataTable(InTestTable)) return false;

	TestOverrideDataTable.Reset(InTestTable);
	return true;
}
#endif
