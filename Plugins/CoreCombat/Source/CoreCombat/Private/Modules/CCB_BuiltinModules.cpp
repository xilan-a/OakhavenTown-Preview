#include "Modules/CCB_BuiltinModules.h"
#include "Components/Submodules/CCB_MeleeWindowExecutor.h"
#include "GameFramework/PlayerState.h"
#include "CoreCombat.h"

#include "Components/CCB_StateTagsComponent.h"
#include "Ports/CCB_PortResolver.h"
#include "Ports/CCB_PortB_Damage.h"
#include "Ports/CCB_PortC_Resource.h"
#include "Ports/CCB_PortD_Gating.h"
#include "Solvers/CCB_DefenseSolver.h"
#include "Solvers/CCB_MeleeComboSolver.h"
#include "DrawDebugHelpers.h"
#include "Subsystems/CCB_BallisticsSubsystem.h"
#include "Actors/CCB_Projectile.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Types/CCB_CollisionChannels.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/CCB_HitReactionComponent.h"
#include "Components/CCB_LagCompensationComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Data/CCB_AmmoTypeDefinition.h"
#include "Data/CCB_AttackDefinition.h"
#include "Data/CCB_BallisticMaterialTable.h"
#include "Data/CCB_CombatRuleSet.h"
#include "Data/CCB_HitboxProfile.h"
#include "Types/CCB_Tags.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Data/CCB_FeelProfile.h"
#include "Data/CCB_ShotgunTypes.h"
#include "SaveGame/CCB_CustomVersion.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Solvers/CCB_DamageCalculation.h"
#include "Solvers/CCB_PenetrationSolver.h"
#include "Solvers/CCB_SpreadModel.h"
#include "Solvers/CCB_StatResolver.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Misc/CoreDelegates.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Subsystems/CCB_LagCompensationSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Camera/CCB_CameraFeedbackReceiver.h"
#include "Ports/CCB_CombatMovementStateProvider.h"
#include "Ports/CCB_ImpactReceiver.h"
#include "Ports/CCB_ResourceProvider.h"
#include "Math/RotationMatrix.h"
#include "Misc/Crc.h"

#define LOCTEXT_NAMESPACE "CCB_BuiltinModules"

bool UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory = false;
float UCCB_HitscanTargetingModule::GlobalDebugTrajectoryDuration = 2.0f;
float UCCB_HitscanTargetingModule::GlobalDebugTrajectoryThickness = 2.0f;

UCCB_HitscanTargetingModule::UCCB_HitscanTargetingModule()
{
	DamageFalloffStartDistance = 0.0f;
	DamageFalloffEndDistance = 0.0f;
	MinimumDamageScale = 1.0f;
}

UCCB_ShotgunTargetingModule::UCCB_ShotgunTargetingModule()
{
	DamageFalloffStartDistance = 500.0f;
	DamageFalloffEndDistance = 1500.0f;
	MinimumDamageScale = 0.15f;
}

namespace CCB_BuiltinModules
{
	FCCB_WeaponHandlingConfiguration GetResolvedHandling(const FCCB_AttackContext& Context)
	{
		if (Context.InstigatorActor)
		{
			if (const UCCB_CombatComponent* CombatComp = Context.InstigatorActor->FindComponentByClass<UCCB_CombatComponent>())
			{
				if (!Context.WeaponDefinition || CombatComp->GetWeaponDefinition() == Context.WeaponDefinition) return CombatComp->GetResolvedHandlingConfiguration();
			}
		}
		if (Context.WeaponDefinition) return Context.WeaponDefinition->GetResolvedHandlingConfiguration();
		return FCCB_WeaponHandlingConfiguration();
	}

	uint32 GetStableGameplayTagHash(const FGameplayTag& Tag)
	{
		return Tag.IsValid() ? FCrc::StrCrc32(*Tag.ToString()) : 0u;
	}

	int32 MakeShotSeed(const FCCB_AttackContext& Context, uint32 Salt)
	{
		uint32 Seed = 0u;
		if (Context.Request.FireSessionId != 0u)
		{
			// A held trigger produces a different client sequence for every local
			// aim sample, while the server reuses the latest sample for its timer.
			// Use only the stable session/shot key so predicted and authoritative
			// spread/recoil remain identical despite RPC timing.
			Seed = HashCombineFast(Context.Request.FireSessionId,
				Context.Request.ShotIndexInSession);
			Seed = HashCombineFast(Seed, 0xCCB51EEDu);
		}
		else
		{
			// Preserve deterministic behaviour for legacy/internal contexts that
			// predate FireSessionId (including editor automation tests).
			Seed = HashCombineFast(Context.AuthoritativeShotSequence, Salt);
			Seed = HashCombineFast(Seed, Context.Request.ClientSequence);
			Seed = HashCombineFast(Seed, static_cast<uint32>(FMath::Max(Context.ConsecutiveShotIndex, 0)));
		}
		Seed = HashCombineFast(Seed, Salt);
		if (Context.AttackDefinition)
		{
			Seed = HashCombineFast(Seed,
				GetStableGameplayTagHash(Context.AttackDefinition->AttackTag));
		}
		if (Context.WeaponDefinition)
		{
			Seed = HashCombineFast(Seed,
				GetStableGameplayTagHash(Context.WeaponDefinition->WeaponTag));
		}
		return static_cast<int32>(Seed != 0 ? Seed : 1u);
	}

	void ResolveHitRegion(const UCCB_HitboxProfile* Profile, const FHitResult& Hit,
		FCCB_ValidatedHit& OutHit)
	{
		OutHit.TargetActor = Hit.GetActor();
		OutHit.HitResult = Hit;
		OutHit.HitRegionMultiplier = 1.0f;
		if (Profile)
		{
			Profile->ResolveRegion(Hit.BoneName, OutHit.HitRegionTag,
				OutHit.HitRegionMultiplier);
		}
	}

	struct FCCB_ResolvedAmmoModifiers
	{
		float DamageMultiplier = 1.0f;
		float PenetrationMultiplier = 1.0f;
		float VelocityMultiplier = 1.0f;
		FGameplayTagContainer PayloadTags;
	};

	FCCB_ResolvedAmmoModifiers ResolveAmmoModifiers(const FCCB_AttackContext& Context,
		const UCCB_AmmoTypeDefinition* AmmoOverride = nullptr)
	{
		FCCB_ResolvedAmmoModifiers Mods;
		if (AmmoOverride && (!Context.ActiveAmmoTag.IsValid() || AmmoOverride->AmmoTag.MatchesTagExact(Context.ActiveAmmoTag)))
		{
			Mods.DamageMultiplier = FMath::Max(AmmoOverride->OverlayStats.DamageMultiplier, 0.0f);
			Mods.PenetrationMultiplier = FMath::Max(AmmoOverride->OverlayStats.PenetrationMultiplier, 0.0f);
			Mods.VelocityMultiplier = FMath::Max(AmmoOverride->OverlayStats.VelocityMultiplier, 0.1f);
			Mods.PayloadTags = AmmoOverride->PayloadTags;
			return Mods;
		}

		if (!Context.ActiveAmmoTag.IsValid()) return Mods;

		if (Context.ActiveAmmoTag.MatchesTagExact(CCB_Tags::Ammo_ArmorPiercing))
		{
			Mods.DamageMultiplier = 0.95f;
			Mods.PenetrationMultiplier = 1.5f;
			Mods.VelocityMultiplier = 1.1f;
		}
		else if (Context.ActiveAmmoTag.MatchesTagExact(CCB_Tags::Ammo_HighExplosive))
		{
			Mods.DamageMultiplier = 1.25f;
			Mods.PenetrationMultiplier = 0.6f;
			Mods.VelocityMultiplier = 0.9f;
		}
		else if (Context.ActiveAmmoTag.MatchesTagExact(CCB_Tags::Ammo_Incendiary))
		{
			Mods.DamageMultiplier = 1.1f;
			Mods.PenetrationMultiplier = 0.85f;
			Mods.VelocityMultiplier = 0.95f;
			Mods.PayloadTags.AddTag(CCB_Tags::Payload_Incendiary);
		}
		else if (Context.ActiveAmmoTag.MatchesTagExact(CCB_Tags::Ammo_Subsonic))
		{
			Mods.DamageMultiplier = 0.9f;
			Mods.PenetrationMultiplier = 0.75f;
			Mods.VelocityMultiplier = 0.7f;
		}
		return Mods;
	}

	int32 ResolveBallisticShooterId(const FCCB_AttackContext& Context)
	{
		if (Context.InstigatorController && Context.InstigatorController->PlayerState)
		{
			return Context.InstigatorController->PlayerState->GetPlayerId();
		}
		if (const APawn* Pawn = Cast<APawn>(Context.InstigatorActor))
		{
			if (const APlayerState* PS = Pawn->GetPlayerState()) return PS->GetPlayerId();
		}
		return IsValid(Context.InstigatorActor) ? static_cast<int32>(Context.InstigatorActor->GetUniqueID()) : 0;
	}

	const UCCB_BallisticMaterialTable* GetDefaultBallisticMaterialTable()
	{
		static TStrongObjectPtr<UCCB_BallisticMaterialTable> CachedDefaultTable;
		static bool bPreExitBound = false;
		if (!bPreExitBound)
		{
			bPreExitBound = true;
			FCoreDelegates::OnPreExit.AddLambda([]()
			{
				CachedDefaultTable.Reset();
			});
		}
		if (!CachedDefaultTable.IsValid())
		{
			CachedDefaultTable.Reset(UCCB_BallisticMaterialTable::CreateDefaultTable(GetTransientPackage()));
		}
		return CachedDefaultTable.Get();
	}

	float DeriveDefaultPenetrationPowerCm(int32 EffectiveMaxPenetrations)
	{
		if (EffectiveMaxPenetrations <= 0) return 0.0f;
		if (EffectiveMaxPenetrations == 1) return 20.0f;
		if (EffectiveMaxPenetrations == 2) return 45.0f;
		return 30.0f * static_cast<float>(EffectiveMaxPenetrations);
	}

	bool IsCoverObstacleComponent(const UPrimitiveComponent* Comp, const AActor* HitActor)
	{
		if (!IsValid(Comp) || !IsValid(HitActor)) return false;
		if (HitActor->IsA<APawn>()) return false;
		if (HitActor->GetClass()->ImplementsInterface(UCCB_DamageReceiver::StaticClass())) return false;
		const ECollisionChannel ObjType = Comp->GetCollisionObjectType();
		return ObjType == ECC_WorldStatic || ObjType == ECC_WorldDynamic;
	}

	float MeasureObstacleThicknessCm(UPrimitiveComponent* HitComp,
		const FVector& ImpactPoint, const FVector& RayDir, float MaxProbeCm)
	{
		if (!IsValid(HitComp) || RayDir.IsNearlyZero() || MaxProbeCm <= 1.0f) return 0.0f;
		const FVector ProbeStart = ImpactPoint + RayDir * MaxProbeCm;
		const FVector ProbeEnd = ImpactPoint + RayDir * 0.5f;
		FHitResult ExitHit;
		FCollisionQueryParams ExitParams(SCENE_QUERY_STAT(CCBCoverThicknessExit), true);
		if (HitComp->LineTraceComponent(ExitHit, ProbeStart, ProbeEnd, ExitParams) && ExitHit.bBlockingHit)
		{
			const float Thickness = FVector::Dist(ImpactPoint, ExitHit.ImpactPoint);
			return (Thickness > 0.1f && Thickness < MaxProbeCm) ? Thickness : 0.0f;
		}
		return 0.0f;
	}

	bool IsWorldOccluded(UWorld* World, AActor* SourceActor,
		const FVector& Start, const FVector& End, AActor* ExpectedTarget,
		const TArray<AActor*>& AdditionalIgnoredActors = TArray<AActor*>())
	{
		if (!World) return false;
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CCBWorldOcclusion),
			true, SourceActor);
		QueryParams.AddIgnoredActors(AdditionalIgnoredActors);
		FHitResult OcclusionHit;
		if (!World->LineTraceSingleByChannel(OcclusionHit, Start, End,
			ECC_Visibility, QueryParams))
		{
			return false;
		}
		return OcclusionHit.GetActor() != ExpectedTarget
			&& OcclusionHit.Distance + 1.0f < FVector::Distance(Start, End);
	}

	bool EvaluateCoverPenetrationPath(UWorld* World, AActor* SourceActor,
		const FVector& Start, const FVector& TargetPoint, AActor* ExpectedTarget,
		const TArray<AActor*>& AdditionalIgnoredActors,
		int32 EffectiveMaxPenetrations, float InitialPenetrationPowerCm,
		bool bStopOnWorldStatic, const UCCB_BallisticMaterialTable* MaterialTable,
		float& OutCoverScale, int32& OutCoverPenetrations)
	{
		OutCoverScale = 1.0f;
		OutCoverPenetrations = 0;
		if (!World) return true;

		const float TargetDistance = FVector::Distance(Start, TargetPoint);
		if (TargetDistance <= 1.0f) return true;
		const FVector RayDir = (TargetPoint - Start) / TargetDistance;

		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CCBCoverPenetration), true, SourceActor);
		QueryParams.bReturnPhysicalMaterial = true;
		QueryParams.AddIgnoredActors(AdditionalIgnoredActors);
		if (IsValid(ExpectedTarget)) QueryParams.AddIgnoredActor(ExpectedTarget);

		TArray<FHitResult> CoverHits;
		World->LineTraceMultiByChannel(CoverHits, Start, TargetPoint,
			CCB_Collision::GetCombatTraceChannel(), QueryParams);

		FHitResult VisHit;
		if (World->LineTraceSingleByChannel(VisHit, Start, TargetPoint, ECC_Visibility, QueryParams)
			&& VisHit.bBlockingHit && VisHit.Distance + 1.0f < TargetDistance)
		{
			bool bAlreadyTracked = false;
			for (const FHitResult& Existing : CoverHits)
			{
				if (Existing.Component == VisHit.Component)
				{
					bAlreadyTracked = true;
					break;
				}
			}
			if (!bAlreadyTracked) CoverHits.Add(VisHit);
		}

		CoverHits.Sort([](const FHitResult& A, const FHitResult& B)
		{
			return A.Distance < B.Distance;
		});

		const UCCB_BallisticMaterialTable* EffectiveTable = MaterialTable
			? MaterialTable
			: GetDefaultBallisticMaterialTable();
		float RemainingPowerCm = FMath::Max(InitialPenetrationPowerCm, 0.0f);
		TSet<const UPrimitiveComponent*> EvaluatedComponents;

		for (const FHitResult& Hit : CoverHits)
		{
			if (!Hit.bBlockingHit) continue;
			if (Hit.Distance + 1.0f >= TargetDistance) continue;
			AActor* HitActor = Hit.GetActor();
			if (!IsValid(HitActor) || HitActor == SourceActor || HitActor == ExpectedTarget) continue;

			UPrimitiveComponent* HitComp = Hit.Component.Get();
			if (!IsCoverObstacleComponent(HitComp, HitActor)) continue;
			if (EvaluatedComponents.Contains(HitComp)) continue;
			EvaluatedComponents.Add(HitComp);

			if (bStopOnWorldStatic && HitComp->GetCollisionObjectType() == ECC_WorldStatic) return false;
			if (HitComp->ComponentHasTag(FName(TEXT("StopBulletPenetration")))
				|| HitActor->ActorHasTag(FName(TEXT("StopBulletPenetration"))))
			{
				return false;
			}
			if (EffectiveMaxPenetrations <= 0 || OutCoverPenetrations >= EffectiveMaxPenetrations
				|| RemainingPowerCm <= 0.0f)
			{
				return false;
			}

			const EPhysicalSurface SurfaceType = UPhysicalMaterial::DetermineSurfaceType(Hit.PhysMaterial.Get());
			const FCCB_BallisticMaterialEntry& MatEntry = EffectiveTable
				? EffectiveTable->GetEntryForSurface(SurfaceType)
				: GetDefault<UCCB_BallisticMaterialTable>()->DefaultEntry;

			const float RemainingDistToTarget = FMath::Max(TargetDistance - Hit.Distance, 1.0f);
			const float PhysicalThicknessCm = MeasureObstacleThicknessCm(
				HitComp, Hit.ImpactPoint, RayDir, FMath::Min(RemainingDistToTarget, 200.0f));

			float EffectiveThicknessCm = 0.0f;
			if (!FCCB_PenetrationSolver::EvaluateMaterialPenetration(
				MatEntry, PhysicalThicknessCm, RemainingPowerCm, OutCoverScale, EffectiveThicknessCm))
			{
				return false;
			}
			++OutCoverPenetrations;
		}
		return true;
	}
}

