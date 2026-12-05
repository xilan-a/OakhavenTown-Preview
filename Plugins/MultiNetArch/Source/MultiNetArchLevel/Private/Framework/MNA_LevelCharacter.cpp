// Copyright Cooker Team. All Rights Reserved.

#include "Framework/MNA_LevelCharacter.h"
#include "Framework/MNA_LevelPlayerController.h"
#include "Framework/MNA_LevelPlayerState.h"
#include "Actors/MNA_LevelArenaBuilder.h"
#include "Actors/MNA_LevelTestActors.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/SpringArmComponent.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "InputCoreTypes.h"
#include "EngineUtils.h"

// ============================================================================
// Network-Predicted Sprint Movement Component (FSavedMove_Character)
// ============================================================================

void FMNA_LevelSavedMove::Clear()
{
	Super::Clear();
	bSavedWantsToSprint = 0;
}

uint8 FMNA_LevelSavedMove::GetCompressedFlags() const
{
	uint8 Result = Super::GetCompressedFlags();
	if (bSavedWantsToSprint) Result |= FLAG_Custom_0;
	return Result;
}

bool FMNA_LevelSavedMove::CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* InCharacter, float MaxDelta) const
{
	const FMNA_LevelSavedMove* NewLevelMove = static_cast<const FMNA_LevelSavedMove*>(NewMove.Get());
	if (NewLevelMove && bSavedWantsToSprint != NewLevelMove->bSavedWantsToSprint) return false;
	return Super::CanCombineWith(NewMove, InCharacter, MaxDelta);
}

void FMNA_LevelSavedMove::SetMoveFor(
	ACharacter* C,
	float InDeltaTime,
	FVector const& NewAccel,
	FNetworkPredictionData_Client_Character& ClientData)
{
	Super::SetMoveFor(C, InDeltaTime, NewAccel, ClientData);
	if (const UMNA_LevelCharacterMovementComponent* MoveComp = C ? Cast<UMNA_LevelCharacterMovementComponent>(C->GetCharacterMovement()) : nullptr)
	{
		bSavedWantsToSprint = MoveComp->IsSprinting() ? 1 : 0;
	}
}

void FMNA_LevelSavedMove::PrepMoveFor(ACharacter* C)
{
	Super::PrepMoveFor(C);
	if (UMNA_LevelCharacterMovementComponent* MoveComp = C ? Cast<UMNA_LevelCharacterMovementComponent>(C->GetCharacterMovement()) : nullptr)
	{
		MoveComp->SetWantsToSprint(bSavedWantsToSprint != 0);
	}
}

FMNA_LevelNetworkPredictionData_Client::FMNA_LevelNetworkPredictionData_Client(const UCharacterMovementComponent& ClientMovement)
	: Super(ClientMovement)
{
}

FSavedMovePtr FMNA_LevelNetworkPredictionData_Client::AllocateNewMove()
{
	return FSavedMovePtr(new FMNA_LevelSavedMove());
}

UMNA_LevelCharacterMovementComponent::UMNA_LevelCharacterMovementComponent()
	: bWantsToSprint(0)
{
	bOrientRotationToMovement = true;
	RotationRate = FRotator(0.0f, 540.0f, 0.0f);
	JumpZVelocity = 520.0f;
	AirControl = 0.35f;
	MaxWalkSpeed = DefaultWalkSpeed;
}

float UMNA_LevelCharacterMovementComponent::GetMaxSpeed() const
{
	if (MovementMode == MOVE_Walking || MovementMode == MOVE_NavWalking)
	{
		return bWantsToSprint ? SprintWalkSpeed : DefaultWalkSpeed;
	}
	return Super::GetMaxSpeed();
}

void UMNA_LevelCharacterMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
	Super::UpdateFromCompressedFlags(Flags);
	bWantsToSprint = (Flags & FSavedMove_Character::FLAG_Custom_0) != 0 ? 1 : 0;
}

FNetworkPredictionData_Client* UMNA_LevelCharacterMovementComponent::GetPredictionData_Client() const
{
	if (ClientPredictionData == nullptr)
	{
		UMNA_LevelCharacterMovementComponent* MutableThis = const_cast<UMNA_LevelCharacterMovementComponent*>(this);
		MutableThis->ClientPredictionData = new FMNA_LevelNetworkPredictionData_Client(*this);
	}
	return ClientPredictionData;
}

