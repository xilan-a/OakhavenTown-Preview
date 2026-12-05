// Copyright @Xilan

#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_InventoryBaseComponentInternal.h"
#include "Actors/NI_PortableContainerActor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Solvers/NI_InventoryStatics.h"

using namespace NI_InventoryInternal;

double UNI_InventoryBaseComponent::GetAuthoritativeServerWorldTimeSeconds() const
{
	const UWorld* World = GetWorld();
	if (!IsValid(World)) return 0.0;

	// P2-01: 双端统一使用 AGameStateBase::GetServerWorldTimeSeconds() 消除本地时钟漂移
	if (const AGameStateBase* GameState = World->GetGameState()) return GameState->GetServerWorldTimeSeconds();
	return World->GetTimeSeconds();
}

float UNI_InventoryBaseComponent::GetInteractionLockRemainingTime() const
{
	if (!IsValid(ActiveInteractorActor) || InteractionLockExpiresAtServerTime <= 0.0) return 0.0f;

	const double Remaining = InteractionLockExpiresAtServerTime - GetAuthoritativeServerWorldTimeSeconds();
	return static_cast<float>(FMath::Max(0.0, Remaining));
}

AActor* UNI_InventoryBaseComponent::GetActiveInteractionTargetActor() const
{
	// P1-03: 非权威端优先读取独立本地会话覆写状态，不篡改 ReplicatedUsing 属性
	if (!HasInventoryAuthority() && bHasLocalClientInteractionOverride) return LocalClientInteractionTargetActor.Get();
	return ActiveInteractionTargetActor.Get();
}

bool UNI_InventoryBaseComponent::HasActiveInventoryInteraction() const
{
	return IsValid(GetActiveInteractionTargetInventory());
}

UNI_InventoryBaseComponent* UNI_InventoryBaseComponent::GetActiveInteractionTargetInventory() const
{
	AActor* TargetActor = GetActiveInteractionTargetActor();
	if (!IsValid(TargetActor)) return nullptr;

	if (CachedInteractionTargetInventory.IsValid() && CachedInteractionTargetInventory->GetOwner() == TargetActor) return CachedInteractionTargetInventory.Get();
	return ResolveInventoryComponentFromActor(TargetActor);
}

AActor* UNI_InventoryBaseComponent::ResolveInteractionActor() const
{
	AActor* OwnerActor = GetOwner();
	if (APlayerController* OwnerPC = Cast<APlayerController>(OwnerActor))
	{
		if (APawn* Pawn = OwnerPC->GetPawn()) return Pawn;
		return OwnerPC;
	}
	return OwnerActor;
}

UNI_InventoryBaseComponent* UNI_InventoryBaseComponent::ResolveInventoryComponentFromActor(
	const AActor* Actor) const
{
	if (!IsValid(Actor)) return nullptr;
	return UNI_InventoryStatics::ResolveAutoResolveTargetFor(const_cast<AActor*>(Actor));
}

ENI_InventoryInteractionSide UNI_InventoryBaseComponent::ResolveInteractionSide(
	const UNI_InventoryBaseComponent* Inventory) const
{
	if (!IsValid(Inventory) || Inventory == this) return ENI_InventoryInteractionSide::Player;
	if (Inventory == GetActiveInteractionTargetInventory()) return ENI_InventoryInteractionSide::Target;
	return ENI_InventoryInteractionSide::Player;
}

UNI_InventoryBaseComponent* UNI_InventoryBaseComponent::ResolveInteractionSideInventory(
	ENI_InventoryInteractionSide Side) const
{
	if (Side == ENI_InventoryInteractionSide::Target) return GetActiveInteractionTargetInventory();
	return const_cast<UNI_InventoryBaseComponent*>(this);
}

bool UNI_InventoryBaseComponent::IsInteractionLockedByAnother(const AActor* Interactor) const
{
	if (!IsValid(ActiveInteractorActor)) return false;
	if (!IsValid(Interactor)) return true;
	if (ActiveInteractorActor == Interactor) return false;

	auto ResolveInteractorPC = [](const AActor* Actor) -> const APlayerController*
	{
		if (const APlayerController* PC = Cast<APlayerController>(Actor)) return PC;
		if (const APawn* Pawn = Cast<APawn>(Actor)) return Cast<APlayerController>(Pawn->GetController());
		return nullptr;
	};

	const APlayerController* CandidatePC = ResolveInteractorPC(Interactor);
	if (IsValid(CandidatePC))
	{
		if (ActiveInteractorPC.IsValid() && ActiveInteractorPC.Get() == CandidatePC) return false;
		if (ResolveInteractorPC(ActiveInteractorActor) == CandidatePC) return false;
	}
	return true;
}

bool UNI_InventoryBaseComponent::IsPlayerInteractor(const AActor* Interactor) const
{
	if (!IsValid(Interactor)) return false;
	if (Interactor->IsA<APlayerController>()) return true;
	if (const APawn* Pawn = Cast<APawn>(Interactor)) return IsValid(Cast<APlayerController>(Pawn->GetController())) || Pawn->IsPlayerControlled();
	return false;
}

