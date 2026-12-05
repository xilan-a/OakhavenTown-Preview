#include "Components/CCB_CombatComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CCB_CombatFeelComponent.h"
#include "CoreCombat.h"
#include "Solvers/CCB_MeleeComboSolver.h"
#include "GameplayTagAssetInterface.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

#include "Types/CCB_CollisionChannels.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Data/CCB_AttackDefinition.h"
#include "Data/CCB_CombatRuleSet.h"
#include "Types/CCB_Tags.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Data/CCB_WeaponArchetype.h"
#include "Types/CCB_FireModeTypes.h"
#include "Components/Submodules/CCB_FireModeStateMachine.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "DrawDebugHelpers.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "Ports/CCB_ResourceProvider.h"
#include "Modules/CCB_AttackModules.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Net/UnrealNetwork.h"
#include "Camera/CameraComponent.h"
#include "Ports/CCB_PortResolver.h"
#include "Solvers/CCB_AttachmentRules.h"
#include "Solvers/CCB_StatResolver.h"
#include "Data/CCB_AttachmentDefinition.h"
#include "Data/CCB_FeelProfile.h"
#include "Data/CCB_GuardProfile.h"
#include "Solvers/CCB_SimulationLibrary.h"
#include "TimerManager.h"
#include "Solvers/CCB_SuppressionSolver.h"
#include "Solvers/CCB_NetworkHardeningSolver.h"
#include "Components/CCB_SuppressionComponent.h"
#include "Subsystems/CCB_RulesetSubsystem.h"
#include "Ports/CCB_PortC_Resource.h"

namespace
{
	bool AreValidationTolerancesEqual(const FCCB_ValidationTolerances& A, const FCCB_ValidationTolerances& B)
	{
		return FMath::IsNearlyEqual(A.BaseOriginToleranceCm, B.BaseOriginToleranceCm, 1e-4f)
			&& FMath::IsNearlyEqual(A.OriginLatencyMarginSeconds, B.OriginLatencyMarginSeconds, 1e-4f)
			&& FMath::IsNearlyEqual(A.AimAngleToleranceDegrees, B.AimAngleToleranceDegrees, 1e-4f)
			&& FMath::IsNearlyEqual(A.MaxRewindSeconds, B.MaxRewindSeconds, 1e-4f)
			&& FMath::IsNearlyEqual(A.FutureRequestToleranceSeconds, B.FutureRequestToleranceSeconds, 1e-4f);
	}

	bool TryGetWeaponResourceSnapshotFromObject(UObject* Provider, FCCB_WeaponResourceSnapshot& OutSnapshot)
	{
		if (!Provider) return false;
		if (Provider->GetClass()->ImplementsInterface(UCCB_ResourceProvider::StaticClass()))
		{
			return ICCB_ResourceProvider::Execute_GetWeaponResourceSnapshot(Provider, OutSnapshot);
		}
		if (FStructProperty* Prop = CastField<FStructProperty>(Provider->GetClass()->FindPropertyByName(TEXT("WeaponResourceSnapshot"))))
		{
			if (Prop->Struct == FCCB_WeaponResourceSnapshot::StaticStruct())
			{
				if (const FCCB_WeaponResourceSnapshot* SnapPtr = Prop->ContainerPtrToValuePtr<FCCB_WeaponResourceSnapshot>(Provider))
				{
					OutSnapshot = *SnapPtr;
					return true;
				}
			}
		}
		return false;
	}

	void PopulateShotPresentationMetadata(const FCCB_AttackRequest& Request,
		FCCB_AttackResult& InOutResult)
	{
		InOutResult.ShotOrigin = Request.AimOrigin;
		const FVector ShotDirection = FVector(Request.AimDirection).GetSafeNormal();
		InOutResult.ShotDirection = ShotDirection.IsNearlyZero()
			? FVector::ForwardVector
			: ShotDirection;
	}

	void PopulateImpactPresentationMetadata(const FHitResult& Hit,
		FCCB_AttackResult& InOutResult)
	{
		if (!Hit.bBlockingHit || Hit.ImpactPoint.ContainsNaN()) return;
		FVector ImpactNormal = Hit.ImpactNormal.GetSafeNormal();
		if (ImpactNormal.IsNearlyZero())
		{
			ImpactNormal = -FVector(InOutResult.ShotDirection).GetSafeNormal();
		}
		InOutResult.bHasImpact = true;
		InOutResult.ImpactLocation = Hit.ImpactPoint;
		InOutResult.ImpactNormal = ImpactNormal.IsNearlyZero()
			? FVector::UpVector
			: ImpactNormal;
	}

	void PopulateImpactPresentationMetadata(
		const TArray<FCCB_ValidatedHit>& Hits, FCCB_AttackResult& InOutResult)
	{
		for (const FCCB_ValidatedHit& Hit : Hits)
		{
			PopulateImpactPresentationMetadata(Hit.HitResult, InOutResult);
			if (InOutResult.bHasImpact) return;
		}
	}

	FCCB_AttackResult MakeFailure(const FCCB_AttackRequest& Request,
		ECCB_AttackResultCode Code,
		const FGameplayTag& FailureTag)
	{
		FCCB_AttackResult Result;
		Result.ClientSequence = Request.ClientSequence;
		Result.FireSessionId = Request.FireSessionId;
		Result.ShotIndexInSession = Request.ShotIndexInSession;
		Result.AimAlpha = 0.0f;
		PopulateShotPresentationMetadata(Request, Result);
		Result.ResultCode = Code;
		Result.FailureTag = FailureTag;
		return Result;
	}

	bool IsFiniteVector(const FVector& Vector)
	{
		return !Vector.ContainsNaN()
			&& FMath::IsFinite(Vector.X)
			&& FMath::IsFinite(Vector.Y)
			&& FMath::IsFinite(Vector.Z);
	}
}

UCCB_CombatComponent::UCCB_CombatComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	SetIsReplicatedByDefault(true);

	ValidationTolerances = UCCB_DeveloperSettings::GetActiveConfig().NetworkAndLagComp.ValidationTolerances;
	InitialValidationTolerances = ValidationTolerances;
}

const UCCB_CombatRuleSet* UCCB_CombatComponent::ResolveActiveCombatRuleSet() const
{
	if (CombatRuleSet) return CombatRuleSet.Get();
	if (const UWorld* World = GetWorld())
	{
		if (const UCCB_RulesetSubsystem* RulesetSubsystem = World->GetSubsystem<UCCB_RulesetSubsystem>())
		{
			return RulesetSubsystem->GetActiveRuleset();
		}
	}
	return nullptr;
}

FCCB_ValidationTolerances UCCB_CombatComponent::GetEffectiveValidationTolerances() const
{
	// CORE-18: 组件显式覆写（测试/调试/蓝图默认值修改）优先，其次 CombatRuleSet -> RulesetSubsystem -> DeveloperSettings
	if (bHasExplicitValidationTolerances || !AreValidationTolerancesEqual(ValidationTolerances, InitialValidationTolerances))
	{
		return ValidationTolerances;
	}
	if (CombatRuleSet) return CombatRuleSet->ValidationTolerances;
	if (const UWorld* World = GetWorld())
	{
		if (const UCCB_RulesetSubsystem* RulesetSubsystem = World->GetSubsystem<UCCB_RulesetSubsystem>())
		{
			return RulesetSubsystem->GetValidationTolerances();
		}
	}
	return UCCB_DeveloperSettings::GetActiveConfigForWorld(GetWorld()).NetworkAndLagComp.ValidationTolerances;
}

int32 UCCB_CombatComponent::GetRejectionCount(ECCB_ValidationRejectionReason Reason) const
{
	if (const int32* Found = RejectionCounts.Find(Reason)) return *Found;
	return 0;
}

void UCCB_CombatComponent::ResetRejectionCounts()
{
	RejectionCounts.Empty();
}

void UCCB_CombatComponent::RecordValidationRejection(ECCB_ValidationRejectionReason Reason, const FString& Detail)
{
	int32& Count = RejectionCounts.FindOrAdd(Reason, 0);
	Count++;
	UE_LOG(LogCoreCombat, Warning, TEXT("[CCB Validation Rejection] Reason=%s, Count=%d, Detail=%s"),
		*UEnum::GetValueAsString(Reason), Count, *Detail);
}

float UCCB_CombatComponent::GetAuthoritativeRTT() const
{
	if (SimulatedRTT >= 0.0f) return SimulatedRTT;
	// CORE-05: Listen Server 房主本地控制角色无网络往返
	if (HasAuthority() && IsOwnerLocallyControlled()) return 0.0f;

	if (const APawn* Pawn = Cast<APawn>(GetOwner()))
	{
		if (const APlayerController* PC = Cast<APlayerController>(Pawn->GetController()))
		{
			if (const APlayerState* PS = PC->PlayerState)
			{
				const float PingMs = PS->GetPingInMilliseconds();
				if (PingMs > 0.0f) return PingMs * 0.001f;
			}
		}
	}

	if (!HasAuthority())
	{
		const double SyncRTT = GetSmoothedClockSyncRTT();
		if (SyncRTT > 0.001) return static_cast<float>(SyncRTT);
	}

	return 0.1f;
}

const UCCB_AttachmentDefinition* UCCB_CombatComponent::ResolveAttachmentDefinition(
	const FPrimaryAssetId& AttachmentId) const
{
	if (!AttachmentId.IsValid()) return nullptr;
	// CORE-15: 真负缓存——解析失败的 ID 不再反复触发同步加载回退链
	if (FailedAttachmentIds.Contains(AttachmentId)) return nullptr;

	if (const TWeakObjectPtr<const UCCB_AttachmentDefinition>* Cached = AttachmentDefinitionCache.Find(AttachmentId))
	{
		if (const UCCB_AttachmentDefinition* Def = Cached->Get()) return Def;
	}

	const UCCB_AttachmentDefinition* AttachDef = Cast<UCCB_AttachmentDefinition>(
		UAssetManager::Get().GetPrimaryAssetObject(AttachmentId));
	if (!AttachDef)
	{
		const FSoftObjectPath AssetPath = UAssetManager::Get().GetPrimaryAssetPath(AttachmentId);
		if (AssetPath.IsValid())
		{
			AttachDef = Cast<UCCB_AttachmentDefinition>(
				UAssetManager::Get().GetStreamableManager().LoadSynchronous(AssetPath));
		}
	}
	if (!AttachDef)
	{
		AttachDef = FindObject<UCCB_AttachmentDefinition>(GetTransientPackage(), *AttachmentId.PrimaryAssetName.ToString());
	}
	if (!AttachDef)
	{
		AttachDef = FindFirstObject<UCCB_AttachmentDefinition>(*AttachmentId.PrimaryAssetName.ToString());
	}
	if (!AttachDef)
	{
		const FString FallbackPath = FString::Printf(TEXT("/CoreCombat/Data/Attachments/%s.%s"),
			*AttachmentId.PrimaryAssetName.ToString(), *AttachmentId.PrimaryAssetName.ToString());
		AttachDef = LoadObject<UCCB_AttachmentDefinition>(nullptr, *FallbackPath);
	}

	if (!AttachDef)
	{
		FailedAttachmentIds.Add(AttachmentId);
		return nullptr;
	}

	AttachmentDefinitionCache.Add(AttachmentId, AttachDef);
	return AttachDef;
}

const FCCB_WeaponHandlingConfiguration& UCCB_CombatComponent::GetResolvedHandlingConfiguration() const
{
	if (bResolvedHandlingDirty)
	{
		HandlingResolutionCounter++;
		if (AuthoritativeWeaponDefinition)
		{
			CachedResolvedHandling = AuthoritativeWeaponDefinition->GetResolvedHandlingConfiguration();
		}
		else if (LocalWeaponDefinition)
		{
			CachedResolvedHandling = LocalWeaponDefinition->GetResolvedHandlingConfiguration();
		}
		else
		{
			CachedResolvedHandling = FCCB_WeaponHandlingConfiguration();
		}

		// 报告一(2) / DEEP-08: 调用 FCCB_StatResolver 解析已装备配件的 StatModifiers 属性修正
		TArray<const UCCB_AttachmentDefinition*> EquippedAttachments;
		for (const FCCB_WeaponAttachmentState& AttachState : WeaponPublicState.Attachments)
		{
			if (!AttachState.AttachmentId.IsValid()) continue;
			if (const UCCB_AttachmentDefinition* AttachDef = ResolveAttachmentDefinition(AttachState.AttachmentId))
			{
				EquippedAttachments.Add(AttachDef);
			}
		}

		TArray<FCCB_StatModifier> Modifiers;
		if (EquippedAttachments.Num() > 0)
		{
			FCCB_AttachmentRules::CollectStatModifiers(EquippedAttachments, Modifiers);
		}

		// 报告一(2): 接入 Port A (ICCB_StatModifierSource) 解析角色身上的动态/装备属性修改
		if (AActor* OwnerActor = GetOwner())
		{
			if (ICCB_StatModifierSource* StatSource = FCCB_PortResolver::ResolveStatSource(OwnerActor))
			{
				FCCB_StatQuery Query;
				Query.SourceObject = const_cast<UCCB_CombatComponent*>(this);
				if (AuthoritativeWeaponDefinition) Query.ArchetypeTag = AuthoritativeWeaponDefinition->WeaponTag;
				StatSource->GatherModifiers(Query, Modifiers);
			}
		}

		if (Modifiers.Num() > 0)
		{
			const float AdsSpeedMult = FCCB_StatResolver::ResolveSingleStat(
				ECCB_StatKey::Handling_AdsSpeed, 1.0f, Modifiers);
			if (AdsSpeedMult > KINDA_SMALL_NUMBER)
			{
				CachedResolvedHandling.AimInSeconds = FMath::Max(0.01f, CachedResolvedHandling.AimInSeconds / AdsSpeedMult);
				CachedResolvedHandling.AimOutSeconds = FMath::Max(0.01f, CachedResolvedHandling.AimOutSeconds / AdsSpeedMult);
			}

			CachedResolvedHandling.AimedSpreadDegrees = FCCB_StatResolver::ResolveSingleStat(
				ECCB_StatKey::Spread_Ads, CachedResolvedHandling.AimedSpreadDegrees, Modifiers);
			CachedResolvedHandling.HipSpreadDegrees = FCCB_StatResolver::ResolveSingleStat(
				ECCB_StatKey::Spread_Hip, CachedResolvedHandling.HipSpreadDegrees, Modifiers);
			CachedResolvedHandling.MovementSpeedMultiplier = FCCB_StatResolver::ResolveSingleStat(
				ECCB_StatKey::Move_HipSpeedMult, CachedResolvedHandling.MovementSpeedMultiplier, Modifiers);
			CachedResolvedHandling.AimingMovementSpeedMultiplier = FCCB_StatResolver::ResolveSingleStat(
				ECCB_StatKey::Move_AdsSpeedMult, CachedResolvedHandling.AimingMovementSpeedMultiplier, Modifiers);

			const float ReloadSpeedMult = FCCB_StatResolver::ResolveSingleStat(
				ECCB_StatKey::Handling_ReloadSpeed, 1.0f, Modifiers);
			if (ReloadSpeedMult > KINDA_SMALL_NUMBER)
			{
				CachedResolvedHandling.TacticalReloadSeconds = FMath::Max(0.05f, CachedResolvedHandling.TacticalReloadSeconds / ReloadSpeedMult);
				CachedResolvedHandling.EmptyReloadSeconds = FMath::Max(0.05f, CachedResolvedHandling.EmptyReloadSeconds / ReloadSpeedMult);
			}
		}

		// 报告一(2): 接入 OpticData 瞄具放大倍率与目标视场角 FOV 覆盖
		for (const UCCB_AttachmentDefinition* AttachDef : EquippedAttachments)
		{
			if (!AttachDef) continue;
			if (AttachDef->SlotTag.MatchesTag(CCB_Tags::Attachment_Slot_Optic))
			{
				if (AttachDef->OpticData.TargetFieldOfViewDegrees > 0.0f)
				{
					CachedResolvedHandling.AimedFieldOfViewDegrees = AttachDef->OpticData.TargetFieldOfViewDegrees;
				}
				else if (AttachDef->OpticData.Magnification > 1.0f)
				{
					CachedResolvedHandling.AimedFieldOfViewDegrees = FMath::Clamp(
						CachedResolvedHandling.AimedFieldOfViewDegrees / AttachDef->OpticData.Magnification, 5.0f, 170.0f);
				}
			}
		}

		bResolvedHandlingDirty = false;
	}
	return CachedResolvedHandling;
}

void UCCB_CombatComponent::InvalidateResolvedHandling()
{
	bResolvedHandlingDirty = true;
}

namespace
{
	static ECCB_MeleeInputType CCB_ResolveMeleeInputType(FGameplayTag InputTag)
	{
		if (InputTag.MatchesTag(CCB_Tags::Input_Heavy) || InputTag.MatchesTag(CCB_Tags::Input_Secondary))
		{
			return ECCB_MeleeInputType::Heavy;
		}
		if (InputTag.MatchesTag(CCB_Tags::Input_Primary))
		{
			return ECCB_MeleeInputType::Light;
		}
		return ECCB_MeleeInputType::None;
	}
}

USkeletalMeshComponent* CCB_ResolveVisualSkeletalMesh(const AActor* Actor)
{
	if (!IsValid(Actor)) return nullptr;

	TInlineComponentArray<USkeletalMeshComponent*> SkeletalMeshes;
	Actor->GetComponents(SkeletalMeshes);
	for (USkeletalMeshComponent* SkelMesh : SkeletalMeshes)
	{
		if (IsValid(SkelMesh) && SkelMesh->ComponentHasTag(TEXT("CookerVisualMesh"))) return SkelMesh;
	}

	if (const ACharacter* Character = Cast<ACharacter>(Actor))
	{
		if (USkeletalMeshComponent* CharMesh = Character->GetMesh()) return CharMesh;
	}

	return Actor->FindComponentByClass<USkeletalMeshComponent>();
}

USkeletalMeshComponent* UCCB_CombatComponent::ResolveVisualSkeletalMesh(const AActor* Actor)
{
	return CCB_ResolveVisualSkeletalMesh(Actor);
}

ECCB_ReloadPresentationType UCCB_CombatComponent::ResolveReloadPresentationType(ECCB_ActionState ActionState)
{
	switch (ActionState)
	{
	case ECCB_ActionState::ReloadingTactical: return ECCB_ReloadPresentationType::Tactical;
	case ECCB_ActionState::ReloadingEmpty: return ECCB_ReloadPresentationType::Empty;
	case ECCB_ActionState::ReloadingStart: return ECCB_ReloadPresentationType::PerRoundStart;
	case ECCB_ActionState::ReloadingLoop: return ECCB_ReloadPresentationType::PerRoundInsert;
	case ECCB_ActionState::ReloadingEnd: return ECCB_ReloadPresentationType::PerRoundEnd;
	default: return ECCB_ReloadPresentationType::None;
	}
}

void UCCB_CombatComponent::ResetMeleeComboState()
{
	ComboRuntimeState.CurrentNodeId = NAME_None;
	ComboRuntimeState.ElapsedTime = 0.0f;
	ComboRuntimeState.BufferedInput = ECCB_MeleeInputType::None;
	ComboRuntimeState.bIsAttacking = false;
	ActiveComboInputTag = FGameplayTag::EmptyTag;
	ActiveComboFireSessionId = 0;
	ActiveComboStepIndex = 0;
}

UCCB_AttackDefinition* UCCB_CombatComponent::ResolveComboNodeAttackDefinition(
	const UCCB_WeaponDefinition* Weapon, const FCCB_MeleeComboNode& Node,
	FGameplayTag FallbackInputTag) const
{
	if (!Weapon) return nullptr;
	if (Node.AttackDefinition) return Node.AttackDefinition;
	if (Node.AttackTag.IsValid())
	{
		if (UCCB_AttackDefinition* ByTag = Weapon->FindAttackByTag(Node.AttackTag)) return ByTag;
	}
	const bool bAimingNow = GetOwner() && GetOwner()->HasAuthority() ? bServerAiming : AimStanceSubmodule.IsAiming();
	if (FallbackInputTag.IsValid())
	{
		if (UCCB_AttackDefinition* ByInput = Weapon->FindAttackForInputTagForAimState(FallbackInputTag, bAimingNow))
		{
			return ByInput;
		}
	}
	return Weapon->FindAttackForInputTagForAimState(CCB_Tags::Input_Primary, bAimingNow);
}

void UCCB_CombatComponent::PlayWeaponActionMontageLocal(ECCB_ActionState ActionState)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	const UCCB_WeaponDefinition* Weapon = GetWeaponDefinition();
	if (!Weapon) return;

	const TSoftObjectPtr<UAnimMontage>* SoftMontage = Weapon->ActionMontages.Find(ActionState);
	if (!SoftMontage || SoftMontage->IsNull()) return;

	UAnimMontage* Montage = SoftMontage->Get();
	if (!Montage) Montage = SoftMontage->LoadSynchronous();
	if (!Montage) return;

	USkeletalMeshComponent* VisualMesh = CCB_ResolveVisualSkeletalMesh(GetOwner());
	UAnimInstance* AnimInstance = VisualMesh ? VisualMesh->GetAnimInstance() : nullptr;
	if (!AnimInstance) return;

	AnimInstance->Montage_Play(Montage, 1.0f);
}

void UCCB_CombatComponent::UpdateGuardLoopMontage(bool bGuardingActive)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	const UCCB_WeaponDefinition* Weapon = GetWeaponDefinition();
	if (!Weapon || Weapon->GuardLoopMontage.IsNull()) return;

	USkeletalMeshComponent* VisualMesh = CCB_ResolveVisualSkeletalMesh(GetOwner());
	UAnimInstance* AnimInstance = VisualMesh ? VisualMesh->GetAnimInstance() : nullptr;
	if (!AnimInstance) return;

	UAnimMontage* GuardMontage = Weapon->GuardLoopMontage.Get();
	if (!GuardMontage && bGuardingActive) GuardMontage = Weapon->GuardLoopMontage.LoadSynchronous();
	if (!GuardMontage) return;

	if (bGuardingActive)
	{
		if (!AnimInstance->Montage_IsPlaying(GuardMontage)) AnimInstance->Montage_Play(GuardMontage, 1.0f);
	}
	else if (AnimInstance->Montage_IsPlaying(GuardMontage))
	{
		AnimInstance->Montage_Stop(0.15f, GuardMontage);
	}
}

void UCCB_CombatComponent::MulticastPlayWeaponActionMontage_Implementation(ECCB_ActionState ActionState)
{
	ActiveReloadPresentationType = ResolveReloadPresentationType(ActionState);
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	const AActor* Owner = GetOwner();
	if (Owner && !Owner->HasAuthority() && IsOwnerLocallyControlled()
		&& LastLocallyPredictedMontageState == ActionState)
	{
		LastLocallyPredictedMontageState = ECCB_ActionState::Idle;
		return;
	}
	LastLocallyPredictedMontageState = ECCB_ActionState::Idle;
	PlayWeaponActionMontageLocal(ActionState);
}

void UCCB_CombatComponent::MulticastPlayGuardFeedback_Implementation(bool bPerfectParry, bool bGuardBroken)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	const UCCB_WeaponDefinition* Weapon = GetWeaponDefinition();
	USkeletalMeshComponent* VisualMesh = CCB_ResolveVisualSkeletalMesh(GetOwner());
	UAnimInstance* AnimInstance = VisualMesh ? VisualMesh->GetAnimInstance() : nullptr;

	if (Weapon && AnimInstance)
	{
		const TSoftObjectPtr<UAnimMontage>& TargetSoftMontage =
			(bPerfectParry && !Weapon->ParryMontage.IsNull())
				? Weapon->ParryMontage
				: Weapon->BlockImpactMontage;

		if (!TargetSoftMontage.IsNull())
		{
			UAnimMontage* FeedbackMontage = TargetSoftMontage.Get();
			if (!FeedbackMontage) FeedbackMontage = TargetSoftMontage.LoadSynchronous();
			if (FeedbackMontage)
			{
				if (bGuardBroken && !Weapon->GuardLoopMontage.IsNull())
				{
					if (UAnimMontage* GuardLoop = Weapon->GuardLoopMontage.Get())
					{
						AnimInstance->Montage_Stop(0.1f, GuardLoop);
					}
				}
				AnimInstance->Montage_Play(FeedbackMontage, 1.0f);
			}
		}
	}

	if (AActor* OwnerActor = GetOwner())
	{
		if (UCCB_CombatFeelComponent* FeelComp = OwnerActor->FindComponentByClass<UCCB_CombatFeelComponent>())
		{
			FeelComp->NotifyGuardFeedback(bPerfectParry, bGuardBroken);
		}
	}
}

const UCCB_GuardProfile* UCCB_CombatComponent::GetActiveGuardProfile() const
{
	return DefaultGuardProfile.Get();
}

void UCCB_CombatComponent::SetGuarding(bool bNewGuarding)
{
	AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		if (bIsGuarding == bNewGuarding) return;
		const double Now = GetSynchronizedServerTimeSeconds();
		if (bNewGuarding)
		{
			if (WeaponActionState != ECCB_WeaponActionState::Ready || IsOwnerSprinting()) return;
			if (Now - LastGuardEndTimeSeconds < static_cast<double>(FMath::Max(MinGuardReRaiseIntervalSeconds, 0.0f))) return;
			ResetMeleeComboState();
			bIsGuarding = true;
			GuardStartTimeSeconds = Now;
		}
		else
		{
			bIsGuarding = false;
			LastGuardEndTimeSeconds = Now;
		}
		UpdateGuardLoopMontage(bIsGuarding);
		Owner->ForceNetUpdate();
		return;
	}

	if (bIsGuarding == bNewGuarding) return;
	if (bNewGuarding) ResetMeleeComboState();
	bIsGuarding = bNewGuarding;
	if (bNewGuarding) GuardStartTimeSeconds = GetSynchronizedServerTimeSeconds();
	UpdateGuardLoopMontage(bIsGuarding);
	ServerSetGuarding(bNewGuarding);
}

void UCCB_CombatComponent::ServerSetGuarding_Implementation(bool bNewGuarding)
{
	SetGuarding(bNewGuarding);
	if (bIsGuarding != bNewGuarding)
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::ActionRestricted,
			TEXT("Guard toggle rejected by server cooldown or action state"));
		ClientSyncGuardAndBipodState(bIsGuarding, bIsBipodDeployed);
	}
}

