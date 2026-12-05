// Copyright @Cooker Dev

#include "Actors/MGC_HUD.h"

#include "Actors/MGC_BlackjackPlayerController.h"
#include "Actors/MGC_BlackjackTable.h"
#include "Actors/MGC_ChessBoardActor.h"
#include "Actors/MGC_ChessPlayerController.h"
#include "Actors/MGC_DDZPlayerController.h"
#include "Actors/MGC_DDZPlayerState.h"
#include "Actors/MGC_DDZTable.h"
#include "Actors/MGC_FloorGameState.h"
#include "Actors/MGC_GameStateBase.h"
#include "Actors/MGC_JPPlayerController.h"
#include "Actors/MGC_JPPlayerState.h"
#include "Actors/MGC_JPTable.h"
#include "Actors/MGC_PHCharacter.h"
#include "Actors/MGC_PHGameState.h"
#include "Actors/MGC_PHPlayerState.h"
#include "Actors/MGC_PlayerControllerBase.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_RoomState.h"
#include "Actors/MGC_SDCharacter.h"
#include "Actors/MGC_SDGameState.h"
#include "Actors/MGC_SDPlayerState.h"
#include "Actors/MGC_ShooterGameState.h"
#include "Actors/MGC_ShooterPlayerState.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"

namespace
{
	const TCHAR* SuitToAsciiName(EMGC_CardSuit Suit)
	{
		switch (Suit)
		{
		case EMGC_CardSuit::Spades: return TEXT("SPADES");
		case EMGC_CardSuit::Hearts: return TEXT("HEARTS");
		case EMGC_CardSuit::Clubs: return TEXT("CLUBS");
		case EMGC_CardSuit::Diamonds: return TEXT("DIAMONDS");
		default: return TEXT("NONE");
		}
	}

	int32 CalcBlackjackHandTotal(const TArray<FMGC_PlayingCard>& Deck, const TArray<int32>& CardIds)
	{
		int32 Total = 0;
		int32 Aces = 0;
		for (int32 Id : CardIds)
		{
			if (!Deck.IsValidIndex(Id)) continue;
			const FMGC_PlayingCard& Card = Deck[Id];
			Total += Card.GetBlackjackValue();
			if (Card.Rank == EMGC_CardRank::Ace) ++Aces;
		}
		while (Total > 21 && Aces > 0)
		{
			Total -= 10;
			--Aces;
		}
		return Total;
	}

	const TCHAR* RoomPhaseToAscii(EMGC_RoomPhase Phase)
	{
		switch (Phase)
		{
		case EMGC_RoomPhase::Lobby: return TEXT("LOBBY");
		case EMGC_RoomPhase::Starting: return TEXT("STARTING");
		case EMGC_RoomPhase::Playing: return TEXT("PLAYING");
		case EMGC_RoomPhase::Settling: return TEXT("SETTLING");
		case EMGC_RoomPhase::Finished: return TEXT("FINISHED");
		case EMGC_RoomPhase::Closed: return TEXT("CLOSED");
		default: return TEXT("UNKNOWN");
		}
	}
}

AMGC_HUD::AMGC_HUD()
{
	PrimaryActorTick.bCanEverTick = false;
}

void AMGC_HUD::DrawHUD()
{
	Super::DrawHUD();

	if (!Canvas || !PlayerOwner || !GEngine) return;
	UWorld* World = GetWorld();
	if (!World) return;

	UFont* Font = GEngine->GetMediumFont();
	if (!Font) Font = GEngine->GetSmallFont();
	if (!Font) return;

	const float ClipX = Canvas->ClipX;
	const float ClipY = Canvas->ClipY;
	if (ClipX <= 64.f || ClipY <= 64.f) return;

	// 猎人躲藏期全屏遮黑必须最先绘制，确保遮挡场景但保留上方 HUD 指引
	DrawHunterBlindfoldOverlay(Font, ClipX, ClipY);

	const AMGC_GameStateBase* BaseGS = World->GetGameState<AMGC_GameStateBase>();
	const AMGC_RoomState* Room = BaseGS ? BaseGS->Room.Get() : AMGC_RoomState::Get(World);
	const AMGC_PlayerStateBase* LocalPS = PlayerOwner->GetPlayerState<AMGC_PlayerStateBase>();
	const AMGC_PlayerControllerBase* MGCPC = Cast<AMGC_PlayerControllerBase>(PlayerOwner);

	FString GameTitle = TEXT("MINIGAME");
	FString PhaseInfo = Room ? FString::Printf(TEXT("PHASE: %s"), RoomPhaseToAscii(Room->Phase)) : TEXT("READY");
	FString Controls = TEXT("WASD: Move  |  Mouse: Look");

	if (World->GetGameState<AMGC_FloorGameState>())
	{
		DrawFloorHUD(Font, Room, LocalPS, ClipX, ClipY, GameTitle, PhaseInfo, Controls);
	}
	else if (World->GetGameState<AMGC_ShooterGameState>())
	{
		DrawShooterHUD(Font, LocalPS, ClipX, ClipY, GameTitle, PhaseInfo, Controls);
	}
	else if (World->GetGameState<AMGC_PHGameState>())
	{
		DrawPropHuntHUD(Font, Room, LocalPS, ClipX, ClipY, GameTitle, PhaseInfo, Controls);
	}
	else if (World->GetGameState<AMGC_SDGameState>())
	{
		DrawSocialDeductionHUD(Font, LocalPS, ClipX, ClipY, GameTitle, PhaseInfo, Controls);
	}
	else if (PlayerOwner->IsA<AMGC_ChessPlayerController>() || TActorIterator<AMGC_ChessBoardActor>(World))
	{
		DrawChessHUD(Font, LocalPS, ClipX, ClipY, GameTitle, PhaseInfo, Controls);
	}
	else if (PlayerOwner->IsA<AMGC_DDZPlayerController>() || TActorIterator<AMGC_DDZTable>(World))
	{
		DrawDDZHUD(Font, LocalPS, ClipX, ClipY, GameTitle, PhaseInfo, Controls);
	}
	else if (PlayerOwner->IsA<AMGC_BlackjackPlayerController>() || TActorIterator<AMGC_BlackjackTable>(World))
	{
		DrawBlackjackHUD(Font, LocalPS, ClipX, ClipY, GameTitle, PhaseInfo, Controls);
	}
	else if (PlayerOwner->IsA<AMGC_JPPlayerController>() || TActorIterator<AMGC_JPTable>(World))
	{
		DrawJokerPokerHUD(Font, LocalPS, ClipX, ClipY, GameTitle, PhaseInfo, Controls);
	}

	const FString SeatBadge = (LocalPS && LocalPS->SeatIndex != INDEX_NONE)
		? FString::Printf(TEXT("SEAT P%d"), LocalPS->SeatIndex + 1)
		: TEXT("SPECTATOR");

	const float TopW = FMath::Min(ClipX - 32.f, 1120.f);
	const float TopX = (ClipX - TopW) * 0.5f;
	DrawPanel(TopX, 10.f, TopW, 54.f, FLinearColor(0.03f, 0.05f, 0.09f, 0.80f), FLinearColor(0.30f, 0.62f, 0.95f, 0.35f));

	const FString HeaderLine = FString::Printf(TEXT("[MGC] %s   |   %s   |   %s"), *GameTitle, *SeatBadge, *PhaseInfo);
	DrawCenteredText(Font, HeaderLine, ClipX * 0.5f, 16.f, FLinearColor(0.95f, 0.97f, 1.0f, 1.f), 1.05f);
	DrawCenteredText(Font, Controls, ClipX * 0.5f, 39.f, FLinearColor(0.72f, 0.86f, 0.98f, 0.95f), 0.92f);

	if (Room && Room->Phase == EMGC_RoomPhase::Lobby)
	{
		DrawLobbyWaitingOverlay(Font, Room, ClipX, ClipY);
	}
	else if (Room && (Room->Phase == EMGC_RoomPhase::Settling || Room->Phase == EMGC_RoomPhase::Finished))
	{
		DrawSettlementOverlay(Font, Room, ClipX, ClipY);
	}

	DrawRejectToast(Font, MGCPC, ClipX, ClipY);
}

