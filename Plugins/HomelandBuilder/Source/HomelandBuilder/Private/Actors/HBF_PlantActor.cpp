// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/HBF_PlantActor.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Types/HBF_FarmingTypes.h"
#include "Components/HB_BuildRequestComponent.h"
#include "HomelandBuilderLog.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

AHBF_PlantActor::AHBF_PlantActor()
{
	PrimaryActorTick.bCanEverTick = false;

	if (RootMeshComponent)
	{
		RootMeshComponent->SetRelativeScale3D(FVector(0.5f, 0.5f, 0.8f));
		RootMeshComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 40.0f));

		static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> ConeMeshFinder(TEXT("/Engine/BasicShapes/Cone.Cone"), LOAD_Quiet | LOAD_NoWarn);
		if (ConeMeshFinder.Succeeded())
		{
			RootMeshComponent->SetStaticMesh(ConeMeshFinder.Get());
		}

		static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> GrassMatFinder(TEXT("/HomelandBuilder/Art/Materials/MI_HB_Grass.MI_HB_Grass"), LOAD_Quiet | LOAD_NoWarn);
		if (GrassMatFinder.Succeeded())
		{
			RootMeshComponent->SetMaterial(0, GrassMatFinder.Get());
		}

		RootMeshComponent->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		RootMeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		RootMeshComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		RootMeshComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	}

	USceneComponent* InteractComp = CreateDefaultSubobject<USceneComponent>(TEXT("PlantInteractableComponent"));
	if (SceneRoot) InteractComp->SetupAttachment(SceneRoot);
	PlantInteractableComponent = InteractComp;
}

void AHBF_PlantActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (RootMeshComponent && !RootMeshComponent->GetStaticMesh())
	{
		if (UStaticMesh* ConeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone")))
		{
			RootMeshComponent->SetStaticMesh(ConeMesh);
		}
	}
	if (RootMeshComponent)
	{
		UMaterialInterface* CurrentMat = RootMeshComponent->GetMaterial(0);
		if (!CurrentMat || CurrentMat->GetName().Contains(TEXT("WorldGridMaterial")))
		{
			if (UMaterialInterface* PlantMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/MI_HB_Grass.MI_HB_Grass")))
			{
				RootMeshComponent->SetMaterial(0, PlantMat);
			}
		}
	}
	ApplyPlantVisuals(GetCachedVariantBits());
}

void AHBF_PlantActor::BeginPlay()
{
	Super::BeginPlay();
	ApplyPlantVisuals(GetCachedVariantBits());
}

void AHBF_PlantActor::OnPlacedFromLayout_Implementation(const FGuid& InObjectId, int32 InVariantBits, const TArray<uint8>& InRuntimeState)
{
	Super::OnPlacedFromLayout_Implementation(InObjectId, InVariantBits, InRuntimeState);
	if (UWorld* World = GetWorld())
	{
		if (World->GetNetMode() == NM_Client)
		{
			if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				FarmSub->SyncClientSeasonFromVariantBits(InVariantBits);
			}
		}
	}
	ApplyPlantVisuals(InVariantBits);
}

bool AHBF_PlantActor::CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const
{
	if (!PC) return false;
	UWorld* World = GetWorld();
	if (!World) return false;

	UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();
	const FPlacedObjectId ObjectId(GetPlacedObjectId());
	FHBF_PlantInstanceData PlantData;

	if (FarmSub && ObjectId.IsValid() && FarmSub->GetPlantData(ObjectId, PlantData))
	{
		if (PlantData.bIsDead)
		{
			OutPromptText = NSLOCTEXT("HomelandBuilder", "PromptClearDeadPlant", "拔除枯死作物");
			return true;
		}

		if (FarmSub->IsPlantReadyToHarvest(ObjectId))
		{
			OutPromptText = NSLOCTEXT("HomelandBuilder", "PromptHarvestPlant", "收获作物");
			return true;
		}

		if (PlantData.OwningProviderId.IsValid())
		{
			FPlacedObjectId UnusedTargetPlantId;
			UHBF_PlantAssetDefinition* UnusedPlantDef = nullptr;
			FHB_SnapSocketHandle UnusedSocketHandle;
			FTransform UnusedPlantingTransform;
			FGameplayTag UnusedFertilizerTag;
			int32 UnusedFertilizerDuration = 0;
			FText UnusedSoilDisplayText;

			const EHBF_SoilInteractionAction SoilAction = UHBF_FarmingSubsystem::DetermineSoilInteraction(
				World,
				PlantData.OwningProviderId,
				HeldItemTag,
				PC,
				UnusedTargetPlantId,
				UnusedPlantDef,
				UnusedSocketHandle,
				UnusedPlantingTransform,
				UnusedFertilizerTag,
				UnusedFertilizerDuration,
				UnusedSoilDisplayText);

			// 手持工具/种子且底层土壤存在可执行的 Plant/Fertilize/Water 动作时，让位于底层 Soil，
			// 使多射线追踪可直接穿透到下方 AHBF_SoilActor。
			if (SoilAction == EHBF_SoilInteractionAction::Plant
				|| SoilAction == EHBF_SoilInteractionAction::Fertilize
				|| SoilAction == EHBF_SoilInteractionAction::Water)
			{
				return false;
			}
		}

		OutPromptText = NSLOCTEXT("HomelandBuilder", "PromptGrowingPlant", "观察作物生长状态 (Growing)");
		return true;
	}

	return false;
}

