// Copyright (c) 2026 Cooker. All Rights Reserved.

#include "Framework/UDSC_LevelCharacter.h"
#include "Utils/UDSC_LevelFontUtils.h"
#include "Framework/UDSC_LevelGameMode.h"
#include "Framework/UDSC_LevelPlayerController.h"
#include "Actors/UDSC_LevelTestActors.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Components/UDSC_WeatherSensorComponent.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Subsystems/UDSC_HeatSourceSubsystem.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputCoreTypes.h"
#include "UObject/ConstructorHelpers.h"

AUDSC_LevelCharacter::AUDSC_LevelCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;

	GetCapsuleComponent()->InitCapsuleSize(42.0f, 96.0f);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
		MoveComp->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
		MoveComp->JumpZVelocity = 620.0f;
		MoveComp->AirControl = 0.35f;
		MoveComp->MaxWalkSpeed = 620.0f;
	}

	UStaticMeshComponent* BodyProxy = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyProxyMesh"));
	BodyProxy->SetupAttachment(GetCapsuleComponent());
	BodyProxy->SetRelativeLocation(FVector(0.0f, 0.0f, -10.0f));
	BodyProxy->SetRelativeScale3D(FVector(0.75f, 0.75f, 1.55f));
	BodyProxy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderMesh.Succeeded())
	{
		BodyProxy->SetStaticMesh(CylinderMesh.Object);
	}

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 420.0f;
	CameraBoom->SocketOffset = FVector(0.0f, 0.0f, 75.0f);
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bDoCollisionTest = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	WeatherSensorComponent = CreateDefaultSubobject<UUDSC_WeatherSensorComponent>(TEXT("WeatherSensorComponent"));
	WeatherStatusComponent = CreateDefaultSubobject<UUDSC_LevelWeatherStatusComponent>(TEXT("Actor_Weather_Status"));
	WeatherStatusComponent->SetActive(true);
	WeatherSensorComponent->SetSensorTarget(WeatherStatusComponent);
	WeatherSensorComponent->SetThermalEvaluationEnabled(true);

	OverheadSensorTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("OverheadSensorTextComp"));
	OverheadSensorTextComp->SetupAttachment(RootComponent);
	OverheadSensorTextComp->SetRelativeLocation(FVector(0.0f, 0.0f, 126.0f));
	OverheadSensorTextComp->SetRelativeRotation(FRotator(0.0f, 180.0f, 0.0f));
	OverheadSensorTextComp->SetHorizontalAlignment(EHTA_Center);
	OverheadSensorTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	OverheadSensorTextComp->SetWorldSize(16.5f);
	OverheadSensorTextComp->SetTextRenderColor(FColor(140, 240, 255, 255));
	OverheadSensorTextComp->SetText(FText::FromString(TEXT("[角色气象传感] 初始化中...")));
}

void AUDSC_LevelCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (WeatherSensorComponent)
	{
		WeatherSensorComponent->OnThermalSnapshotUpdated.RemoveAll(this);
		WeatherSensorComponent->OnThermalSnapshotUpdated.AddDynamic(this, &AUDSC_LevelCharacter::HandleThermalSnapshotUpdated);
		WeatherSensorComponent->SetThermalEvaluationEnabled(true);
	}
	UpdateLiveWeatherSensorStatus();
	FUDSC_LevelFontUtils::SetupChinese3DText(OverheadSensorTextComp, this);
}

void AUDSC_LevelCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (WeatherSensorComponent) WeatherSensorComponent->OnThermalSnapshotUpdated.RemoveAll(this);
	Super::EndPlay(EndPlayReason);
}

void AUDSC_LevelCharacter::SetManualScreenThermalFeedback(float FrostAlpha, float HeatAlpha)
{
	if (!FMath::IsFinite(FrostAlpha)) FrostAlpha = 0.0f;
	if (!FMath::IsFinite(HeatAlpha)) HeatAlpha = 0.0f;
	ThermalFrostAlpha = FMath::Clamp(FrostAlpha, 0.0f, 1.0f);
	ThermalHeatAlpha = FMath::Clamp(HeatAlpha, 0.0f, 1.0f);
	bManualThermalFeedbackOverride = (ThermalFrostAlpha > KINDA_SMALL_NUMBER || ThermalHeatAlpha > KINDA_SMALL_NUMBER);
	if (WeatherSensorComponent)
	{
		if (bManualThermalFeedbackOverride)
		{
			WeatherSensorComponent->SetLocalScreenThermalFeedback(ThermalFrostAlpha, ThermalHeatAlpha);
		}
		else
		{
			WeatherSensorComponent->ClearLocalScreenThermalFeedback();
		}
	}
}