bool UNI_InventoryBaseComponent::IsNpcInteractor(const AActor* Interactor) const
{
	if (!IsValid(Interactor)) return false;
	if (const APawn* Pawn = Cast<APawn>(Interactor)) return !IsPlayerInteractor(Pawn);
	return false;
}

bool UNI_InventoryBaseComponent::IsInteractorClassAllowed(const AActor* Interactor) const
{
	if (!IsValid(Interactor)) return false;

	for (const TSubclassOf<AActor>& BlockedClass : BlockedInteractorClasses)
	{
		if (BlockedClass && Interactor->IsA(BlockedClass)) return false;
	}

	if (!AllowedInteractorClasses.IsEmpty())
	{
		for (const TSubclassOf<AActor>& AllowedClass : AllowedInteractorClasses)
		{
			if (AllowedClass && Interactor->IsA(AllowedClass)) return true;
		}
		return false;
	}

	return true;
}

bool UNI_InventoryBaseComponent::IsInteractionSpatiallyValid(AActor* Interactor) const
{
	if (!IsValid(Interactor) || !IsValid(GetOwner())) return false;

	const FNI_InteractionAndContainerFeatureConfig& InteractionConfig =
		UNI_DeveloperSettings::GetActiveConfig().InteractionAndContainer;

	const float ScaledMaxDistance = MaxInteractionDistance * FMath::Max(0.1f, InteractionConfig.GlobalInteractionDistanceScale);
	if (ScaledMaxDistance > 0.0f)
	{
		const AActor* ReferenceActor = Interactor;
		if (const APlayerController* PC = Cast<APlayerController>(Interactor))
		{
			if (APawn* Pawn = PC->GetPawn()) ReferenceActor = Pawn;
		}
		const double DistSq = FVector::DistSquared(ReferenceActor->GetActorLocation(), GetOwner()->GetActorLocation());
		if (DistSq > FMath::Square(static_cast<double>(ScaledMaxDistance))) return false;
	}

	if (bRequireInteractionLineOfSight && InteractionConfig.bEnableInteractionLineOfSightCheck && !HasInteractionLineOfSight(Interactor)) return false;

	return true;
}

bool UNI_InventoryBaseComponent::HasInteractionLineOfSight(AActor* Interactor) const
{
	if (!IsValid(Interactor) || !IsValid(GetOwner())) return false;

	UWorld* World = GetWorld();
	if (!IsValid(World)) return true;

	const AActor* SourceActor = Interactor;
	if (const APlayerController* PC = Cast<APlayerController>(Interactor))
	{
		if (APawn* Pawn = PC->GetPawn()) SourceActor = Pawn;
	}

	FVector StartLoc = SourceActor->GetActorLocation();
	FRotator IgnoredRot;
	SourceActor->GetActorEyesViewPoint(StartLoc, IgnoredRot);

	FVector TargetOrigin = GetOwner()->GetActorLocation();
	FVector TargetExtent = FVector::ZeroVector;
	GetOwner()->GetActorBounds(true, TargetOrigin, TargetExtent);
	const FVector EndLoc = TargetExtent.IsNearlyZero() ? GetOwner()->GetActorLocation() : TargetOrigin;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(NI_InteractionLOS), false, SourceActor);
	Params.AddIgnoredActor(Interactor);
	Params.AddIgnoredActor(GetOwner());

	TArray<AActor*> SourceAttached;
	SourceActor->GetAttachedActors(SourceAttached, true, true);
	Params.AddIgnoredActors(SourceAttached);

	FHitResult Hit;
	return !World->LineTraceSingleByChannel(Hit, StartLoc, EndLoc, InteractionLineOfSightTraceChannel, Params);
}

bool UNI_InventoryBaseComponent::CanActorInteract(AActor* Interactor) const
{
	if (!bAllowExternalInteraction) return false;
	if (!UNI_DeveloperSettings::GetActiveConfig().InteractionAndContainer.bEnableExternalContainerInteraction) return false;
	if (!IsValid(Interactor)) return false;
	if (!IsInteractorClassAllowed(Interactor)) return false;

	const bool bIsPlayer = IsPlayerInteractor(Interactor);
	const bool bIsNpc = !bIsPlayer && IsNpcInteractor(Interactor);
	if (bIsPlayer && !bAllowPlayerInteraction) return false;
	if (bIsNpc && !bAllowNpcInteraction) return false;
	if (!bIsPlayer && !bIsNpc && !bAllowActorInteraction)
	{
		const bool bMockPlayerActorInTest =
			GIsAutomationTesting && bAllowPlayerInteraction && IsValid(ResolveInventoryComponentFromActor(Interactor));
		if (!bMockPlayerActorInTest) return false;
	}

	if (!IsInteractionSpatiallyValid(Interactor)) return false;
	return true;
}

