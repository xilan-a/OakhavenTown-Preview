// Copyright Cooker Project. All Rights Reserved.

#include "UI/EGA_UIStyle.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Utils/EGA_LevelVisualUtils.h"

// ---------------------------------------------------------------- Palette
const FLinearColor FEGA_UIStyle::FPalette::PanelBg(0.012f, 0.018f, 0.032f, 0.80f);
const FLinearColor FEGA_UIStyle::FPalette::PanelOutline(0.30f, 0.55f, 0.80f, 0.18f);
const FLinearColor FEGA_UIStyle::FPalette::CardBg(0.040f, 0.060f, 0.100f, 0.86f);
const FLinearColor FEGA_UIStyle::FPalette::CardBgRaised(0.060f, 0.090f, 0.150f, 0.92f);
const FLinearColor FEGA_UIStyle::FPalette::Divider(0.30f, 0.45f, 0.65f, 0.22f);

const FLinearColor FEGA_UIStyle::FPalette::TextPrimary(0.94f, 0.96f, 1.00f, 1.0f);
const FLinearColor FEGA_UIStyle::FPalette::TextSecondary(0.70f, 0.78f, 0.88f, 1.0f);
const FLinearColor FEGA_UIStyle::FPalette::TextMuted(0.46f, 0.53f, 0.63f, 1.0f);
const FLinearColor FEGA_UIStyle::FPalette::TextOnAccent(0.98f, 0.99f, 1.00f, 1.0f);

const FLinearColor FEGA_UIStyle::FPalette::Accent(0.22f, 0.86f, 0.96f, 1.0f);
const FLinearColor FEGA_UIStyle::FPalette::Success(0.30f, 0.90f, 0.58f, 1.0f);
const FLinearColor FEGA_UIStyle::FPalette::Warning(1.00f, 0.72f, 0.26f, 1.0f);
const FLinearColor FEGA_UIStyle::FPalette::Danger(1.00f, 0.40f, 0.40f, 1.0f);
const FLinearColor FEGA_UIStyle::FPalette::Info(0.42f, 0.66f, 1.00f, 1.0f);
const FLinearColor FEGA_UIStyle::FPalette::Purple(0.74f, 0.56f, 1.00f, 1.0f);

const FLinearColor FEGA_UIStyle::FPalette::ButtonNeutral(0.10f, 0.15f, 0.22f, 1.0f);
const FLinearColor FEGA_UIStyle::FPalette::ButtonPrimary(0.06f, 0.48f, 0.56f, 1.0f);
const FLinearColor FEGA_UIStyle::FPalette::ButtonDanger(0.56f, 0.16f, 0.18f, 1.0f);

// ---------------------------------------------------------------- Typography
FSlateFontInfo FEGA_UIStyle::TitleFont(int32 Size)
{
	return FEGA_LevelVisualUtils::GetShowcaseBoldSlateFont(Size);
}

FSlateFontInfo FEGA_UIStyle::BodyFont(int32 Size)
{
	return FCoreStyle::GetDefaultFontStyle("Regular", FMath::Clamp(Size, 6, 128));
}

FSlateFontInfo FEGA_UIStyle::BodyBoldFont(int32 Size)
{
	return FCoreStyle::GetDefaultFontStyle("Bold", FMath::Clamp(Size, 6, 128));
}

FSlateFontInfo FEGA_UIStyle::MonoFont(int32 Size)
{
	return FCoreStyle::GetDefaultFontStyle("Mono", FMath::Clamp(Size, 6, 128));
}

UFont* FEGA_UIStyle::CanvasFont()
{
	return FEGA_LevelVisualUtils::GetShowcaseRuntimeFont();
}

// ---------------------------------------------------------------- Brushes
const FSlateBrush* FEGA_UIStyle::PanelBrush()
{
	static const FSlateRoundedBoxBrush Brush(FPalette::PanelBg, 8.0f, FPalette::PanelOutline, 1.0f);
	return &Brush;
}

const FSlateBrush* FEGA_UIStyle::CardBrush()
{
	static const FSlateRoundedBoxBrush Brush(FPalette::CardBg, 6.0f);
	return &Brush;
}

const FSlateBrush* FEGA_UIStyle::TintableCardBrush()
{
	static const FSlateRoundedBoxBrush Brush(FLinearColor::White, 6.0f);
	return &Brush;
}

const FSlateBrush* FEGA_UIStyle::PillBrush()
{
	static const FSlateRoundedBoxBrush Brush(FLinearColor::White, 10.0f);
	return &Brush;
}

const FSlateBrush* FEGA_UIStyle::AccentBarBrush()
{
	static const FSlateRoundedBoxBrush Brush(FLinearColor::White, 2.0f);
	return &Brush;
}

// ---------------------------------------------------------------- Widget styles
const FButtonStyle& FEGA_UIStyle::ButtonStyle()
{
	static const FButtonStyle Style = []()
	{
		FButtonStyle S;
		S.SetNormal(FSlateRoundedBoxBrush(FLinearColor(0.82f, 0.82f, 0.82f, 1.0f), 5.0f));
		S.SetHovered(FSlateRoundedBoxBrush(FLinearColor::White, 5.0f, FLinearColor(1.0f, 1.0f, 1.0f, 0.35f), 1.0f));
		S.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.62f, 0.62f, 0.62f, 1.0f), 5.0f));
		S.SetDisabled(FSlateRoundedBoxBrush(FLinearColor(0.40f, 0.40f, 0.40f, 0.6f), 5.0f));
		S.SetNormalPadding(FMargin(0.0f));
		S.SetPressedPadding(FMargin(0.0f, 1.0f, 0.0f, 0.0f));
		return S;
	}();
	return Style;
}