// ============================================================================
// AMNA_LevelCharacter
// ============================================================================

AMNA_LevelCharacter::AMNA_LevelCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UMNA_LevelCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;

	GetCapsuleComponent()->InitCapsuleSize(42.0f, 92.0f);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
		MoveComp->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
		MoveComp->JumpZVelocity = 520.0f;
		MoveComp->AirControl = 0.35f;
		MoveComp->MaxWalkSpeed = UMNA_LevelCharacterMovementComponent::DefaultWalkSpeed;
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));

	BodyVisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyVisualMesh"));
	BodyVisualMesh->SetupAttachment(RootComponent);
	BodyVisualMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -20.0f));
	BodyVisualMesh->SetRelativeScale3D(FVector(0.72f, 0.72f, 1.15f));
	BodyVisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CylinderFinder.Succeeded()) BodyVisualMesh->SetStaticMesh(CylinderFinder.Object);

	HeadVisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeadVisualMesh"));
	HeadVisualMesh->SetupAttachment(RootComponent);
	HeadVisualMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 56.0f));
	HeadVisualMesh->SetRelativeScale3D(FVector(0.52f, 0.52f, 0.52f));
	HeadVisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (SphereFinder.Succeeded()) HeadVisualMesh->SetStaticMesh(SphereFinder.Object);

	VisorVisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisorVisualMesh"));
	VisorVisualMesh->SetupAttachment(HeadVisualMesh);
	VisorVisualMesh->SetRelativeLocation(FVector(36.0f, 0.0f, 8.0f));
	VisorVisualMesh->SetRelativeScale3D(FVector(0.35f, 0.72f, 0.25f));
	VisorVisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CubeFinder.Succeeded()) VisorVisualMesh->SetStaticMesh(CubeFinder.Object);

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->SetRelativeLocation(FVector(0.0f, 0.0f, 45.0f));
	CameraBoom->TargetArmLength = 390.0f;
	CameraBoom->SocketOffset = FVector(0.0f, 45.0f, 58.0f);
	CameraBoom->bUsePawnControlRotation = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	OverheadNameplate = CreateDefaultSubobject<UMNA_LevelWorldWidgetComponent>(TEXT("OverheadNameplate"));
	OverheadNameplate->SetupAttachment(RootComponent);
	OverheadNameplate->SetRelativeLocation(FVector(0.0f, 0.0f, 128.0f));
	OverheadNameplate->ConfigureCard(FIntPoint(600, 126), 0.26f, false, 550.0f, 20, 18, 22, true);
	OverheadNameplate->SetCardContent(
		TEXT(""),
		TEXT(""),
		TEXT("[联机玩家]"),
		FLinearColor(0.25f, 0.78f, 1.0f, 1.0f),
		FLinearColor(0.55f, 0.92f, 1.0f, 1.0f));
}

void AMNA_LevelCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMNA_LevelCharacter, ReplicatedAccentColor);
}

void AMNA_LevelCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (IsRunningDedicatedServer())
	{
		SetActorTickEnabled(false);
		return;
	}
	ApplyAccentColorVisuals(ReplicatedAccentColor);
	RefreshOverheadBadge();
}

void AMNA_LevelCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	if (HasAuthority())
	{
		if (const AMNA_LevelPlayerState* LevelPS = GetPlayerState<AMNA_LevelPlayerState>())
		{
			if (LevelPS->GetShowcaseColorSlotIndex() != INDEX_NONE)
			{
				SetCharacterAccentColor(AMNA_LevelPlayerState::GetPaletteColorForSlot(LevelPS->GetShowcaseColorSlotIndex()));
			}
		}
	}
	if (!IsRunningDedicatedServer()) RefreshOverheadBadge();
}

void AMNA_LevelCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	if (!IsRunningDedicatedServer()) RefreshOverheadBadge();
}

void AMNA_LevelCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (IsRunningDedicatedServer()) return;

	BadgeRefreshAccumulator += DeltaSeconds;
	if (BadgeRefreshAccumulator >= 0.25f)
	{
		BadgeRefreshAccumulator = 0.0f;
		RefreshOverheadBadge();
	}

	if (OverheadNameplate) OverheadNameplate->FaceLocalPlayerCamera();
}

