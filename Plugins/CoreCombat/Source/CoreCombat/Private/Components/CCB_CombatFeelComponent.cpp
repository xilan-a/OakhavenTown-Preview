// Copyright Cooker Game. All Rights Reserved.

#include "Components/CCB_CombatFeelComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Audio/CCB_ProceduralFeelAudioBank.h"
#include "Camera/CameraComponent.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/CCB_SuppressionComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/CCB_WeaponArchetype.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Solvers/CCB_FeelSolver.h"
#include "Subsystems/CCB_BallisticVFXSubsystem.h"
#include "TimerManager.h"
#include "Types/CCB_Tags.h"

namespace
{
	/** True only for a Pawn controlled by a local human APlayerController (excludes AIController on ListenServer/Standalone and remote clients). */
	bool CCB_Feel_IsLocalPlayerPawn(const APawn* Pawn)
	{
		if (!Pawn) return false;
		const APlayerController* PC = Cast<APlayerController>(Pawn->GetController());
		return PC && PC->IsLocalController();
	}
}

UCCB_CombatFeelComponent::UCCB_CombatFeelComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	SetIsReplicatedByDefault(false);
}

void UCCB_CombatFeelComponent::BeginPlay()
{
	Super::BeginPlay();
	DiscoverOwnerComponents();
}

void UCCB_CombatFeelComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	RestoreMeleeHitStop();
	RestoreCameraBaseline();
	RestoreWeaponMeshTransform();
	RestoreWeaponHeatMaterial();

	if (UCCB_CombatComponent* Combat = CachedCombatComp.Get())
	{
		if (CosmeticShotHandle.IsValid())
		{
			Combat->OnCosmeticShotFired.Remove(CosmeticShotHandle);
			CosmeticShotHandle.Reset();
		}
		Combat->OnAttackImpact.RemoveDynamic(this, &UCCB_CombatFeelComponent::HandleAttackImpact);
		Combat->OnDryFireTriggered.RemoveDynamic(this, &UCCB_CombatFeelComponent::HandleDryFire);
		Combat->OnFireModeSwitched.RemoveDynamic(this, &UCCB_CombatFeelComponent::HandleFireModeSwitched);
		Combat->OnWeaponChanged.RemoveDynamic(this, &UCCB_CombatFeelComponent::HandleWeaponChanged);
		Combat->OnWeaponActionStateChanged.RemoveDynamic(this, &UCCB_CombatFeelComponent::HandleWeaponActionStateChanged);
	}
	if (UCCB_SuppressionComponent* Supp = CachedSuppressionComp.Get())
	{
		Supp->OnSuppressionChanged.RemoveDynamic(this, &UCCB_CombatFeelComponent::HandleSuppressionChanged);
	}
	Super::EndPlay(EndPlayReason);
}

void UCCB_CombatFeelComponent::CaptureCameraBaseline(UCameraComponent* Cam)
{
	if (!Cam || bHasCapturedCameraBaseline) return;
	CameraBaseRelativeLocation = Cam->GetRelativeLocation();
	CameraBaseRelativeRotation = Cam->GetRelativeRotation();
	BaselinePostProcessBlendWeight = Cam->PostProcessBlendWeight;
	bBaselineOverride_VignetteIntensity = Cam->PostProcessSettings.bOverride_VignetteIntensity;
	BaselineVignetteIntensity = Cam->PostProcessSettings.VignetteIntensity;
	bBaselineOverride_SceneFringeIntensity = Cam->PostProcessSettings.bOverride_SceneFringeIntensity;
	BaselineSceneFringeIntensity = Cam->PostProcessSettings.SceneFringeIntensity;
	bBaselineOverride_ChromaticAberrationStartOffset = Cam->PostProcessSettings.bOverride_ChromaticAberrationStartOffset;
	BaselineChromaticAberrationStartOffset = Cam->PostProcessSettings.ChromaticAberrationStartOffset;
	bBaselineOverride_ColorSaturation = Cam->PostProcessSettings.bOverride_ColorSaturation;
	BaselineColorSaturation = Cam->PostProcessSettings.ColorSaturation;
	bBaselineOverride_SceneColorTint = Cam->PostProcessSettings.bOverride_SceneColorTint;
	BaselineSceneColorTint = Cam->PostProcessSettings.SceneColorTint;
	SmoothedBaseFOV = Cam->FieldOfView;
	bHasInitializedSmoothedBaseFOV = true;
	bHasCapturedCameraBaseline = true;
}

void UCCB_CombatFeelComponent::RestoreCameraPostProcess()
{
	UCameraComponent* Cam = CachedCamera.Get();
	if (!Cam || !bHasCapturedCameraBaseline) return;
	Cam->PostProcessBlendWeight = BaselinePostProcessBlendWeight;
	Cam->PostProcessSettings.bOverride_VignetteIntensity = bBaselineOverride_VignetteIntensity;
	Cam->PostProcessSettings.VignetteIntensity = BaselineVignetteIntensity;
	Cam->PostProcessSettings.bOverride_SceneFringeIntensity = bBaselineOverride_SceneFringeIntensity;
	Cam->PostProcessSettings.SceneFringeIntensity = BaselineSceneFringeIntensity;
	Cam->PostProcessSettings.bOverride_ChromaticAberrationStartOffset = bBaselineOverride_ChromaticAberrationStartOffset;
	Cam->PostProcessSettings.ChromaticAberrationStartOffset = BaselineChromaticAberrationStartOffset;
	Cam->PostProcessSettings.bOverride_ColorSaturation = bBaselineOverride_ColorSaturation;
	Cam->PostProcessSettings.ColorSaturation = BaselineColorSaturation;
	Cam->PostProcessSettings.bOverride_SceneColorTint = bBaselineOverride_SceneColorTint;
	Cam->PostProcessSettings.SceneColorTint = BaselineSceneColorTint;
}

void UCCB_CombatFeelComponent::RestoreCameraBaseline()
{
	RestoreCameraPostProcess();
	if (UCameraComponent* Cam = CachedCamera.Get())
	{
		if (bHasCapturedCameraBaseline)
		{
			Cam->SetRelativeLocationAndRotation(CameraBaseRelativeLocation, CameraBaseRelativeRotation);
		}
	}
	if (USpringArmComponent* Boom = CachedSpringArm.Get())
	{
		if (bHasCapturedSpringArmBaseline)
		{
			Boom->bDoCollisionTest = BaselineSpringArmDoCollisionTest;
		}
	}
}

void UCCB_CombatFeelComponent::RestoreWeaponMeshTransform()
{
	if (UMeshComponent* PrevMesh = LastAppliedWeaponMesh.Get())
	{
		if (bHasCachedWeaponBaseTransform)
		{
			PrevMesh->SetRelativeLocationAndRotation(WeaponBaseRelativeLocation, WeaponBaseRelativeRotation);
		}
	}
	bHasCachedWeaponBaseTransform = false;
	LastAppliedWeaponMesh.Reset();
}

void UCCB_CombatFeelComponent::RestoreWeaponHeatMaterial()
{
	if (UMeshComponent* BoundMesh = WeaponHeatBoundMesh.Get())
	{
		if (bHasSavedOriginalWeaponMaterial)
		{
			BoundMesh->SetMaterial(0, OriginalWeaponSlot0Material);
		}
	}
	WeaponHeatBoundMesh.Reset();
	WeaponHeatMID = nullptr;
	OriginalWeaponSlot0Material = nullptr;
	bHasSavedOriginalWeaponMaterial = false;
	OverheatSmokeAccum = 0.0f;
}

void UCCB_CombatFeelComponent::DiscoverOwnerComponents()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;

	++ComponentDiscoveryAttempts;

	if (!CachedCombatComp.IsValid())
	{
		if (UCCB_CombatComponent* Combat = Owner->FindComponentByClass<UCCB_CombatComponent>())
		{
			CachedCombatComp = Combat;
			if (!CosmeticShotHandle.IsValid())
			{
				CosmeticShotHandle = Combat->OnCosmeticShotFired.AddUObject(this, &UCCB_CombatFeelComponent::HandleCosmeticShotFired);
			}
			Combat->OnAttackImpact.AddUniqueDynamic(this, &UCCB_CombatFeelComponent::HandleAttackImpact);
			Combat->OnDryFireTriggered.AddUniqueDynamic(this, &UCCB_CombatFeelComponent::HandleDryFire);
			Combat->OnFireModeSwitched.AddUniqueDynamic(this, &UCCB_CombatFeelComponent::HandleFireModeSwitched);
			Combat->OnWeaponChanged.AddUniqueDynamic(this, &UCCB_CombatFeelComponent::HandleWeaponChanged);
			Combat->OnWeaponActionStateChanged.AddUniqueDynamic(this, &UCCB_CombatFeelComponent::HandleWeaponActionStateChanged);
		}
	}

	if (!CachedSuppressionComp.IsValid())
	{
		if (UCCB_SuppressionComponent* Supp = Owner->FindComponentByClass<UCCB_SuppressionComponent>())
		{
			CachedSuppressionComp = Supp;
			Supp->OnSuppressionChanged.AddUniqueDynamic(this, &UCCB_CombatFeelComponent::HandleSuppressionChanged);
		}
	}

	if (!CachedSpringArm.IsValid())
	{
		if (USpringArmComponent* Boom = Owner->FindComponentByClass<USpringArmComponent>())
		{
			CachedSpringArm = Boom;
			if (!bHasCapturedSpringArmBaseline)
			{
				BaselineSpringArmDoCollisionTest = Boom->bDoCollisionTest;
				bHasCapturedSpringArmBaseline = true;
			}
		}
	}
	if (!CachedCamera.IsValid())
	{
		if (UCameraComponent* Cam = Owner->FindComponentByClass<UCameraComponent>())
		{
			CachedCamera = Cam;
			CaptureCameraBaseline(Cam);
		}
	}
}

