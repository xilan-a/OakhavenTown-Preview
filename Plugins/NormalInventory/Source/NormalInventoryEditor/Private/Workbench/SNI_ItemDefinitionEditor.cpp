// Copyright Epic Games, Inc. All Rights Reserved.

#include "Workbench/SNI_ItemDefinitionEditor.h"

#include "AssetToolsModule.h"
#include "ClassViewerModule.h"
#include "ClassViewerFilter.h"
#include "Data/NI_ItemDefinition.h"
#include "DetailsViewArgs.h"
#include "Editor.h"
#include "Factories/DataAssetFactory.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IAssetTools.h"
#include "IDetailsView.h"
#include "Kismet2/SClassPickerDialog.h"
#include "Localization/NI_EditorLoc.h"
#include "Localization/NI_EditorLocTypes.h"
#include "Misc/PackageName.h"
#include "NormalInventoryEditor.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Types/NI_ItemFragment.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Workbench/NI_ItemDefinitionEditorToolkit.h"
#include "Workbench/NI_ItemEditorSectionProvider.h"

#define LOCTEXT_NAMESPACE "SNI_ItemDefinitionEditor"

namespace NI_CustomDA
{
	static FName MakeCustomDASectionId(
		const UClass* AssetClass,
		const FGameplayTag& SlotTag,
		const int32 OccurrenceIndex)
	{
		const FString ClassName = IsValid(AssetClass) ? AssetClass->GetName() : TEXT("InvalidClass");
		FString SectionName = SlotTag.IsValid()
			? FString::Printf(TEXT("CustomDA_%s_%s"), *ClassName, *SlotTag.ToString())
			: FString::Printf(TEXT("CustomDA_%s"), *ClassName);

		if (OccurrenceIndex > 0)
		{
			SectionName += FString::Printf(TEXT("_%d"), OccurrenceIndex);
		}
		return FName(*SectionName);
	}

	class FNI_DataAssetClassFilter final : public IClassViewerFilter
	{
	public:
		TSet<const UClass*> AllowedClasses;
		TSet<const UClass*> DisallowedClasses;

		explicit FNI_DataAssetClassFilter(const TArray<TSubclassOf<UDataAsset>>& InHandledDedicatedClasses)
		{
			AllowedClasses.Add(UDataAsset::StaticClass());
			for (const TSubclassOf<UDataAsset>& HandledClass : InHandledDedicatedClasses)
			{
				if (IsValid(HandledClass.Get())) DisallowedClasses.Add(HandledClass.Get());
			}
		}

		virtual bool IsClassAllowed(
			const FClassViewerInitializationOptions& InInitOptions,
			const UClass* InClass,
			TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
		{
			if (!IsValid(InClass)) return false;
			if (InClass == UDataAsset::StaticClass()) return false;
			if (InClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists | CLASS_HideDropDown)) return false;
			if (!InClass->IsChildOf(UDataAsset::StaticClass())) return false;

			for (const UClass* Disallowed : DisallowedClasses)
			{
				if (IsValid(Disallowed) && InClass->IsChildOf(Disallowed)) return false;
			}
			return true;
		}

		virtual bool IsUnloadedClassAllowed(
			const FClassViewerInitializationOptions& InInitOptions,
			const TSharedRef<const IUnloadedBlueprintData> InUnloadedClassData,
			TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
		{
			if (InFilterFuncs->IfInChildOfClassesSet(AllowedClasses, InUnloadedClassData) == EFilterReturn::Failed) return false;
			if (!DisallowedClasses.IsEmpty()
				&& InFilterFuncs->IfInChildOfClassesSet(DisallowedClasses, InUnloadedClassData) == EFilterReturn::Passed)
			{
				return false;
			}
			return true;
		}
	};

	static void RefreshCachedIconForDataAsset(
		UObject* InObject,
		TWeakObjectPtr<UObject>& InOutSourceAsset,
		FSoftObjectPath& InOutLastAttemptedPath,
		TWeakObjectPtr<UTexture2D>& InOutCachedIcon)
	{
		if (!IsValid(InObject))
		{
			InOutSourceAsset.Reset();
			InOutLastAttemptedPath.Reset();
			InOutCachedIcon.Reset();
			return;
		}

		static const FName IconPropertyNames[] = { TEXT("Icon"), TEXT("IconThumbnail") };
		for (const FName PropName : IconPropertyNames)
		{
			FProperty* Prop = InObject->GetClass()->FindPropertyByName(PropName);
			if (!Prop) continue;

			if (FSoftObjectProperty* SoftProp = CastField<FSoftObjectProperty>(Prop))
			{
				const FSoftObjectPath TargetPath = SoftProp->GetPropertyValue_InContainer(InObject).ToSoftObjectPath();
				if (TargetPath.IsNull()) continue;

				if (InOutSourceAsset.Get() == InObject && InOutLastAttemptedPath == TargetPath)
				{
					if (UTexture2D* InMem = Cast<UTexture2D>(SoftProp->GetObjectPropertyValue_InContainer(InObject)))
					{
						InOutCachedIcon = InMem;
					}
					return;
				}

				InOutSourceAsset = InObject;
				InOutLastAttemptedPath = TargetPath;
				UObject* Resolved = SoftProp->GetObjectPropertyValue_InContainer(InObject);
				if (!Resolved)
				{
					Resolved = SoftProp->LoadObjectPropertyValue(SoftProp->ContainerPtrToValuePtr<void>(InObject));
				}
				InOutCachedIcon = Cast<UTexture2D>(Resolved);
				return;
			}

			if (FObjectProperty* ObjProp = CastField<FObjectProperty>(Prop))
			{
				UObject* Val = ObjProp->GetObjectPropertyValue_InContainer(InObject);
				if (UTexture2D* Tex = Cast<UTexture2D>(Val))
				{
					InOutSourceAsset = InObject;
					InOutLastAttemptedPath.Reset();
					InOutCachedIcon = Tex;
					return;
				}
			}
		}

		InOutSourceAsset = InObject;
		InOutLastAttemptedPath.Reset();
		InOutCachedIcon.Reset();
	}

	static UObject* CreateNewDataAssetForClass(UNI_ItemDefinition* Item, UClass* AssetClass)
	{
		if (!IsValid(Item) || !IsValid(AssetClass)) return nullptr;

		UPackage* Outermost = Item->GetOutermost();
		if (!IsValid(Outermost) || Outermost == GetTransientPackage() || Outermost->HasAnyPackageFlags(PKG_CompiledIn)) return nullptr;

		const FString FullPackageName = Outermost->GetName();
		if (FullPackageName.StartsWith(TEXT("/Engine/Transient"), ESearchCase::IgnoreCase)
			|| !FPackageName::IsValidLongPackageName(FullPackageName))
		{
			return nullptr;
		}

		const FString PackagePath = FPackageName::GetLongPackagePath(FullPackageName);
		if (PackagePath.IsEmpty() || PackagePath.StartsWith(TEXT("/Engine/Transient"), ESearchCase::IgnoreCase)) return nullptr;

		FString CleanClassName = AssetClass->GetName();
		if (CleanClassName.EndsWith(TEXT("_C"))) CleanClassName.LeftChopInline(2);

		const FString BaseName = FString::Printf(TEXT("DA_%s_%s"), *Item->GetName(), *CleanClassName);
		FString UniquePackageName;
		FString UniqueAssetName;
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		AssetTools.CreateUniqueAssetName(PackagePath / BaseName, TEXT(""), UniquePackageName, UniqueAssetName);

		TStrongObjectPtr<UDataAssetFactory> Factory(NewObject<UDataAssetFactory>());
		Factory->DataAssetClass = AssetClass;
		return AssetTools.CreateAsset(UniqueAssetName, PackagePath, AssetClass, Factory.Get());
	}

	class SGenericDataAssetSection final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SGenericDataAssetSection) {}
			SLATE_ARGUMENT(FNI_ItemEditorSectionContext, Context)
			SLATE_ARGUMENT(TWeakObjectPtr<UClass>, AssetClass)
			SLATE_ARGUMENT(FString, CachedClassName)
			SLATE_ARGUMENT(FText, CachedDisplayName)
			SLATE_ARGUMENT(FGameplayTag, SlotTag)
			SLATE_ARGUMENT(int32, EntryIndex)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Context = InArgs._Context;
			AssetClass = InArgs._AssetClass;
			CachedClassName = InArgs._CachedClassName;
			CachedDisplayName = InArgs._CachedDisplayName;
			SlotTag = InArgs._SlotTag;
			EntryIndex = InArgs._EntryIndex;

