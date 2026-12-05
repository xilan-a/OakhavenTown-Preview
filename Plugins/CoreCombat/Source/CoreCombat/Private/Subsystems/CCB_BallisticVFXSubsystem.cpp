// Copyright Cooker Game. All Rights Reserved.

#include "Subsystems/CCB_BallisticVFXSubsystem.h"
#include "Audio/CCB_ProceduralFeelAudioBank.h"
#include "Components/DecalComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Solvers/CCB_FeelSolver.h"

UCCB_BallisticVFXSubsystem* UCCB_BallisticVFXSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject) return nullptr;
	UWorld* World = WorldContextObject->GetWorld();
	if (!World) return nullptr;
	return World->GetSubsystem<UCCB_BallisticVFXSubsystem>();
}

bool UCCB_BallisticVFXSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::EditorPreview;
}

bool UCCB_BallisticVFXSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer)) return false;
	const UWorld* World = Cast<UWorld>(Outer);
	if (!World) return false;
	return World->GetNetMode() != NM_DedicatedServer;
}

void UCCB_BallisticVFXSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	WorldBeginTearDownHandle = FWorldDelegates::OnWorldBeginTearDown.AddUObject(
		this, &UCCB_BallisticVFXSubsystem::HandleWorldBeginTearDown);

	CachedSphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	CachedCylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	CachedConeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));

	CachedEmissiveBaseMat = Cast<UMaterialInterface>(StaticLoadObject(
		UMaterialInterface::StaticClass(), nullptr,
		TEXT("/CoreCombat/VFX/Materials/M_CCB_UnlitEmissive.M_CCB_UnlitEmissive"), nullptr, LOAD_NoWarn | LOAD_Quiet));
	if (!CachedEmissiveBaseMat)
	{
		CachedEmissiveBaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	}

	CachedBrassBaseMat = Cast<UMaterialInterface>(StaticLoadObject(
		UMaterialInterface::StaticClass(), nullptr,
		TEXT("/CoreCombat/VFX/Materials/M_CCB_BrassShell.M_CCB_BrassShell"), nullptr, LOAD_NoWarn | LOAD_Quiet));
	if (!CachedBrassBaseMat)
	{
		CachedBrassBaseMat = CachedEmissiveBaseMat;
	}

	CachedDecalBaseMat = Cast<UMaterialInterface>(StaticLoadObject(
		UMaterialInterface::StaticClass(), nullptr,
		TEXT("/CoreCombat/VFX/Materials/M_CCB_ScorchedBulletHole.M_CCB_ScorchedBulletHole"), nullptr, LOAD_NoWarn | LOAD_Quiet));
	if (!CachedDecalBaseMat)
	{
		CachedDecalBaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultDecalMaterial.DefaultDecalMaterial"));
	}
}

void UCCB_BallisticVFXSubsystem::HandleWorldBeginTearDown(UWorld* InWorld)
{
	if (InWorld != GetWorld()) return;
	DestroyCarrierAndClearPools();
}

void UCCB_BallisticVFXSubsystem::DestroyCarrierAndClearPools()
{
	if (AActor* Actor = CarrierActor.Get())
	{
		UWorld* World = Actor->GetWorld();
		if (World && !World->bIsTearingDown)
		{
			Actor->Destroy();
		}
	}
	CarrierActor.Reset();
	FlashPool.Empty();
	LightPool.Empty();
	TracerPool.Empty();
	ShellPool.Empty();
	SparkPool.Empty();
	DecalPool.Empty();
	OwnedPoolMaterials.Empty();
	NextFlashCursor = 0;
	NextLightCursor = 0;
	NextTracerCursor = 0;
	NextShellCursor = 0;
	NextSparkCursor = 0;
	NextDecalCursor = 0;
	ActiveVFXCount = 0;
	SharedBrassMID = nullptr;
}

void UCCB_BallisticVFXSubsystem::Deinitialize()
{
	if (WorldBeginTearDownHandle.IsValid())
	{
		FWorldDelegates::OnWorldBeginTearDown.Remove(WorldBeginTearDownHandle);
		WorldBeginTearDownHandle.Reset();
	}

	DestroyCarrierAndClearPools();

	CachedSphereMesh = nullptr;
	CachedCylinderMesh = nullptr;
	CachedConeMesh = nullptr;
	CachedEmissiveBaseMat = nullptr;
	CachedBrassBaseMat = nullptr;
	CachedDecalBaseMat = nullptr;
	PendingAsyncVFXPaths.Empty();
	AsyncPreloadHandles.Empty();

	Super::Deinitialize();
}

