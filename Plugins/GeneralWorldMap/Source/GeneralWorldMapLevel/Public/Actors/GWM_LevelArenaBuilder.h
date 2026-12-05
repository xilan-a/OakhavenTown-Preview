// Copyright @Xilan. Showcase Level & QA Testbed 8-Zone Procedural Arena Builder.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Engine/StaticMeshActor.h"
#include "GameplayTagContainer.h"
#include "Actors/GWM_RegionUnlockVolume.h"
#include "Actors/GWM_LevelTestActors.h"
#include "GWM_LevelArenaBuilder.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UTextRenderComponent;
class UBoxComponent;
class UGWM_MapPOIComponent;
class UGWM_MapPlayerProxyComponent;
class AGWM_LevelInteractPedestal;
class AGWM_LevelTeleportPillar;
class AGWM_LevelPatrolMerchant;
class AGWM_LevelTargetDummy;
class AGWM_LevelLatentFloor;
class AGWM_MapBakeBounds;

/** 展区静态块初始配置单包复制结构体 (COND_InitialOnly) */
USTRUCT()
struct GENERALWORLDMAPLEVEL_API FGWM_LevelBlockRepSetup
{
	GENERATED_BODY()

	UPROPERTY()
	FVector BlockScale = FVector(1.0f, 1.0f, 1.0f);

	UPROPERTY()
	FLinearColor BlockColor = FLinearColor(0.30f, 0.36f, 0.44f, 1.0f);

	UPROPERTY()
	bool bUseCylinderMesh = false;

	UPROPERTY()
	bool bEnableCollision = true;

	UPROPERTY()
	FString LabelString;

	UPROPERTY()
	FVector LabelOffset = FVector(0.0f, 0.0f, 20.0f);

	UPROPERTY()
	FRotator LabelRotation = FRotator::ZeroRotator;

	UPROPERTY()
	float LabelWorldSize = 26.0f;

	UPROPERTY()
	FColor LabelColor = FColor(255, 230, 100, 255);

	UPROPERTY()
	bool bHasRepSetup = false;
};

/** 展区 POI 实体初始配置单包复制结构体 (COND_InitialOnly) */
USTRUCT()
struct GENERALWORLDMAPLEVEL_API FGWM_LevelPOIRepSetup
{
	GENERATED_BODY()

	UPROPERTY(meta = (Categories = "Map.POI"))
	FGameplayTag POIType;

	UPROPERTY(meta = (Categories = "Map.Region"))
	FGameplayTag RegionTag;

	UPROPERTY()
	FText POIName;

	UPROPERTY()
	int32 DisplayPriority = 0;

	UPROPERTY()
	bool bCanFastTravel = false;

	UPROPERTY()
	bool bShowWhenUnrevealed = false;

	UPROPERTY()
	float ArrivalRadius = 500.0f;

	UPROPERTY()
	FVector VisualScale = FVector(1.0f, 1.0f, 1.0f);

	UPROPERTY()
	FLinearColor VisualColor = FLinearColor::White;

	UPROPERTY()
	bool bUseCylinderMesh = false;

	UPROPERTY()
	FGuid StablePOIId;

	UPROPERTY()
	float MinVisibleZoom = 0.0f;

	UPROPERTY()
	float MaxVisibleZoom = 0.0f;

	UPROPERTY()
	bool bHasRepSetup = false;
};

/** 展区区域解锁体初始配置单包复制结构体 (COND_InitialOnly) */
USTRUCT()
struct GENERALWORLDMAPLEVEL_API FGWM_LevelUnlockVolumeRepSetup
{
	GENERATED_BODY()

	UPROPERTY()
	FVector VolumeExtent = FVector(400.0f, 400.0f, 200.0f);

	UPROPERTY()
	FLinearColor BorderColor = FLinearColor(0.20f, 0.85f, 1.00f, 1.0f);

	UPROPERTY()
	FString LabelString;

	UPROPERTY()
	bool bHasRepSetup = false;
};