			Rebuild();
		}

	private:
		static bool IsDetailPropertyVisible(const FPropertyAndParent& PropertyAndParent)
		{
			return FNI_ItemEditorPropertyFilter::IsPropertyVisible(PropertyAndParent);
		}

		bool IsDetailsEditingEnabled() const
		{
			return !Context.bIsReadOnly;
		}

		bool CanModifyAssociation() const
		{
			return !Context.bIsReadOnly && Context.ItemDefinition.IsValid() && IsValid(AssetClass.Get());
		}

		bool HasAssociatedAsset() const
		{
			return IsValid(GetAssociatedAsset());
		}

		bool CanCreateAndLinkAsset() const
		{
			return CanModifyAssociation() && !HasAssociatedAsset();
		}

		UTexture2D* GetCachedIconTexture() const
		{
			return CachedIconTexture.Get();
		}

		FString GetAssociatedAssetPath() const
		{
			UDataAsset* DA = GetAssociatedAsset();
			return IsValid(DA) ? DA->GetPathName() : FString();
		}

		void HandleObjectChanged(const FAssetData& AssetData)
		{
			SetAssociatedAsset(Cast<UDataAsset>(AssetData.GetAsset()));
		}

		void HandleDetailsPropertyChanged(const FPropertyChangedEvent&)
		{
			RefreshCachedIconForDataAsset(GetAssociatedAsset(), LastIconSourceAsset, LastAttemptedIconPath, CachedIconTexture);
			if (Context.RequestRefresh) Context.RequestRefresh();
		}

		FReply OnOpenAssetClicked()
		{
			UDataAsset* CurrentDA = GetAssociatedAsset();
			if (GEditor && IsValid(CurrentDA))
			{
				if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
				{
					AssetEditorSubsystem->OpenEditorForAsset(CurrentDA);
				}
			}
			return FReply::Handled();
		}

		void ScheduleDeferredRebuild()
		{
			if (bPendingDeferredRebuild) return;
			bPendingDeferredRebuild = true;
			RegisterActiveTimer(
				0.0f,
				FWidgetActiveTimerDelegate::CreateSP(this, &SGenericDataAssetSection::HandleDeferredRebuild));
		}

		EActiveTimerReturnType HandleDeferredRebuild(double, float)
		{
			bPendingDeferredRebuild = false;
			Rebuild();
			if (Context.RequestRefresh) Context.RequestRefresh();
			return EActiveTimerReturnType::Stop;
		}

		int32 ResolveValidEntryIndex(const FNI_AssociatedDataAssetsFragment& Fragment) const
		{
			UClass* Cls = AssetClass.Get();
			if (!IsValid(Cls)) return INDEX_NONE;

			if (Fragment.Entries.IsValidIndex(EntryIndex)
				&& Fragment.Entries[EntryIndex].AssetClass.Get() == Cls
				&& Fragment.Entries[EntryIndex].SlotTag == SlotTag)
			{
				return EntryIndex;
			}

			for (int32 Index = 0; Index < Fragment.Entries.Num(); ++Index)
			{
				if (Fragment.Entries[Index].AssetClass.Get() == Cls
					&& Fragment.Entries[Index].SlotTag == SlotTag)
				{
					return Index;
				}
			}
			return INDEX_NONE;
		}

		void Rebuild()
		{
			UNI_ItemDefinition* Item = Context.ItemDefinition.Get();
			UClass* Cls = AssetClass.Get();
			if (!IsValid(Item))
			{
				bShowingDetailsView = false;
				DetailsView.Reset();
				ChildSlot[ SNew(STextBlock).Text(NI_ED_LOC("Status_ItemInvalid", "ItemDefinition is invalid")) ];
				return;
			}
			if (!IsValid(Cls))
			{
				bShowingDetailsView = false;
				DetailsView.Reset();
				ChildSlot[ SNew(STextBlock).Text(NI_ED_LOC("Status_ClassInvalid", "DataAsset class is invalid or unloaded")) ];
				return;
			}

			CachedClassName = Cls->GetName();
			CachedDisplayName = Cls->GetDisplayNameText();

			UDataAsset* CurrentDA = GetAssociatedAsset();
			if (IsValid(CurrentDA) && Context.TrackEditingObject) Context.TrackEditingObject(CurrentDA);
			RefreshCachedIconForDataAsset(CurrentDA, LastIconSourceAsset, LastAttemptedIconPath, CachedIconTexture);

			FDetailsViewArgs Args;
			Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
			Args.bHideSelectionTip = true;
			Args.bShowOptions = false;
			Args.bShowPropertyMatrixButton = false;
			Args.bShowScrollBar = false;
			FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
			DetailsView = PropertyEditor.CreateDetailView(Args);
			DetailsView->SetIsPropertyVisibleDelegate(
				FIsPropertyVisible::CreateStatic(&SGenericDataAssetSection::IsDetailPropertyVisible));
			DetailsView->SetIsPropertyEditingEnabledDelegate(
				FIsPropertyEditingEnabled::CreateSP(this, &SGenericDataAssetSection::IsDetailsEditingEnabled));
			if (IsValid(CurrentDA)) DetailsView->SetObject(CurrentDA);
			DetailsView->OnFinishedChangingProperties().AddSP(
				this, &SGenericDataAssetSection::HandleDetailsPropertyChanged);

			bShowingDetailsView = IsValid(CurrentDA);
			TSharedPtr<SWidget> BodyWidget;
			if (bShowingDetailsView)
			{
				BodyWidget = DetailsView;
			}
			else
			{
				BodyWidget = SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					.Padding(FMargin(24.0f, 36.0f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Center)
						.Padding(0.0f, 0.0f, 0.0f, 12.0f)
						[
							SNew(SImage)
							.Image(FAppStyle::GetBrush(TEXT("Icons.Package")))
							.DesiredSizeOverride(FVector2D(44.0f, 44.0f))
							.ColorAndOpacity(FLinearColor(0.4f, 0.55f, 0.75f, 0.7f))
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Center)
						.Padding(0.0f, 0.0f, 0.0f, 6.0f)
						[
							SNew(STextBlock)
							.Text(NI_ED_LOC("EmptyDA_Title", "No DataAsset Associated"))
							.Font(FAppStyle::GetFontStyle(TEXT("HeadingSmall")))
							.ColorAndOpacity(FLinearColor(0.9f, 0.9f, 0.9f))
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Center)
						.Padding(0.0f, 0.0f, 0.0f, 16.0f)
						[
							SNew(STextBlock)
							.Text(NI_ED_LOC("EmptyDA_Desc", "Select an existing asset above, or click below to create and link one immediately."))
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
							.Text(NI_ED_LOC("Btn_QuickCreateDA", "+ Create & Link DataAsset"))
							.IsEnabled(this, &SGenericDataAssetSection::CanCreateAndLinkAsset)
							.OnClicked(this, &SGenericDataAssetSection::OnCreateAndLinkClicked)
						]
					];
			}

			ChildSlot
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					SNew(SVerticalBox)
					// 资产关联操作卡片 (Asset Association Card)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 10.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
						.Padding(FMargin(10.0f, 8.0f))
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
									NI_ItemEditorUI::MakeIconPreviewWidget(
										TAttribute<UTexture2D*>::CreateSP(this, &SGenericDataAssetSection::GetCachedIconTexture),
										34.0f)
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(0.0f, 0.0f, 8.0f, 0.0f)
								[
									SNew(SBorder)
									.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
									.Padding(FMargin(6.0f, 3.0f))
									[
										SNew(STextBlock)
										.Text(FText::Format(NI_ED_LOC("GenericDALabelFmt", "Link {0}:"), CachedDisplayName))
										.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
									]
								]
								+ SHorizontalBox::Slot()
								.FillWidth(1.0f)
								.VAlign(VAlign_Center)
								[
									SNew(SObjectPropertyEntryBox)
									.AllowedClass(Cls)
									.AllowClear(true)
									.DisplayThumbnail(false)
									.IsEnabled(this, &SGenericDataAssetSection::CanModifyAssociation)
									.ObjectPath(this, &SGenericDataAssetSection::GetAssociatedAssetPath)
									.OnObjectChanged(this, &SGenericDataAssetSection::HandleObjectChanged)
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
									.ButtonStyle(FAppStyle::Get(), IsValid(CurrentDA) ? "SimpleButton" : "PrimaryButton")
									.ContentPadding(FMargin(8.0f, 4.0f))
									.Text(NI_ED_LOC("Btn_CreateAndLinkDA", "Create & Link Asset"))
									.IsEnabled(this, &SGenericDataAssetSection::CanCreateAndLinkAsset)
									.OnClicked(this, &SGenericDataAssetSection::OnCreateAndLinkClicked)
								]
								+ SWrapBox::Slot()
								.Padding(0.0f, 0.0f, 6.0f, 4.0f)
								[
									SNew(SButton)
									.ButtonStyle(FAppStyle::Get(), "SimpleButton")
									.ContentPadding(FMargin(8.0f, 4.0f))
									.Text(NI_ED_LOC("Btn_OpenAsset", "Open in Window"))
									.IsEnabled(this, &SGenericDataAssetSection::HasAssociatedAsset)
									.OnClicked(this, &SGenericDataAssetSection::OnOpenAssetClicked)
								]
								+ SWrapBox::Slot()
								.Padding(0.0f, 0.0f, 6.0f, 4.0f)
								[
									SNew(SButton)
									.ButtonStyle(FAppStyle::Get(), "SimpleButton")
									.ContentPadding(FMargin(8.0f, 4.0f))
									.Text(NI_ED_LOC("Btn_RemoveAssociation", "Remove Association"))
									.IsEnabled(this, &SGenericDataAssetSection::CanModifyAssociation)
									.OnClicked(this, &SGenericDataAssetSection::OnRemoveEntryClicked)
								]
							]
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						BodyWidget.ToSharedRef()
					]
					// 底部充裕留白区域 (Overscroll Spacer)，方便用户向上滑动将下半区字段居中编辑
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBox)
						.HeightOverride(380.0f)
					]
				]
			];
		}

		UDataAsset* GetAssociatedAsset() const
		{
			UNI_ItemDefinition* Item = Context.ItemDefinition.Get();
			if (!IsValid(Item)) return nullptr;
			const FNI_AssociatedDataAssetsFragment* Fragment =
				static_cast<const FNI_AssociatedDataAssetsFragment*>(
					Item->FindDefaultFragmentForEditor(FNI_AssociatedDataAssetsFragment::StaticStruct()));
			if (!Fragment) return nullptr;

			const int32 ValidIndex = ResolveValidEntryIndex(*Fragment);
			if (!Fragment->Entries.IsValidIndex(ValidIndex)) return nullptr;

			const TSoftObjectPtr<UDataAsset>& SoftAsset = Fragment->Entries[ValidIndex].AssociatedAsset;
			const FSoftObjectPath SoftPath = SoftAsset.ToSoftObjectPath();
			if (SoftPath.IsNull())
			{
				CachedAsset.Reset();
				LastAttemptedAssetPath.Reset();
				return nullptr;
			}
			if (UDataAsset* Loaded = SoftAsset.Get())
			{
				CachedAsset = Loaded;
				LastAttemptedAssetPath = SoftPath;
				return Loaded;
			}
			if (LastAttemptedAssetPath != SoftPath)
			{
				LastAttemptedAssetPath = SoftPath;
				CachedAsset = SoftAsset.LoadSynchronous();
				return CachedAsset.Get();
			}
			return CachedAsset.Get();
		}

		void SetAssociatedAsset(UDataAsset* NewAsset)
		{
			if (Context.bIsReadOnly) return;
			UNI_ItemDefinition* Item = Context.ItemDefinition.Get();
			UClass* Cls = AssetClass.Get();
			if (!IsValid(Item) || !IsValid(Cls)) return;
			if (NewAsset && !NewAsset->IsA(Cls)) return;

			const FNI_AssociatedDataAssetsFragment* ConstFragment =
				static_cast<const FNI_AssociatedDataAssetsFragment*>(
					Item->FindDefaultFragmentForEditor(FNI_AssociatedDataAssetsFragment::StaticStruct()));
			if (!ConstFragment) return;

			const int32 ValidIndex = ResolveValidEntryIndex(*ConstFragment);
			if (!ConstFragment->Entries.IsValidIndex(ValidIndex)) return;

			const FSoftObjectPath CurrentPath = ConstFragment->Entries[ValidIndex].AssociatedAsset.ToSoftObjectPath();
			const FSoftObjectPath NewPath(NewAsset);
			if (CurrentPath == NewPath) return;

			UDataAsset* OldAsset = CachedAsset.Get();
			if (!OldAsset) OldAsset = ConstFragment->Entries[ValidIndex].AssociatedAsset.Get();

			{
				const FScopedTransaction Transaction(INVTEXT("Set Associated DataAsset"));
				Item->Modify();
				Item->PreEditChange(nullptr);
				FNI_AssociatedDataAssetsFragment* Fragment =
					static_cast<FNI_AssociatedDataAssetsFragment*>(
						Item->FindOrAddMutableDefaultFragmentForEditor(FNI_AssociatedDataAssetsFragment::StaticStruct()));
				if (Fragment && Fragment->Entries.IsValidIndex(ValidIndex)
					&& Fragment->Entries[ValidIndex].AssetClass.Get() == Cls
					&& Fragment->Entries[ValidIndex].SlotTag == SlotTag)
				{
					Fragment->Entries[ValidIndex].AssociatedAsset = NewAsset;
					EntryIndex = ValidIndex;
				}
				Item->PostEditChange();
				Item->MarkPackageDirty();
			}

			if (IsValid(OldAsset) && OldAsset != NewAsset && Context.UntrackEditingObject)
			{
				UPackage* OldPkg = OldAsset->GetOutermost();
				if (!IsValid(OldPkg) || !OldPkg->IsDirty())
				{
					Context.UntrackEditingObject(OldAsset);
				}
			}

			LastAttemptedAssetPath = NewPath;
			CachedAsset = NewAsset;
			if (IsValid(NewAsset) && Context.TrackEditingObject) Context.TrackEditingObject(NewAsset);
			RefreshCachedIconForDataAsset(NewAsset, LastIconSourceAsset, LastAttemptedIconPath, CachedIconTexture);

			// Never destroy the active SObjectPropertyEntryBox synchronously on its own callback stack.
			if (bShowingDetailsView && IsValid(NewAsset) && DetailsView.IsValid())
			{
				DetailsView->SetObject(NewAsset);
				if (Context.RequestRefresh) Context.RequestRefresh();
			}
			else
			{
				ScheduleDeferredRebuild();
			}
		}

		FReply OnCreateAndLinkClicked()
		{
			if (Context.bIsReadOnly) return FReply::Handled();
			UNI_ItemDefinition* Item = Context.ItemDefinition.Get();
			UClass* Cls = AssetClass.Get();
			if (!IsValid(Item) || !IsValid(Cls)) return FReply::Handled();

			UObject* NewAsset = CreateNewDataAssetForClass(Item, Cls);
			if (UDataAsset* NewDA = Cast<UDataAsset>(NewAsset)) SetAssociatedAsset(NewDA);
			return FReply::Handled();
		}

		FReply OnRemoveEntryClicked()
		{
			if (Context.bIsReadOnly) return FReply::Handled();
			UNI_ItemDefinition* Item = Context.ItemDefinition.Get();
			UClass* Cls = AssetClass.Get();
			if (!IsValid(Item) || !IsValid(Cls)) return FReply::Handled();

			const FNI_AssociatedDataAssetsFragment* ConstFragment =
				static_cast<const FNI_AssociatedDataAssetsFragment*>(
					Item->FindDefaultFragmentForEditor(FNI_AssociatedDataAssetsFragment::StaticStruct()));
			if (!ConstFragment) return FReply::Handled();

			const int32 ValidIndex = ResolveValidEntryIndex(*ConstFragment);
			if (!ConstFragment->Entries.IsValidIndex(ValidIndex)) return FReply::Handled();

			UDataAsset* OldAsset = ConstFragment->Entries[ValidIndex].AssociatedAsset.Get();
			{
				const FScopedTransaction Transaction(INVTEXT("Remove Associated DataAsset Entry"));
				Item->Modify();
				Item->PreEditChange(nullptr);
				FNI_AssociatedDataAssetsFragment* Fragment =
					static_cast<FNI_AssociatedDataAssetsFragment*>(
						Item->FindOrAddMutableDefaultFragmentForEditor(FNI_AssociatedDataAssetsFragment::StaticStruct()));
				if (Fragment && Fragment->Entries.IsValidIndex(ValidIndex)
					&& Fragment->Entries[ValidIndex].AssetClass.Get() == Cls
					&& Fragment->Entries[ValidIndex].SlotTag == SlotTag)
				{
					Fragment->Entries.RemoveAt(ValidIndex);
					if (Fragment->Entries.IsEmpty())
					{
						Item->RemoveDefaultFragmentsForEditor(FNI_AssociatedDataAssetsFragment::StaticStruct());
					}
				}
				Item->PostEditChange();
				Item->MarkPackageDirty();
			}

			if (IsValid(OldAsset) && Context.UntrackEditingObject)
			{
				UPackage* OldPkg = OldAsset->GetOutermost();
				if (!IsValid(OldPkg) || !OldPkg->IsDirty())
				{
					Context.UntrackEditingObject(OldAsset);
				}
			}

			LastAttemptedAssetPath.Reset();
			CachedAsset.Reset();
			CachedIconTexture.Reset();
			LastAttemptedIconPath.Reset();
			LastIconSourceAsset.Reset();

			const FNI_ItemEditorSectionContext LocalContext = Context;
			if (LocalContext.RequestRefresh) LocalContext.RequestRefresh();
			return FReply::Handled();
		}

		FNI_ItemEditorSectionContext Context;
		TWeakObjectPtr<UClass> AssetClass;
		FString CachedClassName;
		FText CachedDisplayName;
		FGameplayTag SlotTag;
		int32 EntryIndex = INDEX_NONE;
		TSharedPtr<IDetailsView> DetailsView;
		bool bShowingDetailsView = false;
		bool bPendingDeferredRebuild = false;
		mutable TWeakObjectPtr<UDataAsset> CachedAsset;
		mutable FSoftObjectPath LastAttemptedAssetPath;
		TWeakObjectPtr<UTexture2D> CachedIconTexture;
		FSoftObjectPath LastAttemptedIconPath;
		TWeakObjectPtr<UObject> LastIconSourceAsset;
	};

	class FGenericDataAssetSectionProvider final : public INI_ItemEditorSectionProvider
	{
	public:
		FGenericDataAssetSectionProvider(
			UNI_ItemDefinition* InItem,
			UClass* InAssetClass,
			const FGameplayTag& InSlotTag,
			const int32 InEntryIndex,
			const FName InSectionId)
			: WeakItem(InItem)
			, AssetClass(InAssetClass)
			, CachedClassName(IsValid(InAssetClass) ? InAssetClass->GetName() : TEXT("InvalidClass"))
			, CachedDisplayName(IsValid(InAssetClass) ? InAssetClass->GetDisplayNameText() : FText::FromString(CachedClassName))
			, SlotTag(InSlotTag)
			, SectionId(InSectionId)
			, EntryIndex(InEntryIndex)
		{
		}

		virtual FName GetSectionId() const override
		{
			return SectionId;
		}

		virtual FText GetDisplayName() const override
		{
			UClass* Cls = AssetClass.Get();
			const FText ClassDisplay = IsValid(Cls) ? Cls->GetDisplayNameText() : CachedDisplayName;
			const FText BaseLabel = FText::Format(NI_ED_LOC("Section_GenericDA_Fmt", "DA: {0}"), ClassDisplay);
			if (SlotTag.IsValid()) return FText::Format(INVTEXT("{0} ({1})"), BaseLabel, FText::FromName(SlotTag.GetTagName()));
			return BaseLabel;
		}

		virtual FText GetDescription() const override
		{
			UClass* Cls = AssetClass.Get();
			const FString ClassName = IsValid(Cls) ? Cls->GetName() : CachedClassName;
			return FText::Format(
				NI_ED_LOC("Section_GenericDA_Desc", "Custom associated DataAsset [{0}]. Create, associate, and edit all parameters of this DataAsset in-place."),
				FText::FromString(ClassName));
		}

		virtual int32 GetSortOrder() const override
		{
			return 500 + EntryIndex;
		}

		virtual FNI_ItemEditorSectionStatus GetStatus(const FNI_ItemEditorSectionContext& Context) const override
		{
			FNI_ItemEditorSectionStatus Status;
			UNI_ItemDefinition* Item = WeakItem.Get();
			if (!IsValid(Item))
			{
				Status.State = ENI_ItemEditorSectionState::Unavailable;
				Status.Summary = NI_ED_LOC("Status_ItemInvalid", "ItemDefinition is invalid");
				return Status;
			}

			UClass* Cls = AssetClass.Get();
			if (!IsValid(Cls))
			{
				Status.State = ENI_ItemEditorSectionState::Unavailable;
				Status.Summary = NI_ED_LOC("Status_ClassInvalid", "DataAsset class is invalid or unloaded");
				return Status;
			}

			const FNI_AssociatedDataAssetsFragment* Fragment =
				static_cast<const FNI_AssociatedDataAssetsFragment*>(
					Item->FindDefaultFragmentForEditor(FNI_AssociatedDataAssetsFragment::StaticStruct()));

			const FNI_AssociatedDataAssetEntry* MatchedEntry = nullptr;
			if (Fragment)
			{
				if (Fragment->Entries.IsValidIndex(EntryIndex)
					&& Fragment->Entries[EntryIndex].AssetClass.Get() == Cls
					&& Fragment->Entries[EntryIndex].SlotTag == SlotTag)
				{
					MatchedEntry = &Fragment->Entries[EntryIndex];
				}
				else
				{
					for (const FNI_AssociatedDataAssetEntry& Candidate : Fragment->Entries)
					{
						if (Candidate.AssetClass.Get() == Cls && Candidate.SlotTag == SlotTag)
						{
							MatchedEntry = &Candidate;
							break;
						}
					}
				}
			}

			if (!MatchedEntry || MatchedEntry->AssociatedAsset.IsNull())
			{
				Status.State = ENI_ItemEditorSectionState::Incomplete;
				Status.Summary = NI_ED_LOC("Status_NoAsset", "○ No Asset");
				return Status;
			}

			Status.State = ENI_ItemEditorSectionState::Ready;
			Status.Summary = FText::FromString(MatchedEntry->AssociatedAsset.GetAssetName());
			return Status;
		}

		virtual TSharedRef<SWidget> BuildSectionWidget(const FNI_ItemEditorSectionContext& Context) override
		{
			return SNew(SGenericDataAssetSection)
				.Context(Context)
				.AssetClass(AssetClass)
				.CachedClassName(CachedClassName)
				.CachedDisplayName(CachedDisplayName)
				.SlotTag(SlotTag)
				.EntryIndex(EntryIndex);
		}

	private:
		TWeakObjectPtr<UNI_ItemDefinition> WeakItem;
		TWeakObjectPtr<UClass> AssetClass;
		FString CachedClassName;
		FText CachedDisplayName;
		FGameplayTag SlotTag;
		FName SectionId;
		int32 EntryIndex = INDEX_NONE;
	};
}

