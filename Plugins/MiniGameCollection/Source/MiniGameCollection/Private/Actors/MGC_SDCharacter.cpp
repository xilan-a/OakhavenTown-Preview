// Copyright @Cooker Dev

#include "Actors/MGC_SDCharacter.h"

#include "Actors/MGC_SDGameState.h"
#include "Actors/MGC_SDInteractiveActors.h"
#include "Actors/MGC_SDPlayerController.h"
#include "Actors/MGC_SDPlayerState.h"
#include "Actors/MGC_FloatingTextActor.h"
#include "Settings/MGC_MinigameSettings.h"
#include "Solvers/MGC_InputLibrary.h"
#include "Camera/CameraComponent.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/ActorComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Misc/CoreMisc.h"
#include "TimerManager.h"

namespace
{
	/**
	 * 本世界存活 SD 角色注册表（幽灵可见性事件驱动刷新的遍历源，替代原先每帧
	 * TActorIterator 全场扫描 O(N²)/帧）：BeginPlay 注册 / EndPlay 注销；
	 * 弱指针随对象销毁自动失效，遍历时惰性清理残项；按 World 分键兼容 PIE 多世界。
	 */
	TMap<TWeakObjectPtr<UWorld>, TArray<TWeakObjectPtr<AMGC_SDCharacter>>>& GetLiveCharacterRegistry()
	{
		static TMap<TWeakObjectPtr<UWorld>, TArray<TWeakObjectPtr<AMGC_SDCharacter>>> Registry;
		return Registry;
	}

	/** 本机相机前方定位（镜头前大字演出用；无本地玩家时回退世界原点） */
	FVector ResolveLocalCameraFrontLocation(const UWorld& World, float DistanceCm)
	{
		if (const APlayerController* PC = World.GetFirstPlayerController())
		{
			FVector ViewLocation = FVector::ZeroVector;
			FRotator ViewRotation = FRotator::ZeroRotator;
			PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
			return ViewLocation + ViewRotation.Vector() * DistanceCm;
		}
		return FVector::ZeroVector;
	}
}

AMGC_SDCharacter::AMGC_SDCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	// 命中体基准：胶囊半径 42 / 半高 96（与《射击对决》角色一致）
	GetCapsuleComponent()->SetCapsuleSize(42.f, 96.f);
	bUseControllerRotationYaw = true;

	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->bOrientRotationToMovement = false;
		Movement->BrakingDecelerationWalking = 1600.f;
		Movement->BrakingDecelerationFlying = 1600.f;
	}

	// ---------------- 占位表现（灰盒可读；项目 BP 可整体替换 PawnClass） ----------------
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));

	BodyVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyVisual"));
	BodyVisual->SetupAttachment(GetCapsuleComponent());
	if (CylinderMesh.Succeeded())
	{
		BodyVisual->SetStaticMesh(CylinderMesh.Object);
	}
	BodyVisual->SetWorldScale3D(FVector(0.84f, 0.84f, 1.92f)); // 覆盖胶囊轮廓
	BodyVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// ---------------- 头顶席位号牌（投票可玩性根基；文字经 Tick 缓存比对按 PS 复制数据刷新） ----------------
	SeatLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("SeatLabel"));
	SeatLabel->SetupAttachment(GetCapsuleComponent());
	SeatLabel->SetRelativeLocation(FVector(0.f, 0.f, 250.f));
	SeatLabel->SetHorizontalAlignment(EHTA_Center);
	SeatLabel->SetVerticalAlignment(EVRTA_TextCenter);
	SeatLabel->SetCollisionEnabled(ECollisionEnabled::NoCollision); // 纯视觉：不得挡可见性线迹
	SeatLabel->SetTextRenderColor(FColor::White);
	SeatLabel->SetWorldSize(22.f);

	// ---------------- 越肩视角 ----------------
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(GetCapsuleComponent());
	CameraBoom->TargetArmLength = 300.f;
	CameraBoom->SocketOffset = FVector(60.f, 0.f, 70.f);
	CameraBoom->bUsePawnControlRotation = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->FieldOfView = 90.f;

	// ---------------- UEI 交互器：F 键交互链（键位来自 EI_InteractionSettings） ----------------
	if (UClass* InteractorClass = FindObject<UClass>(nullptr, TEXT("/Script/ExampleInteraction.EI_InteractorComponent")))
	{
		Interactor = Cast<UActorComponent>(CreateDefaultSubobject(TEXT("Interactor"), UActorComponent::StaticClass(), InteractorClass, /*bIsRequired=*/false, /*bIsTransient=*/false));
	}
}