bool UNI_InventoryBaseComponent::CanAccessInventoryForInteraction(
	const UNI_InventoryBaseComponent* Inventory) const
{
	if (!IsValid(Inventory)) return false;
	if (Inventory == this) return true;

	// 同拥有者（同 Actor 或同 PlayerController 下的多库存，如主包与建造包）无需外部交互锁
	if (IsValid(GetOwner()) && GetOwner() == Inventory->GetOwner()) return true;
	if (APlayerController* MyPC = ResolvePlayerControllerOwner(); IsValid(MyPC) && MyPC == Inventory->ResolvePlayerControllerOwner()) return true;

	if (!Inventory->SupportsExternalInteraction()) return false;
	if (!UNI_DeveloperSettings::GetActiveConfig().InteractionAndContainer.bEnableExternalContainerInteraction) return false;

	const UNI_InventoryBaseComponent* ActiveTarget = GetActiveInteractionTargetInventory();
	if (ActiveTarget != Inventory) return false;

	AActor* Interactor = ResolveInteractionActor();
	if (!IsValid(Interactor)) return false;

	// 无限库存商店允许多人并发打开交互，但仍受基础权限与空间校验约束
	if (Inventory->IsShopInventory() && Inventory->DoesShopHaveInfiniteStock()) return Inventory->CanActorInteract(Interactor);

	if (Inventory->IsInteractionLockedByAnother(Interactor)) return false;
	return Inventory->CanActorInteract(Interactor);
}

bool UNI_InventoryBaseComponent::ValidateInventoryAccessOrEndInteraction(
	const UNI_InventoryBaseComponent* Inventory)
{
	if (CanAccessInventoryForInteraction(Inventory)) return true;

	if (HasInventoryAuthority() && IsValid(Inventory) && Inventory == GetActiveInteractionTargetInventory())
	{
		EndInventoryInteraction();
	}
	return false;
}

void UNI_InventoryBaseComponent::RefreshInteractionLocksForTransaction(
	const FNI_InventoryTransactionRequest& Request)
{
	if (!HasInventoryAuthority()) return;

	AActor* Interactor = ResolveInteractionActor();
	if (!IsValid(Interactor)) return;

	if (IsValid(Request.SourceInventory) && Request.SourceInventory != this)
	{
		Request.SourceInventory->RefreshInteractionLockTimeout(Interactor);
	}
	if (IsValid(Request.TargetInventory) && Request.TargetInventory != this && Request.TargetInventory != Request.SourceInventory)
	{
		Request.TargetInventory->RefreshInteractionLockTimeout(Interactor);
	}
}

void UNI_InventoryBaseComponent::RefreshInteractionSideViews(
	ENI_InventoryInteractionSide SourceSide, ENI_InventoryInteractionSide TargetSide)
{
	if (UNI_InventoryBaseComponent* SourceInv = ResolveInteractionSideInventory(SourceSide))
	{
		SourceInv->BroadcastInventoryViewChanged();
	}
	if (TargetSide != SourceSide)
	{
		if (UNI_InventoryBaseComponent* TargetInv = ResolveInteractionSideInventory(TargetSide))
		{
			TargetInv->BroadcastInventoryViewChanged();
		}
	}
}

void UNI_InventoryBaseComponent::RefreshInteractionLockTimeout(AActor* Interactor)
{
	if (!HasInventoryAuthority()) return;
	if (!IsValid(ActiveInteractorActor) || IsInteractionLockedByAnother(Interactor)) return;

	StartInteractionLockTimer();
}

void UNI_InventoryBaseComponent::StartInteractionLockTimer()
{
	if (!HasInventoryAuthority()) return;

	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	const FNI_InteractionAndContainerFeatureConfig& InteractionConfig =
		UNI_DeveloperSettings::GetActiveConfig().InteractionAndContainer;

	if (bEnableInteractionLockTimeout && InteractionConfig.bEnableInteractionLockTimeout &&
		InteractionLockTimeoutSeconds > 0.0f)
	{
		const float EffectiveTimeout = FMath::Max(
			1.0f,
			InteractionLockTimeoutSeconds * FMath::Max(0.1f, InteractionConfig.GlobalInteractionLockTimeoutScale));
		InteractionLockExpiresAtServerTime = GetAuthoritativeServerWorldTimeSeconds() + static_cast<double>(EffectiveTimeout);
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, InteractionLockExpiresAtServerTime, this);

		World->GetTimerManager().SetTimer(
			InteractionLockTimerHandle,
			this,
			&UNI_InventoryBaseComponent::HandleInteractionLockTimeout,
			EffectiveTimeout,
			false);
	}
	else
	{
		InteractionLockExpiresAtServerTime = 0.0;
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, InteractionLockExpiresAtServerTime, this);
		World->GetTimerManager().ClearTimer(InteractionLockTimerHandle);
	}

	const float ValidationInterval = FMath::Max(0.1f, InteractionSpatialValidationIntervalSeconds);
	if (!World->GetTimerManager().IsTimerActive(InteractionSpatialValidationTimerHandle))
	{
		World->GetTimerManager().SetTimer(
			InteractionSpatialValidationTimerHandle,
			this,
			&UNI_InventoryBaseComponent::HandleInteractionSpatialValidation,
			ValidationInterval,
			true);
	}
}

