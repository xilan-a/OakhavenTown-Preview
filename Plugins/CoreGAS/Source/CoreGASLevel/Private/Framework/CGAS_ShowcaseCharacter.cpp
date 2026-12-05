// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#include "Framework/CGAS_ShowcaseCharacter.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "DrawDebugHelpers.h"
#include "UObject/ConstructorHelpers.h"
#include "Materials/MaterialInstanceDynamic.h"

#include "AbilitySystemComponent.h"
#include "Actors/CGAS_PlayerState.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Modules/CGAS_GameplayEffect_Damage.h"
#include "Modules/CGAS_GameplayEffect_Healing.h"
#include "Types/CGAS_GameplayEffectContext.h"
#include "Types/CGAS_Tags.h"
#include "Actors/CGAS_ShowcaseDummy.h"
#include "Actors/CGAS_ShowcaseConsole.h"

ACGAS_ShowcaseCharacter::ACGAS_ShowcaseCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = true;
	bUseControllerRotationRoll = false;

	// 1. 标准人体胶囊体碰撞
	GetCapsuleComponent()->InitCapsuleSize(35.f, 90.f);
	GetCapsuleComponent()->SetCollisionProfileName(UCollisionProfile::Pawn_ProfileName);

	// 2. 运动组件参数：流畅走跑、跳跃、空中控制与阻尼
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = false;
		MoveComp->MaxWalkSpeed = 600.f;
		MoveComp->JumpZVelocity = 550.f;
		MoveComp->AirControl = 0.35f;
		MoveComp->GravityScale = 1.4f;
		MoveComp->MaxAcceleration = 2048.f;
		MoveComp->BrakingDecelerationWalking = 1500.f;
	}

	// 3. 越肩第三人称弹簧臂与相机
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 320.0f;
	CameraBoom->SocketOffset = FVector(0.f, 50.f, 65.f);
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bDoCollisionTest = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	// 4. 网格体与动画资产装配
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MannequinMeshObj(TEXT("/CoreGAS/Mannequin/Character/Mesh/SK_Mannequin.SK_Mannequin"));
	if (MannequinMeshObj.Succeeded() && GetMesh())
	{
		GetMesh()->SetSkeletalMesh(MannequinMeshObj.Object);
		GetMesh()->SetRelativeLocation(FVector(0.f, 0.f, -90.f));
		GetMesh()->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
	}

	static ConstructorHelpers::FClassFinder<UAnimInstance> AnimBPObj(TEXT("/CoreGAS/Mannequin/Animations/ThirdPerson_AnimBP.ThirdPerson_AnimBP_C"));
	if (AnimBPObj.Succeeded() && GetMesh())
	{
		GetMesh()->SetAnimInstanceClass(AnimBPObj.Class);
	}

	// 5. 实体外观托底网格（防止无骨骼动画环境出现隐形 Pawn）
	FallbackVisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FallbackVisualMesh"));
	FallbackVisualMesh->SetupAttachment(RootComponent);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMeshObj(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderMeshObj.Succeeded()) FallbackVisualMesh->SetStaticMesh(CylinderMeshObj.Object);
	FallbackVisualMesh->SetRelativeLocation(FVector(0.f, 0.f, 0.f));
	FallbackVisualMesh->SetRelativeScale3D(FVector(0.5f, 0.5f, 1.3f));
	FallbackVisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FallbackVisualMesh->SetVisibility(GetMesh() && GetMesh()->GetSkeletalMeshAsset() ? false : true);
}

void ACGAS_ShowcaseCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (FallbackVisualMesh && GetMesh())
	{
		FallbackVisualMesh->SetVisibility(GetMesh()->GetSkeletalMeshAsset() == nullptr);
	}

	GrantShowcaseDefaultAbilities();
}

void ACGAS_ShowcaseCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	GrantShowcaseDefaultAbilities();
}

void ACGAS_ShowcaseCharacter::StartJumping()
{
	Jump();
}

void ACGAS_ShowcaseCharacter::StopJumping()
{
	ACharacter::StopJumping();
}

