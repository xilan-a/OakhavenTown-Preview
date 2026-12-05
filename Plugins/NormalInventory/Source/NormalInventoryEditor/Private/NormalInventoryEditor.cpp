// Copyright Epic Games, Inc. All Rights Reserved.

#include "NormalInventoryEditor.h"

#include "Actors/NI_ItemBaseActor.h"
#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Data/NI_ItemDefinition.h"
#include "DetailLayoutBuilder.h"
#include "DetailsViewArgs.h"
#include "Editor.h"
#include "Framework/Notifications/NotificationManager.h"
#include "GameplayTagsEditorModule.h"
#include "GameplayTagsManager.h"
#include "IDetailCustomization.h"
#include "IDetailsView.h"
#include "Localization/NI_EditorLoc.h"
#include "Misc/DataValidation.h"
#include "PropertyEditorDelegates.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateBrush.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_ItemFragment.h"
#include "UObject/GCObject.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/STextComboBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Workbench/NI_ItemEditorSectionProvider.h"
#include "Workbench/SNI_ItemDefinitionEditor.h"

#define LOCTEXT_NAMESPACE "NormalInventoryEditor"

bool FNI_ItemEditorPropertyFilter::IsPropertyVisible(
	const FPropertyAndParent& PropertyAndParent,
	const TSet<FName>& AdditionalHiddenProperties)
{
	return IsPropertyVisible(
		PropertyAndParent.Property,
		PropertyAndParent.ParentProperties,
		AdditionalHiddenProperties);
}

bool FNI_ItemEditorPropertyFilter::IsPropertyVisible(
	const FProperty& Property,
	const TConstArrayView<const FProperty*> ParentProperties,
	const TSet<FName>& AdditionalHiddenProperties)
{
	const FName PropFName = Property.GetFName();
	if (AdditionalHiddenProperties.Contains(PropFName)) return false;

	for (const FProperty* Parent : ParentProperties)
	{
		if (Parent && AdditionalHiddenProperties.Contains(Parent->GetFName())) return false;
	}

	// 1. 如果是顶层根属性，隐藏不可编辑属性（未包含 CPF_Edit 标志）
	if (ParentProperties.Num() == 0 && !Property.HasAnyPropertyFlags(CPF_Edit)) return false;

	// 2. 隐藏标记了废弃的属性
	if (Property.HasMetaData(TEXT("DeprecatedProperty"))) return false;

	// 3. 隐藏类型为 FGuid 的属性
	if (const FStructProperty* StructProp = CastField<FStructProperty>(&Property))
	{
		if (StructProp->Struct && (StructProp->Struct == TBaseStructure<FGuid>::Get() || StructProp->Struct->GetFName() == TEXT("Guid"))) return false;
	}

	// 4. 仅隐藏精确命名为 Guid 或以 Guid 结尾的属性（避免误杀 Guide / Guidance 等业务字段）
	const FString PropNameStr = Property.GetName();
	if (PropNameStr.Equals(TEXT("Guid"), ESearchCase::IgnoreCase)
		|| PropNameStr.EndsWith(TEXT("Guid"), ESearchCase::IgnoreCase))
	{
		return false;
	}

	return true;
}

namespace NI_ItemEditorUI
{
	struct FBrushCacheKey
	{
		TWeakObjectPtr<UTexture2D> Texture;
		FIntPoint Size;

		bool operator==(const FBrushCacheKey& Other) const
		{
			return Texture == Other.Texture && Size == Other.Size;
		}

		friend uint32 GetTypeHash(const FBrushCacheKey& Key)
		{
			return HashCombine(GetTypeHash(Key.Texture), GetTypeHash(Key.Size));
		}
	};

	class FNI_TextureBrushCache final : public FGCObject
	{
	public:
		TSharedPtr<FSlateBrush> GetOrCreateBrush(UTexture2D* Texture, const FVector2D& Size)
		{
			if (!IsValid(Texture)) return nullptr;

			if ((++LookupCounter % 64 == 0) || BrushCache.Num() > 256)
			{
				PruneStaleOrUnused();
			}

			const FBrushCacheKey Key = { Texture, FIntPoint(FMath::RoundToInt(Size.X), FMath::RoundToInt(Size.Y)) };
			if (TSharedPtr<FSlateBrush>* Existing = BrushCache.Find(Key))
			{
				if (Existing->IsValid()) return *Existing;
			}

			TSharedPtr<FSlateBrush> NewBrush = MakeShared<FSlateImageBrush>(Texture, Size);
			BrushCache.Add(Key, NewBrush);
			return NewBrush;
		}

		void RemoveTextures(const TArray<UObject*>& ObjectsToDelete)
		{
			if (ObjectsToDelete.IsEmpty() || BrushCache.IsEmpty()) return;

			TSet<const UObject*> DeletingSet;
			DeletingSet.Reserve(ObjectsToDelete.Num());
			for (const UObject* Obj : ObjectsToDelete)
			{
				if (Obj) DeletingSet.Add(Obj);
			}

			for (auto It = BrushCache.CreateIterator(); It; ++It)
			{
				const UTexture2D* Tex = It.Key().Texture.Get();
				if (!IsValid(Tex) || DeletingSet.Contains(Tex) || DeletingSet.Contains(Tex->GetOutermost()))
				{
					It.RemoveCurrent();
				}
			}
		}

		void Reset()
		{
			BrushCache.Empty();
			LookupCounter = 0;
		}

		virtual void AddReferencedObjects(FReferenceCollector& Collector) override
		{
			for (auto It = BrushCache.CreateIterator(); It; ++It)
			{
				if (!It.Key().Texture.IsValid() || !It.Value().IsValid())
				{
					It.RemoveCurrent();
					continue;
				}
				It.Value()->AddReferencedObjects(Collector);
			}
		}

		virtual FString GetReferencerName() const override
		{
			return TEXT("FNI_TextureBrushCache");
		}

	private:
		void PruneStaleOrUnused()
		{
			for (auto It = BrushCache.CreateIterator(); It; ++It)
			{
				if (!It.Key().Texture.IsValid() || !It.Value().IsValid())
				{
					It.RemoveCurrent();
				}
			}

			if (BrushCache.Num() > 256)
			{
				for (auto It = BrushCache.CreateIterator(); It && BrushCache.Num() > 192; ++It)
				{
					if (It.Value().IsUnique())
					{
						It.RemoveCurrent();
					}
				}
			}
		}

		TMap<FBrushCacheKey, TSharedPtr<FSlateBrush>> BrushCache;
		int32 LookupCounter = 0;
	};

	static FNI_TextureBrushCache* GActiveBrushCache = nullptr;

	TSharedPtr<FSlateBrush> GetBrushSharedForTexture(UTexture2D* Texture, const FVector2D& Size)
	{
		if (!IsValid(Texture)) return nullptr;
		if (GActiveBrushCache) return GActiveBrushCache->GetOrCreateBrush(Texture, Size);
		return MakeShared<FSlateImageBrush>(Texture, Size);
	}

	const FSlateBrush* GetBrushForTexture(UTexture2D* Texture, const FVector2D& Size)
	{
		if (!IsValid(Texture) || !GActiveBrushCache) return nullptr;
		const TSharedPtr<FSlateBrush> Brush = GActiveBrushCache->GetOrCreateBrush(Texture, Size);
		return Brush.Get();
	}

	TSharedRef<SWidget> MakeIconPreviewWidget(TAttribute<UTexture2D*> InTextureGetter, float Size)
	{
		TSharedRef<TSharedPtr<FSlateBrush>> HeldBrush = MakeShared<TSharedPtr<FSlateBrush>>();

		return SNew(SBox)
			.WidthOverride(Size + 6.0f)
			.HeightOverride(Size + 6.0f)
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Center)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
				.Padding(2.0f)
				[
					SNew(SImage)
					.Image_Lambda([InTextureGetter, Size, HeldBrush]() -> const FSlateBrush*
					{
						UTexture2D* Tex = InTextureGetter.Get();
						if (!IsValid(Tex))
						{
							HeldBrush->Reset();
							return FAppStyle::GetBrush(TEXT("Icons.Help"));
						}
						*HeldBrush = GetBrushSharedForTexture(Tex, FVector2D(Size, Size));
						return HeldBrush->IsValid() ? HeldBrush->Get() : FAppStyle::GetBrush(TEXT("Icons.Help"));
					})
					.ToolTipText_Lambda([InTextureGetter]()
					{
						UTexture2D* Tex = InTextureGetter.Get();
						return IsValid(Tex)
							? FText::Format(NI_ED_LOC("Icon_TooltipFmt", "Associated Asset Icon: {0}"), FText::FromString(Tex->GetName()))
							: NI_ED_LOC("Icon_NoTooltip", "No Icon configured");
					})
				]
			];
	}
}

