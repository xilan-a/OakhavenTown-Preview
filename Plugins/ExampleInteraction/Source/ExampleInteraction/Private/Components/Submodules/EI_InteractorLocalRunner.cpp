// Copyright Vinipi Studios 2024. All rights reserved.

#include "Components/Submodules/EI_InteractorLocalRunner.h"

#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/Submodules/EI_InteractorInputRouter.h"
#include "Components/Submodules/EI_InteractorPromptPresenter.h"
#include "Components/WidgetComponent.h"
#include "Data/EI_InteractionKey.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Settings/EI_InteractionSettings.h"
#include "TimerManager.h"

namespace
{
	constexpr double MashDecaySyncMinIntervalSeconds = 0.1;
	constexpr float MashDecaySyncMinProgressDelta = 0.04f;

	void MatchKeyToInteractableOption(
		const UEI_InteractorComponent& Interactor,
		const UEI_InteractableComponent* Interactable,
		const UEI_InteractionKey* Key,
		bool bAllowMultiOptions,
		bool bPreferActiveHoldTag,
		const FEI_InteractionOption*& OutMatchedOption,
		bool& OutMatchedPrimary)
	{
		OutMatchedOption = nullptr;
		OutMatchedPrimary = false;
		if (!IsValid(Interactable)) return;

		const FEI_InteractableData& Data = Interactable->GetInteractableData();
		const FGameplayTag ActiveHoldTag = Interactor.GetActiveHoldActionOptionTag();

		if (bAllowMultiOptions && bPreferActiveHoldTag && ActiveHoldTag.IsValid())
		{
			for (const FEI_InteractionOption& Opt : Data.InteractionOptions)
			{
				if (Opt.OptionTag == ActiveHoldTag &&
					FEI_InteractorInputRouter::IsKeyMatching(Interactor, Key, Opt.InteractionKey.Get()))
				{
					OutMatchedOption = &Opt;
					return;
				}
			}
		}
		else if (bAllowMultiOptions && Interactor.SelectedOptionIndex > 0 &&
			Interactor.SelectedOptionIndex <= Data.InteractionOptions.Num())
		{
			const FEI_InteractionOption& SelectedOpt = Data.InteractionOptions[Interactor.SelectedOptionIndex - 1];
			if (FEI_InteractorInputRouter::IsKeyMatching(Interactor, Key, SelectedOpt.InteractionKey.Get()))
			{
				OutMatchedOption = &SelectedOpt;
				return;
			}
		}

		if (bAllowMultiOptions)
		{
			for (const FEI_InteractionOption& Opt : Data.InteractionOptions)
			{
				UEI_InteractionKey* OptionKey = Opt.InteractionKey.Get();
				if (IsValid(OptionKey) && FEI_InteractorInputRouter::IsKeyMatching(Interactor, Key, OptionKey))
				{
					OutMatchedOption = &Opt;
					return;
				}
			}
		}

		UEI_InteractionKey* PrimaryKey = Interactable->GetResolvedInteractionKey();
		if (FEI_InteractorInputRouter::IsKeyMatching(Interactor, Key, PrimaryKey))
		{
			OutMatchedPrimary = true;
			return;
		}

		if (bAllowMultiOptions)
		{
			for (const FEI_InteractionOption& Opt : Data.InteractionOptions)
			{
				UEI_InteractionKey* OptionKey = Opt.InteractionKey.Get();
				if (!IsValid(OptionKey) && FEI_InteractorInputRouter::IsKeyMatching(Interactor, Key, OptionKey))
				{
					OutMatchedOption = &Opt;
					return;
				}
			}
		}
	}

	void ResolveEffectiveKeyBehaviorFlags(
		const UEI_InteractableComponent* Interactable,
		const FEI_InteractionOption* MatchedOption,
		const UEI_InteractionKey* InputKey,
		bool& OutRepeatWhileHeld,
		bool& OutConsumeAfterInteraction,
		bool& OutAutoInteractWhileHeld)
	{
		OutRepeatWhileHeld = false;
		OutConsumeAfterInteraction = false;
		OutAutoInteractWhileHeld = false;

		if (MatchedOption && IsValid(MatchedOption->InteractionKey.Get()))
		{
			const UEI_InteractionKey* OptKey = MatchedOption->InteractionKey.Get();
			OutRepeatWhileHeld = OptKey->bRepeatWhileHeld;
			OutConsumeAfterInteraction = OptKey->bConsumeInputAfterInteraction;
			OutAutoInteractWhileHeld = OptKey->bAutoInteractNewTargetsWhileHeld;
			return;
		}

		if (IsValid(Interactable))
		{
			const FEI_InteractableData& Data = Interactable->GetInteractableData();
			if (Data.HasKeyOverride())
			{
				OutRepeatWhileHeld = Data.GetKeyRepeat();
				OutConsumeAfterInteraction = Data.GetKeyConsume();
				OutAutoInteractWhileHeld = Data.GetKeyAutoChain();
				return;
			}

			if (const UEI_InteractionKey* ResolvedKey = Interactable->GetResolvedInteractionKey())
			{
				OutRepeatWhileHeld = ResolvedKey->bRepeatWhileHeld;
				OutConsumeAfterInteraction = ResolvedKey->bConsumeInputAfterInteraction;
				OutAutoInteractWhileHeld = ResolvedKey->bAutoInteractNewTargetsWhileHeld;
				return;
			}
		}

		if (IsValid(InputKey))
		{
			OutRepeatWhileHeld = InputKey->bRepeatWhileHeld;
			OutConsumeAfterInteraction = InputKey->bConsumeInputAfterInteraction;
			OutAutoInteractWhileHeld = InputKey->bAutoInteractNewTargetsWhileHeld;
		}
	}

