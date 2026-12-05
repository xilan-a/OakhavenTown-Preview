// Copyright Cooker. All Rights Reserved.

#include "Modules/CGAS_AsyncTaskCooldownChanged.h"
#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

UCGAS_AsyncTaskCooldownChanged* UCGAS_AsyncTaskCooldownChanged::ListenForCooldownChange(
	UAbilitySystemComponent* AbilitySystemComponent,
	FGameplayTagContainer InCooldownTags,
	bool bUseServerCooldown)
{
	if (!AbilitySystemComponent || InCooldownTags.IsEmpty()) return nullptr;

	UCGAS_AsyncTaskCooldownChanged* Action = NewObject<UCGAS_AsyncTaskCooldownChanged>();
	Action->WatchedASC = AbilitySystemComponent;
	Action->CooldownTags = InCooldownTags;
	Action->bServerOnly = bUseServerCooldown;
	Action->RegisterWithGameInstance(AbilitySystemComponent);
	return Action;
}

void UCGAS_AsyncTaskCooldownChanged::Activate()
{
	UAbilitySystemComponent* ASC = WatchedASC.Get();
	if (!ASC || CooldownTags.IsEmpty())
	{
		EndTask();
		return;
	}

	// [CGAS-P1-04] 监听 ASC Owner 的 OnEndPlay，自动释放 GameInstance 强引用与委托防泄漏
	if (AActor* OwnerActor = ASC->GetOwnerActor())
	{
		BoundOwnerActor = OwnerActor;
		OwnerActor->OnEndPlay.AddDynamic(this, &UCGAS_AsyncTaskCooldownChanged::HandleOwnerEndPlay);
	}

	for (const FGameplayTag& CooldownTag : CooldownTags)
	{
		FDelegateHandle Handle = ASC->RegisterGameplayTagEvent(CooldownTag, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &UCGAS_AsyncTaskCooldownChanged::OnCooldownTagChanged);
		TagEventHandles.Add(CooldownTag, Handle);
	}

	GEAddedHandle = ASC->OnActiveGameplayEffectAddedDelegateToSelf
		.AddUObject(this, &UCGAS_AsyncTaskCooldownChanged::OnActiveGameplayEffectAddedToSelf);

	// 绑定已激活冷却 GE 的堆叠/时长刷新事件
	const FGameplayEffectQuery ExistingQuery = FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(CooldownTags);
	const TArray<FActiveGameplayEffectHandle> ExistingHandles = ASC->GetActiveEffects(ExistingQuery);
	for (const FActiveGameplayEffectHandle& Handle : ExistingHandles)
	{
		BindActiveEffectRefreshDelegates(ASC, Handle);
	}

	// Check initial cooldowns
	const double Now = GetCurrentWorldTime(ASC);
	for (const FGameplayTag& CooldownTag : CooldownTags)
	{
		if (ASC->GetTagCount(CooldownTag) > 0)
		{
			float TimeRemaining = 0.0f;
			float Duration = 0.0f;
			GetCooldownDurationAndRemaining(CooldownTag, TimeRemaining, Duration);
			ActiveCooldownTags.Add(CooldownTag);
			LastReportedEndTimes.Add(CooldownTag, Now + static_cast<double>(TimeRemaining));
			OnCooldownBegin.Broadcast(CooldownTag, TimeRemaining, Duration);
		}
	}
}

void UCGAS_AsyncTaskCooldownChanged::EndTask()
{
	SetReadyToDestroy();
}

void UCGAS_AsyncTaskCooldownChanged::SetReadyToDestroy()
{
	if (AActor* OwnerActor = BoundOwnerActor.Get())
	{
		OwnerActor->OnEndPlay.RemoveDynamic(this, &UCGAS_AsyncTaskCooldownChanged::HandleOwnerEndPlay);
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

	Super::SetReadyToDestroy();
}

void UCGAS_AsyncTaskCooldownChanged::HandleOwnerEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason)
{
	SetReadyToDestroy();
}

