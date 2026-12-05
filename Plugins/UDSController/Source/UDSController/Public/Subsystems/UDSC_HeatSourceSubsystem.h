// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UDSC_HeatSourceSubsystem.generated.h"

class UUDSC_HeatSourceComponent;

/**
 * 空间热源世界子系统 (UUDSC_HeatSourceSubsystem)。
 * 维护当前世界中所有已注册的局部热源（如篝火、火把、壁炉），并提供按世界坐标采样局部升温增量的接口。
 * 零 GAS 依赖，与 UUDSC_HeatSourceComponent 及 UUDSC_WeatherSensorComponent 构成“天气感知 + 空间热源 + 淋雨熄灭”完整闭环。
 */
UCLASS()
class UDSCONTROLLER_API UUDSC_HeatSourceSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void RegisterSource(UUDSC_HeatSourceComponent* Source);
	void UnregisterSource(UUDSC_HeatSourceComponent* Source);

	UFUNCTION(BlueprintCallable, Category="UDSController|Temperature")
	float GetTemperatureDeltaAtLocation(const FVector& SampleLocation);

private:
	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<UUDSC_HeatSourceComponent>> HeatSources;
};