bool UCCB_BallisticVFXSubsystem::IsTickable() const
{
	return IsInitialized() && CarrierActor.IsValid() && ActiveVFXCount > 0;
}

void UCCB_BallisticVFXSubsystem::RequestAsyncAssetLoad(const FSoftObjectPath& AssetPath)
{
	if (!AssetPath.IsValid() || PendingAsyncVFXPaths.Contains(AssetPath)) return;
	if (!UAssetManager::IsInitialized()) return;

	PendingAsyncVFXPaths.Add(AssetPath);
	TSharedPtr<FStreamableHandle> Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		AssetPath, FStreamableDelegate(), FStreamableManager::DefaultAsyncLoadPriority);
	if (Handle.IsValid())
	{
		AsyncPreloadHandles.Add(Handle);
	}
}

TStatId UCCB_BallisticVFXSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCCB_BallisticVFXSubsystem, STATGROUP_Tickables);
}

void UCCB_BallisticVFXSubsystem::ConfigureGlowMaterial(
	UMaterialInstanceDynamic* MID, const FLinearColor& Color, float EmissiveBoost)
{
	if (!MID) return;
	const FLinearColor Boosted(Color.R * EmissiveBoost, Color.G * EmissiveBoost, Color.B * EmissiveBoost, Color.A);
	MID->SetVectorParameterValue(TEXT("GlowColor"), Color);
	MID->SetScalarParameterValue(TEXT("GlowIntensity"), EmissiveBoost);
	MID->SetVectorParameterValue(TEXT("Color"), Boosted);
	MID->SetVectorParameterValue(TEXT("BaseColor"), Color);
}

