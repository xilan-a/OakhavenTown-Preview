// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/C_MineableRockActor.h"
#include "Engine/EngineTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "C_MineableRockSubsystem.generated.h"

class UInstancedStaticMeshComponent;
class ULevel;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FC_MinedRockSaveRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Mining")
	int32 RockHashSigned = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Mining")
	int32 DaysSinceMined = 0;
};

/**
 * 橡木港原生静态岩石与水晶簇动态采矿调度子系统。
 *
 * 与 UC_ChoppableTreeSubsystem 对称架构，全面接管三类原生关卡岩石：
 * 1. 独立 AStaticMeshActor 岩石/岩群（如 SM_Rock_01~04、SM_Rock_Cluster_01/02）；
 * 2. 蓝图岩群内的各个独立子 UStaticMeshComponent（如 BP_Rock_Cluster_01/02 内的岩基与每根水晶柱），
 *    物化/隐藏时仅隐藏单个子组件（bPropagateToChildren=false），绝不误隐藏同蓝图内其他组件；
 * 3. HISM/ISM 岩石实例（以缩放归零 + 沉底隐藏，绝不 RemoveInstance，保持跨端 InstanceIndex 稳定）。
 *
 * 同时监听 FWorldDelegates::LevelAddedToWorld，确保 Rocks / Props 等流式子关卡异步加载后立即补索引；
 * 按表面边缘距离（扣除包围盒半径）判定 PromoteRadius/DemoteRadius，完整保留原生网格、覆写材质与变换。
 */
UCLASS()
class OAKHAVENTOWN_API UC_MineableRockSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UC_MineableRockSubsystem* Get(const UObject* WorldContextObject);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Mining")
	static EC_RockResourceType ResolveResourceTypeFromMesh(const UStaticMesh* Mesh);

	static uint32 ComputeStableRockHash(const FVector& WorldLocation);
	static uint32 ComputeStableComponentRockHash(const FVector& WorldLocation, FName ComponentName, FName MeshName);

	/** 重新扫描当前世界已加载关卡中的原生岩石/水晶子组件与 HISM 实例（增量补齐，不重置已开采状态） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Mining")
	void RefreshRockIndexFromWorld();

	bool SetLocalSourceRockHidden(uint32 RockStableHash, bool bHide);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Mining")
	AC_MineableRockActor* PromoteNearestRockForNPC(
		const FVector& SearchOrigin,
		float MaxSearchRadius = 3500.0f);

	AC_MineableRockActor* PromoteRockByHash(uint32 RockStableHash, bool bStartDepleted = false);

	void NotifyRockDepleted(uint32 RockStableHash);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Mining")
	void ExportMinedRockRecords(TArray<FC_MinedRockSaveRecord>& OutRecords) const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Mining")
	void ImportMinedRockRecords(const TArray<FC_MinedRockSaveRecord>& InRecords);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Mining")
	int32 GetIndexedRockCount() const { return WorldRocks.Num(); }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Mining")
	int32 GetActiveDynamicRockCount() const { return ActiveRockActorsByHash.Num(); }

	void GetIndexedRockHashes(TArray<uint32>& OutHashes) const;

private:
	enum class EC_WorldRockSourceKind : uint8
	{
		StaticMeshComponent,
		InstancedMesh
	};

	struct FC_WorldRockEntry
	{
		uint32 RockStableHash = 0;
		EC_WorldRockSourceKind SourceKind = EC_WorldRockSourceKind::StaticMeshComponent;
		TWeakObjectPtr<UStaticMeshComponent> SourceMeshComponent;
		TWeakObjectPtr<UInstancedStaticMeshComponent> SourceISMComponent;
		int32 InstanceIndex = INDEX_NONE;
		TWeakObjectPtr<UStaticMesh> RockMesh;
		TArray<TWeakObjectPtr<UMaterialInterface>> OverrideMaterials;
		FTransform OriginalWorldTransform = FTransform::Identity;
		FVector BoundsCenterWorld = FVector::ZeroVector;
		float BoundsRadiusXY = 0.0f;
		EC_RockResourceType ResourceType = EC_RockResourceType::Stone;
		ECollisionEnabled::Type OriginalCollisionEnabled = ECollisionEnabled::QueryAndPhysics;
		bool bOriginalHiddenInGame = false;
		bool bOriginalVisible = true;
		bool bLocallyHidden = false;
		bool bDepleted = false;
		int32 DaysSinceDepleted = 0;
	};

	void BuildRockIndexFromWorld(UWorld& InWorld);
	int32 IndexActorsForRocks(const TArray<AActor*>& Actors, const TArray<FVector>& PlacedMineableLocations);
	bool IsExcludedSourceActor(const AActor* Actor) const;
	bool IsMineableRockMesh(const UStaticMesh* Mesh) const;
	bool EvaluateRockSizeAndBounds(
		const UStaticMesh* Mesh,
		const FTransform& WorldTransform,
		const UStaticMeshComponent* OptionalComp,
		FVector& OutBoundsCenterWorld,
		float& OutBoundsRadiusXY) const;
	void EnsurePromotionTimerStarted(UWorld& InWorld);
	void TickProximityPromotion();
	void GatherFocalLocations(TArray<FVector>& OutFocalPoints) const;
	void HandleLevelAddedToWorld(ULevel* InLevel, UWorld* InWorld);
	void HandleGlobalDayAdvanced(int32 NewDay, FName Reason, bool bIsNaturalRollover);

private:
	float PromoteRadius = 1200.0f;
	float DemoteRadius = 1850.0f;
	int32 MaxActiveStandingRocks = 32;
	int32 RegrowAfterDays = 2;
	float PromotionPollIntervalSeconds = 0.5f;

	TArray<FC_WorldRockEntry> WorldRocks;
	TMap<uint32, int32> HashToEntryIndex;
	TMap<uint32, TWeakObjectPtr<AC_MineableRockActor>> ActiveRockActorsByHash;
	TSet<TWeakObjectPtr<const UStaticMeshComponent>> IndexedMeshComponents;
	TSet<TWeakObjectPtr<const UInstancedStaticMeshComponent>> IndexedISMComponents;

	FTimerHandle PromotionTimerHandle;
	FDelegateHandle DayAdvancedHandle;
	FDelegateHandle LevelAddedHandle;
};
