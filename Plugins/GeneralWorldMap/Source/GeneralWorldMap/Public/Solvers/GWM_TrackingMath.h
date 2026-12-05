// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Types/GWM_TrackingData.h"
#include "Layout/Margin.h"
#include "GWM_TrackingMath.generated.h"

class APlayerController;

/**
 * 通用世界追踪纯函数数学工具库。
 * 负责 3D 世界到 2D 屏幕投影、视口边缘裁剪交点、角度换算与距离格式化。
 */
UCLASS()
class GENERALWORLDMAP_API UGWM_TrackingMath : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 将世界坐标投影并钳制在视口屏幕安全边缘内（计算 HUD 箭头布局）
	 * @param PC 本地玩家控制器
	 * @param WorldLocation 目标世界三维坐标
	 * @param EdgePadding 屏幕四边安全边距（像素）
	 * @param OutLayout 输出计算得到的屏幕绝对坐标、旋转角和渲染标志
	 * @param bOutIsClamped 输出是否发生边缘裁剪（处于屏幕外或背后）
	 * @return 是否投影成功（若 PC 为空、参数非有限值或视口无效则返回 false）
	 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|TrackingMath")
	static bool ProjectWorldToClampedScreen(
		APlayerController* PC,
		const FVector& WorldLocation,
		const FMargin& EdgePadding,
		FGWM_ArrowLayout& OutLayout,
		bool& bOutIsClamped
	);

	/**
	 * 纯数学函数：从屏幕中心向目标方向计算与矩形安全边界的交点及旋转角度
	 * @param ScreenCenter 视口中心点 (X, Y)
	 * @param ScreenTarget 投影目标屏幕点 (X, Y)
	 * @param ViewportSize 视口完整分辨率尺寸 (Width, Height)
	 * @param EdgePadding 边缘边距 (Left, Top, Right, Bottom)
	 * @param bBehindCamera 是否处于摄像机背面（若为 true 则逆转方向推至边缘）
	 * @param OutIntersection 输出交点坐标
	 * @param OutAngleDegrees 输出箭头旋转角度（0度向右，90度向下，180度向左，-90度向上）
	 * @return 是否发生边缘裁剪
	 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|TrackingMath")
	static bool CalculateScreenEdgeIntersection(
		const FVector2D& ScreenCenter,
		const FVector2D& ScreenTarget,
		const FVector2D& ViewportSize,
		const FMargin& EdgePadding,
		bool bBehindCamera,
		FVector2D& OutIntersection,
		float& OutAngleDegrees
	);

	/**
	 * 纯数学函数：从屏幕中心向指定射线方向计算与矩形安全边界的交点及旋转角度
	 * @param ScreenCenter 视口中心点 (X, Y)
	 * @param RayDir 射线方向 (+X 朝右，+Y 朝下)
	 * @param ViewportSize 视口完整分辨率尺寸 (Width, Height)
	 * @param EdgePadding 边缘边距 (Left, Top, Right, Bottom)
	 * @param OutIntersection 输出交点坐标
	 * @param OutAngleDegrees 输出箭头旋转角度（0度向右，90度向下，180度向左，-90度向上）
	 * @return 是否发生边缘裁剪（输入非法或视口无效时返回 false）
	 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|TrackingMath")
	static bool CalculateScreenEdgeIntersectionFromRay(
		const FVector2D& ScreenCenter,
		const FVector2D& RayDir,
		const FVector2D& ViewportSize,
		const FMargin& EdgePadding,
		FVector2D& OutIntersection,
		float& OutAngleDegrees
	);

	/**
	 * 格式化距离文本（例如 "450 m" 或 "1.8 km"）
	 * @param DistanceInCentimeters 空间距离（厘米）
	 * @return 本地化格式文本
	 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|TrackingMath")
	static FText FormatDistanceText(float DistanceInCentimeters);

	/**
	 * 耳切法（Ear-Clipping）多边形三角剖分算法。
	 * 支持任意凸/凹简单多边形（自适应 UV 与世界坐标尺度），生成绘制多边形面片所需的顶点索引序列。
	 * @param Vertices 2D 多边形顶点数组 (例如 UV 坐标或屏幕像素坐标)
	 * @param OutIndices 输出三角面片索引列表 (每 3 个索引构成一个三角形)
	 * @return 是否剖分成功（顶点数 >= 3、全有限值且生成至少一个三角形）
	 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|TrackingMath")
	static bool TriangulatePolygonEarClipping(const TArray<FVector2D>& Vertices, TArray<int32>& OutIndices);
};
