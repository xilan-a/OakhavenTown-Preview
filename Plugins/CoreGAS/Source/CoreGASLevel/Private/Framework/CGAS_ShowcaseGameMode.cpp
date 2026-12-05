// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#include "Framework/CGAS_ShowcaseGameMode.h"
#include "Framework/CGAS_ShowcaseCharacter.h"
#include "Framework/CGAS_ShowcasePlayerController.h"
#include "Actors/CGAS_PlayerState.h"
#include "Actors/CGAS_ShowcaseLevelArchitect.h"
#include "Kismet/GameplayStatics.h"

ACGAS_ShowcaseGameMode::ACGAS_ShowcaseGameMode()
{
	DefaultPawnClass = ACGAS_ShowcaseCharacter::StaticClass();
	PlayerControllerClass = ACGAS_ShowcasePlayerController::StaticClass();
	PlayerStateClass = ACGAS_PlayerState::StaticClass();
}

void ACGAS_ShowcaseGameMode::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();
	if (!World) return;

	TArray<AActor*> ExistingArchitects;
	UGameplayStatics::GetAllActorsOfClass(World, ACGAS_ShowcaseLevelArchitect::StaticClass(), ExistingArchitects);
	if (ExistingArchitects.Num() == 0)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		// SpawnActor 已自动同步触发 ACGAS_ShowcaseLevelArchitect::BeginPlay() 完成建图与绑定，严禁重复调用 RebuildShowcaseLevelInEditor()
		World->SpawnActor<ACGAS_ShowcaseLevelArchitect>(
			ACGAS_ShowcaseLevelArchitect::StaticClass(),
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			SpawnParams);
	}
}
