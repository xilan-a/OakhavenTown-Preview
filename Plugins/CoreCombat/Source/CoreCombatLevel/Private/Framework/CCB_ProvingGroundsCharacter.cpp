// Copyright Cooker Game. All Rights Reserved.

#include "Framework/CCB_ProvingGroundsCharacter.h"
#include "Framework/CCB_ProvingGroundsPlayerController.h"
#include "UI/CCB_LevelDebugHUD.h"
#include "Actors/CCB_RicochetTestRig.h"
#include "Actors/CCB_ActionInterruptTester.h"
#include "Actors/CCB_ParryAttackBot.h"
#include "Actors/CCB_AttachmentModBench.h"
#include "Actors/CCB_DeployableTestActor.h"
#include "Solvers/CCB_UseActionSolver.h"
#include "Solvers/CCB_WeaponMechanicsSolvers.h"
#include "Solvers/CCB_ThrowableSolver.h"
#include "Solvers/CCB_DeployableSolvers.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Components/CapsuleComponent.h"
#include "Components/CCB_CombatFeelComponent.h"
#include "Components/CCB_SuppressionComponent.h"
#include "Components/Submodules/CCB_PredictionLedger.h"
#include "Data/CCB_GuardProfile.h"
#include "Types/CCB_Tags.h"
#include "Data/CCB_AttackDefinition.h"
#include "DrawDebugHelpers.h"
#include "Engine/AssetManager.h"
#include "Engine/OverlapResult.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Misc/PackageName.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "Solvers/CCB_SimulationLibrary.h"
#include "Utils/CCB_ProvingGroundsCatalog.h"

ACCB_ProvingGroundsCharacter::ACCB_ProvingGroundsCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicateMovement(true);

	// 1. 胶囊体与碰撞基础配置
	GetCapsuleComponent()->InitCapsuleSize(42.0f, 96.0f);
	GetCapsuleComponent()->SetCollisionProfileName(TEXT("Pawn"));

	// 2. 移动组件运动参数
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = true;
	bUseControllerRotationRoll = false;

	GetCharacterMovement()->bOrientRotationToMovement = false;
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 600.0f, 0.0f);
	GetCharacterMovement()->MaxWalkSpeed = 450.0f;
	GetCharacterMovement()->MaxWalkSpeedCrouched = 220.0f;
	GetCharacterMovement()->JumpZVelocity = 500.0f;
	GetCharacterMovement()->AirControl = 0.25f;
	GetCharacterMovement()->NavAgentProps.bCanCrouch = true;

	// 3. 摄像机悬臂 (越肩第三人称视角)
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 250.0f;
	CameraBoom->SocketOffset = FVector(0.0f, 45.0f, 25.0f);
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 16.0f;

	// 4. 主摄像机
	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	// 5. 挂载服务端权威战斗管线核心组件（严禁客户端通过 CombatComponent 竞争切枪 RPC）
	CombatComponent = CreateDefaultSubobject<UCCB_CombatComponent>(TEXT("CombatComponent"));
	CombatComponent->SetIsReplicated(true);
	CombatComponent->bAllowClientAuthoritativeWeaponSwitch = false;

	// 5.5 近失压制组件（受害者侧）
	SuppressionComponent = CreateDefaultSubobject<UCCB_SuppressionComponent>(TEXT("SuppressionComponent"));
	SuppressionComponent->SetIsReplicated(true);

	// 5.6 COD 级第三人称/第一人称双模枪械使用体感组件
	CombatFeelComponent = CreateDefaultSubobject<UCCB_CombatFeelComponent>(TEXT("CombatFeelComponent"));

	// 6. 武器表现组件
	WeaponMeshComp = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("EquippedWeaponMesh"));
	WeaponMeshComp->SetupAttachment(GetMesh());
	WeaponMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WeaponMeshComp->ComponentTags.AddUnique(TEXT("WeaponPresentation"));

	StaticWeaponMeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("EquippedStaticWeapon"));
	StaticWeaponMeshComp->SetupAttachment(GetMesh());
	StaticWeaponMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	StaticWeaponMeshComp->ComponentTags.AddUnique(TEXT("WeaponPresentation"));

	// 7. 默认骨骼网格相对变换配置（可配置软引用资产，避免在 BeginPlay 硬编码同步加载）
	GetMesh()->SetRelativeLocation(FVector(0.0f, 0.0f, -96.0f));
	GetMesh()->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	DefaultCharacterMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple")));

	// 8. 默认快捷武器栏配置
	WeaponLoadout.Add(TSoftObjectPtr<UCCB_WeaponDefinition>(FSoftObjectPath(TEXT("/CoreCombat/Data/Weapons/DA_CCB_AssaultRifle.DA_CCB_AssaultRifle"))));
	WeaponLoadout.Add(TSoftObjectPtr<UCCB_WeaponDefinition>(FSoftObjectPath(TEXT("/CoreCombat/Data/Weapons/DA_CCB_Pistol.DA_CCB_Pistol"))));
	WeaponLoadout.Add(TSoftObjectPtr<UCCB_WeaponDefinition>(FSoftObjectPath(TEXT("/CoreCombat/Data/Weapons/DA_CCB_Shotgun.DA_CCB_Shotgun"))));
	WeaponLoadout.Add(TSoftObjectPtr<UCCB_WeaponDefinition>(FSoftObjectPath(TEXT("/CoreCombat/Data/Weapons/DA_CCB_FryingPan.DA_CCB_FryingPan"))));
}

void ACCB_ProvingGroundsCharacter::SetGenericTeamId(const FGenericTeamId& InTeamId)
{
	if (!HasAuthority()) return;
	TeamId = InTeamId;
}

void ACCB_ProvingGroundsCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ACCB_ProvingGroundsCharacter, WeaponLoadout);
	DOREPLIFETIME(ACCB_ProvingGroundsCharacter, CurrentWeaponIndex);
	DOREPLIFETIME(ACCB_ProvingGroundsCharacter, ReplicatedWeaponName);
	DOREPLIFETIME(ACCB_ProvingGroundsCharacter, TeamId);
	DOREPLIFETIME(ACCB_ProvingGroundsCharacter, CurrentHealth);
	DOREPLIFETIME(ACCB_ProvingGroundsCharacter, MaxHealth);
	DOREPLIFETIME(ACCB_ProvingGroundsCharacter, CurrentShield);
	DOREPLIFETIME(ACCB_ProvingGroundsCharacter, MaxShield);
	DOREPLIFETIME(ACCB_ProvingGroundsCharacter, CurrentStamina);
	DOREPLIFETIME(ACCB_ProvingGroundsCharacter, MaxStamina);
	DOREPLIFETIME_CONDITION(ACCB_ProvingGroundsCharacter, ReplicatedAmmoSnapshot, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ACCB_ProvingGroundsCharacter, HeatState, COND_OwnerOnly);
}

void ACCB_ProvingGroundsCharacter::BeginPlay()
{
	Super::BeginPlay();

	FCCB_ProvingGroundsCatalog::EnsureInitialized();

	// 异步加载可配置默认角色骨骼网格（仅客户端/监听端执行，严禁同步阻塞主线程）
	if (!IsRunningDedicatedServer() && GetMesh() && !GetMesh()->GetSkeletalMeshAsset() && !DefaultCharacterMesh.IsNull())
	{
		if (USkeletalMesh* LoadedMesh = DefaultCharacterMesh.Get())
		{
			GetMesh()->SetSkeletalMeshAsset(LoadedMesh);
		}
		else
		{
			const FSoftObjectPath MeshPath = DefaultCharacterMesh.ToSoftObjectPath();
			if (FPackageName::DoesPackageExist(MeshPath.GetLongPackageName()))
			{
				TWeakObjectPtr<ACCB_ProvingGroundsCharacter> WeakSelf(this);
				CharacterMeshLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
					MeshPath,
					FStreamableDelegate::CreateLambda([WeakSelf]()
					{
						ACCB_ProvingGroundsCharacter* Self = WeakSelf.Get();
						if (!IsValid(Self) || !Self->GetMesh() || Self->GetMesh()->GetSkeletalMeshAsset()) return;
						if (USkeletalMesh* AsyncMesh = Self->DefaultCharacterMesh.Get())
						{
							Self->GetMesh()->SetSkeletalMeshAsset(AsyncMesh);
						}
					}));
			}
		}
	}

	// 异步预加载快捷栏武器与表现网格，消除切枪卡顿
	if (!IsRunningDedicatedServer())
	{
		TArray<FSoftObjectPath> AssetsToPreload;
		for (int32 Idx = 0; Idx < WeaponLoadout.Num(); ++Idx)
		{
			if (UCCB_WeaponDefinition* CatDef = ResolveLoadoutWeapon(Idx))
			{
				if (!CatDef->WorldSkeletalMesh.IsNull() && !CatDef->WorldSkeletalMesh.Get())
				{
					const FSoftObjectPath P = CatDef->WorldSkeletalMesh.ToSoftObjectPath();
					if (FPackageName::DoesPackageExist(P.GetLongPackageName())) AssetsToPreload.AddUnique(P);
				}
				if (!CatDef->WorldStaticMesh.IsNull() && !CatDef->WorldStaticMesh.Get())
				{
					const FSoftObjectPath P = CatDef->WorldStaticMesh.ToSoftObjectPath();
					if (FPackageName::DoesPackageExist(P.GetLongPackageName())) AssetsToPreload.AddUnique(P);
				}
			}
		}
		if (AssetsToPreload.Num() > 0)
		{
			LoadoutPreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(AssetsToPreload);
		}
	}

	if (CombatComponent)
	{
		CombatComponent->OnWeaponChanged.AddUniqueDynamic(this, &ACCB_ProvingGroundsCharacter::HandleWeaponChanged);
		// 绑定服务端权威结算事件（含专用服务器同步触发），驱动权威热量与弹药对账
		CombatComponent->OnAuthoritativeAttackResolved.AddUniqueDynamic(this, &ACCB_ProvingGroundsCharacter::HandleShotResolved);
		// 配件变化（枪匠台装卸）实时反映到弹匣容量
		CombatComponent->OnAttachmentsChanged.AddUniqueDynamic(this, &ACCB_ProvingGroundsCharacter::HandleAttachmentsChanged);
		CombatComponent->OnWeaponActionStateChanged.AddUniqueDynamic(this, &ACCB_ProvingGroundsCharacter::HandleWeaponActionStateChanged);

		// Bug 3 修复: 动态构建默认 GuardProfile 注入 CombatComponent，使举盾格挡与完美招架生效
		if (!CombatComponent->DefaultGuardProfile)
		{
			UCCB_GuardProfile* DefaultGuard = NewObject<UCCB_GuardProfile>(this);
			DefaultGuard->HalfAngleDegrees = 80.0f;
			DefaultGuard->DamageMitigationRatio = 0.8f;
			DefaultGuard->ParryWindowDurationSeconds = 0.25f;
			CombatComponent->DefaultGuardProfile = DefaultGuard;
		}
	}

	if (HasAuthority())
	{
		EnsureResourceProvider();
		EquipWeaponSlot(0);
	}
	else
	{
		OnRep_ReplicatedWeaponName();
	}
}