void AMGC_HUD::DrawPanel(float X, float Y, float W, float H, const FLinearColor& BgColor, const FLinearColor& BorderColor)
{
	if (!Canvas || W <= 0.f || H <= 0.f) return;

	FCanvasTileItem Tile(FVector2D(X, Y), FVector2D(W, H), BgColor);
	Tile.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Tile);

	FCanvasBoxItem Border(FVector2D(X, Y), FVector2D(W, H));
	Border.SetColor(BorderColor);
	Border.LineThickness = 1.f;
	Canvas->DrawItem(Border);
}

void AMGC_HUD::DrawCenteredText(UFont* Font, const FString& Text, float CenterX, float Y, const FLinearColor& Color, float Scale)
{
	if (!Canvas || !Font || Text.IsEmpty()) return;

	float TextW = 0.f;
	float TextH = 0.f;
	Canvas->StrLen(Font, Text, TextW, TextH);

	FCanvasTextItem Item(FVector2D(CenterX - TextW * Scale * 0.5f, Y), FText::AsCultureInvariant(Text), Font, Color);
	Item.Scale = FVector2D(Scale, Scale);
	Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.85f), FVector2D(1.f, 1.f));
	Canvas->DrawItem(Item);
}

void AMGC_HUD::DrawLeftText(UFont* Font, const FString& Text, float X, float Y, const FLinearColor& Color, float Scale)
{
	if (!Canvas || !Font || Text.IsEmpty()) return;

	FCanvasTextItem Item(FVector2D(X, Y), FText::AsCultureInvariant(Text), Font, Color);
	Item.Scale = FVector2D(Scale, Scale);
	Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.85f), FVector2D(1.f, 1.f));
	Canvas->DrawItem(Item);
}

void AMGC_HUD::DrawCrosshair(float CenterX, float CenterY, float Gap, float ArmLen, const FLinearColor& Color)
{
	if (!Canvas) return;

	auto DrawSeg = [this, &Color](float X0, float Y0, float X1, float Y1)
	{
		FCanvasLineItem Line(FVector2D(X0, Y0), FVector2D(X1, Y1));
		Line.SetColor(Color);
		Line.LineThickness = 1.6f;
		Canvas->DrawItem(Line);
	};

	DrawSeg(CenterX - Gap - ArmLen, CenterY, CenterX - Gap, CenterY);
	DrawSeg(CenterX + Gap, CenterY, CenterX + Gap + ArmLen, CenterY);
	DrawSeg(CenterX, CenterY - Gap - ArmLen, CenterX, CenterY - Gap);
	DrawSeg(CenterX, CenterY + Gap, CenterX, CenterY + Gap + ArmLen);
}

void AMGC_HUD::DrawHunterBlindfoldOverlay(UFont* Font, float ClipX, float ClipY)
{
	UWorld* World = GetWorld();
	if (!World || !PlayerOwner) return;

	const AMGC_PHGameState* PHGS = World->GetGameState<AMGC_PHGameState>();
	const AMGC_PHPlayerState* PHPS = PlayerOwner->GetPlayerState<AMGC_PHPlayerState>();
	if (!PHGS || !PHPS) return;
	if (PHPS->TeamId != 1 || PHGS->GetPHPhase() != EMGC_PHPhase::Hiding) return;

	FCanvasTileItem Blackout(FVector2D::ZeroVector, FVector2D(ClipX, ClipY), FLinearColor::Black);
	Blackout.BlendMode = SE_BLEND_Opaque;
	Canvas->DrawItem(Blackout);

	const int32 RemainSec = FMath::Max(0, FMath::CeilToInt(PHGS->GetPhaseTimeRemaining()));
	DrawCenteredText(Font, TEXT("HUNTER BLINDFOLDED - PROPS ARE HIDING"), ClipX * 0.5f, ClipY * 0.44f, FLinearColor(1.0f, 0.82f, 0.25f, 1.f), 1.35f);
	DrawCenteredText(Font, FString::Printf(TEXT("HUNT BEGINS IN %ds"), RemainSec), ClipX * 0.5f, ClipY * 0.50f, FLinearColor::White, 1.15f);
}

void AMGC_HUD::DrawLobbyWaitingOverlay(UFont* Font, const AMGC_RoomState* Room, float ClipX, float ClipY)
{
	if (!Room) return;

	const int32 Seated = Room->NumActiveSeated();
	const int32 MinReq = FMath::Max(Room->MinPlayers, 1);
	const float BoxW = FMath::Min(ClipX - 40.f, 760.f);
	const float BoxH = 84.f;
	const float BoxX = (ClipX - BoxW) * 0.5f;
	const float BoxY = ClipY * 0.20f;

	DrawPanel(BoxX, BoxY, BoxW, BoxH, FLinearColor(0.04f, 0.06f, 0.11f, 0.88f), FLinearColor(0.95f, 0.72f, 0.20f, 0.55f));

	if (Seated < MinReq)
	{
		DrawCenteredText(Font,
			FString::Printf(TEXT("WAITING FOR PLAYERS (%d / %d SEATED, MIN %d TO START)"), Seated, Room->MaxSeats, MinReq),
			ClipX * 0.5f, BoxY + 18.f, FLinearColor(1.0f, 0.82f, 0.25f, 1.f), 1.08f);
		DrawCenteredText(Font,
			FString::Printf(TEXT("PIE Tip: Set 'Number of Players' >= %d (Net Mode: Play As Listen Server / Client) for full match."), MinReq),
			ClipX * 0.5f, BoxY + 46.f, FLinearColor(0.85f, 0.90f, 0.96f, 0.95f), 0.92f);
	}
	else
	{
		DrawCenteredText(Font,
			FString::Printf(TEXT("PLAYERS READY (%d / %d) - STARTING MATCH..."), Seated, Room->MaxSeats),
			ClipX * 0.5f, BoxY + 30.f, FLinearColor(0.45f, 0.95f, 0.55f, 1.f), 1.12f);
	}
}

