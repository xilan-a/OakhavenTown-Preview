// Copyright @Cooker Dev

#include "Actors/MGC_PHCharacter.h"

#include "Actors/MGC_PHGameState.h"
#include "Actors/MGC_PHPlayerController.h"
#include "Actors/MGC_PHPlayerState.h"
#include "Actors/MGC_PHPropActor.h"
#include "Actors/MGC_FloatingTextActor.h"
#include "Solvers/MGC_InputLibrary.h"
#include "Camera/CameraComponent.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

namespace
{
	/** 口哨标记显示时长（秒；标记自隐定时器与脉冲窗口共用） */
	constexpr float PHWhistleVisibleSeconds = 0.8f;

	/** 口哨标记抬升高度（厘米，高于多数掩体——审计 P3） */
	constexpr float PHWhistleBallLiftZ = 350.f;
	constexpr float PHWhistleTextLiftZ = 385.f;

	/** 口哨小球/文字基准世界缩放（构造值同款，脉冲在基准上鼓包） */
	constexpr float PHWhistleBallBaseScale = 0.24f;
	constexpr float PHWhistleTextBaseScale = 1.f;

	/** 变身入场演出：0.2s 内伪装网格从 0.3 倍插值回目标缩放（Tick 驱动，本地表现） */
	constexpr float PHMorphScaleInDuration = 0.2f;
	constexpr float PHMorphScaleInStartFraction = 0.3f;

	/** 猎人开火本地预测门：射速间隔（秒）镜像 GameMode::HunterFireInterval（服务端裁决不变，仅门反馈） */
	constexpr float PHHunterFireInterval = 0.3f;

	/** 猎人开火射线距离上限（厘米）镜像 GameMode::HunterFireMaxRange */
	constexpr float PHHunterFireMaxRangeCm = 6000.f;
}

AMGC_PHCharacter::AMGC_PHCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	// 命中体基准：胶囊半径 42 / 半高 96（照 Shooter 占位风；未变身时猎人 ECC_Visibility 射线命中胶囊）
	GetCapsuleComponent()->SetCapsuleSize(42.f, 96.f);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	bUseControllerRotationYaw = true;

	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->bOrientRotationToMovement = false;
		Movement->BrakingDecelerationWalking = 1600.f;
	}

	// ---------------- 占位表现（灰盒可读；项目 BP 可整体替换 PawnClass） ----------------
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	// 口哨提示音（P3）：引擎占位 1kHz 正弦 ping，零资产依赖即可听化强制暴露
	static ConstructorHelpers::FObjectFinder<USoundBase> WhistleSoundFinder(TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing"));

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
	HeadVisual->SetRelativeLocation(FVector(0.f, 0.f, 96.f));
	HeadVisual->SetWorldScale3D(FVector(0.36f));
	HeadVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 伪装网格：仅响应 ECC_Visibility 射线查询（不挡相机与移动胶囊），有效变身时按道具轮廓承接猎人射击
	DisguiseMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DisguiseMesh"));
	DisguiseMesh->SetupAttachment(GetCapsuleComponent());
	DisguiseMesh->SetCollisionObjectType(ECC_WorldDynamic);
	DisguiseMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	DisguiseMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	DisguiseMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DisguiseMesh->SetHiddenInGame(true);

	// 口哨表现标记：头顶高亮小球 + W 金字（各端本地显隐，不复制；抬升至掩体上方——审计 P3）
	WhistleBall = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WhistleBall"));
	WhistleBall->SetupAttachment(GetCapsuleComponent());
	if (SphereMesh.Succeeded())
	{
		WhistleBall->SetStaticMesh(SphereMesh.Object);
	}
	WhistleBall->SetRelativeLocation(FVector(0.f, 0.f, PHWhistleBallLiftZ));
	WhistleBall->SetWorldScale3D(FVector(PHWhistleBallBaseScale));
	WhistleBall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WhistleBall->SetHiddenInGame(true);

	WhistleText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("WhistleText"));
	WhistleText->SetupAttachment(GetCapsuleComponent());
	WhistleText->SetRelativeLocation(FVector(0.f, 0.f, PHWhistleTextLiftZ));
	WhistleText->SetHorizontalAlignment(EHTA_Center);
	WhistleText->SetTextRenderColor(FColor(255, 220, 60, 255)); // 金
	WhistleText->SetText(FText::AsCultureInvariant(TEXT("W"))); // ASCII 金字标记（沿用口哨 0.8s 显隐+脉冲窗）
	WhistleText->SetHiddenInGame(true);

	if (WhistleSoundFinder.Succeeded())
	{
		WhistleSound = WhistleSoundFinder.Object;
	}

	// 变身拒绝反馈（P5）：本地头顶提示文字，仅 Owner 端短暂显示
	MorphHintText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("MorphHintText"));
	MorphHintText->SetupAttachment(GetCapsuleComponent());
	MorphHintText->SetRelativeLocation(FVector(0.f, 0.f, 160.f));
	MorphHintText->SetHorizontalAlignment(EHTA_Center);
	MorphHintText->SetTextRenderColor(FColor(255, 120, 90, 255));
	MorphHintText->SetText(FText::AsCultureInvariant(TEXT("TOO FAR")));
	MorphHintText->SetHiddenInGame(true);

	// 定格锁定指示（打磨波）：本机头顶 "LOCKED" 黄色常驻小字。
	// 组件构造即隐藏（两端同初始态），Tick 仅在本机控制端按 bPropLocked 展开 → 远端从不触碰 = 仅本机可见
	LockHintText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("LockHintText"));
	LockHintText->SetupAttachment(GetCapsuleComponent());
	LockHintText->SetRelativeLocation(FVector(0.f, 0.f, 150.f));
	LockHintText->SetHorizontalAlignment(EHTA_Center);
	LockHintText->SetWorldSize(14.f); // 小字
	LockHintText->SetTextRenderColor(FColor(255, 210, 50, 255)); // 黄
	LockHintText->SetText(FText::AsCultureInvariant(TEXT("LOCKED")));
	LockHintText->SetHiddenInGame(true);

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

