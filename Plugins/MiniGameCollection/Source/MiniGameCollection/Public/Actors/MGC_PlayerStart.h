// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerStart.h"
#include "MGC_PlayerStart.generated.h"

/**
 * 小游戏出生点。SeatIndex >= 0 的出生点绑定对应席位（GameMode::ChoosePlayerStart 优先选择）。
 * SeatIndex = INDEX_NONE 且 bSpectatorStart = true 的是观战出生点。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_PlayerStart : public APlayerStart
{
	GENERATED_BODY()

public:
	/** 绑定的席位号；INDEX_NONE 表示无绑定 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC")
	int32 SeatIndex = INDEX_NONE;

	/** 观战出生点（不会被入座玩家选中） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC")
	bool bSpectatorStart = false;
};