/** 展区模拟队友运行时外观状态复制结构体 */
USTRUCT()
struct GENERALWORLDMAPLEVEL_API FGWM_LevelRemoteBotRepVisuals
{
	GENERATED_BODY()

	UPROPERTY()
	FLinearColor BotVisualColor = FLinearColor(0.10f, 0.75f, 0.95f, 1.0f);

	UPROPERTY()
	FString BotStatusText;

	UPROPERTY()
	bool bHasRepVisuals = false;
};

/** 展区 3D 指示看板初始配置单包复制结构体 (COND_InitialOnly) */
USTRUCT()
struct GENERALWORLDMAPLEVEL_API FGWM_LevelSignboardRepSetup
{
	GENERATED_BODY()

	UPROPERTY()
	FText TitleText;

	UPROPERTY()
	FText SubtitleText;

	UPROPERTY()
	FText StepsText;

	UPROPERTY()
	FText ResultsText;

	UPROPERTY()
	FLinearColor AccentColor = FLinearColor::White;

	UPROPERTY()
	bool bHasRepSetup = false;
};

/**
 * 展区通用可复制静态网格体块 Actor。
 * 构造期即将 StaticMeshComponent 设为 Movable 并以 COND_InitialOnly 单包复制配置，BeginPlay 后休眠省流。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelBlockActor : public AStaticMeshActor
{
	GENERATED_BODY()

public:
	AGWM_LevelBlockActor(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> OptionalLabel;

	UPROPERTY(ReplicatedUsing = OnRep_BlockSetup)
	FGWM_LevelBlockRepSetup RepSetup;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Block")
	FVector BlockScale = FVector(1.0f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Block")
	FLinearColor BlockColor = FLinearColor(0.30f, 0.36f, 0.44f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Block")
	bool bUseCylinderMesh = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Block")
	bool bEnableCollision = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Block")
	FString LabelString;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Block")
	FVector LabelOffset = FVector(0.0f, 0.0f, 20.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Block")
	FRotator LabelRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Block")
	float LabelWorldSize = 26.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Block")
	FColor LabelColor = FColor(255, 230, 100, 255);

	UFUNCTION()
	void OnRep_BlockSetup();

	void SetupBlock(const FVector& InScale, const FLinearColor& InColor, bool bInCylinder, bool bInEnableCollision);
	void SetupBlockLabel(const FString& InText, const FVector& InOffset, const FRotator& InRotation, float InWorldSize, const FColor& InColor);

protected:
	UPROPERTY()
	TObjectPtr<UStaticMesh> CubeMeshAsset;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CylinderMeshAsset;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BasicShapeMaterialAsset;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CachedBlockMID;
};

/**
 * 展区通用 POI 实体 Actor。
 * 包含基础网格体、发光高程/地点标牌文字、以及 UGWM_MapPOIComponent。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelPOIActor : public AActor
{
	GENERATED_BODY()

public:
	AGWM_LevelPOIActor(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> MeshComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> NameLabel;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapSystem")
	TObjectPtr<UGWM_MapPOIComponent> POIComponent;

	UPROPERTY(ReplicatedUsing = OnRep_Setup)
	FGWM_LevelPOIRepSetup RepSetup;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI", meta = (Categories = "Map.POI"))
	FGameplayTag POIType;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI", meta = (Categories = "Map.Region"))
	FGameplayTag RegionTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	FText POIName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	int32 DisplayPriority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	bool bCanFastTravel = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	bool bShowWhenUnrevealed = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	float ArrivalRadius = 500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Visual")
	FVector VisualScale = FVector(1.0f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Visual")
	FLinearColor VisualColor = FLinearColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Visual")
	bool bUseCylinderMesh = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|POI")
	FGuid StablePOIId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Zoom")
	float MinVisibleZoom = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Zoom")
	float MaxVisibleZoom = 0.0f;

	UFUNCTION()
	void OnRep_Setup();

	void SetupPOI(
		const FGameplayTag& InPOIType,
		const FText& InName,
		const FGameplayTag& InRegionTag = FGameplayTag(),
		int32 InDisplayPriority = 0,
		bool bInCanFastTravel = false,
		bool bInShowWhenUnrevealed = false,
		float InArrivalRadius = 500.0f,
		float InMinVisibleZoom = 0.0f,
		float InMaxVisibleZoom = 0.0f,
		const FGuid& InStablePOIId = FGuid());

	void SetZoomRange(float InMinVisibleZoom, float InMaxVisibleZoom);

	void SetVisualMesh(UStaticMesh* InMesh, const FVector& InScale = FVector(1.0f, 1.0f, 1.0f), const FLinearColor& InColor = FLinearColor::White);
	void SetVisualColor(const FLinearColor& InColor);

protected:
	void ApplySetupToVisualsAndPOI();

	UPROPERTY()
	TObjectPtr<UStaticMesh> CubeMeshAsset;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CylinderMeshAsset;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BasicShapeMaterialAsset;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CachedVisualMID;

	bool bAppliedInitialSetup = false;
};

/**
 * 展区专用区域解锁触发体。
 * 派生自 AGWM_RegionUnlockVolume，显式取消 ATriggerBase 的默认隐藏标记，并同步底盘光圈、文字标牌与碰撞盒范围。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelRegionUnlockVolume : public AGWM_RegionUnlockVolume
{
	GENERATED_BODY()

public:
	AGWM_LevelRegionUnlockVolume();

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void SetupRegionConfig(const FGameplayTag& InRegionTag, bool bInOnlyPlayer = true, bool bInDestroyOnUnlock = true)
	{
		RegionToUnlock = InRegionTag;
		bOnlyPlayerCanUnlock = bInOnlyPlayer;
		bDestroyOnUnlock = bInDestroyOnUnlock;
	}

	void SetupVolumeVisuals(const FVector& InExtent, const FLinearColor& InBorderColor, const FString& InLabel);

	void SetVolumeExtent(const FVector& InExtent);
	void SetBorderColor(const FLinearColor& InColor);
	void SetVolumeLabelText(const FString& InLabel);

	UFUNCTION()
	void OnRep_VolumeSetup();

	UPROPERTY(ReplicatedUsing = OnRep_VolumeSetup)
	FGWM_LevelUnlockVolumeRepSetup RepSetup;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Region")
	FVector VolumeExtent = FVector(400.0f, 400.0f, 200.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Region")
	FLinearColor BorderColor = FLinearColor(0.20f, 0.85f, 1.00f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Region")
	FString LabelString;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BorderIndicatorMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> VolumeLabel;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BasicShapeMaterialAsset;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CachedBorderMID;
};

/**
 * 展区 3 战争迷雾非玩家测试假人 Pawn。
 * 自带根组件、圆柱体网格与头顶中文标牌并支持联机同步，但无 PlayerState，用于直观验证 bOnlyPlayerCanUnlock 过滤机制。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelZone3DummyPawn : public APawn
{
	GENERATED_BODY()

public:
	AGWM_LevelZone3DummyPawn(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> MeshComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> NameLabel;

protected:
	UPROPERTY()
	TObjectPtr<UMaterialInterface> BasicShapeMaterialAsset;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CachedBodyMID;
};

/**
 * 展区模拟远端队友机器人 Pawn。
 * 自带 UGWM_MapPlayerProxyComponent，服务端执行平滑 8 字形巡航，客户端基于网络包执行 60+ FPS 外推平滑，并支持展区 7 存档位置快照与还原验证。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelRemoteBotPawn : public APawn
{
	GENERATED_BODY()

public:
	AGWM_LevelRemoteBotPawn(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaTime) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PostNetReceiveLocationAndRotation() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> MeshComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> NameLabel;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapSystem")
	TObjectPtr<UGWM_MapPlayerProxyComponent> PlayerProxyComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	FName BotPersistentId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	FVector CenterLocation = FVector(0.0f, -6500.0f, 100.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	float AmplitudeX = 1200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	float AmplitudeY = 800.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	float MovementFrequency = 0.5f;

	UPROPERTY(ReplicatedUsing = OnRep_BotVisuals)
	FGWM_LevelRemoteBotRepVisuals RepVisuals;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	FLinearColor BotVisualColor = FLinearColor(0.10f, 0.75f, 0.95f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bot")
	FString BotStatusText;

	UFUNCTION()
	void OnRep_BotVisuals();

	/** 展区 7 存档快照接口：记录当前相位与坐标并生成金色 3D 信标 */
	void SaveSnapshot();

	/** 展区 7 污染偏移接口：将机器人瞬移至 8 字形反相位侧并切换醒目橙红态 */
	void ApplyDirtyOffset();

	/** 展区 7 读档还原接口：将机器人精准拉回存档金色信标位置与相位并恢复青色态 */
	bool RestoreSnapshot();

	bool HasSavedSnapshot() const { return bHasSavedSnapshot; }
	FVector GetSavedSnapshotLocation() const { return SavedLocation; }

	float RunningTime = 0.0f;

