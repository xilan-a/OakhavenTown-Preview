#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "CGAS_GameplayAbility.generated.h"

class UCGAS_AbilitySystemComponent;

/**
 * Custom base Gameplay Ability class
 */
UCLASS()
class COREGAS_API UCGAS_GameplayAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UCGAS_GameplayAbility();

	virtual void OnAvatarSet(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) override;
	virtual void PreActivate(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, FOnGameplayAbilityEnded::FDelegate* OnGameplayAbilityEndedDelegate, const FGameplayEventData* TriggerEventData = nullptr) override;
	virtual void NotifyAvatarDestroyed() override;

	virtual bool CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, OUT FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
	virtual bool CheckCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, OUT FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	/** [CGAS-P1-08] 显式激活失败通知入口（由 ASC::NotifyAbilityFailed 在本地激活失败时触发，避免只读 CheckCost/CheckCooldown 产生蓝图副作用） */
	void NotifyCostCheckFailed() const;
	void NotifyCooldownCheckFailed() const;

	/**
	 * Overridden to expose reliable "ended" and "cancelled" hooks to Blueprint/child C++.
	 * Default GAS handles tag removal, cooldown flow and task cleanup for us — this override
	 * is purely a side-effect seam (rollback montages, restore camera, clear UI prompts, ...).
	 */
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	/** Called when cost check fails. Blueprint implementable to show UI warnings. */
	UFUNCTION(BlueprintImplementableEvent, Category = "CoreGAS|Ability")
	void K2_OnCostCheckFailed() const;

	/** Called when cooldown check fails. Blueprint implementable to show UI warnings. */
	UFUNCTION(BlueprintImplementableEvent, Category = "CoreGAS|Ability")
	void K2_OnCooldownCheckFailed() const;

	/** Fires for every EndAbility path (normal completion, external cancel, owner death, ASC teardown). */
	UFUNCTION(BlueprintImplementableEvent, Category = "CoreGAS|Ability", meta = (DisplayName = "On Ability Ended"))
	void K2_OnAbilityEnded(bool bWasCancelled);

	/** Fires only when the ability was cancelled mid-execution. Ideal for "rollback" side effects (stop montage, fade UI, restore camera). */
	UFUNCTION(BlueprintImplementableEvent, Category = "CoreGAS|Ability", meta = (DisplayName = "On Ability Cancelled"))
	void K2_OnAbilityCancelled();

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Ability")
	TObjectPtr<ACharacter> CachedCharacter;

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Ability")
	TObjectPtr<APlayerController> CachedController;

	/** Cached CoreGAS ASC owning this ability. Populated in OnAvatarSet / PreActivate for fast access. */
	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Ability")
	TObjectPtr<UCGAS_AbilitySystemComponent> CachedASC;

private:
	void RefreshCachedActorInfo(const FGameplayAbilityActorInfo* ActorInfo);
};