void AMGC_PHCharacter::BeginPlay()
{
	Super::BeginPlay();

	// 订阅口哨（GS 各端都在）：席位被点名的角色在本端头顶亮出标记
	if (UWorld* World = GetWorld())
	{
		if (AMGC_PHGameState* GameState = World->GetGameState<AMGC_PHGameState>())
		{
			GameState->OnWhistleNative.AddUObject(this, &AMGC_PHCharacter::HandleWhistle);
		}
	}

	// 晚加入/重连时 OnRep 已错过：补应用当前伪装与定格态（幂等）。
	// 还原路径不带变身演出（抑制 MORPHED 字与缩放入场——历史变身不是当场变身）
	ApplyDisguise(false);
	ApplyLockState();
}

void AMGC_PHCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (const AMGC_PHPlayerState* PS = GetPlayerState<AMGC_PHPlayerState>())
	{
		if (!PS->IsAlive())
		{
			if (UCapsuleComponent* Capsule = GetCapsuleComponent())
			{
				if (Capsule->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
				{
					Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				}
			}
			if (DisguiseMesh && DisguiseMesh->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
			{
				DisguiseMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			}
		}
	}

	// 阶段/队伍速度两端各自执行（客户端预测一致；GS 移速为复制值）
	ApplyPhaseSpeed();

	// 口哨脉冲（P3）：标记显示期间 0.8s 内 3 次缩放鼓包
	TickWhistlePulse();

	// 变身入场演出（打磨波）：伪装网格 0.3 倍 → 目标缩放 0.2s 插值
	TickMorphScaleIn();

	// 定格锁定指示（打磨波）：bPropLocked && 本机控制才显示（仅本机可见的本地判断）
	UpdateLockIndicator();
}

void AMGC_PHCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AMGC_PHCharacter, CurrentDisguise);
	DOREPLIFETIME(AMGC_PHCharacter, bPropLocked);
}

// ---------------- 输入 ----------------

