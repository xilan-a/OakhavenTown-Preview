// Copyright Cooker Game. All Rights Reserved.

#include "Components/CCB_SuppressionComponent.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Solvers/CCB_SuppressionSolver.h"
#include "Components/CCB_StateTagsComponent.h"
#include "Types/CCB_Tags.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace
{
	TMap<TWeakObjectPtr<UWorld>, TArray<TWeakObjectPtr<UCCB_SuppressionComponent>>> GSuppressionRegistryByWorld;
}

UCCB_SuppressionComponent::UCCB_SuppressionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);

	Config = UCCB_SuppressionSolver::MakeDefaultSuppressionConfig();
}

void UCCB_SuppressionComponent::BeginPlay()
{
	Super::BeginPlay();

	if (UWorld* World = GetWorld())
	{
		GSuppressionRegistryByWorld.FindOrAdd(World).AddUnique(this);
	}

	if (GetOwner() && GetOwner()->HasAuthority())
	{
		CachedStateTags = GetOwner()->FindComponentByClass<UCCB_StateTagsComponent>();
	}
}

void UCCB_SuppressionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (TArray<TWeakObjectPtr<UCCB_SuppressionComponent>>* List = GSuppressionRegistryByWorld.Find(World))
		{
			List->RemoveAllSwap([this](const TWeakObjectPtr<UCCB_SuppressionComponent>& Entry)
			{
				return !Entry.IsValid() || Entry.Get() == this;
			});
			if (List->IsEmpty()) GSuppressionRegistryByWorld.Remove(World);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void UCCB_SuppressionComponent::GetRegisteredComponentsInWorld(
	UWorld* World, TArray<UCCB_SuppressionComponent*>& OutComponents)
{
	OutComponents.Reset();
	if (!World) return;

	// 顺手清理已销毁世界的条目，防止长期 PIE 泄漏键
	for (auto It = GSuppressionRegistryByWorld.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}

	TArray<TWeakObjectPtr<UCCB_SuppressionComponent>>* List = GSuppressionRegistryByWorld.Find(World);
	if (!List) return;

	OutComponents.Reserve(List->Num());
	for (int32 Index = List->Num() - 1; Index >= 0; --Index)
	{
		if (UCCB_SuppressionComponent* Comp = (*List)[Index].Get())
		{
			OutComponents.Add(Comp);
		}
		else
		{
			List->RemoveAtSwap(Index);
		}
	}
}

float UCCB_SuppressionComponent::AccumulateSuppression(float CurrentSuppression,
	const FCCB_SuppressionEvent& Event, const FCCB_SuppressionConfig& Config,
	float RulesetScale)
{
	const FCCB_TacticalMechanicsFeatureConfig& TacCfg = UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics;
	if (!TacCfg.bEnableSuppression) return CurrentSuppression;
	if (!FMath::IsFinite(Event.CalculatedIntensity) || !FMath::IsFinite(RulesetScale)) return CurrentSuppression;

	const float GlobalScale = FMath::Max(TacCfg.GlobalSuppressionScale, 0.0f);
	const float MaxAccum = FMath::Clamp(Config.MaxSuppressionAccumulation, 0.0f, 1.0f);
	const float ScaledIntensity = FMath::Clamp(
		Event.CalculatedIntensity * FMath::Max(RulesetScale, 0.0f) * GlobalScale, 0.0f, MaxAccum);
	return FMath::Clamp(CurrentSuppression + ScaledIntensity, 0.0f, MaxAccum);
}

float UCCB_SuppressionComponent::DecaySuppression(float CurrentSuppression,
	float DeltaSeconds, float DecayRatePerSecond, float SecondsSinceLastApply,
	float DecayGraceSeconds)
{
	if (CurrentSuppression <= 0.0f) return 0.0f;
	if (SecondsSinceLastApply < FMath::Max(DecayGraceSeconds, 0.0f)) return CurrentSuppression;
	return FMath::Max(0.0f, CurrentSuppression
		- FMath::Max(DecayRatePerSecond, 0.0f) * FMath::Max(DeltaSeconds, 0.0f));
}

void UCCB_SuppressionComponent::ApplyNearMiss(const FCCB_SuppressionEvent& Event,
	float RulesetScale)
{
	if (!UCCB_DeveloperSettings::GetActiveConfigForWorld(GetWorld()).TacticalMechanics.bEnableSuppression) return;
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority()) return;

	// 只有真正的近失施加会刷新宽限计时；衰减步进不刷新（否则宽限窗永不结束）。
	if (UWorld* World = GetWorld())
	{
		LastApplyTimeSeconds = World->GetTimeSeconds();
	}

	SetSuppression(AccumulateSuppression(CurrentSuppression, Event, Config, RulesetScale));
	UpdateSuppressedStateTag();

	if (Owner->HasNetOwner())
	{
		ClientReceiveNearMiss(Event, RulesetScale);
	}
}

void UCCB_SuppressionComponent::ClientReceiveNearMiss_Implementation(
	const FCCB_SuppressionEvent& Event, float RulesetScale)
{
	// Listen Server 房主已在 ApplyNearMiss 中完成权威累积，禁止通过 Client RPC 二次叠加
	if (GetOwner() && GetOwner()->HasAuthority()) return;

	// 受害者客户端本地估计值：与服务器同一套累积/衰减数学，
	// 不可靠丢包只损失一次表现采样，权威值始终在服务器。
	if (UWorld* World = GetWorld())
	{
		LastApplyTimeSeconds = World->GetTimeSeconds();
	}
	SetSuppression(AccumulateSuppression(CurrentSuppression, Event, Config, RulesetScale));
}

void UCCB_SuppressionComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	const float NewValue = DecaySuppression(CurrentSuppression, DeltaTime,
		DecayRatePerSecond,
		static_cast<float>(Now - LastApplyTimeSeconds),
		DecayGraceSeconds);

	if (NewValue != CurrentSuppression)
	{
		SetSuppression(NewValue);
	}

	if (GetOwner() && GetOwner()->HasAuthority())
	{
		UpdateSuppressedStateTag();
	}

	if (CurrentSuppression <= 0.0f)
	{
		SetComponentTickEnabled(false);
	}
}

void UCCB_SuppressionComponent::SetSuppression(float NewValue)
{
	const float Clamped = FMath::Clamp(NewValue, 0.0f, 1.0f);
	if (FMath::IsNearlyEqual(Clamped, CurrentSuppression)) return;

	CurrentSuppression = Clamped;
	SetComponentTickEnabled(true);
	OnSuppressionChanged.Broadcast(CurrentSuppression, IsSuppressed());
}

void UCCB_SuppressionComponent::UpdateSuppressedStateTag()
{
	if (UCCB_StateTagsComponent* StateTags = CachedStateTags.Get())
	{
		StateTags->SetInternalStateTag(CCB_Tags::State_UnderSuppression, IsSuppressed());
	}
}
