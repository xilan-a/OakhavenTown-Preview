#include "Actors/CCB_Projectile.h"
#include "DrawDebugHelpers.h"

#include "Components/CCB_CombatComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CoreCombat.h"
#include "Data/CCB_AttackDefinition.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Ports/CCB_PortC_Resource.h"
#include "Ports/CCB_PortResolver.h"
#include "Ports/CCB_ResourceProvider.h"
#include "Modules/CCB_AttackModules.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Net/UnrealNetwork.h"

namespace
{
UObject* ResolveLegacyRecoverableProvider(const FCCB_AttackContext& Context,
	const FCCB_CostReceipt& Receipt)
{
	UObject* Provider = Receipt.ProviderObject.Get();
	if (!IsValid(Provider)
		|| !Provider->GetClass()->ImplementsInterface(
			UCCB_ResourceProvider::StaticClass()))
	{
		Provider = Context.ResourceProviderObject.Get();
	}

	return IsValid(Provider)
		&& Provider->GetClass()->ImplementsInterface(
			UCCB_ResourceProvider::StaticClass())
		? Provider
		: nullptr;
}

ICCB_CombatResourceProvider* ResolvePortCRecoverableProvider(const FCCB_AttackContext& Context,
	const FCCB_CostReceipt& Receipt)
{
	if (UObject* Provider = Receipt.ProviderObject.Get(); IsValid(Provider))
	{
		if (ICCB_CombatResourceProvider* PortC = FCCB_PortResolver::ResolveResourceProvider(Provider)) return PortC;
	}
	if (UObject* Fallback = Context.ResourceProviderObject.Get(); IsValid(Fallback))
	{
		return FCCB_PortResolver::ResolveResourceProvider(Fallback);
	}
	return nullptr;
}

bool HasRecoverableProvider(const FCCB_AttackContext& Context, const FCCB_CostReceipt& Receipt)
{
	return IsValid(Receipt.CostModule.Get())
		|| ResolveLegacyRecoverableProvider(Context, Receipt) != nullptr
		|| ResolvePortCRecoverableProvider(Context, Receipt) != nullptr;
}

void RollbackRecoverableReceipt(const FCCB_AttackContext& Context, FCCB_CostReceipt& Receipt)
{
	if (!Receipt.bCommitted) return;
	if (UCCB_CostModuleBase* CostModule = Receipt.CostModule.Get())
	{
		CostModule->Rollback(Context, Receipt);
	}
	else if (UObject* LegacyProvider = ResolveLegacyRecoverableProvider(Context, Receipt))
	{
		ICCB_ResourceProvider::Execute_RollbackCost(LegacyProvider, Receipt);
	}
	else if (ICCB_CombatResourceProvider* PortC = ResolvePortCRecoverableProvider(Context, Receipt))
	{
		FCCB_ResourceReceipt PortCReceipt;
		PortCReceipt.ReceiptId = Receipt.ProviderTransactionId;
		PortCReceipt.ResourceTag = Receipt.ResourceTag;
		PortCReceipt.AmountCommitted = static_cast<float>(Receipt.Quantity);
		PortCReceipt.bValid = true;
		PortC->RollbackCost(PortCReceipt);
	}
	Receipt.bCommitted = false;
}
}

ACCB_Projectile::ACCB_Projectile()
{
	// Tick is enabled from ApplyPresentationState only while a cosmetic spin runs.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;
	SetReplicateMovement(true);
	SetNetUpdateFrequency(30.0f);
	SetMinNetUpdateFrequency(15.0f);

	CollisionComponent = CreateDefaultSubobject<USphereComponent>(
		TEXT("CollisionComponent"));
	SetRootComponent(CollisionComponent);
	CollisionComponent->InitSphereRadius(8.0f);
	CollisionComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	CollisionComponent->SetCollisionObjectType(ECC_WorldDynamic);
	CollisionComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	CollisionComponent->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	CollisionComponent->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	CollisionComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	CollisionComponent->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
	CollisionComponent->SetCollisionResponseToChannel(ECC_Destructible, ECR_Block);
	CollisionComponent->SetGenerateOverlapEvents(false);
	CollisionComponent->SetNotifyRigidBodyCollision(true);
	CollisionComponent->SetCanEverAffectNavigation(false);

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(
		TEXT("MeshComponent"));
	MeshComponent->SetupAttachment(CollisionComponent);
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MeshComponent->SetCanEverAffectNavigation(false);

	ProjectileMovementComponent =
		CreateDefaultSubobject<UProjectileMovementComponent>(
			TEXT("ProjectileMovementComponent"));
	ProjectileMovementComponent->SetUpdatedComponent(CollisionComponent);
	ProjectileMovementComponent->InitialSpeed = 0.0f;
	ProjectileMovementComponent->MaxSpeed = 0.0f;
	ProjectileMovementComponent->ProjectileGravityScale = 1.0f;
	ProjectileMovementComponent->bRotationFollowsVelocity = true;
	ProjectileMovementComponent->bShouldBounce = false;
	ProjectileMovementComponent->bAutoActivate = false;
}

