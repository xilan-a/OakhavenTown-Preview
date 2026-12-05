// Copyright @Cooker Dev

#include "UI/SOakhavenNoticeBoardOverlay.h"

#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "Types/SDQ_DynamicQuestTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace OakhavenNoticeBoardUI
{
	static FLinearColor ColorPanelBg() { return FLinearColor(0.07f, 0.06f, 0.05f, 0.96f); }
	static FLinearColor ColorHeaderBg() { return FLinearColor(0.13f, 0.10f, 0.08f, 1.0f); }
	static FLinearColor ColorCardCommissionBg() { return FLinearColor(0.12f, 0.11f, 0.09f, 0.95f); }
	static FLinearColor ColorCardBountyBg() { return FLinearColor(0.19f, 0.07f, 0.07f, 0.96f); }
	static FLinearColor ColorTabActive() { return FLinearColor(0.62f, 0.43f, 0.16f, 1.0f); }
	static FLinearColor ColorTabActiveBounty() { return FLinearColor(0.62f, 0.15f, 0.15f, 1.0f); }
	static FLinearColor ColorTabInactive() { return FLinearColor(0.18f, 0.16f, 0.14f, 1.0f); }
	static FLinearColor ColorAccentGold() { return FLinearColor(0.98f, 0.82f, 0.36f, 1.0f); }
	static FLinearColor ColorAccentCrimson() { return FLinearColor(0.98f, 0.42f, 0.38f, 1.0f); }
	static FLinearColor ColorTextPrimary() { return FLinearColor(0.95f, 0.92f, 0.86f, 1.0f); }
	static FLinearColor ColorTextMuted() { return FLinearColor(0.74f, 0.70f, 0.63f, 1.0f); }
	static FLinearColor ColorFeedbackSuccess() { return FLinearColor(0.45f, 0.90f, 0.56f, 1.0f); }
	static FLinearColor ColorFeedbackWarn() { return FLinearColor(0.98f, 0.66f, 0.32f, 1.0f); }

	static FString FormatStatusLabel(ESDQ_DynamicQuestStatus Status)
	{
		switch (Status)
		{
		case ESDQ_DynamicQuestStatus::Open: return TEXT("待接取");
		case ESDQ_DynamicQuestStatus::Accepted: return TEXT("进行中");
		case ESDQ_DynamicQuestStatus::ReadyToTurnIn: return TEXT("待交付");
		case ESDQ_DynamicQuestStatus::Completed: return TEXT("已完成");
		case ESDQ_DynamicQuestStatus::Failed: return TEXT("已失败");
		case ESDQ_DynamicQuestStatus::Cancelled: return TEXT("已撤回");
		case ESDQ_DynamicQuestStatus::Expired: return TEXT("已过期");
		default: return TEXT("未知");
		}
	}

	static FString FormatCategoryLabel(ESDQ_DynamicQuestCategory Category)
	{
		switch (Category)
		{
		case ESDQ_DynamicQuestCategory::ItemDelivery: return TEXT("物品采买");
		case ESDQ_DynamicQuestCategory::BountyWanted: return TEXT("悬赏通缉");
		case ESDQ_DynamicQuestCategory::SocialOrIntel: return TEXT("传话调查");
		case ESDQ_DynamicQuestCategory::GeneralCommission:
		default: return TEXT("跑腿委托");
		}
	}
}

SOakhavenNoticeBoardOverlay::~SOakhavenNoticeBoardOverlay()
{
	UnbindWorldQuestDelegates();
}

