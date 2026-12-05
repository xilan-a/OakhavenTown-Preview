// Copyright Cooker Game. All Rights Reserved.

#include "Actors/CCB_ProvingGroundsManager.h"
#include "Actors/CCB_ExhibitionZoneActor.h"
#include "UI/CCB_LevelDebugHUD.h"
#include "Actors/CCB_CombatDummy.h"
#include "Components/CCB_CombatComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

ACCB_ProvingGroundsManager::ACCB_ProvingGroundsManager()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
}

void ACCB_ProvingGroundsManager::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();
	if (!World) return;

	for (TActorIterator<ACCB_ExhibitionZoneActor> It(World); It; ++It)
	{
		RegisterZone(*It);
	}
}

void ACCB_ProvingGroundsManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (ACCB_ExhibitionZoneActor* Zone : RegisteredZones)
	{
		if (!IsValid(Zone)) continue;
		Zone->OnPlayerEnterZone.RemoveDynamic(this, &ACCB_ProvingGroundsManager::HandleZonePlayerEnter);
		Zone->OnPlayerExitZone.RemoveDynamic(this, &ACCB_ProvingGroundsManager::HandleZonePlayerExit);
	}
	RegisteredZones.Reset();
	CurrentActiveZone = nullptr;

	Super::EndPlay(EndPlayReason);
}

void ACCB_ProvingGroundsManager::RegisterZone(ACCB_ExhibitionZoneActor* Zone)
{
	if (!IsValid(Zone)) return;
	RegisteredZones.AddUnique(Zone);
	Zone->OnPlayerEnterZone.AddUniqueDynamic(this, &ACCB_ProvingGroundsManager::HandleZonePlayerEnter);
	Zone->OnPlayerExitZone.AddUniqueDynamic(this, &ACCB_ProvingGroundsManager::HandleZonePlayerExit);
}

void ACCB_ProvingGroundsManager::UnregisterZone(ACCB_ExhibitionZoneActor* Zone)
{
	if (!Zone) return;
	Zone->OnPlayerEnterZone.RemoveDynamic(this, &ACCB_ProvingGroundsManager::HandleZonePlayerEnter);
	Zone->OnPlayerExitZone.RemoveDynamic(this, &ACCB_ProvingGroundsManager::HandleZonePlayerExit);
	RegisteredZones.Remove(Zone);
	if (CurrentActiveZone == Zone) CurrentActiveZone = nullptr;
}

void ACCB_ProvingGroundsManager::SetActiveZone(ACCB_ExhibitionZoneActor* Zone, APlayerController* PC)
{
	if (PC && !PC->IsLocalController() && GetNetMode() != NM_Standalone) return;

	CurrentActiveZone = Zone;

	APlayerController* TargetPC = PC ? PC : UGameplayStatics::GetPlayerController(GetWorld(), 0);
	if (!TargetPC || (!TargetPC->IsLocalController() && GetNetMode() != NM_Standalone)) return;

	if (ACCB_LevelDebugHUD* HUD = Cast<ACCB_LevelDebugHUD>(TargetPC->GetHUD()))
	{
		HUD->SetActiveZone(Zone);
	}
}

void ACCB_ProvingGroundsManager::HandleZonePlayerEnter(ACCB_ExhibitionZoneActor* Zone, APlayerController* PC)
{
	if (!PC || !PC->IsLocalController()) return;
	SetActiveZone(Zone, PC);
}

void ACCB_ProvingGroundsManager::HandleZonePlayerExit(ACCB_ExhibitionZoneActor* Zone, APlayerController* PC)
{
	if (!PC || !PC->IsLocalController()) return;
	if (CurrentActiveZone == Zone)
	{
		SetActiveZone(nullptr, PC);
	}
}

void ACCB_ProvingGroundsManager::ResetAllZoneDummies()
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority()) return;

	for (TActorIterator<ACCB_CombatDummy> It(World); It; ++It)
	{
		if (*It) (*It)->ResetCombatTestDummy();
	}
}