void ACCB_Projectile::BeginPlay()
{
	Super::BeginPlay();

	// A predicted cosmetic spawned on a client reports ROLE_Authority locally, so
	// the explicit flag — not HasAuthority — keeps impact handling server-only.
	if (HasAuthority() && !bCosmeticPredicted)
	{
		CollisionComponent->OnComponentHit.AddUniqueDynamic(
			this, &ThisClass::HandleComponentHit);
		ProjectileMovementComponent->OnProjectileStop.AddUniqueDynamic(
			this, &ThisClass::HandleProjectileStopped);
	}
}

void ACCB_Projectile::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bFinalized && HasAuthority() && !bCosmeticPredicted)
	{
		if (AActor* InstigatorActor = AuthoritativeContext.InstigatorActor.Get())
		{
			if (FVector::Dist(GetActorLocation(), InstigatorActor->GetActorLocation()) <= 150.0f)
			{
				for (FCCB_CostReceipt& Receipt : AuthoritativeContext.CommittedCosts)
				{
					if (Receipt.bCommitted && Receipt.bRecoverable)
					{
						RollbackRecoverableReceipt(AuthoritativeContext, Receipt);
					}
				}
				Destroy();
				return;
			}
		}
	}

	if (!bFinalized && MeshComponent
		&& !FMath::IsNearlyZero(PresentationState.SpinRateDegreesPerSecond))
	{
		MeshComponent->AddLocalRotation(FRotator(
			0.0f, PresentationState.SpinRateDegreesPerSecond * DeltaSeconds, 0.0f));
	}
}

void ACCB_Projectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (MeshStreamingHandle.IsValid())
	{
		MeshStreamingHandle->ReleaseHandle();
		MeshStreamingHandle.Reset();
	}
	if (CollisionComponent)
	{
		CollisionComponent->OnComponentHit.RemoveDynamic(
			this, &ThisClass::HandleComponentHit);
	}
	if (ProjectileMovementComponent)
	{
		ProjectileMovementComponent->OnProjectileStop.RemoveDynamic(
			this, &ThisClass::HandleProjectileStopped);
	}

	Super::EndPlay(EndPlayReason);
}

void ACCB_Projectile::LifeSpanExpired()
{
	// Cosmetic doubles must never finalize: they hold no costs and deal no damage.
	if (HasAuthority() && !bCosmeticPredicted && !bFinalized)
	{
		FinalizeProjectile(nullptr, false);
	}

	// CORE-11: 已终结或超寿投射物不再自动免费退回背包，防止扔出地图/悬崖白嫖返还
	Super::LifeSpanExpired();
}

void ACCB_Projectile::OnRep_Instigator()
{
	Super::OnRep_Instigator();
	NotifyInstigatorOfAuthoritativeArrival();
}

void ACCB_Projectile::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACCB_Projectile, PresentationState);
	DOREPLIFETIME(ACCB_Projectile, bFinalized);
}