void AUDSC_LevelCharacter::ClearManualScreenThermalFeedback()
{
	bManualThermalFeedbackOverride = false;
	ThermalFrostAlpha = 0.0f;
	ThermalHeatAlpha = 0.0f;
	if (WeatherSensorComponent) WeatherSensorComponent->ClearLocalScreenThermalFeedback();
}

void AUDSC_LevelCharacter::HandleThermalSnapshotUpdated(const FUDSC_ThermalSnapshot& NewSnapshot)
{
	(void)NewSnapshot;
	if (bManualThermalFeedbackOverride && WeatherSensorComponent)
	{
		WeatherSensorComponent->SetLocalScreenThermalFeedback(ThermalFrostAlpha, ThermalHeatAlpha);
	}
}

void AUDSC_LevelCharacter::ResetSprintSpeed()
{
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		if (MoveComp->MaxWalkSpeed > 620.0f) StopSprint();
	}
}

void AUDSC_LevelCharacter::UpdateLiveWeatherSensorStatus()
{
	if (!WeatherStatusComponent) return;
	WeatherStatusComponent->SetActive(true);
	if (WeatherSensorComponent) WeatherSensorComponent->SetSensorTarget(WeatherStatusComponent);
	UWorld* World = GetWorld();
	if (!World) return;

	bool bUnderShelterRoof = false;
	const FVector ActorLoc = GetActorLocation();

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(UDSCLevelShelterTrace), false, this);
	FHitResult Hit;
	if (World->LineTraceSingleByChannel(
		Hit,
		ActorLoc + FVector(0.0f, 0.0f, 45.0f),
		ActorLoc + FVector(0.0f, 0.0f, 1600.0f),
		ECC_Visibility,
		TraceParams))
	{
		if (Hit.GetActor() && Hit.GetActor() != this)
		{
			bUnderShelterRoof = true;
		}
	}

	if (!bUnderShelterRoof)
	{
		for (TActorIterator<AUDSC_LevelShelterPavilion> It(World); It; ++It)
		{
			AUDSC_LevelShelterPavilion* Pavilion = *It;
			if (!Pavilion) continue;
			const FVector LocalPos = Pavilion->GetActorTransform().InverseTransformPosition(ActorLoc);
			if (FMath::Abs(LocalPos.X) <= 250.0f && FMath::Abs(LocalPos.Y) <= 250.0f && LocalPos.Z >= -50.0f && LocalPos.Z <= 390.0f)
			{
				bUnderShelterRoof = true;
				break;
			}
		}
	}

	const float ShelterAlpha = bUnderShelterRoof ? 1.0f : 0.0f;
	WeatherStatusComponent->PlayerOcclusion = ShelterAlpha;

	float BaseTemp = 20.0f;
	float OutdoorRain = 0.0f;
	float OutdoorWind = 0.22f;

	if (AUDSC_LevelGameState* LevelGS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = LevelGS->GetTimeWeatherComponent())
		{
			const FUDSC_TimeWeatherState& St = TW->GetState();
			BaseTemp = St.CurrentTemperatureCelsius;
			const FName WeatherId = St.WeatherPresetId;
			if (WeatherId == FName(TEXT("Rain_Thunderstorm")))
			{
				OutdoorRain = 1.0f;
				OutdoorWind = 1.35f;
			}
			else if (WeatherId == FName(TEXT("Rain")))
			{
				OutdoorRain = 0.78f;
				OutdoorWind = 0.85f;
			}
			else if (WeatherId == FName(TEXT("Rain_Light")))
			{
				OutdoorRain = 0.45f;
				OutdoorWind = 0.50f;
			}
			else if (WeatherId == FName(TEXT("Snow")))
			{
				OutdoorRain = 0.0f;
				OutdoorWind = 0.75f;
			}
			else if (WeatherId == FName(TEXT("Overcast")) || WeatherId == FName(TEXT("Foggy")) || WeatherId == FName(TEXT("Cloudy")))
			{
				OutdoorRain = 0.0f;
				OutdoorWind = 0.42f;
			}
		}
	}

	WeatherStatusComponent->TemperatureC = FMath::Lerp(BaseTemp, 20.0f, ShelterAlpha * 0.35f);
	WeatherStatusComponent->HitByRain = OutdoorRain * (1.0f - ShelterAlpha);
	WeatherStatusComponent->Wet = FMath::Clamp(WeatherStatusComponent->HitByRain * 0.92f, 0.0f, 1.0f);
	WeatherStatusComponent->Wind = OutdoorWind * (1.0f - ShelterAlpha * 0.80f);
}

