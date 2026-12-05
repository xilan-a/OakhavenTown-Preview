#include "Workbench/SCGAS_CharacterWorkbench.h"
#include "Workbench/SCGAS_CharacterViewport.h"

#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Workbench/CGAS_CharacterClassInfoEditorToolkit.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_TagRegistry.h"
#include "DetailLayoutBuilder.h"
#include "DetailsViewArgs.h"
#include "Editor.h"
#include "IDetailsView.h"
#include "Workbench/CGAS_CharacterPresetTemplates.h"
#include "Workbench/SCGAS_PresetPickerDlg.h"
#include "Workbench/SCGAS_ClassInfoDiffViewer.h"
#include "Misc/DataValidation.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Localization/CGAS_EditorLoc.h"
#include "Localization/CGAS_EditorLocTypes.h"
#include "CoreGASEditor.h"
#include "Workbench/CGAS_CharacterEditorSectionProvider.h"
#include "Kismet2/SClassPickerDialog.h"
#include "ClassViewerFilter.h"
#include "AssetToolsModule.h"
#include "Factories/DataAssetFactory.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "PropertyCustomizationHelpers.h"
#include "GameplayTagsEditorModule.h"
#include "GameplayTagsManager.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/ARFilter.h"
#include "Brushes/SlateImageBrush.h"

#define LOCTEXT_NAMESPACE "SCGAS_CharacterWorkbench"

const FName SCGAS_CharacterWorkbench::SectionId_PersonaBio = FName(TEXT("PersonaBio"));
const FName SCGAS_CharacterWorkbench::SectionId_PawnConfig = FName(TEXT("PawnConfig"));
const FName SCGAS_CharacterWorkbench::SectionId_RandomTemplate = FName(TEXT("RandomTemplate"));
const FName SCGAS_CharacterWorkbench::SectionId_SimPreview = FName(TEXT("SimPreview"));

namespace CGAS_Workbench
{
	static const FSlateBrush* GetSafeBrush(const FName& BrushName)
	{
		if (const FSlateBrush* Brush = FAppStyle::GetOptionalBrush(BrushName)) return Brush;
		if (const FSlateBrush* Fallback = FAppStyle::GetOptionalBrush(TEXT("Icons.Details"))) return Fallback;
		return FAppStyle::GetNoBrush();
	}



	enum class ESectionGroup : uint8
	{
		BaseDefinition,
		Presentation,
		FullGAS,
		SimNPC,
		System
	};

	struct FSection
	{
		FName Id;
		FText Label;
		FText Description;
		ESectionGroup Group;
	};

	static TArray<FSection> GetSections(
		ECGAS_CharacterRuntimeMode Mode,
		bool bSupportsPromotion = false,
		ECGAS_CharacterArchetypeMode ArchetypeMode = ECGAS_CharacterArchetypeMode::ConcreteCharacter)
	{
		TArray<FSection> Sections;
		// 1. 基础定义 (通用)
		Sections.Add({
			TEXT("Overview"),
			CGAS_ED_LOC("Nav_Overview", "Overview"),
			CGAS_ED_TIP("Nav_Overview", "Core identity, runtime mode, and class configuration"),
			ESectionGroup::BaseDefinition
		});

		Sections.Add({
			TEXT("PersonaBio"),
			CGAS_ED_LOC("Nav_PersonaBio", "角色设定与档案"),
			CGAS_ED_TIP("Nav_PersonaBio", "RPG character persona: surname/given name, gender, age, height (cm), weight (kg), personality tags, and biography"),
			ESectionGroup::BaseDefinition
		});

		if (ArchetypeMode == ECGAS_CharacterArchetypeMode::RandomTemplate)
		{
			Sections.Add({
				TEXT("RandomTemplate"),
				CGAS_ED_LOC("Nav_RandomTemplate", "🎲 随机生成规则"),
				CGAS_ED_TIP("Nav_RandomTemplate", "Random mesh pool, scale range, stat variance, and weighted ability/tag pools"),
				ESectionGroup::BaseDefinition
			});
		}

		// 1.5 轻量级 Pawn 本体与外观动画配置 (通用必有)
		Sections.Add({
			TEXT("PawnConfig"),
			CGAS_ED_LOC("Nav_PawnConfig", "Pawn & 外观移动"),
			CGAS_ED_TIP("Nav_PawnConfig", "Lightweight Pawn class, SkeletalMesh, AnimClass, socket attachments, collision sphere, and movement parameters"),
			ESectionGroup::Presentation
		});

		// 2. 根据模式严格过滤，Full 模式或开启晋升的 Sim 模式均可显示 FullGAS 设置
		if (Mode == ECGAS_CharacterRuntimeMode::FullGAS || bSupportsPromotion)
		{
			Sections.Add({
				TEXT("GASAttributes"),
				CGAS_ED_LOC("Nav_GASAttributes", "GAS Attributes"),
				CGAS_ED_TIP("Nav_GASAttributes", "AttributeSet classes, default GE, and initial overrides"),
				ESectionGroup::FullGAS
			});
			Sections.Add({
				TEXT("Abilities"),
				CGAS_ED_LOC("Nav_Abilities", "Abilities"),
				CGAS_ED_TIP("Nav_Abilities", "GameplayAbilities granted upon initialization"),
				ESectionGroup::FullGAS
			});
		}
		if (Mode == ECGAS_CharacterRuntimeMode::SimulatedNPC)
		{
			Sections.Add({
				TEXT("SimStats"),
				CGAS_ED_LOC("Nav_SimStats", "SimStats"),
				CGAS_ED_TIP("Nav_SimStats", "Shared StatRegistry template and per-character overrides"),
				ESectionGroup::SimNPC
			});
			Sections.Add({
				TEXT("SimTags"),
				CGAS_ED_LOC("Nav_SimTags", "SimTags"),
				CGAS_ED_TIP("Nav_SimTags", "Compact 64-bit bitmap tags for lightweight NPC states"),
				ESectionGroup::SimNPC
			});
			Sections.Add({
				TEXT("SimPreview"),
				CGAS_ED_LOC("Nav_SimPreview", "Sim Preview"),
				CGAS_ED_TIP("Nav_SimPreview", "Offline pure simulation step-through, fast-forwarding, and event timeline"),
				ESectionGroup::SimNPC
			});
		}

		// 3. 系统与诊断 (通用)
		Sections.Add({
			TEXT("Advanced"),
			CGAS_ED_LOC("Nav_SystemInfo", "System Info"),
			CGAS_ED_TIP("Nav_SystemInfo", "Network replication mode, bandwidth cost, and diagnostics"),
			ESectionGroup::System
		});

		return Sections;
	}

	static UCGAS_FullProfile* ResolveEditableFullProfile(UCGAS_CharacterClassInfo* Info)
	{
		if (!Info) return nullptr;
		if (Info->GetRuntimeMode() == ECGAS_CharacterRuntimeMode::FullGAS)
		{
			if (UCGAS_FullProfile* Existing = Info->GetFullProfile()) return Existing;
			Info->Modify();
			UCGAS_FullProfile* Created = Info->GetOrCreateFullProfile();
			Info->MarkPackageDirty();
			return Created;
		}
		if (UCGAS_SimProfile* Sim = Info->GetSimProfile())
		{
			if (Sim->bSupportsPromotionToFullGAS)
			{
				if (!Sim->PromotionFullProfile)
				{
					Sim->Modify();
					Info->Modify();
					UCGAS_FullProfile* NewPromo = NewObject<UCGAS_FullProfile>(
						Sim, UCGAS_FullProfile::StaticClass(), NAME_None, RF_Public | RF_Transactional);
					NewPromo->AttributeSets.Add(UCGAS_VitalSet::StaticClass());
					NewPromo->AttributeSets.Add(UCGAS_ResourceSet::StaticClass());
					NewPromo->AttributeSets.Add(UCGAS_CombatSet::StaticClass());
					NewPromo->AttributeSets.Add(UCGAS_MovementSet::StaticClass());
					NewPromo->AttributeSets.Add(UCGAS_MetaSet::StaticClass());
					Sim->PromotionFullProfile = NewPromo;
					Sim->PostEditChange();
					Info->MarkPackageDirty();
				}
				return Sim->PromotionFullProfile;
			}
		}
		return nullptr;
	}

	static UCGAS_FullProfile* FindExistingFullProfileForEdit(UCGAS_CharacterClassInfo* Info)
	{
		if (!Info) return nullptr;
		if (Info->GetRuntimeMode() == ECGAS_CharacterRuntimeMode::FullGAS) return Info->GetFullProfile();
		if (UCGAS_SimProfile* Sim = Info->GetSimProfile())
		{
			if (Sim->bSupportsPromotionToFullGAS) return Sim->PromotionFullProfile.Get();
		}
		return nullptr;
	}

	static const UCGAS_FullProfile* ResolveFullProfileReadOnly(const UCGAS_CharacterClassInfo* Info)
	{
		if (!Info) return nullptr;
		if (Info->GetRuntimeMode() == ECGAS_CharacterRuntimeMode::FullGAS) return Info->GetFullProfile();
		if (const UCGAS_SimProfile* Sim = Info->GetSimProfile())
		{
			if (Sim->bSupportsPromotionToFullGAS) return Sim->PromotionFullProfile;
		}
		return nullptr;
	}
}

namespace CGAS_CustomDA
{
	static UObject* CreateNewDataAssetForClass(UCGAS_CharacterClassInfo* ClassInfo, UClass* AssetClass)
	{
		if (!ClassInfo || !AssetClass) return nullptr;

		const FString PackagePath = FPackageName::GetLongPackagePath(ClassInfo->GetOutermost()->GetName());
		FString CleanClassName = AssetClass->GetName();
		if (CleanClassName.StartsWith(TEXT("U"))) CleanClassName.RightChopInline(1);

		const FString BaseName = FString::Printf(TEXT("DA_%s_%s"), *ClassInfo->GetName(), *CleanClassName);
		FString UniquePackageName;
		FString UniqueAssetName;
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		AssetTools.CreateUniqueAssetName(PackagePath / BaseName, TEXT(""), UniquePackageName, UniqueAssetName);

		TStrongObjectPtr<UDataAssetFactory> Factory(NewObject<UDataAssetFactory>());
		Factory->DataAssetClass = AssetClass;
		return AssetTools.CreateAsset(UniqueAssetName, PackagePath, AssetClass, Factory.Get());
	}

	class SGenericCharacterDASection final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SGenericCharacterDASection) {}
			SLATE_ARGUMENT(FCGAS_CharacterEditorSectionContext, Context)
			SLATE_ARGUMENT(TSubclassOf<UDataAsset>, AssetClass)
			SLATE_ARGUMENT(int32, EntryIndex)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Context = InArgs._Context;
			AssetClass = InArgs._AssetClass;
			EntryIndex = InArgs._EntryIndex;

			Rebuild();
		}

		int32 FindMatchingEntryIndex() const
		{
			UCGAS_CharacterClassInfo* Info = Context.ClassInfo.Get();
			if (!Info) return INDEX_NONE;

			if (Info->AssociatedDataAssets.IsValidIndex(EntryIndex) &&
				(!AssetClass || (Info->AssociatedDataAssets[EntryIndex].AssetClass && Info->AssociatedDataAssets[EntryIndex].AssetClass->IsChildOf(AssetClass))))
			{
				return EntryIndex;
			}
			if (AssetClass)
			{
				for (int32 Idx = 0; Idx < Info->AssociatedDataAssets.Num(); ++Idx)
				{
					const FCGAS_AssociatedDataAssetEntry& Entry = Info->AssociatedDataAssets[Idx];
					if (Entry.AssetClass && Entry.AssetClass->IsChildOf(AssetClass)) return Idx;
				}
			}
			return INDEX_NONE;
		}

		const TSoftObjectPtr<UDataAsset>* FindAssociatedAssetSoftPtr() const
		{
			UCGAS_CharacterClassInfo* Info = Context.ClassInfo.Get();
			if (!Info) return nullptr;
			const int32 MatchedIdx = FindMatchingEntryIndex();
			if (Info->AssociatedDataAssets.IsValidIndex(MatchedIdx)) return &Info->AssociatedDataAssets[MatchedIdx].AssociatedAsset;
			return nullptr;
		}

		UDataAsset* GetAssociatedAsset() const
		{
			const TSoftObjectPtr<UDataAsset>* SoftPtr = FindAssociatedAssetSoftPtr();
			if (!SoftPtr || SoftPtr->IsNull())
			{
				CachedAsset.Reset();
				CachedAssetPath.Reset();
				bAttemptedLoad = false;
				return nullptr;
			}

			const FSoftObjectPath CurrentPath = SoftPtr->ToSoftObjectPath();
			if (CurrentPath != CachedAssetPath)
			{
				CachedAssetPath = CurrentPath;
				CachedAsset.Reset();
				bAttemptedLoad = false;
			}

			if (UDataAsset* Loaded = SoftPtr->Get())
			{
				CachedAsset = Loaded;
				return Loaded;
			}
			if (!bAttemptedLoad)
			{
				bAttemptedLoad = true;
				CachedAsset = SoftPtr->LoadSynchronous();
			}
			return CachedAsset.Get();
		}

		void RequestDeferredRebuild()
		{
			if (!FSlateApplication::IsInitialized() || IsRunningCommandlet())
			{
				Rebuild();
				return;
			}

			if (bPendingRebuild) return;
			bPendingRebuild = true;
			const TWeakPtr<SGenericCharacterDASection> WeakSelf = StaticCastWeakPtr<SGenericCharacterDASection>(AsWeak());
			RegisterActiveTimer(0.0f, FWidgetActiveTimerDelegate::CreateLambda([WeakSelf](double, float)
			{
				if (TSharedPtr<SGenericCharacterDASection> Pinned = WeakSelf.Pin())
				{
					Pinned->bPendingRebuild = false;
					Pinned->Rebuild();
				}
				return EActiveTimerReturnType::Stop;
			}));
		}

		void SetAssociatedAsset(UDataAsset* NewAsset)
		{
			UCGAS_CharacterClassInfo* Info = Context.ClassInfo.Get();
			if (!Info || !AssetClass) return;

			UDataAsset* OldAsset = GetAssociatedAsset();
			const FScopedTransaction Transaction(INVTEXT("Set Associated DataAsset"));
			Info->Modify();

			const int32 MatchedIdx = FindMatchingEntryIndex();
			if (Info->AssociatedDataAssets.IsValidIndex(MatchedIdx))
			{
				Info->AssociatedDataAssets[MatchedIdx].AssociatedAsset = NewAsset;
			}
			else
			{
				Info->AddOrUpdateAssociatedDataAssetForEditor(AssetClass, NewAsset, GetCurrentScope());
			}
			Info->PostEditChange();
			Info->MarkPackageDirty();

			const FCGAS_CharacterEditorSectionContext LocalContext = Context;
			if (OldAsset && OldAsset != NewAsset && LocalContext.UntrackEditingObject) LocalContext.UntrackEditingObject(OldAsset);
			CachedAsset = NewAsset;
			CachedAssetPath = NewAsset ? FSoftObjectPath(NewAsset) : FSoftObjectPath();
			bAttemptedLoad = false;

			if (NewAsset && LocalContext.TrackEditingObject) LocalContext.TrackEditingObject(NewAsset);
			if (LocalContext.RequestRefresh) LocalContext.RequestRefresh();
			if (LocalContext.RequestValidation) LocalContext.RequestValidation();
			RequestDeferredRebuild();
		}

		ECGAS_AssociatedAssetScope GetCurrentScope() const
		{
			UCGAS_CharacterClassInfo* Info = Context.ClassInfo.Get();
			if (!Info) return ECGAS_AssociatedAssetScope::Always;
			const int32 MatchedIdx = FindMatchingEntryIndex();
			if (Info->AssociatedDataAssets.IsValidIndex(MatchedIdx)) return Info->AssociatedDataAssets[MatchedIdx].Scope;
			return ECGAS_AssociatedAssetScope::Always;
		}

		void SetScope(ECGAS_AssociatedAssetScope NewScope)
		{
			UCGAS_CharacterClassInfo* Info = Context.ClassInfo.Get();
			if (!Info || !AssetClass) return;

			const FScopedTransaction Transaction(INVTEXT("Change Associated DataAsset Scope"));
			Info->Modify();
			const int32 MatchedIdx = FindMatchingEntryIndex();
			if (Info->AssociatedDataAssets.IsValidIndex(MatchedIdx))
			{
				Info->AssociatedDataAssets[MatchedIdx].Scope = NewScope;
			}
			else
			{
				Info->AddOrUpdateAssociatedDataAssetForEditor(AssetClass, GetAssociatedAsset(), NewScope);
			}
			Info->PostEditChange();
			Info->MarkPackageDirty();
			const FCGAS_CharacterEditorSectionContext LocalContext = Context;
			if (LocalContext.RequestRefresh) LocalContext.RequestRefresh();
			if (LocalContext.RequestValidation) LocalContext.RequestValidation();
		}

		FReply OnCreateAndLinkClicked()
		{
			UCGAS_CharacterClassInfo* Info = Context.ClassInfo.Get();
			if (!Info || !AssetClass) return FReply::Handled();

			UObject* NewAsset = CreateNewDataAssetForClass(Info, AssetClass);
			if (UDataAsset* NewDA = Cast<UDataAsset>(NewAsset))
			{
				SetAssociatedAsset(NewDA);
			}
			return FReply::Handled();
		}

		FReply OnRemoveEntryClicked()
		{
			UCGAS_CharacterClassInfo* Info = Context.ClassInfo.Get();
			if (!Info || !AssetClass) return FReply::Handled();

			UDataAsset* OldAsset = GetAssociatedAsset();
			TSubclassOf<UDataAsset> KeyClassToRemove = AssetClass;
			const int32 MatchedIdx = FindMatchingEntryIndex();
			if (Info->AssociatedDataAssets.IsValidIndex(MatchedIdx) && Info->AssociatedDataAssets[MatchedIdx].AssetClass)
			{
				KeyClassToRemove = Info->AssociatedDataAssets[MatchedIdx].AssetClass;
			}

			const FScopedTransaction Transaction(INVTEXT("Remove Associated DataAsset Entry"));
			Info->Modify();
			Info->RemoveAssociatedDataAssetForEditor(KeyClassToRemove);
			Info->PostEditChange();
			Info->MarkPackageDirty();

			const FCGAS_CharacterEditorSectionContext LocalContext = Context;
			if (OldAsset && LocalContext.UntrackEditingObject) LocalContext.UntrackEditingObject(OldAsset);
			CachedAsset.Reset();
			CachedAssetPath.Reset();
			bAttemptedLoad = false;
			if (LocalContext.RequestRefresh) LocalContext.RequestRefresh();
			if (LocalContext.RequestValidation) LocalContext.RequestValidation();
			RequestDeferredRebuild();
			return FReply::Handled();
		}

		void Rebuild()
		{
			bAttemptedLoad = false;
			ChildSlot.DetachWidget();
			UCGAS_CharacterClassInfo* Info = Context.ClassInfo.Get();
			if (!Info || !AssetClass)
			{
				ChildSlot [ SNew(STextBlock).Text(NSLOCTEXT("CGAS_DA", "InvalidInfo", "Invalid Asset or Class")) ];
				return;
			}

			const TWeakPtr<SGenericCharacterDASection> WeakSelf = StaticCastWeakPtr<SGenericCharacterDASection>(AsWeak());
			UDataAsset* CurrentAsset = GetAssociatedAsset();
			if (CurrentAsset && Context.TrackEditingObject) Context.TrackEditingObject(CurrentAsset);

			TSharedPtr<SWidget> BodyWidget;
			if (CurrentAsset)
			{
				FDetailsViewArgs Args;
				Args.bHideSelectionTip = true;
				Args.bLockable = false;
				Args.bAllowSearch = true;
				Args.bShowOptions = false;
				Args.bShowModifiedPropertiesOption = false;

				FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
				DetailsView = PropertyModule.CreateDetailView(Args);
				DetailsView->SetObject(CurrentAsset);
				const FCGAS_CharacterEditorSectionContext LocalContext = Context;
				DetailsView->OnFinishedChangingProperties().AddLambda([LocalContext](const FPropertyChangedEvent&)
				{
					if (LocalContext.RequestRefresh) LocalContext.RequestRefresh();
					if (LocalContext.RequestValidation) LocalContext.RequestValidation();
				});
				BodyWidget = DetailsView;
			}
			else
			{
				BodyWidget = SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
					.Padding(30.0f)
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Center)
						.Padding(0.0f, 0.0f, 0.0f, 10.0f)
						[
							SNew(STextBlock)
							.Text(FText::Format(NSLOCTEXT("CGAS_DA", "NoAssetTitle", "未关联 {0} 数据资产"), FText::FromString(AssetClass->GetName())))
							.Font(FAppStyle::GetFontStyle(TEXT("HeadingSmall")))
							.ColorAndOpacity(FLinearColor(0.9f, 0.9f, 0.9f))
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Center)
						.Padding(0.0f, 0.0f, 0.0f, 16.0f)
						[
							SNew(STextBlock)
							.Text(NSLOCTEXT("CGAS_DA", "NoAssetDesc", "在上方选择已有数据资产，或点击下方按钮一键新建并关联。"))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.Justification(ETextJustify::Center)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Center)
						[
							SNew(SButton)
							.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
							.ContentPadding(FMargin(14.0f, 7.0f))
							.Text(NSLOCTEXT("CGAS_DA", "Btn_QuickCreateDA", "+ 一键新建并关联数据资产"))
							.OnClicked(this, &SGenericCharacterDASection::OnCreateAndLinkClicked)
						]
					];
			}

			ChildSlot
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 10.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
						.Padding(FMargin(12.0f, 10.0f))
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(0.0f, 0.0f, 0.0f, 8.0f)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(0.0f, 0.0f, 8.0f, 0.0f)
								[
									SNew(STextBlock)
									.Text(NSLOCTEXT("CGAS_DA", "Label_AssetClass", "数据资产类型:"))
									.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SNew(STextBlock)
									.Text(FText::FromString(AssetClass->GetName()))
									.ColorAndOpacity(FLinearColor(0.4f, 0.8f, 1.0f))
								]
								+ SHorizontalBox::Slot()
								.FillWidth(1.0f)
								[
									SNullWidget::NullWidget
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(8.0f, 0.0f, 4.0f, 0.0f)
								[
									SNew(STextBlock)
									.Text(NSLOCTEXT("CGAS_DA", "Label_Scope", "作用域:"))
									.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SNew(SComboButton)
									.OnGetMenuContent(this, &SGenericCharacterDASection::MakeScopeMenu)
									.ButtonContent()
									[
										SNew(STextBlock)
										.Text_Lambda([WeakSelf]()
										{
											const TSharedPtr<SGenericCharacterDASection> Pinned = WeakSelf.Pin();
											const ECGAS_AssociatedAssetScope Scope = Pinned.IsValid() ? Pinned->GetCurrentScope() : ECGAS_AssociatedAssetScope::Always;
											switch (Scope)
											{
											case ECGAS_AssociatedAssetScope::FullGASOnly:
												return NSLOCTEXT("CGAS_DA", "Scope_FullOnly", "仅 FullGAS");
											case ECGAS_AssociatedAssetScope::SimNPCOnly:
												return NSLOCTEXT("CGAS_DA", "Scope_SimOnly", "仅 SimNPC");
											default:
												return NSLOCTEXT("CGAS_DA", "Scope_Always", "始终生效 (Always)");
											}
										})
									]
								]
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(0.0f, 0.0f, 0.0f, 8.0f)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(0.0f, 0.0f, 8.0f, 0.0f)
								[
									SNew(STextBlock)
									.Text(NSLOCTEXT("CGAS_DA", "Label_Asset", "关联资产:"))
								]
								+ SHorizontalBox::Slot()
								.FillWidth(1.0f)
								.VAlign(VAlign_Center)
								[
									SNew(SObjectPropertyEntryBox)
									.AllowedClass(AssetClass)
									.AllowClear(true)
									.DisplayThumbnail(true)
									.ObjectPath_Lambda([WeakSelf]()
									{
										const TSharedPtr<SGenericCharacterDASection> Pinned = WeakSelf.Pin();
										const TSoftObjectPtr<UDataAsset>* SoftPtr = Pinned.IsValid() ? Pinned->FindAssociatedAssetSoftPtr() : nullptr;
										return (SoftPtr && !SoftPtr->IsNull()) ? SoftPtr->ToSoftObjectPath().ToString() : FString();
									})
									.OnObjectChanged_Lambda([WeakSelf](const FAssetData& AssetData)
									{
										if (TSharedPtr<SGenericCharacterDASection> Pinned = WeakSelf.Pin())
										{
											Pinned->SetAssociatedAsset(Cast<UDataAsset>(AssetData.GetAsset()));
										}
									})
								]
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(SWrapBox)
								.UseAllottedSize(true)
								+ SWrapBox::Slot()
								.Padding(0.0f, 0.0f, 6.0f, 4.0f)
								[
									SNew(SButton)
									.ButtonStyle(FAppStyle::Get(), CurrentAsset ? "SimpleButton" : "PrimaryButton")
									.ContentPadding(FMargin(8.0f, 4.0f))
									.Text(NSLOCTEXT("CGAS_DA", "Btn_CreateAndLink", "+ 新建并关联"))
									.IsEnabled_Lambda([WeakSelf]()
									{
										const TSharedPtr<SGenericCharacterDASection> Pinned = WeakSelf.Pin();
										const TSoftObjectPtr<UDataAsset>* SoftPtr = Pinned.IsValid() ? Pinned->FindAssociatedAssetSoftPtr() : nullptr;
										return !SoftPtr || SoftPtr->IsNull();
									})
									.OnClicked(this, &SGenericCharacterDASection::OnCreateAndLinkClicked)
								]
								+ SWrapBox::Slot()
								.Padding(0.0f, 0.0f, 6.0f, 4.0f)
								[
									SNew(SButton)
									.ButtonStyle(FAppStyle::Get(), "SimpleButton")
									.ContentPadding(FMargin(8.0f, 4.0f))
									.Text(NSLOCTEXT("CGAS_DA", "Btn_OpenAsset", "独立窗口打开"))
									.IsEnabled_Lambda([WeakSelf]()
									{
										const TSharedPtr<SGenericCharacterDASection> Pinned = WeakSelf.Pin();
										const TSoftObjectPtr<UDataAsset>* SoftPtr = Pinned.IsValid() ? Pinned->FindAssociatedAssetSoftPtr() : nullptr;
										return SoftPtr && !SoftPtr->IsNull();
									})
									.OnClicked_Lambda([WeakSelf]()
									{
										if (TSharedPtr<SGenericCharacterDASection> Pinned = WeakSelf.Pin())
										{
											if (GEditor)
											{
												if (UDataAsset* LoadedDA = Pinned->GetAssociatedAsset())
												{
													GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(LoadedDA);
												}
											}
										}
										return FReply::Handled();
									})
								]
								+ SWrapBox::Slot()
								.Padding(0.0f, 0.0f, 6.0f, 4.0f)
								[
									SNew(SButton)
									.ButtonStyle(FAppStyle::Get(), "SimpleButton")
									.ContentPadding(FMargin(8.0f, 4.0f))
									.Text(NSLOCTEXT("CGAS_DA", "Btn_RemoveAssoc", "移除关联"))
									.OnClicked(this, &SGenericCharacterDASection::OnRemoveEntryClicked)
								]
							]
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						BodyWidget.ToSharedRef()
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBox).HeightOverride(300.0f)
					]
				]
			];
		}

		TSharedRef<SWidget> MakeScopeMenu()
		{
			FMenuBuilder MenuBuilder(true, nullptr);
			MenuBuilder.AddMenuEntry(
				NSLOCTEXT("CGAS_DA", "Scope_Always", "始终生效 (Always)"),
				FText::GetEmpty(),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateSP(this, &SGenericCharacterDASection::SetScope, ECGAS_AssociatedAssetScope::Always))
			);
			MenuBuilder.AddMenuEntry(
				NSLOCTEXT("CGAS_DA", "Scope_FullOnly", "仅完整 GAS / 战斗 (FullGASOnly)"),
				FText::GetEmpty(),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateSP(this, &SGenericCharacterDASection::SetScope, ECGAS_AssociatedAssetScope::FullGASOnly))
			);
			MenuBuilder.AddMenuEntry(
				NSLOCTEXT("CGAS_DA", "Scope_SimOnly", "仅轻量模拟 (SimNPCOnly)"),
				FText::GetEmpty(),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateSP(this, &SGenericCharacterDASection::SetScope, ECGAS_AssociatedAssetScope::SimNPCOnly))
			);
			return MenuBuilder.MakeWidget();
		}

	private:
		FCGAS_CharacterEditorSectionContext Context;
		TSubclassOf<UDataAsset> AssetClass;
		int32 EntryIndex = INDEX_NONE;
		TSharedPtr<IDetailsView> DetailsView;
		mutable TWeakObjectPtr<UDataAsset> CachedAsset;
		mutable FSoftObjectPath CachedAssetPath;
		mutable bool bAttemptedLoad = false;
		bool bPendingRebuild = false;
	};

	class FGenericCharacterDASectionProvider : public ICGAS_CharacterEditorSectionProvider
	{
	public:
		FGenericCharacterDASectionProvider(UCGAS_CharacterClassInfo* InClassInfo, TSubclassOf<UDataAsset> InAssetClass, int32 InEntryIndex)
			: ClassInfoPtr(InClassInfo), AssetClass(InAssetClass), EntryIndex(InEntryIndex)
		{}

		virtual FName GetSectionId() const override
		{
			if (!AssetClass) return FName(TEXT("DA.Invalid"));
			return FName(*FString::Printf(TEXT("DA.%s"), *AssetClass->GetName()));
		}

		virtual FText GetDisplayName() const override
		{
			if (!AssetClass) return NSLOCTEXT("CGAS_Section", "GenericDA_InvalidTitle", "DA: Invalid");
			return FText::Format(NSLOCTEXT("CGAS_Section", "GenericDA_Title", "DA: {0}"), FText::FromString(AssetClass->GetName()));
		}

		virtual FText GetDescription() const override
		{
			if (!AssetClass) return FText::GetEmpty();
			return FText::Format(NSLOCTEXT("CGAS_Section", "GenericDA_Desc", "关联数据资产: {0}"), FText::FromString(AssetClass->GetName()));
		}

		virtual FName GetIconBrushName() const override { return TEXT("Icons.Link"); }
		virtual ECGAS_WorkbenchNavGroup GetNavGroup() const override { return ECGAS_WorkbenchNavGroup::AssociatedAssets; }
		virtual int32 GetSortOrder() const override { return 500 + EntryIndex; }
		virtual TSubclassOf<UDataAsset> GetHandledAssetClass() const override { return AssetClass; }

		virtual ECGAS_SectionVisibility GetVisibilityMode() const override
		{
			if (!AssetClass) return ECGAS_SectionVisibility::Always;
			if (UCGAS_CharacterClassInfo* Info = ClassInfoPtr.Get())
			{
				for (const FCGAS_AssociatedDataAssetEntry& Entry : Info->AssociatedDataAssets)
				{
					if (Entry.AssetClass && Entry.AssetClass->IsChildOf(AssetClass))
					{
						if (Entry.Scope == ECGAS_AssociatedAssetScope::FullGASOnly) return ECGAS_SectionVisibility::FullGASOnly;
						if (Entry.Scope == ECGAS_AssociatedAssetScope::SimNPCOnly) return ECGAS_SectionVisibility::SimNPCOnly;
						return ECGAS_SectionVisibility::Always;
					}
				}
			}
			return ECGAS_SectionVisibility::Always;
		}

		virtual FCGAS_CharacterEditorSectionStatus GetStatus(const FCGAS_CharacterEditorSectionContext& Context) const override
		{
			FCGAS_CharacterEditorSectionStatus Status;
			UCGAS_CharacterClassInfo* Info = Context.ClassInfo.Get();
			if (!Info || !AssetClass)
			{
				Status.State = ECGAS_CharacterSectionState::Warning;
				Status.Summary = NSLOCTEXT("CGAS_Section", "InvalidAsset", "Invalid Character");
				return Status;
			}

			if (Info->AssociatedDataAssets.IsValidIndex(EntryIndex) &&
				Info->AssociatedDataAssets[EntryIndex].AssetClass &&
				Info->AssociatedDataAssets[EntryIndex].AssetClass->IsChildOf(AssetClass))
			{
				const FCGAS_AssociatedDataAssetEntry& Entry = Info->AssociatedDataAssets[EntryIndex];
				if (!Entry.AssociatedAsset.IsNull())
				{
					Status.State = ECGAS_CharacterSectionState::Ready;
					Status.Summary = FText::FromString(Entry.AssociatedAsset.GetAssetName());
					return Status;
				}
			}
			else
			{
				for (const FCGAS_AssociatedDataAssetEntry& Entry : Info->AssociatedDataAssets)
				{
					if (Entry.AssetClass && Entry.AssetClass->IsChildOf(AssetClass))
					{
						if (!Entry.AssociatedAsset.IsNull())
						{
							Status.State = ECGAS_CharacterSectionState::Ready;
							Status.Summary = FText::FromString(Entry.AssociatedAsset.GetAssetName());
							return Status;
						}
					}
				}
			}

			Status.State = ECGAS_CharacterSectionState::Incomplete;
			Status.Summary = NSLOCTEXT("CGAS_Section", "NotConfigured", "○ 未关联资产");
			return Status;
		}

		virtual TSharedRef<SWidget> BuildSectionWidget(const FCGAS_CharacterEditorSectionContext& Context) override
		{
			return CGAS_CharacterEditorUI::MakeAssociatedDataAssetSectionWidget(Context, AssetClass, EntryIndex);
		}

		virtual void ValidateSection(const UCGAS_CharacterClassInfo* InClassInfo, FDataValidationContext& ValidationContext) const override
		{
			// 关联子 DA 校验已由 UCGAS_CharacterClassInfo::IsDataValid 统一级联负责，此处默认留空，供外部插件子类重写跨资产联合校验逻辑
		}

	private:
		TWeakObjectPtr<UCGAS_CharacterClassInfo> ClassInfoPtr;
		TSubclassOf<UDataAsset> AssetClass;
		int32 EntryIndex = INDEX_NONE;
	};
}