void SOakhavenNoticeBoardOverlay::Construct(const FArguments& InArgs)
{
	OwningPlayerController = InArgs._OwningPlayerController;
	WorldQuestComponent = InArgs._WorldQuestComponent;
	PlayerQuestComponent = InArgs._PlayerQuestComponent;
	BoardId = InArgs._BoardId.IsNone() ? FName(TEXT("TownNoticeBoard_01")) : InArgs._BoardId;
	LocalPlayerEntityId = InArgs._LocalPlayerEntityId;
	LocalPlayerDisplayName = InArgs._LocalPlayerDisplayName;
	ActiveTab = InArgs._InitialTab;
	OnRequestClose = InArgs._OnRequestClose;

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SNew(SBorder)
			.BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.62f))
			.Padding(FMargin(48.0f, 36.0f))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.WidthOverride(920.0f)
				.HeightOverride(640.0f)
				[
					SNew(SBorder)
					.BorderBackgroundColor(OakhavenNoticeBoardUI::ColorPanelBg())
					.Padding(FMargin(18.0f))
					[
						SNew(SVerticalBox)

						// Header bar
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 0.0f, 0.0f, 10.0f)
						[
							SNew(SBorder)
							.BorderBackgroundColor(OakhavenNoticeBoardUI::ColorHeaderBg())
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
										.Text(NSLOCTEXT("OakhavenTown", "NoticeBoardTitle", "橡木镇公告与通缉栏"))
										.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
										.ColorAndOpacity(OakhavenNoticeBoardUI::ColorAccentGold())
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.Padding(0.0f, 2.0f, 0.0f, 0.0f)
									[
										SNew(STextBlock)
										.Text(NSLOCTEXT("OakhavenTown", "NoticeBoardSubtitle", "查阅镇卫悬赏通缉、承接镇民委托，或张贴你自己的悬赏与采买委托（附近空闲镇民会自主前来揭榜）"))
										.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
										.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextMuted())
									]
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SNew(SButton)
									.OnClicked(this, &SOakhavenNoticeBoardOverlay::HandleCloseClicked)
									.ContentPadding(FMargin(14.0f, 6.0f))
									[
										SNew(STextBlock)
										.Text(NSLOCTEXT("OakhavenTown", "NoticeBoardCloseBtn", "关闭 [Esc]"))
										.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
									]
								]
							]
						]

						// 3-Tab Selector Bar
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 0.0f, 0.0f, 10.0f)
						[
							BuildTabBar()
						]

						// Feedback Status Banner
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 0.0f, 0.0f, 8.0f)
						[
							SAssignNew(FeedbackBannerText, STextBlock)
							.Text(FText::GetEmpty())
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
							.ColorAndOpacity(OakhavenNoticeBoardUI::ColorFeedbackSuccess())
							.AutoWrapText(true)
						]

						// Main 3-Tab Switcher Content
						+ SVerticalBox::Slot()
						.FillHeight(1.0f)
						[
							SAssignNew(TabSwitcher, SWidgetSwitcher)
							.WidgetIndex(static_cast<int32>(ActiveTab))
							+ SWidgetSwitcher::Slot()
							[
								BuildBountiesTab()
							]
							+ SWidgetSwitcher::Slot()
							[
								BuildCommissionsTab()
							]
							+ SWidgetSwitcher::Slot()
							[
								BuildPublishTab()
							]
						]
					]
				]
			]
		]
	];

	BindWorldQuestDelegates();
	RefreshTabVisuals();
	RefreshPublishCategoryVisuals();
	RefreshBoardEntries();
}

FReply SOakhavenNoticeBoardOverlay::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		return HandleCloseClicked();
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

void SOakhavenNoticeBoardOverlay::SelectTab(EOakhavenNoticeBoardTab NewTab)
{
	ActiveTab = NewTab;
	if (TabSwitcher.IsValid())
	{
		TabSwitcher->SetActiveWidgetIndex(static_cast<int32>(ActiveTab));
	}
	RefreshTabVisuals();
	if (ActiveTab != EOakhavenNoticeBoardTab::PublishQuest)
	{
		RefreshBoardEntries();
	}
}

void SOakhavenNoticeBoardOverlay::RefreshBoardEntries()
{
	RebuildQuestListWidgets();
}

TSharedRef<SWidget> SOakhavenNoticeBoardOverlay::BuildTabBar()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SAssignNew(BountiesTabButton, SButton)
			.HAlign(HAlign_Center)
			.ContentPadding(FMargin(10.0f, 8.0f))
			.OnClicked_Lambda([this]() { SelectTab(EOakhavenNoticeBoardTab::Bounties); return FReply::Handled(); })
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("OakhavenTown", "TabBounties", "【悬赏通缉】"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
				.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextPrimary())
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.Padding(3.0f, 0.0f)
		[
			SAssignNew(CommissionsTabButton, SButton)
			.HAlign(HAlign_Center)
			.ContentPadding(FMargin(10.0f, 8.0f))
			.OnClicked_Lambda([this]() { SelectTab(EOakhavenNoticeBoardTab::Commissions); return FReply::Handled(); })
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("OakhavenTown", "TabCommissions", "【城镇委托】"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
				.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextPrimary())
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.Padding(6.0f, 0.0f, 0.0f, 0.0f)
		[
			SAssignNew(PublishTabButton, SButton)
			.HAlign(HAlign_Center)
			.ContentPadding(FMargin(10.0f, 8.0f))
			.OnClicked_Lambda([this]() { SelectTab(EOakhavenNoticeBoardTab::PublishQuest); return FReply::Handled(); })
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("OakhavenTown", "TabPublish", "【发布新委托】"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
				.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextPrimary())
			]
		];
}

