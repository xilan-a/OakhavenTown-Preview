// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/HB_BuildStationActor.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HomelandBuilderLog.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Subsystems/HB_BuildModeSubsystem.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Actors/HB_ParcelRuntimeActor.h"

namespace
{
	FBox ResolveStationParcelBounds(const AParcelRuntimeActor* Parcel)
	{
		if (!IsValid(Parcel)) return FBox(EForceInit::ForceInit);

		const FBox WorldBounds = Parcel->GetParcelWorldBounds();
		if (WorldBounds.IsValid && !WorldBounds.GetExtent().IsNearlyZero()) return WorldBounds;

		const FParcelDefinition Def = Parcel->GetParcelDefinition();
		if (Def.Boundary.Points.Num() > 0)
		{
			FBox PolyBounds(EForceInit::ForceInit);
			const FTransform ParcelTransform = Parcel->GetActorTransform();
			for (const FParcelBoundaryPoint& Point : Def.Boundary.Points)
			{
				PolyBounds += ParcelTransform.TransformPosition(FVector(Point.Position.X, Point.Position.Y, Point.Height));
			}
			if (PolyBounds.IsValid) return PolyBounds;
		}

		return FBox(EForceInit::ForceInit);
	}

	double ComputeStationDistanceSqToParcel(const AParcelRuntimeActor* Parcel, const FVector& StationLocation)
	{
		if (!IsValid(Parcel)) return TNumericLimits<double>::Max();

		const FBox ParcelBounds = ResolveStationParcelBounds(Parcel);
		if (ParcelBounds.IsValid)
		{
			const FVector ClosestPoint = ParcelBounds.GetClosestPointTo(StationLocation);
			return FVector::DistSquared(StationLocation, ClosestPoint);
		}

		return FVector::DistSquared(StationLocation, Parcel->GetActorLocation());
	}
}

AHB_BuildStationActor::AHB_BuildStationActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	StaticMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StaticMesh"));
	StaticMesh->SetupAttachment(SceneRoot);
	StaticMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	StaticMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
}

void AHB_BuildStationActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (!StaticMesh || StaticMesh->GetStaticMesh()) return;

	if (UStaticMesh* StationMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/HomelandBuilder/Art/Meshes/SM_HB_TableMin.SM_HB_TableMin")))
	{
		StaticMesh->SetStaticMesh(StationMesh);
	}
	else if (UStaticMesh* FallbackMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
	{
		StaticMesh->SetStaticMesh(FallbackMesh);
	}
}

bool AHB_BuildStationActor::CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const
{
	(void)HeldItemTag;
	if (!IsValid(PC)) return false;
	if (!UHB_DeveloperSettings::GetActiveConfig(this).SessionAndPresentation.bEnableTopDownBuildSession) return false;
	OutPromptText = NSLOCTEXT("HomelandBuilder", "PromptEnterBuildStation", "建造");
	return true;
}

AParcelRuntimeActor* AHB_BuildStationActor::ResolveTargetParcel() const
{
	AParcelRuntimeActor* ResolvedParcel = TargetParcel.Get();
	if (!ResolvedParcel && !TargetParcel.IsNull())
	{
		ResolvedParcel = TargetParcel.LoadSynchronous();
	}
	if (IsValid(ResolvedParcel)) return ResolvedParcel;

	UWorld* World = GetWorld();
	if (!World) return nullptr;

	// 若未显式指定 TargetParcel，按地皮世界包围盒最近距离寻找 30 米范围内的最近地皮 (P1-20)
	const FVector StationLoc = GetActorLocation();
	constexpr double MaxSearchDistanceSq = 3000.0 * 3000.0;
	double ClosestDistSq = MaxSearchDistanceSq;

	auto EvaluateCandidate = [&StationLoc, &ClosestDistSq, &ResolvedParcel](AParcelRuntimeActor* Candidate)
	{
		if (!IsValid(Candidate)) return;
		const double DistSq = ComputeStationDistanceSqToParcel(Candidate, StationLoc);
		if (DistSq <= ClosestDistSq)
		{
			ClosestDistSq = DistSq;
			ResolvedParcel = Candidate;
		}
	};

	if (UHB_ParcelRegistry* Registry = UHB_ParcelRegistry::Get(World))
	{
		for (AParcelRuntimeActor* Parcel : Registry->GetAllParcels())
		{
			EvaluateCandidate(Parcel);
		}
	}

	if (!ResolvedParcel)
	{
		for (TActorIterator<AParcelRuntimeActor> It(World); It; ++It)
		{
			EvaluateCandidate(*It);
		}
	}

	return ResolvedParcel;
}

void AHB_BuildStationActor::ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag)
{
	(void)HeldItemTag;
	if (!IsValid(PC)) return;
	if (!UHB_DeveloperSettings::GetActiveConfig(this).SessionAndPresentation.bEnableTopDownBuildSession) return;

	AParcelRuntimeActor* ResolvedParcel = ResolveTargetParcel();

	if (ULocalPlayer* LP = PC->GetLocalPlayer())
	{
		if (UHB_BuildModeSubsystem* BMS = LP->GetSubsystem<UHB_BuildModeSubsystem>())
		{
			BMS->StartBuildSession(ResolvedParcel);
		}
		return;
	}

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("AHB_BuildStationActor::ExecuteInteraction skipped on non-local PlayerController '%s' (top-down build session must be opened on owning client)."),
		*GetNameSafe(PC));
}