bool UCCB_DefaultValidationModule::Validate_Implementation(
	const FCCB_AttackContext& Context, FText& OutFailureReason) const
{
	OutFailureReason = FText::GetEmpty();
	if (!IsValid(Context.InstigatorActor) || !Context.InstigatorActor->HasAuthority())
	{
		OutFailureReason = LOCTEXT("InvalidSource", "The combat source is invalid.");
		return false;
	}

	if (const UCCB_StateTagsComponent* StateTags = Context.InstigatorActor->FindComponentByClass<UCCB_StateTagsComponent>())
	{
		if (StateTags->HasTag(CCB_Tags::State_Dead.GetTag()) || StateTags->HasAnyTags(BlockedSourceTags))
		{
			OutFailureReason = LOCTEXT("BlockedSource", "The combat source is in a state that blocks attacks.");
			return false;
		}
	}

	return true;
}

bool UCCB_ResourceCostModule::Commit_Implementation(
	const FCCB_AttackContext& Context, FCCB_CostReceipt& OutReceipt,
	FText& OutFailureReason) const
{
	OutReceipt = FCCB_CostReceipt();
	OutFailureReason = FText::GetEmpty();

	if (IsValid(Context.InstigatorActor))
	{
		if (!Context.InstigatorActor->HasAuthority())
		{
			OutFailureReason = LOCTEXT("CostNoAuthority",
				"Resource cost commit requires server authority.");
			return false;
		}
	}
	else
	{
#if UE_BUILD_SHIPPING
		OutFailureReason = LOCTEXT("CostNoInstigator",
			"Resource cost commit requires a valid authoritative instigator.");
		return false;
#else
		const UWorld* ProviderWorld = Context.ResourceProviderObject
			? Context.ResourceProviderObject->GetWorld()
			: nullptr;
		if (!Context.ResourceProviderObject || (ProviderWorld && ProviderWorld->GetNetMode() == NM_Client))
		{
			OutFailureReason = LOCTEXT("CostNoInstigator",
				"Resource cost commit requires a valid authoritative instigator.");
			return false;
		}
#endif
	}

	UObject* Provider = Context.ResourceProviderObject;
	ICCB_CombatResourceProvider* PortCProvider = FCCB_PortResolver::ResolveResourceProvider(Provider);
	const bool bValidProvider = (Provider && Provider->GetClass()->ImplementsInterface(UCCB_ResourceProvider::StaticClass())) || PortCProvider != nullptr;
	CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][CostModule::Commit] Provider=%s, bValidProvider=%d"),
		Provider ? *Provider->GetName() : TEXT("None"), static_cast<int32>(bValidProvider));

	if (!bValidProvider)
	{
#if !UE_BUILD_SHIPPING
		if (bAllowMissingProviderInNonShipping)
		{
			CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][CostModule::Commit] No resource provider bound; explicit non-shipping sandbox bypass enabled."));
			OutReceipt.bCommitted = true;
			return true;
		}
#endif
		OutFailureReason = LOCTEXT("MissingResourceProvider",
			"A valid combat resource provider is required to commit attack costs.");
		CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][CostModule::Commit FAILED] Missing valid resource provider."));
		return false;
	}

	if (PortCProvider)
	{
		if (!PortCProvider->CanAfford(Cost.ResourceTag, static_cast<float>(Cost.Quantity)))
		{
			OutFailureReason = LOCTEXT("PortCCostFailed", "The resource provider has insufficient funds/ammo.");
			return false;
		}
		const FCCB_ResourceReceipt PortReceipt = PortCProvider->CommitCost(Cost.ResourceTag, static_cast<float>(Cost.Quantity));
		if (!PortReceipt.bValid)
		{
			OutFailureReason = LOCTEXT("PortCCommitFailed", "The Port C resource transaction could not be committed.");
			return false;
		}
		OutReceipt.ProviderTransactionId = PortReceipt.ReceiptId;
		OutReceipt.ProviderObject = Provider;
		OutReceipt.ResourceTag = Cost.ResourceTag;
		OutReceipt.Quantity = Cost.Quantity;
		OutReceipt.bRecoverable = Cost.bRecoverable;
		OutReceipt.bCommitted = true;
		return true;
	}

	if (!ICCB_ResourceProvider::Execute_CanCommitCost(
		Provider, Cost, OutFailureReason))
	{
		CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][CostModule::Commit FAILED] CanCommitCost returned false: %s"),
			*OutFailureReason.ToString());
		return false;
	}
	if (!ICCB_ResourceProvider::Execute_CommitCost(Provider, Cost, OutReceipt))
	{
		OutFailureReason = LOCTEXT("CommitFailed",
			"The combat resource transaction could not be committed.");
		CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][CostModule::Commit FAILED] CommitCost returned false: %s"),
			*OutFailureReason.ToString());
		return false;
	}
	if (!OutReceipt.ProviderObject) OutReceipt.ProviderObject = Provider;
	return OutReceipt.bCommitted;
}

void UCCB_ResourceCostModule::Rollback_Implementation(
	const FCCB_AttackContext& Context, const FCCB_CostReceipt& Receipt) const
{
	if (!Receipt.bCommitted) return;

	UObject* Provider = Receipt.ProviderObject
		? Receipt.ProviderObject.Get()
		: Context.ResourceProviderObject.Get();
	if (!Provider) return;

	if (IsValid(Context.InstigatorActor))
	{
		if (!Context.InstigatorActor->HasAuthority()) return;
	}
	else
	{
#if UE_BUILD_SHIPPING
		return;
#else
		const UWorld* ProviderWorld = Provider->GetWorld();
		if (ProviderWorld && ProviderWorld->GetNetMode() == NM_Client) return;
#endif
	}

	if (ICCB_CombatResourceProvider* PortCProvider = FCCB_PortResolver::ResolveResourceProvider(Provider))
	{
		FCCB_ResourceReceipt PortReceipt;
		PortReceipt.ReceiptId = Receipt.ProviderTransactionId;
		PortReceipt.ResourceTag = Receipt.ResourceTag;
		PortReceipt.AmountCommitted = static_cast<float>(Receipt.Quantity);
		PortReceipt.bValid = true;
		PortCProvider->RollbackCost(PortReceipt);
		return;
	}

	if (Provider->GetClass()->ImplementsInterface(
		UCCB_ResourceProvider::StaticClass()))
	{
		ICCB_ResourceProvider::Execute_RollbackCost(Provider, Receipt);
	}
}

float UCCB_HitscanTargetingModule::ResolveEffectiveAimedSpread(
	const FCCB_AttackContext& Context) const
{
	float BaseSpread = 0.15f;
	if (Context.WeaponDefinition)
	{
		const FCCB_WeaponHandlingConfiguration Handling =
			CCB_BuiltinModules::GetResolvedHandling(Context);
		if (Handling.AimedSpreadDegrees > 0.0f)
		{
			BaseSpread = Handling.AimedSpreadDegrees;
		}
		else if (AimedSpreadHalfAngleDegrees > 0.0f)
		{
			BaseSpread = AimedSpreadHalfAngleDegrees;
		}
	}
	else if (AimedSpreadHalfAngleDegrees > 0.0f)
	{
		BaseSpread = AimedSpreadHalfAngleDegrees;
	}
	return BaseSpread * FMath::Max(SpreadScale, 0.0f);
}

float UCCB_HitscanTargetingModule::ResolveEffectiveHipSpread(
	const FCCB_AttackContext& Context) const
{
	float BaseSpread = 1.8f;
	if (Context.WeaponDefinition)
	{
		const FCCB_WeaponHandlingConfiguration Handling =
			CCB_BuiltinModules::GetResolvedHandling(Context);
		if (Handling.HipSpreadDegrees > 0.0f)
		{
			BaseSpread = Handling.HipSpreadDegrees;
		}
		else if (HipSpreadHalfAngleDegrees > 0.0f)
		{
			BaseSpread = HipSpreadHalfAngleDegrees;
		}
	}
	else if (HipSpreadHalfAngleDegrees > 0.0f)
	{
		BaseSpread = HipSpreadHalfAngleDegrees;
	}
	return BaseSpread * FMath::Max(SpreadScale, 0.0f);
}

float UCCB_HitscanTargetingModule::CalculateSpreadHalfAngleDegrees(
	bool bAiming, float HorizontalMovementSpeed,
	int32 ConsecutiveShotIndex) const
{
	const float ConsecutiveSpread = FMath::Min(
		FMath::Max(ConsecutiveShotIndex, 0)
			* FMath::Max(SpreadPerConsecutiveShotDegrees, 0.0f),
		FMath::Max(MaximumConsecutiveSpreadDegrees, 0.0f));
	return CalculateSpreadHalfAngleDegreesFromBloom(
		bAiming ? 1.0f : 0.0f, HorizontalMovementSpeed, ConsecutiveSpread);
}

float UCCB_HitscanTargetingModule::CalculateSpreadHalfAngleDegreesFromBloom(
	float AimAlpha, float HorizontalMovementSpeed, float BloomDegrees,
	bool bInAir, float CustomAimedSpread, float CustomHipSpread) const
{
	const float EffectiveHip = CustomHipSpread >= 0.0f
		? CustomHipSpread
		: FMath::Max(HipSpreadHalfAngleDegrees, 0.0f);
	const float EffectiveAimed = CustomAimedSpread >= 0.0f
		? CustomAimedSpread
		: FMath::Max(AimedSpreadHalfAngleDegrees, 0.0f);

	const float BaseSpread = FMath::Lerp(
		EffectiveHip,
		EffectiveAimed,
		FMath::Clamp(AimAlpha, 0.0f, 1.0f));
	const float NoPenaltySpeed = FMath::Max(
		MovementSpreadNoPenaltySpeedCentimetersPerSecond, 0.0f);
	const float MovementSpeedRange = FMath::Max(
		FullMovementSpeedCentimetersPerSecond - NoPenaltySpeed, 1.0f);
	const float MovementAlpha = FMath::Clamp(
		(FMath::Max(HorizontalMovementSpeed, 0.0f) - NoPenaltySpeed)
			/ MovementSpeedRange,
		0.0f, 1.0f);
	const float MovementSpread = MovementAlpha
		* FMath::Max(MovementSpreadHalfAngleDegrees, 0.0f);
	const float InAirSpread = (bInAir && bApplyInAirSpreadPenalty)
		? FMath::Max(InAirSpreadPenaltyDegrees, 0.0f) * (1.0f - FMath::Clamp(AimAlpha, 0.0f, 1.0f) * 0.5f)
		: 0.0f;
	return FMath::Clamp(
		BaseSpread + MovementSpread + InAirSpread + FMath::Max(BloomDegrees, 0.0f),
		0.0f, 89.0f);
}

float UCCB_HitscanTargetingModule::RecoverBloom(
	float CurrentBloomDegrees, double SecondsSinceLastShot) const
{
	FCCB_SpreadModelConfiguration SpreadConfig;
	SpreadConfig.RecoveryDelaySeconds = FMath::Max(BloomRecoveryDelaySeconds, 0.0f);
	SpreadConfig.RecoveryRateDegreesPerSecond = FMath::Max(BloomRecoveryDegreesPerSecond, 0.0f);

	FCCB_SpreadState SpreadState;
	SpreadState.CurrentBloomDegrees = FMath::Max(CurrentBloomDegrees, 0.0f);
	SpreadState.SecondsSinceLastShot = 0.0f;
	FCCB_SpreadModel::StepSpreadRecovery(SpreadState,
		static_cast<float>(FMath::Max(SecondsSinceLastShot, 0.0)), SpreadConfig);
	return SpreadState.CurrentBloomDegrees;
}

float UCCB_HitscanTargetingModule::AdvanceBloom(
	float CurrentBloomDegrees) const
{
	FCCB_SpreadModelConfiguration SpreadConfig;
	SpreadConfig.BloomPerShotDegrees = FMath::Max(SpreadPerConsecutiveShotDegrees, 0.0f);
	SpreadConfig.MaxBloomDegrees = FMath::Max(MaximumConsecutiveSpreadDegrees, 0.0f);

	FCCB_SpreadState SpreadState;
	SpreadState.CurrentBloomDegrees = FMath::Max(CurrentBloomDegrees, 0.0f);
	FCCB_SpreadModel::AddSpreadBloom(SpreadState, SpreadConfig);
	return SpreadState.CurrentBloomDegrees;
}

float UCCB_HitscanTargetingModule::ResolveSpreadHalfAngleDegrees(
	const FCCB_AttackContext& Context) const
{
	float HorizontalSpeed = Context.InstigatorActor
		? Context.InstigatorActor->GetVelocity().Size2D()
		: 0.0f;
	bool bCrouched = false;
	bool bInAir = false;
	if (Context.InstigatorActor && Context.InstigatorActor->GetClass()
		->ImplementsInterface(UCCB_CombatMovementStateProvider::StaticClass()))
	{
		bCrouched = ICCB_CombatMovementStateProvider::Execute_IsCombatCrouched(
			Context.InstigatorActor);
		bInAir = ICCB_CombatMovementStateProvider::Execute_IsCombatAirborne(
			Context.InstigatorActor);
	}
	else if (const ACharacter* Character = Cast<ACharacter>(Context.InstigatorActor))
	{
		bCrouched = Character->bIsCrouched;
		bInAir = Character->GetCharacterMovement()
			&& Character->GetCharacterMovement()->IsFalling();
	}
	if (bIgnoreMovementSpreadWhileCrouched && bCrouched) HorizontalSpeed = 0.0f;

	const float AimAlphaClamped = FMath::Clamp(Context.AimAlpha, 0.0f, 1.0f);
	const float AimedSpread = ResolveEffectiveAimedSpread(Context);
	const float HipSpread = ResolveEffectiveHipSpread(Context);

	const float NoPenaltySpeed = FMath::Max(MovementSpreadNoPenaltySpeedCentimetersPerSecond, 0.0f);
	const float MovementSpeedRange = FMath::Max(FullMovementSpeedCentimetersPerSecond - NoPenaltySpeed, 1.0f);
	const float MovementAlpha = FMath::Clamp((FMath::Max(HorizontalSpeed, 0.0f) - NoPenaltySpeed) / MovementSpeedRange, 0.0f, 1.0f);

	const float RefBase = FMath::Max(FMath::Lerp(HipSpread, AimedSpread, AimAlphaClamped), 0.1f);
	FCCB_SpreadModelConfiguration SpreadConfig;
	SpreadConfig.BaseHipSpreadDegrees = HipSpread;
	SpreadConfig.BaseAimedSpreadDegrees = AimedSpread;
	SpreadConfig.CrouchMultiplier = 0.75f;
	SpreadConfig.MovementMultiplier = (MovementSpreadHalfAngleDegrees > 0.0f && MovementAlpha > 0.0f)
		? (1.0f + (MovementAlpha * MovementSpreadHalfAngleDegrees) / RefBase)
		: 1.0f;
	SpreadConfig.InAirMultiplier = (bApplyInAirSpreadPenalty && InAirSpreadPenaltyDegrees > 0.0f)
		? (1.0f + (InAirSpreadPenaltyDegrees * (1.0f - AimAlphaClamped * 0.5f)) / RefBase)
		: 1.0f;
	SpreadConfig.BloomPerShotDegrees = FMath::Max(SpreadPerConsecutiveShotDegrees, 0.0f);
	SpreadConfig.MaxBloomDegrees = FMath::Max(MaximumConsecutiveSpreadDegrees, 0.0f);
	SpreadConfig.RecoveryDelaySeconds = FMath::Max(BloomRecoveryDelaySeconds, 0.0f);
	SpreadConfig.RecoveryRateDegreesPerSecond = FMath::Max(BloomRecoveryDegreesPerSecond, 0.0f);
	SpreadConfig.FirstShotSpreadMultiplier = 1.0f;

	FCCB_SpreadState SpreadState;
	SpreadState.AimProgress = AimAlphaClamped;
	SpreadState.bIsMoving = MovementAlpha > 0.0f;
	SpreadState.bIsInAir = bInAir && bApplyInAirSpreadPenalty;
	SpreadState.bIsCrouched = bCrouched;
	SpreadState.CurrentBloomDegrees = FMath::Max(Context.AccuracyBloomDegrees, 0.0f);

	const int32 ShotIndex = (Context.Request.FireSessionId != 0u)
		? static_cast<int32>(Context.Request.ShotIndexInSession)
		: FMath::Max(Context.ConsecutiveShotIndex, 0);
	return FCCB_SpreadModel::ComputeEffectiveSpreadHalfAngle(SpreadConfig, SpreadState, ShotIndex);
}

FVector UCCB_HitscanTargetingModule::ResolveShotDirection(
	const FCCB_AttackContext& Context) const
{
	if (Context.bHasResolvedShotDirection) return FVector(Context.ResolvedShotDirection).GetSafeNormal();

	const FVector AimDirection = FVector(Context.Request.AimDirection).GetSafeNormal();
	const float SpreadDegrees = ResolveSpreadHalfAngleDegrees(Context);
	if (AimDirection.IsNearlyZero() || SpreadDegrees <= UE_KINDA_SMALL_NUMBER) return AimDirection;

	const uint32 ShotSeed = static_cast<uint32>(CCB_BuiltinModules::MakeShotSeed(Context, 0x9E3779B9u));
	const int32 ShotIndex = (Context.Request.FireSessionId != 0u)
		? static_cast<int32>(Context.Request.ShotIndexInSession)
		: FMath::Max(Context.ConsecutiveShotIndex, 0);
	return FCCB_SpreadModel::ComputeSpreadDirection(AimDirection, SpreadDegrees, ShotSeed, ShotIndex);
}