void AMGC_SDCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (!Interactor)
	{
		if (UClass* InteractorClass = FindObject<UClass>(nullptr, TEXT("/Script/ExampleInteraction.EI_InteractorComponent")))
		{
			Interactor = NewObject<UActorComponent>(this, InteractorClass, TEXT("Interactor"));
			if (Interactor) Interactor->RegisterComponent();
		}
	}
}

void AMGC_SDCharacter::BeginPlay()
{
	Super::BeginPlay();

	// 幽灵可见性事件驱动：入场注册 + 全场初始刷新（新角色出现时补一次判定）
	RegisterLiveCharacter();
	RefreshAllGhostVisibility();

	// 委托订阅 + 移速/幽灵表现初始化（GS/PS 未就绪时由 Tick 兜底补订）
	EnsureDelegatesBound();
	ApplyPhaseSpeed();
}

void AMGC_SDCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 委托兜底补订：GS/PS 在客户端可能晚于 Pawn 就绪；已就绪时仅两次指针判空
	// （取代原先每帧 TActorIterator 全场扫描与 bGhost 轮询，幽灵/阶段变化均走事件）
	EnsureDelegatesBound();

	// 头顶席位号牌：SeatIndex/bGhost 均为 PS 复制数据且无专用 OnRep 事件，
	// 缓存比对仅在变化时写入（客户端席位晚于 PS 绑定到达也能收敛）
	RefreshSeatLabel();

	if (IsLocallyControlled())
	{
		TickInteractionHold(DeltaSeconds);
	}
}

void AMGC_SDCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();

	// PS 换绑（重连等）：重绑幽灵委托并补齐当前表现
	BindPlayerStateDelegates();
}

void AMGC_SDCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!EnhancedInput) return;

	// 代码构建上下文：复用射击上下文，只取移动/视角/开火/跳跃四槽（开镜/换弹传占位不绑）
	TObjectPtr<UInputAction> PlaceholderAds;
	TObjectPtr<UInputAction> PlaceholderReload;
	InputContext = UMGC_InputLibrary::BuildShooterContext(this, IA_Move, IA_Look, IA_Fire, PlaceholderAds, PlaceholderReload, IA_Jump);

	EnhancedInput->BindAction(IA_Move, ETriggerEvent::Triggered, this, &AMGC_SDCharacter::Move);
	EnhancedInput->BindAction(IA_Look, ETriggerEvent::Triggered, this, &AMGC_SDCharacter::Look);
	EnhancedInput->BindAction(IA_Fire, ETriggerEvent::Started, this, &AMGC_SDCharacter::OnFireInput);
	EnhancedInput->BindAction(IA_Jump, ETriggerEvent::Started, this, &ACharacter::Jump);
	EnhancedInput->BindAction(IA_Jump, ETriggerEvent::Completed, this, &ACharacter::StopJumping);

	InteractContext = NewObject<UInputMappingContext>(this, NAME_None);
	IA_SDInteract = NewObject<UInputAction>(this, NAME_None);
	IA_SDInteract->ValueType = EInputActionValueType::Boolean;
	InteractContext->MapKey(IA_SDInteract, EKeys::F);
	InteractContext->MapKey(IA_SDInteract, EKeys::E);

	if (Interactor)
	{
		if (UInputAction* EIAction = UMGC_MinigameSettings::ResolveEIInteractInputAction())
		{
			InteractContext->MapKey(EIAction, EKeys::F);
		}
	}

	IA_SDSabotage = NewObject<UInputAction>(this, NAME_None);
	IA_SDSabotage->ValueType = EInputActionValueType::Boolean;
	InteractContext->MapKey(IA_SDSabotage, EKeys::Q);

	EnhancedInput->BindAction(IA_SDInteract, ETriggerEvent::Started, this, &AMGC_SDCharacter::OnInteractStarted);
	EnhancedInput->BindAction(IA_SDInteract, ETriggerEvent::Completed, this, &AMGC_SDCharacter::OnInteractEnded);
	EnhancedInput->BindAction(IA_SDInteract, ETriggerEvent::Canceled, this, &AMGC_SDCharacter::OnInteractEnded);
	EnhancedInput->BindAction(IA_SDSabotage, ETriggerEvent::Started, this, &AMGC_SDCharacter::OnSabotageInput);

	if (IsLocallyControlled())
	{
		APlayerController* PC = Cast<APlayerController>(Controller);
		UMGC_InputLibrary::AddContextToLocalPlayer(InputContext, PC, 0);
		UMGC_InputLibrary::AddContextToLocalPlayer(InteractContext, PC, 1);
	}
}

