#include "Modules/CGAS_WaitCooldownChange.h"
#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

UCGAS_WaitCooldownChange::UCGAS_WaitCooldownChange(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

UCGAS_WaitCooldownChange* UCGAS_WaitCooldownChange::WaitCooldownChange(
	UGameplayAbility* OwningAbility,
	FName TaskInstanceName,
	FGameplayTagContainer CooldownTags,
	UAbilitySystemComponent* OptionalASC)
{
	UCGAS_WaitCooldownChange* Task = nullptr;
	if (OwningAbility)
	{
		Task = NewAbilityTask<UCGAS_WaitCooldownChange>(OwningAbility, TaskInstanceName);
	}
	else
	{
		Task = NewObject<UCGAS_WaitCooldownChange>(OptionalASC ? static_cast<UObject*>(OptionalASC) : GetTransientPackage());
	}

	Task->CooldownTagsToWatch = CooldownTags;
	Task->WatchedASC = OptionalASC;
	return Task;
}

void UCGAS_WaitCooldownChange::Activate()
{
	if (!WatchedASC.IsValid())
	{
		WatchedASC = AbilitySystemComponent.Get();
	}

	UAbilitySystemComponent* ASC = WatchedASC.Get();
	if (!ASC || CooldownTagsToWatch.IsEmpty())
	{
		EndTask();
		return;
	}

	// [CGAS-P1-04 / P2-07] 独立（无 OwningAbility）使用时监听 Owner EndPlay，防止委托与对象泄漏
	if (!Ability)
	{
		if (AActor* OwnerActor = ASC->GetOwnerActor())
		{
			BoundOwnerActor = OwnerActor;
			OwnerActor->OnEndPlay.AddDynamic(this, &UCGAS_WaitCooldownChange::HandleOwnerEndPlay);
		}
	}

	// Hook tag count events for "end" broadcasts (fires when count crosses 0).
	for (const FGameplayTag& CooldownTag : CooldownTagsToWatch)
	{
		FDelegateHandle Handle = ASC->RegisterGameplayTagEvent(CooldownTag, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &UCGAS_WaitCooldownChange::OnCooldownTagChanged);
		TagEventHandles.Add(CooldownTag, Handle);
	}

	// Hook GE-added events for "begin" broadcasts (so we can report TimeRemaining alongside).
	GEAddedHandle = ASC->OnActiveGameplayEffectAddedDelegateToSelf
		.AddUObject(this, &UCGAS_WaitCooldownChange::OnActiveGameplayEffectAddedToSelf);

	// Bind stack/time refresh delegates for already-active matching cooldown GEs
	const FGameplayEffectQuery ExistingQuery = FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(CooldownTagsToWatch);
	const TArray<FActiveGameplayEffectHandle> ExistingHandles = ASC->GetActiveEffects(ExistingQuery);
	for (const FActiveGameplayEffectHandle& Handle : ExistingHandles)
	{
		BindActiveEffectRefreshDelegates(ASC, Handle);
	}

	// Check if any cooldown tags are already active, and broadcast initial state.
	if (CanBroadcastCooldownDelegates())
	{
		const double Now = GetCurrentWorldTime(ASC);
		for (const FGameplayTag& CooldownTag : CooldownTagsToWatch)
		{
			if (ASC->GetTagCount(CooldownTag) > 0)
			{
				const float TimeRemaining = GetLongestRemainingDuration(CooldownTag);
				ActiveCooldownTags.Add(CooldownTag);
				LastReportedEndTimes.Add(CooldownTag, Now + static_cast<double>(TimeRemaining));
				OnCooldownBegin.Broadcast(CooldownTag, TimeRemaining);
			}
		}
	}
}

void UCGAS_WaitCooldownChange::OnDestroy(bool AbilityEnded)
{
	if (AActor* OwnerActor = BoundOwnerActor.Get())
	{
		OwnerActor->OnEndPlay.RemoveDynamic(this, &UCGAS_WaitCooldownChange::HandleOwnerEndPlay);
	}
	BoundOwnerActor.Reset();

	if (UAbilitySystemComponent* ASC = WatchedASC.Get())
	{
		for (const TPair<FGameplayTag, FDelegateHandle>& Pair : TagEventHandles)
		{
			ASC->RegisterGameplayTagEvent(Pair.Key, EGameplayTagEventType::NewOrRemoved).Remove(Pair.Value);
		}
		if (GEAddedHandle.IsValid())
		{
			ASC->OnActiveGameplayEffectAddedDelegateToSelf.Remove(GEAddedHandle);
		}
		UnbindAllActiveEffectDelegates(ASC);
	}
	TagEventHandles.Empty();
	ActiveEffectHandles.Empty();
	ActiveCooldownTags.Empty();
	LastReportedEndTimes.Empty();

	Super::OnDestroy(AbilityEnded);
}

bool UCGAS_WaitCooldownChange::CanBroadcastCooldownDelegates() const
{
	if (!Ability) return IsValid(this);
	return ShouldBroadcastAbilityTaskDelegates();
}

void UCGAS_WaitCooldownChange::HandleOwnerEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason)
{
	EndTask();
}