void SNI_ItemDefinitionEditor::Construct(const FArguments& Arguments)
{
	ItemDefinition = Arguments._ItemDefinition;
	EditorToolkit = Arguments._EditorToolkit;
	bIsReadOnly = Arguments._IsReadOnly;

	FNI_EditorLoc::InitializeIfNeeded();
	UpdateCachedBannerData();

	ChildSlot
	[
		SNew(SVerticalBox)
		// 1. 顶部资产主角横幅 (Asset Hero Banner)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			BuildHeroBanner()
		]
		// 2. 主体工作区（分栏导航与内容区）
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SSplitter)
			// 左侧导航栏
			+ SSplitter::Slot()
			.Value(0.24f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
				.Padding(FMargin(4.0f, 6.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()
						[
							SAssignNew(NavigationBox, SVerticalBox)
						]
					]
					// 底部添加关联资产操作卡片按键
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2.0f, 6.0f, 2.0f, 2.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
						.Padding(2.0f)
						[
							SNew(SButton)
							.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
							.HAlign(HAlign_Center)
							.ContentPadding(FMargin(8.0f, 7.0f))
							.IsEnabled(this, &SNI_ItemDefinitionEditor::CanAddCustomDataAsset)
							.ToolTipText(this, &SNI_ItemDefinitionEditor::GetCachedAddCustomDATooltip)
							.OnClicked(this, &SNI_ItemDefinitionEditor::OnAddCustomDataAssetClicked)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(0.0f, 0.0f, 6.0f, 0.0f)
								[
									SNew(SImage)
									.Image(FAppStyle::GetBrush(TEXT("Icons.PlusCircle")))
									.DesiredSizeOverride(FVector2D(14.0f, 14.0f))
									.ColorAndOpacity(FLinearColor(0.25f, 0.75f, 1.0f, 1.0f))
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SNew(STextBlock)
									.Text(this, &SNI_ItemDefinitionEditor::GetCachedAddCustomDAText)
									.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
									.ColorAndOpacity(FLinearColor(0.92f, 0.95f, 1.0f, 1.0f))
								]
							]
						]
					]
				]
			]
			// 右侧内容详情区
			+ SSplitter::Slot()
			.Value(0.76f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
				.Padding(FMargin(10.0f, 10.0f))
				[
					SAssignNew(ContentBox, SBox)
				]
			]
		]
	];

	INormalInventoryEditorModule& Module = INormalInventoryEditorModule::Get();
	SectionsChangedHandle = Module.OnItemEditorSectionsChanged().AddSP(
		this, &SNI_ItemDefinitionEditor::RefreshSections);
	PostUndoRedoHandle = FEditorDelegates::PostUndoRedo.AddSP(
		this, &SNI_ItemDefinitionEditor::HandlePostUndoRedo);
	LanguageChangedHandle = FNI_EditorLoc::OnLanguageChanged.AddSP(
		this, &SNI_ItemDefinitionEditor::HandleLanguageChanged);
	if (GEditor)
	{
		BlueprintCompiledHandle = GEditor->OnBlueprintCompiled().AddSP(
			this, &SNI_ItemDefinitionEditor::HandleBlueprintOrAssetChanged);
		BlueprintReinstancedHandle = GEditor->OnBlueprintReinstanced().AddSP(
			this, &SNI_ItemDefinitionEditor::HandleBlueprintOrAssetChanged);
	}
	AssetsDeletedHandle = FEditorDelegates::OnAssetsDeleted.AddSP(
		this, &SNI_ItemDefinitionEditor::HandleAssetsDeleted);
	ObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(
		this, &SNI_ItemDefinitionEditor::HandleObjectPropertyChanged);

	RefreshSections();
}

