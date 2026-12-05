// Copyright @Xilan. Showcase Level & QA Testbed Character.

#include "Framework/GWM_LevelCharacter.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Types/GWM_Tags.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "InputCoreTypes.h"

namespace GWM_LevelCharacterConstants
{
	static constexpr float MinSpeedMultiplier = 0.1f;
	static constexpr float MaxSpeedMultiplier = 10.0f;
}

AGWM_LevelCharacter::AGWM_LevelCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	if (UCapsuleComponent* CapComp = GetCapsuleComponent())
	{
		CapComp->InitCapsuleSize(42.0f, 96.0f);
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
		MoveComp->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
		MoveComp->MaxWalkSpeed = NormalWalkSpeed;
		MoveComp->JumpZVelocity = 550.0f;
		MoveComp->AirControl = 0.25f;
	}

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 450.0f;
	CameraBoom->SocketOffset = FVector(0.0f, 0.0f, 60.0f);
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bInheritPitch = true;
	CameraBoom->bInheritYaw = true;
	CameraBoom->bInheritRoll = false;
	CameraBoom->bDoCollisionTest = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeFinder(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BaseMatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(RootComponent);
	BodyMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -6.0f));
	BodyMesh->SetRelativeScale3D(FVector(0.7f, 0.7f, 1.8f));
	BodyMesh->SetCollisionProfileName(TEXT("NoCollision"));
	if (CylFinder.Succeeded()) BodyMesh->SetStaticMesh(CylFinder.Object);
	if (BaseMatFinder.Succeeded()) BodyMesh->SetMaterial(0, BaseMatFinder.Object);

	NoseMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("NoseMesh"));
	NoseMesh->SetupAttachment(RootComponent);
	NoseMesh->SetRelativeLocation(FVector(35.0f, 0.0f, 50.0f));
	NoseMesh->SetRelativeRotation(FRotator(90.0f, 0.0f, 0.0f));
	NoseMesh->SetRelativeScale3D(FVector(0.25f, 0.25f, 0.25f));
	NoseMesh->SetCollisionProfileName(TEXT("NoCollision"));
	if (ConeFinder.Succeeded()) NoseMesh->SetStaticMesh(ConeFinder.Object);
	if (BaseMatFinder.Succeeded()) NoseMesh->SetMaterial(0, BaseMatFinder.Object);

	PlayerProxyComponent = CreateDefaultSubobject<UGWM_MapPlayerProxyComponent>(TEXT("PlayerProxyComponent"));
	PlayerProxyComponent->POIType = GWM_Tags::Map::POI::Player;
	PlayerProxyComponent->bShowWhenUnrevealed = true;
	PlayerProxyComponent->PositionUpdateInterval = 0.05f;
}

void AGWM_LevelCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (BodyMesh) BodyMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -6.0f));
	if (NoseMesh) NoseMesh->SetRelativeLocation(FVector(35.0f, 0.0f, 50.0f));

	UpdatePlayerProxyPOIType();

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			MapSub->RegisterPlayerProxy(PlayerProxyComponent);
		}
	}
}

void AGWM_LevelCharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();
	UpdatePlayerProxyPOIType();
}

void AGWM_LevelCharacter::UpdatePlayerProxyPOIType()
{
	if (!PlayerProxyComponent) return;

	const UWorld* World = GetWorld();
	const bool bIsRemoteMultiplayerPawn = World && (World->GetNetMode() != NM_Standalone) && !IsLocallyControlled();
	PlayerProxyComponent->POIType = bIsRemoteMultiplayerPawn
		? GWM_Tags::Map::POI::OtherPlayer.GetTag()
		: GWM_Tags::Map::POI::Player.GetTag();
}

void AGWM_LevelCharacter::ApplyEffectiveWalkSpeed()
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp) return;

	MoveComp->MaxWalkSpeed = bIsSprinting ? GetEffectiveSprintWalkSpeed() : GetEffectiveNormalWalkSpeed();
}

