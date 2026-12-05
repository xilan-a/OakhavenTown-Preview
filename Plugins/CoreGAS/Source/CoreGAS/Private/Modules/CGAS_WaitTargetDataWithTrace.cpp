#include "Modules/CGAS_WaitTargetDataWithTrace.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbilityTargetTypes.h"

UCGAS_WaitTargetDataWithTrace::UCGAS_WaitTargetDataWithTrace(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	MaxRange = 5000.f;
	TraceProfile = NAME_None;
	TraceChannel = ECC_Visibility;
	bAimFromCamera = true;
	bServerAuthoritative = false;
}

UCGAS_WaitTargetDataWithTrace* UCGAS_WaitTargetDataWithTrace::WaitTargetDataWithTrace(
	UGameplayAbility* OwningAbility,
	FName TaskInstanceName,
	float MaxRange,
	FName TraceProfile,
	ECollisionChannel TraceChannel,
	bool bAimFromCamera,
	bool bServerAuthoritative)
{
	UCGAS_WaitTargetDataWithTrace* MyObj = NewAbilityTask<UCGAS_WaitTargetDataWithTrace>(OwningAbility, TaskInstanceName);
	MyObj->MaxRange = MaxRange;
	MyObj->TraceProfile = TraceProfile;
	MyObj->TraceChannel = TraceChannel;
	MyObj->bAimFromCamera = bAimFromCamera;
	MyObj->bServerAuthoritative = bServerAuthoritative;
	return MyObj;
}

void UCGAS_WaitTargetDataWithTrace::Activate()
{
	if (!Ability || !AbilitySystemComponent.IsValid())
	{
		EndTask();
		return;
	}

	UAbilitySystemComponent* ASC = AbilitySystemComponent.Get();
	if (!ASC)
	{
		EndTask();
		return;
	}

	const FGameplayAbilityActorInfo* ActorInfo = Ability->GetCurrentActorInfo();
	if (!ActorInfo)
	{
		EndTask();
		return;
	}
	const bool bIsLocallyControlled = ActorInfo->IsLocallyControlled();
	const bool bIsAuthority = ActorInfo->IsNetAuthority();

	if (bServerAuthoritative)
	{
		if (bIsAuthority)
		{
			PerformTraceAndNotify();
		}
		else
		{
			// In authoritative mode only the server may publish target data.
			EndTask();
		}
	}
	else
	{
		if (bIsLocallyControlled)
		{
			PerformTraceAndNotify();
		}
		else
		{
			if (bIsAuthority)
			{
				FGameplayAbilitySpecHandle SpecHandle = GetAbilitySpecHandle();
				FPredictionKey PredKey = GetActivationPredictionKey();

				ASC->AbilityTargetDataSetDelegate(SpecHandle, PredKey).AddUObject(this, &UCGAS_WaitTargetDataWithTrace::OnTargetDataReplicatedCallback);

				const bool bCalledDelegate = ASC->CallReplicatedTargetDataDelegatesIfSet(SpecHandle, PredKey);
				if (!bCalledDelegate)
				{
					SetWaitingOnRemotePlayerData();
				}
			}
			else
			{
				EndTask();
			}
		}
	}
}

void UCGAS_WaitTargetDataWithTrace::OnDestroy(bool bInOwnerFinished)
{
	UAbilitySystemComponent* ASC = AbilitySystemComponent.Get();
	if (ASC)
	{
		ASC->AbilityTargetDataSetDelegate(GetAbilitySpecHandle(), GetActivationPredictionKey()).RemoveAll(this);
	}
	Super::OnDestroy(bInOwnerFinished);
}

void UCGAS_WaitTargetDataWithTrace::GetTraceStartAndEnd(FVector& OutStart, FVector& OutEnd) const
{
	OutStart = FVector::ZeroVector;
	OutEnd = FVector::ZeroVector;

	const FGameplayAbilityActorInfo* ActorInfo = Ability ? Ability->GetCurrentActorInfo() : nullptr;
	if (!ActorInfo || !ActorInfo->AvatarActor.IsValid()) return;

	AActor* AvatarActor = ActorInfo->AvatarActor.Get();
	OutStart = AvatarActor->GetActorLocation();
	OutEnd = OutStart + (AvatarActor->GetActorForwardVector() * MaxRange);

	if (bAimFromCamera)
	{
		if (APlayerController* PC = ActorInfo->PlayerController.Get())
		{
			if (PC->PlayerCameraManager)
			{
				OutStart = PC->PlayerCameraManager->GetCameraLocation();
				OutEnd = OutStart + (PC->PlayerCameraManager->GetCameraRotation().Vector() * MaxRange);
			}
			else
			{
				FVector ViewLocation;
				FRotator ViewRotation;
				PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
				OutStart = ViewLocation;
				OutEnd = OutStart + (ViewRotation.Vector() * MaxRange);
			}
		}
	}
}

