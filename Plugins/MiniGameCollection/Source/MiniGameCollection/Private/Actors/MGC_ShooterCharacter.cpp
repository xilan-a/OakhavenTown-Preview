// Copyright @Cooker Dev

#include "Actors/MGC_ShooterCharacter.h"

#include "Actors/MGC_ShooterGameState.h"
#include "Actors/MGC_ShooterPlayerController.h"
#include "Actors/MGC_ShooterPlayerState.h"
#include "Solvers/MGC_InputLibrary.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/StaticMesh.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputActionValue.h"
#include "TimerManager.h"

AMGC_ShooterCharacter::AMGC_ShooterCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	// 命中体基准：胶囊半径 42 / 半高 96（与延迟补偿快照默认一致）
	GetCapsuleComponent()->SetCapsuleSize(42.f, 96.f);
	bUseControllerRotationYaw = true;

	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->bOrientRotationToMovement = false;
		Movement->BrakingDecelerationWalking = 1600.f;
	}

	// ---------------- 占位表现（灰盒可读；项目 BP 可整体替换 PawnClass） ----------------
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));

	BodyVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyVisual"));
	BodyVisual->SetupAttachment(GetCapsuleComponent());
	if (CylinderMesh.Succeeded())
	{
		BodyVisual->SetStaticMesh(CylinderMesh.Object);
	}
	BodyVisual->SetWorldScale3D(FVector(0.84f, 0.84f, 1.92f)); // 覆盖胶囊轮廓
	BodyVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	HeadVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeadVisual"));
	HeadVisual->SetupAttachment(GetCapsuleComponent());
	if (SphereMesh.Succeeded())
	{
		HeadVisual->SetStaticMesh(SphereMesh.Object);
	}
	HeadVisual->SetRelativeLocation(FVector(0.f, 0.f, 96.f)); // 与补偿层头部球心一致（胶囊顶）
	HeadVisual->SetWorldScale3D(FVector(0.36f));
	HeadVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	GunVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GunVisual"));
	GunVisual->SetupAttachment(GetCapsuleComponent());
	if (CubeMesh.Succeeded())
	{
		GunVisual->SetStaticMesh(CubeMesh.Object);
	}
	GunVisual->SetRelativeLocation(FVector(45.f, 20.f, 40.f));
	GunVisual->SetRelativeScale3D(FVector(0.5f, 0.08f, 0.08f)); // 50×8×8 前向枪管
	GunVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	Muzzle = CreateDefaultSubobject<USceneComponent>(TEXT("Muzzle"));
	Muzzle->SetupAttachment(GetCapsuleComponent());
	Muzzle->SetRelativeLocation(FVector(72.f, 20.f, 40.f));

	// ---------------- 越肩视角 ----------------
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(GetCapsuleComponent());
	CameraBoom->TargetArmLength = 300.f;
	CameraBoom->SocketOffset = FVector(60.f, 0.f, 70.f);
	CameraBoom->bUsePawnControlRotation = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->FieldOfView = 90.f;
}

void AMGC_ShooterCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	ApplyPhaseSpeed();

	if (const AMGC_ShooterPlayerState* PS = GetPlayerState<AMGC_ShooterPlayerState>())
	{
		if (const AMGC_ShooterGameState* ShooterGS = GetWorld() ? GetWorld()->GetGameState<AMGC_ShooterGameState>() : nullptr)
		{
			const bool bDeadInLive = (ShooterGS->GetShooterPhase() == EMGC_ShooterPhase::Live || ShooterGS->GetShooterPhase() == EMGC_ShooterPhase::RoundEnd) && !PS->IsAlive();
			if (UCapsuleComponent* Capsule = GetCapsuleComponent())
			{
				const ECollisionEnabled::Type DesiredCol = bDeadInLive ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics;
				if (Capsule->GetCollisionEnabled() != DesiredCol) Capsule->SetCollisionEnabled(DesiredCol);
			}
		}
	}

	// 开镜 FOV 收束（本地表现；FOV 由设置预设经 GS 配置下发）
	if (FollowCamera && IsLocallyControlled())
	{
		float BaseFovValue = BaseFov;
		float AdsFovValue = AdsFov;
		if (const AMGC_ShooterGameState* FovConfig = GetWorld()->GetGameState<AMGC_ShooterGameState>())
		{
			BaseFovValue = FovConfig->GetConfig().BaseFov;
			AdsFovValue = FovConfig->GetConfig().AdsFov;
		}
		const float TargetFov = bLocalAds ? AdsFovValue : BaseFovValue;
		FollowCamera->SetFieldOfView(FMath::FInterpTo(FollowCamera->FieldOfView, TargetFov, DeltaSeconds, 10.f));
	}
}