bool UCCB_BallisticVFXSubsystem::EnsurePoolInitialized()
{
	if (CarrierActor.IsValid()) return true;

	UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown || World->GetNetMode() == NM_DedicatedServer) return false;

	// Clear any stale pool entries/cursors before recreating the carrier actor.
	DestroyCarrierAndClearPools();

	FActorSpawnParameters SpawnParams;
	SpawnParams.Name = MakeUniqueObjectName(World, AActor::StaticClass(), TEXT("CCB_PooledBallisticVFXCarrier"));
	SpawnParams.ObjectFlags |= RF_Transient;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AActor* Carrier = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
	if (!Carrier) return false;

	Carrier->SetReplicates(false);
	Carrier->SetCanBeDamaged(false);

	USceneComponent* Root = NewObject<USceneComponent>(Carrier, TEXT("PoolRoot"), RF_Transient);
	Root->SetMobility(EComponentMobility::Movable);
	Carrier->SetRootComponent(Root);
	Root->RegisterComponent();

	CarrierActor = Carrier;

	auto SetupVisualMesh = [&](UStaticMesh* Mesh, const TCHAR* BaseName, int32 Index) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(
			Carrier, *FString::Printf(TEXT("%s_%d"), BaseName, Index), RF_Transient);
		Comp->SetupAttachment(Root);
		Comp->SetMobility(EComponentMobility::Movable);
		Comp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		Comp->SetGenerateOverlapEvents(false);
		Comp->SetCastShadow(false);
		Comp->bReceivesDecals = false;
		if (Mesh) Comp->SetStaticMesh(Mesh);
		Comp->SetVisibility(false, true);
		Comp->RegisterComponent();
		return Comp;
	};

	if (CachedBrassBaseMat)
	{
		SharedBrassMID = UMaterialInstanceDynamic::Create(CachedBrassBaseMat, this);
		if (SharedBrassMID)
		{
			SharedBrassMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.88f, 0.66f, 0.24f, 1.0f));
			SharedBrassMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.88f, 0.66f, 0.24f, 1.0f));
		}
	}

	FlashPool.SetNum(MaxPooledFlashes);
	for (int32 i = 0; i < MaxPooledFlashes; ++i)
	{
		UStaticMeshComponent* Cone = SetupVisualMesh(CachedConeMesh, TEXT("MuzzleCone"), i);
		UStaticMeshComponent* Star = SetupVisualMesh(CachedSphereMesh, TEXT("MuzzleStar"), i);
		FlashPool[i].AxialCone = Cone;
		FlashPool[i].CrossFlare = Star;
		if (CachedEmissiveBaseMat)
		{
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(CachedEmissiveBaseMat, this);
			OwnedPoolMaterials.Add(MID);
			FlashPool[i].DynamicMat = MID;
			ConfigureGlowMaterial(MID, FLinearColor(1.0f, 0.65f, 0.20f, 1.0f), 22.0f);
			Cone->SetMaterial(0, MID);
			Star->SetMaterial(0, MID);
		}
	}

	LightPool.SetNum(MaxPooledLights);
	for (int32 i = 0; i < MaxPooledLights; ++i)
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(
			Carrier, *FString::Printf(TEXT("MuzzleLight_%d"), i), RF_Transient);
		Light->SetupAttachment(Root);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetCastShadows(false);
		Light->SetIntensity(0.0f);
		Light->SetAttenuationRadius(380.0f);
		Light->SetVisibility(false);
		Light->RegisterComponent();
		LightPool[i].LightComp = Light;
	}

	TracerPool.SetNum(MaxPooledTracers);
	for (int32 i = 0; i < MaxPooledTracers; ++i)
	{
		UStaticMeshComponent* Beam = SetupVisualMesh(CachedCylinderMesh, TEXT("TracerBeam"), i);
		TracerPool[i].MeshComp = Beam;
		if (CachedEmissiveBaseMat)
		{
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(CachedEmissiveBaseMat, this);
			OwnedPoolMaterials.Add(MID);
			TracerPool[i].DynamicMat = MID;
			ConfigureGlowMaterial(MID, FLinearColor(1.0f, 0.78f, 0.28f, 1.0f), 18.0f);
			Beam->SetMaterial(0, MID);
		}
	}

	ShellPool.SetNum(MaxPooledShells);
	for (int32 i = 0; i < MaxPooledShells; ++i)
	{
		UStaticMeshComponent* ShellComp = SetupVisualMesh(CachedCylinderMesh, TEXT("ShellCasing"), i);
		ShellPool[i].MeshComp = ShellComp;
		if (SharedBrassMID) ShellComp->SetMaterial(0, SharedBrassMID);
	}

	SparkPool.SetNum(MaxPooledSparks);
	for (int32 i = 0; i < MaxPooledSparks; ++i)
	{
		UStaticMeshComponent* SparkComp = SetupVisualMesh(CachedSphereMesh, TEXT("ImpactSpark"), i);
		SparkPool[i].MeshComp = SparkComp;
		if (CachedEmissiveBaseMat)
		{
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(CachedEmissiveBaseMat, this);
			OwnedPoolMaterials.Add(MID);
			SparkPool[i].DynamicMat = MID;
			SparkComp->SetMaterial(0, MID);
		}
	}

	DecalPool.SetNum(MaxPooledDecals);
	for (int32 i = 0; i < MaxPooledDecals; ++i)
	{
		UDecalComponent* Decal = NewObject<UDecalComponent>(
			Carrier, *FString::Printf(TEXT("BulletDecal_%d"), i), RF_Transient);
		Decal->SetupAttachment(Root);
		Decal->SetMobility(EComponentMobility::Movable);
		Decal->DecalSize = FVector(4.5f, 5.2f, 5.2f);
		if (CachedDecalBaseMat) Decal->SetDecalMaterial(CachedDecalBaseMat);
		Decal->SetVisibility(false);
		Decal->RegisterComponent();
		DecalPool[i].DecalComp = Decal;
	}

	return true;
}

