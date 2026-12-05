// Copyright Vinipi Studios 2024. All rights reserved.

#include "Components/Submodules/EI_InteractorServerValidator.h"

#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/Submodules/EI_InteractorDetectionPipeline.h"
#include "Components/Submodules/EI_InteractorLocalRunner.h"
#include "Data/EI_InteractionKey.h"
#include "Engine/World.h"
#include "ExampleInteraction.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagAssetInterface.h"
#include "Ports/EI_InteractableInterface.h"
#include "Settings/EI_InteractionSettings.h"
#include "Subsystems/EI_InteractionWorldSubsystem.h"

namespace
{
	bool IsRemoteClientInteractor(const UEI_InteractorComponent& Interactor)
	{
		const APawn* PawnOwner = Cast<APawn>(Interactor.GetOwner());
		const APlayerController* PC = PawnOwner ? Cast<APlayerController>(PawnOwner->GetController()) : nullptr;
		return (PC != nullptr && !PC->IsLocalController()) || (PawnOwner && PawnOwner->GetNetConnection() != nullptr);
	}

	bool HasRealInteractableComponent(const AActor* TargetActor)
	{
		if (!IsValid(TargetActor)) return false;

		TInlineComponentArray<UEI_InteractableComponent*> Components(TargetActor);
		for (const UEI_InteractableComponent* Comp : Components)
		{
			if (IsValid(Comp) && !Comp->HasAnyFlags(RF_Transient) && !Comp->IsAutoBridgeComponent())
			{
				return true;
			}
		}
		return false;
	}

	bool ValidateInteractorGameplayTags(
		const AActor* OwnerActor,
		const FEI_InteractableData& Data,
		const FEI_FeatureConfig& Config,
		FString& OutDenyReason)
	{
		if (!Config.bEnableGameplayTagFiltering) return true;
		if (Data.RequiredInteractorTags.IsEmpty() && Data.BlockedInteractorTags.IsEmpty()) return true;

		FGameplayTagContainer OwnedTags;
		if (const IGameplayTagAssetInterface* TagInterface = Cast<IGameplayTagAssetInterface>(OwnerActor))
		{
			TagInterface->GetOwnedGameplayTags(OwnedTags);
		}

		if (!Data.RequiredInteractorTags.IsEmpty() && !OwnedTags.HasAll(Data.RequiredInteractorTags))
		{
			OutDenyReason = TEXT("Missing Required Interactor Tags");
			return false;
		}

		if (!Data.BlockedInteractorTags.IsEmpty() && OwnedTags.HasAny(Data.BlockedInteractorTags))
		{
			OutDenyReason = TEXT("Blocked By Interactor Tags");
			return false;
		}

		return true;
	}
}

bool FEI_InteractorServerValidator::DoesTargetMatchServerHold(
	const UEI_InteractorComponent& Interactor,
	const UObject* CurrentTargetObj,
	const UEI_InteractableComponent* Interactable,
	const AActor* EffectiveActor)
{
	const UObject* Held = Interactor.ServerHoldTarget.Get();
	if (!Held) return false;
	if (Held == CurrentTargetObj) return true;
	if (IsValid(Interactable)) return Held == Interactable;
	if (IsValid(EffectiveActor)) return Held == EffectiveActor;
	return false;
}

void FEI_InteractorServerValidator::ReleaseTargetIfHeld(
	UEI_InteractorComponent& Interactor,
	const UObject* CurrentTargetObj,
	UEI_InteractableComponent* Interactable,
	AActor* EffectiveActor,
	bool bResetPhaseToIdle)
{
	if (DoesTargetMatchServerHold(Interactor, CurrentTargetObj, Interactable, EffectiveActor))
	{
		ReleaseAndClearServerHoldTarget(Interactor, bResetPhaseToIdle, true);
		return;
	}

	// 不清除无关目标的合法 ServerHoldTarget，仅在当前被拒组件被本交互者非持久占用时归还其锁
	if (IsValid(Interactable) &&
		Interactable->GetOccupyingInteractor() == &Interactor &&
		!Interactable->GetPersistOccupancyAfterCommit())
	{
		Interactable->ReleaseReservation(&Interactor);
	}
	else if (!IsValid(Interactable) && IsValid(EffectiveActor))
	{
		if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(Interactor.GetWorld()))
		{
			if (Subsystem->GetActorOccupant(EffectiveActor) == &Interactor)
			{
				Subsystem->ReleaseActorOccupancy(EffectiveActor, &Interactor);
			}
		}
	}
}

bool FEI_InteractorServerValidator::IsValidTriggerType(EEI_InteractionTriggerType TriggerType)
{
	switch (TriggerType)
	{
	case EEI_InteractionTriggerType::EITT_Press:
	case EEI_InteractionTriggerType::EITT_Hold:
	case EEI_InteractionTriggerType::EITT_MashSuccess:
	case EEI_InteractionTriggerType::EITT_MashFail:
	case EEI_InteractionTriggerType::EITT_TimedSuccess:
	case EEI_InteractionTriggerType::EITT_TimedSweetSpot:
	case EEI_InteractionTriggerType::EITT_TimedFail:
		return true;
	default:
		return false;
	}
}

bool FEI_InteractorServerValidator::ValidateSyncProgressParams(float NewInteractionTime)
{
	return FMath::IsFinite(NewInteractionTime) && NewInteractionTime >= 0.f && NewInteractionTime <= 3600.f;
}