void AGWM_LevelCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	if (!PlayerInputComponent) return;

	// 本地按 PlayerController 注入缺失轴映射，绝不污染进程级 UPlayerInput::EngineDefinedAxisMappings
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (UPlayerInput* PlayerInput = PC->PlayerInput)
		{
			auto AddAxisIfMissing = [PlayerInput](const FName AxisName, const FKey& Key, float Scale)
			{
				const bool bExistsInPlayer = PlayerInput->AxisMappings.ContainsByPredicate([&](const FInputAxisKeyMapping& Existing)
				{
					return Existing.AxisName == AxisName && Existing.Key == Key;
				});
				if (bExistsInPlayer) return;

				const bool bExistsInEngine = UPlayerInput::GetEngineDefinedAxisMappings().ContainsByPredicate([&](const FInputAxisKeyMapping& Existing)
				{
					return Existing.AxisName == AxisName && Existing.Key == Key;
				});
				if (bExistsInEngine) return;

				PlayerInput->AddAxisMapping(FInputAxisKeyMapping(AxisName, Key, Scale));
			};

			AddAxisIfMissing(TEXT("MoveForward"), EKeys::W, 1.0f);
			AddAxisIfMissing(TEXT("MoveForward"), EKeys::S, -1.0f);
			AddAxisIfMissing(TEXT("MoveForward"), EKeys::Up, 1.0f);
			AddAxisIfMissing(TEXT("MoveForward"), EKeys::Down, -1.0f);
			AddAxisIfMissing(TEXT("MoveForward"), EKeys::Gamepad_LeftY, 1.0f);

			AddAxisIfMissing(TEXT("MoveRight"), EKeys::A, -1.0f);
			AddAxisIfMissing(TEXT("MoveRight"), EKeys::D, 1.0f);
			AddAxisIfMissing(TEXT("MoveRight"), EKeys::Gamepad_LeftX, 1.0f);

			AddAxisIfMissing(TEXT("Turn"), EKeys::MouseX, 1.0f);
			AddAxisIfMissing(TEXT("LookUp"), EKeys::MouseY, -1.0f);
		}
	}

	PlayerInputComponent->BindAxis(TEXT("MoveForward"), this, &AGWM_LevelCharacter::MoveForwardAxis);
	PlayerInputComponent->BindAxis(TEXT("MoveRight"), this, &AGWM_LevelCharacter::MoveRightAxis);

	PlayerInputComponent->BindAxis(TEXT("Turn"), this, &APawn::AddControllerYawInput);
	PlayerInputComponent->BindAxis(TEXT("LookUp"), this, &APawn::AddControllerPitchInput);

	PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &ACharacter::Jump);
	PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Released, this, &ACharacter::StopJumping);

	PlayerInputComponent->BindKey(EKeys::LeftShift, IE_Pressed, this, &AGWM_LevelCharacter::StartSprint);
	PlayerInputComponent->BindKey(EKeys::LeftShift, IE_Released, this, &AGWM_LevelCharacter::StopSprint);
}

void AGWM_LevelCharacter::MoveForwardAxis(float Value)
{
	if (!Controller || Value == 0.0f) return;

	const FRotator Rotation = Controller->GetControlRotation();
	const FRotator YawRotation(0.0f, Rotation.Yaw, 0.0f);
	const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
	AddMovementInput(Direction, Value);
}

void AGWM_LevelCharacter::MoveRightAxis(float Value)
{
	if (!Controller || Value == 0.0f) return;

	const FRotator Rotation = Controller->GetControlRotation();
	const FRotator YawRotation(0.0f, Rotation.Yaw, 0.0f);
	const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);
	AddMovementInput(Direction, Value);
}

void AGWM_LevelCharacter::StartSprint()
{
	bIsSprinting = true;
	ApplyEffectiveWalkSpeed();
	if (!HasAuthority()) Server_SetSprintState(true);
}

void AGWM_LevelCharacter::StopSprint()
{
	bIsSprinting = false;
	ApplyEffectiveWalkSpeed();
	if (!HasAuthority()) Server_SetSprintState(false);
}

