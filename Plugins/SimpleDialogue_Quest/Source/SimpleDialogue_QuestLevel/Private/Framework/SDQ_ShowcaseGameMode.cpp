// Copyright @Xilan

#include "Framework/SDQ_ShowcaseGameMode.h"
#include "Framework/SDQ_ShowcaseCharacter.h"
#include "Framework/SDQ_ShowcasePlayerController.h"
#include "UI/SDQ_ShowcaseHUD.h"
#include "Actors/SDQ_PlayerState.h"
#include "Actors/SDQ_GameState.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Components/LightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Kismet/GameplayStatics.h"

ASDQ_ShowcaseGameMode::ASDQ_ShowcaseGameMode()
{
	DefaultPawnClass = ASDQ_ShowcaseCharacter::StaticClass();
	PlayerControllerClass = ASDQ_ShowcasePlayerController::StaticClass();
	HUDClass = ASDQ_ShowcaseHUD::StaticClass();
	PlayerStateClass = ASDQ_PlayerState::StaticClass();
	GameStateClass = ASDQ_GameState::StaticClass();

	// 在 CDO UPROPERTY 显式声明资源软引用，确保 Packaged Build Cook 阶段自动追踪打包
	ChineseFontAsset = TSoftObjectPtr<UFont>(FSoftObjectPath(TEXT("/SimpleDialogue_Quest/UI/Font/NotoSansSC-Black_Font.NotoSansSC-Black_Font")));
	FallbackFontAsset = TSoftObjectPtr<UFont>(FSoftObjectPath(TEXT("/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField")));
	MasterMaterialAsset = TSoftObjectPtr<UMaterial>(FSoftObjectPath(TEXT("/SimpleDialogue_Quest/SimpleDialogue_QuestLevel/Materials/M_SDQ_Master.M_SDQ_Master")));
	Widget3DTranslucentMaterialAsset = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent")));
	DefaultTextTranslucentMaterialAsset = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Engine/EngineMaterials/DefaultTextMaterialTranslucent.DefaultTextMaterialTranslucent")));
	BasicCubeMeshAsset = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
}

void ASDQ_ShowcaseGameMode::BeginPlay()
{
	Super::BeginPlay();
	EnsurePostProcessAndLighting();
}

void ASDQ_ShowcaseGameMode::EnsurePostProcessAndLighting()
{
	EnsureShowcaseLightingAndPostProcess(GetWorld(), nullptr);
}

void ASDQ_ShowcaseGameMode::EnsureShowcaseLightingAndPostProcess(UWorld* World, TArray<TObjectPtr<AActor>>* OutSpawnedActors)
{
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	// 1. 后期处理体积
	TArray<AActor*> FoundVolumes;
	UGameplayStatics::GetAllActorsOfClass(World, APostProcessVolume::StaticClass(), FoundVolumes);
	if (FoundVolumes.IsEmpty())
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APostProcessVolume* PPVolume = World->SpawnActor<APostProcessVolume>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		if (PPVolume)
		{
			PPVolume->bUnbound = true;
			PPVolume->Settings.bOverride_AutoExposureMethod = true;
			PPVolume->Settings.AutoExposureMethod = EAutoExposureMethod::AEM_Histogram;
			PPVolume->Settings.bOverride_AutoExposureBias = false;
			PPVolume->Settings.bOverride_BloomIntensity = true;
			PPVolume->Settings.BloomIntensity = 0.35f;
			PPVolume->Settings.bOverride_VignetteIntensity = true;
			PPVolume->Settings.VignetteIntensity = 0.25f;
			if (OutSpawnedActors) OutSpawnedActors->AddUnique(PPVolume);
		}
	}
	else
	{
		for (AActor* Actor : FoundVolumes)
		{
			if (APostProcessVolume* PPV = Cast<APostProcessVolume>(Actor))
			{
				PPV->bUnbound = true;
				PPV->Settings.bOverride_AutoExposureMethod = true;
				PPV->Settings.AutoExposureMethod = EAutoExposureMethod::AEM_Histogram;
				PPV->Settings.bOverride_AutoExposureBias = false;
			}
		}
	}

	// 2. 定向平行光（太阳光，全配置使用 ALight::GetLightComponent 避免非编辑器构建 C2039）
	TArray<AActor*> FoundLights;
	UGameplayStatics::GetAllActorsOfClass(World, ADirectionalLight::StaticClass(), FoundLights);
	if (FoundLights.IsEmpty())
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ADirectionalLight* SunLight = World->SpawnActor<ADirectionalLight>(FVector(0.f, 0.f, 1000.f), FRotator(-45.f, 135.f, 0.f), SpawnParams);
		if (SunLight)
		{
			if (ULightComponent* LightComp = SunLight->GetLightComponent())
			{
				LightComp->SetIntensity(6.0f);
				LightComp->SetLightColor(FLinearColor(1.0f, 0.95f, 0.88f));
			}
			if (OutSpawnedActors) OutSpawnedActors->AddUnique(SunLight);
		}
	}

	// 3. 天光
	TArray<AActor*> FoundSkyLights;
	UGameplayStatics::GetAllActorsOfClass(World, ASkyLight::StaticClass(), FoundSkyLights);
	if (FoundSkyLights.IsEmpty())
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASkyLight* Sky = World->SpawnActor<ASkyLight>(FVector(0.f, 0.f, 1200.f), FRotator::ZeroRotator, SpawnParams);
		if (Sky)
		{
			if (USkyLightComponent* SkyComp = Sky->GetLightComponent())
			{
				SkyComp->SetIntensity(1.5f);
			}
			if (OutSpawnedActors) OutSpawnedActors->AddUnique(Sky);
		}
	}
}
