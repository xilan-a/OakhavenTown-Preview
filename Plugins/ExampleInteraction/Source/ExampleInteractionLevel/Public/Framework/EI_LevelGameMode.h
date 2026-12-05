// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "EI_LevelGameMode.generated.h"

class AEI_LevelArenaBuilder;

UCLASS(BlueprintType, Blueprintable)
class EXAMPLEINTERACTIONLEVEL_API AEI_LevelGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AEI_LevelGameMode();

	virtual void BeginPlay() override;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Level")
	TObjectPtr<AEI_LevelArenaBuilder> ArenaBuilder;
};

using AEI_DemoGameMode = AEI_LevelGameMode;