UMeshComponent* UCCB_CombatFeelComponent::ResolveActiveWeaponMesh() const
{
	const AActor* Owner = GetOwner();
	if (!Owner) return nullptr;

	const USkeletalMeshComponent* VisualBodyMesh = CCB_ResolveVisualSkeletalMesh(Owner);
	const USkeletalMeshComponent* CharBodyMesh = Cast<ACharacter>(Owner) ? Cast<ACharacter>(Owner)->GetMesh() : nullptr;

	auto HasAssignedMeshAsset = [](const UMeshComponent* Mesh) -> bool
	{
		if (const USkeletalMeshComponent* Sk = Cast<USkeletalMeshComponent>(Mesh))
		{
			return Sk->GetSkeletalMeshAsset() != nullptr;
		}
		if (const UStaticMeshComponent* St = Cast<UStaticMeshComponent>(Mesh))
		{
			return St->GetStaticMesh() != nullptr;
		}
		return false;
	};

	auto HasWeaponTag = [](const UMeshComponent* Mesh) -> bool
	{
		return Mesh->ComponentHasTag(TEXT("WeaponPresentation"))
			|| Mesh->ComponentHasTag(TEXT("CookerHeldItemVisual"));
	};

	TInlineComponentArray<UMeshComponent*> Meshes;
	Owner->GetComponents(Meshes, true);

	UMeshComponent* NamedMatch = nullptr;
	UMeshComponent* FallbackMesh = nullptr;
	for (UMeshComponent* Mesh : Meshes)
	{
		if (!IsValid(Mesh) || Mesh == VisualBodyMesh || Mesh == CharBodyMesh || !Mesh->IsVisible()) continue;
		if (!HasAssignedMeshAsset(Mesh)) continue;

		if (HasWeaponTag(Mesh)) return Mesh;
		if (!NamedMatch && Mesh->GetName().Contains(TEXT("Weapon"))) NamedMatch = Mesh;
		if (!FallbackMesh && ((VisualBodyMesh && Mesh->GetAttachParent() == VisualBodyMesh)
			|| (CharBodyMesh && Mesh->GetAttachParent() == CharBodyMesh)))
		{
			FallbackMesh = Mesh;
		}
	}

	// Include mesh components on attached child actors (e.g. NI-spawned held item visual actors)
	TArray<AActor*> AttachedActors;
	Owner->GetAttachedActors(AttachedActors, true, true);
	for (const AActor* AttachedActor : AttachedActors)
	{
		if (!IsValid(AttachedActor)) continue;
		const bool bActorHasWeaponTag = AttachedActor->ActorHasTag(TEXT("WeaponPresentation"))
			|| AttachedActor->ActorHasTag(TEXT("CookerHeldItemVisual"));

		TInlineComponentArray<UMeshComponent*> ChildMeshes;
		AttachedActor->GetComponents(ChildMeshes, true);
		for (UMeshComponent* Mesh : ChildMeshes)
		{
			if (!IsValid(Mesh) || !Mesh->IsVisible() || !HasAssignedMeshAsset(Mesh)) continue;
			if (HasWeaponTag(Mesh) || bActorHasWeaponTag) return Mesh;
			if (!NamedMatch && Mesh->GetName().Contains(TEXT("Weapon"))) NamedMatch = Mesh;
			if (!FallbackMesh) FallbackMesh = Mesh;
		}
	}

	return NamedMatch ? NamedMatch : FallbackMesh;
}

const UCCB_FeelProfile* UCCB_CombatFeelComponent::ResolveActiveFeelProfile() const
{
	if (const UCCB_CombatComponent* Combat = CachedCombatComp.Get())
	{
		if (const UCCB_WeaponDefinition* Weapon = Combat->GetWeaponDefinition())
		{
			return Weapon->GetResolvedFeelProfile();
		}
	}
	return UCCB_FeelProfile::GetFallbackProfileForTag(FGameplayTag());
}

void UCCB_CombatFeelComponent::ResolveWeaponMuzzleAndEjection(
	FVector& OutMuzzleLoc, FRotator& OutMuzzleRot, FVector& OutEjectionLoc) const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		OutMuzzleLoc = FVector::ZeroVector;
		OutMuzzleRot = FRotator::ZeroRotator;
		OutEjectionLoc = FVector::ZeroVector;
		return;
	}

	const APawn* OwnerPawn = Cast<APawn>(Owner);
	OutMuzzleRot = OwnerPawn ? OwnerPawn->GetBaseAimRotation() : Owner->GetActorRotation();
	if (const UCameraComponent* Cam = CachedCamera.Get())
	{
		if (CCB_Feel_IsLocalPlayerPawn(OwnerPawn)) OutMuzzleRot = Cam->GetComponentRotation();
	}

	if (const UMeshComponent* WeaponMesh = ResolveActiveWeaponMesh())
	{
		static const FName MuzzleSocketCandidates[] = {
			TEXT("Muzzle"), TEXT("MuzzleFlash"), TEXT("MuzzleSocket"), TEXT("b_gun_muzzleflash"), TEXT("muzzle")
		};
		static const FName EjectSocketCandidates[] = {
			TEXT("AmmoEject"), TEXT("ShellEject"), TEXT("EjectionPort"), TEXT("b_gun_shelleject")
		};

		bool bFoundMuzzle = false;
		for (const FName& Sock : MuzzleSocketCandidates)
		{
			if (WeaponMesh->DoesSocketExist(Sock))
			{
				OutMuzzleLoc = WeaponMesh->GetSocketLocation(Sock);
				bFoundMuzzle = true;
				break;
			}
		}
		if (!bFoundMuzzle)
		{
			const FVector AimForward = OutMuzzleRot.Vector();
			OutMuzzleLoc = WeaponMesh->Bounds.Origin + AimForward * FMath::Clamp(WeaponMesh->Bounds.SphereRadius * 0.85f, 18.0f, 68.0f);
		}

		bool bFoundEject = false;
		for (const FName& Sock : EjectSocketCandidates)
		{
			if (WeaponMesh->DoesSocketExist(Sock))
			{
				OutEjectionLoc = WeaponMesh->GetSocketLocation(Sock);
				bFoundEject = true;
				break;
			}
		}
		if (!bFoundEject)
		{
			const FQuat AimQ = OutMuzzleRot.Quaternion();
			OutEjectionLoc = OutMuzzleLoc - AimQ.GetForwardVector() * 26.0f + AimQ.GetRightVector() * 5.0f + AimQ.GetUpVector() * 3.0f;
		}
		return;
	}

	const FQuat Basis = OutMuzzleRot.Quaternion();
	OutMuzzleLoc = Owner->GetActorLocation() + FVector(0.0f, 0.0f, 56.0f)
		+ Basis.GetForwardVector() * 48.0f + Basis.GetRightVector() * (22.0f * SmoothedShoulderSign);
	OutEjectionLoc = OutMuzzleLoc - Basis.GetForwardVector() * 24.0f + Basis.GetRightVector() * 6.0f;
}

void UCCB_CombatFeelComponent::ToggleShoulderSide()
{
	TargetShoulderSign = (TargetShoulderSign >= 0.0f) ? -1.0f : 1.0f;
}

void UCCB_CombatFeelComponent::SetFirstPersonViewMode(bool bInFirstPerson)
{
	bFirstPersonMode = bInFirstPerson;
}

void UCCB_CombatFeelComponent::SetVitalsNormalized(float InHealthPct, float InShieldPct)
{
	CachedHealthPct = FMath::Clamp(InHealthPct, 0.0f, 1.0f);
	CachedShieldPct = FMath::Clamp(InShieldPct, 0.0f, 1.0f);
}

void UCCB_CombatFeelComponent::SetWeaponHeatNormalized(float InHeatAlpha, bool bInOverheated)
{
	CurrentHeatNormalized = FMath::Clamp(InHeatAlpha, 0.0f, 1.0f);
	bWeaponOverheated = bInOverheated;
}