namespace CGAS_CharacterEditorUI
{
	TSharedRef<SWidget> MakeAssociatedDataAssetSectionWidget(
		const FCGAS_CharacterEditorSectionContext& Context,
		TSubclassOf<UDataAsset> AssetClass,
		int32 EntryIndex)
	{
		return SNew(CGAS_CustomDA::SGenericCharacterDASection)
			.Context(Context)
			.AssetClass(AssetClass)
			.EntryIndex(EntryIndex);
	}
}

TArray<FName> SCGAS_CharacterWorkbench::GetVisibleSectionIdsForMode(
	ECGAS_CharacterRuntimeMode Mode,
	bool bSupportsPromotion,
	ECGAS_CharacterArchetypeMode ArchetypeMode)
{
	TArray<FName> Result;
	const TArray<CGAS_Workbench::FSection> Sections = CGAS_Workbench::GetSections(Mode, bSupportsPromotion, ArchetypeMode);
	for (const CGAS_Workbench::FSection& Sec : Sections)
	{
		Result.Add(Sec.Id);
	}
	return Result;
}

UCGAS_FullProfile* SCGAS_CharacterWorkbench::ResolveEditableFullProfile(UCGAS_CharacterClassInfo* Info)
{
	return CGAS_Workbench::ResolveEditableFullProfile(Info);
}

const UCGAS_FullProfile* SCGAS_CharacterWorkbench::ResolveFullProfileReadOnly(const UCGAS_CharacterClassInfo* Info)
{
	return CGAS_Workbench::ResolveFullProfileReadOnly(Info);
}

void SCGAS_CharacterWorkbench::Construct(const FArguments& Arguments)
{
	ClassInfo = Arguments._ClassInfo;
	EditorToolkit = Arguments._EditorToolkit;
	CachedAvatarTexture.Reset();
	CachedAvatarPath.Reset();
	CachedAvatarBrush.Reset();
	bAttemptedAvatarLoad = false;

	if (UCGAS_CharacterClassInfo* Info = ClassInfo.Get())
	{
		BaselineSnapshot.Reset(DuplicateObject<UCGAS_CharacterClassInfo>(Info, GetTransientPackage()));
	}

	RefreshAvatarCache();
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());

	ChildSlot
	[
		SNew(SVerticalBox)
		// 1. 顶部资产主角横幅 (Asset Hero Banner)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			BuildHeroBanner()
		]
		// 1.5 实时校验状态横幅 (Validation Banner)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			BuildValidationBanner()
		]
		// 2. 主体工作区（三栏：左侧导航栏 + 中央内容详情区 + 右侧常驻可折叠 3D Viewport）
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SSplitter)
			// 左侧导航栏
			+ SSplitter::Slot()
			.Value(0.20f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
				.Padding(FMargin(4.0f, 6.0f))
				[
					SNew(SScrollBox)
					+ SScrollBox::Slot()
					[
						SAssignNew(NavigationBox, SVerticalBox)
					]
				]
			]
			// 中央内容详情区
			+ SSplitter::Slot()
			.Value(0.48f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
				.Padding(FMargin(10.0f, 10.0f))
				[
					SAssignNew(ContentBox, SBox)
				]
			]
			// 右侧常驻 3D 视口预览区 (支持一键折叠/展开)
			+ SSplitter::Slot()
			.Value_Lambda([WeakSelf]()
			{
				const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
				return (Pinned.IsValid() && Pinned->bViewportExpanded) ? 0.32f : 0.0f;
			})
			[
				SAssignNew(ViewportContainerBox, SBox)
				.Visibility_Lambda([WeakSelf]()
				{
					const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
					return (Pinned.IsValid() && Pinned->bViewportExpanded) ? EVisibility::Visible : EVisibility::Collapsed;
				})
				[
					SAssignNew(CharacterViewport, SCGAS_CharacterViewport)
					.ClassInfo(ClassInfo)
				]
			]
		]
	];

	PostUndoRedoHandle = FEditorDelegates::PostUndoRedo.AddSP(
		this, &SCGAS_CharacterWorkbench::HandlePostUndoRedo);

	FCGAS_EditorLoc::InitializeIfNeeded();
	LanguageChangedHandle = FCGAS_EditorLoc::OnLanguageChanged.AddSP(
		this, &SCGAS_CharacterWorkbench::HandleLanguageChanged);

	if (ICoreGASEditorModule::IsAvailable())
	{
		SectionsChangedHandle = ICoreGASEditorModule::Get().OnCharacterEditorSectionsChanged().AddSP(
			this, &SCGAS_CharacterWorkbench::RebuildNavigation);
	}

	RebuildNavigation();
	RefreshValidation();
}

SCGAS_CharacterWorkbench::~SCGAS_CharacterWorkbench()
{
	if (PostUndoRedoHandle.IsValid())
	{
		FEditorDelegates::PostUndoRedo.Remove(PostUndoRedoHandle);
	}
	if (LanguageChangedHandle.IsValid())
	{
		FCGAS_EditorLoc::OnLanguageChanged.Remove(LanguageChangedHandle);
	}
	if (SectionsChangedHandle.IsValid() && ICoreGASEditorModule::IsAvailable())
	{
		ICoreGASEditorModule::Get().OnCharacterEditorSectionsChanged().Remove(SectionsChangedHandle);
	}
}

void SCGAS_CharacterWorkbench::RefreshAvatarCache() const
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info || Info->AvatarIcon.IsNull())
	{
		CachedAvatarTexture.Reset();
		CachedAvatarPath.Reset();
		CachedAvatarBrush.Reset();
		bAttemptedAvatarLoad = false;
		return;
	}

	const FSoftObjectPath CurrentPath = Info->AvatarIcon.ToSoftObjectPath();
	if (CurrentPath != CachedAvatarPath)
	{
		CachedAvatarPath = CurrentPath;
		CachedAvatarTexture.Reset();
		CachedAvatarBrush.Reset();
		bAttemptedAvatarLoad = false;
	}

	if (UTexture2D* Loaded = Info->AvatarIcon.Get())
	{
		CachedAvatarTexture = Loaded;
	}
	else if (!bAttemptedAvatarLoad)
	{
		bAttemptedAvatarLoad = true;
		CachedAvatarTexture = Info->AvatarIcon.LoadSynchronous();
	}

	if (CachedAvatarTexture.IsValid())
	{
		if (!CachedAvatarBrush.IsValid() || CachedAvatarBrush->GetResourceObject() != CachedAvatarTexture.Get())
		{
			CachedAvatarBrush = MakeShared<FSlateImageBrush>(CachedAvatarTexture.Get(), FVector2D(36.0f, 36.0f));
		}
	}
	else
	{
		CachedAvatarBrush.Reset();
	}
}

void SCGAS_CharacterWorkbench::ForceRefreshActiveDetailsViews()
{
	for (int32 Idx = ActiveDetailsViews.Num() - 1; Idx >= 0; --Idx)
	{
		if (TSharedPtr<IDetailsView> DetailsView = ActiveDetailsViews[Idx].Pin())
		{
			DetailsView->ForceRefresh();
		}
		else
		{
			ActiveDetailsViews.RemoveAtSwap(Idx);
		}
	}
}

void SCGAS_CharacterWorkbench::SyncSharedStatRegistryDetailsTarget()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return;

	USGAS_StatRegistry* ResolvedReg = Info->ResolveSimStatRegistry();
	USGAS_StatRegistry* OldReg = BoundSharedStatRegistry.Get();
	if (ResolvedReg == OldReg) return;

	// Release previous unmodified global/shared registry reference when target changes
	if (OldReg)
	{
		const UPackage* OldPkg = OldReg->GetOutermost();
		if (!OldPkg || !OldPkg->IsDirty()) UntrackEditingObject(OldReg);
	}

	BoundSharedStatRegistry = ResolvedReg;
	if (TSharedPtr<IDetailsView> SharedDetails = SharedStatRegistryDetailsView.Pin())
	{
		SharedDetails->SetObject(ResolvedReg, true);
	}
}

void SCGAS_CharacterWorkbench::HandlePostUndoRedo()
{
	bPreviewInitialized = false;
	RefreshAvatarCache();
	if (CharacterViewport.IsValid()) CharacterViewport->RefreshPreview();

	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info)
	{
		RebuildNavigation();
		RefreshValidation();
		return;
	}

	const ECGAS_CharacterRuntimeMode CurrentMode = Info->GetRuntimeMode();
	const ECGAS_CharacterArchetypeMode CurrentArch = Info->ArchetypeMode;
	UObject* CurrentProfileObj = Info->Profile.Get();
	const bool bStructuralChange = (CurrentMode != LastBuiltRuntimeMode)
		|| (CurrentArch != LastBuiltArchetypeMode)
		|| (CurrentProfileObj != LastBuiltProfileObject.Get())
		|| (SelectedSectionId == SectionId_SimPreview);

	if (bStructuralChange)
	{
		RebuildNavigation();
	}
	else
	{
		SyncSharedStatRegistryDetailsTarget();
		ForceRefreshActiveDetailsViews();
		RefreshNavigationItems(false);
	}

	RefreshValidation();
}

void SCGAS_CharacterWorkbench::HandleProfilePropertyChanged(const FPropertyChangedEvent& Event)
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return;

	// Only invalidate/reload AvatarIcon cache when AvatarIcon path actually changed
	const FSoftObjectPath CurrentAvatarPath = Info->AvatarIcon.IsNull() ? FSoftObjectPath() : Info->AvatarIcon.ToSoftObjectPath();
	if (CurrentAvatarPath != CachedAvatarPath)
	{
		RefreshAvatarCache();
	}

	// Editing profile/stat/tag/rule properties invalidates offline SimPreview cache
	bPreviewInitialized = false;

	// Only create PromotionFullProfile inside a transaction when user explicitly toggles bSupportsPromotionToFullGAS
	const FName ChangedPropName = Event.Property ? Event.Property->GetFName() : NAME_None;
	const FName MemberPropName = Event.MemberProperty ? Event.MemberProperty->GetFName() : NAME_None;
	if (ChangedPropName == GET_MEMBER_NAME_CHECKED(UCGAS_SimProfile, bSupportsPromotionToFullGAS)
		|| MemberPropName == GET_MEMBER_NAME_CHECKED(UCGAS_SimProfile, bSupportsPromotionToFullGAS))
	{
		if (UCGAS_SimProfile* Sim = Info->GetSimProfile())
		{
			if (Sim->bSupportsPromotionToFullGAS && !Sim->PromotionFullProfile)
			{
				const FScopedTransaction Transaction(LOCTEXT("InitPromotionProfileTx", "Initialize Promotion FullGAS Profile"));
				CGAS_Workbench::ResolveEditableFullProfile(Info);
			}
		}
	}

	// Dynamically rebind lower Shared StatRegistry DetailsView when StatRegistryOverride changes
	if (ChangedPropName == GET_MEMBER_NAME_CHECKED(UCGAS_SimProfile, StatRegistryOverride)
		|| MemberPropName == GET_MEMBER_NAME_CHECKED(UCGAS_SimProfile, StatRegistryOverride)
		|| SelectedSectionId == TEXT("SimStats"))
	{
		SyncSharedStatRegistryDetailsTarget();
	}

	if (CharacterViewport.IsValid()) CharacterViewport->RefreshPreview();

	// Never synchronously rebuild ContentBox inside an active IDetailsView::OnFinishedChangingProperties callback;
	// RefreshNavigationItems(false) updates left-nav visibility/badges and falls back safely if SelectedSectionId became invalid.
	RefreshNavigationItems(false);
	RefreshValidation();
}