	void BuildEffectiveLocalData(
		const UEI_InteractableComponent* Interactable,
		const FEI_InteractionOption* MatchedOption,
		const FGameplayTag& FallbackOptionTag,
		const FEI_FeatureConfig& Config,
		FEI_InteractableData& OutData,
		FGameplayTag& OutOptionTag)
	{
		OutData = Interactable->GetEffectiveInteractableData();
		Interactable->GetTimedWindowBounds(
			OutData.TimedWindowStart,
			OutData.TimedWindowEnd,
			OutData.TimedSweetSpotStart,
			OutData.TimedSweetSpotEnd);
		OutOptionTag = FGameplayTag();

		if (Config.bEnableMultiActionOptions)
		{
			if (MatchedOption)
			{
				OutData.InteractionType = MatchedOption->InteractionType;
				if (MatchedOption->InteractionDuration > 0.f) OutData.InteractionDuration = MatchedOption->InteractionDuration;
				if (MatchedOption->MashIncrement > 0.f) OutData.MashIncrement = MatchedOption->MashIncrement;
				OutOptionTag = MatchedOption->OptionTag;
			}
			else if (FallbackOptionTag.IsValid())
			{
				if (const FEI_InteractionOption* Opt = OutData.FindOptionByTag(FallbackOptionTag))
				{
					OutData.InteractionType = Opt->InteractionType;
					if (Opt->InteractionDuration > 0.f) OutData.InteractionDuration = Opt->InteractionDuration;
					if (Opt->MashIncrement > 0.f) OutData.MashIncrement = Opt->MashIncrement;
					OutOptionTag = Opt->OptionTag;
				}
			}
		}

		const bool bNotifyQTE = Interactable->IsNotifyDrivenQTE();
		const float DurationScale = bNotifyQTE ? 1.f : FMath::Max(0.05f, Config.GlobalDurationScale);
		const float MashScale = FMath::Max(0.1f, Config.GlobalMashIncrementScale);
		const float DecayScale = FMath::Max(0.f, Config.GlobalDecayRateScale);

		OutData.InteractionDuration *= DurationScale;
		OutData.PressInteractionThreshold *= DurationScale;
		if (OutData.InteractionDuration > KINDA_SMALL_NUMBER)
		{
			OutData.PressInteractionThreshold = FMath::Min(OutData.PressInteractionThreshold, OutData.InteractionDuration);
		}
		OutData.MashIncrement *= MashScale;
		OutData.DecayRate *= DecayScale;
	}
}

bool FEI_InteractorLocalRunner::IsInteractionTriggerAllowed(
	EEI_InteractionType InteractionType,
	EEI_InteractionTriggerType TriggerType)
{
	switch (InteractionType)
	{
	case EEI_InteractionType::EIT_Press:
		return TriggerType == EEI_InteractionTriggerType::EITT_Press;
	case EEI_InteractionType::EIT_Hold:
	case EEI_InteractionType::EIT_HoldWithDecay:
		return TriggerType == EEI_InteractionTriggerType::EITT_Hold;
	case EEI_InteractionType::EIT_PressAndHold:
		return TriggerType == EEI_InteractionTriggerType::EITT_Press ||
			TriggerType == EEI_InteractionTriggerType::EITT_Hold;
	case EEI_InteractionType::EIT_Mash:
		return TriggerType == EEI_InteractionTriggerType::EITT_MashSuccess ||
			TriggerType == EEI_InteractionTriggerType::EITT_MashFail;
	case EEI_InteractionType::EIT_TimedWindow:
		return TriggerType == EEI_InteractionTriggerType::EITT_TimedSuccess ||
			TriggerType == EEI_InteractionTriggerType::EITT_TimedSweetSpot ||
			TriggerType == EEI_InteractionTriggerType::EITT_TimedFail;
	default:
		return false;
	}
}

bool FEI_InteractorLocalRunner::RequiresHeldProgress(EEI_InteractionType InteractionType)
{
	return InteractionType == EEI_InteractionType::EIT_Hold ||
		InteractionType == EEI_InteractionType::EIT_PressAndHold ||
		InteractionType == EEI_InteractionType::EIT_HoldWithDecay;
}

void FEI_InteractorLocalRunner::ClearHoverTargetRuntime(
	UEI_InteractorComponent& Interactor,
	UEI_InteractableComponent* Target,
	bool bAllowCancelRpc)
{
	if (!IsValid(Target)) return;

	if (IsValid(Interactor.InteractionPromptPresenter) && Interactor.PresentedInteractionPromptTarget.Get() == Target)
	{
		FEI_InteractorPromptPresenter::UnbindInteractionPromptWidget(Target, Interactor.InteractionPromptPresenter->GetWidget());
	}

	const bool bWasActiveHold = (Interactor.ActiveHoldTarget.Get() == Target);
	const bool bOccupiedByOther = Target->IsOccupiedByOther(&Interactor);
	const EEI_InteractionPhase CurrentPhase = Target->GetCurrentPhase();
	const bool bInTerminalPhase = (CurrentPhase == EEI_InteractionPhase::Completing ||
		CurrentPhase == EEI_InteractionPhase::Aborting ||
		CurrentPhase == EEI_InteractionPhase::Cooldown);

	if (bWasActiveHold)
	{
		if (bAllowCancelRpc && !bOccupiedByOther && !bInTerminalPhase)
		{
			Interactor.RequestCancelInteractTarget(Target);
		}
		Interactor.ActiveHoldTarget.Reset();
		Interactor.ActiveHoldActionOptionTag = FGameplayTag();
		Interactor.LastMashSyncSentTimeSeconds = -1.0;
		Interactor.LastMashSyncSentNormalizedProgress = -1.f;
	}

	if (!bOccupiedByOther && !bInTerminalPhase &&
		Target->GetInteractionType() != EEI_InteractionType::EIT_HoldWithDecay &&
		!Target->IsNotifyDrivenQTE())
	{
		Target->SetCurrentInteractionTime(0.f, &Interactor);
		const bool bHasAuthority = (Interactor.GetOwner() && Interactor.GetOwner()->HasAuthority());
		if (bHasAuthority)
		{
			Target->SetCurrentPhase(EEI_InteractionPhase::Idle);
		}
		else
		{
			Target->ClearLocalPredictedPhase();
		}
	}
}