TSharedRef<SWidget> SOakhavenNoticeBoardOverlay::BuildBountiesTab()
{
	return SNew(SScrollBox)
		+ SScrollBox::Slot()
		[
			SAssignNew(BountiesListBox, SVerticalBox)
		];
}

TSharedRef<SWidget> SOakhavenNoticeBoardOverlay::BuildCommissionsTab()
{
	return SNew(SScrollBox)
		+ SScrollBox::Slot()
		[
			SAssignNew(CommissionsListBox, SVerticalBox)
		];
}

TSharedRef<SWidget> SOakhavenNoticeBoardOverlay::BuildPublishTab()
{
	return SNew(SScrollBox)
		+ SScrollBox::Slot()
		.Padding(FMargin(6.0f, 4.0f))
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("OakhavenTown", "PublishCategoryLabel", "委托类型"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
				.ColorAndOpacity(OakhavenNoticeBoardUI::ColorAccentGold())
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 12.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SAssignNew(CategoryItemDeliveryButton, SButton)
					.ContentPadding(FMargin(12.0f, 6.0f))
					.OnClicked_Lambda([this]() { PublishCategoryIndex = 0; RefreshPublishCategoryVisuals(); return FReply::Handled(); })
					[
						SNew(STextBlock)
						.Text(NSLOCTEXT("OakhavenTown", "CatItemDelivery", "物品采买"))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SAssignNew(CategorySocialIntelButton, SButton)
					.ContentPadding(FMargin(12.0f, 6.0f))
					.OnClicked_Lambda([this]() { PublishCategoryIndex = 1; RefreshPublishCategoryVisuals(); return FReply::Handled(); })
					[
						SNew(STextBlock)
						.Text(NSLOCTEXT("OakhavenTown", "CatSocialIntel", "传话调查"))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SAssignNew(CategoryGeneralButton, SButton)
					.ContentPadding(FMargin(12.0f, 6.0f))
					.OnClicked_Lambda([this]() { PublishCategoryIndex = 2; RefreshPublishCategoryVisuals(); return FReply::Handled(); })
					[
						SNew(STextBlock)
						.Text(NSLOCTEXT("OakhavenTown", "CatGeneral", "跑腿委托"))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					]
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 4.0f)
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("OakhavenTown", "PublishTitleLabel", "委托标题（必填）"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
				.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextPrimary())
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SAssignNew(PublishTitleBox, SEditableTextBox)
				.HintText(NSLOCTEXT("OakhavenTown", "PublishTitleHint", "例如：收购 5 个新鲜红苹果 / 帮我向铁匠奥林带话"))
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.Padding(0.0f, 0.0f, 10.0f, 0.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 4.0f)
					[
						SNew(STextBlock)
						.Text(NSLOCTEXT("OakhavenTown", "PublishItemLabel", "需求物品（物品采买选填）"))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
						.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextPrimary())
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SAssignNew(PublishItemQueryBox, SEditableTextBox)
						.HintText(NSLOCTEXT("OakhavenTown", "PublishItemHint", "例如：Apple / Bread / 红苹果"))
					]
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 4.0f)
					[
						SNew(STextBlock)
						.Text(NSLOCTEXT("OakhavenTown", "PublishTargetLabel", "目标对象 ID（选填）"))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
						.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextPrimary())
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SAssignNew(PublishTargetBox, SEditableTextBox)
						.HintText(NSLOCTEXT("OakhavenTown", "PublishTargetHint", "例如：NPC_MT_MerchantGarrick（留空则交付给你）"))
					]
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(0.5f)
				.Padding(0.0f, 0.0f, 10.0f, 0.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 4.0f)
					[
						SNew(STextBlock)
						.Text(NSLOCTEXT("OakhavenTown", "PublishQtyLabel", "需求数量 (1~20)"))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
						.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextPrimary())
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SAssignNew(PublishQuantitySpinBox, SSpinBox<int32>)
						.MinValue(1)
						.MaxValue(20)
						.Value(1)
					]
				]
				+ SHorizontalBox::Slot()
				.FillWidth(0.5f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 4.0f)
					[
						SNew(STextBlock)
						.Text(NSLOCTEXT("OakhavenTown", "PublishGoldLabel", "承诺赏金（金币 0~2000，无需预扣）"))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
						.ColorAndOpacity(OakhavenNoticeBoardUI::ColorAccentGold())
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SAssignNew(PublishRewardGoldSpinBox, SSpinBox<int32>)
						.MinValue(0)
						.MaxValue(FSDQ_DynamicQuestLimits::MaxPromisedRewardGold)
						.Value(50)
					]
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 4.0f)
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("OakhavenTown", "PublishDescLabel", "委托说明"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
				.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextPrimary())
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 12.0f)
			[
				SAssignNew(PublishDescriptionBox, SEditableTextBox)
				.HintText(NSLOCTEXT("OakhavenTown", "PublishDescHint", "写明细节要求；若交付时余额不足，差额将自动记作镇内欠款"))
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Right)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(OakhavenNoticeBoardUI::ColorTabActive())
				.ContentPadding(FMargin(20.0f, 9.0f))
				.OnClicked(this, &SOakhavenNoticeBoardOverlay::HandlePublishSubmitClicked)
				[
					SNew(STextBlock)
					.Text(NSLOCTEXT("OakhavenTown", "PublishSubmitBtn", "张贴到公告栏"))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
					.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextPrimary())
				]
			]
		];
}