TSharedRef<SWidget> SNI_ItemDefinitionEditor::BuildHeroBanner()
{
	TSharedRef<SHorizontalBox> TitleRow = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
			.Padding(FMargin(5.0f, 1.5f))
			[
				SNew(STextBlock)
				.Text(this, &SNI_ItemDefinitionEditor::GetCachedHeroBadgeText)
				.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
				.ColorAndOpacity(FLinearColor(0.35f, 0.75f, 1.0f, 1.0f))
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(this, &SNI_ItemDefinitionEditor::GetCachedHeroItemName)
			.Font(FAppStyle::GetFontStyle(TEXT("HeadingSmall")))
			.ColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 1.0f))
		];

	if (bIsReadOnly)
	{
		TitleRow->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
				.BorderBackgroundColor(FLinearColor(0.55f, 0.35f, 0.05f, 0.85f))
				.Padding(FMargin(6.0f, 1.5f))
				[
					SNew(STextBlock)
					.Text(this, &SNI_ItemDefinitionEditor::GetCachedReadOnlyText)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.4f, 1.0f))
				]
			];
	}

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(12.0f, 8.0f))
		[
			SNew(SHorizontalBox)
			// 1. 物品 36x36 缩略图预览（事件驱动缓存，零每帧同步加载）
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 12.0f, 0.0f)
			[
				NI_ItemEditorUI::MakeIconPreviewWidget(
					TAttribute<UTexture2D*>::CreateSP(this, &SNI_ItemDefinitionEditor::GetCachedHeroIcon),
					36.0f)
			]
			// 2. 物品核心信息
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				// 第一行：[ITEM] 徽章 + 物品主资产名称（+ 只读徽章）
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					TitleRow
				]
				// 第二行：ItemTag 胶囊 + 资产包路径
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 3.0f, 0.0f, 0.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 8.0f, 0.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
						.BorderBackgroundColor(this, &SNI_ItemDefinitionEditor::GetCachedHeroTagBgColor)
						.Padding(FMargin(6.0f, 2.0f))
						[
							SNew(STextBlock)
							.Text(this, &SNI_ItemDefinitionEditor::GetCachedHeroTagText)
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
							.ColorAndOpacity(this, &SNI_ItemDefinitionEditor::GetCachedHeroTagTextColor)
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(this, &SNI_ItemDefinitionEditor::GetCachedHeroPackagePath)
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNullWidget::NullWidget
			]
			// 3. 右侧工具栏（语言切换）
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				BuildLanguageSwitcherWidget()
			]
		];
}