float UCCB_CombatFeelComponent::ComputeDamageAzimuthDegrees(
	const FVector& ViewerLocation, const FRotator& ViewerRotation, const FVector& DamageOrigin)
{
	FVector ToSource2D = (DamageOrigin - ViewerLocation);
	ToSource2D.Z = 0.0f;
	if (!ToSource2D.Normalize()) return 0.0f;

	const FRotator YawOnly(0.0f, ViewerRotation.Yaw, 0.0f);
	const FVector Forward2D = FRotationMatrix(YawOnly).GetUnitAxis(EAxis::X);
	const FVector Right2D = FRotationMatrix(YawOnly).GetUnitAxis(EAxis::Y);

	const float ForwardDot = FVector::DotProduct(Forward2D, ToSource2D);
	const float RightDot = FVector::DotProduct(Right2D, ToSource2D);
	return FMath::RadiansToDegrees(FMath::Atan2(RightDot, ForwardDot));
}

void UCCB_CombatFeelComponent::NotifyIncomingDamage(
	float DamageAmount, FVector WorldDamageOrigin, bool bArmorHit, bool bShieldBroken)
{
	if (DamageAmount <= 0.0f) return;

	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	const AActor* Owner = GetOwner();
	const APawn* OwnerPawn = Cast<APawn>(Owner);
	if (OwnerPawn && !CCB_Feel_IsLocalPlayerPawn(OwnerPawn)) return;

	const float Norm = FMath::Clamp(DamageAmount / 45.0f, 0.25f, 1.0f);
	IncomingDamageFlash = FMath::Clamp(IncomingDamageFlash + Norm * 0.65f, 0.0f, 1.0f);
	ShotChromaticPulse = FMath::Clamp(ShotChromaticPulse + Norm * 0.85f, 0.0f, 2.2f);
	if (bShieldBroken) ShieldBreakFlash = 1.0f;

	const float RollSign = FMath::RandBool() ? 1.0f : -1.0f;
	FCCB_CameraImpulseData Flinch;
	Flinch.LocalTranslation = FVector(-1.8f * Norm, FMath::FRandRange(-0.9f, 0.9f), -1.1f * Norm);
	Flinch.LocalRotation = FRotator(1.35f * Norm, FMath::FRandRange(-0.8f, 0.8f), (bShieldBroken ? 2.4f : 1.15f) * Norm * RollSign);
	Flinch.FieldOfViewKickDegrees = bShieldBroken ? 2.2f : 0.85f * Norm;
	Flinch.FrequencyHz = 16.0f;
	Flinch.DampingRatio = 0.52f;
	ReceiveCombatCameraImpulse_Implementation(Flinch);

	if (bShieldBroken)
	{
		UCCB_ProceduralFeelAudioBank::PlayHitConfirmation2D(this, ECCB_HitFeedbackTier::ArmorBroken, ResolveActiveFeelProfile());
	}

	if (Owner && !WorldDamageOrigin.IsNearlyZero())
	{
		const FRotator ViewRot = CachedCamera.IsValid() ? CachedCamera->GetComponentRotation() : Owner->GetActorRotation();
		const float NewAzimuth = ComputeDamageAzimuthDegrees(Owner->GetActorLocation(), ViewRot, WorldDamageOrigin);

		for (FCCB_DirectionalDamageEntry& Existing : ActiveDamageIndicators)
		{
			const float ExistingAzimuth = ComputeDamageAzimuthDegrees(Owner->GetActorLocation(), ViewRot, Existing.WorldOrigin);
			if (FMath::Abs(FMath::FindDeltaAngleDegrees(NewAzimuth, ExistingAzimuth)) <= 18.0f)
			{
				Existing.WorldOrigin = WorldDamageOrigin;
				Existing.NormalizedIntensity = FMath::Max(Existing.NormalizedIntensity, Norm);
				Existing.ElapsedSeconds = 0.0f;
				Existing.bArmorAbsorbed = bArmorHit;
				Existing.bShieldBroken = Existing.bShieldBroken || bShieldBroken;
				return;
			}
		}

		if (ActiveDamageIndicators.Num() >= 6) ActiveDamageIndicators.RemoveAt(0);

		FCCB_DirectionalDamageEntry Entry;
		Entry.WorldOrigin = WorldDamageOrigin;
		Entry.NormalizedIntensity = Norm;
		Entry.DurationSeconds = bShieldBroken ? 2.2f : 1.65f;
		Entry.bArmorAbsorbed = bArmorHit;
		Entry.bShieldBroken = bShieldBroken;
		ActiveDamageIndicators.Add(Entry);
	}
}

void UCCB_CombatFeelComponent::ReceiveCombatCameraImpulse_Implementation(const FCCB_CameraImpulseData& Impulse)
{
	UWorld* World = GetWorld();
	if (World && World->GetNetMode() == NM_DedicatedServer) return;

	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (OwnerPawn && !CCB_Feel_IsLocalPlayerPawn(OwnerPawn)) return;

	const FCCB_PresentationAndFeelFeatureConfig& GlobalCfg = UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel;
	if (!GlobalCfg.bEnableCameraShakeAndKick) return;

	const float Scale = FMath::Clamp(GlobalCfg.GlobalCameraShakeScale, 0.0f, 3.0f);
	if (Scale <= KINDA_SMALL_NUMBER) return;

	if (Impulse.FrequencyHz > 0.1f)
	{
		const float TargetFreq = FMath::Clamp(Impulse.FrequencyHz, 4.0f, 40.0f);
		const float TargetDamp = FMath::Clamp(Impulse.DampingRatio, 0.15f, 1.0f);
		if (SpringTranslation.IsNearlyZero(0.05f) && SpringRotationVec.IsNearlyZero(0.05f))
		{
			ActiveSpringFreqHz = TargetFreq;
			ActiveSpringDamping = TargetDamp;
		}
		else
		{
			ActiveSpringFreqHz = FMath::Lerp(ActiveSpringFreqHz, TargetFreq, 0.35f);
			ActiveSpringDamping = FMath::Lerp(ActiveSpringDamping, TargetDamp, 0.35f);
		}
	}

	const float Omega = 2.0f * UE_PI * ActiveSpringFreqHz;
	SpringTranslationVel += Impulse.LocalTranslation * (Omega * 0.58f * Scale);
	SpringRotationVel.X += Impulse.LocalRotation.Roll * (Omega * 0.65f * Scale);
	SpringRotationVel.Y += Impulse.LocalRotation.Pitch * (Omega * 0.55f * Scale);
	SpringRotationVel.Z += Impulse.LocalRotation.Yaw * (Omega * 0.55f * Scale);
	SpringFovVel += Impulse.FieldOfViewKickDegrees * (Omega * 0.62f * Scale);
}

void UCCB_CombatFeelComponent::HandleCosmeticShotFired(
	const FCCB_AttackContext& /*Context*/, const FCCB_AttackResult& Result, bool /*bIsLocalPredicted*/)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	++CosmeticShotCounter;

	const UCCB_CombatComponent* Combat = CachedCombatComp.Get();
	const UCCB_FeelProfile* Profile = ResolveActiveFeelProfile();
	const bool bAudioSuppressed = Combat ? Combat->IsMuzzleSuppressed() : false;
	const bool bFlashSuppressed = Combat ? Combat->ShouldSuppressMuzzleFlash() : false;
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	const bool bIsLocal = CCB_Feel_IsLocalPlayerPawn(OwnerPawn);

	FVector MuzzleLoc, EjectLoc;
	FRotator MuzzleRot;
	ResolveWeaponMuzzleAndEjection(MuzzleLoc, MuzzleRot, EjectLoc);

	UCCB_ProceduralFeelAudioBank::PlayWeaponFireAudio(this, MuzzleLoc, Profile, bAudioSuppressed, bIsLocal);

	if (UCCB_BallisticVFXSubsystem* VFX = UCCB_BallisticVFXSubsystem::Get(this))
	{
		VFX->TriggerWeaponMuzzleAndEjectionFX(MuzzleLoc, MuzzleRot, EjectLoc, Profile, bFlashSuppressed, GetOwner());

		if (Result.ValidatedHits.Num() > 1)
		{
			for (int32 i = 0; i < Result.ValidatedHits.Num(); ++i)
			{
				const FVector EndPt = Result.ValidatedHits[i].HitResult.ImpactPoint.IsNearlyZero()
					? (MuzzleLoc + FVector(Result.ShotDirection) * 4500.0f)
					: FVector(Result.ValidatedHits[i].HitResult.ImpactPoint);
				VFX->SpawnBulletTracer(MuzzleLoc, EndPt, CosmeticShotCounter + i, Profile);
			}
		}
		else
		{
			const FVector EndPt = Result.bHasImpact
				? FVector(Result.ImpactLocation)
				: (MuzzleLoc + FVector(Result.ShotDirection) * 8500.0f);
			VFX->SpawnBulletTracer(MuzzleLoc, EndPt, CosmeticShotCounter, Profile);
		}
	}

	if (bIsLocal && Profile)
	{
		const FCCB_ScreenFeelSettings& ScreenCfg = Profile->ScreenSettings;
		ShotChromaticPulse = FMath::Clamp(ShotChromaticPulse + ScreenCfg.PerShotChromaticPulse, 0.0f, 2.4f);
		ShotVignettePulse = FMath::Clamp(ShotVignettePulse + ScreenCfg.PerShotVignettePulse, 0.0f, 0.35f);

		const float MicroScale = ScreenCfg.PerShotMicroShakeScale * UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel.GlobalCameraShakeScale;
		if (MicroScale > 0.01f && UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel.bEnableCameraShakeAndKick)
		{
			SpringRotationVel.X += FMath::FRandRange(-18.0f, 18.0f) * MicroScale;
			SpringRotationVel.Y += FMath::FRandRange(8.0f, 22.0f) * MicroScale;
		}
	}
}

