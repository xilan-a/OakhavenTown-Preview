// Copyright @Xilan. Showcase Level & QA Testbed PlayerController.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Actors/GWM_LevelTestActors.h"
#include "GWM_LevelPlayerController.generated.h"

class UGWM_LevelHUDWidget;
class UGWM_LevelMiniMapWidget;
class UGWM_CompassBarWidget;
class UGWM_LevelWorldMapWidget;
class UGWM_LevelControlCenterWidget;
class UGWM_LevelTrackingIndicatorWidget;
class UGWM_MapPlayerProxyComponent;
class UTexture2D;

/**
 * 演示关卡专属 PlayerController。
 * 统管纯 C++ UI 实例生命周期与全键盘快捷键路由。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AGWM_LevelPlayerController(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void AcknowledgePossession(APawn* P) override;
	virtual void OnRep_PlayerState() override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void SetupInputComponent() override;

	/** 幂等确保主 HUD 及其核心子控件指针同步就绪 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|UI")
	void EnsureHUDWidget();

	/** 按键 M：切换全屏大地图显示/隐藏与输入模式 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Input")
	void ToggleWorldMap();

	/** 按键 Tab：切换全屏设置与 QA 控制中心控制台 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Input")
	void ToggleControlCenter();

	/** 按键 L：切换系统语言（中英双语即时切换） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Input")
	void ToggleLanguage();

	/** 按键 F：向前 300cm 射线检测并触发交互实体 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Input")
	void Interact();

	/** 检测玩家当前准星/近身可交互的展示台、传送柱或测试靶标 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Input")
	AActor* TraceForInteractableActor() const;

	/** 实时刷新 HUD 准星与交互提示文本（带状态脏标去重） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|UI")
	void UpdateInteractionPrompt();

	/** 服务端权威交互 RPC */
	UFUNCTION(Server, Reliable, WithValidation, Category = "MapSystem|Network")
	void Server_Interact(AActor* TargetActor);

	/** 服务端权威控制台/踏板动作执行 RPC（非 Shipping QA 专用） */
	UFUNCTION(Server, Reliable, WithValidation, Category = "MapSystem|Network")
	void Server_ExecutePedestalAction(AGWM_LevelInteractPedestal* Pedestal, EGWM_PedestalActionType InActionType);

	/** 客户端浮动提示与状态反馈 RPC (R9) */
	UFUNCTION(Client, Reliable, Category = "MapSystem|Network")
	void Client_NotifyStatusMessage(const FString& Msg);

	/** 客户端本地追踪状态机执行 RPC (R4) */
	UFUNCTION(Client, Reliable, Category = "MapSystem|Network")
	void Client_ExecuteTrackingAction(EGWM_PedestalActionType ActionType);

	// --- M2 / Requirement R1: 控制中心服务端权威 RPC ---

	/** 解析当前控制器关联的地图代理组件（支持从 Pawn 或 PlayerState 解析） */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Proxy")
	UGWM_MapPlayerProxyComponent* GetPlayerProxyComponent() const;

	/** 服务端权威瞬移 RPC（非 Shipping QA 专用） */
	UFUNCTION(Server, Reliable, WithValidation, Category = "MapSystem|Network")
	void Server_TeleportPlayerTo(const FVector& TargetLocation, const FRotator& TargetRotation);

	/** 服务端权威区域解锁 RPC（非 Shipping QA 专用，校验 Map.Region 命名空间） */
	UFUNCTION(Server, Reliable, WithValidation, Category = "MapSystem|Network")
	void Server_UnlockRegion(const FGameplayTag& RegionTag);

	/** 服务端权威重置所有解锁区域 RPC（非 Shipping QA 专用） */
	UFUNCTION(Server, Reliable, WithValidation, Category = "MapSystem|Network")
	void Server_ResetAllRegions();

	/** 服务端权威设置快速传送冷却时间 RPC（非 Shipping QA 专用） */
	UFUNCTION(Server, Reliable, WithValidation, Category = "MapSystem|Network")
	void Server_SetFastTravelCooldown(float NewCooldown);

	/** 服务端权威设置快速传送安全扫描与 WP 悬停冻结选项 RPC（仅作用于当前玩家，非 Shipping QA 专用） */
	UFUNCTION(Server, Reliable, WithValidation, Category = "MapSystem|Network")
	void Server_SetFastTravelSafetyOptions(bool bEnableSweep, bool bHoldUntilGround);

	/** 客户端同步刷新动态首领追踪任务视图 RPC（任务源唯一归属 AGWM_LevelTargetDummy） */
	UFUNCTION(Client, Reliable, Category = "MapSystem|Network")
	void Client_RegisterDynamicBossQuest();

	/** 服务端权威生成 50 个聚类测试点 RPC（带冷却与旧批次回收，非 Shipping QA 专用） */
	UFUNCTION(Server, Reliable, WithValidation, Category = "MapSystem|Network")
	void Server_Spawn50ClusterDummies();

	/** 服务端权威生成动态 NPC/Boss 靶标 RPC（带冷却与旧实例回收，非 Shipping QA 专用） */
	UFUNCTION(Server, Reliable, WithValidation, Category = "MapSystem|Network")
	void Server_TriggerDynamicNPCSpawn();

	/** 服务端权威生成模拟远端队友机器人 RPC（带冷却与旧批次回收，非 Shipping QA 专用） */
	UFUNCTION(Server, Reliable, WithValidation, Category = "MapSystem|Network")
	void Server_SpawnTeammateBot();

	/** 按键 C：显示/隐藏顶部水平罗盘条 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Input")
	void ToggleCompassBar();

	/** 根据大地图与控制台全屏状态，同步切换 HUD 左上角快捷键提示的折叠/显示 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|UI")
	void UpdateHUDHotkeyTipVisibility();

	/** 检查全屏大地图是否处于打开状态 */
	bool IsWorldMapOpen() const;

	/** 接收地图代理组件的快速传送回调结果，同步显示 HUD 与大地图浮层提示 */
	void HandleFastTravelResult(bool bSuccess, FGameplayTag DestinationPOITag, FVector_NetQuantize DestinationLocation, FGuid DestinationStablePOIId);

	// --- 控件实例访问器 ---
	UFUNCTION(BlueprintPure, Category = "MapSystem|UI")
	UGWM_LevelHUDWidget* GetHUDWidget() const { return HUDWidget; }

	UFUNCTION(BlueprintPure, Category = "MapSystem|UI")
	UGWM_LevelMiniMapWidget* GetMiniMapWidget() const { return MiniMapWidget; }

	UFUNCTION(BlueprintPure, Category = "MapSystem|UI")
	UGWM_CompassBarWidget* GetCompassBarWidget() const { return CompassBarWidget; }

	UFUNCTION(BlueprintPure, Category = "MapSystem|UI")
	UGWM_LevelWorldMapWidget* GetWorldMapWidget() const { return WorldMapWidget; }

	UFUNCTION(BlueprintPure, Category = "MapSystem|UI")
	UGWM_LevelControlCenterWidget* GetControlCenterWidget() const { return ControlCenterWidget; }

	UFUNCTION(BlueprintPure, Category = "MapSystem|UI")
	UGWM_LevelTrackingIndicatorWidget* GetTrackingIndicatorWidget() const { return TrackingIndicatorWidget; }