void UCCB_BallisticVFXSubsystem::TriggerWeaponMuzzleAndEjectionFX(
	const FVector& MuzzleLocation,
	const FRotator& MuzzleRotation,
	const FVector& EjectionLocation,
	const UCCB_FeelProfile* FeelProfile,
	bool bSuppressMuzzleFlash,
	AActor* IgnoredActor)
{
	if (!EnsurePoolInitialized()) return;

	const FCCB_PresentationAndFeelFeatureConfig& GlobalFeel = UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel;
	const UCCB_FeelProfile* Profile = FeelProfile ? FeelProfile : UCCB_FeelProfile::GetFallbackProfileForTag(FGameplayTag());
	const FCCB_MuzzleAndEjectionSettings& MuzzleCfg = Profile->MuzzleSettings;

	if (!bSuppressMuzzleFlash && MuzzleCfg.MuzzleFlashScale > 0.01f)
	{
		if (UNiagaraSystem* FlashSystem = ResolveSoftAssetNonBlocking(MuzzleCfg.MuzzleFlashVFX))
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(
				GetWorld(), FlashSystem, MuzzleLocation, MuzzleRotation, FVector(MuzzleCfg.MuzzleFlashScale), true, true);
		}
		else if (FlashPool.Num() > 0)
		{
			FPooledMuzzleFlash& Slot = FlashPool[NextFlashCursor];
			NextFlashCursor = (NextFlashCursor + 1) % FlashPool.Num();

			Slot.Elapsed = 0.0f;
			Slot.Duration = FMath::Clamp(MuzzleCfg.MuzzleFlashDuration, 0.018f, 0.12f);
			Slot.BaseScale = MuzzleCfg.MuzzleFlashScale;
			if (!Slot.bActive)
			{
				Slot.bActive = true;
				++ActiveVFXCount;
			}

			const float RandomTwist = FMath::FRandRange(0.0f, 360.0f);
			const FQuat AimQuat = MuzzleRotation.Quaternion();
			const FQuat ConeQuat = AimQuat * FRotator(-90.0f, 0.0f, RandomTwist).Quaternion();
			const FVector Forward = AimQuat.GetForwardVector();

			ConfigureGlowMaterial(Slot.DynamicMat.Get(), MuzzleCfg.DynamicLight.LightColor, 24.0f);

			if (UStaticMeshComponent* AxialCone = Slot.AxialCone.Get())
			{
				AxialCone->SetWorldLocationAndRotation(MuzzleLocation + Forward * (14.0f * Slot.BaseScale), ConeQuat);
				AxialCone->SetWorldScale3D(FVector(0.14f, 0.14f, 0.34f) * Slot.BaseScale);
				AxialCone->SetVisibility(true);
			}
			if (UStaticMeshComponent* CrossFlare = Slot.CrossFlare.Get())
			{
				CrossFlare->SetWorldLocationAndRotation(
					MuzzleLocation + Forward * (5.0f * Slot.BaseScale),
					AimQuat * FRotator(0.0f, 0.0f, RandomTwist).Quaternion());
				CrossFlare->SetWorldScale3D(FVector(0.06f, 0.26f, 0.09f) * Slot.BaseScale);
				CrossFlare->SetVisibility(true);
			}
		}

		if (GlobalFeel.bEnableDynamicMuzzleLight && MuzzleCfg.DynamicLight.bEnableMuzzlePointLight && LightPool.Num() > 0)
		{
			FPooledMuzzleLight& LightSlot = LightPool[NextLightCursor];
			NextLightCursor = (NextLightCursor + 1) % LightPool.Num();

			LightSlot.Elapsed = 0.0f;
			LightSlot.Duration = FMath::Clamp(MuzzleCfg.DynamicLight.LightDurationSeconds, 0.015f, 0.20f);
			LightSlot.PeakIntensity = MuzzleCfg.DynamicLight.LightIntensity;
			if (!LightSlot.bActive)
			{
				LightSlot.bActive = true;
				++ActiveVFXCount;
			}

			if (UPointLightComponent* LightComp = LightSlot.LightComp.Get())
			{
				LightComp->SetWorldLocation(MuzzleLocation + MuzzleRotation.Vector() * 12.0f);
				LightComp->SetLightColor(MuzzleCfg.DynamicLight.LightColor);
				LightComp->SetAttenuationRadius(MuzzleCfg.DynamicLight.LightRadius);
				LightComp->SetIntensity(LightSlot.PeakIntensity);
				LightComp->SetVisibility(true);
			}
		}
	}
	else if (bSuppressMuzzleFlash)
	{
		if (UNiagaraSystem* SmokeSys = ResolveSoftAssetNonBlocking(MuzzleCfg.SuppressedSmokeVFX))
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), SmokeSys, MuzzleLocation, MuzzleRotation, FVector(0.75f), true, true);
		}
	}

	if (GlobalFeel.bEnableShellEjection && MuzzleCfg.bEnableShellEjection && ShellPool.Num() > 0)
	{
		FPooledShellCasing& Shell = ShellPool[NextShellCursor];
		NextShellCursor = (NextShellCursor + 1) % ShellPool.Num();

		const FQuat Basis = MuzzleRotation.Quaternion();
		const FVector BaseWorldVel = Basis.RotateVector(MuzzleCfg.EjectionVelocity);
		const float HalfConeRad = FMath::DegreesToRadians(FMath::Clamp(MuzzleCfg.EjectionSpread, 0.0f, 60.0f));
		const FVector JitteredDir = FMath::VRandCone(BaseWorldVel.GetSafeNormal(), HalfConeRad);

		Shell.Position = EjectionLocation;
		Shell.Velocity = JitteredDir * BaseWorldVel.Size() * FMath::FRandRange(0.88f, 1.14f);
		Shell.Rotation = MuzzleRotation;
		Shell.AngularVelocity = FRotator(
			FMath::FRandRange(-1080.0f, 1080.0f),
			FMath::FRandRange(-840.0f, 840.0f),
			FMath::FRandRange(-1200.0f, 1200.0f));
		Shell.SourceProfile = Profile;
		Shell.IgnoredOwner = IgnoredActor;
		Shell.Elapsed = 0.0f;
		Shell.MaxLifetime = 1.55f;
		Shell.BounceCount = 0;
		if (!Shell.bActive)
		{
			Shell.bActive = true;
			++ActiveVFXCount;
		}

		if (UStaticMeshComponent* ShellMeshComp = Shell.MeshComp.Get())
		{
			const float S = FMath::Clamp(MuzzleCfg.ShellScale, 0.2f, 4.0f);
			if (UStaticMesh* CustomMesh = ResolveSoftAssetNonBlocking(MuzzleCfg.ShellMesh))
			{
				ShellMeshComp->SetStaticMesh(CustomMesh);
				ShellMeshComp->EmptyOverrideMaterials();
				ShellMeshComp->SetWorldScale3D(FVector(S));
			}
			else if (CachedCylinderMesh)
			{
				ShellMeshComp->SetStaticMesh(CachedCylinderMesh);
				if (SharedBrassMID) ShellMeshComp->SetMaterial(0, SharedBrassMID);
				ShellMeshComp->SetWorldScale3D(FVector(0.014f * S, 0.014f * S, 0.042f * S));
			}

			ShellMeshComp->SetWorldLocationAndRotation(Shell.Position, Shell.Rotation);
			ShellMeshComp->SetVisibility(true);
		}
	}
}

