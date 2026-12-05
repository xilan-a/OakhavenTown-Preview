// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "CCB_ProvingGroundsGameMode.generated.h"

/**
 * 演示与 QA 验证关卡专用 GameMode
 */
UCLASS()
class CORECOMBATLEVEL_API ACCB_ProvingGroundsGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ACCB_ProvingGroundsGameMode();

	virtual AActor* FindPlayerStart_Implementation(AController* Player, const FString& IncomingName = TEXT("")) override;
	virtual void StartPlay() override;

private:
	void EnsureProvingGroundsBuilt();
};
