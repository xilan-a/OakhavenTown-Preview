// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Data/CCB_HitZoneProfile.h"
#include "Types/CCB_LagCompensationTypes.h"
#include "Components/Submodules/CCB_HistoricalTargetTrack.h"
#include "CCB_LagCompensationSubsystem.generated.h"

class UCapsuleComponent;
class USkeletalMeshComponent;
class UCCB_StateTagsComponent;

/**
 * Server-authoritative Lag Compensation World Subsystem.
 * Performs centralized frame sampling of registered combatant bones,
 * maintaining a bounded circular history buffer for analytical historical hit validation.
 */
UCLASS()
class CORECOMBAT_API UCCB_LagCompensationSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr uint8 MaxAllowedClientInterpDelayMs = 100;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// UTickableWorldSubsystem / FTickableGameObject interface
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UCCB_LagCompensationSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override;

	/** Authoritative registration of a target for centralized lag compensation */
	void RegisterTarget(
		AActor* TargetActor,
		const UCCB_HitZoneProfile* HitZoneProfile = nullptr,
		ECCB_RewindPrecision Precision = ECCB_RewindPrecision::Full);

	/** Authoritative unregistration */
	void UnregisterTarget(AActor* TargetActor);

	/** Queries historical hitscan ray against all registered targets at requested server time minus clamped interpolation delay */
	bool QueryRewindHit(
		double RequestedServerTimeSeconds,
		const FVector& RayStart,
		const FVector& RayEnd,
		float MaxRewindSeconds,
		FCCB_RewindHitResult& OutHitResult,
		AActor*& OutHitActor,
		const AActor* IgnoreActor = nullptr,
		uint8 ClientInterpDelayMs = 0,
		TSet<AActor*>* OutUnavailableActors = nullptr) const;

	/** Queries historical hitscan ray against all registered targets, returning all hits sorted by distance */
	bool QueryRewindHitsMulti(
		double RequestedServerTimeSeconds,
		const FVector& RayStart,
		const FVector& RayEnd,
		float MaxRewindSeconds,
		TArray<FCCB_RewindHitResult>& OutHitResults,
		TArray<AActor*>& OutHitActors,
		const AActor* IgnoreActor = nullptr,
		uint8 ClientInterpDelayMs = 0,
		TSet<AActor*>* OutUnavailableActors = nullptr) const;

	/** Samples the historical snapshot of a single actor at requested server time */
	bool SampleActorHistory(AActor* TargetActor, double RequestedServerTimeSeconds, FCCB_TargetFrameSnapshot& OutSnapshot) const;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FRegisteredTargetInfo
	{
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<const UCCB_HitZoneProfile> Profile;
		TWeakObjectPtr<UCCB_StateTagsComponent> StateTags;
		TWeakObjectPtr<USkeletalMeshComponent> CachedSkelMesh;
		TWeakObjectPtr<UCapsuleComponent> CachedCapsule;
		ECCB_RewindPrecision Precision = ECCB_RewindPrecision::Full;
		FCCB_HistoricalTargetTrack Track;
	};

	void CaptureTargetSnapshot(FRegisteredTargetInfo& TargetInfo, double CurrentServerTime);

	TMap<TWeakObjectPtr<AActor>, FRegisteredTargetInfo> ActiveTargets;
};