void SCGAS_CharacterWorkbench::HandleSharedStatRegistryPropertyChanged(const FPropertyChangedEvent& Event)
{
	(void)Event;
	if (USGAS_StatRegistry* Registry = BoundSharedStatRegistry.Get())
	{
		// Track shared StatRegistry only once actually edited so Ctrl+S includes dirty edits without pinning untouched registries
		TrackEditingObject(Registry);
	}
	bPreviewInitialized = false;
	if (CharacterViewport.IsValid()) CharacterViewport->RefreshPreview();
	RefreshNavigationItems(false);
	RefreshValidation();
}

void SCGAS_CharacterWorkbench::HandleLanguageChanged()
{
	RebuildNavigation();
	RefreshValidation();
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildHeroBanner()
{
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(12.0f, 8.0f))
		[
			SNew(SHorizontalBox)
			// 1. 36x36 头像卡片 (绘制期仅读取缓存，绝不触发 LoadSynchronous)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(0.0f, 0.0f, 12.0f, 0.0f))
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
				.Padding(2.0f)
				[
					SNew(SBox)
					.WidthOverride(36.0f)
					.HeightOverride(36.0f)
					[
						SNew(SImage)
						.Image_Lambda([WeakSelf]() -> const FSlateBrush*
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							if (Pinned.IsValid() && Pinned->CachedAvatarTexture.IsValid() && Pinned->CachedAvatarBrush.IsValid())
							{
								return Pinned->CachedAvatarBrush.Get();
							}
							return FAppStyle::GetBrush(TEXT("Icons.User"));
						})
						.ColorAndOpacity_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							return (Pinned.IsValid() && Pinned->CachedAvatarTexture.IsValid() && Pinned->CachedAvatarBrush.IsValid())
								? FLinearColor::White
								: FLinearColor(0.35f, 0.75f, 1.0f, 1.0f);
						})
					]
				]
			]
			// 2. 核心信息区域
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				// 第一行：[CHARACTER] 徽章 + 角色主资产名称/显示名称 + (可选头衔)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
						.Padding(FMargin(5.0f, 1.5f))
						[
							SNew(STextBlock)
							.Text_Lambda([]() { return CGAS_ED_LOC("Hero_CharBadge", "CHARACTER"); })
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
							.ColorAndOpacity(FLinearColor(0.35f, 0.75f, 1.0f, 1.0f))
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
							if (!Info) return CGAS_ED_LOC("Hero_Unassigned", "Character Workbench");
							if (!Info->CharacterDisplayName.IsEmpty()) return Info->CharacterDisplayName;
							return FText::FromString(Info->GetName());
						})
						.Font(FAppStyle::GetFontStyle(TEXT("HeadingSmall")))
						.ColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 1.0f))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
					[
						SNew(STextBlock)
						.Visibility_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
							return (Info && !Info->CharacterTitle.IsEmpty()) ? EVisibility::Visible : EVisibility::Collapsed;
						})
						.Text_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
							return (Info && !Info->CharacterTitle.IsEmpty()) ? FText::Format(FText::FromString(TEXT("[{0}]")), Info->CharacterTitle) : FText::GetEmpty();
						})
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
						.ColorAndOpacity(FLinearColor(0.7f, 0.85f, 1.0f, 0.8f))
					]
				]
				// 第二行：构建模式胶囊 + 运行模式胶囊 + CharacterTag 药丸 + FactionTag 药丸 + 资产包路径
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
				[
					SNew(SHorizontalBox)
					// 构建模式胶囊 (ConcreteCharacter vs RandomTemplate)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
						.BorderBackgroundColor_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
							if (!Info) return FLinearColor::Transparent;
							return Info->IsRandomTemplate()
								? FLinearColor(0.50f, 0.22f, 0.06f, 0.90f)
								: FLinearColor(0.18f, 0.25f, 0.35f, 0.85f);
						})
						.Padding(FMargin(6.0f, 2.0f))
						[
							SNew(STextBlock)
							.Text_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
								UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
								if (!Info) return FText::GetEmpty();
								return Info->IsRandomTemplate()
									? CGAS_ED_LOC("Hero_ArchRandom", "🎲 Random Template")
									: CGAS_ED_LOC("Hero_ArchConcrete", "Concrete Character");
							})
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
							.ColorAndOpacity_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
								UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
								if (!Info) return FLinearColor::White;
								return Info->IsRandomTemplate()
									? FLinearColor(1.0f, 0.82f, 0.45f, 1.0f)
									: FLinearColor(0.85f, 0.92f, 1.0f, 1.0f);
							})
						]
					]
					// 运行模式胶囊
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
						.BorderBackgroundColor_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
							if (!Info) return FLinearColor::Transparent;
							return Info->GetRuntimeMode() == ECGAS_CharacterRuntimeMode::FullGAS
								? FLinearColor(0.1f, 0.35f, 0.65f, 0.85f)
								: FLinearColor(0.08f, 0.38f, 0.28f, 0.85f);
						})
						.Padding(FMargin(6.0f, 2.0f))
						[
							SNew(STextBlock)
							.Text_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
								UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
								if (!Info) return FText::GetEmpty();
								return Info->GetRuntimeMode() == ECGAS_CharacterRuntimeMode::FullGAS
									? CGAS_ED_LOC("Hero_ModeFullGAS", "FullGAS")
									: CGAS_ED_LOC("Hero_ModeSimulatedNPC", "SimulatedNPC");
							})
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
							.ColorAndOpacity_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
								UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
								if (!Info) return FLinearColor::White;
								return Info->GetRuntimeMode() == ECGAS_CharacterRuntimeMode::FullGAS
									? FLinearColor(0.85f, 0.95f, 1.0f, 1.0f)
									: FLinearColor(0.45f, 0.95f, 0.75f, 1.0f);
							})
						]
					]
					// CharacterTag 胶囊
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
						.BorderBackgroundColor_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
							if (!Info || !Info->CharacterTag.IsValid()) return FLinearColor(0.55f, 0.25f, 0.05f, 0.85f);
							return FLinearColor(0.25f, 0.15f, 0.45f, 0.85f);
						})
						.Padding(FMargin(6.0f, 2.0f))
						[
							SNew(STextBlock)
							.Text_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
								UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
								if (!Info || !Info->CharacterTag.IsValid()) return CGAS_ED_LOC("Hero_TagUnset", "⚠ Unassigned CharacterTag");
								return FText::FromName(Info->CharacterTag.GetTagName());
							})
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
							.ColorAndOpacity_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
								UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
								return (!Info || !Info->CharacterTag.IsValid())
									? FLinearColor(1.0f, 0.85f, 0.35f, 1.0f)
									: FLinearColor(0.85f, 0.75f, 1.0f, 1.0f);
							})
						]
					]
					// FactionTag 胶囊
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
					[
						SNew(SBorder)
						.Visibility_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
							return (Info && Info->FactionTag.IsValid()) ? EVisibility::Visible : EVisibility::Collapsed;
						})
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
						.BorderBackgroundColor(FLinearColor(0.15f, 0.30f, 0.45f, 0.85f))
						.Padding(FMargin(6.0f, 2.0f))
						[
							SNew(STextBlock)
							.Text_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
								UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
								return (Info && Info->FactionTag.IsValid())
									? FText::Format(FText::FromString(TEXT("阵营: {0}")), FText::FromName(Info->FactionTag.GetTagName()))
									: FText::GetEmpty();
							})
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
							.ColorAndOpacity(FLinearColor(0.65f, 0.85f, 1.0f, 1.0f))
						]
					]
					// 资产包路径
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
							return Info
								? FText::FromString(FPackageName::GetLongPackagePath(Info->GetOutermost()->GetName()))
								: FText::GetEmpty();
						})
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNullWidget::NullWidget
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
				.ToolTipText_Lambda([]() { return CGAS_ED_TIP("Hero_Viewport_Tip", "Toggle right-hand persistent 3D Pawn Viewport pane"); })
				.OnClicked(this, &SCGAS_CharacterWorkbench::HandleToggleViewportExpanded)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
					[
						SNew(SImage)
						.Image(CGAS_Workbench::GetSafeBrush(TEXT("Icons.Visibility")))
						.ColorAndOpacity_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							return (Pinned.IsValid() && Pinned->bViewportExpanded)
								? FLinearColor(0.35f, 0.90f, 0.65f, 1.0f)
								: FLinearColor(0.6f, 0.6f, 0.6f, 1.0f);
						})
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							return (Pinned.IsValid() && Pinned->bViewportExpanded)
								? CGAS_ED_LOC("Hero_Btn_ViewportOn", "3D Viewport (Expanded)")
								: CGAS_ED_LOC("Hero_Btn_ViewportOff", "3D Viewport (Collapsed)");
						})
					]
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
				.ToolTipText_Lambda([]() { return CGAS_ED_TIP("Hero_Diff_Tip", "Open visual diff viewer to compare changes against baseline snapshot"); })
				.OnClicked(this, &SCGAS_CharacterWorkbench::HandleOpenDiffViewer)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
					[
						SNew(SImage)
						.Image(CGAS_Workbench::GetSafeBrush(TEXT("Icons.Diff")))
						.ColorAndOpacity(FLinearColor(0.4f, 0.8f, 1.0f, 1.0f))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([]() { return CGAS_ED_LOC("Hero_Btn_Diff", "Diff"); })
					]
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				BuildLanguageSwitcherWidget()
			]
		];
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildLanguageSwitcherWidget()
{
	return SNew(SBox)
		.Padding(FMargin(4.0f, 0.0f))
		.VAlign(VAlign_Center)
		[
			SNew(SComboButton)
			.ComboButtonStyle(FAppStyle::Get(), "SimpleComboButton")
			.OnGetMenuContent(this, &SCGAS_CharacterWorkbench::MakeLanguageMenuWidget)
			.ButtonContent()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.Globe"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text_Lambda([]()
					{
						const ECGAS_EditorLanguage Lang = FCGAS_EditorLoc::GetCurrentLanguage();
						if (Lang == ECGAS_EditorLanguage::English) return FText::FromString(TEXT("EN"));
						if (Lang == ECGAS_EditorLanguage::Chinese) return FText::FromString(TEXT("中文"));
						return FText::FromString(TEXT("Auto"));
					})
					.ToolTipText_Lambda([]()
					{
						return CGAS_ED_TIP("Toolbar_Language", "Select workbench display language");
					})
				]
			]
		];
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::MakeLanguageMenuWidget()
{
	FMenuBuilder MenuBuilder(true, nullptr);

	MenuBuilder.AddMenuEntry(
		CGAS_ED_LOC("Toolbar_LangFollow", "Follow Unreal Editor"),
		CGAS_ED_TIP("Toolbar_LangFollow", "Follow current Unreal Editor culture setting"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([]() { FCGAS_EditorLoc::SetLanguage(ECGAS_EditorLanguage::FollowEditor); }),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([]() { return FCGAS_EditorLoc::GetCurrentLanguage() == ECGAS_EditorLanguage::FollowEditor; })
		),
		NAME_None,
		EUserInterfaceActionType::RadioButton
	);

	MenuBuilder.AddMenuEntry(
		CGAS_ED_LOC("Toolbar_LangEn", "English (英文)"),
		CGAS_ED_TIP("Toolbar_LangEn", "Force English display"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([]() { FCGAS_EditorLoc::SetLanguage(ECGAS_EditorLanguage::English); }),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([]() { return FCGAS_EditorLoc::GetCurrentLanguage() == ECGAS_EditorLanguage::English; })
		),
		NAME_None,
		EUserInterfaceActionType::RadioButton
	);

	MenuBuilder.AddMenuEntry(
		CGAS_ED_LOC("Toolbar_LangZh", "简体中文 (Chinese)"),
		CGAS_ED_TIP("Toolbar_LangZh", "Force Simplified Chinese display"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([]() { FCGAS_EditorLoc::SetLanguage(ECGAS_EditorLanguage::Chinese); }),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([]() { return FCGAS_EditorLoc::GetCurrentLanguage() == ECGAS_EditorLanguage::Chinese; })
		),
		NAME_None,
		EUserInterfaceActionType::RadioButton
	);

	return MenuBuilder.MakeWidget();
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildGroupHeader(const FText& GroupTitle, const FName& IconName)
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("Brushes.None")))
		.Padding(FMargin(6.0f, 10.0f, 6.0f, 4.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(0.0f, 0.0f, 5.0f, 0.0f))
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush(IconName))
				.DesiredSizeOverride(FVector2D(12.0f, 12.0f))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(GroupTitle)
				.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
		];
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildSectionNavItem(
	FName SectionId,
	const FText& Label,
	const FText& Description,
	const FCGAS_WorkbenchSectionStatus& Status)
{
	const bool bIsSelected = (SectionId == SelectedSectionId);

	FLinearColor StatusDotColor = FLinearColor(0.6f, 0.6f, 0.6f, 0.7f);
	FText StatusDotChar = FText::FromString(TEXT("○"));
	if (Status.State == ECGAS_WorkbenchSectionState::Ready)
	{
		StatusDotColor = FLinearColor(0.25f, 0.85f, 0.45f, 1.0f);
		StatusDotChar = FText::FromString(TEXT("●"));
	}
	else if (Status.State == ECGAS_WorkbenchSectionState::Warning)
	{
		StatusDotColor = FLinearColor(0.95f, 0.65f, 0.2f, 1.0f);
		StatusDotChar = FText::FromString(TEXT("⚠"));
	}
	else if (Status.State == ECGAS_WorkbenchSectionState::NotApplicable)
	{
		StatusDotColor = FLinearColor(0.45f, 0.45f, 0.45f, 0.5f);
		StatusDotChar = FText::FromString(TEXT("—"));
	}

	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(bIsSelected ? TEXT("Brushes.Highlight") : TEXT("Brushes.None")))
		.BorderBackgroundColor(bIsSelected ? FLinearColor(0.08f, 0.22f, 0.42f, 0.95f) : FLinearColor::Transparent)
		.Padding(0.0f)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), TEXT("NoBorder"))
			.ContentPadding(FMargin(0.0f, 2.0f))
			.OnClicked_Lambda([WeakSelf, SectionId]()
			{
				if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin())
				{
					Pinned->SelectedSectionId = SectionId;
					Pinned->RequestDeferredRebuildNavigation();
				}
				return FReply::Handled();
			})
			[
				SNew(SHorizontalBox)
				// 左侧 3.5px 亮蓝色活动指示条 (Accent Indicator Bar)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(3.5f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("WhiteBrush")))
						.BorderBackgroundColor(bIsSelected ? FLinearColor(0.2f, 0.65f, 1.0f, 1.0f) : FLinearColor::Transparent)
					]
				]
				// 导航卡片主体
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.Padding(FMargin(8.0f, 6.0f, 8.0f, 6.0f))
				[
					SNew(SVerticalBox)
					// 第一行：标题 + 状态小指示符
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(Label)
							.Font(bIsSelected ? FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")) : FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
							.ColorAndOpacity(bIsSelected ? FLinearColor(1.0f, 1.0f, 1.0f, 1.0f) : FLinearColor(0.85f, 0.85f, 0.85f, 1.0f))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
						[
							SNew(STextBlock)
							.Text(StatusDotChar)
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
							.ColorAndOpacity(StatusDotColor)
						]
					]
					// 第二行：状态文字摘要
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
					[
						SNew(STextBlock)
						.Text(Status.Summary)
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
						.ColorAndOpacity(bIsSelected ? FLinearColor(0.75f, 0.88f, 1.0f, 0.9f) : FSlateColor::UseSubduedForeground())
						.AutoWrapText(true)
					]
				]
			]
		];
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildSectionHeaderBanner(
	FName SectionId,
	const FText& Title,
	const FText& Description)
{
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(14.0f, 10.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(Title)
					.Font(FAppStyle::GetFontStyle(TEXT("HeadingSmall")))
					.ColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 1.0f))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 3.0f, 0.0f, 0.0f))
				[
					SNew(STextBlock)
					.Text(Description)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.AutoWrapText(true)
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(12.0f, 0.0f, 0.0f, 0.0f))
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
				.BorderBackgroundColor_Lambda([WeakSelf, SectionId]() -> FSlateColor
				{
					const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
					if (!Pinned.IsValid()) return FLinearColor(0.2f, 0.2f, 0.2f, 0.8f);
					const FCGAS_WorkbenchSectionStatus LiveStatus = Pinned->GetSectionStatus(SectionId);
					if (LiveStatus.State == ECGAS_WorkbenchSectionState::Ready) return FLinearColor(0.08f, 0.32f, 0.16f, 0.85f);
					if (LiveStatus.State == ECGAS_WorkbenchSectionState::Warning) return FLinearColor(0.45f, 0.25f, 0.05f, 0.85f);
					if (LiveStatus.State == ECGAS_WorkbenchSectionState::NotApplicable) return FLinearColor(0.15f, 0.15f, 0.15f, 0.7f);
					return FLinearColor(0.2f, 0.2f, 0.2f, 0.8f);
				})
				.Padding(FMargin(8.0f, 4.0f))
				[
					SNew(STextBlock)
					.Text_Lambda([WeakSelf, SectionId]()
					{
						const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
						return Pinned.IsValid() ? Pinned->GetSectionStatus(SectionId).Summary : FText::GetEmpty();
					})
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity_Lambda([WeakSelf, SectionId]() -> FSlateColor
					{
						const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
						if (!Pinned.IsValid()) return FLinearColor(0.75f, 0.75f, 0.75f);
						const FCGAS_WorkbenchSectionStatus LiveStatus = Pinned->GetSectionStatus(SectionId);
						if (LiveStatus.State == ECGAS_WorkbenchSectionState::Ready) return FLinearColor(0.35f, 0.95f, 0.55f);
						if (LiveStatus.State == ECGAS_WorkbenchSectionState::Warning) return FLinearColor(1.0f, 0.75f, 0.3f);
						if (LiveStatus.State == ECGAS_WorkbenchSectionState::NotApplicable) return FLinearColor(0.55f, 0.55f, 0.55f);
						return FLinearColor(0.75f, 0.75f, 0.75f);
					})
				]
			]
		];
}

FCGAS_WorkbenchSectionStatus SCGAS_CharacterWorkbench::GetSectionStatus(FName SectionId) const
{
	FCGAS_WorkbenchSectionStatus Status;
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info)
	{
		Status.State = ECGAS_WorkbenchSectionState::Warning;
		Status.Summary = CGAS_ED_LOC("Status_Invalid", "Invalid Asset");
		return Status;
	}

	const ECGAS_CharacterRuntimeMode Mode = Info->GetRuntimeMode();

	if (SectionId == TEXT("Overview"))
	{
		Status.State = ECGAS_WorkbenchSectionState::Ready;
		Status.Summary = (Mode == ECGAS_CharacterRuntimeMode::SimulatedNPC)
			? CGAS_ED_LOC("Hero_ModeSimulatedNPC", "SimulatedNPC")
			: CGAS_ED_LOC("Hero_ModeFullGAS", "FullGAS");
	}
	else if (SectionId == TEXT("PersonaBio"))
	{
		Status.State = ECGAS_WorkbenchSectionState::Ready;
		if (Info->IsRandomTemplate())
		{
			const int32 NamePoolCount = Info->RandomGeneration.RandomSurnamePool.Num()
				+ Info->RandomGeneration.RandomMaleGivenNamePool.Num()
				+ Info->RandomGeneration.RandomFemaleGivenNamePool.Num()
				+ Info->RandomGeneration.RandomFullNamePool.Num();
			Status.Summary = FText::Format(
				INVTEXT("随机池 ({0}) | {1}~{2}cm"),
				FText::AsNumber(NamePoolCount),
				FText::AsNumber(FMath::RoundToInt(Info->RandomGeneration.HeightCmRange.X)),
				FText::AsNumber(FMath::RoundToInt(Info->RandomGeneration.HeightCmRange.Y)));
		}
		else
		{
			const FText ConcreteName = Info->PersonaConfig.ResolveConcreteFullName(Info->CharacterDisplayName);
			const FString NamePart = !ConcreteName.IsEmptyOrWhitespace() ? ConcreteName.ToString() : TEXT("未命名");
			Status.Summary = FText::FromString(FString::Printf(
				TEXT("%s | %d岁 | %.0fcm"),
				*NamePart,
				Info->PersonaConfig.Age,
				Info->PersonaConfig.HeightCm));
		}
	}
	else if (SectionId == TEXT("PawnConfig"))
	{
		const bool bHasMesh = !Info->PawnConfig.SkeletalMesh.IsNull() || (Info->IsRandomTemplate() && Info->RandomGeneration.WeightedMeshPool.Num() > 0);
		Status.State = ECGAS_WorkbenchSectionState::Ready;
		if (!Info->PawnConfig.SkeletalMesh.IsNull())
		{
			Status.Summary = FText::FromString(Info->PawnConfig.SkeletalMesh.GetAssetName());
		}
		else if (bHasMesh)
		{
			Status.Summary = FText::Format(INVTEXT("随机池 ({0})"), FText::AsNumber(Info->RandomGeneration.WeightedMeshPool.Num()));
		}
		else
		{
			Status.Summary = FText::Format(INVTEXT("R={0} | V={1}"),
				FText::AsNumber(FMath::RoundToInt(Info->PawnConfig.CollisionRadius)),
				FText::AsNumber(FMath::RoundToInt(Info->PawnConfig.MaxMoveSpeed)));
		}
	}
	else if (SectionId == TEXT("RandomTemplate"))
	{
		const int32 MeshPoolNum = Info->RandomGeneration.WeightedMeshPool.Num();
		Status.State = ECGAS_WorkbenchSectionState::Ready;
		Status.Summary = FText::Format(
			INVTEXT("Mesh池:{0} | x{1}~{2}"),
			FText::AsNumber(MeshPoolNum),
			FText::FromString(FString::Printf(TEXT("%.2f"), Info->RandomGeneration.ScaleRange.X)),
			FText::FromString(FString::Printf(TEXT("%.2f"), Info->RandomGeneration.ScaleRange.Y)));
	}
	else if (SectionId == TEXT("GASAttributes"))
	{
		const UCGAS_FullProfile* FullProfile = CGAS_Workbench::ResolveFullProfileReadOnly(Info);
		const bool bHasSets = FullProfile && !FullProfile->AttributeSets.IsEmpty();
		const bool bHasBaseGE = FullProfile && !FullProfile->DefaultAttributes.IsNull();
		const int32 OverrideCount = FullProfile ? FullProfile->InitialAttributeOverrides.Num() : 0;
		if (bHasSets || bHasBaseGE || OverrideCount > 0)
		{
			Status.State = ECGAS_WorkbenchSectionState::Ready;
			Status.Summary = FText::Format(
				INVTEXT("✓ {0}"),
				FText::AsNumber(OverrideCount));
		}
		else
		{
			Status.State = ECGAS_WorkbenchSectionState::Incomplete;
			Status.Summary = CGAS_ED_LOC("Status_Incomplete", "Incomplete");
		}
	}
	else if (SectionId == TEXT("Abilities"))
	{
		const UCGAS_FullProfile* FullProfile = CGAS_Workbench::ResolveFullProfileReadOnly(Info);
		const int32 AbilityCount = FullProfile ? FullProfile->DefaultAbilities.Num() : 0;
		if (AbilityCount > 0)
		{
			Status.State = ECGAS_WorkbenchSectionState::Ready;
			Status.Summary = FText::Format(
				INVTEXT("✓ {0}"),
				FText::AsNumber(AbilityCount));
		}
		else
		{
			Status.State = ECGAS_WorkbenchSectionState::Incomplete;
			Status.Summary = CGAS_ED_LOC("Status_Incomplete", "Incomplete");
		}
	}
	else if (SectionId == TEXT("SimStats"))
	{
		USGAS_StatRegistry* Registry = Info->ResolveSimStatRegistry();
		const UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
		if (!Registry)
		{
			Status.State = ECGAS_WorkbenchSectionState::Warning;
			Status.Summary = CGAS_ED_LOC("Status_Incomplete", "Incomplete");
		}
		else
		{
			Status.State = ECGAS_WorkbenchSectionState::Ready;
			Status.Summary = FText::Format(
				INVTEXT("✓ {0}"),
				FText::AsNumber(SimProfile ? SimProfile->InitialStatOverrides.Num() : 0));
		}
	}
	else if (SectionId == TEXT("SimTags"))
	{
		const UCGAS_DeveloperSettings* Settings = GetDefault<UCGAS_DeveloperSettings>();
		const USGAS_TagRegistry* Registry = Settings ? Settings->LoadDefaultSimTagRegistry() : nullptr;
		const UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
		if (!Registry)
		{
			Status.State = ECGAS_WorkbenchSectionState::Warning;
			Status.Summary = CGAS_ED_LOC("Status_Incomplete", "Incomplete");
		}
		else
		{
			Status.State = ECGAS_WorkbenchSectionState::Ready;
			Status.Summary = FText::Format(
				INVTEXT("✓ {0}"),
				FText::AsNumber(SimProfile ? SimProfile->InitialTags.Num() : 0));
		}
	}
	else if (SectionId == TEXT("Advanced"))
	{
		Status.State = ECGAS_WorkbenchSectionState::Ready;
		Status.Summary = CGAS_ED_LOC("Status_Ready", "Ready");
	}
	else if (SectionId == TEXT("SimPreview"))
	{
		Status.State = ECGAS_WorkbenchSectionState::Ready;
		Status.Summary = FText::Format(
			INVTEXT("+{0}s"),
			FText::AsNumber(FMath::RoundToInt(PreviewAccumulatedTime)));
	}
	else
	{
		for (const TSharedRef<ICGAS_CharacterEditorSectionProvider>& Provider : ActiveProviders)
		{
			if (Provider->GetSectionId() == SectionId)
			{
				const FCGAS_CharacterEditorSectionStatus ProvStatus = Provider->GetStatus(const_cast<SCGAS_CharacterWorkbench*>(this)->MakeSectionContext());
				Status.State = static_cast<ECGAS_WorkbenchSectionState>(ProvStatus.State);
				Status.Summary = ProvStatus.Summary;
				return Status;
			}
		}
	}

	return Status;
}

