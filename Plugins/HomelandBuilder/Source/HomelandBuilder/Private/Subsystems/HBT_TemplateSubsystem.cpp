// Copyright @Xilan

#include "Subsystems/HBT_TemplateSubsystem.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "HomelandBuilderLog.h"
#include "Components/HBT_OrderReplicationComponent.h"
#include "Actors/HBT_TemplateParcelActor.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Subsystems/HBT_TemplateParcelRegistry.h"

UHBT_TemplateSubsystem::UHBT_TemplateSubsystem()
{
}

UHBT_TemplateSubsystem* UHBT_TemplateSubsystem::Get(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}
	if (UWorld* World = WorldContext->GetWorld())
	{
		return World->GetSubsystem<UHBT_TemplateSubsystem>();
	}
	return nullptr;
}

bool UHBT_TemplateSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game
		|| WorldType == EWorldType::PIE
		|| WorldType == EWorldType::GamePreview;
}

void UHBT_TemplateSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// 强制 HBF 优先实例化，确保 OnDayAdvancedNative 可订阅。
	Collection.InitializeDependency(UHBF_FarmingSubsystem::StaticClass());

	if (UWorld* World = GetWorld())
	{
		if (UHBF_FarmingSubsystem* Farm = World->GetSubsystem<UHBF_FarmingSubsystem>())
		{
			HBFDelegateHandle = Farm->OnDayAdvancedNative.AddUObject(this, &UHBT_TemplateSubsystem::HandleHBFDayAdvanced);
		}
	}
}

void UHBT_TemplateSubsystem::Deinitialize()
{
	if (HBFDelegateHandle.IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			if (UHBF_FarmingSubsystem* Farm = World->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				Farm->OnDayAdvancedNative.Remove(HBFDelegateHandle);
			}
		}
		HBFDelegateHandle.Reset();
	}
	Super::Deinitialize();
}

bool UHBT_TemplateSubsystem::HasAuthority() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	const ENetMode NetMode = World->GetNetMode();
	return NetMode == NM_Standalone || NetMode == NM_DedicatedServer || NetMode == NM_ListenServer;
}

void UHBT_TemplateSubsystem::HandleHBFDayAdvanced(int32 DaysAdvanced)
{
	AdvanceDays(DaysAdvanced);
}

int32 UHBT_TemplateSubsystem::AdvanceDays(int32 Days)
{
	if (!UHB_DeveloperSettings::GetActiveConfig().TemplateConstruction.bEnableTemplateSystem) return 0;
	if (Days <= 0 || !HasAuthority())
	{
		return 0;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return 0;
	}

	int32 CompletedCount = 0;
	int32 TouchedCount = 0;

	UHBT_TemplateParcelRegistry* Registry = UHBT_TemplateParcelRegistry::Get(this);
	if (!Registry)
	{
		// 兜底：直接遍历世界 Parcel Actor。
		for (TActorIterator<AHBT_TemplateParcelActor> It(World); It; ++It)
		{
			AHBT_TemplateParcelActor* Parcel = *It;
			if (!Parcel)
			{
				continue;
			}
			UHBT_OrderReplicationComponent* Comp = Parcel->FindComponentByClass<UHBT_OrderReplicationComponent>();
			if (!Comp)
			{
				continue;
			}
			const EHBT_OrderState PrevState = Comp->GetOrder().State;
			if (Comp->ServerAdvanceDays(Days))
			{
				++TouchedCount;
				if (PrevState == EHBT_OrderState::Building && Comp->GetOrder().State == EHBT_OrderState::Completed)
				{
					++CompletedCount;
				}
			}
		}
	}
	else
	{
		const TArray<AHBT_TemplateParcelActor*> AllParcels = Registry->GetAllParcels();
		for (AHBT_TemplateParcelActor* Parcel : AllParcels)
		{
			if (!Parcel)
			{
				continue;
			}
			UHBT_OrderReplicationComponent* Comp = Parcel->FindComponentByClass<UHBT_OrderReplicationComponent>();
			if (!Comp)
			{
				continue;
			}
			const EHBT_OrderState PrevState = Comp->GetOrder().State;
			if (Comp->ServerAdvanceDays(Days))
			{
				++TouchedCount;
				if (PrevState == EHBT_OrderState::Building && Comp->GetOrder().State == EHBT_OrderState::Completed)
				{
					++CompletedCount;
				}
			}
		}
	}

	if (TouchedCount > 0)
	{
		UE_LOG(LogHomelandBuilder, Log,
			TEXT("HBT_TemplateSubsystem: AdvanceDays(%d): touched=%d completed=%d."),
			Days, TouchedCount, CompletedCount);
	}

	OnTemplatesAdvancedNative.Broadcast(Days, CompletedCount);
	return CompletedCount;
}
