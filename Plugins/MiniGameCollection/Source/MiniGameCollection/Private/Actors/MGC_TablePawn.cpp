// Copyright @Cooker Dev

#include "Actors/MGC_TablePawn.h"

#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Net/UnrealNetwork.h"
#include "Settings/MGC_DeveloperSettings.h"

AMGC_TablePawn::AMGC_TablePawn()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;
	SetReplicateMovement(true);

	DesiredArmLength = ArmLength;

	TableRoot = CreateDefaultSubobject<USceneComponent>(TEXT("TableRoot"));
	SetRootComponent(TableRoot);

	Boom = CreateDefaultSubobject<USpringArmComponent>(TEXT("Boom"));
	Boom->SetupAttachment(TableRoot);
	Boom->TargetArmLength = ArmLength;
	Boom->SetRelativeRotation(FRotator(TablePitch, 0.f, 0.f));
	Boom->bDoCollisionTest = false;
	Boom->bUsePawnControlRotation = false;
	Boom->bInheritPitch = false;
	Boom->bInheritYaw = true;
	Boom->bInheritRoll = false;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Boom, USpringArmComponent::SocketName);
	Camera->FieldOfView = CameraFov;

	AIControllerClass = nullptr;
	SpawnCollisionHandlingMethod = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
}

void AMGC_TablePawn::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AMGC_TablePawn, bHasViewOverride);
	DOREPLIFETIME(AMGC_TablePawn, RepArmLength);
	DOREPLIFETIME(AMGC_TablePawn, RepZoomMin);
	DOREPLIFETIME(AMGC_TablePawn, RepZoomMax);
	DOREPLIFETIME(AMGC_TablePawn, RepTablePitch);
}

void AMGC_TablePawn::ConfigureTableView(float InArmLength, float InZoomMin, float InZoomMax, float InTablePitch)
{
	RepZoomMin = FMath::Max(80.f, InZoomMin);
	RepZoomMax = FMath::Max(RepZoomMin, InZoomMax);
	RepArmLength = FMath::Clamp(InArmLength, RepZoomMin, RepZoomMax);
	RepTablePitch = FMath::Clamp(InTablePitch, -89.f, -5.f);
	bHasViewOverride = true;
	OnRep_ViewConfig();
}

void AMGC_TablePawn::OnRep_ViewConfig()
{
	if (!bHasViewOverride) return;
	ZoomMin = RepZoomMin;
	ZoomMax = RepZoomMax;
	ArmLength = RepArmLength;
	TablePitch = RepTablePitch;
	DesiredArmLength = ArmLength;
	if (Boom)
	{
		Boom->TargetArmLength = ArmLength;
		const FRotator Cur = Boom->GetRelativeRotation();
		Boom->SetRelativeRotation(FRotator(TablePitch, Cur.Yaw, 0.f));
	}
	UpdateTickEnabled();
}

void AMGC_TablePawn::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	if (Boom)
	{
		Boom->TargetArmLength = ArmLength;
		Boom->SetRelativeRotation(FRotator(TablePitch, 0.f, 0.f));
	}
	if (Camera) Camera->FieldOfView = CameraFov;

	DesiredArmLength = ArmLength;
}