void AMGC_HUD::DrawSettlementOverlay(UFont* Font, const AMGC_RoomState* Room, float ClipX, float ClipY)
{
	if (!Room) return;

	const TArray<FMGC_PlayerResult>& Results = Room->MatchResult.PlayerResults;
	const int32 RowCount = FMath::Max(Results.Num(), 1);
	const float BoxW = FMath::Min(ClipX - 48.f, 560.f);
	const float BoxH = 92.f + RowCount * 24.f;
	const float BoxX = (ClipX - BoxW) * 0.5f;
	const float BoxY = (ClipY - BoxH) * 0.5f;

	DrawPanel(BoxX, BoxY, BoxW, BoxH, FLinearColor(0.03f, 0.05f, 0.09f, 0.92f), FLinearColor(0.95f, 0.80f, 0.30f, 0.65f));

	const FString Title = Room->MatchResult.Outcome == EMGC_MatchOutcome::Completed
		? TEXT("MATCH COMPLETE - FINAL STANDINGS")
		: TEXT("MATCH ENDED (ABORTED)");
	DrawCenteredText(Font, Title, ClipX * 0.5f, BoxY + 14.f, FLinearColor(1.0f, 0.85f, 0.30f, 1.f), 1.12f);

	if (Results.Num() == 0)
	{
		DrawCenteredText(Font, TEXT("No player results recorded."), ClipX * 0.5f, BoxY + 46.f, FLinearColor(0.8f, 0.8f, 0.8f, 1.f), 0.95f);
	}
	else
	{
		for (int32 Idx = 0; Idx < Results.Num(); ++Idx)
		{
			const FMGC_PlayerResult& R = Results[Idx];
			const FString Tag = R.bWinner ? TEXT(" [WINNER]") : TEXT("");
			const FString Line = FString::Printf(TEXT("#%d   SEAT P%d   |   SCORE: %d%s"),
				R.Rank > 0 ? R.Rank : (Idx + 1), R.SeatIndex + 1, R.Score, *Tag);
			const FLinearColor RowColor = R.bWinner ? FLinearColor(0.45f, 0.98f, 0.55f, 1.f) : FLinearColor(0.90f, 0.93f, 0.98f, 1.f);
			DrawCenteredText(Font, Line, ClipX * 0.5f, BoxY + 44.f + Idx * 24.f, RowColor, 0.98f);
		}
	}

	DrawCenteredText(Font, TEXT("Returning to Lobby shortly..."), ClipX * 0.5f, BoxY + BoxH - 26.f, FLinearColor(0.70f, 0.80f, 0.92f, 0.9f), 0.88f);
}

void AMGC_HUD::DrawRejectToast(UFont* Font, const AMGC_PlayerControllerBase* PC, float ClipX, float ClipY)
{
	UWorld* World = GetWorld();
	if (!World || !PC || PC->GetLastRejectReason().IsEmpty()) return;

	const double Elapsed = World->GetTimeSeconds() - PC->GetLastRejectWorldTime();
	if (Elapsed < 0.0 || Elapsed > 2.6) return;

	const float Alpha = FMath::Clamp(static_cast<float>((2.6 - Elapsed) / 0.6), 0.2f, 1.f);
	const float BoxW = FMath::Min(ClipX - 64.f, 520.f);
	const float BoxX = (ClipX - BoxW) * 0.5f;
	const float BoxY = ClipY - 108.f;

	DrawPanel(BoxX, BoxY, BoxW, 32.f, FLinearColor(0.28f, 0.05f, 0.05f, 0.85f * Alpha), FLinearColor(1.f, 0.35f, 0.35f, 0.7f * Alpha));
	DrawCenteredText(Font, FString::Printf(TEXT("! %s"), *PC->GetLastRejectReason()), ClipX * 0.5f, BoxY + 7.f, FLinearColor(1.f, 0.65f, 0.65f, Alpha), 0.96f);
}

void AMGC_HUD::DrawFloorHUD(UFont* Font, const AMGC_RoomState* Room, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls)
{
	OutTitle = TEXT("FLOOR DISAPPEAR");
	OutControls = TEXT("WASD: Move  |  Mouse: Look  |  Space: Jump  |  Tiles vanish after stepping!");

	const AMGC_FloorGameState* FloorGS = GetWorld()->GetGameState<AMGC_FloorGameState>();
	if (!FloorGS) return;

	const int32 ElimCount = FloorGS->GetEliminatedSeats().Num();
	const int32 TotalSeated = Room ? FMath::Max(Room->NumSeated(), ElimCount) : ElimCount;
	const int32 AliveCount = FMath::Max(TotalSeated - ElimCount, 0);
	const bool bLocalElim = LocalPS && FloorGS->GetEliminatedSeats().Contains(LocalPS->SeatIndex);

	switch (FloorGS->GetFloorPhase())
	{
	case EMGC_FloorPhase::Countdown:
		OutPhaseInfo = FString::Printf(TEXT("GET READY (%ds)"), FMath::Max(FloorGS->RemainingSeconds, 0));
		break;
	case EMGC_FloorPhase::Playing:
		OutPhaseInfo = FString::Printf(TEXT("ALIVE: %d/%d   |   TIME: %.0fs"), AliveCount, TotalSeated, FloorGS->GetSyncedMatchTime());
		break;
	case EMGC_FloorPhase::Finished:
		OutPhaseInfo = TEXT("ROUND FINISHED");
		break;
	}

	if (bLocalElim && FloorGS->GetFloorPhase() == EMGC_FloorPhase::Playing)
	{
		const float BarW = 420.f;
		DrawPanel((ClipX - BarW) * 0.5f, ClipY - 56.f, BarW, 34.f, FLinearColor(0.22f, 0.04f, 0.04f, 0.82f));
		DrawCenteredText(Font, TEXT("ELIMINATED - SPECTATING SURVIVORS"), ClipX * 0.5f, ClipY - 48.f, FLinearColor(1.f, 0.55f, 0.55f, 1.f), 0.96f);
	}
}