void UCCB_CombatComponent::OnRep_IsGuarding()
{
	if (bIsGuarding) GuardStartTimeSeconds = GetSynchronizedServerTimeSeconds();
	UpdateGuardLoopMontage(bIsGuarding);
}

bool UCCB_CombatComponent::ValidateServerBipodDeploy() const
{
	if (!AuthoritativeWeaponDefinition || WeaponActionState != ECCB_WeaponActionState::Ready || IsOwnerSprinting()) return false;

	const AActor* Owner = GetOwner();
	if (!Owner) return false;

	if (const ACharacter* Char = Cast<ACharacter>(Owner))
	{
		if (const UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement(); MoveComp && MoveComp->IsFalling()) return false;
		if (Char->bIsCrouched) return true;

		if (UWorld* World = GetWorld())
		{
			const FVector BaseLoc = Char->GetActorLocation();
			const FVector Fwd = Char->GetActorForwardVector();
			const float CapsuleHalfHeight = Char->GetCapsuleComponent()
				? Char->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()
				: 88.0f;
			const float FeetZ = BaseLoc.Z - CapsuleHalfHeight;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(CCBServerBipodValidate), false, Owner);

			const float ProbeDistances[] = { 65.0f, 95.0f, 125.0f };
			for (float Dist : ProbeDistances)
			{
				const FVector Start = BaseLoc + Fwd * Dist + FVector(0.0f, 0.0f, 55.0f);
				const FVector End = BaseLoc + Fwd * Dist - FVector(0.0f, 0.0f, CapsuleHalfHeight + 10.0f);
				FHitResult Hit;
				if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldStatic, Params) && Hit.bBlockingHit)
				{
					const float SurfaceHeight = Hit.ImpactPoint.Z - FeetZ;
					if (SurfaceHeight >= 25.0f && SurfaceHeight <= 155.0f && Hit.ImpactNormal.Z > 0.5f) return true;
				}
			}
		}
		return false;
	}

	return true;
}

void UCCB_CombatComponent::SetBipodDeployed(bool bNewDeployed)
{
	AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		if (bNewDeployed && !ValidateServerBipodDeploy()) return;
		if (bIsBipodDeployed == bNewDeployed) return;
		bIsBipodDeployed = bNewDeployed;
		Owner->ForceNetUpdate();
		return;
	}

	if (bIsBipodDeployed == bNewDeployed) return;
	bIsBipodDeployed = bNewDeployed;
	ServerSetBipodDeployed(bNewDeployed);
}

void UCCB_CombatComponent::ServerSetBipodDeployed_Implementation(bool bNewDeployed)
{
	if (bNewDeployed && !ValidateServerBipodDeploy())
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::ActionRestricted,
			TEXT("Bipod deployment rejected: weapon/stance/cover conditions not met on server"));
		ClientSyncGuardAndBipodState(bIsGuarding, bIsBipodDeployed);
		return;
	}
	if (bIsBipodDeployed != bNewDeployed)
	{
		bIsBipodDeployed = bNewDeployed;
		if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();
	}
}

void UCCB_CombatComponent::OnRep_IsBipodDeployed()
{
}

void UCCB_CombatComponent::ClientSyncGuardAndBipodState_Implementation(bool bAuthoritativeGuarding, bool bAuthoritativeBipod)
{
	if (HasAuthority()) return;
	bIsGuarding = bAuthoritativeGuarding;
	bIsBipodDeployed = bAuthoritativeBipod;
	UpdateGuardLoopMontage(bIsGuarding);
}

void UCCB_CombatComponent::BeginPlay()
{
	Super::BeginPlay();
	ConfigureCombatCollision();

	const AActor* Owner = GetOwner();
	if (Owner && Owner->GetLocalRole() == ROLE_SimulatedProxy)
	{
		SetComponentTickEnabled(false);
		return;
	}

	PrimaryComponentTick.SetTickFunctionEnable(true);
	if (Owner && Owner->HasAuthority())
	{
		ServerAimTransitionStartTimeSeconds =
			GetSynchronizedServerTimeSeconds();
		ServerAimTransitionStartAlpha = 0.0f;
	}
}

void UCCB_CombatComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	UWorld* World = GetWorld();
	if (World && World->GetNetMode() != NM_DedicatedServer && IsOwnerLocallyControlled())
	{
		uint8 PingId = 0;
		const double LocalTime = World->GetTimeSeconds();
		if (!HasAuthority() && ClockSync.ShouldSendPing(LocalTime, PingId))
		{
			CCB_FIRE_LOG(LogCoreCombat, TEXT("[ClockSync] Client sending Ping! PingId=%u, LocalTime=%.4f"), PingId, LocalTime);
			ServerSendClockSyncPing(PingId, LocalTime);
		}

		if (LocalHeldInputTag.IsValid() || FireControllerSubmodule.GetStateMachine().IsSessionActive())
		{
			const double SyncedNow = GetSynchronizedServerTimeSeconds();
			const int32 AvailableAmmo = GetPredictedAvailableAmmo();

			const bool bActionBlocked = (GetWeaponActionState() != ECCB_WeaponActionState::Ready) || IsOwnerSprinting();

			TArray<double> FiredShotTimes;
			if (FireControllerSubmodule.GetStateMachine().AdvanceTime(SyncedNow, AvailableAmmo, bActionBlocked, FiredShotTimes))
			{
				for (double ShotTime : FiredShotTimes)
				{
					EmitLocalPredictedShot(LocalHeldInputTag, ShotTime);
				}
			}
		}
	}

	// BUG-05 / CORE-20: 冲刺状态追踪与冷却统一收敛到 AimStanceSubmodule，确保 Dedicated Server 与客户端同步更新
	const bool bCurrentlySprinting = IsOwnerSprinting();
	const float SprintDelay = GetWeaponDefinition()
		? GetResolvedHandlingConfiguration().SprintToFireDelaySeconds
		: 0.0f;
	AimStanceSubmodule.SetOwnerSprinting(bCurrentlySprinting, SprintDelay);
	AimStanceSubmodule.TickSprintDecay(DeltaTime);
	if (HasAuthority() && bCurrentlySprinting && bIsGuarding) SetGuarding(false);

	// Feature 16 & 17 / CORE-04: Pure C++ ActionStateMachine tick driving commit points and state advance
	bool bAmmoCommitted = false;
	bool bActionFinished = false;
	ECCB_ActionState FinishedState = ECCB_ActionState::Idle;
	ECCB_ActionState CommittedState = ECCB_ActionState::Idle;
	const double CurrentServerTime = GetSynchronizedServerTimeSeconds();
	ActionStateMachine.Tick(CurrentServerTime, bAmmoCommitted, bActionFinished, &FinishedState, &CommittedState);

	if (HasAuthority())
	{
		if (bAmmoCommitted)
		{
			const int32 MaxRounds = (CommittedState == ECCB_ActionState::ReloadingLoop) ? 1 : -1;
			ExecuteCommitReload(MaxRounds);
		}

		if (bActionFinished)
		{
			AdvanceOrFinishAction(FinishedState, CurrentServerTime);
		}

		// 逐帧推进活跃的延迟近战攻击窗口（包括 Fallback 窗口与无通知的专用服务器）
		if (bPendingDeferredAttack && bAttackWindowOpen && LastAttackWindowStepFrame != GFrameCounter)
		{
			TickAttackWindow();
		}
	}

	// 推进近战连招状态机（双端：服务端权威派发下一段攻击，主控端本地预测衔接下一段表现）
	if (ComboRuntimeState.bIsAttacking)
	{
		const UCCB_WeaponDefinition* ActiveComboWeapon = HasAuthority()
			? AuthoritativeWeaponDefinition.Get()
			: GetWeaponDefinition();
		if (!ActiveComboWeapon || !ActiveComboWeapon->MeleeComboGraph.HasValidGraph())
		{
			ResetMeleeComboState();
		}
		else
		{
			FName NewNodeStarted = NAME_None;
			UCCB_MeleeComboSolver::StepCombo(
				ComboRuntimeState,
				ActiveComboWeapon->MeleeComboGraph.Nodes,
				ActiveComboWeapon->MeleeComboGraph.Edges,
				DeltaTime,
				NewNodeStarted);
			if (!NewNodeStarted.IsNone())
			{
				DispatchMeleeComboNodeTransition(NewNodeStarted);
			}
		}
	}

	APawn* Pawn = Cast<APawn>(GetOwner());
	AController* Controller = Pawn ? Pawn->GetController() : nullptr;

	// 视角旋转历史采样（服务器权威校验用）：在本地早退之前记录，
	// 专用服务器也能回放射击时刻的视角，避免高延迟甩枪被角度校验误拒。
	if (Controller)
	{
		RecordControlRotationSample(World ? World->GetTimeSeconds() : 0.0,
			Controller->GetControlRotation());
	}

	if (!World || World->GetNetMode() == NM_DedicatedServer || !Pawn
		|| !Pawn->IsLocallyControlled() || !Controller
		|| !Controller->IsLocalController())
	{
		AimStanceSubmodule.SetAimAlphaImmediate((!HasAuthority() && bServerAiming) ? 1.0f : 0.0f);
		ResetLocalRecoil();
		return;
	}

	const UCCB_WeaponDefinition* Weapon = GetWeaponDefinition();
	const bool bCanAimNow = AimStanceSubmodule.IsAiming() && Weapon && Weapon->AimConfiguration.bCanAim;
	if (!bCanAimNow && AimStanceSubmodule.IsAiming()) AimStanceSubmodule.SetAiming(false);

	const FCCB_WeaponHandlingConfiguration& Handling = GetResolvedHandlingConfiguration();
	const float AimTarget = bCanAimNow ? 1.0f : 0.0f;
	const float AimDuration = AimTarget > AimStanceSubmodule.GetAimAlpha()
		? Handling.AimInSeconds
		: (Weapon ? Handling.AimOutSeconds : 0.0f);
	AimStanceSubmodule.TickAimAlphaConstant(DeltaTime, AimDuration);

	ViewKickSubmodule.SetUserRecoilCompensation(bCompensatePitchUserPull, bCompensateYawUserPull);
	ViewKickSubmodule.Tick(DeltaTime, Controller, LocalHeldInputTag.IsValid());

	// GunKick 兼容镜像：弹簧状态唯一源在 ViewKickSubmodule，同步到旧 BP 可读属性。
	ViewKickSubmodule.GetGunKickTransform(CurrentGunKickTranslation, CurrentGunKickRotation);
}

void UCCB_CombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ServerSessionTimeoutTimer);
		World->GetTimerManager().ClearTimer(FallbackWindowBeginTimer);
		World->GetTimerManager().ClearTimer(FallbackWindowEndTimer);
		World->GetTimerManager().ClearTimer(LocalReloadFallbackTimer);
	}
	ActionStateMachine.ForceReset();
	PredictionLedgerSubmodule.Clear();
	FailedAttachmentIds.Reset();
	ControlRotationHead = 0;
	ControlRotationCount = 0;
	ClearHeldAttackState();
	ClearPendingDeferredAttack();
	ResetMeleeComboState();
	UpdateGuardLoopMontage(false);
	if (PresentationPreloadHandle.IsValid())
	{
		PresentationPreloadHandle->ReleaseHandle();
		PresentationPreloadHandle.Reset();
	}
	ResetLocalRecoil();
	Super::EndPlay(EndPlayReason);
}

void UCCB_CombatComponent::ApplyLocalViewRecoil(float PitchUpDegrees,
	float YawDegrees, bool bRecoverViewRotation, float RecoveryDelaySeconds,
	float RecoverySpeedDegreesPerSecond, float InKickApplicationSpeed,
	float RecoveryPercentage)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	AController* Controller = Pawn ? Pawn->GetController() : nullptr;
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !Pawn
		|| !Pawn->IsLocallyControlled() || !Controller
		|| !Controller->IsLocalController()) return;
	if (!bRecoverViewRotation) ResetLocalRecoil();

	const float BipodPitchScale = bIsBipodDeployed ? 0.35f : 1.0f;
	const float BipodYawScale = bIsBipodDeployed ? 0.25f : 1.0f;
	const float PitchKick = FMath::Max(PitchUpDegrees * BipodPitchScale, 0.0f);
	const float EffectiveYawKick = YawDegrees * BipodYawScale;
	if (FMath::IsNearlyZero(PitchKick) && FMath::IsNearlyZero(EffectiveYawKick)) return;

	ViewKickSubmodule.ApplyLocalViewRecoil(PitchKick, EffectiveYawKick, bRecoverViewRotation,
		RecoveryDelaySeconds, RecoverySpeedDegreesPerSecond, InKickApplicationSpeed, RecoveryPercentage);
	SetComponentTickEnabled(true);
}

void UCCB_CombatComponent::ApplyLocalGunKick(float StrengthMultiplier, float HorizontalBias)
{
	if (!GetWeaponDefinition()) return;
	const FCCB_WeaponHandlingConfiguration& Handling = GetResolvedHandlingConfiguration();

	const float BipodScale = bIsBipodDeployed ? 0.35f : 1.0f;
	const float SafeScale = FMath::Max(Handling.GunKickMultiplier * StrengthMultiplier * BipodScale, 0.0f);
	if (FMath::IsNearlyZero(SafeScale)) return;

	const FVector AddedTranslationImpulse = FVector(
		Handling.GunKickTranslationKick.X * SafeScale,
		Handling.GunKickHorizontalTranslationBias * HorizontalBias * SafeScale,
		Handling.GunKickTranslationKick.Z * SafeScale);

	const FRotator AddedRotationImpulse = FRotator(
		Handling.GunKickRotationKick.Pitch * SafeScale,
		Handling.GunKickHorizontalYawBias * HorizontalBias * SafeScale,
		Handling.GunKickHorizontalRollBias * HorizontalBias * SafeScale);

	ViewKickSubmodule.ConfigureSpring(Handling.GunKickSpringFrequency, Handling.GunKickDampingRatio);
	ViewKickSubmodule.ApplyLocalGunKick(AddedTranslationImpulse, AddedRotationImpulse);
	SetComponentTickEnabled(true);
}

void UCCB_CombatComponent::GetGunKickTransform(FVector& OutTranslation, FRotator& OutRotation) const
{
	// Strangler Fig 完成：GunKick 弹簧状态唯一源是 ViewKickSubmodule
	ViewKickSubmodule.GetGunKickTransform(OutTranslation, OutRotation);
}

bool UCCB_CombatComponent::IsOwnerSprinting() const
{
	AActor* OwnerActor = GetOwner();
	if (OwnerActor)
	{
		if (const IGameplayTagAssetInterface* TagInterface = Cast<IGameplayTagAssetInterface>(OwnerActor))
		{
			if (TagInterface->HasMatchingGameplayTag(CCB_Tags::State_Sprinting)) return true;
		}

		if (const ACharacter* Character = Cast<ACharacter>(OwnerActor))
		{
			if (const UCharacterMovementComponent* MoveComp = Character->GetCharacterMovement())
			{
				const float HorizontalSpeed = Character->GetVelocity().Size2D();
				if (HorizontalSpeed > MoveComp->MaxWalkSpeed + 15.0f) return true;
			}
		}
	}
	return AimStanceSubmodule.IsOwnerSprinting();
}

void UCCB_CombatComponent::SetOwnerSprinting(bool bNewSprinting)
{
	if (AimStanceSubmodule.IsOwnerSprinting() == bNewSprinting) return;
	const float SprintDelay = GetWeaponDefinition()
		? GetResolvedHandlingConfiguration().SprintToFireDelaySeconds
		: 0.0f;
	AimStanceSubmodule.SetOwnerSprinting(bNewSprinting, SprintDelay);
	if (HasAuthority() && bNewSprinting && bIsGuarding) SetGuarding(false);
}

float UCCB_CombatComponent::GetRemainingSprintToFireDelaySeconds() const
{
	if (!GetWeaponDefinition()) return 0.0f;
	const float Delay = GetResolvedHandlingConfiguration().SprintToFireDelaySeconds;
	if (Delay <= 0.0f) return 0.0f;

	if (IsOwnerSprinting()) return Delay;
	return FMath::Min(AimStanceSubmodule.GetRemainingSprintToFireDelaySeconds(), Delay);
}

void UCCB_CombatComponent::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UCCB_CombatComponent, AuthoritativeWeaponDefinition);
	DOREPLIFETIME(UCCB_CombatComponent, WeaponPublicState);
	DOREPLIFETIME(UCCB_CombatComponent, WeaponActionState);
	DOREPLIFETIME(UCCB_CombatComponent, bIsGuarding);
	DOREPLIFETIME(UCCB_CombatComponent, bIsBipodDeployed);
	DOREPLIFETIME_CONDITION(UCCB_CombatComponent, bServerAiming, COND_SkipOwner);
}

void UCCB_CombatComponent::OnRep_ServerAiming()
{
	if (!IsOwnerLocallyControlled())
	{
		AimStanceSubmodule.SetAiming(bServerAiming);
		AimStanceSubmodule.SetAimAlphaImmediate(bServerAiming ? 1.0f : 0.0f);
	}
}

void UCCB_CombatComponent::SetWeaponDefinition(
	UCCB_WeaponDefinition* NewWeaponDefinition)
{
	AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		if (AuthoritativeWeaponDefinition == NewWeaponDefinition) return;

		UCCB_WeaponDefinition* PreviousWeapon = AuthoritativeWeaponDefinition;
		if (PreviousWeapon && !NewWeaponDefinition
			&& PreviousWeapon->ActionMontages.Contains(ECCB_ActionState::Holstering))
		{
			MulticastPlayWeaponActionMontage(ECCB_ActionState::Holstering);
		}

		ClearHeldAttackState();
		ClearPendingDeferredAttack();
		ResetMeleeComboState();
		ActionStateMachine.ForceReset();
		ActiveReloadPresentationType = ECCB_ReloadPresentationType::None;
		SetWeaponActionStateAuthority(ECCB_WeaponActionState::Ready);
		bServerAiming = false;
		ServerAimTransitionStartTimeSeconds = GetSynchronizedServerTimeSeconds();
		ServerAimTransitionStartAlpha = 0.0f;
		AimStanceSubmodule.SetAiming(false);
		AimStanceSubmodule.SetAimAlphaImmediate(0.0f);
		if (bIsGuarding) SetGuarding(false);
		LastAuthoritativeShotWeapon.Reset();
		LastAuthoritativeShotAttackTag = FGameplayTag::EmptyTag;
		LastAuthoritativeShotTimeSeconds = -1.0;
		LastConsecutiveShotIndex = -1;
		LocalAccuracyBloomDegrees = 0.0f;
		AuthoritativeAccuracyBloomDegrees = 0.0f;
		LastLocalAccuracyShotTimeSeconds = -1.0;
		LastAuthoritativeAccuracyShotTimeSeconds = -1.0;
		LastLocalAccuracyModule.Reset();
		LastAuthoritativeAccuracyModule.Reset();
		AuthoritativeWeaponDefinition = NewWeaponDefinition;
		bIsBipodDeployed = false;
		CurrentFireModeTag = (AuthoritativeWeaponDefinition && AuthoritativeWeaponDefinition->Archetype)
			? AuthoritativeWeaponDefinition->Archetype->GetDefaultFireModeConfig().FireModeTag
			: FGameplayTag::EmptyTag;
		WeaponPublicState.Attachments.Reset();
		WeaponPublicState.CurrentFireModeTag = CurrentFireModeTag;
		WeaponPublicState.Revision = AuthoritativeWeaponDefinition ? AuthoritativeWeaponDefinition->WeaponRevision : 0;
		WeaponPublicState.DefinitionId = AuthoritativeWeaponDefinition ? AuthoritativeWeaponDefinition->GetPrimaryAssetId() : FPrimaryAssetId();
		ServerFireRateValidator.Initialize(600.0f, GetSynchronizedServerTimeSeconds());
		ServerFireModeValidator.Reset();
		InvalidateResolvedHandling();

		PredictionLedgerSubmodule.Clear();
		FCCB_AuthoritativeCombatState InitialState;
		InitialState.LastProcessedClientSequence = HighestServerProcessedClientSequence;
		InitialState.ConsecutiveShotIndex = -1;
		InitialState.AccuracyBloomDegrees = 0.0f;
		InitialState.LastShotServerTimeSeconds = -1.0;
		if (UObject* Provider = ResolveResourceProviderObject())
		{
			FCCB_WeaponResourceSnapshot Snapshot;
			if (TryGetWeaponResourceSnapshotFromObject(Provider, Snapshot))
			{
				InitialState.AuthoritativeMagazineRounds = Snapshot.bHasMagazine ? Snapshot.MagazineRounds : Snapshot.ReserveRounds;
				InitialState.AuthoritativeReserveRounds = Snapshot.ReserveRounds;
			}
		}
		PredictionLedgerSubmodule.SetAuthoritativeState(InitialState);
		FireControllerSubmodule.SetCurrentFireModeTag(GetCurrentFireModeTag());
		FireControllerSubmodule.GetStateMachine().SetConfig(GetCurrentFireModeConfig());
		Owner->ForceNetUpdate();
		OnRep_WeaponDefinition();
		if (NewWeaponDefinition && NewWeaponDefinition->ActionMontages.Contains(ECCB_ActionState::Equipping))
		{
			MulticastPlayWeaponActionMontage(ECCB_ActionState::Equipping);
		}
		return;
	}

	// CORE-03: 禁止客户端直接改写 Replicated 的 WeaponPublicState/Revision，
	// 仅在显式允许 bAllowClientAuthoritativeWeaponSwitch 时才更新本地表现覆盖。
	if (!bAllowClientAuthoritativeWeaponSwitch)
	{
		ServerSetWeaponDefinition(NewWeaponDefinition);
		return;
	}

	if (LocalWeaponDefinition != NewWeaponDefinition)
	{
		SetAiming(false);
		SetBipodDeployed(false);
		ResetMeleeComboState();
		AimStanceSubmodule.SetAimAlphaImmediate(0.0f);
		if (LocalHeldInputTag.IsValid()) AttackInputReleased(LocalHeldInputTag);
	}
	// 本地切枪使换弹预测失效
	RollbackLocalReloadPrediction();
	bHasLocalWeaponOverride = true;
	LocalWeaponDefinition = NewWeaponDefinition;
	InvalidateResolvedHandling();
	PreloadWeaponPresentationAssets(NewWeaponDefinition);
	OnWeaponChanged.Broadcast(NewWeaponDefinition);

	// 多人游戏网络同步：客户端向服务端权威同步武器更换请求
	ServerSetWeaponDefinition(NewWeaponDefinition);
}

UCCB_WeaponDefinition* UCCB_CombatComponent::GetWeaponDefinition() const
{
	const AActor* Owner = GetOwner();
	if (Owner && !Owner->HasAuthority() && bHasLocalWeaponOverride) return LocalWeaponDefinition;
	return AuthoritativeWeaponDefinition;
}

bool UCCB_CombatComponent::RequestSwitchFireMode(FGameplayTag NewFireModeTag)
{
	if (!NewFireModeTag.IsValid()) return false;
	const UCCB_WeaponDefinition* Def = GetWeaponDefinition();
	if (!Def || !Def->Archetype) return false;

	const UCCB_WeaponArchetype* Archetype = Def->Archetype;
	const bool bSupported = Archetype->SupportedFireModes.Contains(NewFireModeTag)
		|| Archetype->FindFireModeConfig(NewFireModeTag) != nullptr;
	if (!bSupported) return false;

	// CORE-03: 客户端绝不自增 Replicated 的 WeaponPublicState.Revision
	const AActor* Owner = GetOwner();
	if (Owner && !Owner->HasAuthority())
	{
		const bool bChangedMode = !GetCurrentFireModeTag().MatchesTagExact(NewFireModeTag);
		CurrentFireModeTag = NewFireModeTag;
		FireControllerSubmodule.SetCurrentFireModeTag(NewFireModeTag);
		FireControllerSubmodule.GetStateMachine().SetConfig(GetCurrentFireModeConfig());
		if (bChangedMode) OnFireModeSwitched.Broadcast(NewFireModeTag);
	}

	ServerSetFireMode(NewFireModeTag);
	return true;
}

FGameplayTag UCCB_CombatComponent::GetCurrentFireModeTag() const
{
	if (CurrentFireModeTag.IsValid()) return CurrentFireModeTag;
	if (WeaponPublicState.CurrentFireModeTag.IsValid()) return WeaponPublicState.CurrentFireModeTag;
	if (const UCCB_WeaponDefinition* Def = GetWeaponDefinition())
	{
		if (Def->Archetype) return Def->Archetype->GetDefaultFireModeConfig().FireModeTag;
	}
	return CCB_Tags::FireMode_Auto;
}

FCCB_FireModeConfig UCCB_CombatComponent::GetCurrentFireModeConfig() const
{
	if (const UCCB_WeaponDefinition* Def = GetWeaponDefinition())
	{
		if (Def->Archetype)
		{
			if (const FCCB_FireModeConfig* Found = Def->Archetype->FindFireModeConfig(GetCurrentFireModeTag()))
			{
				return *Found;
			}
			return Def->Archetype->GetDefaultFireModeConfig();
		}
	}

	FCCB_FireModeConfig DefaultAuto;
	DefaultAuto.FireModeTag = CCB_Tags::FireMode_Auto;
	DefaultAuto.ModeType = ECCB_FireModeType::Auto;
	DefaultAuto.RoundsPerMinute = 600.0f;
	return DefaultAuto;
}

float UCCB_CombatComponent::GetChargeProgress() const
{
	return FireControllerSubmodule.GetStateMachine().GetChargeProgress(GetSynchronizedServerTimeSeconds());
}

float UCCB_CombatComponent::GetSpinUpProgress() const
{
	return FireControllerSubmodule.GetStateMachine().GetSpinUpProgress(GetSynchronizedServerTimeSeconds());
}

int32 UCCB_CombatComponent::GetBurstShotsFiredInRound() const
{
	return FireControllerSubmodule.GetStateMachine().GetBurstShotsFiredInRound();
}