FCGAS_CharacterEditorSectionContext SCGAS_CharacterWorkbench::MakeSectionContext()
{
	FCGAS_CharacterEditorSectionContext Context;
	Context.ClassInfo = ClassInfo;
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());
	Context.TrackEditingObject = [WeakSelf](UObject* Object)
	{
		if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin()) Pinned->TrackEditingObject(Object);
	};
	Context.UntrackEditingObject = [WeakSelf](UObject* Object)
	{
		if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin())
		{
			if (Pinned->EditorToolkit.IsValid()) Pinned->EditorToolkit.Pin()->UntrackEditingObject(Object);
		}
	};
	Context.RequestRefresh = [WeakSelf]()
	{
		if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin())
		{
			if (Pinned->bIsBuildingSection) return;
			Pinned->RefreshNavigationItems(false);
			Pinned->RefreshValidation();
		}
	};
	Context.RequestValidation = [WeakSelf]()
	{
		if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin())
		{
			if (Pinned->bIsBuildingSection) return;
			Pinned->RefreshValidation();
		}
	};
	return Context;
}

bool SCGAS_CharacterWorkbench::IsAssetClassHandledByDedicatedProvider(TSubclassOf<UDataAsset> InAssetClass) const
{
	if (!InAssetClass) return false;
	if (!ICoreGASEditorModule::IsAvailable()) return false;

	TArray<TSubclassOf<UDataAsset>> HandledClasses;
	for (const TSharedRef<ICGAS_CharacterEditorSectionProvider>& Provider : ICoreGASEditorModule::Get().GetCharacterEditorSections())
	{
		HandledClasses.Reset();
		Provider->GetHandledAssetClasses(HandledClasses);
		for (const TSubclassOf<UDataAsset>& HandledClass : HandledClasses)
		{
			if (HandledClass && InAssetClass->IsChildOf(HandledClass)) return true;
		}
	}
	return false;
}

FReply SCGAS_CharacterWorkbench::HandleAddAssociatedDataAssetClicked()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info || IsRunningCommandlet() || !FSlateApplication::IsInitialized()) return FReply::Handled();

	FClassViewerInitializationOptions Options;
	Options.Mode = EClassViewerMode::ClassPicker;
	Options.DisplayMode = EClassViewerDisplayMode::ListView;
	Options.bIsBlueprintBaseOnly = false;

	class FDataAssetClassFilter : public IClassViewerFilter
	{
	public:
		virtual bool IsClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const UClass* InClass, TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
		{
			if (!InClass || InClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)) return false;
			if (InClass->IsChildOf(UCGAS_CharacterClassInfo::StaticClass())) return false;
			return InClass->IsChildOf(UDataAsset::StaticClass());
		}

		virtual bool IsUnloadedClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const TSharedRef<const IUnloadedBlueprintData> InUnloadedClassData, TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
		{
			return InUnloadedClassData->IsChildOf(UDataAsset::StaticClass());
		}
	};

	Options.ClassFilters.Add(MakeShared<FDataAssetClassFilter>());

	UClass* ChosenClass = nullptr;
	const FText Title = CGAS_ED_LOC("PickDAClass_Title", "选择要关联的 DataAsset 类型 (Select DataAsset Class)");
	if (SClassPickerDialog::PickClass(Title, Options, ChosenClass, UDataAsset::StaticClass()))
	{
		if (ChosenClass)
		{
			const FScopedTransaction Transaction(INVTEXT("Add Associated DataAsset"));
			Info->Modify();
			Info->AddOrUpdateAssociatedDataAssetForEditor(ChosenClass, nullptr, ECGAS_AssociatedAssetScope::Always);
			Info->PostEditChange();
			Info->MarkPackageDirty();

			SelectedSectionId = FName(*FString::Printf(TEXT("DA.%s"), *ChosenClass->GetName()));
			RequestDeferredRebuildNavigation();
		}
	}

	return FReply::Handled();
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildCharacterTagRegistrationCard()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNullWidget::NullWidget;

	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());

	FText InitialTagText = FText::GetEmpty();
	if (Info->CharacterTag.IsValid())
	{
		InitialTagText = FText::FromName(Info->CharacterTag.GetTagName());
	}
	else
	{
		FString CleanName = Info->GetName();
		if (CleanName.StartsWith(TEXT("DA_"))) CleanName.RightChopInline(3);
		InitialTagText = FText::FromString(FString::Printf(TEXT("Characters.%s"), *CleanName));
	}

	TSharedRef<SEditableTextBox> TagInputBox = SNew(SEditableTextBox)
		.HintText(CGAS_ED_LOC("TagInput_Hint", "输入新 Tag (例如 Characters.NPC.Merchant)"))
		.Text(InitialTagText);
	const TWeakPtr<SEditableTextBox> WeakTagInput = TagInputBox;

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(14.0f, 12.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
				[
					SNew(SImage)
					.Image(CGAS_Workbench::GetSafeBrush(TEXT("Icons.Tag")))
					.ColorAndOpacity(FLinearColor(0.8f, 0.4f, 1.0f, 1.0f))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(CGAS_ED_LOC("Card_Tag_Title", "GameplayTag 唯一身份标识与冲突自检 (Identity Tag & Conflict Scan)"))
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(FLinearColor::White)
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(STextBlock)
				.Text(CGAS_ED_LOC("Card_Tag_Desc", "每个角色资产必须绑定唯一的全局身份标签 (CharacterTag，如 Character.NPC.Merchant)。外部插件（背包、任务、对话、图鉴）均以此 Tag 作为星型解耦索引。"))
				.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.AutoWrapText(true)
			]
			// 当前绑定状态与自检结果行
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
				.BorderBackgroundColor_Lambda([WeakSelf]()
				{
					const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
					UCGAS_CharacterClassInfo* CurrentInfo = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
					if (!CurrentInfo || !CurrentInfo->CharacterTag.IsValid()) return FLinearColor(0.4f, 0.15f, 0.05f, 0.7f);
					return FLinearColor(0.1f, 0.25f, 0.15f, 0.7f);
				})
				.Padding(FMargin(10.0f, 8.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 8.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(CGAS_ED_LOC("Card_Tag_Current", "当前绑定:"))
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							UCGAS_CharacterClassInfo* CurrentInfo = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
							if (!CurrentInfo || !CurrentInfo->CharacterTag.IsValid())
							{
								return CGAS_ED_LOC("Card_Tag_None", "（未配置，请在下方快速输入或注册）");
							}
							return FText::FromName(CurrentInfo->CharacterTag.GetTagName());
						})
						.ColorAndOpacity_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							UCGAS_CharacterClassInfo* CurrentInfo = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
							return (!CurrentInfo || !CurrentInfo->CharacterTag.IsValid())
								? FLinearColor(1.0f, 0.6f, 0.3f, 1.0f)
								: FLinearColor(0.4f, 0.9f, 0.6f, 1.0f);
						})
					]
				]
			]
			// 快速注册与写入 INI 行
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					TagInputBox
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
					.ContentPadding(FMargin(10.0f, 4.0f))
					.Text(CGAS_ED_LOC("Btn_RegisterTag", "绑定并注册此 Tag"))
					.OnClicked_Lambda([WeakSelf, WeakTagInput]()
					{
						const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
						const TSharedPtr<SEditableTextBox> PinnedInput = WeakTagInput.Pin();
						if (!Pinned.IsValid() || !PinnedInput.IsValid()) return FReply::Handled();

						UCGAS_CharacterClassInfo* CurrentInfo = Pinned->ClassInfo.Get();
						if (!CurrentInfo) return FReply::Handled();

						FString TagString = PinnedInput->GetText().ToString().TrimStartAndEnd();
						if (TagString.IsEmpty()) return FReply::Handled();

						// 1. 冲突自检：扫描 AssetRegistry 是否已有其他资产使用该 Tag (优先检查内存实例)
						FARFilter Filter;
						Filter.ClassPaths.Add(UCGAS_CharacterClassInfo::StaticClass()->GetClassPathName());
						Filter.bRecursiveClasses = true;

						IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
						TArray<FAssetData> MatchingAssets;
						AssetRegistry.GetAssets(Filter, MatchingAssets);

						FString ConflictAssetName;
						for (const FAssetData& AssetData : MatchingAssets)
						{
							if (AssetData.PackageName == CurrentInfo->GetOutermost()->GetFName()) continue;
							FString AssetTagValue;
							if (const UCGAS_CharacterClassInfo* LoadedOther = Cast<UCGAS_CharacterClassInfo>(AssetData.FastGetAsset(false)))
							{
								AssetTagValue = LoadedOther->CharacterTag.ToString();
							}
							else
							{
								AssetData.GetTagValue(UCGAS_CharacterClassInfo::CharacterTagAssetRegistryTag, AssetTagValue);
							}

							if (AssetTagValue.Equals(TagString, ESearchCase::IgnoreCase))
							{
								ConflictAssetName = AssetData.AssetName.ToString();
								break;
							}
						}

						if (!ConflictAssetName.IsEmpty())
						{
							if (!IsRunningCommandlet() && FSlateApplication::IsInitialized())
							{
								FNotificationInfo NotifyInfo(FText::Format(
									CGAS_ED_LOC("Tag_ConflictErr", "注册失败：Tag [{0}] 已被资产 [{1}] 占用！"),
									FText::FromString(TagString),
									FText::FromString(ConflictAssetName)));
								NotifyInfo.ExpireDuration = 5.0f;
								FSlateNotificationManager::Get().AddNotification(NotifyInfo);
							}
							return FReply::Handled();
						}

						// 2. 检查并注册到 DefaultGameplayTags.ini
						FGameplayTag FoundTag = FGameplayTag::RequestGameplayTag(FName(*TagString), false);
						if (!FoundTag.IsValid() && IGameplayTagsEditorModule::IsAvailable())
						{
							IGameplayTagsEditorModule::Get().AddNewGameplayTagToINI(
								TagString,
								TEXT("Created by CoreGAS Character Workbench"),
								FName(TEXT("DefaultGameplayTags.ini")));
							FoundTag = FGameplayTag::RequestGameplayTag(FName(*TagString), false);
						}

						if (FoundTag.IsValid())
						{
							const FScopedTransaction Transaction(INVTEXT("Assign CharacterTag"));
							CurrentInfo->Modify();
							CurrentInfo->CharacterTag = FoundTag;
							CurrentInfo->PostEditChange();
							CurrentInfo->MarkPackageDirty();

							Pinned->RefreshValidation();
							Pinned->RequestDeferredRebuildNavigation();

							if (!IsRunningCommandlet() && FSlateApplication::IsInitialized())
							{
								FNotificationInfo NotifyInfo(FText::Format(
									CGAS_ED_LOC("Tag_Success", "成功绑定 CharacterTag: {0}"),
									FText::FromName(FoundTag.GetTagName())));
								NotifyInfo.ExpireDuration = 3.0f;
								FSlateNotificationManager::Get().AddNotification(NotifyInfo);
							}
						}

						return FReply::Handled();
					})
				]
			]
		];
}

void SCGAS_CharacterWorkbench::SwitchRuntimeModeWithReset(ECGAS_CharacterRuntimeMode NewMode, bool bPromptConfirmation)
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return;
	if (Info->GetRuntimeMode() == NewMode) return;

	if (bPromptConfirmation)
	{
		if (IsRunningCommandlet() || !FSlateApplication::IsInitialized()) return;

		const FText Title = CGAS_ED_LOC("Dialog_SwitchMode_Title", "确认切换运行模式");
		const FText Message = CGAS_ED_LOC("Dialog_SwitchMode_Confirm", "Switching runtime mode will discard current profile data and reset to target mode defaults.\n\nDo you want to continue?");

		const EAppReturnType::Type DialogResult = FMessageDialog::Open(
			EAppMsgType::YesNo,
			Message,
			Title);

		if (DialogResult != EAppReturnType::Yes) return;
	}

	const FScopedTransaction Transaction(
		LOCTEXT("SwitchRuntimeModeTx", "Switch Character Runtime Mode"));
	Info->ResetProfileForMode(NewMode);

	bPreviewInitialized = false;
	PreviewAccumulatedTime = 0.0f;
	PreviewEventHistory.Reset();

	const TArray<FName> VisibleSections = GetVisibleSectionIdsForMode(NewMode, false, Info->ArchetypeMode);
	if (!VisibleSections.Contains(SelectedSectionId))
	{
		SelectedSectionId = TEXT("Overview");
	}

	if (CharacterViewport.IsValid()) CharacterViewport->RefreshPreview();
	RebuildNavigation();
	RefreshValidation();
}

void SCGAS_CharacterWorkbench::SwitchArchetypeMode(ECGAS_CharacterArchetypeMode NewArchetypeMode)
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return;
	if (Info->ArchetypeMode == NewArchetypeMode) return;

	const FScopedTransaction Transaction(
		LOCTEXT("SwitchArchetypeModeTx", "Switch Character Archetype Mode"));
	Info->SetArchetypeMode(NewArchetypeMode);

	const bool bSupportsPromotion = (Info->GetSimProfile() && Info->GetSimProfile()->bSupportsPromotionToFullGAS);
	const TArray<FName> VisibleSections = GetVisibleSectionIdsForMode(Info->GetRuntimeMode(), bSupportsPromotion, NewArchetypeMode);
	if (!VisibleSections.Contains(SelectedSectionId))
	{
		SelectedSectionId = TEXT("Overview");
	}

	if (CharacterViewport.IsValid()) CharacterViewport->RefreshPreview();
	RebuildNavigation();
	RefreshValidation();
}

void SCGAS_CharacterWorkbench::RequestDeferredRebuildNavigation()
{
	if (!FSlateApplication::IsInitialized() || IsRunningCommandlet())
	{
		RebuildNavigation();
		return;
	}
	if (bPendingDeferredRebuildNav) return;
	bPendingDeferredRebuildNav = true;
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());
	RegisterActiveTimer(0.0f, FWidgetActiveTimerDelegate::CreateLambda([WeakSelf](double, float)
	{
		if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin())
		{
			Pinned->bPendingDeferredRebuildNav = false;
			Pinned->RebuildNavigation();
		}
		return EActiveTimerReturnType::Stop;
	}));
}

void SCGAS_CharacterWorkbench::RequestDeferredShowSelectedSection()
{
	if (!FSlateApplication::IsInitialized() || IsRunningCommandlet())
	{
		ShowSelectedSection();
		return;
	}
	if (bPendingDeferredShowSection) return;
	bPendingDeferredShowSection = true;
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());
	RegisterActiveTimer(0.0f, FWidgetActiveTimerDelegate::CreateLambda([WeakSelf](double, float)
	{
		if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin())
		{
			Pinned->bPendingDeferredShowSection = false;
			Pinned->ShowSelectedSection();
		}
		return EActiveTimerReturnType::Stop;
	}));
}

void SCGAS_CharacterWorkbench::SetViewportExpanded(bool bExpanded)
{
	bViewportExpanded = bExpanded;
	if (bViewportExpanded && CharacterViewport.IsValid())
	{
		CharacterViewport->RefreshPreview();
	}
}

FReply SCGAS_CharacterWorkbench::HandleToggleViewportExpanded()
{
	SetViewportExpanded(!bViewportExpanded);
	return FReply::Handled();
}

FReply SCGAS_CharacterWorkbench::HandleArchetypeCardClicked(ECGAS_CharacterArchetypeMode NewArchetypeMode)
{
	if (!FSlateApplication::IsInitialized() || IsRunningCommandlet())
	{
		SwitchArchetypeMode(NewArchetypeMode);
		return FReply::Handled();
	}
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());
	RegisterActiveTimer(0.0f, FWidgetActiveTimerDelegate::CreateLambda([WeakSelf, NewArchetypeMode](double, float)
	{
		if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin()) Pinned->SwitchArchetypeMode(NewArchetypeMode);
		return EActiveTimerReturnType::Stop;
	}));
	return FReply::Handled();
}

FReply SCGAS_CharacterWorkbench::HandleModeCardClicked(ECGAS_CharacterRuntimeMode NewMode)
{
	if (!FSlateApplication::IsInitialized() || IsRunningCommandlet())
	{
		SwitchRuntimeModeWithReset(NewMode, true);
		return FReply::Handled();
	}
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());
	RegisterActiveTimer(0.0f, FWidgetActiveTimerDelegate::CreateLambda([WeakSelf, NewMode](double, float)
	{
		if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin()) Pinned->SwitchRuntimeModeWithReset(NewMode, true);
		return EActiveTimerReturnType::Stop;
	}));
	return FReply::Handled();
}

void SCGAS_CharacterWorkbench::RebuildNavigation()
{
	RefreshNavigationItems(true);
}

