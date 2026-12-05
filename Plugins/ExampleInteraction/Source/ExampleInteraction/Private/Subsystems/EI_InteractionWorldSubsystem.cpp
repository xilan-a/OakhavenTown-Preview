// Copyright Vinipi Studios 2024. All rights reserved.

#include "Subsystems/EI_InteractionWorldSubsystem.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Settings/EI_InteractionSettings.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"

UEI_InteractionWorldSubsystem* UEI_InteractionWorldSubsystem::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	const UWorld* World = WorldContextObject->GetWorld();
	if (!IsValid(World)) return nullptr;
	return World->GetSubsystem<UEI_InteractionWorldSubsystem>();
}

bool UEI_InteractionWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game
		|| WorldType == EWorldType::PIE
		|| WorldType == EWorldType::GamePreview;
}

void UEI_InteractionWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ResetAllStates();

	if (UWorld* World = GetWorld())
	{
		ActorDestroyedHandle = World->AddOnActorDestroyedHandler(
			FOnActorDestroyed::FDelegate::CreateUObject(this, &UEI_InteractionWorldSubsystem::HandleActorDestroyed));
	}
}

void UEI_InteractionWorldSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		if (ActorDestroyedHandle.IsValid())
		{
			World->RemoveOnActorDestroyedHandler(ActorDestroyedHandle);
			ActorDestroyedHandle.Reset();
		}
	}

	ResetAllStates();
	Super::Deinitialize();
}

void UEI_InteractionWorldSubsystem::ResetAllStates()
{
	for (TPair<FEI_AnimNotifyQTEKey, FEI_AnimNotifyQTEState>& Pair : ActiveAnimNotifyQTEStates)
	{
		CleanupQTEStateResources(Pair.Value);
	}
	ActiveAnimNotifyQTEStates.Reset();
	RestoreAllQTETimeDilations();
	LastInteractionTimes.Reset();
	Occupants.Reset();
}

bool UEI_InteractionWorldSubsystem::TryOccupyActor(AActor* Actor, UEI_InteractorComponent* Interactor)
{
	if (!IsValid(Actor) || !IsValid(Interactor)) return false;
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableServerOccupancyLock) return true;

	const TObjectKey<AActor> Key(Actor);
	if (const TWeakObjectPtr<UEI_InteractorComponent>* ExistingOccupant = Occupants.Find(Key))
	{
		if (ExistingOccupant->IsValid() && ExistingOccupant->Get() != Interactor) return false;
	}

	Occupants.Add(Key, Interactor);
	return true;
}

bool UEI_InteractionWorldSubsystem::ReleaseActorOccupancy(AActor* Actor, UEI_InteractorComponent* Interactor)
{
	if (!IsValid(Actor))
	{
		// 仅清理已失效 Actor 键，严禁调用 ReleaseAllOccupanciesForInteractor 误杀该玩家对其他有效物体的占用
		bool bRemovedAny = false;
		for (auto It = Occupants.CreateIterator(); It; ++It)
		{
			if (!IsValid(It.Key().ResolveObjectPtr()) && (!Interactor || It.Value().Get() == Interactor || !It.Value().IsValid()))
			{
				It.RemoveCurrent();
				bRemovedAny = true;
			}
		}
		return bRemovedAny;
	}

	const TObjectKey<AActor> Key(Actor);
	if (const TWeakObjectPtr<UEI_InteractorComponent>* ExistingOccupant = Occupants.Find(Key))
	{
		if (!Interactor || ExistingOccupant->Get() == Interactor || !ExistingOccupant->IsValid())
		{
			Occupants.Remove(Key);
			return true;
		}
	}
	return false;
}

void UEI_InteractionWorldSubsystem::ReleaseAllOccupanciesForInteractor(UEI_InteractorComponent* Interactor)
{
	for (auto It = Occupants.CreateIterator(); It; ++It)
	{
		if (!IsValid(It.Key().ResolveObjectPtr()) || !It.Value().IsValid() || It.Value().Get() == Interactor)
		{
			It.RemoveCurrent();
		}
	}
}

bool UEI_InteractionWorldSubsystem::IsActorOccupiedByOther(const AActor* Actor, const UEI_InteractorComponent* Interactor) const
{
	if (!IsValid(Actor)) return false;
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableServerOccupancyLock) return false;

	const TObjectKey<AActor> Key(Actor);
	if (const TWeakObjectPtr<UEI_InteractorComponent>* ExistingOccupant = Occupants.Find(Key))
	{
		return ExistingOccupant->IsValid() && ExistingOccupant->Get() != Interactor;
	}
	return false;
}

UEI_InteractorComponent* UEI_InteractionWorldSubsystem::GetActorOccupant(const AActor* Actor) const
{
	if (!IsValid(Actor)) return nullptr;
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableServerOccupancyLock) return nullptr;

	const TObjectKey<AActor> Key(Actor);
	if (const TWeakObjectPtr<UEI_InteractorComponent>* ExistingOccupant = Occupants.Find(Key))
	{
		return ExistingOccupant->Get();
	}
	return nullptr;
}

