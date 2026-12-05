// Copyright Cooker Project. All Rights Reserved.

#include "Actors/AOC_CodexPreviewStage.h"

#include "Animation/AnimSequenceBase.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CoreGlobals.h"
#include "Data/OC_CodexEntryData.h"
#include "Engine/AssetManager.h"
#include "Engine/EngineTypes.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/StreamableRenderAsset.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Misc/App.h"
#include "OmniCodex.h"
#include "Settings/OC_DeveloperSettings.h"
#include "ShowFlags.h"
#include "Types/OC_CodexFragments.h"

AOC_CodexPreviewStage::AOC_CodexPreviewStage()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	SetReplicateMovement(false);
	bNetLoadOnClient = false;

	StageRoot = CreateDefaultSubobject<USceneComponent>(TEXT("StageRoot"));
	RootComponent = StageRoot;

	CameraPivot = CreateDefaultSubobject<USceneComponent>(TEXT("CameraPivot"));
	CameraPivot->SetupAttachment(StageRoot);
	CameraPivot->SetRelativeRotation(FRotator(-15.0f, 0.0f, 0.0f));

	CaptureComponent = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("CaptureComponent"));
	CaptureComponent->SetupAttachment(CameraPivot);
	CaptureComponent->SetRelativeLocation(FVector(-DefaultArmLength, 0.0f, 0.0f));
	ConfigureCaptureIsolation();

	PreviewStaticMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PreviewStaticMesh"));
	PreviewStaticMesh->SetupAttachment(StageRoot);
	PreviewStaticMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PreviewStaticMesh->SetVisibility(false);
	PreviewStaticMesh->SetCastShadow(true);
	PreviewStaticMesh->SetLightingChannels(false, false, true);
	PreviewStaticMesh->SetVisibleInSceneCaptureOnly(true);
	PreviewStaticMesh->SetAffectDynamicIndirectLighting(false);
	PreviewStaticMesh->SetAffectDistanceFieldLighting(false);

	PreviewSkeletalMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("PreviewSkeletalMesh"));
	PreviewSkeletalMesh->SetupAttachment(StageRoot);
	PreviewSkeletalMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PreviewSkeletalMesh->SetVisibility(false);
	PreviewSkeletalMesh->SetCastShadow(true);
	PreviewSkeletalMesh->SetLightingChannels(false, false, true);
	PreviewSkeletalMesh->SetVisibleInSceneCaptureOnly(true);
	PreviewSkeletalMesh->SetAffectDynamicIndirectLighting(false);
	PreviewSkeletalMesh->SetAffectDistanceFieldLighting(false);
	PreviewSkeletalMesh->PrimaryComponentTick.bStartWithTickEnabled = false;
	PreviewSkeletalMesh->SetComponentTickEnabled(false);

	KeyLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("KeyLight"));
	KeyLight->SetupAttachment(StageRoot);
	KeyLight->SetRelativeRotation(FRotator(-35.0f, 45.0f, 0.0f));
	KeyLight->SetIntensity(BaseKeyLightIntensity);
	ConfigureLightIsolation(KeyLight);

	FillLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("FillLight"));
	FillLight->SetupAttachment(StageRoot);
	FillLight->SetRelativeRotation(FRotator(-20.0f, -45.0f, 0.0f));
	FillLight->SetIntensity(BaseFillLightIntensity);
	ConfigureLightIsolation(FillLight);

	RimLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("RimLight"));
	RimLight->SetupAttachment(StageRoot);
	RimLight->SetRelativeRotation(FRotator(15.0f, 180.0f, 0.0f));
	RimLight->SetIntensity(BaseRimLightIntensity);
	ConfigureLightIsolation(RimLight);

	CurrentArmLength = DefaultArmLength;
}

AOC_CodexPreviewStage::~AOC_CodexPreviewStage() = default;

void AOC_CodexPreviewStage::BeginPlay()
{
	Super::BeginPlay();

	CaptureBaseLightIntensities();
	ConfigureCaptureIsolation();
	ConfigureLightIsolation(KeyLight);
	ConfigureLightIsolation(FillLight);
	ConfigureLightIsolation(RimLight);

	if (!CanRenderPreview())
	{
		ClearPreview();
		return;
	}

	if (!GetActiveMeshComponent()) SetCurrentArmLength(DefaultArmLength);
	ApplyStageSettings();
}