void UCCB_CombatFeelComponent::TriggerMeleeHitStop(const UCCB_FeelProfile* ProfileOverride)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	const UCCB_FeelProfile* Profile = ProfileOverride ? ProfileOverride : ResolveActiveFeelProfile();
	if (!Profile) return;

	const float ClampedDuration = UCCB_FeelSolver::GetClampedHitStopDuration(Profile->HitStopSettings);
	if (ClampedDuration <= KINDA_SMALL_NUMBER) return;

	USkeletalMeshComponent* VisualMesh = CCB_ResolveVisualSkeletalMesh(GetOwner());
	UAnimInstance* AnimInstance = VisualMesh ? VisualMesh->GetAnimInstance() : nullptr;
	if (!AnimInstance) return;

	UAnimMontage* ActiveMontage = AnimInstance->GetCurrentActiveMontage();
	if (!ActiveMontage) return;

	if (!bHitStopActive || HitStopMontage.Get() != ActiveMontage)
	{
		RestoreMeleeHitStop();
		const float CurrentRate = AnimInstance->Montage_GetPlayRate(ActiveMontage);
		HitStopSavedPlayRate = (CurrentRate > KINDA_SMALL_NUMBER) ? CurrentRate : 1.0f;
		HitStopAnimInstance = AnimInstance;
		HitStopMontage = ActiveMontage;
		bHitStopActive = true;
	}

	const float ClampedRateScale = FMath::Clamp(Profile->HitStopSettings.PlayRateScale, 0.01f, 1.0f);
	AnimInstance->Montage_SetPlayRate(ActiveMontage, HitStopSavedPlayRate * ClampedRateScale);

	World->GetTimerManager().ClearTimer(HitStopRestoreTimerHandle);
	World->GetTimerManager().SetTimer(
		HitStopRestoreTimerHandle,
		this,
		&UCCB_CombatFeelComponent::RestoreMeleeHitStop,
		ClampedDuration,
		false);
}

void UCCB_CombatFeelComponent::RestoreMeleeHitStop()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HitStopRestoreTimerHandle);
	}
	if (!bHitStopActive) return;

	UAnimInstance* AnimInstance = HitStopAnimInstance.Get();
	UAnimMontage* Montage = HitStopMontage.Get();
	if (AnimInstance && Montage && AnimInstance->Montage_IsPlaying(Montage))
	{
		AnimInstance->Montage_SetPlayRate(Montage, HitStopSavedPlayRate);
	}

	bHitStopActive = false;
	HitStopSavedPlayRate = 1.0f;
	HitStopAnimInstance.Reset();
	HitStopMontage.Reset();
}

void UCCB_CombatFeelComponent::NotifyGuardFeedback(bool bPerfectParry, bool bGuardBroken)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	const AActor* Owner = GetOwner();
	if (!IsValid(Owner)) return;

	const UCCB_FeelProfile* Profile = ResolveActiveFeelProfile();
	FVector EffectLoc, EjectLoc;
	FRotator EffectRot;
	ResolveWeaponMuzzleAndEjection(EffectLoc, EffectRot, EjectLoc);

	if (UCCB_BallisticVFXSubsystem* VFX = UCCB_BallisticVFXSubsystem::Get(this))
	{
		const FVector ForwardNorm = Owner->GetActorForwardVector().GetSafeNormal();
		VFX->SpawnImpactFX(EffectLoc, ForwardNorm.IsNearlyZero() ? FVector::ForwardVector : ForwardNorm,
			0, true, /*bArmorHit=*/true, /*bCriticalHit=*/bPerfectParry, Profile);
	}

	if (bPerfectParry)
	{
		TriggerMeleeHitStop(Profile);
	}

	if (const APawn* OwnerPawn = Cast<APawn>(Owner); CCB_Feel_IsLocalPlayerPawn(OwnerPawn))
	{
		FCCB_CameraImpulseData Impulse;
		if (bGuardBroken)
		{
			Impulse.LocalTranslation = FVector(-6.0f, 0.0f, -2.5f);
			Impulse.LocalRotation = FRotator(-3.5f, FMath::FRandRange(-2.5f, 2.5f), FMath::FRandRange(-3.0f, 3.0f));
			Impulse.DurationSeconds = 0.22f;
			Impulse.FrequencyHz = 12.0f;
			Impulse.DampingRatio = 0.45f;
			ShieldBreakFlash = FMath::Max(ShieldBreakFlash, 0.85f);
		}
		else if (bPerfectParry)
		{
			Impulse.LocalTranslation = FVector(3.5f, 0.0f, 1.0f);
			Impulse.LocalRotation = FRotator(1.8f, 0.0f, FMath::FRandRange(-1.5f, 1.5f));
			Impulse.FieldOfViewKickDegrees = 1.5f;
			Impulse.DurationSeconds = 0.14f;
			Impulse.FrequencyHz = 22.0f;
			Impulse.DampingRatio = 0.65f;
			ShotChromaticPulse = FMath::Max(ShotChromaticPulse, 0.35f);
		}
		else
		{
			Impulse.LocalTranslation = FVector(-3.0f, 0.0f, -0.8f);
			Impulse.LocalRotation = FRotator(-1.2f, FMath::FRandRange(-0.8f, 0.8f), FMath::FRandRange(-1.0f, 1.0f));
			Impulse.DurationSeconds = 0.12f;
			Impulse.FrequencyHz = 18.0f;
			Impulse.DampingRatio = 0.6f;
		}
		ReceiveCombatCameraImpulse_Implementation(Impulse);
	}
}

void UCCB_CombatFeelComponent::HandleAttackImpact(const FCCB_AttackResult& Result)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	const UCCB_FeelProfile* Profile = ResolveActiveFeelProfile();
	if (UCCB_BallisticVFXSubsystem* VFX = UCCB_BallisticVFXSubsystem::Get(this))
	{
		if (Result.ValidatedHits.Num() > 0)
		{
			for (const FCCB_ValidatedHit& Hit : Result.ValidatedHits)
			{
				const FVector Loc = Hit.HitResult.ImpactPoint.IsNearlyZero() ? FVector(Result.ImpactLocation) : FVector(Hit.HitResult.ImpactPoint);
				const FVector Norm = Hit.HitResult.ImpactNormal.IsNearlyZero() ? FVector(Result.ImpactNormal) : FVector(Hit.HitResult.ImpactNormal);
				const bool bCharHit = Hit.HitRegionTag.IsValid() || Hit.bCriticalHit || Hit.bArmorHit || Hit.bKilledTarget || (Cast<APawn>(Hit.TargetActor) != nullptr);
				VFX->SpawnImpactFX(Loc, Norm, Result.PrimarySurfaceType, bCharHit, Hit.bArmorHit || Hit.bShieldBroken, Hit.bCriticalHit, Profile);
			}
		}
		else if (Result.bHasImpact)
		{
			VFX->SpawnImpactFX(
				FVector(Result.ImpactLocation), FVector(Result.ImpactNormal),
				Result.PrimarySurfaceType, Result.bAnyCharacterHit,
				Result.bAnyArmorHit || Result.bAnyShieldBroken, Result.bAnyHeadshot, Profile);
		}
	}

	// 近战命中确认时施加 R19 帧停顿（仅减缓视觉骨骼蒙太奇速率，时长 <= 0.08s）
	const bool bConfirmedTargetHit = Result.bAnyCharacterHit || Result.bAnyArmorHit
		|| Result.bAnyHeadshot || Result.bAnyKilledTarget || (Result.ValidatedHits.Num() > 0);
	if (bConfirmedTargetHit)
	{
		bool bIsMeleeWeapon = false;
		if (const UCCB_CombatComponent* Combat = CachedCombatComp.Get())
		{
			if (const UCCB_WeaponDefinition* Weapon = Combat->GetWeaponDefinition())
			{
				bIsMeleeWeapon = Weapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_Melee)
					|| Weapon->MeleeComboGraph.HasValidGraph()
					|| (Weapon->Archetype && Weapon->Archetype->WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_Melee));
			}
		}
		if (bIsMeleeWeapon) TriggerMeleeHitStop(Profile);
	}
}