void FEI_InteractorLocalRunner::InteractionInput(UEI_InteractorComponent& Interactor, UEI_InteractionKey* Key, bool bPressed)
{
	// 抑制提示/交互期间拦截新的按下输入，同时允许松手释放以清理 ActiveKeys
	if (bPressed && Interactor.IsInteractionPromptSuppressed()) return;

	if (!IsValid(Key))
	{
		if (!IsValid(Interactor.DefaultInteractionKey))
		{
			if (const UEI_InteractionSettings* Settings = UEI_InteractionSettings::Get())
			{
				Interactor.DefaultInteractionKey = Settings->LoadDefaultInteractionKey();
			}
		}

		if (IsValid(Interactor.DefaultInteractionKey))
		{
			Key = Interactor.DefaultInteractionKey;
		}
		else
		{
			if (!IsValid(Interactor.FallbackDummyKey))
			{
				Interactor.FallbackDummyKey = NewObject<UEI_InteractionKey>(&Interactor);
			}
			Key = Interactor.FallbackDummyKey;
		}
	}
	else if (!IsValid(Interactor.DefaultInteractionKey))
	{
		Interactor.DefaultInteractionKey = Key;
	}

	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	const bool bAllowMultiOptions = Config.bEnableMultiActionOptions;
	const bool bHasAuthority = (Interactor.GetOwner() && Interactor.GetOwner()->HasAuthority());
	const bool bAllowLocalEffects = bHasAuthority || Config.bEnableClientPrediction;

	const FEI_InteractionOption* MatchedOption = nullptr;
	bool bMatchedPrimary = false;
	MatchKeyToInteractableOption(
		Interactor,
		Interactor.HoveringInteractable,
		Key,
		bAllowMultiOptions,
		false,
		MatchedOption,
		bMatchedPrimary);

	if (bPressed)
	{
		if (IsValid(Key))
		{
			Interactor.ActiveKeys.AddUnique(Key);
			if (UWorld* World = Interactor.GetWorld())
			{
				Interactor.ActiveKeyPressStartSeconds.Add(Key, World->GetTimeSeconds());
			}
		}

		// 若在提示延迟窗口内按下交互键，立即触发显示
		if (Interactor.PendingInteractionPromptTarget.IsValid())
		{
			FEI_InteractorPromptPresenter::HandleInteractionPromptShowDelayElapsed(Interactor);
		}

		if (!IsValid(Interactor.HoveringInteractable)) return;
		if (!bMatchedPrimary && !MatchedOption) return;

		FEI_InteractableData InteractableData;
		FGameplayTag ActionOptionTag;
		BuildEffectiveLocalData(Interactor.HoveringInteractable, MatchedOption, FGameplayTag(), Config, InteractableData, ActionOptionTag);

		// QTE 连打 (Mash)
		if (InteractableData.InteractionType == EEI_InteractionType::EIT_Mash)
		{
			const FEI_InteractionQueryResult QRes = Interactor.HoveringInteractable->QueryCanInteract(&Interactor);
			if (!QRes.bCanInteract)
			{
				Interactor.HoveringInteractable->OnInteractionDenied.Broadcast(&Interactor, Interactor.HoveringInteractable.Get(), QRes.DenyReasonText);
				return;
			}

			const double Now = Interactor.GetWorld() ? Interactor.GetWorld()->GetTimeSeconds() : 0.0;
			if (InteractableData.MaxMashFrequency > 0.f && Interactor.LastMashInputTimeSeconds >= 0.0)
			{
				const double MinInterval = 1.0 / static_cast<double>(InteractableData.MaxMashFrequency);
				if (Now - Interactor.LastMashInputTimeSeconds < MinInterval) return;
			}
			Interactor.LastMashInputTimeSeconds = Now;

			if (Interactor.HoveringInteractable->GetInteractionTime() <= 0.f ||
				Interactor.ActiveHoldTarget.Get() != Interactor.HoveringInteractable)
			{
				Interactor.ActiveHoldTarget = Interactor.HoveringInteractable;
				Interactor.ActiveHoldActionOptionTag = ActionOptionTag;
				Interactor.RequestBeginInteractTarget(Interactor.HoveringInteractable);
				if (bAllowLocalEffects) Interactor.HoveringInteractable->BeginInteractionPhase(&Interactor);
			}

			const float Duration = FMath::Max(0.01f, InteractableData.InteractionDuration);
			const float IncAmount = InteractableData.MashIncrement * Duration;
			const float NewTime = Interactor.HoveringInteractable->GetInteractionTime() + IncAmount;
			const float Progress = Interactor.HoveringInteractable->SetCurrentInteractionTime(NewTime, &Interactor, Duration);

			if (Progress >= 1.f)
			{
				Interactor.TriggeredKeys.AddUnique(Key);
				Local_Interact(Interactor, Interactor.HoveringInteractable, EEI_InteractionTriggerType::EITT_MashSuccess, ActionOptionTag);
				if (!bHasAuthority && Config.bEnableClientPrediction) Interactor.HoveringInteractable->CommitInteraction(&Interactor);
				Interactor.RequestInteractTarget(Interactor.HoveringInteractable, EEI_InteractionTriggerType::EITT_MashSuccess, ActionOptionTag);
				Interactor.HoveringInteractable->SetCurrentInteractionTime(0.f, &Interactor);
				Interactor.ActiveHoldTarget.Reset();
				Interactor.ActiveHoldActionOptionTag = FGameplayTag();
				Interactor.LastMashSyncSentTimeSeconds = -1.0;
				Interactor.LastMashSyncSentNormalizedProgress = -1.f;
			}
			else if (!bHasAuthority)
			{
				Interactor.Server_SyncInteractionProgress(Interactor.HoveringInteractable, NewTime);
				Interactor.LastMashSyncSentTimeSeconds = Now;
				Interactor.LastMashSyncSentNormalizedProgress = FMath::Clamp(NewTime / Duration, 0.f, 1.f);
			}
			return;
		}

		// QTE 时机判定 / 甜点判定 (TimedWindow)
		if (InteractableData.InteractionType == EEI_InteractionType::EIT_TimedWindow)
		{
			const FEI_InteractionQueryResult QRes = Interactor.HoveringInteractable->QueryCanInteract(&Interactor);
			if (!QRes.bCanInteract)
			{
				Interactor.HoveringInteractable->OnInteractionDenied.Broadcast(&Interactor, Interactor.HoveringInteractable.Get(), QRes.DenyReasonText);
				return;
			}

			const EEI_InteractionPhase CurrentPhase = Interactor.HoveringInteractable->GetVisualPhase();
			if (CurrentPhase == EEI_InteractionPhase::Aligning || CurrentPhase == EEI_InteractionPhase::Starting) return;

			if (Interactor.HoveringInteractable->GetInteractionTime() <= 0.f)
			{
				Interactor.ActiveHoldTarget = Interactor.HoveringInteractable;
				Interactor.ActiveHoldActionOptionTag = ActionOptionTag;
				Interactor.RequestBeginInteractTarget(Interactor.HoveringInteractable);
				if (bAllowLocalEffects) Interactor.HoveringInteractable->BeginInteractionPhase(&Interactor);
				Interactor.HoveringInteractable->SetCurrentInteractionTime(KINDA_SMALL_NUMBER, &Interactor);
				return;
			}

			if (Interactor.HoveringInteractable->GetInteractionTime() < 0.05f) return;

			const float Duration = FMath::Max(0.01f, InteractableData.InteractionDuration);
			const float Progress = FMath::Clamp(Interactor.HoveringInteractable->GetInteractionTime() / Duration, 0.f, 1.f);
			EEI_InteractionTriggerType ResultType = EEI_InteractionTriggerType::EITT_TimedFail;
			if (Progress >= InteractableData.TimedSweetSpotStart && Progress <= InteractableData.TimedSweetSpotEnd)
			{
				ResultType = EEI_InteractionTriggerType::EITT_TimedSweetSpot;
			}
			else if (Progress >= InteractableData.TimedWindowStart && Progress <= InteractableData.TimedWindowEnd)
			{
				ResultType = EEI_InteractionTriggerType::EITT_TimedSuccess;
			}

			Interactor.TriggeredKeys.AddUnique(Key);
			Local_Interact(Interactor, Interactor.HoveringInteractable, ResultType, ActionOptionTag);
			if (ResultType == EEI_InteractionTriggerType::EITT_TimedFail)
			{
				if (!bHasAuthority && Config.bEnableClientPrediction)
				{
					const float EffectiveAbortDur = Config.bEnablePhaseLifecycleDelays ? InteractableData.AbortPhaseDuration : 0.f;
					Interactor.HoveringInteractable->SetLocalPredictedPhase(
						EffectiveAbortDur > 0.f ? EEI_InteractionPhase::Aborting : EEI_InteractionPhase::Idle);
				}
			}
			else if (!bHasAuthority && Config.bEnableClientPrediction)
			{
				Interactor.HoveringInteractable->CommitInteraction(&Interactor);
			}
			Interactor.RequestInteractTarget(Interactor.HoveringInteractable, ResultType, ActionOptionTag);
			Interactor.HoveringInteractable->SetCurrentInteractionTime(0.f, &Interactor);
			Interactor.ActiveHoldTarget.Reset();
			Interactor.ActiveHoldActionOptionTag = FGameplayTag();
			return;
		}

		// 长按族 (Hold / PressAndHold / HoldWithDecay)
		if (RequiresHeldProgress(InteractableData.InteractionType))
		{
			const FEI_InteractionQueryResult HoldQuery = Interactor.HoveringInteractable->QueryCanInteract(&Interactor);
			if (!HoldQuery.bCanInteract)
			{
				Interactor.HoveringInteractable->OnInteractionDenied.Broadcast(&Interactor, Interactor.HoveringInteractable.Get(), HoldQuery.DenyReasonText);
				return;
			}

			Interactor.ActiveHoldTarget = Interactor.HoveringInteractable;
			Interactor.ActiveHoldActionOptionTag = ActionOptionTag;
			Interactor.RequestBeginInteractTarget(Interactor.HoveringInteractable);
			if (bAllowLocalEffects) Interactor.HoveringInteractable->BeginInteractionPhase(&Interactor);
			return;
		}

		// 单击模式 (Press)
		if (Interactor.TriggeredKeys.Contains(Key)) return;

		const FEI_InteractionQueryResult QueryResult = Interactor.HoveringInteractable->QueryCanInteract(&Interactor);
		if (QueryResult.bCanInteract)
		{
			Interactor.TriggeredKeys.AddUnique(Key);
			Local_Interact(Interactor, Interactor.HoveringInteractable, EEI_InteractionTriggerType::EITT_Press, ActionOptionTag);
			if (!bHasAuthority && Config.bEnableClientPrediction)
			{
				Interactor.HoveringInteractable->CommitInteraction(&Interactor);
			}
			Interactor.RequestInteractTarget(Interactor.HoveringInteractable, EEI_InteractionTriggerType::EITT_Press, ActionOptionTag);
		}
		else
		{
			Interactor.HoveringInteractable->OnInteractionDenied.Broadcast(&Interactor, Interactor.HoveringInteractable.Get(), QueryResult.DenyReasonText);
		}

		bool bRepeat = false;
		bool bConsume = false;
		bool bAutoChain = false;
		ResolveEffectiveKeyBehaviorFlags(Interactor.HoveringInteractable, MatchedOption, Key, bRepeat, bConsume, bAutoChain);
		if (bConsume && !bAutoChain)
		{
			InteractionInput(Interactor, Key, false);
		}
	}
	else
	{
		bool bWasTriggered = false;
		double PressStartSeconds = 0.0;
		if (IsValid(Key))
		{
			bWasTriggered = Interactor.TriggeredKeys.Contains(Key);
			if (const double* ExistingPressStart = Interactor.ActiveKeyPressStartSeconds.Find(Key))
			{
				PressStartSeconds = *ExistingPressStart;
			}
			Interactor.ActiveKeys.Remove(Key);
			Interactor.TriggeredKeys.Remove(Key);
			Interactor.ActiveKeyPressStartSeconds.Remove(Key);
		}

		if (!IsValid(Interactor.HoveringInteractable)) return;
		if (!bMatchedPrimary && !MatchedOption) return;

		FEI_InteractableData InteractableData;
		FGameplayTag ActionOptionTag;
		BuildEffectiveLocalData(
			Interactor.HoveringInteractable,
			MatchedOption,
			Interactor.ActiveHoldActionOptionTag,
			Config,
			InteractableData,
			ActionOptionTag);

		bool bTriggeredPress = false;
		if (InteractableData.InteractionType == EEI_InteractionType::EIT_PressAndHold && !bWasTriggered)
		{
			const double NowSeconds = Interactor.GetWorld() ? Interactor.GetWorld()->GetTimeSeconds() : PressStartSeconds;
			const float HeldSeconds = FMath::Max(
				Interactor.HoveringInteractable->GetInteractionTime(),
				static_cast<float>(FMath::Max(0.0, NowSeconds - PressStartSeconds)));

			if (HeldSeconds < InteractableData.PressInteractionThreshold)
			{
				bTriggeredPress = TryTriggerInteraction(
					Interactor,
					Interactor.HoveringInteractable,
					Key,
					EEI_InteractionTriggerType::EITT_Press,
					ActionOptionTag);
				Interactor.TriggeredKeys.Remove(Key);
			}
		}

		const bool bWasHoldingHoverTarget = (Interactor.ActiveHoldTarget.Get() == Interactor.HoveringInteractable);
		if (InteractableData.InteractionType == EEI_InteractionType::EIT_Hold ||
			InteractableData.InteractionType == EEI_InteractionType::EIT_PressAndHold)
		{
			if (!Interactor.HoveringInteractable->IsOccupiedByOther(&Interactor))
			{
				if (!bTriggeredPress && bWasHoldingHoverTarget)
				{
					Interactor.RequestCancelInteractTarget(Interactor.HoveringInteractable);
				}
				Interactor.HoveringInteractable->SetCurrentInteractionTime(0.f, &Interactor);
				const EEI_InteractionPhase CurrentPhase = Interactor.HoveringInteractable->GetCurrentPhase();
				if (!bHasAuthority)
				{
					Interactor.HoveringInteractable->ClearLocalPredictedPhase();
				}
				else if (CurrentPhase != EEI_InteractionPhase::Completing &&
					CurrentPhase != EEI_InteractionPhase::Aborting &&
					CurrentPhase != EEI_InteractionPhase::Cooldown)
				{
					Interactor.HoveringInteractable->SetCurrentPhase(EEI_InteractionPhase::Idle);
				}
			}
			Interactor.ActiveHoldTarget.Reset();
			Interactor.ActiveHoldActionOptionTag = FGameplayTag();
		}
		else if (InteractableData.InteractionType == EEI_InteractionType::EIT_HoldWithDecay)
		{
			// 松手进入自然阻尼衰减：保持 Idle 以便随时续按，绝不覆盖为无计时器的 Aborting 导致永久锁死
			if (!bWasTriggered && bWasHoldingHoverTarget)
			{
				Interactor.RequestCancelInteractTarget(Interactor.HoveringInteractable);
				if (!bHasAuthority)
				{
					Interactor.HoveringInteractable->ClearLocalPredictedPhase();
				}
			}
			Interactor.ActiveHoldTarget.Reset();
			if (Interactor.HoveringInteractable->GetInteractionTime() <= 0.f)
			{
				Interactor.ActiveHoldActionOptionTag = FGameplayTag();
			}
		}
		else
		{
			const bool bIsOngoingQTE = (InteractableData.InteractionType == EEI_InteractionType::EIT_Mash ||
				InteractableData.InteractionType == EEI_InteractionType::EIT_TimedWindow) &&
				(Interactor.HoveringInteractable->GetVisualPhase() == EEI_InteractionPhase::ActiveLoop ||
				 Interactor.HoveringInteractable->GetInteractionTime() > 0.f);
			if (!bIsOngoingQTE)
			{
				Interactor.ActiveHoldTarget.Reset();
				Interactor.ActiveHoldActionOptionTag = FGameplayTag();
			}
		}
	}
}