void AOC_CodexPreviewStage::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearPreview();
	Super::EndPlay(EndPlayReason);
}

bool AOC_CodexPreviewStage::CanRenderPreview() const
{
	if (GetNetMode() == NM_DedicatedServer) return false;
	if (!FApp::CanEverRender() && !GIsAutomationTesting) return false;
	return true;
}

void AOC_CodexPreviewStage::CaptureBaseLightIntensities()
{
	if (bBaseLightIntensitiesCaptured) return;

	if (KeyLight) BaseKeyLightIntensity = KeyLight->Intensity;
	if (FillLight) BaseFillLightIntensity = FillLight->Intensity;
	if (RimLight) BaseRimLightIntensity = RimLight->Intensity;
	bBaseLightIntensitiesCaptured = true;
}

void AOC_CodexPreviewStage::ConfigureCaptureIsolation()
{
	if (!CaptureComponent) return;

	CaptureComponent->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	CaptureComponent->bCaptureEveryFrame = false;
	CaptureComponent->bCaptureOnMovement = false;
	CaptureComponent->bAlwaysPersistRenderingState = false;
	CaptureComponent->bExcludeFromSceneTextureExtents = true;
	CaptureComponent->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;

	// 仅接收展台专用 ViewLightingChannel 1，与主关卡相机(ViewChannel 0)完全隔离
	CaptureComponent->ViewLightingChannels.bViewChannel0 = false;
	CaptureComponent->ViewLightingChannels.bViewChannel1 = true;
	CaptureComponent->ViewLightingChannels.bViewChannel2 = false;

	// 关闭主世界大气、天空光、云雾、全局光照与反射，避免主关卡环境污染展台画面
	CaptureComponent->ShowFlags.SetAtmosphere(false);
	CaptureComponent->ShowFlags.SetSkyLighting(false);
	CaptureComponent->ShowFlags.SetCloud(false);
	CaptureComponent->ShowFlags.SetFog(false);
	CaptureComponent->ShowFlags.SetVolumetricFog(false);
	CaptureComponent->ShowFlags.SetGlobalIllumination(false);
	CaptureComponent->ShowFlags.SetLumenGlobalIllumination(false);
	CaptureComponent->ShowFlags.SetLumenReflections(false);
	CaptureComponent->ShowFlags.SetReflectionEnvironment(false);
	CaptureComponent->ShowFlags.SetScreenSpaceReflections(false);
	CaptureComponent->ShowFlags.SetAmbientOcclusion(false);
	CaptureComponent->ShowFlags.SetDistanceFieldAO(false);
	CaptureComponent->ShowFlags.SetLightShafts(false);
	CaptureComponent->ShowFlags.SetVolumetricLightmap(false);
	CaptureComponent->ShowFlags.SetIndirectLightingCache(false);
	CaptureComponent->ShowFlags.SetMotionBlur(false);
	CaptureComponent->ShowFlags.SetTemporalAA(false);
	CaptureComponent->ShowFlags.SetMegaLights(false);
}

void AOC_CodexPreviewStage::ConfigureLightIsolation(UDirectionalLightComponent* Light) const
{
	if (!Light) return;

	Light->SetAtmosphereSunLight(false);
	Light->SetCastShadows(false);
	Light->SetDynamicShadowCascades(1);
	Light->SetDynamicShadowDistanceMovableLight(5000.0f);
	Light->SetUseRayTracedDistanceFieldShadows(false);
	Light->SetCastRaytracedShadows(ECastRayTracedShadow::Disabled);
	Light->SetCastVolumetricShadow(false);
	Light->SetAffectGlobalIllumination(false);
	Light->SetAffectReflection(false);
	Light->bCastShadowsOnClouds = false;
	Light->bCastShadowsOnAtmosphere = false;
	Light->bCastCloudShadows = false;

	// 双重隔离：仅照射 LightingChannel 2（展台预览模型），且仅对 ViewLightingChannel 1（展台捕获）可见
	Light->SetLightingChannels(false, false, true);
	Light->ViewLightingChannels.bViewChannel0 = false;
	Light->ViewLightingChannels.bViewChannel1 = true;
	Light->ViewLightingChannels.bViewChannel2 = false;
	Light->SetVisibility(false);
}

