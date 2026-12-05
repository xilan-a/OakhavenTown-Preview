// Copyright Epic Games, Inc. All Rights Reserved.

#include "Subsystems/HB_BridgeSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "HomelandBuilderLog.h"
#include "Subsystems/LocalPlayerSubsystem.h"

namespace
{
	/** 默认无头测试库存适配器（全放行 Mock 模式，仅限自动化测试 / 无头单测世界） */
	class FHB_DefaultMockInventoryAdapter : public IHB_InventoryAdapter
	{
	public:
		virtual bool HasItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) const override
		{
			return true;
		}

		virtual bool ConsumeItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) override
		{
			return true;
		}

		virtual bool GrantItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) override
		{
			return true;
		}

		virtual bool CanAddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& Items) const override
		{
			return true;
		}

		virtual bool AddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& Items) override
		{
			return true;
		}

		virtual bool CanAffordBuildingPlacement(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) const override
		{
			if (!PC) return false;
			return true;
		}

		virtual void OnBuildingPlacementCommitted(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) override
		{
		}

		virtual void OnBuildingRemovalCommitted(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) override
		{
		}

		virtual TArray<FHB_InventoryBackpackEntry> EnumerateOwnedBuildingAssets(APlayerController* PC) const override
		{
			return TArray<FHB_InventoryBackpackEntry>();
		}

		virtual bool HasTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money) const override
		{
			return true;
		}

		virtual bool ConsumeTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money) override
		{
			return true;
		}

		virtual bool RefundTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money, float RefundRatio) override
		{
			return true;
		}

		virtual int32 GetPlayerMoney(APlayerController* PC) const override
		{
			return 99999;
		}

		virtual bool CanAffordBuildingPlacementCount(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag, int32 Quantity = 1) const override
		{
			return PC != nullptr;
		}

		virtual bool ResolveFertilizerItem(APlayerController* PC, const FGameplayTag& HeldItemTag, FGameplayTag& OutFertilizerTypeTag, int32& OutDurationDays) const override
		{
			if (!PC || !HeldItemTag.IsValid()) return false;
			OutFertilizerTypeTag = HeldItemTag;
			OutDurationDays = 3;
			return true;
		}

		virtual FDelegateHandle BindOnInventoryChanged(APlayerController* PC, const FSimpleDelegate& Callback) override
		{
			return FDelegateHandle();
		}

		virtual void UnbindOnInventoryChanged(APlayerController* PC, FDelegateHandle Handle) override
		{
		}

		virtual FDelegateHandle BindOnMoneyChanged(APlayerController* PC, const FSimpleDelegate& Callback) override
		{
			return FDelegateHandle();
		}

		virtual void UnbindOnMoneyChanged(APlayerController* PC, FDelegateHandle Handle) override
		{
		}
	};

	/** 生产环境缺失适配器时的 Fail-Closed 库存适配器（全拒绝并记录 Error） */
	class FHB_FailClosedInventoryAdapter : public IHB_InventoryAdapter
	{
	public:
		static void LogFailClosed(const TCHAR* OperationName)
		{
			UE_LOG(LogHomelandBuilder, Error,
				TEXT("[HB_BridgeRegistry] Fail-closed: no IHB_InventoryAdapter registered for operation '%s'."),
				OperationName);
		}

		virtual bool HasItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) const override
		{
			LogFailClosed(TEXT("HasItem"));
			return false;
		}

		virtual bool ConsumeItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) override
		{
			LogFailClosed(TEXT("ConsumeItem"));
			return false;
		}

		virtual bool GrantItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) override
		{
			LogFailClosed(TEXT("GrantItem"));
			return false;
		}

		virtual int32 GrantItemCount(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) override
		{
			LogFailClosed(TEXT("GrantItemCount"));
			return 0;
		}

		virtual bool CanAddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& Items) const override
		{
			LogFailClosed(TEXT("CanAddItems"));
			return false;
		}

		virtual bool AddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& Items) override
		{
			LogFailClosed(TEXT("AddItems"));
			return false;
		}

		virtual bool CanAffordBuildingPlacement(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) const override
		{
			LogFailClosed(TEXT("CanAffordBuildingPlacement"));
			return false;
		}

		virtual void OnBuildingPlacementCommitted(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) override
		{
			LogFailClosed(TEXT("OnBuildingPlacementCommitted"));
		}

		virtual bool TryCommitBuildingPlacement(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) override
		{
			LogFailClosed(TEXT("TryCommitBuildingPlacement"));
			return false;
		}

		virtual void OnBuildingRemovalCommitted(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) override
		{
			LogFailClosed(TEXT("OnBuildingRemovalCommitted"));
		}

		virtual TArray<FHB_InventoryBackpackEntry> EnumerateOwnedBuildingAssets(APlayerController* PC) const override
		{
			return TArray<FHB_InventoryBackpackEntry>();
		}

		virtual bool HasBuildingInventory(APlayerController* PC) const override
		{
			return false;
		}

		virtual bool HasTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money) const override
		{
			LogFailClosed(TEXT("HasTemplateResources"));
			return false;
		}

		virtual bool ConsumeTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money) override
		{
			LogFailClosed(TEXT("ConsumeTemplateResources"));
			return false;
		}

		virtual bool RefundTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money, float RefundRatio) override
		{
			LogFailClosed(TEXT("RefundTemplateResources"));
			return false;
		}

		virtual int32 GetPlayerMoney(APlayerController* PC) const override
		{
			LogFailClosed(TEXT("GetPlayerMoney"));
			return 0;
		}

		virtual bool CanAffordBuildingPlacementCount(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag, int32 Quantity = 1) const override
		{
			LogFailClosed(TEXT("CanAffordBuildingPlacementCount"));
			return false;
		}

		virtual bool ResolveFertilizerItem(APlayerController* PC, const FGameplayTag& HeldItemTag, FGameplayTag& OutFertilizerTypeTag, int32& OutDurationDays) const override
		{
			LogFailClosed(TEXT("ResolveFertilizerItem"));
			return false;
		}

		virtual FGameplayTag GetPlayerHeldItemTag(APlayerController* PC) const override
		{
			return FGameplayTag();
		}

		virtual FDelegateHandle BindOnInventoryChanged(APlayerController* PC, const FSimpleDelegate& Callback) override
		{
			return FDelegateHandle();
		}

		virtual void UnbindOnInventoryChanged(APlayerController* PC, FDelegateHandle Handle) override
		{
		}

		virtual FDelegateHandle BindOnMoneyChanged(APlayerController* PC, const FSimpleDelegate& Callback) override
		{
			return FDelegateHandle();
		}

		virtual void UnbindOnMoneyChanged(APlayerController* PC, FDelegateHandle Handle) override
		{
		}
	};

	/** 默认无头交互适配器 */
	class FHB_DefaultMockInteractionAdapter : public IHB_InteractionAdapter
	{
	public:
		virtual FGameplayTag GetPlayerHeldItemTag(APlayerController* PC) const override
		{
			return FGameplayTag();
		}
	};

	bool IsGameInstanceScopedContextObject(const UObject* WorldContextObject)
	{
		if (!WorldContextObject) return false;
		return Cast<UGameInstance>(WorldContextObject) != nullptr
			|| Cast<UGameInstanceSubsystem>(WorldContextObject) != nullptr
			|| Cast<ULocalPlayer>(WorldContextObject) != nullptr
			|| Cast<ULocalPlayerSubsystem>(WorldContextObject) != nullptr;
	}

	bool ShouldAllowMockInventoryFallback(const UObject* WorldContextObject)
	{
		if (GIsAutomationTesting) return true;
#if WITH_DEV_AUTOMATION_TESTS
		if (WorldContextObject)
		{
			const UWorld* World = GEngine
				? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
				: nullptr;
			if (!World) World = WorldContextObject->GetWorld();
			if (World
				&& World->GetGameInstance() == nullptr
				&& World->WorldType != EWorldType::PIE
				&& World->GetNetMode() == NM_Standalone)
			{
				return true;
			}
		}
#endif
		return false;
	}
}