void AMGC_SDCharacter::UnPossessed()
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	if (InputContext) UMGC_InputLibrary::RemoveContextFromLocalPlayer(InputContext, PC);
	if (InteractContext) UMGC_InputLibrary::RemoveContextFromLocalPlayer(InteractContext, PC);
	OnInteractEnded();
	Super::UnPossessed();
}

void AMGC_SDCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 解绑委托 + 注销注册表（动态委托随对象销毁亦会自清，此处显式解绑保整洁）
	if (GhostBoundPS)
	{
		GhostBoundPS->OnGhostChanged.RemoveAll(this);
		GhostBoundPS->OnSecretRoleChanged.RemoveAll(this);
		GhostBoundPS->OnKillCdChanged.RemoveAll(this);
		GhostBoundPS->OnCompletedTaskCountChanged.RemoveAll(this);
		GhostBoundPS = nullptr;
	}
	if (bGameStateDelegatesBound)
	{
		if (UWorld* World = GetWorld())
		{
			if (AMGC_SDGameState* GS = World->GetGameState<AMGC_SDGameState>())
			{
				GS->OnSDPhaseChangedDyn.RemoveAll(this);
				GS->OnConfiguredMoveSpeedChangedDyn.RemoveAll(this);
				GS->OnTaskProgressChangedDyn.RemoveAll(this);
			}
		}
		bGameStateDelegatesBound = false;
	}
	UnregisterLiveCharacter();

	if (InputContext)
	{
		UMGC_InputLibrary::RemoveContextFromLocalPlayer(InputContext, Cast<APlayerController>(Controller));
	}
	if (InteractContext)
	{
		UMGC_InputLibrary::RemoveContextFromLocalPlayer(InteractContext, Cast<APlayerController>(Controller));
	}
	GetWorldTimerManager().ClearTimer(RevealFallbackTimer);
	Super::EndPlay(EndPlayReason);
}

// ---------------- 输入 ----------------

void AMGC_SDCharacter::Move(const FInputActionValue& Value)
{
	if (!Controller) return;

	const FVector2D Axis = Value.Get<FVector2D>();
	const FRotator YawRot(0.f, Controller->GetControlRotation().Yaw, 0.f);
	AddMovementInput(YawRot.RotateVector(FVector::ForwardVector), Axis.X);
	AddMovementInput(YawRot.RotateVector(FVector::RightVector), Axis.Y);
}

void AMGC_SDCharacter::Look(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	AddControllerYawInput(Axis.X);
	AddControllerPitchInput(Axis.Y);
}

void AMGC_SDCharacter::OnFireInput()
{
	// 本地身份门卫：SecretRole 仅拥有端有效，非内鬼/幽灵端直接吞掉意图（服务端仍二次校验）
	const AMGC_SDPlayerState* PS = GetPlayerState<AMGC_SDPlayerState>();
	if (!PS || PS->SecretRole != EMGC_SDRole::Impostor || PS->bGhost) return;

	// 本机 KILL 反馈窗口：击杀无服务端回执通道（服务端权威 + 无回程 RPC），以
	// "冷却就绪 + FreeRoam 的击杀意图" 为窗口，窗口内冷却跳变（服务端重置）即视作击杀成功；
	// 会议结束的全员冷却重置距本窗口 ≥ 会议时长（DiscussionSeconds），不会误触
	const UWorld* World = GetWorld();
	const AMGC_SDGameState* GS = World ? World->GetGameState<AMGC_SDGameState>() : nullptr;
	if (GS && GS->GetSDPhase() == EMGC_SDPhase::FreeRoam && PS->KillCdRemaining <= 0.01f)
	{
		KillAttemptWorldTime = World->GetTimeSeconds();
	}

	if (AMGC_SDPlayerController* PC = GetController<AMGC_SDPlayerController>())
	{
		PC->Server_SDTryKill();
	}
}

float AMGC_SDCharacter::GetInteractionHoldProgress() const
{
	if (!ActiveHoldTarget.IsValid() || ActiveHoldDuration <= KINDA_SMALL_NUMBER) return 0.f;
	return FMath::Clamp(ActiveHoldElapsed / ActiveHoldDuration, 0.f, 1.f);
}