void AOC_CodexPreviewStage::SetStageLightsVisible(const bool bVisible)
{
	if (KeyLight) KeyLight->SetVisibility(bVisible);
	if (FillLight) FillLight->SetVisibility(bVisible);
	if (RimLight) RimLight->SetVisibility(bVisible);
}

void AOC_CodexPreviewStage::SetCurrentArmLength(const float NewArmLength)
{
	const float SafeMin = FMath::Max(1.0f, FMath::IsFinite(MinArmLength) ? MinArmLength : 20.0f);
	const float SafeMax = FMath::Max(SafeMin, FMath::IsFinite(MaxArmLength) ? MaxArmLength : 3000.0f);
	const float SafeDefault = FMath::Clamp(FMath::IsFinite(DefaultArmLength) ? DefaultArmLength : 300.0f, SafeMin, SafeMax);
	CurrentArmLength = FMath::IsFinite(NewArmLength) ? FMath::Clamp(NewArmLength, SafeMin, SafeMax) : SafeDefault;

	if (CaptureComponent)
	{
		CaptureComponent->SetRelativeLocation(FVector(-CurrentArmLength, 0.0f, 0.0f));
	}
}

void AOC_CodexPreviewStage::UpdateCaptureCadence()
{
	if (!CaptureComponent) return;

	const FOC_PreviewStageFeatureConfig StageConfig = UOC_DeveloperSettings::GetActiveConfig().PreviewStage;
	const bool bShouldCaptureEveryFrame = CanRenderPreview()
		&& FApp::CanEverRender()
		&& StageConfig.bEnable3DPreviewStage
		&& StageConfig.bEnablePreviewIdleAnimation
		&& CaptureComponent->TextureTarget != nullptr
		&& PreviewSkeletalMesh != nullptr
		&& PreviewSkeletalMesh->IsVisible()
		&& PreviewSkeletalMesh->GetSkinnedAsset() != nullptr
		&& PreviewSkeletalMesh->IsPlaying();

	CaptureComponent->bCaptureEveryFrame = bShouldCaptureEveryFrame;
}

void AOC_CodexPreviewStage::CancelActiveStreaming()
{
	++PreviewRequestId;
	if (ActiveStreamingHandle.IsValid())
	{
		if (ActiveStreamingHandle->IsActive())
		{
			ActiveStreamingHandle->CancelHandle();
		}
		ActiveStreamingHandle.Reset();
	}
	PendingMeshPath.Reset();
	PendingIdleAnimPath.Reset();
}

void AOC_CodexPreviewStage::ApplyStageSettings()
{
	if (!CanRenderPreview())
	{
		ClearPreview();
		return;
	}

	CaptureBaseLightIntensities();
	const FOC_PreviewStageFeatureConfig StageConfig = UOC_DeveloperSettings::GetActiveConfig().PreviewStage;
	if (!StageConfig.bEnable3DPreviewStage)
	{
		ClearPreview();
		return;
	}

	const float LightScale = FMath::Max(0.0f, StageConfig.GlobalLightIntensityScale);
	if (KeyLight)
	{
		KeyLight->SetIntensity(BaseKeyLightIntensity * LightScale);
		KeyLight->SetCastShadows(StageConfig.bEnablePreviewShadows);
	}
	if (FillLight)
	{
		FillLight->SetIntensity(BaseFillLightIntensity * LightScale);
		FillLight->SetCastShadows(false);
	}
	if (RimLight)
	{
		RimLight->SetIntensity(BaseRimLightIntensity * LightScale);
		RimLight->SetCastShadows(false);
	}

	if (PreviewStaticMesh) PreviewStaticMesh->SetCastShadow(StageConfig.bEnablePreviewShadows);
	if (PreviewSkeletalMesh) PreviewSkeletalMesh->SetCastShadow(StageConfig.bEnablePreviewShadows);
	if (CaptureComponent) CaptureComponent->ShowFlags.SetDynamicShadows(StageConfig.bEnablePreviewShadows);

	if (PreviewSkeletalMesh && PreviewSkeletalMesh->IsVisible() && PreviewSkeletalMesh->GetSkinnedAsset())
	{
		if (StageConfig.bEnablePreviewIdleAnimation && IsValid(CurrentIdleAnimation))
		{
			if (!PreviewSkeletalMesh->IsPlaying())
			{
				PreviewSkeletalMesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
				PreviewSkeletalMesh->PlayAnimation(CurrentIdleAnimation, true);
			}
			PreviewSkeletalMesh->SetComponentTickEnabled(true);
		}
		else
		{
			PreviewSkeletalMesh->Stop();
			PreviewSkeletalMesh->SetComponentTickEnabled(false);
		}
	}

	const bool bHasActiveMesh = GetActiveMeshComponent() != nullptr;
	SetStageLightsVisible(bHasActiveMesh);
	UpdateCaptureCadence();

	if (bHasActiveMesh)
	{
		UpdateAutoFraming();
		RequestCaptureUpdate();
	}
}