protected:
	UPROPERTY()
	TObjectPtr<UMaterialInterface> BasicShapeMaterialAsset;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CachedBodyMID;

private:
	bool bHasSavedSnapshot = false;
	float SavedRunningTime = 0.0f;
	FVector SavedLocation = FVector::ZeroVector;
	FRotator SavedRotation = FRotator::ZeroRotator;

	UPROPERTY(Transient)
	TObjectPtr<AGWM_LevelBlockActor> SavedBeaconActor;

	bool bHasReceivedNetTransform = false;
	double LastNetReceiveTime = 0.0;
	FVector NetTargetLocation = FVector::ZeroVector;
	FRotator NetTargetRotation = FRotator::ZeroRotator;
	FVector NetEstimatedVelocity = FVector::ZeroVector;
	FVector SmoothedClientLocation = FVector::ZeroVector;
	FRotator SmoothedClientRotation = FRotator::ZeroRotator;
};

/**
 * 展区专用 3D 指示看板 Actor。
 * 包含暗色板面底座、立柱、边框与多段富文本渲染器（展区标题、副标题、操作步骤、预期结果）。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelSignboard : public AActor
{
	GENERATED_BODY()

public:
	AGWM_LevelSignboard(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BaseMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PillarMeshLeft;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PillarMeshRight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BackboardMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> FrameMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> TitleLabel;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> SubtitleLabel;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> StepsLabel;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> ResultsLabel;

	UPROPERTY(ReplicatedUsing = OnRep_Setup)
	FGWM_LevelSignboardRepSetup RepSetup;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Signboard")
	FText TitleText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Signboard")
	FText SubtitleText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Signboard")
	FText StepsText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Signboard")
	FText ResultsText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Signboard")
	FLinearColor AccentColor = FLinearColor::White;

	UFUNCTION()
	void OnRep_Setup();

	void SetupSignboard(
		const FText& InTitle,
		const FText& InSubtitle,
		const FText& InSteps,
		const FText& InResults,
		const FLinearColor& InAccentColor);

protected:
	UPROPERTY()
	TObjectPtr<UMaterialInterface> BasicShapeMaterialAsset;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CachedFrameMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CachedBackboardMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CachedSupportMID;
};

/**
 * GWM 演示关卡 8 大展区一键程序化构建器。
 * 支持编辑器细节面板按钮 (CallInEditor) 与运行时 BeginPlay 自动生成。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelArenaBuilder : public AActor
{
	GENERATED_BODY()

public:
	AGWM_LevelArenaBuilder(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;

	/** 一键在场景中生成全部 8 大展区 (Zones 0 ~ 7) 与全局环境 */
	UFUNCTION(CallInEditor, Category = "GWM|Level")
	void BuildShowcaseArena();

	/** 清理场景中由构建器生成的全部展区 Actor */
	UFUNCTION(CallInEditor, Category = "GWM|Level")
	void ClearShowcaseArena();

	/** 确保场景具备完备的太阳平行光、天空大气、天光与指数高度雾（解决 PIE 启动全黑，DedicatedServer 自动跳过） */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "GWM|Level")
	void EnsureArenaLighting();

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GWM|Level")
	bool bAutoBuildOnBeginPlay = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GWM|Level")
	bool bSpawnDirectionalLighting = true;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GWM|Level")
	TArray<TObjectPtr<AActor>> SpawnedArenaActors;

