// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"

struct FButtonStyle;
struct FCheckBoxStyle;
struct FEditableTextBoxStyle;
struct FProgressBarStyle;
struct FScrollBarStyle;
struct FSlateBrush;
class UFont;

/**
 * Shared visual language for every EGA ProvingGrounds UI surface
 * (Slate `SEGA_BrainInspectorOverlay`, Canvas `AEGA_LevelDebugHUD`, in-world signage).
 *
 * Design tokens:
 * - Palette: dark translucent "glass" panels, one cyan accent, semantic Success/Warning/Danger/Info/Purple.
 * - Typography: `TitleFont` (NotoSansSC Black) for headers/buttons, `BodyFont` (engine Roboto + DroidSansFallback CJK,
 *   lighter weight) for long paragraphs, `MonoFont` for numeric telemetry.
 * - Shapes: rounded panel (8px), card (6px), pill (10px), tintable rounded brushes for dynamic color states.
 * - Spacing scale: 2 / 4 / 6 / 8 / 12 px.
 *
 * All brushes/styles are lazily created function-local statics (game thread only).
 */
struct EMBODIEDGAMEAGENTLEVEL_API FEGA_UIStyle
{
	// ---------------------------------------------------------------- Palette
	struct EMBODIEDGAMEAGENTLEVEL_API FPalette
	{
		static const FLinearColor PanelBg;        // Outer glass panels
		static const FLinearColor PanelOutline;   // 1px subtle panel outline
		static const FLinearColor CardBg;         // Inner section cards
		static const FLinearColor CardBgRaised;   // Highlighted cards / inputs
		static const FLinearColor Divider;

		static const FLinearColor TextPrimary;
		static const FLinearColor TextSecondary;
		static const FLinearColor TextMuted;
		static const FLinearColor TextOnAccent;

		static const FLinearColor Accent;         // Cyan brand accent
		static const FLinearColor Success;
		static const FLinearColor Warning;
		static const FLinearColor Danger;
		static const FLinearColor Info;
		static const FLinearColor Purple;

		static const FLinearColor ButtonNeutral;
		static const FLinearColor ButtonPrimary;
		static const FLinearColor ButtonDanger;
	};

	// ---------------------------------------------------------------- Spacing
	static constexpr float SpaceXS = 2.0f;
	static constexpr float SpaceS = 4.0f;
	static constexpr float SpaceM = 6.0f;
	static constexpr float SpaceL = 8.0f;
	static constexpr float SpaceXL = 12.0f;

	// ---------------------------------------------------------------- Typography
	/** Heavy CJK display font (NotoSansSC Black) for panel titles, section headers and button labels. */
	static FSlateFontInfo TitleFont(int32 Size = 10);

	/** Lighter-weight body font (engine Roboto + DroidSansFallback CJK) for paragraphs and long telemetry. */
	static FSlateFontInfo BodyFont(int32 Size = 9);

	/** Bold body font (engine Roboto Bold + CJK fallback) for inline labels/values. */
	static FSlateFontInfo BodyBoldFont(int32 Size = 9);

	/** Monospace font (DroidSansMono) for numbers, IDs, latency and counters. */
	static FSlateFontInfo MonoFont(int32 Size = 8);

	/** Canvas (AHUD) font: CJK-capable runtime UFont. */
	static UFont* CanvasFont();

	// ---------------------------------------------------------------- Brushes
	/** Rounded 8px translucent outer panel with subtle outline (use `BorderBackgroundColor(FLinearColor::White)`). */
	static const FSlateBrush* PanelBrush();

	/** Rounded 6px inner section card (baked `CardBg`). */
	static const FSlateBrush* CardBrush();

	/** Rounded 6px white brush; tint via `BorderBackgroundColor` for dynamic colored cards. */
	static const FSlateBrush* TintableCardBrush();

	/** Rounded 10px white pill brush; tint via `BorderBackgroundColor`. */
	static const FSlateBrush* PillBrush();

	/** Rounded 2px white bar for accent strips / section header markers. */
	static const FSlateBrush* AccentBarBrush();

	// ---------------------------------------------------------------- Widget styles
	/** Flat rounded button (white fill, tinted by `ButtonColorAndOpacity`) with hover/press brightness feedback. */
	static const FButtonStyle& ButtonStyle();

	/** Thin rounded progress bar with dark track; fill tinted by `FillColorAndOpacity`. */
	static const FProgressBarStyle& ProgressBarStyle();

	/** Dark rounded text input box with accent focus outline. */
	static const FEditableTextBoxStyle& TextBoxStyle();

	/** Slim translucent scrollbar for side panels. */
	static const FScrollBarStyle& ScrollBarStyle();

	// ---------------------------------------------------------------- Helpers
	/** Returns `Color` with replaced alpha. */
	static FLinearColor WithAlpha(const FLinearColor& Color, float Alpha);

	/** Darkened, desaturated background tint derived from a semantic color (for pills/cards behind colored text). */
	static FLinearColor SoftBg(const FLinearColor& Color, float Alpha = 0.22f);

	/** Shared StateTree state -> semantic color mapping (Panic/Combat red, Dialogue cyan, ActionPlan amber...). */
	static FLinearColor StateTreeStateColor(const FString& StateName);
};
