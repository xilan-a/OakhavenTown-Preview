// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Data/CCB_FeelProfile.h"
#include "CCB_FeelSolver.generated.h"

/**
 * 手感与视口偏移纯函数解算器 (R21: 表现层只消费，不回写任何 gameplay 状态)
 */
UCLASS()
class CORECOMBAT_API UCCB_FeelSolver : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 计算当前帧第一人称视口模型位置与旋转偏移
	 * @param CurrentSpeed 当前角色移动速度 (cm/s)
	 * @param WalkBobTime 步态振荡时钟累计值
	 * @param LandingDipProgress 落地视口下沉进度 (0.0f ~ 1.0f)
	 * @param AdsAlpha 瞄准瞄准镜过渡进度 (0.0f = 腰射, 1.0f = 完全进入 ADS)
	 * @param ViewKickOffset 物理后坐踢动偏移
	 * @param FeelProfile 手感配置资产
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Feel")
	static FCCB_ViewModelOffsets ComputeViewModelOffsets(
		float CurrentSpeed,
		float WalkBobTime,
		float LandingDipProgress,
		float AdsAlpha,
		const FVector& ViewKickOffset,
		const UCCB_FeelProfile* FeelProfile);

	/**
	 * 判定指定发弹序号是否应当生成曳光
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Feel")
	static bool ShouldTriggerTracer(
		int32 ShotIndex,
		const FCCB_TracerVisualSettings& Settings);

	/**
	 * 校验命中停顿参数并施加 R19 铁律硬上限 (≤ 0.08s)
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Feel")
	static float GetClampedHitStopDuration(const FCCB_HitStopSettings& Settings);

	/**
	 * 判断当前表现角色是否需要触发特定视觉/音效表现
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Feel")
	static bool ShouldRenderPresentation(ECCB_PresentationRole Role, bool bFirstPersonOnly);

	/**
	 * 生成默认的手感数据资产预设
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreCombat|Feel")
	static UCCB_FeelProfile* MakeDefaultFeelProfile();
};