void UCCB_HitscanTargetingModule::ResolveEffectivePenetration(
	const FCCB_AttackContext& Context, int32& OutMaxPenetrations, float& OutDamageMultiplier) const
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().BallisticsAndPenetration.bEnablePenetration)
	{
		OutMaxPenetrations = 0;
		OutDamageMultiplier = 1.0f;
		return;
	}

	// 1. If explicitly configured on this module, prioritize explicit setting
	if (MaxPenetrations > 0)
	{
		OutMaxPenetrations = MaxPenetrations;
		OutDamageMultiplier = FMath::Clamp(PenetrationDamageMultiplier, 0.0f, 1.0f);
		return;
	}

	// 2. Data-driven default penetration based on weapon archetype / tags
	const FGameplayTag WeaponTag = Context.WeaponDefinition ? Context.WeaponDefinition->WeaponTag : FGameplayTag();

	if (WeaponTag.MatchesTag(CCB_Tags::Weapon_SniperRifle))
	{
		// Sniper Rifle: High penetration power (up to 3 extra targets, 15% damage loss per penetration)
		OutMaxPenetrations = 3;
		OutDamageMultiplier = 0.85f;
	}
	else if (WeaponTag.MatchesTag(CCB_Tags::Weapon_HeavyMachineGun))
	{
		// Heavy Machine Gun: Strong penetration (up to 2 extra targets, 25% damage loss per penetration)
		OutMaxPenetrations = 2;
		OutDamageMultiplier = 0.75f;
	}
	else if (WeaponTag.MatchesTag(CCB_Tags::Weapon_AssaultRifle))
	{
		// Assault Rifle: Moderate penetration (up to 1 extra target, 40% damage loss per penetration)
		OutMaxPenetrations = 1;
		OutDamageMultiplier = 0.60f;
	}
	else if (WeaponTag.MatchesTag(CCB_Tags::Weapon_Pistol) || WeaponTag.MatchesTag(CCB_Tags::Weapon_LightPistol))
	{
		// Handgun: Light penetration (up to 1 extra target, 60% damage loss per penetration)
		OutMaxPenetrations = 1;
		OutDamageMultiplier = 0.40f;
	}
	else
	{
		// Shotgun or untagged default: No penetration
		OutMaxPenetrations = 0;
		OutDamageMultiplier = 1.0f;
	}
}

bool UCCB_HitscanTargetingModule::CanUseCurrentFrameFallback(
	bool bTargetHasServerRewind, ECCB_HitscanRewindResult RewindResult)
{
	return !bTargetHasServerRewind
		|| RewindResult == ECCB_HitscanRewindResult::Unavailable;
}

bool UCCB_HitscanTargetingModule::AcquireTargets_Implementation(
	const FCCB_AttackContext& Context, TArray<FCCB_ValidatedHit>& OutHits,
	FText& OutFailureReason) const
{
	OutHits.Reset();
	OutFailureReason = FText::GetEmpty();
	AActor* SourceActor = Context.InstigatorActor;
	UWorld* World = SourceActor ? SourceActor->GetWorld() : nullptr;
	if (!SourceActor || !SourceActor->HasAuthority() || !World)
	{
		OutFailureReason = LOCTEXT("HitscanNoAuthority",
			"Hitscan targeting requires a valid authoritative world.");
		return false;
	}

	const FVector Start = Context.Request.AimOrigin;
	const FVector ShotDirection = ResolveShotDirection(Context);
	const FVector End = Start + ShotDirection * FMath::Max(Range, 1.0f);

	int32 EffectiveMaxPenetrations = 0;
	float EffectiveDamageMultiplier = 1.0f;
	ResolveEffectivePenetration(Context, EffectiveMaxPenetrations, EffectiveDamageMultiplier);
	const int32 SafeMaxHits = 1 + FMath::Max(EffectiveMaxPenetrations, 0);

	const CCB_BuiltinModules::FCCB_ResolvedAmmoModifiers AmmoMods =
		CCB_BuiltinModules::ResolveAmmoModifiers(Context, AmmoDefinitionOverride);
	const float BasePenPowerCm = (PenetrationPowerCm > 0.0f)
		? PenetrationPowerCm
		: CCB_BuiltinModules::DeriveDefaultPenetrationPowerCm(EffectiveMaxPenetrations);
	const float EffectivePenPowerCm = BasePenPowerCm * FMath::Max(AmmoMods.PenetrationMultiplier, 0.0f);

	if (bUseServerRewind)
	{
		struct FRewindHitCandidate
		{
			FHitResult Hit;
			AActor* Actor = nullptr;
			FGameplayTag HitZoneTag;
		};
		TArray<FRewindHitCandidate> RewindHits;
		TArray<AActor*> RewindActors;
		TSet<AActor*> UnavailableRewindActors;

		if (UCCB_LagCompensationSubsystem* LagSubsystem = World->GetSubsystem<UCCB_LagCompensationSubsystem>())
		{
			TArray<FCCB_RewindHitResult> SubsystemHits;
			TArray<AActor*> SubsystemActors;
			if (LagSubsystem->QueryRewindHitsMulti(Context.Request.ClientWorldTimeSeconds, Start, End, 0.5f,
				SubsystemHits, SubsystemActors, SourceActor, Context.Request.ClientInterpDelayMs, &UnavailableRewindActors))
			{
				for (int32 i = 0; i < SubsystemHits.Num(); ++i)
				{
					AActor* SubActor = SubsystemActors[i];
					if (IsValid(SubActor) && SubActor != SourceActor)
					{
						FRewindHitCandidate BoneCandidate;
						BoneCandidate.Hit.bBlockingHit = true;
						BoneCandidate.Hit.Distance = SubsystemHits[i].HitDistance;
						BoneCandidate.Hit.Location = SubsystemHits[i].HitLocation;
						BoneCandidate.Hit.ImpactPoint = SubsystemHits[i].HitLocation;
						BoneCandidate.Hit.ImpactNormal = SubsystemHits[i].HitNormal;
						BoneCandidate.Hit.BoneName = SubsystemHits[i].HitBoneName;
						BoneCandidate.Hit.HitObjectHandle = FActorInstanceHandle(SubActor);
						BoneCandidate.Actor = SubActor;
						BoneCandidate.HitZoneTag = SubsystemHits[i].HitZoneTag;
						RewindHits.Add(BoneCandidate);
						RewindActors.Add(SubActor);
					}
				}
			}
		}

		// Sort rewind hits by distance (closest first)
		RewindHits.Sort([](const FRewindHitCandidate& A, const FRewindHitCandidate& B)
		{
			return A.Hit.Distance < B.Hit.Distance;
		});

		if (RewindHits.IsEmpty())
		{
			// Fallback to current-frame multi-line trace
			FCollisionQueryParams FallbackQueryParams(
				SCENE_QUERY_STAT(CCBHitscanCurrentFrameFallback), true, SourceActor);
			FallbackQueryParams.bReturnPhysicalMaterial = true;
			TArray<FHitResult> MultiHits;
			World->LineTraceMultiByChannel(MultiHits, Start, End,
				CCB_Collision::GetCombatTraceChannel(), FallbackQueryParams);

			CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][AcquireTargets Fallback] Start=%s, End=%s, MultiHitsCount=%d"),
				*Start.ToString(), *End.ToString(), MultiHits.Num());

			const TArray<AActor*> EmptyIgnored;
			TSet<AActor*> ProcessedActors;
			float CurrentDamageScale = 1.0f;
			for (const FHitResult& Hit : MultiHits)
			{
				AActor* TargetActor = Hit.GetActor();
				CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][AcquireTargets HitCandidate] HitActor=%s, Class=%s, Bone=%s, Dist=%f"),
					TargetActor ? *TargetActor->GetName() : TEXT("None"),
					TargetActor ? *TargetActor->GetClass()->GetName() : TEXT("None"),
					*Hit.BoneName.ToString(), Hit.Distance);

				if (!IsValid(TargetActor) || TargetActor == SourceActor || ProcessedActors.Contains(TargetActor)) continue;

				if (Hit.Component.IsValid() && Hit.Component->GetCollisionObjectType() == ECC_WorldStatic)
				{
					if (bStopPenetrationOnWorldStatic)
					{
						CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][AcquireTargets] Stopped by WorldStatic: %s"),
							*Hit.Component->GetName());
						break;
					}
					continue;
				}

				UCCB_LagCompensationComponent* TargetLag = TargetActor->FindComponentByClass<UCCB_LagCompensationComponent>();
				const ECCB_HitscanRewindResult TargetRewindResult =
					TargetLag && UnavailableRewindActors.Contains(TargetActor)
						? ECCB_HitscanRewindResult::Unavailable
						: ECCB_HitscanRewindResult::Miss;
				if (!CanUseCurrentFrameFallback(TargetLag != nullptr, TargetRewindResult))
				{
					CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][AcquireTargets Gate] Target=%s, HasLagComp=%d, RewindResult=%d"),
						*TargetActor->GetName(), TargetLag != nullptr, static_cast<int32>(TargetRewindResult));
					// 历史判定 Miss 的目标不得被当前帧位置改判命中；唯一豁免是
					// 显式声明 bAllowCurrentFrameFallbackHits 的训练假人/靶标。
					if (!(TargetLag && TargetLag->bAllowCurrentFrameFallbackHits)) continue;
					CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][AcquireTargets ALLOWED FALLBACK FLAG] %s"), *TargetActor->GetName());
				}

				float CoverScale = 1.0f;
				int32 CoverPenetrations = 0;
				if (!CCB_BuiltinModules::EvaluateCoverPenetrationPath(World, SourceActor, Start, Hit.ImpactPoint,
					TargetActor, EmptyIgnored, EffectiveMaxPenetrations, EffectivePenPowerCm,
					bStopPenetrationOnWorldStatic, BallisticMaterialTable, CoverScale, CoverPenetrations))
				{
					if (bStopPenetrationOnWorldStatic) break;
					continue;
				}

				ProcessedActors.Add(TargetActor);
				FCCB_ValidatedHit& ValidatedHit = OutHits.AddDefaulted_GetRef();
				CCB_BuiltinModules::ResolveHitRegion(HitboxProfile, Hit, ValidatedHit);
				if (CoverPenetrations > 0) ValidatedHit.PayloadTags.AddTag(CCB_CoreTags::Damage_Flag_Penetrated);
				const float DistanceScale = (DamageFalloffEndDistance > 0.0f)
					? CalculateDistanceDamageScale(FVector::Dist(Start, Hit.ImpactPoint), DamageFalloffStartDistance, DamageFalloffEndDistance, MinimumDamageScale)
					: 1.0f;
				ValidatedHit.DamageScale = CurrentDamageScale * DistanceScale * CoverScale;
				CurrentDamageScale *= EffectiveDamageMultiplier;

				if (Hit.Component.IsValid() && Hit.Component->ComponentHasTag(FName(TEXT("StopBulletPenetration")))) break;

				CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][AcquireTargets SUCCESS HIT] Target=%s, DamageScale=%f, Bone=%s"),
					*TargetActor->GetName(), ValidatedHit.DamageScale, *ValidatedHit.HitResult.BoneName.ToString());

				if (OutHits.Num() >= SafeMaxHits) break;
			}
		}
		else
		{
			TArray<AActor*> IgnoredForOcclusion = RewindActors;
			TSet<AActor*> ProcessedActors;
			float CurrentDamageScale = 1.0f;

			for (const FRewindHitCandidate& Candidate : RewindHits)
			{
				if (!IsValid(Candidate.Actor) || ProcessedActors.Contains(Candidate.Actor)) continue;

				float CoverScale = 1.0f;
				int32 CoverPenetrations = 0;
				if (!CCB_BuiltinModules::EvaluateCoverPenetrationPath(World, SourceActor, Start, Candidate.Hit.ImpactPoint,
					Candidate.Actor, IgnoredForOcclusion, EffectiveMaxPenetrations, EffectivePenPowerCm,
					bStopPenetrationOnWorldStatic, BallisticMaterialTable, CoverScale, CoverPenetrations))
				{
					if (bStopPenetrationOnWorldStatic) break;
					continue;
				}

				ProcessedActors.Add(Candidate.Actor);
				FCCB_ValidatedHit& ValidatedHit = OutHits.AddDefaulted_GetRef();
				CCB_BuiltinModules::ResolveHitRegion(HitboxProfile, Candidate.Hit, ValidatedHit);
				if (!ValidatedHit.HitRegionTag.IsValid() && Candidate.HitZoneTag.IsValid())
				{
					ValidatedHit.HitRegionTag = Candidate.HitZoneTag;
				}
				if (CoverPenetrations > 0) ValidatedHit.PayloadTags.AddTag(CCB_CoreTags::Damage_Flag_Penetrated);
				const float DistanceScale = (DamageFalloffEndDistance > 0.0f)
					? CalculateDistanceDamageScale(FVector::Dist(Start, Candidate.Hit.ImpactPoint), DamageFalloffStartDistance, DamageFalloffEndDistance, MinimumDamageScale)
					: 1.0f;
				ValidatedHit.DamageScale = CurrentDamageScale * DistanceScale * CoverScale;

#if ENABLE_DRAW_DEBUG
				if (bGlobalDrawDebugTrajectory && World)
				{
					DrawDebugCapsule(World, Candidate.Hit.ImpactPoint, 90.0f, 40.0f, FQuat::Identity, FColor::Green, false, GlobalDebugTrajectoryDuration, 0, 1.5f);
				}
#endif
				CurrentDamageScale *= EffectiveDamageMultiplier;

				if (OutHits.Num() >= SafeMaxHits) break;
			}
		}
	}
	else
	{
		// Non-rewind direct multi line trace
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CCBHitscan), true, SourceActor);
		QueryParams.bReturnPhysicalMaterial = true;
		TArray<FHitResult> MultiHits;
		World->LineTraceMultiByChannel(MultiHits, Start, End,
			CCB_Collision::GetCombatTraceChannel(), QueryParams);

		const TArray<AActor*> EmptyIgnored;
		TSet<AActor*> ProcessedActors;
		float CurrentDamageScale = 1.0f;
		for (const FHitResult& Hit : MultiHits)
		{
			AActor* TargetActor = Hit.GetActor();
			if (!IsValid(TargetActor) || TargetActor == SourceActor || ProcessedActors.Contains(TargetActor)) continue;

			if (Hit.Component.IsValid() && Hit.Component->GetCollisionObjectType() == ECC_WorldStatic)
			{
				if (bStopPenetrationOnWorldStatic) break;
				continue;
			}

			float CoverScale = 1.0f;
			int32 CoverPenetrations = 0;
			if (!CCB_BuiltinModules::EvaluateCoverPenetrationPath(World, SourceActor, Start, Hit.ImpactPoint,
				TargetActor, EmptyIgnored, EffectiveMaxPenetrations, EffectivePenPowerCm,
				bStopPenetrationOnWorldStatic, BallisticMaterialTable, CoverScale, CoverPenetrations))
			{
				if (bStopPenetrationOnWorldStatic) break;
				continue;
			}

			ProcessedActors.Add(TargetActor);
			FCCB_ValidatedHit& ValidatedHit = OutHits.AddDefaulted_GetRef();
			CCB_BuiltinModules::ResolveHitRegion(HitboxProfile, Hit, ValidatedHit);
			if (CoverPenetrations > 0) ValidatedHit.PayloadTags.AddTag(CCB_CoreTags::Damage_Flag_Penetrated);
			const float DistanceScale = (DamageFalloffEndDistance > 0.0f)
				? CalculateDistanceDamageScale(FVector::Dist(Start, Hit.ImpactPoint), DamageFalloffStartDistance, DamageFalloffEndDistance, MinimumDamageScale)
				: 1.0f;
			ValidatedHit.DamageScale = CurrentDamageScale * DistanceScale * CoverScale;
			CurrentDamageScale *= EffectiveDamageMultiplier;

			if (Hit.Component.IsValid() && Hit.Component->ComponentHasTag(FName(TEXT("StopBulletPenetration")))) break;
			if (OutHits.Num() >= SafeMaxHits) break;
		}
	}

	return true;
}

float UCCB_HitscanTargetingModule::CalculateDistanceDamageScale(
	float Distance, float FalloffStart, float FalloffEnd, float MinimumScale)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().DamageAndDefense.bEnableDamageFalloff) return 1.0f;
	const float SafeMinimum = FMath::Clamp(MinimumScale, 0.0f, 1.0f);
	const float Start = FMath::Max(FalloffStart, 0.0f);
	const float End = FMath::Max(FalloffEnd, Start + 1.0f);
	const float Alpha = FMath::Clamp((FMath::Max(Distance, 0.0f) - Start)
		/ (End - Start), 0.0f, 1.0f);
	return FMath::Lerp(1.0f, SafeMinimum, Alpha);
}