void ACCB_ProvingGroundsCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (CombatComponent)
	{
		CombatComponent->OnWeaponChanged.RemoveDynamic(this, &ACCB_ProvingGroundsCharacter::HandleWeaponChanged);
		CombatComponent->OnAuthoritativeAttackResolved.RemoveDynamic(this, &ACCB_ProvingGroundsCharacter::HandleShotResolved);
		CombatComponent->OnAttachmentsChanged.RemoveDynamic(this, &ACCB_ProvingGroundsCharacter::HandleAttachmentsChanged);
		CombatComponent->OnWeaponActionStateChanged.RemoveDynamic(this, &ACCB_ProvingGroundsCharacter::HandleWeaponActionStateChanged);
	}
	if (CharacterMeshLoadHandle.IsValid()) { CharacterMeshLoadHandle->CancelHandle(); CharacterMeshLoadHandle.Reset(); }
	if (LoadoutPreloadHandle.IsValid()) { LoadoutPreloadHandle->CancelHandle(); LoadoutPreloadHandle.Reset(); }
	if (WeaponMeshLoadHandle.IsValid()) { WeaponMeshLoadHandle->CancelHandle(); WeaponMeshLoadHandle.Reset(); }

	Super::EndPlay(EndPlayReason);
}

void ACCB_ProvingGroundsCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	EnsureResourceProvider();
}

void ACCB_ProvingGroundsCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 1. 生命/护盾与过热状态实时喂入 CombatFeelComponent（FOV 与越肩弹簧臂已由 CombatFeelComponent 统一驱动）
	if (CombatFeelComponent)
	{
		const float HealthPct = MaxHealth > 0.0f ? (CurrentHealth / MaxHealth) : 1.0f;
		const float ShieldPct = MaxShield > 0.0f ? (CurrentShield / MaxShield) : 0.0f;
		CombatFeelComponent->SetVitalsNormalized(HealthPct, ShieldPct);
		const float HeatAlpha = HeatConfig.OverheatThreshold > 0.01f ? (HeatState.CurrentHeat / HeatConfig.OverheatThreshold) : 0.0f;
		CombatFeelComponent->SetWeaponHeatNormalized(HeatAlpha, HeatState.bIsOverheated);
	}

	// 2. 使用动作时序步进、移动/开火打断检测与生效
	if (bIsPerformingUseAction)
	{
		if (CurrentHealth <= 0.0f)
		{
			ActiveUseActionState.bInterrupted = true;
			bIsPerformingUseAction = false;
			if (HasAuthority()) ClientInterruptUseAction();
		}
		else if (UCCB_UseActionSolver::CheckInterrupt(ActiveUseActionDef, GetVelocity().Size2D(), 0.0f, false, bIsFiringInputHeld))
		{
			ActiveUseActionState.bInterrupted = true;
			bIsPerformingUseAction = false;
			if (HasAuthority()) ClientInterruptUseAction();
		}
		else
		{
			bool bJustCommitted = false;
			bool bJustFinished = false;
			UCCB_UseActionSolver::StepUseAction(ActiveUseActionState, ActiveUseActionDef, DeltaSeconds, bJustCommitted, bJustFinished);

			if (bJustFinished)
			{
				if (HasAuthority() && CurrentHealth > 0.0f)
				{
					if (ActiveUseActionDef.ActionTag.MatchesTag(CCB_Tags::Action_Use_Bandage))
					{
						CurrentHealth = FMath::Min(MaxHealth, CurrentHealth + 35.0f);
					}
					else if (ActiveUseActionDef.ActionTag.MatchesTag(CCB_Tags::Action_Use_ArmorPlate))
					{
						CurrentShield = FMath::Min(MaxShield, CurrentShield + 25.0f);
					}
				}
				bIsPerformingUseAction = false;
			}
		}
	}

	// 3. 过热机制服务端权威被动冷却与屏息状态维护
	const bool bHoldingHeatWeapon = IsHoldingHeatWeapon();
	if (HasAuthority())
	{
		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		const bool bShotRecently = (Now - LastHeatShotServerTime) <= 0.25;
		if (!bHoldingHeatWeapon || HeatState.bIsOverheated || !bShotRecently)
		{
			UCCB_WeaponMechanicsSolvers::StepHeat(HeatState, HeatConfig, false, DeltaSeconds);
		}
	}
	if (bHoldingHeatWeapon && HeatState.bIsOverheated && bIsFiringInputHeld)
	{
		StopFire();
	}

	if (bIsBipodDeployed)
	{
		if (FVector::DistSquared2D(GetActorLocation(), DeployedPlayerLocation) > FMath::Square(40.0f))
		{
			bIsBipodDeployed = false;
			if (CombatComponent) CombatComponent->SetBipodDeployed(false);
			DeployFeedbackMessage = TEXT("【两脚架已自动收起 (移动脱离掩体)】");
			DeployFeedbackExpireTime = GetWorld() ? GetWorld()->GetTimeSeconds() + 2.0 : 0.0;
		}
	}

	const bool bValidBreath = UCCB_WeaponMechanicsSolvers::StepBreath(BreathRemaining, bHoldingBreath, BreathConfig, DeltaSeconds, BreathSwayMultiplier);
	if (!bValidBreath) bHoldingBreath = false;

	// 3.1 瞄准状态呼吸镜头晃动与屏息稳定 (仅本地主控且未架枪时生效)
	if (IsLocallyControlled() && CombatComponent && CombatComponent->IsAiming() && !bIsBipodDeployed)
	{
		const FCCB_WeaponHandlingConfiguration& Handling = CombatComponent->GetResolvedHandlingConfiguration();
		const float TimeSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
		const float Freq = FMath::Max(Handling.IdleSwayFrequencyHz, 0.5f) * 2.0f * PI;
		const float SniperScale = (Handling.AimedFieldOfViewDegrees < 30.0f) ? 8.0f : 2.5f;
		const float SwayMult = BreathSwayMultiplier * SniperScale * DeltaSeconds;

		const float PitchSway = FMath::Sin(TimeSec * Freq) * Handling.IdleSwayPitchDegrees * SwayMult;
		const float YawSway = FMath::Cos(TimeSec * Freq * 0.7f) * Handling.IdleSwayYawDegrees * SwayMult;
		AddControllerPitchInput(PitchSway);
		AddControllerYawInput(YawSway);
	}

	// 3.2 投掷物抛物线瞄准预测指示 (仅本地主控按住右键瞄准时显示，同时支持飞刀与餐盘，带真实碰撞截断与落点光环)
	if (IsLocallyControlled() && CombatComponent && CombatComponent->IsAiming() && GetWorld() && !IsRunningDedicatedServer())
	{
		UCCB_WeaponDefinition* Wep = CombatComponent->GetWeaponDefinition();
		const UCCB_ProjectileTargetingModule* ProjMod = nullptr;
		if (Wep)
		{
			for (const FCCB_AttackBinding& Binding : Wep->AttackBindings)
			{
				if (Binding.AimedAttackDefinition)
				{
					ProjMod = Cast<UCCB_ProjectileTargetingModule>(Binding.AimedAttackDefinition->TargetingModule);
					if (ProjMod) break;
				}
				if (Binding.AttackDefinition)
				{
					ProjMod = Cast<UCCB_ProjectileTargetingModule>(Binding.AttackDefinition->TargetingModule);
					if (ProjMod) break;
				}
			}
		}

		// 对受重力影响的投掷物（飞刀/餐盘等）绘制高可见度抛物线与落点圆环
		if (ProjMod && ProjMod->GravityScale > 0.05f)
		{
			FVector AimOrig = GetActorLocation();
			FVector AimDir = GetActorForwardVector();
			UCCB_SimulationLibrary::ResolveCharacterAimParameters(this, FollowCamera, AimOrig, AimDir);

			// 从角色右肩外侧上方引出预览起点，彻底避开第三人称角色身体遮挡
			const FVector RightOffset = FollowCamera ? FollowCamera->GetRightVector() * 28.0f : GetActorRightVector() * 28.0f;
			const FVector StartLoc = GetActorLocation() + FVector(0.0f, 0.0f, 55.0f) + RightOffset + AimDir * 25.0f;

			FCCB_AttackContext PreviewCtx;
			PreviewCtx.InstigatorActor = this;
			PreviewCtx.WeaponDefinition = Wep;
			PreviewCtx.Request.AimOrigin = AimOrig;
			PreviewCtx.Request.AimDirection = AimDir;

			FVector ResolvedSpawn, LaunchDir;
			if (!ProjMod->ResolveLaunchTransform(PreviewCtx, ResolvedSpawn, LaunchDir))
			{
				LaunchDir = AimDir;
			}

			const float LaunchSpeed = ProjMod->ComputeLaunchSpeed(100.0f);
			TArray<FVector> ArcPoints;
			UCCB_ThrowableSolver::PredictThrowArc(StartLoc, LaunchDir * LaunchSpeed, ProjMod->GravityScale, 0.035f, 2.0f, ArcPoints);

			FCollisionQueryParams ArcTraceParams(TEXT("ThrowArcPreview"), false, this);
			FVector LandingPoint = ArcPoints.Last();
			FVector LandingNormal = FVector::UpVector;
			bool bFoundLanding = false;

			for (int32 i = 0; i < ArcPoints.Num() - 1; ++i)
			{
				FHitResult ArcHit;
				if (GetWorld()->LineTraceSingleByChannel(ArcHit, ArcPoints[i], ArcPoints[i + 1], ECC_Visibility, ArcTraceParams))
				{
					DrawDebugLine(GetWorld(), ArcPoints[i], ArcHit.ImpactPoint, FColor(0, 255, 180), false, -1.0f, 0, 2.5f);
					LandingPoint = ArcHit.ImpactPoint;
					LandingNormal = ArcHit.ImpactNormal;
					bFoundLanding = true;
					break;
				}
				DrawDebugLine(GetWorld(), ArcPoints[i], ArcPoints[i + 1], FColor(0, 255, 180), false, -1.0f, 0, 2.5f);
			}

			// 绘制落点靶心球与贴地圆环
			DrawDebugSphere(GetWorld(), LandingPoint, 10.0f, 12, FColor(255, 220, 40), false, -1.0f, 0, 2.0f);
			if (bFoundLanding)
			{
				DrawDebugCircle(GetWorld(), LandingPoint + LandingNormal * 2.0f, 28.0f, 24, FColor(0, 255, 180), false, -1.0f, 0, 2.0f,
					FVector(1.0f, 0.0f, 0.0f), FVector(0.0f, 1.0f, 0.0f), false);
			}
		}
	}

	// 4. 耐力消耗与自动恢复（严格服务端权威，杜绝客户端写复制属性导致心跳抖动）
	if (HasAuthority())
	{
		const bool bSprintingAndMoving = CombatComponent && CombatComponent->IsOwnerSprinting() && GetVelocity().Size2D() > 15.0f;
		if (bSprintingAndMoving)
		{
			CurrentStamina = FMath::Max(0.0f, CurrentStamina - DeltaSeconds * 22.0f);
			if (CurrentStamina <= 0.0f) StopSprint();
		}
		else if (bHoldingBreath)
		{
			CurrentStamina = FMath::Max(0.0f, CurrentStamina - DeltaSeconds * 15.0f);
			if (CurrentStamina <= 0.0f) StopHoldBreath();
		}
		else if (CombatComponent && !CombatComponent->IsGuarding())
		{
			CurrentStamina = FMath::Min(MaxStamina, CurrentStamina + DeltaSeconds * 15.0f);
		}
	}

	// 5. 规则无后坐力模式持续重置镜头震颤与后坐累积
	if (const ACCB_ProvingGroundsPlayerController* PGPC = Cast<ACCB_ProvingGroundsPlayerController>(GetController()))
	{
		if (PGPC->GetRulesState().bZeroRecoil && CombatComponent)
		{
			CombatComponent->ResetLocalRecoil();
		}
	}

	// 6. 交互物体准星射线检测（仅本地主控非专用服务器执行）
	UpdateInteractionTrace();
}