void AOC_CodexPreviewStage::SetPreviewEntry(const UOC_CodexEntryData* EntryData)
{
	if (!CanRenderPreview())
	{
		ClearPreview();
		return;
	}

	const FOC_PreviewStageFeatureConfig StageConfig = UOC_DeveloperSettings::GetActiveConfig().PreviewStage;
	if (!StageConfig.bEnable3DPreviewStage || !IsValid(EntryData))
	{
		ClearPreview();
		return;
	}

	const FOC_CodexFragment_3DPreview* PreviewFrag = EntryData->FindFragment<FOC_CodexFragment_3DPreview>();
	if (!PreviewFrag || PreviewFrag->PreviewMesh.IsNull())
	{
		ClearPreview();
		return;
	}

	ClearPreview();
	ApplyStageSettings();

	CurrentDistanceMultiplier = (FMath::IsFinite(PreviewFrag->DefaultCameraDistanceMultiplier) && PreviewFrag->DefaultCameraDistanceMultiplier > 0.0f)
		? PreviewFrag->DefaultCameraDistanceMultiplier
		: 1.2f;

	FTransform MeshTransform = PreviewFrag->RelativeTransformOffset;
	if (!PreviewFrag->InitialRotation.IsZero())
	{
		MeshTransform.ConcatenateRotation(PreviewFrag->InitialRotation.Quaternion());
	}

	const uint64 RequestId = ++PreviewRequestId;
	const bool bNeedIdleAnim = StageConfig.bEnablePreviewIdleAnimation && !PreviewFrag->IdleAnimation.IsNull();
	const bool bMeshReady = PreviewFrag->PreviewMesh.IsValid();
	const bool bAnimReady = !bNeedIdleAnim || PreviewFrag->IdleAnimation.IsValid();

	if (bMeshReady && bAnimReady)
	{
		UStreamableRenderAsset* LoadedMesh = PreviewFrag->PreviewMesh.Get();
		UAnimSequenceBase* LoadedAnim = bNeedIdleAnim ? PreviewFrag->IdleAnimation.Get() : nullptr;
		ApplyLoadedPreviewAssets(RequestId, LoadedMesh, LoadedAnim, MeshTransform);
		return;
	}

	const FSoftObjectPath MeshPath = PreviewFrag->PreviewMesh.ToSoftObjectPath();
	const FSoftObjectPath IdleAnimPath = bNeedIdleAnim ? PreviewFrag->IdleAnimation.ToSoftObjectPath() : FSoftObjectPath();
	PendingMeshPath = MeshPath;
	PendingIdleAnimPath = IdleAnimPath;

	if (!UAssetManager::IsInitialized())
	{
		UE_LOG(LogOmniCodex, Warning, TEXT("AOC_CodexPreviewStage: UAssetManager is not initialized; falling back to synchronous load for '%s'."), *MeshPath.ToString());
		UStreamableRenderAsset* LoadedMesh = Cast<UStreamableRenderAsset>(MeshPath.TryLoad());
		UAnimSequenceBase* LoadedAnim = !IdleAnimPath.IsNull() ? Cast<UAnimSequenceBase>(IdleAnimPath.TryLoad()) : nullptr;
		ApplyLoadedPreviewAssets(RequestId, LoadedMesh, LoadedAnim, MeshTransform);
		return;
	}

	TArray<FSoftObjectPath> AssetsToLoad;
	AssetsToLoad.Add(MeshPath);
	if (!IdleAnimPath.IsNull())
	{
		AssetsToLoad.Add(IdleAnimPath);
	}

	FStreamableManager& StreamableManager = UAssetManager::GetStreamableManager();
	TSharedPtr<FStreamableHandle> NewHandle = StreamableManager.RequestAsyncLoad(
		AssetsToLoad,
		FStreamableDelegate::CreateUObject(
			this,
			&AOC_CodexPreviewStage::OnPreviewAssetsLoaded,
			RequestId,
			MeshPath,
			IdleAnimPath,
			MeshTransform));

	// 若 RequestAsyncLoad 在返回前已同步完成，不再持有句柄以避免长久钉死流式资源
	if (PreviewRequestId == RequestId && NewHandle.IsValid() && !NewHandle->HasLoadCompleted())
	{
		ActiveStreamingHandle = MoveTemp(NewHandle);
	}
}