void AMGC_HUD::DrawShooterHUD(UFont* Font, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls)
{
	OutTitle = TEXT("ARENA SHOOTER");
	OutControls = TEXT("WASD/Space: Move & Jump  |  LMB: Fire  |  RMB: ADS  |  [R] Reload  |  [1]-[6] Loadout");

	const AMGC_ShooterGameState* ShooterGS = GetWorld()->GetGameState<AMGC_ShooterGameState>();
	const AMGC_ShooterPlayerState* ShooterPS = Cast<AMGC_ShooterPlayerState>(LocalPS);
	if (!ShooterGS) return;

	const EMGC_ShooterPhase SPhase = ShooterGS->GetShooterPhase();
	const FMGC_ShooterConfig& Cfg = ShooterGS->GetConfig();
	const int32 ScoreRed = ShooterGS->GetTeamScore(0);
	const int32 ScoreBlue = ShooterGS->GetTeamScore(1);

	const TCHAR* PhaseStr = TEXT("LIVE");
	float PhaseRem = 0.f;
	switch (SPhase)
	{
	case EMGC_ShooterPhase::Loadout:
		PhaseStr = TEXT("LOADOUT");
		PhaseRem = FMath::Max(0.f, Cfg.LoadoutSeconds - ShooterGS->GetPhaseTime());
		break;
	case EMGC_ShooterPhase::Freeze:
		PhaseStr = TEXT("FREEZE");
		PhaseRem = FMath::Max(0.f, Cfg.FreezeSeconds - ShooterGS->GetPhaseTime());
		break;
	case EMGC_ShooterPhase::Live:
		PhaseStr = TEXT("LIVE");
		PhaseRem = FMath::Max(0.f, Cfg.RoundHardCapSeconds - ShooterGS->GetPhaseTime());
		break;
	case EMGC_ShooterPhase::RoundEnd:
		PhaseStr = TEXT("ROUND END");
		PhaseRem = FMath::Max(0.f, Cfg.RoundEndSeconds - ShooterGS->GetPhaseTime());
		break;
	case EMGC_ShooterPhase::MatchEnd:
		PhaseStr = TEXT("MATCH END");
		break;
	}

	OutPhaseInfo = FString::Printf(TEXT("R%d %s (%ds)   |   RED %d : %d BLUE (FT%d)"),
		FMath::Max(ShooterGS->GetRoundNumber(), 1), PhaseStr, FMath::CeilToInt(PhaseRem), ScoreRed, ScoreBlue, Cfg.RoundsToWin);

	if (SPhase == EMGC_ShooterPhase::Loadout)
	{
		const FName CurWep = ShooterPS ? ShooterPS->GetCurrentWeaponId() : NAME_None;
		const float BarW = FMath::Min(ClipX - 40.f, 880.f);
		const float BarX = (ClipX - BarW) * 0.5f;
		DrawPanel(BarX, 72.f, BarW, 52.f, FLinearColor(0.04f, 0.08f, 0.14f, 0.88f), FLinearColor(0.35f, 0.78f, 1.f, 0.55f));
		DrawCenteredText(Font,
			FString::Printf(TEXT("SELECT LOADOUT ([1]-[6]):  [1] RIFLE  [2] SMG  [3] SHOTGUN  [4] LMG*  [5] SNIPER*  [6] RPG*   (EQUIPPED: %s)"),
				*CurWep.ToString().ToUpper()),
			ClipX * 0.5f, 80.f, FLinearColor(1.f, 0.88f, 0.35f, 1.f), 0.95f);
		DrawCenteredText(Font, TEXT("*Heavy weapons limited per team. Match unlocks when Loadout & Freeze timers end."),
			ClipX * 0.5f, 101.f, FLinearColor(0.78f, 0.88f, 0.96f, 0.9f), 0.86f);
	}

	if (SPhase == EMGC_ShooterPhase::Live && ShooterGS->GetRingDps() > 0.f)
	{
		DrawCenteredText(Font,
			FString::Printf(TEXT("RING ACTIVE: Radius %.0fm  |  Outside Damage %.0f HP/s"), ShooterGS->GetRingRadius() * 0.01f, ShooterGS->GetRingDps()),
			ClipX * 0.5f, 74.f, FLinearColor(1.f, 0.42f, 0.35f, 1.f), 0.96f);
	}

	if (ShooterPS && ShooterPS->IsAlive() && (SPhase == EMGC_ShooterPhase::Live || SPhase == EMGC_ShooterPhase::Freeze))
	{
		const float Gap = ShooterPS->IsAds() ? 3.f : 6.f;
		DrawCrosshair(ClipX * 0.5f, ClipY * 0.5f, Gap, 9.f, FLinearColor(0.35f, 1.f, 0.55f, 0.92f));
	}

	if (ShooterPS && ShooterPS->IsSeated())
	{
		const FString TeamStr = ShooterPS->TeamId == 0 ? TEXT("RED") : TEXT("BLUE");
		const FString WepStr = ShooterPS->GetCurrentWeaponId().IsNone() ? TEXT("RIFLE") : ShooterPS->GetCurrentWeaponId().ToString().ToUpper();
		const FString AmmoStr = !ShooterPS->IsAlive()
			? TEXT("DEAD")
			: (ShooterPS->IsReloading()
				? FString::Printf(TEXT("RELOADING... (%d/%d)"), ShooterPS->GetMagAmmo(), ShooterPS->GetReserveAmmo())
				: FString::Printf(TEXT("AMMO: %d / %d"), ShooterPS->GetMagAmmo(), ShooterPS->GetReserveAmmo()));

		const FString BottomLine = FString::Printf(TEXT("TEAM: %s   |   HP: %d   |   WEAPON: %s   |   %s   |   K/D: %d/%d"),
			*TeamStr, FMath::RoundToInt(ShooterPS->GetHealth()), *WepStr, *AmmoStr, ShooterPS->GetKills(), ShooterPS->GetDeaths());

		const float BarW = FMath::Min(ClipX - 40.f, 760.f);
		DrawPanel((ClipX - BarW) * 0.5f, ClipY - 54.f, BarW, 38.f, FLinearColor(0.03f, 0.05f, 0.09f, 0.84f));
		const FLinearColor StatusColor = ShooterPS->IsAlive() ? FLinearColor(0.92f, 0.97f, 1.f, 1.f) : FLinearColor(1.f, 0.50f, 0.50f, 1.f);
		DrawCenteredText(Font, BottomLine, ClipX * 0.5f, ClipY - 45.f, StatusColor, 0.98f);
	}
}

