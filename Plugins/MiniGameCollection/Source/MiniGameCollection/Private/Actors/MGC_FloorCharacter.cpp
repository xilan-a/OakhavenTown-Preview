// Copyright @Cooker Dev

#include "Actors/MGC_FloorCharacter.h"

#include "Actors/MGC_FloorArena.h"
#include "Actors/MGC_FloorGameState.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Solvers/MGC_InputLibrary.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

AMGC_FloorCharacter::AMGC_FloorCharacter()
{
	PrimaryActorTick.bCanEverTick = false;

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	GetCharacterMovement()->BrakingDecelerationWalking = 1600.f;
	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.f, 720.f, 0.f);

	BodyVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyVisual"));
	BodyVisual->SetupAttachment(GetCapsuleComponent());
	BodyVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BodyVisual->SetRelativeLocation(FVector(0.f, 0.f, -12.f));
	BodyVisual->SetRelativeScale3D(FVector(0.72f, 0.72f, 1.35f));

	HeadVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeadVisual"));
	HeadVisual->SetupAttachment(GetCapsuleComponent());
	HeadVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HeadVisual->SetRelativeLocation(FVector(0.f, 0.f, 72.f));
	HeadVisual->SetRelativeScale3D(FVector(0.42f, 0.42f, 0.42f));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderMesh.Succeeded()) BodyVisual->SetStaticMesh(CylinderMesh.Object);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereMesh.Succeeded()) HeadVisual->SetStaticMesh(SphereMesh.Object);

	// 斜俯视跟随相机：支持鼠标水平/俯仰环视场地
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(GetCapsuleComponent());
	CameraBoom->TargetArmLength = 780.f;
	CameraBoom->SocketOffset = FVector(0.f, 0.f, 160.f);
	CameraBoom->SetRelativeRotation(FRotator(-35.f, 0.f, 0.f));
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bDoCollisionTest = false;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
}

void AMGC_FloorCharacter::BeginPlay()
{
	Super::BeginPlay();

	ApplyMovementConfig();
	RefreshSeatTint();

	if (APlayerController* PC = Cast<APlayerController>(Controller))
	{
		if (PC->IsLocalController())
		{
			FRotator CtrlRot = PC->GetControlRotation();
			if (FMath::Abs(FMath::UnwindDegrees(CtrlRot.Pitch)) < 5.f)
			{
				CtrlRot.Pitch = -35.f;
				PC->SetControlRotation(CtrlRot);
			}
		}
	}
}

void AMGC_FloorCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	RefreshSeatTint();

	if (APlayerController* PC = Cast<APlayerController>(NewController))
	{
		FRotator InitialRot = GetActorRotation();
		InitialRot.Pitch = -35.f;
		InitialRot.Roll = 0.f;
		PC->SetControlRotation(InitialRot);
		PC->ClientSetRotation(InitialRot, true);
	}
}

void AMGC_FloorCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	RefreshSeatTint();
}

void AMGC_FloorCharacter::RefreshSeatTint()
{
	static const FLinearColor SeatPalette[8] = {
		FLinearColor(0.20f, 0.65f, 1.00f),
		FLinearColor(1.00f, 0.35f, 0.30f),
		FLinearColor(0.25f, 0.85f, 0.45f),
		FLinearColor(1.00f, 0.80f, 0.20f),
		FLinearColor(0.75f, 0.35f, 0.95f),
		FLinearColor(1.00f, 0.55f, 0.15f),
		FLinearColor(0.20f, 0.90f, 0.88f),
		FLinearColor(0.95f, 0.40f, 0.70f)
	};

	const AMGC_PlayerStateBase* PS = GetPlayerState<AMGC_PlayerStateBase>();
	const int32 SeatIdx = (PS && PS->SeatIndex >= 0) ? (PS->SeatIndex % 8) : 0;
	const FLinearColor Tint = SeatPalette[SeatIdx];

	if (BodyVisual && !BodyMID)
	{
		BodyMID = BodyVisual->CreateAndSetMaterialInstanceDynamic(0);
		if (BodyMID && HeadVisual) HeadVisual->SetMaterial(0, BodyMID);
	}
	if (BodyMID)
	{
		BodyMID->SetVectorParameterValue(TEXT("Color"), Tint);
		BodyMID->SetVectorParameterValue(TEXT("BaseColor"), Tint);
	}
}