void FEI_InteractorLocalRunner::ResetInteractionInputState(UEI_InteractorComponent& Interactor)
{
	UEI_InteractableComponent* PreviousActiveHold = Interactor.ActiveHoldTarget.Get();
	const bool bHadActiveHold = IsValid(PreviousActiveHold);

	Interactor.ActiveKeys.Reset();
	Interactor.TriggeredKeys.Reset();
	Interactor.ActiveKeyPressStartSeconds.Reset();
	Interactor.LastMashInputTimeSeconds = -1.0;
	Interactor.LastMashSyncSentTimeSeconds = -1.0;
	Interactor.LastMashSyncSentNormalizedProgress = -1.f;

	if (bHadActiveHold)
	{
		ClearHoverTargetRuntime(Interactor, PreviousActiveHold, true);
	}
	else
	{
		Interactor.ActiveHoldTarget.Reset();
		Interactor.ActiveHoldActionOptionTag = FGameplayTag();
	}

	if (IsValid(Interactor.HoveringInteractable) && Interactor.HoveringInteractable != PreviousActiveHold)
	{
		const EEI_InteractionPhase CurrentPhase = Interactor.HoveringInteractable->GetCurrentPhase();
		const bool bInTerminalPhase = (CurrentPhase == EEI_InteractionPhase::Completing ||
			CurrentPhase == EEI_InteractionPhase::Aborting ||
			CurrentPhase == EEI_InteractionPhase::Cooldown);
		if (!bInTerminalPhase && !Interactor.HoveringInteractable->IsOccupiedByOther(&Interactor) &&
			(CurrentPhase != EEI_InteractionPhase::Idle || Interactor.HoveringInteractable->GetInteractionTime() > 0.f))
		{
			Interactor.HoveringInteractable->SetCurrentInteractionTime(0.f, &Interactor);
			if (Interactor.GetOwner() && Interactor.GetOwner()->HasAuthority())
			{
				Interactor.HoveringInteractable->SetCurrentPhase(EEI_InteractionPhase::Idle);
			}
			else
			{
				Interactor.HoveringInteractable->ClearLocalPredictedPhase();
			}
		}
	}
}