double UCGAS_WaitCooldownChange::GetCurrentWorldTime(const UAbilitySystemComponent* ASC) const
{
	const UWorld* World = ASC ? ASC->GetWorld() : nullptr;
	return World ? World->GetTimeSeconds() : 0.0;
}

void UCGAS_WaitCooldownChange::BindActiveEffectRefreshDelegates(UAbilitySystemComponent* ASC, FActiveGameplayEffectHandle ActiveHandle)
{
	if (!ASC || !ActiveHandle.IsValid() || ActiveEffectHandles.Contains(ActiveHandle)) return;

	FTrackedEffectHandles Handles;
	if (FOnActiveGameplayEffectStackChange* StackDel = ASC->OnGameplayEffectStackChangeDelegate(ActiveHandle))
	{
		Handles.StackHandle = StackDel->AddUObject(this, &UCGAS_WaitCooldownChange::OnActiveEffectStackChanged);
	}
	if (FOnActiveGameplayEffectTimeChange* TimeDel = ASC->OnGameplayEffectTimeChangeDelegate(ActiveHandle))
	{
		Handles.TimeHandle = TimeDel->AddUObject(this, &UCGAS_WaitCooldownChange::OnActiveEffectTimeChanged);
	}
	if (FOnActiveGameplayEffectRemoved_Info* RemovedDel = ASC->OnGameplayEffectRemoved_InfoDelegate(ActiveHandle))
	{
		Handles.RemovedHandle = RemovedDel->AddUObject(this, &UCGAS_WaitCooldownChange::OnActiveEffectRemoved);
	}

	if (Handles.StackHandle.IsValid() || Handles.TimeHandle.IsValid() || Handles.RemovedHandle.IsValid())
	{
		ActiveEffectHandles.Add(ActiveHandle, Handles);
	}
}

void UCGAS_WaitCooldownChange::UnbindAllActiveEffectDelegates(UAbilitySystemComponent* ASC)
{
	if (!ASC) return;
	for (const TPair<FActiveGameplayEffectHandle, FTrackedEffectHandles>& Pair : ActiveEffectHandles)
	{
		if (Pair.Value.StackHandle.IsValid())
		{
			if (FOnActiveGameplayEffectStackChange* StackDel = ASC->OnGameplayEffectStackChangeDelegate(Pair.Key))
			{
				StackDel->Remove(Pair.Value.StackHandle);
			}
		}
		if (Pair.Value.TimeHandle.IsValid())
		{
			if (FOnActiveGameplayEffectTimeChange* TimeDel = ASC->OnGameplayEffectTimeChangeDelegate(Pair.Key))
			{
				TimeDel->Remove(Pair.Value.TimeHandle);
			}
		}
		if (Pair.Value.RemovedHandle.IsValid())
		{
			if (FOnActiveGameplayEffectRemoved_Info* RemovedDel = ASC->OnGameplayEffectRemoved_InfoDelegate(Pair.Key))
			{
				RemovedDel->Remove(Pair.Value.RemovedHandle);
			}
		}
	}
	ActiveEffectHandles.Empty();
}

void UCGAS_WaitCooldownChange::OnCooldownTagChanged(const FGameplayTag CooldownTag, int32 NewCount)
{
	// Fire end only when the tag count fully drops to zero.
	if (NewCount == 0)
	{
		ActiveCooldownTags.Remove(CooldownTag);
		LastReportedEndTimes.Remove(CooldownTag);
		if (CanBroadcastCooldownDelegates())
		{
			OnCooldownEnd.Broadcast(CooldownTag);
		}
	}
}

