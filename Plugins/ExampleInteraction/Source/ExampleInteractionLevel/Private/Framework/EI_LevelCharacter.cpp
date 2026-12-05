// Copyright Epic Games, Inc. All Rights Reserved.

#include "Framework/EI_LevelCharacter.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Data/EI_InteractionKey.h"
#include "Settings/EI_InteractionSettings.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Net/UnrealNetwork.h"
#include "Framework/EI_LevelPlayerController.h"
#include "UI/EI_LevelControlCenterWidget.h"
#include "Utils/EI_LevelFontUtils.h"
#include "EnhancedInputComponent.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"

AEI_LevelCharacter::AEI_LevelCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetNetUpdateFrequency(100.0f);
	SetMinNetUpdateFrequency(30.0f);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
	GetCharacterMovement()->JumpZVelocity = 600.f;
	GetCharacterMovement()->AirControl = 0.2f;

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 300.0f;
	CameraBoom->SocketOffset = FVector(0.f, 50.f, 50.f);
	CameraBoom->bUsePawnControlRotation = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	InteractorComponent = CreateDefaultSubobject<UEI_InteractorComponent>(TEXT("InteractorComponent"));
	InteractorComponent->DetectionBoxForwardOffset = 130.0f;
	InteractorComponent->DetectionBoxHalfExtent = FVector(110.0f, 110.0f, 120.0f);

	// 关键修复：无论外部 SkeletalMesh 是否存在，始终设置 -90 度相对旋转以匹配 MeshForwardYawOffset(90度)！
	GetMesh()->SetRelativeLocation(FVector(0.f, 0.f, -90.f));
	GetMesh()->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
}

void AEI_LevelCharacter::BeginPlay()
{
	Super::BeginPlay();

	// 若未找到外部 Mannequin 骨骼网格体且非专用服务器，则动态挂载一个瞬态青蓝色圆柱替身与独立朝向箭头
	if (!IsRunningDedicatedServer() && !GetMesh()->GetSkeletalMeshAsset())
	{
		UStaticMeshComponent* FallbackBody = NewObject<UStaticMeshComponent>(this, TEXT("FallbackAvatarBody"), RF_Transient);
		if (IsValid(FallbackBody))
		{
			FallbackBody->SetupAttachment(RootComponent);
			FallbackBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			FallbackBody->SetRelativeLocation(FVector(0.f, 0.f, 0.f));
			FallbackBody->SetRelativeScale3D(FVector(0.65f, 0.65f, 1.65f));
			if (UStaticMesh* CylMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
			{
				FallbackBody->SetStaticMesh(CylMesh);
			}
			FallbackBody->RegisterComponent();
			FEI_LevelFontUtils::ApplyColorToMesh(FallbackBody, FLinearColor(0.05f, 0.55f, 0.95f));
		}

		// 直接挂在 RootComponent 下避免继承圆柱体非均匀缩放拉伸
		UStaticMeshComponent* FallbackNose = NewObject<UStaticMeshComponent>(this, TEXT("FallbackAvatarNose"), RF_Transient);
		if (IsValid(FallbackNose))
		{
			FallbackNose->SetupAttachment(RootComponent);
			FallbackNose->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			FallbackNose->SetRelativeLocation(FVector(36.f, 0.f, 38.f));
			FallbackNose->SetRelativeScale3D(FVector(0.24f, 0.24f, 0.24f));
			if (UStaticMesh* ConeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone")))
			{
				FallbackNose->SetStaticMesh(ConeMesh);
				FallbackNose->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
			}
			FallbackNose->RegisterComponent();
			FEI_LevelFontUtils::ApplyColorToMesh(FallbackNose, FLinearColor(1.0f, 0.85f, 0.1f));
		}
	}

	if (IsValid(InteractorComponent))
	{
		InteractorComponent->SetDetectionMode(EEI_DetectionMode::DM_CharacterProximity);
		InteractorComponent->OnInteractionFailed.RemoveDynamic(this, &AEI_LevelCharacter::HandleInteractorFailed);
		InteractorComponent->OnInteractionFailed.AddDynamic(this, &AEI_LevelCharacter::HandleInteractorFailed);
		if (IsLocallyControlled())
		{
			InteractorComponent->SetDetectionActive(true);
		}
	}
}

void AEI_LevelCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(InteractorComponent))
	{
		InteractorComponent->OnInteractionFailed.RemoveDynamic(this, &AEI_LevelCharacter::HandleInteractorFailed);
	}
	StopAligning();
	Super::EndPlay(EndPlayReason);
}