void AMGC_SDCharacter::OnSabotageInput()
{
	const AMGC_SDPlayerState* PS = GetPlayerState<AMGC_SDPlayerState>();
	if (!PS || PS->SecretRole != EMGC_SDRole::Impostor || PS->bGhost) return;

	if (AMGC_SDPlayerController* PC = GetController<AMGC_SDPlayerController>())
	{
		PC->Server_SDSabotage();
	}
}

AActor* AMGC_SDCharacter::FindTargetInteractable() const
{
	UWorld* World = GetWorld();
	const APlayerController* PC = GetController<APlayerController>();
	if (!World || !PC) return nullptr;

	auto IsSDInteractable = [](const AActor* Candidate) -> bool
	{
		return Candidate && (
			Candidate->IsA<AMGC_SDTaskStation>() ||
			Candidate->IsA<AMGC_SDCorpseActor>() ||
			Candidate->IsA<AMGC_SDEmergencyButton>() ||
			Candidate->IsA<AMGC_SDReactorStation>());
	};

	FVector ViewLoc = FVector::ZeroVector;
	FRotator ViewRot = FRotator::ZeroRotator;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(MGC_SDInteract), false, this);
	FHitResult Hit;
	const ECollisionChannel Channel = UMGC_MinigameSettings::ResolveInteractableTraceChannel();
	if (World->LineTraceSingleByChannel(Hit, ViewLoc, ViewLoc + ViewRot.Vector() * 620.f, Channel, Params) ||
		World->LineTraceSingleByChannel(Hit, ViewLoc, ViewLoc + ViewRot.Vector() * 620.f, ECC_Visibility, Params))
	{
		AActor* HitActor = Hit.GetActor();
		if (IsSDInteractable(HitActor) && FVector::Dist2D(GetActorLocation(), HitActor->GetActorLocation()) <= 300.f)
		{
			return HitActor;
		}
	}

	const FVector MyLoc = GetActorLocation();
	const FVector Forward2D = FRotator(0.f, ViewRot.Yaw, 0.f).Vector();
	AActor* BestActor = nullptr;
	float BestScore = -1e9f;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Candidate = *It;
		if (!IsSDInteractable(Candidate)) continue;
		const float Dist2D = FVector::Dist2D(MyLoc, Candidate->GetActorLocation());
		if (Dist2D > 230.f) continue;
		const FVector ToTarget2D = (Candidate->GetActorLocation() - MyLoc).GetSafeNormal2D();
		const float Dot = ToTarget2D.IsNearlyZero() ? 1.f : FVector::DotProduct(Forward2D, ToTarget2D);
		if (Dot < 0.1f && Dist2D > 110.f) continue;
		const float PriorityBonus = Candidate->IsA<AMGC_SDCorpseActor>() ? 80.f : 0.f;
		const float Score = PriorityBonus + Dot * 100.f - Dist2D;
		if (Score > BestScore)
		{
			BestScore = Score;
			BestActor = Candidate;
		}
	}
	return BestActor;
}

void AMGC_SDCharacter::OnInteractStarted()
{
	OnInteractEnded();

	const UWorld* World = GetWorld();
	const AMGC_SDGameState* GS = World ? World->GetGameState<AMGC_SDGameState>() : nullptr;
	const AMGC_SDPlayerState* PS = GetPlayerState<AMGC_SDPlayerState>();
	AMGC_SDPlayerController* PC = GetController<AMGC_SDPlayerController>();
	if (!GS || !PS || !PC || GS->GetSDPhase() != EMGC_SDPhase::FreeRoam) return;

	AActor* Target = FindTargetInteractable();
	if (!Target) return;

	if (Cast<AMGC_SDCorpseActor>(Target))
	{
		if (PS->bGhost) return;
		PC->Server_SDInteractActor(Target);
		return;
	}
	if (Cast<AMGC_SDEmergencyButton>(Target))
	{
		if (PS->bGhost) return;
		PC->Server_SDInteractActor(Target);
		return;
	}
	if (const AMGC_SDTaskStation* Station = Cast<AMGC_SDTaskStation>(Target))
	{
		if (PS->SecretRole != EMGC_SDRole::Crewmate) return;
		if (!PS->PendingTaskStations.Contains(Station->TaskId))
		{
			AMGC_FloatingTextActor::SpawnFloatingText(
				GetWorld(), GetActorLocation() + FVector(0.f, 0.f, 220.f),
				FText::AsCultureInvariant(TEXT("NOT YOUR TASK")),
				FLinearColor(0.95f, 0.65f, 0.25f), 1.0f, 40.f, 9.f);
			return;
		}
		ActiveHoldTarget = Target;
		ActiveHoldElapsed = 0.f;
		ActiveHoldDuration = FMath::Max(Station->HoldSeconds, 0.5f);
		ActiveHoldLabel = FString::Printf(TEXT("HOLDING TASK #%d..."), Station->TaskId);
		return;
	}
	if (Cast<AMGC_SDReactorStation>(Target))
	{
		if (PS->bGhost || PS->SecretRole != EMGC_SDRole::Crewmate || !GS->IsSabotageActive()) return;
		ActiveHoldTarget = Target;
		ActiveHoldElapsed = 0.f;
		ActiveHoldDuration = 2.5f;
		ActiveHoldLabel = TEXT("FIXING REACTOR...");
	}
}

