#include "Modules/CGAS_PlayMontageAndWaitForEvent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameFramework/Character.h"
#include "Modules/CGAS_PlayMontageAndWaitForEventInternal.h"

UCGAS_PlayMontageAndWaitForEvent::UCGAS_PlayMontageAndWaitForEvent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Rate = 1.f;
	bStopWhenAbilityEnds = true;
}

UCGAS_PlayMontageAndWaitForEvent* UCGAS_PlayMontageAndWaitForEvent::PlayMontageAndWaitForEvent(UGameplayAbility* OwningAbility, FName TaskInstanceName, UAnimMontage* MontageToPlay, FGameplayTagContainer EventTags, float Rate, FName StartSection, bool bStopWhenAbilityEnds, float AnimRootMotionTranslationScale)
{
	UAbilitySystemGlobals::NonShipping_ApplyGlobalAbilityScaler_Rate(Rate);

	UCGAS_PlayMontageAndWaitForEvent* MyObj = NewAbilityTask<UCGAS_PlayMontageAndWaitForEvent>(OwningAbility, TaskInstanceName);
	MyObj->MontageToPlay = MontageToPlay;
	MyObj->EventTags = EventTags;
	MyObj->Rate = Rate;
	MyObj->StartSection = StartSection;
	MyObj->AnimRootMotionTranslationScale = AnimRootMotionTranslationScale;
	MyObj->bStopWhenAbilityEnds = bStopWhenAbilityEnds;

	return MyObj;
}

void UCGAS_PlayMontageAndWaitForEvent::Activate()
{
	if (!Ability) return;

	bool bPlayedMontage = false;

	if (AbilitySystemComponent.IsValid())
	{
		const FGameplayAbilityActorInfo* ActorInfo = Ability->GetCurrentActorInfo();
		UAnimInstance* AnimInstance = ActorInfo ? ActorInfo->GetAnimInstance() : nullptr;
		if (AnimInstance != nullptr)
		{
			// Bind to event callback
			EventHandle = AbilitySystemComponent->AddGameplayEventTagContainerDelegate(EventTags, FGameplayEventTagMulticastDelegate::FDelegate::CreateUObject(this, &UCGAS_PlayMontageAndWaitForEvent::OnGameplayEvent));

			float PlayedDuration = 0.f;
			bPlayedMontage = CGAS_PlayMontageTaskPrivate::PlayThenBind(
				[this, &PlayedDuration]()
				{
					PlayedDuration = AbilitySystemComponent->PlayMontage(
						Ability,
						Ability->GetCurrentActivationInfo(),
						MontageToPlay,
						Rate,
						StartSection);
					return PlayedDuration;
				},
				[this]()
				{
					// UAnimInstance can only attach delegates after PlayMontage creates an active instance.
					return SetupDelegate();
				});

			if (bPlayedMontage)
			{
				// Apply root motion scale if non-default
				if (!FMath::IsNearlyEqual(AnimRootMotionTranslationScale, 1.f))
				{
					ACharacter* Character = Cast<ACharacter>(GetAvatarActor());
					if (Character && (Character->GetLocalRole() == ROLE_Authority ||
						(Character->GetLocalRole() == ROLE_AutonomousProxy && Ability->GetNetExecutionPolicy() == EGameplayAbilityNetExecutionPolicy::LocalPredicted)))
					{
						Character->SetAnimRootMotionTranslationScale(AnimRootMotionTranslationScale);
						bAppliedRootMotionScale = true;
					}
				}
			}
			else if (PlayedDuration > 0.f && AbilitySystemComponent->GetAnimatingAbility() == Ability)
			{
				// Delegate setup failed after playback; do not leave an unobserved montage running.
				AbilitySystemComponent->CurrentMontageStop();
			}
		}
	}

	if (!bPlayedMontage)
	{
		if (ShouldBroadcastAbilityTaskDelegates())
		{
			OnCancelled.Broadcast(FGameplayTag(), FGameplayEventData());
		}
		EndTask();
		return;
	}

	SetWaitingOnAvatar();
}

void UCGAS_PlayMontageAndWaitForEvent::ExternalCancel()
{
	if (!AbilitySystemComponent.IsValid())
	{
		EndTask();
		return;
	}

	OnAbilityCancelled();

	Super::ExternalCancel();
}

FString UCGAS_PlayMontageAndWaitForEvent::GetDebugString() const
{
	UAnimMontage* PlayingMontage = nullptr;
	if (Ability && AbilitySystemComponent.IsValid())
	{
		const FGameplayAbilityActorInfo* ActorInfo = Ability->GetCurrentActorInfo();
		UAnimInstance* AnimInstance = ActorInfo ? ActorInfo->GetAnimInstance() : nullptr;

		if (AnimInstance != nullptr)
		{
			UAnimMontage* ActiveMontage = AnimInstance->GetCurrentActiveMontage();
			if (AnimInstance->Montage_IsActive(MontageToPlay))
			{
				PlayingMontage = MontageToPlay;
			}
			else
			{
				PlayingMontage = ActiveMontage;
			}
		}
	}

	return FString::Printf(TEXT("PlayMontageAndWaitForEvent. MontageToPlay: %s  (Currently Playing): %s"), *GetNameSafe(MontageToPlay), *GetNameSafe(PlayingMontage));
}