void FEI_InteractorLocalRunner::UpdateInteraction(UEI_InteractorComponent& Interactor, float DeltaTime)
{
	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	const bool bAllowMultiOptions = Config.bEnableMultiActionOptions;
	const bool bHasAuthority = (Interactor.GetOwner() && Interactor.GetOwner()->HasAuthority());

	// 即使 ActiveKeys 为空，也要推进阻尼回退 (HoldWithDecay) 与 QTE 时钟 (TimedWindow/Mash)
	if (IsValid(Interactor.HoveringInteractable))
	{
		const FGameplayTag OptionTagToUse = Interactor.ActiveHoldActionOptionTag.IsValid()
			? Interactor.ActiveHoldActionOptionTag
			: Interactor.HoveringInteractable->GetActiveInteractionOptionTag();

		FEI_InteractableData HoverData;
		FGameplayTag ResolvedOptionTag;
		BuildEffectiveLocalData(Interactor.HoveringInteractable, nullptr, OptionTagToUse, Config, HoverData, ResolvedOptionTag);

		const EEI_InteractionType HoverType = HoverData.InteractionType;
		const float HoverDuration = HoverData.InteractionDuration;
		const float EffectiveDecayRate = HoverData.DecayRate;

		// TimedWindow 自主推进游标
		if (HoverType == EEI_InteractionType::EIT_TimedWindow &&
			Interactor.HoveringInteractable->GetInteractionTime() > 0.f &&
			Interactor.ActiveHoldTarget.Get() == Interactor.HoveringInteractable &&
			!Interactor.HoveringInteractable->IsOccupiedByOther(&Interactor))
		{
			if (!Interactor.HoveringInteractable->IsNotifyDrivenQTE())
			{
				const EEI_InteractionPhase Phase = Interactor.HoveringInteractable->GetVisualPhase();
				if (Phase != EEI_InteractionPhase::Aligning && Phase != EEI_InteractionPhase::Starting)
				{
					const float NewTime = Interactor.HoveringInteractable->GetInteractionTime() + DeltaTime;
					const float Progress = Interactor.HoveringInteractable->SetCurrentInteractionTime(NewTime, &Interactor, HoverDuration);
					if (Progress >= 1.f)
					{
						const FGameplayTag FailOptionTag = Interactor.ActiveHoldActionOptionTag;
						Local_Interact(Interactor, Interactor.HoveringInteractable, EEI_InteractionTriggerType::EITT_TimedFail, FailOptionTag);
						if (!bHasAuthority && Config.bEnableClientPrediction)
						{
							const float EffectiveAbortDur = Config.bEnablePhaseLifecycleDelays ? HoverData.AbortPhaseDuration : 0.f;
							Interactor.HoveringInteractable->SetLocalPredictedPhase(
								EffectiveAbortDur > 0.f ? EEI_InteractionPhase::Aborting : EEI_InteractionPhase::Idle);
						}
						Interactor.RequestInteractTarget(Interactor.HoveringInteractable, EEI_InteractionTriggerType::EITT_TimedFail, FailOptionTag);
						Interactor.HoveringInteractable->SetCurrentInteractionTime(0.f, &Interactor);
						Interactor.ActiveHoldTarget.Reset();
						Interactor.ActiveHoldActionOptionTag = FGameplayTag();
					}
				}
			}
		}

		// 检查当前是否有匹配的按键正在按住
		bool bIsActivelyHeld = false;
		for (UEI_InteractionKey* Key : Interactor.ActiveKeys)
		{
			if (!IsValid(Key)) continue;
			const FEI_InteractionOption* DummyOpt = nullptr;
			bool bDummyPrimary = false;
			MatchKeyToInteractableOption(Interactor, Interactor.HoveringInteractable, Key, bAllowMultiOptions, true, DummyOpt, bDummyPrimary);
			if (bDummyPrimary || DummyOpt != nullptr)
			{
				bIsActivelyHeld = true;
				break;
			}
		}

		// Mash 自然衰减（归零触发 EITT_MashFail，且对服务端进度同步执行节流）
		if (HoverType == EEI_InteractionType::EIT_Mash &&
			Interactor.HoveringInteractable->GetInteractionTime() > 0.f &&
			Interactor.ActiveHoldTarget.Get() == Interactor.HoveringInteractable &&
			!Interactor.HoveringInteractable->IsOccupiedByOther(&Interactor))
		{
			const float Duration = FMath::Max(0.01f, HoverDuration);
			const float DecayAmount = EffectiveDecayRate * Duration * DeltaTime;
			const float NewTime = FMath::Max(0.f, Interactor.HoveringInteractable->GetInteractionTime() - DecayAmount);
			Interactor.HoveringInteractable->SetCurrentInteractionTime(NewTime, &Interactor, Duration);
			if (NewTime <= 0.f)
			{
				const FGameplayTag FailOptionTag = Interactor.ActiveHoldActionOptionTag;
				Local_Interact(Interactor, Interactor.HoveringInteractable, EEI_InteractionTriggerType::EITT_MashFail, FailOptionTag);
				if (!bHasAuthority && Config.bEnableClientPrediction)
				{
					const float EffectiveAbortDur = Config.bEnablePhaseLifecycleDelays ? HoverData.AbortPhaseDuration : 0.f;
					Interactor.HoveringInteractable->SetLocalPredictedPhase(
						EffectiveAbortDur > 0.f ? EEI_InteractionPhase::Aborting : EEI_InteractionPhase::Idle);
				}
				Interactor.RequestInteractTarget(Interactor.HoveringInteractable, EEI_InteractionTriggerType::EITT_MashFail, FailOptionTag);
				Interactor.HoveringInteractable->SetCurrentInteractionTime(0.f, &Interactor);
				Interactor.ActiveHoldTarget.Reset();
				Interactor.ActiveHoldActionOptionTag = FGameplayTag();
				Interactor.LastMashSyncSentTimeSeconds = -1.0;
				Interactor.LastMashSyncSentNormalizedProgress = -1.f;
			}
			else if (!bHasAuthority)
			{
				const double WorldNow = Interactor.GetWorld() ? Interactor.GetWorld()->GetTimeSeconds() : 0.0;
				const float NormalizedProgress = FMath::Clamp(NewTime / Duration, 0.f, 1.f);
				const bool bIntervalElapsed = (Interactor.LastMashSyncSentTimeSeconds < 0.0) ||
					((WorldNow - Interactor.LastMashSyncSentTimeSeconds) >= MashDecaySyncMinIntervalSeconds);
				const bool bDeltaExceeded = (Interactor.LastMashSyncSentNormalizedProgress < 0.f) ||
					(FMath::Abs(NormalizedProgress - Interactor.LastMashSyncSentNormalizedProgress) >= MashDecaySyncMinProgressDelta);
				if (bIntervalElapsed || bDeltaExceeded)
				{
					Interactor.Server_SyncInteractionProgress(Interactor.HoveringInteractable, NewTime);
					Interactor.LastMashSyncSentTimeSeconds = WorldNow;
					Interactor.LastMashSyncSentNormalizedProgress = NormalizedProgress;
				}
			}
		}
		// HoldWithDecay 松手后阻尼回退
		else if (HoverType == EEI_InteractionType::EIT_HoldWithDecay &&
			!bIsActivelyHeld &&
			Interactor.HoveringInteractable->GetInteractionTime() > 0.f &&
			!Interactor.HoveringInteractable->IsOccupiedByOther(&Interactor))
		{
			const float Duration = FMath::Max(0.01f, HoverDuration);
			const float DecayAmount = EffectiveDecayRate * Duration * DeltaTime;
			const float NewTime = FMath::Max(0.f, Interactor.HoveringInteractable->GetInteractionTime() - DecayAmount);
			Interactor.HoveringInteractable->SetCurrentInteractionTime(NewTime, &Interactor, Duration);
			if (NewTime <= 0.f)
			{
				if (bHasAuthority)
				{
					const EEI_InteractionPhase Phase = Interactor.HoveringInteractable->GetCurrentPhase();
					if (Phase != EEI_InteractionPhase::Completing &&
						Phase != EEI_InteractionPhase::Aborting &&
						Phase != EEI_InteractionPhase::Cooldown)
					{
						Interactor.HoveringInteractable->SetCurrentPhase(EEI_InteractionPhase::Idle);
					}
				}
				else
				{
					Interactor.HoveringInteractable->ClearLocalPredictedPhase();
				}
				Interactor.ActiveHoldTarget.Reset();
				Interactor.ActiveHoldActionOptionTag = FGameplayTag();
			}
		}
	}

	if (Interactor.ActiveKeys.IsEmpty() || !IsValid(Interactor.HoveringInteractable)) return;

	// 复用成员快照数组，消除每帧堆分配
	Interactor.CachedActiveKeysSnapshot = Interactor.ActiveKeys;
	for (UEI_InteractionKey* Key : Interactor.CachedActiveKeysSnapshot)
	{
		if (!IsValid(Key) || !Interactor.ActiveKeys.Contains(Key)) continue;

		UEI_InteractableComponent* CurrentInteractable = Interactor.HoveringInteractable;
		if (!IsValid(CurrentInteractable)) break;

		const FEI_InteractionOption* MatchedOption = nullptr;
		bool bMatchedPrimary = false;
		MatchKeyToInteractableOption(Interactor, CurrentInteractable, Key, bAllowMultiOptions, true, MatchedOption, bMatchedPrimary);
		if (!bMatchedPrimary && !MatchedOption) continue;

		FEI_InteractableData EffectiveData;
		FGameplayTag EffectiveActionTag;
		BuildEffectiveLocalData(CurrentInteractable, MatchedOption, Interactor.ActiveHoldActionOptionTag, Config, EffectiveData, EffectiveActionTag);

		const EEI_InteractionPhase CurrentPhase = CurrentInteractable->GetVisualPhase();
		if (CurrentPhase == EEI_InteractionPhase::Aligning || CurrentPhase == EEI_InteractionPhase::Starting) continue;

		if (RequiresHeldProgress(EffectiveData.InteractionType) && Interactor.ActiveHoldTarget.Get() != CurrentInteractable) continue;

		bool bRepeat = false;
		bool bConsume = false;
		bool bAutoChain = false;
		ResolveEffectiveKeyBehaviorFlags(CurrentInteractable, MatchedOption, Key, bRepeat, bConsume, bAutoChain);

		if (Interactor.TriggeredKeys.Contains(Key) && !bRepeat) continue;

		if (EffectiveData.InteractionType == EEI_InteractionType::EIT_Mash ||
			EffectiveData.InteractionType == EEI_InteractionType::EIT_TimedWindow)
		{
			continue;
		}

		const float Progress = CurrentInteractable->SetCurrentInteractionTime(
			CurrentInteractable->GetInteractionTime() + DeltaTime,
			&Interactor,
			EffectiveData.InteractionDuration);

		if (Progress >= 1.f)
		{
			const EEI_InteractionTriggerType TriggerType =
				EffectiveData.InteractionType == EEI_InteractionType::EIT_Press
					? EEI_InteractionTriggerType::EITT_Press
					: EEI_InteractionTriggerType::EITT_Hold;

			if (CurrentInteractable->CanInteract(&Interactor))
			{
				Interactor.TriggeredKeys.AddUnique(Key);
				Local_Interact(Interactor, CurrentInteractable, TriggerType, EffectiveActionTag);
				if (!bHasAuthority && Config.bEnableClientPrediction)
				{
					CurrentInteractable->CommitInteraction(&Interactor);
				}
				Interactor.RequestInteractTarget(CurrentInteractable, TriggerType, EffectiveActionTag);

				if (bRepeat)
				{
					Interactor.RequestBeginInteractTarget(CurrentInteractable);
				}
				else
				{
					Interactor.ActiveHoldTarget.Reset();
					Interactor.ActiveHoldActionOptionTag = FGameplayTag();
				}
			}
			else
			{
				Interactor.ActiveHoldTarget.Reset();
				Interactor.ActiveHoldActionOptionTag = FGameplayTag();
			}

			if (Interactor.ActiveKeys.Contains(Key) && bConsume && !bAutoChain)
			{
				if (UWorld* World = Interactor.GetWorld())
				{
					const TWeakObjectPtr<UEI_InteractionKey> WeakKey(Key);
					World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(&Interactor, [&Interactor, WeakKey]()
					{
						if (UEI_InteractionKey* ResolvedKey = WeakKey.Get())
						{
							Interactor.InteractionInput(ResolvedKey, false);
						}
					}));
				}
			}
		}
	}
}