namespace NI_ItemEditor
{
	/** Workbench-scoped category localization without polluting global UObjectCategory. */
	class FNI_ItemDefinitionDetailsCustomization final : public IDetailCustomization
	{
	public:
		static TSharedRef<IDetailCustomization> MakeInstance()
		{
			return MakeShared<FNI_ItemDefinitionDetailsCustomization>();
		}

		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override
		{
			TArray<FName> ExistingCategories;
			DetailBuilder.GetCategoryNames(ExistingCategories);
			for (const FName& CategoryName : ExistingCategories)
			{
				const FText LocalizedName = FNI_EditorLoc::GetCategoryDisplayName(CategoryName);
				if (!LocalizedName.IsEmpty())
				{
					DetailBuilder.EditCategory(CategoryName, LocalizedName);
				}
			}
		}
	};

	TSharedRef<IDetailsView> CreateFilteredDetailsView(
		UNI_ItemDefinition* ItemDefinition,
		const TSet<FName>& VisibleTopLevelProperties,
		const FNI_ItemEditorSectionContext* OptionalContext = nullptr)
	{
		FDetailsViewArgs Args;
		Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		Args.bHideSelectionTip = true;
		Args.bShowOptions = false;
		Args.bShowPropertyMatrixButton = false;
		Args.bShowObjectLabel = false;
		Args.bShowScrollBar = false;
		Args.ViewIdentifier = NAME_None;

		FPropertyEditorModule& PropertyEditor =
			FModuleManager::LoadModuleChecked<FPropertyEditorModule>(
				TEXT("PropertyEditor"));
		TSharedRef<IDetailsView> DetailsView =
			PropertyEditor.CreateDetailView(Args);

		DetailsView->RegisterInstancedCustomPropertyLayout(
			UNI_ItemDefinition::StaticClass(),
			FOnGetDetailCustomizationInstance::CreateStatic(&FNI_ItemDefinitionDetailsCustomization::MakeInstance));

		DetailsView->SetIsPropertyVisibleDelegate(
			FIsPropertyVisible::CreateLambda(
				[VisibleTopLevelProperties](
					const FPropertyAndParent& PropertyAndParent)
				{
					// 先应用通用的 Guid/不可编辑/废弃属性过滤
					if (!FNI_ItemEditorPropertyFilter::IsPropertyVisible(PropertyAndParent)) return false;

					// 空集合表示全量原始属性视图（如 NI.Advanced）
					if (VisibleTopLevelProperties.IsEmpty()) return true;

					if (VisibleTopLevelProperties.Contains(PropertyAndParent.Property.GetFName())) return true;
					for (const FProperty* Parent : PropertyAndParent.ParentProperties)
					{
						if (Parent && VisibleTopLevelProperties.Contains(Parent->GetFName())) return true;
					}
					return false;
				}));

		if (OptionalContext && OptionalContext->bIsReadOnly)
		{
			DetailsView->SetIsPropertyEditingEnabledDelegate(
				FIsPropertyEditingEnabled::CreateLambda([]() { return false; }));
		}

		DetailsView->SetObject(ItemDefinition);
		if (OptionalContext)
		{
			const FNI_ItemEditorSectionContext CapturedContext = *OptionalContext;
			DetailsView->OnFinishedChangingProperties().AddLambda([CapturedContext](const FPropertyChangedEvent&)
			{
				if (CapturedContext.RequestRefresh) CapturedContext.RequestRefresh();
			});
		}
		return DetailsView;
	}

	FReply AddFragment(
		const FNI_ItemEditorSectionContext Context,
		UScriptStruct* FragmentStruct,
		const FGameplayTag FragmentTag,
		const TWeakPtr<IDetailsView>& WeakDetails = nullptr)
	{
		if (Context.bIsReadOnly) return FReply::Handled();

		UNI_ItemDefinition* Item = Context.ItemDefinition.Get();
		if (!IsValid(Item) || !FragmentStruct) return FReply::Handled();

		// Pre-check duplicates or tag conflicts BEFORE opening any Undo transaction or marking dirty
		if (Item->FindDefaultFragmentForEditor(FragmentStruct, FragmentTag) != nullptr) return FReply::Handled();
		if (FragmentTag.IsValid())
		{
			for (const TInstancedStruct<FNI_ItemFragment>& Existing : Item->GetDefaultFragments())
			{
				const FNI_ItemFragment* ExistingPtr = Existing.GetPtr<FNI_ItemFragment>();
				if (ExistingPtr && ExistingPtr->GetFragmentTag() == FragmentTag) return FReply::Handled();
			}
		}

		FNI_ItemFragment* AddedFragment = nullptr;
		{
			const FScopedTransaction Transaction(
				LOCTEXT("AddItemBehaviorTransaction", "Add Item Behavior"));
			Item->Modify();
			Item->PreEditChange(nullptr);
			AddedFragment = Item->FindOrAddMutableDefaultFragmentForEditor(
				FragmentStruct, FragmentTag);
			Item->PostEditChange();
			if (AddedFragment) Item->MarkPackageDirty();
		}

		if (AddedFragment)
		{
			if (TSharedPtr<IDetailsView> PinnedDetails = WeakDetails.Pin()) PinnedDetails->ForceRefresh();
			if (Context.RequestRefresh) Context.RequestRefresh();
		}
		return FReply::Handled();
	}

	class FPropertySectionProvider : public INI_ItemEditorSectionProvider
	{
	public:
		FPropertySectionProvider(
			FName InId,
			FText InName,
			FText InDescription,
			int32 InSortOrder,
			TSet<FName> InProperties)
			: Id(InId)
			, Name(MoveTemp(InName))
			, Description(MoveTemp(InDescription))
			, SortOrder(InSortOrder)
			, Properties(MoveTemp(InProperties))
		{
		}

		virtual FName GetSectionId() const override { return Id; }
		virtual FText GetDisplayName() const override { return Name; }
		virtual FText GetDescription() const override { return Description; }
		virtual int32 GetSortOrder() const override { return SortOrder; }

		virtual FNI_ItemEditorSectionStatus GetStatus(
			const FNI_ItemEditorSectionContext& Context) const override
		{
			FNI_ItemEditorSectionStatus Status;
			Status.State = Context.ItemDefinition.IsValid()
				? ENI_ItemEditorSectionState::Ready
				: ENI_ItemEditorSectionState::Unavailable;
			Status.Summary = Context.ItemDefinition.IsValid()
				? NI_ED_LOC("Status_Editable", "Editable")
				: NI_ED_LOC("Status_ItemInvalid", "ItemDefinition is invalid");
			return Status;
		}