void ACCB_ProvingGroundsCharacter::UpdateInteractionTrace()
{
	if (!IsLocallyControlled() || IsRunningDedicatedServer()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	const FVector TraceStart = FollowCamera ? FollowCamera->GetComponentLocation() : GetActorLocation();
	const FVector TraceForward = FollowCamera ? FollowCamera->GetForwardVector() : GetActorForwardVector();
	// 第三人称悬臂长 250cm，探测距离设为 650cm（即角色前方约 400cm），确保低头看地面地雷 100% 够得着
	const FVector TraceEnd = TraceStart + TraceForward * 650.0f;

	FHitResult Hit;
	FCollisionQueryParams Params(TEXT("InteractionTrace"), false, this);

	AActor* Candidate = nullptr;
	if (World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility, Params))
	{
		Candidate = Hit.GetActor();
	}

	auto IsInteractiveTarget = [](const AActor* Act) -> bool
	{
		return Act && (Act->IsA<ACCB_DeployableTestActor>()
			|| Act->IsA<ACCB_RicochetTestRig>()
			|| Act->IsA<ACCB_ActionInterruptTester>()
			|| Act->IsA<ACCB_AttachmentModBench>());
	};

	// 若细射线打在地板上，使用 260cm 空间球形重叠查询替代全图 TActorIterator 遍历
	if (!IsInteractiveTarget(Candidate))
	{
		Candidate = nullptr;
		float BestDistSq = FMath::Square(260.0f);
		TArray<FOverlapResult> Overlaps;
		FCollisionObjectQueryParams ObjParams(FCollisionObjectQueryParams::AllDynamicObjects);
		if (World->OverlapMultiByObjectType(
			Overlaps, GetActorLocation(), FQuat::Identity, ObjParams, FCollisionShape::MakeSphere(260.0f), Params))
		{
			for (const FOverlapResult& Ov : Overlaps)
			{
				AActor* Act = Ov.GetActor();
				if (!IsInteractiveTarget(Act)) continue;
				const float DistSq = FVector::DistSquared(GetActorLocation(), Act->GetActorLocation());
				if (DistSq < BestDistSq)
				{
					const FVector DirToAct = (Act->GetActorLocation() - TraceStart).GetSafeNormal();
					if (FVector::DotProduct(TraceForward, DirToAct) > 0.75f)
					{
						BestDistSq = DistSq;
						Candidate = Act;
					}
				}
			}
		}
	}

	FocusedInteractiveActor = Candidate;
}

// ------------------------------------------------------------------------------------------------
// Port C: ICCB_CombatResourceProvider 实现
// ------------------------------------------------------------------------------------------------
bool ACCB_ProvingGroundsCharacter::CanAfford(const FGameplayTag& ResourceTag, float CostAmount) const
{
	if (ResourceTag.MatchesTag(CCB_Tags::Resource_Stamina))
	{
		return CurrentStamina >= CostAmount;
	}
	return true;
}

FCCB_ResourceReceipt ACCB_ProvingGroundsCharacter::CommitCost(const FGameplayTag& ResourceTag, float CostAmount)
{
	FCCB_ResourceReceipt Receipt;
	Receipt.ReceiptId = FGuid::NewGuid();
	Receipt.ResourceTag = ResourceTag;
	Receipt.AmountCommitted = CostAmount;
	Receipt.TimestampSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	Receipt.bValid = true;

	if (ResourceTag.MatchesTag(CCB_Tags::Resource_Stamina))
	{
		CurrentStamina = FMath::Max(0.0f, CurrentStamina - CostAmount);
	}
	return Receipt;
}

bool ACCB_ProvingGroundsCharacter::RollbackCost(const FCCB_ResourceReceipt& Receipt)
{
	if (!Receipt.bValid) return false;
	if (Receipt.ResourceTag.MatchesTag(CCB_Tags::Resource_Stamina))
	{
		CurrentStamina = FMath::Min(MaxStamina, CurrentStamina + Receipt.AmountCommitted);
	}
	return true;
}

float ACCB_ProvingGroundsCharacter::GetResourceAmount(const FGameplayTag& ResourceTag) const
{
	if (ResourceTag.MatchesTag(CCB_Tags::Resource_Stamina))
	{
		return CurrentStamina;
	}
	return 100.0f;
}

float ACCB_ProvingGroundsCharacter::TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser)
{
	if (!HasAuthority()) return 0.0f;
	if (!FMath::IsFinite(DamageAmount) || DamageAmount <= 0.0f || CurrentHealth <= 0.0f) return 0.0f;
	if (DamageCauser == this || (EventInstigator && EventInstigator == GetController())) return 0.0f;

	float ActualDamage = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (ActualDamage <= 0.0f && DamageAmount > 0.0f) ActualDamage = DamageAmount;
	if (ActualDamage <= 0.0f) return 0.0f;

	// 1. 评估使用动作打断 (电击/枪击扣血打断: 绷带阈值5.0可被打断，护甲板阈值15.0不被微量电击打断)
	if (bIsPerformingUseAction)
	{
		const float Speed = GetVelocity().Size2D();
		const bool bInterrupted = UCCB_UseActionSolver::CheckInterrupt(ActiveUseActionDef, Speed, ActualDamage, false, false);
		if (bInterrupted)
		{
			ActiveUseActionState.bInterrupted = true;
			bIsPerformingUseAction = false;
			ClientInterruptUseAction();
		}
	}

	// 2. 护盾与生命值折算（单一真实结算路径，移除重复扣血特判）
	const bool bHadShield = CurrentShield > 0.0f;
	if (bHadShield)
	{
		const float Absorbed = FMath::Min(CurrentShield, ActualDamage);
		CurrentShield -= Absorbed;
		const float Remaining = ActualDamage - Absorbed;
		CurrentHealth = FMath::Max(0.0f, CurrentHealth - Remaining);
	}
	else
	{
		CurrentHealth = FMath::Max(0.0f, CurrentHealth - ActualDamage);
	}

	const bool bBrokeShield = bHadShield && CurrentShield <= 0.0f;
	FVector DamageOrigin = FVector::ZeroVector;
	if (DamageCauser) DamageOrigin = DamageCauser->GetActorLocation();
	else if (EventInstigator && EventInstigator->GetPawn()) DamageOrigin = EventInstigator->GetPawn()->GetActorLocation();

	ClientNotifyIncomingDamage(ActualDamage, DamageOrigin, bHadShield, bBrokeShield);

	return ActualDamage;
}

void ACCB_ProvingGroundsCharacter::ClientNotifyIncomingDamage_Implementation(
	float DamageAmount, FVector WorldDamageOrigin, bool bArmorHit, bool bShieldBroken)
{
	if (CombatFeelComponent) CombatFeelComponent->NotifyIncomingDamage(DamageAmount, WorldDamageOrigin, bArmorHit, bShieldBroken);
}

