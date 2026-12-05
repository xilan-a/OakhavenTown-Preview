// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Types/HB_CoreTypes.h"
#include "Types/HB_LayoutTypes.h"
#include "Data/HB_AssetDefinitions.h"
#include "HB_LayoutPresentationSubsystem.generated.h"

class AActor;
class AParcelRuntimeActor;
class UBuildingAssetDefinition;

UENUM(BlueprintType)
enum class EHB_PresentationType : uint8
{
	None,
	Actor,
	InstancedMesh,
	PredictedProxy
};

/**
 * 表现层实例句柄 (HB-WP3.1)
 * 记录对象在表现协调层中的呈现模式、关联 Actor/实例索引及可见性。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_PresentationHandle
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Presentation")
	FPlacedObjectId ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Presentation")
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Presentation")
	EHB_PresentationType PresentationType = EHB_PresentationType::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Presentation")
	TWeakObjectPtr<AActor> SpawnedActor = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Presentation")
	int32 InstanceIndex = INDEX_NONE;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Presentation")
	int32 Revision = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Presentation")
	bool bIsVisible = true;

	bool IsValid() const
	{
		return ObjectId.IsValid() && (SpawnedActor.IsValid() || InstanceIndex != INDEX_NONE || PresentationType == EHB_PresentationType::PredictedProxy);
	}
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FHB_OnPresentationObjectSpawned, const FPlacedObjectId&, ObjectId, AActor*, SpawnedActor);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FHB_OnPresentationObjectDespawned, const FPlacedObjectId&, ObjectId);

/**
 * 表现协调层子系统 (HB-WP3.1)
 *
 * 职责：
 * 1. 作为 Layout Snapshot 到渲染表现（Actor/ISM/HISM）的单一权威协调中枢；
 * 2. 维护 ObjectId -> FHB_PresentationHandle 映射，避免 Farm/Template 私自创建 Actor 造成表现与权威脱节；
 * 3. 支持批量重建（RebuildLayoutPresentation）、动态可见性剪裁、运行时状态单向推送到表现层。
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHB_LayoutPresentationSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UHB_LayoutPresentationSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 注册地皮及其 RuntimeActor 到表现协调层 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Presentation")
	void RegisterParcelActor(const FParcelId& ParcelId, AParcelRuntimeActor* ParcelActor);

	/** 注销地皮 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Presentation")
	void UnregisterParcelActor(const FParcelId& ParcelId);

	/** 获取地皮对应的 RuntimeActor */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Presentation")
	AParcelRuntimeActor* GetParcelActor(const FParcelId& ParcelId) const;

	/**
	 * 纯规则判定：给定资产定义，裁决其应当使用 Actor 模式还是 InstancedMesh 模式呈现。
	 * 带有可交互行为、运行时状态或 SnapProvider 的对象强制走 Actor 模式，其余纯陈设走 InstancedMesh。
	 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Presentation")
	EHB_PresentationType DeterminePresentationType(const UBuildingAssetDefinition* AssetDef) const;

	/**
	 * 批量从 Layout 快照重建表现层（用于加载存档、流送就绪或重大版本同步）
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Presentation")
	void RebuildLayoutPresentation(const FParcelId& ParcelId, const FBuildLayoutState& LayoutState);

	/**
	 * 添加单个物体的表现
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Presentation")
	FHB_PresentationHandle ApplyObjectAdded(const FPlacedObjectRecord& Record, const UBuildingAssetDefinition* AssetDef = nullptr);

	/**
	 * 更新单个物体的表现（Transform、变体、运行时状态）
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Presentation")
	bool ApplyObjectUpdated(const FPlacedObjectRecord& Record);

	/**
	 * 移除单个物体的表现
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Presentation")
	bool ApplyObjectRemoved(const FPlacedObjectId& ObjectId);

	/** 当 HISM RemoveAtSwap 导致尾元素实例下标变化时，同步更新追踪句柄的 InstanceIndex。 */
	void NotifyInstanceIndexChanged(const FPlacedObjectId& ObjectId, int32 NewInstanceIndex);

	/**
	 * 设置指定物体的可见性
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Presentation")
	bool SetObjectVisibility(const FPlacedObjectId& ObjectId, bool bVisible);

	/**
	 * 设置指定物体的可见性并直接更新世界变换（消除拾起移动确认时的渲染闪烁）
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Presentation")
	bool SetObjectTransformAndVisibility(const FPlacedObjectId& ObjectId, const FTransform& NewWorldTransform, bool bVisible);

	/**
	 * 查找指定物体的表现句柄
	 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Presentation")
	FHB_PresentationHandle FindHandle(const FPlacedObjectId& ObjectId) const;

	/**
	 * 获取当前追踪的所有表现物体数量
	 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Presentation")
	int32 GetTrackedObjectCount() const { return TrackedHandles.Num(); }

	/**
	 * 清空所有表现状态
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Presentation")
	void ResetAllPresentation();

	UPROPERTY(BlueprintAssignable, Category="HomelandBuilder|Presentation")
	FHB_OnPresentationObjectSpawned OnObjectSpawned;

	UPROPERTY(BlueprintAssignable, Category="HomelandBuilder|Presentation")
	FHB_OnPresentationObjectDespawned OnObjectDespawned;

private:
	UPROPERTY(Transient)
	TMap<FGuid, TWeakObjectPtr<AParcelRuntimeActor>> RegisteredParcels;

	UPROPERTY(Transient)
	TMap<FGuid, FHB_PresentationHandle> TrackedHandles;
};
