// Copyright Vinipi Studios 2024. All rights reserved.

#include "Components/Submodules/EI_InteractorDetectionPipeline.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/Submodules/EI_InteractorInputRouter.h"
#include "Components/Submodules/EI_InteractorLocalRunner.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "ExampleInteraction.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Ports/EI_InteractableInterface.h"
#include "Settings/EI_InteractionSettings.h"

namespace
{
	constexpr float MaxLoSFallbackOffsetCm = 40.f;
	constexpr float DefaultLoSUpwardFallbackCm = 35.f;
	const FName NAME_BlocksThroughInteractionTag(TEXT("EI_BlocksThroughInteraction"));

	bool IsBlockedByThroughInteractionBarrier(
		const UWorld* World,
		const FVector& Start,
		const FVector& End,
		ECollisionChannel DetectionChannel,
		FCollisionQueryParams BaseParams)
	{
		if (!World) return false;
		for (int32 Step = 0; Step < 4; ++Step)
		{
			FHitResult BarrierHit;
			if (!World->LineTraceSingleByChannel(BarrierHit, Start, End, DetectionChannel, BaseParams) || !BarrierHit.bBlockingHit)
			{
				return false;
			}
			const UPrimitiveComponent* HitComp = BarrierHit.GetComponent();
			if (IsValid(HitComp) && HitComp->ComponentTags.Contains(NAME_BlocksThroughInteractionTag))
			{
				return true;
			}
			if (const AActor* HitActor = BarrierHit.GetActor())
			{
				BaseParams.AddIgnoredActor(HitActor);
			}
			else
			{
				return false;
			}
		}
		return false;
	}
}

bool FEI_InteractorDetectionPipeline::AreInteractableDataEqual(const FEI_InteractableData& A, const FEI_InteractableData& B)
{
	if (!A.DisplayText.EqualTo(B.DisplayText)) return false;
	if (!A.TooltipText.EqualTo(B.TooltipText)) return false;
	if (A.OverrideWidgetClass != B.OverrideWidgetClass) return false;
	if (A.InteractionKey != B.InteractionKey) return false;
	if (A.ReplicatedKeyFlags != B.ReplicatedKeyFlags) return false;
	if (A.InteractionType != B.InteractionType) return false;
	if (!FMath::IsNearlyEqual(A.InteractionDuration, B.InteractionDuration)) return false;
	if (!FMath::IsNearlyEqual(A.PressInteractionThreshold, B.PressInteractionThreshold)) return false;
	if (!FMath::IsNearlyEqual(A.DelayBetweenInteraction, B.DelayBetweenInteraction)) return false;
	if (!FMath::IsNearlyEqual(A.AligningPhaseDuration, B.AligningPhaseDuration)) return false;
	if (!FMath::IsNearlyEqual(A.StartingPhaseDuration, B.StartingPhaseDuration)) return false;
	if (!FMath::IsNearlyEqual(A.CompletionPhaseDuration, B.CompletionPhaseDuration)) return false;
	if (!FMath::IsNearlyEqual(A.AbortPhaseDuration, B.AbortPhaseDuration)) return false;
	if (A.InteractorMontage != B.InteractorMontage) return false;
	if (A.InteractableMontage != B.InteractableMontage) return false;
	if (A.bEnableAnimationScrubbing != B.bEnableAnimationScrubbing) return false;
	if (!FMath::IsNearlyEqual(A.ScrubStartTime, B.ScrubStartTime)) return false;
	if (!FMath::IsNearlyEqual(A.ScrubEndTime, B.ScrubEndTime)) return false;
	if (!FMath::IsNearlyEqual(A.DecayRate, B.DecayRate)) return false;
	if (!FMath::IsNearlyEqual(A.MashIncrement, B.MashIncrement)) return false;
	if (!FMath::IsNearlyEqual(A.MaxMashFrequency, B.MaxMashFrequency)) return false;
	if (!FMath::IsNearlyEqual(A.TimedWindowStart, B.TimedWindowStart)) return false;
	if (!FMath::IsNearlyEqual(A.TimedWindowEnd, B.TimedWindowEnd)) return false;
	if (!FMath::IsNearlyEqual(A.TimedSweetSpotStart, B.TimedSweetSpotStart)) return false;
	if (!FMath::IsNearlyEqual(A.TimedSweetSpotEnd, B.TimedSweetSpotEnd)) return false;
	if (A.RequiredInteractorTags != B.RequiredInteractorTags) return false;
	if (A.BlockedInteractorTags != B.BlockedInteractorTags) return false;
	if (A.InteractionOptions.Num() != B.InteractionOptions.Num()) return false;

	for (int32 Index = 0; Index < A.InteractionOptions.Num(); ++Index)
	{
		const FEI_InteractionOption& OptA = A.InteractionOptions[Index];
		const FEI_InteractionOption& OptB = B.InteractionOptions[Index];
		if (OptA.OptionTag != OptB.OptionTag) return false;
		if (!OptA.DisplayText.EqualTo(OptB.DisplayText)) return false;
		if (OptA.InteractionKey != OptB.InteractionKey) return false;
		if (OptA.InteractionType != OptB.InteractionType) return false;
		if (!FMath::IsNearlyEqual(OptA.InteractionDuration, OptB.InteractionDuration)) return false;
		if (!FMath::IsNearlyEqual(OptA.MashIncrement, OptB.MashIncrement)) return false;
	}
	return true;
}