void UNI_InventoryBaseComponent::ClearInteractionLockTimer()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(InteractionLockTimerHandle);
		World->GetTimerManager().ClearTimer(InteractionSpatialValidationTimerHandle);
	}
	if (HasInventoryAuthority() && InteractionLockExpiresAtServerTime != 0.0)
	{
		InteractionLockExpiresAtServerTime = 0.0;
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, InteractionLockExpiresAtServerTime, this);
	}
}

void UNI_InventoryBaseComponent::EndInteractionSessionForInteractor(AActor* Interactor)
{
	if (!HasInventoryAuthority() || !IsValid(Interactor)) return;

	if (UNI_InventoryBaseComponent* InteractorInv = ActiveInteractorInventory.Get(); IsValid(InteractorInv))
	{
		if (InteractorInv->GetActiveInteractionTargetActor() == GetOwner())
		{
			InteractorInv->EndInventoryInteraction();
			return;
		}
	}

	if (UNI_InventoryBaseComponent* ResolvedInv = ResolveInventoryComponentFromActor(Interactor);
		IsValid(ResolvedInv) && ResolvedInv->GetActiveInteractionTargetActor() == GetOwner())
	{
		ResolvedInv->EndInventoryInteraction();
	}
}

void UNI_InventoryBaseComponent::HandleInteractionSpatialValidation()
{
	if (!HasInventoryAuthority()) return;

	// 玩家侧对外交互巡检（支持无限库存商店等不占用目标独占锁的场景）
	if (IsValid(ActiveInteractionTargetActor) || CachedInteractionTargetInventory.IsValid())
	{
		UNI_InventoryBaseComponent* TargetInv = GetActiveInteractionTargetInventory();
		AActor* Interactor = ResolveInteractionActor();
		if (!IsValid(TargetInv) || !IsValid(Interactor) || !TargetInv->IsInteractionSpatiallyValid(Interactor))
		{
			EndInventoryInteraction();
			if (!IsValid(ActiveInteractorActor)) return;
		}
		else if (!IsValid(ActiveInteractorActor)) return;
	}

	if (!IsValid(ActiveInteractorActor))
	{
		ReleaseExclusiveInteractionLockInternal(false);
		return;
	}

	// P1-06: 锁获取时若为玩家，一旦玩家 Unpossess / 切换 Pawn / 掉线则立即自动释放独占锁，杜绝死锁
	if (bLockedByPlayer)
	{
		const APlayerController* CurrentPC = Cast<APlayerController>(ActiveInteractorActor);
		if (!IsValid(CurrentPC))
		{
			if (const APawn* LockedPawn = Cast<APawn>(ActiveInteractorActor))
			{
				CurrentPC = Cast<APlayerController>(LockedPawn->GetController());
			}
		}

		if (!IsValid(CurrentPC) || (ActiveInteractorPC.IsValid() && CurrentPC != ActiveInteractorPC.Get()))
		{
			ReleaseExclusiveInteractionLockInternal(true);
			return;
		}
	}

	if (bHadPairedInteractionTarget)
	{
		UNI_InventoryBaseComponent* PairedInv = ActiveInteractorInventory.Get();
		if (!IsValid(PairedInv) || PairedInv->GetActiveInteractionTargetActor() != GetOwner())
		{
			ReleaseExclusiveInteractionLockInternal(false);
			return;
		}
	}

	if (!IsInteractionSpatiallyValid(ActiveInteractorActor))
	{
		ReleaseExclusiveInteractionLockInternal(true);
	}
}

void UNI_InventoryBaseComponent::HandleInteractionLockTimeout()
{
	if (!HasInventoryAuthority()) return;

	AActor* TimedOutInteractor = ActiveInteractorActor;
	ReleaseExclusiveInteractionLockInternal(true);
	if (IsValid(TimedOutInteractor))
	{
		OnInteractionLockTimedOut.Broadcast(TimedOutInteractor);
	}
}

bool UNI_InventoryBaseComponent::TryBeginExclusiveInteraction(AActor* Interactor)
{
	if (!HasInventoryAuthority()) return false;
	if (!CanActorInteract(Interactor))
	{
		OnInteractionPermissionDenied.Broadcast(Interactor);
		return false;
	}

	// 无限库存商店允许多人并发打开，不占用独占锁与 Owner 借用
	if (bIsShopInventory && bShopHasInfiniteStock) return true;

	if (IsInteractionLockedByAnother(Interactor))
	{
		OnInteractionPermissionDenied.Broadcast(Interactor);
		return false;
	}

	// P1-06: 记录加锁瞬间是否为玩家以及对应的 PlayerController
	APlayerController* InteractorPC = Cast<APlayerController>(Interactor);
	if (!IsValid(InteractorPC))
	{
		if (const APawn* InteractorPawn = Cast<APawn>(Interactor))
		{
			InteractorPC = Cast<APlayerController>(InteractorPawn->GetController());
		}
	}

	ActiveInteractorActor = Interactor;
	ActiveInteractorPC = InteractorPC;
	bLockedByPlayer = IsValid(InteractorPC);
	ActiveInteractorInventory = ResolveInventoryComponentFromActor(Interactor);
	bHadPairedInteractionTarget = false;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ActiveInteractorActor, this);

	// 仅对非 Pawn / 非 Controller 的静态世界容器临时借用 Actor::Owner 以支持 COND_OwnerOnly 复制
	if (AActor* OwnerActor = GetOwner();
		IsValid(OwnerActor) && !OwnerActor->IsA<APawn>() && !OwnerActor->IsA<AController>() && IsValid(InteractorPC))
	{
		if (!bDidOverrideActorOwnerForInteraction)
		{
			CapturedOriginalActorOwner = OwnerActor->GetOwner();
			bDidOverrideActorOwnerForInteraction = true;
		}
		OwnerActor->SetOwner(InteractorPC);
	}

	UpdateReplicatedSubObjectsCondition();
	StartInteractionLockTimer();
	ForceInventoryReplicationUpdate(this);
	OnInteractionLockChanged.Broadcast(ActiveInteractorActor, true);
	return true;
}