TSharedRef<SWidget> SNI_ItemDefinitionEditor::BuildGroupHeader(const FText& GroupTitle, const FName& IconName)
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("Brushes.None")))
		.Padding(FMargin(6.0f, 10.0f, 6.0f, 4.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 5.0f, 0.0f)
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

TSharedRef<SWidget> SNI_ItemDefinitionEditor::BuildSectionNavItem(
	const TSharedRef<INI_ItemEditorSectionProvider>& Provider,
	const FNI_ItemEditorSectionContext& Context)
{
	const bool bIsSelected = (Provider->GetSectionId() == SelectedSectionId);
	const FNI_ItemEditorSectionStatus Status = Provider->GetStatus(Context);
	const FName SectionId = Provider->GetSectionId();

	// 状态色彩与指示字符
	FLinearColor StatusDotColor = FLinearColor(0.6f, 0.6f, 0.6f, 0.7f);
	FText StatusDotChar = FText::FromString(TEXT("○"));
	if (Status.State == ENI_ItemEditorSectionState::Ready)
	{
		StatusDotColor = FLinearColor(0.25f, 0.85f, 0.45f, 1.0f);
		StatusDotChar = FText::FromString(TEXT("●"));
	}
	else if (Status.State == ENI_ItemEditorSectionState::Warning)
	{
		StatusDotColor = FLinearColor(0.95f, 0.65f, 0.2f, 1.0f);
		StatusDotChar = FText::FromString(TEXT("⚠"));
	}

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(bIsSelected ? TEXT("Brushes.Highlight") : TEXT("Brushes.None")))
		.BorderBackgroundColor(bIsSelected ? FLinearColor(0.08f, 0.22f, 0.42f, 0.95f) : FLinearColor::Transparent)
		.Padding(0.0f)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), TEXT("NoBorder"))
			.ContentPadding(FMargin(0.0f, 2.0f))
			.OnClicked(this, &SNI_ItemDefinitionEditor::SelectSection, SectionId)
			[
				SNew(SHorizontalBox)
				// 左侧 3.5px 活动选中高亮条 (Accent Indicator Bar)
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
							.Text(Provider->GetDisplayName())
							.Font(bIsSelected ? FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")) : FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
							.ColorAndOpacity(bIsSelected ? FLinearColor(1.0f, 1.0f, 1.0f, 1.0f) : FLinearColor(0.85f, 0.85f, 0.85f, 1.0f))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(4.0f, 0.0f, 0.0f, 0.0f)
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
					.Padding(0.0f, 2.0f, 0.0f, 0.0f)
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

SNI_ItemDefinitionEditor::~SNI_ItemDefinitionEditor()
{
	if (SectionsChangedHandle.IsValid() && INormalInventoryEditorModule::IsAvailable())
	{
		INormalInventoryEditorModule::Get().OnItemEditorSectionsChanged().Remove(SectionsChangedHandle);
	}
	if (PostUndoRedoHandle.IsValid())
	{
		FEditorDelegates::PostUndoRedo.Remove(PostUndoRedoHandle);
	}
	if (LanguageChangedHandle.IsValid())
	{
		FNI_EditorLoc::OnLanguageChanged.Remove(LanguageChangedHandle);
	}
	if (GEditor)
	{
		if (BlueprintCompiledHandle.IsValid()) GEditor->OnBlueprintCompiled().Remove(BlueprintCompiledHandle);
		if (BlueprintReinstancedHandle.IsValid()) GEditor->OnBlueprintReinstanced().Remove(BlueprintReinstancedHandle);
	}
	if (AssetsDeletedHandle.IsValid())
	{
		FEditorDelegates::OnAssetsDeleted.Remove(AssetsDeletedHandle);
	}
	if (ObjectPropertyChangedHandle.IsValid())
	{
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ObjectPropertyChangedHandle);
	}
}

void SNI_ItemDefinitionEditor::HandlePostUndoRedo()
{
	RefreshSections();
}

void SNI_ItemDefinitionEditor::HandleLanguageChanged()
{
	UpdateCachedBannerData();
	RefreshSections();
}

void SNI_ItemDefinitionEditor::HandleBlueprintOrAssetChanged()
{
	RefreshNavigationItems(true);
}

void SNI_ItemDefinitionEditor::HandleAssetsDeleted(const TArray<UClass*>&)
{
	RefreshNavigationItems(true);
}

void SNI_ItemDefinitionEditor::HandleObjectPropertyChanged(
	UObject* ChangedObject,
	FPropertyChangedEvent& PropertyChangedEvent)
{
	if (!IsValid(ChangedObject) || ChangedObject != ItemDefinition.Get()) return;

	const FName MemberPropName = PropertyChangedEvent.MemberProperty
		? PropertyChangedEvent.MemberProperty->GetFName()
		: NAME_None;

	if (MemberPropName == TEXT("DefaultFragments"))
	{
		RefreshSections();
		return;
	}

	UpdateCachedBannerData();
	RefreshNavigationItems(false);
}

void SNI_ItemDefinitionEditor::RefreshForReloadedAsset(UNI_ItemDefinition* ReloadedAsset)
{
	ItemDefinition = ReloadedAsset;
	LastAttemptedIconPath.Reset();
	CachedIcon.Reset();
	RefreshSections();
}

void SNI_ItemDefinitionEditor::UpdateCachedBannerData()
{
	CachedHeroBadgeText = NI_ED_LOC("Hero_ItemBadge", "ITEM");
	CachedReadOnlyText = NI_ED_LOC("Status_ReadOnly", "Read-Only");
	CachedAddCustomDAText = NI_ED_LOC("Btn_AddCustomDA", "+ Add Associated DataAsset");
	CachedAddCustomDATooltip = NI_ED_TIP("Btn_AddCustomDA", "Pick a DataAsset class to associate with this item (e.g. recipes, skill configs, etc.)");
	CachedLanguageTooltip = NI_ED_TIP("Toolbar_Language", "Select editor display language");

	const ENI_EditorLanguage Lang = FNI_EditorLoc::GetCurrentLanguage();
	if (Lang == ENI_EditorLanguage::English) CachedLanguageLabel = FText::FromString(TEXT("EN"));
	else if (Lang == ENI_EditorLanguage::Chinese) CachedLanguageLabel = FText::FromString(TEXT("中文"));
	else CachedLanguageLabel = FText::FromString(TEXT("Auto"));

	UNI_ItemDefinition* Item = ItemDefinition.Get();
	if (!IsValid(Item))
	{
		CachedHeroItemName = NI_ED_LOC("Title_ItemWorkbench", "Item Workbench");
		CachedHeroTagText = FText::GetEmpty();
		CachedHeroPackagePath = FText::GetEmpty();
		bCachedHeroHasValidTag = false;
		CachedIcon.Reset();
		LastAttemptedIconPath.Reset();
		return;
	}

	CachedHeroItemName = FText::FromString(Item->GetName());
	bCachedHeroHasValidTag = Item->GetItemTag().IsValid();
	CachedHeroTagText = bCachedHeroHasValidTag
		? FText::FromString(Item->GetItemTag().ToString())
		: NI_ED_LOC("Hero_UnassignedTag", "Unassigned ItemTag");

	UPackage* Outermost = Item->GetOutermost();
	CachedHeroPackagePath = IsValid(Outermost)
		? FText::FromString(FPackageName::GetLongPackagePath(Outermost->GetName()))
		: FText::GetEmpty();

	const TSoftObjectPtr<UTexture2D> SoftIcon = Item->GetIcon();
	const FSoftObjectPath SoftPath = SoftIcon.ToSoftObjectPath();
	if (SoftPath.IsNull())
	{
		CachedIcon.Reset();
		LastAttemptedIconPath.Reset();
	}
	else if (UTexture2D* Loaded = SoftIcon.Get())
	{
		CachedIcon = Loaded;
		LastAttemptedIconPath = SoftPath;
	}
	else if (LastAttemptedIconPath != SoftPath)
	{
		LastAttemptedIconPath = SoftPath;
		CachedIcon = SoftIcon.LoadSynchronous();
	}
}

void SNI_ItemDefinitionEditor::UpdateCachedSelectedStatus()
{
	const TSharedRef<INI_ItemEditorSectionProvider>* Selected =
		Providers.FindByPredicate(
			[this](const TSharedRef<INI_ItemEditorSectionProvider>& Provider)
			{
				return Provider->GetSectionId() == SelectedSectionId;
			});

	if (!Selected)
	{
		CachedSelectedStatus = FNI_ItemEditorSectionStatus();
		return;
	}

	CachedSelectedStatus = (*Selected)->GetStatus(MakeContext());
}

FSlateColor SNI_ItemDefinitionEditor::GetCachedHeroTagBgColor() const
{
	return bCachedHeroHasValidTag
		? FLinearColor(0.1f, 0.35f, 0.65f, 0.85f)
		: FLinearColor(0.55f, 0.35f, 0.05f, 0.85f);
}

FSlateColor SNI_ItemDefinitionEditor::GetCachedHeroTagTextColor() const
{
	return bCachedHeroHasValidTag
		? FLinearColor(0.85f, 0.95f, 1.0f, 1.0f)
		: FLinearColor(1.0f, 0.8f, 0.35f, 1.0f);
}

FSlateColor SNI_ItemDefinitionEditor::GetCachedStatusBgColor() const
{
	if (CachedSelectedStatus.State == ENI_ItemEditorSectionState::Ready) return FSlateColor(FLinearColor(0.08f, 0.32f, 0.16f, 0.85f));
	if (CachedSelectedStatus.State == ENI_ItemEditorSectionState::Warning) return FSlateColor(FLinearColor(0.45f, 0.25f, 0.05f, 0.85f));
	return FSlateColor(FLinearColor(0.2f, 0.2f, 0.2f, 0.8f));
}

FSlateColor SNI_ItemDefinitionEditor::GetCachedStatusTextColor() const
{
	if (CachedSelectedStatus.State == ENI_ItemEditorSectionState::Ready) return FSlateColor(FLinearColor(0.35f, 0.95f, 0.55f));
	if (CachedSelectedStatus.State == ENI_ItemEditorSectionState::Warning) return FSlateColor(FLinearColor(1.0f, 0.75f, 0.3f));
	return FSlateColor(FLinearColor(0.75f, 0.75f, 0.75f));
}

FText SNI_ItemDefinitionEditor::GetCachedStatusIconText() const
{
	return GetStateLabel(CachedSelectedStatus.State);
}

void SNI_ItemDefinitionEditor::RefreshSections()
{
	RefreshNavigationItems(true);
}

void SNI_ItemDefinitionEditor::RefreshNavigationItems(bool bRebuildContent)
{
	if (bIsRefreshingNavigation) return;
	if (!NavigationBox.IsValid() || !ContentBox.IsValid()) return;
	TGuardValue<bool> RefreshGuard(bIsRefreshingNavigation, true);

	UpdateCachedBannerData();

	Providers = INormalInventoryEditorModule::Get().GetItemEditorSections();

	TArray<TSubclassOf<UDataAsset>> HandledAssetClasses;
	for (const TSharedRef<INI_ItemEditorSectionProvider>& RegisteredProvider : Providers)
	{
		RegisteredProvider->GetHandledAssetClasses(HandledAssetClasses);
	}

	// 动态注入当前 Item 中已关联的自定义 DataAsset Sections（跳过已由专属 Section Provider 接管的资产类型）
	if (UNI_ItemDefinition* CurrentItem = ItemDefinition.Get())
	{
		if (const FNI_AssociatedDataAssetsFragment* Fragment =
			static_cast<const FNI_AssociatedDataAssetsFragment*>(
				CurrentItem->FindDefaultFragmentForEditor(FNI_AssociatedDataAssetsFragment::StaticStruct())))
		{
			TMap<FName, int32> BaseSectionCounts;
			for (int32 Index = 0; Index < Fragment->Entries.Num(); ++Index)
			{
				const FNI_AssociatedDataAssetEntry& Entry = Fragment->Entries[Index];
				UClass* EntryClass = Entry.AssetClass.Get();
				if (!IsValid(EntryClass)) continue;

				const bool bHandledByDedicatedProvider = HandledAssetClasses.ContainsByPredicate(
					[EntryClass](const TSubclassOf<UDataAsset>& HandledClass)
					{
						return IsValid(HandledClass.Get()) && EntryClass->IsChildOf(HandledClass.Get());
					});
				if (bHandledByDedicatedProvider) continue;

				const FName BaseKey = NI_CustomDA::MakeCustomDASectionId(EntryClass, Entry.SlotTag, 0);
				int32& Count = BaseSectionCounts.FindOrAdd(BaseKey);
				const FName UniqueSectionId = NI_CustomDA::MakeCustomDASectionId(EntryClass, Entry.SlotTag, Count);
				++Count;

				Providers.Add(MakeShared<NI_CustomDA::FGenericDataAssetSectionProvider>(
					CurrentItem, EntryClass, Entry.SlotTag, Index, UniqueSectionId));
			}
		}
	}

	Providers.Sort([](
		const TSharedRef<INI_ItemEditorSectionProvider>& A,
		const TSharedRef<INI_ItemEditorSectionProvider>& B)
	{
		if (A->GetSortOrder() != B->GetSortOrder()) return A->GetSortOrder() < B->GetSortOrder();
		return A->GetSectionId().LexicalLess(B->GetSectionId());
	});

	const bool bSelectionExists = Providers.ContainsByPredicate(
		[this](const TSharedRef<INI_ItemEditorSectionProvider>& Provider)
		{
			return Provider->GetSectionId() == SelectedSectionId;
		});
	if (!bSelectionExists)
	{
		SelectedSectionId = Providers.IsEmpty()
			? NAME_None
			: Providers[0]->GetSectionId();
	}

	NavigationBox->ClearChildren();
	const FNI_ItemEditorSectionContext Context = MakeContext();

	// 分组梳理（核心 <= 150，扩展 151..499，自定义 DA 500..799，高级/诊断 >= 800）
	TArray<TSharedRef<INI_ItemEditorSectionProvider>> CoreGroup;
	TArray<TSharedRef<INI_ItemEditorSectionProvider>> ModulesGroup;
	TArray<TSharedRef<INI_ItemEditorSectionProvider>> CustomGroup;
	TArray<TSharedRef<INI_ItemEditorSectionProvider>> AdvancedGroup;

	for (const TSharedRef<INI_ItemEditorSectionProvider>& Provider : Providers)
	{
		const int32 Order = Provider->GetSortOrder();
		if (Order >= 800) AdvancedGroup.Add(Provider);
		else if (Order >= 500) CustomGroup.Add(Provider);
		else if (Order <= 150) CoreGroup.Add(Provider);
		else ModulesGroup.Add(Provider);
	}

	// 1. 核心定义分组
	if (CoreGroup.Num() > 0)
	{
		NavigationBox->AddSlot().AutoHeight()[ BuildGroupHeader(NI_ED_LOC("NavGroup_Core", "CORE DEFINITION"), TEXT("Icons.Info")) ];
		for (const TSharedRef<INI_ItemEditorSectionProvider>& Provider : CoreGroup)
		{
			NavigationBox->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 2.0f)
			[
				BuildSectionNavItem(Provider, Context)
			];
		}
	}

	// 2. 模块扩展分组
	if (ModulesGroup.Num() > 0)
	{
		NavigationBox->AddSlot().AutoHeight()[ BuildGroupHeader(NI_ED_LOC("NavGroup_Modules", "MODULE EXTENSIONS"), TEXT("Icons.Settings")) ];
		for (const TSharedRef<INI_ItemEditorSectionProvider>& Provider : ModulesGroup)
		{
			NavigationBox->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 2.0f)
			[
				BuildSectionNavItem(Provider, Context)
			];
		}
	}

	// 3. 自定义关联数据资产分组
	if (CustomGroup.Num() > 0)
	{
		NavigationBox->AddSlot().AutoHeight()[ BuildGroupHeader(NI_ED_LOC("NavGroup_CustomDA", "ASSOCIATED ASSETS"), TEXT("Icons.Package")) ];
		for (const TSharedRef<INI_ItemEditorSectionProvider>& Provider : CustomGroup)
		{
			NavigationBox->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 2.0f)
			[
				BuildSectionNavItem(Provider, Context)
			];
		}
	}

	// 4. 高级与诊断分组
	if (AdvancedGroup.Num() > 0)
	{
		NavigationBox->AddSlot().AutoHeight()[ BuildGroupHeader(NI_ED_LOC("NavGroup_Advanced", "ADVANCED & DIAGNOSTICS"), TEXT("Icons.Search")) ];
		for (const TSharedRef<INI_ItemEditorSectionProvider>& Provider : AdvancedGroup)
		{
			NavigationBox->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 2.0f)
			[
				BuildSectionNavItem(Provider, Context)
			];
		}
	}

	UpdateCachedSelectedStatus();

	const bool bHasContentChild = ContentBox->GetChildren() && ContentBox->GetChildren()->Num() > 0 && ContentBox->GetChildren()->GetChildAt(0) != SNullWidget::NullWidget;
	if (!bIsBuildingSection && (bRebuildContent || !bSelectionExists || !bHasContentChild))
	{
		ShowSelectedSection();
	}
}