const FProgressBarStyle& FEGA_UIStyle::ProgressBarStyle()
{
	static const FProgressBarStyle Style = []()
	{
		FProgressBarStyle S;
		S.SetBackgroundImage(FSlateRoundedBoxBrush(FLinearColor(0.10f, 0.14f, 0.20f, 0.90f), 3.0f));
		S.SetFillImage(FSlateRoundedBoxBrush(FLinearColor::White, 3.0f));
		S.SetMarqueeImage(FSlateRoundedBoxBrush(FLinearColor::White, 3.0f));
		return S;
	}();
	return Style;
}

const FEditableTextBoxStyle& FEGA_UIStyle::TextBoxStyle()
{
	static const FEditableTextBoxStyle Style = []()
	{
		FEditableTextBoxStyle S = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
		S.SetBackgroundImageNormal(FSlateRoundedBoxBrush(FPalette::CardBgRaised, 5.0f, FPalette::PanelOutline, 1.0f));
		S.SetBackgroundImageHovered(FSlateRoundedBoxBrush(FPalette::CardBgRaised, 5.0f, FEGA_UIStyle::WithAlpha(FPalette::Accent, 0.45f), 1.0f));
		S.SetBackgroundImageFocused(FSlateRoundedBoxBrush(FPalette::CardBgRaised, 5.0f, FPalette::Accent, 1.0f));
		S.SetBackgroundImageReadOnly(FSlateRoundedBoxBrush(FPalette::CardBg, 5.0f));
		S.SetForegroundColor(FSlateColor(FPalette::TextPrimary));
		S.SetFocusedForegroundColor(FSlateColor(FPalette::TextPrimary));
		S.SetReadOnlyForegroundColor(FSlateColor(FPalette::TextSecondary));
		S.SetPadding(FMargin(8.0f, 5.0f));
		return S;
	}();
	return Style;
}

const FScrollBarStyle& FEGA_UIStyle::ScrollBarStyle()
{
	static const FScrollBarStyle Style = []()
	{
		FScrollBarStyle S = FCoreStyle::Get().GetWidgetStyle<FScrollBarStyle>("ScrollBar");
		const FSlateRoundedBoxBrush Thumb(FLinearColor(0.50f, 0.65f, 0.85f, 0.28f), 3.0f);
		const FSlateRoundedBoxBrush ThumbHot(FLinearColor(0.50f, 0.75f, 0.95f, 0.55f), 3.0f);
		S.SetNormalThumbImage(Thumb);
		S.SetHoveredThumbImage(ThumbHot);
		S.SetDraggedThumbImage(ThumbHot);
		S.SetVerticalBackgroundImage(FSlateNoResource());
		S.SetHorizontalBackgroundImage(FSlateNoResource());
		S.SetThickness(4.0f);
		return S;
	}();
	return Style;
}

// ---------------------------------------------------------------- Helpers
FLinearColor FEGA_UIStyle::WithAlpha(const FLinearColor& Color, float Alpha)
{
	return FLinearColor(Color.R, Color.G, Color.B, Alpha);
}

FLinearColor FEGA_UIStyle::SoftBg(const FLinearColor& Color, float Alpha)
{
	return FLinearColor(Color.R * 0.30f + 0.02f, Color.G * 0.30f + 0.03f, Color.B * 0.30f + 0.05f, FMath::Clamp(Alpha * 4.0f, 0.0f, 0.95f));
}

FLinearColor FEGA_UIStyle::StateTreeStateColor(const FString& StateName)
{
	if (StateName.IsEmpty()
		|| StateName.Equals(TEXT("Inactive"), ESearchCase::IgnoreCase)
		|| StateName.Equals(TEXT("None"), ESearchCase::IgnoreCase)
		|| StateName.Equals(TEXT("Stopped"), ESearchCase::IgnoreCase))
	{
		return FPalette::TextMuted;
	}
	if (StateName.Contains(TEXT("Panic"), ESearchCase::IgnoreCase)
		|| StateName.Contains(TEXT("Combat"), ESearchCase::IgnoreCase)
		|| StateName.Contains(TEXT("Flee"), ESearchCase::IgnoreCase)
		|| StateName.Contains(TEXT("Failure"), ESearchCase::IgnoreCase)
		|| StateName.Contains(TEXT("Ignore"), ESearchCase::IgnoreCase)
		|| StateName.Contains(TEXT("Dismiss"), ESearchCase::IgnoreCase))
	{
		return FPalette::Danger;
	}
	if (StateName.Contains(TEXT("Dialogue"), ESearchCase::IgnoreCase)) return FPalette::Accent;
	if (StateName.Contains(TEXT("ActionPlan"), ESearchCase::IgnoreCase)
		|| StateName.Contains(TEXT("ExecuteAction"), ESearchCase::IgnoreCase)
		|| StateName.Contains(TEXT("TomorrowGoal"), ESearchCase::IgnoreCase))
	{
		return FPalette::Warning;
	}
	if (StateName.Contains(TEXT("Gossip"), ESearchCase::IgnoreCase)) return FPalette::Purple;
	if (StateName.Contains(TEXT("Rest"), ESearchCase::IgnoreCase)) return FPalette::Info;
	return FPalette::Success;
}