bool FEI_InteractorServerValidator::CheckServerRpcRateLimit(UEI_InteractorComponent& Interactor)
{
	if (Interactor.MaxServerRpcCallsPerSecond <= 0) return true;
	if (!IsRemoteClientInteractor(Interactor)) return true;

	const UWorld* World = Interactor.GetWorld();
	if (!IsValid(World)) return true;

	const double Now = World->GetTimeSeconds();
	if (Interactor.RpcRateWindowStartTime < 0.0 || (Now - Interactor.RpcRateWindowStartTime) >= 1.0)
	{
		Interactor.RpcRateWindowStartTime = Now;
		Interactor.RpcRateWindowCount = 1;
		return true;
	}

	if (Interactor.RpcRateWindowCount >= Interactor.MaxServerRpcCallsPerSecond)
	{
		UE_LOG(LogEI, Warning, TEXT("Server RPC rate limit exceeded for %s (%d calls/s)"),
			*GetNameSafe(Interactor.GetOwner()), Interactor.MaxServerRpcCallsPerSecond);
		return false;
	}

	++Interactor.RpcRateWindowCount;
	return true;
}

void FEI_InteractorServerValidator::ReleaseAndClearServerHoldTarget(
	UEI_InteractorComponent& Interactor,
	bool bResetPhaseToIdle,
	bool bClearOptionTag)
{
	if (UObject* HeldObj = Interactor.ServerHoldTarget.Get())
	{
		if (UEI_InteractableComponent* HeldComp = Cast<UEI_InteractableComponent>(HeldObj))
		{
			const EEI_InteractionPhase Phase = HeldComp->GetCurrentPhase();
			const bool bInPreCommit = (Phase == EEI_InteractionPhase::Aligning ||
				Phase == EEI_InteractionPhase::Starting ||
				Phase == EEI_InteractionPhase::ActiveLoop);
			const bool bInTerminal = (Phase == EEI_InteractionPhase::Completing ||
				Phase == EEI_InteractionPhase::Aborting ||
				Phase == EEI_InteractionPhase::Cooldown);

			if (!HeldComp->GetPersistOccupancyAfterCommit() || bInPreCommit)
			{
				HeldComp->ReleaseReservation(&Interactor);
			}
			if (bResetPhaseToIdle && !bInTerminal)
			{
				HeldComp->SetCurrentPhase(EEI_InteractionPhase::Idle);
			}
		}
		else if (AActor* HeldActor = Cast<AActor>(HeldObj))
		{
			if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(Interactor.GetWorld()))
			{
				Subsystem->ReleaseActorOccupancy(HeldActor, &Interactor);
			}
		}
	}

	Interactor.ServerHoldTarget.Reset();
	Interactor.ServerHoldStartTime = 0.0;
	Interactor.ServerCumulativeHoldSeconds = 0.0;
	Interactor.ServerLastReleaseTime = 0.0;
	if (bClearOptionTag) Interactor.ActiveHoldActionOptionTag = FGameplayTag();
}

