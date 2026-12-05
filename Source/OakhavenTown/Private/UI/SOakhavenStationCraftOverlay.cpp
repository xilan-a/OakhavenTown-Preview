// Copyright @Cooker Dev

#include "UI/SOakhavenStationCraftOverlay.h"

#include "Components/NI_InventoryBaseComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Ports/EGA_CorePorts.h"
#include "Styling/CoreStyle.h"
#include "Types/C_OakhavenTags.h"
#include "Types/EGA_EpistemicContractTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace OakhavenStationCraftUI
{
	static FLinearColor ColorPanelBg() { return FLinearColor(0.08f, 0.06f, 0.05f, 0.96f); }
	static FLinearColor ColorHeaderBg() { return FLinearColor(0.15f, 0.11f, 0.08f, 1.0f); }
	static FLinearColor ColorCardBg() { return FLinearColor(0.13f, 0.11f, 0.09f, 0.96f); }
	static FLinearColor ColorAccentGold() { return FLinearColor(0.98f, 0.80f, 0.34f, 1.0f); }
	static FLinearColor ColorTextPrimary() { return FLinearColor(0.96f, 0.93f, 0.87f, 1.0f); }
	static FLinearColor ColorTextMuted() { return FLinearColor(0.75f, 0.70f, 0.63f, 1.0f); }
	static FLinearColor ColorSuccess() { return FLinearColor(0.46f, 0.90f, 0.56f, 1.0f); }
	static FLinearColor ColorWarn() { return FLinearColor(0.98f, 0.54f, 0.32f, 1.0f); }
	static FLinearColor ColorButtonReady() { return FLinearColor(0.58f, 0.40f, 0.14f, 1.0f); }
	static FLinearColor ColorButtonDisabled() { return FLinearColor(0.22f, 0.20f, 0.18f, 0.85f); }

	static FText ResolveFriendlyItemName(const FGameplayTag& ItemTag)
	{
		if (!ItemTag.IsValid()) return NSLOCTEXT("OakhavenTown", "StationCraftUnknownItem", "未知物品");
		const FText Display = OakhavenTags::GetItemDisplayName(ItemTag);
		return Display.IsEmpty() ? FText::FromName(ItemTag.GetTagName()) : Display;
	}
}

SOakhavenStationCraftOverlay::~SOakhavenStationCraftOverlay()
{
	UnbindInventoryDelegate();
}

void SOakhavenStationCraftOverlay::Construct(const FArguments& InArgs)
{
	OwningPlayerController = InArgs._OwningPlayerController;
	StationActor = InArgs._StationActor;
	PlayerInventory = InArgs._PlayerInventory;
	LocalPlayerEntityId = InArgs._LocalPlayerEntityId;
	LocalPlayerDisplayName = InArgs._LocalPlayerDisplayName;
	OnRequestClose = InArgs._OnRequestClose;
	OnExecuteRecipe = InArgs._OnExecuteRecipe;

	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SNew(SBorder)
			.BorderImage(WhiteBrush)
			.BorderBackgroundColor(FLinearColor(0.02f, 0.02f, 0.02f, 0.58f))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.WidthOverride(700.0f)
				.MaxDesiredHeight(560.0f)
				[
					SNew(SBorder)
					.BorderImage(WhiteBrush)
					.BorderBackgroundColor(OakhavenStationCraftUI::ColorPanelBg())
					.Padding(FMargin(18.0f))
					[
						SNew(SVerticalBox)

						// Header bar
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 0.0f, 0.0f, 10.0f)
						[
							SNew(SBorder)
							.BorderImage(WhiteBrush)
							.BorderBackgroundColor(OakhavenStationCraftUI::ColorHeaderBg())
							.Padding(FMargin(12.0f, 10.0f))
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
										SAssignNew(StationTitleText, STextBlock)
										.Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
										.ColorAndOpacity(OakhavenStationCraftUI::ColorAccentGold())
										.Text(NSLOCTEXT("OakhavenTown", "StationCraftDefaultTitle", "生产工位"))
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(0.0f, 4.0f, 0.0f, 0.0f)
									[
										SAssignNew(StationOwnerAndAuthText, STextBlock)
										.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
										.ColorAndOpacity(OakhavenStationCraftUI::ColorTextMuted())
										.AutoWrapText(true)
										.Text(FText::GetEmpty())
									]
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(12.0f, 0.0f, 0.0f, 0.0f)
								[
									SNew(SButton)
									.ButtonColorAndOpacity(FLinearColor(0.32f, 0.16f, 0.14f, 1.0f))
									.OnClicked(this, &SOakhavenStationCraftOverlay::HandleCloseClicked)
									[
										SNew(STextBlock)
										.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
										.ColorAndOpacity(OakhavenStationCraftUI::ColorTextPrimary())
										.Text(NSLOCTEXT("OakhavenTown", "StationCraftCloseBtn", "关闭 [Esc]"))
									]
								]
							]
						]

						// Live feedback banner
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 0.0f, 0.0f, 10.0f)
						[
							SAssignNew(FeedbackBannerText, STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
							.ColorAndOpacity(OakhavenStationCraftUI::ColorSuccess())
							.AutoWrapText(true)
							.Text(NSLOCTEXT("OakhavenTown", "StationCraftReadyTip", "选择配方执行真实制作（玩家与镇民共用同一套权威原料、权限与回执校验）。"))
						]

						// Recipe list scroll area
						+ SVerticalBox::Slot()
						.FillHeight(1.0f)
						[
							SNew(SScrollBox)
							+ SScrollBox::Slot()
							[
								SAssignNew(RecipeListBox, SVerticalBox)
							]
						]
					]
				]
			]
		]
	];

	BindInventoryDelegate();
	RefreshStationView();
}