void SCGAS_CharacterWorkbench::RefreshNavigationItems(bool bRebuildContent)
{
	if (bIsRefreshingNavigation) return;
	if (!NavigationBox.IsValid()) return;
	TGuardValue<bool> RefreshGuard(bIsRefreshingNavigation, true);
	NavigationBox->ClearChildren();
	ActiveProviders.Reset();

	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	const ECGAS_CharacterRuntimeMode Mode = Info ? Info->GetRuntimeMode() : ECGAS_CharacterRuntimeMode::FullGAS;

	// 1. 搜集外部插件注册的页面 Provider
	if (ICoreGASEditorModule::IsAvailable() && Info)
	{
		for (const TSharedRef<ICGAS_CharacterEditorSectionProvider>& Provider : ICoreGASEditorModule::Get().GetCharacterEditorSections())
		{
			if (Provider->IsVisibleForCharacter(Info))
			{
				ActiveProviders.Add(Provider);
			}
		}
	}

	// 2. 搜集通用关联 DataAsset 页面 Provider
	if (Info)
	{
		for (int32 EntryIdx = 0; EntryIdx < Info->AssociatedDataAssets.Num(); ++EntryIdx)
		{
			const FCGAS_AssociatedDataAssetEntry& Entry = Info->AssociatedDataAssets[EntryIdx];
			if (!Entry.AssetClass) continue;
			if (IsAssetClassHandledByDedicatedProvider(Entry.AssetClass)) continue;

			bool bVisible = true;
			if (Entry.Scope == ECGAS_AssociatedAssetScope::FullGASOnly)
			{
				bVisible = (Mode == ECGAS_CharacterRuntimeMode::FullGAS);
				if (!bVisible && Info->GetSimProfile() && Info->GetSimProfile()->bSupportsPromotionToFullGAS)
				{
					bVisible = true;
				}
			}
			else if (Entry.Scope == ECGAS_AssociatedAssetScope::SimNPCOnly)
			{
				bVisible = (Mode == ECGAS_CharacterRuntimeMode::SimulatedNPC);
			}

			if (bVisible)
			{
				ActiveProviders.Add(MakeShared<CGAS_CustomDA::FGenericCharacterDASectionProvider>(Info, Entry.AssetClass, EntryIdx));
			}
		}
	}

	// 排序 Providers（按 SortOrder 升序）
	ActiveProviders.Sort([](const TSharedRef<ICGAS_CharacterEditorSectionProvider>& A, const TSharedRef<ICGAS_CharacterEditorSectionProvider>& B)
	{
		return A->GetSortOrder() < B->GetSortOrder();
	});

	// 校验当前选中的 SectionId 是否合法
	const bool bSupportsPromotion = (Info && Info->GetSimProfile() && Info->GetSimProfile()->bSupportsPromotionToFullGAS);
	const ECGAS_CharacterArchetypeMode ArchetypeMode = Info ? Info->ArchetypeMode : ECGAS_CharacterArchetypeMode::ConcreteCharacter;
	const TArray<CGAS_Workbench::FSection> BuiltinSections = CGAS_Workbench::GetSections(Mode, bSupportsPromotion, ArchetypeMode);
	bool bSelectedValid = false;
	for (const CGAS_Workbench::FSection& Sec : BuiltinSections)
	{
		if (Sec.Id == SelectedSectionId)
		{
			bSelectedValid = true;
			break;
		}
	}
	if (!bSelectedValid)
	{
		for (const TSharedRef<ICGAS_CharacterEditorSectionProvider>& Provider : ActiveProviders)
		{
			if (Provider->GetSectionId() == SelectedSectionId)
			{
				bSelectedValid = true;
				break;
			}
		}
	}
	if (!bSelectedValid)
	{
		SelectedSectionId = TEXT("Overview");
	}

	// 辅助 Lambda：按 Group 渲染 Provider 列表
	auto RenderProvidersForGroup = [this](ECGAS_WorkbenchNavGroup NavGroup)
	{
		for (const TSharedRef<ICGAS_CharacterEditorSectionProvider>& Provider : ActiveProviders)
		{
			if (Provider->GetNavGroup() != NavGroup) continue;
			const FName SecId = Provider->GetSectionId();
			const FCGAS_CharacterEditorSectionStatus Status = Provider->GetStatus(MakeSectionContext());
			FCGAS_WorkbenchSectionStatus BenchStatus;
			BenchStatus.State = static_cast<ECGAS_WorkbenchSectionState>(Status.State);
			BenchStatus.Summary = Status.Summary;

			NavigationBox->AddSlot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 2.0f))
			[
				BuildSectionNavItem(SecId, Provider->GetDisplayName(), Provider->GetDescription(), BenchStatus)
			];
		}
	};

	// 辅助 Lambda：按 Group 统计 Provider 数量
	auto CountProvidersForGroup = [this](ECGAS_WorkbenchNavGroup NavGroup) -> int32
	{
		int32 Count = 0;
		for (const TSharedRef<ICGAS_CharacterEditorSectionProvider>& Provider : ActiveProviders)
		{
			if (Provider->GetNavGroup() == NavGroup) ++Count;
		}
		return Count;
	};

	// 1. 基础定义 (BaseDefinition)
	{
		NavigationBox->AddSlot().AutoHeight()[ BuildGroupHeader(CGAS_ED_LOC("NavGroup_Base", "BASE DEFINITION"), TEXT("Icons.Info")) ];
		for (const CGAS_Workbench::FSection& Sec : BuiltinSections)
		{
			if (Sec.Group == CGAS_Workbench::ESectionGroup::BaseDefinition)
			{
				const FCGAS_WorkbenchSectionStatus Status = GetSectionStatus(Sec.Id);
				NavigationBox->AddSlot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 2.0f))
				[
					BuildSectionNavItem(Sec.Id, Sec.Label, Sec.Description, Status)
				];
			}
		}
		RenderProvidersForGroup(ECGAS_WorkbenchNavGroup::BaseDefinition);
	}

	// 2. 完整 GAS 体系 (FullGASSetup)
	if (Mode == ECGAS_CharacterRuntimeMode::FullGAS || bSupportsPromotion)
	{
		NavigationBox->AddSlot().AutoHeight()[ BuildGroupHeader(CGAS_ED_LOC("NavGroup_FullGAS", "FULL GAS SETUP"), TEXT("Icons.Settings")) ];
		for (const CGAS_Workbench::FSection& Sec : BuiltinSections)
		{
			if (Sec.Group == CGAS_Workbench::ESectionGroup::FullGAS)
			{
				const FCGAS_WorkbenchSectionStatus Status = GetSectionStatus(Sec.Id);
				NavigationBox->AddSlot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 2.0f))
				[
					BuildSectionNavItem(Sec.Id, Sec.Label, Sec.Description, Status)
				];
			}
		}
		RenderProvidersForGroup(ECGAS_WorkbenchNavGroup::FullGASSetup);
	}

	// 3. 轻量 SimGAS 体系 (SimNPCSetup)
	if (Mode == ECGAS_CharacterRuntimeMode::SimulatedNPC)
	{
		NavigationBox->AddSlot().AutoHeight()[ BuildGroupHeader(CGAS_ED_LOC("NavGroup_SimNPC", "SIM NPC SETUP"), TEXT("Icons.Package")) ];
		for (const CGAS_Workbench::FSection& Sec : BuiltinSections)
		{
			if (Sec.Group == CGAS_Workbench::ESectionGroup::SimNPC)
			{
				const FCGAS_WorkbenchSectionStatus Status = GetSectionStatus(Sec.Id);
				NavigationBox->AddSlot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 2.0f))
				[
					BuildSectionNavItem(Sec.Id, Sec.Label, Sec.Description, Status)
				];
			}
		}
		RenderProvidersForGroup(ECGAS_WorkbenchNavGroup::SimNPCSetup);
	}

	// 4. 外观与表现 (PresentationAndVisuals - 含内置 PawnConfig 与外部扩展 Provider)
	{
		NavigationBox->AddSlot().AutoHeight()[ BuildGroupHeader(CGAS_ED_LOC("NavGroup_Visuals", "PRESENTATION & VISUALS"), TEXT("Icons.Visibility")) ];
		for (const CGAS_Workbench::FSection& Sec : BuiltinSections)
		{
			if (Sec.Group == CGAS_Workbench::ESectionGroup::Presentation)
			{
				const FCGAS_WorkbenchSectionStatus Status = GetSectionStatus(Sec.Id);
				NavigationBox->AddSlot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 2.0f))
				[
					BuildSectionNavItem(Sec.Id, Sec.Label, Sec.Description, Status)
				];
			}
		}
		RenderProvidersForGroup(ECGAS_WorkbenchNavGroup::PresentationAndVisuals);
	}

	// 5. AI 与行为决策 (AIAndBehavior)
	if (CountProvidersForGroup(ECGAS_WorkbenchNavGroup::AIAndBehavior) > 0)
	{
		NavigationBox->AddSlot().AutoHeight()[ BuildGroupHeader(CGAS_ED_LOC("NavGroup_AI", "AI & BEHAVIOR"), TEXT("Icons.Adjust")) ];
		RenderProvidersForGroup(ECGAS_WorkbenchNavGroup::AIAndBehavior);
	}

	// 6. 玩法模块扩展 (GameplayExtensions)
	if (CountProvidersForGroup(ECGAS_WorkbenchNavGroup::GameplayExtensions) > 0)
	{
		NavigationBox->AddSlot().AutoHeight()[ BuildGroupHeader(CGAS_ED_LOC("NavGroup_Extensions", "GAMEPLAY EXTENSIONS"), TEXT("Icons.PlusCircle")) ];
		RenderProvidersForGroup(ECGAS_WorkbenchNavGroup::GameplayExtensions);
	}

	// 7. 动态关联 DataAsset (AssociatedAssets)
	{
		NavigationBox->AddSlot().AutoHeight()[ BuildGroupHeader(CGAS_ED_LOC("NavGroup_Assoc", "ASSOCIATED DATA ASSETS"), TEXT("Icons.Link")) ];
		RenderProvidersForGroup(ECGAS_WorkbenchNavGroup::AssociatedAssets);

		// "+ 添加关联 DataAsset" 按钮
		NavigationBox->AddSlot().AutoHeight().Padding(FMargin(4.0f, 6.0f, 4.0f, 8.0f))
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.ToolTipText(CGAS_ED_TIP("Btn_AddAssocDA_Tip", "关联外部插件的数据资产（如背包、交互、对话等）"))
			.OnClicked(this, &SCGAS_CharacterWorkbench::HandleAddAssociatedDataAssetClicked)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush(TEXT("Icons.PlusCircle")))
					.ColorAndOpacity(FLinearColor(0.4f, 0.8f, 1.0f, 1.0f))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(CGAS_ED_LOC("Btn_AddAssocDA", "+ 添加关联 DataAsset"))
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(FLinearColor(0.4f, 0.8f, 1.0f, 1.0f))
				]
			]
		];
	}

	// 8. 系统与诊断 (SystemAndDiagnostics)
	{
		NavigationBox->AddSlot().AutoHeight()[ BuildGroupHeader(CGAS_ED_LOC("NavGroup_System", "SYSTEM & DIAGNOSTICS"), TEXT("Icons.Details")) ];
		for (const CGAS_Workbench::FSection& Sec : BuiltinSections)
		{
			if (Sec.Group == CGAS_Workbench::ESectionGroup::System)
			{
				const FCGAS_WorkbenchSectionStatus Status = GetSectionStatus(Sec.Id);
				NavigationBox->AddSlot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f, 2.0f))
				[
					BuildSectionNavItem(Sec.Id, Sec.Label, Sec.Description, Status)
				];
			}
		}
		RenderProvidersForGroup(ECGAS_WorkbenchNavGroup::SystemAndDiagnostics);
	}

	const bool bHasContentChild = ContentBox.IsValid() && ContentBox->GetChildren() && ContentBox->GetChildren()->Num() > 0 && ContentBox->GetChildren()->GetChildAt(0) != SNullWidget::NullWidget;
	if (!bIsBuildingSection && (bRebuildContent || !bSelectedValid || !bHasContentChild))
	{
		ShowSelectedSection();
	}
}

void SCGAS_CharacterWorkbench::ShowSelectedSection()
{
	if (bIsBuildingSection) return;
	if (!ContentBox.IsValid()) return;
	TGuardValue<bool> BuildGuard(bIsBuildingSection, true);

	ActiveDetailsViews.Reset();
	SharedStatRegistryDetailsView.Reset();
	BoundSharedStatRegistry.Reset();

	if (UCGAS_CharacterClassInfo* Info = ClassInfo.Get())
	{
		LastBuiltRuntimeMode = Info->GetRuntimeMode();
		LastBuiltArchetypeMode = Info->ArchetypeMode;
		LastBuiltProfileObject = Info->Profile.Get();
	}
	else
	{
		LastBuiltProfileObject.Reset();
	}

	TSharedRef<SWidget> SectionWidget = SNullWidget::NullWidget;
	if (SelectedSectionId == TEXT("Overview"))
	{
		SectionWidget = BuildOverviewSection();
	}
	else if (SelectedSectionId == TEXT("PersonaBio"))
	{
		SectionWidget = BuildPersonaBioSection();
	}
	else if (SelectedSectionId == TEXT("PawnConfig"))
	{
		SectionWidget = BuildPawnConfigSection();
	}
	else if (SelectedSectionId == TEXT("RandomTemplate"))
	{
		SectionWidget = BuildRandomTemplateSection();
	}
	else if (SelectedSectionId == TEXT("GASAttributes"))
	{
		SectionWidget = BuildGASAttributesSection();
	}
	else if (SelectedSectionId == TEXT("Abilities"))
	{
		SectionWidget = BuildAbilitiesSection();
	}
	else if (SelectedSectionId == TEXT("SimStats"))
	{
		SectionWidget = BuildSimStatsSection();
	}
	else if (SelectedSectionId == TEXT("SimTags"))
	{
		SectionWidget = BuildSimTagsSection();
	}
	else if (SelectedSectionId == TEXT("SimPreview"))
	{
		SectionWidget = BuildSimPreviewSection();
	}
	else if (SelectedSectionId == TEXT("Advanced"))
	{
		SectionWidget = BuildAdvancedSection();
	}
	else
	{
		// 检查 ActiveProviders
		for (const TSharedRef<ICGAS_CharacterEditorSectionProvider>& Provider : ActiveProviders)
		{
			if (Provider->GetSectionId() == SelectedSectionId)
			{
				SectionWidget = Provider->BuildSectionWidget(MakeSectionContext());
				break;
			}
		}
	}

	if (SectionWidget == SNullWidget::NullWidget)
	{
		SectionWidget = SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
			.Padding(30.0f)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("UnknownSection", "未知或未就绪的编辑分区。"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			];
	}

	ContentBox->SetContent(SectionWidget);
}

void SCGAS_CharacterWorkbench::ActivateSection(FName SectionId)
{
	if (SectionId.IsNone()) return;
	SelectSection(SectionId);
}

TSharedPtr<SWidget> SCGAS_CharacterWorkbench::GetActiveSectionContent() const
{
	if (!ContentBox.IsValid() || !ContentBox->GetChildren() || ContentBox->GetChildren()->Num() == 0) return nullptr;
	TSharedRef<SWidget> Child = ContentBox->GetChildren()->GetChildAt(0);
	return Child == SNullWidget::NullWidget ? nullptr : TSharedPtr<SWidget>(Child);
}

TArray<FName> SCGAS_CharacterWorkbench::GetAllAvailableSectionIds() const
{
	const UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	const ECGAS_CharacterRuntimeMode Mode = Info ? Info->GetRuntimeMode() : ECGAS_CharacterRuntimeMode::FullGAS;
	const bool bSupportsPromotion = (Info && Info->GetSimProfile() && Info->GetSimProfile()->bSupportsPromotionToFullGAS);
	const ECGAS_CharacterArchetypeMode ArchetypeMode = Info ? Info->ArchetypeMode : ECGAS_CharacterArchetypeMode::ConcreteCharacter;

	TArray<FName> Result = GetVisibleSectionIdsForMode(Mode, bSupportsPromotion, ArchetypeMode);
	for (const TSharedRef<ICGAS_CharacterEditorSectionProvider>& Provider : ActiveProviders)
	{
		Result.AddUnique(Provider->GetSectionId());
	}
	return Result;
}

void SCGAS_CharacterWorkbench::TriggerSectionContextRefresh()
{
	FCGAS_CharacterEditorSectionContext Ctx = MakeSectionContext();
	if (Ctx.RequestRefresh) Ctx.RequestRefresh();
}

void SCGAS_CharacterWorkbench::TriggerSectionContextValidation()
{
	FCGAS_CharacterEditorSectionContext Ctx = MakeSectionContext();
	if (Ctx.RequestValidation) Ctx.RequestValidation();
}

FReply SCGAS_CharacterWorkbench::SelectSection(const FName SectionId)
{
	SelectedSectionId = SectionId;
	RebuildNavigation();
	return FReply::Handled();
}

TSharedRef<IDetailsView> SCGAS_CharacterWorkbench::CreateFilteredDetailsView(
	UObject* Object,
	const TSet<FName>& VisibleTopLevelProperties)
{
	FDetailsViewArgs Args;
	Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	Args.bHideSelectionTip = true;
	Args.bShowOptions = false;
	Args.bShowPropertyMatrixButton = false;
	Args.bShowObjectLabel = false;

	FPropertyEditorModule& PropertyEditor =
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>(
			TEXT("PropertyEditor"));
	TSharedRef<IDetailsView> DetailsView =
		PropertyEditor.CreateDetailView(Args);
	DetailsView->SetIsPropertyVisibleDelegate(
		FIsPropertyVisible::CreateLambda(
			[VisibleTopLevelProperties](
				const FPropertyAndParent& PropertyAndParent)
			{
				if (VisibleTopLevelProperties.Contains(
					PropertyAndParent.Property.GetFName()))
				{
					return true;
				}
				for (const FProperty* Parent :
					PropertyAndParent.ParentProperties)
				{
					if (Parent && VisibleTopLevelProperties.Contains(
						Parent->GetFName()))
					{
						return true;
					}
				}
				return false;
			}));
	DetailsView->SetObject(Object);
	ActiveDetailsViews.Add(DetailsView);
	return DetailsView;
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildMissingProfilePlaceholder(bool bForFullProfile, bool bForPromotionProfile)
{
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
		.Padding(24.0f)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.Text(CGAS_ED_LOC("Profile_NotInitialized_Title", "Profile Subobject Not Initialized"))
				.Font(FAppStyle::GetFontStyle(TEXT("HeadingSmall")))
				.ColorAndOpacity(FLinearColor(0.95f, 0.85f, 0.45f, 1.0f))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(0.0f, 0.0f, 0.0f, 14.0f)
			[
				SNew(STextBlock)
				.Text(CGAS_ED_LOC("Profile_NotInitialized_Desc", "Click the button below to create and initialize the profile subobject inside an undoable transaction."))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Justification(ETextJustify::Center)
				.AutoWrapText(true)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), TEXT("PrimaryButton"))
				.ContentPadding(FMargin(14.0f, 7.0f))
				.Text(CGAS_ED_LOC("Profile_Btn_Initialize", "+ Initialize Profile Subobject"))
				.OnClicked_Lambda([WeakSelf, bForFullProfile, bForPromotionProfile]()
				{
					if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin())
					{
						return Pinned->HandleInitializeMissingProfileClicked(bForFullProfile, bForPromotionProfile);
					}
					return FReply::Handled();
				})
			]
		];
}