void FEI_InteractorServerValidator::Server_InteractTarget_Implementation(
	UEI_InteractorComponent& Interactor,
	AActor* TargetActor,
	UEI_InteractableComponent* Interactable,
	EEI_InteractionTriggerType TriggerType,
	FGameplayTag ActionOptionTag)
{
	if (!CheckServerRpcRateLimit(Interactor)) return;
	if (!IsValid(TargetActor) && !IsValid(Interactable)) return;

	if (IsValid(TargetActor) && IsValid(Interactable) && Interactable->GetOwner() != TargetActor)
	{
		Interactor.DispatchValidationResult(TargetActor, nullptr, false, TEXT("Interactable Owner Mismatch"));
		return;
	}

	AActor* EffectiveActor = IsValid(TargetActor) ? TargetActor : Interactable->GetOwner();
	const AActor* OwnerActor = Interactor.GetOwner();
	UWorld* World = Interactor.GetWorld();
	if (!IsValid(EffectiveActor) || !IsValid(OwnerActor) || !IsValid(World)) return;

	if (EffectiveActor->GetWorld() != World || (IsValid(Interactable) && Interactable->GetWorld() != World))
	{
		Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Cross-World Target Rejected"));
		return;
	}

	// 阻止恶意客户端对拥有真实 UEI_InteractableComponent 的 Actor 传 nullptr 降级走纯接口绕过组件校验
	if (!IsValid(Interactable) && HasRealInteractableComponent(EffectiveActor))
	{
		Interactor.DispatchValidationResult(EffectiveActor, nullptr, false, TEXT("Interactable Component Required"));
		return;
	}

	UObject* CurrentTargetObj = IsValid(Interactable)
		? static_cast<UObject*>(Interactable)
		: static_cast<UObject*>(EffectiveActor);
	bool bMatchesServerHold = DoesTargetMatchServerHold(Interactor, CurrentTargetObj, Interactable, EffectiveActor);

	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	const float RangeScale = FMath::Max(0.1f, Config.DetectionRangeScale);
	const float SlackScale = FMath::Max(0.f, Config.ServerValidationSlackScale);
	const float CooldownScale = FMath::Max(0.f, Config.GlobalCooldownScale);
	const float MashScale = FMath::Max(0.1f, Config.GlobalMashIncrementScale);

	FEI_InteractableData Data;
	if (IsValid(Interactable))
	{
		Data = Interactable->GetEffectiveInteractableData();
	}
	else
	{
		if (!IEI_InteractableInterface::EI_IsTargetActive(EffectiveActor))
		{
			ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
			Interactor.DispatchValidationResult(EffectiveActor, nullptr, false, TEXT("Interaction Disabled"));
			return;
		}
		if (!IEI_InteractableInterface::EI_TryGetInteractionData(EffectiveActor, Data))
		{
			ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
			Interactor.DispatchValidationResult(EffectiveActor, nullptr, false, TEXT("Missing Interactable Data"));
			return;
		}
	}

	FGameplayTag EffectiveOptionTag;
	if (Config.bEnableMultiActionOptions)
	{
		EffectiveOptionTag = ActionOptionTag.IsValid()
			? ActionOptionTag
			: (bMatchesServerHold ? Interactor.ActiveHoldActionOptionTag : FGameplayTag());
	}

	const UEI_InteractionKey* MatchedOptionKey = nullptr;
	if (EffectiveOptionTag.IsValid())
	{
		const FEI_InteractionOption* MatchedOpt = Data.FindOptionByTag(EffectiveOptionTag);
		if (!MatchedOpt)
		{
			ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
			Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Invalid Action Option Tag"));
			return;
		}

		Data.InteractionType = MatchedOpt->InteractionType;
		if (MatchedOpt->InteractionDuration > 0.f) Data.InteractionDuration = MatchedOpt->InteractionDuration;
		if (MatchedOpt->MashIncrement > 0.f) Data.MashIncrement = MatchedOpt->MashIncrement;
		MatchedOptionKey = MatchedOpt->InteractionKey.Get();
	}

	const bool bNotifyQTE = IsValid(Interactable) && Interactable->IsNotifyDrivenQTE();
	const float DurationScale = bNotifyQTE ? 1.f : FMath::Max(0.05f, Config.GlobalDurationScale);
	Data.InteractionDuration *= DurationScale;
	Data.DelayBetweenInteraction *= CooldownScale;
	Data.MashIncrement *= MashScale;
	if (!Config.bEnablePhaseLifecycleDelays)
	{
		Data.AligningPhaseDuration = 0.f;
		Data.StartingPhaseDuration = 0.f;
		Data.CompletionPhaseDuration = 0.f;
		Data.AbortPhaseDuration = 0.f;
	}

	if (!FEI_InteractorLocalRunner::IsInteractionTriggerAllowed(Data.InteractionType, TriggerType))
	{
		ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
		Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Interaction Trigger Validation Failed"));
		return;
	}

	const float MaxReachableDistance =
		(Interactor.DetectionBoxForwardOffset * RangeScale) +
		(Interactor.DetectionBoxHalfExtent * RangeScale).Size() +
		(Interactor.ServerValidationSlack * SlackScale);
	if (!FEI_InteractorDetectionPipeline::IsTargetWithinServerReach(
		Interactor, OwnerActor, EffectiveActor, Interactable, MaxReachableDistance))
	{
		ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
		Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Distance Validation Failed"));
		return;
	}

	if (Interactor.bCheckLineOfSight && Config.bEnableLineOfSightCheck &&
		!FEI_InteractorDetectionPipeline::PerformLineOfSightTrace(Interactor, EffectiveActor, Interactable))
	{
		ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
		Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Line of Sight Blocked"));
		return;
	}

	if (Config.bEnableDirectionalConeCheck && IsValid(Interactable) &&
		!Interactable->IsLocationWithinInteractionCone(OwnerActor->GetActorLocation()))
	{
		ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
		Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Directional Cone Validation Failed"));
		return;
	}

	FString TagDenyReason;
	if (!ValidateInteractorGameplayTags(OwnerActor, Data, Config, TagDenyReason))
	{
		ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
		Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TagDenyReason);
		return;
	}

	if (Config.bEnableServerOccupancyLock)
	{
		if (IsValid(Interactable))
		{
			if (Interactable->IsOccupiedByOther(&Interactor))
			{
				ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
				Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Interactable Occupied"));
				return;
			}
		}
		else if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(World))
		{
			if (Subsystem->IsActorOccupiedByOther(EffectiveActor, &Interactor))
			{
				ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
				Interactor.DispatchValidationResult(EffectiveActor, nullptr, false, TEXT("Interactable Occupied"));
				return;
			}
		}
	}

	const bool bIsFailure = (TriggerType == EEI_InteractionTriggerType::EITT_TimedFail ||
		TriggerType == EEI_InteractionTriggerType::EITT_MashFail);

	if (bIsFailure)
	{
		if (IsValid(Interactable))
		{
			if (!Interactable->IsInteractionActive())
			{
				Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Interaction Disabled"));
				return;
			}
			const EEI_InteractionPhase CurrentPhase = Interactable->GetCurrentPhase();
			if (CurrentPhase == EEI_InteractionPhase::Completing ||
				CurrentPhase == EEI_InteractionPhase::Aborting ||
				CurrentPhase == EEI_InteractionPhase::Cooldown)
			{
				Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Invalid Failure State"));
				return;
			}
		}

		// 仅允许已合法进入该目标长按/QTE 会话或 Notify QTE 窗口的发起者触发失败，阻断远程伪造失败包
		const bool bHasValidFailSession = bMatchesServerHold ||
			(bNotifyQTE &&
			 Interactable->GetCurrentPhase() == EEI_InteractionPhase::ActiveLoop &&
			 !Interactable->IsOccupiedByOther(&Interactor));
		if (!bHasValidFailSession)
		{
			Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Invalid Failure State"));
			return;
		}

		if (bMatchesServerHold)
		{
			ReleaseAndClearServerHoldTarget(Interactor, false, true);
		}

		if (IsValid(Interactable))
		{
			Interactable->Interact(&Interactor, false, TriggerType, EffectiveOptionTag);
			Interactable->ReleaseReservation(&Interactor);
		}
		else
		{
			IEI_InteractableInterface::EI_TryExecuteInteraction(EffectiveActor, &Interactor, false, TriggerType);
			if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(World))
			{
				Subsystem->ReleaseActorOccupancy(EffectiveActor, &Interactor);
			}
		}

		Interactor.OnInteractionFailed.Broadcast(&Interactor, EffectiveActor, TriggerType);
		Interactor.DispatchValidationResult(EffectiveActor, Interactable, true, TEXT(""));
		return;
	}

	const bool bIsHoldLike = (TriggerType == EEI_InteractionTriggerType::EITT_Hold ||
		TriggerType == EEI_InteractionTriggerType::EITT_MashSuccess ||
		TriggerType == EEI_InteractionTriggerType::EITT_TimedSuccess ||
		TriggerType == EEI_InteractionTriggerType::EITT_TimedSweetSpot);

	if (bIsHoldLike)
	{
		const double PhaseDelay = bNotifyQTE
			? 0.0
			: (static_cast<double>(Data.AligningPhaseDuration) + static_cast<double>(Data.StartingPhaseDuration));
		const double TotalExpectedMinDuration = static_cast<double>(Data.InteractionDuration) + PhaseDelay;

		if (Config.bEnableServerHoldDurationValidation && TotalExpectedMinDuration > 0.05)
		{
			if (IsRemoteClientInteractor(Interactor))
			{
				if (bNotifyQTE &&
					(!bMatchesServerHold || Interactor.ServerHoldStartTime <= 0.0) &&
					Interactable->GetNotifyQTEStartTime() > 0.0 &&
					Interactable->GetCurrentPhase() == EEI_InteractionPhase::ActiveLoop &&
					!Interactable->IsOccupiedByOther(&Interactor))
				{
					if (Interactor.ServerHoldTarget.IsValid() && !bMatchesServerHold)
					{
						ReleaseAndClearServerHoldTarget(Interactor, true, false);
					}
					Interactor.ServerHoldStartTime = Interactable->GetNotifyQTEStartTime();
					Interactor.ServerHoldTarget = Interactable;
					bMatchesServerHold = true;
				}

				if (!bMatchesServerHold || Interactor.ServerHoldStartTime <= 0.0)
				{
					ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
					Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Hold Not Initiated"));
					return;
				}

				const double WorldNow = World->GetTimeSeconds();

				if (TriggerType == EEI_InteractionTriggerType::EITT_Hold)
				{
					double ElapsedHold = WorldNow - Interactor.ServerHoldStartTime;
					if (Data.InteractionType == EEI_InteractionType::EIT_HoldWithDecay)
					{
						ElapsedHold += Interactor.ServerCumulativeHoldSeconds;
					}
					const double MinRequiredHold = FMath::Max(0.05, TotalExpectedMinDuration * 0.8);
					if (ElapsedHold < MinRequiredHold)
					{
						// 拒绝后恢复目标阶段为 Idle 并清理 ServerHoldTarget，杜绝无主 ActiveLoop 残留
						ReleaseAndClearServerHoldTarget(Interactor, true, true);
						Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Hold Duration Validation Failed"));
						return;
					}
				}
				else if (TriggerType == EEI_InteractionTriggerType::EITT_MashSuccess)
				{
					const double ElapsedHold = WorldNow - Interactor.ServerHoldStartTime;
					const float Increment = FMath::Max(0.01f, Data.MashIncrement);
					const float Frequency = Data.MaxMashFrequency > 0.f ? Data.MaxMashFrequency : 20.f;
					const double MinMashSeconds = FMath::Max(0.05, static_cast<double>(((1.0f / Increment) - 1.0f) / Frequency) * 0.8);
					if (ElapsedHold < MinMashSeconds)
					{
						ReleaseAndClearServerHoldTarget(Interactor, true, true);
						Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Mash Duration Validation Failed"));
						return;
					}
				}
				else if (TriggerType == EEI_InteractionTriggerType::EITT_TimedSuccess ||
					TriggerType == EEI_InteractionTriggerType::EITT_TimedSweetSpot)
				{
					const double ElapsedHold = WorldNow - Interactor.ServerHoldStartTime - PhaseDelay;
					const double Duration = FMath::Max(0.05, static_cast<double>(Data.InteractionDuration));
					const double ServerProgress = ElapsedHold / Duration;
					// 双重封顶容差：相对进度 <= 20% 且绝对时间 <= 0.25s，防止长时长 QTE 被宽松容差绕过
					const double Tolerance = FMath::Min(0.20, 0.25 / Duration);

					float WindowStart = Data.TimedWindowStart;
					float WindowEnd = Data.TimedWindowEnd;
					float SweetStart = Data.TimedSweetSpotStart;
					float SweetEnd = Data.TimedSweetSpotEnd;
					if (IsValid(Interactable))
					{
						Interactable->GetTimedWindowBounds(WindowStart, WindowEnd, SweetStart, SweetEnd);
					}

					const bool bWindowValid = (TriggerType == EEI_InteractionTriggerType::EITT_TimedSweetSpot)
						? (ServerProgress >= static_cast<double>(SweetStart) - Tolerance &&
						   ServerProgress <= static_cast<double>(SweetEnd) + Tolerance)
						: (ServerProgress >= static_cast<double>(WindowStart) - Tolerance &&
						   ServerProgress <= static_cast<double>(WindowEnd) + Tolerance);

					if (!bWindowValid)
					{
						ReleaseAndClearServerHoldTarget(Interactor, true, true);
						Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Timed Window Validation Failed"));
						return;
					}
				}
			}
		}
	}

	if (IsValid(Interactable))
	{
		// 严格走权威 QueryCanInteract，彻底移除 Completing 豁免短路，杜绝单帧重放刷奖励漏洞
		const FEI_InteractionQueryResult QueryResult = Interactable->QueryCanInteract(&Interactor);
		if (!QueryResult.bCanInteract)
		{
			ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
			const FString DenyReasonStr = QueryResult.DenyReasonText.IsEmpty()
				? TEXT("CanInteract Validation Failed")
				: QueryResult.DenyReasonText.ToString();
			Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, DenyReasonStr);
			return;
		}

		Interactable->Interact(&Interactor, false, TriggerType, EffectiveOptionTag);
		if (Config.bEnablePhaseLifecycleDelays && Data.CompletionPhaseDuration > 0.f)
		{
			Interactable->ReserveInteractable(&Interactor);
		}

		const bool bCommitted = Interactable->CommitInteraction(&Interactor);
		const bool bKeepPersistedOccupancy = bCommitted &&
			Interactable->GetPersistOccupancyAfterCommit() &&
			!Interactable->GetAllowConcurrentInteractors();
		const bool bKeepNotifyQTEOccupancy = bNotifyQTE &&
			!Interactable->IsNotifyQTECompleted() &&
			Interactable->GetCurrentPhase() == EEI_InteractionPhase::ActiveLoop;

		if (bKeepPersistedOccupancy || bKeepNotifyQTEOccupancy)
		{
			Interactable->ReserveInteractable(&Interactor);
		}
		else if (!bCommitted || !Config.bEnablePhaseLifecycleDelays || Data.CompletionPhaseDuration <= 0.f)
		{
			Interactable->ReleaseReservation(&Interactor);
		}

		bool bRepeatWhileHeld = false;
		if (IsValid(MatchedOptionKey))
		{
			bRepeatWhileHeld = MatchedOptionKey->bRepeatWhileHeld;
		}
		else if (Data.HasKeyOverride())
		{
			bRepeatWhileHeld = Data.GetKeyRepeat();
		}
		else if (const UEI_InteractionKey* ResolvedKey = Interactable->GetResolvedInteractionKey())
		{
			bRepeatWhileHeld = ResolvedKey->bRepeatWhileHeld;
		}

		const bool bRetainHoldForRepeat = bIsHoldLike &&
			TriggerType == EEI_InteractionTriggerType::EITT_Hold &&
			Data.InteractionType != EEI_InteractionType::EIT_HoldWithDecay &&
			bRepeatWhileHeld &&
			!bKeepPersistedOccupancy;

		if (bRetainHoldForRepeat)
		{
			Interactor.ServerHoldTarget = CurrentTargetObj;
			Interactor.ServerHoldStartTime = World->GetTimeSeconds();
			Interactor.ServerCumulativeHoldSeconds = 0.0;
			Interactor.ServerLastReleaseTime = 0.0;
		}
		else if (bMatchesServerHold)
		{
			Interactor.ServerHoldTarget.Reset();
			Interactor.ServerHoldStartTime = 0.0;
			Interactor.ServerCumulativeHoldSeconds = 0.0;
			Interactor.ServerLastReleaseTime = 0.0;
			Interactor.ActiveHoldActionOptionTag = FGameplayTag();
		}

		Interactor.OnInteract.Broadcast(Interactable);
		Interactor.DispatchValidationResult(EffectiveActor, Interactable, true, TEXT(""));
		return;
	}

	// 纯接口 Actor 权威执行分支
	const double NowSeconds = World->GetTimeSeconds();
	const double MaxStaleAge = FMath::Max(5.0, static_cast<double>(Config.StaleRecordCleanMaxAgeSeconds));
	if (Data.DelayBetweenInteraction > 0.f)
	{
		if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(World))
		{
			Subsystem->CleanStaleEntries(NowSeconds, MaxStaleAge);
			if (Subsystem->IsActorInCooldown(EffectiveActor, Data.DelayBetweenInteraction, NowSeconds))
			{
				ReleaseTargetIfHeld(Interactor, CurrentTargetObj, nullptr, EffectiveActor, false);
				Interactor.DispatchValidationResult(EffectiveActor, nullptr, false, TEXT("Cooldown Active"));
				return;
			}
		}

		for (auto It = Interactor.ServerActorLastInteractionTimes.CreateIterator(); It; ++It)
		{
			if (NowSeconds - It.Value() > MaxStaleAge) It.RemoveCurrent();
		}

		if (const double* LastTime = Interactor.ServerActorLastInteractionTimes.Find(TObjectKey<AActor>(EffectiveActor)))
		{
			if (NowSeconds - *LastTime < static_cast<double>(Data.DelayBetweenInteraction))
			{
				ReleaseTargetIfHeld(Interactor, CurrentTargetObj, nullptr, EffectiveActor, false);
				Interactor.DispatchValidationResult(EffectiveActor, nullptr, false, TEXT("Cooldown Active"));
				return;
			}
		}
	}

	if (!IEI_InteractableInterface::EI_CanInteractTarget(EffectiveActor, &Interactor))
	{
		ReleaseTargetIfHeld(Interactor, CurrentTargetObj, nullptr, EffectiveActor, false);
		Interactor.DispatchValidationResult(EffectiveActor, nullptr, false, TEXT("CanInteract Validation Failed"));
		return;
	}

	if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(World))
	{
		if (Data.DelayBetweenInteraction > 0.f)
		{
			Subsystem->SetActorLastInteractionTime(EffectiveActor, NowSeconds);
		}
		Subsystem->ReleaseActorOccupancy(EffectiveActor, &Interactor);
	}

	if (Data.DelayBetweenInteraction > 0.f)
	{
		Interactor.ServerActorLastInteractionTimes.Add(TObjectKey<AActor>(EffectiveActor), NowSeconds);
	}

	bool bRepeatWhileHeld = false;
	if (IsValid(MatchedOptionKey))
	{
		bRepeatWhileHeld = MatchedOptionKey->bRepeatWhileHeld;
	}
	else if (Data.HasKeyOverride())
	{
		bRepeatWhileHeld = Data.GetKeyRepeat();
	}
	else if (const UEI_InteractionKey* LoadedKey = Data.InteractionKey.Get())
	{
		bRepeatWhileHeld = LoadedKey->bRepeatWhileHeld;
	}

	const bool bRetainHoldForRepeat = bIsHoldLike &&
		TriggerType == EEI_InteractionTriggerType::EITT_Hold &&
		Data.InteractionType != EEI_InteractionType::EIT_HoldWithDecay &&
		bRepeatWhileHeld;

	if (bRetainHoldForRepeat)
	{
		Interactor.ServerHoldTarget = CurrentTargetObj;
		Interactor.ServerHoldStartTime = NowSeconds;
		Interactor.ServerCumulativeHoldSeconds = 0.0;
		Interactor.ServerLastReleaseTime = 0.0;
	}
	else if (bMatchesServerHold)
	{
		Interactor.ServerHoldTarget.Reset();
		Interactor.ServerHoldStartTime = 0.0;
		Interactor.ServerCumulativeHoldSeconds = 0.0;
		Interactor.ServerLastReleaseTime = 0.0;
		Interactor.ActiveHoldActionOptionTag = FGameplayTag();
	}

	IEI_InteractableInterface::EI_TryExecuteInteraction(EffectiveActor, &Interactor, false, TriggerType);
	UEI_InteractableComponent* BroadcastComp = EffectiveActor->FindComponentByClass<UEI_InteractableComponent>();
	Interactor.OnInteract.Broadcast(BroadcastComp);
	Interactor.DispatchValidationResult(EffectiveActor, nullptr, true, TEXT(""));
}