void AMGC_SDCharacter::OnInteractEnded()
{
	ActiveHoldTarget.Reset();
	ActiveHoldElapsed = 0.f;
	ActiveHoldDuration = 0.f;
	ActiveHoldLabel.Reset();
}

void AMGC_SDCharacter::TickInteractionHold(float DeltaSeconds)
{
	if (!ActiveHoldTarget.IsValid() || ActiveHoldDuration <= KINDA_SMALL_NUMBER) return;

	const UWorld* World = GetWorld();
	const AMGC_SDGameState* GS = World ? World->GetGameState<AMGC_SDGameState>() : nullptr;
	AMGC_SDPlayerController* PC = GetController<AMGC_SDPlayerController>();
	AActor* Target = ActiveHoldTarget.Get();
	if (!GS || !PC || !Target || GS->GetSDPhase() != EMGC_SDPhase::FreeRoam ||
		FVector::Dist2D(GetActorLocation(), Target->GetActorLocation()) > 300.f)
	{
		OnInteractEnded();
		return;
	}

	ActiveHoldElapsed += DeltaSeconds;
	if (ActiveHoldElapsed >= ActiveHoldDuration)
	{
		PC->Server_SDInteractActor(Target);
		OnInteractEnded();
	}
}

// ---------------- 幽灵态 ----------------

void AMGC_SDCharacter::ApplyGhostVisuals(bool bInGhost)
{
	bAppliedGhost = bInGhost;

	if (GetCapsuleComponent())
	{
		// 幽灵无碰撞穿墙（死亡单向；恢复分支仅为幂等兜底）
		GetCapsuleComponent()->SetCollisionEnabled(
			bInGhost ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
	}
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->SetMovementMode(bInGhost ? MOVE_Flying : MOVE_Walking);
	}
}

void AMGC_SDCharacter::RefreshGhostVisibilityFor(AMGC_SDCharacter* Other)
{
	// 幽灵可见性纯本地表现：组件级 SetVisibility 不进复制通道（AActor::bHidden 是复制属性，
	// 监听服主机写它会向全员复制、泄漏主机本地判定，见审计发现 6）；
	// 专用服务器无观察者直接跳过；监听主机与各客户端各自本地判定互不干扰
	if (!Other || IsRunningDedicatedServer()) return;

	const bool bHideBody = Other->IsSDGhost() && !LocalPlayerIsGhost();
	if (Other->BodyVisual)
	{
		Other->BodyVisual->SetVisibility(!bHideBody);
	}
	// 号牌与本体同规则：幽灵号牌（灰色）仅幽灵端可见——存活端隐藏幽灵本体与号牌，
	// 否则号牌悬浮点会泄露幽灵位置（审计发现 6 的组件级 SetVisibility 结论同样适用）
	if (Other->SeatLabel)
	{
		Other->SeatLabel->SetVisibility(!bHideBody);
	}
}

void AMGC_SDCharacter::RefreshAllGhostVisibility()
{
	const UWorld* World = GetWorld();
	if (!World) return;

	if (TArray<TWeakObjectPtr<AMGC_SDCharacter>>* Live = GetLiveCharacterRegistry().Find(World))
	{
		for (const TWeakObjectPtr<AMGC_SDCharacter>& Weak : *Live)
		{
			if (AMGC_SDCharacter* Char = Weak.Get())
			{
				RefreshGhostVisibilityFor(Char);
			}
		}
		Live->RemoveAll([](const TWeakObjectPtr<AMGC_SDCharacter>& Weak) { return !Weak.IsValid(); });
	}
}