FVector UCCB_ShotgunTargetingModule::ResolvePelletDirection(
	const FCCB_AttackContext& Context, int32 PelletIndex) const
{
	const FVector AimDirection = ResolveShotDirection(Context);
	if (AimDirection.IsNearlyZero())
	{
		return AimDirection;
	}

	if (PatternAsset)
	{
		const uint32 ShotSeed = CCB_BuiltinModules::MakeShotSeed(Context, 0x51A7604u);
		return PatternAsset->ResolvePelletDirection(AimDirection, PelletIndex, PelletCount, ShotSeed, PatternHalfAngleDegrees);
	}

	static const FVector2D DefaultPattern[] =
	{
		FVector2D(-0.85f, 0.15f), FVector2D(-0.45f, -0.70f),
		FVector2D(-0.20f, 0.75f), FVector2D(0.15f, -0.20f),
		FVector2D(0.35f, 0.55f), FVector2D(0.55f, -0.65f),
		FVector2D(0.80f, 0.10f), FVector2D(0.05f, 0.95f)
	};
	const FVector2D PatternPoint = FixedPelletPattern.IsEmpty()
		? DefaultPattern[FMath::Abs(PelletIndex)
			% UE_ARRAY_COUNT(DefaultPattern)]
		: FixedPelletPattern[FMath::Abs(PelletIndex)
			% FixedPelletPattern.Num()];
	const FMatrix AimBasis =
		FRotationMatrix::MakeFromX(AimDirection);
	const FVector Right = AimBasis.GetScaledAxis(EAxis::Y);
	const FVector Up = AimBasis.GetScaledAxis(EAxis::Z);
	const float TotalHalfAngle = FMath::Clamp(
		FMath::Max(PatternHalfAngleDegrees, 0.0f), 0.0f, 45.0f);
	const float Tangent = FMath::Tan(FMath::DegreesToRadians(TotalHalfAngle));
	return (AimDirection + Right * PatternPoint.X * Tangent
		+ Up * PatternPoint.Y * Tangent).GetSafeNormal();
}

bool UCCB_ShotgunTargetingModule::AcquireTargets_Implementation(
	const FCCB_AttackContext& Context, TArray<FCCB_ValidatedHit>& OutHits,
	FText& OutFailureReason) const
{
	OutHits.Reset();
	OutFailureReason = FText::GetEmpty();
	AActor* SourceActor = Context.InstigatorActor;
	UWorld* World = SourceActor ? SourceActor->GetWorld() : nullptr;
	if (!SourceActor || !SourceActor->HasAuthority() || !World)
	{
		OutFailureReason = LOCTEXT("ShotgunNoAuthority",
			"Shotgun targeting requires a valid authoritative world.");
		return false;
	}

	int32 EffectiveMaxPenetrations = 0;
	float EffectiveDamageMultiplier = 1.0f;
	ResolveEffectivePenetration(Context, EffectiveMaxPenetrations, EffectiveDamageMultiplier);

	const CCB_BuiltinModules::FCCB_ResolvedAmmoModifiers AmmoMods =
		CCB_BuiltinModules::ResolveAmmoModifiers(Context, AmmoDefinitionOverride);
	const float BasePenPowerCm = (PenetrationPowerCm > 0.0f)
		? PenetrationPowerCm
		: CCB_BuiltinModules::DeriveDefaultPenetrationPowerCm(EffectiveMaxPenetrations);
	const float EffectivePenPowerCm = BasePenPowerCm * FMath::Max(AmmoMods.PenetrationMultiplier, 0.0f);

	const FVector Start = Context.Request.AimOrigin;
	int32 ResolvedPelletCount = PelletCount;
	if (PatternAsset && PatternAsset->PatternType == ECCB_ShotgunPatternType::FixedOffsets && PatternAsset->FixedOffsets.Num() > 0)
	{
		ResolvedPelletCount = PatternAsset->FixedOffsets.Num();
	}
	const int32 SafePelletCount = FMath::Clamp(ResolvedPelletCount, 1, 64);

	struct FRewindHit
	{
		AActor* Actor = nullptr;
		FHitResult Hit;
		FGameplayTag HitZoneTag;
	};

	TArray<AActor*> RewindActors;
	const TArray<AActor*> EmptyIgnored;

	for (int32 PelletIndex = 0; PelletIndex < SafePelletCount; ++PelletIndex)
	{
		const FVector Direction = ResolvePelletDirection(Context, PelletIndex);
		if (Direction.IsNearlyZero()) continue;
		const FVector End = Start + Direction * FMath::Max(Range, 1.0f);

		FHitResult Hit;
		FGameplayTag HitZoneTagForPellet;
		float PelletCoverScale = 1.0f;
		int32 PelletCoverPenetrations = 0;
		bool bResolvedHit = false;
		bool bHadRewindCandidate = false;
		TSet<AActor*> PelletUnavailableActors;
		if (bUseServerRewind)
		{
			TArray<FRewindHit> RewindHits;
			AActor* SubsystemActor = nullptr;
			if (UCCB_LagCompensationSubsystem* LagSubsystem = World->GetSubsystem<UCCB_LagCompensationSubsystem>())
			{
				// 散弹枪优先使用骨骼刚体回溯，命中即直接作为权威候选，杜绝旧胶囊体重测导致双倍命中与空弹丸改判
				FCCB_RewindHitResult SubsystemHit;
				if (LagSubsystem->QueryRewindHit(Context.Request.ClientWorldTimeSeconds, Start, End, 0.5f,
					SubsystemHit, SubsystemActor, SourceActor, Context.Request.ClientInterpDelayMs, &PelletUnavailableActors))
				{
					if (IsValid(SubsystemActor) && SubsystemActor != SourceActor)
					{
						FHitResult SubHit;
						SubHit.bBlockingHit = true;
						SubHit.Distance = SubsystemHit.HitDistance;
						SubHit.Location = SubsystemHit.HitLocation;
						SubHit.ImpactPoint = SubsystemHit.HitLocation;
						SubHit.ImpactNormal = SubsystemHit.HitNormal;
						SubHit.BoneName = SubsystemHit.HitBoneName;
						SubHit.HitObjectHandle = FActorInstanceHandle(SubsystemActor);
						RewindHits.Add({SubsystemActor, SubHit, SubsystemHit.HitZoneTag});
						RewindActors.AddUnique(SubsystemActor);
					}
				}
			}

			RewindHits.Sort([](const FRewindHit& A, const FRewindHit& B)
			{
				return A.Hit.Distance < B.Hit.Distance;
			});
			bHadRewindCandidate = !RewindHits.IsEmpty();
			if (bHadRewindCandidate)
			{
				for (const FRewindHit& Candidate : RewindHits)
				{
					if (!IsValid(Candidate.Actor)) continue;
					float CoverScale = 1.0f;
					int32 CoverPenetrations = 0;
					if (!CCB_BuiltinModules::EvaluateCoverPenetrationPath(World, SourceActor, Start,
						Candidate.Hit.ImpactPoint, Candidate.Actor, RewindActors,
						EffectiveMaxPenetrations, EffectivePenPowerCm, bStopPenetrationOnWorldStatic,
						BallisticMaterialTable, CoverScale, CoverPenetrations))
					{
						continue;
					}
					Hit = Candidate.Hit;
					HitZoneTagForPellet = Candidate.HitZoneTag;
					PelletCoverScale = CoverScale;
					PelletCoverPenetrations = CoverPenetrations;
					bResolvedHit = true;
					break;
				}
			}
		}

		// A current-frame trace is only a valid fallback when no target had a
		// usable historical hit. A historical miss must not be converted into a
		// hit merely because the target moved into the ray after the shot.
		if (!bResolvedHit && !bHadRewindCandidate)
		{
			FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CCBShotgunPellet),
				true, SourceActor);
			QueryParams.bReturnPhysicalMaterial = true;
			TArray<FHitResult> CurrentHits;
			World->LineTraceMultiByChannel(CurrentHits, Start, End,
				CCB_Collision::GetCombatTraceChannel(), QueryParams);

			for (const FHitResult& CurrentHit : CurrentHits)
			{
				AActor* CurrentTarget = CurrentHit.GetActor();
				if (!IsValid(CurrentTarget) || CurrentTarget == SourceActor) continue;

				if (CurrentHit.Component.IsValid() && CurrentHit.Component->GetCollisionObjectType() == ECC_WorldStatic)
				{
					if (bStopPenetrationOnWorldStatic) break;
					continue;
				}

				UCCB_LagCompensationComponent* CurrentTargetLag =
					CurrentTarget->FindComponentByClass<UCCB_LagCompensationComponent>();
				const ECCB_HitscanRewindResult CurrentRewindResult =
					CurrentTargetLag && PelletUnavailableActors.Contains(CurrentTarget)
						? ECCB_HitscanRewindResult::Unavailable
						: ECCB_HitscanRewindResult::Miss;
				const bool bCanUseFallback = CanUseCurrentFrameFallback(
					CurrentTargetLag != nullptr, CurrentRewindResult)
					|| (CurrentTargetLag && CurrentTargetLag->bAllowCurrentFrameFallbackHits);
				if (!bCanUseFallback) continue;

				float CoverScale = 1.0f;
				int32 CoverPenetrations = 0;
				if (!CCB_BuiltinModules::EvaluateCoverPenetrationPath(World, SourceActor, Start,
					CurrentHit.ImpactPoint, CurrentTarget, EmptyIgnored,
					EffectiveMaxPenetrations, EffectivePenPowerCm, bStopPenetrationOnWorldStatic,
					BallisticMaterialTable, CoverScale, CoverPenetrations))
				{
					if (bStopPenetrationOnWorldStatic) break;
					continue;
				}

				Hit = CurrentHit;
				PelletCoverScale = CoverScale;
				PelletCoverPenetrations = CoverPenetrations;
				bResolvedHit = true;
				break;
			}
		}

		if (!bResolvedHit) continue;
		FCCB_ValidatedHit& ValidatedHit = OutHits.AddDefaulted_GetRef();
		CCB_BuiltinModules::ResolveHitRegion(
			HitboxProfile, Hit, ValidatedHit);
		if (!ValidatedHit.HitRegionTag.IsValid() && HitZoneTagForPellet.IsValid())
		{
			ValidatedHit.HitRegionTag = HitZoneTagForPellet;
		}
		if (PelletCoverPenetrations > 0) ValidatedHit.PayloadTags.AddTag(CCB_CoreTags::Damage_Flag_Penetrated);
		ValidatedHit.DamageScale = CalculateDistanceDamageScale(
			Hit.Distance, DamageFalloffStartDistance,
			DamageFalloffEndDistance, MinimumDamageScale) * PelletCoverScale;
	}
	return true;
}

bool UCCB_MeleeSweepTargetingModule::IsHitWithinMeleeArc(
	const FVector& AttackerLocation, const FVector& AttackerForward2D,
	const FVector& TargetPoint, const float MaxRange,
	const float CosMaxYawHalfAngle, const float VerticalHalfHeight)
{
	const FVector ToTarget = TargetPoint - AttackerLocation;
	if (FMath::Abs(ToTarget.Z) > VerticalHalfHeight)
	{
		return false;
	}

	const FVector ToTarget2D(ToTarget.X, ToTarget.Y, 0.0f);
	const float Distance2D = ToTarget2D.Size();
	if (Distance2D > MaxRange)
	{
		return false;
	}
	if (Distance2D <= UE_KINDA_SMALL_NUMBER)
	{
		// The target overlaps the attacker; no meaningful facing exists.
		return true;
	}
	return FVector::DotProduct(ToTarget2D / Distance2D, AttackerForward2D)
		>= CosMaxYawHalfAngle;
}

bool UCCB_MeleeSweepTargetingModule::BeginIncrementalWindow(
	const FCCB_AttackContext& Context,
	FCCB_MeleeWindowExecutor& InOutExecutor,
	int32 WindowIndex) const
{
	if (MeleeProfile.Windows.IsEmpty()) return false;
	AActor* SourceActor = Context.InstigatorActor;
	if (!IsValid(SourceActor) || !SourceActor->HasAuthority()) return false;

	const FTransform AttackerTransform = SourceActor->GetActorTransform();
	InOutExecutor.BeginSwing(MeleeProfile, AttackerTransform);

	float StartTime = 0.0f;
	if (MeleeProfile.Windows.IsValidIndex(WindowIndex))
	{
		StartTime = FMath::Max(0.0f, MeleeProfile.Windows[WindowIndex].StartTimeSeconds);
	}
	else
	{
		StartTime = FMath::Max(0.0f, GetFallbackWindowDelaySeconds_Implementation());
	}

	if (StartTime > KINDA_SMALL_NUMBER)
	{
		InOutExecutor.AdvanceToTimeWithoutHits(StartTime, AttackerTransform);
	}
	return true;
}

bool UCCB_MeleeSweepTargetingModule::StepIncrementalTargets(
	const FCCB_AttackContext& Context,
	FCCB_MeleeWindowExecutor& InOutExecutor,
	float DeltaSeconds,
	TArray<FCCB_ValidatedHit>& OutHits,
	FText& OutFailureReason) const
{
	OutHits.Reset();
	OutFailureReason = FText::GetEmpty();

	AActor* SourceActor = Context.InstigatorActor;
	UWorld* World = SourceActor ? SourceActor->GetWorld() : nullptr;
	if (!IsValid(SourceActor) || !SourceActor->HasAuthority() || !World)
	{
		OutFailureReason = LOCTEXT("MeleeNoAuthorityStep",
			"Incremental melee targeting requires a valid authoritative world.");
		return false;
	}
	if (!InOutExecutor.IsActive()) return true;

	const float SafeDelta = FMath::Clamp(DeltaSeconds, 0.001f, 0.25f);
	const FVector ActorLocation = SourceActor->GetActorLocation();
	const FTransform AttackerTransform = SourceActor->GetActorTransform();

	const float BroadPhaseRadius = FMath::Max(Range + SweepRadius, 300.0f);
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(CCBMeleeBroadphase), false, SourceActor);
	World->OverlapMultiByChannel(Overlaps, ActorLocation, FQuat::Identity,
		CCB_Collision::GetCombatTraceChannel(),
		FCollisionShape::MakeSphere(BroadPhaseRadius), OverlapParams);

	TArray<AActor*> Candidates;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* OverlapActor = Overlap.GetActor();
		if (IsValid(OverlapActor) && OverlapActor != SourceActor) Candidates.AddUnique(OverlapActor);
	}

	TArray<FCCB_ValidatedHit> StepHits;
	InOutExecutor.StepWindow(SafeDelta, AttackerTransform, World, SourceActor, Candidates, StepHits);
	for (const FCCB_ValidatedHit& StepHit : StepHits)
	{
		FCCB_ValidatedHit& OutHit = OutHits.Add_GetRef(StepHit);
		if (HitboxProfile) CCB_BuiltinModules::ResolveHitRegion(HitboxProfile, StepHit.HitResult, OutHit);
	}
	return true;
}

