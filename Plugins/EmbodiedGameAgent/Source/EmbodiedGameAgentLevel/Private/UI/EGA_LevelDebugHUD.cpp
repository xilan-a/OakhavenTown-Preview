// Copyright Cooker Project. All Rights Reserved.

#include "UI/EGA_LevelDebugHUD.h"

#include "Actors/EGA_TavernSandboxActors.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "CanvasItem.h"
#include "Components/EGA_AgentComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/EGA_ProvingGroundsCharacter.h"
#include "Framework/EGA_ProvingGroundsPlayerController.h"
#include "Framework/EGA_SandboxArenaManager.h"
#include "GameFramework/PlayerController.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "UI/EGA_UIStyle.h"
#include "UI/SEGA_BrainInspectorOverlay.h"
#include "Utils/EGA_LevelVisualUtils.h"

namespace EGA_DebugHUDInternal
{
	using FPal = FEGA_UIStyle::FPalette;

	/** Base text scales for the 12pt runtime CJK canvas font (multiplied by the per-frame UI scale). */
	static constexpr float TextTitle = 0.80f;
	static constexpr float TextBody = 0.70f;
	static constexpr float TextSmall = 0.60f;

	/** Slate-unit insets reserved by `SEGA_BrainInspectorOverlay` (side panels, top bar, bottom dialogue dock). */
	static constexpr float PanelInsetLeft = 316.0f;
	static constexpr float PanelInsetRight = 408.0f;
	static constexpr float PanelInsetCollapsed = 28.0f;
	static constexpr float PanelInsetTop = 108.0f;
	static constexpr float PanelInsetBottom = 210.0f;

	/** Overhead card distance policy (cm). */
	static constexpr float MaxCardDistanceCm = 9500.0f;
	static constexpr float CompactCardDistanceCm = 3000.0f;

	/** Speech bubble visibility window (seconds) and trailing fade-out span. */
	static constexpr double BubbleWindowSeconds = 16.0;
	static constexpr double BubbleFadeSeconds = 5.0;

	static constexpr int32 MaxVisibleToasts = 3;

	static void CanvasRect(UCanvas* InCanvas, float X, float Y, float W, float H, const FLinearColor& Color)
	{
		if (W <= 0.0f || H <= 0.0f || Color.A <= KINDA_SMALL_NUMBER) return;
		FCanvasTileItem Tile(FVector2D(X, Y), FVector2D(W, H), Color);
		Tile.BlendMode = SE_BLEND_Translucent;
		InCanvas->DrawItem(Tile);
	}

	static void CanvasOutline(UCanvas* InCanvas, float X, float Y, float W, float H, const FLinearColor& Color, float Thickness = 1.0f)
	{
		if (W <= 0.0f || H <= 0.0f || Color.A <= KINDA_SMALL_NUMBER) return;
		FCanvasBoxItem Box(FVector2D(X, Y), FVector2D(W, H));
		Box.LineThickness = Thickness;
		Box.SetColor(Color);
		Box.BlendMode = SE_BLEND_Translucent;
		InCanvas->DrawItem(Box);
	}

	static FVector2D MeasureLabel(UCanvas* InCanvas, const UFont* Font, const FString& Text, float Scale)
	{
		if (Text.IsEmpty()) return FVector2D::ZeroVector;
		float W = 0.0f;
		float H = 0.0f;
		InCanvas->StrLen(Font, Text, W, H);
		return FVector2D(W * Scale, H * Scale);
	}

	static void CanvasLabel(UCanvas* InCanvas, const UFont* Font, float X, float Y, const FString& Text, const FLinearColor& Color, float Scale, bool bShadow = true)
	{
		if (Text.IsEmpty() || Color.A <= KINDA_SMALL_NUMBER) return;
		FCanvasTextItem Item(FVector2D(FMath::RoundToFloat(X), FMath::RoundToFloat(Y)), FText::FromString(Text), Font, Color);
		Item.Scale = FVector2D(Scale, Scale);
		if (bShadow) Item.EnableShadow(FLinearColor(0.0f, 0.0f, 0.0f, 0.80f * Color.A));
		InCanvas->DrawItem(Item);
	}

	/** Unscaled single-glyph advance, cached per font (game thread only; HUD draws on the game thread). */
	static float GlyphWidth(UCanvas* InCanvas, const UFont* Font, TCHAR Ch)
	{
		static const UFont* CachedFont = nullptr;
		static TMap<TCHAR, float> Cache;
		if (CachedFont != Font)
		{
			Cache.Reset();
			CachedFont = Font;
		}
		if (const float* Found = Cache.Find(Ch)) return *Found;

		float W = 0.0f;
		float H = 0.0f;
		InCanvas->StrLen(Font, FString::Chr(Ch), W, H);
		if (Cache.Num() < 4096) Cache.Add(Ch, W);
		return W;
	}

	/**
	 * Greedy width-based wrapper: CJK breaks per glyph, Latin prefers the last space.
	 * Appends "..." to the last line when the text does not fit in `MaxLines`.
	 */
	static TArray<FString> WrapLabel(UCanvas* InCanvas, const UFont* Font, const FString& Text, float Scale, float MaxWidth, int32 MaxLines)
	{
		TArray<FString> Lines;
		if (Text.IsEmpty() || MaxLines <= 0 || MaxWidth <= 1.0f) return Lines;

		FString Current;
		float CurrentW = 0.0f;
		bool bTruncated = false;
		for (int32 Index = 0; Index < Text.Len(); ++Index)
		{
			const TCHAR Ch = Text[Index];
			if (Ch == TEXT('\r')) continue;

			const bool bForcedBreak = (Ch == TEXT('\n'));
			const float ChW = bForcedBreak ? 0.0f : GlyphWidth(InCanvas, Font, Ch) * Scale;
			if (!bForcedBreak && (Current.IsEmpty() || CurrentW + ChW <= MaxWidth))
			{
				Current.AppendChar(Ch);
				CurrentW += ChW;
				continue;
			}

			if (Lines.Num() + 1 >= MaxLines)
			{
				bTruncated = true;
				break;
			}

			FString Carry;
			if (!bForcedBreak && Ch != TEXT(' '))
			{
				int32 SpaceIdx = INDEX_NONE;
				if (Current.FindLastChar(TEXT(' '), SpaceIdx) && SpaceIdx > Current.Len() / 2)
				{
					Carry = Current.Mid(SpaceIdx + 1);
					Current.LeftInline(SpaceIdx);
				}
			}

			Lines.Add(Current.TrimEnd());
			Current = Carry;
			if (!bForcedBreak && Ch != TEXT(' ')) Current.AppendChar(Ch);
			CurrentW = MeasureLabel(InCanvas, Font, Current, Scale).X;
		}

		if (bTruncated)
		{
			const FString Ellipsis(TEXT("..."));
			while (Current.Len() > 1 && MeasureLabel(InCanvas, Font, Current + Ellipsis, Scale).X > MaxWidth)
			{
				Current = Current.LeftChop(1);
			}
			Lines.Add(Current.TrimEnd() + Ellipsis);
		}
		else if (!Current.IsEmpty())
		{
			Lines.Add(Current);
		}
		return Lines;
	}

	/** Single-line truncation helper built on `WrapLabel`. */
	static FString FitLabel(UCanvas* InCanvas, const UFont* Font, const FString& Text, float Scale, float MaxWidth)
	{
		const TArray<FString> Lines = WrapLabel(InCanvas, Font, Text.Replace(TEXT("\n"), TEXT(" ")), Scale, MaxWidth, 1);
		return Lines.IsEmpty() ? FString() : Lines[0];
	}