void AUDSC_LevelCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (IsLocallyControlled())
	{
		if (IsModalOrSleepBlockingMovement())
		{
			ResetSprintSpeed();
		}
		else if (APlayerController* PC = Cast<APlayerController>(GetController()))
		{
			float ForwardVal = 0.0f;
			if (PC->IsInputKeyDown(EKeys::W) || PC->IsInputKeyDown(EKeys::Up)) ForwardVal += 1.0f;
			if (PC->IsInputKeyDown(EKeys::S) || PC->IsInputKeyDown(EKeys::Down)) ForwardVal -= 1.0f;
			if (!FMath::IsNearlyZero(ForwardVal)) MoveForward(ForwardVal);

			float RightVal = 0.0f;
			if (PC->IsInputKeyDown(EKeys::D) || PC->IsInputKeyDown(EKeys::Right)) RightVal += 1.0f;
			if (PC->IsInputKeyDown(EKeys::A) || PC->IsInputKeyDown(EKeys::Left)) RightVal -= 1.0f;
			if (!FMath::IsNearlyZero(RightVal)) MoveRight(RightVal);
		}
	}

	LabelUpdateTimer += DeltaSeconds;
	if (LabelUpdateTimer >= 0.2f)
	{
		LabelUpdateTimer = 0.0f;
		if (!bMockSensorActive)
		{
			UpdateLiveWeatherSensorStatus();
		}
		if (!IsRunningDedicatedServer() && WeatherSensorComponent && OverheadSensorTextComp)
		{
			bool bUseChinese = true;
			UWorld* World = GetWorld();
			if (World)
			{
				for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
				{
					if (const AUDSC_LevelPlayerController* LocalPC = Cast<AUDSC_LevelPlayerController>(It->Get()))
					{
						if (LocalPC->IsLocalController())
						{
							bUseChinese = LocalPC->IsUsingChinese();
							break;
						}
					}
				}
			}

			FUDSC_LocalWeatherSample Sample;
			WeatherSensorComponent->SampleLocalWeather(Sample, false);

			float DisplayHeatDelta = 0.0f;
			float DisplayEffectiveTemp = Sample.TemperatureCelsius;
			if (HasAuthority() || IsLocallyControlled())
			{
				const FUDSC_ThermalSnapshot& Snap = WeatherSensorComponent->GetThermalSnapshot();
				DisplayHeatDelta = Snap.LocalHeatDeltaCelsius;
				DisplayEffectiveTemp = Snap.EffectiveTemperatureCelsius;
			}
			else
			{
				if (World)
				{
					if (UUDSC_HeatSourceSubsystem* HeatSub = World->GetSubsystem<UUDSC_HeatSourceSubsystem>())
					{
						DisplayHeatDelta = HeatSub->GetTemperatureDeltaAtLocation(GetActorLocation());
					}
				}
				DisplayEffectiveTemp = UUDSC_WeatherSensorComponent::CalculateEffectiveTemperatureCelsius(
					Sample.TemperatureCelsius,
					Sample.Wetness,
					Sample.WindExposure,
					6.0f,
					4.0f,
					DisplayHeatDelta);
			}

			const FString LabelStr = bUseChinese
				? FString::Printf(
					TEXT("[角色传感] 气温:%.1f°C | 体感:%.1f°C(热源+%.1f°C) | 淋雨:%.2f | 遮蔽:%.2f%s"),
					Sample.TemperatureCelsius,
					DisplayEffectiveTemp,
					DisplayHeatDelta,
					Sample.DirectRainHit,
					Sample.InteriorAlpha,
					bMockSensorActive ? TEXT(" [模拟]") : TEXT(""))
				: FString::Printf(
					TEXT("[Sensor] Amb:%.1fC | Eff:%.1fC (Heat:+%.1fC) | Rain:%.2f | Shelter:%.2f%s"),
					Sample.TemperatureCelsius,
					DisplayEffectiveTemp,
					DisplayHeatDelta,
					Sample.DirectRainHit,
					Sample.InteriorAlpha,
					bMockSensorActive ? TEXT(" [MOCK]") : TEXT(""));
			OverheadSensorTextComp->SetText(FText::FromString(LabelStr));
		}
	}
}