bool ACCB_Projectile::InitializeProjectile(const FCCB_AttackContext& InContext,
	TSoftObjectPtr<UStaticMesh> InMesh, const float InSpeed,
	const float InGravityScale, const float InLifetimeSeconds,
	const float InSpinRateDegreesPerSecond)
{
	const FVector LaunchDirection =
		FVector(InContext.Request.AimDirection).GetSafeNormal();
	if (!HasAuthority() || bCosmeticPredicted || PresentationState.bInitialized
		|| !IsValid(InContext.InstigatorActor)
		|| !IsValid(InContext.AttackDefinition)
		|| LaunchDirection.IsNearlyZero()
		|| !FMath::IsFinite(InSpeed) || InSpeed <= 0.0f
		|| !FMath::IsFinite(InGravityScale)
		|| !FMath::IsFinite(InLifetimeSeconds) || InLifetimeSeconds <= 0.0f)
	{
		return false;
	}

	for (const FCCB_CostReceipt& Receipt : InContext.CommittedCosts)
	{
		if (Receipt.bCommitted && Receipt.bRecoverable
			&& !HasRecoverableProvider(InContext, Receipt))
		{
			return false;
		}
	}

	AuthoritativeContext = InContext;
	PresentationState.Mesh = MoveTemp(InMesh);
	PresentationState.AttackTag = InContext.AttackDefinition->AttackTag;
	PresentationState.LaunchDirection = LaunchDirection;
	PresentationState.Speed = InSpeed;
	PresentationState.GravityScale = InGravityScale;
	PresentationState.SpinRateDegreesPerSecond = InSpinRateDegreesPerSecond;
	PresentationState.ClientSequence = InContext.Request.ClientSequence;
	PresentationState.bInitialized = true;

	SetOwner(InContext.InstigatorActor);
	SetInstigator(Cast<APawn>(InContext.InstigatorActor));
	CollisionComponent->IgnoreActorWhenMoving(InContext.InstigatorActor, true);

	ApplyPresentationState();
	SetLifeSpan(InLifetimeSeconds);
	ForceNetUpdate();
	return true;
}

void ACCB_Projectile::MarkCosmeticPredicted()
{
	bCosmeticPredicted = true;
	SetReplicates(false);
}

bool ACCB_Projectile::InitializeCosmetic(const FCCB_AttackContext& InContext,
	TSoftObjectPtr<UStaticMesh> InMesh, const float InSpeed,
	const float InGravityScale, const float InSpinRateDegreesPerSecond)
{
	const FVector LaunchDirection =
		FVector(InContext.Request.AimDirection).GetSafeNormal();
	if (!bCosmeticPredicted || PresentationState.bInitialized
		|| LaunchDirection.IsNearlyZero()
		|| !FMath::IsFinite(InSpeed) || InSpeed <= 0.0f
		|| !FMath::IsFinite(InGravityScale))
	{
		return false;
	}

	PresentationState.Mesh = MoveTemp(InMesh);
	PresentationState.AttackTag = IsValid(InContext.AttackDefinition)
		? InContext.AttackDefinition->AttackTag
		: FGameplayTag::EmptyTag;
	PresentationState.LaunchDirection = LaunchDirection;
	PresentationState.Speed = InSpeed;
	PresentationState.GravityScale = InGravityScale;
	PresentationState.SpinRateDegreesPerSecond = InSpinRateDegreesPerSecond;
	PresentationState.ClientSequence = InContext.Request.ClientSequence;
	PresentationState.bInitialized = true;

	if (IsValid(InContext.InstigatorActor))
	{
		SetOwner(InContext.InstigatorActor);
		SetInstigator(Cast<APawn>(InContext.InstigatorActor));
		CollisionComponent->IgnoreActorWhenMoving(InContext.InstigatorActor, true);
	}

	ApplyPresentationState();
	SetLifeSpan(FMath::Max(PredictedCosmeticLifetimeSeconds, 0.1f));
	return true;
}

void ACCB_Projectile::OnRep_PresentationState()
{
	ApplyPresentationState();
	NotifyInstigatorOfAuthoritativeArrival();
}

void ACCB_Projectile::OnRep_Finalized()
{
	if (!bFinalized) return;
	if (CollisionComponent) CollisionComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (ProjectileMovementComponent)
	{
		ProjectileMovementComponent->StopMovementImmediately();
		ProjectileMovementComponent->Deactivate();
	}
	SetActorTickEnabled(false);
}

void ACCB_Projectile::NotifyInstigatorOfAuthoritativeArrival() const
{
	if (!PresentationState.bInitialized || PresentationState.ClientSequence == 0) return;

	const APawn* InstigatorPawn = GetInstigator();
	if (!InstigatorPawn || !InstigatorPawn->IsLocallyControlled()) return;
	if (UCCB_CombatComponent* CombatComponent =
		InstigatorPawn->FindComponentByClass<UCCB_CombatComponent>())
	{
		CombatComponent->NotifyPredictedProjectileReconciled(
			PresentationState.ClientSequence);
	}
}