void FEI_InteractorServerValidator::Server_BeginInteractTarget_Implementation(
	UEI_InteractorComponent& Interactor,
	AActor* TargetActor,
	UEI_InteractableComponent* Interactable,
	FGameplayTag ActionOptionTag)
{
	if (!CheckServerRpcRateLimit(Interactor)) return;
	if (!IsValid(TargetActor) && !IsValid(Interactable)) return;

	if (IsValid(TargetActor) && IsValid(Interactable) && Interactable->GetOwner() != TargetActor)
	{
		Interactor.DispatchValidationResult(TargetActor, nullptr, false, TEXT("Interactable Owner Mismatch"));
		return;
	}

	AActor* EffectiveActor = IsValid(TargetActor) ? TargetActor : Interactable->GetOwner();
	const AActor* OwnerActor = Interactor.GetOwner();
	UWorld* World = Interactor.GetWorld();
	if (!IsValid(EffectiveActor) || !IsValid(OwnerActor) || !IsValid(World)) return;

	if (EffectiveActor->GetWorld() != World || (IsValid(Interactable) && Interactable->GetWorld() != World))
	{
		Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Cross-World Target Rejected"));
		return;
	}

	if (!IsValid(Interactable) && HasRealInteractableComponent(EffectiveActor))
	{
		Interactor.DispatchValidationResult(EffectiveActor, nullptr, false, TEXT("Interactable Component Required"));
		return;
	}

	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	const float RangeScale = FMath::Max(0.1f, Config.DetectionRangeScale);
	const float SlackScale = FMath::Max(0.f, Config.ServerValidationSlackScale);
	if (!Config.bEnableMultiActionOptions) ActionOptionTag = FGameplayTag();

	UObject* CurrentTargetObj = IsValid(Interactable)
		? static_cast<UObject*>(Interactable)
		: static_cast<UObject*>(EffectiveActor);

	FEI_InteractableData Data;
	if (IsValid(Interactable))
	{
		Data = Interactable->GetEffectiveInteractableData();
	}
	else
	{
		if (!IEI_InteractableInterface::EI_IsTargetActive(EffectiveActor))
		{
			ReleaseTargetIfHeld(Interactor, CurrentTargetObj, nullptr, EffectiveActor, true);
			Interactor.DispatchValidationResult(EffectiveActor, nullptr, false, TEXT("Interaction Disabled"));
			return;
		}
		if (!IEI_InteractableInterface::EI_TryGetInteractionData(EffectiveActor, Data))
		{
			ReleaseTargetIfHeld(Interactor, CurrentTargetObj, nullptr, EffectiveActor, true);
			Interactor.DispatchValidationResult(EffectiveActor, nullptr, false, TEXT("Missing Interactable Data"));
			return;
		}
	}

	if (ActionOptionTag.IsValid())
	{
		if (!Data.ApplyOptionOverrides(ActionOptionTag))
		{
			ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
			Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Invalid Action Option Tag"));
			return;
		}
	}

	const float MaxReachableDistance =
		(Interactor.DetectionBoxForwardOffset * RangeScale) +
		(Interactor.DetectionBoxHalfExtent * RangeScale).Size() +
		(Interactor.ServerValidationSlack * SlackScale);
	if (!FEI_InteractorDetectionPipeline::IsTargetWithinServerReach(
		Interactor, OwnerActor, EffectiveActor, Interactable, MaxReachableDistance))
	{
		ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
		Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Distance Validation Failed"));
		return;
	}

	if (Interactor.bCheckLineOfSight && Config.bEnableLineOfSightCheck &&
		!FEI_InteractorDetectionPipeline::PerformLineOfSightTrace(Interactor, EffectiveActor, Interactable))
	{
		ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
		Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Line of Sight Blocked"));
		return;
	}

	if (Config.bEnableDirectionalConeCheck && IsValid(Interactable) &&
		!Interactable->IsLocationWithinInteractionCone(OwnerActor->GetActorLocation()))
	{
		ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
		Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Directional Cone Validation Failed"));
		return;
	}

	FString TagDenyReason;
	if (!ValidateInteractorGameplayTags(OwnerActor, Data, Config, TagDenyReason))
	{
		ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
		Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TagDenyReason);
		return;
	}

	// 严格前置准入校验：彻底移除对 ServerHoldTarget 的无条件 QueryCanInteract 豁免短路
	if (IsValid(Interactable))
	{
		const FEI_InteractionQueryResult QueryResult = Interactable->QueryCanInteract(&Interactor);
		if (!QueryResult.bCanInteract)
		{
			ReleaseTargetIfHeld(Interactor, CurrentTargetObj, Interactable, EffectiveActor, true);
			const FString DenyReasonStr = QueryResult.DenyReasonText.IsEmpty()
				? TEXT("CanInteract Validation Failed")
				: QueryResult.DenyReasonText.ToString();
			Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, DenyReasonStr);
			return;
		}

		if (Config.bEnableServerOccupancyLock && Interactable->IsOccupiedByOther(&Interactor))
		{
			Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Interactable Occupied"));
			return;
		}
	}
	else
	{
		if (!IEI_InteractableInterface::EI_CanInteractTarget(EffectiveActor, &Interactor))
		{
			ReleaseTargetIfHeld(Interactor, CurrentTargetObj, nullptr, EffectiveActor, true);
			Interactor.DispatchValidationResult(EffectiveActor, nullptr, false, TEXT("CanInteract Validation Failed"));
			return;
		}

		if (Config.bEnableServerOccupancyLock)
		{
			if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(World))
			{
				if (Subsystem->IsActorOccupiedByOther(EffectiveActor, &Interactor))
				{
					Interactor.DispatchValidationResult(EffectiveActor, nullptr, false, TEXT("Interactable Occupied"));
					return;
				}
			}
		}
	}

	// 仅在新目标全部校验通过后才切换释放旧目标独占锁（同时覆盖组件锁与纯接口 WorldSubsystem 锁）
	const bool bSwitchingTarget = Interactor.ServerHoldTarget.IsValid() &&
		!DoesTargetMatchServerHold(Interactor, CurrentTargetObj, Interactable, EffectiveActor);
	if (bSwitchingTarget)
	{
		ReleaseAndClearServerHoldTarget(Interactor, true, true);
	}

	if (IsValid(Interactable))
	{
		if (Config.bEnableServerOccupancyLock && !Interactable->ReserveInteractable(&Interactor))
		{
			Interactor.DispatchValidationResult(EffectiveActor, Interactable, false, TEXT("Interactable Occupied"));
			return;
		}
		Interactable->SetActiveInteractionOptionTag(ActionOptionTag);
		Interactable->BeginInteractionPhase(&Interactor);
	}
	else if (Config.bEnableServerOccupancyLock)
	{
		if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(World))
		{
			if (!Subsystem->TryOccupyActor(EffectiveActor, &Interactor))
			{
				Interactor.DispatchValidationResult(EffectiveActor, nullptr, false, TEXT("Interactable Occupied"));
				return;
			}
		}
	}

	Interactor.ActiveHoldActionOptionTag = ActionOptionTag;

	const bool bNotifyQTE = IsValid(Interactable) && Interactable->IsNotifyDrivenQTE();
	const float DurationScale = bNotifyQTE ? 1.f : FMath::Max(0.05f, Config.GlobalDurationScale);
	Data.InteractionDuration *= DurationScale;
	Data.DecayRate *= FMath::Max(0.f, Config.GlobalDecayRateScale);

	const double WorldNow = World->GetTimeSeconds();
	if (Data.InteractionType == EEI_InteractionType::EIT_HoldWithDecay)
	{
		if (DoesTargetMatchServerHold(Interactor, CurrentTargetObj, Interactable, EffectiveActor) &&
			Interactor.ServerLastReleaseTime > 0.0)
		{
			const double ReleaseDuration = FMath::Max(0.0, WorldNow - Interactor.ServerLastReleaseTime);
			const double DecayAmount = ReleaseDuration * static_cast<double>(Data.DecayRate) * static_cast<double>(Data.InteractionDuration);
			Interactor.ServerCumulativeHoldSeconds = FMath::Max(0.0, Interactor.ServerCumulativeHoldSeconds - DecayAmount);
		}
		else if (!DoesTargetMatchServerHold(Interactor, CurrentTargetObj, Interactable, EffectiveActor))
		{
			Interactor.ServerCumulativeHoldSeconds = 0.0;
		}
		Interactor.ServerLastReleaseTime = 0.0;
	}
	else
	{
		Interactor.ServerCumulativeHoldSeconds = 0.0;
		Interactor.ServerLastReleaseTime = 0.0;
	}

	Interactor.ServerHoldTarget = CurrentTargetObj;
	Interactor.ServerHoldStartTime = WorldNow;
}