void AMGC_SDCharacter::ApplyPhaseSpeed()
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	const UWorld* World = GetWorld();
	const AMGC_SDGameState* GS = World ? World->GetGameState<AMGC_SDGameState>() : nullptr;
	if (!Movement || !GS) return;

	// 两端同构（照 AMGC_ShooterCharacter::ApplyPhaseSpeed）：MaxWalkSpeed 非复制属性，
	// 各端按 GS 复制阶段本地写入；锁速映射与既有服务端行为一致（不按幽灵区分），
	// 本机 bGhost 变化经 HandleGhostChanged 触发本函数重算
	switch (GS->GetSDPhase())
	{
	case EMGC_SDPhase::Meeting:
	case EMGC_SDPhase::Voting:
	case EMGC_SDPhase::Ejection:
		Movement->MaxWalkSpeed = 0.f;
		Movement->MaxFlySpeed = 0.f;
		break;
	case EMGC_SDPhase::FreeRoam:
	case EMGC_SDPhase::Finished: // 结算窗口恢复自由走动（服务端 HandlePhaseChanged 同步兜底）
	default:
		Movement->MaxWalkSpeed = FMath::Max(GS->GetConfiguredMoveSpeed(), 0.f);
		Movement->MaxFlySpeed = Movement->MaxWalkSpeed;
		break;
	}
}

void AMGC_SDCharacter::SetMaxWalkSpeed(float InSpeed)
{
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->MaxWalkSpeed = FMath::Max(InSpeed, 0.f);
		Movement->MaxFlySpeed = Movement->MaxWalkSpeed;
	}
}

// ---------------- 委托订阅（移速/幽灵可见性事件驱动） ----------------

void AMGC_SDCharacter::HandleSDPhaseChanged(EMGC_SDPhase /*NewPhase*/)
{
	ApplyPhaseSpeed();
}

void AMGC_SDCharacter::HandleConfiguredMoveSpeedChanged()
{
	ApplyPhaseSpeed();
}

void AMGC_SDCharacter::HandleGhostChanged(bool bInGhost)
{
	ApplyGhostVisuals(bInGhost);
	ApplyPhaseSpeed();
	RefreshAllGhostVisibility();

	// 本机死亡提示（击杀/放逐通用：两者都转为可做任务的幽灵）。若本端此刻已能从 GS
	// 读出"自己被放逐"则不重复播（PS/GS 跨 Actor 复制到达顺序不保证，尽力抑制即可，
	// 放逐场景另有 PC 侧 "P%d EJECTED" 大字）
	if (bInGhost && IsLocallyControlled())
	{
		UWorld* World = GetWorld();
		const AMGC_SDGameState* GS = World ? World->GetGameState<AMGC_SDGameState>() : nullptr;
		const AMGC_SDPlayerState* PS = GetPlayerState<AMGC_SDPlayerState>();
		const bool bSelfEjectionVisible = GS && PS && PS->IsSeated() &&
			GS->GetSDPhase() == EMGC_SDPhase::Ejection &&
			GS->GetLastEjectedSeat() == PS->SeatIndex;
		if (!bSelfEjectionVisible && World)
		{
			AMGC_FloatingTextActor::SpawnFloatingText(
				World, ResolveLocalCameraFrontLocation(*World, 320.f),
				FText::FromString(TEXT("YOU ARE DEAD - DO TASKS AS GHOST")),
				FLinearColor::White, 3.f, 0.f, 14.f);
		}
	}
}

void AMGC_SDCharacter::EnsureDelegatesBound()
{
	if (!bGameStateDelegatesBound)
	{
		UWorld* World = GetWorld();
		AMGC_SDGameState* GS = World ? World->GetGameState<AMGC_SDGameState>() : nullptr;
		if (GS)
		{
			GS->OnSDPhaseChangedDyn.AddUniqueDynamic(this, &AMGC_SDCharacter::HandleSDPhaseChanged);
			GS->OnConfiguredMoveSpeedChangedDyn.AddUniqueDynamic(this, &AMGC_SDCharacter::HandleConfiguredMoveSpeedChanged);
			GS->OnTaskProgressChangedDyn.AddUniqueDynamic(this, &AMGC_SDCharacter::HandleTaskProgressChanged);
			bGameStateDelegatesBound = true;
		}
	}
	BindPlayerStateDelegates();
}