void UNI_InventoryBaseComponent::ReleaseExclusiveInteractionLockInternal(bool bNotifyPairedInteractor)
{
	if (!HasInventoryAuthority()) return;

	AActor* PreviousInteractor = ActiveInteractorActor;
	UNI_InventoryBaseComponent* PreviousInteractorInv = ActiveInteractorInventory.Get();
	const bool bWasLocked = IsValid(PreviousInteractor) || bDidOverrideActorOwnerForInteraction;

	ClearInteractionLockTimer();
	ActiveInteractorActor = nullptr;
	ActiveInteractorInventory.Reset();
	ActiveInteractorPC.Reset();
	bLockedByPlayer = false;
	bHadPairedInteractionTarget = false;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ActiveInteractorActor, this);

	if (bDidOverrideActorOwnerForInteraction)
	{
		if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor))
		{
			OwnerActor->SetOwner(CapturedOriginalActorOwner.Get());
		}
		CapturedOriginalActorOwner.Reset();
		bDidOverrideActorOwnerForInteraction = false;
	}

	if (bWasLocked)
	{
		UpdateReplicatedSubObjectsCondition();
		ForceInventoryReplicationUpdate(this);
		OnInteractionLockChanged.Broadcast(PreviousInteractor, false);
	}

	if (bNotifyPairedInteractor)
	{
		if (IsValid(PreviousInteractorInv) && PreviousInteractorInv->GetActiveInteractionTargetActor() == GetOwner())
		{
			PreviousInteractorInv->EndInventoryInteraction();
		}
		else if (IsValid(PreviousInteractor))
		{
			EndInteractionSessionForInteractor(PreviousInteractor);
		}
	}
}

void UNI_InventoryBaseComponent::EndExclusiveInteraction(AActor* Interactor)
{
	if (!HasInventoryAuthority()) return;
	if (!IsValid(ActiveInteractorActor) && !bDidOverrideActorOwnerForInteraction) return;

	// P1-06: 支持通过 Actor、ActiveInteractorInventory 或 ActiveInteractorPC 三种路径解锁
	if (IsValid(Interactor) && IsValid(ActiveInteractorActor))
	{
		bool bMatchesHolder = (ActiveInteractorActor == Interactor);
		if (!bMatchesHolder && ActiveInteractorInventory.IsValid())
		{
			bMatchesHolder = (ResolveInventoryComponentFromActor(Interactor) == ActiveInteractorInventory.Get());
		}
		if (!bMatchesHolder && ActiveInteractorPC.IsValid())
		{
			const APlayerController* CandidatePC = Cast<APlayerController>(Interactor);
			if (!IsValid(CandidatePC))
			{
				if (const APawn* CandidatePawn = Cast<APawn>(Interactor))
				{
					CandidatePC = Cast<APlayerController>(CandidatePawn->GetController());
				}
			}
			bMatchesHolder = (CandidatePC == ActiveInteractorPC.Get());
		}
		if (!bMatchesHolder) return;
	}

	ReleaseExclusiveInteractionLockInternal(true);
}

void UNI_InventoryBaseComponent::HandleInteractionTargetChanged(
	UNI_InventoryBaseComponent* OldTarget, UNI_InventoryBaseComponent* NewTarget)
{
	if (bIsHandlingInteractionTargetChange) return;
	TGuardValue<bool> ReentrancyGuard(bIsHandlingInteractionTargetChange, true);

	if (IsValid(OldTarget) && OldTarget != NewTarget)
	{
		// P1-05: 切换或结束交互目标时清理所有指向旧目标的跨容器未决预测
		for (int32 i = PendingPredictions.Num() - 1; i >= 0; --i)
		{
			if (PendingPredictions[i].ExternalTargetInventory.Get() == OldTarget)
			{
				OldTarget->RemoveIncomingExternalPrediction(PendingPredictions[i].CommandId);
				PendingPredictions.RemoveAt(i);
			}
		}
		OldTarget->ClearIncomingExternalPredictions();
		OldTarget->BroadcastInventoryViewChanged();

		if (PendingPredictions.IsEmpty())
		{
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().ClearTimer(PredictionTimeoutTimerHandle);
			}
		}

		if (OldTarget->IsMenuOpen())
		{
			OldTarget->CloseInventoryMenuForViewer();
		}
	}

	CachedInteractionTargetInventory = NewTarget;
	ClearLocalDrag(true);

	if (!IsValid(NewTarget))
	{
		const bool bWasInteractionOpened = bInteractionOpenedMenus;
		bInteractionOpenedMenus = false;
		if (bWasInteractionOpened && IsMenuOpen())
		{
			CloseInventoryMenuForViewer();
		}
		return;
	}

	APlayerController* LocalViewer = ResolveLocalViewingController();
	if (!IsValid(LocalViewer)) return;

	bInteractionOpenedMenus = true;
	if (!IsMenuOpen())
	{
		OpenInventoryMenuForViewer(LocalViewer);
	}
	NewTarget->OpenInventoryMenuForViewer(LocalViewer);
}