void AMGC_TablePawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (Boom && !FMath::IsNearlyEqual(Boom->TargetArmLength, DesiredArmLength, 0.01f))
	{
		Boom->TargetArmLength = FMath::FInterpTo(Boom->TargetArmLength, DesiredArmLength, DeltaSeconds, ZoomInterpSpeed);
		if (FMath::IsNearlyEqual(Boom->TargetArmLength, DesiredArmLength, 0.01f))
		{
			Boom->TargetArmLength = DesiredArmLength;
		}
	}

	if (Boom && (!FMath::IsNearlyZero(PendingLookYaw, 0.01f) || !FMath::IsNearlyZero(PendingLookPitch, 0.01f)))
	{
		const FRotator Current = Boom->GetRelativeRotation();
		const float YawStep = FMath::FInterpTo(0.f, PendingLookYaw, DeltaSeconds, LookInterpSpeed);
		const float PitchStep = FMath::FInterpTo(0.f, PendingLookPitch, DeltaSeconds, LookInterpSpeed);
		Boom->SetRelativeRotation(FRotator(
			FMath::Clamp(Current.Pitch + PitchStep, OrbitPitchMin, OrbitPitchMax),
			FMath::UnwindDegrees(Current.Yaw + YawStep),
			0.f));
		PendingLookYaw -= YawStep;
		PendingLookPitch -= PitchStep;

		if (FMath::IsNearlyZero(PendingLookYaw, 0.01f) && FMath::IsNearlyZero(PendingLookPitch, 0.01f))
		{
			PendingLookYaw = 0.f;
			PendingLookPitch = 0.f;
		}
	}

	UpdateTickEnabled();
}

float AMGC_TablePawn::GetCurrentArmLength() const
{
	return Boom ? Boom->TargetArmLength : ArmLength;
}

void AMGC_TablePawn::SetCurrentArmLength(float NewLength)
{
	if (!Boom) return;
	DesiredArmLength = FMath::Clamp(NewLength, ZoomMin, ZoomMax);
	UpdateTickEnabled();
}

void AMGC_TablePawn::AddZoomInput(float Axis)
{
	const FMGC_FeatureConfig& FeatureCfg = UMGC_DeveloperSettings::GetActiveConfig();
	if (!bAllowZoom || !FeatureCfg.bEnableTableCameraZoom || !Boom) return;

	const float EffectiveStep = ZoomStep * FMath::Max(FeatureCfg.TableCameraZoomStepScale, 0.1f);
	const float Before = DesiredArmLength;
	DesiredArmLength = FMath::Clamp(Before - Axis * EffectiveStep, ZoomMin, ZoomMax);
	if (!FMath::IsNearlyEqual(Before, DesiredArmLength))
	{
		OnZoomed.Broadcast(Before - DesiredArmLength);
	}
	UpdateTickEnabled();
}

void AMGC_TablePawn::AddLookInput(const FVector2D& Delta)
{
	const FMGC_FeatureConfig& FeatureCfg = UMGC_DeveloperSettings::GetActiveConfig();
	if (!bAllowOrbit || !FeatureCfg.bEnableTableCameraOrbit || !bOrbitHeld || !Boom) return;

	const float EffectiveSens = LookSensitivity * FMath::Max(FeatureCfg.TableCameraLookSensitivityScale, 0.1f);
	const float CurrentPitch = Boom->GetRelativeRotation().Pitch;
	const float ProjectedPitch = FMath::Clamp(CurrentPitch + PendingLookPitch - Delta.Y * EffectiveSens, OrbitPitchMin, OrbitPitchMax);
	PendingLookPitch = ProjectedPitch - CurrentPitch;
	PendingLookYaw = FMath::UnwindDegrees(PendingLookYaw - Delta.X * EffectiveSens);
	UpdateTickEnabled();
}

void AMGC_TablePawn::SetOrbitHeld(bool bHeld)
{
	bOrbitHeld = bHeld;
}

void AMGC_TablePawn::UpdateTickEnabled()
{
	const bool bZoomActive = Boom && !FMath::IsNearlyEqual(Boom->TargetArmLength, DesiredArmLength, 0.01f);
	const bool bLookActive = !FMath::IsNearlyZero(PendingLookYaw, 0.01f) || !FMath::IsNearlyZero(PendingLookPitch, 0.01f);
	const bool bNeedTick = bZoomActive || bLookActive;
	if (bNeedTick != IsActorTickEnabled()) SetActorTickEnabled(bNeedTick);
}

void AMGC_TablePawn::NotifyPrimaryStarted()
{
	OnPrimaryStarted.Broadcast();
}

void AMGC_TablePawn::NotifyPrimaryStopped()
{
	OnPrimaryStopped.Broadcast();
}