void UCGAS_WaitTargetDataWithTrace::PerformTraceAndNotify()
{
	const FGameplayAbilityActorInfo* ActorInfo = Ability ? Ability->GetCurrentActorInfo() : nullptr;
	if (!ActorInfo || !ActorInfo->AvatarActor.IsValid())
	{
		if (ShouldBroadcastAbilityTaskDelegates())
		{
			Cancelled.Broadcast(FGameplayAbilityTargetDataHandle());
		}
		EndTask();
		return;
	}

	UAbilitySystemComponent* ASC = AbilitySystemComponent.Get();
	const bool bCanGenerateNewKey = !ActorInfo->IsNetAuthority();
	FScopedPredictionWindow ScopedPrediction(ASC, bCanGenerateNewKey);

	AActor* AvatarActor = ActorInfo->AvatarActor.Get();
	UWorld* World = AvatarActor->GetWorld();

	if (!World)
	{
		if (ShouldBroadcastAbilityTaskDelegates())
		{
			Cancelled.Broadcast(FGameplayAbilityTargetDataHandle());
		}
		EndTask();
		return;
	}

	FVector StartLocation;
	FVector EndLocation;
	GetTraceStartAndEnd(StartLocation, EndLocation);

	FHitResult HitResult;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(WaitTargetDataWithTrace), false, AvatarActor);

	bool bHit = false;
	if (TraceProfile != NAME_None)
	{
		bHit = World->LineTraceSingleByProfile(HitResult, StartLocation, EndLocation, TraceProfile, QueryParams);
	}
	else
	{
		bHit = World->LineTraceSingleByChannel(HitResult, StartLocation, EndLocation, TraceChannel, QueryParams);
	}

	if (!bHit)
	{
		HitResult.Location = EndLocation;
		HitResult.ImpactPoint = EndLocation;
		HitResult.TraceStart = StartLocation;
		HitResult.TraceEnd = EndLocation;
	}

	FGameplayAbilityTargetData_SingleTargetHit* TargetData = new FGameplayAbilityTargetData_SingleTargetHit();
	TargetData->HitResult = HitResult;

	FGameplayAbilityTargetDataHandle DataHandle;
	DataHandle.Add(TargetData);

	if (!bServerAuthoritative && !Ability->GetCurrentActorInfo()->IsNetAuthority())
	{
		if (ASC)
		{
			ASC->CallServerSetReplicatedTargetData(GetAbilitySpecHandle(), GetActivationPredictionKey(), DataHandle, FGameplayTag(), ASC->ScopedPredictionKey);
		}
	}

	if (ShouldBroadcastAbilityTaskDelegates())
	{
		ValidData.Broadcast(DataHandle);
	}
	EndTask();
}