void UCCB_CombatComponent::ServerSetFireMode_Implementation(FGameplayTag NewFireModeTag)
{
	if (!AuthoritativeWeaponDefinition || !AuthoritativeWeaponDefinition->Archetype)
	{
		ClientSyncAuthoritativeWeaponState(WeaponPublicState, AuthoritativeWeaponDefinition);
		return;
	}
	const UCCB_WeaponArchetype* Archetype = AuthoritativeWeaponDefinition->Archetype;
	const bool bSupported = NewFireModeTag.IsValid() && (Archetype->SupportedFireModes.Contains(NewFireModeTag)
		|| Archetype->FindFireModeConfig(NewFireModeTag) != nullptr);
	if (!bSupported)
	{
		ClientSyncAuthoritativeWeaponState(WeaponPublicState, AuthoritativeWeaponDefinition);
		return;
	}

	const bool bChanged = !CurrentFireModeTag.MatchesTagExact(NewFireModeTag);
	CurrentFireModeTag = NewFireModeTag;
	WeaponPublicState.CurrentFireModeTag = NewFireModeTag;
	FireControllerSubmodule.SetCurrentFireModeTag(NewFireModeTag);
	FireControllerSubmodule.GetStateMachine().SetConfig(GetCurrentFireModeConfig());
	ServerFireModeValidator.Reset();
	if (bChanged)
	{
		// BUG-04: 仅递增组件实例版本号，禁止污染共享 DataAsset
		++WeaponPublicState.Revision;
		OnFireModeSwitched.Broadcast(NewFireModeTag);
	}
	if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();
}

void UCCB_CombatComponent::OnRep_WeaponPublicState(const FCCB_WeaponPublicState& PreviousState)
{
	if (WeaponPublicState.CurrentFireModeTag.IsValid()
		&& !CurrentFireModeTag.MatchesTagExact(WeaponPublicState.CurrentFireModeTag))
	{
		CurrentFireModeTag = WeaponPublicState.CurrentFireModeTag;
		FireControllerSubmodule.SetCurrentFireModeTag(CurrentFireModeTag);
		FireControllerSubmodule.GetStateMachine().SetConfig(GetCurrentFireModeConfig());
		OnFireModeSwitched.Broadcast(CurrentFireModeTag);
	}

	InvalidateResolvedHandling();

	for (const FCCB_WeaponAttachmentState& NewEntry : WeaponPublicState.Attachments)
	{
		FPrimaryAssetId PrevId;
		const bool bExisted = PreviousState.FindAttachment(NewEntry.SlotTag, PrevId);
		if (!bExisted || PrevId != NewEntry.AttachmentId)
		{
			OnAttachmentsChanged.Broadcast(NewEntry.SlotTag, NewEntry.AttachmentId);
		}
	}
	for (const FCCB_WeaponAttachmentState& OldEntry : PreviousState.Attachments)
	{
		FPrimaryAssetId NewId;
		if (!WeaponPublicState.FindAttachment(OldEntry.SlotTag, NewId))
		{
			OnAttachmentsChanged.Broadcast(OldEntry.SlotTag, FPrimaryAssetId());
		}
	}
}

void UCCB_CombatComponent::ClientSyncAuthoritativeWeaponState_Implementation(
	const FCCB_WeaponPublicState& AuthoritativeState,
	UCCB_WeaponDefinition* AuthoritativeWeapon)
{
	if (HasAuthority()) return;

	const FCCB_WeaponPublicState PreviousState = WeaponPublicState;
	WeaponPublicState = AuthoritativeState;
	bHasLocalWeaponOverride = false;

	if (LocalWeaponDefinition != AuthoritativeWeapon || AuthoritativeWeaponDefinition != AuthoritativeWeapon)
	{
		AuthoritativeWeaponDefinition = AuthoritativeWeapon;
		OnRep_WeaponDefinition();
	}
	OnRep_WeaponPublicState(PreviousState);
}

bool UCCB_CombatComponent::RequestSetAttachment(FGameplayTag SlotTag, FPrimaryAssetId AttachmentId)
{
	if (!GetWeaponDefinition()) return false;
	if (GetWeaponActionState() != ECCB_WeaponActionState::Ready) return false;

	// CORE-03: 禁止客户端直接改写 Replicated 的 WeaponPublicState/Revision，统一交由服务端权威变更与复制
	ServerSetAttachment(SlotTag, AttachmentId);
	return true;
}

void UCCB_CombatComponent::ServerSetWeaponDefinition_Implementation(UCCB_WeaponDefinition* NewWeaponDefinition)
{
	if (!NewWeaponDefinition)
	{
		ClientSyncAuthoritativeWeaponState(WeaponPublicState, AuthoritativeWeaponDefinition);
		return;
	}
	if (!bAllowClientAuthoritativeWeaponSwitch)
	{
		UE_LOG(LogCoreCombat, Warning, TEXT("[CCB Security] ServerSetWeaponDefinition rejected; bAllowClientAuthoritativeWeaponSwitch is disabled."));
		ClientSyncAuthoritativeWeaponState(WeaponPublicState, AuthoritativeWeaponDefinition);
		return;
	}
	SetWeaponDefinition(NewWeaponDefinition);
}

void UCCB_CombatComponent::ServerSetAttachment_Implementation(FGameplayTag SlotTag, FPrimaryAssetId AttachmentId)
{
	if (!AuthoritativeWeaponDefinition)
	{
		ClientSyncAuthoritativeWeaponState(WeaponPublicState, AuthoritativeWeaponDefinition);
		return;
	}

	// D16: Security check - only allow attachment changes in Ready / safe state
	if (WeaponActionState != ECCB_WeaponActionState::Ready)
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::ActionRestricted,
			FString::Printf(TEXT("Cannot change attachments while busy in action state: %d"), static_cast<int32>(WeaponActionState)));
		ClientSyncAuthoritativeWeaponState(WeaponPublicState, AuthoritativeWeaponDefinition);
		return;
	}

	// Clearing an attachment from slot (RemoveAttachment 内部已递增 Revision，勿重复自增)
	if (!AttachmentId.IsValid())
	{
		if (WeaponPublicState.RemoveAttachment(SlotTag))
		{
			InvalidateResolvedHandling();
			OnAttachmentsChanged.Broadcast(SlotTag, AttachmentId);
			if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();
		}
		else
		{
			ClientSyncAuthoritativeWeaponState(WeaponPublicState, AuthoritativeWeaponDefinition);
		}
		return;
	}

	// Resolve Attachment asset via AssetManager or synchronous fallback (cached)
	UCCB_AttachmentDefinition* AttachmentDef = const_cast<UCCB_AttachmentDefinition*>(
		ResolveAttachmentDefinition(AttachmentId));

	if (!AttachmentDef)
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::Other,
			FString::Printf(TEXT("Attachment asset '%s' could not be resolved"), *AttachmentId.ToString()));
		ClientSyncAuthoritativeWeaponState(WeaponPublicState, AuthoritativeWeaponDefinition);
		return;
	}

	// Collect currently equipped definitions
	TArray<const UCCB_AttachmentDefinition*> CurrentAttachDefs;
	for (const FCCB_WeaponAttachmentState& AttachState : WeaponPublicState.Attachments)
	{
		if (AttachState.AttachmentId.IsValid())
		{
			if (const UCCB_AttachmentDefinition* EquipDef = ResolveAttachmentDefinition(AttachState.AttachmentId))
			{
				CurrentAttachDefs.Add(EquipDef);
			}
		}
	}

	// Validate compatibility (R10 pure rules)
	FCCB_AttachmentCompatibilityResult Compat = FCCB_AttachmentRules::CheckCompatibility(
		AuthoritativeWeaponDefinition->Archetype,
		AttachmentDef,
		CurrentAttachDefs,
		SlotTag);

	if (!Compat.bCompatible)
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::AttachmentIncompatible, Compat.FailureReason);
		ClientSyncAuthoritativeWeaponState(WeaponPublicState, AuthoritativeWeaponDefinition);
		return;
	}

	// Apply attachment (AddOrReplaceAttachment 内部已递增 Revision，勿重复自增；达到槽位上限时拒绝)
	if (!WeaponPublicState.AddOrReplaceAttachment(SlotTag, AttachmentId))
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::Other,
			TEXT("Failed to add attachment: maximum attachment slot capacity reached"));
		ClientSyncAuthoritativeWeaponState(WeaponPublicState, AuthoritativeWeaponDefinition);
		return;
	}
	InvalidateResolvedHandling();
	OnAttachmentsChanged.Broadcast(SlotTag, AttachmentId);
	if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();
}


int32 UCCB_CombatComponent::GetAttachmentMagazineCapacityDelta() const
{
	int32 Delta = 0;
	for (const FCCB_WeaponAttachmentState& AttachState : WeaponPublicState.Attachments)
	{
		if (!AttachState.AttachmentId.IsValid()) continue;
		if (const UCCB_AttachmentDefinition* Def = ResolveAttachmentDefinition(AttachState.AttachmentId))
		{
			Delta += Def->MagazineData.MagazineCapacityDelta;
		}
	}
	return Delta;
}

bool UCCB_CombatComponent::IsMuzzleSuppressed() const
{
	for (const FCCB_WeaponAttachmentState& AttachState : WeaponPublicState.Attachments)
	{
		if (!AttachState.AttachmentId.IsValid()) continue;
		if (const UCCB_AttachmentDefinition* Def = ResolveAttachmentDefinition(AttachState.AttachmentId))
		{
			if (Def->MuzzleData.bIsSuppressed) return true;
		}
	}
	return false;
}

bool UCCB_CombatComponent::ShouldSuppressMuzzleFlash() const
{
	for (const FCCB_WeaponAttachmentState& AttachState : WeaponPublicState.Attachments)
	{
		if (!AttachState.AttachmentId.IsValid()) continue;
		if (const UCCB_AttachmentDefinition* Def = ResolveAttachmentDefinition(AttachState.AttachmentId))
		{
			if (Def->MuzzleData.bSuppressMuzzleFlash) return true;
		}
	}
	return false;
}

TArray<FString> UCCB_CombatComponent::GetAttachmentDisplaySummary() const
{
	TArray<FString> Lines;
	auto SlotLabel = [](const FGameplayTag& SlotTag) -> FString
	{
		if (SlotTag.MatchesTag(CCB_Tags::Attachment_Slot_Magazine)) return TEXT("弹匣");
		if (SlotTag.MatchesTag(CCB_Tags::Attachment_Slot_Optic)) return TEXT("瞄具");
		if (SlotTag.MatchesTag(CCB_Tags::Attachment_Slot_Muzzle)) return TEXT("枪口");
		if (SlotTag.MatchesTag(CCB_Tags::Attachment_Slot_Underbarrel)) return TEXT("下挂");
		return SlotTag.ToString();
	};
	for (const FCCB_WeaponAttachmentState& AttachState : WeaponPublicState.Attachments)
	{
		if (!AttachState.AttachmentId.IsValid())
		{
			Lines.Add(FString::Printf(TEXT("%s: ○ 无"), *SlotLabel(AttachState.SlotTag)));
			continue;
		}
		const UCCB_AttachmentDefinition* Def = ResolveAttachmentDefinition(AttachState.AttachmentId);
		if (!Def)
		{
			Lines.Add(FString::Printf(TEXT("%s: ?"), *SlotLabel(AttachState.SlotTag)));
			continue;
		}
		FString Detail;
		if (Def->MagazineData.MagazineCapacityDelta != 0)
		{
			Detail += FString::Printf(TEXT(" 弹匣%+d"), Def->MagazineData.MagazineCapacityDelta);
		}
		if (Def->OpticData.Magnification > 1.0f)
		{
			Detail += FString::Printf(TEXT(" %.1fx"), Def->OpticData.Magnification);
		}
		if (Def->MuzzleData.bIsSuppressed)
		{
			Detail += TEXT(" 消音");
		}
		Lines.Add(FString::Printf(TEXT("%s: ● %s%s"),
			*SlotLabel(AttachState.SlotTag), *Def->DisplayName.ToString(), *Detail));
	}
	return Lines;
}

void UCCB_CombatComponent::OnRep_WeaponDefinition()
{
	bHasLocalWeaponOverride = false;
	bLocalSessionStartSent = false;
	ResetMeleeComboState();
	ActiveReloadPresentationType = ECCB_ReloadPresentationType::None;
	LastLocallyPredictedMontageState = ECCB_ActionState::Idle;
	AimStanceSubmodule.SetAiming(false);
	AimStanceSubmodule.SetAimAlphaImmediate(0.0f);
	LocalWeaponDefinition = AuthoritativeWeaponDefinition;
	LocalAccuracyBloomDegrees = 0.0f;
	LastLocalAccuracyShotTimeSeconds = -1.0;
	LastLocalAccuracyModule.Reset();
	if (WeaponPublicState.CurrentFireModeTag.IsValid())
	{
		CurrentFireModeTag = WeaponPublicState.CurrentFireModeTag;
	}
	else if (AuthoritativeWeaponDefinition && AuthoritativeWeaponDefinition->Archetype)
	{
		CurrentFireModeTag = AuthoritativeWeaponDefinition->Archetype->GetDefaultFireModeConfig().FireModeTag;
	}
	else
	{
		CurrentFireModeTag = FGameplayTag::EmptyTag;
	}

	// 权威武器变化使本地换弹预测失效
	RollbackLocalReloadPrediction();
	InvalidateResolvedHandling();

	// CORE-02: 切枪保留当前单调序号基线，杜绝 >32768 发后 LastProcessedClientSequence=0 引发 U16 回绕永久拒收 ACK
	PredictionLedgerSubmodule.Clear();
	FCCB_AuthoritativeCombatState InitialState;
	InitialState.LastProcessedClientSequence = HasAuthority() ? HighestServerProcessedClientSequence : NextClientSequence;
	InitialState.ConsecutiveShotIndex = -1;
	InitialState.AccuracyBloomDegrees = 0.0f;
	InitialState.LastShotServerTimeSeconds = -1.0;
	if (UObject* Provider = ResolveResourceProviderObject())
	{
		FCCB_WeaponResourceSnapshot Snapshot;
		if (TryGetWeaponResourceSnapshotFromObject(Provider, Snapshot))
		{
			InitialState.AuthoritativeMagazineRounds = Snapshot.bHasMagazine ? Snapshot.MagazineRounds : Snapshot.ReserveRounds;
			InitialState.AuthoritativeReserveRounds = Snapshot.ReserveRounds;
		}
	}
	PredictionLedgerSubmodule.SetAuthoritativeState(InitialState);
	FireControllerSubmodule.SetCurrentFireModeTag(GetCurrentFireModeTag());
	FireControllerSubmodule.GetStateMachine().SetConfig(GetCurrentFireModeConfig());
	PreloadWeaponPresentationAssets(AuthoritativeWeaponDefinition);
	OnWeaponChanged.Broadcast(AuthoritativeWeaponDefinition);
}

void UCCB_CombatComponent::PreloadWeaponPresentationAssets(
	const UCCB_WeaponDefinition* WeaponDefinition)
{
	if (PresentationPreloadHandle.IsValid())
	{
		PresentationPreloadHandle->ReleaseHandle();
		PresentationPreloadHandle.Reset();
	}
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !WeaponDefinition) return;

	TArray<FSoftObjectPath> AssetsToLoad;
	auto AddSoftPath = [&AssetsToLoad](const auto& SoftPtr)
	{
		if (!SoftPtr.IsNull()) AssetsToLoad.AddUnique(SoftPtr.ToSoftObjectPath());
	};

	TSet<const UCCB_AttackDefinition*> VisitedAttacks;
	for (const FCCB_AttackBinding& Binding : WeaponDefinition->AttackBindings)
	{
		const UCCB_AttackDefinition* Attacks[] = {
			Binding.AttackDefinition.Get(), Binding.AimedAttackDefinition.Get() };
		for (const UCCB_AttackDefinition* Attack : Attacks)
		{
			if (!Attack || VisitedAttacks.Contains(Attack)) continue;
			VisitedAttacks.Add(Attack);
			if (const UCCB_ProjectileTargetingModule* Projectile =
				Cast<UCCB_ProjectileTargetingModule>(Attack->TargetingModule))
			{
				AddSoftPath(Projectile->ProjectileMesh);
			}
			for (const UCCB_PresentationModuleBase* Module : Attack->PresentationModules)
			{
				if (Module) Module->GatherPreloadAssets(AssetsToLoad);
			}
			for (const UCCB_PresentationModuleBase* Module : Attack->ImpactPresentationModules)
			{
				if (Module) Module->GatherPreloadAssets(AssetsToLoad);
			}
		}
	}

	// Preload weapon action / guard / parry / block montages and melee combo node attack assets
	for (const TPair<ECCB_ActionState, TSoftObjectPtr<UAnimMontage>>& Pair : WeaponDefinition->ActionMontages)
	{
		AddSoftPath(Pair.Value);
	}
	AddSoftPath(WeaponDefinition->GuardLoopMontage);
	AddSoftPath(WeaponDefinition->ParryMontage);
	AddSoftPath(WeaponDefinition->BlockImpactMontage);
	for (const FCCB_MeleeComboNode& Node : WeaponDefinition->MeleeComboGraph.Nodes)
	{
		const UCCB_AttackDefinition* ComboAttack = Node.AttackDefinition.Get();
		if (!ComboAttack || VisitedAttacks.Contains(ComboAttack)) continue;
		VisitedAttacks.Add(ComboAttack);
		for (const UCCB_PresentationModuleBase* Module : ComboAttack->PresentationModules)
		{
			if (Module) Module->GatherPreloadAssets(AssetsToLoad);
		}
		for (const UCCB_PresentationModuleBase* Module : ComboAttack->ImpactPresentationModules)
		{
			if (Module) Module->GatherPreloadAssets(AssetsToLoad);
		}
	}

	// XMOD-04: 补全 FeelProfile 全部软引用音频/Niagara/网格异步预加载，消除首枪同步加载卡顿
	if (const UCCB_FeelProfile* FeelProfile = WeaponDefinition->GetResolvedFeelProfile())
	{
		AddSoftPath(FeelProfile->TracerSettings.TracerVFX);
		AddSoftPath(FeelProfile->MuzzleSettings.MuzzleFlashVFX);
		AddSoftPath(FeelProfile->MuzzleSettings.SuppressedSmokeVFX);
		AddSoftPath(FeelProfile->MuzzleSettings.ShellMesh);

		const FCCB_WeaponAudioLayers& Audio = FeelProfile->AudioLayers;
		AddSoftPath(Audio.CloseFireSound);
		AddSoftPath(Audio.MechanicalLayerSound);
		AddSoftPath(Audio.DistantFireSound);
		AddSoftPath(Audio.TailSound);
		AddSoftPath(Audio.SilencedFireSound);
		AddSoftPath(Audio.DryFireSound);
		AddSoftPath(Audio.MagOutSound);
		AddSoftPath(Audio.MagInSound);
		AddSoftPath(Audio.BoltRackSound);
		AddSoftPath(Audio.ShellInsertSound);
		AddSoftPath(Audio.FireModeSwitchSound);
		AddSoftPath(Audio.AimInSound);
		AddSoftPath(Audio.AimOutSound);
		AddSoftPath(Audio.ShellBounceSound);
		AddSoftPath(Audio.BulletWhizSound);
		AddSoftPath(Audio.HitNormalSound);
		AddSoftPath(Audio.HitArmorSound);
		AddSoftPath(Audio.HitArmorBreakSound);
		AddSoftPath(Audio.HitHeadshotSound);
		AddSoftPath(Audio.HitKillConfirmSound);
	}

	if (!AssetsToLoad.IsEmpty())
	{
		PresentationPreloadHandle =
			UAssetManager::GetStreamableManager().RequestAsyncLoad(
				MoveTemp(AssetsToLoad));
	}
}

void UCCB_CombatComponent::OnRep_WeaponActionState(
	ECCB_WeaponActionState PreviousState)
{
	if (bHasLocalPredictedAction)
	{
		if (WeaponActionState == LocalPredictedActionState)
		{
			// 服务器确认了预测状态：表现早已开始，静默丢弃预测（不再广播，
			// 避免换弹 Montage 被重启），后续 Ready 由权威复制值驱动。
			bHasLocalPredictedAction = false;
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().ClearTimer(LocalReloadFallbackTimer);
			}
			return;
		}

		// 服务器给出与预测不同的状态（竞态进入 Cycling 等）：预测失效，
		// 丢弃并按权威状态正常广播。
		bHasLocalPredictedAction = false;
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(LocalReloadFallbackTimer);
		}
	}

	if (PreviousState != WeaponActionState)
	{
		OnWeaponActionStateChanged.Broadcast(WeaponActionState);
	}
}

void UCCB_CombatComponent::SetAiming(bool bNewAiming)
{
	const UCCB_WeaponDefinition* Weapon = GetWeaponDefinition();
	const bool bAcceptedAiming = bNewAiming && Weapon
		&& Weapon->AimConfiguration.bCanAim;
	if (AimStanceSubmodule.IsAiming() == bAcceptedAiming) return;

	if (LocalHeldInputTag.IsValid()) AttackInputReleased(LocalHeldInputTag);
	AimStanceSubmodule.SetAiming(bAcceptedAiming);
	SetComponentTickEnabled(true);

	AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		if (bServerAiming != bAcceptedAiming)
		{
			const double ServerTime = GetSynchronizedServerTimeSeconds();
			ServerAimTransitionStartAlpha = GetAuthoritativeAimAlpha(ServerTime);
			ServerAimTransitionStartTimeSeconds = ServerTime;
			ClearHeldAttackState();
			bServerAiming = bAcceptedAiming;
			Owner->ForceNetUpdate();
		}
	}
	else
	{
		ServerSetAiming(bAcceptedAiming);
	}
}

bool UCCB_CombatComponent::IsAiming() const
{
	const AActor* Owner = GetOwner();
	if (!Owner) return AimStanceSubmodule.IsAiming();
	if (Owner->HasAuthority()) return bServerAiming;
	if (IsOwnerLocallyControlled()) return AimStanceSubmodule.IsAiming();
	return bServerAiming;
}

float UCCB_CombatComponent::GetAimAlpha() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (Pawn && Pawn->IsLocallyControlled())
	{
		return FMath::Clamp(AimStanceSubmodule.GetAimAlpha(), 0.0f, 1.0f);
	}
	return IsAiming() ? 1.0f : 0.0f;
}

float UCCB_CombatComponent::GetCurrentAccuracyBloomDegrees() const
{
	const AActor* Owner = GetOwner();
	const bool bAuthority = Owner && Owner->HasAuthority();
	const UCCB_HitscanTargetingModule* Module = bAuthority
		? LastAuthoritativeAccuracyModule.Get()
		: LastLocalAccuracyModule.Get();
	const float CurrentBloom = bAuthority
		? AuthoritativeAccuracyBloomDegrees
		: LocalAccuracyBloomDegrees;
	const double LastShotTime = bAuthority
		? LastAuthoritativeAccuracyShotTimeSeconds
		: LastLocalAccuracyShotTimeSeconds;
	if (!Module || LastShotTime < 0.0) return FMath::Max(CurrentBloom, 0.0f);

	// CORE-02: 双端统一使用同步服务器时钟域，避免与对账写回的 LastShotServerTimeSeconds 时钟域错位
	const double CurrentTime = GetSynchronizedServerTimeSeconds();
	return Module->RecoverBloom(CurrentBloom,
		FMath::Max(CurrentTime - LastShotTime, 0.0));
}

float UCCB_CombatComponent::GetCurrentSpreadHalfAngleDegrees() const
{
	const UCCB_HitscanTargetingModule* Module = GetOwner()
		&& GetOwner()->HasAuthority()
		? LastAuthoritativeAccuracyModule.Get()
		: LastLocalAccuracyModule.Get();
	UCCB_WeaponDefinition* Weapon = GetWeaponDefinition();
	if (!Module && Weapon)
	{
		for (const FCCB_AttackBinding& Binding : Weapon->AttackBindings)
		{
			Module = Binding.AttackDefinition
				? Cast<UCCB_HitscanTargetingModule>(
					Binding.AttackDefinition->TargetingModule)
				: nullptr;
			if (Module) break;
		}
	}
	if (!Module) return 0.0f;

	FCCB_AttackContext Context;
	Context.InstigatorActor = GetOwner();
	Context.WeaponDefinition = Weapon;
	Context.bWasAiming = IsAiming();
	Context.AimAlpha = GetAimAlpha();
	Context.AccuracyBloomDegrees = GetCurrentAccuracyBloomDegrees();
	return Module->ResolveSpreadHalfAngleDegrees(Context);
}

void UCCB_CombatComponent::RequestReload()
{
	if (LocalHeldInputTag.IsValid()) AttackInputReleased(LocalHeldInputTag);
	AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		TryStartReload(false);
		return;
	}

	// 换弹本地预测：立即进入 Reloading 表现并门控输入，隐藏上行 RTT。
	if (CanStartLocalReloadPrediction())
	{
		const FCCB_WeaponHandlingConfiguration& Handling = GetResolvedHandlingConfiguration();
		bool bEmptyReload = (GetPredictedAvailableAmmo() <= 0);
		if (UObject* Provider = ResolveResourceProviderObject())
		{
			FCCB_WeaponResourceSnapshot Snapshot;
			if (TryGetWeaponResourceSnapshotFromObject(Provider, Snapshot))
			{
				bEmptyReload = (Snapshot.MagazineRounds <= 0);
			}
		}

		float EstimatedDuration = 0.0f;
		if (Handling.ReloadStyle == ECCB_ReloadStyle::PerRound)
		{
			EstimatedDuration = Handling.ReloadStartSeconds
				+ Handling.ReloadInsertSeconds * 4.0f
				+ Handling.ReloadEndSeconds;
		}
		else
		{
			EstimatedDuration = bEmptyReload
				? Handling.EmptyReloadSeconds
				: Handling.TacticalReloadSeconds;
		}
		StartLocalReloadPrediction(FMath::Max(EstimatedDuration, 0.05f), bEmptyReload, Handling.ReloadStyle);
	}

	ServerRequestReload();
}

void UCCB_CombatComponent::SetResourceProviderObject(
	UObject* NewResourceProviderObject)
{
	ResourceProviderObject = NewResourceProviderObject;
}

