// Copyright Epic Games, Inc. All Rights Reserved.

#include "Framework/EI_LevelGameMode.h"
#include "Framework/EI_LevelCharacter.h"
#include "Framework/EI_LevelPlayerController.h"
#include "Actors/EI_LevelArenaBuilder.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"

AEI_LevelGameMode::AEI_LevelGameMode()
{
	DefaultPawnClass = AEI_LevelCharacter::StaticClass();
	PlayerControllerClass = AEI_LevelPlayerController::StaticClass();

	static ConstructorHelpers::FClassFinder<APawn> PawnBPFinder(TEXT("/ExampleInteraction/Framework/BP_EI_LevelCharacter.BP_EI_LevelCharacter_C"));
	if (PawnBPFinder.Succeeded()) DefaultPawnClass = PawnBPFinder.Class;

	static ConstructorHelpers::FClassFinder<APlayerController> PCBPFinder(TEXT("/ExampleInteraction/Framework/BP_EI_LevelPlayerController.BP_EI_LevelPlayerController_C"));
	if (PCBPFinder.Succeeded()) PlayerControllerClass = PCBPFinder.Class;
}

void AEI_LevelGameMode::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();
	if (!World) return;

	AActor* ExistingBuilder = UGameplayStatics::GetActorOfClass(World, AEI_LevelArenaBuilder::StaticClass());
	if (!ExistingBuilder)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ArenaBuilder = World->SpawnActor<AEI_LevelArenaBuilder>(AEI_LevelArenaBuilder::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
	}
	else
	{
		ArenaBuilder = Cast<AEI_LevelArenaBuilder>(ExistingBuilder);
	}
}