void AMGC_PHCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!EnhancedInput) return;

	// 代码构建上下文：无需项目侧任何 IMC/IA 资产（Reload/Ads 为占位，不绑定逻辑）
	InputContext = UMGC_InputLibrary::BuildShooterContext(this, IA_Move, IA_Look, IA_Fire, IA_Ads, IA_Reload, IA_Jump);

	// 锁定键：自建 IA 映射右键（与 Ads 占位同键，Ads 未绑定无实际效果）
	if (InputContext)
	{
		IA_PropLock = NewObject<UInputAction>(this, NAME_None);
		IA_PropLock->ValueType = EInputActionValueType::Boolean;
		InputContext->MapKey(IA_PropLock, EKeys::RightMouseButton);
	}

	EnhancedInput->BindAction(IA_Move, ETriggerEvent::Triggered, this, &AMGC_PHCharacter::Move);
	EnhancedInput->BindAction(IA_Look, ETriggerEvent::Triggered, this, &AMGC_PHCharacter::Look);
	EnhancedInput->BindAction(IA_Fire, ETriggerEvent::Started, this, &AMGC_PHCharacter::OnFireInput);
	EnhancedInput->BindAction(IA_PropLock, ETriggerEvent::Started, this, &AMGC_PHCharacter::OnLockInput);
	EnhancedInput->BindAction(IA_Jump, ETriggerEvent::Started, this, &AMGC_PHCharacter::OnJumpInput);
	EnhancedInput->BindAction(IA_Jump, ETriggerEvent::Completed, this, &ACharacter::StopJumping);

	if (IsLocallyControlled())
	{
		UMGC_InputLibrary::AddContextToLocalPlayer(InputContext, Cast<APlayerController>(Controller), 0);
	}
}

void AMGC_PHCharacter::UnPossessed()
{
	if (InputContext)
	{
		UMGC_InputLibrary::RemoveContextFromLocalPlayer(InputContext, Cast<APlayerController>(Controller));
	}
	Super::UnPossessed();
}

void AMGC_PHCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (AMGC_PHGameState* GameState = World->GetGameState<AMGC_PHGameState>())
		{
			GameState->OnWhistleNative.RemoveAll(this);
		}
	}
	if (InputContext)
	{
		UMGC_InputLibrary::RemoveContextFromLocalPlayer(InputContext, Cast<APlayerController>(Controller));
	}
	GetWorldTimerManager().ClearTimer(WhistleTimer);
	GetWorldTimerManager().ClearTimer(MorphHintTimer);
	Super::EndPlay(EndPlayReason);
}

void AMGC_PHCharacter::Move(const FInputActionValue& Value)
{
	if (!Controller) return;

	const FVector2D Axis = Value.Get<FVector2D>();
	const FRotator YawRot(0.f, Controller->GetControlRotation().Yaw, 0.f);
	AddMovementInput(YawRot.RotateVector(FVector::ForwardVector), Axis.X);
	AddMovementInput(YawRot.RotateVector(FVector::RightVector), Axis.Y);
}

void AMGC_PHCharacter::Look(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	AddControllerYawInput(Axis.X);
	AddControllerPitchInput(Axis.Y);
}

void AMGC_PHCharacter::OnJumpInput()
{
	// 锁定（定格）时本地门控跳跃（审计 P1）：锁定即世界坐标冻结，
	// 不允许借跳跃 + AirControl 滞空漂移挪位；MOVE_None 下引擎侧同样拒绝跳
	if (bPropLocked) return;
	Jump();
}