void AGWM_LevelCharacter::SetMovementSpeedMultiplier(float InMultiplier)
{
	if (!FMath::IsFinite(InMultiplier)) return;

	MovementSpeedMultiplier = FMath::Clamp(
		InMultiplier,
		GWM_LevelCharacterConstants::MinSpeedMultiplier,
		GWM_LevelCharacterConstants::MaxSpeedMultiplier);
	ApplyEffectiveWalkSpeed();
	if (!HasAuthority()) Server_SetMovementSpeedMultiplier(MovementSpeedMultiplier);
}

bool AGWM_LevelCharacter::Server_SetSprintState_Validate(bool bInSprinting)
{
	(void)bInSprinting;
	return true;
}

void AGWM_LevelCharacter::Server_SetSprintState_Implementation(bool bInSprinting)
{
	bIsSprinting = bInSprinting;
	ApplyEffectiveWalkSpeed();
}

bool AGWM_LevelCharacter::Server_SetMovementSpeedMultiplier_Validate(float InMultiplier)
{
	if (!FMath::IsFinite(InMultiplier)) return false;
	return InMultiplier >= GWM_LevelCharacterConstants::MinSpeedMultiplier
		&& InMultiplier <= GWM_LevelCharacterConstants::MaxSpeedMultiplier;
}

void AGWM_LevelCharacter::Server_SetMovementSpeedMultiplier_Implementation(float InMultiplier)
{
#if !UE_BUILD_SHIPPING
	if (!FMath::IsFinite(InMultiplier)) return;
	MovementSpeedMultiplier = FMath::Clamp(
		InMultiplier,
		GWM_LevelCharacterConstants::MinSpeedMultiplier,
		GWM_LevelCharacterConstants::MaxSpeedMultiplier);
	ApplyEffectiveWalkSpeed();
#else
	(void)InMultiplier;
#endif
}

bool AGWM_LevelCharacter::Server_SetMaxWalkSpeed_Validate(float NewSpeed)
{
	if (!FMath::IsFinite(NewSpeed)) return false;
	const float MinAllowed = FMath::Max(1.0f, FMath::Min(NormalWalkSpeed, SprintWalkSpeed) * GWM_LevelCharacterConstants::MinSpeedMultiplier);
	const float MaxAllowed = FMath::Max(NormalWalkSpeed, SprintWalkSpeed) * GWM_LevelCharacterConstants::MaxSpeedMultiplier;
	return NewSpeed >= MinAllowed && NewSpeed <= MaxAllowed;
}

void AGWM_LevelCharacter::Server_SetMaxWalkSpeed_Implementation(float NewSpeed)
{
	if (!FMath::IsFinite(NewSpeed)) return;
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp) return;

#if UE_BUILD_SHIPPING
	const float MinShippingSpeed = FMath::Min(NormalWalkSpeed, SprintWalkSpeed);
	const float MaxShippingSpeed = FMath::Max(NormalWalkSpeed, SprintWalkSpeed);
	const float ClampedSpeed = FMath::Clamp(NewSpeed, MinShippingSpeed, MaxShippingSpeed);
	bIsSprinting = (ClampedSpeed > NormalWalkSpeed + KINDA_SMALL_NUMBER);
	MoveComp->MaxWalkSpeed = ClampedSpeed;
#else
	const float MinAllowed = FMath::Max(1.0f, FMath::Min(NormalWalkSpeed, SprintWalkSpeed) * GWM_LevelCharacterConstants::MinSpeedMultiplier);
	const float MaxAllowed = FMath::Max(NormalWalkSpeed, SprintWalkSpeed) * GWM_LevelCharacterConstants::MaxSpeedMultiplier;
	const float ClampedSpeed = FMath::Clamp(NewSpeed, MinAllowed, MaxAllowed);
	MoveComp->MaxWalkSpeed = ClampedSpeed;
	bIsSprinting = (ClampedSpeed > GetEffectiveNormalWalkSpeed() + KINDA_SMALL_NUMBER);
#endif
}