TSharedPtr<IHB_InventoryAdapter> FHB_BridgeRegistry::ActiveInventoryAdapter = nullptr;
TSharedPtr<IHB_InventoryAdapter> FHB_BridgeRegistry::FallbackInventoryAdapter = MakeShared<FHB_DefaultMockInventoryAdapter>();
TSharedPtr<IHB_InventoryAdapter> FHB_BridgeRegistry::FailClosedInventoryAdapter = MakeShared<FHB_FailClosedInventoryAdapter>();

TSharedPtr<IHB_InteractionAdapter> FHB_BridgeRegistry::ActiveInteractionAdapter = nullptr;
TSharedPtr<IHB_InteractionAdapter> FHB_BridgeRegistry::FallbackInteractionAdapter = MakeShared<FHB_DefaultMockInteractionAdapter>();

void FHB_BridgeRegistry::RegisterInventoryAdapter(TSharedPtr<IHB_InventoryAdapter> Adapter, const UObject* WorldContextObject)
{
	if (WorldContextObject)
	{
		if (UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(WorldContextObject))
		{
			Bridge->SetInstanceInventoryAdapter(MoveTemp(Adapter));
			return;
		}
		if (IsGameInstanceScopedContextObject(WorldContextObject)) return;
	}
	ActiveInventoryAdapter = MoveTemp(Adapter);
}

