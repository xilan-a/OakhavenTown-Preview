// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "SGAS_TimeProvider.generated.h"

UINTERFACE(BlueprintType)
class COREGAS_API USGAS_TimeProvider : public UInterface
{
	GENERATED_BODY()
};

/**
 * 外部时间提供者接口
 * 允许外部系统（如昼夜交替系统、营业时段管理等）向 SimGAS 注入高精度时间基准。
 */
class COREGAS_API ISGAS_TimeProvider
{
	GENERATED_BODY()

public:
	/** 获取当前提供者模拟时间（秒） */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "SimGAS|时间")
	double GetSimTimeSeconds() const;
	virtual double GetSimTimeSeconds_Implementation() const { return 0.0; }
};

/**
 * 简易通用时间提供者，支持手动推进时钟，供测试、固定时钟场景或独立系统直接使用。
 */
UCLASS(BlueprintType)
class COREGAS_API USGAS_SimpleTimeProvider : public UObject, public ISGAS_TimeProvider
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|时间")
	double CurrentTimeSeconds = 0.0;

	virtual double GetSimTimeSeconds_Implementation() const override { return CurrentTimeSeconds; }
};