void AEI_LevelCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bIsAligning) return;

	if (AligningTargetComponent.IsValid())
	{
		const EEI_InteractionPhase VisualPhase = AligningTargetComponent->GetVisualPhase();
		const EEI_InteractionPhase AuthPhase = AligningTargetComponent->GetCurrentPhase();
		if (VisualPhase != EEI_InteractionPhase::Aligning && AuthPhase != EEI_InteractionPhase::Aligning)
		{
			StopAligning();
			return;
		}
	}

	const FVector CurrentLoc = GetActorLocation();
	const FRotator CurrentRot = GetActorRotation();

	const FVector TargetLoc = DesiredAlignTransform.GetLocation();
	const FRotator TargetRot = DesiredAlignTransform.GetRotation().Rotator();

	FVector NewLoc = FMath::VInterpTo(CurrentLoc, TargetLoc, DeltaSeconds, 8.0f);
	NewLoc.Z = CurrentLoc.Z;
	FRotator NewRot = FMath::RInterpTo(CurrentRot, TargetRot, DeltaSeconds, 8.0f);
	NewRot.Pitch = 0.f;
	NewRot.Roll = 0.f;

	// 使用碰撞 Sweep 移动取代无保护 TeleportPhysics，杜绝穿模与物理瞬移
	SetActorLocationAndRotation(NewLoc, NewRot, true, nullptr, ETeleportType::None);

	AlignRemainingTime -= DeltaSeconds;
	if (AlignRemainingTime <= 0.0f) StopAligning();
}

void AEI_LevelCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AEI_LevelCharacter, OwnedGameplayTags);
}

void AEI_LevelCharacter::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AppendTags(OwnedGameplayTags);
}

bool AEI_LevelCharacter::HasMatchingGameplayTag(FGameplayTag TagToCheck) const
{
	return OwnedGameplayTags.HasTag(TagToCheck);
}

bool AEI_LevelCharacter::HasAllMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const
{
	return OwnedGameplayTags.HasAll(TagContainer);
}

bool AEI_LevelCharacter::HasAnyMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const
{
	return OwnedGameplayTags.HasAny(TagContainer);
}

void AEI_LevelCharacter::AddGameplayTag(const FGameplayTag& InTag)
{
	if (!HasAuthority() || !InTag.IsValid()) return;
	OwnedGameplayTags.AddTag(InTag);
	NotifyLocalControlCenterRefresh();
}

void AEI_LevelCharacter::RemoveGameplayTag(const FGameplayTag& InTag)
{
	if (!HasAuthority() || !InTag.IsValid()) return;
	OwnedGameplayTags.RemoveTag(InTag);
	NotifyLocalControlCenterRefresh();
}

void AEI_LevelCharacter::ToggleGameplayTag(const FGameplayTag& InTag)
{
	if (!HasAuthority() || !InTag.IsValid()) return;
	if (OwnedGameplayTags.HasTag(InTag)) OwnedGameplayTags.RemoveTag(InTag);
	else OwnedGameplayTags.AddTag(InTag);
	NotifyLocalControlCenterRefresh();
}

void AEI_LevelCharacter::OnRep_OwnedGameplayTags()
{
	NotifyLocalControlCenterRefresh();
}

void AEI_LevelCharacter::NotifyLocalControlCenterRefresh()
{
	if (AEI_LevelPlayerController* PC = Cast<AEI_LevelPlayerController>(GetController()))
	{
		if (PC->IsLocalController())
		{
			if (UEI_LevelControlCenterWidget* CC = PC->GetControlCenterWidget()) CC->RefreshPanelStatus();
		}
	}
}