void ACCB_Projectile::ApplyPresentationState()
{
	if (!PresentationState.bInitialized) return;

	ApplyPresentationMesh();
	if (bFinalized)
	{
		OnRep_Finalized();
		return;
	}

	const FVector LaunchDirection =
		FVector(PresentationState.LaunchDirection).GetSafeNormal();
	SetActorRotation(LaunchDirection.Rotation());
	ProjectileMovementComponent->InitialSpeed = PresentationState.Speed;
	ProjectileMovementComponent->MaxSpeed = PresentationState.Speed;
	ProjectileMovementComponent->ProjectileGravityScale =
		PresentationState.GravityScale;
	ProjectileMovementComponent->Velocity =
		LaunchDirection * PresentationState.Speed;
	// Spinning projectiles (plates) keep a stable base orientation for their
	// cosmetic tumble instead of aligning to the velocity every frame.
	const bool bSpins =
		!FMath::IsNearlyZero(PresentationState.SpinRateDegreesPerSecond);
	ProjectileMovementComponent->bRotationFollowsVelocity = !bSpins;
	SetActorTickEnabled(bSpins);
	ProjectileMovementComponent->Activate(true);
}

void ACCB_Projectile::ApplyPresentationMesh()
{
	if (PresentationState.Mesh.IsNull() || GetNetMode() == NM_DedicatedServer) return;

	if (UStaticMesh* AlreadyLoaded = PresentationState.Mesh.Get())
	{
		MeshComponent->SetStaticMesh(AlreadyLoaded);
		return;
	}

	// Asynchronous load keeps the first throw of each projectile type from
	// hitching the client game thread; movement starts immediately regardless.
	TWeakObjectPtr<ACCB_Projectile> WeakThis(this);
	MeshStreamingHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		PresentationState.Mesh.ToSoftObjectPath(),
		FStreamableDelegate::CreateLambda([WeakThis]()
		{
			if (ACCB_Projectile* Projectile = WeakThis.Get())
			{
				if (UStaticMesh* LoadedMesh = Projectile->PresentationState.Mesh.Get())
				{
					Projectile->MeshComponent->SetStaticMesh(LoadedMesh);
				}
			}
		}));
}

void ACCB_Projectile::HandleComponentHit(UPrimitiveComponent* HitComponent,
	AActor* OtherActor, UPrimitiveComponent* OtherComponent,
	const FVector NormalImpulse, const FHitResult& Hit)
{
	(void)HitComponent;
	(void)OtherActor;
	(void)OtherComponent;
	(void)NormalImpulse;

	if (HasAuthority() && !bCosmeticPredicted)
	{
		FinalizeProjectile(&Hit, true);
	}
}

void ACCB_Projectile::HandleProjectileStopped(const FHitResult& ImpactResult)
{
	if (HasAuthority() && !bCosmeticPredicted)
	{
		FinalizeProjectile(&ImpactResult, true);
	}
}

void ACCB_Projectile::FinalizeProjectile(const FHitResult* ImpactResult,
	const bool bDestroyActor)
{
	if (!HasAuthority() || bCosmeticPredicted || bFinalized) return;

	bFinalized = true;
	CollisionComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ProjectileMovementComponent->StopMovementImmediately();
	ProjectileMovementComponent->Deactivate();
	SetActorTickEnabled(false);

	if (ImpactResult)
	{
		ResolveCombatImpact(*ImpactResult);
	}
	RecoverCommittedCosts(ImpactResult);

	// CORE-11: 在尝试生成可拾取物之后再检查是否仍有未回收凭据，避免已生成拾取物后弹体继续残留 30 秒
	bool bHasUnrecoveredReceipt = false;
	for (const FCCB_CostReceipt& Receipt : AuthoritativeContext.CommittedCosts)
	{
		if (Receipt.bCommitted && Receipt.bRecoverable)
		{
			bHasUnrecoveredReceipt = true;
			break;
		}
	}

	ForceNetUpdate();

	if (bDestroyActor)
	{
		if (bHasUnrecoveredReceipt)
		{
			SetLifeSpan(30.0f);
			SetActorTickEnabled(true);
		}
		else
		{
			Destroy();
		}
	}
}

