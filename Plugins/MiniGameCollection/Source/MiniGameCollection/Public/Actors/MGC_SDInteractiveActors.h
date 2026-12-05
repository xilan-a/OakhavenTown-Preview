// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Types/MGC_SDTypes.h"
#include "MGC_SDInteractiveActors.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;
class USceneComponent;
class UActorComponent;

/**
 * 任务点：Cube 占位 + 顶部 TextRender「任务 N」，长按完成（EIT_Hold）。
 * 服务端权威：OnInteract 回调门卫 (bIsLocal || !HasAuthority()) 直接丢弃本地/非权威调用，
 * 解析交互者席位后广播 OnStationCompleted 给 GameMode（由其桥接规则层任务 id 并校验）。
 */
UCLASS(Blueprintable)
class MINIGAMECOLLECTION_API AMGC_SDTaskStation : public AActor
{
	GENERATED_BODY()

public:
	AMGC_SDTaskStation();

	virtual void PostInitializeComponents() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 场景任务点号（复制；GameMode 生成时赋 0..N-1，客户端 OnRep 刷新牌匾） */
	UPROPERTY(ReplicatedUsing = OnRep_TaskInfo, BlueprintReadOnly, Category = "MGC|SD")
	int32 TaskId = INDEX_NONE;

	/** 长按完成所需秒数（复制；两端读条一致） */
	UPROPERTY(ReplicatedUsing = OnRep_TaskInfo, BlueprintReadOnly, Category = "MGC|SD", meta = (ClampMin = "0.5"))
	float HoldSeconds = 2.5f;

	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDStationCompleted OnStationCompleted;

	/** 赋任务点号并刷新顶牌文字与长按时长（GameMode 生成后调用；客户端经 OnRep_TaskInfo 同步） */
	void SetTaskId(int32 InTaskId);

protected:
	virtual void BeginPlay() override;

	UFUNCTION()
	void HandleInteract(UActorComponent* Interactor, USceneComponent* Interactable, bool bIsLocal);

	/** TaskId/HoldSeconds 复制到达（各端）：刷新牌匾文字与读条时长 */
	UFUNCTION()
	void OnRep_TaskInfo();

	void RefreshLabelText();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<UStaticMeshComponent> StationMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<UTextRenderComponent> TaskLabel;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TEnumAsByte<ECollisionChannel> InteractionTraceChannel = ECC_Visibility;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<USceneComponent> Interaction;
};

/**
 * 尸体：倒地半截胶囊（圆柱躺放）占位，点按「报告尸体」（EIT_Press）。
 * GameMode 在击杀坐标生成并赋 VictimSeat，会议开始时统一销毁。
 */
UCLASS(Blueprintable)
class MINIGAMECOLLECTION_API AMGC_SDCorpseActor : public AActor
{
	GENERATED_BODY()

public:
	AMGC_SDCorpseActor();

	virtual void PostInitializeComponents() override;

	/** 受害者席位（GameMode 生成时赋值） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	int32 VictimSeat = INDEX_NONE;

	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDCorpseReported OnCorpseReported;

protected:
	virtual void BeginPlay() override;

	UFUNCTION()
	void HandleInteract(UActorComponent* Interactor, USceneComponent* Interactable, bool bIsLocal);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<UStaticMeshComponent> CorpseMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TEnumAsByte<ECollisionChannel> InteractionTraceChannel = ECC_Visibility;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<USceneComponent> Interaction;
};

/**
 * 紧急按钮：中心小圆柱 + 底座占位，点按「召开紧急会议」（EIT_Press）。
 * 每人可用次数由 GameMode 计量（Config.EmergencyButtonUsesPerPlayer），用尽拒绝。
 */
UCLASS(Blueprintable)
class MINIGAMECOLLECTION_API AMGC_SDEmergencyButton : public AActor
{
	GENERATED_BODY()

public:
	AMGC_SDEmergencyButton();

	virtual void PostInitializeComponents() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDEmergencyPressed OnEmergencyButtonPressed;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void HandleInteract(UActorComponent* Interactor, USceneComponent* Interactable, bool bIsLocal);

	void EnsureStatusDelegatesBound();

	UFUNCTION()
	void HandleStatusPhaseChanged(EMGC_SDPhase NewPhase);

	UFUNCTION()
	void HandleStatusTaskProgressChanged(int32 Progress, int32 Total);

	UFUNCTION()
	void HandleStatusVotesCastChanged(int32 VotesCast);

	void RefreshStatusText();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<UStaticMeshComponent> BaseMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<UStaticMeshComponent> ButtonMesh;

	/** 中央状态牌：TASKS x/y 常驻 + Voting 期投票进度行 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<UTextRenderComponent> StatusText;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TEnumAsByte<ECollisionChannel> InteractionTraceChannel = ECC_Visibility;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<USceneComponent> Interaction;

	bool bStatusDelegatesBound = false;
};

/**
 * 反应堆站：暗红 Cube 占位，长按「修复反应堆」（EIT_Hold 2.5s）。
 * 破坏进行中由存活船员长按修复（规则层 FixSabotage 校验阶段/身份/状态）。
 */
UCLASS(Blueprintable)
class MINIGAMECOLLECTION_API AMGC_SDReactorStation : public AActor
{
	GENERATED_BODY()

public:
	AMGC_SDReactorStation();

	virtual void PostInitializeComponents() override;

	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDReactorFixAttempted OnReactorFixAttempted;

protected:
	virtual void BeginPlay() override;

	UFUNCTION()
	void HandleInteract(UActorComponent* Interactor, USceneComponent* Interactable, bool bIsLocal);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<UStaticMeshComponent> ReactorMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TEnumAsByte<ECollisionChannel> InteractionTraceChannel = ECC_Visibility;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|SD")
	TObjectPtr<USceneComponent> Interaction;
};