void UEI_InteractionWorldSubsystem::SetActorLastInteractionTime(AActor* Actor, double TimeSeconds)
{
	if (!IsValid(Actor)) return;
	LastInteractionTimes.Add(TObjectKey<AActor>(Actor), TimeSeconds);
}

double UEI_InteractionWorldSubsystem::GetActorLastInteractionTime(const AActor* Actor) const
{
	if (!IsValid(Actor)) return -1.0;
	if (const double* Val = LastInteractionTimes.Find(TObjectKey<AActor>(Actor))) return *Val;
	return -1.0;
}

bool UEI_InteractionWorldSubsystem::IsActorInCooldown(const AActor* Actor, float CooldownDuration, double CurrentTimeSeconds) const
{
	if (!IsValid(Actor) || CooldownDuration <= 0.f) return false;
	const double LastTime = GetActorLastInteractionTime(Actor);
	if (LastTime >= 0.0 && (CurrentTimeSeconds - LastTime < static_cast<double>(CooldownDuration))) return true;
	return false;
}

void UEI_InteractionWorldSubsystem::PushQTETimeDilation(const void* Token, float CustomTimeDilation)
{
	if (!Token) return;
	UWorld* World = GetWorld();
	if (!IsValid(World) || !World->IsGameWorld()) return;

	// 多人联机严禁修改全局时间膨胀，仅限单机模式生效
	if (World->GetNetMode() != NM_Standalone) return;

	const float ClampedDilation = FMath::Clamp(CustomTimeDilation, 0.05f, 1.0f);
	if (QTETimeDilationStack.IsEmpty() && !bHasSavedBaseTimeDilation)
	{
		const AWorldSettings* WorldSettings = World->GetWorldSettings();
		BaseTimeDilationBeforeQTE = WorldSettings ? WorldSettings->TimeDilation : 1.0f;
		bHasSavedBaseTimeDilation = true;
	}

	bool bUpdatedExisting = false;
	for (FEI_TimeDilationEntry& Entry : QTETimeDilationStack)
	{
		if (Entry.Token == Token)
		{
			Entry.Dilation = ClampedDilation;
			bUpdatedExisting = true;
			break;
		}
	}

	if (!bUpdatedExisting)
	{
		QTETimeDilationStack.Add({ Token, ClampedDilation });
	}

	ApplyTopQTETimeDilation();
}

void UEI_InteractionWorldSubsystem::PopQTETimeDilation(const void* Token)
{
	if (!Token) return;

	// 无视热开关状态，只要栈中存在该 Token 必须归还并在栈空时恢复原始时间流速
	const int32 RemovedCount = QTETimeDilationStack.RemoveAll([Token](const FEI_TimeDilationEntry& Entry)
	{
		return Entry.Token == Token;
	});
	if (RemovedCount <= 0) return;

	ApplyTopQTETimeDilation();
}

void UEI_InteractionWorldSubsystem::ApplyTopQTETimeDilation()
{
	UWorld* World = GetWorld();
	if (QTETimeDilationStack.IsEmpty())
	{
		const float RestoreDilation = bHasSavedBaseTimeDilation ? BaseTimeDilationBeforeQTE : 1.0f;
		bHasSavedBaseTimeDilation = false;
		BaseTimeDilationBeforeQTE = 1.0f;
		if (IsValid(World) && World->IsGameWorld() && World->GetNetMode() == NM_Standalone)
		{
			UGameplayStatics::SetGlobalTimeDilation(World, RestoreDilation);
		}
		return;
	}

	if (!IsValid(World) || !World->IsGameWorld() || World->GetNetMode() != NM_Standalone) return;

	float MinActiveDilation = 1.0f;
	for (const FEI_TimeDilationEntry& Entry : QTETimeDilationStack)
	{
		MinActiveDilation = FMath::Min(MinActiveDilation, Entry.Dilation);
	}
	UGameplayStatics::SetGlobalTimeDilation(World, MinActiveDilation);
}

void UEI_InteractionWorldSubsystem::RestoreAllQTETimeDilations()
{
	const bool bShouldRestore = bHasSavedBaseTimeDilation || !QTETimeDilationStack.IsEmpty();
	const float RestoreDilation = bHasSavedBaseTimeDilation ? BaseTimeDilationBeforeQTE : 1.0f;
	QTETimeDilationStack.Reset();
	bHasSavedBaseTimeDilation = false;
	BaseTimeDilationBeforeQTE = 1.0f;

	if (!bShouldRestore) return;
	UWorld* World = GetWorld();
	if (IsValid(World) && World->IsGameWorld() && World->GetNetMode() == NM_Standalone)
	{
		UGameplayStatics::SetGlobalTimeDilation(World, RestoreDilation);
	}
}

void UEI_InteractionWorldSubsystem::CleanupQTEStateResources(FEI_AnimNotifyQTEState& State, const AActor* BeingDestroyedActor)
{
	if (State.bTimeDilationPushed)
	{
		State.bTimeDilationPushed = false;
		PopQTETimeDilation(State.GetTimeDilationToken());
	}

	if (UEI_InteractableComponent* Interactable = State.TargetInteractable.Get())
	{
		if (State.OnInteractNativeHandle.IsValid())
		{
			Interactable->OnInteractWithTriggerNative.Remove(State.OnInteractNativeHandle);
			State.OnInteractNativeHandle.Reset();
		}

		if (BeingDestroyedActor && Interactable->GetOwner() != BeingDestroyedActor && Interactable->IsNotifyDrivenQTE())
		{
			Interactable->EndNotifyQTEWindow();
		}
	}
}