FNI_ItemEditorSectionStatus SNI_ItemDefinitionEditor::GetSelectedSectionStatus() const
{
	return CachedSelectedStatus;
}

void SNI_ItemDefinitionEditor::ShowSelectedSection()
{
	if (bIsBuildingSection) return;
	if (!ContentBox.IsValid()) return;
	TGuardValue<bool> BuildGuard(bIsBuildingSection, true);

	UpdateCachedSelectedStatus();

	const TSharedRef<INI_ItemEditorSectionProvider>* Selected =
		Providers.FindByPredicate(
			[this](const TSharedRef<INI_ItemEditorSectionProvider>& Provider)
			{
				return Provider->GetSectionId() == SelectedSectionId;
			});
	if (!Selected)
	{
		ContentBox->SetContent(
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.Padding(20.0f)
			[
				SNew(STextBlock).Text(NI_ED_LOC("NoSections", "No Item editor sections available."))
			]);
		return;
	}

	const FNI_ItemEditorSectionContext Context = MakeContext();
	TSharedRef<SWidget> BuiltSectionWidget = (*Selected)->BuildSectionWidget(Context);

	ContentBox->SetContent(
		SNew(SVerticalBox)
		// 顶部板块横幅卡片 (Section Header Banner)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(SBorder)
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
						.Text((*Selected)->GetDisplayName())
						.Font(FAppStyle::GetFontStyle(TEXT("HeadingSmall")))
						.ColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 1.0f))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 3.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text((*Selected)->GetDescription())
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
						.AutoWrapText(true)
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(12.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
					.BorderBackgroundColor(this, &SNI_ItemDefinitionEditor::GetCachedStatusBgColor)
					.Padding(FMargin(10.0f, 5.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.0f, 0.0f, 5.0f, 0.0f)
						[
							SNew(STextBlock)
							.Text(this, &SNI_ItemDefinitionEditor::GetCachedStatusIconText)
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
							.ColorAndOpacity(this, &SNI_ItemDefinitionEditor::GetCachedStatusTextColor)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(this, &SNI_ItemDefinitionEditor::GetCachedStatusSummaryText)
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
							.ColorAndOpacity(this, &SNI_ItemDefinitionEditor::GetCachedStatusTextColor)
						]
					]
				]
			]
		]
		// 主体内容
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			BuiltSectionWidget
		]);
}