void ACGAS_ShowcaseCharacter::GrantShowcaseDefaultAbilities()
{
	if (!HasAuthority()) return;
	if (bDefaultAbilitiesGranted) return;

	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!ASC) return;

	AActor* OwnerActor = ASC->GetOwnerActor() ? ASC->GetOwnerActor() : (GetPlayerState() ? static_cast<AActor*>(GetPlayerState()) : static_cast<AActor*>(this));
	ASC->InitAbilityActorInfo(OwnerActor, this);

	AActor* AttributeOuter = ASC->GetOwner() ? ASC->GetOwner() : static_cast<AActor*>(this);

	if (!ASC->GetSet<UCGAS_VitalSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_VitalSet>(AttributeOuter));
	if (!ASC->GetSet<UCGAS_MetaSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_MetaSet>(AttributeOuter));
	if (!ASC->GetSet<UCGAS_ResourceSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_ResourceSet>(AttributeOuter));
	if (!ASC->GetSet<UCGAS_CombatSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_CombatSet>(AttributeOuter));
	if (!ASC->GetSet<UCGAS_MovementSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_MovementSet>(AttributeOuter));

	ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxShieldAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetShieldAttribute(), 50.0f);
	ASC->SetNumericAttributeBase(UCGAS_ResourceSet::GetMaxStaminaAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(UCGAS_ResourceSet::GetStaminaAttribute(), 100.0f);
	// 攻击力与随机暴击设为 0，保证左键固定 25 伤害、右键固定 40 伤害，方便直观验证护甲减伤/破甲倍率！
	ASC->SetNumericAttributeBase(UCGAS_CombatSet::GetAttackPowerAttribute(), 0.0f);
	ASC->SetNumericAttributeBase(UCGAS_CombatSet::GetCriticalRateAttribute(), 0.0f);
	ASC->SetNumericAttributeBase(UCGAS_CombatSet::GetCriticalDamageMultiplierAttribute(), 2.0f);
	ASC->SetNumericAttributeBase(UCGAS_MovementSet::GetMoveSpeedAttribute(), 600.0f);

	bDefaultAbilitiesGranted = true;
}

