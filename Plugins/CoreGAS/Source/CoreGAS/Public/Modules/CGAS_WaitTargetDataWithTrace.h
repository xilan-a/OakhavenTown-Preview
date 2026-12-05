#pragma once

#include "CoreMinimal.h"
#include "Abilities/Tasks/AbilityTask.h"
#include "CollisionQueryParams.h"
#include "CGAS_WaitTargetDataWithTrace.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FCGASWaitTargetDataDelegate, const FGameplayAbilityTargetDataHandle&, Data);

/**
 * Custom Ability Task to instantly perform a line trace and return target data.
 * Ideal for hitscan weapons, interactions, or instant line-of-sight checks.
 */
UCLASS()
class COREGAS_API UCGAS_WaitTargetDataWithTrace : public UAbilityTask
{
	GENERATED_BODY()

public:
	UCGAS_WaitTargetDataWithTrace(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(BlueprintAssignable)
	FCGASWaitTargetDataDelegate ValidData;

	UPROPERTY(BlueprintAssignable)
	FCGASWaitTargetDataDelegate Cancelled;

	/**
	 * Perform a line trace and wait for the target data.
	 * @param MaxRange The maximum distance of the trace.
	 * @param TraceProfile The collision profile to use.
	 * @param bAimFromCamera If true, traces from the player's camera view. If false, traces from the avatar's forward vector.
	 * @param bServerAuthoritative If true, only the authority traces and broadcasts ValidData.
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Ability|Tasks", meta = (HidePin = "OwningAbility", DefaultToSelf = "OwningAbility", BlueprintInternalUseOnly = "TRUE"))
	static UCGAS_WaitTargetDataWithTrace* WaitTargetDataWithTrace(
		UGameplayAbility* OwningAbility, 
		FName TaskInstanceName, 
		float MaxRange = 5000.f, 
		FName TraceProfile = NAME_None,
		ECollisionChannel TraceChannel = ECC_Visibility,
		bool bAimFromCamera = true,
		bool bServerAuthoritative = false);

	virtual void Activate() override;
	virtual void OnDestroy(bool bInOwnerFinished) override;

	static bool IsReplicatedTargetDataValidForServer(
		const FGameplayAbilityTargetDataHandle& DataHandle,
		const AActor* Avatar,
		float MaxRange,
		FName TraceProfile,
		ECollisionChannel TraceChannel);

protected:
	void PerformTraceAndNotify();
	void OnTargetDataReplicatedCallback(const FGameplayAbilityTargetDataHandle& DataHandle, FGameplayTag ActivationTag);
	void GetTraceStartAndEnd(FVector& OutStart, FVector& OutEnd) const;

	float MaxRange;
	FName TraceProfile;
	ECollisionChannel TraceChannel;
	bool bAimFromCamera;
	bool bServerAuthoritative;
};