TArray<FName> SNI_ItemDefinitionEditor::GetAvailableSectionIds() const
{
	TArray<FName> Result;
	for (const TSharedRef<INI_ItemEditorSectionProvider>& Provider : Providers)
	{
		Result.Add(Provider->GetSectionId());
	}
	return Result;
}

void SNI_ItemDefinitionEditor::ActivateSection(FName SectionId)
{
	if (SectionId.IsNone()) return;
	SelectSection(SectionId);
}

TSharedPtr<SWidget> SNI_ItemDefinitionEditor::GetActiveSectionContent() const
{
	if (!ContentBox.IsValid() || !ContentBox->GetChildren() || ContentBox->GetChildren()->Num() == 0) return nullptr;
	TSharedRef<SWidget> Child = ContentBox->GetChildren()->GetChildAt(0);
	return Child == SNullWidget::NullWidget ? nullptr : TSharedPtr<SWidget>(Child);
}

void SNI_ItemDefinitionEditor::TriggerSectionContextRefresh()
{
	FNI_ItemEditorSectionContext Ctx = MakeContext();
	if (Ctx.RequestRefresh) Ctx.RequestRefresh();
}

FReply SNI_ItemDefinitionEditor::SelectSection(const FName SectionId)
{
	if (SectionId == SelectedSectionId && GetActiveSectionContent().IsValid()) return FReply::Handled();
	SelectedSectionId = SectionId;
	RefreshSections();
	return FReply::Handled();
}