void FHB_BridgeRegistry::UnregisterInventoryAdapter(const UObject* WorldContextObject)
{
	if (WorldContextObject)
	{
		if (UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(WorldContextObject))
		{
			Bridge->ClearInstanceInventoryAdapter();
			return;
		}
		if (IsGameInstanceScopedContextObject(WorldContextObject)) return;
	}
	ActiveInventoryAdapter = nullptr;
}

void FHB_BridgeRegistry::UnregisterInventoryAdapterIfMatches(const TSharedPtr<IHB_InventoryAdapter>& ExpectedAdapter, const UObject* WorldContextObject)
{
	if (!ExpectedAdapter.IsValid()) return;

	if (WorldContextObject)
	{
		if (UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(WorldContextObject))
		{
			Bridge->ClearInstanceInventoryAdapterIfMatches(ExpectedAdapter);
			return;
		}
		if (IsGameInstanceScopedContextObject(WorldContextObject)) return;
	}

	if (ActiveInventoryAdapter == ExpectedAdapter) ActiveInventoryAdapter = nullptr;
}

TSharedPtr<IHB_InventoryAdapter> FHB_BridgeRegistry::GetRegisteredInventoryAdapter(const UObject* WorldContextObject)
{
	if (const UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(WorldContextObject))
	{
		if (TSharedPtr<IHB_InventoryAdapter> InstanceAdapter = Bridge->GetInstanceInventoryAdapter(); InstanceAdapter.IsValid())
		{
			return InstanceAdapter;
		}
	}
	return ActiveInventoryAdapter;
}

TSharedPtr<IHB_InventoryAdapter> FHB_BridgeRegistry::GetInventoryAdapter(const UObject* WorldContextObject)
{
	if (TSharedPtr<IHB_InventoryAdapter> Registered = GetRegisteredInventoryAdapter(WorldContextObject); Registered.IsValid())
	{
		return Registered;
	}
	if (ShouldAllowMockInventoryFallback(WorldContextObject)) return FallbackInventoryAdapter;
	return FailClosedInventoryAdapter;
}

void FHB_BridgeRegistry::RegisterInteractionAdapter(TSharedPtr<IHB_InteractionAdapter> Adapter, const UObject* WorldContextObject)
{
	if (WorldContextObject)
	{
		if (UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(WorldContextObject))
		{
			Bridge->SetInstanceInteractionAdapter(MoveTemp(Adapter));
			return;
		}
		if (IsGameInstanceScopedContextObject(WorldContextObject)) return;
	}
	ActiveInteractionAdapter = MoveTemp(Adapter);
}

void FHB_BridgeRegistry::UnregisterInteractionAdapter(const UObject* WorldContextObject)
{
	if (WorldContextObject)
	{
		if (UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(WorldContextObject))
		{
			Bridge->ClearInstanceInteractionAdapter();
			return;
		}
		if (IsGameInstanceScopedContextObject(WorldContextObject)) return;
	}
	ActiveInteractionAdapter = nullptr;
}

void FHB_BridgeRegistry::UnregisterInteractionAdapterIfMatches(const TSharedPtr<IHB_InteractionAdapter>& ExpectedAdapter, const UObject* WorldContextObject)
{
	if (!ExpectedAdapter.IsValid()) return;

	if (WorldContextObject)
	{
		if (UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(WorldContextObject))
		{
			Bridge->ClearInstanceInteractionAdapterIfMatches(ExpectedAdapter);
			return;
		}
		if (IsGameInstanceScopedContextObject(WorldContextObject)) return;
	}

	if (ActiveInteractionAdapter == ExpectedAdapter) ActiveInteractionAdapter = nullptr;
}

TSharedPtr<IHB_InteractionAdapter> FHB_BridgeRegistry::GetRegisteredInteractionAdapter(const UObject* WorldContextObject)
{
	if (const UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(WorldContextObject))
	{
		if (TSharedPtr<IHB_InteractionAdapter> InstanceAdapter = Bridge->GetInstanceInteractionAdapter(); InstanceAdapter.IsValid())
		{
			return InstanceAdapter;
		}
	}
	return ActiveInteractionAdapter;
}

TSharedPtr<IHB_InteractionAdapter> FHB_BridgeRegistry::GetInteractionAdapter(const UObject* WorldContextObject)
{
	if (TSharedPtr<IHB_InteractionAdapter> Registered = GetRegisteredInteractionAdapter(WorldContextObject); Registered.IsValid())
	{
		return Registered;
	}
	return FallbackInteractionAdapter;
}