bool UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
	const FGameplayAbilityTargetDataHandle& DataHandle,
	const AActor* Avatar,
	float InMaxRange,
	FName InTraceProfile,
	ECollisionChannel InTraceChannel)
{
	if (!IsValid(Avatar) || DataHandle.Num() <= 0) return false;

	const FGameplayAbilityTargetData* TargetData = DataHandle.Get(0);
	if (!TargetData) return false;

	const FHitResult* HitPtr = TargetData->GetHitResult();
	if (!HitPtr) return false;

	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableServerTargetDataValidation) return true;

	// [CGAS-P0-12] 拦截 NaN / Inf / 非法射程 / 自击 / 伪造零长射线与异常 ImpactPoint
	if (!FMath::IsFinite(InMaxRange) || InMaxRange <= 0.0f) return false;

	const FHitResult& Hit = *HitPtr;
	if (Hit.TraceStart.ContainsNaN() || Hit.Location.ContainsNaN()
		|| Hit.ImpactPoint.ContainsNaN() || Hit.TraceEnd.ContainsNaN())
	{
		return false;
	}

	if (Hit.GetActor() == Avatar) return false;

	const FVector ClientTraceStart = Hit.TraceStart;
	const float TraceDistance = FVector::Distance(ClientTraceStart, Hit.Location);
	if (!FMath::IsFinite(TraceDistance) || TraceDistance <= KINDA_SMALL_NUMBER) return false;

	const float RangeTolerance = FMath::Max(0.0f, ActiveConfig.ServerTargetDataRangeTolerance);
	if (TraceDistance > InMaxRange + RangeTolerance) return false;

	const float BoundsTolerance = FMath::Max(0.0f, ActiveConfig.ServerTargetDataBoundsTolerance);
	if (Hit.GetActor() && FVector::Distance(Hit.Location, Hit.ImpactPoint) > BoundsTolerance + 20.0f) return false;

	// [CGAS-P0-12] 收紧起点容差并执行服务端视点/眼点 -> ClientTraceStart 阻挡校验，防穿墙自瞄
	FVector ServerOrigin = Avatar->GetActorLocation();
	FRotator UnusedEyeRot;
	Avatar->GetActorEyesViewPoint(ServerOrigin, UnusedEyeRot);

	float MaxAllowedStartDist = 400.0f;
	if (const APawn* Pawn = Cast<APawn>(Avatar))
	{
		if (const APlayerController* PC = Cast<APlayerController>(Pawn->GetController()))
		{
			FVector ViewLocation;
			FRotator ViewRotation;
			PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
			if (!ViewLocation.ContainsNaN() && FVector::Distance(Avatar->GetActorLocation(), ViewLocation) <= 600.0f)
			{
				ServerOrigin = ViewLocation;
				MaxAllowedStartDist = 400.0f;
			}
		}
	}

	const float OriginToClientStartDist = FVector::Distance(ServerOrigin, ClientTraceStart);
	const float AvatarToClientStartDist = FVector::Distance(Avatar->GetActorLocation(), ClientTraceStart);
	if (OriginToClientStartDist > MaxAllowedStartDist || AvatarToClientStartDist > MaxAllowedStartDist + 400.0f)
	{
		return false;
	}

	UWorld* World = Avatar->GetWorld();
	if (!World) return false;

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(WaitTargetDataServerCheck), false, Avatar);

	if (OriginToClientStartDist > 5.0f)
	{
		FHitResult OriginCheckHit;
		const bool bOriginBlocked = (InTraceProfile != NAME_None)
			? World->LineTraceSingleByProfile(OriginCheckHit, ServerOrigin, ClientTraceStart, InTraceProfile, QueryParams)
			: World->LineTraceSingleByChannel(OriginCheckHit, ServerOrigin, ClientTraceStart, InTraceChannel, QueryParams);
		if (bOriginBlocked) return false;
	}

	FHitResult ServerCheckHit;
	bool bBlocked = false;

	const FVector TraceDir = (Hit.Location - ClientTraceStart).GetSafeNormal();
	const FVector ExtendedEnd = Hit.GetActor() ? (Hit.Location + (TraceDir * 20.0f)) : FVector(Hit.Location);

	if (InTraceProfile != NAME_None)
	{
		bBlocked = World->LineTraceSingleByProfile(ServerCheckHit, ClientTraceStart, ExtendedEnd, InTraceProfile, QueryParams);
	}
	else
	{
		bBlocked = World->LineTraceSingleByChannel(ServerCheckHit, ClientTraceStart, ExtendedEnd, InTraceChannel, QueryParams);
	}

	if (Hit.GetActor())
	{
		if (bBlocked && ServerCheckHit.GetActor() == Hit.GetActor()) return true;

		// 网络延迟容差复核：允许移动目标在服务端存在轻微位移 (默认 30cm 碰撞盒容差) [P1-5 Fix]
		FBox TargetBounds = Hit.GetActor()->GetComponentsBoundingBox(true);
		TargetBounds = TargetBounds.ExpandBy(BoundsTolerance);
		FVector IntersectionPoint;
		FVector HitNormal;
		float HitTime = 0.0f;
		if (FMath::LineExtentBoxIntersection(TargetBounds, ClientTraceStart, ExtendedEnd, FVector::ZeroVector, IntersectionPoint, HitNormal, HitTime))
		{
			if (!bBlocked || ServerCheckHit.Distance >= FVector::Distance(ClientTraceStart, IntersectionPoint) - 50.0f)
			{
				return true;
			}
		}
		return false;
	}

	return !bBlocked;
}

void UCGAS_WaitTargetDataWithTrace::OnTargetDataReplicatedCallback(const FGameplayAbilityTargetDataHandle& DataHandle, FGameplayTag ActivationTag)
{
	UAbilitySystemComponent* ASC = AbilitySystemComponent.Get();
	if (!ASC)
	{
		EndTask();
		return;
	}

	ASC->AbilityTargetDataSetDelegate(GetAbilitySpecHandle(), GetActivationPredictionKey()).RemoveAll(this);

	FGameplayAbilityTargetDataHandle ReadyDataHandle = DataHandle;
	const AActor* Avatar = Ability && Ability->GetCurrentActorInfo()
		? Ability->GetCurrentActorInfo()->AvatarActor.Get()
		: nullptr;
	const bool bIsValid = IsReplicatedTargetDataValidForServer(
		ReadyDataHandle,
		Avatar,
		MaxRange,
		TraceProfile,
		TraceChannel);

	ASC->ConsumeClientReplicatedTargetData(GetAbilitySpecHandle(), GetActivationPredictionKey());

	if (bIsValid)
	{
		if (ShouldBroadcastAbilityTaskDelegates())
		{
			ValidData.Broadcast(ReadyDataHandle);
		}
	}
	else
	{
		if (ShouldBroadcastAbilityTaskDelegates())
		{
			Cancelled.Broadcast(FGameplayAbilityTargetDataHandle());
		}
	}
	EndTask();
}