protected:
	void ResolveExistingArenaActors();
	void RestorePreSavedArenaVisuals();

	// 各展区构建分支
	void BuildZone0_CommandHub();
	void BuildZone1_POIElevation();
	void BuildZone2_ClusteringStress();
	void BuildZone3_FogOfWar();
	void BuildZone4_QuestAndConcave();
	void BuildZone5_TrackingAndFSM();
	void BuildZone6_FastTravelAndWP();
	void BuildZone7_MultiplayerAndSave();
	void BuildGlobalEnvironment();

	// 辅助生成通用实体方法
	AActor* SpawnStaticBlock(
		const FVector& Location,
		const FVector& Scale,
		const FLinearColor& Color,
		const FName& Tag = NAME_None,
		const FName& Subfolder = NAME_None,
		const FRotator& Rotation = FRotator::ZeroRotator,
		bool bCylinder = false);

	AGWM_LevelBlockActor* SpawnLabeledBlock(
		const FVector& Location,
		const FVector& Scale,
		const FLinearColor& Color,
		const FString& LabelText,
		const FVector& LabelOffset,
		const FRotator& LabelRotation,
		float LabelWorldSize,
		const FColor& LabelColor,
		const FName& Tag = NAME_None,
		const FName& Subfolder = NAME_None,
		const FRotator& Rotation = FRotator::ZeroRotator,
		bool bCylinder = false);

	AGWM_LevelSignboard* SpawnSignboard(
		const FVector& Location,
		const FRotator& Rotation,
		const FText& Title,
		const FText& Subtitle,
		const FText& Steps,
		const FText& Results,
		const FLinearColor& AccentColor,
		const FName& Subfolder = NAME_None);

	AGWM_LevelInteractPedestal* SpawnPedestal(
		const FVector& Location,
		const FText& Title,
		const FText& Instructions,
		float Yaw = 0.0f,
		const FName& Subfolder = NAME_None,
		EGWM_PedestalActionType ActionType = EGWM_PedestalActionType::OpenControlCenter);

	AGWM_LevelTeleportPillar* SpawnTeleportPillar(
		const FVector& Location,
		const FVector& DestLocation,
		float DestYaw,
		const FText& DisplayName,
		const FName& Subfolder = NAME_None);

	AGWM_LevelPOIActor* SpawnPOIActor(
		const FVector& Location,
		const FGameplayTag& POIType,
		const FText& LocationName,
		const FGameplayTag& RegionTag = FGameplayTag(),
		int32 DisplayPriority = 0,
		bool bCanFastTravel = false,
		bool bShowWhenUnrevealed = false,
		float ArrivalRadius = 500.0f,
		const FLinearColor& Color = FLinearColor::White,
		const FName& Subfolder = NAME_None,
		const FVector& Scale = FVector(1.0f, 1.0f, 1.0f),
		bool bCylinder = false,
		const FGuid& InStablePOIId = FGuid(),
		float MinVisibleZoom = 0.0f,
		float MaxVisibleZoom = 0.0f);

	AGWM_LevelRegionUnlockVolume* SpawnUnlockVolume(
		const FVector& Location,
		const FVector& Extent,
		const FGameplayTag& RegionTag,
		bool bOnlyPlayerCanUnlock,
		bool bDestroyOnUnlock,
		const FLinearColor& BorderColor,
		const FName& Subfolder = NAME_None);

	void RegisterSpawnedActor(AActor* Actor, const FName& Subfolder = NAME_None);

	UPROPERTY()
	TObjectPtr<UStaticMesh> CubeMesh;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CylinderMesh;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BasicShapeMat;

	void LoadSharedMeshesAndMaterials();
};