void UCCB_CombatFeelComponent::HandleDryFire()
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	FVector MuzzleLoc, EjectLoc;
	FRotator MuzzleRot;
	ResolveWeaponMuzzleAndEjection(MuzzleLoc, MuzzleRot, EjectLoc);
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	UCCB_ProceduralFeelAudioBank::PlayTacticalFoley(
		this, MuzzleLoc, ECCB_TacticalFoleyType::DryFireClick,
		ResolveActiveFeelProfile(), CCB_Feel_IsLocalPlayerPawn(OwnerPawn));
}

void UCCB_CombatFeelComponent::HandleFireModeSwitched(FGameplayTag /*NewFireModeTag*/)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	FVector MuzzleLoc, EjectLoc;
	FRotator MuzzleRot;
	ResolveWeaponMuzzleAndEjection(MuzzleLoc, MuzzleRot, EjectLoc);
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	UCCB_ProceduralFeelAudioBank::PlayTacticalFoley(
		this, MuzzleLoc, ECCB_TacticalFoleyType::FireModeClick,
		ResolveActiveFeelProfile(), CCB_Feel_IsLocalPlayerPawn(OwnerPawn));
}

void UCCB_CombatFeelComponent::HandleWeaponChanged(UCCB_WeaponDefinition* /*NewWeapon*/)
{
	RestoreMeleeHitStop();
	RestoreWeaponMeshTransform();
	RestoreWeaponHeatMaterial();

	bReloadFoleyActive = false;
	LocalReloadElapsedSeconds = 0.0f;
	bPlayedMagOutThisReload = false;
	bPlayedMagInThisReload = false;
	bPlayedBoltRackThisReload = false;
	bPerRoundStartComplete = false;
	bPlayedPerRoundEndThisReload = false;
	PerRoundShellTimer = 0.0f;
}

void UCCB_CombatFeelComponent::HandleWeaponActionStateChanged(ECCB_WeaponActionState NewState)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	if (NewState == ECCB_WeaponActionState::Reloading)
	{
		bReloadFoleyActive = true;
		LocalReloadElapsedSeconds = 0.0f;
		bPlayedMagOutThisReload = false;
		bPlayedMagInThisReload = false;
		bPlayedBoltRackThisReload = false;
		bPerRoundStartComplete = false;
		bPlayedPerRoundEndThisReload = false;
		PerRoundShellTimer = 0.0f;

		LocalReloadEstimatedDuration = 2.0f;
		if (const UCCB_CombatComponent* Combat = CachedCombatComp.Get())
		{
			const FCCB_WeaponHandlingConfiguration& Handling = Combat->GetResolvedHandlingConfiguration();
			const bool bLikelyEmpty = Combat->GetPredictedAvailableAmmo() == 0;
			const float RawDuration = bLikelyEmpty ? Handling.EmptyReloadSeconds : Handling.TacticalReloadSeconds;
			LocalReloadEstimatedDuration = FMath::Max(RawDuration, 0.25f);
		}
	}
	else if (NewState == ECCB_WeaponActionState::Cycling)
	{
		bReloadFoleyActive = false;
		FVector MuzzleLoc, EjectLoc;
		FRotator MuzzleRot;
		ResolveWeaponMuzzleAndEjection(MuzzleLoc, MuzzleRot, EjectLoc);
		const APawn* OwnerPawn = Cast<APawn>(GetOwner());
		UCCB_ProceduralFeelAudioBank::PlayTacticalFoley(
			this, MuzzleLoc, ECCB_TacticalFoleyType::ReloadBoltRack,
			ResolveActiveFeelProfile(), CCB_Feel_IsLocalPlayerPawn(OwnerPawn));
	}
	else
	{
		if (bReloadFoleyActive && bPerRoundStartComplete && !bPlayedPerRoundEndThisReload)
		{
			const UCCB_CombatComponent* Combat = CachedCombatComp.Get();
			if (Combat && Combat->GetResolvedHandlingConfiguration().ReloadStyle == ECCB_ReloadStyle::PerRound
				&& Combat->GetResolvedHandlingConfiguration().ReloadEndSeconds > 0.01f)
			{
				bPlayedPerRoundEndThisReload = true;
				FVector MuzzleLoc, EjectLoc;
				FRotator MuzzleRot;
				ResolveWeaponMuzzleAndEjection(MuzzleLoc, MuzzleRot, EjectLoc);
				const APawn* OwnerPawn = Cast<APawn>(GetOwner());
				UCCB_ProceduralFeelAudioBank::PlayTacticalFoley(
					this, EjectLoc, ECCB_TacticalFoleyType::ReloadBoltRack,
					ResolveActiveFeelProfile(), CCB_Feel_IsLocalPlayerPawn(OwnerPawn));
			}
		}
		bReloadFoleyActive = false;
	}
}

void UCCB_CombatFeelComponent::HandleSuppressionChanged(float SuppressionAlpha, bool /*bSuppressed*/)
{
	const float Delta = SuppressionAlpha - CurrentSuppressionAlpha;
	CurrentSuppressionAlpha = FMath::Clamp(SuppressionAlpha, 0.0f, 1.0f);

	UWorld* World = GetWorld();
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (Delta > 0.06f && World && CCB_Feel_IsLocalPlayerPawn(OwnerPawn))
	{
		const float Now = World->GetTimeSeconds();
		if (Now - LastWhizTimestamp >= 0.14f)
		{
			LastWhizTimestamp = Now;
			const FVector SideOffset = OwnerPawn->GetActorRightVector() * (FMath::RandBool() ? 75.0f : -75.0f) + FVector(0.0f, 0.0f, 65.0f);
			UCCB_ProceduralFeelAudioBank::PlayBulletWhiz3D(this, OwnerPawn->GetActorLocation() + SideOffset, ResolveActiveFeelProfile());
		}
	}
}

void UCCB_CombatFeelComponent::TickComponent(
	float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (DeltaTime <= 0.0f) return;

	UWorld* World = GetWorld();
	if (World && World->GetNetMode() == NM_DedicatedServer) return;

	if (ComponentDiscoveryAttempts < 2 && (!CachedCombatComp.IsValid() || !CachedCamera.IsValid()))
	{
		DiscoverOwnerComponents();
	}

	const UCCB_FeelProfile* Profile = ResolveActiveFeelProfile();

	StepReloadAndAimFoley(DeltaTime, Profile);
	StepDamageIndicators(DeltaTime);

	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (OwnerPawn && !CCB_Feel_IsLocalPlayerPawn(OwnerPawn)) return;

	StepWeaponMeshKickAndHeat(DeltaTime, Profile);
	StepCameraSprings(DeltaTime, Profile);
	StepTPSCameraStanceAndFOV(DeltaTime, Profile);
	StepScreenPostProcess(DeltaTime, Profile);
}