void AMGC_PHCharacter::OnFireInput()
{
	AMGC_PHPlayerController* PC = GetController<AMGC_PHPlayerController>();
	const AMGC_PHPlayerState* PS = GetPlayerState<AMGC_PHPlayerState>();
	if (!PC || !PS) return;

	if (PS->TeamId == 0)
	{
		// 伪装者：客户端先本地射线选目标，服务端复核距离/网格/队列。
		// 射线长度读 GS 配置的 MorphRangeCm 与服务端同源（审计 P5：原 500 硬编码
		// 在服务端 400 上限时构成 400-500cm 的静默拒绝死区）
		FVector ViewLoc;
		FRotator ViewRot;
		PC->GetPlayerViewPoint(ViewLoc, ViewRot);

		const UWorld* World = GetWorld();
		const AMGC_PHGameState* GameState = World ? World->GetGameState<AMGC_PHGameState>() : nullptr;
		// GS 未就绪时回退配置默认值（与 FMGC_PHConfig::MorphRangeCm 默认一致）
		const float MorphRangeCm = GameState ? GameState->GetMatchConfig().MorphRangeCm : 400.f;

		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MGC_PHMorphSelect), false);
		Params.AddIgnoredActor(this);

		if (World && MorphRangeCm > 0.f &&
			World->LineTraceSingleByChannel(Hit, ViewLoc, ViewLoc + ViewRot.Vector() * MorphRangeCm, ECC_Visibility, Params))
		{
			AActor* Target = Hit.GetActor();
			if (Target && (Target->IsA(AMGC_PHPropActor::StaticClass()) || Target->ActorHasTag(TEXT("MGCProp"))))
			{
				PC->Server_PHMorph(Target);
			}
		}
	}
	else if (PS->TeamId == 1)
	{
		// 猎人：只上报开火意图，命中/误射全部服务器裁决
		PC->Server_PHFire();

		// 即时反馈（打磨波，本地预测表现）：与服务端同参射线出 "HIT"/"MISS" 字；
		// 门镜像服务端裁决门，被丢弃的意图（射速内/非猎杀期）不出假反馈
		PredictHunterFireFeedback(PC, PS);
	}
}

void AMGC_PHCharacter::OnLockInput()
{
	const AMGC_PHPlayerState* PS = GetPlayerState<AMGC_PHPlayerState>();
	AMGC_PHPlayerController* PC = GetController<AMGC_PHPlayerController>();
	if (PS && PS->TeamId == 0 && PC)
	{
		PC->Server_PHSetPropLocked(!bPropLocked);
	}
}

// ---------------- 复制回调与应用 ----------------

void AMGC_PHCharacter::OnRep_DisguiseInfo()
{
	ApplyDisguise();
}

void AMGC_PHCharacter::OnRep_PropLocked()
{
	ApplyLockState();
}