		virtual TSharedRef<SWidget> BuildSectionWidget(
			const FNI_ItemEditorSectionContext& Context) override
		{
			if (UNI_ItemDefinition* Item = Context.ItemDefinition.Get())
			{
				return SNew(SScrollBox)
					+ SScrollBox::Slot()
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							CreateFilteredDetailsView(Item, Properties, &Context)
						]
						// 底部留白区域，方便用户向上滑动将下半区字段居中编辑
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SBox)
							.HeightOverride(380.0f)
						]
					];
			}
			return SNew(STextBlock).Text(NI_ED_LOC("Status_ItemInvalid", "ItemDefinition is invalid"));
		}

	protected:
		FName Id;
		FText Name;
		FText Description;
		int32 SortOrder = 100;
		TSet<FName> Properties;
	};

	class SNI_CoreItemSection final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SNI_CoreItemSection) {}
			SLATE_ARGUMENT(FNI_ItemEditorSectionContext, Context)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Context = InArgs._Context;

			// Dynamically derive GameItems root and all registered child categories (no hardcoded RequestGameplayTag strings)
			const UGameplayTagsManager& TagsManager = UGameplayTagsManager::Get();
			const FGameplayTag GameItemsRootTag = TagsManager.RequestGameplayTagDirectParent(GameItems::Container.GetTag());
			RootTagPrefix = GameItemsRootTag.IsValid()
				? (GameItemsRootTag.ToString() + TEXT("."))
				: TEXT("GameItems.");

			TSet<FString> UniqueCategories;
			if (GameItemsRootTag.IsValid())
			{
				const FGameplayTagContainer ChildTags = TagsManager.RequestGameplayTagChildren(GameItemsRootTag);
				for (const FGameplayTag& ChildTag : ChildTags)
				{
					const FString ChildStr = ChildTag.ToString();
					if (!ChildStr.StartsWith(RootTagPrefix)) continue;

					const FString Remainder = ChildStr.RightChop(RootTagPrefix.Len());
					FString FirstSegment;
					FString Rest;
					if (Remainder.Split(TEXT("."), &FirstSegment, &Rest))
					{
						if (!FirstSegment.IsEmpty()) UniqueCategories.Add(FirstSegment);
					}
					else if (!Remainder.IsEmpty())
					{
						UniqueCategories.Add(Remainder);
					}
				}
			}

			// Ensure native categories exist even in minimal/stripped tag tables
			const FGameplayTag NativeCategorySamples[] = {
				GameItems::Consumables::Category.GetTag(),
				GameItems::Craftables::Category.GetTag(),
				GameItems::Materials::Category.GetTag(),
				GameItems::Tools::Category.GetTag(),
				GameItems::Weapons::Category.GetTag(),
				GameItems::Quest::Relic.GetTag(),
				GameItems::Container.GetTag(),
				GameItems::BuildAsset::TestFurniture.GetTag()
			};
			for (const FGameplayTag& SampleTag : NativeCategorySamples)
			{
				const FString SampleStr = SampleTag.ToString();
				if (!SampleStr.StartsWith(RootTagPrefix)) continue;
				const FString Remainder = SampleStr.RightChop(RootTagPrefix.Len());
				FString FirstSegment;
				FString Rest;
				if (Remainder.Split(TEXT("."), &FirstSegment, &Rest))
				{
					if (!FirstSegment.IsEmpty()) UniqueCategories.Add(FirstSegment);
				}
				else if (!Remainder.IsEmpty())
				{
					UniqueCategories.Add(Remainder);
				}
			}

			TArray<FString> SortedCategories = UniqueCategories.Array();
			SortedCategories.Sort();
			for (const FString& Cat : SortedCategories)
			{
				CategoryOptions.Add(MakeShared<FString>(Cat));
			}
			if (CategoryOptions.Num() > 0) SelectedCategory = CategoryOptions[0];

			if (const UNI_ItemDefinition* Item = Context.ItemDefinition.Get())
			{
				const FString TagStr = Item->GetItemTag().ToString();
				if (TagStr.StartsWith(RootTagPrefix))
				{
					const FString Remainder = TagStr.RightChop(RootTagPrefix.Len());
					FString PartA;
					FString PartB;
					if (Remainder.Split(TEXT("."), &PartA, &PartB))
					{
						for (const TSharedPtr<FString>& Opt : CategoryOptions)
						{
							if (*Opt == PartA)
							{
								SelectedCategory = Opt;
								InitialSuffix = PartB;
								break;
							}
						}
					}
					else
					{
						for (const TSharedPtr<FString>& Opt : CategoryOptions)
						{
							if (*Opt == Remainder)
							{
								SelectedCategory = Opt;
								break;
							}
						}
					}
				}
			}

			CurrentSuffix = InitialSuffix;
			UpdatePreviewTagText();

			CoreDetailsView = CreateFilteredDetailsView(
				Context.ItemDefinition.Get(),
				{ TEXT("ItemTag"), TEXT("ItemCategory"), TEXT("Icon"), TEXT("DefaultFragments") },
				&Context);
			const TWeakPtr<IDetailsView> WeakCoreDetails(CoreDetailsView);
			const bool bEditable = !Context.bIsReadOnly;

			TSharedRef<SWrapBox> FragmentButtons = SNew(SWrapBox).UseAllottedSize(true);
			auto AddFragmentBtn = [&FragmentButtons, InArgs, WeakCoreDetails, bEditable](
				const FText& Label,
				UScriptStruct* Struct,
				const FGameplayTag InFragmentTag)
			{
				FragmentButtons->AddSlot()
				.Padding(0.0f, 0.0f, 6.0f, 4.0f)
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
					.ContentPadding(FMargin(8.0f, 4.0f))
					.IsEnabled(bEditable)
					.Text(Label)
					.OnClicked_Lambda([Context = InArgs._Context, Struct, InFragmentTag, WeakCoreDetails]()
					{
						return AddFragment(Context, Struct, InFragmentTag, WeakCoreDetails);
					})
				];
			};

			AddFragmentBtn(NI_ED_LOC("Btn_AddName", "+ Item Name"),
				FNI_TextFragment::StaticStruct(), FragmentTags::ItemNameFragment);
			AddFragmentBtn(NI_ED_LOC("Btn_AddFlavor", "+ Description"),
				FNI_TextFragment::StaticStruct(), FragmentTags::FlavorTextFragment);
			AddFragmentBtn(NI_ED_LOC("Btn_AddPrimaryStat", "+ Primary Stat"),
				FNI_LabeledNumberFragment::StaticStruct(),
				FragmentTags::PrimaryStatFragment);
			AddFragmentBtn(NI_ED_LOC("Btn_AddDurability", "+ Durability"),
				FNI_DurabilityFragment::StaticStruct(),
				FragmentTags::DurabilityFragment);
			AddFragmentBtn(NI_ED_LOC("Btn_AddMagazine", "+ Magazine"),
				FNI_MagazineFragment::StaticStruct(),
				FragmentTags::MagazineFragment);
			AddFragmentBtn(NI_ED_LOC("Btn_AddConsumable", "+ Consumable"),
				FNI_ConsumableFragment::StaticStruct(),
				FragmentTags::ConsumableFragment);

			ChildSlot
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					SNew(SVerticalBox)
					// 1. ItemTag 快速规范注册卡片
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
								.Padding(0.0f, 0.0f, 6.0f, 0.0f)
								[
									SNew(SImage)
									.Image(FAppStyle::GetBrush(TEXT("Icons.Edit")))
									.DesiredSizeOverride(FVector2D(14.0f, 14.0f))
									.ColorAndOpacity(FLinearColor(0.3f, 0.75f, 1.0f, 1.0f))
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SNew(STextBlock)
									.Text(NI_ED_LOC("Tag_RegistrationTitle", "Quick ItemTag Registration (Format: GameItems.A.B)"))
									.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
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
								.Padding(0.0f, 0.0f, 4.0f, 0.0f)
								[
									SNew(SBorder)
									.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
									.Padding(FMargin(6.0f, 3.0f))
									[
										SNew(STextBlock)
										.Text(FText::FromString(RootTagPrefix))
										.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
										.ColorAndOpacity(FLinearColor(0.4f, 0.75f, 1.0f, 1.0f))
									]
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(0.0f, 0.0f, 4.0f, 0.0f)
								[
									SAssignNew(CategoryComboBox, STextComboBox)
									.IsEnabled(bEditable)
									.OptionsSource(&CategoryOptions)
									.InitiallySelectedItem(SelectedCategory)
									.OnSelectionChanged(this, &SNI_CoreItemSection::OnCategorySelectionChanged)
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(0.0f, 0.0f, 4.0f, 0.0f)
								[
									SNew(STextBlock)
									.Text(FText::FromString(TEXT(".")))
									.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
								]
								+ SHorizontalBox::Slot()
								.FillWidth(1.0f)
								.VAlign(VAlign_Center)
								.Padding(0.0f, 0.0f, 8.0f, 0.0f)
								[
									SAssignNew(SuffixTextBox, SEditableTextBox)
									.IsReadOnly(!bEditable)
									.HintText(NI_ED_LOC("Tag_SuffixHint", "Enter item identifier B (e.g. Small, IronSword, Carrot)"))
									.Text(FText::FromString(InitialSuffix))
									.OnTextChanged(this, &SNI_CoreItemSection::OnSuffixTextChanged)
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SNew(SButton)
									.ButtonStyle(FAppStyle::Get(), TEXT("PrimaryButton"))
									.ContentPadding(FMargin(10.0f, 5.0f))
									.IsEnabled(bEditable)
									.Text(NI_ED_LOC("Btn_RegisterTag", "Register & Assign Tag"))
									.OnClicked(this, &SNI_CoreItemSection::OnRegisterTagClicked)
								]
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(0.0f, 2.0f, 0.0f, 0.0f)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(0.0f, 0.0f, 12.0f, 0.0f)
								[
									SNew(SBorder)
									.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
									.Padding(FMargin(6.0f, 2.0f))
									[
										SNew(STextBlock)
										.Text(this, &SNI_CoreItemSection::GetPreviewTagText)
										.ColorAndOpacity(FLinearColor(0.85f, 0.95f, 1.0f, 1.0f))
									]
								]
								+ SHorizontalBox::Slot()
								.FillWidth(1.0f)
								.VAlign(VAlign_Center)
								[
									SNew(STextBlock)
									.Text(this, &SNI_CoreItemSection::GetStatusMessage)
									.ColorAndOpacity(this, &SNI_CoreItemSection::GetStatusColor)
								]
							]
						]
					]
					// 2. 常用 Fragment 快捷追加卡片
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 10.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
						.Padding(FMargin(12.0f, 8.0f))
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(0.0f, 0.0f, 0.0f, 6.0f)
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
									.ColorAndOpacity(FLinearColor(0.35f, 0.85f, 0.45f, 1.0f))
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SNew(STextBlock)
									.Text(NI_ED_LOC("QuickAddFragmentsTitle", "Quick Add Fragments (Add directly to DefaultFragments):"))
									.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
								]
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								FragmentButtons
							]
						]
					]
					// 3. Details View
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						CoreDetailsView.ToSharedRef()
					]
					// 4. 底部充裕留白区域 (Overscroll Spacer)，方便用户向上滑动将下半区字段居中编辑
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBox)
						.HeightOverride(380.0f)
					]
				]
			];
		}

	private:
		void OnCategorySelectionChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type)
		{
			SelectedCategory = NewSelection;
			UpdatePreviewTagText();
		}

		void OnSuffixTextChanged(const FText& NewText)
		{
			CurrentSuffix = NewText.ToString().TrimStartAndEnd();
			UpdatePreviewTagText();
		}

		void UpdatePreviewTagText()
		{
			const FString Cat = SelectedCategory.IsValid() ? *SelectedCategory : TEXT("A");
			CachedPreviewTagText = FText::Format(
				NI_ED_LOC("Tag_PreviewTagFmt", "Full Tag Preview: GameItems.{0}.{1}"),
				FText::FromString(Cat),
				FText::FromString(CurrentSuffix.IsEmpty() ? TEXT("<Pending>") : CurrentSuffix));
		}

		FText GetPreviewTagText() const { return CachedPreviewTagText; }
		FText GetStatusMessage() const { return StatusMessage; }
		FSlateColor GetStatusColor() const { return bIsSuccessStatus ? FLinearColor(0.2f, 0.8f, 0.2f) : FLinearColor(0.9f, 0.3f, 0.2f); }

		FReply OnRegisterTagClicked()
		{
			if (Context.bIsReadOnly) return FReply::Handled();
			if (!SuffixTextBox.IsValid() || !SelectedCategory.IsValid()) return FReply::Handled();

			FString Suffix = SuffixTextBox->GetText().ToString().TrimStartAndEnd();
			Suffix.ReplaceInline(TEXT(" "), TEXT(""));
			Suffix.ReplaceInline(TEXT("\""), TEXT(""));
			Suffix.ReplaceInline(TEXT("'"), TEXT(""));
			if (Suffix.IsEmpty())
			{
				StatusMessage = NI_ED_LOC("Tag_ErrEmptySuffix", "Error: Please enter the identifier name (part B)!");
				bIsSuccessStatus = false;
				return FReply::Handled();
			}

			const FString FullTagStr = FString::Printf(TEXT("%s%s.%s"), *RootTagPrefix, **SelectedCategory, *Suffix);

			// Pre-validate GameplayTag syntax before any registry/INI access
			FText TagValidationError;
			if (Suffix.StartsWith(TEXT("."))
				|| Suffix.EndsWith(TEXT("."))
				|| Suffix.Contains(TEXT(".."))
				|| !UGameplayTagsManager::Get().IsValidGameplayTagString(FullTagStr, &TagValidationError))
			{
				const FText BaseFormatErr = NI_ED_LOC("Tag_InvalidFormat", "Invalid tag format! Letters, numbers, dots and underscores only.");
				StatusMessage = TagValidationError.IsEmpty()
					? BaseFormatErr
					: FText::Format(INVTEXT("{0} ({1})"), BaseFormatErr, TagValidationError);
				bIsSuccessStatus = false;
				return FReply::Handled();
			}

			UNI_ItemDefinition* CurrentItem = Context.ItemDefinition.Get();
			if (!IsValid(CurrentItem))
			{
				StatusMessage = NI_ED_LOC("Tag_ErrInvalidItem", "Error: Current ItemDefinition is invalid.");
				bIsSuccessStatus = false;
				return FReply::Handled();
			}

			// 1. 检查当前物品本身是否已经绑定了该 Tag
			const FGameplayTag ExistingTag = UGameplayTagsManager::Get().RequestGameplayTag(FName(*FullTagStr), false);
			if (ExistingTag.IsValid() && CurrentItem->GetItemTag() == ExistingTag)
			{
				StatusMessage = FText::Format(NI_ED_LOC("Tag_AlreadyBound", "Notice: Current item is already bound to this tag [{0}], no need to re-register."), FText::FromString(FullTagStr));
				bIsSuccessStatus = true;
				return FReply::Handled();
			}

			FGameplayTag TargetTag;
			bool bBoundExistingTag = false;

			// 2. 如果标签已在项目中存在，检查是否被其他物品占用；若未被任何物品占用，允许直接绑定复用
			if (ExistingTag.IsValid())
			{
				FString OccupiedAssetName;
				IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
				TArray<FAssetData> ItemAssetList;
				AssetRegistry.GetAssetsByClass(UNI_ItemDefinition::StaticClass()->GetClassPathName(), ItemAssetList, true);
				const FSoftObjectPath CurrentItemPath(CurrentItem);

				for (const FAssetData& AssetData : ItemAssetList)
				{
					UObject* LoadedObj = AssetData.FastGetAsset(false);
					if (LoadedObj == CurrentItem || AssetData.GetSoftObjectPath() == CurrentItemPath) continue;

					// 优先检查已载入内存的最新状态，避免 AssetRegistry 磁盘缓存滞后
					if (const UNI_ItemDefinition* OtherItem = Cast<UNI_ItemDefinition>(LoadedObj))
					{
						if (OtherItem->GetItemTag() == ExistingTag)
						{
							OccupiedAssetName = OtherItem->GetName();
							break;
						}
					}
					else
					{
						FString TagName;
						if (AssetData.GetTagValue(UNI_ItemDefinition::ItemTagAssetRegistryTag, TagName) && TagName == ExistingTag.ToString())
						{
							OccupiedAssetName = AssetData.AssetName.ToString();
							break;
						}
					}
				}

				if (!OccupiedAssetName.IsEmpty())
				{
					StatusMessage = FText::Format(
						NI_ED_LOC("Tag_OccupiedByOtherFmt", "Tag '{0}' is already occupied by item asset [{1}]! Cannot register duplicate tag."),
						FText::FromString(FullTagStr),
						FText::FromString(OccupiedAssetName));
					bIsSuccessStatus = false;

					FNotificationInfo Info(StatusMessage);
					Info.ExpireDuration = 5.0f;
					Info.bUseLargeFont = false;
					Info.bFireAndForget = true;
					FSlateNotificationManager::Get().AddNotification(Info);
					return FReply::Handled();
				}

				TargetTag = ExistingTag;
				bBoundExistingTag = true;
			}
			else
			{
				// 3. 标签尚未存在，安全执行全新注册写入 DefaultGameplayTags.ini
				IGameplayTagsEditorModule& TagsEditor = IGameplayTagsEditorModule::Get();
				if (!TagsEditor.AddNewGameplayTagToINI(FullTagStr, TEXT("Registered via Item Workbench"), FName(TEXT("DefaultGameplayTags.ini"))))
				{
					StatusMessage = FText::Format(NI_ED_LOC("Tag_RegisterFailed", "Registration Failed: Unable to write Tag [{0}] to config file"), FText::FromString(FullTagStr));
					bIsSuccessStatus = false;
					return FReply::Handled();
				}

				TargetTag = UGameplayTagsManager::Get().RequestGameplayTag(FName(*FullTagStr), false);
				if (!TargetTag.IsValid())
				{
					StatusMessage = FText::Format(NI_ED_LOC("Tag_RequestFailed", "Error: Tag [{0}] could not be retrieved from engine after writing"), FText::FromString(FullTagStr));
					bIsSuccessStatus = false;
					return FReply::Handled();
				}
			}

			// 仅在分类 A 精确匹配已知映射时同步 ItemCategory，未匹配分类保留用户现有 ItemCategory（避免静默清零为 None）
			TOptional<ENI_ItemCategory> ResolvedCategory;
			if (*SelectedCategory == TEXT("Consumables") || *SelectedCategory == TEXT("Food"))
			{
				ResolvedCategory = ENI_ItemCategory::Consumable;
			}
			else if (*SelectedCategory == TEXT("Building") || *SelectedCategory == TEXT("BuildAsset"))
			{
				ResolvedCategory = ENI_ItemCategory::BuildAsset;
			}
			else if (*SelectedCategory == TEXT("Craftables") || *SelectedCategory == TEXT("Materials")
				|| *SelectedCategory == TEXT("Tools") || *SelectedCategory == TEXT("Weapons")
				|| *SelectedCategory == TEXT("Ammo"))
			{
				ResolvedCategory = ENI_ItemCategory::Craftable;
			}

			{
				const FScopedTransaction Transaction(INVTEXT("Register and Apply Item Tag"));
				CurrentItem->Modify();
				CurrentItem->PreEditChange(nullptr);
				CurrentItem->SetItemTagForEditor(TargetTag);
				if (ResolvedCategory.IsSet())
				{
					CurrentItem->SetItemCategoryForEditor(ResolvedCategory.GetValue());
				}
				CurrentItem->PostEditChange();
				CurrentItem->MarkPackageDirty();
			}

			StatusMessage = bBoundExistingTag
				? FText::Format(NI_ED_LOC("Tag_BoundExistingSuccess", "Successfully bound existing unused tag: {0}"), FText::FromString(FullTagStr))
				: FText::Format(NI_ED_LOC("Tag_RegisterSuccess", "Successfully registered tag: {0}"), FText::FromString(FullTagStr));
			bIsSuccessStatus = true;

			if (CoreDetailsView.IsValid()) CoreDetailsView->ForceRefresh();
			if (Context.RequestRefresh) Context.RequestRefresh();

			return FReply::Handled();
		}

		FNI_ItemEditorSectionContext Context;
		TSharedPtr<IDetailsView> CoreDetailsView;
		FString RootTagPrefix;
		TArray<TSharedPtr<FString>> CategoryOptions;
		TSharedPtr<FString> SelectedCategory;
		TSharedPtr<STextComboBox> CategoryComboBox;
		TSharedPtr<SEditableTextBox> SuffixTextBox;
		FString InitialSuffix;
		FString CurrentSuffix;
		FText CachedPreviewTagText;
		FText StatusMessage;
		bool bIsSuccessStatus = true;
	};

	class FCoreSectionProvider final : public FPropertySectionProvider
	{
	public:
		FCoreSectionProvider()
			: FPropertySectionProvider(
				TEXT("NI.Core"),
				NI_ED_LOC("Section_Core", "Basic Information"),
				NI_ED_TIP("Section_Core", "Core identity tag, category, UI icon and default fragments (DefaultFragments). Stack size and prices should be configured in Inventory Behaviors."),
				0,
				{ TEXT("ItemTag"), TEXT("ItemCategory"), TEXT("Icon"), TEXT("DefaultFragments") })
		{
		}

		virtual FText GetDisplayName() const override
		{
			return NI_ED_LOC("Section_Core", "Basic Information");
		}

		virtual FText GetDescription() const override
		{
			return NI_ED_TIP("Section_Core", "Core identity tag, category, UI icon and default fragments (DefaultFragments). Stack size and prices should be configured in Inventory Behaviors.");
		}

		virtual void ValidateSection(const UNI_ItemDefinition* InItemDef, FDataValidationContext& ValidationContext) const override
		{
			if (!IsValid(InItemDef))
			{
				ValidationContext.AddError(NI_ED_LOC("Status_ItemInvalid", "ItemDefinition is invalid"));
				return;
			}
			if (!InItemDef->GetItemTag().IsValid())
			{
				ValidationContext.AddError(NI_ED_LOC("Status_MissingTag", "Missing unique ItemTag"));
			}
		}

		virtual FNI_ItemEditorSectionStatus GetStatus(
			const FNI_ItemEditorSectionContext& Context) const override
		{
			FNI_ItemEditorSectionStatus Status;
			const UNI_ItemDefinition* Item = Context.ItemDefinition.Get();
			if (!IsValid(Item))
			{
				Status.State = ENI_ItemEditorSectionState::Unavailable;
				Status.Summary = NI_ED_LOC("Status_ItemInvalid", "ItemDefinition is invalid");
			}
			else if (!Item->GetItemTag().IsValid())
			{
				Status.State = ENI_ItemEditorSectionState::Warning;
				Status.Summary = NI_ED_LOC("Status_MissingTag", "Missing unique ItemTag");
			}
			else
			{
				Status.State = ENI_ItemEditorSectionState::Ready;
				Status.Summary = FText::FromName(Item->GetItemTag().GetTagName());
			}
			return Status;
		}

		virtual TSharedRef<SWidget> BuildSectionWidget(
			const FNI_ItemEditorSectionContext& Context) override
		{
			if (!Context.ItemDefinition.IsValid()) return SNew(STextBlock).Text(NI_ED_LOC("Status_ItemInvalid", "ItemDefinition is invalid"));
			return SNew(SNI_CoreItemSection).Context(Context);
		}
	};

	class FWorldSectionProvider final : public FPropertySectionProvider
	{
	public:
		FWorldSectionProvider()
			: FPropertySectionProvider(
				TEXT("NI.World"),
				NI_ED_LOC("Section_World", "World & Handheld Presentation"),
				NI_ED_TIP("Section_World", "Configure drop meshes, held meshes, attach socket and optional equipped actors. Pure inventory items can leave actors empty."),
				10,
				{ TEXT("WorldStaticMesh"), TEXT("HandStaticMesh"),
					TEXT("HandSkeletalMesh"), TEXT("AttachSocket"),
					TEXT("HeldRelativeTransform"),
					TEXT("PickupActorClass"), TEXT("EquippedActorClass") })
		{
		}

		virtual FText GetDisplayName() const override
		{
			return NI_ED_LOC("Section_World", "World & Handheld Presentation");
		}

		virtual FText GetDescription() const override
		{
			return NI_ED_TIP("Section_World", "Configure drop meshes, held meshes, attach socket and optional equipped actors. Pure inventory items can leave actors empty.");
		}

		virtual TSharedRef<SWidget> BuildSectionWidget(
			const FNI_ItemEditorSectionContext& Context) override
		{
			UNI_ItemDefinition* Item = Context.ItemDefinition.Get();
			if (!IsValid(Item)) return SNew(STextBlock).Text(NI_ED_LOC("WorldInvalid", "ItemDefinition has expired."));

			TSharedRef<IDetailsView> WorldDetails = CreateFilteredDetailsView(Item, Properties, &Context);
			const TWeakPtr<IDetailsView> WeakWorldDetails(WorldDetails);
			const bool bEditable = !Context.bIsReadOnly;

			return SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 8.0f)
					[
						SNew(SWrapBox)
						.UseAllottedSize(true)
						+ SWrapBox::Slot()
						.Padding(0.0f, 0.0f, 8.0f, 4.0f)
						[
							SNew(SButton)
							.IsEnabled(bEditable)
							.Text(NI_ED_LOC("Btn_UseGenericPickup", "Use Generic Pickup Actor"))
							.OnClicked_Lambda([Context, WeakWorldDetails]()
							{
								if (Context.bIsReadOnly) return FReply::Handled();
								if (UNI_ItemDefinition* Definition = Context.ItemDefinition.Get())
								{
									const FScopedTransaction Transaction(INVTEXT("Use Generic Pickup Actor"));
									Definition->SetPickupActorClassForEditor(ANI_ItemBaseActor::StaticClass());
								}
								if (TSharedPtr<IDetailsView> Pinned = WeakWorldDetails.Pin()) Pinned->ForceRefresh();
								if (Context.RequestRefresh) Context.RequestRefresh();
								return FReply::Handled();
							})
						]
						+ SWrapBox::Slot()
						.Padding(0.0f, 0.0f, 8.0f, 4.0f)
						[
							SNew(SButton)
							.IsEnabled(bEditable)
							.Text(NI_ED_LOC("Btn_InventoryOnly", "Inventory Only (No World Actor)"))
							.OnClicked_Lambda([Context, WeakWorldDetails]()
							{
								if (Context.bIsReadOnly) return FReply::Handled();
								if (UNI_ItemDefinition* Definition = Context.ItemDefinition.Get())
								{
									const FScopedTransaction Transaction(INVTEXT("Disable World Pickup Actor"));
									Definition->SetPickupActorClassForEditor(nullptr);
								}
								if (TSharedPtr<IDetailsView> Pinned = WeakWorldDetails.Pin()) Pinned->ForceRefresh();
								if (Context.RequestRefresh) Context.RequestRefresh();
								return FReply::Handled();
							})
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						WorldDetails
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBox)
						.HeightOverride(380.0f)
					]
				];
		}
	};

	class FBehaviorsSectionProvider final : public FPropertySectionProvider
	{
	public:
		FBehaviorsSectionProvider()
			: FPropertySectionProvider(
				TEXT("NI.Behaviors"),
				NI_ED_LOC("Section_Inventory", "Inventory Behaviors"),
				NI_ED_TIP("Section_Inventory", "Configure stack limits, economy buy/sell prices, and behavior fragments."),
				20,
				{ TEXT("MaxStackSize"), TEXT("BuyPrice"), TEXT("SellPrice"),
					TEXT("DefaultFragments") })
		{
		}

		virtual FText GetDisplayName() const override
		{
			return NI_ED_LOC("Section_Inventory", "Inventory Behaviors");
		}

		virtual FText GetDescription() const override
		{
			return NI_ED_TIP("Section_Inventory", "Configure stack limits, economy buy/sell prices, and behavior fragments.");
		}

		virtual TSharedRef<SWidget> BuildSectionWidget(
			const FNI_ItemEditorSectionContext& Context) override
		{
			UNI_ItemDefinition* Item = Context.ItemDefinition.Get();
			if (!IsValid(Item)) return SNew(STextBlock).Text(NI_ED_LOC("BehaviorsInvalid", "ItemDefinition has expired."));

			TSharedRef<IDetailsView> BehaviorDetails = CreateFilteredDetailsView(Item, Properties, &Context);
			const TWeakPtr<IDetailsView> WeakBehaviorDetails(BehaviorDetails);
			const bool bEditable = !Context.bIsReadOnly;

			TSharedRef<SWrapBox> Buttons = SNew(SWrapBox).UseAllottedSize(true);
			auto AddButton = [&Buttons, Context, WeakBehaviorDetails, bEditable](
				const FText& Label,
				UScriptStruct* Struct,
				const FGameplayTag Tag)
			{
				Buttons->AddSlot()
				.Padding(0.0f, 0.0f, 8.0f, 4.0f)
				[
					SNew(SButton)
					.IsEnabled(bEditable)
					.Text(Label)
					.OnClicked_Lambda([Context, Struct, Tag, WeakBehaviorDetails]()
					{
						return AddFragment(Context, Struct, Tag, WeakBehaviorDetails);
					})
				];
			};

			AddButton(NI_ED_LOC("Btn_AddName", "+ Item Name"),
				FNI_TextFragment::StaticStruct(), FragmentTags::ItemNameFragment);
			AddButton(NI_ED_LOC("Btn_AddFlavor", "+ Description"),
				FNI_TextFragment::StaticStruct(), FragmentTags::FlavorTextFragment);
			AddButton(NI_ED_LOC("Btn_AddPrimaryStat", "+ Primary Stat"),
				FNI_LabeledNumberFragment::StaticStruct(),
				FragmentTags::PrimaryStatFragment);
			AddButton(NI_ED_LOC("Btn_AddDurability", "+ Durability"),
				FNI_DurabilityFragment::StaticStruct(),
				FragmentTags::DurabilityFragment);
			AddButton(NI_ED_LOC("Btn_AddMagazine", "+ Magazine"),
				FNI_MagazineFragment::StaticStruct(),
				FragmentTags::MagazineFragment);
			AddButton(NI_ED_LOC("Btn_AddConsumable", "+ Add Consumable"),
				FNI_ConsumableFragment::StaticStruct(),
				FragmentTags::ConsumableFragment);

			return SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 8.0f)
					[
						Buttons
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						BehaviorDetails
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBox)
						.HeightOverride(380.0f)
					]
				];
		}
	};

	class FAdvancedSectionProvider final : public INI_ItemEditorSectionProvider
	{
	public:
		FAdvancedSectionProvider()
		{
			if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
			{
				AssetAddedHandle = AssetRegistry->OnAssetAdded().AddRaw(this, &FAdvancedSectionProvider::HandleAssetRegistryChanged);
				AssetRemovedHandle = AssetRegistry->OnAssetRemoved().AddRaw(this, &FAdvancedSectionProvider::HandleAssetRegistryChanged);
				AssetUpdatedHandle = AssetRegistry->OnAssetUpdated().AddRaw(this, &FAdvancedSectionProvider::HandleAssetRegistryChanged);
				AssetUpdatedOnDiskHandle = AssetRegistry->OnAssetUpdatedOnDisk().AddRaw(this, &FAdvancedSectionProvider::HandleAssetRegistryChanged);
				AssetRenamedHandle = AssetRegistry->OnAssetRenamed().AddRaw(this, &FAdvancedSectionProvider::HandleAssetRenamed);
			}
			ObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddRaw(
				this, &FAdvancedSectionProvider::HandleObjectPropertyChanged);
		}

		virtual ~FAdvancedSectionProvider() override
		{
			if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
			{
				if (AssetAddedHandle.IsValid()) AssetRegistry->OnAssetAdded().Remove(AssetAddedHandle);
				if (AssetRemovedHandle.IsValid()) AssetRegistry->OnAssetRemoved().Remove(AssetRemovedHandle);
				if (AssetUpdatedHandle.IsValid()) AssetRegistry->OnAssetUpdated().Remove(AssetUpdatedHandle);
				if (AssetUpdatedOnDiskHandle.IsValid()) AssetRegistry->OnAssetUpdatedOnDisk().Remove(AssetUpdatedOnDiskHandle);
				if (AssetRenamedHandle.IsValid()) AssetRegistry->OnAssetRenamed().Remove(AssetRenamedHandle);
			}
			if (ObjectPropertyChangedHandle.IsValid())
			{
				FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ObjectPropertyChangedHandle);
			}
		}

		virtual FName GetSectionId() const override { return TEXT("NI.Advanced"); }
		virtual FText GetDisplayName() const override
		{
			return NI_ED_LOC("Section_Advanced", "Raw Definition Details");
		}
		virtual FText GetDescription() const override
		{
			return NI_ED_TIP("Section_Advanced", "Inspect and edit all raw properties of the underlying ItemDefinition.");
		}
		virtual int32 GetSortOrder() const override { return 900; }

		void InvalidateConflictCache() const
		{
			bConflictIndexDirty = true;
			CachedAssetsByTag.Reset();
		}

		/**
		 * 基于事件失效缓存，寻找与当前 ItemDefinition 冲突（重复使用相同有效 ItemTag）的其他物品资产。
		 * 优先读取内存已加载对象最新状态，再回退 AssetRegistry 磁盘元数据。
		 */
		TArray<FAssetData> FindConflictingItemDefinitions(const UNI_ItemDefinition* CurrentItem) const
		{
			TArray<FAssetData> Conflicts;
			if (!IsValid(CurrentItem)) return Conflicts;

			const FGameplayTag CurrentTag = CurrentItem->GetItemTag();
			if (!CurrentTag.IsValid()) return Conflicts;

			EnsureConflictIndexBuilt();

			const FString CurrentTagStr = CurrentTag.ToString();
			const FSoftObjectPath CurrentItemPath(CurrentItem);
			TSet<FSoftObjectPath> SeenPaths;

			if (const TArray<FAssetData>* MatchingAssets = CachedAssetsByTag.Find(CurrentTagStr))
			{
				for (const FAssetData& AssetData : *MatchingAssets)
				{
					const UObject* LoadedObj = AssetData.FastGetAsset(false);
					const FSoftObjectPath CandidatePath = AssetData.GetSoftObjectPath();
					if (LoadedObj == CurrentItem || CandidatePath == CurrentItemPath) continue;
					if (SeenPaths.Contains(CandidatePath)) continue;

					// 若资产在内存中已修改了 Tag，以内存最新值为准
					if (const UNI_ItemDefinition* LoadedDef = Cast<UNI_ItemDefinition>(LoadedObj))
					{
						if (LoadedDef->GetItemTag() != CurrentTag) continue;
					}

					SeenPaths.Add(CandidatePath);
					Conflicts.Add(AssetData);
				}
			}

			// 补充检测尚未进入 AssetRegistry 的内存资产（例如未保存的新建资产或自动化测试资产）
			for (TObjectIterator<UNI_ItemDefinition> It; It; ++It)
			{
				const UNI_ItemDefinition* Candidate = *It;
				if (!IsValid(Candidate) || Candidate == CurrentItem) continue;
				if (Candidate->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)) continue;
				if (!Candidate->IsAsset()) continue;
				if (Candidate->GetItemTag() != CurrentTag) continue;

				const FSoftObjectPath CandidatePath(Candidate);
				if (CandidatePath == CurrentItemPath || SeenPaths.Contains(CandidatePath)) continue;

				SeenPaths.Add(CandidatePath);
				Conflicts.Add(FAssetData(Candidate));
			}

			return Conflicts;
		}

		virtual void ValidateSection(const UNI_ItemDefinition* InItemDef, FDataValidationContext& ValidationContext) const override
		{
			if (!IsValid(InItemDef)) return;

			const TArray<FAssetData> Conflicts = FindConflictingItemDefinitions(InItemDef);
			for (const FAssetData& ConflictAsset : Conflicts)
			{
				ValidationContext.AddError(FText::Format(
					NI_ED_LOC("Tag_OccupiedByOtherFmt", "Tag '{0}' is already occupied by item asset [{1}]! Cannot register duplicate tag."),
					FText::FromString(InItemDef->GetItemTag().ToString()),
					FText::FromString(ConflictAsset.GetObjectPathString())));
			}
		}

		virtual FNI_ItemEditorSectionStatus GetStatus(
			const FNI_ItemEditorSectionContext& Context) const override
		{
			FNI_ItemEditorSectionStatus Status;
			const UNI_ItemDefinition* Item = Context.ItemDefinition.Get();
			if (!IsValid(Item))
			{
				Status.State = ENI_ItemEditorSectionState::Unavailable;
				Status.Summary = NI_ED_LOC("AdvancedStatus_Unavailable", "ItemDefinition is invalid");
				return Status;
			}

			const TArray<FAssetData> Conflicts = FindConflictingItemDefinitions(Item);
			if (Conflicts.Num() > 0)
			{
				Status.State = ENI_ItemEditorSectionState::Warning;
				Status.Summary = FText::Format(
					NI_ED_LOC("AdvancedStatus_ConflictFmt", "⚠️ Tag duplicate: conflicts with {0} asset(s)"),
					FText::AsNumber(Conflicts.Num()));
				return Status;
			}

			Status.State = ENI_ItemEditorSectionState::Ready;
			Status.Summary = NI_ED_LOC("AdvancedStatus_NoConflict", "No duplicate tag configuration");
			return Status;
		}

		virtual TSharedRef<SWidget> BuildSectionWidget(
			const FNI_ItemEditorSectionContext& Context) override
		{
			UNI_ItemDefinition* Item = Context.ItemDefinition.Get();
			if (!IsValid(Item)) return SNew(STextBlock).Text(NI_ED_LOC("AdvancedStatus_Unavailable", "ItemDefinition is invalid"));

			const TArray<FAssetData> Conflicts = FindConflictingItemDefinitions(Item);

			FDataValidationContext ValidationContext;
			if (INormalInventoryEditorModule::IsAvailable())
			{
				INormalInventoryEditorModule::Get().ValidateItemDefinition(Item, ValidationContext);
			}

			TSharedRef<SVerticalBox> ContentBox = SNew(SVerticalBox);

			// 1. 如果存在 Tag 冲突，顶部显示明确的红色警告提示框和冲突资产清单
			if (Conflicts.Num() > 0)
			{
				FString ConflictListStr;
				for (const FAssetData& ConflictAsset : Conflicts)
				{
					ConflictListStr += FString::Printf(TEXT("• %s\n"), *ConflictAsset.GetObjectPathString());
				}

				ContentBox->AddSlot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 10.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
						.BorderBackgroundColor(FLinearColor(0.8f, 0.15f, 0.1f, 1.0f))
						.Padding(10.0f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::Format(
									NI_ED_LOC("Advanced_ConflictWarningFmt",
										"⚠️ Diagnostic Warning: Current ItemTag [{0}] is duplicated across {1} item asset(s)!\n"
										"ItemTag represents a unique item identity; duplicate tags cause lookup overwrite or unexpected stacking:"),
									FText::FromString(Item->GetItemTag().ToString()),
									FText::AsNumber(Conflicts.Num())))
								.AutoWrapText(true)
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(0.0f, 6.0f, 0.0f, 0.0f)
							[
								SNew(STextBlock)
								.Text(FText::FromString(ConflictListStr))
								.AutoWrapText(true)
							]
						]
					];
			}

			// 2. 跨分区资产校验结果卡片
			{
				TSharedRef<SVerticalBox> ValidationBox = SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 4.0f)
					[
						SNew(STextBlock)
						.Text(NI_ED_LOC("Advanced_ValidationTitle", "Cross-Section Validation Diagnostics"))
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					];

				if (ValidationContext.GetIssues().IsEmpty())
				{
					ValidationBox->AddSlot()
						.AutoHeight()
						[
							SNew(STextBlock)
							.Text(NI_ED_LOC("Advanced_ValidationClean", "✓ All workbench section validations passed."))
							.ColorAndOpacity(FLinearColor(0.35f, 0.9f, 0.5f, 1.0f))
						];
				}
				else
				{
					for (const FDataValidationContext::FIssue& Issue : ValidationContext.GetIssues())
					{
						const FText IssueText = Issue.TokenizedMessage.IsValid()
							? Issue.TokenizedMessage->ToText()
							: Issue.Message;
						const FLinearColor IssueColor = (Issue.Severity == EMessageSeverity::Error)
							? FLinearColor(1.0f, 0.45f, 0.35f, 1.0f)
							: FLinearColor(1.0f, 0.8f, 0.35f, 1.0f);
						ValidationBox->AddSlot()
							.AutoHeight()
							.Padding(0.0f, 2.0f, 0.0f, 0.0f)
							[
								SNew(STextBlock)
								.Text(FText::Format(INVTEXT("• {0}"), IssueText))
								.ColorAndOpacity(IssueColor)
								.AutoWrapText(true)
							];
					}
				}

				ContentBox->AddSlot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 10.0f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
						.Padding(10.0f)
						[
							ValidationBox
						]
					];
			}

			// 3. 基础身份与说明信息
			ContentBox->AddSlot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 10.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
					.Padding(10.0f)
					[
						SNew(STextBlock)
						.Text(FText::Format(
							NI_ED_LOC("Advanced_InfoFmt",
								"Asset: {0}\nPrimary Asset ID: {1}\nItemTag: {2}\n\n"
								"ItemDefinition only stores authoritative inventory data and lightweight links. "
								"Weapon, Plant, Codex, etc. parameters are preserved in their respective definitions. "
								"Detaching will not delete any assets."),
							FText::FromString(Item->GetPathName()),
							FText::FromString(Item->GetPrimaryAssetId().ToString()),
							FText::FromString(Item->GetItemTag().ToString())))
						.AutoWrapText(true)
					]
				];

			// 4. 全量底层原始属性 DetailsView（附带 FNI_ItemEditorPropertyFilter 与只读权限保护）
			ContentBox->AddSlot()
				.AutoHeight()
				.Padding(0.0f, 4.0f, 0.0f, 6.0f)
				[
					SNew(STextBlock)
					.Text(NI_ED_LOC("Advanced_RawPropertiesTitle", "All Underlying ItemDefinition Properties"))
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
				];

			ContentBox->AddSlot()
				.AutoHeight()
				[
					CreateFilteredDetailsView(Item, TSet<FName>(), &Context)
				];

			ContentBox->AddSlot()
				.AutoHeight()
				[
					SNew(SBox)
					.HeightOverride(380.0f)
				];

			return SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					ContentBox
				];
		}

	private:
		void HandleAssetRegistryChanged(const FAssetData& AssetData)
		{
			if (AssetData.AssetClassPath == UNI_ItemDefinition::StaticClass()->GetClassPathName()
				|| AssetData.TagsAndValues.Contains(UNI_ItemDefinition::ItemTagAssetRegistryTag))
			{
				InvalidateConflictCache();
			}
		}

		void HandleAssetRenamed(const FAssetData& AssetData, const FString&)
		{
			HandleAssetRegistryChanged(AssetData);
		}

		void HandleObjectPropertyChanged(UObject* ChangedObject, FPropertyChangedEvent&)
		{
			if (Cast<UNI_ItemDefinition>(ChangedObject))
			{
				InvalidateConflictCache();
			}
		}

		void EnsureConflictIndexBuilt() const
		{
			if (!bConflictIndexDirty) return;
			bConflictIndexDirty = false;
			CachedAssetsByTag.Reset();

			const IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
			if (!AssetRegistry) return;

			TArray<FAssetData> AssetList;
			FARFilter Filter;
			Filter.ClassPaths.Add(UNI_ItemDefinition::StaticClass()->GetClassPathName());
			Filter.bRecursiveClasses = true;
			AssetRegistry->GetAssets(Filter, AssetList);

			for (const FAssetData& AssetData : AssetList)
			{
				FString FoundTagStr;
				if (const UNI_ItemDefinition* LoadedDef = Cast<UNI_ItemDefinition>(AssetData.FastGetAsset(false)))
				{
					if (LoadedDef->GetItemTag().IsValid()) FoundTagStr = LoadedDef->GetItemTag().ToString();
				}
				else
				{
					AssetData.GetTagValue(UNI_ItemDefinition::ItemTagAssetRegistryTag, FoundTagStr);
				}

				if (!FoundTagStr.IsEmpty())
				{
					CachedAssetsByTag.FindOrAdd(FoundTagStr).Add(AssetData);
				}
			}
		}

		mutable TMap<FString, TArray<FAssetData>> CachedAssetsByTag;
		mutable bool bConflictIndexDirty = true;
		FDelegateHandle AssetAddedHandle;
		FDelegateHandle AssetRemovedHandle;
		FDelegateHandle AssetUpdatedHandle;
		FDelegateHandle AssetUpdatedOnDiskHandle;
		FDelegateHandle AssetRenamedHandle;
		FDelegateHandle ObjectPropertyChangedHandle;
	};
}

