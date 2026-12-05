// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "GameplayTagContainer.h"
#include "ActiveGameplayEffectHandle.h"
#include "CGAS_AsyncTaskCooldownChanged.generated.h"

class AActor;
class UAbilitySystemComponent;
struct FGameplayEffectRemovalInfo;
struct FGameplayEffectSpec;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FCGAS_OnCooldownChangedAsync, FGameplayTag, CooldownTag, float, TimeRemaining, float, Duration);

/**
 * Blueprint Async Action for UMG Widgets and Blueprint scripts to monitor cooldowns without needing an OwningAbility.
 */
UCLASS(BlueprintType, meta = (ExposedAsyncProxy = AsyncTask))
class COREGAS_API UCGAS_AsyncTaskCooldownChanged : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	/** Broadcast when a cooldown begins or refreshes */
	UPROPERTY(BlueprintAssignable)
	FCGAS_OnCooldownChangedAsync OnCooldownBegin;

	/** Broadcast when cooldown finishes (tag count drops to 0) */
	UPROPERTY(BlueprintAssignable)
	FCGAS_OnCooldownChangedAsync OnCooldownEnd;

	/**
	 * Listens for cooldown tag changes on an AbilitySystemComponent. Suitable for UMG widgets.
	 * @param AbilitySystemComponent The ASC to watch
	 * @param InCooldownTags Container of cooldown tags to monitor
	 * @param bUseServerCooldown If true, only authoritative/server cooldown updates are broadcast
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Tasks", meta = (BlueprintInternalUseOnly = "true"))
	static UCGAS_AsyncTaskCooldownChanged* ListenForCooldownChange(
		UAbilitySystemComponent* AbilitySystemComponent,
		UPARAM(meta = (Categories = "Cooldown,State,Status,Sim")) FGameplayTagContainer InCooldownTags,
		bool bUseServerCooldown = false);

	/** Explicitly terminates the listener and cleans up delegates */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Tasks")
	void EndTask();

	virtual void Activate() override;
	virtual void SetReadyToDestroy() override;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FCGAS_AsyncTaskCooldownChangedTest;
#endif

protected:
	struct FTrackedEffectHandles
	{
		FDelegateHandle StackHandle;
		FDelegateHandle TimeHandle;
		FDelegateHandle RemovedHandle;
	};

	TWeakObjectPtr<UAbilitySystemComponent> WatchedASC;
	TWeakObjectPtr<AActor> BoundOwnerActor;
	FGameplayTagContainer CooldownTags;
	bool bServerOnly = false;

	TMap<FGameplayTag, FDelegateHandle> TagEventHandles;
	FDelegateHandle GEAddedHandle;
	TMap<FActiveGameplayEffectHandle, FTrackedEffectHandles> ActiveEffectHandles;
	TSet<FGameplayTag> ActiveCooldownTags;
	/** [CGAS-P1-04] 记录预计结束时间戳 (WorldTime + TimeRemaining)，避免刷新冷却被旧剩余时间误吞 */
	TMap<FGameplayTag, double> LastReportedEndTimes;

	double GetCurrentWorldTime(const UAbilitySystemComponent* ASC) const;
	void BindActiveEffectRefreshDelegates(UAbilitySystemComponent* ASC, FActiveGameplayEffectHandle ActiveHandle);
	void UnbindAllActiveEffectDelegates(UAbilitySystemComponent* ASC);
	void EvaluateAndBroadcastCooldownRefresh(const FGameplayTagContainer& GrantedTags, FActiveGameplayEffectHandle ActiveHandle);

	void OnCooldownTagChanged(const FGameplayTag CooldownTag, int32 NewCount);
	void OnActiveGameplayEffectAddedToSelf(UAbilitySystemComponent* Target, const FGameplayEffectSpec& SpecApplied, FActiveGameplayEffectHandle ActiveHandle);
	void OnActiveEffectStackChanged(FActiveGameplayEffectHandle ActiveHandle, int32 NewStackCount, int32 PreviousStackCount);
	void OnActiveEffectTimeChanged(FActiveGameplayEffectHandle ActiveHandle, float NewStartTime, float NewDuration);
	void OnActiveEffectRemoved(const FGameplayEffectRemovalInfo& RemovalInfo);
	void GetCooldownDurationAndRemaining(const FGameplayTag& CooldownTag, float& OutTimeRemaining, float& OutDuration) const;

	UFUNCTION()
	void HandleOwnerEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason);
};