UHB_BridgeSubsystem* UHB_BridgeSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || WorldContextObject->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed)) return nullptr;

	if (const UGameInstance* DirectGI = Cast<UGameInstance>(WorldContextObject))
	{
		return DirectGI->GetSubsystem<UHB_BridgeSubsystem>();
	}
	if (const UGameInstanceSubsystem* GISub = Cast<UGameInstanceSubsystem>(WorldContextObject))
	{
		if (const UGameInstance* SubGI = GISub->GetGameInstance()) return SubGI->GetSubsystem<UHB_BridgeSubsystem>();
	}
	if (const ULocalPlayer* LP = Cast<ULocalPlayer>(WorldContextObject))
	{
		if (const UGameInstance* LPGI = LP->GetGameInstance()) return LPGI->GetSubsystem<UHB_BridgeSubsystem>();
	}
	if (const ULocalPlayerSubsystem* LPSub = Cast<ULocalPlayerSubsystem>(WorldContextObject))
	{
		if (const ULocalPlayer* LP = LPSub->GetLocalPlayer())
		{
			if (const UGameInstance* LPGI = LP->GetGameInstance()) return LPGI->GetSubsystem<UHB_BridgeSubsystem>();
		}
	}

	const UWorld* World = GEngine
		? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
		: nullptr;
	if (!World) World = WorldContextObject->GetWorld();
	if (!World) return nullptr;
	const UGameInstance* GI = World->GetGameInstance();
	if (!GI) return nullptr;
	return GI->GetSubsystem<UHB_BridgeSubsystem>();
}

void UHB_BridgeSubsystem::Deinitialize()
{
	InstanceInventoryAdapter.Reset();
	InstanceInteractionAdapter.Reset();
	ClearRuntimeConfigOverride();
	Super::Deinitialize();
}

void UHB_BridgeSubsystem::SetInstanceInventoryAdapter(TSharedPtr<IHB_InventoryAdapter> Adapter)
{
	InstanceInventoryAdapter = MoveTemp(Adapter);
}

void UHB_BridgeSubsystem::ClearInstanceInventoryAdapter()
{
	InstanceInventoryAdapter.Reset();
}

void UHB_BridgeSubsystem::ClearInstanceInventoryAdapterIfMatches(const TSharedPtr<IHB_InventoryAdapter>& ExpectedAdapter)
{
	if (ExpectedAdapter.IsValid() && InstanceInventoryAdapter == ExpectedAdapter) InstanceInventoryAdapter.Reset();
}

void UHB_BridgeSubsystem::SetInstanceInteractionAdapter(TSharedPtr<IHB_InteractionAdapter> Adapter)
{
	InstanceInteractionAdapter = MoveTemp(Adapter);
}

void UHB_BridgeSubsystem::ClearInstanceInteractionAdapter()
{
	InstanceInteractionAdapter.Reset();
}

void UHB_BridgeSubsystem::ClearInstanceInteractionAdapterIfMatches(const TSharedPtr<IHB_InteractionAdapter>& ExpectedAdapter)
{
	if (ExpectedAdapter.IsValid() && InstanceInteractionAdapter == ExpectedAdapter) InstanceInteractionAdapter.Reset();
}

TSharedPtr<IHB_InventoryAdapter> UHB_BridgeSubsystem::GetInventoryAdapter() const
{
	return FHB_BridgeRegistry::GetInventoryAdapter(this);
}

TSharedPtr<IHB_InteractionAdapter> UHB_BridgeSubsystem::GetInteractionAdapter() const
{
	return FHB_BridgeRegistry::GetInteractionAdapter(this);
}

void UHB_BridgeSubsystem::SetRuntimeConfigOverride(const UHB_ConfigDataAsset* InPresetAsset)
{
	bHasRuntimeConfigOverride = false;
	RuntimeOverrideConfigAsset = InPresetAsset;
}

void UHB_BridgeSubsystem::SetRuntimeFeatureConfigOverride(const FHB_FeatureConfig& InConfig)
{
	RuntimeOverrideConfigAsset = nullptr;
	RuntimeOverrideConfigStruct = InConfig;
	bHasRuntimeConfigOverride = true;
}

void UHB_BridgeSubsystem::ClearRuntimeConfigOverride()
{
	RuntimeOverrideConfigAsset = nullptr;
	RuntimeOverrideConfigStruct = FHB_FeatureConfig();
	bHasRuntimeConfigOverride = false;
}

const FHB_FeatureConfig* UHB_BridgeSubsystem::GetRuntimeConfigOverride() const
{
	if (bHasRuntimeConfigOverride) return &RuntimeOverrideConfigStruct;
	if (IsValid(RuntimeOverrideConfigAsset)) return &RuntimeOverrideConfigAsset->Config;
	return nullptr;
}