bool UCCB_MeleeSweepTargetingModule::AcquireTargets_Implementation(
	const FCCB_AttackContext& Context, TArray<FCCB_ValidatedHit>& OutHits,
	FText& OutFailureReason) const
{
	OutHits.Reset();
	OutFailureReason = FText::GetEmpty();
	AActor* SourceActor = Context.InstigatorActor;
	UWorld* World = SourceActor ? SourceActor->GetWorld() : nullptr;
	if (!SourceActor || !SourceActor->HasAuthority() || !World)
	{
		OutFailureReason = LOCTEXT("MeleeNoAuthority",
			"Melee targeting requires a valid authoritative world.");
		return false;
	}

	// The swing follows the authoritative body facing read live at window time, so
	// a camera pointed at a target behind the character can never land the hit and
	// the deferred attack window tracks the character as it turns.
	FVector Forward2D = SourceActor->GetActorForwardVector();
	Forward2D.Z = 0.0f;
	Forward2D = Forward2D.GetSafeNormal();
	if (Forward2D.IsNearlyZero())
	{
		Forward2D = FRotator(0.0f, SourceActor->GetActorRotation().Yaw, 0.0f).Vector();
	}

	const FVector ActorLocation = SourceActor->GetActorLocation();

	// 若配置了烘焙轨迹 MeleeProfile，严格通过 FCCB_MeleeWindowExecutor 执行防穿透扫掠（不穿透至旧球扫）
	if (MeleeProfile.Windows.Num() > 0)
	{
		const FTransform AttackerTransform = SourceActor->GetActorTransform();
		FCCB_MeleeWindowExecutor Executor;
		Executor.BeginSwing(MeleeProfile, AttackerTransform);

		// 多帧增量窗口步进：仅评估当前帧时间片 [WindowStepStartTimeSeconds, +WindowStepDeltaSeconds]
		if (Context.bIsIncrementalWindowStep)
		{
			if (Context.WindowStepStartTimeSeconds > KINDA_SMALL_NUMBER)
			{
				Executor.AdvanceToTimeWithoutHits(Context.WindowStepStartTimeSeconds, AttackerTransform);
			}
			const bool bStepped = StepIncrementalTargets(
				Context, Executor, FMath::Max(Context.WindowStepDeltaSeconds, 0.001f), OutHits, OutFailureReason);
			Executor.EndSwing();
			return bStepped;
		}

		const float BroadPhaseRadius = FMath::Max(Range + SweepRadius, 300.0f);
		TArray<FOverlapResult> Overlaps;
		FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(CCBMeleeBroadphase), false, SourceActor);
		World->OverlapMultiByChannel(Overlaps, ActorLocation, FQuat::Identity,
			CCB_Collision::GetCombatTraceChannel(),
			FCollisionShape::MakeSphere(BroadPhaseRadius), OverlapParams);

		TArray<AActor*> Candidates;
		for (const FOverlapResult& Overlap : Overlaps)
		{
			AActor* OverlapActor = Overlap.GetActor();
			if (IsValid(OverlapActor) && OverlapActor != SourceActor) Candidates.AddUnique(OverlapActor);
		}

		TArray<int32> SortedWindowIndices;
		SortedWindowIndices.Reserve(MeleeProfile.Windows.Num());
		for (int32 WinIdx = 0; WinIdx < MeleeProfile.Windows.Num(); ++WinIdx)
		{
			SortedWindowIndices.Add(WinIdx);
		}
		SortedWindowIndices.Sort([this](int32 A, int32 B)
		{
			return MeleeProfile.Windows[A].StartTimeSeconds < MeleeProfile.Windows[B].StartTimeSeconds;
		});

		float CurrentTime = Executor.GetCurrentTime();
		for (const int32 WinIdx : SortedWindowIndices)
		{
			const FCCB_MeleeTraceWindow& Window = MeleeProfile.Windows[WinIdx];
			const float WindowStart = FMath::Max(0.0f, Window.StartTimeSeconds);
			const float WindowEnd = FMath::Max(WindowStart + 0.01f, Window.EndTimeSeconds);
			if (CurrentTime >= WindowEnd) continue;

			if (WindowStart > CurrentTime + 0.001f)
			{
				const float GapDt = (WindowStart - 0.0005f) - CurrentTime;
				if (GapDt > KINDA_SMALL_NUMBER)
				{
					TArray<FCCB_ValidatedHit> IgnoredPreHits;
					Executor.StepWindow(GapDt, AttackerTransform, World, SourceActor, Candidates, IgnoredPreHits);
					CurrentTime = Executor.GetCurrentTime();
				}
			}

			// 保持最后微步落在 [WindowStart, WindowEnd] 内，避免浮点舍入越出窗口上界
			const float TargetEnd = (WindowEnd - WindowStart > 0.001f) ? (WindowEnd - 0.0001f) : WindowEnd;
			const float RemainingSpan = FMath::Max(0.001f, TargetEnd - CurrentTime);
			constexpr int32 WindowSubsteps = 4;
			const float StepDt = RemainingSpan / static_cast<float>(WindowSubsteps);
			for (int32 StepIdx = 0; StepIdx < WindowSubsteps; ++StepIdx)
			{
				TArray<FCCB_ValidatedHit> StepHits;
				Executor.StepWindow(StepDt, AttackerTransform, World, SourceActor, Candidates, StepHits);
				CurrentTime = Executor.GetCurrentTime();
				for (const FCCB_ValidatedHit& StepHit : StepHits)
				{
					FCCB_ValidatedHit& OutHit = OutHits.Add_GetRef(StepHit);
					if (HitboxProfile) CCB_BuiltinModules::ResolveHitRegion(HitboxProfile, StepHit.HitResult, OutHit);
				}
			}
		}

		Executor.EndSwing();
		return true;
	}

	const float MaxRange = FMath::Max(Range, 1.0f);
	const FVector Start = ActorLocation + Forward2D * FMath::Max(StartOffset, 0.0f);
	const FVector End = Start + Forward2D * MaxRange;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CCBMeleeSweep),
		true, SourceActor);
	TArray<FHitResult> SweepHits;
	World->SweepMultiByChannel(SweepHits, Start, End, FQuat::Identity,
		CCB_Collision::GetCombatTraceChannel(),
		FCollisionShape::MakeSphere(FMath::Max(SweepRadius, 1.0f)),
		QueryParams);

	const float CosMaxYawHalfAngle = FMath::Cos(FMath::DegreesToRadians(
		FMath::Clamp(MaxYawHalfAngleDegrees, 1.0f, 180.0f)));
	const float VerticalHalfHeight = FMath::Max(VerticalHalfHeightCentimeters, 1.0f);

	TSet<TWeakObjectPtr<AActor>> SeenActors;
	for (const FHitResult& Hit : SweepHits)
	{
		AActor* TargetActor = Hit.GetActor();
		if (!IsValid(TargetActor) || TargetActor == SourceActor
			|| SeenActors.Contains(TargetActor))
		{
			continue;
		}

		// Range and arc are measured to the closest point on the target's collision
		// so wide targets cannot extend the reach past the authored Range.
		FVector TargetPoint = Hit.ImpactPoint;
		if (const UPrimitiveComponent* HitComponent = Hit.GetComponent())
		{
			FVector ClosestPoint;
			if (HitComponent->GetClosestPointOnCollision(
				ActorLocation, ClosestPoint) >= 0.0f)
			{
				TargetPoint = ClosestPoint;
			}
		}
		if (!IsHitWithinMeleeArc(ActorLocation, Forward2D, TargetPoint, MaxRange,
				CosMaxYawHalfAngle, VerticalHalfHeight)
			|| CCB_BuiltinModules::IsWorldOccluded(World, SourceActor,
				Start, Hit.ImpactPoint, TargetActor))
		{
			continue;
		}
		SeenActors.Add(TargetActor);
		FCCB_ValidatedHit& ValidatedHit = OutHits.AddDefaulted_GetRef();
		CCB_BuiltinModules::ResolveHitRegion(
			HitboxProfile, Hit, ValidatedHit);
	}
	return true;
}

bool UCCB_MeleeSweepTargetingModule::ShouldDeferToAttackWindow_Implementation() const
{
	return bDeferToAttackWindow;
}

float UCCB_MeleeSweepTargetingModule::GetFallbackWindowDelaySeconds_Implementation() const
{
	if (MeleeProfile.Windows.Num() > 0)
	{
		float MinStart = MeleeProfile.Windows[0].StartTimeSeconds;
		for (int32 i = 1; i < MeleeProfile.Windows.Num(); ++i)
		{
			MinStart = FMath::Min(MinStart, MeleeProfile.Windows[i].StartTimeSeconds);
		}
		return FMath::Max(0.0f, MinStart);
	}
	return FallbackWindowDelay;
}

float UCCB_MeleeSweepTargetingModule::GetFallbackWindowDurationSeconds_Implementation() const
{
	if (MeleeProfile.Windows.Num() > 0)
	{
		float MinStart = MeleeProfile.Windows[0].StartTimeSeconds;
		float MaxEnd = MeleeProfile.Windows[0].EndTimeSeconds;
		for (int32 i = 1; i < MeleeProfile.Windows.Num(); ++i)
		{
			MinStart = FMath::Min(MinStart, MeleeProfile.Windows[i].StartTimeSeconds);
			MaxEnd = FMath::Max(MaxEnd, MeleeProfile.Windows[i].EndTimeSeconds);
		}
		return FMath::Max(0.01f, MaxEnd - MinStart);
	}
	return FallbackWindowDuration;
}

UCCB_ProjectileTargetingModule::UCCB_ProjectileTargetingModule()
{
	ProjectileClass = ACCB_Projectile::StaticClass();
}

bool UCCB_ProjectileTargetingModule::ResolveLaunchTransform(
	const FCCB_AttackContext& Context, FVector& OutSpawnLocation,
	FVector& OutLaunchDirection) const
{
	const FVector AimOrigin = Context.Request.AimOrigin;
	const FVector AimDirection =
		FVector(Context.Request.AimDirection).GetSafeNormal();
	if (AimOrigin.ContainsNaN() || AimDirection.IsNearlyZero())
	{
		return false;
	}

	FVector LaunchOrigin = AimOrigin;
	bool bResolvedAttachSocket = false;
	AActor* SourceActor = Context.InstigatorActor;
	const UCCB_WeaponDefinition* WeaponDefinition = Context.WeaponDefinition;
	const FName AttachSocket = WeaponDefinition
		? WeaponDefinition->AttachSocket
		: NAME_None;
	if (bUseWeaponAttachSocketAsLaunchOrigin && SourceActor
		&& !AttachSocket.IsNone())
	{
		auto TryResolveFromMesh = [&LaunchOrigin, &bResolvedAttachSocket,
			AttachSocket](const USkeletalMeshComponent* MeshComponent)
		{
			if (!bResolvedAttachSocket && IsValid(MeshComponent)
				&& MeshComponent->DoesSocketExist(AttachSocket))
			{
				LaunchOrigin = MeshComponent->GetSocketLocation(AttachSocket);
				bResolvedAttachSocket = !LaunchOrigin.ContainsNaN();
			}
		};

		TryResolveFromMesh(CCB_ResolveVisualSkeletalMesh(SourceActor));

		if (!bResolvedAttachSocket)
		{
			if (const ACharacter* Character = Cast<ACharacter>(SourceActor))
			{
				TryResolveFromMesh(Character->GetMesh());
			}
		}

		if (!bResolvedAttachSocket)
		{
			TInlineComponentArray<USkeletalMeshComponent*> SkeletalMeshComponents;
			SourceActor->GetComponents(SkeletalMeshComponents);
			for (const USkeletalMeshComponent* MeshComponent : SkeletalMeshComponents)
			{
				TryResolveFromMesh(MeshComponent);
				if (bResolvedAttachSocket)
				{
					break;
				}
			}
		}
	}

	OutLaunchDirection = AimDirection;
	if (bResolvedAttachSocket)
	{
		const FVector AimPoint = AimOrigin + AimDirection
			* FMath::Max(AimConvergenceDistance, 1.0f);
		const FVector ConvergedDirection =
			(AimPoint - LaunchOrigin).GetSafeNormal();
		if (!ConvergedDirection.IsNearlyZero())
		{
			OutLaunchDirection = ConvergedDirection;
		}
	}
	OutLaunchDirection = ApplyLaunchPitch(OutLaunchDirection);

	OutSpawnLocation = LaunchOrigin + OutLaunchDirection
		* FMath::Max(SpawnOffset, 0.0f);
	return !OutSpawnLocation.ContainsNaN();
}

FVector UCCB_ProjectileTargetingModule::ApplyLaunchPitch(
	const FVector& Direction) const
{
	if (FMath::IsNearlyZero(LaunchPitchOffsetDegrees) || Direction.IsNearlyZero())
	{
		return Direction;
	}
	FRotator PitchedRotation = Direction.Rotation();
	PitchedRotation.Pitch = FMath::Clamp(
		PitchedRotation.Pitch
			+ FMath::Clamp(LaunchPitchOffsetDegrees, -45.0f, 45.0f),
		-89.0f, 89.0f);
	return PitchedRotation.Vector();
}

float UCCB_ProjectileTargetingModule::ComputeLaunchSpeed(
	const float StrengthValue) const
{
	const float SafeReference = FMath::Max(ReferenceStrength, 1.0f);
	const float NormalizedGain =
		(FMath::Max(StrengthValue, 0.0f) - SafeReference) / SafeReference;
	const float Multiplier = FMath::Clamp(
		1.0f + FMath::Max(StrengthSpeedInfluence, 0.0f) * NormalizedGain,
		FMath::Clamp(MinSpeedMultiplier, 0.0f, 1.0f),
		FMath::Max(MaxSpeedMultiplier, 1.0f));
	return FMath::Max(InitialSpeed, 1.0f) * Multiplier;
}

float UCCB_ProjectileTargetingModule::ResolveInstigatorStrength(
	const FCCB_AttackContext& Context) const
{
	const float SafeReference = FMath::Max(ReferenceStrength, 1.0f);
	if (!IsValid(Context.InstigatorActor)) return SafeReference;

	ICCB_StatModifierSource* StatSource = FCCB_PortResolver::ResolveStatSource(Context.InstigatorActor);
	if (!StatSource && IsValid(Context.InstigatorController))
	{
		StatSource = FCCB_PortResolver::ResolveStatSource(Context.InstigatorController);
	}
	if (!StatSource) return SafeReference;

	FCCB_StatQuery Query;
	Query.SourceObject = Context.InstigatorActor;
	if (Context.WeaponDefinition) Query.ArchetypeTag = Context.WeaponDefinition->WeaponTag;
	if (Context.ActiveAmmoTag.IsValid()) Query.AmmoTag = Context.ActiveAmmoTag;

	TArray<FCCB_StatModifier> Modifiers;
	StatSource->GatherModifiers(Query, Modifiers);
	if (Modifiers.IsEmpty()) return SafeReference;

	const FGameplayTagContainer* ActiveStateTags = nullptr;
	if (const UCCB_StateTagsComponent* StateComp = Context.InstigatorActor->FindComponentByClass<UCCB_StateTagsComponent>())
	{
		ActiveStateTags = &StateComp->GetActiveStateTags();
	}

	const ECCB_StatKey EffectiveKey = (StrengthStatKey != ECCB_StatKey::Invalid && StrengthStatKey != ECCB_StatKey::Count)
		? StrengthStatKey
		: ECCB_StatKey::Damage_Base;
	const float ResolvedStrength = FCCB_StatResolver::ResolveSingleStat(
		EffectiveKey, SafeReference, Modifiers, ActiveStateTags);
	return (FMath::IsFinite(ResolvedStrength) && ResolvedStrength >= 0.0f) ? ResolvedStrength : SafeReference;
}

float UCCB_ProjectileTargetingModule::CalculateRadialDamageScale(
	float Distance, float Radius, float CenterScale, float EdgeScale)
{
	const float SafeRadius = FMath::Max(Radius, 1.0f);
	const float Alpha = FMath::Clamp(FMath::Max(Distance, 0.0f)
		/ SafeRadius, 0.0f, 1.0f);
	return FMath::Lerp(FMath::Max(CenterScale, 0.0f),
		FMath::Max(EdgeScale, 0.0f), Alpha);
}

