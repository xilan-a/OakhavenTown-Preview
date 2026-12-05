// Copyright @Xilan

#include "UI/SDQ_DialogueOptionWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Button.h"
#include "Components/RichTextBlock.h"
#include "Engine/DataTable.h"
#include "Engine/Font.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/Text/TextLayout.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "SimpleDialogue_Quest.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "UObject/Package.h"

namespace
{
	const TCHAR* DefaultOptionRichTextStyleSetPath =
		TEXT("/SimpleDialogue_Quest/UI/Dialogue/DT_DialogueTextStyles.DT_DialogueTextStyles");

	UDataTable* GetOrCreateManagedFallbackRichTextStyleSet()
	{
		if (UDataTable* Cached = FSimpleDialogue_QuestModule::GetCachedFallbackRichTextStyleSet()) return Cached;

		UDataTable* Table = NewObject<UDataTable>(GetTransientPackage(), FName(TEXT("DT_SDQ_FallbackRichTextStyleSet")), RF_Transient | RF_Public);
		if (!Table) return nullptr;

		Table->RowStruct = FRichTextStyleRow::StaticStruct();

		UFont* ChineseFont = LoadObject<UFont>(nullptr, TEXT("/SimpleDialogue_Quest/UI/Font/NotoSansSC-Black_Font.NotoSansSC-Black_Font"));
		if (!ChineseFont) ChineseFont = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField"));

		auto AddStyleRow = [&](FName RowName, const FLinearColor& Color, int32 FontSize = 18)
		{
			FRichTextStyleRow Row;
			Row.TextStyle.Font = ChineseFont ? FSlateFontInfo(ChineseFont, FontSize) : FCoreStyle::GetDefaultFontStyle("Bold", FontSize);
			Row.TextStyle.ColorAndOpacity = FSlateColor(Color);
			Row.TextStyle.ShadowColorAndOpacity = FLinearColor(0.0f, 0.0f, 0.0f, 0.85f);
			Row.TextStyle.ShadowOffset = FVector2D(1.0f, 1.0f);
			Table->AddRow(RowName, Row);
		};

		AddStyleRow(FName(TEXT("Default")), FLinearColor::White, 18);
		AddStyleRow(FName(TEXT("b")), FLinearColor::White, 18);
		AddStyleRow(FName(TEXT("Bold")), FLinearColor::White, 18);
		AddStyleRow(FName(TEXT("Highlight")), FLinearColor(1.0f, 0.85f, 0.2f), 18);
		AddStyleRow(FName(TEXT("Warn")), FLinearColor(1.0f, 0.55f, 0.05f), 18);
		AddStyleRow(FName(TEXT("Warning")), FLinearColor(1.0f, 0.55f, 0.05f), 18);
		AddStyleRow(FName(TEXT("Error")), FLinearColor(1.0f, 0.25f, 0.25f), 18);
		AddStyleRow(FName(TEXT("Danger")), FLinearColor(1.0f, 0.25f, 0.25f), 18);
		AddStyleRow(FName(TEXT("Success")), FLinearColor(0.2f, 1.0f, 0.35f), 18);
		AddStyleRow(FName(TEXT("Trade")), FLinearColor(0.15f, 0.85f, 1.0f), 18);
		AddStyleRow(FName(TEXT("Gold")), FLinearColor(1.0f, 0.85f, 0.1f), 18);
		AddStyleRow(FName(TEXT("Quest")), FLinearColor(0.85f, 0.4f, 1.0f), 18);
		AddStyleRow(FName(TEXT("Info")), FLinearColor(0.35f, 0.75f, 1.0f), 18);
		AddStyleRow(FName(TEXT("Muted")), FLinearColor(0.6f, 0.6f, 0.6f, 0.9f), 18);
		AddStyleRow(FName(TEXT("Disabled")), FLinearColor(0.45f, 0.45f, 0.45f, 0.8f), 18);
		AddStyleRow(FName(TEXT("ConditionFail")), FLinearColor(0.45f, 0.45f, 0.45f, 0.8f), 18);

		FSimpleDialogue_QuestModule::SetCachedFallbackRichTextStyleSet(Table);
		return Table;
	}
}