void UCCB_CombatFeelComponent::StepCameraSprings(float DeltaTime, const UCCB_FeelProfile* Profile)
{
	const float SafeDt = FMath::Clamp(DeltaTime, 0.0f, 0.25f);
	const float Omega = 2.0f * UE_PI * FMath::Clamp(ActiveSpringFreqHz, 1.0f, 35.0f);
	const float Zeta = FMath::Clamp(ActiveSpringDamping, 0.1f, 2.0f);
	const float FovRecoverSpeed = Profile ? FMath::Clamp(Profile->ViewKickSettings.FovRecoverySpeed, 4.0f, 40.0f) : 14.0f;
	const float FovOmega = FMath::Max(Omega, FovRecoverSpeed * 2.0f);
	const float FovZeta = FMath::Clamp(Zeta + 0.15f, 0.25f, 1.0f);

	// Closed-form analytical damped springs (unconditionally stable across all frame rates including <20fps).
	CCB_Math::StepDampedSpring(SpringTranslation, SpringTranslationVel, Omega, Zeta, SafeDt);
	CCB_Math::StepDampedSpring(SpringRotationVec, SpringRotationVel, Omega, Zeta, SafeDt);
	CCB_Math::StepDampedSpring(SpringFovOffset, SpringFovVel, FovOmega, FovZeta, SafeDt);
	SpringFovOffset = FMath::Clamp(SpringFovOffset, -6.0f, 12.0f);
	SpringRotation = FRotator(SpringRotationVec.Y, SpringRotationVec.Z, SpringRotationVec.X);

	FVector StrideBobOffset = FVector::ZeroVector;
	FRotator StrideBobRot = FRotator::ZeroRotator;

	if (const ACharacter* Char = Cast<ACharacter>(GetOwner()))
	{
		const UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement();
		const bool bAirborne = MoveComp && MoveComp->IsFalling();
		if (bAirborne)
		{
			LastFallingSpeedZ = FMath::Min(LastFallingSpeedZ, Char->GetVelocity().Z);
		}
		else if (bWasAirborneLastFrame && LastFallingSpeedZ < -180.0f)
		{
			const float ImpactAlpha = FMath::Clamp((-LastFallingSpeedZ - 180.0f) / 680.0f, 0.15f, 1.25f);
			const float DipMag = Profile ? Profile->ViewKickSettings.LandingDipZ : 5.5f;
			LandingDipVelZ -= DipMag * ImpactAlpha * 16.0f;
			SpringRotationVel.Y -= ImpactAlpha * 18.0f;
			LastFallingSpeedZ = 0.0f;
		}
		bWasAirborneLastFrame = bAirborne;

		const float LandRec = Profile ? FMath::Clamp(Profile->ViewKickSettings.LandingRecoverySpeed, 4.0f, 30.0f) : 10.0f;
		CCB_Math::StepDampedSpring(LandingDipOffsetZ, LandingDipVelZ, LandRec * 1.8f, 0.85f, SafeDt);
		LandingDipOffsetZ = FMath::Clamp(LandingDipOffsetZ, -14.0f, 6.0f);

		const FCCB_PresentationAndFeelFeatureConfig& GlobalFeel = UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel;
		if (GlobalFeel.bEnableViewModelSwayAndBob && !bAirborne)
		{
			const float Speed2D = Char->GetVelocity().Size2D();
			if (Speed2D > 20.0f)
			{
				const bool bSprinting = CachedCombatComp.IsValid() && CachedCombatComp->IsOwnerSprinting();
				const float AimAlpha = CachedCombatComp.IsValid() ? CachedCombatComp->GetAimAlpha() : 0.0f;
				const float BobFreq = bSprinting ? 11.5f : 8.2f;
				WalkBobClock += SafeDt * BobFreq * FMath::Clamp(Speed2D / 450.0f, 0.35f, 1.45f);
				const float BobScale = FMath::Lerp(1.0f, 0.25f, AimAlpha) * GlobalFeel.GlobalViewModelSwayScale * (bSprinting ? 1.35f : 0.65f);
				StrideBobOffset.Z = FMath::Sin(WalkBobClock * 2.0f) * 0.65f * BobScale;
				StrideBobOffset.Y = FMath::Cos(WalkBobClock) * 0.42f * BobScale;
				StrideBobRot.Roll = FMath::Sin(WalkBobClock) * 0.22f * BobScale;
			}
		}
	}

	if (UCameraComponent* Cam = CachedCamera.Get())
	{
		CaptureCameraBaseline(Cam);
		const bool bShakeEnabled = UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel.bEnableCameraShakeAndKick;
		const FVector OffsetLoc = (bShakeEnabled ? SpringTranslation : FVector::ZeroVector)
			+ FVector(0.0f, 0.0f, LandingDipOffsetZ) + StrideBobOffset;
		const FRotator OffsetRot = (bShakeEnabled ? SpringRotation : FRotator::ZeroRotator) + StrideBobRot;
		const FVector FinalLocalLoc = CameraBaseRelativeLocation + CameraBaseRelativeRotation.RotateVector(OffsetLoc);
		const FRotator FinalLocalRot = (CameraBaseRelativeRotation.Quaternion() * OffsetRot.Quaternion()).Rotator();
		Cam->SetRelativeLocationAndRotation(FinalLocalLoc, FinalLocalRot);
	}
}

void UCCB_CombatFeelComponent::StepTPSCameraStanceAndFOV(float DeltaTime, const UCCB_FeelProfile* Profile)
{
	const UCCB_CombatComponent* Combat = CachedCombatComp.Get();
	const float AimAlpha = Combat ? Combat->GetAimAlpha() : 0.0f;
	const bool bSprinting = Combat && Combat->IsOwnerSprinting() && GetOwner() && GetOwner()->GetVelocity().Size2D() > 30.0f;
	const ACharacter* Char = Cast<ACharacter>(GetOwner());
	const bool bCrouched = Char && Char->bIsCrouched;

	const FCCB_TPSCameraStanceSettings DefaultTPS;
	const FCCB_TPSCameraStanceSettings& TPS = Profile ? Profile->TPSCameraSettings : DefaultTPS;
	const float InterpSpeed = FMath::Max(TPS.StanceTransitionInterpSpeed, 4.0f);

	SmoothedShoulderSign = FMath::FInterpTo(SmoothedShoulderSign, TargetShoulderSign, DeltaTime, 12.0f);

	if (bDriveTPSCameraStance)
	{
		if (USpringArmComponent* Boom = CachedSpringArm.Get())
		{
			if (!bHasCapturedSpringArmBaseline)
			{
				BaselineSpringArmDoCollisionTest = Boom->bDoCollisionTest;
				bHasCapturedSpringArmBaseline = true;
			}

			if (bFirstPersonMode)
			{
				Boom->bDoCollisionTest = false;
				Boom->TargetArmLength = FMath::FInterpTo(Boom->TargetArmLength, 0.0f, DeltaTime, 22.0f);
				const FVector Desired1POffset = bCrouched ? FirstPersonCrouchSocketOffset : FirstPersonStandSocketOffset;
				Boom->SocketOffset = FMath::VInterpTo(Boom->SocketOffset, Desired1POffset, DeltaTime, 22.0f);
			}
			else
			{
				Boom->bDoCollisionTest = BaselineSpringArmDoCollisionTest;
				float DesiredArm = FMath::Lerp(TPS.HipTargetArmLength, TPS.AimedTargetArmLength, AimAlpha);
				if (bSprinting && AimAlpha < 0.2f)
				{
					DesiredArm = FMath::Lerp(DesiredArm, TPS.SprintTargetArmLength, 1.0f - AimAlpha * 5.0f);
				}

				FVector DesiredSocket = FMath::Lerp(TPS.HipSocketOffset, TPS.AimedSocketOffset, AimAlpha);
				DesiredSocket.Y *= SmoothedShoulderSign;
				if (bCrouched) DesiredSocket += TPS.CrouchSocketOffsetDelta;

				Boom->TargetArmLength = FMath::FInterpTo(Boom->TargetArmLength, DesiredArm, DeltaTime, InterpSpeed);
				Boom->SocketOffset = FMath::VInterpTo(Boom->SocketOffset, DesiredSocket, DeltaTime, InterpSpeed);
			}
		}
	}

	if (bDriveCameraFieldOfView)
	{
		if (UCameraComponent* Cam = CachedCamera.Get())
		{
			CaptureCameraBaseline(Cam);
			if (!bHasInitializedSmoothedBaseFOV)
			{
				SmoothedBaseFOV = Cam->FieldOfView;
				bHasInitializedSmoothedBaseFOV = true;
			}

			float BaseAimFOV = 65.0f;
			if (Combat)
			{
				const float ConfiguredFOV = Combat->GetResolvedHandlingConfiguration().AimedFieldOfViewDegrees;
				if (ConfiguredFOV > 10.0f) BaseAimFOV = ConfiguredFOV;
			}
			float DesiredFOV = FMath::Lerp(BaseHipFieldOfView, BaseAimFOV, AimAlpha);
			if (bSprinting && AimAlpha < 0.25f)
			{
				DesiredFOV += TPS.SprintFieldOfViewBonusDegrees * (1.0f - AimAlpha * 4.0f);
			}
			SmoothedBaseFOV = FMath::FInterpTo(SmoothedBaseFOV, DesiredFOV, DeltaTime, InterpSpeed);
			Cam->SetFieldOfView(FMath::Clamp(SmoothedBaseFOV + SpringFovOffset, 15.0f, 135.0f));
		}
	}
}