void FEI_InteractorDetectionPipeline::ReclaimInactiveAutoBridges(UEI_InteractorComponent& Interactor, bool bForceReclaimAll)
{
	for (auto It = Interactor.ManagedAutoBridges.CreateIterator(); It; ++It)
	{
		UEI_InteractableComponent* Bridge = It.Value().Get();
		if (!IsValid(Bridge))
		{
			It.RemoveCurrent();
			continue;
		}

		const bool bStillTrackedByThis =
			!bForceReclaimAll &&
			(Interactor.HoveringInteractable == Bridge ||
			 Interactor.OverlappingInteractables.Contains(Bridge) ||
			 Interactor.ActiveHoldTarget.Get() == Bridge);
		if (bStillTrackedByThis) continue;

		if (Bridge->GetIsBeingHovered() || Bridge->GetIsBeingOverlapped() || Bridge->IsReserved()) continue;

		Bridge->DestroyComponent();
		It.RemoveCurrent();
	}
}

void FEI_InteractorDetectionPipeline::UpdateDetection(UEI_InteractorComponent& Interactor, float DeltaTime)
{
	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	if (!Config.bEnableInteractionDetection)
	{
		if (IsValid(Interactor.HoveringInteractable) || !Interactor.OverlappingInteractables.IsEmpty())
		{
			UEI_InteractableComponent* PreviousHovering = Interactor.HoveringInteractable;
			if (IsValid(PreviousHovering))
			{
				FEI_InteractorLocalRunner::ClearHoverTargetRuntime(Interactor, PreviousHovering, true);
				PreviousHovering->UpdateHover(false, &Interactor);
			}
			for (UEI_InteractableComponent* Temp : Interactor.OverlappingInteractables)
			{
				if (IsValid(Temp)) Temp->UpdateOverlap(false, &Interactor);
			}
			Interactor.HoveringInteractable = nullptr;
			Interactor.SelectedOptionIndex = 0;
			Interactor.OverlappingInteractables.Reset();
			Interactor.PendingOverlappingInteractables.Reset();
			Interactor.HandleInteractionPromptTargetChanged(PreviousHovering);
			Interactor.HandleHoveringInteractableChanged(PreviousHovering);
		}
		ReclaimInactiveAutoBridges(Interactor, true);
		return;
	}

	Interactor.TimeSinceLastUpdate += DeltaTime;
	const float EffectiveFrequency = Interactor.DetectionFrequency * FMath::Max(0.1f, Config.DetectionFrequencyScale);
	if (Interactor.TimeSinceLastUpdate < EffectiveFrequency) return;

	Interactor.TimeSinceLastUpdate = 0.f;

	UEI_InteractableComponent* NewHovering = SelectHoveringInteractable(Interactor);

	bool bHasNewOverlaps = false;
	// Phase 1: 新进入感知范围的目标触发 Overlap(true)
	for (UEI_InteractableComponent* Comp : Interactor.PendingOverlappingInteractables)
	{
		if (IsValid(Comp) && !Interactor.OverlappingInteractables.Contains(Comp))
		{
			Comp->UpdateOverlap(true, &Interactor);
			bHasNewOverlaps = true;
		}
	}

	const bool bHoverChanged = (NewHovering != Interactor.HoveringInteractable);

	// Phase 2: 焦点目标 (Hover) 切换与生命周期管理
	if (bHoverChanged)
	{
		UEI_InteractableComponent* PreviousHovering = Interactor.HoveringInteractable;

		UE_LOG(LogEI, Log, TEXT("Hover target changed: %s -> %s"),
			IsValid(PreviousHovering) ? *GetNameSafe(PreviousHovering->GetOwner()) : TEXT("<none>"),
			IsValid(NewHovering) ? *GetNameSafe(NewHovering->GetOwner()) : TEXT("<none>"));

		if (IsValid(PreviousHovering))
		{
			FEI_InteractorLocalRunner::ClearHoverTargetRuntime(Interactor, PreviousHovering, true);
			PreviousHovering->UpdateHover(false, &Interactor);
		}

		Interactor.HoveringInteractable = NewHovering;
		Interactor.SelectedOptionIndex = 0;
		if (IsValid(PreviousHovering)) PreviousHovering->SetActiveInteractionOptionTag(FGameplayTag());
		if (IsValid(Interactor.HoveringInteractable)) Interactor.HoveringInteractable->SetActiveInteractionOptionTag(FGameplayTag());

		if (IsValid(Interactor.HoveringInteractable))
		{
			Interactor.HoveringInteractable->UpdateHover(true, &Interactor);
			if (Interactor.HoveringInteractable->GetInteractionType() != EEI_InteractionType::EIT_HoldWithDecay &&
				!Interactor.HoveringInteractable->IsNotifyDrivenQTE() &&
				!Interactor.HoveringInteractable->IsOccupiedByOther(&Interactor))
			{
				Interactor.HoveringInteractable->SetCurrentInteractionTime(0.f, &Interactor);
			}
		}

		Interactor.HandleInteractionPromptTargetChanged(PreviousHovering);
		Interactor.HandleHoveringInteractableChanged(PreviousHovering);
	}

	if (Interactor.bAutoBindEnhancedInput)
	{
		const APawn* OwnerPawn = Cast<APawn>(Interactor.GetOwner());
		const UEnhancedInputComponent* CurrentInputComp = OwnerPawn ? Cast<UEnhancedInputComponent>(OwnerPawn->InputComponent) : nullptr;
		const bool bInputComponentNeedsBinding = !Interactor.bInteractionInputBound ||
			(CurrentInputComp && CurrentInputComp != Interactor.BoundInputComponent.Get());
		const bool bHasUnboundOptionKeys = FEI_InteractorInputRouter::HasUnboundOptionKeys(Interactor, Interactor.HoveringInteractable);

		if (bHasNewOverlaps || bHoverChanged || bInputComponentNeedsBinding || bHasUnboundOptionKeys)
		{
			FEI_InteractorInputRouter::TryBindInteractionInput(Interactor);
		}
	}

	// Phase 3: 离开感知范围的目标触发 Overlap(false)，严格保证先取消 Hover 后取消 Overlap
	for (UEI_InteractableComponent* Comp : Interactor.OverlappingInteractables)
	{
		if (IsValid(Comp) && !Interactor.PendingOverlappingInteractables.Contains(Comp))
		{
			Comp->UpdateOverlap(false, &Interactor);
		}
	}
	Interactor.OverlappingInteractables = Interactor.PendingOverlappingInteractables;

	// 回收已离开感知范围或开关关闭的瞬态 AutoBridge
	ReclaimInactiveAutoBridges(Interactor, !Config.bEnableAutoBridgeForPureInterfaceActors);
}