void UCCB_BallisticVFXSubsystem::SpawnBulletTracer(
	const FVector& StartLocation,
	const FVector& EndLocation,
	int32 ShotIndex,
	const UCCB_FeelProfile* FeelProfile)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel.bEnableBulletTracers) return;
	if (!EnsurePoolInitialized() || TracerPool.Num() <= 0) return;

	const UCCB_FeelProfile* Profile = FeelProfile ? FeelProfile : UCCB_FeelProfile::GetFallbackProfileForTag(FGameplayTag());
	const FCCB_TracerVisualSettings& Cfg = Profile->TracerSettings;
	if (!UCCB_FeelSolver::ShouldTriggerTracer(ShotIndex, Cfg)) return;

	const FVector Delta = EndLocation - StartLocation;
	const float Dist = Delta.Size();
	if (Dist < 35.0f) return;

	if (UNiagaraSystem* TracerSys = ResolveSoftAssetNonBlocking(Cfg.TracerVFX))
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			GetWorld(), TracerSys, StartLocation, Delta.Rotation(), FVector(1.0f), true, true);
		return;
	}

	FPooledTracer& Tracer = TracerPool[NextTracerCursor];
	NextTracerCursor = (NextTracerCursor + 1) % TracerPool.Num();

	Tracer.StartPos = StartLocation;
	Tracer.EndPos = EndLocation;
	Tracer.Direction = Delta / Dist;
	Tracer.TotalDistance = Dist;
	Tracer.TravelledDistance = 0.0f;
	Tracer.Speed = FMath::Max(Cfg.TracerSpeed, 6000.0f);
	Tracer.SegmentLength = FMath::Min(Cfg.TracerLength, Dist * 0.65f);
	Tracer.Thickness = FMath::Clamp(Cfg.TracerThickness, 0.3f, 10.0f);
	if (!Tracer.bActive)
	{
		Tracer.bActive = true;
		++ActiveVFXCount;
	}

	ConfigureGlowMaterial(Tracer.DynamicMat.Get(), Cfg.TracerColor, 20.0f);

	if (UStaticMeshComponent* MeshComp = Tracer.MeshComp.Get())
	{
		const FQuat AlignZToDir = FRotationMatrix::MakeFromZ(Tracer.Direction).ToQuat();
		const float InitLen = FMath::Min(Tracer.SegmentLength, Dist * 0.35f);
		const float RadiusScale = Tracer.Thickness * 0.012f;
		MeshComp->SetWorldLocationAndRotation(StartLocation + Tracer.Direction * (InitLen * 0.5f), AlignZToDir);
		MeshComp->SetWorldScale3D(FVector(RadiusScale, RadiusScale, FMath::Max(InitLen * 0.01f, 0.05f)));
		MeshComp->SetVisibility(true);
	}
}