void AMGC_ShooterCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	ApplyTeamVisual();
}

void AMGC_ShooterCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	ApplyTeamVisual();
	ApplyPhaseSpeed();

	if (const AMGC_ShooterPlayerState* PS = GetPlayerState<AMGC_ShooterPlayerState>())
	{
		if (const AMGC_ShooterGameState* ShooterGS = GetWorld() ? GetWorld()->GetGameState<AMGC_ShooterGameState>() : nullptr)
		{
			const bool bDeadInLive = (ShooterGS->GetShooterPhase() == EMGC_ShooterPhase::Live || ShooterGS->GetShooterPhase() == EMGC_ShooterPhase::RoundEnd) && !PS->IsAlive();
			if (UCapsuleComponent* Capsule = GetCapsuleComponent())
			{
				const ECollisionEnabled::Type DesiredCol = bDeadInLive ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics;
				if (Capsule->GetCollisionEnabled() != DesiredCol) Capsule->SetCollisionEnabled(DesiredCol);
			}
		}
	}
}

// ---------------- 输入 ----------------

void AMGC_ShooterCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!EnhancedInput) return;

	// 代码构建上下文：无需项目侧任何 IMC/IA 资产
	InputContext = UMGC_InputLibrary::BuildShooterContext(this, IA_Move, IA_Look, IA_Fire, IA_Ads, IA_Reload, IA_Jump);

	EnhancedInput->BindAction(IA_Move, ETriggerEvent::Triggered, this, &AMGC_ShooterCharacter::Move);
	EnhancedInput->BindAction(IA_Look, ETriggerEvent::Triggered, this, &AMGC_ShooterCharacter::Look);
	EnhancedInput->BindAction(IA_Fire, ETriggerEvent::Started, this, &AMGC_ShooterCharacter::OnFireStarted);
	EnhancedInput->BindAction(IA_Fire, ETriggerEvent::Completed, this, &AMGC_ShooterCharacter::OnFireStopped);
	EnhancedInput->BindAction(IA_Fire, ETriggerEvent::Canceled, this, &AMGC_ShooterCharacter::OnFireStopped);
	EnhancedInput->BindAction(IA_Ads, ETriggerEvent::Started, this, &AMGC_ShooterCharacter::OnAdsStarted);
	EnhancedInput->BindAction(IA_Ads, ETriggerEvent::Completed, this, &AMGC_ShooterCharacter::OnAdsStopped);
	EnhancedInput->BindAction(IA_Reload, ETriggerEvent::Started, this, &AMGC_ShooterCharacter::OnReload);
	EnhancedInput->BindAction(IA_Jump, ETriggerEvent::Started, this, &ACharacter::Jump);
	EnhancedInput->BindAction(IA_Jump, ETriggerEvent::Completed, this, &ACharacter::StopJumping);

	if (IsLocallyControlled())
	{
		UMGC_InputLibrary::AddContextToLocalPlayer(InputContext, Cast<APlayerController>(Controller), 0);
	}
}

void AMGC_ShooterCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (InputContext)
	{
		UMGC_InputLibrary::RemoveContextFromLocalPlayer(InputContext, Cast<APlayerController>(Controller));
	}
	GetWorldTimerManager().ClearTimer(FireKeepaliveTimer);
	Super::EndPlay(EndPlayReason);
}