void AMGC_HUD::DrawPropHuntHUD(UFont* Font, const AMGC_RoomState* Room, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls)
{
	OutTitle = TEXT("PROP HUNT");

	const AMGC_PHGameState* PHGS = GetWorld()->GetGameState<AMGC_PHGameState>();
	const AMGC_PHPlayerState* PHPS = Cast<AMGC_PHPlayerState>(LocalPS);
	if (!PHGS) return;

	const EMGC_PHPhase Phase = PHGS->GetPHPhase();
	const int32 RemSec = FMath::Max(0, FMath::CeilToInt(PHGS->GetPhaseTimeRemaining()));

	int32 AliveProps = 0;
	for (APlayerState* BasePS : PHGS->PlayerArray)
	{
		const AMGC_PHPlayerState* ItPS = Cast<AMGC_PHPlayerState>(BasePS);
		if (ItPS && ItPS->IsSeated() && ItPS->TeamId == 0 && ItPS->IsAlive()) ++AliveProps;
	}

	if (Phase == EMGC_PHPhase::Hiding)
	{
		OutPhaseInfo = FString::Printf(TEXT("HIDING (%ds)   |   PROPS ALIVE: %d"), RemSec, AliveProps);
	}
	else if (Phase == EMGC_PHPhase::Hunting)
	{
		OutPhaseInfo = FString::Printf(TEXT("HUNTING (%ds)   |   PROPS ALIVE: %d"), RemSec, AliveProps);
	}
	else
	{
		const TCHAR* WinStr = PHGS->GetWinner() == EMGC_PHWinner::Hunters ? TEXT("HUNTERS WIN") : TEXT("PROPS WIN");
		OutPhaseInfo = FString::Printf(TEXT("FINISHED (%s)"), WinStr);
	}

	const bool bIsHunter = PHPS && PHPS->TeamId == 1;
	OutControls = bIsHunter
		? TEXT("HUNTER: WASD/Space Move  |  LMB: Shoot Prop (Miss costs HP!)  |  Listen for Whistles")
		: TEXT("PROP: Aim at Prop + LMB: Morph  |  RMB: Lock/Unlock Pose  |  WASD/Space: Move");

	if (PHPS && PHPS->IsAlive() && !(bIsHunter && Phase == EMGC_PHPhase::Hiding))
	{
		DrawCrosshair(ClipX * 0.5f, ClipY * 0.5f, 5.f, 8.f, bIsHunter ? FLinearColor(1.f, 0.45f, 0.35f, 0.9f) : FLinearColor(0.35f, 0.95f, 1.f, 0.9f));
	}

	if (PHPS && PHPS->IsSeated())
	{
		const AMGC_PHCharacter* PHChar = Cast<AMGC_PHCharacter>(PlayerOwner->GetPawn());
		const FString RoleStr = bIsHunter ? TEXT("HUNTER") : TEXT("PROP");
		const FString ExtraStr = bIsHunter
			? FString::Printf(TEXT("PROPS REMAINING: %d"), AliveProps)
			: FString::Printf(TEXT("POSE LOCK: %s  |  DISGUISED: %s"),
				(PHChar && PHChar->IsPropLocked()) ? TEXT("LOCKED") : TEXT("FREE"),
				(PHChar && PHChar->GetDisguise().bValid) ? TEXT("YES") : TEXT("NO"));

		const FString BottomLine = !PHPS->IsAlive()
			? FString::Printf(TEXT("ROLE: %s   |   ELIMINATED - SPECTATING"), *RoleStr)
			: FString::Printf(TEXT("ROLE: %s   |   HP: %d / %d   |   %s"),
				*RoleStr, FMath::RoundToInt(PHPS->GetHp()), FMath::Max(1, FMath::RoundToInt(PHPS->GetMaxHp())), *ExtraStr);

		const float BarW = FMath::Min(ClipX - 40.f, 740.f);
		DrawPanel((ClipX - BarW) * 0.5f, ClipY - 54.f, BarW, 38.f, FLinearColor(0.03f, 0.05f, 0.09f, 0.84f));
		DrawCenteredText(Font, BottomLine, ClipX * 0.5f, ClipY - 45.f,
			PHPS->IsAlive() ? FLinearColor(0.92f, 0.97f, 1.f, 1.f) : FLinearColor(1.f, 0.52f, 0.52f, 1.f), 0.98f);
	}
}