void UNI_InventoryBaseComponent::SyncClientInteractionTargetView()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingInteractionTargetSyncTimerHandle);
	}

	UNI_InventoryBaseComponent* OldTarget = CachedInteractionTargetInventory.Get();
	AActor* TargetActor = GetActiveInteractionTargetActor();
	UNI_InventoryBaseComponent* NewTarget = IsValid(TargetActor)
		? ResolveInventoryComponentFromActor(TargetActor)
		: nullptr;

	if (IsValid(TargetActor) && !IsValid(NewTarget))
	{
		// 目标 Actor 已到达但组件尚未初始化完成，短暂重试
		if (PendingInteractionTargetRetryCount < 10)
		{
			PendingInteractionTargetRetryCount++;
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().SetTimer(
					PendingInteractionTargetSyncTimerHandle,
					this,
					&UNI_InventoryBaseComponent::RetryPendingInteractionTargetSync,
					0.05f,
					false);
			}
		}
		return;
	}

	PendingInteractionTargetRetryCount = 0;
	HandleInteractionTargetChanged(OldTarget, NewTarget);
}

void UNI_InventoryBaseComponent::RetryPendingInteractionTargetSync()
{
	SyncClientInteractionTargetView();
}

void UNI_InventoryBaseComponent::OnRep_ActiveInteractionTargetActor()
{
	// 权威复制值到达后清除客户端临时本地会话覆写状态 (P1-03)
	bHasLocalClientInteractionOverride = false;
	LocalClientInteractionTargetActor.Reset();
	SyncClientInteractionTargetView();
}

void UNI_InventoryBaseComponent::OnRep_ActiveInteractorActor()
{
	OnInteractionLockChanged.Broadcast(ActiveInteractorActor, IsValid(ActiveInteractorActor));
}

void UNI_InventoryBaseComponent::BeginInventoryInteraction(AActor* TargetActor)
{
	TryBeginInventoryInteraction(TargetActor);
}