	/** Splits a leading `[Tag]` prefix (at most `MaxTagLen` chars) from `Text`. */
	static bool SplitBracketTag(const FString& Text, int32 MaxTagLen, FString& OutTag, FString& OutBody)
	{
		OutTag.Reset();
		OutBody = Text.TrimStartAndEnd();
		if (!OutBody.StartsWith(TEXT("["))) return false;

		int32 CloseIdx = INDEX_NONE;
		if (!OutBody.FindChar(TEXT(']'), CloseIdx) || CloseIdx <= 1 || CloseIdx > MaxTagLen + 1) return false;

		OutTag = OutBody.Mid(1, CloseIdx - 1).TrimStartAndEnd();
		OutBody = OutBody.Mid(CloseIdx + 1).TrimStartAndEnd();
		return !OutTag.IsEmpty();
	}

	/** Snaps arbitrary gameplay accent colors onto the nearest semantic palette token for visual consistency. */
	static FLinearColor SnapToPalette(const FLinearColor& In)
	{
		const FLinearColor Candidates[] = { FPal::Accent, FPal::Success, FPal::Warning, FPal::Danger, FPal::Info, FPal::Purple };
		FLinearColor Best = FPal::Accent;
		float BestDist = TNumericLimits<float>::Max();
		for (const FLinearColor& Candidate : Candidates)
		{
			const float Dist = FMath::Square(Candidate.R - In.R) + FMath::Square(Candidate.G - In.G) + FMath::Square(Candidate.B - In.B);
			if (Dist < BestDist)
			{
				BestDist = Dist;
				Best = Candidate;
			}
		}
		return Best;
	}

	static FLinearColor LODChipColor(EEGA_CognitiveLOD LOD)
	{
		switch (LOD)
		{
		case EEGA_CognitiveLOD::LOD0_HeroFocus:
			return FPal::Success;
		case EEGA_CognitiveLOD::LOD1_DirectorBystander:
			return FPal::Accent;
		case EEGA_CognitiveLOD::LOD2_SymbolicBackground:
			return FPal::Purple;
		default:
			return FPal::TextMuted;
		}
	}

	/** `Root.Daily.State_RestOrEat` -> `RestOrEat`. */
	static FString ShortStateName(const FString& RawState)
	{
		FString State = RawState.TrimStartAndEnd();
		if (State.IsEmpty()) return TEXT("Inactive");

		int32 DotIdx = INDEX_NONE;
		if (State.FindLastChar(TEXT('.'), DotIdx) && DotIdx + 1 < State.Len()) State = State.Mid(DotIdx + 1);
		State.RemoveFromStart(TEXT("State_"), ESearchCase::IgnoreCase);
		return State.IsEmpty() ? RawState.TrimStartAndEnd() : State;
	}

	static FLinearColor Brighten(const FLinearColor& Color, float Amount)
	{
		return FLinearColor(
			FMath::Lerp(Color.R, 1.0f, Amount),
			FMath::Lerp(Color.G, 1.0f, Amount),
			FMath::Lerp(Color.B, 1.0f, Amount),
			Color.A);
	}

	/** Fully measured overhead card (strings already truncated to fit). */
	struct FOverheadCard
	{
		const AEGA_TavernNPCCharacter* NPC = nullptr;
		FVector2D Anchor = FVector2D::ZeroVector;
		float S = 1.0f;
		float Alpha = 1.0f;
		bool bCompact = false;
		bool bSelected = false;
		bool bFocused = false;

		FString Name;
		FString EmotionLabel;
		FLinearColor EmotionColor = FLinearColor::White;
		FString LODTag;
		FLinearColor LODColor = FLinearColor::White;
		FString StateLabel;
		FLinearColor StateColor = FLinearColor::White;
		FString PlanLabel;
		FString QueueLabel;
		FEGA_ReplicatedAttitudeSnapshot Attitude;
		FString SubjectLabel;
		TArray<FString> BubbleLines;
		float BubbleAlpha = 0.0f;

		float ContentW = 0.0f;
		float W = 0.0f;
		float H = 0.0f;
		float X = 0.0f;
		float Y = 0.0f;
	};

	/** Shared card metrics derived from the card scale. */
	struct FCardMetrics
	{
		float PadX, PadY, RowGap, StripW, ChipPadX, ChipPadY, InlineGap, BarW, BarH;
		float TitleScale, ChipScale, SmallScale, BubbleScale;
		float Row1H, ChipH, Row3H, BubbleLineH;

		FCardMetrics(float S, float FontLineHeight)
		{
			PadX = 8.0f * S;
			PadY = 6.0f * S;
			RowGap = 4.0f * S;
			StripW = 3.0f * S;
			ChipPadX = 5.0f * S;
			ChipPadY = 1.5f * S;
			InlineGap = 6.0f * S;
			BarW = 26.0f * S;
			BarH = FMath::Max(3.0f, 4.0f * S);
			TitleScale = TextTitle * S;
			ChipScale = TextSmall * S;
			SmallScale = TextSmall * 0.95f * S;
			BubbleScale = TextBody * 0.95f * S;
			Row1H = FontLineHeight * TitleScale;
			ChipH = FontLineHeight * ChipScale + ChipPadY * 2.0f;
			Row3H = FontLineHeight * SmallScale;
			BubbleLineH = FontLineHeight * BubbleScale;
		}
	};
}

AEGA_LevelDebugHUD::AEGA_LevelDebugHUD() = default;

UFont* AEGA_LevelDebugHUD::ResolveHUDFont() const
{
	if (UFont* CjkFont = FEGA_UIStyle::CanvasFont()) return CjkFont;
	return GEngine ? GEngine->GetMediumFont() : nullptr;
}

bool AEGA_LevelDebugHUD::ProjectWorldPointOnScreen(const FVector& WorldPoint, FVector2D& OutScreenPos) const
{
	if (!Canvas) return false;
	const FVector Projected = Canvas->Project(WorldPoint);
	if (Projected.Z <= 0.0f) return false;
	if (Projected.X < -240.0f || Projected.X > Canvas->ClipX + 240.0f) return false;
	if (Projected.Y < -180.0f || Projected.Y > Canvas->ClipY + 180.0f) return false;
	OutScreenPos = FVector2D(Projected.X, Projected.Y);
	return true;
}

FEGA_DebugHUDFrameLayout AEGA_LevelDebugHUD::ComputeFrameLayout(UFont* ActiveFont) const
{
	using namespace EGA_DebugHUDInternal;

	FEGA_DebugHUDFrameLayout Layout;
	const float RawViewportScale = UWidgetLayoutLibrary::GetViewportScale(this);
	Layout.ViewportScale = RawViewportScale > KINDA_SMALL_NUMBER ? RawViewportScale : 1.0f;
	Layout.UIScale = FMath::Clamp(Layout.ViewportScale, 0.85f, 1.6f);

	TSharedPtr<SEGA_BrainInspectorOverlay> Overlay;
	if (const AEGA_ProvingGroundsPlayerController* ShowcasePC = Cast<AEGA_ProvingGroundsPlayerController>(GetOwningPlayerController()))
	{
		Overlay = ShowcasePC->GetBrainInspectorOverlay();
	}

	// Slate panels are DPI-scaled, Canvas is in raw pixels: convert the overlay's Slate-unit insets to pixels.
	const float VS = Layout.ViewportScale;
	const bool bHasOverlay = Overlay.IsValid();
	const bool bSidePanelsCollapsed = !bHasOverlay || Overlay->AreSidePanelsCollapsed();
	Layout.SafeLeft = (bSidePanelsCollapsed ? PanelInsetCollapsed : PanelInsetLeft) * VS;
	Layout.SafeRight = Canvas->ClipX - (bSidePanelsCollapsed ? PanelInsetCollapsed : PanelInsetRight) * VS;
	Layout.SafeTop = (bHasOverlay ? PanelInsetTop : PanelInsetCollapsed) * VS;
	Layout.SafeBottom = Canvas->ClipY - (bHasOverlay ? PanelInsetBottom : PanelInsetCollapsed) * VS;
	if (Layout.SafeRight <= Layout.SafeLeft)
	{
		Layout.SafeLeft = 0.0f;
		Layout.SafeRight = Canvas->ClipX;
	}

	const float MeasuredLineH = MeasureLabel(Canvas, ActiveFont, TEXT("国Ag"), 1.0f).Y;
	Layout.FontLineHeight = MeasuredLineH > 1.0f ? MeasuredLineH : 16.0f;
	return Layout;
}