TSharedRef<SWidget> SOakhavenNoticeBoardOverlay::BuildQuestCard(const FSDQ_DynamicQuestEntry& Entry, bool bBountyAccent)
{
	const bool bIsLocalIssuer = (!LocalPlayerEntityId.IsNone() && Entry.IssuerEntityId == LocalPlayerEntityId)
		|| (LocalPlayerEntityId.IsNone() && Entry.bIssuerIsPlayer);
	const bool bIsLocalAssignee = (!LocalPlayerEntityId.IsNone() && Entry.AssigneeEntityId == LocalPlayerEntityId)
		|| (LocalPlayerEntityId.IsNone() && Entry.bAssigneeIsPlayer);
	const bool bIsTracked = PlayerQuestComponent.IsValid()
		&& PlayerQuestComponent->GetTrackedDynamicQuestGuid() == Entry.DynamicQuestId;

	const FString IssuerLabel = !Entry.IssuerDisplayName.IsEmpty()
		? Entry.IssuerDisplayName.ToString()
		: (Entry.IssuerEntityId.IsNone() ? TEXT("镇民") : Entry.IssuerEntityId.ToString());
	const FString AssigneeLabel = !Entry.AssigneeDisplayName.IsEmpty()
		? Entry.AssigneeDisplayName.ToString()
		: (Entry.AssigneeEntityId.IsNone() ? TEXT("无人揭榜") : Entry.AssigneeEntityId.ToString());

	FString MetaLine = FString::Printf(
		TEXT("分类：%s  |  状态：%s  |  发布者：%s%s  |  揭榜者：%s  |  进度：%d/%d"),
		*OakhavenNoticeBoardUI::FormatCategoryLabel(Entry.Category),
		*OakhavenNoticeBoardUI::FormatStatusLabel(Entry.Status),
		*IssuerLabel,
		bIsLocalIssuer ? TEXT(" (你)") : TEXT(""),
		*AssigneeLabel,
		Entry.CurrentProgress,
		FMath::Max(1, Entry.RequiredQuantity));

	FString DetailLine = Entry.Description;
	if (bBountyAccent && !Entry.ObjectiveTargetEntityId.IsNone())
	{
		const FString CrimePart = Entry.BountyCrimeReason.IsEmpty()
			? TEXT("涉嫌扰乱城镇治安")
			: Entry.BountyCrimeReason;
		DetailLine = FString::Printf(
			TEXT("通缉目标：%s  |  罪名：%s%s%s"),
			*Entry.ObjectiveTargetEntityId.ToString(),
			*CrimePart,
			DetailLine.IsEmpty() ? TEXT("") : TEXT("  —  "),
			*DetailLine);
	}
	else if (!Entry.ObjectiveItemQuery.IsEmpty())
	{
		DetailLine = FString::Printf(
			TEXT("目标物品：%s x%d%s%s"),
			*Entry.ObjectiveItemQuery,
			FMath::Max(1, Entry.RequiredQuantity),
			DetailLine.IsEmpty() ? TEXT("") : TEXT("  —  "),
			*DetailLine);
	}

	TSharedRef<SHorizontalBox> ActionBar = SNew(SHorizontalBox);
	const FGuid QuestGuid = Entry.DynamicQuestId;

	if (Entry.IsOpenForAcceptance() && !bIsLocalIssuer)
	{
		ActionBar->AddSlot()
		.AutoWidth()
		.Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(bBountyAccent ? OakhavenNoticeBoardUI::ColorTabActiveBounty() : OakhavenNoticeBoardUI::ColorTabActive())
			.ContentPadding(FMargin(12.0f, 4.0f))
			.OnClicked(this, &SOakhavenNoticeBoardOverlay::HandleAcceptQuestClicked, QuestGuid)
			[
				SNew(STextBlock)
				.Text(bBountyAccent
					? NSLOCTEXT("OakhavenTown", "BtnAcceptBounty", "接取通缉")
					: NSLOCTEXT("OakhavenTown", "BtnAcceptCommission", "接取"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
			]
		];
	}

	if (bIsLocalAssignee && (Entry.Status == ESDQ_DynamicQuestStatus::Accepted || Entry.Status == ESDQ_DynamicQuestStatus::ReadyToTurnIn))
	{
		ActionBar->AddSlot()
		.AutoWidth()
		.Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(FLinearColor(0.20f, 0.52f, 0.28f, 1.0f))
			.ContentPadding(FMargin(12.0f, 4.0f))
			.OnClicked(this, &SOakhavenNoticeBoardOverlay::HandleTurnInQuestClicked, QuestGuid)
			[
				SNew(STextBlock)
				.Text(bBountyAccent
					? NSLOCTEXT("OakhavenTown", "BtnTurnInBounty", "交付领赏")
					: NSLOCTEXT("OakhavenTown", "BtnTurnInCommission", "交付"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
			]
		];
	}

	if ((bIsLocalIssuer || bIsLocalAssignee) && Entry.IsActiveStatus())
	{
		ActionBar->AddSlot()
		.AutoWidth()
		.Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SNew(SButton)
			.ContentPadding(FMargin(10.0f, 4.0f))
			.OnClicked(this, &SOakhavenNoticeBoardOverlay::HandleCancelOrAbandonClicked, QuestGuid)
			[
				SNew(STextBlock)
				.Text(bIsLocalIssuer
					? NSLOCTEXT("OakhavenTown", "BtnCancelQuest", "撤回")
					: NSLOCTEXT("OakhavenTown", "BtnAbandonQuest", "放弃"))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
			]
		];
	}

	if (Entry.IsActiveStatus())
	{
		ActionBar->AddSlot()
		.AutoWidth()
		[
			SNew(SButton)
			.ContentPadding(FMargin(10.0f, 4.0f))
			.OnClicked(this, &SOakhavenNoticeBoardOverlay::HandleTrackQuestClicked, QuestGuid)
			[
				SNew(STextBlock)
				.Text(bIsTracked
					? NSLOCTEXT("OakhavenTown", "BtnTracked", "已追踪")
					: NSLOCTEXT("OakhavenTown", "BtnTrack", "追踪"))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
			]
		];
	}

	return SNew(SBorder)
		.BorderBackgroundColor(bBountyAccent ? OakhavenNoticeBoardUI::ColorCardBountyBg() : OakhavenNoticeBoardUI::ColorCardCommissionBg())
		.Padding(FMargin(12.0f, 10.0f))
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
					.Text(Entry.GetFormattedBadgeAndTitle())
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
					.ColorAndOpacity(bBountyAccent ? OakhavenNoticeBoardUI::ColorAccentCrimson() : OakhavenNoticeBoardUI::ColorTextPrimary())
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(FString::Printf(TEXT("赏金 %d 金币"), Entry.PromisedRewardGold)))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
					.ColorAndOpacity(OakhavenNoticeBoardUI::ColorAccentGold())
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 4.0f, 0.0f, 2.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(MetaLine))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
				.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextMuted())
				.AutoWrapText(true)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 2.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(DetailLine.IsEmpty() ? TEXT("暂无额外说明。") : DetailLine))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
				.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextPrimary())
				.AutoWrapText(true)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				ActionBar
			]
		];
}