bool FEI_InteractorLocalRunner::TryTriggerInteraction(
	UEI_InteractorComponent& Interactor,
	UEI_InteractableComponent* Interactable,
	UEI_InteractionKey* Key,
	EEI_InteractionTriggerType TriggerType,
	FGameplayTag ActionOptionTag)
{
	if (!IsValid(Interactable)) return false;

	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	const FEI_InteractableData EffectiveData = Interactable->GetEffectiveInteractableData();
	EEI_InteractionType EffectiveType = EffectiveData.InteractionType;
	const FEI_InteractionOption* MatchedOption = nullptr;

	if (Config.bEnableMultiActionOptions && ActionOptionTag.IsValid())
	{
		MatchedOption = EffectiveData.FindOptionByTag(ActionOptionTag);
		if (MatchedOption) EffectiveType = MatchedOption->InteractionType;
	}
	else if (!Config.bEnableMultiActionOptions)
	{
		ActionOptionTag = FGameplayTag();
	}

	if (!IsInteractionTriggerAllowed(EffectiveType, TriggerType)) return false;

	bool bRepeat = false;
	bool bConsume = false;
	bool bAutoChain = false;
	ResolveEffectiveKeyBehaviorFlags(Interactable, MatchedOption, Key, bRepeat, bConsume, bAutoChain);

	if (IsValid(Key) && Interactor.TriggeredKeys.Contains(Key) && !bRepeat) return false;

	const FEI_InteractionQueryResult QueryResult = Interactable->QueryCanInteract(&Interactor);
	if (!QueryResult.bCanInteract)
	{
		Interactable->OnInteractionDenied.Broadcast(&Interactor, Interactable, QueryResult.DenyReasonText);
		return false;
	}

	if (IsValid(Key)) Interactor.TriggeredKeys.AddUnique(Key);

	Local_Interact(Interactor, Interactable, TriggerType, ActionOptionTag);
	const bool bHasAuthority = (Interactor.GetOwner() && Interactor.GetOwner()->HasAuthority());
	if (!bHasAuthority && Config.bEnableClientPrediction)
	{
		Interactable->CommitInteraction(&Interactor);
	}
	Interactor.RequestInteractTarget(Interactable, TriggerType, ActionOptionTag);
	return true;
}