void AEI_LevelCharacter::ToggleViewAndDetectionMode()
{
	bIsFirstPerson = !bIsFirstPerson;
	bUseControllerRotationYaw = bIsFirstPerson;

	if (!HasAuthority() && IsLocallyControlled())
	{
		Server_SetUseControllerRotationYaw(bIsFirstPerson);
	}

	if (bIsFirstPerson)
	{
		if (CameraBoom)
		{
			CameraBoom->TargetArmLength = 0.0f;
			CameraBoom->SocketOffset = FVector::ZeroVector;
		}
		if (InteractorComponent) InteractorComponent->SetDetectionMode(EEI_DetectionMode::DM_CameraProximity);
	}
	else
	{
		if (CameraBoom)
		{
			CameraBoom->TargetArmLength = 300.0f;
			CameraBoom->SocketOffset = FVector(0.f, 50.f, 50.f);
		}
		if (InteractorComponent) InteractorComponent->SetDetectionMode(EEI_DetectionMode::DM_CharacterProximity);
	}
}

bool AEI_LevelCharacter::Server_SetUseControllerRotationYaw_Validate(bool bInUseControllerRotationYaw)
{
	(void)bInUseControllerRotationYaw;
	return true;
}

void AEI_LevelCharacter::Server_SetUseControllerRotationYaw_Implementation(bool bInUseControllerRotationYaw)
{
	bUseControllerRotationYaw = bInUseControllerRotationYaw;
}

void AEI_LevelCharacter::CycleInteractionOption(bool bForward)
{
	if (InteractorComponent) InteractorComponent->CycleInteractionOption(bForward);
}

void AEI_LevelCharacter::StartAligningToTarget(const FTransform& TargetSyncTransform, float AlignDuration, UEI_InteractableComponent* TargetComponent)
{
	DesiredAlignTransform = TargetSyncTransform;
	AlignRemainingTime = FMath::Max(0.1f, AlignDuration);
	AligningTargetComponent = TargetComponent;
	bIsAligning = true;
}

void AEI_LevelCharacter::StopAligning()
{
	bIsAligning = false;
	AlignRemainingTime = 0.f;
	AligningTargetComponent.Reset();
}

void AEI_LevelCharacter::HandleInteractorFailed(UEI_InteractorComponent* Interactor, AActor* TargetActor, EEI_InteractionTriggerType FailType)
{
	(void)Interactor;
	(void)TargetActor;
	(void)FailType;
	StopAligning();
}

void AEI_LevelCharacter::EnsureDefaultInputActions()
{
	if (!IsValid(MoveInputAction))
	{
		MoveInputAction = NewObject<UInputAction>(this, NAME_None, RF_Transient);
		MoveInputAction->ValueType = EInputActionValueType::Axis2D;
	}
	if (!IsValid(LookInputAction))
	{
		LookInputAction = NewObject<UInputAction>(this, NAME_None, RF_Transient);
		LookInputAction->ValueType = EInputActionValueType::Axis2D;
	}
	if (!IsValid(JumpInputAction))
	{
		JumpInputAction = NewObject<UInputAction>(this, NAME_None, RF_Transient);
		JumpInputAction->ValueType = EInputActionValueType::Boolean;
	}
	if (!IsValid(ToggleViewInputAction))
	{
		ToggleViewInputAction = NewObject<UInputAction>(this, NAME_None, RF_Transient);
		ToggleViewInputAction->ValueType = EInputActionValueType::Boolean;
	}
	if (!IsValid(ScrollUpInputAction))
	{
		ScrollUpInputAction = NewObject<UInputAction>(this, NAME_None, RF_Transient);
		ScrollUpInputAction->ValueType = EInputActionValueType::Boolean;
	}
	if (!IsValid(ScrollDownInputAction))
	{
		ScrollDownInputAction = NewObject<UInputAction>(this, NAME_None, RF_Transient);
		ScrollDownInputAction->ValueType = EInputActionValueType::Boolean;
	}
}

