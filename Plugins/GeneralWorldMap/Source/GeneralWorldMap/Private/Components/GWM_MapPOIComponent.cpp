// Copyright @Xilan


#include "Components/GWM_MapPOIComponent.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Settings/GWM_MapSettings.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

UGWM_MapPOIComponent::UGWM_MapPOIComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UGWM_MapPOIComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UGWM_MapPOIComponent, StablePOIId);
}

FGuid UGWM_MapPOIComponent::GetStablePOIId() const
{
	if (StablePOIId.IsValid()) return StablePOIId;

	if (const AActor* Owner = GetOwner())
	{
		const FString CleanPath = UWorld::RemovePIEPrefix(Owner->GetPathName());

		// 单 POI 组件 Actor 保持 CleanPath 确定性哈希向后兼容；同 Actor 存在多个 POI 组件时纳入组件名避免碰撞
		TInlineComponentArray<UGWM_MapPOIComponent*> OwnerPOIs(Owner);
		if (OwnerPOIs.Num() > 1 && OwnerPOIs[0] != this) return FGuid::NewDeterministicGuid(FString::Printf(TEXT("%s.%s"), *CleanPath, *GetName()));

		return FGuid::NewDeterministicGuid(CleanPath);
	}
	return FGuid();
}

bool UGWM_MapPOIComponent::IsZoomVisible(float CurrentZoom) const
{
	if (MinVisibleZoom > 0.0f && CurrentZoom < MinVisibleZoom) return false;
	if (MaxVisibleZoom > 0.0f && CurrentZoom > MaxVisibleZoom) return false;
	return true;
}

void UGWM_MapPOIComponent::OnRep_StablePOIId()
{
	if (HasBegunPlay() || bIsRegisteredWithSubsystem)
	{
		RefreshRegistration();
	}
}

void UGWM_MapPOIComponent::RefreshRegistration()
{
	UWorld* World = GetWorld();
	if (!World) return;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!Subsystem) return;

	const FGuid CurrentId = GetStablePOIId();

	// 若之前以旧 GUID 注册过且当前 GUID 已变化，先精准注销旧 Key，避免僵尸条目残留
	if (bIsRegisteredWithSubsystem && LastRegisteredStablePOIId.IsValid() && LastRegisteredStablePOIId != CurrentId)
	{
		Subsystem->UnregisterPOIById(LastRegisteredStablePOIId, this);
		bIsRegisteredWithSubsystem = false;
		LastRegisteredStablePOIId.Invalidate();
	}

	const EGWM_POIRegisterResult RegResult = Subsystem->RegisterPOI(this);
	if (RegResult == EGWM_POIRegisterResult::Success || RegResult == EGWM_POIRegisterResult::AlreadyRegistered)
	{
		bIsRegisteredWithSubsystem = true;
		LastRegisteredStablePOIId = CurrentId;
		UpdateCachedLocation();
		UpdateDynamicTrackingTimer();
	}
	else
	{
		bIsRegisteredWithSubsystem = false;
		LastRegisteredStablePOIId.Invalidate();
		World->GetTimerManager().ClearTimer(TrackingTimerHandle);
	}
}

void UGWM_MapPOIComponent::UpdateDynamicTrackingTimer()
{
	UWorld* World = GetWorld();
	if (!World) return;

	if (!bIsRegisteredWithSubsystem || bIsStatic)
	{
		World->GetTimerManager().ClearTimer(TrackingTimerHandle);
		return;
	}

	// 动态 POI：仅在成功注册后按频率启动定时器（受全局倍率 DynamicPOIUpdateIntervalScale 缩放）
	const float BaseRate = TrackingUpdateRate > 0.0f ? TrackingUpdateRate : 0.5f;
	const float EffectiveRate = FMath::Max(0.02f, BaseRate * FMath::Max(0.1f, UGWM_MapSettings::GetActiveConfig().DynamicPOIUpdateIntervalScale));
	World->GetTimerManager().SetTimer(TrackingTimerHandle, this, &UGWM_MapPOIComponent::UpdateCachedLocation, EffectiveRate, true);
}