FEI_AnimNotifyQTEState& UEI_InteractionWorldSubsystem::BeginAnimNotifyQTEState(
	USkeletalMeshComponent* MeshComp,
	const UObject* NotifyInstance,
	float TotalDuration)
{
	const FEI_AnimNotifyQTEKey Key{ TObjectKey<USkeletalMeshComponent>(MeshComp), TObjectKey<const UObject>(NotifyInstance) };
	if (FEI_AnimNotifyQTEState* Existing = ActiveAnimNotifyQTEStates.Find(Key))
	{
		CleanupQTEStateResources(*Existing);
		ActiveAnimNotifyQTEStates.Remove(Key);
	}

	FEI_AnimNotifyQTEState& NewState = ActiveAnimNotifyQTEStates.Add(Key);
	NewState.MeshComp = MeshComp;
	NewState.TotalDuration = FMath::Max(KINDA_SMALL_NUMBER, TotalDuration);
	NewState.ElapsedDuration = 0.f;
	NewState.TimeDilationTokenId = ++NextQTETimeDilationTokenId;
	return NewState;
}

FEI_AnimNotifyQTEState* UEI_InteractionWorldSubsystem::FindAnimNotifyQTEState(
	const USkeletalMeshComponent* MeshComp,
	const UObject* NotifyInstance)
{
	if (!MeshComp || !NotifyInstance) return nullptr;
	const FEI_AnimNotifyQTEKey Key{ TObjectKey<USkeletalMeshComponent>(MeshComp), TObjectKey<const UObject>(NotifyInstance) };
	return ActiveAnimNotifyQTEStates.Find(Key);
}

const FEI_AnimNotifyQTEState* UEI_InteractionWorldSubsystem::FindAnimNotifyQTEState(
	const USkeletalMeshComponent* MeshComp,
	const UObject* NotifyInstance) const
{
	if (!MeshComp || !NotifyInstance) return nullptr;
	const FEI_AnimNotifyQTEKey Key{ TObjectKey<USkeletalMeshComponent>(MeshComp), TObjectKey<const UObject>(NotifyInstance) };
	return ActiveAnimNotifyQTEStates.Find(Key);
}

bool UEI_InteractionWorldSubsystem::ConsumeAnimNotifyQTEState(
	const USkeletalMeshComponent* MeshComp,
	const UObject* NotifyInstance,
	FEI_AnimNotifyQTEState& OutState)
{
	if (!MeshComp || !NotifyInstance) return false;
	const FEI_AnimNotifyQTEKey Key{ TObjectKey<USkeletalMeshComponent>(MeshComp), TObjectKey<const UObject>(NotifyInstance) };
	return ActiveAnimNotifyQTEStates.RemoveAndCopyValue(Key, OutState);
}

void UEI_InteractionWorldSubsystem::HandleActorDestroyed(AActor* DestroyedActor)
{
	if (!DestroyedActor) return;

	const TObjectKey<AActor> ActorKey(DestroyedActor);
	LastInteractionTimes.Remove(ActorKey);
	Occupants.Remove(ActorKey);

	for (auto It = ActiveAnimNotifyQTEStates.CreateIterator(); It; ++It)
	{
		FEI_AnimNotifyQTEState& State = It.Value();
		const USkeletalMeshComponent* Mesh = State.MeshComp.Get();
		const UEI_InteractableComponent* Interactable = State.TargetInteractable.Get();
		const bool bMatchesDestroyed = (!IsValid(Mesh))
			|| (Mesh->GetOwner() == DestroyedActor)
			|| (IsValid(Interactable) && Interactable->GetOwner() == DestroyedActor);

		if (bMatchesDestroyed)
		{
			CleanupQTEStateResources(State, DestroyedActor);
			It.RemoveCurrent();
		}
	}
}

void UEI_InteractionWorldSubsystem::CleanStaleEntries(double CurrentTimeSeconds, double MaxAgeSeconds)
{
	for (auto It = LastInteractionTimes.CreateIterator(); It; ++It)
	{
		if (!IsValid(It.Key().ResolveObjectPtr()) || (CurrentTimeSeconds - It.Value() > MaxAgeSeconds)) It.RemoveCurrent();
	}
	for (auto It = Occupants.CreateIterator(); It; ++It)
	{
		if (!IsValid(It.Key().ResolveObjectPtr()) || !It.Value().IsValid()) It.RemoveCurrent();
	}
	for (auto It = ActiveAnimNotifyQTEStates.CreateIterator(); It; ++It)
	{
		if (!IsValid(It.Key().MeshCompKey.ResolveObjectPtr()))
		{
			CleanupQTEStateResources(It.Value());
			It.RemoveCurrent();
		}
	}
}