FReply SNI_ItemDefinitionEditor::OnAddCustomDataAssetClicked()
{
	if (bIsReadOnly) return FReply::Handled();
	UNI_ItemDefinition* Item = ItemDefinition.Get();
	if (!IsValid(Item)) return FReply::Handled();

	TArray<TSubclassOf<UDataAsset>> HandledAssetClasses;
	for (const TSharedRef<INI_ItemEditorSectionProvider>& RegisteredProvider : INormalInventoryEditorModule::Get().GetItemEditorSections())
	{
		RegisteredProvider->GetHandledAssetClasses(HandledAssetClasses);
	}

	FClassViewerInitializationOptions Options;
	Options.Mode = EClassViewerMode::ClassPicker;
	Options.DisplayMode = EClassViewerDisplayMode::TreeView;
	Options.bShowObjectRootClass = false;
	Options.bIsActorsOnly = false;
	Options.bShowDefaultClasses = false;
	Options.ClassFilters.Add(MakeShared<NI_CustomDA::FNI_DataAssetClassFilter>(HandledAssetClasses));

	UClass* ChosenClass = nullptr;
	const bool bPressedOk = SClassPickerDialog::PickClass(
		NI_ED_LOC("Dialog_PickDAClass", "Pick DataAsset Class"),
		Options,
		ChosenClass,
		UDataAsset::StaticClass()
	);

	if (!bPressedOk || !IsValid(ChosenClass) || ChosenClass->HasAnyClassFlags(CLASS_Abstract)) return FReply::Handled();

	// Dedicated provider check BEFORE opening any transaction or mutating the asset
	const bool bHandledByDedicated = HandledAssetClasses.ContainsByPredicate(
		[ChosenClass](const TSubclassOf<UDataAsset>& HandledClass)
		{
			return IsValid(HandledClass.Get()) && ChosenClass->IsChildOf(HandledClass.Get());
		});
	if (bHandledByDedicated) return FReply::Handled();

	// Duplicate check BEFORE opening any transaction or mutating the asset
	bool bAlreadyExists = false;
	if (const FNI_AssociatedDataAssetsFragment* ExistingFragment =
		static_cast<const FNI_AssociatedDataAssetsFragment*>(
			Item->FindDefaultFragmentForEditor(FNI_AssociatedDataAssetsFragment::StaticStruct())))
	{
		for (const FNI_AssociatedDataAssetEntry& Entry : ExistingFragment->Entries)
		{
			if (Entry.AssetClass.Get() == ChosenClass && !Entry.SlotTag.IsValid())
			{
				bAlreadyExists = true;
				break;
			}
		}
	}

	if (!bAlreadyExists)
	{
		const FScopedTransaction Transaction(INVTEXT("Add Associated DataAsset Class"));
		Item->Modify();
		Item->PreEditChange(nullptr);

		FNI_AssociatedDataAssetsFragment* Fragment =
			static_cast<FNI_AssociatedDataAssetsFragment*>(
				Item->FindOrAddMutableDefaultFragmentForEditor(
					FNI_AssociatedDataAssetsFragment::StaticStruct()));
		if (Fragment)
		{
			FNI_AssociatedDataAssetEntry NewEntry;
			NewEntry.AssetClass = ChosenClass;
			Fragment->Entries.Add(NewEntry);
		}
		Item->PostEditChange();
		if (Fragment) Item->MarkPackageDirty();
	}

	SelectedSectionId = NI_CustomDA::MakeCustomDASectionId(ChosenClass, FGameplayTag::EmptyTag, 0);
	RefreshSections();
	return FReply::Handled();
}

FNI_ItemEditorSectionContext SNI_ItemDefinitionEditor::MakeContext()
{
	FNI_ItemEditorSectionContext Context;
	Context.ItemDefinition = ItemDefinition;
	Context.bIsReadOnly = bIsReadOnly;
	const TWeakPtr<FNI_ItemDefinitionEditorToolkit> WeakToolkit = EditorToolkit;
	Context.TrackEditingObject = [WeakToolkit](UObject* Object)
	{
		if (const TSharedPtr<FNI_ItemDefinitionEditorToolkit> Toolkit = WeakToolkit.Pin())
		{
			Toolkit->TrackEditingObject(Object);
		}
	};
	Context.UntrackEditingObject = [WeakToolkit](UObject* Object)
	{
		if (const TSharedPtr<FNI_ItemDefinitionEditorToolkit> Toolkit = WeakToolkit.Pin())
		{
			Toolkit->UntrackEditingObject(Object);
		}
	};

	const TWeakPtr<SNI_ItemDefinitionEditor> WeakThis = StaticCastWeakPtr<SNI_ItemDefinitionEditor>(AsWeak());
	Context.RequestRefresh = [WeakThis]()
	{
		if (const TSharedPtr<SNI_ItemDefinitionEditor> Pinned = WeakThis.Pin())
		{
			if (Pinned->bIsBuildingSection) return;
			Pinned->RefreshNavigationItems(false);
		}
	};
	return Context;
}

FText SNI_ItemDefinitionEditor::GetStateLabel(const ENI_ItemEditorSectionState State) const
{
	switch (State)
	{
	case ENI_ItemEditorSectionState::Ready:
		return FText::FromString(TEXT("✓"));
	case ENI_ItemEditorSectionState::Incomplete:
		return FText::FromString(TEXT("○"));
	case ENI_ItemEditorSectionState::Warning:
		return FText::FromString(TEXT("⚠"));
	default:
		return FText::FromString(TEXT("—"));
	}
}

TSharedRef<SWidget> SNI_ItemDefinitionEditor::BuildLanguageSwitcherWidget()
{
	return SNew(SBox)
		.Padding(FMargin(4.0f, 0.0f))
		.VAlign(VAlign_Center)
		[
			SNew(SComboButton)
			.ComboButtonStyle(FAppStyle::Get(), "SimpleComboButton")
			.OnGetMenuContent(this, &SNI_ItemDefinitionEditor::MakeLanguageMenuWidget)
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
					.Text(this, &SNI_ItemDefinitionEditor::GetCachedLanguageLabel)
					.ToolTipText(this, &SNI_ItemDefinitionEditor::GetCachedLanguageTooltip)
				]
			]
		];
}

TSharedRef<SWidget> SNI_ItemDefinitionEditor::MakeLanguageMenuWidget()
{
	FMenuBuilder MenuBuilder(true, nullptr);

	MenuBuilder.AddMenuEntry(
		NI_ED_LOC("Toolbar_LangFollow", "Follow Unreal Editor"),
		NI_ED_TIP("Toolbar_LangFollow", "Follow current Unreal Editor culture setting"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([]() { FNI_EditorLoc::SetLanguage(ENI_EditorLanguage::FollowEditor); }),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([]() { return FNI_EditorLoc::GetCurrentLanguage() == ENI_EditorLanguage::FollowEditor; })
		),
		NAME_None,
		EUserInterfaceActionType::RadioButton
	);

	MenuBuilder.AddMenuEntry(
		NI_ED_LOC("Toolbar_LangEn", "English (英文)"),
		NI_ED_TIP("Toolbar_LangEn", "Force English display"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([]() { FNI_EditorLoc::SetLanguage(ENI_EditorLanguage::English); }),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([]() { return FNI_EditorLoc::GetCurrentLanguage() == ENI_EditorLanguage::English; })
		),
		NAME_None,
		EUserInterfaceActionType::RadioButton
	);

	MenuBuilder.AddMenuEntry(
		NI_ED_LOC("Toolbar_LangZh", "简体中文 (Chinese)"),
		NI_ED_TIP("Toolbar_LangZh", "Force Simplified Chinese display"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([]() { FNI_EditorLoc::SetLanguage(ENI_EditorLanguage::Chinese); }),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([]() { return FNI_EditorLoc::GetCurrentLanguage() == ENI_EditorLanguage::Chinese; })
		),
		NAME_None,
		EUserInterfaceActionType::RadioButton
	);

	return MenuBuilder.MakeWidget();
}

#undef LOCTEXT_NAMESPACE