void AEGA_LevelDebugHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas || !bShowWorldProjectionHUD) return;

	UWorld* WorldPtr = GetWorld();
	if (!WorldPtr) return;

	UFont* ActiveFont = ResolveHUDFont();
	if (!ActiveFont) return;

	const APlayerController* OwningCtrl = GetOwningPlayerController();
	const AEGA_ProvingGroundsCharacter* PlayerChar = OwningCtrl
		? Cast<AEGA_ProvingGroundsCharacter>(OwningCtrl->GetPawn())
		: nullptr;
	const AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(WorldPtr);
	const double NowSec = WorldPtr->GetTimeSeconds();
	const FEGA_DebugHUDFrameLayout Layout = ComputeFrameLayout(ActiveFont);

	if (bShowLODRingLabels) DrawConcentricLODRingLabels(ActiveFont, PlayerChar, Layout);
	DrawGlowingGossipArcs(ActiveFont, Arena, NowSec, Layout);
	DrawNPCOverheadCards(ActiveFont, PlayerChar, NowSec, Layout);
	DrawCenterInteractionPrompt(ActiveFont, PlayerChar, Layout);
	DrawToastNotifications(ActiveFont, Arena, NowSec, Layout);
}

void AEGA_LevelDebugHUD::DrawConcentricLODRingLabels(
	UFont* ActiveFont,
	const AEGA_ProvingGroundsCharacter* PlayerChar,
	const FEGA_DebugHUDFrameLayout& Layout)
{
	using namespace EGA_DebugHUDInternal;

	const FEGA_FeatureConfig& ActiveCfg = UEGA_DeveloperSettings::GetActiveConfig();
	const float LOD0Radius = ActiveCfg.EmbodimentAndLOD.LOD0MaxDistanceCm;
	const float LOD1Radius = ActiveCfg.EmbodimentAndLOD.LOD1MaxDistanceCm;
	const float LOD2Radius = ActiveCfg.EmbodimentAndLOD.LOD2MaxDistanceCm;

	struct FRingLabelAnchor
	{
		FVector WorldLoc;
		FString Label;
		FLinearColor Color;
		float Alpha;
	};

	FVector Zone5Hub(-2600.0f, 2400.0f, 24.0f);
	if (UWorld* WorldPtr = GetWorld())
	{
		for (TActorIterator<AEGA_SandboxLocationAnchorActor> It(WorldPtr); It; ++It)
		{
			if (IsValid(*It) && (*It)->AnchorId == TEXT("TownSquareHub"))
			{
				Zone5Hub = (*It)->GetActorLocation();
				Zone5Hub.Z = 24.0f;
				break;
			}
		}
	}

	TArray<FRingLabelAnchor, TInlineAllocator<5>> Anchors;
	Anchors.Add({ Zone5Hub + FVector(LOD0Radius, 0.0f, 18.0f), FString::Printf(TEXT("LOD0 · %.0fm 聚焦"), LOD0Radius / 100.0f), FPal::Success, 0.80f });
	Anchors.Add({ Zone5Hub + FVector(LOD1Radius, 0.0f, 24.0f), FString::Printf(TEXT("LOD1 · %.0fm 批处理"), LOD1Radius / 100.0f), FPal::Accent, 0.80f });
	Anchors.Add({ FVector(3200.0f, 3800.0f, 55.0f), FString::Printf(TEXT("LOD2 · %.0fm 符号层"), LOD2Radius / 100.0f), FPal::Purple, 0.80f });

	// Player-relative distance markers only near the hub, on the ground plane, and dimmer than the ring labels.
	if (IsValid(PlayerChar))
	{
		const FVector PlayerLoc = PlayerChar->GetActorLocation();
		const FVector Forward2D = PlayerChar->GetActorForwardVector().GetSafeNormal2D();
		const bool bNearHub = FVector::Dist2D(PlayerLoc, Zone5Hub) < LOD1Radius + 600.0f;
		if (!Forward2D.IsNearlyZero() && bNearHub)
		{
			Anchors.Add({ PlayerLoc + Forward2D * LOD0Radius + FVector(0.0f, 0.0f, -80.0f), FString::Printf(TEXT("前方 %.0fm"), LOD0Radius / 100.0f), FPal::Success, 0.50f });
			Anchors.Add({ PlayerLoc + Forward2D * LOD1Radius + FVector(0.0f, 0.0f, -80.0f), FString::Printf(TEXT("前方 %.0fm"), LOD1Radius / 100.0f), FPal::Accent, 0.50f });
		}
	}

	const float U = Layout.UIScale;
	const float Scale = TextSmall * U;
	const float PadX = 6.0f * U;
	const float PadY = 2.0f * U;
	for (const FRingLabelAnchor& Item : Anchors)
	{
		FVector2D ScreenPt;
		if (!ProjectWorldPointOnScreen(Item.WorldLoc, ScreenPt)) continue;
		if (ScreenPt.X < Layout.SafeLeft || ScreenPt.X > Layout.SafeRight) continue;
		if (ScreenPt.Y < Layout.SafeTop || ScreenPt.Y > Layout.SafeBottom) continue;

		const FVector2D TextSize = MeasureLabel(Canvas, ActiveFont, Item.Label, Scale);
		const float BoxW = TextSize.X + PadX * 2.0f;
		const float BoxH = TextSize.Y + PadY * 2.0f;
		const float BoxX = ScreenPt.X - BoxW * 0.5f;
		const float BoxY = ScreenPt.Y - BoxH * 0.5f;

		CanvasRect(Canvas, BoxX, BoxY, BoxW, BoxH, FEGA_UIStyle::WithAlpha(FPal::PanelBg, 0.55f * Item.Alpha));
		CanvasRect(Canvas, BoxX, BoxY, 2.0f * U, BoxH, FEGA_UIStyle::WithAlpha(Item.Color, Item.Alpha));
		CanvasLabel(Canvas, ActiveFont, BoxX + PadX, BoxY + PadY, Item.Label, FEGA_UIStyle::WithAlpha(Item.Color, 0.92f * Item.Alpha), Scale);
	}
}