void UCGAS_WaitCooldownChange::EvaluateAndBroadcastCooldownRefresh(const FGameplayTagContainer& GrantedTags, FActiveGameplayEffectHandle ActiveHandle)
{
	if (!CanBroadcastCooldownDelegates()) return;

	UAbilitySystemComponent* ASC = WatchedASC.Get();
	const double Now = GetCurrentWorldTime(ASC);
	bool bMatchedAny = false;

	// [CGAS-P2-07] 与 MakeQuery_MatchAnyOwningTags 对齐使用层级匹配 HasTag，兼容父子冷却标签
	for (const FGameplayTag& CooldownTag : CooldownTagsToWatch)
	{
		if (!GrantedTags.HasTag(CooldownTag)) continue;
		bMatchedAny = true;

		// [CGAS-P1-04] 基于预计结束时间戳 (WorldTime + TimeRemaining) 去重：
		// 既屏蔽 Mixed 模式下预测与服务端同步的同一次冷却，又能准确放行真实刷新/延长的冷却
		const bool bAlreadyActive = ActiveCooldownTags.Contains(CooldownTag);
		const float TimeRemaining = GetLongestRemainingDuration(CooldownTag);
		const double ExpectedEndTime = Now + static_cast<double>(TimeRemaining);
		const double* LastEndTime = LastReportedEndTimes.Find(CooldownTag);
		if (bAlreadyActive && ASC && !ASC->IsOwnerActorAuthoritative())
		{
			if (LastEndTime && ExpectedEndTime <= (*LastEndTime + 0.05)) continue;
		}

		LastReportedEndTimes.Add(CooldownTag, ExpectedEndTime);
		ActiveCooldownTags.Add(CooldownTag);
		OnCooldownBegin.Broadcast(CooldownTag, TimeRemaining);
	}

	if (bMatchedAny && ASC)
	{
		BindActiveEffectRefreshDelegates(ASC, ActiveHandle);
	}
}

void UCGAS_WaitCooldownChange::OnActiveGameplayEffectAddedToSelf(UAbilitySystemComponent* Target, const FGameplayEffectSpec& SpecApplied, FActiveGameplayEffectHandle ActiveHandle)
{
	FGameplayTagContainer GrantedTags;
	SpecApplied.GetAllGrantedTags(GrantedTags);
	EvaluateAndBroadcastCooldownRefresh(GrantedTags, ActiveHandle);
}

void UCGAS_WaitCooldownChange::OnActiveEffectStackChanged(FActiveGameplayEffectHandle ActiveHandle, int32 NewStackCount, int32 PreviousStackCount)
{
	UAbilitySystemComponent* ASC = WatchedASC.Get();
	if (!ASC) return;
	const FActiveGameplayEffect* ActiveGE = ASC->GetActiveGameplayEffect(ActiveHandle);
	if (!ActiveGE) return;

	FGameplayTagContainer GrantedTags;
	ActiveGE->Spec.GetAllGrantedTags(GrantedTags);
	EvaluateAndBroadcastCooldownRefresh(GrantedTags, ActiveHandle);
}

void UCGAS_WaitCooldownChange::OnActiveEffectTimeChanged(FActiveGameplayEffectHandle ActiveHandle, float NewStartTime, float NewDuration)
{
	UAbilitySystemComponent* ASC = WatchedASC.Get();
	if (!ASC) return;
	const FActiveGameplayEffect* ActiveGE = ASC->GetActiveGameplayEffect(ActiveHandle);
	if (!ActiveGE) return;

	FGameplayTagContainer GrantedTags;
	ActiveGE->Spec.GetAllGrantedTags(GrantedTags);
	EvaluateAndBroadcastCooldownRefresh(GrantedTags, ActiveHandle);
}

void UCGAS_WaitCooldownChange::OnActiveEffectRemoved(const FGameplayEffectRemovalInfo& RemovalInfo)
{
	if (RemovalInfo.ActiveEffect)
	{
		ActiveEffectHandles.Remove(RemovalInfo.ActiveEffect->Handle);
	}
}

float UCGAS_WaitCooldownChange::GetLongestRemainingDuration(const FGameplayTag& CooldownTag) const
{
	UAbilitySystemComponent* ASC = WatchedASC.Get();
	if (!ASC) return 0.f;

	FGameplayEffectQuery Query = FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(FGameplayTagContainer(CooldownTag));
	TArray<float> Durations = ASC->GetActiveEffectsTimeRemaining(Query);

	float Longest = 0.f;
	for (float Remaining : Durations)
	{
		Longest = FMath::Max(Longest, Remaining);
	}
	return Longest;
}