void AMGC_SDCharacter::BindPlayerStateDelegates()
{
	AMGC_SDPlayerState* PS = GetPlayerState<AMGC_SDPlayerState>();
	if (PS == GhostBoundPS) return;

	if (GhostBoundPS)
	{
		GhostBoundPS->OnGhostChanged.RemoveAll(this);
		GhostBoundPS->OnSecretRoleChanged.RemoveAll(this);
		GhostBoundPS->OnKillCdChanged.RemoveAll(this);
		GhostBoundPS->OnCompletedTaskCountChanged.RemoveAll(this);
	}
	GhostBoundPS = PS;
	if (PS)
	{
		PS->OnGhostChanged.AddUniqueDynamic(this, &AMGC_SDCharacter::HandleGhostChanged);
		PS->OnSecretRoleChanged.AddUniqueDynamic(this, &AMGC_SDCharacter::HandleSecretRoleChanged);
		PS->OnKillCdChanged.AddUniqueDynamic(this, &AMGC_SDCharacter::HandleKillCdChanged);
		PS->OnCompletedTaskCountChanged.AddUniqueDynamic(this, &AMGC_SDCharacter::HandleCompletedTaskCountChanged);
		// PS 晚于 Pawn 就绪（复制到达时序）：补齐当前幽灵表现与移速
		ApplyGhostVisuals(PS->bGhost);
		ApplyPhaseSpeed();
		RefreshAllGhostVisibility();
	}
}

void AMGC_SDCharacter::RegisterLiveCharacter()
{
	if (UWorld* World = GetWorld())
	{
		GetLiveCharacterRegistry().FindOrAdd(World).AddUnique(this);
	}
}

void AMGC_SDCharacter::UnregisterLiveCharacter()
{
	if (UWorld* World = GetWorld())
	{
		if (TArray<TWeakObjectPtr<AMGC_SDCharacter>>* Live = GetLiveCharacterRegistry().Find(World))
		{
			Live->RemoveAll([this](const TWeakObjectPtr<AMGC_SDCharacter>& Weak)
			{
				return !Weak.IsValid() || Weak.Get() == this;
			});
			if (Live->IsEmpty())
			{
				GetLiveCharacterRegistry().Remove(World);
			}
		}
	}
}

bool AMGC_SDCharacter::IsSDGhost() const
{
	const AMGC_SDPlayerState* PS = GetPlayerState<AMGC_SDPlayerState>();
	return PS && PS->bGhost;
}

bool AMGC_SDCharacter::LocalPlayerIsGhost() const
{
	const UWorld* World = GetWorld();
	const APlayerController* LocalPC = World ? World->GetFirstPlayerController() : nullptr;
	const AMGC_SDPlayerState* LocalPS = LocalPC ? Cast<AMGC_SDPlayerState>(LocalPC->PlayerState) : nullptr;
	return LocalPS && LocalPS->bGhost;
}

// ---------------- 本机表现反馈（纯本地，不复制） ----------------

void AMGC_SDCharacter::HandleSecretRoleChanged(EMGC_SDRole NewRole)
{
	// 身份下发为 COND_OwnerOnly：本委托只在拥有端触发，此处再以本机门卫兜底
	//（专用服务器对每个 PS 手动调 OnRep 广播，非本机 Pawn 全部吞掉）
	if (!IsLocallyControlled()) return;

	// 船员只揭一次；内鬼晚到可覆盖兜底已展示的 CREWMATE（任务总目标先于身份复制的竞态）
	if (bRevealShown && NewRole != EMGC_SDRole::Impostor) return;
	bRevealShown = true;
	ShowRoleReveal();
}

void AMGC_SDCharacter::HandleRevealFallback()
{
	if (bRevealShown || !IsLocallyControlled()) return;
	bRevealShown = true;
	ShowRoleReveal(); // 读当前 SecretRole（船员 = 默认 Crewmate）
}

void AMGC_SDCharacter::HandleTaskProgressChanged(int32 /*Progress*/, int32 Total)
{
	if (bRevealFallbackArmed || bRevealShown || Total <= 0 || !IsLocallyControlled()) return;

	const AMGC_SDPlayerState* PS = GetPlayerState<AMGC_SDPlayerState>();
	if (!PS || !PS->IsSeated())
	{
		return; // 观战/未入座无身份揭示
	}

	// SecretRole 对船员不产生复制事件（默认值不发包）——任务总目标到达即"身份已下发"成立，
	// 短延迟兜底揭示以避开与 SecretRole 复制包的到达竞态（内鬼 OnRep 晚到仍会覆盖展示）
	bRevealFallbackArmed = true;
	GetWorldTimerManager().SetTimer(
		RevealFallbackTimer, this, &AMGC_SDCharacter::HandleRevealFallback, 0.8f, false);
}

