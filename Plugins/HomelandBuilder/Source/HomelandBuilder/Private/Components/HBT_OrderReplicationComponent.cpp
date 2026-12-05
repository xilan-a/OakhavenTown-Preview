// Copyright @Xilan

#include "Components/HBT_OrderReplicationComponent.h"

#include "HomelandBuilderLog.h"
#include "Net/UnrealNetwork.h"
#include "Actors/HBT_TemplateParcelActor.h"

UHBT_OrderReplicationComponent::UHBT_OrderReplicationComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UHBT_OrderReplicationComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UHBT_OrderReplicationComponent, CurrentOrder);
}

AHBT_TemplateParcelActor* UHBT_OrderReplicationComponent::GetOwningParcel() const
{
	return Cast<AHBT_TemplateParcelActor>(GetOwner());
}

bool UHBT_OrderReplicationComponent::ServerSetOrder(const FHBT_TemplateOrder& InOrder)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("HBT_OrderRep: ServerSetOrder called without authority on '%s'."), *GetNameSafe(GetOwner()));
		return false;
	}

	if (CurrentOrder == InOrder)
	{
		return false;
	}

	CurrentOrder = InOrder;
	BroadcastChanged();
	return true;
}

bool UHBT_OrderReplicationComponent::ServerClearOrder()
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("HBT_OrderRep: ServerClearOrder called without authority on '%s'."), *GetNameSafe(GetOwner()));
		return false;
	}

	if (CurrentOrder.State == EHBT_OrderState::None && !CurrentOrder.ParcelId.IsValid()
		&& !CurrentOrder.TemplateAssetId.IsValid())
	{
		return false;
	}

	CurrentOrder = FHBT_TemplateOrder();
	BroadcastChanged();
	return true;
}

bool UHBT_OrderReplicationComponent::ServerAdvanceDays(int32 Days)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return false;
	}

	if (CurrentOrder.State != EHBT_OrderState::Building || Days <= 0)
	{
		return false;
	}

	const int32 NewDays = FMath::Max(0, CurrentOrder.DaysRemaining - Days);
	if (NewDays == CurrentOrder.DaysRemaining)
	{
		return false;
	}

	CurrentOrder.DaysRemaining = NewDays;
	if (NewDays == 0)
	{
		CurrentOrder.State = EHBT_OrderState::Completed;
	}
	BroadcastChanged();
	return true;
}

bool UHBT_OrderReplicationComponent::ServerCompleteImmediately()
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return false;
	}
	if (CurrentOrder.State != EHBT_OrderState::Building)
	{
		return false;
	}

	CurrentOrder.DaysRemaining = 0;
	CurrentOrder.State = EHBT_OrderState::Completed;
	BroadcastChanged();
	return true;
}

bool UHBT_OrderReplicationComponent::ServerSetCompletedActorId(const FGuid& InActorId)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return false;
	}
	if (CurrentOrder.CompletedActorId == InActorId)
	{
		return false;
	}
	CurrentOrder.CompletedActorId = InActorId;
	BroadcastChanged();
	return true;
}

void UHBT_OrderReplicationComponent::OnRep_Order(const FHBT_TemplateOrder& /*Previous*/)
{
	BroadcastChanged();
}

void UHBT_OrderReplicationComponent::BroadcastChanged()
{
	OnOrderChangedNative.Broadcast(this, CurrentOrder);
}