void AUDSC_LevelCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	if (!PlayerInputComponent) return;

	PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &AUDSC_LevelCharacter::HandleJumpPressed);
	PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Released, this, &ACharacter::StopJumping);
	PlayerInputComponent->BindKey(EKeys::LeftShift, IE_Pressed, this, &AUDSC_LevelCharacter::StartSprint);
	PlayerInputComponent->BindKey(EKeys::LeftShift, IE_Released, this, &AUDSC_LevelCharacter::StopSprint);

	PlayerInputComponent->BindAxisKey(EKeys::MouseX, this, &AUDSC_LevelCharacter::Turn);
	PlayerInputComponent->BindAxisKey(EKeys::MouseY, this, &AUDSC_LevelCharacter::LookUp);
}

bool AUDSC_LevelCharacter::IsModalBlockingInput() const
{
	const AUDSC_LevelPlayerController* LevelPC = Cast<AUDSC_LevelPlayerController>(GetController());
	return LevelPC && LevelPC->IsAnyModalOpen();
}

bool AUDSC_LevelCharacter::IsModalOrSleepBlockingMovement() const
{
	const AUDSC_LevelPlayerController* LevelPC = Cast<AUDSC_LevelPlayerController>(GetController());
	return LevelPC && (LevelPC->IsAnyModalOpen() || LevelPC->IsLocalPlayerSleeping());
}

void AUDSC_LevelCharacter::MoveForward(float Value)
{
	if (!Controller || FMath::IsNearlyZero(Value) || IsModalOrSleepBlockingMovement()) return;
	const FRotator YawRot(0.0f, Controller->GetControlRotation().Yaw, 0.0f);
	const FVector Dir = FRotationMatrix(YawRot).GetUnitAxis(EAxis::X);
	AddMovementInput(Dir, Value);
}

void AUDSC_LevelCharacter::MoveRight(float Value)
{
	if (!Controller || FMath::IsNearlyZero(Value) || IsModalOrSleepBlockingMovement()) return;
	const FRotator YawRot(0.0f, Controller->GetControlRotation().Yaw, 0.0f);
	const FVector Dir = FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y);
	AddMovementInput(Dir, Value);
}

void AUDSC_LevelCharacter::Turn(float Value)
{
	if (FMath::IsNearlyZero(Value) || IsModalBlockingInput()) return;
	AddControllerYawInput(Value);
}

void AUDSC_LevelCharacter::LookUp(float Value)
{
	if (FMath::IsNearlyZero(Value) || IsModalBlockingInput()) return;
	AddControllerPitchInput(-Value);
}

void AUDSC_LevelCharacter::HandleJumpPressed()
{
	if (IsModalBlockingInput()) return;
	if (AUDSC_LevelPlayerController* LevelPC = Cast<AUDSC_LevelPlayerController>(GetController()))
	{
		if (LevelPC->IsLocalPlayerSleeping())
		{
			LevelPC->RequestLeaveBed();
			return;
		}
	}
	Jump();
}

void AUDSC_LevelCharacter::StartSprint()
{
	if (IsModalOrSleepBlockingMovement()) return;
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement()) MoveComp->MaxWalkSpeed = 1250.0f;
	if (!HasAuthority()) Server_SetMaxWalkSpeed(1250.0f);
}

void AUDSC_LevelCharacter::StopSprint()
{
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement()) MoveComp->MaxWalkSpeed = 620.0f;
	if (!HasAuthority()) Server_SetMaxWalkSpeed(620.0f);
}

void AUDSC_LevelCharacter::Server_SetMaxWalkSpeed_Implementation(float NewSpeed)
{
	if (!FMath::IsFinite(NewSpeed)) return;
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->MaxWalkSpeed = FMath::Clamp(NewSpeed, 200.0f, 1300.0f);
	}
}
