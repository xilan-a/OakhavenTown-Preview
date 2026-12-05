// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Types/HB_CoreTypes.h"
#include "Types/HB_LayoutTypes.h"
#include "Types/HB_ParcelTypes.h"
#include "Types/HB_Tags.h"
#include "Engine/World.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Types/HB_SnapTypes.h"

/**
 * RAII 守卫：临时注册或注销 IHB_InventoryAdapter，退出作用域时精准还原先前已注册的适配器。
 *
 * 关键不变量 (P2-35)：
 * - 始终读取 GetRegisteredInventoryAdapter / InstanceInventoryAdapter 而非 GetInventoryAdapter()，
 *   绝不会把回退 Mock 适配器误写回全局静态槽位污染后续测试或 PIE 会话；
 * - 传入带 UGameInstance 的 WorldContextObject 时按 per-GI 隔离生效；若上下文世界已销毁则安全跳过还原。
 */
class FHB_ScopedInventoryAdapter
{
public:
	explicit FHB_ScopedInventoryAdapter(
		TSharedPtr<IHB_InventoryAdapter> NewAdapter,
		const UObject* InWorldContextObject = nullptr)
		: SavedWorldContext(InWorldContextObject)
	{
		if (const UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(InWorldContextObject))
		{
			bScopedToInstance = true;
			SavedAdapter = Bridge->GetInstanceInventoryAdapter();
		}
		else
		{
			bScopedToInstance = false;
			SavedAdapter = FHB_BridgeRegistry::GetRegisteredInventoryAdapter(InWorldContextObject);
		}

		if (NewAdapter.IsValid())
		{
			FHB_BridgeRegistry::RegisterInventoryAdapter(MoveTemp(NewAdapter), InWorldContextObject);
		}
		else
		{
			FHB_BridgeRegistry::UnregisterInventoryAdapter(InWorldContextObject);
		}
	}

	FHB_ScopedInventoryAdapter(const FHB_ScopedInventoryAdapter&) = delete;
	FHB_ScopedInventoryAdapter& operator=(const FHB_ScopedInventoryAdapter&) = delete;

	~FHB_ScopedInventoryAdapter()
	{
		const UObject* RestoreContext = nullptr;
		if (bScopedToInstance)
		{
			const UObject* ContextPtr = SavedWorldContext.Get();
			if (!ContextPtr || ContextPtr->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed)) return;
			RestoreContext = ContextPtr;
		}

		if (SavedAdapter.IsValid())
		{
			FHB_BridgeRegistry::RegisterInventoryAdapter(SavedAdapter, RestoreContext);
		}
		else
		{
			FHB_BridgeRegistry::UnregisterInventoryAdapter(RestoreContext);
		}
	}

private:
	TSharedPtr<IHB_InventoryAdapter> SavedAdapter;
	TWeakObjectPtr<const UObject> SavedWorldContext;
	bool bScopedToInstance = false;
};

/**
 * RAII 守卫：临时注册或注销 IHB_InteractionAdapter，退出作用域时精准还原先前已注册的适配器。
 */
class FHB_ScopedInteractionAdapter
{
public:
	explicit FHB_ScopedInteractionAdapter(
		TSharedPtr<IHB_InteractionAdapter> NewAdapter,
		const UObject* InWorldContextObject = nullptr)
		: SavedWorldContext(InWorldContextObject)
	{
		if (const UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(InWorldContextObject))
		{
			bScopedToInstance = true;
			SavedAdapter = Bridge->GetInstanceInteractionAdapter();
		}
		else
		{
			bScopedToInstance = false;
			SavedAdapter = FHB_BridgeRegistry::GetRegisteredInteractionAdapter(InWorldContextObject);
		}

		if (NewAdapter.IsValid())
		{
			FHB_BridgeRegistry::RegisterInteractionAdapter(MoveTemp(NewAdapter), InWorldContextObject);
		}
		else
		{
			FHB_BridgeRegistry::UnregisterInteractionAdapter(InWorldContextObject);
		}
	}

	FHB_ScopedInteractionAdapter(const FHB_ScopedInteractionAdapter&) = delete;
	FHB_ScopedInteractionAdapter& operator=(const FHB_ScopedInteractionAdapter&) = delete;

	~FHB_ScopedInteractionAdapter()
	{
		const UObject* RestoreContext = nullptr;
		if (bScopedToInstance)
		{
			const UObject* ContextPtr = SavedWorldContext.Get();
			if (!ContextPtr || ContextPtr->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed)) return;
			RestoreContext = ContextPtr;
		}

		if (SavedAdapter.IsValid())
		{
			FHB_BridgeRegistry::RegisterInteractionAdapter(SavedAdapter, RestoreContext);
		}
		else
		{
			FHB_BridgeRegistry::UnregisterInteractionAdapter(RestoreContext);
		}
	}