void UCCB_CombatComponent::AttackInputPressed(FGameplayTag InputTag,
	FVector AimOrigin, FVector AimDirection)
{
	UCCB_WeaponDefinition* Weapon = GetWeaponDefinition();

	// Data-driven melee combo graph handling (2-4 hit light/heavy combo chains)
	const ECCB_MeleeInputType MeleeInput = CCB_ResolveMeleeInputType(InputTag);
	const bool bUseMeleeCombo = Weapon && Weapon->MeleeComboGraph.HasValidGraph()
		&& MeleeInput != ECCB_MeleeInputType::None
		&& UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableMeleeCombo;
	if (bUseMeleeCombo)
	{
		if (!InputTag.IsValid() || !IsFiniteVector(AimOrigin) || !IsFiniteVector(AimDirection)
			|| AimDirection.IsNearlyZero() || GetWeaponActionState() != ECCB_WeaponActionState::Ready)
		{
			return;
		}

		if (GetRemainingSprintToFireDelaySeconds() > 0.0f) SetOwnerSprinting(false);
		AActor* Owner = GetOwner();

		if (ComboRuntimeState.bIsAttacking)
		{
			if (const FCCB_MeleeComboNode* CurrentNode = Weapon->MeleeComboGraph.FindNode(ComboRuntimeState.CurrentNodeId))
			{
				UCCB_MeleeComboSolver::TryBufferInput(ComboRuntimeState, *CurrentNode, MeleeInput);
			}
			if (Owner && !Owner->HasAuthority()) ServerBufferComboInput(InputTag);
			return;
		}

		const FName EntryNodeId = Weapon->MeleeComboGraph.ResolveEntryNodeId(MeleeInput);
		const FCCB_MeleeComboNode* EntryNode = Weapon->MeleeComboGraph.FindNode(EntryNodeId);
		UCCB_AttackDefinition* EntryAttack = EntryNode
			? ResolveComboNodeAttackDefinition(Weapon, *EntryNode, InputTag)
			: nullptr;
		if (!EntryNode || !EntryAttack) return;

		if (bIsGuarding) SetGuarding(false);

		ComboRuntimeState.CurrentNodeId = EntryNode->NodeId;
		ComboRuntimeState.ElapsedTime = 0.0f;
		ComboRuntimeState.BufferedInput = ECCB_MeleeInputType::None;
		ComboRuntimeState.bIsAttacking = true;
		ActiveComboInputTag = InputTag;
		ActiveComboStepIndex = 0;

		++NextFireSessionId;
		if (NextFireSessionId == 0) ++NextFireSessionId;
		ActiveComboFireSessionId = NextFireSessionId;

		FCCB_AttackRequest ComboRequest = BuildLocalRequest(EntryAttack, AimOrigin, AimDirection.GetSafeNormal(), false);
		ComboRequest.FireSessionId = ActiveComboFireSessionId;
		ComboRequest.ShotIndexInSession = 0;
		SetComponentTickEnabled(true);

		if (Owner && Owner->HasAuthority())
		{
			ActiveServerFireSessionId = ComboRequest.FireSessionId;
			ServerFireSessionStartTimeSeconds = ComboRequest.ClientWorldTimeSeconds;
			ServerFireModeValidator.Reset();
			const FCCB_AttackResult Result = ProcessServerAttack(InputTag, ComboRequest, EntryNode, false);
			if (!Result.IsSuccess()) ResetMeleeComboState();
		}
		else if (Owner)
		{
			PredictLocalAttack(InputTag, EntryAttack, ComboRequest, EntryNode);
			ServerStartAttack(InputTag, ComboRequest);
		}
		return;
	}

	UCCB_AttackDefinition* Attack = Weapon
		? Weapon->FindAttackForInputTagForAimState(InputTag, AimStanceSubmodule.IsAiming())
		: nullptr;

	CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][1.AttackInputPressed] Tag=%s, Weapon=%s, Attack=%s, ActionState=%d, AimOrigin=%s, AimDir=%s"),
		*InputTag.ToString(),
		Weapon ? *Weapon->GetName() : TEXT("None"),
		Attack ? *Attack->GetName() : TEXT("None"),
		static_cast<int32>(WeaponActionState),
		*AimOrigin.ToString(),
		*AimDirection.ToString());

	if (!InputTag.IsValid() || !Attack || !IsFiniteVector(AimOrigin)
		|| !IsFiniteVector(AimDirection) || AimDirection.IsNearlyZero()
		|| GetWeaponActionState() != ECCB_WeaponActionState::Ready)
	{
		CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][1.AttackInputPressed REJECTED] ValidTag=%d, HasAttack=%d, FiniteOrigin=%d, FiniteDir=%d, NonZeroDir=%d, ActionStateReady=%d"),
			InputTag.IsValid(), Attack != nullptr, IsFiniteVector(AimOrigin),
			IsFiniteVector(AimDirection), !AimDirection.IsNearlyZero(),
			WeaponActionState == ECCB_WeaponActionState::Ready);
		return;
	}

	if (GetRemainingSprintToFireDelaySeconds() > 0.0f) SetOwnerSprinting(false);

	if (LocalHeldInputTag.IsValid())
	{
		// 防重入与防抖：如果该按键已处于按下状态，直接忽略本次重复的 Pressed 事件（单行守卫规范）
		if (LocalHeldInputTag.MatchesTagExact(InputTag)) return;
		AttackInputReleased(LocalHeldInputTag);
	}

	LocalHeldInputTag = InputTag;
	++NextFireSessionId;
	if (NextFireSessionId == 0) ++NextFireSessionId;
	LocalHeldFireSessionId = NextFireSessionId;
	NextLocalHeldShotIndex = 0;
	bLocalSessionStartSent = false;

	const double SyncedNow = GetSynchronizedServerTimeSeconds();
	FireControllerSubmodule.SetTriggerHeld(true);
	FireControllerSubmodule.GetStateMachine().PressTrigger(SyncedNow);

	const FCCB_FireModeConfig ModeCfg = GetCurrentFireModeConfig();
	const bool bWarmupMode = (ModeCfg.ModeType == ECCB_FireModeType::Charge || ModeCfg.ModeType == ECCB_FireModeType::SpinUp);
	const bool bHeld = (ModeCfg.ModeType != ECCB_FireModeType::Semi) && Attack->bSupportsHeldInput;

	// Advance state machine immediately on press frame (fires shot 0 immediately for Semi, Burst, Auto)
	const int32 AvailableAmmo = GetPredictedAvailableAmmo();
	if (AvailableAmmo <= 0 && Attack->CostModules.Num() > 0 && GetNetMode() != NM_DedicatedServer)
	{
		OnDryFireTriggered.Broadcast();
	}

	const bool bActionBlocked = (GetWeaponActionState() != ECCB_WeaponActionState::Ready) || IsOwnerSprinting();
	TArray<double> ImmediateShots;
	const bool bEmittedImmediate = FireControllerSubmodule.GetStateMachine().AdvanceTime(
		SyncedNow, AvailableAmmo, bActionBlocked, ImmediateShots);

	const AActor* Owner = GetOwner();
	if (bEmittedImmediate && !ImmediateShots.IsEmpty())
	{
		// CORE-01: 非预热模式统一由 EmitLocalPredictedShot 为 Shot 0 产出唯一 ClientSequence 并发送 ServerStartAttack
		for (int32 i = 0; i < ImmediateShots.Num(); ++i)
		{
			EmitLocalPredictedShot(InputTag, ImmediateShots[i],
				i == 0 ? &AimOrigin : nullptr,
				i == 0 ? &AimDirection : nullptr);
		}
		return;
	}

	// 预热模式（Charge / SpinUp）或空仓自动换弹触发：通知服务器建立会话起点或发起换弹
	if (Owner && !Owner->HasAuthority())
	{
		if (bWarmupMode || (AvailableAmmo <= 0 && Attack->CostModules.Num() > 0))
		{
			FCCB_AttackRequest StartReq = BuildLocalRequest(Attack, AimOrigin, AimDirection, bHeld);
			StartReq.FireSessionId = LocalHeldFireSessionId;
			StartReq.ShotIndexInSession = 0;
			StartReq.ClientWorldTimeSeconds = SyncedNow;
			bLocalSessionStartSent = true;
			ServerStartAttack(InputTag, StartReq);
		}
	}
	else if (Owner && Owner->HasAuthority())
	{
		if (bWarmupMode)
		{
			ActiveServerFireSessionId = LocalHeldFireSessionId;
			ServerFireSessionStartTimeSeconds = SyncedNow;
			ServerFireModeValidator.Reset();
		}
		else if (AvailableAmmo <= 0 && Attack->CostModules.Num() > 0)
		{
			TryStartReload(true);
		}
	}
}

void UCCB_CombatComponent::AttackInputReleased(FGameplayTag InputTag)
{
	const double SyncedNow = GetSynchronizedServerTimeSeconds();
	FireControllerSubmodule.SetTriggerHeld(false);
	FireControllerSubmodule.GetStateMachine().ReleaseTrigger(SyncedNow);

	// Advance time for release-triggered charge shots
	const AActor* Owner = GetOwner();
	const int32 AvailableAmmo = GetPredictedAvailableAmmo();

	const bool bActionBlocked = (GetWeaponActionState() != ECCB_WeaponActionState::Ready) || IsOwnerSprinting();
	TArray<double> ReleaseShots;
	if (FireControllerSubmodule.GetStateMachine().AdvanceTime(SyncedNow, AvailableAmmo, bActionBlocked, ReleaseShots))
	{
		for (double ShotTime : ReleaseShots)
		{
			EmitLocalPredictedShot(InputTag, ShotTime);
		}
	}

	FCCB_ShotBatch FinalUnackedBatch;
	FinalUnackedBatch.FireSessionId = LocalHeldFireSessionId;
	if (LocalHeldFireSessionId != 0)
	{
		PredictionLedgerSubmodule.GetUnacknowledgedRequests(LocalHeldFireSessionId, FinalUnackedBatch.Shots, 16);
	}

	LocalHeldInputTag = FGameplayTag::EmptyTag;
	LocalHeldFireSessionId = 0;
	NextLocalHeldShotIndex = 0;
	bLocalSessionStartSent = false;
	NextLocalAutomaticFireTimeSeconds = 0.0;

	++NextClientSequence;
	if (NextClientSequence == 0) ++NextClientSequence;

	if (Owner && !Owner->HasAuthority())
	{
		ServerStopAttack(InputTag, FinalUnackedBatch, NextClientSequence);
	}
	else if (Owner && Owner->HasAuthority())
	{
		ClearHeldAttackState();
	}
}

FCCB_AttackRequest UCCB_CombatComponent::BuildLocalRequest(
	UCCB_AttackDefinition* AttackDefinition, const FVector& AimOrigin,
	const FVector& AimDirection, bool bInputHeld)
{
	++NextClientSequence;
	if (NextClientSequence == 0) ++NextClientSequence;

	FCCB_AttackRequest Request;
	Request.ClientSequence = NextClientSequence;
	++NextAimSampleSequence;
	if (NextAimSampleSequence == 0) ++NextAimSampleSequence;
	Request.AimSampleSequence = NextAimSampleSequence;
	Request.AttackTag = AttackDefinition ? AttackDefinition->AttackTag
		: FGameplayTag::EmptyTag;
	Request.AimOrigin = AimOrigin;
	Request.AimDirection = AimDirection;
	Request.ClientWorldTimeSeconds = GetSynchronizedServerTimeSeconds();

	// M1: 计算客户端实体插值延迟 (CharacterMovement SimulatedProxy 平滑时间通常为 0.05s~0.10s)
	float InterpDelaySeconds = 0.0f;
	if (const ACharacter* Char = Cast<ACharacter>(GetOwner()))
	{
		if (const UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
		{
			InterpDelaySeconds = MoveComp->NetworkSimulatedSmoothLocationTime;
		}
	}
	Request.ClientInterpDelayMs = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(InterpDelaySeconds * 1000.0f), 0, 255));

	const UWorld* ReqWorld = GetWorld();
	CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][BuildLocalRequest] LocalTime=%.4f, SyncedTime=%.4f, Offset=%.4f, Samples=%d"),
		ReqWorld ? ReqWorld->GetTimeSeconds() : 0.0, Request.ClientWorldTimeSeconds, ClockSync.GetSmoothedOffset(), ClockSync.GetSampleCount());
	Request.bInputHeld = bInputHeld;
	// BUG-04: 同步组件实例的 WeaponRevision
	Request.WeaponRevision = static_cast<uint16>(WeaponPublicState.Revision);
	return Request;
}

void UCCB_CombatComponent::ServerBufferComboInput_Implementation(FGameplayTag InputTag)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	if (!AuthoritativeWeaponDefinition || !AuthoritativeWeaponDefinition->MeleeComboGraph.HasValidGraph()) return;
	if (!ComboRuntimeState.bIsAttacking || WeaponActionState != ECCB_WeaponActionState::Ready) return;
	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableMeleeCombo) return;

	const ECCB_MeleeInputType MeleeInput = CCB_ResolveMeleeInputType(InputTag);
	if (MeleeInput == ECCB_MeleeInputType::None) return;

	if (const FCCB_MeleeComboNode* CurrentNode = AuthoritativeWeaponDefinition->MeleeComboGraph.FindNode(ComboRuntimeState.CurrentNodeId))
	{
		UCCB_MeleeComboSolver::TryBufferInput(ComboRuntimeState, *CurrentNode, MeleeInput);
	}
}

void UCCB_CombatComponent::DispatchMeleeComboNodeTransition(FName NewNodeId)
{
	AActor* Owner = GetOwner();
	if (!IsValid(Owner))
	{
		ResetMeleeComboState();
		return;
	}

	const bool bAuthority = Owner->HasAuthority();
	const UCCB_WeaponDefinition* ActiveWeapon = bAuthority
		? AuthoritativeWeaponDefinition.Get()
		: GetWeaponDefinition();
	if (!ActiveWeapon || !ActiveWeapon->MeleeComboGraph.HasValidGraph())
	{
		ResetMeleeComboState();
		return;
	}

	const FCCB_MeleeComboNode* NextNode = ActiveWeapon->MeleeComboGraph.FindNode(NewNodeId);
	const FGameplayTag EffectiveInputTag = ActiveComboInputTag.IsValid()
		? ActiveComboInputTag
		: CCB_Tags::Input_Primary.GetTag();
	UCCB_AttackDefinition* NextAttack = NextNode
		? ResolveComboNodeAttackDefinition(ActiveWeapon, *NextNode, EffectiveInputTag)
		: nullptr;
	if (!NextNode || !NextAttack)
	{
		ResetMeleeComboState();
		return;
	}

	FVector AimOrigin = Owner->GetActorLocation();
	FVector AimDirection = Owner->GetActorForwardVector();
	FRotator EyeRot = Owner->GetActorRotation();
	Owner->GetActorEyesViewPoint(AimOrigin, EyeRot);
	AimDirection = EyeRot.Vector().GetSafeNormal();
	if (AimDirection.IsNearlyZero()) AimDirection = FVector::ForwardVector;

	++ActiveComboStepIndex;
	if (ActiveComboFireSessionId == 0)
	{
		++NextFireSessionId;
		if (NextFireSessionId == 0) ++NextFireSessionId;
		ActiveComboFireSessionId = NextFireSessionId;
	}

	if (bAuthority)
	{
		FCCB_AttackRequest NextRequest;
		NextRequest.FireSessionId = ActiveComboFireSessionId;
		NextRequest.ShotIndexInSession = ActiveComboStepIndex;
		NextRequest.AttackTag = NextAttack->AttackTag;
		NextRequest.AimOrigin = AimOrigin;
		NextRequest.AimDirection = AimDirection;
		NextRequest.ClientWorldTimeSeconds = GetSynchronizedServerTimeSeconds();
		NextRequest.WeaponRevision = static_cast<uint16>(WeaponPublicState.Revision);

		const FCCB_AttackResult Result = ProcessServerAttack(
			EffectiveInputTag, NextRequest, NextNode, /*bIsComboTransition=*/true);
		if (!Result.IsSuccess()) ResetMeleeComboState();
	}
	else if (IsOwnerLocallyControlled())
	{
		FCCB_AttackRequest LocalReq = BuildLocalRequest(NextAttack, AimOrigin, AimDirection, false);
		LocalReq.FireSessionId = ActiveComboFireSessionId;
		LocalReq.ShotIndexInSession = ActiveComboStepIndex;
		PredictLocalAttack(EffectiveInputTag, NextAttack, LocalReq, NextNode);
	}
}

void UCCB_CombatComponent::PredictLocalAttack(
	FGameplayTag InputTag, UCCB_AttackDefinition* AttackDefinition, const FCCB_AttackRequest& Request,
	const FCCB_MeleeComboNode* ComboNodeOverride)
{
	if (!AttackDefinition) return;

	const bool bIsAimingLocal = AimStanceSubmodule.IsAiming();
	FCCB_AttackContext Context;
	Context.InstigatorActor = GetOwner();
	Context.InstigatorController = Cast<APawn>(GetOwner())
		? Cast<APawn>(GetOwner())->GetController()
		: nullptr;
	Context.WeaponDefinition = GetWeaponDefinition();
	Context.AttackDefinition = AttackDefinition;
	Context.Request = Request;
	Context.bWasAiming = bIsAimingLocal;
	Context.AimAlpha = GetAimAlpha();
	Context.ConsecutiveShotIndex = static_cast<int32>(Request.ShotIndexInSession);
	if (ComboNodeOverride)
	{
		Context.DamageMultiplier = FMath::Max(ComboNodeOverride->DamageMultiplier, 0.1f);
		Context.PoiseMultiplier = FMath::Max(ComboNodeOverride->PoiseMultiplier, 0.1f);
		Context.OverrideMontageSection = ComboNodeOverride->MontageSection;
	}
	FCCB_AttackResult PredictedResult;
	PredictedResult.ResultCode = ECCB_AttackResultCode::Success;
	PredictedResult.ClientSequence = Request.ClientSequence;
	PredictedResult.FireSessionId = Request.FireSessionId;
	PredictedResult.ShotIndexInSession = Request.ShotIndexInSession;
	PredictedResult.ConsecutiveShotIndex = Context.ConsecutiveShotIndex;
	PredictedResult.bWasAiming = bIsAimingLocal;
	PredictedResult.AimAlpha = Context.AimAlpha;
	if (ComboNodeOverride)
	{
		PredictedResult.OverrideMontageSection = ComboNodeOverride->MontageSection;
	}
	PopulateShotPresentationMetadata(Request, PredictedResult);
	PopulatePredictedAccuracy(AttackDefinition, Context, PredictedResult);

	if (AttackDefinition->TargetingModule)
	{
		if (const UCCB_HitscanTargetingModule* Hitscan =
			Cast<UCCB_HitscanTargetingModule>(AttackDefinition->TargetingModule))
		{
			const FVector SpreadDirection = Hitscan->ResolveShotDirection(Context);
			Context.ResolvedShotDirection = SpreadDirection;
			Context.bHasResolvedShotDirection = true;
			PredictedResult.ShotDirection = SpreadDirection.IsNearlyZero()
				? FVector::ForwardVector
				: SpreadDirection;

			if (UWorld* World = GetWorld())
			{
				FHitResult LocalHit;
				FCollisionQueryParams QueryParams(
					SCENE_QUERY_STAT(CCBPredictedLocalHit), true, GetOwner());
				const FVector Start = Context.Request.AimOrigin;
				const FVector End = Start
					+ SpreadDirection * FMath::Max(Hitscan->Range, 1.0f);
				if (World->LineTraceSingleByChannel(LocalHit, Start, End,
					CCB_Collision::GetCombatTraceChannel(), QueryParams) && LocalHit.bBlockingHit)
				{
					PopulateImpactPresentationMetadata(LocalHit, PredictedResult);
				}
			}
		}
	}

	FCCB_PredictedShotCommand Command;
	Command.Request = Request;
	Command.InputTag = InputTag;
	Command.PredictedAmmoCost = 1;
	Command.PredictedHeatDelta = 0.0f;
	if (AttackDefinition->TargetingModule)
	{
		Command.CosmeticActor =
			AttackDefinition->TargetingModule->SpawnPredictedCosmetic(Context);
	}
	Command.bPresentationHandled = true;
	// CORE-02: 若生成了本地预测表现弹体，保持 bCosmeticHandled=false 直至权威弹体抵达对账销毁
	Command.bCosmeticHandled = !Command.CosmeticActor.IsValid();
	PredictionLedgerSubmodule.RecordPredictedCommand(Command);

	for (const UCCB_PresentationModuleBase* Module :
		AttackDefinition->PresentationModules)
	{
		if (Module) Module->PlayPresentation(Context, PredictedResult);
	}
	OnCosmeticShotFired.Broadcast(Context, PredictedResult, true);
}

void UCCB_CombatComponent::NotifyPredictedProjectileReconciled(
	const uint32 ClientSequence)
{
	PredictionLedgerSubmodule.NotifyCosmeticHandled(ClientSequence);
}

void UCCB_CombatComponent::SendUnackedShotWindow()
{
	if (HasAuthority() || !IsOwnerLocallyControlled()) return;
	if (LocalHeldFireSessionId == 0) return;

	FCCB_ShotBatch Batch;
	Batch.FireSessionId = LocalHeldFireSessionId;

	constexpr int32 MaxSlidingWindowShots = 8;
	PredictionLedgerSubmodule.GetUnacknowledgedRequests(LocalHeldFireSessionId, Batch.Shots, MaxSlidingWindowShots);
	if (Batch.Shots.IsEmpty()) return;

	ServerSubmitShotBatch(Batch);
}

void UCCB_CombatComponent::EmitLocalPredictedShot(FGameplayTag InputTag, double ShotTime,
	const FVector* OverrideAimOrigin, const FVector* OverrideAimDirection)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !IsOwnerLocallyControlled()) return;

	UCCB_WeaponDefinition* Weapon = GetWeaponDefinition();
	UCCB_AttackDefinition* Attack = Weapon ? Weapon->FindAttackForInputTagForAimState(InputTag, AimStanceSubmodule.IsAiming()) : nullptr;
	if (!Attack)
	{
		AttackInputReleased(InputTag);
		return;
	}

	FVector AimOrigin = FVector::ZeroVector;
	FVector AimDirection = FVector::ForwardVector;
	if (OverrideAimOrigin && OverrideAimDirection && IsFiniteVector(*OverrideAimOrigin)
		&& IsFiniteVector(*OverrideAimDirection) && !OverrideAimDirection->IsNearlyZero())
	{
		AimOrigin = *OverrideAimOrigin;
		AimDirection = OverrideAimDirection->GetSafeNormal();
	}
	else
	{
		UCCB_SimulationLibrary::ResolveCharacterAimParameters(Pawn, Pawn->FindComponentByClass<UCameraComponent>(), AimOrigin, AimDirection);
	}

	const FCCB_FireModeConfig ModeCfg = GetCurrentFireModeConfig();
	const bool bHeld = (ModeCfg.ModeType != ECCB_FireModeType::Semi) && Attack->bSupportsHeldInput;
	FCCB_AttackRequest Request = BuildLocalRequest(Attack, AimOrigin, AimDirection, bHeld);
	Request.FireSessionId = LocalHeldFireSessionId;
	Request.ShotIndexInSession = NextLocalHeldShotIndex++;
	Request.ClientWorldTimeSeconds = ShotTime;

	if (Pawn->HasAuthority())
	{
		if (ActiveServerFireSessionId != Request.FireSessionId)
		{
			ActiveServerFireSessionId = Request.FireSessionId;
			ServerFireSessionStartTimeSeconds = ShotTime;
			ServerFireModeValidator.Reset();
		}
		const FCCB_AttackResult Result = ProcessServerAttack(InputTag, Request);
		if (!Result.IsSuccess() || WeaponActionState != ECCB_WeaponActionState::Ready)
		{
			AttackInputReleased(InputTag);
			return;
		}
	}
	else
	{
		PredictLocalAttack(InputTag, Attack, Request);
		if (!bLocalSessionStartSent && Request.ShotIndexInSession == 0)
		{
			bLocalSessionStartSent = true;
			ServerStartAttack(InputTag, Request);
		}
		else
		{
			SendUnackedShotWindow();
		}
	}
}

double UCCB_CombatComponent::AdvanceCadenceDeadline(
	double PreviousDeadline, double IntervalSeconds,
	double CurrentTimeSeconds)
{
	return FCCB_FireController::AdvanceCadenceDeadline(PreviousDeadline, IntervalSeconds, CurrentTimeSeconds);
}

bool UCCB_CombatComponent::HasServerProcessedShotIndex(uint32 ShotIndex) const
{
	if (!bHasServerProcessedShotInSession) return false;
	if (ShotIndex > HighestServerProcessedShotIndex) return false;
	const uint32 Delta = HighestServerProcessedShotIndex - ShotIndex;
	if (Delta >= 64) return true;
	return (ServerProcessedShotMask & (1ULL << Delta)) != 0;
}

void UCCB_CombatComponent::MarkServerProcessedShotIndex(uint32 ShotIndex)
{
	if (!bHasServerProcessedShotInSession)
	{
		bHasServerProcessedShotInSession = true;
		HighestServerProcessedShotIndex = ShotIndex;
		ServerProcessedShotMask = 1ULL;
		return;
	}
	if (ShotIndex > HighestServerProcessedShotIndex)
	{
		const uint32 Shift = ShotIndex - HighestServerProcessedShotIndex;
		ServerProcessedShotMask = (Shift >= 64) ? 1ULL : ((ServerProcessedShotMask << Shift) | 1ULL);
		HighestServerProcessedShotIndex = ShotIndex;
	}
	else
	{
		const uint32 Delta = HighestServerProcessedShotIndex - ShotIndex;
		if (Delta < 64) ServerProcessedShotMask |= (1ULL << Delta);
	}
}

