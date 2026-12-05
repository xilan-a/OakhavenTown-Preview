// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Components/ActorComponent.h"
#include "CCB_RecoilSpreadVisualizer.generated.h"

/**
 * 单发后坐力多随机种子包络点
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_RecoilBandPoint
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visualizer")
	int32 ShotIndex = 0;

	/** 多个种子下的后坐中心均值 (Pitch, Yaw) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visualizer")
	FVector2D MeanOffset = FVector2D::ZeroVector;

	/** 包络下界 (最小 Pitch, 最小 Yaw) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visualizer")
	FVector2D MinBound = FVector2D::ZeroVector;

	/** 包络上界 (最大 Pitch, 最大 Yaw) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visualizer")
	FVector2D MaxBound = FVector2D::ZeroVector;
};

/**
 * 散布锥在指定距离的投影样本
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_SpreadProjectionSample
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visualizer")
	float DistanceMeters = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visualizer")
	float HalfConeAngleDegrees = 0.0f;

	/** 目标平面上的投影半径 (厘米) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visualizer")
	float ProjectedRadiusCm = 0.0f;
};

/**
 * 后坐力与散布可视化纯计算库 (R10/R11)
 */
UCLASS()
class CORECOMBATTESTS_API UCCB_RecoilSpreadVisualizer : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 生成包含多组随机种子的后坐力“随机幅度带”
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Visualization")
	static TArray<FCCB_RecoilBandPoint> GenerateRecoilEnvelopeBand(
		float BasePitch,
		float BaseYaw,
		float RandomPitch,
		float RandomYaw,
		int32 ShotCount,
		const TArray<int32>& Seeds);

	/**
	 * 计算散布锥在指定距离的物理投影半径 (厘米)
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Visualization")
	static FCCB_SpreadProjectionSample ComputeSpreadProjection(float HalfAngleDeg, float DistanceMeters);

	/**
	 * 生成单一种子下的连发后坐轨迹点列 (用于逐点对账)
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Visualization")
	static TArray<FVector2D> GenerateSingleTrajectory(
		float BasePitch,
		float BaseYaw,
		float RandomPitch,
		float RandomYaw,
		int32 ShotCount,
		int32 Seed);

	/**
	 * 将轨迹数据导出为 JSON 字符串
	 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Visualization")
	static FString ExportTrajectoryToJson(const TArray<FVector2D>& Points);
};

/**
 * 游戏内后坐与散布调试叠层组件 (由 ccb.debug.recoilspread 控制)
 */
UCLASS(ClassGroup = (CCB), meta = (BlueprintSpawnableComponent))
class CORECOMBATTESTS_API UCCB_RecoilSpreadDebugVisualizer : public UActorComponent
{
	GENERATED_BODY()

public:
	UCCB_RecoilSpreadDebugVisualizer();

	/** 是否启用了游戏内调试叠层 */
	UFUNCTION(BlueprintPure, Category = "CCB|Debug")
	static bool IsOverlayEnabled();

	/** 记录实战开火落点（受 ccb.debug.recoilspread 开关门控并采用定长环形上限） */
	UFUNCTION(BlueprintCallable, Category = "CCB|Debug")
	void RecordLiveShot(const FVector2D& RecoilOffset, const FVector& WorldHitPoint);

	/** 清空记录 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Debug")
	void ClearLiveShots();

	/** 获取当前会话记录的后坐点列 */
	UFUNCTION(BlueprintPure, Category = "CCB|Debug")
	TArray<FVector2D> GetRecordedOffsets() const { return RecordedOffsets; }

	/** 获取首发落点 */
	UFUNCTION(BlueprintPure, Category = "CCB|Debug")
	FVector2D GetFirstShotOffset() const { return RecordedOffsets.Num() > 0 ? RecordedOffsets[0] : FVector2D::ZeroVector; }

	/** 最大环形记录容量，防止长时间运行内存无界增长 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Debug", meta = (ClampMin = "1", ClampMax = "4096"))
	int32 MaxRecordedShots = 256;

private:
	UPROPERTY()
	TArray<FVector2D> RecordedOffsets;

	UPROPERTY()
	TArray<FVector> RecordedHitPoints;

	int32 RingWriteCursor = 0;
};
