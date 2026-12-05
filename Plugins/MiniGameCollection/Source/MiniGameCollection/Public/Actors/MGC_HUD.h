// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "MGC_HUD.generated.h"

class AMGC_RoomState;
class AMGC_GameStateBase;
class AMGC_PlayerStateBase;
class AMGC_PlayerControllerBase;
class UFont;

/**
 * 小游戏合集统一纯 C++ Canvas HUD。
 * 零外部 Widget 蓝图硬依赖：自动识别当前房间阶段与 8 款子游戏状态，
 * 绘制阶段/比分/倒计时、键位操作指引、单人等待提示、准星、私有身份及终局结算榜。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_HUD : public AHUD
{
	GENERATED_BODY()

public:
	AMGC_HUD();

	virtual void DrawHUD() override;

private:
	void DrawPanel(float X, float Y, float W, float H, const FLinearColor& BgColor, const FLinearColor& BorderColor = FLinearColor(1.f, 1.f, 1.f, 0.16f));
	void DrawCenteredText(UFont* Font, const FString& Text, float CenterX, float Y, const FLinearColor& Color, float Scale = 1.f);
	void DrawLeftText(UFont* Font, const FString& Text, float X, float Y, const FLinearColor& Color, float Scale = 1.f);
	void DrawCrosshair(float CenterX, float CenterY, float Gap, float ArmLen, const FLinearColor& Color);

	void DrawHunterBlindfoldOverlay(UFont* Font, float ClipX, float ClipY);
	void DrawLobbyWaitingOverlay(UFont* Font, const AMGC_RoomState* Room, float ClipX, float ClipY);
	void DrawSettlementOverlay(UFont* Font, const AMGC_RoomState* Room, float ClipX, float ClipY);
	void DrawRejectToast(UFont* Font, const AMGC_PlayerControllerBase* PC, float ClipX, float ClipY);

	void DrawFloorHUD(UFont* Font, const AMGC_RoomState* Room, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls);
	void DrawShooterHUD(UFont* Font, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls);
	void DrawPropHuntHUD(UFont* Font, const AMGC_RoomState* Room, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls);
	void DrawSocialDeductionHUD(UFont* Font, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls);
	void DrawChessHUD(UFont* Font, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls);
	void DrawDDZHUD(UFont* Font, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls);
	void DrawBlackjackHUD(UFont* Font, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls);
	void DrawJokerPokerHUD(UFont* Font, const AMGC_PlayerStateBase* LocalPS, float ClipX, float ClipY, FString& OutTitle, FString& OutPhaseInfo, FString& OutControls);
};