FCCB_AuthoritativeCombatState UCCB_CombatComponent::BuildAuthoritativeCombatState(uint32 FireSessionId) const
{
	FCCB_AuthoritativeCombatState AuthState;
	AuthState.ActiveFireSessionId = FireSessionId;
	AuthState.HighestProcessedShotIndex = HighestServerProcessedShotIndex;
	AuthState.LastProcessedClientSequence = HighestServerProcessedClientSequence;
	AuthState.ConsecutiveShotIndex = LastConsecutiveShotIndex;
	AuthState.AccuracyBloomDegrees = AuthoritativeAccuracyBloomDegrees;
	AuthState.LastShotServerTimeSeconds = LastAuthoritativeShotTimeSeconds;
	if (UObject* Provider = ResolveResourceProviderObject())
	{
		FCCB_WeaponResourceSnapshot Snapshot;
		if (TryGetWeaponResourceSnapshotFromObject(Provider, Snapshot))
		{
			AuthState.AuthoritativeMagazineRounds = Snapshot.bHasMagazine ? Snapshot.MagazineRounds : Snapshot.ReserveRounds;
			AuthState.AuthoritativeReserveRounds = Snapshot.ReserveRounds;
		}
	}
	return AuthState;
}

void UCCB_CombatComponent::ServerStartAttack_Implementation(
	FGameplayTag InputTag, const FCCB_AttackRequest& Request)
{
	CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][2.ServerStartAttack] Tag=%s, FireSessionId=%u, Seq=%u, ActionState=%d, bHasAcceptedSeq=%d, LastAccepted=%u"),
		*InputTag.ToString(), Request.FireSessionId, Request.ClientSequence,
		static_cast<int32>(WeaponActionState), bHasAcceptedStartSequence, LastAcceptedStartSequence);

	if (Request.ClientSequence > 0)
	{
		if (bHasAcceptedStartSequence
			&& !IsNewerSequence(Request.ClientSequence, LastAcceptedStartSequence))
		{
			CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][2.ServerStartAttack REJECTED] Out of sequence! ReqSeq=%u, LastSeq=%u"),
				Request.ClientSequence, LastAcceptedStartSequence);
			RejectAttack(MakeFailure(Request,
				ECCB_AttackResultCode::InvalidRequest,
				CCB_Tags::Failure_InvalidRequest));
			return;
		}
		bHasAcceptedStartSequence = true;
		LastAcceptedStartSequence = Request.ClientSequence;
	}
	if (IsOwnerSprinting()) SetOwnerSprinting(false);

	if (WeaponActionState != ECCB_WeaponActionState::Ready)
	{
		CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][2.ServerStartAttack REJECTED] WeaponActionState not Ready! State=%d"),
			static_cast<int32>(WeaponActionState));
		RejectAttack(MakeFailure(Request,
			ECCB_AttackResultCode::ActionBlocked,
			CCB_Tags::Failure_Cooldown));
		return;
	}
	if (TryStartReload(true))
	{
		CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][2.ServerStartAttack REJECTED] TryStartReload triggered (No Ammo)!"));
		RejectAttack(MakeFailure(Request,
			ECCB_AttackResultCode::CostFailed,
			CCB_Tags::Failure_Cost));
		return;
	}

	if (ActiveServerFireSessionId != Request.FireSessionId)
	{
		ActiveServerFireSessionId = Request.FireSessionId;
		ServerFireSessionStartTimeSeconds = GetSynchronizedServerTimeSeconds();
		ServerFireModeValidator.Reset();
	}

	ServerHeldInputTag = InputTag;
	HighestServerProcessedShotIndex = 0;
	ServerProcessedShotMask = 0;
	bHasServerProcessedShotInSession = false;

	const FCCB_FireModeConfig ModeCfg = GetCurrentFireModeConfig();
	const bool bWarmupMode = (ModeCfg.ModeType == ECCB_FireModeType::Charge || ModeCfg.ModeType == ECCB_FireModeType::SpinUp);
	if (bWarmupMode)
	{
		// Establish fire session start time for subsequent ValidateModeShot verification; do not evaluate premature shot at t=0
		if (UWorld* World = GetWorld())
		{
			const float WarmupDuration = (ModeCfg.ModeType == ECCB_FireModeType::Charge)
				? ModeCfg.ChargeDurationSeconds
				: ModeCfg.SpinUpDurationSeconds;
			const float TimeoutDuration = FMath::Max(WarmupDuration + 2.0f, 1.0f);
			World->GetTimerManager().SetTimer(ServerSessionTimeoutTimer, this,
				&ThisClass::HandleServerSessionTimeout, TimeoutDuration, false);
		}
		return;
	}

	const FCCB_MeleeComboNode* ActiveComboEntryNode = nullptr;
	const ECCB_MeleeInputType ServerMeleeInput = CCB_ResolveMeleeInputType(InputTag);
	const bool bServerMeleeCombo = AuthoritativeWeaponDefinition
		&& AuthoritativeWeaponDefinition->MeleeComboGraph.HasValidGraph()
		&& ServerMeleeInput != ECCB_MeleeInputType::None
		&& UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableMeleeCombo;

	if (bServerMeleeCombo)
	{
		if (ComboRuntimeState.bIsAttacking)
		{
			if (const FCCB_MeleeComboNode* CurrentNode = AuthoritativeWeaponDefinition->MeleeComboGraph.FindNode(ComboRuntimeState.CurrentNodeId))
			{
				UCCB_MeleeComboSolver::TryBufferInput(ComboRuntimeState, *CurrentNode, ServerMeleeInput);
			}
			return;
		}

		const FName EntryNodeId = AuthoritativeWeaponDefinition->MeleeComboGraph.ResolveEntryNodeId(ServerMeleeInput);
		ActiveComboEntryNode = AuthoritativeWeaponDefinition->MeleeComboGraph.FindNode(EntryNodeId);
	}

	UCCB_AttackDefinition* Attack = ActiveComboEntryNode
		? ResolveComboNodeAttackDefinition(AuthoritativeWeaponDefinition, *ActiveComboEntryNode, InputTag)
		: (AuthoritativeWeaponDefinition
			? AuthoritativeWeaponDefinition->FindAttackForInputTagForAimState(
				InputTag, bServerAiming)
			: nullptr);

	const float RPM = (Attack && Attack->CooldownSeconds > 0.001f)
		? (60.0f / Attack->CooldownSeconds)
		: 600.0f;
	const FCCB_ValidationTolerances EffectiveTolerances = GetEffectiveValidationTolerances();
	const double CurrentServerTime = GetSynchronizedServerTimeSeconds();
	const float RTTSeconds = GetAuthoritativeRTT();
	const float DynamicMaxAge = EffectiveTolerances.ComputeDynamicRequestAgeLimit(RTTSeconds);
	const double ClockUncertainty = GetClockSyncUncertainty();
	const float SafeMaxAge = FMath::Max(DynamicMaxAge, EffectiveTolerances.MaxRewindSeconds) + static_cast<float>(ClockUncertainty);
	const float SafeFutureTolerance = EffectiveTolerances.FutureRequestToleranceSeconds + static_cast<float>(ClockUncertainty);

	// 报告 Bug 4: 优先校验请求时间戳窗口合法性，阻断异常未来时间戳包并防止射速校验器被污染
	if (Request.ClientWorldTimeSeconds < CurrentServerTime - SafeMaxAge
		|| Request.ClientWorldTimeSeconds > CurrentServerTime + SafeFutureTolerance)
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::TimeError,
			FString::Printf(TEXT("Request timestamp %.4f outside dynamic window [%.4f, %.4f]"),
				Request.ClientWorldTimeSeconds, CurrentServerTime - SafeMaxAge, CurrentServerTime + SafeFutureTolerance));
		ClearHeldAttackState();
		RejectAttack(MakeFailure(Request, ECCB_AttackResultCode::InvalidRequest, CCB_Tags::Failure_InvalidRequest));
		return;
	}

	// BUG-05 / NEW-BUG-03: 仅在射速变更时调整速率，禁止重置令牌桶与最后射击时间戳
	if (FMath::Abs(ServerFireRateValidator.GetRPM() - RPM) > 1.0f)
	{
		ServerFireRateValidator.SetRPM(RPM);
	}
	FText RateFailureReason;
	if (!ServerFireRateValidator.ValidateShot(Request.ClientWorldTimeSeconds, CurrentServerTime, RateFailureReason))
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::FireRateError,
			FString::Printf(TEXT("Fire rate violation on StartAttack: %s"), *RateFailureReason.ToString()));
		ClearHeldAttackState();
		RejectAttack(MakeFailure(Request, ECCB_AttackResultCode::Cooldown, CCB_Tags::Failure_Cooldown));
		return;
	}

	if (ActiveComboEntryNode)
	{
		if (bIsGuarding) SetGuarding(false);
		ComboRuntimeState.CurrentNodeId = ActiveComboEntryNode->NodeId;
		ComboRuntimeState.ElapsedTime = 0.0f;
		ComboRuntimeState.BufferedInput = ECCB_MeleeInputType::None;
		ComboRuntimeState.bIsAttacking = true;
		ActiveComboInputTag = InputTag;
		ActiveComboFireSessionId = Request.FireSessionId;
		ActiveComboStepIndex = 0;
		SetComponentTickEnabled(true);
	}

	const FCCB_AttackResult Result = ProcessServerAttack(InputTag, Request, ActiveComboEntryNode, false);
	if (!Result.IsSuccess())
	{
		if (ActiveComboEntryNode) ResetMeleeComboState();
		ClearHeldAttackState();
		return;
	}

	// CORE-01: 无论是否为连发武器，均标记 ShotIndexInSession 已处理、持久化最高序号并发送权威 ACK
	MarkServerProcessedShotIndex(Request.ShotIndexInSession);
	if (Request.ClientSequence > 0 && (HighestServerProcessedClientSequence == 0
		|| IsNewerSequence(Request.ClientSequence, HighestServerProcessedClientSequence)))
	{
		HighestServerProcessedClientSequence = Request.ClientSequence;
	}

	ClientAckShotSession(Request.FireSessionId, HighestServerProcessedShotIndex,
		BuildAuthoritativeCombatState(Request.FireSessionId));

	const bool bKeepSessionOpen = Attack
		&& (Attack->bSupportsHeldInput || ModeCfg.ModeType == ECCB_FireModeType::Burst)
		&& WeaponActionState == ECCB_WeaponActionState::Ready;
	if (!bKeepSessionOpen)
	{
		ClearHeldAttackState();
		return;
	}

	if (UWorld* World = GetWorld())
	{
		const float TimeoutDuration = FMath::Max(Attack->CooldownSeconds * 2.0f + 0.5f, 0.5f);
		World->GetTimerManager().SetTimer(ServerSessionTimeoutTimer, this,
			&ThisClass::HandleServerSessionTimeout, TimeoutDuration, false);
	}
}

void UCCB_CombatComponent::ServerSubmitShotBatch_Implementation(const FCCB_ShotBatch& Batch)
{
	if (!ServerHeldInputTag.IsValid() || Batch.FireSessionId != ActiveServerFireSessionId) return;

	UCCB_AttackDefinition* Attack = AuthoritativeWeaponDefinition
		? AuthoritativeWeaponDefinition->FindAttackForInputTagForAimState(
			ServerHeldInputTag, bServerAiming)
		: nullptr;
	if (!Attack)
	{
		ClearHeldAttackState();
		return;
	}

	if (UWorld* World = GetWorld())
	{
		const float TimeoutDuration = FMath::Max(Attack->CooldownSeconds * 2.0f + 0.5f, 0.5f);
		World->GetTimerManager().SetTimer(ServerSessionTimeoutTimer, this,
			&ThisClass::HandleServerSessionTimeout, TimeoutDuration, false);
	}

	// CORE-05: 服务端入口硬钳制单批最大射击条数与拒绝 RPC 次数，阻断超大批次 DoS 与可靠信道洪泛
	static constexpr int32 MaxShotsPerBatch = 16;
	static constexpr int32 MaxRejectionsPerBatch = 4;
	const int32 ShotsToProcess = FMath::Min(Batch.Shots.Num(), MaxShotsPerBatch);
	int32 BatchRejectionCount = 0;

	const FCCB_ValidationTolerances EffectiveTolerances = GetEffectiveValidationTolerances();
	const double ServerTime = GetSynchronizedServerTimeSeconds();
	const float RTTSeconds = GetAuthoritativeRTT();
	const float DynamicMaxAge = EffectiveTolerances.ComputeDynamicRequestAgeLimit(RTTSeconds);
	const double ClockUncertainty = GetClockSyncUncertainty();
	const float SafeMaxAge = FMath::Max(DynamicMaxAge, EffectiveTolerances.MaxRewindSeconds) + static_cast<float>(ClockUncertainty);
	const float SafeFutureTolerance = EffectiveTolerances.FutureRequestToleranceSeconds + static_cast<float>(ClockUncertainty);

	for (int32 i = 0; i < ShotsToProcess; ++i)
	{
		const FCCB_AttackRequest& Shot = Batch.Shots[i];
		if (Shot.FireSessionId != ActiveServerFireSessionId) continue;
		if (HasServerProcessedShotIndex(Shot.ShotIndexInSession)) continue;

		// 1. Unified timestamp validation window
		if (Shot.ClientWorldTimeSeconds < ServerTime - SafeMaxAge
			|| Shot.ClientWorldTimeSeconds > ServerTime + SafeFutureTolerance)
		{
			if (BatchRejectionCount < MaxRejectionsPerBatch)
			{
				++BatchRejectionCount;
				RecordValidationRejection(ECCB_ValidationRejectionReason::TimeError,
					FString::Printf(TEXT("Shot timestamp %.4f out of dynamic window [%.4f, %.4f] (AgeLimit=%.4f)"),
						Shot.ClientWorldTimeSeconds, ServerTime - SafeMaxAge,
						ServerTime + SafeFutureTolerance, SafeMaxAge));
				RejectAttack(MakeFailure(Shot, ECCB_AttackResultCode::ValidationFailed, CCB_Tags::Failure_Validation));
			}
			continue;
		}

		// 2. Dual-layer fire rate validation
		FText RateFailureReason;
		if (!ServerFireRateValidator.ValidateShot(Shot.ClientWorldTimeSeconds, ServerTime, RateFailureReason))
		{
			if (BatchRejectionCount < MaxRejectionsPerBatch)
			{
				++BatchRejectionCount;
				RecordValidationRejection(ECCB_ValidationRejectionReason::FireRateError,
					FString::Printf(TEXT("Fire rate violation: %s"), *RateFailureReason.ToString()));
				RejectAttack(MakeFailure(Shot, ECCB_AttackResultCode::ValidationFailed, CCB_Tags::Failure_Validation));
			}
			continue;
		}

		MarkServerProcessedShotIndex(Shot.ShotIndexInSession);
		if (Shot.ClientSequence > 0 && (HighestServerProcessedClientSequence == 0
			|| IsNewerSequence(Shot.ClientSequence, HighestServerProcessedClientSequence)))
		{
			HighestServerProcessedClientSequence = Shot.ClientSequence;
		}

		const FCCB_AttackResult Result = ProcessServerAttack(ServerHeldInputTag, Shot);
		if (!Result.IsSuccess() || WeaponActionState != ECCB_WeaponActionState::Ready)
		{
			ClearHeldAttackState();
			break;
		}
	}

	ClientAckShotSession(Batch.FireSessionId, HighestServerProcessedShotIndex,
		BuildAuthoritativeCombatState(Batch.FireSessionId));
}

void UCCB_CombatComponent::ClientAckShotSession_Implementation(
	uint32 FireSessionId, uint32 HighestProcessedShotIndex,
	const FCCB_AuthoritativeCombatState& AuthoritativeState)
{
	(void)HighestProcessedShotIndex;
	if (FireSessionId == 0) return;

	// 1. Reconcile with authoritative state (CORE-02: AttackTag -> FindAttackByTag; CORE-20: remove reflection writes)
	PredictionLedgerSubmodule.ReconcileWithServerState(
		AuthoritativeState,
		[this](FGameplayTag AttackTag) -> const UCCB_AttackDefinition*
		{
			const UCCB_WeaponDefinition* Weapon = GetWeaponDefinition();
			return Weapon ? Weapon->FindAttackByTag(AttackTag) : nullptr;
		},
		[this](FGameplayTag AttackTag) -> const UCCB_HitscanTargetingModule*
		{
			const UCCB_WeaponDefinition* Weapon = GetWeaponDefinition();
			const UCCB_AttackDefinition* Attack = Weapon ? Weapon->FindAttackByTag(AttackTag) : nullptr;
			return (Attack && Attack->TargetingModule) ? Cast<UCCB_HitscanTargetingModule>(Attack->TargetingModule) : LastLocalAccuracyModule.Get();
		});

	// 2. Synchronize component's local accuracy and cadence with the reconciled predicted state
	const FCCB_AuthoritativeCombatState& Reconciled = PredictionLedgerSubmodule.GetReconciledPredictedState();
	LastConsecutiveShotIndex = Reconciled.ConsecutiveShotIndex;
	LocalAccuracyBloomDegrees = Reconciled.AccuracyBloomDegrees;
	LastLocalAccuracyShotTimeSeconds = Reconciled.LastShotServerTimeSeconds;
}

void UCCB_CombatComponent::ServerStopAttack_Implementation(
	FGameplayTag InputTag, const FCCB_ShotBatch& FinalUnackedBatch, uint32 ClientSequence)
{
	(void)ClientSequence;
	if (FinalUnackedBatch.Shots.Num() > 0)
	{
		if (FinalUnackedBatch.Shots.Num() > 16)
		{
			FCCB_ShotBatch ClampedBatch;
			ClampedBatch.FireSessionId = FinalUnackedBatch.FireSessionId;
			ClampedBatch.Shots.Append(FinalUnackedBatch.Shots.GetData(), 16);
			ServerSubmitShotBatch_Implementation(ClampedBatch);
		}
		else
		{
			ServerSubmitShotBatch_Implementation(FinalUnackedBatch);
		}
	}

	if (!ServerHeldInputTag.IsValid()
		|| (ServerHeldInputTag.MatchesTagExact(InputTag)
			&& (FinalUnackedBatch.FireSessionId == 0 || FinalUnackedBatch.FireSessionId == ActiveServerFireSessionId)))
	{
		ClearHeldAttackState();
	}
}

void UCCB_CombatComponent::ServerSetAiming_Implementation(bool bNewAiming)
{
	const bool bAcceptedAiming = bNewAiming && AuthoritativeWeaponDefinition
		&& AuthoritativeWeaponDefinition->AimConfiguration.bCanAim;
	if (bServerAiming != bAcceptedAiming)
	{
		const double ServerTime = GetSynchronizedServerTimeSeconds();
		ServerAimTransitionStartAlpha = GetAuthoritativeAimAlpha(ServerTime);
		ServerAimTransitionStartTimeSeconds = ServerTime;
		ClearHeldAttackState();
		bServerAiming = bAcceptedAiming;
		if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();
	}
}

void UCCB_CombatComponent::ServerRequestReload_Implementation()
{
	FText FailureReason;
	if (!TryStartReload(false, &FailureReason))
	{
		ClientReloadRejected(FailureReason);
	}
}

void UCCB_CombatComponent::ClientReloadRejected_Implementation(const FText& Reason)
{
	(void)Reason;
	if (!bHasLocalPredictedAction) return;
	RollbackLocalReloadPrediction();
}

bool UCCB_CombatComponent::CanStartLocalReloadPrediction() const
{
	AActor* Owner = GetOwner();
	if (!Owner || Owner->HasAuthority() || !IsOwnerLocallyControlled()) return false;
	if (GetWeaponActionState() != ECCB_WeaponActionState::Ready) return false;
	if (!GetWeaponDefinition()) return false;

	UObject* Provider = ResolveResourceProviderObject();
	if (Provider && Provider->GetClass()->ImplementsInterface(UCCB_ResourceProvider::StaticClass()))
	{
		FText UnusedReason;
		if (!ICCB_ResourceProvider::Execute_CanReloadWeapon(Provider, -1, UnusedReason)) return false;
	}
	else if (ICCB_CombatResourceProvider* PortC = FCCB_PortResolver::ResolveResourceProvider(Provider))
	{
		FText UnusedReason;
		if (!PortC->CanReloadWeapon(-1, UnusedReason)) return false;
	}
	return true;
}

void UCCB_CombatComponent::StartLocalReloadPrediction(float EstimatedDurationSeconds,
	bool bEmptyReload, ECCB_ReloadStyle ReloadStyle)
{
	LocalPredictedActionState = ECCB_WeaponActionState::Reloading;
	bHasLocalPredictedAction = true;

	const ECCB_ActionState ActionState = (ReloadStyle == ECCB_ReloadStyle::PerRound)
		? ECCB_ActionState::ReloadingStart
		: (bEmptyReload ? ECCB_ActionState::ReloadingEmpty : ECCB_ActionState::ReloadingTactical);
	const FCCB_ActionTimingProfile Timing = BuildActionTimingProfile(ActionState);
	ActionStateMachine.RequestAction(ActionState, Timing, GetSynchronizedServerTimeSeconds());
	ActiveReloadPresentationType = ResolveReloadPresentationType(ActionState);
	LastLocallyPredictedMontageState = ActionState;
	PlayWeaponActionMontageLocal(ActionState);

	OnWeaponActionStateChanged.Broadcast(ECCB_WeaponActionState::Reloading);
	SetComponentTickEnabled(true);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(LocalReloadFallbackTimer, this,
			&ThisClass::HandleLocalReloadPredictionTimeout,
			FMath::Max(EstimatedDurationSeconds + 0.5f, 0.1f), false);
	}
}

void UCCB_CombatComponent::RollbackLocalReloadPrediction()
{
	if (!bHasLocalPredictedAction) return;
	bHasLocalPredictedAction = false;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LocalReloadFallbackTimer);
	}
	if (LastLocallyPredictedMontageState != ECCB_ActionState::Idle)
	{
		if (const UCCB_WeaponDefinition* Weapon = GetWeaponDefinition())
		{
			if (const TSoftObjectPtr<UAnimMontage>* SoftMontage = Weapon->ActionMontages.Find(LastLocallyPredictedMontageState))
			{
				if (UAnimMontage* Montage = SoftMontage->Get())
				{
					USkeletalMeshComponent* VisualMesh = CCB_ResolveVisualSkeletalMesh(GetOwner());
					UAnimInstance* AnimInstance = VisualMesh ? VisualMesh->GetAnimInstance() : nullptr;
					if (AnimInstance && AnimInstance->Montage_IsPlaying(Montage))
					{
						AnimInstance->Montage_Stop(0.12f, Montage);
					}
				}
			}
		}
		LastLocallyPredictedMontageState = ECCB_ActionState::Idle;
	}
	ActiveReloadPresentationType = ECCB_ReloadPresentationType::None;
	bool bUnused = false;
	ActionStateMachine.CancelAction(GetSynchronizedServerTimeSeconds(), bUnused);
	ActionStateMachine.ForceReset();
	OnWeaponActionStateChanged.Broadcast(ECCB_WeaponActionState::Ready);
}

void UCCB_CombatComponent::HandleLocalReloadPredictionTimeout()
{
	if (bHasLocalPredictedAction) RollbackLocalReloadPrediction();
}

FCCB_ActionTimingProfile UCCB_CombatComponent::BuildActionTimingProfile(ECCB_ActionState State) const
{
	FCCB_ActionTimingProfile Timing;
	const FCCB_WeaponHandlingConfiguration& Handling = GetResolvedHandlingConfiguration();

	switch (State)
	{
	case ECCB_ActionState::ReloadingTactical:
		Timing.TotalDurationSeconds = FMath::Max(Handling.TacticalReloadSeconds, 0.05f);
		Timing.CommitPointSeconds = Timing.TotalDurationSeconds * 0.6f;
		Timing.CancelWindowStartSeconds = 0.0f;
		Timing.CancelWindowEndSeconds = Timing.TotalDurationSeconds * 0.45f;
		Timing.CanFireEarlySeconds = Timing.TotalDurationSeconds * 0.85f;
		Timing.bAllowsInputBuffering = true;
		Timing.BufferWindowStartSeconds = Timing.TotalDurationSeconds * 0.70f;
		break;

	case ECCB_ActionState::ReloadingEmpty:
		Timing.TotalDurationSeconds = FMath::Max(Handling.EmptyReloadSeconds, 0.05f);
		Timing.CommitPointSeconds = Timing.TotalDurationSeconds * 0.65f;
		Timing.CancelWindowStartSeconds = 0.0f;
		Timing.CancelWindowEndSeconds = Timing.TotalDurationSeconds * 0.50f;
		Timing.CanFireEarlySeconds = Timing.TotalDurationSeconds * 0.90f;
		Timing.bAllowsInputBuffering = true;
		Timing.BufferWindowStartSeconds = Timing.TotalDurationSeconds * 0.75f;
		break;

	case ECCB_ActionState::ReloadingStart:
		Timing.TotalDurationSeconds = FMath::Max(Handling.ReloadStartSeconds, 0.05f);
		// CORE-04: -1.0f 哨兵表示此阶段无弹药提交点，防止起手阶段误塞满整匣
		Timing.CommitPointSeconds = -1.0f;
		Timing.CancelWindowStartSeconds = 0.0f;
		Timing.CancelWindowEndSeconds = Timing.TotalDurationSeconds;
		Timing.CanFireEarlySeconds = Timing.TotalDurationSeconds;
		Timing.bAllowsInputBuffering = true;
		Timing.BufferWindowStartSeconds = Timing.TotalDurationSeconds * 0.5f;
		break;

	case ECCB_ActionState::ReloadingLoop:
		Timing.TotalDurationSeconds = FMath::Max(Handling.ReloadInsertSeconds, 0.05f);
		Timing.CommitPointSeconds = Timing.TotalDurationSeconds * 0.6f;
		Timing.CancelWindowStartSeconds = 0.0f;
		Timing.CancelWindowEndSeconds = Timing.TotalDurationSeconds * 0.5f;
		Timing.CanFireEarlySeconds = Timing.TotalDurationSeconds * 0.9f;
		Timing.bAllowsInputBuffering = true;
		Timing.BufferWindowStartSeconds = Timing.TotalDurationSeconds * 0.6f;
		break;

	case ECCB_ActionState::ReloadingEnd:
		Timing.TotalDurationSeconds = FMath::Max(Handling.ReloadEndSeconds, 0.05f);
		// CORE-04: -1.0f 哨兵阻止收尾阶段误触发额外一次弹药提交
		Timing.CommitPointSeconds = -1.0f;
		Timing.CancelWindowStartSeconds = 0.0f;
		Timing.CancelWindowEndSeconds = Timing.TotalDurationSeconds;
		Timing.CanFireEarlySeconds = Timing.TotalDurationSeconds;
		Timing.bAllowsInputBuffering = true;
		Timing.BufferWindowStartSeconds = Timing.TotalDurationSeconds * 0.5f;
		break;

	case ECCB_ActionState::Cycling:
		Timing.TotalDurationSeconds = FMath::Max(Handling.CycleSeconds, 0.05f);
		Timing.CommitPointSeconds = -1.0f;
		Timing.CancelWindowStartSeconds = 0.0f;
		Timing.CancelWindowEndSeconds = 0.0f;
		Timing.CanFireEarlySeconds = Timing.TotalDurationSeconds;
		Timing.bAllowsInputBuffering = true;
		Timing.BufferWindowStartSeconds = Timing.TotalDurationSeconds * 0.7f;
		break;

	default:
		break;
	}
	return Timing;
}

