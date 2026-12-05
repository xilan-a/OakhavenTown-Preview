// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/HBF_AdvanceDayConsole.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/HB_BuildRequestComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "HomelandBuilderLog.h"

AHBF_AdvanceDayConsole::AHBF_AdvanceDayConsole()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	MeshComponent->SetupAttachment(SceneRoot);
	MeshComponent->SetCollisionProfileName(TEXT("BlockAll"));
	MeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
}

void AHBF_AdvanceDayConsole::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (MeshComponent && !MeshComponent->GetStaticMesh())
	{
		if (UStaticMesh* BarrelMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/HomelandBuilder/Art/Meshes/SM_HB_Barrel.SM_HB_Barrel")))
		{
			MeshComponent->SetStaticMesh(BarrelMesh);
		}
	}
}

bool AHBF_AdvanceDayConsole::CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const
{
	if (!PC) return false;
	OutPromptText = NSLOCTEXT("HomelandBuilder", "PromptAdvanceDay", "推进一天 (Advance Day)");
	return true;
}

void AHBF_AdvanceDayConsole::ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag)
{
	if (!PC) return;
	if (UHB_BuildRequestComponent* ReqComp = UHB_BuildRequestComponent::GetOrCreate(PC))
	{
		ReqComp->SubmitAdvanceDay(DaysToAdvancePerInteract);
		UE_LOG(LogHomelandBuilder, Log, TEXT("[HomelandBuilder] AdvanceDay(%d) requested via AdvanceDayConsole"), DaysToAdvancePerInteract);
	}
}