void AOC_CodexPreviewStage::OnPreviewAssetsLoaded(
	const uint64 RequestId,
	const FSoftObjectPath MeshPath,
	const FSoftObjectPath IdleAnimPath,
	const FTransform MeshTransform)
{
	if (RequestId != PreviewRequestId) return;

	ActiveStreamingHandle.Reset();
	PendingMeshPath.Reset();
	PendingIdleAnimPath.Reset();

	if (!CanRenderPreview() || !UOC_DeveloperSettings::GetActiveConfig().PreviewStage.bEnable3DPreviewStage)
	{
		ClearPreview();
		return;
	}

	UStreamableRenderAsset* RenderAsset = Cast<UStreamableRenderAsset>(MeshPath.ResolveObject());
	UAnimSequenceBase* IdleAnim = !IdleAnimPath.IsNull() ? Cast<UAnimSequenceBase>(IdleAnimPath.ResolveObject()) : nullptr;
	ApplyLoadedPreviewAssets(RequestId, RenderAsset, IdleAnim, MeshTransform);
}

void AOC_CodexPreviewStage::ApplyLoadedPreviewAssets(
	const uint64 RequestId,
	UStreamableRenderAsset* RenderAsset,
	UAnimSequenceBase* IdleAnim,
	const FTransform& MeshTransform)
{
	if (RequestId != PreviewRequestId) return;

	const FOC_PreviewStageFeatureConfig StageConfig = UOC_DeveloperSettings::GetActiveConfig().PreviewStage;
	if (!StageConfig.bEnable3DPreviewStage || !IsValid(RenderAsset))
	{
		if (!IsValid(RenderAsset))
		{
			UE_LOG(LogOmniCodex, Warning, TEXT("AOC_CodexPreviewStage: Failed to load or resolve preview render asset."));
		}
		ClearPreview();
		return;
	}

	if (UStaticMesh* StaticMesh = Cast<UStaticMesh>(RenderAsset))
	{
		CurrentIdleAnimation = nullptr;
		if (PreviewStaticMesh)
		{
			PreviewStaticMesh->SetStaticMesh(StaticMesh);
			PreviewStaticMesh->SetRelativeTransform(MeshTransform);
			PreviewStaticMesh->SetCastShadow(StageConfig.bEnablePreviewShadows);
			PreviewStaticMesh->SetVisibility(true);
			PreviewStaticMesh->UpdateBounds();
			if (CaptureComponent)
			{
				CaptureComponent->ClearShowOnlyComponents();
				CaptureComponent->ShowOnlyComponent(PreviewStaticMesh);
			}
		}
	}
	else if (USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(RenderAsset))
	{
		CurrentIdleAnimation = IdleAnim;
		if (PreviewSkeletalMesh)
		{
			PreviewSkeletalMesh->SetSkeletalMeshAsset(SkeletalMesh);
			PreviewSkeletalMesh->SetRelativeTransform(MeshTransform);
			PreviewSkeletalMesh->SetCastShadow(StageConfig.bEnablePreviewShadows);
			if (StageConfig.bEnablePreviewIdleAnimation && IsValid(IdleAnim))
			{
				PreviewSkeletalMesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
				PreviewSkeletalMesh->PlayAnimation(IdleAnim, true);
				PreviewSkeletalMesh->SetComponentTickEnabled(true);
			}
			else
			{
				PreviewSkeletalMesh->Stop();
				PreviewSkeletalMesh->SetComponentTickEnabled(false);
			}
			PreviewSkeletalMesh->SetVisibility(true);
			PreviewSkeletalMesh->RefreshBoneTransforms();
			PreviewSkeletalMesh->UpdateBounds();
			if (CaptureComponent)
			{
				CaptureComponent->ClearShowOnlyComponents();
				CaptureComponent->ShowOnlyComponent(PreviewSkeletalMesh);
			}
		}
	}
	else
	{
		UE_LOG(
			LogOmniCodex,
			Warning,
			TEXT("AOC_CodexPreviewStage: PreviewMesh asset '%s' of unsupported type '%s' cannot be displayed (expected StaticMesh or SkeletalMesh)."),
			*RenderAsset->GetName(),
			*RenderAsset->GetClass()->GetName());
		ClearPreview();
		return;
	}

	SetStageLightsVisible(true);
	UpdateCaptureCadence();
	UpdateAutoFraming();
	RequestCaptureUpdate();
}