bool UCCB_CombatComponent::TryStartReload(bool bRequireEmptyMagazine, FText* OutFailureReason)
{
	AActor* Owner = GetOwner();
	UCCB_WeaponDefinition* Weapon = AuthoritativeWeaponDefinition;
	UObject* Provider = ResolveResourceProviderObject();
	ICCB_CombatResourceProvider* PortC = FCCB_PortResolver::ResolveResourceProvider(Provider);
	const bool bImplementsOld = Provider && Provider->GetClass()->ImplementsInterface(UCCB_ResourceProvider::StaticClass());
	if (!Owner || !Owner->HasAuthority() || !Weapon || !Provider
		|| WeaponActionState != ECCB_WeaponActionState::Ready
		|| (!bImplementsOld && !PortC))
	{
		if (OutFailureReason) *OutFailureReason = FText::FromString(TEXT("Reload requirements not met"));
		return false;
	}

	if (bImplementsOld)
	{
		FCCB_WeaponResourceSnapshot Snapshot;
		if (!ICCB_ResourceProvider::Execute_GetWeaponResourceSnapshot(Provider, Snapshot) || !Snapshot.bHasMagazine)
		{
			if (OutFailureReason) *OutFailureReason = FText::FromString(TEXT("Weapon has no magazine data"));
			return false;
		}
		if (bRequireEmptyMagazine && Snapshot.MagazineRounds >= FMath::Max(Snapshot.RoundsPerUse, 1))
		{
			if (OutFailureReason) *OutFailureReason = FText::FromString(TEXT("Magazine not empty"));
			return false;
		}

		FText FailureReason;
		if (!ICCB_ResourceProvider::Execute_CanReloadWeapon(Provider, -1, FailureReason))
		{
			if (OutFailureReason) *OutFailureReason = FailureReason.IsEmpty() ? FText::FromString(TEXT("Provider refused reload")) : FailureReason;
			return false;
		}
		bReloadWasEmpty = Snapshot.MagazineRounds <= 0;
	}
	else if (PortC)
	{
		// CORE-04: 纯 Port C 提供方必须显式支持换弹，否则在入口拒绝，避免播完换弹提交 0 发
		FText FailureReason;
		if (!PortC->CanReloadWeapon(-1, FailureReason))
		{
			if (OutFailureReason) *OutFailureReason = FailureReason.IsEmpty() ? FText::FromString(TEXT("Port C provider refused reload")) : FailureReason;
			return false;
		}
		bReloadWasEmpty = false;
	}

	if (bIsGuarding) SetGuarding(false);
	ResetMeleeComboState();
	ClearHeldAttackState();
	SetWeaponActionStateAuthority(ECCB_WeaponActionState::Reloading);

	const FCCB_WeaponHandlingConfiguration& Handling = GetResolvedHandlingConfiguration();
	const ECCB_ActionState TargetState = (Handling.ReloadStyle == ECCB_ReloadStyle::PerRound)
		? ECCB_ActionState::ReloadingStart
		: (bReloadWasEmpty ? ECCB_ActionState::ReloadingEmpty : ECCB_ActionState::ReloadingTactical);

	const FCCB_ActionTimingProfile Timing = BuildActionTimingProfile(TargetState);
	ActionStateMachine.RequestAction(TargetState, Timing, GetSynchronizedServerTimeSeconds());
	ActiveReloadPresentationType = ResolveReloadPresentationType(TargetState);
	MulticastPlayWeaponActionMontage(TargetState);
	return true;
}

void UCCB_CombatComponent::ExecuteCommitReload(int32 MaxRoundsToLoad)
{
	UObject* Provider = ResolveResourceProviderObject();
	if (!Provider) return;

	FCCB_ReloadCommitResult CommitResult;
	if (Provider->GetClass()->ImplementsInterface(UCCB_ResourceProvider::StaticClass()))
	{
		ICCB_ResourceProvider::Execute_CommitWeaponReload(Provider, MaxRoundsToLoad, CommitResult);
		if (CommitResult.bSuccess)
		{
			FCCB_WeaponResourceSnapshot Snapshot;
			if (ICCB_ResourceProvider::Execute_GetWeaponResourceSnapshot(Provider, Snapshot))
			{
				UpdateAuthoritativeAmmo(Snapshot.MagazineRounds, Snapshot.ReserveRounds);
			}
		}
	}
	else if (ICCB_CombatResourceProvider* PortC = FCCB_PortResolver::ResolveResourceProvider(Provider))
	{
		if (PortC->CommitWeaponReload(MaxRoundsToLoad, CommitResult) && CommitResult.bSuccess)
		{
			UpdateAuthoritativeAmmo(CommitResult.ResourceSnapshot.MagazineRounds,
				CommitResult.ResourceSnapshot.ReserveRounds);
		}
	}
}

void UCCB_CombatComponent::AdvanceOrFinishAction(ECCB_ActionState FinishedState, double CurrentServerTime)
{
	if (FinishedState == ECCB_ActionState::ReloadingStart)
	{
		const FCCB_ActionTimingProfile LoopTiming = BuildActionTimingProfile(ECCB_ActionState::ReloadingLoop);
		ActionStateMachine.RequestAction(ECCB_ActionState::ReloadingLoop, LoopTiming, CurrentServerTime);
		ActiveReloadPresentationType = ECCB_ReloadPresentationType::PerRoundInsert;
		MulticastPlayWeaponActionMontage(ECCB_ActionState::ReloadingLoop);
		return;
	}

	if (FinishedState == ECCB_ActionState::ReloadingLoop)
	{
		UObject* Provider = ResolveResourceProviderObject();
		FText FailureReason;
		bool bCanInsertAnother = false;
		if (Provider && Provider->GetClass()->ImplementsInterface(UCCB_ResourceProvider::StaticClass()))
		{
			bCanInsertAnother = ICCB_ResourceProvider::Execute_CanReloadWeapon(Provider, 1, FailureReason);
		}
		else if (ICCB_CombatResourceProvider* PortC = FCCB_PortResolver::ResolveResourceProvider(Provider))
		{
			bCanInsertAnother = PortC->CanReloadWeapon(1, FailureReason);
		}

		if (bCanInsertAnother && !ActionStateMachine.HasBufferedAction())
		{
			const FCCB_ActionTimingProfile LoopTiming = BuildActionTimingProfile(ECCB_ActionState::ReloadingLoop);
			ActionStateMachine.RequestAction(ECCB_ActionState::ReloadingLoop, LoopTiming, CurrentServerTime);
			ActiveReloadPresentationType = ECCB_ReloadPresentationType::PerRoundInsert;
			MulticastPlayWeaponActionMontage(ECCB_ActionState::ReloadingLoop);
			return;
		}

		const FCCB_ActionTimingProfile EndTiming = BuildActionTimingProfile(ECCB_ActionState::ReloadingEnd);
		ActionStateMachine.RequestAction(ECCB_ActionState::ReloadingEnd, EndTiming, CurrentServerTime);
		ActiveReloadPresentationType = ECCB_ReloadPresentationType::PerRoundEnd;
		MulticastPlayWeaponActionMontage(ECCB_ActionState::ReloadingEnd);
		return;
	}

	FinishWeaponAction();
}

void UCCB_CombatComponent::FinishWeaponAction()
{
	bReloadWasEmpty = false;
	ActiveReloadPresentationType = ECCB_ReloadPresentationType::None;
	bool bUnused = false;
	ActionStateMachine.CancelAction(GetSynchronizedServerTimeSeconds(), bUnused);
	ActionStateMachine.ForceReset();
	SetWeaponActionStateAuthority(ECCB_WeaponActionState::Ready);
}

void UCCB_CombatComponent::BeginCycleAfterSuccessfulAttack()
{
	if (!AuthoritativeWeaponDefinition || !GetOwner() || !GetOwner()->HasAuthority()) return;
	const float CycleSeconds = GetResolvedHandlingConfiguration().CycleSeconds;
	if (CycleSeconds <= 0.0f) return;

	ClearHeldAttackState();
	SetWeaponActionStateAuthority(ECCB_WeaponActionState::Cycling);

	const FCCB_ActionTimingProfile Timing = BuildActionTimingProfile(ECCB_ActionState::Cycling);
	ActionStateMachine.RequestAction(ECCB_ActionState::Cycling, Timing, GetSynchronizedServerTimeSeconds());
	MulticastPlayWeaponActionMontage(ECCB_ActionState::Cycling);
}

void UCCB_CombatComponent::SetWeaponActionStateAuthority(ECCB_WeaponActionState NewState)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || WeaponActionState == NewState) return;
	WeaponActionState = NewState;
	if (NewState == ECCB_WeaponActionState::Ready && !ActionStateMachine.IsIdle())
	{
		ActionStateMachine.ForceReset();
	}
	OnWeaponActionStateChanged.Broadcast(WeaponActionState);
	Owner->ForceNetUpdate();
}

void UCCB_CombatComponent::HandleServerSessionTimeout()
{
	ClearHeldAttackState();
}

FCCB_AttackResult UCCB_CombatComponent::ProcessServerAttack(
	FGameplayTag InputTag, const FCCB_AttackRequest& Request,
	const FCCB_MeleeComboNode* ComboNodeOverride, bool bIsComboTransition)
{
	CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][3.ProcessServerAttack] Start processing. InputTag=%s, FireSessionId=%u, ShotIndex=%u, ActionState=%d"),
		*InputTag.ToString(), Request.FireSessionId, Request.ShotIndexInSession, static_cast<int32>(WeaponActionState));

	FCCB_AttackRequest AuthoritativeRequest = Request;
	const float AuthAimAlpha = GetAuthoritativeAimAlpha(
		AuthoritativeRequest.ClientWorldTimeSeconds > 0.0f
			? AuthoritativeRequest.ClientWorldTimeSeconds
			: GetSynchronizedServerTimeSeconds());
	FCCB_AttackResult Result;
	Result.ClientSequence = AuthoritativeRequest.ClientSequence;
	Result.FireSessionId = AuthoritativeRequest.FireSessionId;
	Result.ShotIndexInSession = AuthoritativeRequest.ShotIndexInSession;
	Result.AimAlpha = AuthAimAlpha;
	PopulateShotPresentationMetadata(AuthoritativeRequest, Result);

	UCCB_AttackDefinition* Attack = nullptr;
	FCCB_AttackContext Context;
	FText FailureReason;

	{
		TRACE_CPUPROFILER_EVENT_SCOPE(CCB.Validate);
		if (!ValidateServerRequest(InputTag, AuthoritativeRequest, Attack, Result,
			ComboNodeOverride, bIsComboTransition))
		{
			CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][3.ProcessServerAttack REJECTED] ValidateServerRequest failed! ResultCode=%d"),
				static_cast<int32>(Result.ResultCode));
			RejectAttack(Result);
			return Result;
		}

		Context.InstigatorActor = GetOwner();
		Context.InstigatorController = Cast<APawn>(GetOwner())
			? Cast<APawn>(GetOwner())->GetController()
			: nullptr;
		Context.WeaponDefinition = AuthoritativeWeaponDefinition;
		Context.AttackDefinition = Attack;
		Context.ResourceProviderObject = ResolveResourceProviderObject();
		Context.Request = AuthoritativeRequest;
		if (ComboNodeOverride)
		{
			Context.DamageMultiplier = FMath::Max(ComboNodeOverride->DamageMultiplier, 0.1f);
			Context.PoiseMultiplier = FMath::Max(ComboNodeOverride->PoiseMultiplier, 0.1f);
			Context.OverrideMontageSection = ComboNodeOverride->MontageSection;
			Result.OverrideMontageSection = ComboNodeOverride->MontageSection;
		}

		CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][3.ProcessServerAttack] Validated OK. Attack=%s, Provider=%s"),
			Attack ? *Attack->GetName() : TEXT("None"),
			Context.ResourceProviderObject ? *Context.ResourceProviderObject->GetName() : TEXT("None"));

		for (const UCCB_ValidationModuleBase* Module : Attack->ValidationModules)
		{
			if (Module && !Module->Validate(Context, FailureReason))
			{
				CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][3.ProcessServerAttack REJECTED] ValidationModule failed: %s, Reason: %s"),
					*Module->GetName(), *FailureReason.ToString());
				Result = MakeFailure(AuthoritativeRequest,
					ECCB_AttackResultCode::ValidationFailed,
					CCB_Tags::Failure_InvalidRequest);
				RejectAttack(Result);
				return Result;
			}
		}
	}

	{
		TRACE_CPUPROFILER_EVENT_SCOPE(CCB.Cost);
		for (UCCB_CostModuleBase* Module : Attack->CostModules)
		{
			if (!Module) continue;

			FCCB_CostReceipt Receipt;
			const bool bCommitSucceeded = Module->Commit(Context, Receipt,
				FailureReason);
			CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][3.ProcessServerAttack] CostModule %s CommitResult=%d, Reason=%s"),
				*Module->GetName(), bCommitSucceeded, *FailureReason.ToString());
			if (Receipt.bCommitted)
			{
				Receipt.CostModule = Module;
				Context.CommittedCosts.Add(Receipt);
			}
			if (!bCommitSucceeded)
			{
				CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][3.ProcessServerAttack REJECTED] CostModule failed! Reason=%s"),
					*FailureReason.ToString());
				RollbackCosts(Context);
				TryStartReload(true);
				Result = MakeFailure(AuthoritativeRequest,
					ECCB_AttackResultCode::CostFailed,
					CCB_Tags::Failure_Cost);
				RejectAttack(Result);
				return Result;
			}
		}
	}

	PopulateAuthoritativeShotMetadata(Attack, Context, Result);

	LastAttackTimeByTag.Add(Attack->AttackTag,
		GetSynchronizedServerTimeSeconds());

	if (Attack->TargetingModule->ShouldDeferToAttackWindow())
	{
		ClearPendingDeferredAttack();
		PendingDeferredContext = Context;
		PendingDeferredResult = Result;
		PendingDeferredResult.ResultCode = ECCB_AttackResultCode::Success;
		bPendingDeferredAttack = true;
		// XMOD-01: 权威端同步广播结算委托，确保 Dedicated Server 逻辑稳定消费
		OnAuthoritativeAttackResolved.Broadcast(PendingDeferredResult);
		PresentAttack(Attack, PendingDeferredResult);

		const float FallbackDelay =
			Attack->TargetingModule->GetFallbackWindowDelaySeconds();
		if (FallbackDelay >= 0.0f && GetWorld())
		{
			GetWorld()->GetTimerManager().SetTimer(FallbackWindowBeginTimer, this,
				&ThisClass::HandleFallbackWindowBegin,
				FMath::Max(FallbackDelay, 0.001f), false);
		}
		return PendingDeferredResult;
	}

	const bool bIsPureInstantHitscan =
		Cast<UCCB_HitscanTargetingModule>(Attack->TargetingModule) != nullptr
		&& !Attack->TargetingModule->IsA<UCCB_BallisticTargetingModule>();

	TArray<FCCB_ValidatedHit> Hits;
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(CCB.Target);
		const bool bAcquired = Attack->TargetingModule->AcquireTargets(Context, Hits, FailureReason);
		CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][3.ProcessServerAttack] AcquireTargets bAcquired=%d, HitsCount=%d, Reason=%s"),
			bAcquired, Hits.Num(), *FailureReason.ToString());
		if (!bAcquired)
		{
			CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][3.ProcessServerAttack REJECTED] TargetingModule failed! Reason=%s"),
				*FailureReason.ToString());
			RollbackCosts(Context);
			Result = MakeFailure(AuthoritativeRequest,
				ECCB_AttackResultCode::TargetingFailed,
				CCB_Tags::Failure_Targeting);
			RejectAttack(Result);
			return Result;
		}

		Result.ValidatedHits = Hits;
		if (Hits.IsEmpty())
		{
			// CORE-07: 仅纯瞬时射线攻击在未命中战斗目标时执行环境碰撞射线，避免投射物/实体弹道在 t=0 瞬间爆炸
			if (bIsPureInstantHitscan)
			{
				if (UWorld* World = GetWorld())
				{
					FHitResult EnvHit;
					FCollisionQueryParams QueryParams(
						SCENE_QUERY_STAT(CCBAuthoritativeEnvHit), true, GetOwner());
					const FVector Start = Context.Request.AimOrigin;
					const FVector End = Start
						+ FVector(Result.ShotDirection).GetSafeNormal() * 10000.0f;
					if (World->LineTraceSingleByChannel(EnvHit, Start, End,
						CCB_Collision::GetCombatTraceChannel(), QueryParams) && EnvHit.bBlockingHit)
					{
						PopulateImpactPresentationMetadata(EnvHit, Result);
					}
				}
			}
		}
		else
		{
			PopulateImpactPresentationMetadata(Hits, Result);
		}
	}

	{
		TRACE_CPUPROFILER_EVENT_SCOPE(CCB.Effects);
		const bool bEffectsApplied = ApplyEffects(Context, Hits, Result, FailureReason);
		CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][3.ProcessServerAttack] ApplyEffects bApplied=%d, Reason=%s"),
			bEffectsApplied, *FailureReason.ToString());
		if (!bEffectsApplied)
		{
			CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][3.ProcessServerAttack REJECTED] ApplyEffects failed! Reason=%s"),
				*FailureReason.ToString());
			RollbackCosts(Context);
			Result = MakeFailure(AuthoritativeRequest,
				ECCB_AttackResultCode::EffectFailed,
				CCB_Tags::Failure_Targeting);
			RejectAttack(Result);
			return Result;
		}
	}

	Result.ResultCode = ECCB_AttackResultCode::Success;
	// XMOD-01: 权威端同步广播结算与命中委托（含 Dedicated Server）
	OnAuthoritativeAttackResolved.Broadcast(Result);
	if (Result.bHasImpact) OnAuthoritativeAttackImpact.Broadcast(Result);

	{
		TRACE_CPUPROFILER_EVENT_SCOPE(CCB.Present);
		CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][3.ProcessServerAttack SUCCESS] Calling PresentDebugHitscanTrajectory & PresentAttack"));
		PresentDebugHitscanTrajectory(Context, Result);
		// CORE-07: 仅纯瞬时射线在开火时刻立即广播近失压制；投射物/实体弹道由其自身飞行过程驱动
		if (bIsPureInstantHitscan) BroadcastSuppression(Context, Result);
		// CORE-15: 即时命中的受击表现随 MulticastAttackResolved 同包下发，不再双发 MulticastAttackImpact
		PresentAttack(Attack, Result);
	}
	BeginCycleAfterSuccessfulAttack();
	return Result;
}

void UCCB_CombatComponent::BroadcastSuppression(const FCCB_AttackContext& Context,
	const FCCB_AttackResult& Result)
{
	// CORE-15: 使用 UCCB_SuppressionComponent 轻量注册表替代全图 TActorIterator<APawn>，并校核友伤与静态掩体 LOS
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || !Context.InstigatorActor) return;
	if (Context.ResolvedShotDirection.IsNearlyZero()
		&& FVector(Result.ShotDirection).IsNearlyZero()) return;

	const FVector SegmentStart = Result.ShotOrigin;
	const FVector SegmentEnd = Result.bHasImpact
		? FVector(Result.ImpactLocation)
		: SegmentStart + FVector(Result.ShotDirection).GetSafeNormal() * 10000.0f;
	if (SegmentStart.ContainsNaN() || SegmentEnd.ContainsNaN()
		|| FVector::DistSquared(SegmentStart, SegmentEnd) < 1.0f) return;

	const UCCB_CombatRuleSet* ActiveRules = ResolveActiveCombatRuleSet();

	TArray<UCCB_SuppressionComponent*> RegisteredSuppressions;
	UCCB_SuppressionComponent::GetRegisteredComponentsInWorld(World, RegisteredSuppressions);
	if (RegisteredSuppressions.IsEmpty()) return;

	FCollisionQueryParams LosParams(SCENE_QUERY_STAT(CCBSuppressionLOS), false, Context.InstigatorActor);

	for (UCCB_SuppressionComponent* Suppression : RegisteredSuppressions)
	{
		if (!Suppression) continue;
		AActor* Candidate = Suppression->GetOwner();
		if (!IsValid(Candidate) || Candidate == Context.InstigatorActor) continue;

		if (ActiveRules)
		{
			FText UnusedReason;
			if (!ActiveRules->CanDamage(Context.InstigatorActor, Candidate, UnusedReason)) continue;
		}

		FVector EyesLocation = FVector::ZeroVector;
		FRotator EyesRotation = FRotator::ZeroRotator;
		Candidate->GetActorEyesViewPoint(EyesLocation, EyesRotation);

		FCCB_SuppressionEvent Event;
		if (!UCCB_SuppressionSolver::CheckNearMiss(EyesLocation, SegmentStart,
			SegmentEnd, Suppression->GetSuppressionConfig(), Event)) continue;

		const FVector ClosestPointOnBullet = FMath::ClosestPointOnSegment(EyesLocation, SegmentStart, SegmentEnd);
		FHitResult LosHit;
		if (World->LineTraceSingleByChannel(LosHit, ClosestPointOnBullet, EyesLocation, ECC_WorldStatic, LosParams)
			&& LosHit.bBlockingHit && LosHit.GetActor() != Candidate)
		{
			continue;
		}

		const float RulesetScale = ActiveRules
			? ActiveRules->GetCombatRulesForTarget(Candidate).SuppressionScale
			: 1.0f;
		Suppression->ApplyNearMiss(Event, RulesetScale);
	}
}