void AMGC_HUD::DrawSocialDeductionHUD(UFont* Font, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls)
{
	OutTitle = TEXT("SOCIAL DEDUCTION");

	const AMGC_SDGameState* SDGS = GetWorld()->GetGameState<AMGC_SDGameState>();
	const AMGC_SDPlayerState* SDPS = Cast<AMGC_SDPlayerState>(LocalPS);
	if (!SDGS) return;

	const EMGC_SDPhase Phase = SDGS->GetSDPhase();
	const int32 RemSec = FMath::Max(0, FMath::CeilToInt(SDGS->GetPhaseTimeRemaining()));

	switch (Phase)
	{
	case EMGC_SDPhase::FreeRoam:
		OutPhaseInfo = FString::Printf(TEXT("FREE ROAM   |   CREW TASKS: %d / %d"), SDGS->GetTaskProgress(), SDGS->GetTaskTotal());
		break;
	case EMGC_SDPhase::Meeting:
		OutPhaseInfo = FString::Printf(TEXT("MEETING DISCUSSION (%ds)   |   TASKS: %d / %d"), RemSec, SDGS->GetTaskProgress(), SDGS->GetTaskTotal());
		break;
	case EMGC_SDPhase::Voting:
		OutPhaseInfo = FString::Printf(TEXT("VOTING (%ds)   |   VOTES CAST: %d"), RemSec, SDGS->GetVotesCast());
		break;
	case EMGC_SDPhase::Ejection:
		OutPhaseInfo = SDGS->GetLastEjectedSeat() == INDEX_NONE
			? TEXT("EJECTION: NO ONE EJECTED (TIE / SKIP)")
			: FString::Printf(TEXT("EJECTION: P%d WAS EJECTED"), SDGS->GetLastEjectedSeat() + 1);
		break;
	case EMGC_SDPhase::Finished:
		OutPhaseInfo = SDGS->GetWinner() == EMGC_SDWinner::Impostor ? TEXT("FINISHED: IMPOSTORS WIN") : TEXT("FINISHED: CREWMATES WIN");
		break;
	}

	const bool bIsImpostor = SDPS && SDPS->SecretRole == EMGC_SDRole::Impostor;
	if (Phase == EMGC_SDPhase::Voting)
	{
		OutControls = TEXT("VOTE NOW: Press [1]-[8] to Vote Seat P1..P8  |  Press [P] to Skip Vote");
	}
	else if (bIsImpostor)
	{
		OutControls = TEXT("IMPOSTOR: LMB Kill Nearby  |  [Q] Sabotage Reactor  |  [F]/[E] Report Corpse / Fix Reactor / Emergency");
	}
	else
	{
		OutControls = TEXT("CREWMATE: Hold [F]/[E] at Assigned Task Station or Reactor  |  Tap [F]/[E] Report Corpse / Emergency");
	}

	if (SDGS->IsSabotageActive())
	{
		const int32 SabSec = FMath::Max(0, FMath::CeilToInt(SDGS->GetSabotageTimeRemaining()));
		const float AlertW = FMath::Min(ClipX - 40.f, 700.f);
		DrawPanel((ClipX - AlertW) * 0.5f, 70.f, AlertW, 34.f, FLinearColor(0.38f, 0.03f, 0.03f, 0.90f), FLinearColor(1.f, 0.30f, 0.30f, 0.85f));
		DrawCenteredText(Font,
			FString::Printf(TEXT("ALERT: REACTOR MELTDOWN IN %ds - HOLD [F]/[E] AT REACTOR PILLAR TO FIX!"), SabSec),
			ClipX * 0.5f, 78.f, FLinearColor(1.f, 0.82f, 0.82f, 1.f), 0.98f);
	}

	if (Phase == EMGC_SDPhase::Meeting || Phase == EMGC_SDPhase::Voting)
	{
		const float VoteW = FMath::Min(ClipX - 40.f, 680.f);
		DrawPanel((ClipX - VoteW) * 0.5f, 110.f, VoteW, 48.f, FLinearColor(0.05f, 0.08f, 0.16f, 0.88f), FLinearColor(0.45f, 0.72f, 1.f, 0.55f));
		const FString Prompt = Phase == EMGC_SDPhase::Meeting
			? FString::Printf(TEXT("EMERGENCY MEETING - DISCUSS SUSPECTS (Voting opens in %ds)"), RemSec)
			: FString::Printf(TEXT("CAST SECRET BALLOT (%ds):  [1]-[8] Vote P1..P8   |   [P] Skip   (Voted: %d)"), RemSec, SDGS->GetVotesCast());
		DrawCenteredText(Font, Prompt, ClipX * 0.5f, 125.f, FLinearColor(1.f, 0.90f, 0.45f, 1.f), 0.96f);
	}

	// 左上角本机私有身份与任务/冷却卡（仅读取本机 OwnerOnly PlayerState）
	if (SDPS && SDPS->IsSeated())
	{
		DrawPanel(16.f, 74.f, 356.f, 78.f, FLinearColor(0.03f, 0.05f, 0.09f, 0.84f));
		const FString GhostSuffix = SDPS->bGhost ? TEXT(" (GHOST)") : TEXT("");

		if (bIsImpostor)
		{
			DrawLeftText(Font, FString::Printf(TEXT("SECRET ROLE: IMPOSTOR%s"), *GhostSuffix), 26.f, 82.f, FLinearColor(1.f, 0.35f, 0.35f, 1.f), 1.0f);
			const FString CdStr = SDPS->KillCdRemaining > 0.05f
				? FString::Printf(TEXT("KILL COOLDOWN: %.1fs"), SDPS->KillCdRemaining)
				: TEXT("KILL READY (LMB near Crewmate)");
			DrawLeftText(Font, CdStr, 26.f, 105.f, FLinearColor(1.f, 0.80f, 0.45f, 1.f), 0.92f);

			FString Partners;
			for (int32 ImpSeat : SDPS->KnownImpostorSeats)
			{
				if (ImpSeat == SDPS->SeatIndex) continue;
				if (!Partners.IsEmpty()) Partners += TEXT(", ");
				Partners += FString::Printf(TEXT("P%d"), ImpSeat + 1);
			}
			DrawLeftText(Font, Partners.IsEmpty() ? TEXT("SOLO IMPOSTOR  |  [Q] Sabotage") : FString::Printf(TEXT("TEAMMATE: %s  |  [Q] Sabotage"), *Partners),
				26.f, 126.f, FLinearColor(0.82f, 0.88f, 0.96f, 0.95f), 0.88f);
		}
		else
		{
			DrawLeftText(Font, FString::Printf(TEXT("SECRET ROLE: CREWMATE%s"), *GhostSuffix), 26.f, 82.f, FLinearColor(0.35f, 0.92f, 1.f, 1.f), 1.0f);
			FString TaskList;
			for (int32 StIdx : SDPS->PendingTaskStations)
			{
				if (!TaskList.IsEmpty()) TaskList += TEXT(", ");
				TaskList += FString::Printf(TEXT("TASK #%d"), StIdx + 1);
			}
			DrawLeftText(Font, TaskList.IsEmpty() ? TEXT("ALL PERSONAL TASKS COMPLETE!") : FString::Printf(TEXT("TODO: %s"), *TaskList),
				26.f, 105.f, FLinearColor(0.65f, 0.98f, 0.72f, 1.f), 0.92f);
			DrawLeftText(Font, FString::Printf(TEXT("COMPLETED: %d   |   Ghosts can still finish tasks"), SDPS->CompletedTaskCount),
				26.f, 126.f, FLinearColor(0.82f, 0.88f, 0.96f, 0.95f), 0.86f);
		}
	}

	if (const AMGC_SDCharacter* SDChar = Cast<AMGC_SDCharacter>(PlayerOwner->GetPawn()))
	{
		const float HoldProg = SDChar->GetInteractionHoldProgress();
		if (HoldProg > 0.01f)
		{
			const float BarW = 280.f;
			const float BarX = (ClipX - BarW) * 0.5f;
			const float BarY = ClipY * 0.60f;
			DrawPanel(BarX, BarY, BarW, 28.f, FLinearColor(0.04f, 0.06f, 0.10f, 0.88f));
			FCanvasTileItem Fill(FVector2D(BarX + 2.f, BarY + 2.f), FVector2D((BarW - 4.f) * FMath::Clamp(HoldProg, 0.f, 1.f), 24.f), FLinearColor(0.25f, 0.85f, 0.45f, 0.90f));
			Fill.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Fill);
			DrawCenteredText(Font, FString::Printf(TEXT("%s (%d%%)"), *SDChar->GetInteractionHoldLabel(), FMath::RoundToInt(HoldProg * 100.f)),
				ClipX * 0.5f, BarY + 5.f, FLinearColor::White, 0.92f);
		}
	}
}