void FEI_InteractorServerValidator::Server_CancelInteractTarget_Implementation(
	UEI_InteractorComponent& Interactor,
	AActor* TargetActor,
	UEI_InteractableComponent* Interactable,
	FGameplayTag ActionOptionTag)
{
	if (!CheckServerRpcRateLimit(Interactor)) return;
	if (IsValid(TargetActor) && IsValid(Interactable) && Interactable->GetOwner() != TargetActor) return;

	AActor* EffectiveActor = IsValid(TargetActor) ? TargetActor : (Interactable ? Interactable->GetOwner() : nullptr);
	if (!IsValid(EffectiveActor) && !IsValid(Interactable)) return;

	UObject* CurrentTargetObj = IsValid(Interactable)
		? static_cast<UObject*>(Interactable)
		: static_cast<UObject*>(EffectiveActor);

	const bool bMatchesServerHold = DoesTargetMatchServerHold(Interactor, CurrentTargetObj, Interactable, EffectiveActor);
	bool bIsOccupant = false;
	if (IsValid(Interactable))
	{
		if (Interactable->IsOccupiedByOther(&Interactor)) return;
		bIsOccupant = (Interactable->GetOccupyingInteractor() == &Interactor);
	}
	else if (IsValid(EffectiveActor))
	{
		if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(Interactor.GetWorld()))
		{
			bIsOccupant = (Subsystem->GetActorOccupant(EffectiveActor) == &Interactor);
		}
	}

	// 严格归属权校验：仅允许取消自身正在持有或占用的目标，阻断远程越权重置任意交互物
	if (!bMatchesServerHold && !bIsOccupant) return;

	if (IsValid(Interactable))
	{
		const EEI_InteractionPhase CurrentPhase = Interactable->GetCurrentPhase();
		const bool bIsPreCommitActivePhase = (CurrentPhase == EEI_InteractionPhase::Aligning ||
			CurrentPhase == EEI_InteractionPhase::Starting ||
			CurrentPhase == EEI_InteractionPhase::ActiveLoop);
		if (CurrentPhase != EEI_InteractionPhase::Completing &&
			CurrentPhase != EEI_InteractionPhase::Aborting &&
			CurrentPhase != EEI_InteractionPhase::Cooldown)
		{
			if (bIsPreCommitActivePhase || !Interactable->GetPersistOccupancyAfterCommit())
			{
				Interactable->ReleaseReservation(&Interactor);
			}
			Interactable->SetCurrentPhase(EEI_InteractionPhase::Idle);
		}
	}
	else if (IsValid(EffectiveActor))
	{
		if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(Interactor.GetWorld()))
		{
			Subsystem->ReleaseActorOccupancy(EffectiveActor, &Interactor);
		}
	}

	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	FEI_InteractableData Data;
	if (IsValid(Interactable))
	{
		Data = Interactable->GetEffectiveInteractableData();
	}
	else if (IsValid(EffectiveActor))
	{
		IEI_InteractableInterface::EI_TryGetInteractionData(EffectiveActor, Data);
	}

	if (Config.bEnableMultiActionOptions)
	{
		FGameplayTag EffectiveOptionTag = ActionOptionTag.IsValid() ? ActionOptionTag : Interactor.ActiveHoldActionOptionTag;
		if (!EffectiveOptionTag.IsValid() && IsValid(Interactable))
		{
			EffectiveOptionTag = Interactable->GetActiveInteractionOptionTag();
		}
		Data.ApplyOptionOverrides(EffectiveOptionTag);
	}

	if (IsValid(Interactable) &&
		Data.InteractionType != EEI_InteractionType::EIT_HoldWithDecay &&
		!Interactable->IsNotifyDrivenQTE())
	{
		Interactable->SetCurrentInteractionTime(0.f, &Interactor);
	}

	if (bMatchesServerHold)
	{
		const bool bRetainDampingOptionTag = (Data.InteractionType == EEI_InteractionType::EIT_HoldWithDecay &&
			IsValid(Interactable) &&
			Interactable->GetInteractionTime() > 0.f);
		if (!bRetainDampingOptionTag) Interactor.ActiveHoldActionOptionTag = FGameplayTag();

		const double CurrentTime = Interactor.GetWorld() ? Interactor.GetWorld()->GetTimeSeconds() : 0.0;
		if (Data.InteractionType == EEI_InteractionType::EIT_HoldWithDecay && Interactor.ServerHoldStartTime > 0.0)
		{
			Interactor.ServerCumulativeHoldSeconds += FMath::Max(0.0, CurrentTime - Interactor.ServerHoldStartTime);
			Interactor.ServerLastReleaseTime = CurrentTime;
		}
		else
		{
			Interactor.ServerCumulativeHoldSeconds = 0.0;
			Interactor.ServerLastReleaseTime = 0.0;
			Interactor.ServerHoldTarget.Reset();
		}
		Interactor.ServerHoldStartTime = 0.0;
	}
}