void AMGC_SDCharacter::ShowRoleReveal()
{
	UWorld* World = GetWorld();
	const AMGC_SDPlayerState* PS = GetPlayerState<AMGC_SDPlayerState>();
	if (!World || !PS || !PS->IsSeated()) return;

	// 全 ASCII 文案（项目与引擎无 CJK TextRender 字体）；镜头前大字为纯本地演出
	FString RevealText;
	FLinearColor RevealColor;
	if (PS->SecretRole == EMGC_SDRole::Impostor)
	{
		RevealColor = FLinearColor(0.95f, 0.25f, 0.25f);
		TArray<FString> Partners;
		for (const int32 Seat : PS->KnownImpostorSeats)
		{
			if (Seat != PS->SeatIndex)
			{
				Partners.Add(FString::Printf(TEXT("P%d"), Seat + 1));
			}
		}
		RevealText = Partners.Num() > 0
			? FString::Printf(TEXT("IMPOSTOR\nWITH: %s"), *FString::Join(Partners, TEXT(", ")))
			: FString(TEXT("IMPOSTOR"));
	}
	else
	{
		RevealColor = FLinearColor(0.25f, 0.85f, 0.35f);
		RevealText = TEXT("CREWMATE");
	}

	AMGC_FloatingTextActor::SpawnFloatingText(
		World, ResolveLocalCameraFrontLocation(*World, 320.f),
		FText::FromString(RevealText), RevealColor, 2.5f, 0.f, 20.f);
}

void AMGC_SDCharacter::HandleKillCdChanged(float NewRemaining)
{
	if (!IsLocallyControlled()) return;

	// KILL 判定：击杀意图窗口（OnFireInput 记录）内冷却向上跳变 = 服务端击杀成功并重置冷却；
	// 会议结束的全员重置发生在窗口外（会议时长 > 窗口），不误触
	UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	const bool bWithinAttemptWindow = (Now - KillAttemptWorldTime) <= 2.0;
	if (bWithinAttemptWindow && LastKillCdKnown >= 0.f && NewRemaining > LastKillCdKnown + 1.f && World)
	{
		AMGC_FloatingTextActor::SpawnFloatingText(
			World, ResolveLocalCameraFrontLocation(*World, 320.f),
			FText::FromString(TEXT("KILL")), FLinearColor(0.95f, 0.25f, 0.25f), 1.5f, 0.f, 18.f);
	}
	LastKillCdKnown = NewRemaining;
}

void AMGC_SDCharacter::HandleCompletedTaskCountChanged(int32 NewCount)
{
	if (!IsLocallyControlled() || NewCount <= LastTaskCountKnown)
	{
		LastTaskCountKnown = FMath::Max(LastTaskCountKnown, NewCount);
		return;
	}
	LastTaskCountKnown = NewCount;

	// 头顶 "+1 TASK"：仅本机可见（计数为服务端确认后的增长）。不做全员头顶提示——
	// 幽灵船员仍做任务，存活端头顶漂浮字会泄露幽灵位置（幽灵本体隐藏规则的同一结论）
	if (UWorld* World = GetWorld())
	{
		AMGC_FloatingTextActor::SpawnFloatingText(
			World, GetActorLocation() + FVector(0.f, 0.f, 300.f),
			FText::FromString(TEXT("+1 TASK")), FLinearColor(0.25f, 0.85f, 0.35f), 1.2f, 60.f, 12.f);
	}
}

void AMGC_SDCharacter::RefreshSeatLabel()
{
	const AMGC_SDPlayerState* PS = GetPlayerState<AMGC_SDPlayerState>();
	const int32 Seat = (PS && PS->IsSeated()) ? PS->SeatIndex : INDEX_NONE;
	const bool bGhost = PS ? PS->bGhost : false;
	if (Seat == CachedLabelSeat && bGhost == CachedLabelGhost)
	{
		return; // 缓存比对：无变化不写（避免逐帧 SetText 字符串分配）
	}
	CachedLabelSeat = Seat;
	CachedLabelGhost = bGhost;

	if (!SeatLabel) return;
	if (Seat == INDEX_NONE)
	{
		SeatLabel->SetText(FText::GetEmpty());
		return;
	}
	SeatLabel->SetText(FText::FromString(FString::Printf(TEXT("P%d"), Seat + 1)));
	SeatLabel->SetTextRenderColor(bGhost ? FColor(150, 150, 150) : FColor::White); // 幽灵灰 / 存活白
}