void AEGA_LevelDebugHUD::DrawGlowingGossipArcs(
	UFont* ActiveFont,
	const AEGA_SandboxArenaManager* Arena,
	double WorldSeconds,
	const FEGA_DebugHUDFrameLayout& Layout)
{
	using namespace EGA_DebugHUDInternal;
	if (!IsValid(Arena)) return;

	const float U = Layout.UIScale;
	const TArray<FEGA_GossipVisualArc>& Arcs = Arena->GetActiveGossipArcs();
	for (const FEGA_GossipVisualArc& Arc : Arcs)
	{
		const double Elapsed = WorldSeconds - Arc.SpawnWorldSeconds;
		if (Elapsed < 0.0 || Elapsed > Arc.DurationSeconds) continue;

		const float FadeAlpha = 1.0f - FMath::Clamp(static_cast<float>((Elapsed - Arc.DurationSeconds * 0.70) / (Arc.DurationSeconds * 0.30)), 0.0f, 1.0f);
		const FLinearColor CoreColor(Arc.ArcColor.R, Arc.ArcColor.G, Arc.ArcColor.B, FadeAlpha);
		const FLinearColor GlowColor(Arc.ArcColor.R, Arc.ArcColor.G, Arc.ArcColor.B, FadeAlpha * 0.30f);

		constexpr int32 NumSegments = 18;
		const float ArcHeight = FMath::Clamp(FVector::Dist(Arc.StartWorldLocation, Arc.EndWorldLocation) * 0.16f, 130.0f, 420.0f);

		for (int32 Seg = 0; Seg < NumSegments; ++Seg)
		{
			const float T0 = static_cast<float>(Seg) / static_cast<float>(NumSegments);
			const float T1 = static_cast<float>(Seg + 1) / static_cast<float>(NumSegments);

			const FVector P0 = FMath::Lerp(Arc.StartWorldLocation, Arc.EndWorldLocation, T0)
				+ FVector(0.0f, 0.0f, FMath::Sin(PI * T0) * ArcHeight);
			const FVector P1 = FMath::Lerp(Arc.StartWorldLocation, Arc.EndWorldLocation, T1)
				+ FVector(0.0f, 0.0f, FMath::Sin(PI * T1) * ArcHeight);

			FVector2D S0;
			FVector2D S1;
			if (!ProjectWorldPointOnScreen(P0, S0) || !ProjectWorldPointOnScreen(P1, S1)) continue;

			FCanvasLineItem OuterLine(S0, S1);
			OuterLine.LineThickness = 5.5f * U;
			OuterLine.SetColor(GlowColor);
			Canvas->DrawItem(OuterLine);

			FCanvasLineItem InnerLine(S0, S1);
			InnerLine.LineThickness = 2.0f * U;
			InnerLine.SetColor(CoreColor);
			Canvas->DrawItem(InnerLine);
		}

		const float PulseT = FMath::Frac(static_cast<float>(Elapsed * 0.90));
		const FVector PulseWorld = FMath::Lerp(Arc.StartWorldLocation, Arc.EndWorldLocation, PulseT)
			+ FVector(0.0f, 0.0f, FMath::Sin(PI * PulseT) * ArcHeight);
		FVector2D PulseScreen;
		if (ProjectWorldPointOnScreen(PulseWorld, PulseScreen))
		{
			const float DotSize = 9.0f * U;
			CanvasRect(Canvas, PulseScreen.X - DotSize * 0.5f, PulseScreen.Y - DotSize * 0.5f, DotSize, DotSize, FLinearColor(1.0f, 1.0f, 1.0f, FadeAlpha));
		}

		const FVector MidWorld = FMath::Lerp(Arc.StartWorldLocation, Arc.EndWorldLocation, 0.5f) + FVector(0.0f, 0.0f, ArcHeight + 24.0f);
		FVector2D MidScreen;
		if (!Arc.LabelText.IsEmpty() && ProjectWorldPointOnScreen(MidWorld, MidScreen))
		{
			const float Scale = TextSmall * U;
			const FString Label = FitLabel(Canvas, ActiveFont, Arc.LabelText, Scale, 320.0f * U);
			const FVector2D TextSize = MeasureLabel(Canvas, ActiveFont, Label, Scale);
			const float PadX = 7.0f * U;
			const float PadY = 3.0f * U;
			const float BW = TextSize.X + PadX * 2.0f;
			const float BH = TextSize.Y + PadY * 2.0f;
			const float BX = MidScreen.X - BW * 0.5f;
			const float BY = MidScreen.Y - BH * 0.5f;

			CanvasRect(Canvas, BX, BY, BW, BH, FEGA_UIStyle::WithAlpha(FPal::PanelBg, 0.86f * FadeAlpha));
			CanvasRect(Canvas, BX, BY, 2.0f * U, BH, CoreColor);
			CanvasLabel(Canvas, ActiveFont, BX + PadX, BY + PadY, Label, Brighten(CoreColor, 0.25f), Scale);
		}
	}
}