bool UCCB_ProjectileTargetingModule::BuildImpactHits(
	const FCCB_AttackContext& Context, const FHitResult& ImpactResult,
	TArray<FCCB_ValidatedHit>& OutHits) const
{
	OutHits.Reset();
	UWorld* World = Context.InstigatorActor
		? Context.InstigatorActor->GetWorld()
		: nullptr;
	if (!World || !Context.InstigatorActor || !Context.InstigatorActor->HasAuthority()) return false;

	using UCCB_DamageableInterface = UCCB_DamageReceiver;
	auto IsDamageableActor = [](const AActor* Actor) -> bool
	{
		if (!IsValid(Actor)) return false;
		if (Actor->GetClass()->ImplementsInterface(UCCB_DamageableInterface::StaticClass())) return true;
		if (Actor->IsA<APawn>()) return true;
		return false;
	};

	AActor* DirectTarget = ImpactResult.GetActor();
	if (ExplosionRadius <= 0.0f)
	{
		if (!IsValid(DirectTarget) || !IsDamageableActor(DirectTarget)) return true;
		FCCB_ValidatedHit& DirectHit = OutHits.AddDefaulted_GetRef();
		DirectHit.TargetActor = DirectTarget;
		DirectHit.HitResult = ImpactResult;
		DirectHit.HitRegionMultiplier = 1.0f;
		DirectHit.DamageScale = 1.0f;
		return true;
	}

	const FVector Center = ImpactResult.ImpactPoint
		+ ImpactResult.ImpactNormal.GetSafeNormal() * 25.0f
		+ FVector(0.0f, 0.0f, 35.0f);

#if ENABLE_DRAW_DEBUG
	if (World && UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory)
	{
		DrawDebugSphere(World, Center, ExplosionRadius, 16, FColor(255, 120, 0), false, 2.0f, 0, 1.5f);
	}
#endif
	const float SearchRadius = FMath::Max(ExplosionRadius, 1.0f);
	const FCollisionShape ExplosionSphere = FCollisionShape::MakeSphere(SearchRadius);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CCBExplosionOverlap), false, nullptr);

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);

	TArray<FOverlapResult> ObjectOverlaps;
	World->OverlapMultiByObjectType(ObjectOverlaps, Center, FQuat::Identity,
		ObjectParams, ExplosionSphere, QueryParams);

	TArray<FOverlapResult> ChannelOverlaps;
	World->OverlapMultiByChannel(ChannelOverlaps, Center, FQuat::Identity,
		CCB_Collision::GetCombatTraceChannel(), ExplosionSphere, QueryParams);

	TSet<AActor*> Candidates;
	if (IsValid(DirectTarget) && IsDamageableActor(DirectTarget)) Candidates.Add(DirectTarget);
	for (const FOverlapResult& Overlap : ObjectOverlaps)
	{
		if (AActor* Candidate = Overlap.GetActor(); IsDamageableActor(Candidate)) Candidates.Add(Candidate);
	}
	for (const FOverlapResult& Overlap : ChannelOverlaps)
	{
		if (AActor* Candidate = Overlap.GetActor(); IsDamageableActor(Candidate)) Candidates.Add(Candidate);
	}

	const int32 NumLoSSamples = FMath::Clamp(LineOfSightSamplePoints, 1, 5);
	const bool bEnableDamageFalloff = UCCB_DeveloperSettings::GetActiveConfig().DamageAndDefense.bEnableDamageFalloff;

	for (AActor* Candidate : Candidates)
	{
		if (!IsValid(Candidate)) continue;
		const FVector TargetPoint = Candidate->GetActorLocation();
		const float Distance = FVector::Distance(Center, TargetPoint);
		if (Distance > ExplosionRadius) continue;

		float VisibilityRatio = 1.0f;
		if (bExplosionRequiresLineOfSight)
		{
			float HalfHeight = 60.0f;
			float TargetRadius = 30.0f;
			if (const ACharacter* Char = Cast<ACharacter>(Candidate))
			{
				if (const UCapsuleComponent* Capsule = Char->GetCapsuleComponent())
				{
					HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
					TargetRadius = Capsule->GetScaledCapsuleRadius();
				}
			}

			FVector LateralDir = FVector::CrossProduct((TargetPoint - Center).GetSafeNormal2D(), FVector::UpVector).GetSafeNormal();
			if (LateralDir.IsNearlyZero()) LateralDir = FVector::RightVector;
			const FVector LateralOffset = LateralDir * FMath::Max(TargetRadius * 0.75f, 15.0f);

			const FVector AllCandidatePoints[5] =
			{
				TargetPoint + FVector(0.0f, 0.0f, 15.0f),
				TargetPoint + FVector(0.0f, 0.0f, HalfHeight * 0.65f),
				TargetPoint - FVector(0.0f, 0.0f, HalfHeight * 0.35f),
				TargetPoint + LateralOffset,
				TargetPoint - LateralOffset
			};

			FCollisionQueryParams LoSParams(SCENE_QUERY_STAT(CCBExplosionLoS), true, Context.InstigatorActor);
			for (AActor* OtherCandidate : Candidates)
			{
				if (IsValid(OtherCandidate)) LoSParams.AddIgnoredActor(OtherCandidate);
			}

			int32 VisibleCount = 0;
			for (int32 SampleIdx = 0; SampleIdx < NumLoSSamples; ++SampleIdx)
			{
				const FVector& TestLoc = AllCandidatePoints[SampleIdx];
				FHitResult LoSHit;
				if (!World->LineTraceSingleByChannel(LoSHit, Center, TestLoc, ECC_Visibility, LoSParams))
				{
					++VisibleCount;
				}
				else if (LoSHit.GetActor() == Candidate || LoSHit.Distance + 2.0f >= FVector::Distance(Center, TestLoc))
				{
					++VisibleCount;
				}
			}
			VisibilityRatio = static_cast<float>(VisibleCount) / static_cast<float>(NumLoSSamples);
			if (VisibilityRatio <= 0.0f) continue;
		}

		FCCB_ValidatedHit& RadialHit = OutHits.AddDefaulted_GetRef();
		RadialHit.TargetActor = Candidate;
		RadialHit.HitResult = FHitResult(Candidate,
			Cast<UPrimitiveComponent>(Candidate->GetRootComponent()),
			TargetPoint, (TargetPoint - Center).GetSafeNormal());
		RadialHit.HitRegionMultiplier = 1.0f;

		float FinalFalloff = 1.0f;
		if (!bEnableDamageFalloff)
		{
			FinalFalloff = FMath::Max(CenterDamageScale, 0.0f);
		}
		else if (ExplosionFalloffProfile.Points.Num() > 0)
		{
			FinalFalloff = FMath::Max(ExplosionFalloffProfile.Evaluate(Distance * 0.01f), 0.0f);
		}
		else
		{
			FinalFalloff = CalculateRadialDamageScale(
				Distance, ExplosionRadius, CenterDamageScale, EdgeDamageScale);
		}
		RadialHit.DamageScale = FinalFalloff * VisibilityRatio;
	}
	return true;
}