void FEI_InteractorLocalRunner::Local_Interact(
	UEI_InteractorComponent& Interactor,
	UEI_InteractableComponent* Interactable,
	EEI_InteractionTriggerType TriggerType,
	FGameplayTag ActionOptionTag)
{
	if (!IsValid(Interactable)) return;

	const bool bIsFailure = (TriggerType == EEI_InteractionTriggerType::EITT_TimedFail ||
		TriggerType == EEI_InteractionTriggerType::EITT_MashFail);
	const bool bHasAuthority = (Interactor.GetOwner() && Interactor.GetOwner()->HasAuthority());

	if (bIsFailure)
	{
		// Standalone / ListenServer 下失败播报由服务端权威路径唯一触发，防止双播 OnInteractionFailed
		if (bHasAuthority) return;
		if (!UEI_InteractionSettings::GetActiveConfig().bEnableClientPrediction) return;

		Interactable->PredictInteract(&Interactor, TriggerType, ActionOptionTag);
		Interactor.OnInteractionFailed.Broadcast(&Interactor, Interactable->GetOwner(), TriggerType);
		return;
	}

	if (!UEI_InteractionSettings::GetActiveConfig().bEnableClientPrediction) return;

	Interactable->PredictInteract(&Interactor, TriggerType, ActionOptionTag);
	Interactor.OnPredictedInteract.Broadcast(Interactable);
}