void SOakhavenNoticeBoardOverlay::RefreshTabVisuals()
{
	if (BountiesTabButton.IsValid())
	{
		BountiesTabButton->SetBorderBackgroundColor(
			ActiveTab == EOakhavenNoticeBoardTab::Bounties
				? OakhavenNoticeBoardUI::ColorTabActiveBounty()
				: OakhavenNoticeBoardUI::ColorTabInactive());
	}
	if (CommissionsTabButton.IsValid())
	{
		CommissionsTabButton->SetBorderBackgroundColor(
			ActiveTab == EOakhavenNoticeBoardTab::Commissions
				? OakhavenNoticeBoardUI::ColorTabActive()
				: OakhavenNoticeBoardUI::ColorTabInactive());
	}
	if (PublishTabButton.IsValid())
	{
		PublishTabButton->SetBorderBackgroundColor(
			ActiveTab == EOakhavenNoticeBoardTab::PublishQuest
				? OakhavenNoticeBoardUI::ColorTabActive()
				: OakhavenNoticeBoardUI::ColorTabInactive());
	}
}

void SOakhavenNoticeBoardOverlay::RefreshPublishCategoryVisuals()
{
	if (CategoryItemDeliveryButton.IsValid())
	{
		CategoryItemDeliveryButton->SetBorderBackgroundColor(
			PublishCategoryIndex == 0 ? OakhavenNoticeBoardUI::ColorTabActive() : OakhavenNoticeBoardUI::ColorTabInactive());
	}
	if (CategorySocialIntelButton.IsValid())
	{
		CategorySocialIntelButton->SetBorderBackgroundColor(
			PublishCategoryIndex == 1 ? OakhavenNoticeBoardUI::ColorTabActive() : OakhavenNoticeBoardUI::ColorTabInactive());
	}
	if (CategoryGeneralButton.IsValid())
	{
		CategoryGeneralButton->SetBorderBackgroundColor(
			PublishCategoryIndex == 2 ? OakhavenNoticeBoardUI::ColorTabActive() : OakhavenNoticeBoardUI::ColorTabInactive());
	}
}

