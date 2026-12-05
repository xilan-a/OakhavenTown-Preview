// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Utils/CGAS_ShowcaseTypes.h"
#include "CGAS_ShowcaseZoneRigs.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class ASGAS_NPCPawn;

/** 展区快速传送门 */
UCLASS()
class COREGASLEVEL_API ACGAS_ShowcaseTeleporter : public AActor
{
	GENERATED_BODY()

public:
	ACGAS_ShowcaseTeleporter();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Teleport")
	ECGAS_ShowcaseZone TargetZone = ECGAS_ShowcaseZone::Zone0_CentralHub;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Teleport")
	FVector DestinationLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Teleport")
	FRotator DestinationRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Teleport")
	FText GateLabel;

	/** 更新传送门标签并刷新 3D 展示文本（解决 SpawnActor 后赋 GateLabel 不刷新的缺陷） */
	void SetGateLabel(const FText& InLabel);

	void TeleportActor(AActor* ActorToTeleport);

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UFUNCTION()
	void OnOverlapBegin(UPrimitiveComponent* OverlappedComp, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UPROPERTY(VisibleAnywhere, Category = "Showcase|Components")
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> PadMesh;

	UPROPERTY(VisibleAnywhere, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> PillarMesh;

	UPROPERTY(VisibleAnywhere, Category = "Showcase|Components")
	TObjectPtr<UTextRenderComponent> LabelTextComp;

	UPROPERTY(VisibleAnywhere, Category = "Showcase|Components")
	TObjectPtr<UBoxComponent> TriggerBox;
};

/** 3D 巨型遥测展示墙 (Zone 0 全局巡检报告墙 / Zone 7 压测大屏) */
UCLASS()
class COREGASLEVEL_API ACGAS_ShowcaseTelemetryWall : public AActor
{
	GENERATED_BODY()

public:
	ACGAS_ShowcaseTelemetryWall();

	UPROPERTY(ReplicatedUsing = OnRep_WallTitle, EditAnywhere, BlueprintReadWrite, Category = "Showcase|Wall")
	FText WallTitle;

	void SetWallContent(const FString& InText, FLinearColor Color = FLinearColor::White);
	void SetWallTitle(const FText& InTitle);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UFUNCTION()
	void OnRep_WallTitle();

	UFUNCTION()
	void OnRep_WallContent();

	void ApplyWallTitleVisual();
	void ApplyWallContentVisual();

	UPROPERTY(ReplicatedUsing = OnRep_WallContent)
	FString ReplicatedWallContent;

	UPROPERTY(ReplicatedUsing = OnRep_WallContent)
	FLinearColor ReplicatedWallColor = FLinearColor::White;

	UPROPERTY(VisibleAnywhere, Category = "Showcase|Components")
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> WallBackboard;

	UPROPERTY(VisibleAnywhere, Category = "Showcase|Components")
	TObjectPtr<UTextRenderComponent> TitleComp;

	UPROPERTY(VisibleAnywhere, Category = "Showcase|Components")
	TObjectPtr<UTextRenderComponent> ContentComp;

private:
	bool bTitleWidgetInitialized = false;
	bool bContentWidgetInitialized = false;
};

/** Zone 3 射线防作弊升降阻挡墙 */
UCLASS()
class COREGASLEVEL_API ACGAS_ShowcaseBlockerWall : public AActor
{
	GENERATED_BODY()

public:
	ACGAS_ShowcaseBlockerWall();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_IsRaised, Category = "Showcase|Blocker")
	bool bIsRaised = true;

	UFUNCTION()
	void OnRep_IsRaised();

	void SetRaised(bool bInRaised);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, Category = "Showcase|Components")
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> WallMesh;
};

/** Zone 7 高并发压测装置台 (管理最多 2,000 NPC 阵列并支持 Tick 迭代中混沌注销测试) */
UCLASS()
class COREGASLEVEL_API ACGAS_ShowcaseCrowdRig : public AActor
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxCrowdCount = 2000;

	ACGAS_ShowcaseCrowdRig();

	/** 批量生成压测 NPC 阵列（强制安全上限 [1, 2000]） */
	int32 SpawnCrowd(int32 Count, float Spacing = 150.f);

	/** 清理所有压测生成的 NPC */
	int32 ClearCrowd();

	/** 执行混沌测试：在 Tick 迭代回调过程中真实注销 20% 的 NPC 并清理失效弱指针 */
	void TriggerMidIterationUnregisterChaosTest();

	int32 GetSpawnedCount() const;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<AActor>> SpawnedCrowd;
};