void ACGAS_ShowcaseCharacter::PerformLaserInteraction()
{
	if (!HasAuthority()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	const FVector TraceStart = FollowCamera ? FollowCamera->GetComponentLocation() : (GetActorLocation() + FVector(0.f, 0.f, 65.f));
	const FVector TraceDir = FollowCamera ? FollowCamera->GetForwardVector() : GetActorForwardVector();
	const FVector TraceEnd = TraceStart + TraceDir * 3000.0f;

	FCollisionQueryParams QueryParams;
	QueryParams.AddIgnoredActor(this);

	FHitResult HitResult;
	const bool bHit = World->LineTraceSingleByChannel(HitResult, TraceStart, TraceEnd, ECC_Visibility, QueryParams);

	if (bHit)
	{
		DrawDebugLine(World, TraceStart + FVector(0.f, 0.f, -15.f), HitResult.ImpactPoint, FColor::Cyan, false, 0.35f, 0, 2.5f);
		DrawDebugPoint(World, HitResult.ImpactPoint, 12.f, FColor::Orange, false, 0.6f);


		if (AActor* HitActor = HitResult.GetActor())
		{
			if (ACGAS_ShowcaseConsole* Console = Cast<ACGAS_ShowcaseConsole>(HitActor))
			{
				FText TriggeredLabel;
				Console->TriggerButtonByHit(HitResult, TriggeredLabel);
				return;
			}

			UAbilitySystemComponent* SourceASC = GetAbilitySystemComponent();
			UAbilitySystemComponent* TargetASC = HitActor->FindComponentByClass<UAbilitySystemComponent>();

			if (SourceASC && TargetASC)
			{
				FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
				Context.AddHitResult(HitResult);
				Context.AddSourceObject(this);

				FGameplayEffectSpec Spec(UCGAS_GameplayEffect_Damage::StaticClass()->GetDefaultObject<UGameplayEffect>(), Context, 1.f);
				Spec.SetSetByCallerMagnitude(CGAS_Tags::SetByCaller::Damage, 25.0f);
				SourceASC->ApplyGameplayEffectSpecToTarget(Spec, TargetASC);
			}
		}
	}
	else
	{
		DrawDebugLine(World, TraceStart + FVector(0.f, 0.f, -15.f), TraceEnd, FColor(0, 120, 255), false, 0.2f, 0, 1.5f);
	}
}

void ACGAS_ShowcaseCharacter::PerformSecondarySkill()
{
	if (!HasAuthority()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	const FVector Center = GetActorLocation() + GetActorForwardVector() * 150.f;
	const float Radius = 600.f;

	DrawDebugSphere(World, Center, Radius, 24, FColor(255, 100, 20), false, 0.6f, 0, 2.5f);

	TArray<FOverlapResult> Overlaps;
	FCollisionShape SphereShape = FCollisionShape::MakeSphere(Radius);
	FCollisionQueryParams Params;
	Params.AddIgnoredActor(this);

	World->OverlapMultiByChannel(Overlaps, Center, FQuat::Identity, ECC_Pawn, SphereShape, Params);

	UAbilitySystemComponent* SourceASC = GetAbilitySystemComponent();
	// 关键修复：按 Actor 去重，防止同一个假人的 4 个网格组件被重复结算 4 次伤害！
	TSet<AActor*> HitActors;

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* OverlapActor = Overlap.GetActor();
		if (!OverlapActor || OverlapActor == this || HitActors.Contains(OverlapActor)) continue;
		HitActors.Add(OverlapActor);

		if (UAbilitySystemComponent* TargetASC = OverlapActor->FindComponentByClass<UAbilitySystemComponent>())
		{
			if (SourceASC)
			{
				FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
				Context.AddSourceObject(this);

				FGameplayEffectSpec Spec(UCGAS_GameplayEffect_Damage::StaticClass()->GetDefaultObject<UGameplayEffect>(), Context, 1.f);
				Spec.SetSetByCallerMagnitude(CGAS_Tags::SetByCaller::Damage, 40.0f);
				SourceASC->ApplyGameplayEffectSpecToTarget(Spec, TargetASC);
			}
		}
	}
}

void ACGAS_ShowcaseCharacter::PerformSelfHeal()
{
	if (!HasAuthority()) return;
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!ASC) return;

	// 演示关卡中自动回满耐力，避免 Q 键只能按 3 次就卡死
	ASC->SetNumericAttributeBase(UCGAS_ResourceSet::GetStaminaAttribute(), 100.0f);

	FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
	Context.AddSourceObject(this);
	FGameplayEffectSpec Spec(UCGAS_GameplayEffect_Healing::StaticClass()->GetDefaultObject<UGameplayEffect>(), Context, 1.f);
	Spec.SetSetByCallerMagnitude(CGAS_Tags::SetByCaller::Healing, 40.0f);
	ASC->ApplyGameplayEffectSpecToSelf(Spec);

	// 同时治疗玩家正前方 15 米内的受试假人（方便在 Zone 2 / Zone 3 直观看到治疗效果！）
	if (UWorld* World = GetWorld())
	{
		DrawDebugSphere(World, GetActorLocation(), 120.f, 16, FColor::Green, false, 0.5f, 0, 2.0f);

		const FVector TraceStart = FollowCamera ? FollowCamera->GetComponentLocation() : (GetActorLocation() + FVector(0.f, 0.f, 65.f));
		const FVector TraceDir = FollowCamera ? FollowCamera->GetForwardVector() : GetActorForwardVector();
		const FVector TraceEnd = TraceStart + TraceDir * 2000.0f;
		FCollisionQueryParams QueryParams;
		QueryParams.AddIgnoredActor(this);
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility, QueryParams))
		{
			if (ACGAS_ShowcaseDummy* HitDummy = Cast<ACGAS_ShowcaseDummy>(Hit.GetActor()))
			{
				if (UAbilitySystemComponent* TargetASC = HitDummy->GetAbilitySystemComponent())
				{
					ASC->ApplyGameplayEffectSpecToTarget(Spec, TargetASC);
					DrawDebugSphere(World, HitDummy->GetActorLocation(), 100.f, 16, FColor::Green, false, 0.6f, 0, 2.5f);
				}
			}
		}
	}
}

void ACGAS_ShowcaseCharacter::PerformDash()
{
	if (!HasAuthority()) return;
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!ASC) return;

	ASC->SetNumericAttributeBase(UCGAS_ResourceSet::GetStaminaAttribute(), 100.0f);
	LaunchCharacter(GetActorForwardVector() * 1200.f + FVector(0.f, 0.f, 250.f), true, true);

	DrawDebugLine(GetWorld(), GetActorLocation(), GetActorLocation() + GetActorForwardVector() * 300.f, FColor::Cyan, false, 0.4f, 0, 3.0f);
}