class FNormalInventoryEditorModule final : public INormalInventoryEditorModule
{
public:
	virtual void StartupModule() override
	{
		TextureBrushCache = MakeUnique<NI_ItemEditorUI::FNI_TextureBrushCache>();
		NI_ItemEditorUI::GActiveBrushCache = TextureBrushCache.Get();

		AssetsPreDeleteHandle = FEditorDelegates::OnAssetsPreDelete.AddRaw(
			this, &FNormalInventoryEditorModule::HandleAssetsPreDelete);
		PreForceDeleteHandle = FEditorDelegates::OnPreForceDeleteObjects.AddRaw(
			this, &FNormalInventoryEditorModule::HandleAssetsPreDelete);

		FNI_EditorLoc::InitializeIfNeeded();

		RegisterItemEditorSection(MakeShared<NI_ItemEditor::FCoreSectionProvider>());
		RegisterItemEditorSection(MakeShared<NI_ItemEditor::FWorldSectionProvider>());
		RegisterItemEditorSection(MakeShared<NI_ItemEditor::FBehaviorsSectionProvider>());
		RegisterItemEditorSection(MakeShared<NI_ItemEditor::FAdvancedSectionProvider>());
	}

	virtual void ShutdownModule() override
	{
		if (AssetsPreDeleteHandle.IsValid())
		{
			FEditorDelegates::OnAssetsPreDelete.Remove(AssetsPreDeleteHandle);
			AssetsPreDeleteHandle.Reset();
		}
		if (PreForceDeleteHandle.IsValid())
		{
			FEditorDelegates::OnPreForceDeleteObjects.Remove(PreForceDeleteHandle);
			PreForceDeleteHandle.Reset();
		}

		Providers.Reset();
		NI_ItemEditorUI::GActiveBrushCache = nullptr;
		if (TextureBrushCache.IsValid())
		{
			TextureBrushCache->Reset();
			TextureBrushCache.Reset();
		}

		FNI_EditorLoc::Shutdown();
	}