void AEGA_LevelDebugHUD::DrawNPCOverheadCards(
	UFont* ActiveFont,
	const AEGA_ProvingGroundsCharacter* PlayerChar,
	double WorldSeconds,
	const FEGA_DebugHUDFrameLayout& Layout)
{
	using namespace EGA_DebugHUDInternal;

	UWorld* WorldPtr = GetWorld();
	if (!WorldPtr) return;

	const FName PlayerSubjectKey(TEXT("Player"));
	const FName PerceivedPlayerKey = IsValid(PlayerChar)
		? PlayerChar->ResolvePerceivedIdentityKey(PlayerSubjectKey)
		: PlayerSubjectKey;

	const AEGA_ProvingGroundsPlayerController* ShowcasePC = Cast<AEGA_ProvingGroundsPlayerController>(GetOwningPlayerController());
	const AEGA_TavernNPCCharacter* SelectedNPC = IsValid(ShowcasePC) ? ShowcasePC->GetSelectedDialogueNPC() : nullptr;
	const AEGA_TavernNPCCharacter* FocusedNPC = IsValid(PlayerChar) ? PlayerChar->GetFocusedNPC() : nullptr;

	// ---- 1. Gather visible candidates (anchor inside the central 3D viewport frame, never under side Slate panels)
	struct FCardCandidate
	{
		AEGA_TavernNPCCharacter* NPC;
		FVector2D Anchor;
		float DistCm;
	};
	TArray<FCardCandidate, TInlineAllocator<16>> Candidates;
	for (TActorIterator<AEGA_TavernNPCCharacter> It(WorldPtr); It; ++It)
	{
		AEGA_TavernNPCCharacter* NPC = *It;
		if (!IsValid(NPC) || NPC->IsHidden()) continue;

		const float DistCm = IsValid(PlayerChar)
			? FVector::Dist(PlayerChar->GetActorLocation(), NPC->GetActorLocation())
			: 0.0f;
		if (DistCm > MaxCardDistanceCm) continue;

		FVector2D ScreenPos;
		if (!ProjectWorldPointOnScreen(NPC->GetActorLocation() + FVector(0.0f, 0.0f, 148.0f), ScreenPos)) continue;
		if (ScreenPos.X < Layout.SafeLeft || ScreenPos.X > Layout.SafeRight) continue;
		if (ScreenPos.Y < Layout.SafeTop || ScreenPos.Y > Layout.SafeBottom) continue;

		// Zero per-frame SQLite: the authority refreshes its throttled replicated attitude snapshot; clients read the replica.
		if (UEGA_AgentComponent* MutableAgent = NPC->GetAgentComponent(); IsValid(MutableAgent) && MutableAgent->HasAgentAuthority())
		{
			MutableAgent->RefreshCachedAttitudeSnapshot(PerceivedPlayerKey, false);
		}

		Candidates.Add({ NPC, ScreenPos, DistCm });
	}
	if (Candidates.IsEmpty()) return;

	Candidates.Sort([](const FCardCandidate& A, const FCardCandidate& B) { return A.DistCm < B.DistCm; });
	const int32 CardCap = FMath::Max(1, MaxOverheadCards);
	if (Candidates.Num() > CardCap) Candidates.SetNum(CardCap);

	// ---- 2. Build + measure cards (nearest first)
	TArray<FOverheadCard, TInlineAllocator<8>> Cards;
	for (const FCardCandidate& Candidate : Candidates)
	{
		const UEGA_AgentComponent* AgentComp = Candidate.NPC->GetAgentComponent();

		FOverheadCard Card;
		Card.NPC = Candidate.NPC;
		Card.Anchor = Candidate.Anchor;
		Card.bSelected = (Candidate.NPC == SelectedNPC);
		Card.bFocused = (Candidate.NPC == FocusedNPC);
		Card.S = Layout.UIScale * FMath::Lerp(1.0f, 0.82f, FMath::Clamp((Candidate.DistCm - 800.0f) / 4200.0f, 0.0f, 1.0f));
		Card.Alpha = (Card.bSelected || Card.bFocused)
			? 1.0f
			: FMath::Lerp(1.0f, 0.55f, FMath::Clamp((Candidate.DistCm - 2000.0f) / 7000.0f, 0.0f, 1.0f));
		Card.bCompact = Candidate.DistCm > CompactCardDistanceCm && !Card.bSelected && !Card.bFocused;

		const FCardMetrics M(Card.S, Layout.FontLineHeight);

		const EEGA_CognitiveLOD LOD = IsValid(AgentComp) ? AgentComp->CognitiveLOD : EEGA_CognitiveLOD::LOD2_SymbolicBackground;
		const FEGA_ReplicatedEmbodimentState Embodiment = IsValid(AgentComp)
			? AgentComp->GetReplicatedEmbodiment()
			: FEGA_ReplicatedEmbodimentState();

		// Row 1: name · emotion ............ [LOD]
		Card.Name = FitLabel(Canvas, ActiveFont, Candidate.NPC->GetEffectiveRoleTitleText().ToString(), M.TitleScale, 170.0f * Card.S);
		Card.EmotionLabel = FEGA_LevelVisualUtils::EmotionToDisplayString(Embodiment.FaceEmotion);
		Card.EmotionColor = FEGA_LevelVisualUtils::EmotionToTintColor(Embodiment.FaceEmotion);
		Card.LODTag = FEGA_LevelVisualUtils::CognitiveLODToShortTag(LOD);
		Card.LODColor = LODChipColor(LOD);
		const float Row1W = MeasureLabel(Canvas, ActiveFont, Card.Name, M.TitleScale).X
			+ M.InlineGap + MeasureLabel(Canvas, ActiveFont, Card.EmotionLabel, M.SmallScale).X
			+ M.InlineGap * 2.0f + MeasureLabel(Canvas, ActiveFont, Card.LODTag, M.ChipScale).X + M.ChipPadX * 2.0f;

		// Row 2: [StateTree state] > ActionPlan [Qn]
		const FString RawState = IsValid(AgentComp) ? AgentComp->GetActiveStateTreeStateDebugString().TrimStartAndEnd() : FString();
		Card.StateColor = FEGA_UIStyle::StateTreeStateColor(RawState.IsEmpty() ? FString(TEXT("Inactive")) : RawState);
		Card.StateLabel = FitLabel(Canvas, ActiveFont, ShortStateName(RawState), M.ChipScale, 130.0f * Card.S);
		if (IsValid(AgentComp))
		{
			const int32 QueueDepth = AgentComp->ReplicatedActionQueueDepth;
			if (!AgentComp->ReplicatedActiveActionPlanName.IsNone())
			{
				Card.PlanLabel = FitLabel(Canvas, ActiveFont, FString::Printf(TEXT("> %s"), *AgentComp->ReplicatedActiveActionPlanName.ToString()), M.ChipScale, 110.0f * Card.S);
			}
			else if (QueueDepth > 0)
			{
				Card.PlanLabel = TEXT("> 待执行");
			}
			if (QueueDepth > 0) Card.QueueLabel = FString::Printf(TEXT("Q%d"), QueueDepth);
			Card.Attitude = AgentComp->GetReplicatedAttitudeSnapshot();
		}
		float Row2W = MeasureLabel(Canvas, ActiveFont, Card.StateLabel, M.ChipScale).X + M.ChipPadX * 2.0f;
		if (!Card.PlanLabel.IsEmpty()) Row2W += M.InlineGap + MeasureLabel(Canvas, ActiveFont, Card.PlanLabel, M.ChipScale).X;
		if (!Card.QueueLabel.IsEmpty()) Row2W += M.InlineGap + MeasureLabel(Canvas, ActiveFont, Card.QueueLabel, M.ChipScale).X + M.ChipPadX * 2.0f;

		// Row 3: (对 X) 恐 ▬ 敬 ▬ 厌 ▬ [拉黑]
		float Row3W = 0.0f;
		if (!Card.bCompact)
		{
			const FName DisplayedSubject = !Card.Attitude.SubjectKey.IsNone() ? Card.Attitude.SubjectKey : PerceivedPlayerKey;
			if (DisplayedSubject != PlayerSubjectKey)
			{
				Card.SubjectLabel = FitLabel(Canvas, ActiveFont, FString::Printf(TEXT("对 %s"), *DisplayedSubject.ToString()), M.SmallScale, 80.0f * Card.S);
				Row3W += MeasureLabel(Canvas, ActiveFont, Card.SubjectLabel, M.SmallScale).X + M.InlineGap;
			}
			Row3W += 3.0f * (MeasureLabel(Canvas, ActiveFont, TEXT("恐"), M.SmallScale).X + 3.0f * Card.S + M.BarW) + 2.0f * M.InlineGap * 1.4f;
			if (Card.Attitude.bIsIgnored) Row3W += M.InlineGap + MeasureLabel(Canvas, ActiveFont, TEXT("拉黑"), M.ChipScale).X + M.ChipPadX * 2.0f;
		}

		// Row 4: fading last speech bubble (max 2 lines)
		const FString& BubbleText = Candidate.NPC->GetLastSpokenBubbleText();
		const double BubbleAge = WorldSeconds - Candidate.NPC->GetLastBubbleTimestamp();
		float BubbleW = 0.0f;
		if (!BubbleText.IsEmpty() && BubbleAge <= BubbleWindowSeconds)
		{
			Card.BubbleAlpha = 1.0f - FMath::Clamp(static_cast<float>((BubbleAge - (BubbleWindowSeconds - BubbleFadeSeconds)) / BubbleFadeSeconds), 0.0f, 1.0f);
			Card.BubbleLines = WrapLabel(Canvas, ActiveFont, BubbleText.TrimStartAndEnd(), M.BubbleScale, 236.0f * Card.S, 2);
			for (const FString& Line : Card.BubbleLines)
			{
				BubbleW = FMath::Max(BubbleW, MeasureLabel(Canvas, ActiveFont, Line, M.BubbleScale).X);
			}
			BubbleW += M.InlineGap + 2.0f * Card.S;
		}

		Card.ContentW = FMath::Clamp(FMath::Max(FMath::Max(Row1W, Row2W), FMath::Max(Row3W, BubbleW)), 140.0f * Card.S, 290.0f * Card.S);
		Card.W = M.StripW + M.PadX * 2.0f + Card.ContentW;
		Card.H = M.PadY * 2.0f + M.Row1H + M.RowGap + M.ChipH;
		if (!Card.bCompact) Card.H += M.RowGap + FMath::Max(M.Row3H, M.ChipH);
		if (!Card.BubbleLines.IsEmpty()) Card.H += M.RowGap * 2.0f + 1.0f + Card.BubbleLines.Num() * M.BubbleLineH;

		Cards.Add(MoveTemp(Card));
	}

	// ---- 3. Place nearest first; nudge farther cards upward to avoid overlap; clamp inside the safe frame
	TArray<FOverheadCard, TInlineAllocator<8>> Placed;
	const float Gap = 4.0f * Layout.UIScale;
	const float CardTopLimit = Layout.SafeTop * 0.70f;
	for (FOverheadCard& Card : Cards)
	{
		Card.X = FMath::Clamp(Card.Anchor.X - Card.W * 0.5f, Layout.SafeLeft, FMath::Max(Layout.SafeLeft, Layout.SafeRight - Card.W));
		Card.Y = Card.Anchor.Y - Card.H - 6.0f * Card.S;
		for (int32 Iter = 0; Iter < 8; ++Iter)
		{
			bool bMoved = false;
			for (const FOverheadCard& Other : Placed)
			{
				const bool bOverlapX = Card.X < Other.X + Other.W + Gap && Other.X < Card.X + Card.W + Gap;
				const bool bOverlapY = Card.Y < Other.Y + Other.H + Gap && Other.Y < Card.Y + Card.H + Gap;
				if (!bOverlapX || !bOverlapY) continue;
				const float NudgedY = Other.Y - Card.H - Gap;
				if (NudgedY >= CardTopLimit)
				{
					Card.Y = NudgedY;
					bMoved = true;
				}
				else
				{
					// Prefer horizontal side-shift over dropping simultaneous speaker cards off the top edge
					const float TryRight = Other.X + Other.W + Gap;
					const float TryLeft = Other.X - Card.W - Gap;
					if (TryRight + Card.W <= Layout.SafeRight)
					{
						Card.X = TryRight;
						bMoved = true;
					}
					else if (TryLeft >= Layout.SafeLeft)
					{
						Card.X = TryLeft;
						bMoved = true;
					}
				}
			}
			if (!bMoved) break;
		}
		if (Card.Y < CardTopLimit)
		{
			if (Card.BubbleLines.IsEmpty() && !Card.bSelected && !Card.bFocused) continue;
			Card.Y = CardTopLimit;
		}
		Placed.Add(MoveTemp(Card));
	}

	// ---- 4. Draw far -> near so the nearest card renders on top
	for (int32 Index = Placed.Num() - 1; Index >= 0; --Index)
	{
		const FOverheadCard& Card = Placed[Index];
		const FCardMetrics M(Card.S, Layout.FontLineHeight);
		const float A = Card.Alpha;
		const float S = Card.S;

		// Leader line + anchor dot when the card was nudged away from the head
		const float CardBottom = Card.Y + Card.H;
		if (Card.Anchor.Y - CardBottom > 10.0f * S)
		{
			const float LeaderX = FMath::Clamp(Card.Anchor.X, Card.X + 4.0f * S, Card.X + Card.W - 4.0f * S);
			FCanvasLineItem Leader(FVector2D(LeaderX, CardBottom), Card.Anchor);
			Leader.LineThickness = 1.0f;
			Leader.SetColor(FEGA_UIStyle::WithAlpha(FPal::TextMuted, 0.55f * A));
			Canvas->DrawItem(Leader);
			CanvasRect(Canvas, Card.Anchor.X - 2.0f * S, Card.Anchor.Y - 2.0f * S, 4.0f * S, 4.0f * S, FEGA_UIStyle::WithAlpha(Card.EmotionColor, 0.85f * A));
		}

		// Panel, outline (selected / focused emphasis) and emotion accent strip
		CanvasRect(Canvas, Card.X, Card.Y, Card.W, Card.H, FEGA_UIStyle::WithAlpha(FPal::PanelBg, 0.86f * A));
		if (Card.bSelected)
		{
			CanvasOutline(Canvas, Card.X, Card.Y, Card.W, Card.H, FEGA_UIStyle::WithAlpha(FPal::Accent, 0.85f), 1.5f);
		}
		else if (Card.bFocused)
		{
			CanvasOutline(Canvas, Card.X, Card.Y, Card.W, Card.H, FEGA_UIStyle::WithAlpha(FPal::TextPrimary, 0.45f));
		}
		else
		{
			CanvasOutline(Canvas, Card.X, Card.Y, Card.W, Card.H, FEGA_UIStyle::WithAlpha(FPal::PanelOutline, 0.30f * A));
		}
		CanvasRect(Canvas, Card.X, Card.Y, M.StripW, Card.H, FEGA_UIStyle::WithAlpha(Card.EmotionColor, 0.95f * A));

		const float X0 = Card.X + M.StripW + M.PadX;
		const float XEnd = Card.X + Card.W - M.PadX;
		float CursorY = Card.Y + M.PadY;

		// Row 1
		CanvasLabel(Canvas, ActiveFont, X0, CursorY, Card.Name, FEGA_UIStyle::WithAlpha(FPal::TextPrimary, A), M.TitleScale);
		const float NameW = MeasureLabel(Canvas, ActiveFont, Card.Name, M.TitleScale).X;
		const float SmallLineH = Layout.FontLineHeight * M.SmallScale;
		CanvasLabel(Canvas, ActiveFont, X0 + NameW + M.InlineGap, CursorY + (M.Row1H - SmallLineH) * 0.6f, Card.EmotionLabel,
			FEGA_UIStyle::WithAlpha(Brighten(Card.EmotionColor, 0.30f), A), M.SmallScale);

		const float LODTextW = MeasureLabel(Canvas, ActiveFont, Card.LODTag, M.ChipScale).X;
		const float LODChipW = LODTextW + M.ChipPadX * 2.0f;
		const float LODChipX = XEnd - LODChipW;
		const float LODChipY = CursorY + (M.Row1H - M.ChipH) * 0.5f;
		CanvasRect(Canvas, LODChipX, LODChipY, LODChipW, M.ChipH, FEGA_UIStyle::WithAlpha(FEGA_UIStyle::SoftBg(Card.LODColor), 0.80f * A));
		CanvasLabel(Canvas, ActiveFont, LODChipX + M.ChipPadX, LODChipY + M.ChipPadY, Card.LODTag, FEGA_UIStyle::WithAlpha(Card.LODColor, A), M.ChipScale, false);
		CursorY += M.Row1H + M.RowGap;

		// Row 2
		float RowX = X0;
		const float StateTextW = MeasureLabel(Canvas, ActiveFont, Card.StateLabel, M.ChipScale).X;
		CanvasRect(Canvas, RowX, CursorY, StateTextW + M.ChipPadX * 2.0f, M.ChipH, FEGA_UIStyle::WithAlpha(FEGA_UIStyle::SoftBg(Card.StateColor), 0.88f * A));
		CanvasRect(Canvas, RowX, CursorY, 2.0f * S, M.ChipH, FEGA_UIStyle::WithAlpha(Card.StateColor, A));
		CanvasLabel(Canvas, ActiveFont, RowX + M.ChipPadX, CursorY + M.ChipPadY, Card.StateLabel, FEGA_UIStyle::WithAlpha(Brighten(Card.StateColor, 0.15f), A), M.ChipScale, false);
		RowX += StateTextW + M.ChipPadX * 2.0f + M.InlineGap;
		if (!Card.PlanLabel.IsEmpty())
		{
			CanvasLabel(Canvas, ActiveFont, RowX, CursorY + M.ChipPadY, Card.PlanLabel, FEGA_UIStyle::WithAlpha(FPal::TextSecondary, A), M.ChipScale);
			RowX += MeasureLabel(Canvas, ActiveFont, Card.PlanLabel, M.ChipScale).X + M.InlineGap;
		}
		if (!Card.QueueLabel.IsEmpty())
		{
			const float QTextW = MeasureLabel(Canvas, ActiveFont, Card.QueueLabel, M.ChipScale).X;
			const float QChipX = FMath::Min(RowX, XEnd - QTextW - M.ChipPadX * 2.0f);
			CanvasRect(Canvas, QChipX, CursorY, QTextW + M.ChipPadX * 2.0f, M.ChipH, FEGA_UIStyle::WithAlpha(FEGA_UIStyle::SoftBg(FPal::Warning), 0.85f * A));
			CanvasLabel(Canvas, ActiveFont, QChipX + M.ChipPadX, CursorY + M.ChipPadY, Card.QueueLabel, FEGA_UIStyle::WithAlpha(FPal::Warning, A), M.ChipScale, false);
		}
		CursorY += M.ChipH;

		// Row 3
		if (!Card.bCompact)
		{
			CursorY += M.RowGap;
			const float RowH = FMath::Max(M.Row3H, M.ChipH);
			const float TextY = CursorY + (RowH - SmallLineH) * 0.5f;
			RowX = X0;
			if (!Card.SubjectLabel.IsEmpty())
			{
				CanvasLabel(Canvas, ActiveFont, RowX, TextY, Card.SubjectLabel, FEGA_UIStyle::WithAlpha(FPal::TextMuted, A), M.SmallScale);
				RowX += MeasureLabel(Canvas, ActiveFont, Card.SubjectLabel, M.SmallScale).X + M.InlineGap;
			}

			struct FRelationBar
			{
				const TCHAR* Label;
				float Value;
				FLinearColor Color;
			};
			const FRelationBar Bars[] = {
				{ TEXT("恐"), Card.Attitude.FearScore, FPal::Danger },
				{ TEXT("敬"), Card.Attitude.RespectScore, FPal::Success },
				{ TEXT("厌"), Card.Attitude.DisgustScore, FPal::Warning }
			};
			for (const FRelationBar& Bar : Bars)
			{
				const FString Label(Bar.Label);
				CanvasLabel(Canvas, ActiveFont, RowX, TextY, Label, FEGA_UIStyle::WithAlpha(FPal::TextMuted, A), M.SmallScale);
				RowX += MeasureLabel(Canvas, ActiveFont, Label, M.SmallScale).X + 3.0f * S;

				const float BarY = CursorY + (RowH - M.BarH) * 0.5f;
				const float Fill = FMath::Clamp(Bar.Value / 100.0f, 0.0f, 1.0f);
				CanvasRect(Canvas, RowX, BarY, M.BarW, M.BarH, FLinearColor(1.0f, 1.0f, 1.0f, 0.10f * A));
				CanvasRect(Canvas, RowX, BarY, M.BarW * Fill, M.BarH, FEGA_UIStyle::WithAlpha(Bar.Color, 0.95f * A));
				RowX += M.BarW + M.InlineGap * 1.4f;
			}

			if (Card.Attitude.bIsIgnored)
			{
				const FString IgnoredLabel(TEXT("拉黑"));
				const float TagW = MeasureLabel(Canvas, ActiveFont, IgnoredLabel, M.ChipScale).X + M.ChipPadX * 2.0f;
				const float TagX = FMath::Min(RowX, XEnd - TagW);
				const float TagY = CursorY + (RowH - M.ChipH) * 0.5f;
				CanvasRect(Canvas, TagX, TagY, TagW, M.ChipH, FEGA_UIStyle::WithAlpha(FEGA_UIStyle::SoftBg(FPal::Danger), 0.90f * A));
				CanvasLabel(Canvas, ActiveFont, TagX + M.ChipPadX, TagY + M.ChipPadY, IgnoredLabel, FEGA_UIStyle::WithAlpha(FPal::Danger, A), M.ChipScale, false);
			}
			CursorY += RowH;
		}

		// Row 4
		if (!Card.BubbleLines.IsEmpty())
		{
			const float BA = A * Card.BubbleAlpha;
			CursorY += M.RowGap;
			CanvasRect(Canvas, X0, CursorY, Card.ContentW, 1.0f, FEGA_UIStyle::WithAlpha(FPal::Divider, FPal::Divider.A * BA));
			CursorY += 1.0f + M.RowGap;

			const float QuoteH = Card.BubbleLines.Num() * M.BubbleLineH;
			CanvasRect(Canvas, X0, CursorY + 1.0f, 2.0f * S, QuoteH - 2.0f, FEGA_UIStyle::WithAlpha(FPal::Warning, 0.90f * BA));
			const FLinearColor BubbleColor = FMath::Lerp(FPal::TextPrimary, FPal::Warning, 0.30f);
			for (const FString& Line : Card.BubbleLines)
			{
				CanvasLabel(Canvas, ActiveFont, X0 + 2.0f * S + M.InlineGap, CursorY, Line, FEGA_UIStyle::WithAlpha(BubbleColor, BA), M.BubbleScale);
				CursorY += M.BubbleLineH;
			}
		}
	}
}