void AOC_CodexPreviewStage::UpdateAutoFraming()
{
	UPrimitiveComponent* ActiveMesh = GetActiveMeshComponent();
	if (!ActiveMesh || !CameraPivot || !CaptureComponent) return;

	ActiveMesh->UpdateBounds();
	const FBoxSphereBounds Bounds = ActiveMesh->Bounds;
	if (!FMath::IsFinite(Bounds.Origin.X)
		|| !FMath::IsFinite(Bounds.Origin.Y)
		|| !FMath::IsFinite(Bounds.Origin.Z)
		|| !FMath::IsFinite(Bounds.SphereRadius))
	{
		UE_LOG(LogOmniCodex, Warning, TEXT("AOC_CodexPreviewStage: Skipping auto-framing due to non-finite mesh bounds."));
		return;
	}

	const FVector RelativeCenter = StageRoot ? StageRoot->GetComponentTransform().InverseTransformPosition(Bounds.Origin) : Bounds.Origin;
	CameraPivot->SetRelativeLocation(RelativeCenter);

	float AspectRatio = 1.0f;
	if (const UTextureRenderTarget2D* Target = CaptureComponent->TextureTarget.Get())
	{
		if (Target->SizeX > 0 && Target->SizeY > 0)
		{
			AspectRatio = static_cast<float>(Target->SizeX) / static_cast<float>(Target->SizeY);
		}
	}

	const float EffectiveHorizFov = FMath::Clamp(CaptureComponent->FOVAngle, 10.0f, 170.0f);
	const float HalfHorizFovRad = FMath::DegreesToRadians(EffectiveHorizFov * 0.5f);
	const float HalfVertFovRad = FMath::Atan(FMath::Tan(HalfHorizFovRad) / FMath::Max(AspectRatio, 0.01f));
	const float LimitingHalfFovRad = FMath::Min(HalfHorizFovRad, HalfVertFovRad);
	const float SinHalfFov = FMath::Max(FMath::Sin(LimitingHalfFovRad), 0.01f);

	const float Radius = FMath::Max(Bounds.SphereRadius, 10.0f);
	const float DistanceMultiplier = (FMath::IsFinite(CurrentDistanceMultiplier) && CurrentDistanceMultiplier > 0.0f) ? CurrentDistanceMultiplier : 1.2f;
	const float GlobalDistanceScale = FMath::Max(0.1f, UOC_DeveloperSettings::GetActiveConfig().PreviewStage.GlobalCameraDistanceScale);

	const float IdealDistance = (Radius / SinHalfFov) * DistanceMultiplier * GlobalDistanceScale;
	SetCurrentArmLength(IdealDistance);
}

void AOC_CodexPreviewStage::RotatePreview(const float PitchDelta, const float YawDelta)
{
	if (!CameraPivot) return;
	if (!FMath::IsFinite(PitchDelta) || !FMath::IsFinite(YawDelta)) return;

	const float RotScale = FMath::Max(0.0f, UOC_DeveloperSettings::GetActiveConfig().PreviewStage.GlobalRotationSpeedScale);
	FRotator NewRotation = CameraPivot->GetRelativeRotation();
	NewRotation.Pitch = FMath::Clamp(NewRotation.Pitch + PitchDelta * RotScale, -85.0f, 85.0f);
	NewRotation.Yaw = FRotator::NormalizeAxis(NewRotation.Yaw + YawDelta * RotScale);
	NewRotation.Roll = 0.0f;
	CameraPivot->SetRelativeRotation(NewRotation);

	RequestCaptureUpdate();
}