AActor* UCCB_ProjectileTargetingModule::SpawnPredictedCosmetic(
	const FCCB_AttackContext& Context) const
{
	AActor* SourceActor = Context.InstigatorActor;
	UWorld* World = SourceActor ? SourceActor->GetWorld() : nullptr;
	FVector SpawnLocation;
	FVector LaunchDirection;
	if (!SourceActor || !World || !ProjectileClass
		|| !ResolveLaunchTransform(Context, SpawnLocation, LaunchDirection))
	{
		return nullptr;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.Owner = SourceActor;
	SpawnParameters.Instigator = Cast<APawn>(SourceActor);
	SpawnParameters.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParameters.bDeferConstruction = true;
	ACCB_Projectile* Projectile = World->SpawnActor<ACCB_Projectile>(
		ProjectileClass, SpawnLocation, LaunchDirection.Rotation(),
		SpawnParameters);
	if (!Projectile)
	{
		return nullptr;
	}

	// The flag must be set before BeginPlay so authority-only delegates never bind
	// on this locally-authoritative client actor.
	Projectile->MarkCosmeticPredicted();
	Projectile->FinishSpawning(
		FTransform(LaunchDirection.Rotation(), SpawnLocation));

	FCCB_AttackContext ProjectileContext = Context;
	ProjectileContext.Request.AimDirection = LaunchDirection;
	const float LaunchSpeed = ComputeLaunchSpeed(
		ResolveInstigatorStrength(Context));
	if (!Projectile->InitializeCosmetic(ProjectileContext, ProjectileMesh,
		LaunchSpeed, GravityScale, SpinRateDegreesPerSecond))
	{
		Projectile->Destroy();
		return nullptr;
	}
	return Projectile;
}

bool UCCB_ProjectileTargetingModule::AcquireTargets_Implementation(
	const FCCB_AttackContext& Context, TArray<FCCB_ValidatedHit>& OutHits,
	FText& OutFailureReason) const
{
	OutHits.Reset();
	OutFailureReason = FText::GetEmpty();
	AActor* SourceActor = Context.InstigatorActor;
	UWorld* World = SourceActor ? SourceActor->GetWorld() : nullptr;
	FVector SpawnLocation;
	FVector LaunchDirection;
	if (!SourceActor || !SourceActor->HasAuthority() || !World
		|| !ProjectileClass
		|| !ResolveLaunchTransform(Context, SpawnLocation, LaunchDirection))
	{
		OutFailureReason = LOCTEXT("InvalidProjectileRequest",
			"Projectile targeting requires a valid authoritative source and class.");
		return false;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.Owner = SourceActor;
	SpawnParameters.Instigator = Cast<APawn>(SourceActor);
	SpawnParameters.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACCB_Projectile* Projectile = World->SpawnActor<ACCB_Projectile>(
		ProjectileClass, SpawnLocation, LaunchDirection.Rotation(),
		SpawnParameters);
	FCCB_AttackContext ProjectileContext = Context;
	ProjectileContext.Request.AimDirection = LaunchDirection;
	const float LaunchSpeed = ComputeLaunchSpeed(
		ResolveInstigatorStrength(Context));
	if (!Projectile || !Projectile->InitializeProjectile(ProjectileContext,
		ProjectileMesh, LaunchSpeed, GravityScale,
		FMath::Max(MaximumLifetime, 0.1f), SpinRateDegreesPerSecond))
	{
		if (Projectile)
		{
			Projectile->Destroy();
		}
		OutFailureReason = LOCTEXT("ProjectileSpawnFailed",
			"The server could not initialize the combat projectile.");
		return false;
	}
	return true;
}

UCCB_BallisticTargetingModule::UCCB_BallisticTargetingModule()
{
}

bool UCCB_BallisticTargetingModule::AcquireTargets_Implementation(
	const FCCB_AttackContext& Context, TArray<FCCB_ValidatedHit>& OutHits,
	FText& OutFailureReason) const
{
	OutHits.Reset();
	OutFailureReason = FText::GetEmpty();
	AActor* SourceActor = Context.InstigatorActor;
	UWorld* World = SourceActor ? SourceActor->GetWorld() : nullptr;
	if (!SourceActor || !SourceActor->HasAuthority() || !World)
	{
		OutFailureReason = LOCTEXT("BallisticNoAuthority",
			"Ballistic targeting requires a valid authoritative world.");
		return false;
	}

	UCCB_BallisticsSubsystem* BallisticsSubsystem = World->GetSubsystem<UCCB_BallisticsSubsystem>();
	if (!BallisticsSubsystem)
	{
		OutFailureReason = LOCTEXT("BallisticsSubsystemMissing",
			"UCCB_BallisticsSubsystem is not available in the world.");
		return false;
	}

	const FVector Origin = Context.Request.AimOrigin;
	const FVector Direction = Context.bHasResolvedShotDirection
		? FVector(Context.ResolvedShotDirection)
		: ResolveShotDirection(Context);

	FCCB_BallisticBulletConfig EffectiveBulletConfig = BulletConfig;
	if (Context.AttackDefinition && Context.AttackDefinition->BaseDamage > 0.0f)
	{
		EffectiveBulletConfig.BaseDamage = Context.AttackDefinition->BaseDamage;
	}
	const CCB_BuiltinModules::FCCB_ResolvedAmmoModifiers AmmoMods =
		CCB_BuiltinModules::ResolveAmmoModifiers(Context, AmmoDefinitionOverride);
	EffectiveBulletConfig.BaseDamage *= FMath::Max(AmmoMods.DamageMultiplier, 0.0f);
	EffectiveBulletConfig.MuzzleVelocity = FMath::Max(
		EffectiveBulletConfig.MuzzleVelocity * FMath::Max(AmmoMods.VelocityMultiplier, 0.1f), 1.0f);
	if (EffectiveBulletConfig.MaxPenetrationCount > 0 && !FMath::IsNearlyEqual(AmmoMods.PenetrationMultiplier, 1.0f))
	{
		EffectiveBulletConfig.MaxPenetrationCount = FMath::Max(0,
			FMath::RoundToInt(static_cast<float>(EffectiveBulletConfig.MaxPenetrationCount) * FMath::Max(AmmoMods.PenetrationMultiplier, 0.0f)));
	}

	const int32 ShooterId = CCB_BuiltinModules::ResolveBallisticShooterId(Context);
	float ClientPing = 0.0f;
	if (const UCCB_CombatComponent* CombatComp = SourceActor->FindComponentByClass<UCCB_CombatComponent>())
	{
		ClientPing = CombatComp->GetAuthoritativeRTT() * 0.5f;
	}
	else if (const APlayerController* PC = Cast<APlayerController>(Context.InstigatorController))
	{
		if (const APlayerState* PS = PC->PlayerState) ClientPing = PS->GetPingInMilliseconds() * 0.001f;
	}

	const int32 BulletId = BallisticsSubsystem->FireBallisticBullet(
		Origin,
		Direction,
		EffectiveBulletConfig,
		ShooterId,
		ClientPing,
		SourceActor);

	if (BulletId == INDEX_NONE)
	{
		OutFailureReason = LOCTEXT("BallisticBulletPoolFull",
			"Ballistic bullet pool is full.");
		return false;
	}

	return true;
}

AActor* UCCB_BallisticTargetingModule::SpawnPredictedCosmetic(const FCCB_AttackContext& Context) const
{
	UWorld* World = Context.InstigatorActor ? Context.InstigatorActor->GetWorld() : nullptr;
	if (!World) return nullptr;
	if (World->GetNetMode() != NM_Client) return nullptr;

	UCCB_BallisticsSubsystem* BallisticsSubsystem = World->GetSubsystem<UCCB_BallisticsSubsystem>();
	if (!BallisticsSubsystem) return nullptr;

	FVector Start = Context.Request.AimOrigin;
	if (Start.IsNearlyZero() && Context.InstigatorActor) Start = Context.InstigatorActor->GetActorLocation();
	const FVector ShotDirection = Context.bHasResolvedShotDirection
		? FVector(Context.ResolvedShotDirection)
		: ResolveShotDirection(Context);

	FCCB_BallisticBulletConfig EffectiveBulletConfig = BulletConfig;
	if (Context.AttackDefinition && Context.AttackDefinition->BaseDamage > 0.0f)
	{
		EffectiveBulletConfig.BaseDamage = Context.AttackDefinition->BaseDamage;
	}
	const CCB_BuiltinModules::FCCB_ResolvedAmmoModifiers AmmoMods =
		CCB_BuiltinModules::ResolveAmmoModifiers(Context, AmmoDefinitionOverride);
	EffectiveBulletConfig.BaseDamage *= FMath::Max(AmmoMods.DamageMultiplier, 0.0f);
	EffectiveBulletConfig.MuzzleVelocity = FMath::Max(
		EffectiveBulletConfig.MuzzleVelocity * FMath::Max(AmmoMods.VelocityMultiplier, 0.1f), 1.0f);
	if (EffectiveBulletConfig.MaxPenetrationCount > 0 && !FMath::IsNearlyEqual(AmmoMods.PenetrationMultiplier, 1.0f))
	{
		EffectiveBulletConfig.MaxPenetrationCount = FMath::Max(0,
			FMath::RoundToInt(static_cast<float>(EffectiveBulletConfig.MaxPenetrationCount) * FMath::Max(AmmoMods.PenetrationMultiplier, 0.0f)));
	}

	BallisticsSubsystem->FireBallisticBullet(
		Start,
		ShotDirection,
		EffectiveBulletConfig,
		CCB_BuiltinModules::ResolveBallisticShooterId(Context),
		0.0f,
		Context.InstigatorActor);

	return nullptr;
}

UCCB_DirectDamageEffectModule::UCCB_DirectDamageEffectModule()
{
}

bool UCCB_DirectDamageEffectModule::ApplyEffects_Implementation(
	const FCCB_AttackContext& Context, const TArray<FCCB_ValidatedHit>& Hits,
	FCCB_AttackResult& InOutResult, FText& OutFailureReason) const
{
	OutFailureReason = FText::GetEmpty();
	if (!IsValid(Context.InstigatorActor) || !Context.InstigatorActor->HasAuthority() || !Context.AttackDefinition) return false;

	const UCCB_CombatRuleSet* ActiveRules = RuleSetOverride;
	if (!ActiveRules)
	{
		if (const UCCB_CombatComponent* CombatComponent =
			Context.InstigatorActor->FindComponentByClass<UCCB_CombatComponent>())
		{
			ActiveRules = CombatComponent->GetCombatRuleSet();
		}
	}
	if (!ActiveRules) ActiveRules = GetDefault<UCCB_CombatRuleSet>();

	const FCCB_FeatureConfig& FeatureCfg = UCCB_DeveloperSettings::GetActiveConfig();
	const FCCB_DamageAndDefenseFeatureConfig& DmgCfg = FeatureCfg.DamageAndDefense;
	const CCB_BuiltinModules::FCCB_ResolvedAmmoModifiers AmmoMods =
		CCB_BuiltinModules::ResolveAmmoModifiers(Context, AmmoDefinitionOverride);

	bool bHadApplicationCandidate = false;
	bool bAppliedAnyEffect = false;

	// Consolidate hits on the same target (WP2.10: Shotgun pellets on same target merge into one packet)
	TMap<AActor*, TArray<FCCB_ValidatedHit>> HitsByTarget;
	for (const FCCB_ValidatedHit& Hit : Hits)
	{
		if (IsValid(Hit.TargetActor)) HitsByTarget.FindOrAdd(Hit.TargetActor).Add(Hit);
	}

	const bool bIsMeleeAttack = Context.AttackDefinition->DamageTypeTag.MatchesTag(CCB_CoreTags::Damage_Type_Melee)
		|| Cast<UCCB_MeleeSweepTargetingModule>(Context.AttackDefinition->TargetingModule) != nullptr;
	const bool bIsProjectileOrRanged =
		Context.AttackDefinition->DamageTypeTag.MatchesTag(CCB_CoreTags::Damage_Type_Ranged)
		|| Context.AttackDefinition->DamageTypeTag.MatchesTag(CCB_CoreTags::Damage_Type_Explosive)
		|| Cast<UCCB_HitscanTargetingModule>(Context.AttackDefinition->TargetingModule) != nullptr
		|| Cast<UCCB_ProjectileTargetingModule>(Context.AttackDefinition->TargetingModule) != nullptr
		|| !bIsMeleeAttack;

	for (const auto& Pair : HitsByTarget)
	{
		AActor* TargetActor = Pair.Key;
		const TArray<FCCB_ValidatedHit>& TargetHits = Pair.Value;
		if (!IsValid(TargetActor) || TargetHits.IsEmpty()) continue;

		FGameplayTag RuleFailureTag;
		if (ActiveRules && !ActiveRules->CanDamage(Context.InstigatorActor, TargetActor, OutFailureReason, RuleFailureTag))
		{
			InOutResult.FailureTag = RuleFailureTag.IsValid() ? RuleFailureTag : CCB_Tags::Failure_Validation;
			continue;
		}

		if (bNotifyImpactReceiver && TargetActor->GetClass()->ImplementsInterface(UCCB_ImpactReceiver::StaticClass()))
		{
			FText ImpactFailure;
			if (!ICCB_ImpactReceiver::Execute_CanReceiveCombatImpact(TargetActor, Context, TargetHits[0], ImpactFailure)) continue;
		}

		bHadApplicationCandidate = true;

		const FCCB_RulesetCombat TargetRules = ActiveRules
			? ActiveRules->GetCombatRulesForTarget(TargetActor)
			: FCCB_RulesetCombat();

		float ConsolidatedBaseDamage = 0.0f;
		float ConsolidatedPoiseDamage = 0.0f;
		bool bHeadshotAny = false;
		FCCB_ValidatedHit BestHit = TargetHits[0];
		float BestMultiplier = -1.0f;
		FGameplayTagContainer CombinedPayloadTags = Context.ActivePayloadTags;
		CombinedPayloadTags.AppendTags(AmmoMods.PayloadTags);
		FGameplayTagContainer CombinedDamageTags;

		const bool bUseHitRegionMultiplier = bApplyHitRegionMultiplier
			&& !(TargetHits.Num() > 1 && bConsolidateBaseDamageForMultiPellets);

		const float ContextDamageMult = FMath::Max(Context.DamageMultiplier, 0.0f);
		const float ContextPoiseMult = FMath::Max(Context.PoiseMultiplier, 0.0f);

		for (const FCCB_ValidatedHit& Hit : TargetHits)
		{
			const float DamageScale = FMath::Max(Hit.DamageScale, 0.0f);
			const float RegionMult = bUseHitRegionMultiplier ? FMath::Max(Hit.HitRegionMultiplier, 0.0f) : 1.0f;

			FCCB_DamageCalculationInput CalcInput;
			CalcInput.BaseDamage = Context.AttackDefinition->BaseDamage * DamageScale * ContextDamageMult;
			CalcInput.HitZoneTag = (bUseHitRegionMultiplier && Hit.HitRegionTag.IsValid())
				? Hit.HitRegionTag
				: CCB_CoreTags::Zone_Default.GetTag();
			CalcInput.ZoneMultiplierTable.Multipliers.Add(CalcInput.HitZoneTag, RegionMult);
			CalcInput.CumulativePenetrationScale = 1.0f;
			CalcInput.PenetrationCount = Hit.PayloadTags.HasTag(CCB_CoreTags::Damage_Flag_Penetrated) ? 1 : 0;
			CalcInput.AmmoDamageMultiplier = AmmoMods.DamageMultiplier;
			CalcInput.HeadshotMultiplierScale = TargetRules.HeadshotDamageScale;
			CalcInput.RulesetDamageScale = TargetRules.DamageScale;
			CalcInput.TargetArmor = 0.0f;

			const FCCB_DamageCalculationResult CalcResult = FCCB_DamageCalculator::ComputeDamage(CalcInput);
			ConsolidatedBaseDamage += CalcResult.FinalDamage;
			CombinedDamageTags.AppendTags(CalcResult.UsedTags);

			const float EffectivePoiseRegionMult = (bUseHitRegionMultiplier && DmgCfg.bEnableHitZoneMultipliers) ? RegionMult : 1.0f;
			ConsolidatedPoiseDamage += FCCB_DamageCalculator::CalculatePoiseDamage(
				Context.AttackDefinition->PoiseDamage * DamageScale * EffectivePoiseRegionMult * ContextPoiseMult);

			if (CCB_Tags::IsHeadHitRegion(Hit.HitRegionTag) || Hit.HitRegionMultiplier > 1.2f)
			{
				bHeadshotAny = true;
			}
			if (Hit.HitRegionMultiplier > BestMultiplier)
			{
				BestMultiplier = Hit.HitRegionMultiplier;
				BestHit = Hit;
			}
			CombinedPayloadTags.AppendTags(Hit.PayloadTags);
		}

		// 近战背刺判定与暴击倍率
		if (bIsMeleeAttack && FeatureCfg.TacticalMechanics.bEnableMeleeCombo && Context.InstigatorActor)
		{
			if (UCCB_MeleeComboSolver::CheckBackstabEligibility(
				Context.InstigatorActor->GetActorLocation(),
				Context.InstigatorActor->GetActorForwardVector(),
				TargetActor->GetActorLocation(),
				TargetActor->GetActorForwardVector(),
				220.0f, 60.0f))
			{
				ConsolidatedBaseDamage *= 2.5f;
				ConsolidatedPoiseDamage *= 2.5f;
				bHeadshotAny = true;
			}
		}

		const UCCB_GuardProfile* EffectiveGuard = GuardProfileOverride;
		UCCB_CombatComponent* TargetCombat = TargetActor->FindComponentByClass<UCCB_CombatComponent>();
		if (!EffectiveGuard && TargetCombat && TargetCombat->IsGuarding())
		{
			EffectiveGuard = TargetCombat->GetActiveGuardProfile();
		}

		bool bTargetArmorHit = false;
		bool bTargetShieldBroken = false;
		if (EffectiveGuard)
		{
			const FVector DefenderFacing2D = TargetActor->GetActorForwardVector().GetSafeNormal2D();
			const FVector DirectionToAttacker2D = Context.InstigatorActor
				? (Context.InstigatorActor->GetActorLocation() - TargetActor->GetActorLocation()).GetSafeNormal2D()
				: -BestHit.HitResult.ImpactNormal.GetSafeNormal2D();
			const double CurrentServerTime = TargetActor->GetWorld() ? TargetActor->GetWorld()->GetTimeSeconds() : 0.0;
			const double GuardStartTime = TargetCombat ? TargetCombat->GetGuardStartTimeSeconds() : CurrentServerTime;
			const float TargetRTT = TargetCombat ? TargetCombat->GetAuthoritativeRTT() : 0.0f;

			ICCB_CombatResourceProvider* TargetResourceProvider = nullptr;
			if (TargetCombat)
			{
				TargetResourceProvider = FCCB_PortResolver::ResolveResourceProvider(TargetCombat->ResolveResourceProviderObject());
			}
			if (!TargetResourceProvider)
			{
				TargetResourceProvider = FCCB_PortResolver::ResolveResourceProvider(TargetActor);
			}

			// Do not fabricate free stamina when no resource provider is present.
			const float CurrentStamina = TargetResourceProvider
				? FMath::Max(TargetResourceProvider->GetResourceAmount(CCB_Tags::Resource_Stamina), 0.0f)
				: 0.0f;

			const FCCB_DefenseOutput DefenseOut = FCCB_DefenseSolver::EvaluateDefense(
				DefenderFacing2D,
				DirectionToAttacker2D,
				BestHit.HitRegionTag,
				EffectiveGuard,
				ConsolidatedBaseDamage,
				CurrentStamina,
				GuardStartTime,
				CurrentServerTime,
				TargetRTT,
				bIsProjectileOrRanged);

			if (DefenseOut.Result == ECCB_DefenseResult::Blocked || DefenseOut.Result == ECCB_DefenseResult::Parried)
			{
				bTargetArmorHit = true;
				ConsolidatedBaseDamage = DefenseOut.FinalDamage;
				if (DefenseOut.Result == ECCB_DefenseResult::Parried)
				{
					ConsolidatedPoiseDamage = 0.0f;
				}
				else if (DefenseOut.Result == ECCB_DefenseResult::Blocked && EffectiveGuard)
				{
					ConsolidatedPoiseDamage *= (1.0f - FMath::Clamp(EffectiveGuard->DamageMitigationRatio, 0.0f, 1.0f));
				}
				if (DefenseOut.StaminaConsumed > 0.0f && TargetResourceProvider)
				{
					TargetResourceProvider->CommitCost(CCB_Tags::Resource_Stamina, DefenseOut.StaminaConsumed);
				}
				if (DefenseOut.bTriggerStaggerOnAttacker && Context.InstigatorActor)
				{
					if (ICCB_HitReactionReceiver* AttackerReaction = FCCB_PortResolver::ResolveHitReactionReceiver(Context.InstigatorActor))
					{
						FCCB_HitReactionRequest ReactReq;
						ReactReq.Type = ECCB_HitReactionType::Stagger;
						ReactReq.Direction = -DirectionToAttacker2D;
						ReactReq.Magnitude = 1.0f;
						ReactReq.Duration = 0.5f;
						ReactReq.Instigator = TargetActor;
						AttackerReaction->RequestHitReaction(ReactReq);
					}
				}
				if (TargetCombat)
				{
					TargetCombat->MulticastPlayGuardFeedback(DefenseOut.Result == ECCB_DefenseResult::Parried, false);
				}
			}
			else if (DefenseOut.Result == ECCB_DefenseResult::GuardBroken)
			{
				bTargetArmorHit = true;
				bTargetShieldBroken = true;
				ConsolidatedBaseDamage = DefenseOut.FinalDamage;
				if (DefenseOut.StaminaConsumed > 0.0f && TargetResourceProvider)
				{
					TargetResourceProvider->CommitCost(CCB_Tags::Resource_Stamina, DefenseOut.StaminaConsumed);
				}
				if (TargetCombat)
				{
					TargetCombat->SetGuarding(false);
					TargetCombat->MulticastPlayGuardFeedback(false, true);
				}
				if (ICCB_HitReactionReceiver* DefenderReaction = FCCB_PortResolver::ResolveHitReactionReceiver(TargetActor))
				{
					FCCB_HitReactionRequest BrokenReq;
					BrokenReq.Type = ECCB_HitReactionType::Stagger;
					BrokenReq.Direction = DirectionToAttacker2D;
					BrokenReq.Magnitude = 1.0f;
					BrokenReq.Duration = 1.5f;
					BrokenReq.Instigator = Context.InstigatorActor;
					DefenderReaction->RequestHitReaction(BrokenReq);
				}
			}
		}

		FCCB_DamagePacket Packet;
		Packet.Amount = ConsolidatedBaseDamage;
		Packet.DamageTypeTag = Context.AttackDefinition->DamageTypeTag;
		Packet.ZoneTag = BestHit.HitRegionTag;
		Packet.DamageTags = CombinedDamageTags;
		Packet.Instigator = Context.InstigatorActor;
		Packet.Causer = Context.AttackDefinition;
		Packet.HitCountInPacket = TargetHits.Num();
		Packet.bHeadshotAny = bHeadshotAny;
		Packet.RepresentativeHit.Location = BestHit.HitResult.Location;
		Packet.RepresentativeHit.ImpactPoint = BestHit.HitResult.ImpactPoint;
		Packet.RepresentativeHit.Normal = BestHit.HitResult.Normal;
		Packet.RepresentativeHit.ImpactNormal = BestHit.HitResult.ImpactNormal;
		Packet.RepresentativeHit.BoneName = BestHit.HitResult.BoneName;
		Packet.RepresentativeHit.Distance = BestHit.HitResult.Distance;
		Packet.PayloadTags = CombinedPayloadTags;
		Packet.bRegionMultiplierAlreadyApplied = bUseHitRegionMultiplier;

		bool bAppliedToCurrentTarget = false;
		float ActualDamageDealt = 0.0f;
		bool bTargetKilled = false;
		bool bTargetCritical = bHeadshotAny;
		ICCB_DamageReceiver* DamageReceiver = FCCB_PortResolver::ResolveDamageReceiver(TargetActor);
		CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][DirectDamage] TargetActor=%s, ConsolidatedBaseDamage=%f, ResolvedReceiver=%s"),
			*TargetActor->GetName(), ConsolidatedBaseDamage, DamageReceiver ? TEXT("Valid") : TEXT("Null"));
		if (DamageReceiver)
		{
			FCCB_DamageResult DmgResult = DamageReceiver->ReceiveDamage(Packet);
			CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][DirectDamage] DamageReceiver->ReceiveDamage returned: bApplied=%d, ActualDamage=%f"),
				DmgResult.bApplied, DmgResult.ActualDamage);
			if (DmgResult.bApplied)
			{
				bAppliedToCurrentTarget = true;
				bAppliedAnyEffect = true;
				ActualDamageDealt = DmgResult.ActualDamage;
				InOutResult.TotalHealthDamage += DmgResult.ActualDamage;
				InOutResult.TotalPoiseDamage += ConsolidatedPoiseDamage;
				bTargetKilled = DmgResult.bKilled;
				bTargetCritical = bTargetCritical || DmgResult.bCritical;
				bTargetArmorHit = bTargetArmorHit || DmgResult.bArmorHit;
				bTargetShieldBroken = bTargetShieldBroken || DmgResult.bShieldBroken;
			}
		}
		else if (TargetActor->CanBeDamaged())
		{
			// Standard fallback point damage: pass incoming hit direction (not outward surface normal).
			FVector HitFromDirection = Context.bHasResolvedShotDirection
				? FVector(Context.ResolvedShotDirection).GetSafeNormal()
				: -BestHit.HitResult.ImpactNormal.GetSafeNormal();
			if (HitFromDirection.IsNearlyZero())
			{
				HitFromDirection = (TargetActor->GetActorLocation() - Context.InstigatorActor->GetActorLocation()).GetSafeNormal();
			}
			const float AppliedPointDamage = UGameplayStatics::ApplyPointDamage(
				TargetActor, ConsolidatedBaseDamage, HitFromDirection,
				BestHit.HitResult, Context.InstigatorActor->GetInstigatorController(),
				Context.InstigatorActor, nullptr);
			if (AppliedPointDamage > 0.0f || ConsolidatedBaseDamage <= 0.0f)
			{
				bAppliedToCurrentTarget = true;
				bAppliedAnyEffect = true;
				ActualDamageDealt = AppliedPointDamage;
				InOutResult.TotalHealthDamage += AppliedPointDamage;
				InOutResult.TotalPoiseDamage += ConsolidatedPoiseDamage;
				CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][DirectDamage] Applied point damage fallback: ActualDamage=%f"), ActualDamageDealt);
			}
		}

		if (!bAppliedToCurrentTarget) continue;

		InOutResult.bAnyCharacterHit = true;
		if (bTargetCritical) InOutResult.bAnyHeadshot = true;
		if (bTargetArmorHit) InOutResult.bAnyArmorHit = true;
		if (bTargetShieldBroken) InOutResult.bAnyShieldBroken = true;
		if (bTargetKilled) InOutResult.bAnyKilledTarget = true;
		for (FCCB_ValidatedHit& OutHit : InOutResult.ValidatedHits)
		{
			if (OutHit.TargetActor == TargetActor)
			{
				const bool bHitHead = CCB_Tags::IsHeadHitRegion(OutHit.HitRegionTag) || OutHit.HitRegionMultiplier > 1.2f;
				OutHit.bCriticalHit = bHitHead || bTargetCritical;
				OutHit.bArmorHit = bTargetArmorHit;
				OutHit.bShieldBroken = bTargetShieldBroken;
				OutHit.bKilledTarget = bTargetKilled;
			}
		}

		// Single authoritative caller of directional hit reaction on applied damage (XMOD-02).
		if (UCCB_HitReactionComponent* ReactionComponent = TargetActor->FindComponentByClass<UCCB_HitReactionComponent>())
		{
			const FVector DirectionToAttacker = Context.InstigatorActor
				? (Context.InstigatorActor->GetActorLocation() - TargetActor->GetActorLocation()).GetSafeNormal2D()
				: -BestHit.HitResult.ImpactNormal;
			ReactionComponent->HandleDirectionalCombatImpact(BestHit.HitResult, ActualDamageDealt, ConsolidatedPoiseDamage, DirectionToAttacker);
		}

		if (bNotifyImpactReceiver && TargetActor->GetClass()->ImplementsInterface(UCCB_ImpactReceiver::StaticClass()))
		{
			ICCB_ImpactReceiver::Execute_ReceiveCombatImpact(TargetActor, Context, BestHit, ActualDamageDealt, ConsolidatedPoiseDamage);
		}
	}

	return !bHadApplicationCandidate || bAppliedAnyEffect;
}