UEI_InteractableComponent* FEI_InteractorDetectionPipeline::SelectHoveringInteractable(UEI_InteractorComponent& Interactor)
{
	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	if (!Config.bEnableInteractionDetection)
	{
		Interactor.PendingOverlappingInteractables.Reset();
		return nullptr;
	}

	AActor* Owner = Interactor.GetOwner();
	UWorld* World = Interactor.GetWorld();
	if (!IsValid(Owner) || !IsValid(World)) return nullptr;

	const float RangeScale = FMath::Max(0.1f, Config.DetectionRangeScale);
	const float SlackScale = FMath::Max(0.f, Config.ServerValidationSlackScale);
	const float EffectiveForwardOffset = Interactor.DetectionBoxForwardOffset * RangeScale;
	const FVector EffectiveHalfExtent = Interactor.DetectionBoxHalfExtent * RangeScale;
	const float EffectiveSlack = Interactor.ServerValidationSlack * SlackScale;

	if (Interactor.ActiveHoldTarget.IsValid() && Interactor.ActiveHoldTarget->IsInteractionActive())
	{
		const bool bAllowedAutoBridge = Config.bEnableAutoBridgeForPureInterfaceActors || !Interactor.ActiveHoldTarget->IsAutoBridgeComponent();
		const EEI_InteractionPhase ActivePhase = Interactor.ActiveHoldTarget->GetCurrentPhase();
		const bool bShouldLockHover = bAllowedAutoBridge && (
			Interactor.ActiveHoldTarget->IsNotifyDrivenQTE() ||
			ActivePhase == EEI_InteractionPhase::Aligning ||
			ActivePhase == EEI_InteractionPhase::Starting);
		if (bShouldLockHover)
		{
			const float MaxReach = EffectiveForwardOffset + EffectiveHalfExtent.Size() + EffectiveSlack;
			if (FVector::DistSquared(Owner->GetActorLocation(), Interactor.ActiveHoldTarget->GetComponentLocation()) <= FMath::Square(MaxReach))
			{
				Interactor.PendingOverlappingInteractables.Reset();
				Interactor.PendingOverlappingInteractables.Add(Interactor.ActiveHoldTarget.Get());
				return Interactor.ActiveHoldTarget.Get();
			}
		}
	}

	FVector TraceStart;
	FVector TraceDir;
	FRotator TraceOrientation;

	if (Interactor.DetectionMode == EEI_DetectionMode::DM_CameraProximity)
	{
		FRotator ViewRotation;
		bool bGotCamera = false;
		if (const APawn* PawnOwner = Cast<APawn>(Owner))
		{
			if (const APlayerController* PC = Cast<APlayerController>(PawnOwner->GetController()))
			{
				if (PC->PlayerCameraManager)
				{
					TraceStart = PC->PlayerCameraManager->GetCameraLocation();
					ViewRotation = PC->PlayerCameraManager->GetCameraRotation();
					bGotCamera = true;
				}
			}
		}
		if (!bGotCamera) Owner->GetActorEyesViewPoint(TraceStart, ViewRotation);
		TraceDir = ViewRotation.Vector();
		TraceOrientation = ViewRotation;
	}
	else
	{
		TraceStart = Owner->GetActorLocation();

		if (const ACharacter* CharacterOwner = Cast<ACharacter>(Owner))
		{
			USkeletalMeshComponent* Mesh = CharacterOwner->GetMesh();
			if (Mesh && FMath::IsNearlyEqual(Mesh->GetRelativeRotation().Yaw, -Interactor.MeshForwardYawOffset, 5.0f))
			{
				const FRotator MeshRotation = Mesh->GetComponentRotation();
				TraceOrientation = FRotator(0.f, MeshRotation.Yaw + Interactor.MeshForwardYawOffset, 0.f);
				TraceDir = TraceOrientation.Vector();
			}
			else
			{
				TraceOrientation = FRotator(0.f, Owner->GetActorRotation().Yaw, 0.f);
				TraceDir = TraceOrientation.Vector();
			}
		}
		else
		{
			TraceOrientation = FRotator(0.f, Owner->GetActorRotation().Yaw, 0.f);
			TraceDir = TraceOrientation.Vector();
		}
	}

	FVector BoxCenter = TraceStart + (TraceDir * EffectiveForwardOffset);
	if (Interactor.DetectionMode == EEI_DetectionMode::DM_CameraProximity)
	{
		const float CamToPawnDist = FVector::DotProduct(Owner->GetActorLocation() - TraceStart, TraceDir);
		const float EffectiveCamForwardOffset = (CamToPawnDist > 0.f)
			? (CamToPawnDist + EffectiveForwardOffset)
			: EffectiveForwardOffset;
		BoxCenter = TraceStart + (TraceDir * EffectiveCamForwardOffset);
	}

	Interactor.CachedOverlapResults.Reset();
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(EI_DetectionOverlap), false, Owner);
	World->OverlapMultiByChannel(
		Interactor.CachedOverlapResults,
		BoxCenter,
		TraceOrientation.Quaternion(),
		Interactor.DetectionChannel,
		FCollisionShape::MakeBox(EffectiveHalfExtent),
		QueryParams);