void AMGC_HUD::DrawChessHUD(UFont* Font, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls)
{
	OutTitle = TEXT("WIZARD CHESS 3D");
	OutControls = TEXT("LMB: Select Piece -> Click Highlighted Square  |  RMB Drag: Orbit  |  Wheel: Zoom  |  Promote: [1]Q [2]R [3]B [4]N");

	const AMGC_ChessBoardActor* Board = nullptr;
	for (TActorIterator<AMGC_ChessBoardActor> It(GetWorld()); It; ++It)
	{
		Board = *It;
		break;
	}
	if (!Board) return;

	const TCHAR* TurnStr = Board->RepCurrentPlayer == 0 ? TEXT("WHITE (P1)") : TEXT("BLACK (P2)");
	if (Board->RepGameOver)
	{
		const FString WinStr = Board->RepWinner == INDEX_NONE
			? TEXT("DRAW")
			: (Board->RepWinner == 0 ? TEXT("WHITE WINS") : TEXT("BLACK WINS"));
		OutPhaseInfo = FString::Printf(TEXT("GAME OVER: %s   |   MOVES: %d"), *WinStr, Board->RepMoveList.Num());
	}
	else
	{
		OutPhaseInfo = FString::Printf(TEXT("TURN: %s%s   |   MOVES: %d"),
			TurnStr, Board->bCheckOnCurrentSide ? TEXT(" [CHECK!]") : TEXT(""), Board->RepMoveList.Num());
	}

	const FString SideStr = (LocalPS && LocalPS->SeatIndex == 0)
		? TEXT("YOUR SIDE: WHITE (Bottom -Y)")
		: ((LocalPS && LocalPS->SeatIndex == 1) ? TEXT("YOUR SIDE: BLACK (Top +Y)") : TEXT("SPECTATING (Empty seat auto-played by AI)"));

	const float BarW = FMath::Min(ClipX - 40.f, 680.f);
	DrawPanel((ClipX - BarW) * 0.5f, ClipY - 52.f, BarW, 36.f, FLinearColor(0.03f, 0.05f, 0.09f, 0.84f));
	const bool bMyTurn = !Board->RepGameOver && LocalPS && LocalPS->SeatIndex == Board->RepCurrentPlayer;
	DrawCenteredText(Font,
		FString::Printf(TEXT("%s   |   %s"), *SideStr, bMyTurn ? TEXT("YOUR TURN!") : TurnStr),
		ClipX * 0.5f, ClipY - 43.f, bMyTurn ? FLinearColor(1.f, 0.88f, 0.35f, 1.f) : FLinearColor(0.88f, 0.93f, 0.98f, 1.f), 0.96f);
}

void AMGC_HUD::DrawDDZHUD(UFont* Font, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls)
{
	OutTitle = TEXT("DOU DI ZHU (3P)");

	const AMGC_DDZTable* Table = nullptr;
	for (TActorIterator<AMGC_DDZTable> It(GetWorld()); It; ++It)
	{
		Table = *It;
		break;
	}

	const AMGC_DDZPlayerState* DDZPS = Cast<AMGC_DDZPlayerState>(LocalPS);
	if (!Table)
	{
		OutControls = TEXT("3-Player Card Game: Bid [1][2][3] or [P] Pass  |  LMB Select Cards -> [Space] Play / [P] Pass");
		return;
	}

	const TCHAR* PhaseStr = Table->RepPhase == EMGC_DDZPhase::Bidding ? TEXT("BIDDING")
		: (Table->RepPhase == EMGC_DDZPhase::Playing ? TEXT("PLAYING") : TEXT("OVER"));
	const FString LandlordStr = Table->RepLandlord == INDEX_NONE ? TEXT("-") : FString::Printf(TEXT("P%d"), Table->RepLandlord + 1);

	OutPhaseInfo = FString::Printf(TEXT("%s   |   TURN: P%d   |   LANDLORD: %s   |   MULT: x%d"),
		PhaseStr, Table->RepCurrentPlayer + 1, *LandlordStr, Table->RepMultiplier);

	OutControls = Table->RepPhase == EMGC_DDZPhase::Bidding
		? TEXT("BIDDING: Press [1] 1pt  |  [2] 2pt  |  [3] 3pt  |  [P] Pass   (RMB Drag / Wheel: Camera)")
		: TEXT("PLAYING: LMB Click Cards to Select  |  [Space] Play Selected  |  [P] Pass  |  RMB/Wheel: Camera");

	FString Counts;
	for (int32 Idx = 0; Idx < Table->RepHandCounts.Num(); ++Idx)
	{
		if (!Counts.IsEmpty()) Counts += TEXT("  ");
		Counts += FString::Printf(TEXT("P%d:%d"), Idx + 1, Table->RepHandCounts[Idx]);
	}

	const bool bMyTurn = !Table->RepGameOver && LocalPS && LocalPS->SeatIndex == Table->RepCurrentPlayer;
	const int32 HandNum = DDZPS ? DDZPS->HandIds.Num() : 0;
	const int32 SelNum = DDZPS ? DDZPS->SelectedIds.Num() : 0;
	const FString RoleTag = (LocalPS && Table->RepLandlord != INDEX_NONE)
		? (LocalPS->SeatIndex == Table->RepLandlord ? TEXT("LANDLORD") : TEXT("PEASANT"))
		: TEXT("BIDDING");

	const float BarW = FMath::Min(ClipX - 40.f, 760.f);
	DrawPanel((ClipX - BarW) * 0.5f, ClipY - 52.f, BarW, 36.f, FLinearColor(0.03f, 0.05f, 0.09f, 0.84f));
	DrawCenteredText(Font,
		FString::Printf(TEXT("ROLE: %s   |   CARDS LEFT [%s]   |   HAND: %d (SELECTED: %d)   |   %s"),
			*RoleTag, *Counts, HandNum, SelNum, bMyTurn ? TEXT("YOUR TURN!") : TEXT("WAITING")),
		ClipX * 0.5f, ClipY - 43.f, bMyTurn ? FLinearColor(1.f, 0.88f, 0.35f, 1.f) : FLinearColor(0.90f, 0.94f, 0.98f, 1.f), 0.95f);
}