void SOakhavenNoticeBoardOverlay::RebuildQuestListWidgets()
{
	CachedBountyCount = 0;
	CachedCommissionCount = 0;

	if (BountiesListBox.IsValid()) BountiesListBox->ClearChildren();
	if (CommissionsListBox.IsValid()) CommissionsListBox->ClearChildren();

	TArray<FSDQ_DynamicQuestEntry> Entries;
	if (USDQ_WorldQuestComponent* WorldQuestComp = WorldQuestComponent.Get())
	{
		FSDQ_DynamicQuestQueryFilter Filter;
		Filter.bActiveOnly = true;
		Filter.VisibleToEntityId = LocalPlayerEntityId;
		Filter.MaxResults = FSDQ_DynamicQuestLimits::MaxActiveDynamicQuestsWorldWide;
		Entries = WorldQuestComp->QueryDynamicQuests(Filter);
	}

	for (const FSDQ_DynamicQuestEntry& Entry : Entries)
	{
		const bool bIsBounty = Entry.bIsOfficialTownBounty || Entry.Category == ESDQ_DynamicQuestCategory::BountyWanted;
		if (bIsBounty)
		{
			++CachedBountyCount;
			if (BountiesListBox.IsValid())
			{
				BountiesListBox->AddSlot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					BuildQuestCard(Entry, /*bBountyAccent=*/true)
				];
			}
		}
		else
		{
			++CachedCommissionCount;
			if (CommissionsListBox.IsValid())
			{
				CommissionsListBox->AddSlot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					BuildQuestCard(Entry, /*bBountyAccent=*/false)
				];
			}
		}
	}

	if (BountiesListBox.IsValid() && CachedBountyCount == 0)
	{
		BountiesListBox->AddSlot()
		.AutoHeight()
		.Padding(12.0f, 24.0f)
		[
			SNew(STextBlock)
			.Text(NSLOCTEXT("OakhavenTown", "EmptyBounties", "当前暂无生效中的城镇悬赏通缉令。"))
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
			.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextMuted())
		];
	}

	if (CommissionsListBox.IsValid() && CachedCommissionCount == 0)
	{
		CommissionsListBox->AddSlot()
		.AutoHeight()
		.Padding(12.0f, 24.0f)
		[
			SNew(STextBlock)
			.Text(NSLOCTEXT("OakhavenTown", "EmptyCommissions", "当前暂无公开委托，你可以切换到【发布新委托】张贴自己的任务！"))
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
			.ColorAndOpacity(OakhavenNoticeBoardUI::ColorTextMuted())
		];
	}
}