UInputMappingContext* AEI_LevelCharacter::GetOrCreateDefaultInputMappingContext()
{
	EnsureDefaultInputActions();
	if (IsValid(DefaultMappingContext)) return DefaultMappingContext;

	DefaultMappingContext = NewObject<UInputMappingContext>(this, NAME_None, RF_Transient);
	if (!IsValid(DefaultMappingContext)) return nullptr;

	// Move: D (+X), A (-X), W (+Y), S (-Y)
	DefaultMappingContext->MapKey(MoveInputAction, EKeys::D);

	FEnhancedActionKeyMapping& MoveLeft = DefaultMappingContext->MapKey(MoveInputAction, EKeys::A);
	MoveLeft.Modifiers.Add(NewObject<UInputModifierNegate>(DefaultMappingContext, NAME_None, RF_Transient));

	FEnhancedActionKeyMapping& MoveFwd = DefaultMappingContext->MapKey(MoveInputAction, EKeys::W);
	UInputModifierSwizzleAxis* SwizzleW = NewObject<UInputModifierSwizzleAxis>(DefaultMappingContext, NAME_None, RF_Transient);
	SwizzleW->Order = EInputAxisSwizzle::YXZ;
	MoveFwd.Modifiers.Add(SwizzleW);

	FEnhancedActionKeyMapping& MoveBack = DefaultMappingContext->MapKey(MoveInputAction, EKeys::S);
	UInputModifierSwizzleAxis* SwizzleS = NewObject<UInputModifierSwizzleAxis>(DefaultMappingContext, NAME_None, RF_Transient);
	SwizzleS->Order = EInputAxisSwizzle::YXZ;
	MoveBack.Modifiers.Add(SwizzleS);
	MoveBack.Modifiers.Add(NewObject<UInputModifierNegate>(DefaultMappingContext, NAME_None, RF_Transient));

	// Look: Mouse2D
	DefaultMappingContext->MapKey(LookInputAction, EKeys::Mouse2D);

	// Discrete actions
	DefaultMappingContext->MapKey(JumpInputAction, EKeys::SpaceBar);
	DefaultMappingContext->MapKey(ToggleViewInputAction, EKeys::V);
	DefaultMappingContext->MapKey(ScrollUpInputAction, EKeys::MouseScrollUp);
	DefaultMappingContext->MapKey(ScrollDownInputAction, EKeys::MouseScrollDown);

	// 纯 C++ 环境下显式为默认交互动作注册 E 与 F 按键映射，防止未配置蓝图 IMC 时 E/F 键失效
	if (const UEI_InteractionSettings* Settings = UEI_InteractionSettings::Get())
	{
		if (UEI_InteractionKey* DefaultKey = Settings->LoadDefaultInteractionKey())
		{
			if (const UInputAction* InteractAction = DefaultKey->GetInputAction())
			{
				DefaultMappingContext->MapKey(InteractAction, EKeys::E);
				DefaultMappingContext->MapKey(InteractAction, EKeys::F);
			}
		}
	}

	return DefaultMappingContext;
}