void AMGC_PHCharacter::ApplyDisguise(bool bPlayMorphFeedback)
{
	const bool bValid = CurrentDisguise.bValid;

	// 有效伪装隐藏占位身体；无效还原（反向）
	if (BodyVisual)
	{
		BodyVisual->SetHiddenInGame(bValid);
	}
	if (HeadVisual)
	{
		HeadVisual->SetHiddenInGame(bValid);
	}

	if (!DisguiseMesh) return;

	// MeshPath 为引擎/地图内已存在网格软引用，两端 LoadSynchronous 即得
	UStaticMesh* LoadedMesh = bValid ? CurrentDisguise.MeshPath.LoadSynchronous() : nullptr;
	const AMGC_PHPlayerState* PS = GetPlayerState<AMGC_PHPlayerState>();
	const bool bAlive = !PS || PS->IsAlive();
	if (LoadedMesh)
	{
		DisguiseMesh->SetStaticMesh(LoadedMesh);
		DisguiseMesh->SetWorldScale3D(CurrentDisguise.WorldScale);
		DisguiseMesh->SetRelativeLocation(FVector(0.f, 0.f, CurrentDisguise.RelativeZ));
		DisguiseMesh->SetHiddenInGame(false);

		const bool bUseMeshHitbox = bAlive && LoadedMesh->GetBodySetup() != nullptr;
		DisguiseMesh->SetCollisionEnabled(bUseMeshHitbox ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
		if (UCapsuleComponent* Capsule = GetCapsuleComponent())
		{
			Capsule->SetCollisionResponseToChannel(ECC_Visibility, (!bAlive || bUseMeshHitbox) ? ECR_Ignore : ECR_Block);
		}

		if (bPlayMorphFeedback)
		{
			// 变身演出（打磨波，各端本地各自播放）：先落 0.3 倍（避免 OnRep 应用帧闪现全尺寸），
			// 0.2s 内插值回目标缩放 + 头顶 "MORPHED" 青色小字
			bMorphScaleAnimActive = true;
			MorphScaleAnimStartWorldTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
			DisguiseMesh->SetWorldScale3D(CurrentDisguise.WorldScale * PHMorphScaleInStartFraction);

			if (UWorld* MorphWorld = GetWorld())
			{
				const float HeadUp = GetSimpleCollisionHalfHeight() + 45.f;
				AMGC_FloatingTextActor::SpawnFloatingText(
					MorphWorld,
					GetActorLocation() + FVector(0.f, 0.f, HeadUp),
					FText::AsCultureInvariant(TEXT("MORPHED")),
					FLinearColor(0.3f, 0.9f, 1.0f), // 青
					1.2f,
					60.f,
					8.f);
			}
		}
	}
	else
	{
		// 未变身或软引用解析失败：还原隐藏（演出作废——Tick 侧遇无效伪装即停）
		bMorphScaleAnimActive = false;
		DisguiseMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		DisguiseMesh->SetHiddenInGame(true);
		if (UCapsuleComponent* Capsule = GetCapsuleComponent())
		{
			Capsule->SetCollisionResponseToChannel(ECC_Visibility, bAlive ? ECR_Block : ECR_Ignore);
		}
	}
}

void AMGC_PHCharacter::ApplyLockState()
{
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		if (bPropLocked)
		{
			// 彻底冻结（审计 P1）：DisableMovement 置 MOVE_None，空中重力/空气控制一并停止，
			// 且 CMC::CanAttemptJump（IsMovingOnGround||IsFalling）不成立 → 连跳也被引擎拒绝；
			// 仅 MaxWalkSpeed=0 挡不住跳跃（引擎 JumpIsAllowedInternal 不检查 MaxWalkSpeed）
			Movement->DisableMovement();
			Movement->Velocity = FVector::ZeroVector;
		}
		else
		{
			// 解锁恢复行走（速度由 ApplyPhaseSpeed 下一帧按阶段/队伍应用）
			Movement->SetMovementMode(MOVE_Walking);
		}
	}

	// 锁定停跟控制器 Yaw：胶囊（含伪装网格）不再旋转 = 旋转定格；
	// CameraBoom bUsePawnControlRotation 不变 → 相机仍自由旋转观察
	bUseControllerRotationYaw = !bPropLocked;
}

void AMGC_PHCharacter::ApplyPhaseSpeed()
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (!Movement) return;

	// 定格优先：锁定即停（OnRep/服务端直调也会立即应用一次）
	if (bPropLocked)
	{
		Movement->MaxWalkSpeed = 0.f;
		return;
	}

	const UWorld* World = GetWorld();
	const AMGC_PHGameState* GameState = World ? World->GetGameState<AMGC_PHGameState>() : nullptr;
	const AMGC_PHPlayerState* PS = GetPlayerState<AMGC_PHPlayerState>();
	const int32 Team = PS ? PS->TeamId : 0; // 未入座默认按伪装者（0）
	const EMGC_PHPhase Phase = GameState ? GameState->GetPHPhase() : EMGC_PHPhase::Hiding;

	float Speed = 0.f;
	if (GameState)
	{
		Speed = (Team == 1) ? GameState->GetHunterMoveSpeed() : GameState->GetPropMoveSpeed();
	}
	if (Phase == EMGC_PHPhase::Finished || (Phase == EMGC_PHPhase::Hiding && Team == 1))
	{
		Speed = 0.f; // 比赛结束全停；躲藏期猎人锁位
	}
	Movement->MaxWalkSpeed = Speed;
}

// ---------------- 口哨表现（各端本地） ----------------