void UCCB_CombatFeelComponent::StepWeaponMeshKickAndHeat(float DeltaTime, const UCCB_FeelProfile* Profile)
{
	UMeshComponent* WeaponMesh = ResolveActiveWeaponMesh();
	if (WeaponMesh != LastAppliedWeaponMesh.Get())
	{
		RestoreWeaponMeshTransform();
		LastAppliedWeaponMesh = WeaponMesh;
		if (WeaponMesh)
		{
			WeaponBaseRelativeLocation = WeaponMesh->GetRelativeLocation();
			WeaponBaseRelativeRotation = WeaponMesh->GetRelativeRotation();
			LastWrittenWeaponLocation = WeaponBaseRelativeLocation;
			LastWrittenWeaponRotation = WeaponBaseRelativeRotation;
			bHasCachedWeaponBaseTransform = true;
		}
	}

	if (!WeaponMesh) return;

	// If external logic intentionally updated the weapon mesh relative transform, recapture base cleanly.
	const FVector CurRelLoc = WeaponMesh->GetRelativeLocation();
	const FRotator CurRelRot = WeaponMesh->GetRelativeRotation();
	if (!bHasCachedWeaponBaseTransform
		|| !CurRelLoc.Equals(LastWrittenWeaponLocation, 0.05f)
		|| !CurRelRot.Equals(LastWrittenWeaponRotation, 0.1f))
	{
		WeaponBaseRelativeLocation = CurRelLoc;
		WeaponBaseRelativeRotation = CurRelRot;
		bHasCachedWeaponBaseTransform = true;
	}

	FVector NewLocDelta = FVector::ZeroVector;
	FRotator NewRotDelta = FRotator::ZeroRotator;

	const FCCB_FeatureConfig& FeatureCfg = UCCB_DeveloperSettings::GetActiveConfig();
	if (const UCCB_CombatComponent* Combat = CachedCombatComp.Get())
	{
		FVector GunKickLoc = FVector::ZeroVector;
		FRotator GunKickRot = FRotator::ZeroRotator;
		if (FeatureCfg.SpreadAndRecoil.bEnableGunKickSpring)
		{
			Combat->GetGunKickTransform(GunKickLoc, GunKickRot);
		}

		const float ViewScale = bFirstPersonMode ? 1.0f : 0.62f;
		NewLocDelta += GunKickLoc * ViewScale;
		NewRotDelta += GunKickRot * ViewScale;

		if (FeatureCfg.PresentationAndFeel.bEnableViewModelSwayAndBob && GetOwner())
		{
			const float Speed = GetOwner()->GetVelocity().Size2D();
			const float DipProgress = FMath::Clamp(-LandingDipOffsetZ / 8.0f, 0.0f, 1.0f);
			const FCCB_ViewModelOffsets Sway = UCCB_FeelSolver::ComputeViewModelOffsets(
				Speed, WalkBobClock, DipProgress, Combat->GetAimAlpha(), FVector::ZeroVector, Profile);
			const float SwayWeight = (bFirstPersonMode ? 1.0f : 0.35f) * FeatureCfg.PresentationAndFeel.GlobalViewModelSwayScale;
			NewLocDelta += Sway.LocationOffset * SwayWeight;
			NewRotDelta += Sway.RotationOffset * SwayWeight;
		}
	}

	NewLocDelta.X = FMath::Clamp(NewLocDelta.X, -8.0f, 4.0f);
	NewLocDelta.Y = FMath::Clamp(NewLocDelta.Y, -5.0f, 5.0f);
	NewLocDelta.Z = FMath::Clamp(NewLocDelta.Z, -6.0f, 6.0f);

	const FQuat FinalRotQuat = WeaponBaseRelativeRotation.Quaternion() * NewRotDelta.Quaternion();
	const FVector FinalLoc = WeaponBaseRelativeLocation + WeaponBaseRelativeRotation.RotateVector(NewLocDelta);
	const FRotator FinalRot = FinalRotQuat.Rotator();
	WeaponMesh->SetRelativeLocationAndRotation(FinalLoc, FinalRot);
	LastWrittenWeaponLocation = FinalLoc;
	LastWrittenWeaponRotation = FinalRot;

	// 2. 重机枪枪管过热赤红辉光与枪口热浪火星表现（冷却至 <= 0.01 时还原原始槽位 0 材质）
	if (CurrentHeatNormalized <= 0.01f && !bWeaponOverheated)
	{
		if (WeaponHeatMID) RestoreWeaponHeatMaterial();
		return;
	}

	if (CurrentHeatNormalized > 0.05f || bWeaponOverheated)
	{
		if (WeaponHeatBoundMesh.Get() != WeaponMesh)
		{
			RestoreWeaponHeatMaterial();
			OriginalWeaponSlot0Material = WeaponMesh->GetMaterial(0);
			bHasSavedOriginalWeaponMaterial = true;
			WeaponHeatBoundMesh = WeaponMesh;
			WeaponHeatMID = WeaponMesh->CreateAndSetMaterialInstanceDynamic(0);
		}
		if (WeaponHeatMID)
		{
			const float GlowAlpha = FMath::Clamp((CurrentHeatNormalized - 0.32f) / 0.68f, 0.0f, 1.0f);
			const FLinearColor EmissiveTint = FLinearColor(1.0f, 0.26f, 0.04f, 1.0f) * (GlowAlpha * 8.5f);
			WeaponHeatMID->SetVectorParameterValue(TEXT("EmissiveColor"), EmissiveTint);
		}
		if (bWeaponOverheated || CurrentHeatNormalized > 0.78f)
		{
			OverheatSmokeAccum += DeltaTime;
			if (OverheatSmokeAccum >= 0.14f)
			{
				OverheatSmokeAccum = 0.0f;
				if (UCCB_BallisticVFXSubsystem* VFX = UCCB_BallisticVFXSubsystem::Get(this))
				{
					FVector MuzzleLoc, EjectLoc;
					FRotator MuzzleRot;
					ResolveWeaponMuzzleAndEjection(MuzzleLoc, MuzzleRot, EjectLoc);
					VFX->SpawnMuzzleHeatSparks(MuzzleLoc, FVector::UpVector, Profile);
				}
			}
		}
	}
}

void UCCB_CombatFeelComponent::StepReloadAndAimFoley(float DeltaTime, const UCCB_FeelProfile* Profile)
{
	const UCCB_CombatComponent* Combat = CachedCombatComp.Get();
	if (!Combat) return;

	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	const bool bIsLocal = CCB_Feel_IsLocalPlayerPawn(OwnerPawn);

	FVector MuzzleLoc, EjectLoc;
	FRotator MuzzleRot;

	// Aiming state is local/authority only (not replicated to simulated proxies), so gate AimIn/AimOut cleanly.
	if (!OwnerPawn || bIsLocal)
	{
		const bool bAimingNow = Combat->IsAiming();
		if (bAimingNow != bWasAimingLastFrame)
		{
			bWasAimingLastFrame = bAimingNow;
			ResolveWeaponMuzzleAndEjection(MuzzleLoc, MuzzleRot, EjectLoc);
			UCCB_ProceduralFeelAudioBank::PlayTacticalFoley(
				this, MuzzleLoc, bAimingNow ? ECCB_TacticalFoleyType::AimIn : ECCB_TacticalFoleyType::AimOut,
				Profile, bIsLocal);
		}
	}

	if (Combat->GetWeaponActionState() != ECCB_WeaponActionState::Reloading)
	{
		bReloadFoleyActive = false;
		return;
	}

	const FCCB_WeaponHandlingConfiguration& Handling = Combat->GetResolvedHandlingConfiguration();
	if (!bReloadFoleyActive)
	{
		bReloadFoleyActive = true;
		LocalReloadElapsedSeconds = 0.0f;
		bPlayedMagOutThisReload = false;
		bPlayedMagInThisReload = false;
		bPlayedBoltRackThisReload = false;
		bPerRoundStartComplete = false;
		bPlayedPerRoundEndThisReload = false;
		PerRoundShellTimer = 0.0f;
		const bool bLikelyEmpty = Combat->GetPredictedAvailableAmmo() == 0;
		LocalReloadEstimatedDuration = FMath::Max(bLikelyEmpty ? Handling.EmptyReloadSeconds : Handling.TacticalReloadSeconds, 0.25f);
	}

	LocalReloadElapsedSeconds += DeltaTime;

	const FCCB_ActionStateMachine& ActionSM = Combat->GetActionStateMachine();
	const ECCB_ActionState ActionState = ActionSM.GetCurrentState();

	if (Handling.ReloadStyle == ECCB_ReloadStyle::PerRound)
	{
		const float InsertInterval = FMath::Max(Handling.ReloadInsertSeconds, 0.15f);
		if (ActionState == ECCB_ActionState::ReloadingStart)
		{
			return;
		}
		if (ActionState == ECCB_ActionState::ReloadingEnd)
		{
			if (!bPlayedPerRoundEndThisReload)
			{
				bPlayedPerRoundEndThisReload = true;
				ResolveWeaponMuzzleAndEjection(MuzzleLoc, MuzzleRot, EjectLoc);
				UCCB_ProceduralFeelAudioBank::PlayTacticalFoley(this, EjectLoc, ECCB_TacticalFoleyType::ReloadBoltRack, Profile, bIsLocal);
			}
			return;
		}

		// For simulated proxies / server-initiated reload where ActionStateMachine is Idle, honor ReloadStartSeconds.
		if (ActionState != ECCB_ActionState::ReloadingLoop)
		{
			const float StartDuration = FMath::Max(Handling.ReloadStartSeconds, 0.0f);
			if (LocalReloadElapsedSeconds < StartDuration) return;
		}

		bPerRoundStartComplete = true;
		PerRoundShellTimer += DeltaTime;
		if (PerRoundShellTimer >= InsertInterval)
		{
			PerRoundShellTimer -= InsertInterval;
			ResolveWeaponMuzzleAndEjection(MuzzleLoc, MuzzleRot, EjectLoc);
			UCCB_ProceduralFeelAudioBank::PlayTacticalFoley(
				this, EjectLoc, ECCB_TacticalFoleyType::ReloadShellInsert, Profile, bIsLocal);
		}
	}
	else
	{
		float Progress = 0.0f;
		if (ActionState == ECCB_ActionState::ReloadingTactical || ActionState == ECCB_ActionState::ReloadingEmpty)
		{
			const double SyncNow = Combat->GetSynchronizedServerTimeSeconds();
			Progress = ActionSM.GetActionProgress(SyncNow);
		}
		else
		{
			// Simulated proxy / server-initiated reload fallback driven by HandleWeaponActionStateChanged timer.
			Progress = FMath::Clamp(LocalReloadElapsedSeconds / FMath::Max(LocalReloadEstimatedDuration, 0.25f), 0.0f, 1.0f);
		}

		if (!bPlayedMagOutThisReload && Progress >= 0.10f)
		{
			bPlayedMagOutThisReload = true;
			ResolveWeaponMuzzleAndEjection(MuzzleLoc, MuzzleRot, EjectLoc);
			UCCB_ProceduralFeelAudioBank::PlayTacticalFoley(this, EjectLoc, ECCB_TacticalFoleyType::ReloadMagOut, Profile, bIsLocal);
		}
		if (!bPlayedMagInThisReload && Progress >= 0.56f)
		{
			bPlayedMagInThisReload = true;
			ResolveWeaponMuzzleAndEjection(MuzzleLoc, MuzzleRot, EjectLoc);
			UCCB_ProceduralFeelAudioBank::PlayTacticalFoley(this, EjectLoc, ECCB_TacticalFoleyType::ReloadMagIn, Profile, bIsLocal);
		}
		if (!bPlayedBoltRackThisReload && Progress >= 0.82f)
		{
			bPlayedBoltRackThisReload = true;
			ResolveWeaponMuzzleAndEjection(MuzzleLoc, MuzzleRot, EjectLoc);
			UCCB_ProceduralFeelAudioBank::PlayTacticalFoley(this, EjectLoc, ECCB_TacticalFoleyType::ReloadBoltRack, Profile, bIsLocal);
		}
	}
}

