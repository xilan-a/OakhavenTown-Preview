// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/C_ChoppableTreeActor.h"
#include "Subsystems/WorldSubsystem.h"
#include "C_ChoppableTreeSubsystem.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMesh;

USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FC_ChoppedTreeSaveRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree")
	int32 TreeHashSigned = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|Tree")
	int32 DaysSinceChopped = 0;
};

/**
 * 橡木港 HISM 静态森林与动态可砍伐树木/SmartObject 调度子系统（方案 C：支持多树种识别与差异化掉落）。
 *
 * 核心性能与联机架构：
 * - 1,668+ 棵多样树种（常规橡树、针叶松/云杉、苹果树、橙子树、荧光蓝柳）平时保持在 InstancedFoliageActor（HISM）内；
 * - 服务端每 0.4 秒仅将玩家与 EGA NPC 周边 PromoteRadius 内的最近若干棵树动态物化为
 *   AC_ChoppableTreeActor（带 ExampleInteraction 交互、树种专属掉落与 UE 5.9 SmartObject 槽位），
 *   离开 DemoteRadius 且满血未砍时自动退回 HISM；
 * - 隐藏/恢复 HISM 一律使用 UpdateInstanceTransform 缩放归零（绝不 RemoveInstance），
 *   确保所有端 InstanceIndex 永久稳定；
 * - 监听 UDSC 跨日广播自动驱动已砍树桩按 RegrowAfterDays 再生回森林。
 */
UCLASS()
class OAKHAVENTOWN_API UC_ChoppableTreeSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UC_ChoppableTreeSubsystem* Get(const UObject* WorldContextObject);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** 根据静态网格名称解析对应树种（方案 C：普通橡树 / 针叶松 / 苹果树 / 橙子树 / 荧光蓝柳） */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Tree")
	static EC_TreeSpecies ResolveSpeciesFromMesh(const UStaticMesh* Mesh);

	/** 供客户端与服务端本地按稳定哈希隐藏或恢复对应 HISM 实例 */
	bool SetLocalHISMInstanceHidden(uint32 TreeStableHash, bool bHide);

	/** 计算基于世界坐标量化（10 cm 网格）的跨端确定性树木哈希 */
	static uint32 ComputeStableTreeHash(const FVector& WorldLocation);

	/** 供 EGA NPC / StateTree / 蓝图主动请求：查找并按需物化距离 SearchOrigin 最近的一棵可砍伐树木 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Tree")
	AC_ChoppableTreeActor* PromoteNearestTreeForNPC(
		const FVector& SearchOrigin,
		float MaxSearchRadius = 4000.0f);

	/** 服务端主动按哈希将某棵静态树物化为可砍伐 Actor（若已物化则直接返回） */
	AC_ChoppableTreeActor* PromoteTreeByHash(uint32 TreeStableHash, bool bStartAsStump = false);

	/** 树木被砍倒时由 AC_ChoppableTreeActor 回调记录已伐状态并参与跨日再生 */
	void NotifyTreeFelled(uint32 TreeStableHash);

	/** 导出当前已伐树木记录（供存档管线持久化） */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Tree")
	void ExportChoppedTreeRecords(TArray<FC_ChoppedTreeSaveRecord>& OutRecords) const;

	/** 从存档恢复已伐树木状态（生成树桩并同步隐藏对应 HISM） */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OakhavenTown|Tree")
	void ImportChoppedTreeRecords(const TArray<FC_ChoppedTreeSaveRecord>& InRecords);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Tree")
	int32 GetIndexedTreeCount() const { return ForestTrees.Num(); }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Tree")
	int32 GetActiveDynamicTreeCount() const { return ActiveTreeActorsByHash.Num(); }

private:
	struct FC_ForestTreeEntry
	{
		uint32 TreeStableHash = 0;
		TWeakObjectPtr<UInstancedStaticMeshComponent> ISMComponent;
		TWeakObjectPtr<UStaticMesh> TreeMesh;
		EC_TreeSpecies Species = EC_TreeSpecies::Oak;
		int32 InstanceIndex = INDEX_NONE;
		FTransform OriginalWorldTransform = FTransform::Identity;
		bool bLocallyHidden = false;
		bool bChopped = false;
		int32 DaysSinceChopped = 0;
	};

	void BuildForestIndexFromWorld(UWorld& InWorld);
	bool IsChoppableTreeMesh(const UStaticMesh* Mesh) const;
	void TickProximityPromotion();
	void GatherFocalLocations(TArray<FVector>& OutFocalPoints) const;
	void HandleGlobalDayAdvanced(int32 NewDay, FName Reason, bool bIsNaturalRollover);

private:
	float PromoteRadius = 1200.0f;
	float DemoteRadius = 1800.0f;
	int32 MaxActiveStandingTrees = 28;
	int32 RegrowAfterDays = 2;
	float PromotionPollIntervalSeconds = 0.4f;

	TArray<FC_ForestTreeEntry> ForestTrees;
	TMap<uint32, int32> HashToEntryIndex;
	TMap<uint32, TWeakObjectPtr<AC_ChoppableTreeActor>> ActiveTreeActorsByHash;

	FTimerHandle PromotionTimerHandle;
	FDelegateHandle DayAdvancedHandle;
};