void AMNA_LevelCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	if (!PlayerInputComponent) return;

	PlayerInputComponent->BindAxis(TEXT("MoveForward"), this, &AMNA_LevelCharacter::MoveForward);
	PlayerInputComponent->BindAxis(TEXT("MoveRight"), this, &AMNA_LevelCharacter::MoveRight);
	PlayerInputComponent->BindAxis(TEXT("Turn"), this, &AMNA_LevelCharacter::TurnMouse);
	PlayerInputComponent->BindAxis(TEXT("LookUp"), this, &AMNA_LevelCharacter::LookUpMouse);
	PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &AMNA_LevelCharacter::HandleJumpPressed);
	PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Released, this, &ACharacter::StopJumping);
	PlayerInputComponent->BindKey(EKeys::LeftShift, IE_Pressed, this, &AMNA_LevelCharacter::StartSprinting);
	PlayerInputComponent->BindKey(EKeys::LeftShift, IE_Released, this, &AMNA_LevelCharacter::StopSprinting);
}

bool AMNA_LevelCharacter::IsGameplayInputBlocked() const
{
	if (const AMNA_LevelPlayerController* LevelPC = Cast<AMNA_LevelPlayerController>(Controller))
	{
		return LevelPC->IsGameplayHotkeyBlocked();
	}
	const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	return LobbyState && LobbyState->IsMandatoryVoteActive();
}

void AMNA_LevelCharacter::MoveForward(float Value)
{
	if (!Controller || FMath::IsNearlyZero(Value)) return;
	if (IsGameplayInputBlocked()) return;

	const FRotator YawRot(0.0f, Controller->GetControlRotation().Yaw, 0.0f);
	const FVector Direction = FRotationMatrix(YawRot).GetUnitAxis(EAxis::X);
	AddMovementInput(Direction, Value);
}

void AMNA_LevelCharacter::MoveRight(float Value)
{
	if (!Controller || FMath::IsNearlyZero(Value)) return;
	if (IsGameplayInputBlocked()) return;

	const FRotator YawRot(0.0f, Controller->GetControlRotation().Yaw, 0.0f);
	const FVector Direction = FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y);
	AddMovementInput(Direction, Value);
}

void AMNA_LevelCharacter::TurnMouse(float Value)
{
	if (FMath::IsNearlyZero(Value) || IsGameplayInputBlocked()) return;
	AddControllerYawInput(Value);
}

void AMNA_LevelCharacter::LookUpMouse(float Value)
{
	if (FMath::IsNearlyZero(Value) || IsGameplayInputBlocked()) return;
	AddControllerPitchInput(Value);
}

void AMNA_LevelCharacter::TurnAtRate(float Value)
{
	if (!GetWorld() || FMath::IsNearlyZero(Value) || IsGameplayInputBlocked()) return;
	AddControllerYawInput(Value * 45.0f * GetWorld()->GetDeltaSeconds());
}

void AMNA_LevelCharacter::LookUpAtRate(float Value)
{
	if (!GetWorld() || FMath::IsNearlyZero(Value) || IsGameplayInputBlocked()) return;
	AddControllerPitchInput(Value * 45.0f * GetWorld()->GetDeltaSeconds());
}

void AMNA_LevelCharacter::HandleJumpPressed()
{
	if (IsGameplayInputBlocked()) return;
	Jump();
}

void AMNA_LevelCharacter::StartSprinting()
{
	if (IsGameplayInputBlocked()) return;
	if (UMNA_LevelCharacterMovementComponent* MoveComp = Cast<UMNA_LevelCharacterMovementComponent>(GetCharacterMovement()))
	{
		MoveComp->SetWantsToSprint(true);
	}
}

void AMNA_LevelCharacter::StopSprinting()
{
	if (UMNA_LevelCharacterMovementComponent* MoveComp = Cast<UMNA_LevelCharacterMovementComponent>(GetCharacterMovement()))
	{
		MoveComp->SetWantsToSprint(false);
	}
}

void AMNA_LevelCharacter::ForceStopSprinting()
{
	StopSprinting();
}