protected:
	void BindPlayerProxyDelegates();
	void UnbindPlayerProxyDelegates();

	UPROPERTY(Transient)
	TObjectPtr<UGWM_LevelHUDWidget> HUDWidget;

	UPROPERTY(Transient)
	TObjectPtr<UGWM_LevelMiniMapWidget> MiniMapWidget;

	UPROPERTY(Transient)
	TObjectPtr<UGWM_CompassBarWidget> CompassBarWidget;

	UPROPERTY(Transient)
	TObjectPtr<UGWM_LevelWorldMapWidget> WorldMapWidget;

	UPROPERTY(Transient)
	TObjectPtr<UGWM_LevelControlCenterWidget> ControlCenterWidget;

	UPROPERTY(Transient)
	TObjectPtr<UGWM_LevelTrackingIndicatorWidget> TrackingIndicatorWidget;

	UPROPERTY(Transient)
	TWeakObjectPtr<UGWM_MapPlayerProxyComponent> BoundFastTravelProxy;

	/** 客户端侧对程序化瞬态地图切片纹理的强引用缓存，防止无 GameMode 的远端客户端发生 GC 回收 */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTexture2D>> CachedProceduralTileTextures;

	FTimerHandle InteractionPromptTimerHandle;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> LastPromptActor;

	FString LastPromptText;
	bool bLastPromptVisible = false;

	double LastClusterSpawnServerTime = -100.0;
	double LastDynamicBossSpawnServerTime = -100.0;
	double LastBotSpawnServerTime = -100.0;

	FString OriginalCultureName;
	bool bCultureToggled = false;
};