void AMGC_HUD::DrawBlackjackHUD(UFont* Font, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls)
{
	OutTitle = TEXT("BLACKJACK 21");

	const AMGC_BlackjackTable* Table = nullptr;
	for (TActorIterator<AMGC_BlackjackTable> It(GetWorld()); It; ++It)
	{
		Table = *It;
		break;
	}
	if (!Table)
	{
		OutControls = TEXT("Betting: [1] MinBet  [2] 2x  [3] 4x   |   Turn: [H] Hit  [S] Stand  [D] Double");
		return;
	}

	const TCHAR* PhaseStr = Table->RepPhase == EMGC_BJPhase::Betting ? TEXT("BETTING")
		: (Table->RepPhase == EMGC_BJPhase::PlayerTurns ? TEXT("PLAYER TURNS")
		: (Table->RepPhase == EMGC_BJPhase::Dealer ? TEXT("DEALER TURN") : TEXT("ROUND OVER")));

	const int32 DealerTotal = CalcBlackjackHandTotal(Table->RepDeck, Table->RepDealerVisibleIds);
	OutPhaseInfo = FString::Printf(TEXT("%s   |   DEALER SHOWING: %d%s   |   MIN BET: $%d"),
		PhaseStr, DealerTotal, Table->RepDealerRevealed ? TEXT("") : TEXT("+?"), Table->RepMinBet);

	OutControls = Table->RepPhase == EMGC_BJPhase::Betting
		? FString::Printf(TEXT("PLACE BET: [1] $%d   [2] $%d   [3] $%d   |   RMB Drag / Wheel: Camera"),
			Table->RepMinBet, Table->RepMinBet * 2, Table->RepMinBet * 4)
		: TEXT("YOUR TURN: [H] Hit   |   [S] Stand   |   [D] Double Down   |   RMB Drag / Wheel: Camera");

	if (LocalPS && Table->RepPlayers.IsValidIndex(LocalPS->SeatIndex))
	{
		const FMGC_BJPlayerView& View = Table->RepPlayers[LocalPS->SeatIndex];
		const int32 MyTotal = CalcBlackjackHandTotal(Table->RepDeck, View.CardIds);
		const bool bMyTurn = (Table->RepPhase == EMGC_BJPhase::Betting && View.Bet <= 0)
			|| (Table->RepPhase == EMGC_BJPhase::PlayerTurns && Table->RepActivePlayer == LocalPS->SeatIndex);

		const FString StateTag = View.bBust ? TEXT("BUST!")
			: (View.bBlackjack ? TEXT("BLACKJACK!") : (View.bDone ? TEXT("STOOD") : (bMyTurn ? TEXT("ACTION REQUIRED!") : TEXT("WAITING"))));

		const float BarW = FMath::Min(ClipX - 40.f, 700.f);
		DrawPanel((ClipX - BarW) * 0.5f, ClipY - 52.f, BarW, 36.f, FLinearColor(0.03f, 0.05f, 0.09f, 0.84f));
		DrawCenteredText(Font,
			FString::Printf(TEXT("BET: $%d   |   HAND TOTAL: %d   |   NET: %+d   |   %s"), View.Bet, MyTotal, View.Net, *StateTag),
			ClipX * 0.5f, ClipY - 43.f, bMyTurn ? FLinearColor(1.f, 0.88f, 0.35f, 1.f) : FLinearColor(0.90f, 0.94f, 0.98f, 1.f), 0.96f);
	}
}

void AMGC_HUD::DrawJokerPokerHUD(UFont* Font, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls)
{
	OutTitle = TEXT("JOKER POKER");

	const AMGC_JPTable* Table = nullptr;
	for (TActorIterator<AMGC_JPTable> It(GetWorld()); It; ++It)
	{
		Table = *It;
		break;
	}
	const AMGC_JPPlayerState* JPPS = Cast<AMGC_JPPlayerState>(LocalPS);
	if (!Table)
	{
		OutControls = TEXT("LMB Select <=5 Cards  |  [Space] Play  |  [P] Discard  |  Shop: [1]-[3] Buy, [N] Next Blind");
		return;
	}

	if (Table->RepPhase == EMGC_JPPhase::PlayingBlind)
	{
		OutPhaseInfo = FString::Printf(TEXT("BLIND #%d%s   |   TARGET SCORE: %lld"),
			Table->RepBlindIndex + 1, Table->bRepBossBlind ? TEXT(" [BOSS]") : TEXT(""), Table->RepBlindTarget);
		OutControls = TEXT("BLIND: LMB Select 1..5 Cards  |  [Space] Play Hand  |  [P] Discard Selected  |  RMB/Wheel: Camera");
	}
	else if (Table->RepPhase == EMGC_JPPhase::Shop)
	{
		OutPhaseInfo = FString::Printf(TEXT("SHOP (%ds)   |   NEXT BLIND: #%d"),
			FMath::Max(0, FMath::CeilToInt(Table->RepPhaseTimeRemaining)), Table->RepBlindIndex + 2);
		OutControls = TEXT("SHOP: Click Offer or Press [1][2][3] to Buy  |  Press [N] or [Enter] when Ready for Next Blind");
	}
	else
	{
		OutPhaseInfo = TEXT("RUN COMPLETE");
		OutControls = TEXT("Final scores tallied.");
	}

	if (Table->RepPhase == EMGC_JPPhase::PlayingBlind && Table->bRepBossBlind && Table->RepDisabledSuit != EMGC_CardSuit::None)
	{
		const float BossW = FMath::Min(ClipX - 40.f, 640.f);
		DrawPanel((ClipX - BossW) * 0.5f, 70.f, BossW, 32.f, FLinearColor(0.36f, 0.04f, 0.06f, 0.90f), FLinearColor(1.f, 0.35f, 0.35f, 0.8f));
		DrawCenteredText(Font,
			FString::Printf(TEXT("BOSS BLIND DEBUFF: %s CARDS SCORE 0 CHIPS & TRIGGER NO SUIT JOKERS!"), SuitToAsciiName(Table->RepDisabledSuit)),
			ClipX * 0.5f, 77.f, FLinearColor(1.f, 0.82f, 0.82f, 1.f), 0.95f);
	}

	if (LocalPS)
	{
		const FMGC_JPPlayerView* MyView = Table->RepPlayers.FindByPredicate(
			[LocalPS](const FMGC_JPPlayerView& V) { return V.SeatIndex == LocalPS->SeatIndex; });
		if (MyView)
		{
			const int32 SelCount = JPPS ? JPPS->SelectedIds.Num() : 0;
			const FString StateTag = MyView->bEliminated ? TEXT("ELIMINATED")
				: (MyView->bFinishedBlind ? TEXT("READY / CLEARED") : TEXT("ACTIVE"));

			const float BarW = FMath::Min(ClipX - 40.f, 820.f);
			DrawPanel((ClipX - BarW) * 0.5f, ClipY - 52.f, BarW, 36.f, FLinearColor(0.03f, 0.05f, 0.09f, 0.84f));
			DrawCenteredText(Font,
				FString::Printf(TEXT("BLIND: %lld / %lld   |   TOTAL: %lld   |   HANDS: %d   DISCARDS: %d   |   $%d   |   JOKERS: %d   |   SEL: %d/5   [%s]"),
					MyView->BlindScore, Table->RepBlindTarget, MyView->TotalScore, MyView->HandsLeft, MyView->DiscardsLeft,
					MyView->Money, MyView->JokerCount, SelCount, *StateTag),
				ClipX * 0.5f, ClipY - 43.f,
				MyView->bEliminated ? FLinearColor(1.f, 0.50f, 0.50f, 1.f) : FLinearColor(0.95f, 0.96f, 1.f, 1.f), 0.93f);
		}
	}
}