bool UNI_InventoryBaseComponent::TryBeginInventoryInteraction(AActor* TargetActor)
{
	if (!HasInventoryAuthority()) return false;
	if (!IsValid(TargetActor) || TargetActor == GetOwner()) return false;

	UNI_InventoryBaseComponent* TargetInventory = ResolveInventoryComponentFromActor(TargetActor);
	if (!IsValid(TargetInventory) || TargetInventory == this)
	{
		// 兼容服务端在容器侧直接调用 ChestComp->TryBeginInventoryInteraction(InteractorActor) 锁定容器
		if (!bAllowExternalInteraction) return false;
		if (!UNI_DeveloperSettings::GetActiveConfig().InteractionAndContainer.bEnableExternalContainerInteraction) return false;
		if (!IsInteractorClassAllowed(TargetActor) || !IsInteractionSpatiallyValid(TargetActor)) return false;

		const bool bIsPlayer = IsPlayerInteractor(TargetActor);
		const bool bIsNpc = !bIsPlayer && IsNpcInteractor(TargetActor);
		if (bIsPlayer && !bAllowPlayerInteraction) return false;
		if (bIsNpc && !bAllowNpcInteraction) return false;

		if (bIsShopInventory && bShopHasInfiniteStock) return true;
		if (IsInteractionLockedByAnother(TargetActor))
		{
			OnInteractionPermissionDenied.Broadcast(TargetActor);
			return false;
		}

		APlayerController* InteractorPC = Cast<APlayerController>(TargetActor);
		if (!IsValid(InteractorPC))
		{
			if (const APawn* InteractorPawn = Cast<APawn>(TargetActor))
			{
				InteractorPC = Cast<APlayerController>(InteractorPawn->GetController());
			}
		}

		ActiveInteractorActor = TargetActor;
		ActiveInteractorPC = InteractorPC;
		bLockedByPlayer = IsValid(InteractorPC);
		ActiveInteractorInventory.Reset();
		bHadPairedInteractionTarget = false;
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ActiveInteractorActor, this);

		if (AActor* OwnerActor = GetOwner();
			IsValid(OwnerActor) && !OwnerActor->IsA<APawn>() && !OwnerActor->IsA<AController>() && IsValid(InteractorPC))
		{
			if (!bDidOverrideActorOwnerForInteraction)
			{
				CapturedOriginalActorOwner = OwnerActor->GetOwner();
				bDidOverrideActorOwnerForInteraction = true;
			}
			OwnerActor->SetOwner(InteractorPC);
		}

		UpdateReplicatedSubObjectsCondition();
		StartInteractionLockTimer();
		ForceInventoryReplicationUpdate(this);
		OnInteractionLockChanged.Broadcast(ActiveInteractorActor, true);
		return true;
	}

	AActor* Interactor = ResolveInteractionActor();
	if (!IsValid(Interactor)) return false;

	UNI_InventoryBaseComponent* PreviousTarget = GetActiveInteractionTargetInventory();
	if (PreviousTarget == TargetInventory)
	{
		TargetInventory->RefreshInteractionLockTimeout(Interactor);
		const uint32 NextSessionId = ++ServerInteractionSessionId;
		if (APlayerController* OwnerPC = ResolvePlayerControllerOwner(); IsValid(OwnerPC) && !OwnerPC->IsLocalController())
		{
			Client_SyncInteractionSessionEx(TargetActor, NextSessionId, true);
		}
		return true;
	}

	if (IsValid(PreviousTarget))
	{
		EndInventoryInteraction();
	}

	if (!TargetInventory->TryBeginExclusiveInteraction(Interactor)) return false;

	ActiveInteractionTargetActor = TargetActor;
	CachedInteractionTargetInventory = TargetInventory;
	ServerInteractionTargetInventory = TargetInventory;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ActiveInteractionTargetActor, this);

	const bool bTargetIsInfiniteShop = TargetInventory->IsShopInventory() && TargetInventory->DoesShopHaveInfiniteStock();
	if (!bTargetIsInfiniteShop)
	{
		TargetInventory->ActiveInteractorInventory = this;
		TargetInventory->bHadPairedInteractionTarget = true;
	}
	else if (UWorld* World = GetWorld(); IsValid(World))
	{
		// 无限库存商店不占用目标侧独占锁，在玩家侧启动周期空间距离巡检
		const float ValidationInterval = FMath::Max(0.1f, TargetInventory->InteractionSpatialValidationIntervalSeconds);
		World->GetTimerManager().SetTimer(
			InteractionSpatialValidationTimerHandle,
			this,
			&UNI_InventoryBaseComponent::HandleInteractionSpatialValidation,
			ValidationInterval,
			true);
	}

	ForceInventoryReplicationUpdate(this);
	ForceInventoryReplicationUpdate(TargetInventory);

	// P1-03: 携带递增 SessionId 与 bIsOpening=true 发送会话同步 RPC
	const uint32 NextSessionId = ++ServerInteractionSessionId;
	if (APlayerController* OwnerPC = ResolvePlayerControllerOwner(); IsValid(OwnerPC) && !OwnerPC->IsLocalController())
	{
		Client_SyncInteractionSessionEx(TargetActor, NextSessionId, true);
	}
	else
	{
		HandleInteractionTargetChanged(PreviousTarget, TargetInventory);
	}

	return true;
}

void UNI_InventoryBaseComponent::EndInventoryInteraction()
{
	if (bIsEndingInventoryInteraction) return;
	TGuardValue<bool> ReentrancyGuard(bIsEndingInventoryInteraction, true);

	if (!HasInventoryAuthority())
	{
		// P1-07: 空闲早退；P1-03: 使用本地覆写字段不污染 ReplicatedUsing 属性
		UNI_InventoryBaseComponent* OldTarget = GetActiveInteractionTargetInventory();
		const bool bWasInteracting = IsValid(OldTarget) || IsValid(GetActiveInteractionTargetActor()) || bInteractionOpenedMenus;
		if (!bWasInteracting) return;

		bHasLocalClientInteractionOverride = true;
		LocalClientInteractionTargetActor.Reset();
		HandleInteractionTargetChanged(OldTarget, nullptr);
		Server_EndInventoryInteraction();
		return;
	}

	// P1-07: 彻底移除全局 TObjectIterator 扫描，直接依赖跟踪的 ActiveInteractionTargetActor / CachedInteractionTargetInventory / ServerInteractionTargetInventory
	UNI_InventoryBaseComponent* OldTarget = GetActiveInteractionTargetInventory();
	if (!IsValid(OldTarget) && ServerInteractionTargetInventory.IsValid())
	{
		OldTarget = ServerInteractionTargetInventory.Get();
	}
	const bool bHasPortable = IsValid(ActivePortableContainerActor);
	const bool bHasTargetActor = IsValid(ActiveInteractionTargetActor);
	if (!IsValid(OldTarget) && !bHasPortable && !bHasTargetActor && !bInteractionOpenedMenus && !CachedInteractionTargetInventory.IsValid()) return;

	if (bHasPortable && !bIsClosingActivePortableContainer)
	{
		CloseActivePortableContainer(true);
	}

	ActiveInteractionTargetActor = nullptr;
	CachedInteractionTargetInventory.Reset();
	ServerInteractionTargetInventory.Reset();
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ActiveInteractionTargetActor, this);

	if (IsValid(OldTarget))
	{
		OldTarget->EndExclusiveInteraction(ResolveInteractionActor());
	}
	if (!IsValid(ActiveInteractorActor))
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(InteractionSpatialValidationTimerHandle);
		}
	}
	ForceInventoryReplicationUpdate(this);

	const uint32 NextSessionId = ++ServerInteractionSessionId;
	if (APlayerController* OwnerPC = ResolvePlayerControllerOwner(); IsValid(OwnerPC) && !OwnerPC->IsLocalController())
	{
		Client_SyncInteractionSessionEx(nullptr, NextSessionId, false);
	}
	HandleInteractionTargetChanged(OldTarget, nullptr);
}