private:
	TSharedPtr<IHB_InteractionAdapter> SavedAdapter;
	TWeakObjectPtr<const UObject> SavedWorldContext;
	bool bScopedToInstance = false;
};

/**
 * 通用自动化测试脚手架 (HB-WP0.2)
 *
 * 为 HomelandBuilder 的单元测试与基准压测提供统一的独立无头测试世界生成、
 * 临时地皮 Actor 构造、Snap 插槽注册与批量放置物模拟接口。
 */
class FHB_TestScaffolding
{
public:
	/**
	 * 创建一个干净的独立无头单机测试世界（NM_Standalone，无 UNetDriver 与远程网络复制）。
	 * 适用于纯逻辑/空间校验/状态机单元测试；若需验证真实主客端网络复制，请使用双端 UNetDriver/PIE 夹具。
	 */
	static UWorld* CreateStandaloneTestWorld()
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
		if (!World) return nullptr;
		return World;
	}

	/**
	 * 创建独立无头测试世界的兼容入口（始终返回 NM_Standalone 无头世界，不创建 UNetDriver；
	 * NetMode 参数仅为兼容历史调用签名而保留并忽略，请优先使用 CreateStandaloneTestWorld()）。
	 */
	static UWorld* CreateTestWorld(ENetMode NetMode = NM_Standalone)
	{
		(void)NetMode;
		return CreateStandaloneTestWorld();
	}

	/** 销毁测试世界并回收资源 */
	static void DestroyTestWorld(UWorld*& InWorld)
	{
		if (!InWorld) return;
		InWorld->DestroyWorld(false);
		InWorld = nullptr;
	}

	/** 在指定世界中生成并注册一个测试 ParcelActor */
	static AParcelRuntimeActor* CreateTestParcel(
		UWorld* World,
		const FGuid& ParcelGuid = FGuid::NewGuid(),
		int32 BudgetLimit = 1000)
	{
		if (!World) return nullptr;

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AParcelRuntimeActor* ParcelActor = World->SpawnActor<AParcelRuntimeActor>(
			AParcelRuntimeActor::StaticClass(),
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			SpawnParams);

		if (!ParcelActor) return nullptr;

		FParcelDefinition Def;
		Def.ParcelId = FParcelId(ParcelGuid);
		Def.DisplayName = FText::FromString(TEXT("TestParcel"));
		Def.BudgetLimit = BudgetLimit;
		ParcelActor->SetParcelDefinition(Def);

		FParcelRuntimeState RuntimeState;
		RuntimeState.ParcelId = Def.ParcelId;
		RuntimeState.bEditable = true;
		RuntimeState.BudgetTotal = BudgetLimit;
		RuntimeState.BudgetRemaining = BudgetLimit;
		ParcelActor->SetRuntimeState(RuntimeState);

		if (UHB_ParcelRegistry* Registry = UHB_ParcelRegistry::Get(World))
		{
			Registry->RegisterParcel(ParcelActor);
		}

		return ParcelActor;
	}

	/** 构造一个具有标准朝向与 Tag 的 SnapSocket */
	static FHB_SnapSocket MakeSocket(
		const FVector& LocalOffset = FVector(0.f, 0.f, 50.f),
		const FRotator& LocalRotation = FRotator::ZeroRotator,
		const FGameplayTag& Tag = HB_Tags::Socket::Floor)
	{
		FHB_SnapSocket Socket;
		Socket.LocalOffset = LocalOffset;
		Socket.LocalRotation = LocalRotation;
		Socket.CategoryTag = Tag;
		return Socket;
	}

	/** 批量向 Parcel 注入测试放置物记录 */
	static int32 PopulateBatchObjects(
		AParcelRuntimeActor* ParcelActor,
		int32 Count,
		const FPrimaryAssetId& AssetId = FPrimaryAssetId(TEXT("BuildingAssetDefinition:TestWall")),
		float GridSpacing = 100.f)
	{
		if (!ParcelActor || Count <= 0) return 0;
		UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent();
		if (!RepComp) return 0;

		const FParcelId ParcelId = ParcelActor->GetParcelDefinition().ParcelId;
		int32 AddedCount = 0;

		for (int32 Index = 0; Index < Count; ++Index)
		{
			FPlacedObjectRecord Record;
			Record.ParcelId = ParcelId;
			Record.ObjectId = FPlacedObjectId(FGuid::NewGuid());
			Record.AssetId = AssetId;
			Record.Transform.Location = FVector((Index % 50) * GridSpacing, (Index / 50) * GridSpacing, 0.f);
			Record.Transform.Rotation = FRotator::ZeroRotator;
			Record.Transform.Scale3D = FVector::OneVector;
			Record.VariantBits = 0;

			if (RepComp->ServerAddItem(Record))
			{
				++AddedCount;
			}
		}

		return AddedCount;
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS
