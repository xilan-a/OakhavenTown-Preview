// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CCB_ProvingGroundsBuilder.generated.h"

class ACCB_ExhibitionZoneActor;
class ACCB_ProvingGroundsManager;
class UTextRenderComponent;

/**
 * 演示与 QA 验证关卡程序化几何与展区全量装配器 (纯 C++ 驱动，无蓝图依赖)
 */
UCLASS(Blueprintable)
class CORECOMBATLEVEL_API ACCB_ProvingGroundsBuilder : public AActor
{
	GENERATED_BODY()

public:
	ACCB_ProvingGroundsBuilder();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 是否在游戏启动时自动生成并装配全场设施与展区看板 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Builder")
	bool bAutoBuildOnBeginPlay = true;

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Builder")
	void BuildProvingGrounds();

	/** 确保方向光、天光、天空大气与指数高度雾处于启用、Movable 与可见状态 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Builder")
	void EnsureLightingAndEnvironment(bool bSpawnIfMissing = true);

	/** 确保基础光照、地面墙体与 PlayerStart 已就绪（供 GameMode::FindPlayerStart 在 BeginPlay 前安全调用） */
	UFUNCTION(BlueprintCallable, Category = "Builder")
	void EnsureFloorAndPlayerStarts();

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Builder")
	bool bFloorAndStartsBuilt = false;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Builder")
	bool bHasBuilt = false;

private:
	void BuildFloorAndWalls();
	void BuildLab5Signs();
	void SpawnPlayerStarts();
	void SpawnExhibitionZones();
	void SpawnInteractiveTestActors();
	void SpawnTestDummies();
	/** 延迟配色洗涤：覆盖客户端后到达的复制 Actor（幂等，仅处理默认灰材质组件）。 */
	void TickColorWash();
	void TrackSpawnedActor(AActor* Actor);
	void CleanupPreviouslySpawnedActors();

	UStaticMeshComponent* CreateFloorTile(const FVector& Location, const FVector& Scale, const FString& DebugName);
	UStaticMeshComponent* CreateWallSegment(const FVector& Location, const FRotator& Rotation, const FVector& Scale, const FString& DebugName);
	UTextRenderComponent* CreateTextSign(const FVector& Location, const FRotator& Rotation, const FText& Text, float WorldSize, const FColor& TextColor, const FString& DebugName);


	UPROPERTY()
	TObjectPtr<UStaticMesh> BasicCubeMesh = nullptr;

	UPROPERTY()
	TObjectPtr<UStaticMesh> BasicCylinderMesh = nullptr;

	/** 记录由本 Builder 生成的 Actor（随关卡序列化，防止 CallInEditor 后重新进入 PIE 重复生成） */
	UPROPERTY(VisibleInstanceOnly, Category = "Builder")
	TArray<TWeakObjectPtr<AActor>> SpawnedActors;

	FTimerHandle ColorWashTimer;
	int32 ColorWashPassesRemaining = 0;
};