void FEI_InteractorLocalRunner::HandleHoveringInteractableChanged(
	UEI_InteractorComponent& Interactor,
	UEI_InteractableComponent* PreviousHoveringInteractable)
{
	if (PreviousHoveringInteractable != Interactor.HoveringInteractable)
	{
		if (IsValid(PreviousHoveringInteractable))
		{
			// 若 UpdateDetection 已清理 ActiveHoldTarget，此处不会重复发送 Reliable Cancel RPC
			ClearHoverTargetRuntime(Interactor, PreviousHoveringInteractable, true);
		}
		if (Interactor.ActiveHoldTarget.Get() != Interactor.HoveringInteractable)
		{
			Interactor.ActiveHoldTarget.Reset();
			Interactor.ActiveHoldActionOptionTag = FGameplayTag();
		}
	}

	if (Interactor.IsInteractionPromptSuppressed()) return;
	if (!IsValid(Interactor.HoveringInteractable) ||
		Interactor.HoveringInteractable == PreviousHoveringInteractable ||
		Interactor.ActiveKeys.IsEmpty())
	{
		return;
	}

	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	const EEI_InteractionType EffectiveType = Interactor.HoveringInteractable->GetInteractionType();
	const bool bHasAuthority = (Interactor.GetOwner() && Interactor.GetOwner()->HasAuthority());
	const bool bAllowLocalEffects = bHasAuthority || Config.bEnableClientPrediction;

	Interactor.CachedActiveKeysSnapshot = Interactor.ActiveKeys;
	for (UEI_InteractionKey* Key : Interactor.CachedActiveKeysSnapshot)
	{
		if (!IsValid(Key) || !Interactor.ActiveKeys.Contains(Key)) continue;
		if (!FEI_InteractorInputRouter::CanAutoInteractHeldKeyOnHover(Interactor, Key, Interactor.HoveringInteractable)) continue;

		Interactor.TriggeredKeys.Remove(Key);

		if (!RequiresHeldProgress(EffectiveType))
		{
			TryTriggerInteraction(Interactor, Interactor.HoveringInteractable, Key, EEI_InteractionTriggerType::EITT_Press, FGameplayTag());
		}
		else
		{
			Interactor.ActiveHoldTarget = Interactor.HoveringInteractable;
			Interactor.ActiveHoldActionOptionTag = FGameplayTag();
			Interactor.RequestBeginInteractTarget(Interactor.HoveringInteractable);
			if (bAllowLocalEffects) Interactor.HoveringInteractable->BeginInteractionPhase(&Interactor);
		}
	}
}

void FEI_InteractorLocalRunner::SetSelectedOptionIndex(UEI_InteractorComponent& Interactor, int32 InIndex)
{
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableMultiActionOptions)
	{
		Interactor.SelectedOptionIndex = 0;
		if (IsValid(Interactor.HoveringInteractable)) Interactor.HoveringInteractable->SetActiveInteractionOptionTag(FGameplayTag());
		return;
	}

	// 切换选项前先安全取消正在进行中的长按/QTE，避免原目标状态残留
	if (UEI_InteractableComponent* ActiveHold = Interactor.ActiveHoldTarget.Get())
	{
		ClearHoverTargetRuntime(Interactor, ActiveHold, true);
	}

	Interactor.SelectedOptionIndex = FMath::Max(0, InIndex);
	if (!IsValid(Interactor.HoveringInteractable)) return;

	const int32 NumOptions = Interactor.HoveringInteractable->GetInteractableData().InteractionOptions.Num();
	FGameplayTag NewOptionTag;
	if (Interactor.SelectedOptionIndex > 0 && Interactor.SelectedOptionIndex <= NumOptions)
	{
		NewOptionTag = Interactor.HoveringInteractable->GetInteractableData().InteractionOptions[Interactor.SelectedOptionIndex - 1].OptionTag;
	}
	Interactor.HoveringInteractable->SetActiveInteractionOptionTag(NewOptionTag);

	if (IsValid(Interactor.InteractionPromptPresenter) &&
		Interactor.PresentedInteractionPromptTarget.Get() == Interactor.HoveringInteractable)
	{
		// 仅刷新提示控件，不广播 OnUpdateWidgetInfo 以免重置子选项专属模式显示
		Interactor.HoveringInteractable->RefreshInteractionPromptWidget(Interactor.InteractionPromptPresenter->GetWidget());
		Interactor.InteractionPromptPresenter->RequestRenderUpdate();
	}
}

void FEI_InteractorLocalRunner::CycleInteractionOption(UEI_InteractorComponent& Interactor, bool bForward)
{
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableMultiActionOptions || !IsValid(Interactor.HoveringInteractable))
	{
		Interactor.SelectedOptionIndex = 0;
		if (IsValid(Interactor.HoveringInteractable)) Interactor.HoveringInteractable->SetActiveInteractionOptionTag(FGameplayTag());
		return;
	}

	const int32 NumOptions = Interactor.HoveringInteractable->GetInteractableData().InteractionOptions.Num();
	if (NumOptions <= 0)
	{
		Interactor.SelectedOptionIndex = 0;
		return;
	}

	if (UEI_InteractableComponent* ActiveHold = Interactor.ActiveHoldTarget.Get())
	{
		ClearHoverTargetRuntime(Interactor, ActiveHold, true);
	}

	const int32 TotalCount = NumOptions + 1;
	Interactor.SelectedOptionIndex = bForward
		? ((Interactor.SelectedOptionIndex + 1) % TotalCount)
		: ((Interactor.SelectedOptionIndex - 1 + TotalCount) % TotalCount);

	FGameplayTag NewOptionTag;
	if (Interactor.SelectedOptionIndex > 0 && Interactor.SelectedOptionIndex <= NumOptions)
	{
		NewOptionTag = Interactor.HoveringInteractable->GetInteractableData().InteractionOptions[Interactor.SelectedOptionIndex - 1].OptionTag;
	}
	Interactor.HoveringInteractable->SetActiveInteractionOptionTag(NewOptionTag);

	if (IsValid(Interactor.InteractionPromptPresenter) &&
		Interactor.PresentedInteractionPromptTarget.Get() == Interactor.HoveringInteractable)
	{
		Interactor.HoveringInteractable->RefreshInteractionPromptWidget(Interactor.InteractionPromptPresenter->GetWidget());
		Interactor.InteractionPromptPresenter->RequestRenderUpdate();
	}
}