bool UNI_InventoryBaseComponent::Server_EndInventoryInteraction_Validate()
{
	return true;
}

void UNI_InventoryBaseComponent::Server_EndInventoryInteraction_Implementation()
{
	if (!ValidatePlayerOwnedServerRpcCaller()) return;
	if (!CheckServerRpcRateLimit(false)) return;

	EndInventoryInteraction();
}

void UNI_InventoryBaseComponent::Client_SyncInteractionSession_Implementation(
	AActor* NewTargetActor)
{
	Client_SyncInteractionSessionEx_Implementation(
		NewTargetActor, LastReceivedInteractionSessionId + 1, IsValid(NewTargetActor));
}

void UNI_InventoryBaseComponent::Client_SyncInteractionSessionEx_Implementation(
	AActor* NewTargetActor, uint32 SessionId, bool bIsOpening)
{
	if (HasInventoryAuthority()) return;
	if (SessionId < LastReceivedInteractionSessionId) return;
	LastReceivedInteractionSessionId = SessionId;

	// P1-03: 打开动态 Actor（如便携袋）时跨频道尚未映射导致指针解包为空 -> 绝不误关菜单，静待 OnRep 与 Actor Ready 回调
	if (bIsOpening && !IsValid(NewTargetActor)) return;

	bHasLocalClientInteractionOverride = true;
	LocalClientInteractionTargetActor = NewTargetActor;
	SyncClientInteractionTargetView();
}

bool UNI_InventoryBaseComponent::RefreshInteractionLockHeartbeat(AActor* Interactor)
{
	if (!HasInventoryAuthority())
	{
		if (IsValid(ResolvePlayerControllerOwner()))
		{
			Server_RefreshActiveInteractionLockHeartbeat();
		}
		else
		{
			Server_RefreshInteractionLockHeartbeat(Interactor);
		}
		return false;
	}

	// P2-11: 防御 World 为空
	if (!IsValid(GetWorld())) return false;
	// 无限库存商店允许多人并发打开且无独占锁，只要交互者权限与空间合法即视为心跳有效
	if (bIsShopInventory && bShopHasInfiniteStock) return CanActorInteract(Interactor);
	if (!IsValid(ActiveInteractorActor) || IsInteractionLockedByAnother(Interactor)) return false;

	RefreshInteractionLockTimeout(Interactor);
	return true;
}

bool UNI_InventoryBaseComponent::Server_RefreshActiveInteractionLockHeartbeat_Validate()
{
	return true;
}

void UNI_InventoryBaseComponent::Server_RefreshActiveInteractionLockHeartbeat_Implementation()
{
	// P2-05 & P1-02: 由玩家自身库存组件发起心跳，支持箱子与 NPC Pawn 等所有外部目标
	if (!ValidatePlayerOwnedServerRpcCaller()) return;
	if (!CheckServerRpcRateLimit(false)) return;

	if (UNI_InventoryBaseComponent* ActiveTarget = GetActiveInteractionTargetInventory(); IsValid(ActiveTarget))
	{
		ActiveTarget->RefreshInteractionLockHeartbeat(ResolveInteractionActor());
	}
}

bool UNI_InventoryBaseComponent::Server_RefreshInteractionLockHeartbeat_Validate(AActor* Interactor)
{
	return true;
}

void UNI_InventoryBaseComponent::Server_RefreshInteractionLockHeartbeat_Implementation(AActor* Interactor)
{
	if (!HasInventoryAuthority()) return;
	if (!CheckServerRpcRateLimit(false)) return;

	// 若在玩家侧调用则转发到当前交互目标
	if (IsValid(ResolvePlayerControllerOwner()))
	{
		if (UNI_InventoryBaseComponent* ActiveTarget = GetActiveInteractionTargetInventory(); IsValid(ActiveTarget))
		{
			ActiveTarget->RefreshInteractionLockHeartbeat(ResolveInteractionActor());
		}
		return;
	}

	// 容器侧调用仅允许当前借用了 Actor::Owner 的合法持锁玩家刷新自己的锁 (P2-05)
	if (!bDidOverrideActorOwnerForInteraction || !ActiveInteractorPC.IsValid()) return;
	if (!IsValid(GetOwner()) || GetOwner()->GetOwner() != ActiveInteractorPC.Get()) return;

	RefreshInteractionLockHeartbeat(ActiveInteractorActor);
}