FReply SOakhavenStationCraftOverlay::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		OnRequestClose.ExecuteIfBound();
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

void SOakhavenStationCraftOverlay::RefreshStationView()
{
	if (!RecipeListBox.IsValid()) return;
	RecipeListBox->ClearChildren();
	CachedRecipeCount = 0;

	AActor* Station = StationActor.Get();
	const IEGA_ParameterizedStationPort* StationPort = Cast<IEGA_ParameterizedStationPort>(Station);
	if (!IsValid(Station) || !StationPort)
	{
		if (StationTitleText.IsValid())
		{
			StationTitleText->SetText(NSLOCTEXT("OakhavenTown", "StationCraftInvalid", "工位不可用"));
		}
		return;
	}

	if (StationTitleText.IsValid())
	{
		StationTitleText->SetText(StationPort->GetStationDisplayName());
	}

	const FName OwnerId = StationPort->GetStationOwnerEntityId();
	if (StationOwnerAndAuthText.IsValid())
	{
		const FString OwnerLabel = OwnerId.IsNone()
			? TEXT("公共工位（所有镇民与玩家均可自由使用）")
			: FString::Printf(TEXT("归属：%s（非归属人需先经对话达成借用/租用契约授权）"), *OwnerId.ToString());
		StationOwnerAndAuthText->SetText(FText::FromString(OwnerLabel));
	}

	TArray<FEGA_StationRecipeSpec> Recipes;
	StationPort->GetStationRecipes(Recipes);

	const APlayerController* PC = OwningPlayerController.Get();
	const AActor* InstigatorActor = (IsValid(PC) && IsValid(PC->GetPawn()))
		? static_cast<const AActor*>(PC->GetPawn())
		: static_cast<const AActor*>(PC);

	for (const FEGA_StationRecipeSpec& Recipe : Recipes)
	{
		FString ErrorCode;
		FString BlockedReason;
		const bool bCanExecute = StationPort->CanActorExecuteStationRecipe(
			InstigatorActor, LocalPlayerEntityId, Recipe.RecipeId, ErrorCode, BlockedReason);
		RecipeListBox->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				BuildRecipeCard(Recipe, bCanExecute, BlockedReason)
			];
		++CachedRecipeCount;
	}

	if (CachedRecipeCount == 0)
	{
		RecipeListBox->AddSlot()
			.AutoHeight()
			.Padding(4.0f)
			[
				SNew(STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 11))
				.ColorAndOpacity(OakhavenStationCraftUI::ColorTextMuted())
				.Text(NSLOCTEXT("OakhavenTown", "StationCraftEmptyRecipes", "该工位暂未声明可执行配方。"))
			];
	}
}

void SOakhavenStationCraftOverlay::ShowServerResultFeedback(bool bSucceeded, const FString& Message)
{
	bFeedbackWasSuccess = bSucceeded;
	LastFeedbackText = Message;
	if (FeedbackBannerText.IsValid())
	{
		FeedbackBannerText->SetColorAndOpacity(
			bSucceeded ? OakhavenStationCraftUI::ColorSuccess() : OakhavenStationCraftUI::ColorWarn());
		FeedbackBannerText->SetText(FText::FromString(Message));
	}
	RefreshStationView();
}

