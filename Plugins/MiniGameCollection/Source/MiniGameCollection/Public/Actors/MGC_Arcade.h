// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MGC_Arcade.generated.h"

class UStaticMeshComponent;
class USphereComponent;
class USceneComponent;
class UActorComponent;
class AGameModeBase;

/**
 * 小游戏街机（大厅入口）：可行走大厅内交互后 ServerTravel 进入目标小游戏关卡。
 * 携带 MGCStart=1（到达后自动开局）与 MGCPlayers=N（大厅当前玩家数，凑齐即开局）。
 * 菜单模式（C_MenuGameMode，无 Pawn）下不可交互，仅作为场景陈设。
 *
 * 通过反射桥接可选的 ExampleInteraction 组件（零编译期插件耦合），同时内置感应区自动开机通道。
 */
UCLASS(Blueprintable)
class MINIGAMECOLLECTION_API AMGC_Arcade : public AActor
{
	GENERATED_BODY()

public:
	AMGC_Arcade();

	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;

public:
	/** 组合本次开局的目标 URL（含自动开局与人数参数） */
	UFUNCTION(BlueprintPure, Category = "MGC|Arcade")
	FString GetTravelURL() const;

	/** 服务端执行：ServerTravel 进入目标小游戏关卡 */
	UFUNCTION(BlueprintCallable, Category = "MGC|Arcade")
	void StartTravelToMiniGame();

	/** 交互回调（反射绑定 EI OnInteract：服务器路径 bIsLocal=false 才执行） */
	UFUNCTION()
	void HandleArcadeInteract(UActorComponent* Interactor, USceneComponent* Interactable, bool bIsLocal);

protected:
	/** 感应区 Overlap（服务端）：玩家站入即启动开机倒计时，离开则取消 */
	UFUNCTION()
	void OnZoneBeginOverlap(UPrimitiveComponent* OverlappedComp, AActor* Other, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void OnZoneEndOverlap(UPrimitiveComponent* OverlappedComp, AActor* Other, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);

	void HandleAutoEnterTimeout();
	void ConfigureInteractionComponent();

	/** 感应区内玩家集合（服务端弱指针去重，避免 Pawn 销毁时计数漂移） */
	TSet<TWeakObjectPtr<APawn>> OverlappingPawns;
	FTimerHandle AutoEnterTimerHandle;
	bool bTravelStarted = false;

public:

	/** 柜体占位网格（替换美术资产即可） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Arcade")
	TObjectPtr<UStaticMeshComponent> Cabinet;

	/** 感应区（QueryOnly，仅对 Pawn 产生 Overlap；服务端判定） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Arcade")
	TObjectPtr<USphereComponent> InteractionZone;

	/** 交互组件（运行时反射解析 EI_InteractableComponent，未加载时回退 USceneComponent） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Arcade")
	TObjectPtr<USceneComponent> Interaction;

	/** 目标小游戏地图（插件挂载路径亦可） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Arcade")
	FString TargetMapPath = TEXT("/MiniGameCollection/Maps/L_MGC_Floor");

	/**
	 * 目标 GameMode。必须显式写进 URL：无缝传送下若 URL 不带 ?game=，
	 * 目的图会沿用当前 GameMode（可行走大厅的 BP_C_GM），而不是地图 WorldSettings 的配置。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Arcade")
	TSubclassOf<AGameModeBase> TargetGameMode;

	/** 额外 URL 选项（以 ? 开头，可空） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Arcade")
	FString TravelExtraOptions;

	/** 是否携带大厅当前玩家数（MGCPlayers=N，凑齐自动开局） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Arcade")
	bool bCarryPlayerCount = true;

	/** 柜体显示名称（用于提示文案，替换资产时可改） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Arcade")
	FText PromptText = NSLOCTEXT("MGC", "ArcadePrompt", "开始小游戏");

	// ---------------- 感应区自动开机（不依赖按键输入链） ----------------

	/** 感应区半径（厘米）；玩家（服务端 Overlap 判定）站入并停留 AutoEnterDelaySeconds 后自动开机 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Arcade", meta = (ClampMin = "100.0"))
	float InteractionRadius = 160.f;

	/** 站入感应区后的确认延时（秒），防止路过误触 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Arcade", meta = (ClampMin = "0.0"))
	float AutoEnterDelaySeconds = 1.5f;

	/** 交互射线阻挡通道（默认按名称解析 InteractableActor 通道，可在编辑器中覆写） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Arcade")
	TEnumAsByte<ECollisionChannel> InteractionTraceChannel = ECC_Visibility;
};
