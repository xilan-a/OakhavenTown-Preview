// Copyright Vinipi Studios 2024. All rights reserved.

#include "Animation/EI_AnimNotifyState_QTEWindow.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Settings/EI_InteractionSettings.h"
#include "Subsystems/EI_InteractionWorldSubsystem.h"

namespace
{
	FORCEINLINE bool IsActorLocallyControlled(const AActor* Actor)
	{
		if (!IsValid(Actor)) return false;
		if (const APawn* Pawn = Cast<APawn>(Actor)) return Pawn->IsLocallyControlled();
		if (const APlayerController* PC = Cast<APlayerController>(Actor)) return PC->IsLocalController();
		return false;
	}
}

UEI_AnimNotifyState_QTEWindow::UEI_AnimNotifyState_QTEWindow()
{
	bIsNativeBranchingPoint = true;
#if WITH_EDITORONLY_DATA
	NotifyColor = FColor(255, 200, 50, 255);
	bShouldFireInEditor = false;
#endif
}

float UEI_AnimNotifyState_QTEWindow::GetCurrentProgress(const USkeletalMeshComponent* MeshComp) const
{
	if (!IsValid(MeshComp)) return 0.f;
	if (const UEI_InteractionWorldSubsystem* WorldSubsystem = UEI_InteractionWorldSubsystem::Get(MeshComp))
	{
		if (const FEI_AnimNotifyQTEState* State = WorldSubsystem->FindAnimNotifyQTEState(MeshComp, this))
		{
			return (State->TotalDuration > 0.f) ? FMath::Clamp(State->ElapsedDuration / State->TotalDuration, 0.f, 1.f) : 0.f;
		}
	}
	return 0.f;
}

bool UEI_AnimNotifyState_QTEWindow::IsQTECompleted(const USkeletalMeshComponent* MeshComp) const
{
	if (!IsValid(MeshComp)) return false;
	if (const UEI_InteractionWorldSubsystem* WorldSubsystem = UEI_InteractionWorldSubsystem::Get(MeshComp))
	{
		if (const FEI_AnimNotifyQTEState* State = WorldSubsystem->FindAnimNotifyQTEState(MeshComp, this))
		{
			if (State->bCompleted) return true;
			if (State->TargetInteractable.IsValid() && State->TargetInteractable->IsNotifyQTECompleted()) return true;
			return false;
		}
	}

	if (const AActor* OwnerActor = MeshComp->GetOwner())
	{
		if (const UEI_InteractableComponent* Interactable = OwnerActor->FindComponentByClass<UEI_InteractableComponent>()) return Interactable->IsNotifyQTECompleted();
	}
	return false;
}