void ACCB_ProvingGroundsCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	if (!PlayerInputComponent) return;

	// 1. 移动与视角轴映射
	PlayerInputComponent->BindAxis(TEXT("MoveForward"), this, &ACCB_ProvingGroundsCharacter::MoveForward);
	PlayerInputComponent->BindAxis(TEXT("MoveBackward"), this, &ACCB_ProvingGroundsCharacter::MoveBackward);
	PlayerInputComponent->BindAxis(TEXT("MoveRight"), this, &ACCB_ProvingGroundsCharacter::MoveRight);
	PlayerInputComponent->BindAxis(TEXT("MoveLeft"), this, &ACCB_ProvingGroundsCharacter::MoveLeft);
	PlayerInputComponent->BindAxis(TEXT("Turn"), this, &ACCB_ProvingGroundsCharacter::Turn);
	PlayerInputComponent->BindAxis(TEXT("LookUp"), this, &ACCB_ProvingGroundsCharacter::LookUp);

	// 2. 键盘基础移动动作
	PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::StartJump);
	PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Released, this, &ACCB_ProvingGroundsCharacter::StopJump);

	PlayerInputComponent->BindKey(EKeys::LeftShift, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::StartSprint);
	PlayerInputComponent->BindKey(EKeys::LeftShift, IE_Released, this, &ACCB_ProvingGroundsCharacter::StopSprint);

	PlayerInputComponent->BindKey(EKeys::LeftControl, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::StartCrouch);
	PlayerInputComponent->BindKey(EKeys::LeftControl, IE_Released, this, &ACCB_ProvingGroundsCharacter::StopCrouch);
	PlayerInputComponent->BindKey(EKeys::C, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::StartCrouch);
	PlayerInputComponent->BindKey(EKeys::C, IE_Released, this, &ACCB_ProvingGroundsCharacter::StopCrouch);

	// 3. 战斗核心操作 (开火、瞄准、格挡、换弹)
	PlayerInputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::StartFire);
	PlayerInputComponent->BindKey(EKeys::LeftMouseButton, IE_Released, this, &ACCB_ProvingGroundsCharacter::StopFire);

	PlayerInputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::StartAim);
	PlayerInputComponent->BindKey(EKeys::RightMouseButton, IE_Released, this, &ACCB_ProvingGroundsCharacter::StopAim);

	PlayerInputComponent->BindKey(EKeys::Q, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::StartGuard);
	PlayerInputComponent->BindKey(EKeys::Q, IE_Released, this, &ACCB_ProvingGroundsCharacter::StopGuard);

	PlayerInputComponent->BindKey(EKeys::R, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::DoReload);
	// 屏息瞄准（狙击）：开镜状态按住 [左Alt] 稳定镜头
	PlayerInputComponent->BindKey(EKeys::LeftAlt, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::StartHoldBreath);
	PlayerInputComponent->BindKey(EKeys::LeftAlt, IE_Released, this, &ACCB_ProvingGroundsCharacter::StopHoldBreath);

	// 4. 特殊机制快捷键: [B] 开火模式切换, [G] 打绷带, [H] 插护甲板, [T] 架枪检测, [Z] 放置地雷
	PlayerInputComponent->BindKey(EKeys::B, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::CycleFireMode);
	PlayerInputComponent->BindKey(EKeys::G, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::UseBandage);
	PlayerInputComponent->BindKey(EKeys::H, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::UseArmorPlate);
	PlayerInputComponent->BindKey(EKeys::T, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::TestCheckDeploy);
	PlayerInputComponent->BindKey(EKeys::Z, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::DeployClaymore);

	// 5. 交互按键 (F / E)
	PlayerInputComponent->BindKey(EKeys::F, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::DoInteract);
	PlayerInputComponent->BindKey(EKeys::E, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::DoInteract);

	// 6. 快捷切枪 (1, 2, 3, 4)
	PlayerInputComponent->BindKey(EKeys::One, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::SelectSlot1);
	PlayerInputComponent->BindKey(EKeys::Two, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::SelectSlot2);
	PlayerInputComponent->BindKey(EKeys::Three, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::SelectSlot3);
	PlayerInputComponent->BindKey(EKeys::Four, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::SelectSlot4);

	// 7. 视角快捷键 (V 切换第一/第三人称, X 左右切肩；Tab 由 PlayerController 统一绑定避免重复触发)
	PlayerInputComponent->BindKey(EKeys::V, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::ToggleCameraView);
	PlayerInputComponent->BindKey(EKeys::X, IE_Pressed, this, &ACCB_ProvingGroundsCharacter::ToggleShoulderSide);
}

void ACCB_ProvingGroundsCharacter::MoveForward(float Value)
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (FMath::IsNearlyZero(Value)) return;
	const FRotator YawRot(0.0f, GetControlRotation().Yaw, 0.0f);
	AddMovementInput(FRotationMatrix(YawRot).GetUnitAxis(EAxis::X), Value);
}

void ACCB_ProvingGroundsCharacter::MoveBackward(float Value)
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (FMath::IsNearlyZero(Value)) return;
	const FRotator YawRot(0.0f, GetControlRotation().Yaw, 0.0f);
	AddMovementInput(FRotationMatrix(YawRot).GetUnitAxis(EAxis::X), -Value);
}

void ACCB_ProvingGroundsCharacter::MoveRight(float Value)
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (FMath::IsNearlyZero(Value)) return;
	const FRotator YawRot(0.0f, GetControlRotation().Yaw, 0.0f);
	AddMovementInput(FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y), Value);
}

void ACCB_ProvingGroundsCharacter::MoveLeft(float Value)
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (FMath::IsNearlyZero(Value)) return;
	const FRotator YawRot(0.0f, GetControlRotation().Yaw, 0.0f);
	AddMovementInput(FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y), -Value);
}

void ACCB_ProvingGroundsCharacter::LookUp(float Value)
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (FMath::IsNearlyZero(Value)) return;
	AddControllerPitchInput(Value);
	// Bug 5 修复: 移除冗余手动的 AccumulateUserCounterRecoil 调用
	// (UCCB_CombatComponent::TickComponent 已经按 ControlRotation 差值正确处理压枪补偿)
}

void ACCB_ProvingGroundsCharacter::Turn(float Value)
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (FMath::IsNearlyZero(Value)) return;
	AddControllerYawInput(Value);
	// Bug 5 修复: 移除冗余手动的 AccumulateUserCounterRecoil 调用
}

void ACCB_ProvingGroundsCharacter::StartJump()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (CurrentStamina < 15.0f) return;
	if (CanJump()) Jump();
}

void ACCB_ProvingGroundsCharacter::OnJumped_Implementation()
{
	Super::OnJumped_Implementation();
	if (HasAuthority()) CurrentStamina = FMath::Max(0.0f, CurrentStamina - 15.0f);
}

void ACCB_ProvingGroundsCharacter::StopJump()
{
	StopJumping();
}

void ACCB_ProvingGroundsCharacter::StartSprint()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (CurrentStamina <= 10.0f) return;
	GetCharacterMovement()->MaxWalkSpeed = 650.0f;
	if (CombatComponent) CombatComponent->SetOwnerSprinting(true);
	if (!HasAuthority()) ServerSetSprinting(true);
}

void ACCB_ProvingGroundsCharacter::StopSprint()
{
	GetCharacterMovement()->MaxWalkSpeed = 450.0f;
	if (CombatComponent) CombatComponent->SetOwnerSprinting(false);
	if (!HasAuthority()) ServerSetSprinting(false);
}

bool ACCB_ProvingGroundsCharacter::ServerSetSprinting_Validate(bool bNewSprinting)
{
	(void)bNewSprinting;
	return true;
}

void ACCB_ProvingGroundsCharacter::ServerSetSprinting_Implementation(bool bNewSprinting)
{
	if (bNewSprinting && CurrentStamina <= 5.0f) return;
	GetCharacterMovement()->MaxWalkSpeed = bNewSprinting ? 650.0f : 450.0f;
	if (CombatComponent) CombatComponent->SetOwnerSprinting(bNewSprinting);
}

void ACCB_ProvingGroundsCharacter::StartCrouch()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	Crouch();
}

void ACCB_ProvingGroundsCharacter::StopCrouch()
{
	UnCrouch();
}

bool ACCB_ProvingGroundsCharacter::IsHoldingHeatWeapon() const
{
	const UCCB_WeaponDefinition* Weapon = CombatComponent ? CombatComponent->GetWeaponDefinition() : nullptr;
	return Weapon && Weapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_HeavyMachineGun);
}

void ACCB_ProvingGroundsCharacter::HandleShotResolved(const FCCB_AttackResult& Result)
{
	if (!HasAuthority() || !Result.IsSuccess()) return;
	ApplyShotHeat();
	SyncAmmoSnapshotToClient();
}

void ACCB_ProvingGroundsCharacter::ApplyShotHeat()
{
	if (!HasAuthority() || HeatState.bIsOverheated) return;
	if (!IsHoldingHeatWeapon()) return;

	LastHeatShotServerTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	const float PerShot = HeatConfig.HeatPerShot > 0.01f ? HeatConfig.HeatPerShot : 0.06f;
	HeatState.CurrentHeat = FMath::Min(
		HeatState.CurrentHeat + PerShot,
		FMath::Max(HeatConfig.OverheatThreshold, 0.1f));

	if (HeatState.CurrentHeat >= HeatConfig.OverheatThreshold)
	{
		HeatState.bIsOverheated = true;
		HeatState.LockoutRemainingSeconds = FMath::Max(HeatConfig.OverheatLockoutDurationSeconds, 0.0f);
		if (IsLocallyControlled() && bIsFiringInputHeld) StopFire();
	}
	ForceNetUpdate();
}

void ACCB_ProvingGroundsCharacter::ResetHeatForWeaponSwitch()
{
	if (!HasAuthority()) return;
	HeatState = FCCB_WeaponHeatState();
	LastHeatShotServerTime = -10.0;
	ForceNetUpdate();
}

void ACCB_ProvingGroundsCharacter::HandleAttachmentsChanged(FGameplayTag SlotTag, FPrimaryAssetId AttachmentId)
{
	if (bRestoringWeaponAttachments) return;
	if (HasAuthority() && CombatComponent)
	{
		if (UCCB_WeaponDefinition* CurWeapon = CombatComponent->GetWeaponDefinition())
		{
			SavedWeaponAttachmentsMap.Add(CurWeapon->GetFName(), CombatComponent->GetWeaponPublicState().Attachments);
		}
	}
	ApplyAttachmentMagazineDelta();
}

void ACCB_ProvingGroundsCharacter::ApplyAttachmentMagazineDelta()
{
	if (!ResourceProvider || !CombatComponent) return;
	FCCB_WeaponResourceSnapshot& Snap = ResourceProvider->WeaponResourceSnapshot;
	if (!Snap.bHasMagazine) return;

	const int32 Delta = CombatComponent->GetAttachmentMagazineCapacityDelta();
	Snap.MagazineCapacity = FMath::Max(0, BaseMagazineCapacity + Delta);
	Snap.MagazineRounds = FMath::Min(Snap.MagazineRounds, Snap.MagazineCapacity);
	if (HasAuthority()) SyncAmmoSnapshotToClient();
}

void ACCB_ProvingGroundsCharacter::StartFire()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (!CombatComponent || CurrentHealth <= 0.0f) return;
	if (IsWeaponOverheatedLocked()) return;

	InterruptActiveUseActionIfNeeded(false, true);

	static const FGameplayTag PrimaryTag = CCB_Tags::Input_Primary.GetTag();
	if (!PrimaryTag.IsValid()) return;

	bIsFiringInputHeld = true;

	// Bug 1 修复: 通过 UCCB_SimulationLibrary::ResolveCharacterAimParameters 解析枪口起点与屏幕中心准星交点
	// 禁止直接传入第三人称摄像机世界坐标，彻底消除 256cm > 160cm 导致的 OriginError 拦截
	FVector AimOrigin = GetActorLocation();
	FVector AimDirection = GetActorForwardVector();
	UCCB_SimulationLibrary::ResolveCharacterAimParameters(this, FollowCamera, AimOrigin, AimDirection);

	CombatComponent->AttackInputPressed(PrimaryTag, AimOrigin, AimDirection);
}