double UCGAS_AsyncTaskCooldownChanged::GetCurrentWorldTime(const UAbilitySystemComponent* ASC) const
{
	const UWorld* World = ASC ? ASC->GetWorld() : nullptr;
	return World ? World->GetTimeSeconds() : 0.0;
}

void UCGAS_AsyncTaskCooldownChanged::BindActiveEffectRefreshDelegates(UAbilitySystemComponent* ASC, FActiveGameplayEffectHandle ActiveHandle)
{
	if (!ASC || !ActiveHandle.IsValid() || ActiveEffectHandles.Contains(ActiveHandle)) return;

	FTrackedEffectHandles Handles;
	if (FOnActiveGameplayEffectStackChange* StackDel = ASC->OnGameplayEffectStackChangeDelegate(ActiveHandle))
	{
		Handles.StackHandle = StackDel->AddUObject(this, &UCGAS_AsyncTaskCooldownChanged::OnActiveEffectStackChanged);
	}
	if (FOnActiveGameplayEffectTimeChange* TimeDel = ASC->OnGameplayEffectTimeChangeDelegate(ActiveHandle))
	{
		Handles.TimeHandle = TimeDel->AddUObject(this, &UCGAS_AsyncTaskCooldownChanged::OnActiveEffectTimeChanged);
	}
	if (FOnActiveGameplayEffectRemoved_Info* RemovedDel = ASC->OnGameplayEffectRemoved_InfoDelegate(ActiveHandle))
	{
		Handles.RemovedHandle = RemovedDel->AddUObject(this, &UCGAS_AsyncTaskCooldownChanged::OnActiveEffectRemoved);
	}

	if (Handles.StackHandle.IsValid() || Handles.TimeHandle.IsValid() || Handles.RemovedHandle.IsValid())
	{
		ActiveEffectHandles.Add(ActiveHandle, Handles);
	}
}

void UCGAS_AsyncTaskCooldownChanged::UnbindAllActiveEffectDelegates(UAbilitySystemComponent* ASC)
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

void UCGAS_AsyncTaskCooldownChanged::OnCooldownTagChanged(const FGameplayTag CooldownTag, int32 NewCount)
{
	if (NewCount == 0)
	{
		ActiveCooldownTags.Remove(CooldownTag);
		LastReportedEndTimes.Remove(CooldownTag);
		OnCooldownEnd.Broadcast(CooldownTag, 0.0f, 0.0f);
	}
}

void UCGAS_AsyncTaskCooldownChanged::EvaluateAndBroadcastCooldownRefresh(const FGameplayTagContainer& GrantedTags, FActiveGameplayEffectHandle ActiveHandle)
{
	UAbilitySystemComponent* ASC = WatchedASC.Get();
	if (!ASC) return;

	// [CGAS-P1-04] bServerOnly 通过 !ActiveGE->PredictionKey.IsLocalClientKey() 区分服务端权威同步与本地预测，
	// 避免客户端永久静默丢失服务端下发的权威冷却更新
	if (bServerOnly)
	{
		const FActiveGameplayEffect* ActiveGE = ActiveHandle.IsValid() ? ASC->GetActiveGameplayEffect(ActiveHandle) : nullptr;
		if (ActiveGE)
		{
			if (ActiveGE->PredictionKey.IsLocalClientKey()) return;
		}
		else if (!ASC->IsOwnerActorAuthoritative())
		{
			return;
		}
	}

	const double Now = GetCurrentWorldTime(ASC);
	bool bMatchedAny = false;

	for (const FGameplayTag& CooldownTag : CooldownTags)
	{
		if (!GrantedTags.HasTag(CooldownTag)) continue;
		bMatchedAny = true;

		float TimeRemaining = 0.0f;
		float Duration = 0.0f;
		GetCooldownDurationAndRemaining(CooldownTag, TimeRemaining, Duration);

		const bool bAlreadyActive = ActiveCooldownTags.Contains(CooldownTag);
		const double ExpectedEndTime = Now + static_cast<double>(TimeRemaining);
		const double* LastEndTime = LastReportedEndTimes.Find(CooldownTag);
		if (bAlreadyActive && !ASC->IsOwnerActorAuthoritative())
		{
			if (LastEndTime && ExpectedEndTime <= (*LastEndTime + 0.05)) continue;
		}

		LastReportedEndTimes.Add(CooldownTag, ExpectedEndTime);
		ActiveCooldownTags.Add(CooldownTag);
		OnCooldownBegin.Broadcast(CooldownTag, TimeRemaining, Duration);
	}

	if (bMatchedAny)
	{
		BindActiveEffectRefreshDelegates(ASC, ActiveHandle);
	}
}