void UEI_AnimNotifyState_QTEWindow::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
	if (!IsValid(MeshComp)) return;

	UWorld* World = MeshComp->GetWorld();
	if (!IsValid(World) || !World->IsGameWorld()) return;

	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	if (!Config.bEnableAnimNotifyQTE) return;

	UEI_InteractionWorldSubsystem* WorldSubsystem = UEI_InteractionWorldSubsystem::Get(World);
	if (!WorldSubsystem) return;

	UEI_InteractableComponent* Interactable = nullptr;
	UEI_InteractorComponent* Interactor = nullptr;
	AActor* MeshOwner = MeshComp->GetOwner();

	if (IsValid(MeshOwner))
	{
		Interactable = MeshOwner->FindComponentByClass<UEI_InteractableComponent>();
		Interactor = MeshOwner->FindComponentByClass<UEI_InteractorComponent>();
		if (!Interactable && Interactor)
		{
			Interactable = Interactor->GetHoveringInteractable();
			if (!Interactable) Interactable = Interactor->ActiveHoldTarget.Get();
		}
		if (!Interactor && Interactable)
		{
			Interactor = Interactable->GetOccupyingInteractor();
		}
	}

	const bool bHasAuthority = (IsValid(Interactable) && IsValid(Interactable->GetOwner()) && Interactable->GetOwner()->HasAuthority())
		|| (IsValid(MeshOwner) && MeshOwner->HasAuthority());
	const bool bInteractorIsLocal = IsValid(Interactor) && IsActorLocallyControlled(Interactor->GetOwner());
	const bool bMeshOwnerIsLocal = IsActorLocallyControlled(MeshOwner);
	const bool bIsLocal = bInteractorIsLocal || bMeshOwnerIsLocal;

	// SimulatedProxy 严禁篡改他人的交互状态、发送 RPC 或触发全局时间膨胀
	if (!bHasAuthority && !bIsLocal) return;

	const float SafeTotalDuration = FMath::Max(KINDA_SMALL_NUMBER, TotalDuration);
	FEI_AnimNotifyQTEState& State = WorldSubsystem->BeginAnimNotifyQTEState(MeshComp, this, SafeTotalDuration);
	State.TargetInteractable = Interactable;
	State.TargetInteractor = Interactor;
	State.Montage = Cast<UAnimMontage>(Animation);
	State.bAuthorityStarted = bHasAuthority;
	State.bLocalPredictedStarted = bIsLocal;

	// 单机模式使用引用计数全局时间膨胀栈；多人模式禁止拖慢整局世界
	if (bEnableTimeDilation && Config.bEnableQTETimeDilation && World->GetNetMode() == NM_Standalone)
	{
		WorldSubsystem->PushQTETimeDilation(State.GetTimeDilationToken(), CustomTimeDilation);
		State.bTimeDilationPushed = true;
	}

	if (!IsValid(Interactable)) return;

	FEI_RuntimeQTEParams Params;
	Params.InteractionType = OverrideInteractionType;
	Params.TotalDuration = SafeTotalDuration;
	Params.TimedWindowStart = TimedWindowStart;
	Params.TimedWindowEnd = TimedWindowEnd;
	Params.TimedSweetSpotStart = TimedSweetSpotStart;
	Params.TimedSweetSpotEnd = TimedSweetSpotEnd;
	Params.GetSanitizedTimedWindowBounds(
		Params.TimedWindowStart,
		Params.TimedWindowEnd,
		Params.TimedSweetSpotStart,
		Params.TimedSweetSpotEnd);
	Params.OverrideKey = OverrideKey;
	Params.OverridePromptText = OverridePromptText;
	Params.MeshComp = MeshComp;
	Params.Montage = State.Montage;
	Params.SuccessSectionName = SuccessSectionName;
	Params.FailSectionName = FailSectionName;

	Interactable->BeginNotifyQTEWindow(Params);

	if (bHasAuthority)
	{
		Interactable->SetCurrentPhase(EEI_InteractionPhase::ActiveLoop);
		Interactable->SetCurrentInteractionTime(KINDA_SMALL_NUMBER, Interactor);
	}
	else if (bIsLocal)
	{
		Interactable->SetLocalPredictedPhase(EEI_InteractionPhase::ActiveLoop);
		Interactable->SetCurrentInteractionTime(KINDA_SMALL_NUMBER, Interactor);
	}

	// 仅本地控制端发起预测请求（避免 Server/SimulatedProxy 越权发 RPC）
	if (bInteractorIsLocal && IsValid(Interactor))
	{
		Interactor->RequestBeginInteractTarget(Interactable);
	}

	// 动态监听 QTE 成功，持久化记录委托句柄并在 NotifyEnd 精准解绑；蒙太奇跳转委托组件单点幂等防重入
	TWeakObjectPtr<USkeletalMeshComponent> WeakMeshComp = MeshComp;
	TWeakObjectPtr<const UEI_AnimNotifyState_QTEWindow> WeakNotify = this;
	TWeakObjectPtr<UEI_InteractionWorldSubsystem> WeakSubsystem = WorldSubsystem;

	State.OnInteractNativeHandle = Interactable->OnInteractWithTriggerNative.AddWeakLambda(
		MeshComp,
		[WeakMeshComp, WeakNotify, WeakSubsystem](
			UEI_InteractorComponent*, UEI_InteractableComponent* Comp, bool, EEI_InteractionTriggerType TriggerType, FGameplayTag)
		{
			const bool bIsSuccess = (TriggerType == EEI_InteractionTriggerType::EITT_TimedSuccess
				|| TriggerType == EEI_InteractionTriggerType::EITT_TimedSweetSpot
				|| TriggerType == EEI_InteractionTriggerType::EITT_MashSuccess);
			if (!bIsSuccess) return;

			if (IsValid(Comp))
			{
				Comp->SetNotifyQTECompleted(true);
				Comp->TryJumpNotifyQTESuccessSection();
			}

			if (WeakSubsystem.IsValid() && WeakMeshComp.IsValid() && WeakNotify.IsValid())
			{
				if (FEI_AnimNotifyQTEState* ActiveState = WeakSubsystem->FindAnimNotifyQTEState(WeakMeshComp.Get(), WeakNotify.Get()))
				{
					ActiveState->bCompleted = true;
					ActiveState->bSectionJumped = true;
				}
			}
		});
}