TSharedRef<SWidget> SOakhavenStationCraftOverlay::BuildRecipeCard(
	const FEGA_StationRecipeSpec& Recipe,
	bool bCanExecuteNow,
	const FString& BlockedReason)
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const UNI_InventoryBaseComponent* Inv = PlayerInventory.Get();

	TArray<FString> InputParts;
	for (const FEGA_StationRecipeInput& Input : Recipe.Inputs)
	{
		const FString ItemName = OakhavenStationCraftUI::ResolveFriendlyItemName(Input.ItemTag).ToString();
		const int32 OwnedQty = IsValid(Inv) ? Inv->GetItemCountByTag(Input.ItemTag, ENI_InventoryTagMatch::Exact) : 0;
		InputParts.Add(FString::Printf(TEXT("%s x%d (背包:%d)"), *ItemName, Input.Quantity, OwnedQty));
	}
	const FString InputsLine = InputParts.IsEmpty()
		? TEXT("原料：无")
		: FString::Printf(TEXT("原料：%s"), *FString::Join(InputParts, TEXT(" + ")));

	const FString OutputName = OakhavenStationCraftUI::ResolveFriendlyItemName(Recipe.OutputItemTag).ToString();
	const FString OutputLine = FString::Printf(
		TEXT("产出：%s x%d  |  动词：[%s]  |  耗时：%.1fs"),
		*OutputName,
		Recipe.OutputQuantity,
		*Recipe.RequiredVerb.ToString(),
		Recipe.WorkDurationSeconds);

	const FString StatusLine = bCanExecuteNow
		? TEXT("状态：满足原料与授权条件，可立即制作")
		: FString::Printf(TEXT("受限：%s"), BlockedReason.IsEmpty() ? TEXT("条件未满足") : *BlockedReason);

	return SNew(SBorder)
		.BorderImage(WhiteBrush)
		.BorderBackgroundColor(OakhavenStationCraftUI::ColorCardBg())
		.Padding(FMargin(12.0f, 10.0f))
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
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
					.ColorAndOpacity(OakhavenStationCraftUI::ColorAccentGold())
					.Text(Recipe.DisplayName.IsEmpty() ? FText::FromName(Recipe.RecipeId) : Recipe.DisplayName)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 4.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
					.ColorAndOpacity(OakhavenStationCraftUI::ColorTextPrimary())
					.AutoWrapText(true)
					.Text(FText::FromString(InputsLine))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 2.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
					.ColorAndOpacity(OakhavenStationCraftUI::ColorTextMuted())
					.AutoWrapText(true)
					.Text(FText::FromString(OutputLine))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 3.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
					.ColorAndOpacity(bCanExecuteNow ? OakhavenStationCraftUI::ColorSuccess() : OakhavenStationCraftUI::ColorWarn())
					.AutoWrapText(true)
					.Text(FText::FromString(StatusLine))
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(12.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(bCanExecuteNow ? OakhavenStationCraftUI::ColorButtonReady() : OakhavenStationCraftUI::ColorButtonDisabled())
				.OnClicked(this, &SOakhavenStationCraftOverlay::HandleExecuteRecipeClicked, Recipe.RecipeId)
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity(OakhavenStationCraftUI::ColorTextPrimary())
					.Text(NSLOCTEXT("OakhavenTown", "StationCraftExecBtn", "执行制作"))
				]
			]
		];
}

FReply SOakhavenStationCraftOverlay::HandleExecuteRecipeClicked(FName RecipeId)
{
	if (!StationActor.IsValid() || RecipeId.IsNone()) return FReply::Handled();
	ShowServerResultFeedback(true, FString::Printf(TEXT("正在向服务端请求执行配方 [%s]..."), *RecipeId.ToString()));
	OnExecuteRecipe.ExecuteIfBound(StationActor.Get(), RecipeId);
	return FReply::Handled();
}

FReply SOakhavenStationCraftOverlay::HandleCloseClicked()
{
	OnRequestClose.ExecuteIfBound();
	return FReply::Handled();
}

void SOakhavenStationCraftOverlay::BindInventoryDelegate()
{
	// Refresh is driven explicitly on Open and ShowServerResultFeedback (safe across non-UObject Slate lifecycle).
}

void SOakhavenStationCraftOverlay::UnbindInventoryDelegate()
{
}