void UCGAS_AsyncTaskCooldownChanged::OnActiveGameplayEffectAddedToSelf(
	UAbilitySystemComponent* Target,
	const FGameplayEffectSpec& SpecApplied,
	FActiveGameplayEffectHandle ActiveHandle)
{
	FGameplayTagContainer GrantedTags;
	SpecApplied.GetAllGrantedTags(GrantedTags);
	EvaluateAndBroadcastCooldownRefresh(GrantedTags, ActiveHandle);
}

void UCGAS_AsyncTaskCooldownChanged::OnActiveEffectStackChanged(FActiveGameplayEffectHandle ActiveHandle, int32 NewStackCount, int32 PreviousStackCount)
{
	UAbilitySystemComponent* ASC = WatchedASC.Get();
	if (!ASC) return;
	const FActiveGameplayEffect* ActiveGE = ASC->GetActiveGameplayEffect(ActiveHandle);
	if (!ActiveGE) return;

	FGameplayTagContainer GrantedTags;
	ActiveGE->Spec.GetAllGrantedTags(GrantedTags);
	EvaluateAndBroadcastCooldownRefresh(GrantedTags, ActiveHandle);
}

void UCGAS_AsyncTaskCooldownChanged::OnActiveEffectTimeChanged(FActiveGameplayEffectHandle ActiveHandle, float NewStartTime, float NewDuration)
{
	UAbilitySystemComponent* ASC = WatchedASC.Get();
	if (!ASC) return;
	const FActiveGameplayEffect* ActiveGE = ASC->GetActiveGameplayEffect(ActiveHandle);
	if (!ActiveGE) return;

	FGameplayTagContainer GrantedTags;
	ActiveGE->Spec.GetAllGrantedTags(GrantedTags);
	EvaluateAndBroadcastCooldownRefresh(GrantedTags, ActiveHandle);
}

void UCGAS_AsyncTaskCooldownChanged::OnActiveEffectRemoved(const FGameplayEffectRemovalInfo& RemovalInfo)
{
	if (RemovalInfo.ActiveEffect)
	{
		ActiveEffectHandles.Remove(RemovalInfo.ActiveEffect->Handle);
	}
}

void UCGAS_AsyncTaskCooldownChanged::GetCooldownDurationAndRemaining(
	const FGameplayTag& CooldownTag,
	float& OutTimeRemaining,
	float& OutDuration) const
{
	OutTimeRemaining = 0.0f;
	OutDuration = 0.0f;
	UAbilitySystemComponent* ASC = WatchedASC.Get();
	if (!ASC) return;

	FGameplayEffectQuery Query = FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(FGameplayTagContainer(CooldownTag));
	TArray<TPair<float, float>> Durations = ASC->GetActiveEffectsTimeRemainingAndDuration(Query);
	for (const TPair<float, float>& Pair : Durations)
	{
		if (Pair.Key > OutTimeRemaining)
		{
			OutTimeRemaining = Pair.Key;
			OutDuration = Pair.Value;
		}
	}
}
