// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "CGAS_ShowcaseGameMode.generated.h"

UCLASS()
class COREGASLEVEL_API ACGAS_ShowcaseGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ACGAS_ShowcaseGameMode();

protected:
	virtual void BeginPlay() override;
};