	virtual void RegisterItemEditorSection(
		const TSharedRef<INI_ItemEditorSectionProvider>& Provider) override
	{
		const FName SectionId = Provider->GetSectionId();
		Providers.RemoveAll(
			[SectionId](const TSharedRef<INI_ItemEditorSectionProvider>& Existing)
			{
				return Existing->GetSectionId() == SectionId;
			});
		Providers.Add(Provider);
		SectionsChanged.Broadcast();
	}

	virtual void UnregisterItemEditorSection(const FName SectionId) override
	{
		const int32 Removed = Providers.RemoveAll(
			[SectionId](const TSharedRef<INI_ItemEditorSectionProvider>& Existing)
			{
				return Existing->GetSectionId() == SectionId;
			});
		if (Removed > 0) SectionsChanged.Broadcast();
	}

	virtual TArray<TSharedRef<INI_ItemEditorSectionProvider>>
		GetItemEditorSections() const override
	{
		return Providers;
	}

	virtual FNI_OnItemEditorSectionsChanged&
		OnItemEditorSectionsChanged() override
	{
		return SectionsChanged;
	}

	virtual FNI_OnItemWorkbenchLanguageChanged&
		OnItemWorkbenchLanguageChanged() override
	{
		return LanguageChanged;
	}

	virtual void BroadcastItemWorkbenchLanguageChanged() override
	{
		FNI_EditorLoc::ApplyDetailsLocalization();
		LanguageChanged.Broadcast();
	}