#if ENABLE_DRAW_DEBUG
	if (!Interactor.IsInteractionPromptSuppressed() && (Interactor.bShowDebugTraces || Config.bForceShowDebugTraces))
	{
		const float DebugDuration = Interactor.DetectionFrequency * FMath::Max(0.1f, Config.DetectionFrequencyScale);
		DrawDebugBox(World, BoxCenter, EffectiveHalfExtent, TraceOrientation.Quaternion(), FColor::Red, false, DebugDuration, 0, 1.f);
	}
#endif

	UEI_InteractableComponent* BestInteractable = nullptr;
	int32 BestPriority = TNumericLimits<int32>::Lowest();
	float BestUtilityScore = -TNumericLimits<float>::Max();

	Interactor.CachedProcessedActors.Reset();
	Interactor.CachedProcessedActors.Reserve(Interactor.CachedOverlapResults.Num());
	Interactor.PendingOverlappingInteractables.Reset();

	for (const FOverlapResult& Overlap : Interactor.CachedOverlapResults)
	{
		AActor* HitActor = Overlap.GetActor();
		if (!IsValid(HitActor) || HitActor->GetWorld() != World) continue;
		if (Interactor.CachedProcessedActors.Contains(HitActor)) continue;
		Interactor.CachedProcessedActors.Add(HitActor);

		UE_LOG(LogEI, Verbose, TEXT("SelectHoveringInteractable HIT: %s"), *HitActor->GetName());

		TInlineComponentArray<UEI_InteractableComponent*> InteractableComponents(HitActor);
		if (Config.bEnableAutoBridgeForPureInterfaceActors &&
			HitActor->GetClass()->ImplementsInterface(UEI_InteractableInterface::StaticClass()))
		{
			UEI_InteractableComponent* AutoBridge = nullptr;
			bool bHasRealComponent = false;
			for (UEI_InteractableComponent* Comp : InteractableComponents)
			{
				if (!IsValid(Comp)) continue;
				if (Comp->IsAutoBridgeComponent())
				{
					AutoBridge = Comp;
				}
				else if (!Comp->HasAnyFlags(RF_Transient))
				{
					bHasRealComponent = true;
				}
			}

			if (!AutoBridge && !bHasRealComponent && InteractableComponents.IsEmpty())
			{
				AutoBridge = NewObject<UEI_InteractableComponent>(HitActor, NAME_None, RF_Transient);
				if (AutoBridge)
				{
					AutoBridge->SetIsAutoBridgeComponent(true);
					HitActor->AddInstanceComponent(AutoBridge);
					if (USceneComponent* Root = HitActor->GetRootComponent()) AutoBridge->SetupAttachment(Root);
					AutoBridge->RegisterComponent();
					AutoBridge->AttachToInteractionWidgetSocket();
					Interactor.ManagedAutoBridges.Add(HitActor, AutoBridge);
				}
			}

			if (AutoBridge && !bHasRealComponent)
			{
				FEI_InteractableData Data;
				bool bDataChanged = false;
				if (IEI_InteractableInterface::EI_TryGetInteractionData(HitActor, Data))
				{
					bDataChanged = !AreInteractableDataEqual(AutoBridge->GetInteractableData(), Data);
				}
				const int32 TargetPriority = IEI_InteractableInterface::EI_GetTargetPriority(HitActor);
				const bool bTargetActive = IEI_InteractableInterface::EI_IsTargetActive(HitActor);
				Interactor.ApplyAutoBridgeSnapshot(AutoBridge, Data, TargetPriority, bTargetActive, bDataChanged);
				InteractableComponents.AddUnique(AutoBridge);
			}
		}

		for (UEI_InteractableComponent* Candidate : InteractableComponents)
		{
			if (!IsValid(Candidate) || !Candidate->IsInteractionActive()) continue;
			if (!Config.bEnableAutoBridgeForPureInterfaceActors && Candidate->IsAutoBridgeComponent()) continue;

			if (Interactor.bCheckLineOfSight && Config.bEnableLineOfSightCheck &&
				!PerformLineOfSightTrace(Interactor, HitActor, Candidate))
			{
				continue;
			}

			const bool bInInteractCone = Candidate->IsLocationWithinInteractionCone(Owner->GetActorLocation());
			const bool bInPromptCone = Candidate->IsLocationWithinPromptCone(Owner->GetActorLocation());
			if (!bInInteractCone && !(Candidate->GetShowPromptWhenLocked() && bInPromptCone)) continue;

			if (Interactor.DetectionMode == EEI_DetectionMode::DM_CameraProximity)
			{
				const float DistFromOwner = FVector::Dist(Owner->GetActorLocation(), Candidate->GetComponentLocation());
				const float MaxReachableDistance = EffectiveForwardOffset + EffectiveHalfExtent.Size();
				if (DistFromOwner > MaxReachableDistance) continue;
			}

			Interactor.PendingOverlappingInteractables.Add(Candidate);

			const int32 Priority = Candidate->GetInteractionPriority();
			const FVector ToTarget = Candidate->GetComponentLocation() - TraceStart;
			const float DistSq = ToTarget.SizeSquared();
			const float Dist = FMath::Sqrt(DistSq);

			float Dot = 1.f;
			if (Interactor.DetectionMode == EEI_DetectionMode::DM_CharacterProximity)
			{
				const FVector TargetDir2D = FVector(ToTarget.X, ToTarget.Y, 0.f).GetSafeNormal();
				const FVector TraceDir2D = FVector(TraceDir.X, TraceDir.Y, 0.f).GetSafeNormal();
				Dot = FVector::DotProduct(TraceDir2D, TargetDir2D);
			}
			else
			{
				const FVector TargetDir = (Dist > KINDA_SMALL_NUMBER) ? (ToTarget / Dist) : TraceDir;
				Dot = FVector::DotProduct(TraceDir, TargetDir);
			}

			if (Dot < 0.f && Dist > 30.f) continue;

			const float DistFromPawn = FVector::Dist(Owner->GetActorLocation(), Candidate->GetComponentLocation());
			const float MaxDetectionDist = FMath::Max(100.f, EffectiveForwardOffset + EffectiveHalfExtent.Size());
			const float NormalizedDist = FMath::Clamp(1.f - (DistFromPawn / MaxDetectionDist), 0.f, 1.f);
			const float NormalizedDot = FMath::Clamp(Dot, 0.f, 1.f);

			const float SharpenedDot = (Interactor.DetectionMode == EEI_DetectionMode::DM_CameraProximity)
				? FMath::Pow(NormalizedDot, 6.f)
				: NormalizedDot;

			float UtilityScore = (0.7f * SharpenedDot) + (0.3f * NormalizedDist);

			if (Candidate == Interactor.HoveringInteractable)
			{
				UtilityScore += (Interactor.DetectionMode == EEI_DetectionMode::DM_CameraProximity) ? 0.02f : 0.05f;
			}

			const bool bWins =
				Priority > BestPriority ||
				(Priority == BestPriority && UtilityScore > BestUtilityScore);

			if (bWins)
			{
				BestInteractable = Candidate;
				BestPriority = Priority;
				BestUtilityScore = UtilityScore;
			}
		}
	}

	if (BestInteractable)
	{
		UE_LOG(LogEI, Verbose, TEXT("SelectHoveringInteractable SELECTED: %s on %s (Priority=%d)"),
			*BestInteractable->GetName(),
			*GetNameSafe(BestInteractable->GetOwner()),
			BestPriority);
	}

	return BestInteractable;
}