void UEI_AnimNotifyState_QTEWindow::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);
	if (!IsValid(MeshComp)) return;

	UWorld* World = MeshComp->GetWorld();
	if (!IsValid(World) || !World->IsGameWorld()) return;
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableAnimNotifyQTE) return;

	UEI_InteractionWorldSubsystem* WorldSubsystem = UEI_InteractionWorldSubsystem::Get(World);
	if (!WorldSubsystem) return;

	FEI_AnimNotifyQTEState* State = WorldSubsystem->FindAnimNotifyQTEState(MeshComp, this);
	if (!State) return;

	State->ElapsedDuration += FrameDeltaTime;

	// 严格使用 NotifyBegin 绑定的持久化目标，绝不在 Tick 重查 HoveringInteractable
	UEI_InteractableComponent* Interactable = State->TargetInteractable.Get();
	UEI_InteractorComponent* Interactor = State->TargetInteractor.Get();
	if (!IsValid(Interactable) || State->bCompleted || Interactable->IsNotifyQTECompleted()) return;

	const bool bInActiveLoop = (Interactable->GetCurrentPhase() == EEI_InteractionPhase::ActiveLoop)
		|| (Interactable->GetVisualPhase() == EEI_InteractionPhase::ActiveLoop);
	if (bInActiveLoop && Interactable->GetInteractionType() == EEI_InteractionType::EIT_TimedWindow)
	{
		const float BaseTime = (Interactable->GetInteractionTime() <= KINDA_SMALL_NUMBER * 2.f) ? 0.f : Interactable->GetInteractionTime();
		const float NewTime = BaseTime + FrameDeltaTime;
		Interactable->SetCurrentInteractionTime(NewTime, Interactor);
	}
}

void UEI_AnimNotifyState_QTEWindow::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);
	if (!IsValid(MeshComp)) return;

	UWorld* World = MeshComp->GetWorld();
	if (!IsValid(World) || !World->IsGameWorld()) return;

	UEI_InteractionWorldSubsystem* WorldSubsystem = UEI_InteractionWorldSubsystem::Get(World);
	if (!WorldSubsystem) return;

	// 无论 bEnableAnimNotifyQTE / bEnableQTETimeDilation 热开关是否被关闭，只要曾激活状态就必须完成清理与时间膨胀归还
	FEI_AnimNotifyQTEState StateCopy;
	if (!WorldSubsystem->ConsumeAnimNotifyQTEState(MeshComp, this, StateCopy)) return;

	if (StateCopy.bTimeDilationPushed)
	{
		WorldSubsystem->PopQTETimeDilation(StateCopy.GetTimeDilationToken());
	}

	UEI_InteractableComponent* Interactable = StateCopy.TargetInteractable.Get();
	UEI_InteractorComponent* Interactor = StateCopy.TargetInteractor.Get();

	if (IsValid(Interactable) && StateCopy.OnInteractNativeHandle.IsValid())
	{
		Interactable->OnInteractWithTriggerNative.Remove(StateCopy.OnInteractNativeHandle);
	}

	const bool bCompleted = StateCopy.bCompleted || (IsValid(Interactable) && Interactable->IsNotifyQTECompleted());
	const EEI_InteractionTriggerType FailTriggerType = (OverrideInteractionType == EEI_InteractionType::EIT_Mash)
		? EEI_InteractionTriggerType::EITT_MashFail
		: EEI_InteractionTriggerType::EITT_TimedFail;

	if (IsValid(Interactable))
	{
		const bool bHasAuthority = IsValid(Interactable->GetOwner()) && Interactable->GetOwner()->HasAuthority();
		if (!bCompleted)
		{
			if (bHasAuthority && Interactable->GetCurrentPhase() == EEI_InteractionPhase::ActiveLoop)
			{
				Interactable->Interact(Interactor, false, FailTriggerType);
				if (IsValid(Interactor))
				{
					Interactable->ReleaseReservation(Interactor);
					Interactor->RequestCancelInteractTarget(Interactable);
				}
				else if (UEI_InteractorComponent* Occupant = Interactable->GetOccupyingInteractor())
				{
					Interactable->ReleaseReservation(Occupant);
				}
			}
			else if (!bHasAuthority && StateCopy.bLocalPredictedStarted)
			{
				Interactable->ClearLocalPredictedPhase();
				if (IsValid(Interactor)) Interactor->RequestCancelInteractTarget(Interactable);
			}
		}

		Interactable->EndNotifyQTEWindow();
	}

	if (!bCompleted && !StateCopy.bSectionJumped && !FailSectionName.IsNone())
	{
		if (UAnimInstance* AnimInst = MeshComp->GetAnimInstance())
		{
			UAnimMontage* Montage = StateCopy.Montage.IsValid() ? StateCopy.Montage.Get() : Cast<UAnimMontage>(Animation);
			if (IsValid(Montage) && AnimInst->Montage_IsPlaying(Montage) && AnimInst->Montage_GetCurrentSection(Montage) != FailSectionName)
			{
				AnimInst->Montage_JumpToSection(FailSectionName, Montage);
			}
		}
	}
}