void USDQ_DialogueOptionWidget::NativeConstruct()
{
	EnsureNativeLayout();
	Super::NativeConstruct();

	if (OptionButton)
	{
		FButtonStyle BtnStyle = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("Button"));
		BtnStyle.SetNormal(FSlateRoundedBoxBrush(FLinearColor(0.062f, 0.068f, 0.082f, 0.94f), 6.0f, FLinearColor(0.54f, 0.43f, 0.22f, 0.72f), 1.0f));
		BtnStyle.SetHovered(FSlateRoundedBoxBrush(FLinearColor(0.12f, 0.14f, 0.17f, 0.98f), 6.0f, FLinearColor(0.94f, 0.80f, 0.46f, 0.96f), 1.5f));
		BtnStyle.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.15f, 0.42f, 0.30f, 0.98f), 6.0f, FLinearColor(0.94f, 0.80f, 0.46f, 1.0f), 1.5f));
		BtnStyle.SetDisabled(FSlateRoundedBoxBrush(FLinearColor(0.045f, 0.048f, 0.056f, 0.70f), 6.0f, FLinearColor(0.22f, 0.24f, 0.28f, 0.50f), 1.0f));
		BtnStyle.SetNormalPadding(FMargin(14.0f, 7.0f));
		BtnStyle.SetPressedPadding(FMargin(14.0f, 8.0f, 14.0f, 6.0f));
		OptionButton->SetStyle(BtnStyle);

		OptionButton->OnClicked.RemoveDynamic(this, &USDQ_DialogueOptionWidget::HandleOptionClicked);
		OptionButton->OnHovered.RemoveDynamic(this, &USDQ_DialogueOptionWidget::HandleOptionHovered);
		OptionButton->OnUnhovered.RemoveDynamic(this, &USDQ_DialogueOptionWidget::HandleOptionUnhovered);

		OptionButton->OnClicked.AddDynamic(this, &USDQ_DialogueOptionWidget::HandleOptionClicked);
		OptionButton->OnHovered.AddDynamic(this, &USDQ_DialogueOptionWidget::HandleOptionHovered);
		OptionButton->OnUnhovered.AddDynamic(this, &USDQ_DialogueOptionWidget::HandleOptionUnhovered);
	}

	ApplyOptionRichTextStyle();
	ApplyOptionTextLayoutPolicy();
}

void USDQ_DialogueOptionWidget::NativeDestruct()
{
	if (OptionButton)
	{
		OptionButton->OnClicked.RemoveDynamic(this, &USDQ_DialogueOptionWidget::HandleOptionClicked);
		OptionButton->OnHovered.RemoveDynamic(this, &USDQ_DialogueOptionWidget::HandleOptionHovered);
		OptionButton->OnUnhovered.RemoveDynamic(this, &USDQ_DialogueOptionWidget::HandleOptionUnhovered);
	}

	Super::NativeDestruct();
}

void USDQ_DialogueOptionWidget::SetupOption(const FText& InText, int32 InIndex)
{
	OptionIndex = InIndex;
	if (!OptionText) return;

	ApplyOptionRichTextStyle();
	ApplyOptionTextLayoutPolicy();
	OptionText->SetText(InText);
}

void USDQ_DialogueOptionWidget::ApplyOptionRichTextStyle()
{
	if (!OptionText) return;

	// Cascade: Widget Override -> DeveloperSettings / Active Preset -> Default Plugin StyleSet -> Module-Managed Fallback
	UDataTable* StyleSet = RichTextStyleSet;
	if (!StyleSet)
	{
		const FSDQ_FeatureConfig& Config = USDQ_DeveloperSettings::GetActiveConfig();
		if (!Config.DefaultRichTextStyleSet.IsNull())
		{
			StyleSet = Config.DefaultRichTextStyleSet.LoadSynchronous();
		}
	}
	if (!StyleSet)
	{
		StyleSet = LoadObject<UDataTable>(nullptr, DefaultOptionRichTextStyleSetPath);
	}
	if (!StyleSet)
	{
		StyleSet = GetOrCreateManagedFallbackRichTextStyleSet();
	}

	if (StyleSet) OptionText->SetTextStyleSet(StyleSet);
}

void USDQ_DialogueOptionWidget::ApplyOptionTextLayoutPolicy() const
{
	if (!OptionText) return;

	OptionText->SetAutoWrapText(true);
	OptionText->SetWrapTextAt(0.f);
	OptionText->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
	OptionText->SetJustification(ETextJustify::Left);
}

void USDQ_DialogueOptionWidget::HandleOptionClicked()
{
	if (!bOptionEnabled) return;
	OnOptionSelected.Broadcast(OptionIndex);
}

void USDQ_DialogueOptionWidget::HandleOptionHovered()
{
	OnOptionHoverStateChanged(true);
}

void USDQ_DialogueOptionWidget::HandleOptionUnhovered()
{
	OnOptionHoverStateChanged(false);
}

void USDQ_DialogueOptionWidget::EnsureNativeLayout()
{
	if (OptionButton && OptionText) return;
	if (WidgetTree && WidgetTree->RootWidget) return;
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
	if (!WidgetTree) return;

	OptionButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("OptionButton"));
	OptionText = WidgetTree->ConstructWidget<URichTextBlock>(URichTextBlock::StaticClass(), TEXT("OptionText"));
	if (!OptionButton || !OptionText) return;

	OptionButton->SetContent(OptionText);
	WidgetTree->RootWidget = OptionButton;
}

void USDQ_DialogueOptionWidget::SetupOptionState(const FText& InText, int32 InIndex, bool bInEnabled, bool bInRead, const FText& InLockedReason)
{
	SetupOption(InText, InIndex);
	bOptionEnabled = bInEnabled;
	bOptionRead = bInRead;
	LockedReason = InLockedReason;

	if (OptionButton) OptionButton->SetIsEnabled(bOptionEnabled);

	OnOptionStateUpdated(bOptionEnabled, bOptionRead, LockedReason);
}

void USDQ_DialogueOptionWidget::OnOptionStateUpdated_Implementation(bool bInEnabled, bool bInRead, const FText& InLockedReason)
{
	(void)bInEnabled;
	(void)bInRead;
	(void)InLockedReason;
}