void AMGC_PHCharacter::HandleWhistle(const TArray<int32>& PropSeats)
{
	const AMGC_PHPlayerState* PS = GetPlayerState<AMGC_PHPlayerState>();
	if (!PS || PS->SeatIndex == INDEX_NONE || !PropSeats.Contains(PS->SeatIndex)) return;

	ShowWhistleMarker();

	// 3D 口哨声（审计 P3）：引擎占位正弦 ping，各端在被点名角色位置本地播放；
	// 无衰减资产时为全向提示音（完整空间化留待打磨波配衰减资产）
	if (WhistleSound)
	{
		UGameplayStatics::SpawnSoundAtLocation(this, WhistleSound, GetActorLocation());
	}

	// 强制暴露 0.8 秒后自行熄灭（本地显隐）
	GetWorldTimerManager().SetTimer(WhistleTimer, this, &AMGC_PHCharacter::HideWhistleMarker, PHWhistleVisibleSeconds, false);
}

void AMGC_PHCharacter::ShowWhistleMarker()
{
	bWhistleMarkerActive = true;
	WhistleMarkerShowWorldTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	if (WhistleBall)
	{
		WhistleBall->SetHiddenInGame(false);
	}
	if (WhistleText)
	{
		WhistleText->SetHiddenInGame(false);
	}
}

void AMGC_PHCharacter::HideWhistleMarker()
{
	bWhistleMarkerActive = false;
	if (WhistleBall)
	{
		WhistleBall->SetHiddenInGame(true);
		WhistleBall->SetWorldScale3D(FVector(PHWhistleBallBaseScale)); // 复位脉冲基准
	}
	if (WhistleText)
	{
		WhistleText->SetHiddenInGame(true);
		WhistleText->SetWorldScale3D(FVector(PHWhistleTextBaseScale));
	}
}

void AMGC_PHCharacter::TickWhistlePulse()
{
	if (!bWhistleMarkerActive) return;

	const UWorld* World = GetWorld();
	if (!World) return;

	// 0.8s 显示窗内 3 次脉冲：|sin| 每半周期一个鼓包，3 个鼓包恰好铺满 0.8s（审计 P3）
	const float Elapsed = static_cast<float>(World->GetTimeSeconds() - WhistleMarkerShowWorldTime);
	const float Pulse = 1.f + 0.35f * FMath::Abs(FMath::Sin(3.f * PI * Elapsed / PHWhistleVisibleSeconds));
	if (WhistleBall)
	{
		WhistleBall->SetWorldScale3D(FVector(PHWhistleBallBaseScale * Pulse));
	}
	if (WhistleText)
	{
		WhistleText->SetWorldScale3D(FVector(PHWhistleTextBaseScale * Pulse));
	}
}

// ---------------- 变身拒绝反馈（本地端） ----------------

void AMGC_PHCharacter::ShowMorphHint()
{
	if (MorphHintText)
	{
		MorphHintText->SetHiddenInGame(false);
	}
	GetWorldTimerManager().SetTimer(MorphHintTimer, this, &AMGC_PHCharacter::HideMorphHint, 1.f, false);
}

void AMGC_PHCharacter::HideMorphHint()
{
	if (MorphHintText)
	{
		MorphHintText->SetHiddenInGame(true);
	}
}

// ---------------- 打磨波本地表现（零新增复制通道） ----------------

void AMGC_PHCharacter::TickMorphScaleIn()
{
	if (!bMorphScaleAnimActive || !DisguiseMesh) return;

	const UWorld* World = GetWorld();
	if (!World)
	{
		bMorphScaleAnimActive = false;
		return;
	}

	// 演出中还原（ApplyDisguise 无效分支已停）/伪装段异常：停演并交还目标缩放
	if (!CurrentDisguise.bValid)
	{
		bMorphScaleAnimActive = false;
		DisguiseMesh->SetWorldScale3D(CurrentDisguise.WorldScale);
		return;
	}

	// 0.2s 从 0.3 倍插值到 1 倍（基准为服务端预计算的 WorldScale）
	const float Alpha = FMath::Clamp(
		static_cast<float>((World->GetTimeSeconds() - MorphScaleAnimStartWorldTime) / PHMorphScaleInDuration),
		0.f, 1.f);
	DisguiseMesh->SetWorldScale3D(CurrentDisguise.WorldScale *
		FMath::Lerp(PHMorphScaleInStartFraction, 1.f, Alpha));

	if (Alpha >= 1.f)
	{
		bMorphScaleAnimActive = false; // 恰好落在目标缩放，无需终帧校正
	}
}