AActor* AMNA_LevelCharacter::FindFocusedInteractActor(float MaxDistance) const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	const FVector Origin = GetActorLocation();
	FVector ViewDir = GetActorForwardVector();
	if (Controller) ViewDir = Controller->GetControlRotation().Vector();
	const FVector ViewDir2D = ViewDir.GetSafeNormal2D();

	AActor* BestActor = nullptr;
	float BestScore = MAX_FLT;

	auto EvaluateConsole = [&](AMNA_LevelActionConsole* Console)
	{
		if (!IsValid(Console)) return;

		const FVector Delta = Console->GetActorLocation() - Origin;
		const float Dist = Delta.Size2D();
		if (Dist > MaxDistance) return;

		const float Dot = FVector::DotProduct(Delta.GetSafeNormal2D(), ViewDir2D);
		if (Dist > 170.0f && Dot < 0.20f) return;

		const float Score = Dist * (1.25f - FMath::Max(0.0f, Dot));
		if (Score < BestScore)
		{
			BestScore = Score;
			BestActor = Console;
		}
	};

	const AMNA_LevelArenaBuilder* Builder = nullptr;
	if (const AMNA_LevelPlayerController* LevelPC = Cast<AMNA_LevelPlayerController>(Controller))
	{
		Builder = LevelPC->GetCachedArenaBuilder();
	}
	if (Builder && Builder->GetCachedConsoles().Num() > 0)
	{
		for (const TObjectPtr<AMNA_LevelActionConsole>& ConsolePtr : Builder->GetCachedConsoles())
		{
			EvaluateConsole(ConsolePtr.Get());
		}
		return BestActor;
	}

	for (TActorIterator<AMNA_LevelActionConsole> It(World); It; ++It)
	{
		EvaluateConsole(*It);
	}
	return BestActor;
}

void AMNA_LevelCharacter::RefreshOverheadBadge()
{
	if (!OverheadNameplate || IsRunningDedicatedServer()) return;

	if (APlayerState* PS = GetPlayerState())
	{
		ApplyAccentColorVisuals(ReplicatedAccentColor);

		const FString StableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS);
		const FString ShortId = UMNA_IdentityLibrary::FormatShortStableId(StableId, 8);
		FString Nickname = PS->GetPlayerName();
		if (UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PS))
		{
			if (!IdComp->GetVerifiedNickname().IsEmpty()) Nickname = IdComp->GetVerifiedNickname();
		}
		if (Nickname.TrimStartAndEnd().IsEmpty()) Nickname = TEXT("联机玩家");

		bool bIsServerRole = false;
		bool bIsLobbyHost = false;
		bool bIsReady = false;
		bool bIsAFK = false;
		if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
		{
			bIsLobbyHost = LobbyState->IsPlayerLobbyHost(PS);
		}
		if (UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS))
		{
			bIsServerRole = LobbyComp->IsNetworkServerHost();
			if (!bIsLobbyHost) bIsLobbyHost = LobbyComp->IsLobbyHost();
			bIsReady = LobbyComp->IsLobbyReady();
			bIsAFK = LobbyComp->IsPlayerAFK();
		}

		const FString NetRoleTag = bIsServerRole ? TEXT("[房主/Server]") : TEXT("[客户端/Client]");
		const FString HostTag = bIsLobbyHost ? TEXT("[大厅房主] ") : TEXT(" ");
		const FString StateTag = bIsAFK ? TEXT(" [暂离]") : (bIsReady ? TEXT(" [已准备]") : TEXT(""));
		const FLinearColor BadgeColor = bIsAFK
			? FLinearColor(1.0f, 0.78f, 0.22f, 1.0f)
			: (bIsReady ? FLinearColor(0.35f, 1.0f, 0.55f, 1.0f) : FLinearColor(0.45f, 0.88f, 1.0f, 1.0f));
		const FString NextBadgeText = FString::Printf(TEXT("%s%s%s (#%s)%s"), *NetRoleTag, *HostTag, *Nickname, *ShortId, *StateTag);

		if (NextBadgeText != LastOverheadBadgeText || !BadgeColor.Equals(LastOverheadBadgeColor, 0.001f))
		{
			LastOverheadBadgeText = NextBadgeText;
			LastOverheadBadgeColor = BadgeColor;
			OverheadNameplate->SetCardContent(TEXT(""), TEXT(""), NextBadgeText, BadgeColor, BadgeColor);
		}
		return;
	}

	if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
	{
		for (const FMNA_DisconnectedPawnRecord& Rec : LobbyState->GetDisconnectedPawnRecords())
		{
			if (Rec.PreservedPawn.Get() == this)
			{
				const FString ShortId = UMNA_IdentityLibrary::FormatShortStableId(Rec.StablePlayerId, 8);
				const FString SafeNick = Rec.PlayerNickname.TrimStartAndEnd().IsEmpty() ? TEXT("断线玩家") : Rec.PlayerNickname;
				const int32 LiveGraceSec = LobbyState->GetRecordRemainingGraceSeconds(Rec);
				const FLinearColor GraceColor(1.0f, 0.84f, 0.18f, 1.0f);
				const FString NextBadgeText = FString::Printf(
					TEXT("【断线原地保留中】%s (#%s)\n剩余宽限期: %d 秒（等待 F6 重连）"),
					*SafeNick,
					*ShortId,
					LiveGraceSec);

				if (NextBadgeText != LastOverheadBadgeText || !GraceColor.Equals(LastOverheadBadgeColor, 0.001f))
				{
					LastOverheadBadgeText = NextBadgeText;
					LastOverheadBadgeColor = GraceColor;
					OverheadNameplate->SetCardContent(TEXT(""), TEXT(""), NextBadgeText, GraceColor, GraceColor);
				}
				ApplyAccentColorVisuals(FLinearColor(0.95f, 0.62f, 0.10f, 1.0f));
				return;
			}
		}
	}
}