void ACCB_Projectile::ResolveCombatImpact(const FHitResult& ImpactResult)
{
	AActor* SourceActor = AuthoritativeContext.InstigatorActor;
	UCCB_CombatComponent* CombatComponent = IsValid(SourceActor)
		? SourceActor->FindComponentByClass<UCCB_CombatComponent>()
		: nullptr;
	if (!CombatComponent)
	{
		UE_LOG(LogCoreCombat, Warning,
			TEXT("Projectile %s cannot resolve impact because source combat component is missing"),
			*GetNameSafe(this));
		return;
	}

	TArray<FCCB_ValidatedHit> Hits;
	const UCCB_ProjectileTargetingModule* ProjectileTargeting =
		AuthoritativeContext.AttackDefinition
			? Cast<UCCB_ProjectileTargetingModule>(
				AuthoritativeContext.AttackDefinition->TargetingModule)
			: nullptr;
	if (ProjectileTargeting)
	{
		ProjectileTargeting->BuildImpactHits(
			AuthoritativeContext, ImpactResult, Hits);

#if ENABLE_DRAW_DEBUG
		if (UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory && ProjectileTargeting->ExplosionRadius > 0.0f)
		{
			if (UWorld* World = GetWorld())
			{
				DrawDebugSphere(World, ImpactResult.ImpactPoint, ProjectileTargeting->ExplosionRadius, 24, FColor(255, 60, 20), false, 2.5f, 0, 2.0f);
			}
		}
#endif
	}
	else if (AActor* TargetActor = ImpactResult.GetActor();
		IsValid(TargetActor) && TargetActor != this)
	{
		// Self-damage is intentionally not filtered here. The active combat
		// rule set owns that decision so direct and radial projectiles behave
		// consistently.
		FCCB_ValidatedHit& ValidatedHit = Hits.AddDefaulted_GetRef();
		ValidatedHit.TargetActor = TargetActor;
		ValidatedHit.HitResult = ImpactResult;
		ValidatedHit.HitRegionMultiplier = 1.0f;
	}
	FCCB_AttackResult Result;
	if (!CombatComponent->ResolveDeferredHits(
		AuthoritativeContext, Hits, Result, &ImpactResult))
	{
		UE_LOG(LogCoreCombat, Warning,
			TEXT("Projectile %s impact resolution failed"),
			*GetNameSafe(this));
	}
}

void ACCB_Projectile::RecoverCommittedCosts(const FHitResult* ImpactResult)
{
	FVector SurfaceLocation = GetActorLocation();
	FVector SurfaceNormal = FVector::UpVector;
	if (ImpactResult)
	{
		SurfaceLocation = ImpactResult->ImpactPoint;
		SurfaceNormal = ImpactResult->ImpactNormal.GetSafeNormal();
		if (SurfaceNormal.IsNearlyZero())
		{
			SurfaceNormal = FVector::UpVector;
		}
	}

	const FTransform PickupTransform(
		FVector(PresentationState.LaunchDirection).Rotation(),
		SurfaceLocation + SurfaceNormal * RecoverablePickupSurfaceOffset,
		FVector::OneVector);

	for (FCCB_CostReceipt& Receipt :
		AuthoritativeContext.CommittedCosts)
	{
		if (!Receipt.bCommitted || !Receipt.bRecoverable) continue;

		UObject* LegacyProvider = ResolveLegacyRecoverableProvider(
			AuthoritativeContext, Receipt);
		if (LegacyProvider)
		{
			AActor* PickupActor = nullptr;
			const bool bSpawned =
				ICCB_ResourceProvider::Execute_SpawnRecoverablePickup(
					LegacyProvider, Receipt, PickupTransform, PickupActor);
			if (bSpawned && IsValid(PickupActor))
			{
				Receipt.bCommitted = false;
			}
		}
		else if (!HasRecoverableProvider(AuthoritativeContext, Receipt))
		{
			UE_LOG(LogCoreCombat, Error,
				TEXT("Recoverable projectile cost %s has no valid resource provider"),
				*Receipt.ProviderTransactionId.ToString());
		}
	}
}
