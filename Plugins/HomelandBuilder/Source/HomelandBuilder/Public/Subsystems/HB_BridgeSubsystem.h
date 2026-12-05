// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Ports/IHB_InventoryAdapter.h"
#include "Ports/IHB_InteractionAdapter.h"
#include "Settings/HB_ConfigDataAsset.h"
#include "HB_BridgeSubsystem.generated.h"

/**
 * 适配器注册总线与 Multi-PIE 隔离中心。
 * 优先按 WorldContextObject 读写对应 UGameInstance 上的实例适配器；无实例覆盖时回退全局适配器；
 * 生产环境缺失适配器时默认 Fail-Closed，自动化测试或无头单测世界回退至默认 Mock 适配器。
 */
class HOMELANDBUILDER_API FHB_BridgeRegistry
{
public:
	static void RegisterInventoryAdapter(TSharedPtr<IHB_InventoryAdapter> Adapter, const UObject* WorldContextObject = nullptr);
	static void UnregisterInventoryAdapter(const UObject* WorldContextObject = nullptr);
	static void UnregisterInventoryAdapterIfMatches(const TSharedPtr<IHB_InventoryAdapter>& ExpectedAdapter, const UObject* WorldContextObject = nullptr);
	static TSharedPtr<IHB_InventoryAdapter> GetInventoryAdapter(const UObject* WorldContextObject = nullptr);
	static TSharedPtr<IHB_InventoryAdapter> GetRegisteredInventoryAdapter(const UObject* WorldContextObject = nullptr);

	static void RegisterInteractionAdapter(TSharedPtr<IHB_InteractionAdapter> Adapter, const UObject* WorldContextObject = nullptr);
	static void UnregisterInteractionAdapter(const UObject* WorldContextObject = nullptr);
	static void UnregisterInteractionAdapterIfMatches(const TSharedPtr<IHB_InteractionAdapter>& ExpectedAdapter, const UObject* WorldContextObject = nullptr);
	static TSharedPtr<IHB_InteractionAdapter> GetInteractionAdapter(const UObject* WorldContextObject = nullptr);
	static TSharedPtr<IHB_InteractionAdapter> GetRegisteredInteractionAdapter(const UObject* WorldContextObject = nullptr);

private:
	static TSharedPtr<IHB_InventoryAdapter> ActiveInventoryAdapter;
	static TSharedPtr<IHB_InventoryAdapter> FallbackInventoryAdapter;
	static TSharedPtr<IHB_InventoryAdapter> FailClosedInventoryAdapter;

	static TSharedPtr<IHB_InteractionAdapter> ActiveInteractionAdapter;
	static TSharedPtr<IHB_InteractionAdapter> FallbackInteractionAdapter;
};

/**
 * GameInstance 层级的 Bridge 服务子系统，承载 per-UGameInstance 适配器与运行时配置覆盖（Multi-PIE 隔离）。
 */
UCLASS()
class HOMELANDBUILDER_API UHB_BridgeSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UHB_BridgeSubsystem* Get(const UObject* WorldContextObject);

	virtual void Deinitialize() override;

	void SetInstanceInventoryAdapter(TSharedPtr<IHB_InventoryAdapter> Adapter);
	void ClearInstanceInventoryAdapter();
	void ClearInstanceInventoryAdapterIfMatches(const TSharedPtr<IHB_InventoryAdapter>& ExpectedAdapter);
	TSharedPtr<IHB_InventoryAdapter> GetInstanceInventoryAdapter() const { return InstanceInventoryAdapter; }

	void SetInstanceInteractionAdapter(TSharedPtr<IHB_InteractionAdapter> Adapter);
	void ClearInstanceInteractionAdapter();
	void ClearInstanceInteractionAdapterIfMatches(const TSharedPtr<IHB_InteractionAdapter>& ExpectedAdapter);
	TSharedPtr<IHB_InteractionAdapter> GetInstanceInteractionAdapter() const { return InstanceInteractionAdapter; }

	TSharedPtr<IHB_InventoryAdapter> GetInventoryAdapter() const;
	TSharedPtr<IHB_InteractionAdapter> GetInteractionAdapter() const;

	void SetRuntimeConfigOverride(const UHB_ConfigDataAsset* InPresetAsset);
	void SetRuntimeFeatureConfigOverride(const FHB_FeatureConfig& InConfig);
	void ClearRuntimeConfigOverride();
	const FHB_FeatureConfig* GetRuntimeConfigOverride() const;

private:
	TSharedPtr<IHB_InventoryAdapter> InstanceInventoryAdapter;
	TSharedPtr<IHB_InteractionAdapter> InstanceInteractionAdapter;

	UPROPERTY(Transient)
	TObjectPtr<const UHB_ConfigDataAsset> RuntimeOverrideConfigAsset = nullptr;

	FHB_FeatureConfig RuntimeOverrideConfigStruct;
	bool bHasRuntimeConfigOverride = false;
};