void SOakhavenNoticeBoardOverlay::BindWorldQuestDelegates()
{
	UnbindWorldQuestDelegates();
	if (USDQ_WorldQuestComponent* WorldQuestComp = WorldQuestComponent.Get())
	{
		DynamicQuestsChangedHandle = WorldQuestComp->OnDynamicQuestsChangedNative.AddSP(
			this, &SOakhavenNoticeBoardOverlay::HandleWorldDynamicQuestsChanged);
	}
	if (USDQ_PlayerQuestComponent* PlayerQuestComp = PlayerQuestComponent.Get())
	{
		PlayerQuestFeedbackHandle = PlayerQuestComp->OnDynamicQuestActionFeedbackNative.AddSP(
			this, &SOakhavenNoticeBoardOverlay::HandlePlayerQuestActionFeedback);
	}
}

void SOakhavenNoticeBoardOverlay::UnbindWorldQuestDelegates()
{
	if (USDQ_WorldQuestComponent* WorldQuestComp = WorldQuestComponent.Get())
	{
		if (DynamicQuestsChangedHandle.IsValid()) WorldQuestComp->OnDynamicQuestsChangedNative.Remove(DynamicQuestsChangedHandle);
	}
	DynamicQuestsChangedHandle.Reset();

	if (USDQ_PlayerQuestComponent* PlayerQuestComp = PlayerQuestComponent.Get())
	{
		if (PlayerQuestFeedbackHandle.IsValid()) PlayerQuestComp->OnDynamicQuestActionFeedbackNative.Remove(PlayerQuestFeedbackHandle);
	}
	PlayerQuestFeedbackHandle.Reset();
}

void SOakhavenNoticeBoardOverlay::HandleWorldDynamicQuestsChanged(const FGuid& /*ChangedQuestId*/)
{
	RefreshBoardEntries();
}

void SOakhavenNoticeBoardOverlay::HandlePlayerQuestActionFeedback(
	const FGuid& /*QuestId*/,
	bool bSucceeded,
	const FString& FeedbackMessage)
{
	const bool bWasPublish = bAwaitingPublishResult;
	bAwaitingPublishResult = false;

	SetFeedbackBanner(
		FeedbackMessage.IsEmpty()
			? (bSucceeded ? TEXT("公告栏操作已生效。") : TEXT("公告栏操作未通过校验。"))
			: FeedbackMessage,
		bSucceeded ? OakhavenNoticeBoardUI::ColorFeedbackSuccess() : OakhavenNoticeBoardUI::ColorFeedbackWarn());

	if (bWasPublish && bSucceeded)
	{
		if (PublishTitleBox.IsValid()) PublishTitleBox->SetText(FText::GetEmpty());
		if (PublishDescriptionBox.IsValid()) PublishDescriptionBox->SetText(FText::GetEmpty());
		SelectTab(EOakhavenNoticeBoardTab::Commissions);
		return;
	}

	RefreshBoardEntries();
}

FReply SOakhavenNoticeBoardOverlay::HandleAcceptQuestClicked(FGuid QuestId)
{
	USDQ_PlayerQuestComponent* PlayerQuestComp = PlayerQuestComponent.Get();
	if (!IsValid(PlayerQuestComp) || !QuestId.IsValid()) return FReply::Handled();

	SetFeedbackBanner(TEXT("已向服务端提交接取请求…"), OakhavenNoticeBoardUI::ColorAccentGold());
	PlayerQuestComp->RequestAcceptDynamicQuest(QuestId);
	return FReply::Handled();
}

FReply SOakhavenNoticeBoardOverlay::HandleTurnInQuestClicked(FGuid QuestId)
{
	USDQ_PlayerQuestComponent* PlayerQuestComp = PlayerQuestComponent.Get();
	if (!IsValid(PlayerQuestComp) || !QuestId.IsValid()) return FReply::Handled();

	SetFeedbackBanner(TEXT("正在核验交付条件并结算赏金…"), OakhavenNoticeBoardUI::ColorAccentGold());
	PlayerQuestComp->RequestTurnInDynamicQuest(QuestId);
	return FReply::Handled();
}

FReply SOakhavenNoticeBoardOverlay::HandleCancelOrAbandonClicked(FGuid QuestId)
{
	USDQ_PlayerQuestComponent* PlayerQuestComp = PlayerQuestComponent.Get();
	if (!IsValid(PlayerQuestComp) || !QuestId.IsValid()) return FReply::Handled();

	SetFeedbackBanner(TEXT("已提交撤回/放弃请求…"), OakhavenNoticeBoardUI::ColorFeedbackWarn());
	PlayerQuestComp->RequestCancelOrAbandonDynamicQuest(QuestId, TEXT("PlayerNoticeBoardAction"));
	return FReply::Handled();
}