void AEGA_LevelDebugHUD::DrawCenterInteractionPrompt(
	UFont* ActiveFont,
	const AEGA_ProvingGroundsCharacter* PlayerChar,
	const FEGA_DebugHUDFrameLayout& Layout)
{
	using namespace EGA_DebugHUDInternal;

	const float U = Layout.UIScale;
	const float CenterX = Canvas->ClipX * 0.5f;
	const float CenterY = Canvas->ClipY * 0.5f;

	const FString PromptStr = IsValid(PlayerChar) ? PlayerChar->GetInteractionPromptText().ToString().TrimStartAndEnd() : FString();
	const bool bHasPrompt = !PromptStr.IsEmpty();

	// Subtle reticle dot (accent while an interactable is focused)
	const float DotSize = FMath::Max(3.0f, 4.0f * U);
	CanvasRect(Canvas, CenterX - DotSize * 0.5f, CenterY - DotSize * 0.5f, DotSize, DotSize,
		bHasPrompt ? FEGA_UIStyle::WithAlpha(FPal::Accent, 0.90f) : FEGA_UIStyle::WithAlpha(FPal::TextPrimary, 0.40f));
	if (!bHasPrompt) return;

	// "[F] 与 X 展开对话 (hint)" -> key chip "F" + action "与 X 展开对话" + muted hint line
	FString KeyLabel(TEXT("F"));
	FString ActionText = PromptStr;
	FString ParsedKey;
	FString ParsedBody;
	if (SplitBracketTag(PromptStr, 6, ParsedKey, ParsedBody))
	{
		KeyLabel = ParsedKey;
		ActionText = ParsedBody;
	}

	FString HintText;
	static const TCHAR* const HintSeparators[] = { TEXT(" ("), TEXT("（"), TEXT(" — "), TEXT(" - ") };
	for (const TCHAR* Separator : HintSeparators)
	{
		const int32 SepIdx = ActionText.Find(Separator, ESearchCase::CaseSensitive);
		if (SepIdx <= 0) continue;
		HintText = ActionText.Mid(SepIdx + FCString::Strlen(Separator)).TrimStartAndEnd();
		ActionText = ActionText.Left(SepIdx).TrimStartAndEnd();
		HintText.RemoveFromEnd(TEXT(")"));
		HintText.RemoveFromEnd(TEXT("）"));
		break;
	}

	const float ActionScale = TextBody * 1.10f * U;
	const float HintScale = TextSmall * U;
	const float KeyScale = TextBody * U;
	const float PadX = 10.0f * U;
	const float PadY = 7.0f * U;
	const float Gap = 8.0f * U;
	const float MaxTextW = FMath::Max(160.0f * U, FMath::Min(460.0f * U, Layout.SafeRight - Layout.SafeLeft - 80.0f * U));

	ActionText = FitLabel(Canvas, ActiveFont, ActionText, ActionScale, MaxTextW);
	HintText = FitLabel(Canvas, ActiveFont, HintText, HintScale, MaxTextW);
	const FVector2D ActionSize = MeasureLabel(Canvas, ActiveFont, ActionText, ActionScale);
	const FVector2D HintSize = MeasureLabel(Canvas, ActiveFont, HintText, HintScale);
	const FVector2D KeySize = MeasureLabel(Canvas, ActiveFont, KeyLabel, KeyScale);

	const float ChipH = Layout.FontLineHeight * KeyScale + 6.0f * U;
	const float ChipW = FMath::Max(ChipH, KeySize.X + 10.0f * U);
	const float TextBlockW = FMath::Max(ActionSize.X, HintSize.X);
	const float TextBlockH = ActionSize.Y + (HintText.IsEmpty() ? 0.0f : 2.0f * U + HintSize.Y);
	const float BoxW = PadX + ChipW + Gap + TextBlockW + PadX;
	const float BoxH = PadY * 2.0f + FMath::Max(ChipH, TextBlockH);
	const float BoxX = CenterX - BoxW * 0.5f;
	const float BoxY = CenterY + 36.0f * U;

	CanvasRect(Canvas, BoxX, BoxY, BoxW, BoxH, FEGA_UIStyle::WithAlpha(FPal::PanelBg, 0.90f));
	CanvasOutline(Canvas, BoxX, BoxY, BoxW, BoxH, FEGA_UIStyle::WithAlpha(FPal::Accent, 0.35f));

	const float ChipX = BoxX + PadX;
	const float ChipY = BoxY + (BoxH - ChipH) * 0.5f;
	CanvasRect(Canvas, ChipX, ChipY, ChipW, ChipH, FPal::Accent);
	CanvasLabel(Canvas, ActiveFont, ChipX + (ChipW - KeySize.X) * 0.5f, ChipY + (ChipH - KeySize.Y) * 0.5f, KeyLabel,
		FLinearColor(0.02f, 0.05f, 0.08f, 1.0f), KeyScale, false);

	const float TextX = ChipX + ChipW + Gap;
	float TextY = BoxY + (BoxH - TextBlockH) * 0.5f;
	CanvasLabel(Canvas, ActiveFont, TextX, TextY, ActionText, FPal::TextPrimary, ActionScale);
	if (!HintText.IsEmpty())
	{
		TextY += ActionSize.Y + 2.0f * U;
		CanvasLabel(Canvas, ActiveFont, TextX, TextY, HintText, FPal::TextMuted, HintScale);
	}
}