bool UCCB_CombatComponent::ValidateServerRequest(FGameplayTag InputTag,
	const FCCB_AttackRequest& Request, UCCB_AttackDefinition*& OutAttack,
	FCCB_AttackResult& OutFailure,
	const FCCB_MeleeComboNode* ComboNodeOverride, bool bIsComboTransition)
{
	OutAttack = nullptr;
	OutFailure = MakeFailure(Request,
		ECCB_AttackResultCode::InvalidRequest,
		CCB_Tags::Failure_InvalidRequest);

	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !InputTag.IsValid()
		|| !Request.AttackTag.IsValid())
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::Other, TEXT("Invalid owner, authority or tags"));
		return false;
	}
	if (WeaponActionState != ECCB_WeaponActionState::Ready)
	{
		OutFailure.ResultCode = ECCB_AttackResultCode::ActionBlocked;
		OutFailure.FailureTag = CCB_Tags::Failure_Cooldown;
		RecordValidationRejection(ECCB_ValidationRejectionReason::Other, TEXT("WeaponActionState not Ready"));
		return false;
	}
	if (!AuthoritativeWeaponDefinition)
	{
		OutFailure.ResultCode = ECCB_AttackResultCode::NoWeapon;
		RecordValidationRejection(ECCB_ValidationRejectionReason::Other, TEXT("No authoritative weapon definition"));
		return false;
	}

	// WeaponRevision reconciliation check (WP0.4 / WP0.5 / BUG-04)
	const uint32 ExpectedRevision = WeaponPublicState.Revision;
	if (!bIsComboTransition && AuthoritativeWeaponDefinition && (Request.WeaponRevision != 0 || ExpectedRevision > 0)
		&& Request.WeaponRevision != static_cast<uint16>(ExpectedRevision))
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::RevisionMismatch,
			FString::Printf(TEXT("WeaponRevision mismatch: Request=%u vs Server=%u"),
				Request.WeaponRevision, ExpectedRevision));
		OutFailure.ResultCode = ECCB_AttackResultCode::InvalidRequest;
		return false;
	}

	OutAttack = ComboNodeOverride
		? ResolveComboNodeAttackDefinition(AuthoritativeWeaponDefinition, *ComboNodeOverride, InputTag)
		: AuthoritativeWeaponDefinition->FindAttackForInputTagForAimState(InputTag, bServerAiming);
	if (!OutAttack || !OutAttack->AttackTag.MatchesTagExact(Request.AttackTag))
	{
		OutFailure.ResultCode = ECCB_AttackResultCode::NoAttack;
		RecordValidationRejection(ECCB_ValidationRejectionReason::Other, TEXT("Attack tag mismatch or attack not found"));
		return false;
	}

	FText DefinitionFailure;
	if (!OutAttack->IsDefinitionValid(DefinitionFailure)
		|| !IsFiniteVector(Request.AimOrigin)
		|| !IsFiniteVector(Request.AimDirection)
		|| Request.AimDirection.IsNearlyZero()
		|| !FMath::IsFinite(Request.ClientWorldTimeSeconds))
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::Other, TEXT("Attack definition invalid or non-finite request vector/time"));
		return false;
	}
	if (Request.FireSessionId == 0)
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::Other, TEXT("FireSessionId is 0"));
		return false;
	}

	// Server-driven melee combo transitions are gated by the authoritative combo graph timing.
	if (bIsComboTransition) return true;

	const FCCB_ValidationTolerances EffectiveTolerances = GetEffectiveValidationTolerances();
	const double ServerTime = GetSynchronizedServerTimeSeconds();
	const float RTTSeconds = GetAuthoritativeRTT();
	const float DynamicMaxAge = EffectiveTolerances.ComputeDynamicRequestAgeLimit(RTTSeconds);
	const double ClockUncertainty = GetClockSyncUncertainty();
	const float SafeMaxAge = FMath::Max(DynamicMaxAge, EffectiveTolerances.MaxRewindSeconds) + static_cast<float>(ClockUncertainty);
	const float SafeFutureTolerance = EffectiveTolerances.FutureRequestToleranceSeconds + static_cast<float>(ClockUncertainty);

	if (Request.ClientWorldTimeSeconds < ServerTime - SafeMaxAge
		|| Request.ClientWorldTimeSeconds > ServerTime + SafeFutureTolerance)
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::TimeError,
			FString::Printf(TEXT("Request timestamp %.4f outside dynamic window [%.4f, %.4f] (AgeLimit=%.4f, RTT=%.4f)"),
				Request.ClientWorldTimeSeconds, ServerTime - SafeMaxAge,
				ServerTime + SafeFutureTolerance, SafeMaxAge, RTTSeconds));
		return false;
	}

	FVector EyeLocation;
	FRotator EyeRotation;
	Owner->GetActorEyesViewPoint(EyeLocation, EyeRotation);
	const FVector AimDirection = FVector(Request.AimDirection).GetSafeNormal();

	const float OwnerSpeed = Owner->GetVelocity().Size2D();
	const float DynamicOriginTolerance = EffectiveTolerances.ComputeDynamicOriginTolerance(OwnerSpeed, RTTSeconds);

	const float DistFromEyesSq = FVector::DistSquared(EyeLocation, Request.AimOrigin);
	const float DistFromActorSq = FVector::DistSquared(Owner->GetActorLocation(), Request.AimOrigin);
	const float AllowedDistSq = FMath::Square(DynamicOriginTolerance);
	if (DistFromEyesSq > AllowedDistSq && DistFromActorSq > AllowedDistSq)
	{
		RecordValidationRejection(ECCB_ValidationRejectionReason::OriginError,
			FString::Printf(TEXT("Origin error (EyesDist=%.2f, ActorDist=%.2f) exceeds dynamic tolerance %.2f cm (Speed=%.1f, RTT=%.4f)"),
				FMath::Sqrt(DistFromEyesSq), FMath::Sqrt(DistFromActorSq), DynamicOriginTolerance, OwnerSpeed, RTTSeconds));
		return false;
	}

	const float SafeAngleTolerance = EffectiveTolerances.AimAngleToleranceDegrees;
	if (SafeAngleTolerance < 180.0f)
	{
		const float MinimumAimDot = FMath::Cos(FMath::DegreesToRadians(
			FMath::Clamp(SafeAngleTolerance, 0.0f, 180.0f)));

		FRotator CtrlRot = FRotator::ZeroRotator;
		if (const APawn* PawnOwner = Cast<APawn>(Owner))
		{
			if (AController* C = PawnOwner->GetController()) CtrlRot = C->GetControlRotation();
		}

		float BestDot = FVector::DotProduct(EyeRotation.Vector(), AimDirection);
		BestDot = FMath::Max(BestDot, FVector::DotProduct(CtrlRot.Vector(), AimDirection));

		FRotator HistoricalRot;
		if (SampleControlRotation(Request.ClientWorldTimeSeconds, HistoricalRot))
		{
			BestDot = FMath::Max(BestDot, FVector::DotProduct(HistoricalRot.Vector(), AimDirection));
		}

		if (BestDot < MinimumAimDot)
		{
			RecordValidationRejection(ECCB_ValidationRejectionReason::AngleError,
				FString::Printf(TEXT("Aim angle error: Dot=%.4f < MinDot=%.4f (AngleTolerance=%.2f deg)"),
					BestDot, MinimumAimDot, SafeAngleTolerance));
			return false;
		}
	}

	if (Request.FireSessionId == 0 || Request.ShotIndexInSession == 0)
	{
		if (const double* LastTime = LastAttackTimeByTag.Find(OutAttack->AttackTag))
		{
			const float JitterTolerance = FMath::Min(0.05f, FMath::Max(OutAttack->CooldownSeconds * 0.25f, 0.01f));
			if (ServerTime + JitterTolerance < *LastTime + FMath::Max(OutAttack->CooldownSeconds, 0.0f))
			{
				OutFailure.ResultCode = ECCB_AttackResultCode::Cooldown;
				OutFailure.FailureTag = CCB_Tags::Failure_Cooldown;
				RecordValidationRejection(ECCB_ValidationRejectionReason::Other, TEXT("Cooldown active"));
				return false;
			}
		}
	}

	if (AuthoritativeWeaponDefinition && AuthoritativeWeaponDefinition->Archetype)
	{
		const FCCB_FireModeConfig ModeCfg = GetCurrentFireModeConfig();
		FText ModeFailReason;
		if (!ServerFireModeValidator.ValidateModeShot(ModeCfg, Request.FireSessionId, Request.ShotIndexInSession,
			Request.ClientWorldTimeSeconds, ServerFireSessionStartTimeSeconds, ModeFailReason))
		{
			RecordValidationRejection(ECCB_ValidationRejectionReason::ModeViolation, ModeFailReason.ToString());
			OutFailure.ResultCode = ECCB_AttackResultCode::InvalidRequest;
			OutFailure.FailureTag = CCB_Tags::Failure_ModeViolation;
			return false;
		}
	}

	return true;
}

bool UCCB_CombatComponent::ApplyEffects(const FCCB_AttackContext& Context,
	const TArray<FCCB_ValidatedHit>& Hits, FCCB_AttackResult& InOutResult,
	FText& OutFailureReason) const
{
	if (!Context.AttackDefinition) return false;

	CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][ApplyEffects] HitsCount=%d, ConfiguredEffectModules=%d"),
		Hits.Num(), Context.AttackDefinition->EffectModules.Num());

	bool bAppliedAnyModule = false;
	for (const UCCB_EffectModuleBase* Module : Context.AttackDefinition->EffectModules)
	{
		if (Module)
		{
			bAppliedAnyModule = true;
			CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][ApplyEffects] Applying configured Module=%s"), *Module->GetName());
			if (!Module->ApplyEffects(Context, Hits, InOutResult, OutFailureReason)) return false;
		}
	}

	if (!bAppliedAnyModule && Context.AttackDefinition->BaseDamage > 0.0f)
	{
		CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][ApplyEffects] No valid EffectModules! Falling back to default DirectDamageEffectModule (BaseDamage=%f)"), Context.AttackDefinition->BaseDamage);
		if (const UCCB_DirectDamageEffectModule* DefaultDmgModule = GetDefault<UCCB_DirectDamageEffectModule>())
		{
			return DefaultDmgModule->ApplyEffects(Context, Hits, InOutResult, OutFailureReason);
		}
	}

	return true;
}

bool UCCB_CombatComponent::ResolveDeferredHits(
	const FCCB_AttackContext& Context, const TArray<FCCB_ValidatedHit>& Hits,
	FCCB_AttackResult& OutResult, const FHitResult* PrimaryImpact)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !Context.AttackDefinition) return false;

	OutResult = FCCB_AttackResult();
	OutResult.ClientSequence = Context.Request.ClientSequence;
	OutResult.FireSessionId = Context.Request.FireSessionId;
	OutResult.ShotIndexInSession = Context.Request.ShotIndexInSession;
	OutResult.AuthoritativeShotSequence = Context.AuthoritativeShotSequence;
	OutResult.ConsecutiveShotIndex = Context.ConsecutiveShotIndex;
	OutResult.AccuracyBloomDegrees = Context.AccuracyBloomDegrees;
	OutResult.bWasAiming = Context.bWasAiming;
	OutResult.AimAlpha = Context.AimAlpha;
	PopulateShotPresentationMetadata(Context.Request, OutResult);
	if (Context.bHasResolvedShotDirection) OutResult.ShotDirection = Context.ResolvedShotDirection;
	OutResult.ValidatedHits = Hits;
	if (PrimaryImpact)
	{
		PopulateImpactPresentationMetadata(*PrimaryImpact, OutResult);
	}
	else
	{
		PopulateImpactPresentationMetadata(Hits, OutResult);
	}
	FText FailureReason;
	if (!ApplyEffects(Context, Hits, OutResult, FailureReason))
	{
		OutResult.ResultCode = ECCB_AttackResultCode::EffectFailed;
		OutResult.FailureTag = CCB_Tags::Failure_Targeting;
		return false;
	}

	OutResult.ResultCode = ECCB_AttackResultCode::Success;
	if (OutResult.bHasImpact)
	{
		// XMOD-01: 延迟命中权威端同步广播（含 Dedicated Server）
		OnAuthoritativeAttackImpact.Broadcast(OutResult);
		PresentImpact(Context.AttackDefinition, OutResult);
	}
	return true;
}

void UCCB_CombatComponent::SetActiveAttackWindowIndex(int32 InWindowIndex)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	ActiveAttackWindowIndex = FMath::Max(0, InWindowIndex);
}

void UCCB_CombatComponent::OpenAttackWindow()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !bPendingDeferredAttack) return;
	UWorld* World = GetWorld();
	if (World)
	{
		World->GetTimerManager().ClearTimer(FallbackWindowBeginTimer);
		World->GetTimerManager().ClearTimer(FallbackWindowEndTimer);
	}
	bAttackWindowOpen = true;
	bUseIncrementalMeleeExecutor = false;
	LastAttackWindowStepTimeSeconds = World ? World->GetTimeSeconds() : 0.0;
	LastAttackWindowStepFrame = GFrameCounter;
	SetComponentTickEnabled(true);

	if (PendingDeferredContext.AttackDefinition)
	{
		if (const UCCB_MeleeSweepTargetingModule* MeleeModule =
			Cast<UCCB_MeleeSweepTargetingModule>(PendingDeferredContext.AttackDefinition->TargetingModule))
		{
			if (MeleeModule->HasBakedMeleeWindows())
			{
				bUseIncrementalMeleeExecutor = MeleeModule->BeginIncrementalWindow(
					PendingDeferredContext, ActiveMeleeWindowExecutor, ActiveAttackWindowIndex);
			}
		}
	}

	ExecutePendingAttackWindow(0.001f);
}

void UCCB_CombatComponent::TickAttackWindow()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !bPendingDeferredAttack || !bAttackWindowOpen) return;

	float StepDeltaSeconds = 1.0f / 60.0f;
	if (UWorld* World = GetWorld())
	{
		const double Now = World->GetTimeSeconds();
		if (LastAttackWindowStepTimeSeconds >= 0.0 && Now > LastAttackWindowStepTimeSeconds)
		{
			StepDeltaSeconds = static_cast<float>(Now - LastAttackWindowStepTimeSeconds);
		}
		else if (World->GetDeltaSeconds() > KINDA_SMALL_NUMBER)
		{
			StepDeltaSeconds = World->GetDeltaSeconds();
		}
		LastAttackWindowStepTimeSeconds = Now;
	}
	StepDeltaSeconds = FMath::Clamp(StepDeltaSeconds, 0.001f, 0.25f);
	LastAttackWindowStepFrame = GFrameCounter;
	ExecutePendingAttackWindow(StepDeltaSeconds);
}

void UCCB_CombatComponent::CloseAttackWindow()
{
	if (GetOwner() && GetOwner()->HasAuthority()) ClearPendingDeferredAttack();
}

void UCCB_CombatComponent::ExecutePendingAttackWindow(float StepDeltaSeconds)
{
	if (!bPendingDeferredAttack || !PendingDeferredContext.AttackDefinition
		|| !PendingDeferredContext.AttackDefinition->TargetingModule) return;

	TArray<FCCB_ValidatedHit> Hits;
	FText FailureReason;
	if (bUseIncrementalMeleeExecutor)
	{
		const UCCB_MeleeSweepTargetingModule* MeleeModule =
			Cast<UCCB_MeleeSweepTargetingModule>(PendingDeferredContext.AttackDefinition->TargetingModule);
		if (!MeleeModule || !MeleeModule->StepIncrementalTargets(
			PendingDeferredContext, ActiveMeleeWindowExecutor,
			FMath::Max(StepDeltaSeconds, 0.001f), Hits, FailureReason))
		{
			return;
		}
		// ActiveMeleeWindowExecutor::SwingRegistry enforces MaxHitsPerTarget & MaxTargetsPerSwing per swing
		Hits.RemoveAll([](const FCCB_ValidatedHit& Hit)
		{
			return !IsValid(Hit.TargetActor);
		});
	}
	else
	{
		if (!PendingDeferredContext.AttackDefinition->TargetingModule->AcquireTargets(
			PendingDeferredContext, Hits, FailureReason)) return;

		Hits.RemoveAll([this](const FCCB_ValidatedHit& Hit)
		{
			return !IsValid(Hit.TargetActor)
				|| PendingHitActors.Contains(Hit.TargetActor);
		});
	}

	if (Hits.IsEmpty()) return;

	for (const FCCB_ValidatedHit& Hit : Hits)
	{
		PendingHitActors.Add(Hit.TargetActor);
	}
	FCCB_AttackResult WindowResult;
	ResolveDeferredHits(PendingDeferredContext, Hits, WindowResult);
	PendingDeferredResult.TotalHealthDamage += WindowResult.TotalHealthDamage;
	PendingDeferredResult.TotalPoiseDamage += WindowResult.TotalPoiseDamage;
	PendingDeferredResult.ValidatedHits.Append(WindowResult.ValidatedHits);
}

void UCCB_CombatComponent::HandleFallbackWindowBegin()
{
	if (!bPendingDeferredAttack) return;
	ActiveAttackWindowIndex = 0;
	bAttackWindowOpen = true;
	bUseIncrementalMeleeExecutor = false;
	UWorld* World = GetWorld();
	LastAttackWindowStepTimeSeconds = World ? World->GetTimeSeconds() : 0.0;
	LastAttackWindowStepFrame = GFrameCounter;
	SetComponentTickEnabled(true);

	if (PendingDeferredContext.AttackDefinition)
	{
		if (const UCCB_MeleeSweepTargetingModule* MeleeModule =
			Cast<UCCB_MeleeSweepTargetingModule>(PendingDeferredContext.AttackDefinition->TargetingModule))
		{
			if (MeleeModule->HasBakedMeleeWindows())
			{
				bUseIncrementalMeleeExecutor = MeleeModule->BeginIncrementalWindow(
					PendingDeferredContext, ActiveMeleeWindowExecutor, ActiveAttackWindowIndex);
			}
		}
	}

	ExecutePendingAttackWindow(0.001f);

	const UCCB_TargetingModuleBase* TargetingModule =
		PendingDeferredContext.AttackDefinition
		? PendingDeferredContext.AttackDefinition->TargetingModule.Get()
		: nullptr;
	const float Duration = TargetingModule
		? TargetingModule->GetFallbackWindowDurationSeconds()
		: 0.0f;
	if (World && Duration > 0.0f)
	{
		World->GetTimerManager().SetTimer(FallbackWindowEndTimer, this,
			&ThisClass::HandleFallbackWindowEnd, Duration, false);
	}
	else
	{
		HandleFallbackWindowEnd();
	}
}

void UCCB_CombatComponent::HandleFallbackWindowEnd()
{
	CloseAttackWindow();
}

void UCCB_CombatComponent::RollbackCosts(
	const FCCB_AttackContext& Context) const
{
	for (int32 Index = Context.CommittedCosts.Num() - 1; Index >= 0; --Index)
	{
		const FCCB_CostReceipt& Receipt = Context.CommittedCosts[Index];
		if (UCCB_CostModuleBase* CostModule = Receipt.CostModule.Get())
		{
			CostModule->Rollback(Context, Receipt);
			continue;
		}

		UObject* Provider = Receipt.ProviderObject
			? Receipt.ProviderObject.Get()
			: Context.ResourceProviderObject.Get();
		if (Provider && Provider->GetClass()->ImplementsInterface(
			UCCB_ResourceProvider::StaticClass()))
		{
			ICCB_ResourceProvider::Execute_RollbackCost(Provider, Receipt);
		}
	}
}

void UCCB_CombatComponent::RejectAttack(const FCCB_AttackResult& Result)
{
	ClientAttackRejected(Result);
}

void UCCB_CombatComponent::ClientAttackRejected_Implementation(
	const FCCB_AttackResult& Result)
{
	// CORE-02: AttackTag -> FindAttackByTag; CORE-20: 移除 FindPropertyByName 反射覆写
	PredictionLedgerSubmodule.RollbackRejectedCommand(
		Result.ClientSequence,
		[this](FGameplayTag AttackTag) -> const UCCB_AttackDefinition*
		{
			const UCCB_WeaponDefinition* Weapon = GetWeaponDefinition();
			return Weapon ? Weapon->FindAttackByTag(AttackTag) : nullptr;
		},
		[this](FGameplayTag AttackTag) -> const UCCB_HitscanTargetingModule*
		{
			const UCCB_WeaponDefinition* Weapon = GetWeaponDefinition();
			const UCCB_AttackDefinition* Attack = Weapon ? Weapon->FindAttackByTag(AttackTag) : nullptr;
			return (Attack && Attack->TargetingModule) ? Cast<UCCB_HitscanTargetingModule>(Attack->TargetingModule) : LastLocalAccuracyModule.Get();
		});

	const FCCB_AuthoritativeCombatState& State = PredictionLedgerSubmodule.GetReconciledPredictedState();
	LastConsecutiveShotIndex = State.ConsecutiveShotIndex;
	LocalAccuracyBloomDegrees = State.AccuracyBloomDegrees;
	LastLocalAccuracyShotTimeSeconds = State.LastShotServerTimeSeconds;

	if (Result.ResultCode == ECCB_AttackResultCode::CostFailed
		&& Result.FireSessionId != 0
		&& Result.FireSessionId == LocalHeldFireSessionId)
	{
		FireControllerSubmodule.GetStateMachine().ReleaseTrigger(GetSynchronizedServerTimeSeconds());
		LocalHeldInputTag = FGameplayTag::EmptyTag;
		LocalHeldFireSessionId = 0;
		NextLocalHeldShotIndex = 0;
		bLocalSessionStartSent = false;
		NextLocalAutomaticFireTimeSeconds = 0.0;
	}
	OnAttackRejected.Broadcast(Result);
}

void UCCB_CombatComponent::UpdateAuthoritativeAmmo(int32 MagazineRounds, int32 ReserveRounds)
{
	FCCB_AuthoritativeCombatState State = PredictionLedgerSubmodule.GetLastAuthoritativeState();
	State.AuthoritativeMagazineRounds = MagazineRounds;
	State.AuthoritativeReserveRounds = ReserveRounds;
	PredictionLedgerSubmodule.SetAuthoritativeState(State);
}

void UCCB_CombatComponent::PresentAttack(
	UCCB_AttackDefinition* AttackDefinition, const FCCB_AttackResult& Result)
{
	const FCCB_CompactAttackPayload Payload = FCCB_CompactAttackPayload::FromAttackResult(Result, Result.AuthoritativeShotSequence);
	MulticastAttackResolved(AttackDefinition, Payload);
}

void UCCB_CombatComponent::PresentImpact(
	UCCB_AttackDefinition* AttackDefinition, const FCCB_AttackResult& Result)
{
	const FCCB_CompactAttackPayload Payload = FCCB_CompactAttackPayload::FromAttackResult(Result, Result.AuthoritativeShotSequence);
	MulticastAttackImpact(AttackDefinition, Payload);
}

void UCCB_CombatComponent::PresentDebugHitscanTrajectory(
	const FCCB_AttackContext& Context, const FCCB_AttackResult& Result)
{
#if ENABLE_DRAW_DEBUG
	if (Context.AttackDefinition && Context.AttackDefinition->TargetingModule
		&& Context.AttackDefinition->TargetingModule->IsA<UCCB_BallisticTargetingModule>()) return;

	const UCCB_HitscanTargetingModule* Hitscan = Context.AttackDefinition
		? Cast<UCCB_HitscanTargetingModule>(
			Context.AttackDefinition->TargetingModule)
		: nullptr;
	const bool bShouldDraw = Hitscan && (Hitscan->bDrawDebugTrajectory || UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory);
	CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][4.PresentTrajectory] Hitscan=%s, bDrawDebugTrajectory=%d, bGlobalDrawDebugTrajectory=%d, bShouldDraw=%d"),
		Hitscan ? *Hitscan->GetName() : TEXT("None"),
		Hitscan ? static_cast<int32>(Hitscan->bDrawDebugTrajectory) : -1,
		static_cast<int32>(UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory),
		static_cast<int32>(bShouldDraw));
	if (!bShouldDraw) return;

	const FVector TraceStart = FVector(Context.Request.AimOrigin);
	const FVector ShotDirection = Hitscan->ResolveShotDirection(Context);
	if (TraceStart.ContainsNaN() || ShotDirection.IsNearlyZero())
	{
		CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][4.PresentTrajectory REJECTED] NaN TraceStart or Zero ShotDirection!"));
		return;
	}

	int32 EffectiveMaxPenetrations = 0;
	float EffectivePenDamageMult = 1.0f;
	Hitscan->ResolveEffectivePenetration(Context, EffectiveMaxPenetrations, EffectivePenDamageMult);

	const float TrajectoryDuration = UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory
		? FMath::Max(UCCB_HitscanTargetingModule::GlobalDebugTrajectoryDuration, 0.0f)
		: FMath::Max(Hitscan->DebugTrajectoryDuration, 0.0f);
	const float TrajectoryThickness = UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory
		? FMath::Max(UCCB_HitscanTargetingModule::GlobalDebugTrajectoryThickness, 0.1f)
		: FMath::Max(Hitscan->DebugTrajectoryThickness, 0.1f);

	auto ResolveSegmentEndpoint = [&](UWorld* World, const FVector& Dir, FVector& OutEnd, bool& bOutBlocked)
	{
		OutEnd = TraceStart + Dir * FMath::Max(Hitscan->Range, 1.0f);
		bOutBlocked = false;
		if (!World) return;

		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CCBDebugHitscanEndpoint), true, Context.InstigatorActor);
		TArray<FHitResult> TraceHits;
		World->LineTraceMultiByChannel(TraceHits, TraceStart, OutEnd, CCB_Collision::GetCombatTraceChannel(), QueryParams);

		int32 WorldStaticHits = 0;
		const FName StopPenetrationTag(TEXT("StopBulletPenetration"));
		for (const FHitResult& Hit : TraceHits)
		{
			if (!Hit.bBlockingHit || Hit.GetActor() == Context.InstigatorActor) continue;
			UPrimitiveComponent* HitComp = Hit.Component.Get();
			if (!HitComp) continue;

			const bool bHardStop = HitComp->ComponentHasTag(StopPenetrationTag);
			const bool bWorldStatic = (HitComp->GetCollisionObjectType() == ECC_WorldStatic);
			if (bHardStop || (bWorldStatic && (++WorldStaticHits > EffectiveMaxPenetrations)))
			{
				OutEnd = Hit.ImpactPoint;
				bOutBlocked = true;
				break;
			}
		}
	};

	if (const UCCB_ShotgunTargetingModule* Shotgun = Cast<UCCB_ShotgunTargetingModule>(Hitscan))
	{
		UWorld* World = GetWorld();
		const int32 Count = FMath::Clamp(Shotgun->PelletCount, 1, 32);
		TArray<FCCB_DebugTrajectorySegment> Segments;
		Segments.Reserve(Count);
		for (int32 i = 0; i < Count; ++i)
		{
			const FVector PelletDir = Shotgun->ResolvePelletDirection(Context, i);
			if (PelletDir.IsNearlyZero()) continue;

			FVector PelletEnd = FVector::ZeroVector;
			bool bBlocked = false;
			ResolveSegmentEndpoint(World, PelletDir, PelletEnd, bBlocked);

			FCCB_DebugTrajectorySegment& Seg = Segments.AddDefaulted_GetRef();
			Seg.TraceStart = FVector_NetQuantize(TraceStart);
			Seg.TraceEnd = FVector_NetQuantize(PelletEnd);
			Seg.bBlockingHit = bBlocked;
		}
		// CORE-15: 霰弹多弹丸调试轨迹合并为单次批量 Multicast RPC（替代至多 32 次单独 RPC）
		if (!Segments.IsEmpty())
		{
			MulticastDrawDebugHitscanTrajectories(
				Segments,
				Hitscan->DebugTrajectoryColor.ToFColor(true),
				Hitscan->DebugHitColor.ToFColor(true),
				TrajectoryDuration,
				1.0f);
		}
		return;
	}

	FVector TraceEnd = FVector::ZeroVector;
	bool bBlockingHit = false;
	ResolveSegmentEndpoint(GetWorld(), ShotDirection, TraceEnd, bBlockingHit);

	if (!bBlockingHit && !Result.ValidatedHits.IsEmpty())
	{
		const FHitResult& HitResult = Result.ValidatedHits.Last().HitResult;
		if (HitResult.bBlockingHit && !HitResult.ImpactPoint.ContainsNaN())
		{
			TraceEnd = HitResult.ImpactPoint;
			bBlockingHit = true;
		}
	}

	CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][4.PresentTrajectory] Sending Multicast: Start=%s, End=%s, bBlockingHit=%d, Duration=%f, Thickness=%f"),
		*TraceStart.ToString(), *TraceEnd.ToString(), static_cast<int32>(bBlockingHit), TrajectoryDuration, TrajectoryThickness);

	MulticastDrawDebugHitscanTrajectory(
		FVector_NetQuantize(TraceStart), FVector_NetQuantize(TraceEnd),
		bBlockingHit, Hitscan->DebugTrajectoryColor.ToFColor(true),
		Hitscan->DebugHitColor.ToFColor(true),
		TrajectoryDuration,
		TrajectoryThickness);
#else
	(void)Context;
	(void)Result;
#endif
}

void UCCB_CombatComponent::MulticastDrawDebugHitscanTrajectory_Implementation(
	FVector_NetQuantize TraceStart, FVector_NetQuantize TraceEnd,
	bool bBlockingHit, FColor TraceColor, FColor HitColor,
	float Duration, float Thickness)
{
#if ENABLE_DRAW_DEBUG
	UWorld* World = GetWorld();
	CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_FIRE_LOG][5.MulticastTrajectory] Received on NetMode=%d, World=%s, Start=%s, End=%s"),
		World ? static_cast<int32>(World->GetNetMode()) : -1,
		World ? *World->GetName() : TEXT("None"),
		*TraceStart.ToString(), *TraceEnd.ToString());
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	const float SafeDuration = FMath::Max(Duration, 0.0f);
	const float SafeThickness = FMath::Max(Thickness, 0.1f);
	DrawDebugLine(World, FVector(TraceStart), FVector(TraceEnd), TraceColor,
		false, SafeDuration, 0, SafeThickness);
	DrawDebugPoint(World, FVector(TraceEnd), SafeThickness * 4.0f,
		bBlockingHit ? HitColor : TraceColor, false, SafeDuration, 0);