FReply SOakhavenNoticeBoardOverlay::HandleTrackQuestClicked(FGuid QuestId)
{
	USDQ_PlayerQuestComponent* PlayerQuestComp = PlayerQuestComponent.Get();
	if (!IsValid(PlayerQuestComp) || !QuestId.IsValid()) return FReply::Handled();

	PlayerQuestComp->SetTrackedDynamicQuest(QuestId);
	SetFeedbackBanner(TEXT("已将该动态委托设为当前追踪目标。"), OakhavenNoticeBoardUI::ColorFeedbackSuccess());
	RefreshBoardEntries();
	return FReply::Handled();
}

FReply SOakhavenNoticeBoardOverlay::HandlePublishSubmitClicked()
{
	USDQ_PlayerQuestComponent* PlayerQuestComp = PlayerQuestComponent.Get();
	if (!IsValid(PlayerQuestComp))
	{
		SetFeedbackBanner(TEXT("未找到玩家任务组件，无法发布委托。"), OakhavenNoticeBoardUI::ColorFeedbackWarn());
		return FReply::Handled();
	}

	const FString Title = PublishTitleBox.IsValid() ? PublishTitleBox->GetText().ToString().TrimStartAndEnd() : FString();
	if (Title.IsEmpty())
	{
		SetFeedbackBanner(TEXT("请先填写委托标题后再张贴。"), OakhavenNoticeBoardUI::ColorFeedbackWarn());
		return FReply::Handled();
	}

	FSDQ_DynamicQuestPublishRequest Req;
	Req.Title = Title.Left(FSDQ_DynamicQuestLimits::MaxTitleLength);
	Req.Description = PublishDescriptionBox.IsValid()
		? PublishDescriptionBox->GetText().ToString().TrimStartAndEnd().Left(FSDQ_DynamicQuestLimits::MaxDescriptionLength)
		: FString();
	Req.Category = (PublishCategoryIndex == 0)
		? ESDQ_DynamicQuestCategory::ItemDelivery
		: ((PublishCategoryIndex == 1) ? ESDQ_DynamicQuestCategory::SocialOrIntel : ESDQ_DynamicQuestCategory::GeneralCommission);
	Req.Visibility = ESDQ_DynamicQuestVisibility::NoticeBoardPublic;
	Req.BoardId = BoardId;
	Req.ObjectiveItemQuery = PublishItemQueryBox.IsValid()
		? PublishItemQueryBox->GetText().ToString().TrimStartAndEnd().Left(FSDQ_DynamicQuestLimits::MaxItemQueryLength)
		: FString();
	const FString TargetStr = PublishTargetBox.IsValid() ? PublishTargetBox->GetText().ToString().TrimStartAndEnd() : FString();
	Req.ObjectiveTargetEntityId = TargetStr.IsEmpty() ? NAME_None : FName(*TargetStr);
	Req.RequiredQuantity = PublishQuantitySpinBox.IsValid()
		? FMath::Clamp(PublishQuantitySpinBox->GetValue(), 1, FSDQ_DynamicQuestLimits::MaxRequiredQuantity)
		: 1;
	Req.PromisedRewardGold = PublishRewardGoldSpinBox.IsValid()
		? FMath::Clamp(PublishRewardGoldSpinBox->GetValue(), 0, FSDQ_DynamicQuestLimits::MaxPromisedRewardGold)
		: 0;
	Req.bIsOfficialTownBounty = false;

	// Set pending banner & awaiting flag BEFORE submitting so synchronous Standalone/Listen-Server callbacks are never clobbered.
	bAwaitingPublishResult = true;
	SetFeedbackBanner(
		FString::Printf(TEXT("正在向服务端提交委托【%s】（赏金 %d 金币）…"), *Req.Title, Req.PromisedRewardGold),
		OakhavenNoticeBoardUI::ColorAccentGold());
	PlayerQuestComp->RequestPublishDynamicQuest(Req);
	return FReply::Handled();
}

FReply SOakhavenNoticeBoardOverlay::HandleCloseClicked()
{
	if (OnRequestClose.IsBound()) OnRequestClose.Execute();
	return FReply::Handled();
}

void SOakhavenNoticeBoardOverlay::SetFeedbackBanner(const FString& InMessage, const FLinearColor& InColor)
{
	LastFeedbackText = InMessage;
	if (FeedbackBannerText.IsValid())
	{
		FeedbackBannerText->SetText(FText::FromString(InMessage));
		FeedbackBannerText->SetColorAndOpacity(InColor);
	}
}