void ACCB_ProvingGroundsCharacter::StopFire()
{
	bIsFiringInputHeld = false;
	if (!CombatComponent) return;
	static const FGameplayTag PrimaryTag = CCB_Tags::Input_Primary.GetTag();
	if (!PrimaryTag.IsValid()) return;

	CombatComponent->AttackInputReleased(PrimaryTag);
}

void ACCB_ProvingGroundsCharacter::StartAim()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (!CombatComponent) return;

	UCCB_WeaponDefinition* Weapon = CombatComponent->GetWeaponDefinition();
	if (Weapon && !Weapon->AimConfiguration.bCanAim)
	{
		FVector AimOrigin = GetActorLocation(), AimDirection = GetActorForwardVector();
		UCCB_SimulationLibrary::ResolveCharacterAimParameters(this, FollowCamera, AimOrigin, AimDirection);
		const FGameplayTag InputTag = Weapon->FindAttackForInputTag(CCB_Tags::Input_Heavy)
			? CCB_Tags::Input_Heavy.GetTag()
			: CCB_Tags::Input_Primary.GetTag();
		CombatComponent->AttackInputPressed(InputTag, AimOrigin, AimDirection);
		return;
	}

	CombatComponent->SetAiming(true);
	if (bIsFiringInputHeld)
	{
		StartFire();
	}
}

void ACCB_ProvingGroundsCharacter::StopAim()
{
	if (!CombatComponent) return;

	UCCB_WeaponDefinition* Weapon = CombatComponent->GetWeaponDefinition();
	if (Weapon && !Weapon->AimConfiguration.bCanAim)
	{
		const FGameplayTag HeldTag = CombatComponent->GetLocalHeldInputTag();
		CombatComponent->AttackInputReleased(HeldTag.IsValid() ? HeldTag : CCB_Tags::Input_Heavy.GetTag());
		if (bIsFiringInputHeld) StartFire();
		return;
	}

	CombatComponent->SetAiming(false);
	if (bIsFiringInputHeld)
	{
		StartFire();
	}
}

void ACCB_ProvingGroundsCharacter::StartGuard()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (!CombatComponent) return;
	CombatComponent->SetGuarding(true);
}

void ACCB_ProvingGroundsCharacter::StopGuard()
{
	if (!CombatComponent) return;
	CombatComponent->SetGuarding(false);
}

void ACCB_ProvingGroundsCharacter::DoReload()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (!CombatComponent) return;
	CombatComponent->RequestReload();
}

void ACCB_ProvingGroundsCharacter::CycleFireMode()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (!CombatComponent) return;
	const UCCB_WeaponDefinition* Def = CombatComponent->GetWeaponDefinition();
	if (!Def || !Def->Archetype) return;

	const TArray<FGameplayTag>& Modes = Def->Archetype->SupportedFireModes;
	if (Modes.Num() <= 1) return;

	const FGameplayTag CurrentMode = CombatComponent->GetCurrentFireModeTag();
	int32 Idx = Modes.IndexOfByKey(CurrentMode);
	int32 NextIdx = (Idx >= 0) ? ((Idx + 1) % Modes.Num()) : 0;
	CombatComponent->RequestSwitchFireMode(Modes[NextIdx]);
}

void ACCB_ProvingGroundsCharacter::InterruptActiveUseActionIfNeeded(bool bWantsSwitchWeapon, bool bWantsFire)
{
	if (!bIsPerformingUseAction) return;
	if (UCCB_UseActionSolver::CheckInterrupt(ActiveUseActionDef, GetVelocity().Size2D(), 0.0f, bWantsSwitchWeapon, bWantsFire))
	{
		ActiveUseActionState.bInterrupted = true;
		bIsPerformingUseAction = false;
		if (HasAuthority()) ClientInterruptUseAction();
	}
}

void ACCB_ProvingGroundsCharacter::UseBandage()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (CurrentHealth <= 0.0f || bIsPerformingUseAction) return;
	if (!HasAuthority()) ServerUseBandage();
	ActiveUseActionDef = UCCB_UseActionSolver::MakePresetDefinition(TEXT("Bandage"));
	ActiveUseActionState = FCCB_UseActionState();
	ActiveUseActionState.bIsActive = true;
	bIsPerformingUseAction = true;
}

bool ACCB_ProvingGroundsCharacter::ServerUseBandage_Validate()
{
	return true;
}

void ACCB_ProvingGroundsCharacter::ServerUseBandage_Implementation()
{
	if (CurrentHealth <= 0.0f || bIsPerformingUseAction) return;
	UseBandage();
}

void ACCB_ProvingGroundsCharacter::UseArmorPlate()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (CurrentHealth <= 0.0f || bIsPerformingUseAction) return;
	if (!HasAuthority()) ServerUseArmorPlate();
	ActiveUseActionDef = UCCB_UseActionSolver::MakePresetDefinition(TEXT("ArmorPlate"));
	ActiveUseActionState = FCCB_UseActionState();
	ActiveUseActionState.bIsActive = true;
	bIsPerformingUseAction = true;
}

bool ACCB_ProvingGroundsCharacter::ServerUseArmorPlate_Validate()
{
	return true;
}

void ACCB_ProvingGroundsCharacter::ServerUseArmorPlate_Implementation()
{
	if (CurrentHealth <= 0.0f || bIsPerformingUseAction) return;
	UseArmorPlate();
}

void ACCB_ProvingGroundsCharacter::ClientInterruptUseAction_Implementation()
{
	ActiveUseActionState.bInterrupted = true;
	bIsPerformingUseAction = false;
}

void ACCB_ProvingGroundsCharacter::StartHoldBreath()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (CurrentStamina <= 5.0f) return;
	bHoldingBreath = true;
	if (!HasAuthority()) ServerSetHoldingBreath(true);
}

void ACCB_ProvingGroundsCharacter::StopHoldBreath()
{
	bHoldingBreath = false;
	if (!HasAuthority()) ServerSetHoldingBreath(false);
}

bool ACCB_ProvingGroundsCharacter::ServerSetHoldingBreath_Validate(bool bNewHolding)
{
	(void)bNewHolding;
	return true;
}

void ACCB_ProvingGroundsCharacter::ServerSetHoldingBreath_Implementation(bool bNewHolding)
{
	if (bNewHolding && CurrentStamina <= 5.0f) return;
	bHoldingBreath = bNewHolding;
}

void ACCB_ProvingGroundsCharacter::TestCheckDeploy()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	UWorld* World = GetWorld();
	if (!World) return;

	if (bIsBipodDeployed)
	{
		bIsBipodDeployed = false;
		if (CombatComponent) CombatComponent->SetBipodDeployed(false);
		DeployFeedbackMessage = TEXT("【两脚架已手动收起】");
		DeployFeedbackExpireTime = World->GetTimeSeconds() + 2.0;
		return;
	}

	const float CapsuleHalfHeight = GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 96.0f;
	const FVector FeetLoc = GetActorLocation() - FVector(0.0f, 0.0f, CapsuleHalfHeight);

	// 优先沿摄像机水平视线方向探测前方掩体
	FVector Forward2D = FollowCamera ? FollowCamera->GetForwardVector().GetSafeNormal2D() : GetActorForwardVector().GetSafeNormal2D();
	if (Forward2D.IsNearlyZero()) Forward2D = GetActorForwardVector().GetSafeNormal2D();

	FCollisionQueryParams QueryParams(TEXT("DeployTopTrace"), false, this);
	bool bCanDeploy = false;
	float DetectedCoverHeight = 0.0f;
	FVector BestDeployLoc = FeetLoc + Forward2D * 75.0f + FVector(0.0f, 0.0f, 90.0f);

	// 在前方 40cm ~ 125cm 之间多点垂直向下探测掩体顶面，彻底解决 30cm 薄矮墙对齐问题
	const float TestDistances[] = { 45.0f, 60.0f, 75.0f, 95.0f, 115.0f };
	for (float Dist : TestDistances)
	{
		const FVector TraceStart = FeetLoc + Forward2D * Dist + FVector(0.0f, 0.0f, 180.0f);
		const FVector TraceEnd   = FeetLoc + Forward2D * Dist + FVector(0.0f, 0.0f, 20.0f);
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility, QueryParams))
		{
			const float SurfaceHeight = Hit.ImpactPoint.Z - FeetLoc.Z;
			if (SurfaceHeight > 30.0f) // 找到高于地面的掩体顶面
			{
				DetectedCoverHeight = SurfaceHeight;
				BestDeployLoc = Hit.ImpactPoint;
				if (UCCB_WeaponMechanicsSolvers::CheckDeployFeasibility(Hit.ImpactNormal, SurfaceHeight))
				{
					bCanDeploy = true;
					break;
				}
			}
		}
	}

	// 若处于蹲伏姿态且前方无矮墙，允许在地面架枪
	if (!bCanDeploy && bIsCrouched && DetectedCoverHeight <= 0.0f)
	{
		bCanDeploy = true;
		BestDeployLoc = FeetLoc + Forward2D * 60.0f;
	}

	bIsBipodDeployed = bCanDeploy;
	if (CombatComponent) CombatComponent->SetBipodDeployed(bCanDeploy);
	if (bCanDeploy)
	{
		DeployedPlayerLocation = GetActorLocation();
		DeployFeedbackMessage = FString::Printf(
			TEXT("【两脚架已架设 BIPOD DEPLOYED (掩体高度: %.0fcm)】\n» 后坐力大幅抑制 | 移动或再按 [T] 键收起两脚架"),
			DetectedCoverHeight);
		DeployFeedbackExpireTime = World->GetTimeSeconds() + 60.0;
	}
	else
	{
		DeployFeedbackMessage = DetectedCoverHeight > 0.0f
			? FString::Printf(TEXT("✖ 架枪被拒绝：掩体高度 %.0fcm 超出允许范围 (要求 70~125cm)"), DetectedCoverHeight)
			: TEXT("✖ 架枪被拒绝：正前方 1.2m 内未检测到 70~125cm 矮墙掩体");
		DeployFeedbackExpireTime = World->GetTimeSeconds() + 3.0;
	}

	if (!IsRunningDedicatedServer() && World->GetNetMode() != NM_DedicatedServer)
	{
		DrawDebugSphere(World, BestDeployLoc, 16.0f, 16, bCanDeploy ? FColor::Green : FColor::Red, false, 3.0f, 0, 2.5f);
	}
}