bool FEI_InteractorDetectionPipeline::PerformLineOfSightTrace(
	const UEI_InteractorComponent& Interactor,
	const AActor* TargetActor,
	const UEI_InteractableComponent* Interactable)
{
	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	if (!Config.bEnableLineOfSightCheck) return true;

	const AActor* OwnerActor = Interactor.GetOwner();
	const UWorld* World = Interactor.GetWorld();
	if (!IsValid(OwnerActor) || !IsValid(World)) return false;

	const AActor* EffectiveActor = TargetActor ? TargetActor : (Interactable ? Interactable->GetOwner() : nullptr);
	if (!IsValid(EffectiveActor) || EffectiveActor->GetWorld() != World) return false;
	if (IsValid(Interactable) && Interactable->GetWorld() != World) return false;

	FVector EyeLocation = OwnerActor->GetActorLocation();
	if (const APawn* OwnerPawn = Cast<APawn>(OwnerActor))
	{
		EyeLocation = OwnerPawn->GetPawnViewLocation();
	}

	FCollisionQueryParams OcclusionParams(SCENE_QUERY_STAT(EI_LineOfSightTrace), false, OwnerActor);
	OcclusionParams.AddIgnoredActor(EffectiveActor);

	Interactor.CachedLoSIgnoredActors.Reset();
	OwnerActor->GetAttachedActors(Interactor.CachedLoSIgnoredActors, false, true);
	EffectiveActor->GetAttachedActors(Interactor.CachedLoSIgnoredActors, false, true);
	OcclusionParams.AddIgnoredActors(Interactor.CachedLoSIgnoredActors);

	const FVector TargetLocation = IsValid(Interactable) ? Interactable->GetComponentLocation() : EffectiveActor->GetActorLocation();

	FHitResult HitResult;
	const bool bBlocked = World->LineTraceSingleByChannel(
		HitResult,
		EyeLocation,
		TargetLocation,
		Interactor.LineOfSightChannel,
		OcclusionParams);

	if (!bBlocked || !HitResult.bBlockingHit)
	{
		return !IsBlockedByThroughInteractionBarrier(World, EyeLocation, TargetLocation, Interactor.DetectionChannel, OcclusionParams);
	}

	// 受限微偏回退 (<= 40cm)：兼容矮墙/底座基准点被轻度遮挡的场景，严禁无约束跳往大型网格中心穿墙交互
	FVector FallbackOffset = FVector::ZeroVector;
	const FBox CollidingBox = EffectiveActor->GetComponentsBoundingBox(false, false);
	if (CollidingBox.IsValid && CollidingBox.GetExtent().SizeSquared() > 10.f)
	{
		const FVector ToCenter = CollidingBox.GetCenter() - TargetLocation;
		if (ToCenter.SizeSquared() >= FMath::Square(5.f))
		{
			FallbackOffset = ToCenter.GetClampedToMaxSize(MaxLoSFallbackOffsetCm);
		}
	}
	if (FallbackOffset.IsNearlyZero())
	{
		FallbackOffset = FVector(0.f, 0.f, DefaultLoSUpwardFallbackCm);
	}

	const FVector FallbackPoint = TargetLocation + FallbackOffset;
	const float RangeScale = FMath::Max(0.1f, Config.DetectionRangeScale);
	const float SlackScale = FMath::Max(0.f, Config.ServerValidationSlackScale);
	const float MaxReachableDistance =
		(Interactor.DetectionBoxForwardOffset * RangeScale) +
		(Interactor.DetectionBoxHalfExtent * RangeScale).Size() +
		(Interactor.ServerValidationSlack * SlackScale);

	if (FVector::DistSquared(OwnerActor->GetActorLocation(), FallbackPoint) <= FMath::Square(MaxReachableDistance))
	{
		FHitResult FallbackHit;
		const bool bFallbackBlocked = World->LineTraceSingleByChannel(
			FallbackHit,
			EyeLocation,
			FallbackPoint,
			Interactor.LineOfSightChannel,
			OcclusionParams);
		if (!bFallbackBlocked || !FallbackHit.bBlockingHit)
		{
			return !IsBlockedByThroughInteractionBarrier(World, EyeLocation, FallbackPoint, Interactor.DetectionChannel, OcclusionParams);
		}
	}

	return false;
}