void UGWM_MapPOIComponent::HandleActiveConfigChanged()
{
	if (!bIsStatic && bIsRegisteredWithSubsystem)
	{
		UpdateDynamicTrackingTimer();
	}
}

void UGWM_MapPOIComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!StablePOIId.IsValid())
	{
		// 运行时生成确定性降级 ID；动态复制 Actor 在服务端确立后通过 StablePOIId 复制同步至客户端
		StablePOIId = GetStablePOIId();
		if (!StablePOIId.IsValid()) StablePOIId = FGuid::NewGuid();

		const FString OwnerName = GetOwner() ? GetOwner()->GetName() : TEXT("None");
		UE_LOG(LogTemp, Warning, TEXT("[GWM] MapPOIComponent on Actor '%s' lacks design-time StablePOIId. Generated deterministic fallback ID: %s"),
			*OwnerName, *StablePOIId.ToString(EGuidFormats::DigitsWithHyphens));
	}

	if (!ConfigChangedHandle.IsValid() && !bIsStatic)
	{
		ConfigChangedHandle = UGWM_MapSettings::OnActiveConfigChanged.AddUObject(this, &UGWM_MapPOIComponent::HandleActiveConfigChanged);
	}

	// 幂等守卫：防止重复 BeginPlay 导致重复注册
	if (bIsRegisteredWithSubsystem && LastRegisteredStablePOIId == GetStablePOIId()) return;

	RefreshRegistration();
}

void UGWM_MapPOIComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ConfigChangedHandle.IsValid())
	{
		UGWM_MapSettings::OnActiveConfigChanged.Remove(ConfigChangedHandle);
		ConfigChangedHandle.Reset();
	}

	if (UWorld* World = GetWorld())
	{
		if (bIsRegisteredWithSubsystem)
		{
			if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
			{
				if (LastRegisteredStablePOIId.IsValid())
				{
					Subsystem->UnregisterPOIById(LastRegisteredStablePOIId, this);
				}
				else
				{
					Subsystem->UnregisterPOI(this);
				}
			}
			bIsRegisteredWithSubsystem = false;
			LastRegisteredStablePOIId.Invalidate();
		}

		// 清理定时器
		World->GetTimerManager().ClearTimer(TrackingTimerHandle);
	}

	Super::EndPlay(EndPlayReason);
}

FVector UGWM_MapPOIComponent::GetWorldLocation() const
{
	return GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;
}

void UGWM_MapPOIComponent::UpdateCachedLocation()
{
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			const FVector2D NewNormalized2D = Subsystem->ConvertWorldToNormalized2D(GetWorldLocation());
			if (!NewNormalized2D.Equals(CachedNormalized2D, 1e-5f))
			{
				CachedNormalized2D = NewNormalized2D;
				Subsystem->NotifyPOILocationChanged(this);
			}
		}
	}
}

#if WITH_EDITOR
void UGWM_MapPOIComponent::PostLoad()
{
	Super::PostLoad();
	if (GetWorld() && GetWorld()->WorldType == EWorldType::Editor && !IsTemplate() && !StablePOIId.IsValid())
	{
		StablePOIId = GetStablePOIId();
		if (!StablePOIId.IsValid()) StablePOIId = FGuid::NewGuid();
	}
}

void UGWM_MapPOIComponent::OnRegister()
{
	Super::OnRegister();
	if (GetWorld() && GetWorld()->WorldType == EWorldType::Editor && !IsTemplate() && !StablePOIId.IsValid())
	{
		StablePOIId = GetStablePOIId();
		if (!StablePOIId.IsValid()) StablePOIId = FGuid::NewGuid();
	}
}

void UGWM_MapPOIComponent::PostDuplicate(bool bDuplicateForPIE)
{
	Super::PostDuplicate(bDuplicateForPIE);
	if (!bDuplicateForPIE && !IsTemplate())
	{
		StablePOIId = FGuid::NewGuid();
	}
}
#endif