FReply SCGAS_CharacterWorkbench::HandleInitializeMissingProfileClicked(bool bForFullProfile, bool bForPromotionProfile)
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return FReply::Handled();

	const FScopedTransaction Transaction(LOCTEXT("InitMissingProfileTx", "Initialize Character Profile Subobject"));
	Info->Modify();

	if (bForFullProfile)
	{
		if (bForPromotionProfile)
		{
			if (UCGAS_SimProfile* Sim = Info->GetSimProfile())
			{
				Sim->Modify();
				Sim->bSupportsPromotionToFullGAS = true;
			}
			CGAS_Workbench::ResolveEditableFullProfile(Info);
		}
		else
		{
			if (UCGAS_FullProfile* FullProfile = Info->GetOrCreateFullProfile())
			{
				FullProfile->Modify();
				FullProfile->PostEditChange();
			}
		}
	}
	else
	{
		if (UCGAS_SimProfile* SimProfile = Info->GetOrCreateSimProfile())
		{
			SimProfile->Modify();
			SimProfile->PostEditChange();
		}
	}

	Info->PostEditChange();
	Info->MarkPackageDirty();

	bPreviewInitialized = false;
	if (CharacterViewport.IsValid()) CharacterViewport->RefreshPreview();
	RefreshValidation();
	RequestDeferredRebuildNavigation();
	return FReply::Handled();
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildOverviewSection()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNew(STextBlock).Text(CGAS_ED_LOC("Status_Invalid", "Invalid Asset"));

	TSharedRef<IDetailsView> Details = CreateFilteredDetailsView(Info, {
		TEXT("CharacterDisplayName"),
		TEXT("CharacterTitle"),
		TEXT("AvatarIcon"),
		TEXT("FactionTag"),
		TEXT("CharacterFragments"),
		TEXT("SchemaVersion")
	});
	Details->OnFinishedChangingProperties().AddSP(this, &SCGAS_CharacterWorkbench::HandleProfilePropertyChanged);

	return SNew(SVerticalBox)
		// 1. 板块横幅卡片
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
		[
			BuildSectionHeaderBanner(
				TEXT("Overview"),
				CGAS_ED_LOC("Section_Overview_Title", "OVERVIEW"),
				CGAS_ED_LOC("Section_Overview_Desc", "Core character identity, runtime mode, and global lifecycle configuration."))
		]
		// 1.5 角色构建模式切换卡片 (ConcreteCharacter vs RandomTemplate)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
		[
			BuildArchetypeModeSwitcherWidget()
		]
		// 2. 模式选择与安全切换交互卡片
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
		[
			BuildModeSwitcherWidget()
		]
		// 2.3 GameplayTag 唯一身份标识与冲突自检卡片
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
		[
			BuildCharacterTagRegistrationCard()
		]
		// 2.5 原型预设模板向导卡片
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
		[
			BuildPresetTemplateCard()
		]
		// 3. 资产基础配置信息卡片
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			Details
		];
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildArchetypeModeSwitcherWidget()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNullWidget::NullWidget;

	const bool bIsRandom = Info->IsRandomTemplate();
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(14.0f, 12.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
				[
					SNew(SImage)
					.Image(CGAS_Workbench::GetSafeBrush(TEXT("Icons.User")))
					.DesiredSizeOverride(FVector2D(14.0f, 14.0f))
					.ColorAndOpacity(FLinearColor(1.0f, 0.78f, 0.35f, 1.0f))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(CGAS_ED_LOC("Overview_ArchetypeSwitch_Title", "角色构建模式 (Character Archetype Authoring Mode)"))
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(FLinearColor(0.95f, 0.98f, 1.0f, 1.0f))
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				// 1. 具体角色 (ConcreteCharacter) 卡片
				+ SHorizontalBox::Slot()
				.FillWidth(0.5f)
				.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
					.BorderBackgroundColor(!bIsRandom ? FLinearColor(0.10f, 0.32f, 0.58f, 0.95f) : FLinearColor(0.18f, 0.18f, 0.18f, 0.75f))
					.Padding(FMargin(10.0f, 8.0f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(CGAS_ED_LOC("Hero_ArchConcrete", "具体角色 (Concrete Character)"))
								.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
								.ColorAndOpacity(!bIsRandom ? FLinearColor(0.85f, 0.95f, 1.0f, 1.0f) : FLinearColor(0.75f, 0.75f, 0.75f, 1.0f))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(SBorder)
								.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
								.BorderBackgroundColor(!bIsRandom ? FLinearColor(0.08f, 0.32f, 0.16f, 0.85f) : FLinearColor(0.25f, 0.25f, 0.25f, 0.7f))
								.Padding(FMargin(6.0f, 2.0f))
								[
									SNew(STextBlock)
									.Text(!bIsRandom ? CGAS_ED_LOC("Mode_Active", "✓ Active") : CGAS_ED_LOC("Mode_SwitchPrompt", "Click to Switch"))
									.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
									.ColorAndOpacity(!bIsRandom ? FLinearColor(0.35f, 0.95f, 0.55f, 1.0f) : FSlateColor::UseSubduedForeground())
								]
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 4.0f, 0.0f, 8.0f))
						[
							SNew(STextBlock)
							.Text(CGAS_ED_LOC("Overview_Concrete_CardDesc", "确定性角色配置：直接放置于关卡或作为具名角色生成，使用固定的骨骼网格体、缩放、初始属性与能力列表。"))
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.AutoWrapText(true)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SButton)
							.ButtonStyle(&FAppStyle::Get(), !bIsRandom ? TEXT("SimpleButton") : TEXT("PrimaryButton"))
							.IsEnabled(bIsRandom)
							.ContentPadding(FMargin(6.0f, 4.0f))
							.HAlign(HAlign_Center)
							.OnClicked_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
								return Pinned.IsValid() ? Pinned->HandleArchetypeCardClicked(ECGAS_CharacterArchetypeMode::ConcreteCharacter) : FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Text(!bIsRandom ? CGAS_ED_LOC("Mode_CurrentlyActive", "Currently Active") : CGAS_ED_LOC("Arch_SwitchToConcrete", "切换为具体角色 (Switch to Concrete)"))
							]
						]
					]
				]
				// 2. 随机角色模板 (RandomTemplate) 卡片
				+ SHorizontalBox::Slot()
				.FillWidth(0.5f)
				.Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
					.BorderBackgroundColor(bIsRandom ? FLinearColor(0.52f, 0.24f, 0.06f, 0.95f) : FLinearColor(0.18f, 0.18f, 0.18f, 0.75f))
					.Padding(FMargin(10.0f, 8.0f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(CGAS_ED_LOC("Hero_ArchRandom", "🎲 随机角色模板 (Random NPC Template)"))
								.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
								.ColorAndOpacity(bIsRandom ? FLinearColor(1.0f, 0.85f, 0.45f, 1.0f) : FLinearColor(0.75f, 0.75f, 0.75f, 1.0f))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(SBorder)
								.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
								.BorderBackgroundColor(bIsRandom ? FLinearColor(0.08f, 0.32f, 0.16f, 0.85f) : FLinearColor(0.25f, 0.25f, 0.25f, 0.7f))
								.Padding(FMargin(6.0f, 2.0f))
								[
									SNew(STextBlock)
									.Text(bIsRandom ? CGAS_ED_LOC("Mode_Active", "✓ Active") : CGAS_ED_LOC("Mode_SwitchPrompt", "Click to Switch"))
									.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
									.ColorAndOpacity(bIsRandom ? FLinearColor(0.35f, 0.95f, 0.55f, 1.0f) : FSlateColor::UseSubduedForeground())
								]
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 4.0f, 0.0f, 8.0f))
						[
							SNew(STextBlock)
							.Text(CGAS_ED_LOC("Overview_Random_CardDesc", "用于刷怪笼/野生小怪/群演 NPC 生成：基于确定性 RandomSeed 随机抽取网格体、体型缩放、挂件池、属性区间与能力/Tag 池，主客端仅同步 4B 种子即可完全一致还原。"))
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.AutoWrapText(true)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SButton)
							.ButtonStyle(&FAppStyle::Get(), bIsRandom ? TEXT("SimpleButton") : TEXT("PrimaryButton"))
							.IsEnabled(!bIsRandom)
							.ContentPadding(FMargin(6.0f, 4.0f))
							.HAlign(HAlign_Center)
							.OnClicked_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
								return Pinned.IsValid() ? Pinned->HandleArchetypeCardClicked(ECGAS_CharacterArchetypeMode::RandomTemplate) : FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Text(bIsRandom ? CGAS_ED_LOC("Mode_CurrentlyActive", "Currently Active") : CGAS_ED_LOC("Arch_SwitchToRandom", "切换为随机模板 (Switch to Random Template)"))
							]
						]
					]
				]
			]
		];
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildPersonaBioSection()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNew(STextBlock).Text(CGAS_ED_LOC("Status_Invalid", "Invalid Asset"));

	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());

	TSharedRef<IDetailsView> PersonaDetails = CreateFilteredDetailsView(Info, {
		TEXT("PersonaConfig")
	});
	PersonaDetails->OnFinishedChangingProperties().AddSP(this, &SCGAS_CharacterWorkbench::HandleProfilePropertyChanged);

	return SNew(SVerticalBox)
		// 1. 板块横幅卡片
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
		[
			BuildSectionHeaderBanner(
				TEXT("PersonaBio"),
				CGAS_ED_LOC("Section_PersonaBio_Title", "PERSONA & BIOGRAPHY (角色设定与档案)"),
				CGAS_ED_LOC("Section_PersonaBio_Desc", "RPG character identity, surname/given name, gender, age, height (cm) with 3D mesh scale linkage, weight (kg), personality tags, and biography."))
		]
		// 2. RPG 人设实时概览与身高-体型联动状态条
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
			.Padding(FMargin(12.0f, 8.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text_Lambda([WeakSelf]()
					{
						const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
						const UCGAS_CharacterClassInfo* CurrentInfo = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
						if (!CurrentInfo) return FText::GetEmpty();
						if (Pinned->CharacterViewport.IsValid())
						{
							const FCGAS_ResolvedCharacterData& Resolved = Pinned->CharacterViewport->GetLastResolvedData();
							FString GenderStr = TEXT("未指定");
							switch (Resolved.ResolvedGender)
							{
							case ECGAS_CharacterGender::Male: GenderStr = TEXT("男 (Male)"); break;
							case ECGAS_CharacterGender::Female: GenderStr = TEXT("女 (Female)"); break;
							case ECGAS_CharacterGender::NonBinary: GenderStr = TEXT("其他 (NonBinary)"); break;
							default: break;
							}
							const FString FullNameStr = !Resolved.ResolvedDisplayName.IsEmptyOrWhitespace()
								? Resolved.ResolvedDisplayName.ToString()
								: TEXT("（未设置姓名）");
							const FString NickStr = !CurrentInfo->PersonaConfig.Nickname.IsEmptyOrWhitespace()
								? FString::Printf(TEXT("「%s」"), *CurrentInfo->PersonaConfig.Nickname.ToString())
								: TEXT("");
							const FString JobStr = !CurrentInfo->PersonaConfig.Occupation.IsEmptyOrWhitespace()
								? CurrentInfo->PersonaConfig.Occupation.ToString()
								: TEXT("无固定职业");
							return FText::FromString(FString::Printf(
								TEXT("👤 当前解析档案: %s %s  |  性别: %s  |  年龄: %d 岁  |  身高: %.1f cm (模型缩放 x%.2f)  |  体重: %.1f kg  |  职业: %s  |  性格标签数: %d"),
								*FullNameStr,
								*NickStr,
								*GenderStr,
								Resolved.ResolvedAge,
								Resolved.ResolvedHeightCm,
								Resolved.UniformScale,
								Resolved.ResolvedWeightKg,
								*JobStr,
								Resolved.ResolvedPersonalityTags.Num()));
						}
						return CGAS_ED_LOC("Persona_SummaryFallback", "配置角色姓名、性别、年龄、身高(cm)、体重(kg)与人物生平。勾选 bLinkHeightToMeshScale 可根据 身高/基准身高 自动缩放 3D 骨骼网格体。");
					})
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(FLinearColor(0.45f, 0.90f, 1.0f, 1.0f))
					.AutoWrapText(true)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
					.Visibility_Lambda([WeakSelf]()
					{
						const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
						const UCGAS_CharacterClassInfo* CurrentInfo = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
						return (CurrentInfo && CurrentInfo->IsRandomTemplate()) ? EVisibility::Visible : EVisibility::Collapsed;
					})
					.OnClicked_Lambda([WeakSelf]()
					{
						if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin())
						{
							Pinned->SelectedSectionId = TEXT("RandomTemplate");
							Pinned->RequestDeferredRebuildNavigation();
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Text(CGAS_ED_LOC("Persona_Btn_GoRandomPool", "🎲 配置随机姓名/年龄/身高池"))
					]
				]
			]
		]
		// 3. PersonaConfig 详情面板 (启用 ShowOnlyInnerProperties，子分类默认全部展开且修改属性绝不折叠)
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			PersonaDetails
		];
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildPawnConfigSection()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNew(STextBlock).Text(CGAS_ED_LOC("Status_Invalid", "Invalid Asset"));

	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());

	TSharedRef<IDetailsView> Details = CreateFilteredDetailsView(Info, {
		TEXT("PawnConfig")
	});
	Details->OnFinishedChangingProperties().AddSP(this, &SCGAS_CharacterWorkbench::HandleProfilePropertyChanged);

	return SNew(SVerticalBox)
		// 1. 板块横幅卡片
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
		[
			BuildSectionHeaderBanner(
				TEXT("PawnConfig"),
				CGAS_ED_LOC("Section_PawnConfig_Title", "PAWN & APPEARANCE (Pawn 实体与外观)"),
				CGAS_ED_LOC("Section_PawnConfig_Desc", "Lightweight Pawn class, SkeletalMesh, AnimClass, socket attachments, sphere collision, and FloatingPawnMovement setup."))
		]
		// 2. 轻量化 Pawn 架构说明与右侧 3D 视口联动提示条
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
			.Padding(FMargin(12.0f, 8.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
				[
					SNew(SImage)
					.Image(CGAS_Workbench::GetSafeBrush(TEXT("Icons.Info")))
					.DesiredSizeOverride(FVector2D(16.0f, 16.0f))
					.ColorAndOpacity(FLinearColor(0.35f, 0.85f, 1.0f, 1.0f))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(CGAS_ED_LOC("PawnConfig_ArchitectureHint", "当前工程默认采用轻量化 APawn (ASGAS_NPCPawn = SphereCollision + SkeletalMesh + FloatingPawnMovement) 替代重型 ACharacter。下方配置的网格体、动画、挂件与碰撞半径将实时同步至右侧 3D 视口预览，并在生成时由 UCGAS_CharacterInitializer 自动应用。"))
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.AutoWrapText(true)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
					.OnClicked_Lambda([WeakSelf]()
					{
						if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin())
						{
							Pinned->SetViewportExpanded(true);
							if (Pinned->CharacterViewport.IsValid()) Pinned->CharacterViewport->RefreshPreview();
						}
						return FReply::Handled();
					})
					[
						SNew(STextBlock)
						.Text(CGAS_ED_LOC("PawnConfig_Btn_RefreshViewport", "🔄 刷新 3D 视口"))
					]
				]
			]
		]
		// 3. PawnConfig 详情面板
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			Details
		];
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildRandomTemplateSection()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNew(STextBlock).Text(CGAS_ED_LOC("Status_Invalid", "Invalid Asset"));

	const ECGAS_CharacterRuntimeMode Mode = Info->GetRuntimeMode();
	const bool bIsFull = (Mode == ECGAS_CharacterRuntimeMode::FullGAS);
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());

	TSharedRef<IDetailsView> RandomGenDetails = CreateFilteredDetailsView(Info, {
		TEXT("RandomGeneration")
	});
	RandomGenDetails->OnFinishedChangingProperties().AddSP(this, &SCGAS_CharacterWorkbench::HandleProfilePropertyChanged);

	TSharedRef<SVerticalBox> RootBox = SNew(SVerticalBox);

	// 1. 板块横幅卡片
	RootBox->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
	[
		BuildSectionHeaderBanner(
			TEXT("RandomTemplate"),
			CGAS_ED_LOC("Section_RandomTemplate_Title", "RANDOM NPC TEMPLATE (随机角色模板)"),
			CGAS_ED_LOC("Section_RandomTemplate_Desc", "Weighted mesh pool, uniform scale range, optional socket attachments, and randomized attribute/ability/tag pools."))
	];

	// 2. 随机抽样即时演练工具条 (与右侧 3D 视口联动)
	RootBox->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(12.0f, 8.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text_Lambda([WeakSelf]()
				{
					const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
					if (!Pinned.IsValid() || !Pinned->CharacterViewport.IsValid())
					{
						return CGAS_ED_LOC("Random_PreviewHint", "点击右侧 Roll 按钮可在 3D 视口中实时测试不同随机种子的抽样结果。");
					}
					const FCGAS_ResolvedCharacterData& Resolved = Pinned->CharacterViewport->GetLastResolvedData();
					const FString RolledName = !Resolved.ResolvedDisplayName.IsEmptyOrWhitespace()
						? Resolved.ResolvedDisplayName.ToString()
						: TEXT("默认名称");
					return FText::FromString(FString::Printf(
						TEXT("🎲 演练种子 Seed=%d  |  姓名: %s (%d岁, %.0fcm / %.1fkg)  |  等比缩放: x%.2f  |  网格体: %s  |  全属性: %d  |  能力: %d  |  Sim属性: %d  |  性格标签: %d"),
						Resolved.Seed,
						*RolledName,
						Resolved.ResolvedAge,
						Resolved.ResolvedHeightCm,
						Resolved.ResolvedWeightKg,
						Resolved.UniformScale,
						*(Resolved.SkeletalMesh.IsNull() ? FString(TEXT("None")) : Resolved.SkeletalMesh.GetAssetName()),
						Resolved.ResolvedFullAttributes.Num(),
						Resolved.ResolvedAbilities.Num(),
						Resolved.ResolvedSimStats.Num(),
						Resolved.ResolvedPersonalityTags.Num()));
				})
				.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
				.ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.45f, 1.0f))
				.AutoWrapText(true)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), TEXT("PrimaryButton"))
				.ContentPadding(FMargin(10.0f, 4.0f))
				.OnClicked_Lambda([WeakSelf]()
				{
					if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin())
					{
						Pinned->SetViewportExpanded(true);
						if (Pinned->CharacterViewport.IsValid()) Pinned->CharacterViewport->RollRandomPreviewSeed();
					}
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(CGAS_ED_LOC("Random_Btn_RollPreview", "🎲 随机抽样演练 (Roll Seed)"))
				]
			]
		]
	];

	// 3. 上半区：外观、体型与移速随机池 (FCGAS_RandomGenerationConfig)
	RootBox->AddSlot()
	.FillHeight(0.50f)
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(10.0f, 8.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
			[
				SNew(STextBlock)
				.Text(CGAS_ED_LOC("Random_AppearanceHeader", "[外观与体型随机池] 加权骨骼网格体池、等比缩放区间、可选挂件池与移速浮动 (RandomGeneration):"))
				.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
				.ColorAndOpacity(FLinearColor(1.0f, 0.78f, 0.35f, 1.0f))
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				RandomGenDetails
			]
		]
	];

	// 4. 下半区：根据当前运行模式展示 FullProfile 或 SimProfile 的随机属性/能力/Tag 池（只读渲染不静默写资产）
	if (bIsFull)
	{
		if (UCGAS_FullProfile* FullProfile = CGAS_Workbench::FindExistingFullProfileForEdit(Info))
		{
			TrackEditingObject(FullProfile);
			TSharedRef<IDetailsView> FullRandomDetails = CreateFilteredDetailsView(FullProfile, {
				TEXT("InitialAttributeOverrides"),
				TEXT("RandomAbilityPool"),
				TEXT("MinRandomAbilitiesToGrant"),
				TEXT("MaxRandomAbilitiesToGrant")
			});
			FullRandomDetails->OnFinishedChangingProperties().AddSP(this, &SCGAS_CharacterWorkbench::HandleProfilePropertyChanged);

			RootBox->AddSlot()
			.FillHeight(0.50f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
				.Padding(FMargin(10.0f, 8.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
					[
						SNew(STextBlock)
						.Text(CGAS_ED_LOC("Random_FullGASHeader", "[FullGAS 数值与技能随机池] 初始属性区间 (勾选 bRandomizeInRange) 与加权随机能力池 (FullProfile):"))
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
						.ColorAndOpacity(FLinearColor(0.35f, 0.80f, 1.0f, 1.0f))
					]
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					[
						FullRandomDetails
					]
				]
			];
		}
		else
		{
			RootBox->AddSlot()
			.AutoHeight()
			[
				BuildMissingProfilePlaceholder(true, false)
			];
		}
	}
	else
	{
		if (UCGAS_SimProfile* SimProfile = Info->GetSimProfile())
		{
			TrackEditingObject(SimProfile);
			TSharedRef<IDetailsView> SimRandomDetails = CreateFilteredDetailsView(SimProfile, {
				TEXT("RandomStatRanges"),
				TEXT("RandomSimTagPool"),
				TEXT("MinRandomTagsToGrant"),
				TEXT("MaxRandomTagsToGrant")
			});
			SimRandomDetails->OnFinishedChangingProperties().AddSP(this, &SCGAS_CharacterWorkbench::HandleProfilePropertyChanged);

			RootBox->AddSlot()
			.FillHeight(0.50f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
				.Padding(FMargin(10.0f, 8.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
					[
						SNew(STextBlock)
						.Text(CGAS_ED_LOC("Random_SimGASHeader", "[SimulatedNPC 属性与标签随机池] 模拟属性随机区间与加权 SimTag 抽取池 (SimProfile):"))
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
						.ColorAndOpacity(FLinearColor(0.35f, 0.95f, 0.65f, 1.0f))
					]
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					[
						SimRandomDetails
					]
				]
			];
		}
		else
		{
			RootBox->AddSlot()
			.AutoHeight()
			[
				BuildMissingProfilePlaceholder(false, false)
			];
		}
	}

	return RootBox;
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildPresetTemplateCard()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNullWidget::NullWidget;

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(14.0f, 12.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
				[
					SNew(SImage)
					.Image(CGAS_Workbench::GetSafeBrush(TEXT("Icons.Settings")))
					.ColorAndOpacity(FLinearColor(0.4f, 0.8f, 1.0f, 1.0f))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text(CGAS_ED_LOC("Card_Preset_Title", "Archetype Preset Templates"))
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
						.ColorAndOpacity(FLinearColor::White)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
					[
						SNew(STextBlock)
						.Text(CGAS_ED_LOC("Card_Preset_Desc", "Initialize or reconfigure character with industry-standard archetypes (Player, Tank, Scout, NPC Citizen, Guard, Wildlife)."))
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
						.AutoWrapText(true)
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(10.0f, 0.0f, 0.0f, 0.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("PrimaryButton"))
					.ToolTipText(CGAS_ED_TIP("Btn_ApplyPreset_Tip", "Open the archetype template wizard to preview and apply presets"))
					.OnClicked(this, &SCGAS_CharacterWorkbench::HandleOpenPresetPickerDlg)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
						[
							SNew(SImage)
							.Image(CGAS_Workbench::GetSafeBrush(TEXT("Icons.Adjust")))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(CGAS_ED_LOC("Btn_OpenPresetPicker", "Apply Archetype Preset..."))
						]
					]
				]
			]
		];
}

FReply SCGAS_CharacterWorkbench::HandleOpenPresetPickerDlg()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return FReply::Handled();

	SCGAS_PresetPickerDlg::OpenModal(
		Info,
		AsShared(),
		FSimpleDelegate::CreateSP(this, &SCGAS_CharacterWorkbench::HandlePresetApplied));

	return FReply::Handled();
}

void SCGAS_CharacterWorkbench::HandlePresetApplied()
{
	bPreviewInitialized = false;
	if (CharacterViewport.IsValid()) CharacterViewport->RefreshPreview();
	RebuildNavigation();
	RefreshValidation();
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildModeSwitcherWidget()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNullWidget::NullWidget;

	const ECGAS_CharacterRuntimeMode CurrentMode = Info->GetRuntimeMode();
	const bool bIsFull = (CurrentMode == ECGAS_CharacterRuntimeMode::FullGAS);
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(14.0f, 12.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush(TEXT("Icons.Settings")))
					.DesiredSizeOverride(FVector2D(14.0f, 14.0f))
					.ColorAndOpacity(FLinearColor(0.35f, 0.75f, 1.0f, 1.0f))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(CGAS_ED_LOC("Overview_ModeSwitch_Title", "Runtime Execution Architecture & Profile"))
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(FLinearColor(0.95f, 0.98f, 1.0f, 1.0f))
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				// FullGAS 卡片
				+ SHorizontalBox::Slot()
				.FillWidth(0.5f)
				.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
					.BorderBackgroundColor(bIsFull ? FLinearColor(0.12f, 0.38f, 0.72f, 0.95f) : FLinearColor(0.18f, 0.18f, 0.18f, 0.75f))
					.Padding(FMargin(10.0f, 8.0f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(CGAS_ED_LOC("Hero_ModeFullGAS", "FullGAS"))
								.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
								.ColorAndOpacity(bIsFull ? FLinearColor(0.85f, 0.95f, 1.0f, 1.0f) : FLinearColor(0.75f, 0.75f, 0.75f, 1.0f))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(SBorder)
								.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
								.BorderBackgroundColor(bIsFull ? FLinearColor(0.08f, 0.32f, 0.16f, 0.85f) : FLinearColor(0.25f, 0.25f, 0.25f, 0.7f))
								.Padding(FMargin(6.0f, 2.0f))
								[
									SNew(STextBlock)
									.Text(bIsFull ? CGAS_ED_LOC("Mode_Active", "✓ Active") : CGAS_ED_LOC("Mode_SwitchPrompt", "Click to Switch"))
									.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
									.ColorAndOpacity(bIsFull ? FLinearColor(0.35f, 0.95f, 0.55f, 1.0f) : FSlateColor::UseSubduedForeground())
								]
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 4.0f, 0.0f, 8.0f))
						[
							SNew(STextBlock)
							.Text(CGAS_ED_LOC("Overview_FullGAS_CardDesc", "Uses full AbilitySystemComponent (ASC), replicated attribute sets (Vital, Resource, Combat, Movement), and startup abilities. Designed for players and combat NPCs."))
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.AutoWrapText(true)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SButton)
							.ButtonStyle(&FAppStyle::Get(), bIsFull ? TEXT("SimpleButton") : TEXT("PrimaryButton"))
							.IsEnabled(!bIsFull)
							.ContentPadding(FMargin(6.0f, 4.0f))
							.HAlign(HAlign_Center)
							.OnClicked_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
								return Pinned.IsValid() ? Pinned->HandleModeCardClicked(ECGAS_CharacterRuntimeMode::FullGAS) : FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Text(bIsFull ? CGAS_ED_LOC("Mode_CurrentlyActive", "Currently Active") : CGAS_ED_LOC("Mode_SwitchToFull", "Switch to FullGAS"))
							]
						]
					]
				]
				// SimulatedNPC 卡片
				+ SHorizontalBox::Slot()
				.FillWidth(0.5f)
				.Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
					.BorderBackgroundColor(!bIsFull ? FLinearColor(0.08f, 0.42f, 0.32f, 0.95f) : FLinearColor(0.18f, 0.18f, 0.18f, 0.75f))
					.Padding(FMargin(10.0f, 8.0f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.VAlign(VAlign_Center)
							[
								SNew(STextBlock)
								.Text(CGAS_ED_LOC("Hero_ModeSimulatedNPC", "SimulatedNPC"))
								.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
								.ColorAndOpacity(!bIsFull ? FLinearColor(0.55f, 0.98f, 0.82f, 1.0f) : FLinearColor(0.75f, 0.75f, 0.75f, 1.0f))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								SNew(SBorder)
								.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
								.BorderBackgroundColor(!bIsFull ? FLinearColor(0.08f, 0.32f, 0.16f, 0.85f) : FLinearColor(0.25f, 0.25f, 0.25f, 0.7f))
								.Padding(FMargin(6.0f, 2.0f))
								[
									SNew(STextBlock)
									.Text(!bIsFull ? CGAS_ED_LOC("Mode_Active", "✓ Active") : CGAS_ED_LOC("Mode_SwitchPrompt", "Click to Switch"))
									.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
									.ColorAndOpacity(!bIsFull ? FLinearColor(0.35f, 0.95f, 0.55f, 1.0f) : FSlateColor::UseSubduedForeground())
								]
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 4.0f, 0.0f, 8.0f))
						[
							SNew(STextBlock)
							.Text(CGAS_ED_LOC("Overview_SimGAS_CardDesc", "Uses compact 64-bit bitmap tags and server-side decay simulation. Extremely lightweight (~4 B/s network replication). Designed for ambient and life-simulation NPCs."))
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.AutoWrapText(true)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SButton)
							.ButtonStyle(&FAppStyle::Get(), !bIsFull ? TEXT("SimpleButton") : TEXT("PrimaryButton"))
							.IsEnabled(bIsFull)
							.ContentPadding(FMargin(6.0f, 4.0f))
							.HAlign(HAlign_Center)
							.OnClicked_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
								return Pinned.IsValid() ? Pinned->HandleModeCardClicked(ECGAS_CharacterRuntimeMode::SimulatedNPC) : FReply::Handled();
							})
							[
								SNew(STextBlock)
								.Text(!bIsFull ? CGAS_ED_LOC("Mode_CurrentlyActive", "Currently Active") : CGAS_ED_LOC("Mode_SwitchToSim", "Switch to SimulatedNPC"))
							]
						]
					]
				]
			]
		];
}