bool FEI_InteractorDetectionPipeline::IsTargetWithinServerReach(
	const UEI_InteractorComponent& Interactor,
	const AActor* OwnerActor,
	const AActor* EffectiveActor,
	const UEI_InteractableComponent* Interactable,
	float MaxReachableDistance)
{
	if (!IsValid(OwnerActor) || !IsValid(EffectiveActor)) return false;

	const UWorld* World = Interactor.GetWorld();
	if (!IsValid(World) || OwnerActor->GetWorld() != World || EffectiveActor->GetWorld() != World) return false;
	if (IsValid(Interactable) && Interactable->GetWorld() != World) return false;

	const FVector OwnerLocation = OwnerActor->GetActorLocation();
	const FVector TargetLocation = IsValid(Interactable) ? Interactable->GetComponentLocation() : EffectiveActor->GetActorLocation();
	const float MaxDistSq = FMath::Square(MaxReachableDistance);

	if (FVector::DistSquared(OwnerLocation, TargetLocation) <= MaxDistSq) return true;

	// DM_CharacterProximity 下客户端按物理盒 Overlap 判定，服务端补充最近碰撞表面距离对齐（严守上限与碰撞包围盒兜底防非凸误放行）
	if (Interactor.DetectionMode == EEI_DetectionMode::DM_CharacterProximity)
	{
		FVector ClosestPoint = TargetLocation;
		const float CollisionDist = EffectiveActor->ActorGetDistanceToCollision(OwnerLocation, Interactor.DetectionChannel, ClosestPoint);
		if (CollisionDist > 0.f && CollisionDist <= MaxReachableDistance) return true;
		if (CollisionDist == 0.f)
		{
			const FBox CollidingBox = EffectiveActor->GetComponentsBoundingBox(false, false);
			if (CollidingBox.IsValid && FVector::DistSquared(OwnerLocation, CollidingBox.GetClosestPointTo(OwnerLocation)) <= MaxDistSq)
			{
				return true;
			}
		}
	}

	return false;
}

bool FEI_InteractorDetectionPipeline::IsInteractableReachableByServer(
	const UEI_InteractorComponent& Interactor,
	const UEI_InteractableComponent* Interactable)
{
	if (!IsValid(Interactable)) return false;

	const AActor* OwnerActor = Interactor.GetOwner();
	if (!IsValid(OwnerActor)) return false;

	const AActor* InteractableActor = Interactable->GetOwner();
	if (!IsValid(InteractableActor)) return false;

	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	const float RangeScale = FMath::Max(0.1f, Config.DetectionRangeScale);
	const float SlackScale = FMath::Max(0.f, Config.ServerValidationSlackScale);
	const float MaxReachableDistance =
		(Interactor.DetectionBoxForwardOffset * RangeScale) +
		(Interactor.DetectionBoxHalfExtent * RangeScale).Size() +
		(Interactor.ServerValidationSlack * SlackScale);

	if (!IsTargetWithinServerReach(Interactor, OwnerActor, InteractableActor, Interactable, MaxReachableDistance)) return false;

	if (Interactor.bCheckLineOfSight && Config.bEnableLineOfSightCheck)
	{
		if (!PerformLineOfSightTrace(Interactor, InteractableActor, Interactable)) return false;
	}

	return true;
}