bool UCCB_ImpulseEffectModule::ApplyEffects_Implementation(
	const FCCB_AttackContext& Context, const TArray<FCCB_ValidatedHit>& Hits,
	FCCB_AttackResult& InOutResult, FText& OutFailureReason) const
{
	(void)InOutResult;
	OutFailureReason = FText::GetEmpty();
	if (!Context.InstigatorActor || !Context.InstigatorActor->HasAuthority())
	{
		return false;
	}
	for (const FCCB_ValidatedHit& Hit : Hits)
	{
		AActor* TargetActor = Hit.TargetActor;
		if (!IsValid(TargetActor))
		{
			continue;
		}
		FVector Direction = (TargetActor->GetActorLocation()
			- Context.InstigatorActor->GetActorLocation()).GetSafeNormal();
		Direction.Z = 0.0f;
		Direction = Direction.GetSafeNormal();
		const float DamageScale = FMath::Max(Hit.DamageScale, 0.0f);
		const FVector Impulse = Direction
			* FMath::Max(Strength, 0.0f) * DamageScale
			+ FVector::UpVector
			* FMath::Max(UpwardStrength, 0.0f) * DamageScale;

		if (ACharacter* Character = Cast<ACharacter>(TargetActor))
		{
			Character->LaunchCharacter(Impulse, true, true);
		}
		else if (UPrimitiveComponent* Primitive =
			Cast<UPrimitiveComponent>(Hit.HitResult.GetComponent()))
		{
			if (Primitive->IsSimulatingPhysics())
			{
				Primitive->AddImpulseAtLocation(
					Impulse, Hit.HitResult.ImpactPoint, Hit.HitResult.BoneName);
			}
		}
	}
	return true;
}

uint32 UCCB_CameraRecoilPresentationModule::CalculateShotSeed(
	const FCCB_AttackContext& Context, const FCCB_AttackResult& Result)
{
	FCCB_AttackContext SeedContext = Context;
	SeedContext.AuthoritativeShotSequence = Result.AuthoritativeShotSequence;
	SeedContext.ConsecutiveShotIndex = Result.ConsecutiveShotIndex;
	return CCB_BuiltinModules::MakeShotSeed(
		SeedContext, 0x85EBCA6Bu);
}

void UCCB_CameraRecoilPresentationModule::CalculateRecoilKick(
	const FCCB_AttackContext& Context, const FCCB_AttackResult& Result,
	float& OutPitchKick, float& OutYawKick) const
{
	const uint32 Seed = CalculateShotSeed(Context, Result);

	FCCB_RecoilModelConfiguration RecoilConfig;
	RecoilConfig.VerticalRecoilMinDegrees = VerticalRecoilMinDegrees;
	RecoilConfig.VerticalRecoilMaxDegrees = VerticalRecoilMaxDegrees;
	RecoilConfig.VerticalRecoilPerShotDegrees = VerticalRecoilPerShotDegrees;
	RecoilConfig.MaxVerticalRecoilDegrees = MaxVerticalRecoilDegrees;
	RecoilConfig.HorizontalRecoilMinDegrees = HorizontalRecoilMinDegrees;
	RecoilConfig.HorizontalRecoilMaxDegrees = HorizontalRecoilMaxDegrees;
	RecoilConfig.HorizontalRecoilBias = HorizontalRecoilBias;
	RecoilConfig.HorizontalRecoilPerShotDegrees = HorizontalRecoilPerShotDegrees;
	RecoilConfig.MaxHorizontalRecoilDegrees = MaxHorizontalRecoilDegrees;
	RecoilConfig.RandomPitchJitterDegrees = RandomPitchJitterDegrees;
	RecoilConfig.RandomYawJitterDegrees = RandomYawJitterDegrees;
	RecoilConfig.RecoilPatternCurve = RecoilPatternCurve;
	RecoilConfig.RecoilPattern = RecoilPattern;
	RecoilConfig.bAddProceduralJitterToPattern = bAddProceduralJitterToPattern;
	RecoilConfig.FirstShotScale = FirstShotScale;
	RecoilConfig.RecoilRandomness = RecoilRandomness;
	RecoilConfig.BurstClimbPerShot = BurstClimbPerShot;
	RecoilConfig.AimingMultiplier = AimingMultiplier;
	RecoilConfig.HipFireMultiplier = HipFireMultiplier;

	if (Context.WeaponDefinition)
	{
		const FCCB_WeaponHandlingConfiguration Handling = CCB_BuiltinModules::GetResolvedHandling(Context);
		RecoilConfig.RecoilControlMultiplier = Handling.RecoilControlMultiplier;
		RecoilConfig.RecoilStabilizationMultiplier = Handling.RecoilStabilizationMultiplier;
	}

	FCCB_RecoilState State;
	State.bIsAiming = Result.bWasAiming;

	CCB_ComputeRecoilStep(
		Result.ConsecutiveShotIndex,
		Seed,
		RecoilConfig,
		State,
		OutPitchKick,
		OutYawKick);
}

void UCCB_CameraRecoilPresentationModule::PlayPresentation_Implementation(
	const FCCB_AttackContext& Context, const FCCB_AttackResult& Result) const
{
	APawn* Pawn = Cast<APawn>(Context.InstigatorActor);
	if (!Result.IsSuccess() || !Pawn || !Pawn->IsLocallyControlled())
	{
		return;
	}

	UCCB_CombatComponent* CombatComponent =
		Pawn->FindComponentByClass<UCCB_CombatComponent>();
	if (!CombatComponent)
	{
		return;
	}

	float ScaledPitchKick = 0.0f;
	float ScaledYawKick = 0.0f;
	CalculateRecoilKick(Context, Result, ScaledPitchKick, ScaledYawKick);

	const FCCB_WeaponHandlingConfiguration Handling = CCB_BuiltinModules::GetResolvedHandling(Context);

	const float ViewScale = FMath::Clamp(Handling.ViewKickToGunKickRatio, 0.0f, 2.0f);
	const float GunKickScale = FMath::Max(Handling.GunKickMultiplier, 0.0f);

	CombatComponent->SetUserRecoilCompensation(bCompensatePitchUserPull, bCompensateYawUserPull);
	const bool bEffectiveRecover = bRecoverViewRotation;
	CombatComponent->ApplyLocalViewRecoil(
		ScaledPitchKick * ViewScale,
		ScaledYawKick * ViewScale,
		bEffectiveRecover,
		FMath::Max(RecoveryDelaySeconds, 0.0f),
		FMath::Max(RecoverySpeedDegreesPerSecond, 0.01f),
		FMath::Max(KickApplicationSpeed, 1.0f),
		FMath::Clamp(RecoveryPercentage, 0.0f, 1.0f));

	CombatComponent->ApplyLocalGunKick(GunKickScale, HorizontalRecoilBias);

	const float AimScale = Result.bWasAiming
		? FMath::Clamp(AimingMultiplier, 0.0f, 1.0f)
		: FMath::Max(HipFireMultiplier, 0.0f);

	UObject* FeedbackReceiver = nullptr;
	if (AController* Controller = Pawn->GetController())
	{
		if (Controller->GetClass()->ImplementsInterface(UCCB_CameraFeedbackReceiver::StaticClass()))
		{
			FeedbackReceiver = Controller;
		}
	}
	if (!FeedbackReceiver && Pawn->GetClass()->ImplementsInterface(UCCB_CameraFeedbackReceiver::StaticClass()))
	{
		FeedbackReceiver = Pawn;
	}
	if (!FeedbackReceiver)
	{
		TInlineComponentArray<UActorComponent*> PawnComps;
		Pawn->GetComponents(PawnComps);
		for (UActorComponent* Comp : PawnComps)
		{
			if (Comp && Comp->GetClass()->ImplementsInterface(UCCB_CameraFeedbackReceiver::StaticClass()))
			{
				FeedbackReceiver = Comp;
				break;
			}
		}
	}
	if (!FeedbackReceiver) return;

	const float EffectiveRollDeg = FMath::Max(CameraRollImpulseDegrees, 0.0f);
	const float EffectiveFovDeg = FMath::Max(CameraFieldOfViewImpulseDegrees, 0.0f);

	FCCB_CameraImpulseData Impulse;
	const float WeaponCameraScale = FMath::Clamp(Handling.CameraMotionMultiplier, 0.0f, 3.0f);
	Impulse.LocalTranslation = CameraTranslationImpulseCentimeters * AimScale * WeaponCameraScale;
	const float RollSign = !FMath::IsNearlyZero(ScaledYawKick, 1e-3f)
		? -FMath::Sign(ScaledYawKick)
		: ((Result.ConsecutiveShotIndex % 2 == 0) ? 1.0f : -1.0f);
	Impulse.LocalRotation = FRotator(
		ScaledPitchKick * FMath::Max(CameraPitchImpulseMultiplier, 0.0f) * WeaponCameraScale,
		ScaledYawKick * FMath::Max(CameraYawImpulseMultiplier, 0.0f) * WeaponCameraScale,
		RollSign * EffectiveRollDeg * AimScale * WeaponCameraScale);
	Impulse.FieldOfViewKickDegrees = EffectiveFovDeg * AimScale * WeaponCameraScale;
	Impulse.DurationSeconds = FMath::Clamp(CameraImpulseDurationSeconds, 0.01f, 1.0f);
	Impulse.FrequencyHz = FMath::Clamp(CameraImpulseFrequencyHz, 0.0f, 40.0f);
	Impulse.DampingRatio = FMath::Clamp(CameraImpulseDampingRatio, 0.0f, 1.0f);
	ICCB_CameraFeedbackReceiver::Execute_ReceiveCombatCameraImpulse(FeedbackReceiver, Impulse);
}

void UCCB_MontagePresentationModule::PlayPresentation_Implementation(
	const FCCB_AttackContext& Context, const FCCB_AttackResult& Result) const
{
	if (!Result.IsSuccess() || !Context.InstigatorActor || Montage.IsNull()) return;
	const UWorld* World = Context.InstigatorActor->GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	USkeletalMeshComponent* Mesh = CCB_ResolveVisualSkeletalMesh(Context.InstigatorActor);
	UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	UAnimMontage* LoadedMontage = Montage.Get();
	if (!LoadedMontage && !Montage.IsNull()) LoadedMontage = Montage.LoadSynchronous();
	if (!AnimInstance || !LoadedMontage) return;

	AnimInstance->Montage_Play(LoadedMontage, FMath::Max(PlayRate, 0.01f));
	const FName EffectiveSection = !Context.OverrideMontageSection.IsNone()
		? Context.OverrideMontageSection
		: StartSection;
	if (!EffectiveSection.IsNone())
	{
		AnimInstance->Montage_JumpToSection(EffectiveSection, LoadedMontage);
	}
}

void UCCB_MontagePresentationModule::GatherPreloadAssets(
	TArray<FSoftObjectPath>& OutAssets) const
{
	if (!Montage.IsNull())
	{
		OutAssets.AddUnique(Montage.ToSoftObjectPath());
	}
}

namespace
{
	bool ResolvePresentationTransform(const FCCB_AttackContext& Context,
		const FCCB_AttackResult& Result, ECCB_PresentationAnchor Anchor,
		FName ComponentTag, FName SocketName, FTransform& OutTransform)
	{
		if (Anchor == ECCB_PresentationAnchor::Impact)
		{
			if (!Result.bHasImpact)
			{
				return false;
			}
			const FVector Normal = FVector(Result.ImpactNormal).GetSafeNormal();
			OutTransform = FTransform(
				Normal.IsNearlyZero() ? FRotator::ZeroRotator : Normal.Rotation(),
				Result.ImpactLocation, FVector::OneVector);
			return true;
		}

		AActor* Instigator = Context.InstigatorActor;
		if (!Instigator)
		{
			return false;
		}
		if (Anchor == ECCB_PresentationAnchor::Muzzle)
		{
			TInlineComponentArray<USceneComponent*> SceneComponents(Instigator);
			for (const USceneComponent* SceneComponent : SceneComponents)
			{
				if (!SceneComponent
					|| (!ComponentTag.IsNone()
						&& !SceneComponent->ComponentHasTag(ComponentTag)))
				{
					continue;
				}
				if (!SocketName.IsNone()
					&& SceneComponent->DoesSocketExist(SocketName))
				{
					OutTransform = SceneComponent->GetSocketTransform(SocketName);
				}
				else
				{
					OutTransform = SceneComponent->GetComponentTransform();
				}
				return true;
			}
			const FVector Direction = FVector(Result.ShotDirection).GetSafeNormal();
			OutTransform = FTransform(
				Direction.IsNearlyZero() ? Instigator->GetActorRotation()
					: Direction.Rotation(),
				Result.ShotOrigin, FVector::OneVector);
			return true;
		}
		OutTransform = Instigator->GetActorTransform();
		return true;
	}

	void ConfigureNiagaraPresentation(UNiagaraComponent* Component,
		const FCCB_AttackResult& Result, const FVector& ImpactLocation,
		const FVector& ImpactNormal, float Scale)
	{
		if (!Component)
		{
			return;
		}
		Component->SetVariablePosition(TEXT("User.TraceStart"), Result.ShotOrigin);
		Component->SetVariablePosition(TEXT("User.TraceEnd"), ImpactLocation);
		Component->SetVariableVec3(TEXT("User.ImpactNormal"), ImpactNormal);
		Component->SetVariableFloat(TEXT("User.Scale"), Scale);
	}
}

void UCCB_SpatialSoundPresentationModule::PlayPresentation_Implementation(
	const FCCB_AttackContext& Context, const FCCB_AttackResult& Result) const
{
	UWorld* World = Context.InstigatorActor
		? Context.InstigatorActor->GetWorld()
		: nullptr;
	USoundBase* LoadedSound = Sound.Get();
	FTransform SpawnTransform;
	if (!Result.IsSuccess() || !World || World->GetNetMode() == NM_DedicatedServer
		|| !LoadedSound || !ResolvePresentationTransform(Context, Result, Anchor,
			MuzzleComponentTag, MuzzleSocketName, SpawnTransform))
	{
		return;
	}
	UGameplayStatics::PlaySoundAtLocation(Context.InstigatorActor, LoadedSound,
		SpawnTransform.GetLocation(), SpawnTransform.Rotator(),
		FMath::Max(VolumeMultiplier, 0.0f),
		FMath::Max(PitchMultiplier, 0.01f), 0.0f, nullptr, nullptr,
		Context.InstigatorActor);
}

void UCCB_SpatialSoundPresentationModule::GatherPreloadAssets(
	TArray<FSoftObjectPath>& OutAssets) const
{
	if (!Sound.IsNull())
	{
		OutAssets.AddUnique(Sound.ToSoftObjectPath());
	}
}

void UCCB_NiagaraPresentationModule::PlayPresentation_Implementation(
	const FCCB_AttackContext& Context, const FCCB_AttackResult& Result) const
{
	UWorld* World = Context.InstigatorActor
		? Context.InstigatorActor->GetWorld()
		: nullptr;
	UNiagaraSystem* LoadedSystem = System.Get();
	if (!Result.IsSuccess() || !World || World->GetNetMode() == NM_DedicatedServer
		|| !LoadedSystem)
	{
		return;
	}

	auto SpawnOne = [&](const FTransform& SpawnTransform,
		const FVector& ImpactLocation, const FVector& ImpactNormal)
	{
		const float SafeScale = FMath::Max(WorldScale, 0.01f);
		UNiagaraComponent* Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			Context.InstigatorActor, LoadedSystem, SpawnTransform.GetLocation(),
			SpawnTransform.Rotator(), FVector(SafeScale), true, true,
			ENCPoolMethod::AutoRelease, true);
		ConfigureNiagaraPresentation(Component, Result,
			ImpactLocation, ImpactNormal, SafeScale);
	};

	if (Anchor == ECCB_PresentationAnchor::Impact
		&& bSpawnForEveryValidatedHit && !Result.ValidatedHits.IsEmpty())
	{
		for (const FCCB_ValidatedHit& Hit : Result.ValidatedHits)
		{
			if (!Hit.HitResult.bBlockingHit
				|| Hit.HitResult.ImpactPoint.ContainsNaN())
			{
				continue;
			}
			const FVector Normal = Hit.HitResult.ImpactNormal.GetSafeNormal();
			const FTransform Transform(
				Normal.IsNearlyZero() ? FRotator::ZeroRotator : Normal.Rotation(),
				Hit.HitResult.ImpactPoint, FVector::OneVector);
			SpawnOne(Transform, Hit.HitResult.ImpactPoint, Normal);
		}
		return;
	}

	FTransform SpawnTransform;
	if (!ResolvePresentationTransform(Context, Result, Anchor,
		MuzzleComponentTag, MuzzleSocketName, SpawnTransform))
	{
		return;
	}
	const FVector TraceEnd = Result.bHasImpact
		? FVector(Result.ImpactLocation)
		: FVector(Result.ShotOrigin)
			+ FVector(Result.ShotDirection).GetSafeNormal() * 10000.0f;
	SpawnOne(SpawnTransform, TraceEnd, Result.ImpactNormal);
}

void UCCB_NiagaraPresentationModule::GatherPreloadAssets(
	TArray<FSoftObjectPath>& OutAssets) const
{
	if (!System.IsNull())
	{
		OutAssets.AddUnique(System.ToSoftObjectPath());
	}
}

#undef LOCTEXT_NAMESPACE
