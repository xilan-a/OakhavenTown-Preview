#pragma once

#include "CoreMinimal.h"
#include "Abilities/Tasks/AbilityTask.h"
#include "GameplayTagContainer.h"
#include "ActiveGameplayEffectHandle.h"
#include "CGAS_WaitCooldownChange.generated.h"

class AActor;
class UAbilitySystemComponent;
struct FActiveGameplayEffect;
struct FGameplayEffectRemovalInfo;
struct FGameplayEffectSpec;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FCGAS_CooldownBeginDelegate, FGameplayTag, CooldownTag, float, TimeRemaining);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FCGAS_CooldownEndDelegate, FGameplayTag, CooldownTag);

/**
 * Ability Task that tracks cooldown tags and broadcasts begin/end events for UI binding.
 *
 * "Begin" fires when an incoming GameplayEffect grants any of the watched tags (so UI can
 * read the cooldown duration). "End" fires when the tag count drops back to zero (so UI can
 * un-gray the skill icon).
 */
UCLASS()
class COREGAS_API UCGAS_WaitCooldownChange : public UAbilityTask
{
	GENERATED_BODY()

public:
	UCGAS_WaitCooldownChange(const FObjectInitializer& ObjectInitializer);

	/** Broadcast when a cooldown starts. TimeRemaining is the remaining duration of the longest matching active GE. */
	UPROPERTY(BlueprintAssignable)
	FCGAS_CooldownBeginDelegate OnCooldownBegin;

	/** Broadcast when the last matching cooldown tag count drops to zero. */
	UPROPERTY(BlueprintAssignable)
	FCGAS_CooldownEndDelegate OnCooldownEnd;

	/**
	 * @param CooldownTags  One or more cooldown tags to watch (typically the Granted Tags on your cooldown GE).
	 * @param OptionalASC   Override the ASC; defaults to the ability's ASC.
	 * @note For UI / non-Ability callers, prefer UCGAS_AsyncTaskCooldownChanged::ListenForCooldownChange.
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Ability|Tasks",
		meta = (HidePin = "OwningAbility", DefaultToSelf = "OwningAbility", BlueprintInternalUseOnly = "TRUE"))
	static UCGAS_WaitCooldownChange* WaitCooldownChange(
		UGameplayAbility* OwningAbility,
		FName TaskInstanceName,
		UPARAM(meta = (Categories = "Cooldown,State,Status,Sim")) FGameplayTagContainer CooldownTags,
		UAbilitySystemComponent* OptionalASC = nullptr);

	virtual void Activate() override;
	virtual void OnDestroy(bool AbilityEnded) override;

	/** [CGAS-P2-07] 改名消除对 UAbilityTask 非虚方法 ShouldBroadcastAbilityTaskDelegates 的同名隐藏 */
	bool CanBroadcastCooldownDelegates() const;

private:
	struct FTrackedEffectHandles
	{
		FDelegateHandle StackHandle;
		FDelegateHandle TimeHandle;
		FDelegateHandle RemovedHandle;
	};

	FGameplayTagContainer CooldownTagsToWatch;

	TWeakObjectPtr<UAbilitySystemComponent> WatchedASC;
	TWeakObjectPtr<AActor> BoundOwnerActor;

	TMap<FGameplayTag, FDelegateHandle> TagEventHandles;
	FDelegateHandle GEAddedHandle;
	TMap<FActiveGameplayEffectHandle, FTrackedEffectHandles> ActiveEffectHandles;

	/** Compute the longest remaining duration across all active GEs whose GrantedTags match CooldownTag. */
	float GetLongestRemainingDuration(const FGameplayTag& CooldownTag) const;
	double GetCurrentWorldTime(const UAbilitySystemComponent* ASC) const;

	/** [CGAS-P1-04] 跟踪已触发冷却开始但未结束的标签及预计结束时间戳 (WorldTime + TimeRemaining) */
	TSet<FGameplayTag> ActiveCooldownTags;
	TMap<FGameplayTag, double> LastReportedEndTimes;

	void BindActiveEffectRefreshDelegates(UAbilitySystemComponent* ASC, FActiveGameplayEffectHandle ActiveHandle);
	void UnbindAllActiveEffectDelegates(UAbilitySystemComponent* ASC);
	void EvaluateAndBroadcastCooldownRefresh(const FGameplayTagContainer& GrantedTags, FActiveGameplayEffectHandle ActiveHandle);

	void OnCooldownTagChanged(const FGameplayTag CooldownTag, int32 NewCount);
	void OnActiveGameplayEffectAddedToSelf(UAbilitySystemComponent* Target, const FGameplayEffectSpec& SpecApplied, FActiveGameplayEffectHandle ActiveHandle);
	void OnActiveEffectStackChanged(FActiveGameplayEffectHandle ActiveHandle, int32 NewStackCount, int32 PreviousStackCount);
	void OnActiveEffectTimeChanged(FActiveGameplayEffectHandle ActiveHandle, float NewStartTime, float NewDuration);
	void OnActiveEffectRemoved(const FGameplayEffectRemovalInfo& RemovalInfo);

	UFUNCTION()
	void HandleOwnerEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason);

#if WITH_DEV_AUTOMATION_TESTS
	friend class FCGAS_WaitCooldownChangeTest;
#endif
};