void ACCB_ProvingGroundsCharacter::DeployClaymore()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	UWorld* World = GetWorld();
	if (!World || CurrentHealth <= 0.0f) return;

	const FVector EyeLoc = FollowCamera ? FollowCamera->GetComponentLocation() : (GetActorLocation() + FVector(0.0f, 0.0f, 60.0f));
	const FVector EyeFwd = FollowCamera ? FollowCamera->GetForwardVector() : GetActorForwardVector();

	FHitResult Hit;
	FCollisionQueryParams QueryParams(TEXT("DeployClaymoreTrace"), false, this);
	if (World->LineTraceSingleByChannel(Hit, EyeLoc, EyeLoc + EyeFwd * 500.0f, ECC_Visibility, QueryParams))
	{
		const bool bValidSlope = UCCB_DeployableSolvers::CheckPlacementValidity(Hit.ImpactNormal, 45.0f);
		if (bValidSlope)
		{
			const FRotator SpawnRot = FRotationMatrix::MakeFromZX(Hit.ImpactNormal, GetActorForwardVector()).Rotator();
			if (!HasAuthority())
			{
				ServerDeployClaymore(Hit.ImpactPoint, SpawnRot);
			}
			else
			{
				ServerDeployClaymore_Implementation(Hit.ImpactPoint, SpawnRot);
			}
		}
		if (!IsRunningDedicatedServer() && World->GetNetMode() != NM_DedicatedServer)
		{
			DrawDebugSphere(World, Hit.ImpactPoint, 16.0f, 16, bValidSlope ? FColor::Green : FColor::Red, false, 2.0f, 0, 2.0f);
		}
	}
}

bool ACCB_ProvingGroundsCharacter::ServerDeployClaymore_Validate(FVector SpawnLoc, FRotator SpawnRot)
{
	return !SpawnLoc.ContainsNaN() && !SpawnRot.ContainsNaN();
}

void ACCB_ProvingGroundsCharacter::ServerDeployClaymore_Implementation(FVector SpawnLoc, FRotator SpawnRot)
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority() || CurrentHealth <= 0.0f) return;

	// 1. 距离反作弊校验（禁止远距刷雷）
	constexpr float MaxDeployDistanceCm = 550.0f;
	if (FVector::DistSquared(GetActorLocation(), SpawnLoc) > FMath::Square(MaxDeployDistanceCm)) return;

	// 2. 服务端射线与坡度复核（优先沿请求方向校验，辅助垂直落地复核）
	FCollisionQueryParams QueryParams(TEXT("ServerDeployClaymoreVerify"), false, this);
	FHitResult ServerHit;
	const FVector EyeLoc = GetActorLocation() + FVector(0.0f, 0.0f, 60.0f);
	const FVector DirToTarget = (SpawnLoc - EyeLoc).GetSafeNormal();
	bool bFoundSurface = World->LineTraceSingleByChannel(
		ServerHit, EyeLoc, SpawnLoc + DirToTarget * 50.0f, ECC_Visibility, QueryParams);
	if (!bFoundSurface || FVector::DistSquared(ServerHit.ImpactPoint, SpawnLoc) > FMath::Square(100.0f))
	{
		bFoundSurface = World->LineTraceSingleByChannel(
			ServerHit, SpawnLoc + FVector(0.0f, 0.0f, 50.0f), SpawnLoc - FVector(0.0f, 0.0f, 100.0f), ECC_Visibility, QueryParams);
	}
	if (!bFoundSurface) return;
	if (!UCCB_DeployableSolvers::CheckPlacementValidity(ServerHit.ImpactNormal, 45.0f)) return;

	// 3. 校验单人部署上限 (CanDeployMore)
	int32 ExistingOwnedCount = 0;
	for (TActorIterator<ACCB_DeployableTestActor> It(World); It; ++It)
	{
		const ACCB_DeployableTestActor* Existing = *It;
		if (!IsValid(Existing) || Existing->bIsDetonated) continue;
		if (Existing->OwnerActor.Get() == this || Existing->GetOwner() == this) ++ExistingOwnedCount;
	}
	if (!UCCB_DeployableSolvers::CanDeployMore(ExistingOwnedCount, MaxDeployedClaymores)) return;

	const FVector VerifiedLoc = ServerHit.ImpactPoint;
	const FRotator VerifiedRot = FRotationMatrix::MakeFromZX(ServerHit.ImpactNormal, GetActorForwardVector()).Rotator();

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	SpawnParams.Instigator = this;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (ACCB_DeployableTestActor* Mine = World->SpawnActor<ACCB_DeployableTestActor>(
		ACCB_DeployableTestActor::StaticClass(), VerifiedLoc, VerifiedRot, SpawnParams))
	{
		Mine->OwnerActor = this;
		Mine->SetGenericTeamId(GetGenericTeamId());
	}
}

void ACCB_ProvingGroundsCharacter::DoInteract()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	AActor* Target = FocusedInteractiveActor.Get();
	if (!Target) return;

	if (!HasAuthority())
	{
		ServerInteractWithActor(Target);
		return;
	}

	ServerInteractWithActor_Implementation(Target);
}

bool ACCB_ProvingGroundsCharacter::ServerInteractWithActor_Validate(AActor* TargetActor)
{
	(void)TargetActor;
	return true;
}

void ACCB_ProvingGroundsCharacter::ServerInteractWithActor_Implementation(AActor* TargetActor)
{
	if (!IsValid(TargetActor)) return;
	if (FVector::DistSquared(GetActorLocation(), TargetActor->GetActorLocation()) > FMath::Square(600.0f)) return;

	FocusedInteractiveActor = TargetActor;

	// 1. 若为跳弹测试仪：触发旋转
	if (ACCB_RicochetTestRig* Rig = Cast<ACCB_RicochetTestRig>(TargetActor))
	{
		Rig->CycleAngle();
		return;
	}

	// 2. 若为动作打断电击测试台：切换电击状态
	if (ACCB_ActionInterruptTester* Tester = Cast<ACCB_ActionInterruptTester>(TargetActor))
	{
		Tester->ToggleShock();
		return;
	}

	// 3. 若为枪匠配件改装台：循环切换预设配件
	if (ACCB_AttachmentModBench* Bench = Cast<ACCB_AttachmentModBench>(TargetActor))
	{
		Bench->CycleAttachmentPreset(this);
		return;
	}

	// 4. 若为战术部署物：执行拆除交互
	if (ACCB_DeployableTestActor* Deployable = Cast<ACCB_DeployableTestActor>(TargetActor))
	{
		Deployable->RequestDisarm(this);
		return;
	}
}

void ACCB_ProvingGroundsCharacter::ToggleCameraView()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	bFirstPersonView = !bFirstPersonView;
	if (CombatFeelComponent) CombatFeelComponent->SetFirstPersonViewMode(bFirstPersonView);
	if (bFirstPersonView)
	{
		CameraBoom->TargetArmLength = 0.0f;
		CameraBoom->SocketOffset = FVector(10.0f, 0.0f, 65.0f);
	}
	else
	{
		CameraBoom->TargetArmLength = 250.0f;
		CameraBoom->SocketOffset = FVector(0.0f, 45.0f * (CombatFeelComponent ? CombatFeelComponent->GetShoulderSideSign() : 1.0f), 25.0f);
	}
}

void ACCB_ProvingGroundsCharacter::ToggleShoulderSide()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (CombatFeelComponent) CombatFeelComponent->ToggleShoulderSide();
}

void ACCB_ProvingGroundsCharacter::ToggleDebugHUD()
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (!PC) return;
	ACCB_LevelDebugHUD* DebugHUD = Cast<ACCB_LevelDebugHUD>(PC->GetHUD());
	if (!DebugHUD) return;
	DebugHUD->ToggleDebugOverlay();
}

void ACCB_ProvingGroundsCharacter::SelectSlot1() { const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return; EquipWeaponSlot(0); }
void ACCB_ProvingGroundsCharacter::SelectSlot2() { const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return; EquipWeaponSlot(1); }
void ACCB_ProvingGroundsCharacter::SelectSlot3() { const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return; EquipWeaponSlot(2); }
void ACCB_ProvingGroundsCharacter::SelectSlot4() { const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return; EquipWeaponSlot(3); }

UCCB_WeaponDefinition* ACCB_ProvingGroundsCharacter::ResolveLoadoutWeapon(int32 SlotIndex) const
{
	if (!WeaponLoadout.IsValidIndex(SlotIndex)) return nullptr;
	FCCB_ProvingGroundsCatalog::EnsureInitialized();

	// 优先从 Catalog 查找同名的瞬态武器克隆，避免阻塞磁盘加载及脏写磁盘包
	const FString AssetName = WeaponLoadout[SlotIndex].GetAssetName();
	if (!AssetName.IsEmpty())
	{
		if (UCCB_WeaponDefinition* CatalogDef = FCCB_ProvingGroundsCatalog::FindWeaponByName(FName(*AssetName)))
		{
			return CatalogDef;
		}
	}
	if (UCCB_WeaponDefinition* LoadedDef = WeaponLoadout[SlotIndex].Get()) return LoadedDef;
	return WeaponLoadout[SlotIndex].LoadSynchronous();
}

void ACCB_ProvingGroundsCharacter::ApplyAuthoritativeWeaponEquip(UCCB_WeaponDefinition* WeaponDef)
{
	if (!HasAuthority() || !WeaponDef || !CombatComponent) return;

	if (bIsBipodDeployed)
	{
		bIsBipodDeployed = false;
		CombatComponent->SetBipodDeployed(false);
	}
	InterruptActiveUseActionIfNeeded(true, false);

	// 切换武器前保存旧武器的当前配件列表，切回时无损恢复
	if (UCCB_WeaponDefinition* PrevWeapon = CombatComponent->GetWeaponDefinition())
	{
		if (PrevWeapon != WeaponDef)
		{
			SavedWeaponAttachmentsMap.Add(PrevWeapon->GetFName(), CombatComponent->GetWeaponPublicState().Attachments);
		}
	}

	ReplicatedWeaponName = WeaponDef->GetFName();
	bHandleWeaponChangedRan = false;
	CombatComponent->SetWeaponDefinition(WeaponDef);
	if (!bHandleWeaponChangedRan)
	{
		HandleWeaponChanged(WeaponDef);
	}
	ForceNetUpdate();
}