	virtual EDataValidationResult ValidateItemDefinition(
		const UNI_ItemDefinition* InItemDef,
		FDataValidationContext& ValidationContext) const override
	{
		if (!IsValid(InItemDef))
		{
			ValidationContext.AddError(NI_ED_LOC("Status_ItemInvalid", "ItemDefinition is invalid"));
			return EDataValidationResult::Invalid;
		}

		for (const TSharedRef<INI_ItemEditorSectionProvider>& Provider : Providers)
		{
			Provider->ValidateSection(InItemDef, ValidationContext);
		}

		return ValidationContext.GetNumErrors() > 0
			? EDataValidationResult::Invalid
			: EDataValidationResult::Valid;
	}

	virtual TSharedRef<SWidget> CreateItemWorkbenchWidget(UNI_ItemDefinition* Asset) override
	{
		return SNew(SNI_ItemDefinitionEditor)
			.ItemDefinition(Asset);
	}

	virtual TArray<FName> GetWorkbenchAvailableSectionIds(const TSharedRef<SWidget>& WorkbenchWidget) const override
	{
		if (WorkbenchWidget->GetType() != TEXT("SNI_ItemDefinitionEditor")) return TArray<FName>();
		return StaticCastSharedRef<SNI_ItemDefinitionEditor>(WorkbenchWidget)->GetAvailableSectionIds();
	}