void AMGC_ShooterCharacter::UnPossessed()
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	bLocalTriggerHeld = false;
	bLocalAds = false;
	GetWorldTimerManager().ClearTimer(FireKeepaliveTimer);
	Super::UnPossessed();

	if (InputContext && PC)
	{
		UMGC_InputLibrary::RemoveContextFromLocalPlayer(InputContext, PC);
	}
}

void AMGC_ShooterCharacter::Move(const FInputActionValue& Value)
{
	if (!Controller) return;

	const FVector2D Axis = Value.Get<FVector2D>();
	const FRotator YawRot(0.f, Controller->GetControlRotation().Yaw, 0.f);
	AddMovementInput(YawRot.RotateVector(FVector::ForwardVector), Axis.X);
	AddMovementInput(YawRot.RotateVector(FVector::RightVector), Axis.Y);
}

void AMGC_ShooterCharacter::Look(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	AddControllerYawInput(Axis.X);
	AddControllerPitchInput(Axis.Y);
}

void AMGC_ShooterCharacter::OnFireStarted()
{
	bLocalTriggerHeld = true;
	SendFireCommand(true, true);

	// Auto 武器按住保活：高频重发最新瞄准态（20Hz / 0.05s），杜绝跟枪扫射弹道滞后
	GetWorldTimerManager().SetTimer(FireKeepaliveTimer, this, &AMGC_ShooterCharacter::FireKeepaliveTick, 0.05f, true);
}

void AMGC_ShooterCharacter::OnFireStopped()
{
	bLocalTriggerHeld = false;
	GetWorldTimerManager().ClearTimer(FireKeepaliveTimer);
	SendFireCommand(false, false);
}

void AMGC_ShooterCharacter::FireKeepaliveTick()
{
	if (bLocalTriggerHeld) SendFireCommand(false, true);
}

void AMGC_ShooterCharacter::OnAdsStarted()
{
	bLocalAds = true;
	if (AMGC_ShooterPlayerController* PC = GetController<AMGC_ShooterPlayerController>())
	{
		PC->SetAds(true);
	}
}

void AMGC_ShooterCharacter::OnAdsStopped()
{
	bLocalAds = false;
	if (AMGC_ShooterPlayerController* PC = GetController<AMGC_ShooterPlayerController>())
	{
		PC->SetAds(false);
	}
}

void AMGC_ShooterCharacter::OnReload()
{
	if (AMGC_ShooterPlayerController* PC = GetController<AMGC_ShooterPlayerController>())
	{
		PC->RequestReload();
	}
}

void AMGC_ShooterCharacter::SendFireCommand(bool bTriggerDown, bool bTriggerHeld)
{
	AMGC_ShooterPlayerController* PC = GetController<AMGC_ShooterPlayerController>();
	if (!PC) return;

	FMGC_ShooterFireCommand Command;
	Command.Aim = PC->GetControlRotation();
	Command.bTriggerDown = bTriggerDown;
	Command.bTriggerHeld = bTriggerHeld;
	Command.bAds = bLocalAds;
	Command.bMoving = GetVelocity().Size2D() > 10.f;
	Command.Seq = ++LocalCommandSeq;
	PC->SendFireCommand(Command);
}