#else
	(void)TraceStart;
	(void)TraceEnd;
	(void)bBlockingHit;
	(void)TraceColor;
	(void)HitColor;
	(void)Duration;
	(void)Thickness;
#endif
}

void UCCB_CombatComponent::MulticastDrawDebugHitscanTrajectories_Implementation(
	const TArray<FCCB_DebugTrajectorySegment>& Segments,
	FColor TraceColor, FColor HitColor,
	float Duration, float Thickness)
{
#if ENABLE_DRAW_DEBUG
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	const float SafeDuration = FMath::Max(Duration, 0.0f);
	const float SafeThickness = FMath::Max(Thickness, 0.1f);
	const int32 SafeCount = FMath::Min(Segments.Num(), 32);
	for (int32 i = 0; i < SafeCount; ++i)
	{
		const FCCB_DebugTrajectorySegment& Seg = Segments[i];
		DrawDebugLine(World, FVector(Seg.TraceStart), FVector(Seg.TraceEnd), TraceColor,
			false, SafeDuration, 0, SafeThickness);
		DrawDebugPoint(World, FVector(Seg.TraceEnd), SafeThickness * 4.0f,
			Seg.bBlockingHit ? HitColor : TraceColor, false, SafeDuration, 0);
	}
#else
	(void)Segments;
	(void)TraceColor;
	(void)HitColor;
	(void)Duration;
	(void)Thickness;
#endif
}

void UCCB_CombatComponent::MulticastAttackResolved_Implementation(
	UCCB_AttackDefinition* AttackDefinition, const FCCB_CompactAttackPayload& Payload)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(CCB.Present);
	if (!AttackDefinition || GetNetMode() == NM_DedicatedServer) return;

	FCCB_AttackResult Result;
	Payload.ToAttackResult(Result);

	bool bSuppressLocalPresentation = false;
	const AActor* Owner = GetOwner();
	const APawn* OwnerPawn = Cast<APawn>(Owner);
	if (Owner && !Owner->HasAuthority() && OwnerPawn && OwnerPawn->IsLocallyControlled())
	{
		bSuppressLocalPresentation = true;
		FCCB_PredictedShotCommand* Cmd = PredictionLedgerSubmodule.FindCommandBySessionIndex16(
			Payload.FireSessionId, Payload.ShotIndexInSession);
		if (Cmd)
		{
			// CORE-02: 比对 AttackTag（而非 InputTag），且不在此处提前 PruneCommand（交由 ClientAckShotSession 统一对账裁剪）
			if (Cmd->Request.AttackTag.MatchesTagExact(AttackDefinition->AttackTag))
			{
				Cmd->bPresentationHandled = true;
			}
			else
			{
				PredictionLedgerSubmodule.DiscardCommand(Cmd->Request.ClientSequence);
			}
		}
	}

	FCCB_AttackContext Context;
	Context.InstigatorActor = GetOwner();
	Context.InstigatorController = OwnerPawn ? OwnerPawn->GetController() : nullptr;
	Context.WeaponDefinition = AuthoritativeWeaponDefinition;
	Context.AttackDefinition = AttackDefinition;
	Context.Request.FireSessionId = Result.FireSessionId;
	Context.Request.ShotIndexInSession = Result.ShotIndexInSession;
	Context.Request.AimOrigin = Result.ShotOrigin;
	Context.Request.AimDirection = Result.ShotDirection;
	Context.ResolvedShotDirection = Result.ShotDirection;
	Context.bHasResolvedShotDirection = true;
	Context.bWasAiming = Result.bWasAiming;
	Context.OverrideMontageSection = Result.OverrideMontageSection;

	if (!bSuppressLocalPresentation)
	{
		if (Owner && !Owner->HasAuthority() && Context.AttackDefinition && Cast<UCCB_BallisticTargetingModule>(Context.AttackDefinition->TargetingModule))
		{
			Context.AttackDefinition->TargetingModule->SpawnPredictedCosmetic(Context);
		}

		for (const UCCB_PresentationModuleBase* Module : AttackDefinition->PresentationModules)
		{
			if (Module) Module->PlayPresentation(Context, Result);
		}
		OnCosmeticShotFired.Broadcast(Context, Result, false);
	}

	OnAttackResolved.Broadcast(Result);

	// CORE-15: 即时命中在同一多播包内触发受击表现与 OnAttackImpact，消除双发 MulticastAttackImpact 带宽开销
	if (Result.bHasImpact)
	{
		for (const UCCB_PresentationModuleBase* Module : AttackDefinition->ImpactPresentationModules)
		{
			if (Module) Module->PlayPresentation(Context, Result);
		}
		OnAttackImpact.Broadcast(Result);
	}
}

void UCCB_CombatComponent::MulticastAttackImpact_Implementation(
	UCCB_AttackDefinition* AttackDefinition, const FCCB_CompactAttackPayload& Payload)
{
	if (!AttackDefinition || !((Payload.Flags & (1 << 1)) != 0) || GetNetMode() == NM_DedicatedServer) return;

	FCCB_AttackResult Result;
	Payload.ToAttackResult(Result);

	FCCB_AttackContext Context;
	Context.InstigatorActor = GetOwner();
	APawn* OwnerPawn = Cast<APawn>(GetOwner());
	Context.InstigatorController = OwnerPawn ? OwnerPawn->GetController() : nullptr;
	Context.WeaponDefinition = AuthoritativeWeaponDefinition;
	Context.AttackDefinition = AttackDefinition;
	Context.Request.FireSessionId = Result.FireSessionId;
	Context.Request.ShotIndexInSession = Result.ShotIndexInSession;
	Context.Request.AimOrigin = Result.ShotOrigin;
	Context.Request.AimDirection = Result.ShotDirection;
	Context.ResolvedShotDirection = Result.ShotDirection;
	Context.bHasResolvedShotDirection = true;
	Context.bWasAiming = Result.bWasAiming;
	Context.OverrideMontageSection = Result.OverrideMontageSection;

	for (const UCCB_PresentationModuleBase* Module : AttackDefinition->ImpactPresentationModules)
	{
		if (Module) Module->PlayPresentation(Context, Result);
	}

	OnAttackImpact.Broadcast(Result);
}

UObject* UCCB_CombatComponent::ResolveResourceProviderObject() const
{
	auto IsProvider = [](const UObject* Object)
	{
		return Object && (Object->GetClass()->ImplementsInterface(
			UCCB_ResourceProvider::StaticClass()) || FCCB_PortResolver::ResolveResourceProvider(const_cast<UObject*>(Object)) != nullptr);
	};

	if (IsProvider(ResourceProviderObject)) return ResourceProviderObject;

	AActor* Owner = GetOwner();
	if (IsProvider(Owner)) return Owner;
	if (Owner)
	{
		TInlineComponentArray<UActorComponent*> OwnerComponents;
		Owner->GetComponents(OwnerComponents);
		for (UActorComponent* Component : OwnerComponents)
		{
			if (IsProvider(Component)) return Component;
		}
	}

	APawn* Pawn = Cast<APawn>(Owner);
	AController* Controller = Pawn ? Pawn->GetController() : nullptr;
	if (IsProvider(Controller)) return Controller;
	if (Controller)
	{
		TInlineComponentArray<UActorComponent*> Components;
		Controller->GetComponents(Components);
		for (UActorComponent* Component : Components)
		{
			if (IsProvider(Component)) return Component;
		}
	}
	return nullptr;
}

int32 UCCB_CombatComponent::GetPredictedAvailableAmmo() const
{
	// CORE-02: 本地非权威客户端扣除未确认预测弹药，防止空仓超射；回退分支基于权威快照扣除，杜绝二次扣减
	const bool bClientUnacked = !HasAuthority() && IsOwnerLocallyControlled();
	const int32 UnackedCost = bClientUnacked ? PredictionLedgerSubmodule.GetTotalUnackedAmmoCost() : 0;

	if (UObject* Provider = ResolveResourceProviderObject())
	{
		FCCB_WeaponResourceSnapshot Snapshot;
		if (TryGetWeaponResourceSnapshotFromObject(Provider, Snapshot))
		{
			if (Snapshot.bHasMagazine) return FMath::Max(0, Snapshot.MagazineRounds - UnackedCost);
			// 无弹匣武器（投掷物等）：用 ReserveRounds（背包堆叠数量）作为状态机可用余量，防止恒返回 0 阻塞发射
			return FMath::Max(0, Snapshot.ReserveRounds - UnackedCost);
		}
	}
	return FMath::Max(0, PredictionLedgerSubmodule.GetLastAuthoritativeState().AuthoritativeMagazineRounds - UnackedCost);
}

double UCCB_CombatComponent::GetSynchronizedServerTimeSeconds() const
{
	const UWorld* World = GetWorld();
	if (!World) return 0.0;
	if (HasAuthority()) return World->GetTimeSeconds();

	// Fallback to GameState's replicated server time when ClockSync has no samples yet
	double FallbackServerTime = World->GetTimeSeconds();
	if (const AGameStateBase* GS = World->GetGameState())
	{
		const double GSTime = GS->GetServerWorldTimeSeconds();
		if (GSTime > 0.0) FallbackServerTime = GSTime;
	}

	return ClockSync.EstimateServerTime(World->GetTimeSeconds(), FallbackServerTime);
}

double UCCB_CombatComponent::GetSmoothedClockSyncRTT() const
{
	return ClockSync.GetSmoothedRTT();
}

double UCCB_CombatComponent::GetClockSyncUncertainty() const
{
	// CORE-05: 服务端侧基于 GetAuthoritativeRTT() * 0.5 估算时钟不确定度（避免恒返回 0.0）
	if (HasAuthority())
	{
		if (SimulatedRTT < 0.0f && IsOwnerLocallyControlled()) return 0.0;
		return FMath::Clamp(static_cast<double>(GetAuthoritativeRTT()) * 0.5, 0.0, 0.25);
	}
	return ClockSync.GetClockSyncUncertainty();
}

float UCCB_CombatComponent::GetAuthoritativeAimAlpha(
	double ServerTimeSeconds) const
{
	const UCCB_WeaponDefinition* Weapon = AuthoritativeWeaponDefinition;
	if (!Weapon || !Weapon->AimConfiguration.bCanAim) return 0.0f;

	const float TargetAlpha = bServerAiming ? 1.0f : 0.0f;
	const FCCB_WeaponHandlingConfiguration& Handling = GetResolvedHandlingConfiguration();
	const float TransitionSeconds = bServerAiming
		? FMath::Max(Handling.AimInSeconds, 0.0f)
		: FMath::Max(Handling.AimOutSeconds, 0.0f);
	if (TransitionSeconds <= UE_KINDA_SMALL_NUMBER) return TargetAlpha;

	const double ElapsedSeconds = FMath::Max(
		ServerTimeSeconds - ServerAimTransitionStartTimeSeconds, 0.0);
	const float TransitionAlpha = FMath::Clamp(
		static_cast<float>(ElapsedSeconds / TransitionSeconds), 0.0f, 1.0f);
	return FMath::Clamp(
		FMath::Lerp(ServerAimTransitionStartAlpha, TargetAlpha,
			TransitionAlpha),
		0.0f, 1.0f);
}

bool UCCB_CombatComponent::IsNewerSequence(
	uint32 Candidate, uint32 Baseline) const
{
	return UCCB_NetworkHardeningSolver::IsSequenceNewerU16(Candidate, Baseline);
}

void UCCB_CombatComponent::RecordControlRotationSample(
	double TimeSeconds, const FRotator& Rotation)
{
	// CORE-20: 30Hz 采样 + O(1) 固定容量环形缓冲（32 样本 ≈ 1.07s），消除 RemoveAt(0) 内存搬移
	if (ControlRotationCount > 0)
	{
		const int32 LatestIdx = (ControlRotationHead - 1 + ControlRotationHistoryCapacity) % ControlRotationHistoryCapacity;
		if (TimeSeconds < ControlRotationSamples[LatestIdx].TimeSeconds)
		{
			ControlRotationHead = 0;
			ControlRotationCount = 0;
		}
		else if (TimeSeconds - ControlRotationSamples[LatestIdx].TimeSeconds < ControlRotationSampleIntervalSeconds)
		{
			return;
		}
	}

	FCCB_ControlRotationSample& WriteSlot = ControlRotationSamples[ControlRotationHead];
	WriteSlot.TimeSeconds = TimeSeconds;
	WriteSlot.Pitch = FRotator::NormalizeAxis(Rotation.Pitch);
	WriteSlot.Yaw = FRotator::NormalizeAxis(Rotation.Yaw);
	ControlRotationHead = (ControlRotationHead + 1) % ControlRotationHistoryCapacity;
	if (ControlRotationCount < ControlRotationHistoryCapacity) ++ControlRotationCount;
}

bool UCCB_CombatComponent::SampleControlRotation(
	double RequestedTimeSeconds, FRotator& OutRotation) const
{
	if (ControlRotationCount <= 0) return false;

	const int32 LatestIdx = (ControlRotationHead - 1 + ControlRotationHistoryCapacity) % ControlRotationHistoryCapacity;
	const int32 OldestIdx = (ControlRotationHead - ControlRotationCount + ControlRotationHistoryCapacity) % ControlRotationHistoryCapacity;
	const double LatestTime = ControlRotationSamples[LatestIdx].TimeSeconds;
	const double OldestTime = ControlRotationSamples[OldestIdx].TimeSeconds;
	if (LatestTime <= OldestTime) return false;

	const double ClampedTime = FMath::Clamp(RequestedTimeSeconds, OldestTime, LatestTime);
	for (int32 k = ControlRotationCount - 1; k >= 0; --k)
	{
		const int32 Idx = (OldestIdx + k) % ControlRotationHistoryCapacity;
		if (ControlRotationSamples[Idx].TimeSeconds <= ClampedTime)
		{
			OutRotation = FRotator(
				ControlRotationSamples[Idx].Pitch,
				ControlRotationSamples[Idx].Yaw,
				0.0f);
			return true;
		}
	}
	return false;
}

void UCCB_CombatComponent::ClearHeldAttackState()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ServerSessionTimeoutTimer);
	}
	ServerHeldInputTag = FGameplayTag::EmptyTag;
	ActiveServerFireSessionId = 0;
	HighestServerProcessedShotIndex = 0;
	ServerProcessedShotMask = 0;
	bHasServerProcessedShotInSession = false;
}

void UCCB_CombatComponent::ClearPendingDeferredAttack()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FallbackWindowBeginTimer);
		World->GetTimerManager().ClearTimer(FallbackWindowEndTimer);
	}
	ActiveMeleeWindowExecutor.EndSwing();
	bUseIncrementalMeleeExecutor = false;
	ActiveAttackWindowIndex = 0;
	LastAttackWindowStepTimeSeconds = -1.0;
	LastAttackWindowStepFrame = 0;
	bAttackWindowOpen = false;
	bPendingDeferredAttack = false;
	PendingDeferredContext = FCCB_AttackContext();
	PendingDeferredResult = FCCB_AttackResult();
	PendingHitActors.Reset();
}

void UCCB_CombatComponent::ConfigureCombatCollision() const
{
	AActor* Owner = GetOwner();
	if (!Owner) return;

	const FName CombatHitboxTag(TEXT("CombatHitbox"));
	const FName HitboxTag(TEXT("Hitbox"));
	const FName HurtboxTag(TEXT("Hurtbox"));
	TInlineComponentArray<UPrimitiveComponent*> PrimitiveComponents;
	Owner->GetComponents(PrimitiveComponents);

	bool bHasValidSkeletalOrExplicitHitbox = false;
	for (UPrimitiveComponent* Primitive : PrimitiveComponents)
	{
		if (!Primitive || Primitive->GetCollisionEnabled() == ECollisionEnabled::NoCollision) continue;
		if (Primitive->ComponentHasTag(CombatHitboxTag) || Primitive->ComponentHasTag(HitboxTag) || Primitive->ComponentHasTag(HurtboxTag))
		{
			bHasValidSkeletalOrExplicitHitbox = true;
			break;
		}
		if (const USkeletalMeshComponent* SkelComp = Cast<USkeletalMeshComponent>(Primitive))
		{
			if (SkelComp->GetSkeletalMeshAsset() != nullptr && SkelComp->GetPhysicsAsset() != nullptr)
			{
				bHasValidSkeletalOrExplicitHitbox = true;
				break;
			}
		}
	}

	for (UPrimitiveComponent* Primitive : PrimitiveComponents)
	{
		if (Primitive && Primitive->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
		{
			const bool bExplicitHitbox =
				Primitive->ComponentHasTag(CombatHitboxTag)
				|| Primitive->ComponentHasTag(HitboxTag)
				|| Primitive->ComponentHasTag(HurtboxTag);
			const USkeletalMeshComponent* SkelComp = Cast<USkeletalMeshComponent>(Primitive);
			const bool bValidSkeletalHitbox = SkelComp && SkelComp->GetSkeletalMeshAsset() != nullptr && SkelComp->GetPhysicsAsset() != nullptr;
			const bool bFallbackCapsule = !bHasValidSkeletalOrExplicitHitbox && Primitive->IsA(UCapsuleComponent::StaticClass());

			const bool bAllowCombatTrace = bExplicitHitbox || bValidSkeletalHitbox || bFallbackCapsule;
			Primitive->SetCollisionResponseToChannel(
				CCB_Collision::GetCombatTraceChannel(),
				bAllowCombatTrace ? ECR_Block : ECR_Ignore);
		}
	}
}

void UCCB_CombatComponent::PopulateAuthoritativeShotMetadata(
	UCCB_AttackDefinition* AttackDefinition, FCCB_AttackContext& InOutContext,
	FCCB_AttackResult& InOutResult)
{
	++NextAuthoritativeShotSequence;
	if (NextAuthoritativeShotSequence == 0) ++NextAuthoritativeShotSequence;

	const double ServerTime = GetSynchronizedServerTimeSeconds();

	// Sequence boundary reset when switching weapon or attack tag
	const bool bWeaponChanged = (LastAuthoritativeShotWeapon.Get() != AuthoritativeWeaponDefinition);
	const bool bTagChanged = !LastAuthoritativeShotAttackTag.MatchesTagExact(
		AttackDefinition ? AttackDefinition->AttackTag : FGameplayTag::EmptyTag);
	if (bWeaponChanged || bTagChanged)
	{
		LastConsecutiveShotIndex = -1;
		AuthoritativeAccuracyBloomDegrees = 0.0f;
		LastAuthoritativeShotTimeSeconds = -1.0;
	}

	const UCCB_HitscanTargetingModule* AccuracyModule = AttackDefinition
		? Cast<UCCB_HitscanTargetingModule>(AttackDefinition->TargetingModule)
		: nullptr;

	if (AccuracyModule && LastAuthoritativeAccuracyModule.Get() != AccuracyModule)
	{
		AuthoritativeAccuracyBloomDegrees = 0.0f;
		LastAuthoritativeShotTimeSeconds = -1.0;
	}

	int32 DummyMagazineRounds = 0;
	float ShotBloomUsed = 0.0f;

	// Shared pure step function across client and server (Gabriel Gambetta Pillar 2 / R2)
	FCCB_PredictionLedger::StepShotCombatState(
		AttackDefinition,
		AccuracyModule,
		ServerTime,
		0, // Ammo deduction committed via CostModules
		DummyMagazineRounds,
		LastConsecutiveShotIndex,
		AuthoritativeAccuracyBloomDegrees,
		LastAuthoritativeShotTimeSeconds,
		ShotBloomUsed);

	LastAuthoritativeAccuracyModule = const_cast<UCCB_HitscanTargetingModule*>(AccuracyModule);
	LastAuthoritativeAccuracyShotTimeSeconds = ServerTime;

	InOutContext.AccuracyBloomDegrees = ShotBloomUsed;
	InOutResult.AccuracyBloomDegrees = ShotBloomUsed;

	InOutContext.AuthoritativeShotSequence = NextAuthoritativeShotSequence;
	InOutContext.ConsecutiveShotIndex = LastConsecutiveShotIndex;
	InOutContext.bWasAiming = bServerAiming;
	const float AuthAimAlpha = GetAuthoritativeAimAlpha(
		InOutContext.Request.ClientWorldTimeSeconds > 0.0f
			? InOutContext.Request.ClientWorldTimeSeconds
			: GetSynchronizedServerTimeSeconds());
	InOutContext.AimAlpha = AuthAimAlpha;
	InOutResult.AuthoritativeShotSequence = NextAuthoritativeShotSequence;
	InOutResult.FireSessionId = InOutContext.Request.FireSessionId;
	InOutResult.ShotIndexInSession = InOutContext.Request.ShotIndexInSession;
	InOutResult.ConsecutiveShotIndex = LastConsecutiveShotIndex;
	InOutResult.bWasAiming = bServerAiming;
	InOutResult.AimAlpha = AuthAimAlpha;
	PopulateShotPresentationMetadata(InOutContext.Request, InOutResult);

	if (AccuracyModule)
	{
		const FVector SpreadDirection = AccuracyModule->ResolveShotDirection(InOutContext);
		InOutContext.ResolvedShotDirection = SpreadDirection;
		InOutContext.bHasResolvedShotDirection = true;
		InOutResult.ShotDirection = SpreadDirection.IsNearlyZero()
			? FVector::ForwardVector
			: SpreadDirection;
	}

	LastAuthoritativeShotWeapon = AuthoritativeWeaponDefinition;
	LastAuthoritativeShotAttackTag = AttackDefinition
		? AttackDefinition->AttackTag
		: FGameplayTag::EmptyTag;
	LastAuthoritativeShotTimeSeconds = ServerTime;

	// CORE-15: 复用带缓存的 ResolveAttachmentDefinition 解析消音配件，避免漏判非 AssetManager 消音器
	for (const FCCB_WeaponAttachmentState& AttachState : WeaponPublicState.Attachments)
	{
		if (!AttachState.AttachmentId.IsValid()) continue;
		if (const UCCB_AttachmentDefinition* AttachDef = ResolveAttachmentDefinition(AttachState.AttachmentId))
		{
			if (AttachDef->MuzzleData.bIsSuppressed)
			{
				InOutContext.ActivePayloadTags.AddTag(CCB_Tags::State_Suppressed);
			}
		}
	}
}

void UCCB_CombatComponent::PopulatePredictedAccuracy(
	UCCB_AttackDefinition* AttackDefinition, FCCB_AttackContext& InOutContext,
	FCCB_AttackResult& InOutResult)
{
	const UCCB_HitscanTargetingModule* AccuracyModule = AttackDefinition
		? Cast<UCCB_HitscanTargetingModule>(AttackDefinition->TargetingModule)
		: nullptr;
	if (!AccuracyModule) return;

	if (LastLocalAccuracyModule.Get() != AccuracyModule)
	{
		LocalAccuracyBloomDegrees = 0.0f;
		LastLocalAccuracyShotTimeSeconds = -1.0;
	}
	// CORE-02: 与服务端及对账写回统一使用同步服务器时钟域
	const double CurrentTime = GetSynchronizedServerTimeSeconds();
	int32 DummyMag = 0;
	int32 DummyConsecutive = InOutContext.ConsecutiveShotIndex;
	float ShotBloomUsed = 0.0f;

	FCCB_PredictionLedger::StepShotCombatState(
		AttackDefinition,
		AccuracyModule,
		CurrentTime,
		0,
		DummyMag,
		DummyConsecutive,
		LocalAccuracyBloomDegrees,
		LastLocalAccuracyShotTimeSeconds,
		ShotBloomUsed);

	InOutContext.AccuracyBloomDegrees = ShotBloomUsed;
	InOutResult.AccuracyBloomDegrees = ShotBloomUsed;
	LastLocalAccuracyShotTimeSeconds = CurrentTime;
	LastLocalAccuracyModule = const_cast<UCCB_HitscanTargetingModule*>(AccuracyModule);
}

void UCCB_CombatComponent::AccumulateUserCounterRecoil(float UserPitchDeltaDegrees, float UserYawDeltaDegrees)
{
	ViewKickSubmodule.SetUserRecoilCompensation(bCompensatePitchUserPull, bCompensateYawUserPull);
	ViewKickSubmodule.AccumulateUserCounterRecoil(UserPitchDeltaDegrees, UserYawDeltaDegrees);
}

void UCCB_CombatComponent::ResetLocalRecoil()
{
	ViewKickSubmodule.Reset();
	const float AimTarget = AimStanceSubmodule.IsAiming() ? 1.0f : 0.0f;
	if (FMath::IsNearlyEqual(AimStanceSubmodule.GetAimAlpha(), AimTarget, 0.001f))
	{
		AimStanceSubmodule.SetAimAlphaImmediate(AimTarget);
	}
}

bool UCCB_CombatComponent::IsOwnerLocallyControlled() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->IsLocallyControlled()) return false;
	const AController* Controller = Pawn->GetController();
	return Controller && Controller->IsLocalController();
}

void UCCB_CombatComponent::ServerSendClockSyncPing_Implementation(uint8 PingId, double ClientSendTimeSeconds)
{
	const UWorld* World = GetWorld();
	const double ServerTime = World ? World->GetTimeSeconds() : 0.0;
	CCB_FIRE_LOG(LogCoreCombat, TEXT("[ClockSync] Server received Ping! PingId=%u, ClientSendTime=%.4f, ServerTime=%.4f"), PingId, ClientSendTimeSeconds, ServerTime);
	ClientReceiveClockSyncPong(PingId, ClientSendTimeSeconds, ServerTime);
}

void UCCB_CombatComponent::ClientReceiveClockSyncPong_Implementation(uint8 PingId, double ClientSendTimeSeconds, double ServerTimeSeconds)
{
	const UWorld* World = GetWorld();
	const double ClientReceiveTime = World ? World->GetTimeSeconds() : 0.0;
	ClockSync.ProcessPong(PingId, ClientSendTimeSeconds, ServerTimeSeconds, ClientReceiveTime);
	CCB_FIRE_LOG(LogCoreCombat, TEXT("[ClockSync] Client received Pong! PingId=%u, SendTime=%.4f, RecvTime=%.4f, ServerTime=%.4f, Offset=%.4f, SampleCount=%d"),
		PingId, ClientSendTimeSeconds, ClientReceiveTime, ServerTimeSeconds, ClockSync.GetSmoothedOffset(), ClockSync.GetSampleCount());
}