void AHBF_PlantActor::ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag)
{
	if (!PC) return;
	UWorld* World = GetWorld();
	if (!World) return;

	const FPlacedObjectId ObjectId(GetPlacedObjectId());
	if (!ObjectId.IsValid()) return;

	if (UHB_BuildRequestComponent* RequestComp = UHB_BuildRequestComponent::GetOrCreate(PC))
	{
		RequestComp->SubmitPlantInteraction(ObjectId);
		return;
	}

	if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
	{
		if (FarmSub->IsPlantDead(ObjectId))
		{
			FarmSub->TryClearDeadPlant(ObjectId, PC);
			return;
		}
		if (FarmSub->IsPlantReadyToHarvest(ObjectId))
		{
			FarmSub->TryHarvestPlant(ObjectId, PC, PC->GetPawn());
			return;
		}

		FText InspectTitle;
		FText InspectBody;
		if (UHBF_FarmingSubsystem::BuildPlantInspectFeedback(World, ObjectId, InspectTitle, InspectBody))
		{
			UE_LOG(LogHomelandBuilder, Log, TEXT("[HBF] PlantInspect: %s | %s"), *InspectTitle.ToString(), *InspectBody.ToString());
		}
	}
}

void AHBF_PlantActor::OnVariantChanged_Implementation(int32 InNewVariantBits)
{
	Super::OnVariantChanged_Implementation(InNewVariantBits);
	if (UWorld* World = GetWorld())
	{
		if (World->GetNetMode() == NM_Client)
		{
			if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				FarmSub->SyncClientSeasonFromVariantBits(InNewVariantBits);
			}
		}
	}
	ApplyPlantVisuals(InNewVariantBits);
}

void AHBF_PlantActor::ApplyPlantVisuals(int32 InVariantBits)
{
	if (!RootMeshComponent) return;

	const int32 Stage = HBF_CropVariantFlags::GetStage(InVariantBits);
	const bool bReady = HBF_CropVariantFlags::IsReady(InVariantBits);
	const bool bDead = HBF_CropVariantFlags::IsDead(InVariantBits);

	FVector TargetScale(0.5f, 0.5f, 0.8f);
	FLinearColor TintColor(0.32f, 0.70f, 0.22f, 1.0f);

	if (bDead)
	{
		TargetScale = FVector(0.32f, 0.32f, 0.22f);
		TintColor = FLinearColor(0.32f, 0.20f, 0.12f, 1.0f);
	}
	else if (bReady)
	{
		TargetScale = FVector(0.68f, 0.68f, 1.18f);
		TintColor = FLinearColor(0.95f, 0.72f, 0.14f, 1.0f);
	}
	else
	{
		const int32 ClampedStage = FMath::Clamp(Stage, 0, 4);
		const float XYScale = 0.36f + 0.10f * ClampedStage;
		const float ZScale = 0.52f + 0.18f * ClampedStage;
		TargetScale = FVector(XYScale, XYScale, ZScale);

		if (ClampedStage <= 0)
		{
			TintColor = FLinearColor(0.45f, 0.80f, 0.28f, 1.0f);
		}
		else if (ClampedStage == 1)
		{
			TintColor = FLinearColor(0.22f, 0.64f, 0.18f, 1.0f);
		}
		else
		{
			TintColor = FLinearColor(0.12f, 0.48f, 0.16f, 1.0f);
		}
	}

	const UStaticMesh* Mesh = RootMeshComponent->GetStaticMesh();
	if (!Mesh || Mesh->GetPathName().Contains(TEXT("/Engine/BasicShapes/")))
	{
		RootMeshComponent->SetRelativeScale3D(TargetScale);
		RootMeshComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 50.0f * TargetScale.Z));
	}

	UMaterialInterface* CurrentMat = RootMeshComponent->GetMaterial(0);
	const bool bReplaceWithTintMID = !CurrentMat
		|| CurrentMat == PlantVisualMID
		|| CurrentMat->GetName().Contains(TEXT("WorldGridMaterial"))
		|| CurrentMat->GetPathName().Contains(TEXT("MI_HB_Grass"))
		|| CurrentMat->GetPathName().Contains(TEXT("BasicShapeMaterial"));

	if (bReplaceWithTintMID)
	{
		if (!IsValid(PlantVisualMID))
		{
			if (UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
			{
				PlantVisualMID = UMaterialInstanceDynamic::Create(BaseMat, this);
			}
		}
		if (IsValid(PlantVisualMID))
		{
			PlantVisualMID->SetVectorParameterValue(TEXT("Color"), TintColor);
			if (RootMeshComponent->GetMaterial(0) != PlantVisualMID)
			{
				RootMeshComponent->SetMaterial(0, PlantVisualMID);
			}
		}
	}
}