FReply SCGAS_CharacterWorkbench::AddCoreAttributeGroup(
	const bool bHealth,
	const bool bStamina)
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return FReply::Handled();

	const FScopedTransaction Transaction(
		LOCTEXT("AddCoreAttributesTransaction", "Add CoreGAS Initial Attributes"));
	Info->Modify();

	UCGAS_FullProfile* FullProfile = CGAS_Workbench::ResolveEditableFullProfile(Info);
	if (!FullProfile) return FReply::Handled();
	FullProfile->Modify();

	auto AddAttribute = [FullProfile](const FGameplayAttribute& Attribute)
	{
		const bool bExists = FullProfile->InitialAttributeOverrides.ContainsByPredicate(
			[&Attribute](const FCGAS_InitialAttributeOverride& Entry)
			{
				return Entry.Attribute == Attribute;
			});
		if (!bExists)
		{
			FCGAS_InitialAttributeOverride& Entry =
				FullProfile->InitialAttributeOverrides.AddDefaulted_GetRef();
			Entry.Attribute = Attribute;
			Entry.InitialValue = FScalableFloat(100.f);
		}
	};

	if (bHealth)
	{
		AddAttribute(UCGAS_VitalSet::GetMaxHealthAttribute());
		AddAttribute(UCGAS_VitalSet::GetHealthAttribute());
	}
	if (bStamina)
	{
		AddAttribute(UCGAS_ResourceSet::GetMaxStaminaAttribute());
		AddAttribute(UCGAS_ResourceSet::GetStaminaAttribute());
	}

	FullProfile->PostEditChange();
	Info->PostEditChange();
	Info->MarkPackageDirty();

	bPreviewInitialized = false;
	if (CharacterViewport.IsValid()) CharacterViewport->RefreshPreview();
	ForceRefreshActiveDetailsViews();
	RefreshNavigationItems(false);
	RefreshValidation();
	return FReply::Handled();
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildGASAttributesSection()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNew(STextBlock).Text(CGAS_ED_LOC("Status_Invalid", "Invalid Asset"));

	UCGAS_FullProfile* FullProfile = CGAS_Workbench::FindExistingFullProfileForEdit(Info);
	if (!FullProfile)
	{
		return BuildMissingProfilePlaceholder(true, Info->GetRuntimeMode() == ECGAS_CharacterRuntimeMode::SimulatedNPC);
	}
	TrackEditingObject(FullProfile);

	TSharedRef<SVerticalBox> VBox = SNew(SVerticalBox);

	// 1. 板块横幅卡片
	VBox->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
	[
		BuildSectionHeaderBanner(
			TEXT("GASAttributes"),
			CGAS_ED_LOC("Section_GASAttributes_Title", "GAS ATTRIBUTES"),
			CGAS_ED_LOC("Section_GASAttributes_Desc", "Core AttributeSet specification, default GE, and designer-authored base value overrides."))
	];

	// 2. 常用属性快捷追加工具条卡片
	VBox->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(12.0f, 8.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush(TEXT("Icons.PlusCircle")))
					.DesiredSizeOverride(FVector2D(13.0f, 13.0f))
					.ColorAndOpacity(FLinearColor(0.25f, 0.85f, 0.45f, 1.0f))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("QuickAddAttrsHeader", "常用角色初始属性快捷追加（仅补齐缺失项，不覆盖已有值）："))
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SWrapBox)
				.UseAllottedSize(true)
				+ SWrapBox::Slot()
				.Padding(FMargin(0.0f, 0.0f, 8.0f, 4.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
					.ContentPadding(FMargin(8.0f, 6.0f))
					.OnClicked(this, &SCGAS_CharacterWorkbench::AddCoreAttributeGroup, true, false)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
						[
							SNew(SImage)
							.Image(FAppStyle::GetBrush(TEXT("Icons.PlusCircle")))
							.DesiredSizeOverride(FVector2D(12.0f, 12.0f))
							.ColorAndOpacity(FLinearColor(0.35f, 0.85f, 1.0f, 1.0f))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock).Text(LOCTEXT("AddHealth", "＋ 生命值 (MaxHealth / Health)"))
						]
					]
				]
				+ SWrapBox::Slot()
				.Padding(FMargin(0.0f, 0.0f, 8.0f, 4.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
					.ContentPadding(FMargin(8.0f, 6.0f))
					.OnClicked(this, &SCGAS_CharacterWorkbench::AddCoreAttributeGroup, false, true)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
						[
							SNew(SImage)
							.Image(FAppStyle::GetBrush(TEXT("Icons.PlusCircle")))
							.DesiredSizeOverride(FVector2D(12.0f, 12.0f))
							.ColorAndOpacity(FLinearColor(0.35f, 0.85f, 1.0f, 1.0f))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock).Text(LOCTEXT("AddStamina", "＋ 耐力 (MaxStamina / Stamina)"))
						]
					]
				]
				+ SWrapBox::Slot()
				.Padding(FMargin(0.0f, 0.0f, 8.0f, 4.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
					.ContentPadding(FMargin(8.0f, 6.0f))
					.OnClicked(this, &SCGAS_CharacterWorkbench::AddCoreAttributeGroup, true, true)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
						[
							SNew(SImage)
							.Image(FAppStyle::GetBrush(TEXT("Icons.PlusCircle")))
							.DesiredSizeOverride(FVector2D(12.0f, 12.0f))
							.ColorAndOpacity(FLinearColor(0.35f, 0.85f, 1.0f, 1.0f))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock).Text(LOCTEXT("AddAllCore", "＋ 全部 CoreGAS 核心属性"))
						]
					]
				]
			]
		]
	];

	// 3. 属性详情编辑区 (直接绑定 FullProfile，包含属性集拆分列表)
	TSharedRef<IDetailsView> Details = CreateFilteredDetailsView(
		FullProfile,
		{ TEXT("AttributeSets"), TEXT("DefaultAttributes"), TEXT("InitialAttributeOverrides") });

	Details->OnFinishedChangingProperties().AddSP(this, &SCGAS_CharacterWorkbench::HandleProfilePropertyChanged);

	VBox->AddSlot()
	.FillHeight(1.0f)
	[
		Details
	];

	return VBox;
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildAbilitiesSection()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNew(STextBlock).Text(CGAS_ED_LOC("Status_Invalid", "Invalid Asset"));

	UCGAS_FullProfile* FullProfile = CGAS_Workbench::FindExistingFullProfileForEdit(Info);
	if (!FullProfile)
	{
		return BuildMissingProfilePlaceholder(true, Info->GetRuntimeMode() == ECGAS_CharacterRuntimeMode::SimulatedNPC);
	}
	TrackEditingObject(FullProfile);

	TSharedRef<SVerticalBox> VBox = SNew(SVerticalBox);

	// 1. 板块横幅卡片
	VBox->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
	[
		BuildSectionHeaderBanner(
			TEXT("Abilities"),
			CGAS_ED_LOC("Section_Abilities_Title", "STARTUP ABILITIES"),
			CGAS_ED_LOC("Section_Abilities_Desc", "GameplayAbilities granted automatically upon character initialization."))
	];

	// 2. 能力详情编辑区 (直接绑定 FullProfile)
	TSharedRef<IDetailsView> Details = CreateFilteredDetailsView(
		FullProfile,
		{ TEXT("DefaultAbilities") });

	Details->OnFinishedChangingProperties().AddSP(this, &SCGAS_CharacterWorkbench::HandleProfilePropertyChanged);

	VBox->AddSlot()
	.FillHeight(1.0f)
	[
		Details
	];

	return VBox;
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildSimStatsSection()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNew(STextBlock).Text(CGAS_ED_LOC("Status_Invalid", "Invalid Asset"));

	UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
	if (!SimProfile) return BuildMissingProfilePlaceholder(false, false);
	TrackEditingObject(SimProfile);

	USGAS_StatRegistry* Registry = Info->ResolveSimStatRegistry();
	BoundSharedStatRegistry = Registry;
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());

	TSharedRef<SVerticalBox> Root = SNew(SVerticalBox);

	// 1. 板块横幅卡片
	Root->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
	[
		BuildSectionHeaderBanner(
			TEXT("SimStats"),
			CGAS_ED_LOC("Section_SimStats_Title", "SIMULATION STATS"),
			CGAS_ED_LOC("Section_SimStats_Desc", "StatRegistry definition and per-character initial value overrides for simulated NPCs."))
	];

	// 2. 上半部分：角色个体覆盖卡片 (直接绑定 SimProfile)
	TSharedRef<IDetailsView> SimProfileDetails = CreateFilteredDetailsView(
		SimProfile,
		{ TEXT("StatRegistryOverride"), TEXT("InitialStatOverrides"), TEXT("bAutoSimulate"), TEXT("bSupportsPromotionToFullGAS") });

	SimProfileDetails->OnFinishedChangingProperties().AddSP(this, &SCGAS_CharacterWorkbench::HandleProfilePropertyChanged);

	Root->AddSlot()
	.FillHeight(0.45f)
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(10.0f, 8.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
			[
				SNew(STextBlock)
				.Text_Lambda([]()
				{
					return CGAS_ED_LOC("SimStats_PerChar_Title", "[Per-Character] NPC Initial Overrides & Simulation Settings:");
				})
				.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
				.ColorAndOpacity(FLinearColor(0.35f, 0.75f, 1.0f, 1.0f))
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SimProfileDetails
			]
		]
	];

	// 3. 下半部分：共享属性表（支持动态切换 StatRegistryOverride 原位重绑，且仅在真正修改后才加入保存列表）
	TSharedRef<IDetailsView> SharedRegistryDetails = CreateFilteredDetailsView(Registry, { TEXT("IdStatConfigs"), TEXT("StatConfigs") });
	SharedRegistryDetails->OnFinishedChangingProperties().AddSP(this, &SCGAS_CharacterWorkbench::HandleSharedStatRegistryPropertyChanged);
	SharedStatRegistryDetailsView = SharedRegistryDetails;

	Root->AddSlot()
	.FillHeight(0.55f)
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(10.0f, 8.0f))
		.Visibility_Lambda([WeakSelf]()
		{
			const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
			return (Pinned.IsValid() && Pinned->BoundSharedStatRegistry.IsValid()) ? EVisibility::Visible : EVisibility::Collapsed;
		})
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
			[
				SNew(STextBlock)
				.Text_Lambda([]()
				{
					return CGAS_ED_LOC("SimStats_Shared_Title", "[Shared Registry] Global Defaults, Max Values & Decay Rates (Stat Registry):");
				})
				.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
				.ColorAndOpacity(FLinearColor(0.25f, 0.85f, 0.45f, 1.0f))
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SharedRegistryDetails
			]
		]
	];

	Root->AddSlot()
	.AutoHeight()
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.BorderBackgroundColor(FLinearColor(0.45f, 0.15f, 0.05f, 0.85f))
		.Padding(12.0f)
		.Visibility_Lambda([WeakSelf]()
		{
			const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
			return (!Pinned.IsValid() || !Pinned->BoundSharedStatRegistry.IsValid()) ? EVisibility::Visible : EVisibility::Collapsed;
		})
		[
			SNew(STextBlock)
			.Text(CGAS_ED_LOC("SimStats_Registry_Missing", "⚠️ Notice: No StatRegistry override specified. Using Project Settings default."))
			.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
			.ColorAndOpacity(FLinearColor(1.0f, 0.65f, 0.35f, 1.0f))
			.AutoWrapText(true)
		]
	];

	return Root;
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildSimTagsSection()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNew(STextBlock).Text(CGAS_ED_LOC("Status_Invalid", "Invalid Asset"));

	UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
	if (!SimProfile) return BuildMissingProfilePlaceholder(false, false);
	TrackEditingObject(SimProfile);

	const UCGAS_DeveloperSettings* Settings = GetDefault<UCGAS_DeveloperSettings>();
	USGAS_TagRegistry* Registry = Settings ? Settings->LoadDefaultSimTagRegistry() : nullptr;
	const int32 MappedCount = Registry ? Registry->GetMappedTagCount() : 0;

	TSharedRef<IDetailsView> Details = CreateFilteredDetailsView(
		SimProfile,
		{ TEXT("InitialTags"), TEXT("ThresholdRuleSets") });

	Details->OnFinishedChangingProperties().AddSP(this, &SCGAS_CharacterWorkbench::HandleProfilePropertyChanged);

	return SNew(SVerticalBox)
		// 1. 板块横幅卡片
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
		[
			BuildSectionHeaderBanner(
				TEXT("SimTags"),
				CGAS_ED_LOC("Section_SimTags_Title", "SIMULATION TAGS"),
				CGAS_ED_LOC("Section_SimTags_Desc", "Compact 64-bit bitmap tags for lightweight NPC states and network replication."))
		]
		// 2. 自动位图映射监控卡片
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
			.Padding(FMargin(12.0f, 8.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush(TEXT("Icons.Server")))
					.DesiredSizeOverride(FVector2D(16.0f, 16.0f))
					.ColorAndOpacity(Registry ? FLinearColor(0.25f, 0.85f, 0.45f, 1.0f) : FLinearColor(1.0f, 0.5f, 0.2f, 1.0f))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text(CGAS_ED_LOC("SimTags_Bitmap_Status", "64-Bit Network Bitmap Status"))
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
						.ColorAndOpacity(FLinearColor(0.92f, 0.95f, 1.0f, 1.0f))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
					[
						SNew(STextBlock)
						.Text(Registry
							? FText::Format(CGAS_ED_LOC("SimTags_Bitmap_Info", "Configured {0} of 64 bits in the registry. Unmapped tags will not replicate over the network."), FText::AsNumber(MappedCount))
							: CGAS_ED_LOC("Status_Incomplete", "Incomplete"))
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
					.BorderBackgroundColor(Registry ? FLinearColor(0.08f, 0.32f, 0.16f, 0.85f) : FLinearColor(0.45f, 0.15f, 0.05f, 0.85f))
					.Padding(FMargin(8.0f, 3.0f))
					[
						SNew(STextBlock)
						.Text(Registry ? FText::Format(INVTEXT("{0} / 64 BITS"), FText::AsNumber(MappedCount)) : INVTEXT("MISSING"))
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
						.ColorAndOpacity(Registry ? FLinearColor(0.35f, 0.95f, 0.55f) : FLinearColor(1.0f, 0.65f, 0.35f))
					]
				]
			]
		]
		// 3. 属性详情编辑区 (直接绑定 SimProfile)
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			Details
		];
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildAdvancedSection()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNew(STextBlock).Text(CGAS_ED_LOC("Status_Invalid", "Invalid Asset"));

	const ECGAS_CharacterRuntimeMode Mode = Info->GetRuntimeMode();
	const bool bIsFull = (Mode == ECGAS_CharacterRuntimeMode::FullGAS);

	const UCGAS_DeveloperSettings* Settings = GetDefault<UCGAS_DeveloperSettings>();
	const USGAS_TagRegistry* TagRegistry = Settings ? Settings->LoadDefaultSimTagRegistry() : nullptr;

	TSharedRef<SVerticalBox> VBox = SNew(SVerticalBox);

	// 1. 板块横幅卡片
	VBox->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
	[
		BuildSectionHeaderBanner(
			TEXT("Advanced"),
			CGAS_ED_LOC("Section_System_Title", "SYSTEM & DIAGNOSTICS"),
			CGAS_ED_LOC("Section_System_Desc", "Network replication architecture, bandwidth evaluation, and asset status."))
	];

	// 2. FullGAS 或开启晋升的 SimNPC：网络复制模式配置卡片（只读查找不静默写资产，并绑定变更回调）
	if (UCGAS_FullProfile* FullProfile = CGAS_Workbench::FindExistingFullProfileForEdit(Info))
	{
		TrackEditingObject(FullProfile);
		TSharedRef<IDetailsView> ReplicationDetails = CreateFilteredDetailsView(FullProfile, { TEXT("ReplicationMode") });
		ReplicationDetails->OnFinishedChangingProperties().AddSP(this, &SCGAS_CharacterWorkbench::HandleProfilePropertyChanged);

		VBox->AddSlot()
		.AutoHeight()
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
			.Padding(FMargin(14.0f, 10.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
				[
					SNew(STextBlock)
					.Text(CGAS_ED_LOC("System_ReplicationSettings", "GAS Replication Mode (FullProfile)"))
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(FLinearColor(0.92f, 0.95f, 1.0f, 1.0f))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					ReplicationDetails
				]
			]
		];
	}

	// 3. 系统信息卡片仪表盘
	const FString PathName = Info->GetPathName();
	const FString PrimaryIdStr = Info->GetPrimaryAssetId().ToString();
	const int32 MappedBits = TagRegistry ? TagRegistry->GetMappedTagCount() : 0;
	FText TopologyText;
	if (bIsFull)
	{
		TopologyText = FCGAS_EditorLoc::Format(
			FName(TEXT("Topology_FullGAS")),
			INVTEXT("• Asset Path: {0}\n• Primary Asset ID: {1}\n• Polymorphic Profile: UCGAS_FullProfile (Schema V4)\n\n[FullGAS Architecture Topology]\n• Attribute Sets: Vital, Resource, Combat, Movement, and Meta sets modularly granted.\n• Base GE & Overrides: DefaultAttributes sets baseline; InitialAttributeOverrides customizes per-character values.\n• Granted Abilities: DefaultAbilities registered to ASC with input bindings.\n• Network Cost: Mixed replication mode (~100 B/s per actor), with Minimal mode available for combat NPCs."),
			FText::FromString(PathName),
			FText::FromString(PrimaryIdStr));
	}
	else
	{
		TopologyText = FCGAS_EditorLoc::Format(
			FName(TEXT("Topology_SimGAS")),
			INVTEXT("• Asset Path: {0}\n• Primary Asset ID: {1}\n• Polymorphic Profile: UCGAS_SimProfile (Schema V4)\n\n[SimGAS Architecture Topology]\n• Shared Registry: StatRegistry provides shared metadata and base decay rates.\n• 64-Bit Bitmap: Runtime auto-compressed bitmap ({2} / 64 bits mapped), synchronizing only 64-bit mask.\n• Server Simulation: Time-sliced sub-stepped decay in USGAS_SimulationSubsystem (~4 B/s bandwidth).\n• Rule Engine: Threshold state changes, rate modifiers, global factors, and event impulses."),
			FText::FromString(PathName),
			FText::FromString(PrimaryIdStr),
			FText::AsNumber(MappedBits));
	}

	VBox->AddSlot()
	.AutoHeight()
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(14.0f, 12.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush(TEXT("Icons.Details")))
					.DesiredSizeOverride(FVector2D(14.0f, 14.0f))
					.ColorAndOpacity(FLinearColor(0.35f, 0.75f, 1.0f, 1.0f))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(CGAS_ED_LOC("System_AssetCard_Title", "Asset Information & Architecture"))
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(FLinearColor(0.92f, 0.95f, 1.0f, 1.0f))
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(TopologyText)
				.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.AutoWrapText(true)
			]
		]
	];

	return VBox;
}

void SCGAS_CharacterWorkbench::TrackEditingObject(UObject* Object) const
{
	if (const TSharedPtr<FCGAS_CharacterClassInfoEditorToolkit> Toolkit = EditorToolkit.Pin())
	{
		Toolkit->TrackEditingObject(Object);
	}
}

void SCGAS_CharacterWorkbench::UntrackEditingObject(UObject* Object) const
{
	if (const TSharedPtr<FCGAS_CharacterClassInfoEditorToolkit> Toolkit = EditorToolkit.Pin())
	{
		Toolkit->UntrackEditingObject(Object);
	}
}

void SCGAS_CharacterWorkbench::EnsurePreviewInitialized()
{
	if (bPreviewInitialized) return;

	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return;

	const UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
	if (!SimProfile) return;

	const USGAS_StatRegistry* StatRegistry = Info->ResolveSimStatRegistry();
	const UCGAS_DeveloperSettings* Settings = GetDefault<UCGAS_DeveloperSettings>();
	const USGAS_TagRegistry* TagRegistry = Settings ? Settings->LoadDefaultSimTagRegistry() : nullptr;

	PreviewInitialState = FSGAS_SimSnapshot();
	PreviewInitialState.Timestamp = 0.0f;

	if (StatRegistry)
	{
		for (const TPair<ESGAS_Stat, FSGAS_StatConfig>& Pair : StatRegistry->StatConfigs)
		{
			PreviewInitialState.Stats.SetStat(Pair.Key, Pair.Value.DefaultValue);
		}
		for (const TPair<FSGAS_StatId, FSGAS_StatConfig>& Pair : StatRegistry->IdStatConfigs)
		{
			uint8 SlotIndex = static_cast<uint8>(INDEX_NONE);
			if (StatRegistry->TryGetSlotIndex(Pair.Key, SlotIndex) && SlotIndex < FSGAS_RuntimeStats::NumStats)
			{
				PreviewInitialState.Stats.SetStatBySlot(SlotIndex, Pair.Value.DefaultValue);
			}
		}
	}

	for (const TPair<FSGAS_StatId, uint8>& OverridePair : SimProfile->InitialStatOverrides)
	{
		const ESGAS_Stat Stat = OverridePair.Key.ToLegacyEnum();
		if (Stat != ESGAS_Stat::MAX_STATS)
		{
			PreviewInitialState.Stats.SetStat(Stat, OverridePair.Value);
		}
		else if (StatRegistry)
		{
			uint8 SlotIndex = static_cast<uint8>(INDEX_NONE);
			if (StatRegistry->TryGetSlotIndex(OverridePair.Key, SlotIndex) && SlotIndex < FSGAS_RuntimeStats::NumStats)
			{
				PreviewInitialState.Stats.SetStatBySlot(SlotIndex, OverridePair.Value);
			}
		}
	}

	if (TagRegistry)
	{
		for (const FGameplayTag& InitialTag : SimProfile->InitialTags)
		{
			const int32 Bit = TagRegistry->GetBitIndex(InitialTag);
			if (Bit >= 0)
			{
				PreviewInitialState.TagMask.Set(static_cast<uint8>(Bit));
			}
		}
	}

	PreviewCurrentState = PreviewInitialState;
	PreviewAccumulatedTime = 0.0f;
	PreviewGlobalFactor = 1.0f;
	PreviewEventHistory.Reset();
	PreviewEventHistory.Add(TEXT("[T=0.0s] 初始模拟状态载入就绪"));
	bPreviewInitialized = true;
}

