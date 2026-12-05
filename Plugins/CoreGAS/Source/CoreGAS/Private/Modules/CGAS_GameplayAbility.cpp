#include "Modules/CGAS_GameplayAbility.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"

UCGAS_GameplayAbility::UCGAS_GameplayAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
}

void UCGAS_GameplayAbility::OnAvatarSet(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	Super::OnAvatarSet(ActorInfo, Spec);
	RefreshCachedActorInfo(ActorInfo);
}

void UCGAS_GameplayAbility::PreActivate(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	FOnGameplayAbilityEnded::FDelegate* OnGameplayAbilityEndedDelegate,
	const FGameplayEventData* TriggerEventData)
{
	Super::PreActivate(Handle, ActorInfo, ActivationInfo, OnGameplayAbilityEndedDelegate, TriggerEventData);
	// [CGAS-P1-08] 覆盖 InstancedPerExecution 及换壳场景，确保激活期缓存指针有效
	RefreshCachedActorInfo(ActorInfo);
}

void UCGAS_GameplayAbility::NotifyAvatarDestroyed()
{
	CachedCharacter = nullptr;
	Super::NotifyAvatarDestroyed();
}

void UCGAS_GameplayAbility::RefreshCachedActorInfo(const FGameplayAbilityActorInfo* ActorInfo)
{
	if (ActorInfo)
	{
		CachedCharacter = Cast<ACharacter>(ActorInfo->AvatarActor.Get());
		CachedController = ActorInfo->PlayerController.Get();
		CachedASC = Cast<UCGAS_AbilitySystemComponent>(ActorInfo->AbilitySystemComponent.Get());
	}
	else
	{
		CachedCharacter = nullptr;
		CachedController = nullptr;
		CachedASC = nullptr;
	}
}

bool UCGAS_GameplayAbility::CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, OUT FGameplayTagContainer* OptionalRelevantTags) const
{
	// [CGAS-P1-08] 保持只读查询纯洁，不在 CanActivateAbility / UI 轮询路径触发蓝图副作用
	return Super::CheckCost(Handle, ActorInfo, OptionalRelevantTags);
}

bool UCGAS_GameplayAbility::CheckCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, OUT FGameplayTagContainer* OptionalRelevantTags) const
{
	// [CGAS-P1-08] 保持只读查询纯洁，实际激活失败提示改由 ASC::NotifyAbilityFailed -> NotifyCooldownCheckFailed 触发
	return Super::CheckCooldown(Handle, ActorInfo, OptionalRelevantTags);
}

void UCGAS_GameplayAbility::NotifyCostCheckFailed() const
{
	K2_OnCostCheckFailed();
}

void UCGAS_GameplayAbility::NotifyCooldownCheckFailed() const
{
	K2_OnCooldownCheckFailed();
}

void UCGAS_GameplayAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	// [CGAS-P1-08] 防止重复 EndAbility 或非法状态二次触发蓝图收尾钩子
	if (!IsEndAbilityValid(Handle, ActorInfo)) return;

	// Fire hooks BEFORE Super so Blueprints can inspect state that Super is about to clean up
	// (e.g. active montage, owned tags, cached pointers).
	if (bWasCancelled)
	{
		K2_OnAbilityCancelled();
	}
	K2_OnAbilityEnded(bWasCancelled);

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
