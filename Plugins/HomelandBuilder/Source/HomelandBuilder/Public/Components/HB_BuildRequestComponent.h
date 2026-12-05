// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "Types/HB_CoreTypes.h"
#include "Types/HB_LayoutTypes.h"
#include "HB_BuildRequestComponent.generated.h"

class APlayerController;
class AHB_PickupActor;
class SWidget;
class UGameViewportClient;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FHB_OnPlacementResultBP,
	const FPlacedObjectId&, ObjectId,
	const FBuildResult&, Result,
	int32, ServerRevision);

/**
 * Replicated component attached to APlayerController used by clients to forward
 * UPlaceObject / URemoveObject / UChangeVariant build commands to the authority.
 *
 * Usage:
 *   - Client calls SubmitPlacement(...) which fires a reliable Server RPC.
 *   - Server resolves UHB_BuildAuthorityService and routes to the appropriate
 *     TryApply* method, then sends the FBuildResult back via Client RPC.
 *   - The owning UHB_BuildModeSubsystem subscribes to OnPlacementResult and
 *     reconciles its predicted state on rejection.
 */
UCLASS(BlueprintType, ClassGroup=("HomelandBuilder"), meta=(BlueprintSpawnableComponent))
class HOMELANDBUILDER_API UHB_BuildRequestComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHB_BuildRequestComponent();

	/** Returns the component on the local PlayerController, or nullptr if none. Adds one if bAddIfMissing. */
	static UHB_BuildRequestComponent* GetOrCreate(APlayerController* OwningPlayerController, bool bAddIfMissing = true);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildRequest")
	void SubmitPlacement(const FBuildAuthorityPlacementRequest& Request);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildRequest")
	void SubmitRemoval(const FBuildAuthorityRemovalRequest& Request);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildRequest")
	void SubmitVariantChange(const FBuildAuthorityVariantRequest& Request);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildRequest")
	void SubmitMove(const FBuildAuthorityMoveRequest& Request);

	/**
	 * 上报由客户端 Actor 自行计算出的 RuntimeState 字节流到服务端权威 FastArray。
	 * 上报后服务端会把字节流写回 ReplicationComponent，触发 OnItemChanged，再同步给所有客户端。
	 * 若 ParcelId / ObjectId 不属于当前 PlayerController 的 Owner（CheckOwnership 失败），服务端将拒绝且不返回结果。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|BuildRequest")
	void SubmitRuntimeStateUpdate(const FParcelId& ParcelId, const FPlacedObjectId& ObjectId, const TArray<uint8>& InRuntimeState);

	/**
	 * Requests a harvest or dead-plant clear by stable placed-object id.
	 * Plant render proxies are local/non-replicated, so their component pointers
	 * must never be sent through an RPC.
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Farming")
	void SubmitPlantInteraction(const FPlacedObjectId& ObjectId);

	/**
	 * Requests a soil interaction (water, plant, harvest) by stable soil object id and player held item tag.
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Farming")
	void SubmitSoilInteraction(const FGuid& SoilId, const FGameplayTag& HeldItemTag);

	/**
	 * Requests tilling ground at a world location to create a new soil plot (authoritative Server RPC).
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Farming")
	void SubmitTillGround(const FVector& WorldLocation);

	/**
	 * Requests advancing farm days (authoritative Server RPC).
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Farming")
	void SubmitAdvanceDay(int32 Days = 1);

	/** Requests pickup of a ground pickup item (authoritative Server RPC). */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Pickup")
	void SubmitPickup(AHB_PickupActor* PickupActor);

	/** 向本地或请求端玩家发送农耕观察/操作回执 Slate HUD 卡片（兼容单机与联机 Client RPC）。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Farming")
	void SendFarmingFeedback(const FText& Title, const FText& Body, bool bIsError = false);

	/** Fired locally on the client whose request was processed (success or failure). */
	UPROPERTY(BlueprintAssignable, Category="HomelandBuilder|BuildRequest")
	FHB_OnPlacementResultBP OnPlacementResult;

	/** Number of submits for which we have not yet received a Client_NotifyPlacementResult. */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|BuildRequest")
	int32 GetInFlightCommandCount() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	APlayerController* GetOwningPlayerController() const;

	/** Server RPCs */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestPlaceObject(const FBuildAuthorityPlacementRequest& Request);
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestRemoveObject(const FBuildAuthorityRemovalRequest& Request);
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestChangeVariant(const FBuildAuthorityVariantRequest& Request);
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestMoveObject(const FBuildAuthorityMoveRequest& Request);
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestRuntimeStateUpdate(const FParcelId& ParcelId, const FPlacedObjectId& ObjectId, const TArray<uint8>& InRuntimeState);
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestPlantInteraction(const FPlacedObjectId& ObjectId);
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestSoilInteraction(const FGuid& SoilId, const FGameplayTag& HeldItemTag);
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestTillGround(FVector_NetQuantize WorldLocation);
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestAdvanceDay(int32 Days);
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestPickup(AHB_PickupActor* PickupActor);

	/** Client RPC */
	UFUNCTION(Client, Reliable)
	void Client_NotifyPlacementResult(const FPlacedObjectId& ObjectId, const FBuildResult& Result, int32 ServerRevision);
	UFUNCTION(Client, Reliable)
	void Client_ReceiveFarmingFeedback(const FText& Title, const FText& Body, bool bIsError);

	void ShowFarmingFeedbackWidget(const FText& Title, const FText& Body, bool bIsError);
	void HideFarmingFeedbackWidget();
	void TrackOutgoing(const FPlacedObjectId& ObjectId);
	void TrackIncoming(const FPlacedObjectId& ObjectId);

	TSharedPtr<SWidget> ActiveFeedbackWidget;
	TWeakObjectPtr<UGameViewportClient> BoundFeedbackViewportClient;
	FTimerHandle FeedbackHideTimerHandle;

	/**
	 * 服务端限流闸门。每条 Server RPC 处理前调用一次：在允许的速率内返回 true，
	 * 超速则记日志并返回 false，调用方应立即拒绝该请求。
	 *
	 * 必须放在「解析资产 / 跑放置规则」**之前** —— 那两步会同步加载资产并做世界射线检测，
	 * 正是请求洪水真正的代价所在。
	 */
	bool ConsumeServerRequestBudget(const TCHAR* RequestKind);

	UPROPERTY(Transient)
	int32 InFlightCommandCount = 0;

	/** 服务端限流窗口的起始时刻与窗口内已处理请求数。 */
	double ServerRateWindowStartSeconds = 0.0;
	int32 ServerRequestsInWindow = 0;

	/** 推进天数专用服务端冷却时间戳。 */
	bool bHasAdvancedDay = false;
	double LastAdvanceDayServerTimeSeconds = 0.0;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FHB_BuildRequestServerRateLimitTest;
	friend class FHBF_PlantInteractionRequestAuthorityTest;
	friend class FHB_Audit2_AdvanceDayClampAndDistanceTest;
#endif
};