void AEI_LevelCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	if (!PlayerInputComponent) return;

	EnsureDefaultInputActions();

	if (UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		EnhancedInput->BindAction(MoveInputAction, ETriggerEvent::Triggered, this, &AEI_LevelCharacter::HandleEnhancedMove);
		EnhancedInput->BindAction(LookInputAction, ETriggerEvent::Triggered, this, &AEI_LevelCharacter::HandleEnhancedLook);
		EnhancedInput->BindAction(JumpInputAction, ETriggerEvent::Started, this, &ACharacter::Jump);
		EnhancedInput->BindAction(JumpInputAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);
		EnhancedInput->BindAction(ToggleViewInputAction, ETriggerEvent::Started, this, &AEI_LevelCharacter::OnToggleView);
		EnhancedInput->BindAction(ScrollUpInputAction, ETriggerEvent::Started, this, &AEI_LevelCharacter::OnScrollUp);
		EnhancedInput->BindAction(ScrollDownInputAction, ETriggerEvent::Started, this, &AEI_LevelCharacter::OnScrollDown);
	}
	else
	{
		// 非 EnhancedInputComponent 兜底，彻底消除 UE 5.9 弃用的 BindAxis 与与 PC 重复的 Tab 绑定
		PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &ACharacter::Jump);
		PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Released, this, &ACharacter::StopJumping);
		PlayerInputComponent->BindKey(EKeys::V, IE_Pressed, this, &AEI_LevelCharacter::OnToggleView);
		PlayerInputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &AEI_LevelCharacter::OnScrollUp);
		PlayerInputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &AEI_LevelCharacter::OnScrollDown);
		PlayerInputComponent->BindKey(EKeys::E, IE_Pressed, this, &AEI_LevelCharacter::OnInteractPressed);
		PlayerInputComponent->BindKey(EKeys::E, IE_Released, this, &AEI_LevelCharacter::OnInteractReleased);
		PlayerInputComponent->BindKey(EKeys::F, IE_Pressed, this, &AEI_LevelCharacter::OnInteractPressed);
		PlayerInputComponent->BindKey(EKeys::F, IE_Released, this, &AEI_LevelCharacter::OnInteractReleased);
	}

	if (AEI_LevelPlayerController* LevelPC = Cast<AEI_LevelPlayerController>(GetController()))
	{
		LevelPC->EnsureLevelInputMappingContextRegistered(this);
	}

	if (IsValid(InteractorComponent))
	{
		InteractorComponent->TryBindInteractionInput();
	}
}

void AEI_LevelCharacter::HandleEnhancedMove(const FInputActionValue& Value)
{
	const FVector2D MoveAxis = Value.Get<FVector2D>();
	if (!FMath::IsNearlyZero(MoveAxis.Y)) MoveForward(MoveAxis.Y);
	if (!FMath::IsNearlyZero(MoveAxis.X)) MoveRight(MoveAxis.X);
}

void AEI_LevelCharacter::HandleEnhancedLook(const FInputActionValue& Value)
{
	const FVector2D LookAxis = Value.Get<FVector2D>();
	if (!FMath::IsNearlyZero(LookAxis.X)) TurnAtRate(LookAxis.X);
	if (!FMath::IsNearlyZero(LookAxis.Y)) LookUpAtRate(-LookAxis.Y);
}

void AEI_LevelCharacter::MoveForward(float Value)
{
	if ((Controller != nullptr) && (Value != 0.0f))
	{
		const FRotator Rotation = Controller->GetControlRotation();
		const FRotator YawRotation(0, Rotation.Yaw, 0);
		const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
		AddMovementInput(Direction, Value);
	}
}

void AEI_LevelCharacter::MoveRight(float Value)
{
	if ((Controller != nullptr) && (Value != 0.0f))
	{
		const FRotator Rotation = Controller->GetControlRotation();
		const FRotator YawRotation(0, Rotation.Yaw, 0);
		const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);
		AddMovementInput(Direction, Value);
	}
}

void AEI_LevelCharacter::TurnAtRate(float Rate)
{
	AddControllerYawInput(Rate);
}

void AEI_LevelCharacter::LookUpAtRate(float Rate)
{
	AddControllerPitchInput(Rate);
}

void AEI_LevelCharacter::OnScrollUp()
{
	CycleInteractionOption(true);
}

void AEI_LevelCharacter::OnScrollDown()
{
	CycleInteractionOption(false);
}

void AEI_LevelCharacter::OnToggleView()
{
	ToggleViewAndDetectionMode();
}

void AEI_LevelCharacter::OnInteractPressed()
{
	if (!InteractorComponent || InteractorComponent->bInteractionInputBound) return;
	InteractorComponent->HandleDefaultKeyInputPressed();
}

void AEI_LevelCharacter::OnInteractReleased()
{
	if (!InteractorComponent || InteractorComponent->bInteractionInputBound) return;
	InteractorComponent->HandleDefaultKeyInputReleased();
}