FReply SCGAS_CharacterWorkbench::HandleSimAdvanceClicked(float Seconds)
{
	EnsurePreviewInitialized();

	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return FReply::Handled();

	const UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
	if (!SimProfile) return FReply::Handled();

	const USGAS_StatRegistry* StatRegistry = Info->ResolveSimStatRegistry();
	const UCGAS_DeveloperSettings* Settings = GetDefault<UCGAS_DeveloperSettings>();
	const USGAS_TagRegistry* TagRegistry = Settings ? Settings->LoadDefaultSimTagRegistry() : nullptr;

	TArray<TObjectPtr<USGAS_StatThresholdRuleSet>> LoadedRuleSets;
	for (const TSoftObjectPtr<USGAS_StatThresholdRuleSet>& RuleSetPtr : SimProfile->ThresholdRuleSets)
	{
		if (USGAS_StatThresholdRuleSet* Loaded = RuleSetPtr.LoadSynchronous())
		{
			LoadedRuleSets.Add(Loaded);
		}
	}

	const FSGAS_SimTrajectory Trajectory = FSGAS_SimCore::Simulate(
		PreviewCurrentState,
		Seconds,
		0.1f,
		StatRegistry,
		LoadedRuleSets,
		TagRegistry,
		PreviewGlobalFactor);

	if (Trajectory.Snapshots.Num() > 0)
	{
		for (const FSGAS_SimSnapshot& Snap : Trajectory.Snapshots)
		{
			for (const FString& Evt : Snap.TransitionEvents)
			{
				PreviewEventHistory.Add(Evt);
			}
		}
		PreviewCurrentState = Trajectory.Snapshots.Last();
		PreviewAccumulatedTime += Seconds;
		PreviewCurrentState.Timestamp = PreviewAccumulatedTime;
	}

	RefreshNavigationItems(false);
	RequestDeferredShowSelectedSection();
	return FReply::Handled();
}

FReply SCGAS_CharacterWorkbench::HandleSimResetClicked()
{
	bPreviewInitialized = false;
	EnsurePreviewInitialized();
	RefreshNavigationItems(false);
	RequestDeferredShowSelectedSection();
	return FReply::Handled();
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildSimPreviewSection()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return SNew(STextBlock).Text(CGAS_ED_LOC("Status_Invalid", "Invalid Asset"));

	UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
	if (!SimProfile) return BuildMissingProfilePlaceholder(false, false);
	TrackEditingObject(SimProfile);

	EnsurePreviewInitialized();

	const USGAS_StatRegistry* StatRegistry = Info->ResolveSimStatRegistry();
	const UCGAS_DeveloperSettings* Settings = GetDefault<UCGAS_DeveloperSettings>();
	const USGAS_TagRegistry* TagRegistry = Settings ? Settings->LoadDefaultSimTagRegistry() : nullptr;

	TSharedRef<SVerticalBox> Root = SNew(SVerticalBox);

	// 1. 板块横幅卡片
	Root->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
	[
		BuildSectionHeaderBanner(
			TEXT("SimPreview"),
			CGAS_ED_LOC("Section_SimPreview_Title", "SIMULATION PREVIEW & TRAJECTORY"),
			CGAS_ED_LOC("Section_SimPreview_Desc", "Offline pure simulation step-through, fast-forwarding, and event timeline."))
	];

	// 2. 控制工具栏 (Toolbar Card)
	Root->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(12.0f, 10.0f))
		[
			SNew(SHorizontalBox)
			// 累计推演时长显示
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(0.0f, 0.0f, 16.0f, 0.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
				[
					SNew(STextBlock)
					.Text(CGAS_ED_LOC("Sandbox_AccumulatedTime_Label", "⏱ Elapsed Sim Time:"))
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(FLinearColor(0.85f, 0.9f, 1.0f, 1.0f))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
					.Padding(FMargin(8.0f, 3.0f))
					[
						SNew(STextBlock)
						.Text(FCGAS_EditorLoc::Format(FName(TEXT("Sandbox_AccumulatedTime_Format")), INVTEXT("+{0} s"), FText::AsNumber(PreviewAccumulatedTime)))
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
						.ColorAndOpacity(FLinearColor(0.25f, 0.85f, 1.0f, 1.0f))
					]
				]
			]
			// 快捷推演按钮组
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
					.Text(INVTEXT("+10s"))
					.ToolTipText(CGAS_ED_TIP("Sandbox_Btn_10s_Tip", "Fast-forward simulation by 10s"))
					.OnClicked(this, &SCGAS_CharacterWorkbench::HandleSimAdvanceClicked, 10.0f)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
					.Text(INVTEXT("+30s"))
					.ToolTipText(CGAS_ED_TIP("Sandbox_Btn_30s_Tip", "Fast-forward simulation by 30s"))
					.OnClicked(this, &SCGAS_CharacterWorkbench::HandleSimAdvanceClicked, 30.0f)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
					.Text(INVTEXT("+60s (1m)"))
					.ToolTipText(CGAS_ED_TIP("Sandbox_Btn_60s_Tip", "Fast-forward simulation by 60s (1m)"))
					.OnClicked(this, &SCGAS_CharacterWorkbench::HandleSimAdvanceClicked, 60.0f)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(0.0f, 0.0f, 12.0f, 0.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
					.Text(INVTEXT("+300s (5m)"))
					.ToolTipText(CGAS_ED_TIP("Sandbox_Btn_300s_Tip", "Fast-forward simulation by 300s (5m)"))
					.OnClicked(this, &SCGAS_CharacterWorkbench::HandleSimAdvanceClicked, 300.0f)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "Button")
					.Text(CGAS_ED_LOC("Sandbox_Btn_Reset", "↺ Reset to Initial"))
					.ToolTipText(CGAS_ED_TIP("Sandbox_Btn_Reset_Tip", "Clear simulation history and reset to character initial stats and tags"))
					.OnClicked(this, &SCGAS_CharacterWorkbench::HandleSimResetClicked)
				]
			]
		]
	];

	// 3. 主推演看板：左右两栏分割 (SSplitter)
	TSharedRef<SSplitter> Splitter = SNew(SSplitter)
		.Orientation(Orient_Horizontal);

	// 3.1 左栏：当前属性数值看板与活跃状态标签
	TSharedRef<SVerticalBox> LeftBox = SNew(SVerticalBox);

	// 属性看板分组
	LeftBox->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
	[
		SNew(STextBlock)
		.Text(CGAS_ED_LOC("Sandbox_RealTimeStats_Title", "📊 Real-Time Stats"))
		.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
		.ColorAndOpacity(FLinearColor(0.95f, 0.85f, 0.35f, 1.0f))
	];

	// 动态遍历 StatRegistry 中所有已解析属性槽位（含 13..31 自定义 FSGAS_StatId）与角色覆写项，并按各自 MaxValue 显示进度条
	struct FPreviewStatRow
	{
		uint8 Slot = 0;
		FText Name;
		uint8 MaxValue = 255;
	};
	TArray<FPreviewStatRow> StatRows;
	TSet<uint8> SeenSlots;

	if (StatRegistry)
	{
		for (uint8 Slot = 0; Slot < FSGAS_RuntimeStats::NumStats; ++Slot)
		{
			if (const FSGAS_StatConfig* Cfg = StatRegistry->GetConfigBySlot(Slot))
			{
				FText StatName = Cfg->DisplayName;
				if (StatName.IsEmpty())
				{
					if (Cfg->StatId.IsValid()) StatName = FText::FromString(Cfg->StatId.ToString());
					else if (Slot < FSGAS_RuntimeStats::NumLegacyStats) StatName = FText::FromString(UEnum::GetValueAsString(static_cast<ESGAS_Stat>(Slot)));
					else StatName = FText::Format(INVTEXT("Slot {0}"), FText::AsNumber(Slot));
				}
				StatRows.Add({ Slot, StatName, Cfg->MaxValue });
				SeenSlots.Add(Slot);
			}
		}
	}

	for (const TPair<FSGAS_StatId, uint8>& OverridePair : SimProfile->InitialStatOverrides)
	{
		uint8 SlotIndex = static_cast<uint8>(INDEX_NONE);
		if (!StatRegistry || !StatRegistry->TryGetSlotIndex(OverridePair.Key, SlotIndex))
		{
			const ESGAS_Stat LegacyStat = OverridePair.Key.ToLegacyEnum();
			if (LegacyStat != ESGAS_Stat::MAX_STATS) SlotIndex = static_cast<uint8>(LegacyStat);
		}
		if (SlotIndex < FSGAS_RuntimeStats::NumStats && !SeenSlots.Contains(SlotIndex))
		{
			const FText StatName = OverridePair.Key.IsValid()
				? FText::FromString(OverridePair.Key.ToString())
				: FText::Format(INVTEXT("Slot {0}"), FText::AsNumber(SlotIndex));
			StatRows.Add({ SlotIndex, StatName, 255 });
			SeenSlots.Add(SlotIndex);
		}
	}

	if (StatRows.IsEmpty())
	{
		for (uint8 Slot = 0; Slot < FSGAS_RuntimeStats::NumLegacyStats; ++Slot)
		{
			StatRows.Add({ Slot, FText::FromString(UEnum::GetValueAsString(static_cast<ESGAS_Stat>(Slot))), 255 });
		}
	}

	TSharedRef<SScrollBox> StatsScrollBox = SNew(SScrollBox);
	for (const FPreviewStatRow& Row : StatRows)
	{
		const uint8 InitialVal = PreviewInitialState.Stats.GetStatBySlot(Row.Slot);
		const uint8 CurrentVal = PreviewCurrentState.Stats.GetStatBySlot(Row.Slot);
		const int32 Delta = static_cast<int32>(CurrentVal) - static_cast<int32>(InitialVal);
		const uint8 SafeMax = FMath::Max<uint8>(Row.MaxValue, 1);
		const float Pct = FMath::Clamp(static_cast<float>(CurrentVal) / static_cast<float>(SafeMax), 0.0f, 1.0f);

		FLinearColor DeltaColor = FLinearColor(0.7f, 0.7f, 0.7f, 1.0f);
		if (Delta > 0) DeltaColor = FLinearColor(0.35f, 0.9f, 0.45f, 1.0f);
		else if (Delta < 0) DeltaColor = FLinearColor(1.0f, 0.45f, 0.35f, 1.0f);

		FLinearColor BarColor = FLinearColor(0.2f, 0.6f, 0.95f, 1.0f);
		if (Pct < 0.25f) BarColor = FLinearColor(0.95f, 0.3f, 0.25f, 1.0f);
		else if (Pct < 0.5f) BarColor = FLinearColor(0.95f, 0.7f, 0.25f, 1.0f);

		StatsScrollBox->AddSlot()
		.Padding(FMargin(0.0f, 3.0f))
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
			.Padding(FMargin(8.0f, 6.0f))
			[
				SNew(SHorizontalBox)
				// 属性名
				+ SHorizontalBox::Slot()
				.FillWidth(0.30f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(Row.Name)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(FLinearColor::White)
				]
				// 进度条
				+ SHorizontalBox::Slot()
				.FillWidth(0.40f)
				.VAlign(VAlign_Center)
				.Padding(FMargin(6.0f, 0.0f))
				[
					SNew(SProgressBar)
					.Percent(Pct)
					.FillColorAndOpacity(BarColor)
				]
				// 当前值 / 真实上限
				+ SHorizontalBox::Slot()
				.FillWidth(0.18f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::Format(INVTEXT("{0} / {1}"), FText::AsNumber(CurrentVal), FText::AsNumber(Row.MaxValue)))
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
					.ColorAndOpacity(FLinearColor(0.9f, 0.9f, 0.9f, 1.0f))
				]
				// 差值 (Delta)
				+ SHorizontalBox::Slot()
				.FillWidth(0.12f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::Format(INVTEXT("({0}{1})"), Delta > 0 ? INVTEXT("+") : INVTEXT(""), FText::AsNumber(Delta)))
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(DeltaColor)
				]
			]
		];
	}

	LeftBox->AddSlot()
	.FillHeight(1.0f)
	[
		StatsScrollBox
	];

	// 活跃标签看板
	LeftBox->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.0f, 16.0f, 0.0f, 6.0f))
	[
		SNew(STextBlock)
		.Text(CGAS_ED_LOC("Sandbox_ActiveTags_Title", "🏷 Active Status Tags"))
		.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
		.ColorAndOpacity(FLinearColor(0.35f, 0.85f, 1.0f, 1.0f))
	];

	TSharedRef<SWrapBox> TagsWrap = SNew(SWrapBox)
		.UseAllottedSize(true)
		.InnerSlotPadding(FVector2D(6.0f, 6.0f));
	int32 ActiveTagCount = 0;
	if (TagRegistry)
	{
		for (uint8 Bit = 0; Bit < FSGAS_TagMask::MaxBits; ++Bit)
		{
			if (PreviewCurrentState.TagMask.Test(Bit))
			{
				const FGameplayTag ActiveTag = TagRegistry->GetTagByBit(Bit);
				if (ActiveTag.IsValid())
				{
					ActiveTagCount++;
					TagsWrap->AddSlot()
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
						.BorderBackgroundColor(FLinearColor(0.1f, 0.45f, 0.2f, 0.95f))
						.Padding(FMargin(8.0f, 4.0f))
						[
							SNew(STextBlock)
							.Text(FText::FromName(ActiveTag.GetTagName()))
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
							.ColorAndOpacity(FLinearColor::White)
						]
					];
				}
			}
		}
	}

	if (ActiveTagCount == 0)
	{
		TagsWrap->AddSlot()
		[
			SNew(STextBlock)
			.Text(CGAS_ED_LOC("Sandbox_NoActiveTags", "(No active simulation tags)"))
			.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.ItalicFont")))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		];
	}

	LeftBox->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.0f, 4.0f))
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
		.Padding(8.0f)
		[
			TagsWrap
		]
	];

	// 3.2 右栏：时序变迁日志 (Timeline Log)
	TSharedRef<SVerticalBox> RightBox = SNew(SVerticalBox);
	RightBox->AddSlot()
	.AutoHeight()
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
	[
		SNew(STextBlock)
		.Text(CGAS_ED_LOC("Sandbox_TimelineLog_Title", "📜 Timeline Log"))
		.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
		.ColorAndOpacity(FLinearColor(0.35f, 0.9f, 0.65f, 1.0f))
	];

	TSharedRef<SScrollBox> EventScrollBox = SNew(SScrollBox);
	for (int32 i = PreviewEventHistory.Num() - 1; i >= 0; --i)
	{
		EventScrollBox->AddSlot()
		.Padding(FMargin(0.0f, 3.0f))
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
			.Padding(FMargin(6.0f, 4.0f))
			[
				SNew(STextBlock)
				.Text(FText::FromString(PreviewEventHistory[i]))
				.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
				.ColorAndOpacity(i == PreviewEventHistory.Num() - 1 ? FLinearColor(1.0f, 0.95f, 0.5f, 1.0f) : FLinearColor(0.85f, 0.85f, 0.85f, 1.0f))
				.AutoWrapText(true)
			]
		];
	}

	RightBox->AddSlot()
	.FillHeight(1.0f)
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(6.0f)
		[
			EventScrollBox
		]
	];

	// 组装 Splitter
	Splitter->AddSlot()
	.Value(0.58f)
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(10.0f)
		[
			LeftBox
		]
	];

	Splitter->AddSlot()
	.Value(0.42f)
	[
		SNew(SBox)
		.Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
		[
			RightBox
		]
	];

	Root->AddSlot()
	.FillHeight(1.0f)
	[
		Splitter
	];

	return Root;
}

TSharedRef<SWidget> SCGAS_CharacterWorkbench::BuildValidationBanner()
{
	const TWeakPtr<SCGAS_CharacterWorkbench> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterWorkbench>(AsWeak());

	return SAssignNew(ValidationBannerBorder, SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
		.BorderBackgroundColor(FLinearColor(0.06f, 0.24f, 0.12f, 0.85f))
		.Padding(FMargin(12.0f, 6.0f))
		.Visibility(EVisibility::Visible)
		[
			SNew(SVerticalBox)
			// 状态行
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
				[
					SNew(SImage)
					.Image_Lambda([WeakSelf]() -> const FSlateBrush*
					{
						const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
						if (!Pinned.IsValid()) return CGAS_Workbench::GetSafeBrush(TEXT("Icons.Checkmark"));
						if (Pinned->CachedNumErrors > 0) return CGAS_Workbench::GetSafeBrush(TEXT("Icons.Error"));
						if (Pinned->CachedNumWarnings > 0) return CGAS_Workbench::GetSafeBrush(TEXT("Icons.Warning"));
						return CGAS_Workbench::GetSafeBrush(TEXT("Icons.Checkmark"));
					})
					.ColorAndOpacity_Lambda([WeakSelf]()
					{
						const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
						if (!Pinned.IsValid()) return FLinearColor(0.35f, 0.95f, 0.55f, 1.0f);
						if (Pinned->CachedNumErrors > 0) return FLinearColor(1.0f, 0.35f, 0.35f, 1.0f);
						if (Pinned->CachedNumWarnings > 0) return FLinearColor(1.0f, 0.85f, 0.35f, 1.0f);
						return FLinearColor(0.35f, 0.95f, 0.55f, 1.0f);
					})
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SAssignNew(ValidationStatusText, STextBlock)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.Text(CGAS_ED_LOC("Val_StatusInitial", "Asset validation initializing..."))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
					.ToolTipText(CGAS_ED_TIP("Val_Toggle_Tip", "Toggle validation issue details"))
					.OnClicked(this, &SCGAS_CharacterWorkbench::HandleToggleValidationDetails)
					[
						SNew(STextBlock)
						.Text_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin();
							return (Pinned.IsValid() && Pinned->bValidationExpanded)
								? CGAS_ED_LOC("Val_Btn_Collapse", "Collapse Details")
								: CGAS_ED_LOC("Val_Btn_Expand", "Details");
						})
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
					.ToolTipText(CGAS_ED_TIP("Val_Recheck_Tip", "Run asset data validation again"))
					.OnClicked_Lambda([WeakSelf]()
					{
						if (TSharedPtr<SCGAS_CharacterWorkbench> Pinned = WeakSelf.Pin()) Pinned->RefreshValidation();
						return FReply::Handled();
					})
					[
						SNew(SImage)
						.Image(FAppStyle::GetBrush(TEXT("Icons.Refresh")))
					]
				]
			]
			// 详细问题列表 (展开呈现)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f))
			[
				SAssignNew(ValidationIssuesList, SVerticalBox)
			]
		];
}

void SCGAS_CharacterWorkbench::RefreshValidation()
{
	if (!ValidationBannerBorder.IsValid() || !ValidationStatusText.IsValid()) return;

	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info)
	{
		CachedNumErrors = 0;
		CachedNumWarnings = 0;
		ValidationBannerBorder->SetVisibility(EVisibility::Collapsed);
		return;
	}

	FDataValidationContext Context;
	Info->IsDataValid(Context);

	for (const TSharedRef<ICGAS_CharacterEditorSectionProvider>& Provider : ActiveProviders)
	{
		Provider->ValidateSection(Info, Context);
	}

	const TArray<FDataValidationContext::FIssue>& Issues = Context.GetIssues();
	const uint32 NumErrors = Context.GetNumErrors();
	const uint32 NumWarnings = Context.GetNumWarnings();
	CachedNumErrors = static_cast<int32>(NumErrors);
	CachedNumWarnings = static_cast<int32>(NumWarnings);

	ValidationBannerBorder->SetVisibility(EVisibility::Visible);

	if (NumErrors > 0)
	{
		ValidationBannerBorder->SetBorderBackgroundColor(FLinearColor(0.35f, 0.08f, 0.08f, 0.90f));
		ValidationStatusText->SetText(FText::Format(
			CGAS_ED_LOC("Val_StatusErrors", "Validation Failed: {0} Error(s), {1} Warning(s) found"),
			FText::AsNumber(NumErrors),
			FText::AsNumber(NumWarnings)));
		ValidationStatusText->SetColorAndOpacity(FLinearColor(1.0f, 0.45f, 0.45f, 1.0f));
	}
	else if (NumWarnings > 0)
	{
		ValidationBannerBorder->SetBorderBackgroundColor(FLinearColor(0.35f, 0.22f, 0.05f, 0.90f));
		ValidationStatusText->SetText(FText::Format(
			CGAS_ED_LOC("Val_StatusWarnings", "Validation Warning: {0} Potential issue(s) detected"),
			FText::AsNumber(NumWarnings)));
		ValidationStatusText->SetColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.35f, 1.0f));
	}
	else
	{
		ValidationBannerBorder->SetBorderBackgroundColor(FLinearColor(0.06f, 0.24f, 0.12f, 0.85f));
		ValidationStatusText->SetText(CGAS_ED_LOC("Val_StatusPassed", "Asset Valid: Configuration and schema integrity verified"));
		ValidationStatusText->SetColorAndOpacity(FLinearColor(0.45f, 0.95f, 0.65f, 1.0f));
	}

	if (ValidationIssuesList.IsValid())
	{
		ValidationIssuesList->ClearChildren();
		if (bValidationExpanded && Issues.Num() > 0)
		{
			for (const FDataValidationContext::FIssue& Issue : Issues)
			{
				const bool bIsError = (Issue.Severity == EMessageSeverity::Error);
				const FLinearColor IconColor = bIsError ? FLinearColor(1.0f, 0.35f, 0.35f, 1.0f) : FLinearColor(1.0f, 0.85f, 0.35f, 1.0f);
				const FName IconBrush = bIsError ? TEXT("Icons.Error") : TEXT("Icons.Warning");

				ValidationIssuesList->AddSlot()
				.AutoHeight()
				.Padding(FMargin(24.0f, 2.0f, 4.0f, 2.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
					[
						SNew(SImage)
						.Image(CGAS_Workbench::GetSafeBrush(IconBrush))
						.ColorAndOpacity(IconColor)
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(Issue.Message)
						.ColorAndOpacity(FLinearColor(0.9f, 0.9f, 0.9f, 1.0f))
						.AutoWrapText(true)
					]
				];
			}
		}
	}
}

FReply SCGAS_CharacterWorkbench::HandleToggleValidationDetails()
{
	bValidationExpanded = !bValidationExpanded;
	RefreshValidation();
	return FReply::Handled();
}

FReply SCGAS_CharacterWorkbench::HandleOpenDiffViewer()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return FReply::Handled();

	if (!BaselineSnapshot.IsValid())
	{
		BaselineSnapshot.Reset(DuplicateObject<UCGAS_CharacterClassInfo>(Info, GetTransientPackage()));
	}

	SCGAS_ClassInfoDiffViewer::OpenDiffWindow(
		Info,
		BaselineSnapshot.Get(),
		AsShared(),
		FSimpleDelegate::CreateSP(this, &SCGAS_CharacterWorkbench::HandleAcceptBaseline),
		SCGAS_ClassInfoDiffViewer::FOnGetBaselineClassInfo::CreateSP(this, &SCGAS_CharacterWorkbench::GetBaselineSnapshot));

	return FReply::Handled();
}

void SCGAS_CharacterWorkbench::HandleAcceptBaseline()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return;

	BaselineSnapshot.Reset(DuplicateObject<UCGAS_CharacterClassInfo>(Info, GetTransientPackage()));
}

#undef LOCTEXT_NAMESPACE