void ACCB_ProvingGroundsCharacter::EquipWeaponSlot(int32 SlotIndex)
{
	const APlayerController* PC = Cast<APlayerController>(GetController()); if (PC && PC->bShowMouseCursor) return;
	if (!WeaponLoadout.IsValidIndex(SlotIndex)) return;
	if (SlotIndex == CurrentWeaponIndex && CombatComponent && CombatComponent->GetWeaponDefinition()) return;

	if (!HasAuthority())
	{
		// 单一权威切枪 RPC：客户端严禁提前修改复制属性或调用 CombatComponent->SetWeaponDefinition 触发二次竞争 RPC
		ServerEquipWeaponSlot(SlotIndex);
		return;
	}

	UCCB_WeaponDefinition* WeaponDef = ResolveLoadoutWeapon(SlotIndex);
	if (!WeaponDef) return;
	CurrentWeaponIndex = SlotIndex;
	ApplyAuthoritativeWeaponEquip(WeaponDef);
}

bool ACCB_ProvingGroundsCharacter::ServerEquipWeaponSlot_Validate(int32 SlotIndex)
{
	return SlotIndex >= 0 && SlotIndex < 16;
}

void ACCB_ProvingGroundsCharacter::ServerEquipWeaponSlot_Implementation(int32 SlotIndex)
{
	EquipWeaponSlot(SlotIndex);
}

void ACCB_ProvingGroundsCharacter::EquipWeaponFromArmory(UCCB_WeaponDefinition* WeaponDef, int32 AssignToQuickSlot)
{
	if (!WeaponDef || !CombatComponent) return;

	if (!HasAuthority())
	{
		ServerEquipWeaponByName(WeaponDef->GetFName(), AssignToQuickSlot);
		return;
	}

	if (WeaponLoadout.IsValidIndex(AssignToQuickSlot))
	{
		WeaponLoadout[AssignToQuickSlot] = WeaponDef;
		CurrentWeaponIndex = AssignToQuickSlot;
	}
	else if (AssignToQuickSlot == -1)
	{
		CurrentWeaponIndex = -1;
	}

	ApplyAuthoritativeWeaponEquip(WeaponDef);
}

bool ACCB_ProvingGroundsCharacter::ServerEquipWeaponByName_Validate(FName WeaponName, int32 TargetSlot)
{
	return !WeaponName.IsNone() && TargetSlot >= -1 && TargetSlot < 16;
}

void ACCB_ProvingGroundsCharacter::ServerEquipWeaponByName_Implementation(FName WeaponName, int32 TargetSlot)
{
	FCCB_ProvingGroundsCatalog::EnsureInitialized();
	UCCB_WeaponDefinition* FoundWeapon = FCCB_ProvingGroundsCatalog::FindWeaponByName(WeaponName);
	if (FoundWeapon) EquipWeaponFromArmory(FoundWeapon, TargetSlot);
}

void ACCB_ProvingGroundsCharacter::OnRep_WeaponLoadout()
{
	if (!HasAuthority()) OnRep_ReplicatedWeaponName();
}

void ACCB_ProvingGroundsCharacter::OnRep_CurrentWeaponIndex()
{
	if (!HasAuthority()) OnRep_ReplicatedWeaponName();
}

void ACCB_ProvingGroundsCharacter::OnRep_ReplicatedWeaponName()
{
	if (HasAuthority() || !CombatComponent) return;

	if (bIsBipodDeployed)
	{
		bIsBipodDeployed = false;
		CombatComponent->SetBipodDeployed(false);
	}

	FCCB_ProvingGroundsCatalog::EnsureInitialized();
	UCCB_WeaponDefinition* WeaponDef = !ReplicatedWeaponName.IsNone()
		? FCCB_ProvingGroundsCatalog::FindWeaponByName(ReplicatedWeaponName)
		: nullptr;
	if (!WeaponDef && WeaponLoadout.IsValidIndex(CurrentWeaponIndex))
	{
		WeaponDef = ResolveLoadoutWeapon(CurrentWeaponIndex);
	}
	if (!WeaponDef) return;

	// bAllowClientAuthoritativeWeaponSwitch 为 false，此处仅更新客户端本地表现不发竞争 RPC
	if (CombatComponent->GetWeaponDefinition() != WeaponDef)
	{
		CombatComponent->SetWeaponDefinition(WeaponDef);
	}
	RefreshWeaponVisuals(WeaponDef);
}

void ACCB_ProvingGroundsCharacter::HandleWeaponChanged(UCCB_WeaponDefinition* NewWeapon)
{
	if (!NewWeapon) return;
	bHandleWeaponChangedRan = true;
	if (bIsBipodDeployed)
	{
		bIsBipodDeployed = false;
		if (CombatComponent) CombatComponent->SetBipodDeployed(false);
	}
	if (HasAuthority())
	{
		InitAmmoForWeapon(NewWeapon);
		ResetHeatForWeaponSwitch();
	}
	RefreshWeaponVisuals(NewWeapon);
}

void ACCB_ProvingGroundsCharacter::EnsureResourceProvider()
{
	if (!ResourceProvider)
	{
		ResourceProvider = NewObject<UCCB_ProvingGroundsResourceProvider>(this, TEXT("CCB_ProvingGroundsResourceProvider"));
		ResourceProvider->OwningCharacter = this;
	}
	if (CombatComponent && ResourceProvider)
	{
		CombatComponent->SetResourceProviderObject(ResourceProvider);
	}
}

UCCB_ProvingGroundsResourceProvider* ACCB_ProvingGroundsCharacter::GetResourceProvider() const
{
	if (!ResourceProvider) const_cast<ACCB_ProvingGroundsCharacter*>(this)->EnsureResourceProvider();
	return ResourceProvider;
}

int32 ACCB_ProvingGroundsCharacter::ResolveDefaultBaseMagazineCapacity(
	const UCCB_WeaponDefinition* Weapon, int32& OutDefaultReserve, bool& OutHasMagazine) const
{
	OutHasMagazine = true;
	OutDefaultReserve = 90;
	if (!Weapon) return 30;

	if (Weapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_Melee))
	{
		OutHasMagazine = false;
		OutDefaultReserve = 0;
		return 0;
	}
	if (Weapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_AssaultRifle))
	{
		OutDefaultReserve = 120;
		return 30;
	}
	if (Weapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_SubmachineGun))
	{
		OutDefaultReserve = 120;
		return 30;
	}
	if (Weapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_HeavyMachineGun))
	{
		OutDefaultReserve = 200;
		return 100;
	}
	if (Weapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_LightPistol))
	{
		OutDefaultReserve = 60;
		return 15;
	}
	if (Weapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_Pistol))
	{
		OutDefaultReserve = 60;
		return 15;
	}
	if (Weapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_Shotgun))
	{
		OutDefaultReserve = 32;
		return 8;
	}
	if (Weapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_SniperRifle))
	{
		OutDefaultReserve = 25;
		return 5;
	}
	if (Weapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_RocketLauncher))
	{
		OutDefaultReserve = 4;
		return 1;
	}
	if (Weapon->WeaponTag.MatchesTag(CCB_Tags::Weapon_Thrown))
	{
		OutDefaultReserve = 6;
		return 1;
	}
	return 30;
}

void ACCB_ProvingGroundsCharacter::RestoreSavedAttachmentsForWeapon(FName WeaponName)
{
	if (!HasAuthority() || !CombatComponent || WeaponName.IsNone()) return;
	const TArray<FCCB_WeaponAttachmentState>* SavedAttachments = SavedWeaponAttachmentsMap.Find(WeaponName);
	if (!SavedAttachments || SavedAttachments->IsEmpty()) return;

	bRestoringWeaponAttachments = true;
	for (const FCCB_WeaponAttachmentState& Attach : *SavedAttachments)
	{
		if (Attach.SlotTag.IsValid() && Attach.AttachmentId.IsValid())
		{
			CombatComponent->RequestSetAttachment(Attach.SlotTag, Attach.AttachmentId);
		}
	}
	bRestoringWeaponAttachments = false;
}

void ACCB_ProvingGroundsCharacter::InitAmmoForWeapon(UCCB_WeaponDefinition* Weapon)
{
	EnsureResourceProvider();
	if (!ResourceProvider || !Weapon) return;

	const FName NewWeaponName = Weapon->GetFName();

	// 1. 先保存切换前武器的当前弹药余量（切向不同武器时才回写旧快照）
	if (!CurrentTrackedWeaponName.IsNone() && CurrentTrackedWeaponName != NewWeaponName)
	{
		SavedWeaponAmmoMap.Add(CurrentTrackedWeaponName, ResourceProvider->WeaponResourceSnapshot);
	}
	CurrentTrackedWeaponName = NewWeaponName;

	// 2. 若目标武器已有缓存弹药记录，恢复纯净基础容量与保存的配件（严禁从含配件容量反推导致扩容弹匣雪球膨胀）
	if (const FCCB_WeaponResourceSnapshot* SavedSnap = SavedWeaponAmmoMap.Find(NewWeaponName))
	{
		ResourceProvider->WeaponResourceSnapshot = *SavedSnap;
		if (const int32* SavedBase = SavedBaseMagazineCapacityMap.Find(NewWeaponName))
		{
			BaseMagazineCapacity = *SavedBase;
		}
		else
		{
			int32 DummyReserve = 0;
			bool bDummyHasMag = true;
			BaseMagazineCapacity = ResolveDefaultBaseMagazineCapacity(Weapon, DummyReserve, bDummyHasMag);
			SavedBaseMagazineCapacityMap.Add(NewWeaponName, BaseMagazineCapacity);
		}
		RestoreSavedAttachmentsForWeapon(NewWeaponName);
		ApplyAttachmentMagazineDelta();
		if (HasAuthority()) SyncAmmoSnapshotToClient();
		return;
	}

	// 3. 首次装备该武器时按原生 WeaponTag 初始化默认满弹药
	int32 DefaultReserve = 90;
	bool bHasMag = true;
	const int32 DefaultBaseCap = ResolveDefaultBaseMagazineCapacity(Weapon, DefaultReserve, bHasMag);

	FCCB_WeaponResourceSnapshot& Snap = ResourceProvider->WeaponResourceSnapshot;
	Snap.RoundsPerUse = 1;
	Snap.bHasMagazine = bHasMag;
	Snap.MagazineCapacity = DefaultBaseCap;
	Snap.MagazineRounds = DefaultBaseCap;
	Snap.ReserveRounds = DefaultReserve;

	BaseMagazineCapacity = DefaultBaseCap;
	SavedBaseMagazineCapacityMap.Add(NewWeaponName, DefaultBaseCap);

	if (bHasMag)
	{
		ApplyAttachmentMagazineDelta();
	}
	SavedWeaponAmmoMap.Add(NewWeaponName, Snap);
	if (HasAuthority()) SyncAmmoSnapshotToClient();
}