	virtual void ActivateWorkbenchSection(const TSharedRef<SWidget>& WorkbenchWidget, FName SectionId) const override
	{
		if (WorkbenchWidget->GetType() != TEXT("SNI_ItemDefinitionEditor")) return;
		StaticCastSharedRef<SNI_ItemDefinitionEditor>(WorkbenchWidget)->ActivateSection(SectionId);
	}

	virtual FName GetWorkbenchSelectedSectionId(const TSharedRef<SWidget>& WorkbenchWidget) const override
	{
		if (WorkbenchWidget->GetType() != TEXT("SNI_ItemDefinitionEditor")) return NAME_None;
		return StaticCastSharedRef<SNI_ItemDefinitionEditor>(WorkbenchWidget)->GetSelectedSectionId();
	}

	virtual TSharedPtr<SWidget> GetWorkbenchActiveSectionContent(const TSharedRef<SWidget>& WorkbenchWidget) const override
	{
		if (WorkbenchWidget->GetType() != TEXT("SNI_ItemDefinitionEditor")) return nullptr;
		return StaticCastSharedRef<SNI_ItemDefinitionEditor>(WorkbenchWidget)->GetActiveSectionContent();
	}

	virtual void TriggerWorkbenchContextRefresh(const TSharedRef<SWidget>& WorkbenchWidget) const override
	{
		if (WorkbenchWidget->GetType() != TEXT("SNI_ItemDefinitionEditor")) return;
		StaticCastSharedRef<SNI_ItemDefinitionEditor>(WorkbenchWidget)->TriggerSectionContextRefresh();
	}

private:
	void HandleAssetsPreDelete(const TArray<UObject*>& ObjectsToDelete)
	{
		if (TextureBrushCache.IsValid())
		{
			TextureBrushCache->RemoveTextures(ObjectsToDelete);
		}
	}

	TUniquePtr<NI_ItemEditorUI::FNI_TextureBrushCache> TextureBrushCache;
	FDelegateHandle AssetsPreDeleteHandle;
	FDelegateHandle PreForceDeleteHandle;
	TArray<TSharedRef<INI_ItemEditorSectionProvider>> Providers;
	FNI_OnItemEditorSectionsChanged SectionsChanged;
	FNI_OnItemWorkbenchLanguageChanged LanguageChanged;
};

IMPLEMENT_MODULE(FNormalInventoryEditorModule, NormalInventoryEditor)

#undef LOCTEXT_NAMESPACE