void AMGC_FloorCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!EnhancedInput) return;

	InputContext = UMGC_InputLibrary::BuildMoveContext(this, IA_Move, IA_Jump);

	IA_Look = NewObject<UInputAction>(this);
	IA_Look->ValueType = EInputActionValueType::Axis2D;
	if (InputContext)
	{
		auto AddNegateY = [this](FEnhancedActionKeyMapping& Mapping)
		{
			UInputModifierNegate* Neg = NewObject<UInputModifierNegate>(InputContext);
			Neg->bX = false;
			Neg->bY = true;
			Neg->bZ = false;
			Mapping.Modifiers.Add(Neg);
		};
		AddNegateY(InputContext->MapKey(IA_Look, EKeys::Mouse2D));
		AddNegateY(InputContext->MapKey(IA_Look, EKeys::Gamepad_Right2D));
	}

	EnhancedInput->BindAction(IA_Move, ETriggerEvent::Triggered, this, &AMGC_FloorCharacter::Move);
	EnhancedInput->BindAction(IA_Look, ETriggerEvent::Triggered, this, &AMGC_FloorCharacter::Look);
	EnhancedInput->BindAction(IA_Jump, ETriggerEvent::Started, this, &AMGC_FloorCharacter::HandleJumpStarted);
	EnhancedInput->BindAction(IA_Jump, ETriggerEvent::Completed, this, &ACharacter::StopJumping);

	if (IsLocallyControlled())
	{
		UMGC_InputLibrary::AddContextToLocalPlayer(InputContext, Cast<APlayerController>(Controller), 0);
	}
}

void AMGC_FloorCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (InputContext)
	{
		UMGC_InputLibrary::RemoveContextFromLocalPlayer(InputContext, Cast<APlayerController>(Controller));
	}
	Super::EndPlay(EndPlayReason);
}

void AMGC_FloorCharacter::UnPossessed()
{
	// Bug#6：Super::UnPossessed 内会先 SetController(nullptr)，先取 PC 再调 Super
	APlayerController* PC = Cast<APlayerController>(Controller);
	Super::UnPossessed();

	// 销毁路径（RespawnSeatedPlayersToGrid / Logout）先 UnPossess 再 Destroy：
	// 若只依赖 EndPlay，届时 Controller 已空，IMC 移除失效并 GC 钉住旧 pawn。
	// 此刻 Controller 仍有效，先把输入上下文摘掉；EndPlay 的移除保留作双保险。
	if (InputContext && PC)
	{
		UMGC_InputLibrary::RemoveContextFromLocalPlayer(InputContext, PC);
	}
}

void AMGC_FloorCharacter::Move(const FInputActionValue& Value)
{
	if (!Controller) return;
	if (const AMGC_FloorGameState* FloorGS = GetWorld() ? GetWorld()->GetGameState<AMGC_FloorGameState>() : nullptr)
	{
		if (FloorGS->GetFloorPhase() == EMGC_FloorPhase::Countdown || FloorGS->GetFloorPhase() == EMGC_FloorPhase::Finished) return;
	}

	const FVector2D Axis = Value.Get<FVector2D>();
	const FRotator YawRot(0.f, Controller->GetControlRotation().Yaw, 0.f);
	AddMovementInput(YawRot.RotateVector(FVector::ForwardVector), Axis.X);
	AddMovementInput(YawRot.RotateVector(FVector::RightVector), Axis.Y);
}

void AMGC_FloorCharacter::Look(const FInputActionValue& Value)
{
	if (!Controller) return;
	const FVector2D LookAxis = Value.Get<FVector2D>();
	AddControllerYawInput(LookAxis.X);
	if (APlayerController* PC = Cast<APlayerController>(Controller))
	{
		FRotator Rot = PC->GetControlRotation();
		const float NewPitch = FMath::Clamp(FMath::UnwindDegrees(Rot.Pitch) + LookAxis.Y, -75.f, -12.f);
		Rot.Pitch = NewPitch;
		Rot.Roll = 0.f;
		PC->SetControlRotation(Rot);
	}
}

void AMGC_FloorCharacter::HandleJumpStarted()
{
	if (const AMGC_FloorGameState* FloorGS = GetWorld() ? GetWorld()->GetGameState<AMGC_FloorGameState>() : nullptr)
	{
		if (FloorGS->GetFloorPhase() == EMGC_FloorPhase::Countdown || FloorGS->GetFloorPhase() == EMGC_FloorPhase::Finished) return;
	}
	Jump();
}

void AMGC_FloorCharacter::ApplyMovementConfig()
{
	const UWorld* World = GetWorld();
	const AMGC_FloorArena* Arena = World ? AMGC_FloorArena::Get(World) : nullptr;
	if (!Arena) return;

	const FMGC_FloorConfig& Config = Arena->Config;
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->MaxWalkSpeed = Config.MoveSpeed;
		Movement->JumpZVelocity = FMath::Sqrt(2.f * FMath::Abs(Movement->GetGravityZ()) * FMath::Max(Config.JumpHeight, 1.f));
		Movement->AirControl = Config.AirControl;
	}
}
