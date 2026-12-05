// Copyright @Xilan

#include "SaveGame/HBT_SaveGame.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HomelandBuilderLog.h"
#include "Kismet/GameplayStatics.h"
#include "Components/HBT_OrderReplicationComponent.h"
#include "Actors/HBT_TemplateParcelActor.h"
#include "Subsystems/HBT_TemplateParcelRegistry.h"

UHBT_SaveGame::UHBT_SaveGame()
{
	SaveVersion = LatestSaveVersion;
}

void UHBT_SaveGame::ResetOrders()
{
	Orders.Reset();
}

int32 UHBT_SaveGame::FindOrderEntryIndex(const FParcelId& ParcelId) const
{
	for (int32 i = 0; i < Orders.Num(); ++i)
	{
		if (Orders[i].ParcelId.Value == ParcelId.Value)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

bool UHBT_SaveGame::FindOrderEntry(FParcelId ParcelId, FHBT_OrderSaveEntry& OutEntry) const
{
	const int32 Index = FindOrderEntryIndex(ParcelId);
	if (Index == INDEX_NONE)
	{
		return false;
	}
	OutEntry = Orders[Index];
	return true;
}

bool UHBT_SaveGame::RemoveOrderEntry(FParcelId ParcelId)
{
	const int32 Index = FindOrderEntryIndex(ParcelId);
	if (Index == INDEX_NONE)
	{
		return false;
	}
	Orders.RemoveAt(Index);
	return true;
}

bool UHBT_SaveGame::CaptureFromParcel(AHBT_TemplateParcelActor* Parcel)
{
	if (!Parcel)
	{
		return false;
	}
	UHBT_OrderReplicationComponent* OrderComp = Parcel->FindComponentByClass<UHBT_OrderReplicationComponent>();
	if (!OrderComp)
	{
		return false;
	}

	const FParcelId ParcelId = Parcel->GetParcelDefinition().ParcelId;
	const FHBT_TemplateOrder& CurrentOrder = OrderComp->GetOrder();

	const int32 Existing = FindOrderEntryIndex(ParcelId);

	if (!CurrentOrder.IsActive())
	{
		// 没有 active order：从存档表里清掉对应条目（如果存在）。
		if (Existing != INDEX_NONE)
		{
			Orders.RemoveAt(Existing);
		}
		return true;
	}

	FHBT_OrderSaveEntry Entry;
	Entry.ParcelId = ParcelId;
	Entry.Order = CurrentOrder;

	if (Existing == INDEX_NONE)
	{
		Orders.Add(Entry);
	}
	else
	{
		Orders[Existing] = Entry;
	}
	return true;
}

bool UHBT_SaveGame::ApplyToParcel(AHBT_TemplateParcelActor* Parcel) const
{
	if (!Parcel || !Parcel->HasAuthority()) return false;
	UHBT_OrderReplicationComponent* OrderComp = Parcel->FindComponentByClass<UHBT_OrderReplicationComponent>();
	if (!OrderComp) return false;

	const FParcelId ParcelId = Parcel->GetParcelDefinition().ParcelId;
	FHBT_OrderSaveEntry Entry;
	if (FindOrderEntry(ParcelId, Entry))
	{
		FHBT_TemplateOrder SanitizedOrder = Entry.Order;
		if (!SanitizedOrder.ParcelId.IsValid())
		{
			SanitizedOrder.ParcelId = ParcelId;
		}
		SanitizedOrder.DaysTotal = FMath::Max(0, SanitizedOrder.DaysTotal);
		SanitizedOrder.DaysRemaining = FMath::Max(0, SanitizedOrder.DaysRemaining);
		if (SanitizedOrder.DaysTotal < SanitizedOrder.DaysRemaining)
		{
			SanitizedOrder.DaysTotal = SanitizedOrder.DaysRemaining;
		}
		if (SanitizedOrder.State == EHBT_OrderState::Building && SanitizedOrder.DaysRemaining == 0)
		{
			SanitizedOrder.State = EHBT_OrderState::Completed;
		}
		SanitizedOrder.PaidMoney = FMath::Max(0, SanitizedOrder.PaidMoney);
		SanitizedOrder.PaidResources.RemoveAll([](const FHBT_ResourceRequirement& Req)
		{
			return !Req.ItemTag.IsValid() || Req.Count <= 0;
		});

		const bool bChanged = OrderComp->ServerSetOrder(SanitizedOrder);
		return bChanged || OrderComp->GetOrder() == SanitizedOrder;
	}
	else
	{
		const bool bChanged = OrderComp->ServerClearOrder();
		return bChanged || !OrderComp->HasActiveOrder();
	}
}

UWorld* UHBT_SaveGame::ResolveWorld(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	if (UWorld* DirectWorld = Cast<UWorld>(const_cast<UObject*>(WorldContextObject))) return DirectWorld;
	if (GEngine) return GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	return WorldContextObject->GetWorld();
}

int32 UHBT_SaveGame::CaptureFromWorld(const UObject* WorldContextObject)
{
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World)
	{
		return 0;
	}
	if (World->GetNetMode() == NM_Client)
	{
		return 0;
	}

	Orders.Reset();

	int32 Captured = 0;
	if (UHBT_TemplateParcelRegistry* Registry = UHBT_TemplateParcelRegistry::Get(WorldContextObject))
	{
		const TArray<AHBT_TemplateParcelActor*> AllParcels = Registry->GetAllParcels();
		for (AHBT_TemplateParcelActor* Parcel : AllParcels)
		{
			if (CaptureFromParcel(Parcel))
			{
				++Captured;
			}
		}
	}
	return Captured;
}

int32 UHBT_SaveGame::ApplyToWorld(const UObject* WorldContextObject) const
{
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World)
	{
		return 0;
	}
	if (World->GetNetMode() == NM_Client)
	{
		return 0;
	}

	int32 Applied = 0;
	if (UHBT_TemplateParcelRegistry* Registry = UHBT_TemplateParcelRegistry::Get(WorldContextObject))
	{
		const TArray<AHBT_TemplateParcelActor*> AllParcels = Registry->GetAllParcels();
		for (AHBT_TemplateParcelActor* Parcel : AllParcels)
		{
			if (ApplyToParcel(Parcel))
			{
				++Applied;
			}
		}
	}
	return Applied;
}