void AMGC_ShooterCharacter::ApplyPhaseSpeed()
{
	const UWorld* World = GetWorld();
	const AMGC_ShooterGameState* GameState = World ? World->GetGameState<AMGC_ShooterGameState>() : nullptr;
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (!GameState || !Movement) return;

	// 阶段锁速：冻结/回合结算/比赛结束锁移动；其余按配置与武器移速乘数
	const EMGC_ShooterPhase Phase = GameState->GetShooterPhase();
	const FMGC_ShooterConfig& Config = GameState->GetConfig();

	// 跳跃/空中控制随配置走（B4：JumpHeight/AirControl 是配置字段，不能只停留在 Config 里）；
	// 980 = UE 默认重力加速度（角色未改 GravityScale），跳高 h 的离地初速 = √(2·g·h)。
	// 阶段禁跳：仅 Live 可跳（配装/冻结/结算/结束 JumpZVelocity=0，按跳无离地初速），Live 恢复配置跳高
	if (Movement)
	{
		Movement->JumpZVelocity = (Phase == EMGC_ShooterPhase::Live)
			? FMath::Sqrt(2.f * 980.f * FMath::Max(Config.JumpHeight, 0.f))
			: 0.f;
		Movement->AirControl = FMath::Clamp(Config.AirControl, 0.f, 1.f);
	}

	if (Phase == EMGC_ShooterPhase::Freeze || Phase == EMGC_ShooterPhase::RoundEnd || Phase == EMGC_ShooterPhase::MatchEnd)
	{
		Movement->MaxWalkSpeed = 0.f;
		return;
	}

	FMGC_ShooterWeaponStats Stats;
	const AMGC_ShooterPlayerState* PS = GetPlayerState<AMGC_ShooterPlayerState>();
	const FName WeaponId = PS ? PS->GetCurrentWeaponId() : FName();
	if (!GameState->FindWeaponStatsById(WeaponId, Stats) &&
		!GameState->FindWeaponStatsById(Config.DefaultWeaponId, Stats))
	{
		Movement->MaxWalkSpeed = Config.MoveSpeed;
		return;
	}

	float Speed = Config.MoveSpeed * Stats.MoveSpeedMul;
	if (PS && PS->IsAds())
	{
		Speed *= Stats.AdsMoveMul;
	}
	Movement->MaxWalkSpeed = Speed;
}

void AMGC_ShooterCharacter::ApplyTeamVisual()
{
	const AMGC_ShooterPlayerState* PS = GetPlayerState<AMGC_ShooterPlayerState>();
	if (!PS) return;

	// 占位队伍色：0 蓝 / 1 红；BasicShapeMaterial 的 Color 参数缺失时为静默无操作
	const FLinearColor TeamColor = (PS->TeamId == 1) ? FLinearColor(1.f, 0.3f, 0.25f) : FLinearColor(0.25f, 0.5f, 1.f);
	for (UStaticMeshComponent* Visual : { BodyVisual, HeadVisual })
	{
		if (Visual && Visual->GetStaticMesh())
		{
			UMaterialInstanceDynamic* Mid = Visual->CreateAndSetMaterialInstanceDynamic(0);
			if (Mid)
			{
				Mid->SetVectorParameterValue(TEXT("Color"), TeamColor);
			}
		}
	}
}

FVector AMGC_ShooterCharacter::GetMuzzleLocation() const
{
	return Muzzle ? Muzzle->GetComponentLocation() : GetActorLocation();
}

// ---------------- IMGC_ShooterCombatant（接口桥默认实现） ----------------

bool AMGC_ShooterCharacter::MGC_IsAliveCombatant_Implementation() const
{
	const AMGC_ShooterPlayerState* PS = GetPlayerState<AMGC_ShooterPlayerState>();
	return PS && PS->IsAlive();
}

void AMGC_ShooterCharacter::MGC_OnDamaged_Implementation(const FMGC_ShooterDamageFeedback& Feedback)
{
	// 默认无表现（命中与否以 GameState 播报与 HUD 为准）；项目 BP 覆写本事件桥接受击反应
}

void AMGC_ShooterCharacter::MGC_OnKilled_Implementation(const FMGC_ShooterDamageFeedback& Feedback)
{
	// 灰盒死亡表现：隐藏 + 冻结尸体（服务器执行）。
	// 不再关碰撞：bActorEnableCollision 不复制，且保留碰撞让尸体充当掩体；
	// 改为停移动 + 零重力 + 禁用移动组件，防止胶囊失去支撑后每帧下坠穿地。
	SetActorHiddenInGame(true);
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->GravityScale = 0.f;
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
	}
}

void AMGC_ShooterCharacter::MGC_OnRoundRespawned_Implementation()
{
	SetActorHiddenInGame(false);
	SetActorEnableCollision(true);
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->GravityScale = 1.f;
		Movement->SetMovementMode(MOVE_Walking); // 复位死亡时 DisableMovement 的 MOVE_None
	}
	ApplyTeamVisual();
}