void AMNA_LevelCharacter::OnRep_AccentColor()
{
	ApplyAccentColorVisuals(ReplicatedAccentColor);
}

void AMNA_LevelCharacter::SetCharacterAccentColor(const FLinearColor& InColor)
{
	if (HasAuthority())
	{
		if (!ReplicatedAccentColor.Equals(InColor, 0.001f))
		{
			ReplicatedAccentColor = InColor;
			ForceNetUpdate();
		}
	}
	ApplyAccentColorVisuals(InColor);
}

UMaterialInterface* AMNA_LevelCharacter::ResolveCharacterBaseMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> CachedBaseMat;
	if (!CachedBaseMat.IsValid())
	{
		CachedBaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (!CachedBaseMat.IsValid())
		{
			CachedBaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial"));
		}
		if (!CachedBaseMat.IsValid())
		{
			CachedBaseMat = UMaterial::GetDefaultMaterial(MD_Surface);
		}
	}
	return CachedBaseMat.Get();
}

void AMNA_LevelCharacter::UpdateMeshColorMID(
	UStaticMeshComponent* MeshComp,
	TObjectPtr<UMaterialInstanceDynamic>& InOutMID,
	const FLinearColor& Color)
{
	if (!MeshComp) return;
	if (!IsValid(InOutMID))
	{
		UMaterialInterface* BaseMat = ResolveCharacterBaseMaterial();
		if (!BaseMat) BaseMat = MeshComp->GetMaterial(0);
		if (!BaseMat) return;
		InOutMID = MeshComp->CreateAndSetMaterialInstanceDynamicFromMaterial(0, BaseMat);
	}
	if (!IsValid(InOutMID)) return;

	InOutMID->SetVectorParameterValue(TEXT("Color"), Color);
	InOutMID->SetVectorParameterValue(TEXT("DiffuseColor"), Color);
	InOutMID->SetVectorParameterValue(TEXT("BaseColor"), Color);
	InOutMID->SetVectorParameterValue(TEXT("TintColor"), Color);
}

void AMNA_LevelCharacter::ApplyAccentColorVisuals(const FLinearColor& InColor)
{
	if (IsRunningDedicatedServer()) return;
	if (bHasAppliedAccentColor &&
		LastAppliedAccentColor.Equals(InColor, 0.001f) &&
		IsValid(BodyVisualMID) &&
		IsValid(HeadVisualMID) &&
		IsValid(VisorVisualMID))
	{
		return;
	}

	UpdateMeshColorMID(BodyVisualMesh, BodyVisualMID, InColor);
	UpdateMeshColorMID(HeadVisualMesh, HeadVisualMID, InColor * 1.15f);
	UpdateMeshColorMID(VisorVisualMesh, VisorVisualMID, FLinearColor(0.95f, 0.98f, 1.0f, 1.0f));

	LastAppliedAccentColor = InColor;
	bHasAppliedAccentColor = true;
}
