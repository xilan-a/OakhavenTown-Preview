// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/Submodules/CCB_FireController.h"
#include "CCB_StressTestSwitch.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class ACCB_ShootingTargetActor;

/**
 * 压力测试交互开关 Actor：在演示关卡中一键启动/停止 32 AI 自动化射击与真实性能预算监控
 */
UCLASS(Blueprintable)
class CORECOMBATTESTS_API ACCB_StressTestSwitch : public AActor
{
	GENERATED_BODY()

public:
	ACCB_StressTestSwitch();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 控制台底座网格 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|StressTest|Components")
	TObjectPtr<UStaticMeshComponent> ConsoleBaseMesh;

	/** 交互按钮/指示网格 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|StressTest|Components")
	TObjectPtr<UStaticMeshComponent> SwitchButtonMesh;

	/** 3D 标题渲染组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|StressTest|Components")
	TObjectPtr<UTextRenderComponent> TitleTextComponent;

	/** 3D 状态及性能数据渲染组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|StressTest|Components")
	TObjectPtr<UTextRenderComponent> StatusTextComponent;

	/** 交互触发盒体 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|StressTest|Components")
	TObjectPtr<UBoxComponent> TriggerBox;

	/** 目标生成的压力机器人数量（默认 32，对应 WP6.4 性能预算） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|StressTest")
	int32 StressBotCount = 32;

	/** 生成半径（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|StressTest")
	float SpawnRadius = 1500.0f;

	/** 当前是否处于运行状态 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_IsRunning, Category = "CCB|StressTest")
	bool bIsRunning = false;

	/** 服务端最新真实压测报告文本（复制到客户端显示） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_LastReportText, Category = "CCB|StressTest")
	FString LastReportText;

	/** 切换压力测试开关状态 */
	UFUNCTION(BlueprintCallable, Category = "CCB|StressTest")
	void ToggleStressTest();

	/** 启动压力测试 */
	UFUNCTION(BlueprintCallable, Category = "CCB|StressTest")
	void StartStressTest();

	/** 停止并清理压力测试 */
	UFUNCTION(BlueprintCallable, Category = "CCB|StressTest")
	void StopStressTest();

protected:
	virtual void BeginPlay() override;

	UFUNCTION()
	void OnRep_IsRunning();

	UFUNCTION()
	void OnRep_LastReportText();

	UFUNCTION()
	void OnOverlapBegin(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

private:
	void UpdateVisualState();

	/** 生成的靶标/机器人列表 */
	UPROPERTY()
	TArray<TObjectPtr<AActor>> SpawnedBots;

	/** 每个压测机器人的真实开火控制器与预分配草稿缓冲（用于零分配稳态校验） */
	TArray<FCCB_FireController> BotFireControllers;
	TArray<double> ScratchFiredShotTimes;

	/** 压力测试时钟与计时器 */
	FTimerHandle StressSimulationTimerHandle;

	/** 执行一帧真实压力计算与开火模拟 */
	void SimulateStressFrame();

	/** 上次交互时间防抖 */
	float LastToggleTime = -10.0f;
	uint32 StressFrameCounter = 0;
};