void UCCB_BallisticVFXSubsystem::SpawnImpactFX(
	const FVector& ImpactLocation,
	const FVector& ImpactNormal,
	uint8 SurfaceType,
	bool bCharacterHit,
	bool bArmorHit,
	bool bHeadshot,
	const UCCB_FeelProfile* /*FeelProfile*/,
	bool bAllowDecal)
{
	if (!EnsurePoolInitialized()) return;

	const FVector SafeNormal = ImpactNormal.GetSafeNormal().IsNearlyZero() ? FVector::UpVector : ImpactNormal.GetSafeNormal();

	FLinearColor SparkColor = FLinearColor(1.0f, 0.68f, 0.22f, 1.0f);
	int32 SparkCount = 4;
	float SparkSpeed = 420.0f;

	if (bCharacterHit)
	{
		if (bArmorHit)
		{
			SparkColor = FLinearColor(0.22f, 0.86f, 1.0f, 1.0f);
			SparkCount = 6;
			SparkSpeed = 520.0f;
		}
		else if (bHeadshot)
		{
			SparkColor = FLinearColor(1.0f, 0.25f, 0.14f, 1.0f);
			SparkCount = 6;
			SparkSpeed = 460.0f;
		}
		else
		{
			SparkColor = FLinearColor(0.88f, 0.12f, 0.10f, 1.0f);
			SparkCount = 3;
			SparkSpeed = 280.0f;
		}
	}
	else if (SurfaceType >= 2)
	{
		SparkColor = FLinearColor(0.85f, 0.78f, 0.64f, 1.0f);
		SparkCount = 3;
		SparkSpeed = 290.0f;
	}

	if (SparkPool.Num() > 0)
	{
		for (int32 i = 0; i < SparkCount; ++i)
		{
			FPooledImpactSpark& Spark = SparkPool[NextSparkCursor];
			NextSparkCursor = (NextSparkCursor + 1) % SparkPool.Num();

			const FVector Dir = FMath::VRandCone(SafeNormal, FMath::DegreesToRadians(52.0f));
			Spark.Position = ImpactLocation + SafeNormal * 2.0f;
			Spark.Velocity = Dir * SparkSpeed * FMath::FRandRange(0.55f, 1.25f);
			Spark.Elapsed = 0.0f;
			Spark.Duration = FMath::FRandRange(0.11f, 0.20f);
			Spark.BaseScale = bCharacterHit ? 0.055f : 0.042f;
			if (!Spark.bActive)
			{
				Spark.bActive = true;
				++ActiveVFXCount;
			}

			ConfigureGlowMaterial(Spark.DynamicMat.Get(), SparkColor, bCharacterHit && !bArmorHit ? 6.0f : 22.0f);
			if (UStaticMeshComponent* SparkMesh = Spark.MeshComp.Get())
			{
				SparkMesh->SetWorldLocation(Spark.Position);
				SparkMesh->SetWorldScale3D(FVector(Spark.BaseScale * 0.45f, Spark.BaseScale * 0.45f, Spark.BaseScale * 1.9f));
				SparkMesh->SetWorldRotation(FRotationMatrix::MakeFromZ(Dir).ToQuat());
				SparkMesh->SetVisibility(true);
			}
		}
	}

	if (bAllowDecal && !bCharacterHit && DecalPool.Num() > 0)
	{
		FPooledBulletDecal& DecalSlot = DecalPool[NextDecalCursor];
		NextDecalCursor = (NextDecalCursor + 1) % DecalPool.Num();

		DecalSlot.Elapsed = 0.0f;
		DecalSlot.Lifetime = 12.0f;
		if (!DecalSlot.bActive)
		{
			DecalSlot.bActive = true;
			++ActiveVFXCount;
		}

		if (UDecalComponent* DecalComp = DecalSlot.DecalComp.Get())
		{
			FRotator DecalRot = (-SafeNormal).Rotation();
			DecalRot.Roll = FMath::FRandRange(0.0f, 360.0f);
			DecalComp->SetWorldLocationAndRotation(ImpactLocation + SafeNormal * 0.5f, DecalRot);
			DecalComp->SetVisibility(true);
		}
	}
}