void AEGA_LevelDebugHUD::DrawToastNotifications(
	UFont* ActiveFont,
	const AEGA_SandboxArenaManager* Arena,
	double WorldSeconds,
	const FEGA_DebugHUDFrameLayout& Layout)
{
	using namespace EGA_DebugHUDInternal;
	if (!IsValid(Arena)) return;

	const TArray<FEGA_ShowcaseToastMessage>& Toasts = Arena->GetToastMessages();
	if (Toasts.IsEmpty()) return;

	const float U = Layout.UIScale;
	const float VS = Layout.ViewportScale;
	const float CenterX = (Layout.SafeLeft + Layout.SafeRight) * 0.5f;
	const float AvailableW = FMath::Max(240.0f * U, Layout.SafeRight - Layout.SafeLeft - 24.0f * U);
	const float MaxBoxW = FMath::Min(680.0f * U, AvailableW);
	const float PadX = 12.0f * U;
	const float PadY = 7.0f * U;
	const float StripW = 3.0f * U;
	const float TagScale = TextSmall * U;
	const float BodyScale = TextBody * 1.05f * U;
	const float TagLineH = Layout.FontLineHeight * TagScale;
	const float BodyLineH = Layout.FontLineHeight * BodyScale;
	float CurrentY = FMath::Max(Layout.SafeTop - 30.0f * VS, 16.0f * VS);
	int32 DrawnCount = 0;

	for (int32 Idx = Toasts.Num() - 1; Idx >= 0 && DrawnCount < MaxVisibleToasts; --Idx)
	{
		const FEGA_ShowcaseToastMessage& Toast = Toasts[Idx];
		const double Duration = FMath::Max(0.1, static_cast<double>(Toast.DurationSeconds));
		const double Elapsed = WorldSeconds - Toast.SpawnWorldSeconds;
		if (Elapsed < 0.0 || Elapsed > Duration) continue;

		// Slide/fade in over 0.22s, fade out over the last 25% of the lifetime
		const float FadeOut = 1.0f - FMath::Clamp(static_cast<float>((Elapsed - Duration * 0.75) / (Duration * 0.25)), 0.0f, 1.0f);
		const float InT = FMath::Clamp(static_cast<float>(Elapsed / 0.22), 0.0f, 1.0f);
		const float EaseIn = 1.0f - FMath::Square(1.0f - InT);
		const float A = FadeOut * EaseIn;
		const float SlideY = (1.0f - EaseIn) * -10.0f * U;

		FString Tag;
		FString Body;
		SplitBracketTag(Toast.MessageText, 16, Tag, Body);

		const float InnerMaxW = MaxBoxW - PadX * 2.0f - StripW;
		const TArray<FString> BodyLines = WrapLabel(Canvas, ActiveFont, Body, BodyScale, InnerMaxW, 5);
		float ContentW = Tag.IsEmpty() ? 0.0f : MeasureLabel(Canvas, ActiveFont, Tag, TagScale).X;
		for (const FString& Line : BodyLines)
		{
			ContentW = FMath::Max(ContentW, MeasureLabel(Canvas, ActiveFont, Line, BodyScale).X);
		}

		const float BoxW = FMath::Clamp(ContentW + PadX * 2.0f + StripW, FMath::Min(220.0f * U, MaxBoxW), MaxBoxW);
		const float TagBlockH = Tag.IsEmpty() ? 0.0f : TagLineH + 2.0f * U;
		const float BoxH = PadY * 2.0f + TagBlockH + BodyLines.Num() * BodyLineH;
		const float BoxX = CenterX - BoxW * 0.5f;
		const float BoxY = CurrentY + SlideY;
		const FLinearColor Accent = SnapToPalette(Toast.AccentColor);

		CanvasRect(Canvas, BoxX, BoxY, BoxW, BoxH, FEGA_UIStyle::WithAlpha(FPal::PanelBg, 0.92f * A));
		CanvasOutline(Canvas, BoxX, BoxY, BoxW, BoxH, FEGA_UIStyle::WithAlpha(Accent, 0.22f * A));
		CanvasRect(Canvas, BoxX, BoxY, StripW, BoxH, FEGA_UIStyle::WithAlpha(Accent, A));

		const float TextX = BoxX + StripW + PadX;
		float TextY = BoxY + PadY;
		if (!Tag.IsEmpty())
		{
			CanvasLabel(Canvas, ActiveFont, TextX, TextY, Tag, FEGA_UIStyle::WithAlpha(Accent, A), TagScale);
			TextY += TagBlockH;
		}
		for (const FString& Line : BodyLines)
		{
			CanvasLabel(Canvas, ActiveFont, TextX, TextY, Line, FEGA_UIStyle::WithAlpha(FPal::TextPrimary, A), BodyScale);
			TextY += BodyLineH;
		}

		CurrentY += BoxH + 6.0f * U;
		++DrawnCount;
	}
}
