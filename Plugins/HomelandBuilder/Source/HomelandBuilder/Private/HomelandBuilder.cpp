// Copyright Epic Games, Inc. All Rights Reserved.

#include "HomelandBuilder.h"

#include "Actors/HB_ParcelRuntimeActor.h"
#include "Actors/HBT_TemplateParcelActor.h"
#include "Components/HBT_OrderReplicationComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HomelandBuilderLog.h"
#include "Modules/ModuleManager.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Subsystems/HBT_TemplateParcelRegistry.h"

#define LOCTEXT_NAMESPACE "FHB_Module"

static FAutoConsoleCommand GCmdHBDumpLayout(
	TEXT("hb.dump_layout"),
	TEXT("Dump HomelandBuilder layout objects for all registered parcels (HB-WP4)."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		UE_LOG(LogHomelandBuilder, Display, TEXT("=== HB Dump Layout ==="));
		if (!GEngine) return;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (UWorld* World = Context.World())
			{
				if (UHB_ParcelRegistry* Registry = UHB_ParcelRegistry::Get(World))
				{
					TArray<AParcelRuntimeActor*> Parcels = Registry->GetAllParcels();
					UE_LOG(LogHomelandBuilder, Display, TEXT("World: %s, Parcels: %d"), *World->GetName(), Parcels.Num());
					for (AParcelRuntimeActor* Parcel : Parcels)
					{
						if (!Parcel) continue;
						const FBuildLayoutState State = Parcel->GetLayoutState();
						UE_LOG(LogHomelandBuilder, Display, TEXT("  Parcel: %s, Revision: %d, Objects: %d"),
							*State.ParcelId.Value.ToString(), State.Revision, State.PlacedObjects.Num());
					}
				}
			}
		}
	})
);

static FAutoConsoleCommand GCmdHBDumpSnap(
	TEXT("hb.dump_snap"),
	TEXT("Dump HomelandBuilder snap registry providers and sockets (HB-WP4)."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		UE_LOG(LogHomelandBuilder, Display, TEXT("=== HB Dump Snap Registry ==="));
		if (!GEngine) return;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (UWorld* World = Context.World())
			{
				if (UHB_SnapRegistry* Registry = World->GetSubsystem<UHB_SnapRegistry>())
				{
					UE_LOG(LogHomelandBuilder, Display, TEXT("World: %s, Providers: %d"), *World->GetName(), Registry->GetProviderCount());
				}
			}
		}
	})
);

static FAutoConsoleCommand GCmdHBDumpOrders(
	TEXT("hb.dump_orders"),
	TEXT("Dump HomelandBuilder template orders for all parcels (HB-WP4)."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		UE_LOG(LogHomelandBuilder, Display, TEXT("=== HB Dump Template Orders ==="));
		if (!GEngine) return;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (UWorld* World = Context.World())
			{
				if (UHBT_TemplateParcelRegistry* Registry = UHBT_TemplateParcelRegistry::Get(World))
				{
					TArray<AHBT_TemplateParcelActor*> Parcels = Registry->GetAllParcels();
					UE_LOG(LogHomelandBuilder, Display, TEXT("World: %s, Template Parcels: %d"), *World->GetName(), Parcels.Num());
					for (AHBT_TemplateParcelActor* Parcel : Parcels)
					{
						if (!Parcel) continue;
						if (UHBT_OrderReplicationComponent* OrderComp = Parcel->FindComponentByClass<UHBT_OrderReplicationComponent>())
						{
							const FHBT_TemplateOrder Order = OrderComp->GetOrder();
							UE_LOG(LogHomelandBuilder, Display, TEXT("  Parcel: %s, State: %d, DaysRem: %d, OrderId: %s"),
								*Order.ParcelId.Value.ToString(), static_cast<int32>(Order.State), Order.DaysRemaining, *Order.OrderId.ToString());
						}
					}
				}
			}
		}
	})
);

void FHB_Module::StartupModule()
{
}

void FHB_Module::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FHB_Module, HomelandBuilder)