void ACCB_ProvingGroundsCharacter::HandleWeaponActionStateChanged(ECCB_WeaponActionState NewState)
{
	if (HasAuthority() && NewState == ECCB_WeaponActionState::Ready)
	{
		SyncAmmoSnapshotToClient();
	}
}

void ACCB_ProvingGroundsCharacter::SyncAmmoSnapshotToClient()
{
	if (!HasAuthority() || !ResourceProvider) return;
	ReplicatedAmmoSnapshot = ResourceProvider->WeaponResourceSnapshot;
	if (!CurrentTrackedWeaponName.IsNone())
	{
		SavedWeaponAmmoMap.Add(CurrentTrackedWeaponName, ReplicatedAmmoSnapshot);
	}
}

void ACCB_ProvingGroundsCharacter::OnRep_ReplicatedAmmoSnapshot()
{
	EnsureResourceProvider();
	if (!ResourceProvider) return;

	if (IsLocallyControlled() && !HasAuthority() && CombatComponent)
	{
		CombatComponent->UpdateAuthoritativeAmmo(
			ReplicatedAmmoSnapshot.MagazineRounds, ReplicatedAmmoSnapshot.ReserveRounds);
		const FCCB_PredictionLedger& Ledger = CombatComponent->GetPredictionLedgerSubmodule();
		const int32 UnackedAmmo = Ledger.GetTotalUnackedAmmoCost();
		ResourceProvider->WeaponResourceSnapshot = ReplicatedAmmoSnapshot;
		ResourceProvider->WeaponResourceSnapshot.MagazineRounds =
			FMath::Max(0, ReplicatedAmmoSnapshot.MagazineRounds - UnackedAmmo);
	}
	else
	{
		ResourceProvider->WeaponResourceSnapshot = ReplicatedAmmoSnapshot;
	}

	if (!CurrentTrackedWeaponName.IsNone())
	{
		SavedWeaponAmmoMap.Add(CurrentTrackedWeaponName, ResourceProvider->WeaponResourceSnapshot);
	}
}

void ACCB_ProvingGroundsCharacter::ApplyResolvedWeaponMeshes(
	UCCB_WeaponDefinition* Weapon, USkeletalMesh* SkMesh, UStaticMesh* StMesh)
{
	if (!Weapon) return;

	const bool bHasValidSocket = GetMesh()
		&& GetMesh()->GetSkeletalMeshAsset()
		&& !Weapon->AttachSocket.IsNone()
		&& GetMesh()->DoesSocketExist(Weapon->AttachSocket);
	const FName SafeAttachSocket = bHasValidSocket ? Weapon->AttachSocket : NAME_None;

	if (SkMesh && WeaponMeshComp)
	{
		WeaponMeshComp->SetSkeletalMeshAsset(SkMesh);
		WeaponMeshComp->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetIncludingScale, SafeAttachSocket);
		if (!bHasValidSocket) WeaponMeshComp->SetRelativeLocation(FVector(25.0f, 35.0f, 135.0f));
		WeaponMeshComp->SetVisibility(true);
		if (StaticWeaponMeshComp) StaticWeaponMeshComp->SetVisibility(false);
		return;
	}

	if (StMesh && StaticWeaponMeshComp)
	{
		StaticWeaponMeshComp->SetStaticMesh(StMesh);
		StaticWeaponMeshComp->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetIncludingScale, SafeAttachSocket);
		if (!bHasValidSocket) StaticWeaponMeshComp->SetRelativeLocation(FVector(25.0f, 35.0f, 135.0f));
		StaticWeaponMeshComp->SetVisibility(true);
		if (WeaponMeshComp) WeaponMeshComp->SetVisibility(false);
		return;
	}

	if (WeaponMeshComp) WeaponMeshComp->SetVisibility(false);
	if (StaticWeaponMeshComp) StaticWeaponMeshComp->SetVisibility(false);
}

void ACCB_ProvingGroundsCharacter::RefreshWeaponVisuals(UCCB_WeaponDefinition* Weapon)
{
	if (WeaponMeshLoadHandle.IsValid()) { WeaponMeshLoadHandle->CancelHandle(); WeaponMeshLoadHandle.Reset(); }

	if (!Weapon || IsRunningDedicatedServer())
	{
		if (WeaponMeshComp) WeaponMeshComp->SetVisibility(false);
		if (StaticWeaponMeshComp) StaticWeaponMeshComp->SetVisibility(false);
		return;
	}

	// 1. 优先使用已驻留内存的骨骼/静态网格体，绝不在切枪热路径同步阻塞磁盘
	if (!Weapon->WorldSkeletalMesh.IsNull())
	{
		if (USkeletalMesh* SkMesh = Weapon->WorldSkeletalMesh.Get())
		{
			ApplyResolvedWeaponMeshes(Weapon, SkMesh, nullptr);
			return;
		}
		const FSoftObjectPath Path = Weapon->WorldSkeletalMesh.ToSoftObjectPath();
		if (FPackageName::DoesPackageExist(Path.GetLongPackageName()))
		{
			TWeakObjectPtr<ACCB_ProvingGroundsCharacter> WeakSelf(this);
			TWeakObjectPtr<UCCB_WeaponDefinition> WeakWeapon(Weapon);
			WeaponMeshLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
				Path,
				FStreamableDelegate::CreateLambda([WeakSelf, WeakWeapon]()
				{
					ACCB_ProvingGroundsCharacter* Self = WeakSelf.Get();
					UCCB_WeaponDefinition* LoadedWep = WeakWeapon.Get();
					if (!IsValid(Self) || !IsValid(LoadedWep)) return;
					if (Self->CombatComponent && Self->CombatComponent->GetWeaponDefinition() != LoadedWep) return;
					Self->ApplyResolvedWeaponMeshes(LoadedWep, LoadedWep->WorldSkeletalMesh.Get(), nullptr);
				}));
			return;
		}
	}

	if (!Weapon->WorldStaticMesh.IsNull())
	{
		if (UStaticMesh* StMesh = Weapon->WorldStaticMesh.Get())
		{
			ApplyResolvedWeaponMeshes(Weapon, nullptr, StMesh);
			return;
		}
		const FSoftObjectPath Path = Weapon->WorldStaticMesh.ToSoftObjectPath();
		if (FPackageName::DoesPackageExist(Path.GetLongPackageName()))
		{
			TWeakObjectPtr<ACCB_ProvingGroundsCharacter> WeakSelf(this);
			TWeakObjectPtr<UCCB_WeaponDefinition> WeakWeapon(Weapon);
			WeaponMeshLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
				Path,
				FStreamableDelegate::CreateLambda([WeakSelf, WeakWeapon]()
				{
					ACCB_ProvingGroundsCharacter* Self = WeakSelf.Get();
					UCCB_WeaponDefinition* LoadedWep = WeakWeapon.Get();
					if (!IsValid(Self) || !IsValid(LoadedWep)) return;
					if (Self->CombatComponent && Self->CombatComponent->GetWeaponDefinition() != LoadedWep) return;
					Self->ApplyResolvedWeaponMeshes(LoadedWep, nullptr, LoadedWep->WorldStaticMesh.Get());
				}));
			return;
		}
	}

	if (WeaponMeshComp) WeaponMeshComp->SetVisibility(false);
	if (StaticWeaponMeshComp) StaticWeaponMeshComp->SetVisibility(false);
}

FText ACCB_ProvingGroundsCharacter::GetInteractionPromptText() const
{
	if (bIsPerformingUseAction)
	{
		const float Pct = FMath::Clamp(ActiveUseActionState.ElapsedTime / FMath::Max(0.01f, ActiveUseActionDef.DurationSeconds), 0.0f, 1.0f);
		const FString ActionName = ActiveUseActionDef.ActionTag.MatchesTag(CCB_Tags::Action_Use_Bandage)
			? TEXT("包扎 (+35 HP)") : TEXT("插护甲板 (+25 护盾)");
		return FText::FromString(FString::Printf(TEXT("%s 中… %.0f%%"), *ActionName, Pct * 100.0f));
	}

	if (bIsBipodDeployed || (GetWorld() && GetWorld()->GetTimeSeconds() < DeployFeedbackExpireTime))
	{
		return FText::FromString(DeployFeedbackMessage);
	}

	if (HeatState.bIsOverheated)
	{
		return FText::FromString(FString::Printf(
			TEXT("⚠ 武器过热锁定：剩余 %.1f 秒，连发已强制停止"),
			static_cast<double>(FMath::Max(0.0f, HeatState.LockoutRemainingSeconds))));
	}

	AActor* Target = FocusedInteractiveActor.Get();
	if (!Target) return FText::GetEmpty();

	// 友好交互提示：名称 + 作用 + 操作（替代旧版裸类名）
	if (Cast<ACCB_AttachmentModBench>(Target))
	{
		return FText::FromString(TEXT("【枪匠改装台】\n» [F] 循环配件预设：裸枪→扩容弹匣→ACOG→消音→握把"));
	}
	if (Cast<ACCB_RicochetTestRig>(Target))
	{
		return FText::FromString(TEXT("【跳弹实验仪】\n» [F] 旋转钢板至下一个角度（≤25° 应跳弹）"));
	}
	if (Cast<ACCB_ActionInterruptTester>(Target))
	{
		return FText::FromString(TEXT("【动作打断测试台】\n» [F] 开/关 电击地板（打断绷带、不打断插板）"));
	}
	if (const ACCB_DeployableTestActor* Deployable = Cast<ACCB_DeployableTestActor>(Target))
	{
		if (Deployable->bIsDetonated)
		{
			return FText::FromString(TEXT("【阔剑地雷 (已引爆)】\n» [F] 重置复位并重新布防"));
		}
		return FText::FromString(Deployable->bIsArmed
			? TEXT("【阔剑地雷 (已布防)】\n» [F] 安全拆除")
			: TEXT("【阔剑地雷 (已拆除)】\n» [F] 重新布防"));
	}

	return FText::GetEmpty();
}