void AOC_CodexPreviewStage::ZoomPreview(const float ZoomDelta)
{
	if (!CameraPivot) return;
	if (!FMath::IsFinite(ZoomDelta)) return;

	const float ZoomScale = FMath::Max(0.0f, UOC_DeveloperSettings::GetActiveConfig().PreviewStage.GlobalZoomSpeedScale);
	SetCurrentArmLength(CurrentArmLength + ZoomDelta * ZoomScale);

	RequestCaptureUpdate();
}

void AOC_CodexPreviewStage::RequestCaptureUpdate()
{
	if (!CanRenderPreview() || !FApp::CanEverRender()) return;
	if (!CaptureComponent || !CaptureComponent->TextureTarget) return;
	if (!UOC_DeveloperSettings::GetActiveConfig().PreviewStage.bEnable3DPreviewStage) return;

	CaptureComponent->CaptureSceneDeferred();
}

void AOC_CodexPreviewStage::CapturePreviewImmediate()
{
	if (!CanRenderPreview() || !FApp::CanEverRender()) return;
	if (!CaptureComponent || !CaptureComponent->TextureTarget) return;
	if (!UOC_DeveloperSettings::GetActiveConfig().PreviewStage.bEnable3DPreviewStage) return;

	CaptureComponent->CaptureScene();
}

void AOC_CodexPreviewStage::SetRenderTarget(UTextureRenderTarget2D* InRenderTarget)
{
	if (!CaptureComponent) return;

	CaptureComponent->TextureTarget = InRenderTarget;
	UpdateCaptureCadence();

	if (GetActiveMeshComponent())
	{
		UpdateAutoFraming();
		RequestCaptureUpdate();
	}
	else
	{
		ClearRenderTargetSurface();
	}
}

UTextureRenderTarget2D* AOC_CodexPreviewStage::GetRenderTarget() const
{
	return CaptureComponent ? CaptureComponent->TextureTarget.Get() : nullptr;
}

FRotator AOC_CodexPreviewStage::GetCameraPivotRotation() const
{
	return CameraPivot ? CameraPivot->GetRelativeRotation() : FRotator::ZeroRotator;
}

bool AOC_CodexPreviewStage::IsPreviewLoading() const
{
	return ActiveStreamingHandle.IsValid() && ActiveStreamingHandle->IsLoadingInProgress();
}

void AOC_CodexPreviewStage::ClearRenderTargetSurface()
{
	if (!CaptureComponent || !FApp::CanEverRender()) return;
	UTextureRenderTarget2D* Target = CaptureComponent->TextureTarget.Get();
	if (!Target || !Target->GetResource() || !GetWorld()) return;

	UKismetRenderingLibrary::ClearRenderTarget2D(this, Target, FLinearColor::Transparent);
}

void AOC_CodexPreviewStage::ClearPreview()
{
	CancelActiveStreaming();
	CurrentIdleAnimation = nullptr;

	if (PreviewStaticMesh)
	{
		PreviewStaticMesh->SetStaticMesh(nullptr);
		PreviewStaticMesh->SetVisibility(false);
	}
	if (PreviewSkeletalMesh)
	{
		PreviewSkeletalMesh->Stop();
		PreviewSkeletalMesh->SetComponentTickEnabled(false);
		PreviewSkeletalMesh->SetSkeletalMeshAsset(nullptr);
		PreviewSkeletalMesh->SetVisibility(false);
	}

	SetStageLightsVisible(false);

	if (CaptureComponent)
	{
		CaptureComponent->bCaptureEveryFrame = false;
		CaptureComponent->ClearShowOnlyComponents();
	}

	ClearRenderTargetSurface();
}

UPrimitiveComponent* AOC_CodexPreviewStage::GetActiveMeshComponent() const
{
	if (PreviewStaticMesh && PreviewStaticMesh->IsVisible() && PreviewStaticMesh->GetStaticMesh()) return PreviewStaticMesh;
	if (PreviewSkeletalMesh && PreviewSkeletalMesh->IsVisible() && PreviewSkeletalMesh->GetSkinnedAsset()) return PreviewSkeletalMesh;
	return nullptr;
}