void UCGAS_PlayMontageAndWaitForEvent::OnDestroy(bool AbilityEnded)
{
	// [CGAS-P1-07] 兜底恢复 RootMotionScale 并解绑 Montage 委托，避免异常销毁污染角色位移缩放
	UnbindMontageDelegates();
	ResetAnimRootMotionScale();

	if (Ability)
	{
		Ability->OnGameplayAbilityCancelled.Remove(CancelledHandle);
		if (AbilityEnded && bStopWhenAbilityEnds)
		{
			if (AbilitySystemComponent.IsValid() && AbilitySystemComponent->GetAnimatingAbility() == Ability)
			{
				AbilitySystemComponent->CurrentMontageStop();
			}
		}
	}

	if (AbilitySystemComponent.IsValid())
	{
		AbilitySystemComponent->RemoveGameplayEventTagContainerDelegate(EventTags, EventHandle);
	}

	Super::OnDestroy(AbilityEnded);
}

bool UCGAS_PlayMontageAndWaitForEvent::SetupDelegate()
{
	if (!Ability || !AbilitySystemComponent.IsValid()) return false;

	const FGameplayAbilityActorInfo* ActorInfo = Ability->GetCurrentActorInfo();
	UAnimInstance* AnimInstance = ActorInfo ? ActorInfo->GetAnimInstance() : nullptr;
	if (!AnimInstance) return false;

	BlendingOutDelegate.BindUObject(this, &UCGAS_PlayMontageAndWaitForEvent::OnMontageBlendingOut);
	AnimInstance->Montage_SetBlendingOutDelegate(BlendingOutDelegate, MontageToPlay);

	MontageEndedDelegate.BindUObject(this, &UCGAS_PlayMontageAndWaitForEvent::OnMontageEnded);
	AnimInstance->Montage_SetEndDelegate(MontageEndedDelegate, MontageToPlay);

	CancelledHandle = Ability->OnGameplayAbilityCancelled.AddUObject(this, &UCGAS_PlayMontageAndWaitForEvent::OnAbilityCancelled);
	return true;
}

void UCGAS_PlayMontageAndWaitForEvent::UnbindMontageDelegates()
{
	if (Ability && MontageToPlay)
	{
		const FGameplayAbilityActorInfo* ActorInfo = Ability->GetCurrentActorInfo();
		if (UAnimInstance* AnimInstance = ActorInfo ? ActorInfo->GetAnimInstance() : nullptr)
		{
			if (BlendingOutDelegate.IsBound())
			{
				FOnMontageBlendingOutStarted EmptyBlendOut;
				AnimInstance->Montage_SetBlendingOutDelegate(EmptyBlendOut, MontageToPlay);
			}
			if (MontageEndedDelegate.IsBound())
			{
				FOnMontageEnded EmptyEnd;
				AnimInstance->Montage_SetEndDelegate(EmptyEnd, MontageToPlay);
			}
		}
	}
	BlendingOutDelegate.Unbind();
	MontageEndedDelegate.Unbind();
}

void UCGAS_PlayMontageAndWaitForEvent::ResetAnimRootMotionScale()
{
	if (!bAppliedRootMotionScale || !Ability) return;
	bAppliedRootMotionScale = false;

	ACharacter* Character = Cast<ACharacter>(GetAvatarActor());
	if (Character && (Character->GetLocalRole() == ROLE_Authority ||
		(Character->GetLocalRole() == ROLE_AutonomousProxy && Ability->GetNetExecutionPolicy() == EGameplayAbilityNetExecutionPolicy::LocalPredicted)))
	{
		Character->SetAnimRootMotionTranslationScale(1.f);
	}
}

void UCGAS_PlayMontageAndWaitForEvent::OnMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted)
{
	if (Ability && Ability->GetCurrentMontage() == MontageToPlay && Montage == MontageToPlay)
	{
		if (AbilitySystemComponent.IsValid())
		{
			AbilitySystemComponent->ClearAnimatingAbility(Ability);
		}
		ResetAnimRootMotionScale();
	}

	if (ShouldBroadcastAbilityTaskDelegates())
	{
		if (bInterrupted)
		{
			OnInterrupted.Broadcast(FGameplayTag(), FGameplayEventData());
		}
		else
		{
			OnBlendOut.Broadcast(FGameplayTag(), FGameplayEventData());
		}
	}
}

void UCGAS_PlayMontageAndWaitForEvent::OnAbilityCancelled()
{
	// [CGAS-P1-07] 取消前先解绑 BlendOut/End 委托，避免 CurrentMontageStop 同步触发 OnInterrupted 造成双广播
	UnbindMontageDelegates();
	ResetAnimRootMotionScale();

	if (AbilitySystemComponent.IsValid() && MontageToPlay)
	{
		if (AbilitySystemComponent->GetAnimatingAbility() == Ability)
		{
			AbilitySystemComponent->CurrentMontageStop();
		}
	}

	if (ShouldBroadcastAbilityTaskDelegates())
	{
		OnCancelled.Broadcast(FGameplayTag(), FGameplayEventData());
	}

	EndTask();
}

void UCGAS_PlayMontageAndWaitForEvent::OnMontageEnded(UAnimMontage* Montage, bool bInterrupted)
{
	if (!bInterrupted)
	{
		if (ShouldBroadcastAbilityTaskDelegates())
		{
			OnCompleted.Broadcast(FGameplayTag(), FGameplayEventData());
		}
	}

	EndTask();
}

void UCGAS_PlayMontageAndWaitForEvent::OnGameplayEvent(FGameplayTag EventTag, const FGameplayEventData* Payload)
{
	if (ShouldBroadcastAbilityTaskDelegates() && Payload)
	{
		FGameplayEventData TempData = *Payload;
		EventReceived.Broadcast(EventTag, TempData);
	}
}
