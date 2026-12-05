// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "IHB_CameraProvider.generated.h"

UINTERFACE(MinimalAPI, BlueprintType)
class UHB_CameraProvider : public UInterface
{
	GENERATED_BODY()
};

/**
 * 建造会话相机的通用抽象接口。
 */
class HOMELANDBUILDER_API IHB_CameraProvider
{
	GENERATED_BODY()

public:
	/** 应用会话相机的初始参数 */
	virtual void ApplyCameraDefaults(float InArmLength, float InPitchDegrees) = 0;

	/** 设置相机旋转轴心位置（世界坐标） */
	virtual void SetPivotLocation(const FVector& InWorldLocation) = 0;

	/** 设置相机旋转偏航角（Yaw，度） */
	virtual void SetPivotYaw(float InYawDegrees) = 0;

	/** 设置相机臂长（cm） */
	virtual void SetArmLength(float InArmLength) = 0;

	/** 获取当前轴心位置 */
	virtual FVector GetPivotLocation() const = 0;

	/** 获取当前偏航角 */
	virtual float GetPivotYaw() const = 0;

	/** 获取当前臂长 */
	virtual float GetArmLength() const = 0;
};