void UCCB_BallisticVFXSubsystem::SpawnMuzzleHeatSparks(
	const FVector& MuzzleLocation,
	const FVector& UpDirection,
	const UCCB_FeelProfile* FeelProfile)
{
	SpawnImpactFX(MuzzleLocation, UpDirection, 2, false, false, false, FeelProfile, /*bAllowDecal=*/false);
}

void UCCB_BallisticVFXSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (DeltaTime <= 0.0f || !CarrierActor.IsValid() || ActiveVFXCount <= 0) return;

	UWorld* World = GetWorld();
	if (!World) return;

	const float SafeDt = FMath::Min(DeltaTime, 0.05f);

	for (FPooledMuzzleFlash& Flash : FlashPool)
	{
		if (!Flash.bActive) continue;
		Flash.Elapsed += SafeDt;
		if (Flash.Elapsed >= Flash.Duration)
		{
			Flash.bActive = false;
			ActiveVFXCount = FMath::Max(ActiveVFXCount - 1, 0);
			if (UStaticMeshComponent* AxialCone = Flash.AxialCone.Get()) AxialCone->SetVisibility(false);
			if (UStaticMeshComponent* CrossFlare = Flash.CrossFlare.Get()) CrossFlare->SetVisibility(false);
			continue;
		}
		const float Alpha = 1.0f - (Flash.Elapsed / Flash.Duration);
		const float Pulse = FMath::Sin(Alpha * UE_HALF_PI);
		if (UStaticMeshComponent* AxialCone = Flash.AxialCone.Get()) AxialCone->SetWorldScale3D(FVector(0.14f, 0.14f, 0.36f) * (Flash.BaseScale * Pulse));
		if (UStaticMeshComponent* CrossFlare = Flash.CrossFlare.Get()) CrossFlare->SetWorldScale3D(FVector(0.06f, 0.28f, 0.10f) * (Flash.BaseScale * Pulse));
	}

	for (FPooledMuzzleLight& Light : LightPool)
	{
		if (!Light.bActive) continue;
		Light.Elapsed += SafeDt;
		if (Light.Elapsed >= Light.Duration)
		{
			Light.bActive = false;
			ActiveVFXCount = FMath::Max(ActiveVFXCount - 1, 0);
			if (UPointLightComponent* LightComp = Light.LightComp.Get())
			{
				LightComp->SetIntensity(0.0f);
				LightComp->SetVisibility(false);
			}
			continue;
		}
		const float Rem = 1.0f - (Light.Elapsed / Light.Duration);
		if (UPointLightComponent* LightComp = Light.LightComp.Get()) LightComp->SetIntensity(Light.PeakIntensity * Rem * Rem);
	}

	for (FPooledTracer& Tracer : TracerPool)
	{
		if (!Tracer.bActive) continue;
		Tracer.TravelledDistance += Tracer.Speed * SafeDt;
		if (Tracer.TravelledDistance >= Tracer.TotalDistance)
		{
			Tracer.bActive = false;
			ActiveVFXCount = FMath::Max(ActiveVFXCount - 1, 0);
			if (UStaticMeshComponent* MeshComp = Tracer.MeshComp.Get()) MeshComp->SetVisibility(false);
			continue;
		}
		const float HeadDist = FMath::Min(Tracer.TravelledDistance + Tracer.SegmentLength * 0.5f, Tracer.TotalDistance);
		const float TailDist = FMath::Max(Tracer.TravelledDistance - Tracer.SegmentLength * 0.5f, 0.0f);
		const float CurLen = FMath::Max(HeadDist - TailDist, 12.0f);
		const FVector MidPos = Tracer.StartPos + Tracer.Direction * ((HeadDist + TailDist) * 0.5f);
		const float RadiusScale = Tracer.Thickness * 0.012f;
		if (UStaticMeshComponent* MeshComp = Tracer.MeshComp.Get())
		{
			MeshComp->SetWorldLocation(MidPos);
			MeshComp->SetWorldScale3D(FVector(RadiusScale, RadiusScale, CurLen * 0.01f));
		}
	}

	AActor* Carrier = CarrierActor.Get();
	for (FPooledShellCasing& Shell : ShellPool)
	{
		if (!Shell.bActive) continue;
		Shell.Elapsed += SafeDt;
		if (Shell.Elapsed >= Shell.MaxLifetime)
		{
			Shell.bActive = false;
			ActiveVFXCount = FMath::Max(ActiveVFXCount - 1, 0);
			Shell.SourceProfile.Reset();
			Shell.IgnoredOwner.Reset();
			if (UStaticMeshComponent* MeshComp = Shell.MeshComp.Get()) MeshComp->SetVisibility(false);
			continue;
		}

		Shell.Velocity.Z -= 980.0f * SafeDt;
		const FVector NextPos = Shell.Position + Shell.Velocity * SafeDt;

		FCollisionQueryParams ShellTraceParams(SCENE_QUERY_STAT(CCB_ShellBounce), false);
		if (Carrier) ShellTraceParams.AddIgnoredActor(Carrier);
		if (AActor* Ignored = Shell.IgnoredOwner.Get()) ShellTraceParams.AddIgnoredActor(Ignored);

		FHitResult Hit;
		if (Shell.BounceCount < 3 && World->LineTraceSingleByChannel(Hit, Shell.Position, NextPos, ECC_Visibility, ShellTraceParams))
		{
			Shell.Position = Hit.ImpactPoint + Hit.ImpactNormal * 1.2f;
			Shell.Velocity = FMath::GetReflectionVector(Shell.Velocity, Hit.ImpactNormal) * 0.42f;
			Shell.AngularVelocity *= 0.6f;
			if (Shell.BounceCount < 2)
			{
				const float BounceVol = (Shell.BounceCount == 0) ? 1.0f : 0.52f;
				UCCB_ProceduralFeelAudioBank::PlayShellBounce3D(World, Shell.Position, Shell.SourceProfile.Get(), BounceVol);
			}
			++Shell.BounceCount;
		}
		else
		{
			Shell.Position = NextPos;
		}

		Shell.Rotation += Shell.AngularVelocity * SafeDt;
		if (UStaticMeshComponent* MeshComp = Shell.MeshComp.Get()) MeshComp->SetWorldLocationAndRotation(Shell.Position, Shell.Rotation);
	}

	for (FPooledImpactSpark& Spark : SparkPool)
	{
		if (!Spark.bActive) continue;
		Spark.Elapsed += SafeDt;
		if (Spark.Elapsed >= Spark.Duration)
		{
			Spark.bActive = false;
			ActiveVFXCount = FMath::Max(ActiveVFXCount - 1, 0);
			if (UStaticMeshComponent* MeshComp = Spark.MeshComp.Get()) MeshComp->SetVisibility(false);
			continue;
		}
		Spark.Velocity.Z -= 760.0f * SafeDt;
		Spark.Position += Spark.Velocity * SafeDt;
		const float Rem = 1.0f - (Spark.Elapsed / Spark.Duration);
		if (UStaticMeshComponent* MeshComp = Spark.MeshComp.Get())
		{
			MeshComp->SetWorldLocation(Spark.Position);
			if (!Spark.Velocity.IsNearlyZero())
			{
				MeshComp->SetWorldRotation(FRotationMatrix::MakeFromZ(Spark.Velocity.GetSafeNormal()).ToQuat());
			}
			const float S = Spark.BaseScale * Rem;
			MeshComp->SetWorldScale3D(FVector(S * 0.4f, S * 0.4f, S * 2.0f));
		}
	}

	for (FPooledBulletDecal& Decal : DecalPool)
	{
		if (!Decal.bActive) continue;
		Decal.Elapsed += SafeDt;
		if (Decal.Elapsed >= Decal.Lifetime)
		{
			Decal.bActive = false;
			ActiveVFXCount = FMath::Max(ActiveVFXCount - 1, 0);
			if (UDecalComponent* DecalComp = Decal.DecalComp.Get()) DecalComp->SetVisibility(false);
		}
	}
}

int32 UCCB_BallisticVFXSubsystem::GetActiveTracerCount() const
{
	int32 Count = 0;
	for (const FPooledTracer& T : TracerPool) if (T.bActive) ++Count;
	return Count;
}

int32 UCCB_BallisticVFXSubsystem::GetActiveShellCount() const
{
	int32 Count = 0;
	for (const FPooledShellCasing& S : ShellPool) if (S.bActive) ++Count;
	return Count;
}

int32 UCCB_BallisticVFXSubsystem::GetActiveMuzzleLightCount() const
{
	int32 Count = 0;
	for (const FPooledMuzzleLight& L : LightPool) if (L.bActive) ++Count;
	return Count;
}