bool UHBT_SaveGame::SaveToSlot(const FString& SlotName, int32 UserIndex)
{
	if (SlotName.IsEmpty()) return false;
	SaveVersion = LatestSaveVersion;
	return UGameplayStatics::SaveGameToSlot(this, SlotName, UserIndex);
}

UHBT_SaveGame* UHBT_SaveGame::LoadFromSlot(const FString& SlotName, int32 UserIndex, bool bCreateIfMissing)
{
	if (!SlotName.IsEmpty() && UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
	{
		UHBT_SaveGame* Loaded = Cast<UHBT_SaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, UserIndex));
		// 版本比本构建新 → 当作没有存档。与 HB_SaveGame / HBF_SaveGame 保持一致，
		// 避免用旧代码解释新数据后再覆盖回去，把玩家的订单数据写坏。
		if (Loaded && Loaded->SaveVersion > LatestSaveVersion)
		{
			UE_LOG(LogHomelandBuilder, Warning,
				TEXT("HBT_SaveGame: slot '%s' has version %d which is newer than the supported version %d; ignoring it."),
				*SlotName, Loaded->SaveVersion, LatestSaveVersion);
			Loaded = nullptr;
		}
		if (Loaded) return Loaded;
	}
	if (!bCreateIfMissing) return nullptr;
	return Cast<UHBT_SaveGame>(UGameplayStatics::CreateSaveGameObject(UHBT_SaveGame::StaticClass()));
}

bool UHBT_SaveGame::SaveWorldTemplatesToSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex)
{
	if (SlotName.IsEmpty()) return false;
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return false;
	UHBT_TemplateParcelRegistry* Registry = UHBT_TemplateParcelRegistry::Get(WorldContextObject);
	if (!Registry) return false;

	UHBT_SaveGame* Save = Cast<UHBT_SaveGame>(UGameplayStatics::CreateSaveGameObject(UHBT_SaveGame::StaticClass()));
	if (!IsValid(Save)) return false;

	const TArray<AHBT_TemplateParcelActor*> AllParcels = Registry->GetAllParcels();
	const int32 CapturedCount = Save->CaptureFromWorld(WorldContextObject);
	if (AllParcels.Num() > 0 && CapturedCount == 0) return false;

	return Save->SaveToSlot(SlotName, UserIndex);
}

int32 UHBT_SaveGame::LoadWorldTemplatesFromSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex)
{
	UHBT_SaveGame* Save = LoadFromSlot(SlotName, UserIndex, /*bCreateIfMissing*/ false);
	if (!Save)
	{
		return 0;
	}
	return Save->ApplyToWorld(WorldContextObject);
}