void UCCB_CombatFeelComponent::StepScreenPostProcess(float DeltaTime, const UCCB_FeelProfile* Profile)
{
	UCameraComponent* Cam = CachedCamera.Get();
	if (!Cam) return;
	CaptureCameraBaseline(Cam);

	ShotChromaticPulse = FMath::FInterpTo(ShotChromaticPulse, 0.0f, DeltaTime, 18.0f);
	ShotVignettePulse = FMath::FInterpTo(ShotVignettePulse, 0.0f, DeltaTime, 15.0f);
	IncomingDamageFlash = FMath::FInterpTo(IncomingDamageFlash, 0.0f, DeltaTime, 6.5f);
	ShieldBreakFlash = FMath::FInterpTo(ShieldBreakFlash, 0.0f, DeltaTime, 4.5f);

	const FCCB_PresentationAndFeelFeatureConfig& GlobalFeel = UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel;
	if (!GlobalFeel.bEnableScreenPostProcessFX || GlobalFeel.GlobalScreenFXIntensity <= KINDA_SMALL_NUMBER)
	{
		RestoreCameraPostProcess();
		LastAppliedVignette = 0.0f;
		LastAppliedChromatic = 0.0f;
		return;
	}

	const float FXScale = FMath::Clamp(GlobalFeel.GlobalScreenFXIntensity, 0.0f, 3.0f);
	const FCCB_ScreenFeelSettings DefaultScreen;
	const FCCB_ScreenFeelSettings& ScreenCfg = Profile ? Profile->ScreenSettings : DefaultScreen;
	const float AimAlpha = CachedCombatComp.IsValid() ? CachedCombatComp->GetAimAlpha() : 0.0f;

	float LowHealthPulse = 0.0f;
	if (CachedHealthPct < 0.35f)
	{
		LowHealthPulseClock += DeltaTime * 5.8f;
		const float Severity = FMath::Clamp((0.35f - CachedHealthPct) / 0.35f, 0.0f, 1.0f);
		LowHealthPulse = Severity * (0.16f + 0.12f * (0.5f + 0.5f * FMath::Sin(LowHealthPulseClock)));
	}

	const float DynamicVignetteDelta = (
		AimAlpha * ScreenCfg.AimEdgeVignetteIntensity
		+ ShotVignettePulse
		+ CurrentSuppressionAlpha * ScreenCfg.SuppressionMaxVignette
		+ IncomingDamageFlash * 0.28f
		+ LowHealthPulse) * FXScale;

	const float TotalChromatic = FMath::Clamp(
		(ShotChromaticPulse + CurrentSuppressionAlpha * 0.65f + ShieldBreakFlash * 1.6f) * FXScale,
		0.0f, 5.0f);

	const float Desat = FMath::Clamp(
		(CurrentSuppressionAlpha * ScreenCfg.SuppressionDesaturation + LowHealthPulse * 0.45f) * FXScale,
		0.0f, 0.72f);

	const float CrimsonWeight = FMath::Clamp((IncomingDamageFlash * 0.14f + LowHealthPulse * 0.22f) * FXScale, 0.0f, 0.28f);

	const bool bApplyVignette = DynamicVignetteDelta > 0.005f;
	const bool bApplyChromatic = TotalChromatic > 0.01f;
	const bool bApplyDesat = Desat > 0.005f;
	const bool bApplyTint = (CrimsonWeight > 0.005f || ShieldBreakFlash > 0.02f);

	if (!bApplyVignette && !bApplyChromatic && !bApplyDesat && !bApplyTint)
	{
		RestoreCameraPostProcess();
		LastAppliedVignette = 0.0f;
		LastAppliedChromatic = 0.0f;
		return;
	}

	Cam->PostProcessBlendWeight = FMath::Max(BaselinePostProcessBlendWeight, 1.0f);

	float AppliedVignette = 0.0f;
	if (bApplyVignette)
	{
		const float BaseVig = bBaselineOverride_VignetteIntensity ? BaselineVignetteIntensity : 0.28f;
		AppliedVignette = FMath::Clamp(BaseVig + DynamicVignetteDelta, 0.0f, 1.0f);
		Cam->PostProcessSettings.bOverride_VignetteIntensity = true;
		Cam->PostProcessSettings.VignetteIntensity = AppliedVignette;
	}
	else
	{
		Cam->PostProcessSettings.bOverride_VignetteIntensity = bBaselineOverride_VignetteIntensity;
		Cam->PostProcessSettings.VignetteIntensity = BaselineVignetteIntensity;
	}

	if (bApplyChromatic)
	{
		Cam->PostProcessSettings.bOverride_SceneFringeIntensity = true;
		Cam->PostProcessSettings.bOverride_ChromaticAberrationStartOffset = true;
		Cam->PostProcessSettings.SceneFringeIntensity = TotalChromatic;
		Cam->PostProcessSettings.ChromaticAberrationStartOffset = 0.35f;
	}
	else
	{
		Cam->PostProcessSettings.bOverride_SceneFringeIntensity = bBaselineOverride_SceneFringeIntensity;
		Cam->PostProcessSettings.SceneFringeIntensity = BaselineSceneFringeIntensity;
		Cam->PostProcessSettings.bOverride_ChromaticAberrationStartOffset = bBaselineOverride_ChromaticAberrationStartOffset;
		Cam->PostProcessSettings.ChromaticAberrationStartOffset = BaselineChromaticAberrationStartOffset;
	}

	if (bApplyDesat)
	{
		Cam->PostProcessSettings.bOverride_ColorSaturation = true;
		Cam->PostProcessSettings.ColorSaturation = FVector4(1.0f - Desat, 1.0f - Desat, 1.0f - Desat, 1.0f);
	}
	else
	{
		Cam->PostProcessSettings.bOverride_ColorSaturation = bBaselineOverride_ColorSaturation;
		Cam->PostProcessSettings.ColorSaturation = BaselineColorSaturation;
	}

	if (bApplyTint)
	{
		FLinearColor SceneTint = FLinearColor::White;
		SceneTint = FMath::Lerp(SceneTint, FLinearColor(1.0f, 0.78f, 0.76f, 1.0f), CrimsonWeight);
		if (ShieldBreakFlash > 0.02f)
		{
			SceneTint = FMath::Lerp(SceneTint, FLinearColor(0.80f, 0.94f, 1.0f, 1.0f), FMath::Clamp(ShieldBreakFlash * 0.25f * FXScale, 0.0f, 0.3f));
		}
		Cam->PostProcessSettings.bOverride_SceneColorTint = true;
		Cam->PostProcessSettings.SceneColorTint = SceneTint;
	}
	else
	{
		Cam->PostProcessSettings.bOverride_SceneColorTint = bBaselineOverride_SceneColorTint;
		Cam->PostProcessSettings.SceneColorTint = BaselineSceneColorTint;
	}

	LastAppliedVignette = AppliedVignette;
	LastAppliedChromatic = bApplyChromatic ? TotalChromatic : 0.0f;
}

void UCCB_CombatFeelComponent::StepDamageIndicators(float DeltaTime)
{
	for (int32 i = ActiveDamageIndicators.Num() - 1; i >= 0; --i)
	{
		ActiveDamageIndicators[i].ElapsedSeconds += DeltaTime;
		if (ActiveDamageIndicators[i].ElapsedSeconds >= ActiveDamageIndicators[i].DurationSeconds)
		{
			ActiveDamageIndicators.RemoveAtSwap(i);
		}
	}
}