void AMGC_PHCharacter::UpdateLockIndicator()
{
	if (!LockHintText) return;

	// 仅本机可见（任务明说本地判断）：本机控制端按 bPropLocked 展示；
	// 远端 Tick 从不展开该组件（构造即隐藏），Tick 刷新可容忍 Controller 晚于复制属性就位
	LockHintText->SetHiddenInGame(!(bPropLocked && IsLocallyControlled()));
}

void AMGC_PHCharacter::PredictHunterFireFeedback(AMGC_PHPlayerController* PC, const AMGC_PHPlayerState* PS)
{
	UWorld* World = GetWorld();
	if (!World || !PC || !PS) return;

	// 镜像服务端裁决门（MGC_PHGameMode::SubmitFire）：非猎杀期/自身阵亡/射速间隔内的意图
	// 服务端会丢弃——本地同样不反馈。门只拦反馈，不拦 Server_PHFire 上报（保持既有意图流）。
	const AMGC_PHGameState* GameState = World->GetGameState<AMGC_PHGameState>();
	if (!GameState || GameState->GetPHPhase() != EMGC_PHPhase::Hunting || !PS->IsAlive()) return;
	const float Now = static_cast<float>(World->GetTimeSeconds());
	if (Now - LastPredictFireWorldTime < PHHunterFireInterval) return;
	LastPredictFireWorldTime = Now;

	// 伤害数值读 GS 复制配置（与服务端 ServerConfig 同源；未到包时用结构默认值兜底）
	const FMGC_PHConfig Config = GameState->GetMatchConfig();

	// 与服务端同参射线：射手视点 + ECC_Visibility + 忽略自身
	FVector ViewLoc;
	FRotator ViewRot;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot);

	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(MGC_PHHunterFirePredict), false);
	Params.AddIgnoredActor(this);

	if (!World->LineTraceSingleByChannel(Hit, ViewLoc, ViewLoc + ViewRot.Vector() * PHHunterFireMaxRangeCm, ECC_Visibility, Params))
	{
		return; // 空射：服务端不罚，本地不反馈
	}

	// 命中存活伪装者 → 命中点金 "HIT -N"；其余任何实体（真道具/墙体/猎人队友）→ 弹着点红 "MISS -N"
	// （受害者头顶 "-N" 与血条字由 PC 轮询复制血量统一出，避免命中点/头顶双源叠字）
	const AMGC_PHCharacter* VictimChar = Cast<AMGC_PHCharacter>(Hit.GetActor());
	const AMGC_PHPlayerState* VictimPS = VictimChar ? VictimChar->GetPlayerState<AMGC_PHPlayerState>() : nullptr;
	const bool bHitLivingProp = VictimPS && VictimPS->TeamId == 0 && VictimPS->IsAlive();

	if (bHitLivingProp)
	{
		AMGC_FloatingTextActor::SpawnFloatingText(
			World,
			Hit.ImpactPoint,
			FText::AsCultureInvariant(FString::Printf(TEXT("HIT -%d"), FMath::RoundToInt(Config.HunterDamagePerShot))),
			FLinearColor(1.0f, 0.82f, 0.25f), // 金
			0.9f,
			80.f,
			8.f);
	}
	else
	{
		AMGC_FloatingTextActor::SpawnFloatingText(
			World,
			Hit.ImpactPoint,
			FText::AsCultureInvariant(FString::Printf(TEXT("MISS -%d"), FMath::RoundToInt(Config.MissPenaltyHp))),
			FLinearColor(0.95f, 0.25f, 0.25f), // 警示红
			0.9f,
			80.f,
			8.f);
	}
}