void FEI_InteractorServerValidator::Server_SyncInteractionProgress_Implementation(
	UEI_InteractorComponent& Interactor,
	UEI_InteractableComponent* Interactable,
	float NewInteractionTime)
{
	if (!CheckServerRpcRateLimit(Interactor)) return;
	if (!IsValid(Interactable)) return;
	if (!ValidateSyncProgressParams(NewInteractionTime)) return;
	if (Interactor.ServerHoldTarget.Get() != Interactable) return;
	if (Interactable->IsOccupiedByOther(&Interactor)) return;
	if (!FEI_InteractorDetectionPipeline::IsInteractableReachableByServer(Interactor, Interactable)) return;

	EEI_InteractionType Type = Interactable->GetInteractionType();
	float Duration = 0.f;
	float DecayRate = 0.f;
	Interactable->GetEffectiveInteractionDetails(Type, Duration, DecayRate);
	if (Type != EEI_InteractionType::EIT_Mash || Duration <= 0.f) return;

	const float ClampedTime = FMath::Clamp(NewInteractionTime, 0.f, Duration * 0.99f);
	Interactable->SetCurrentInteractionTime(ClampedTime, &Interactor, Duration);
}

void FEI_InteractorServerValidator::RollbackClientPredictedInteraction(
	UEI_InteractorComponent& Interactor,
	AActor* Target,
	UEI_InteractableComponent* Interactable,
	const FString& FailureReason)
{
	// 无论本地或客户端，服务端拒绝均应清理匹配目标的本地 ActiveHoldTarget，防止客户端状态悬空
	if (UEI_InteractableComponent* HeldTarget = Interactor.ActiveHoldTarget.Get())
	{
		const bool bMatchesHeld = (IsValid(Interactable) && HeldTarget == Interactable) ||
			(!IsValid(Interactable) && IsValid(Target) && HeldTarget->GetOwner() == Target);
		if (bMatchesHeld)
		{
			Interactor.ActiveHoldTarget.Reset();
			Interactor.ActiveHoldActionOptionTag = FGameplayTag();
			Interactor.LastMashSyncSentTimeSeconds = -1.0;
			Interactor.LastMashSyncSentNormalizedProgress = -1.f;
		}
	}

	// ListenServer / Standalone 下具有权威权限，严禁回滚权威冷却、权威占位或权威阶段
	if (Interactor.GetOwner() && Interactor.GetOwner()->HasAuthority()) return;

	UEI_InteractableComponent* TargetComp = Interactable;
	if (!IsValid(TargetComp) && IsValid(Target))
	{
		// 仅在单组件 Actor 上回退查找，杜绝多组件 Actor 误清其他组件的冷却与占位
		TInlineComponentArray<UEI_InteractableComponent*> TargetComps(Target);
		if (TargetComps.Num() == 1)
		{
			TargetComp = TargetComps[0];
		}
	}
	if (!IsValid(TargetComp)) return;

	TargetComp->ClearLocalPredictedPhase();

	if (TargetComp->GetOccupyingInteractor() == &Interactor)
	{
		TargetComp->ClearPersistedOccupancy();
		TargetComp->ReleaseReservation(&Interactor);
	}

	if (!FailureReason.Equals(TEXT("Cooldown Active"), ESearchCase::IgnoreCase) &&
		(TargetComp->GetOccupyingInteractor() == &Interactor || !TargetComp->IsReserved()))
	{
		TargetComp->ResetInteractionCooldown();
	}
}
