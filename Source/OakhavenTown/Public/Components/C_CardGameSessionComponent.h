// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Types/C_CardGameTypes.h"
#include "C_CardGameSessionComponent.generated.h"

class AC_CardGameTableActor;
class AC_CardTableCameraActor;
class UC_CardGameWidget;
class USkeletalMeshComponent;

DECLARE_MULTICAST_DELEGATE_OneParam(FC_OnPrivateDDZHandUpdated, const FC_DDZPrivateHandSnapshot&);

/**
 * 城镇多卡牌玩法共享会话组件（挂载于 AC_TownShowcasePlayerController）：
 * - 统一承载 21 点与斗地主全部多人 Server/Client RPC（入座/起身/切玩法/21点选对手/21点操作/斗地主叫分出牌过牌）；
 * - 独享 Owner-Only 私有通道接收本玩家斗地主手牌（其他客户端永不可见）；
 * - 驱动 KCD2 第一人称三向桌面相机 AC_CardTableCameraActor 与全量 BindWidget 的 UC_CardGameWidget。
 */
UCLASS(ClassGroup = (OakhavenTown), meta = (BlueprintSpawnableComponent))
class OAKHAVENTOWN_API UC_CardGameSessionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UC_CardGameSessionComponent();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** 服务端入口：由 AC_CardGameTableActor::HandlePrimaryInteract 直接触发入座 */
	void ServerEnterTableFromInteract(AC_CardGameTableActor* Table);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|CardGame")
	bool IsCardSessionActive() const { return bLocalSessionActive; }

	/** 仅当已坐稳并切入第一人称牌桌镜头/UI 时返回 true（自然步行接近椅子期间不阻塞 WASD/视角） */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|CardGame")
	bool IsCardTableCameraOrUIActive() const;

	/** 刚刚通过 [Esc] 离桌后的短暂防抖窗口（防止同帧 TogglePauseMenu 误弹出暂停菜单） */
	bool WasRecentlyLeft(double GraceSeconds = 0.25) const;

	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|CardGame")
	void RequestLeaveCurrentTable();

	/** 通用牌桌与 21 点本地操作转发 */
	void RequestSelectGameType(EC_CardGameType NewGameType);
	void RequestSelectBlackjackOpponent(int32 TargetSeatIndex);
	void RequestPlaceBet(int32 BetAmount);
	void RequestHit();
	void RequestStand();
	void RequestDoubleDown();
	void RequestPrepareNextRound();

	/** 斗地主本地操作转发 */
	void RequestStartDDZMatch(int32 BaseStake);
	void RequestDDZBid(int32 BidScore);
	void RequestDDZPlayCards(const TArray<int32>& CardIds);
	void RequestDDZPass();

	/** KCD2 桌面三向镜头切换：牌面 ↔ 左席 ↔ 右席 */
	void ToggleTableCameraFocus();
	void CycleTableCameraFocus() { ToggleTableCameraFocus(); }
	void SetTableCameraFocusTarget(EC_CardCameraFocusTarget Target);
	EC_CardCameraFocusTarget GetTableCameraFocusTarget() const;
	bool IsFocusingOpponentCamera() const;

	AC_CardGameTableActor* GetLocalSeatedTable() const { return LocalSeatedTable.Get(); }
	int32 GetLocalSeatIndex() const { return LocalSeatIndex; }
	const FC_DDZPrivateHandSnapshot& GetLocalPrivateDDZHand() const { return LocalPrivateDDZHand; }

	FC_OnPrivateDDZHandUpdated OnPrivateDDZHandUpdated;

	/** 服务端 RPC */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestSitAtTable(AC_CardGameTableActor* Table);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestLeaveTable();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SelectGameType(EC_CardGameType NewGameType);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SelectBlackjackOpponent(int32 TargetSeatIndex);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_PlaceBet(int32 BetAmount);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_Hit();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_Stand();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_DoubleDown();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_PrepareNextRound();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_StartDDZMatch(int32 BaseStake);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_DDZBid(int32 BidScore);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_DDZPlayCards(const TArray<int32>& CardIds);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_DDZPass();

	/** 客户端 RPC（严格 Owner-Only） */
	UFUNCTION(Client, Reliable)
	void Client_EnterTableSession(AC_CardGameTableActor* Table, int32 AssignedSeatIndex);

	UFUNCTION(Client, Reliable)
	void Client_ExitTableSession();

	UFUNCTION(Client, Reliable)
	void Client_ShowTableNotice(const FText& NoticeText);

	UFUNCTION(Client, Reliable)
	void Client_SyncPrivateDDZHand(const FC_DDZPrivateHandSnapshot& Snapshot);

protected:
	UPROPERTY(EditDefaultsOnly, Category = "OakhavenTown|CardGame")
	TSoftClassPtr<UC_CardGameWidget> CardGameWidgetClass;

private:
	void EnterLocalTableSession(AC_CardGameTableActor* Table, int32 AssignedSeatIndex);
	void ActivateLocalTableCameraAndWidget();
	void HandleLocalFurnitureTransitionFinished(bool bEntered, FName LockReason);
	void HandleLocalFurnitureTransitionCanceled(FName LockReason);
	void HandleServerFurnitureTransitionCanceled(FName LockReason);
	void UnbindLocalMotionDelegates();
	void UnbindServerMotionDelegates();
	void ExitLocalTableSession();
	void ApplyLocalSeatedInputAndSuppression(bool bSeated);
	void ApplyLocalFirstPersonMeshHidden(bool bHideForFirstPerson);
	void ApplyLocalCameraPawnHideNow();
	void RestoreLocalPawnVisibleAfterExit();
	void SyncLocalFirstPersonPawnVisibility();
	void SnapPawnToSeatOnServer(AC_CardGameTableActor* Table, int32 SeatIndex);
	void RestorePawnStandingOnServer(AC_CardGameTableActor* Table, int32 SeatIndex);

	TWeakObjectPtr<AC_CardGameTableActor> ServerSeatedTable;
	TWeakObjectPtr<AC_CardGameTableActor> LocalSeatedTable;
	int32 ServerSeatIndex = 0;
	int32 LocalSeatIndex = 0;
	FTransform SavedPreSitTransform = FTransform::Identity;
	bool bHasSavedPreSitTransform = false;

	FC_DDZPrivateHandSnapshot LocalPrivateDDZHand;

	UPROPERTY(Transient)
	TObjectPtr<AC_CardTableCameraActor> LocalTableCamera = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UC_CardGameWidget> ActiveCardWidget = nullptr;

	/** 仅在本机玩家相机中隐藏自身 Pawn（严禁改写 Mesh Visibility，确保多人联机/旁观/其他视角完整可见角色坐姿） */
	TWeakObjectPtr<AActor> LocallyCameraHiddenPawn;
	FTimerHandle FirstPersonHideTimerHandle;
	FTimerHandle ExitUnhidePawnTimerHandle;
	FTimerHandle TableCameraActivateTimerHandle;
	FDelegateHandle LocalFurnitureTransitionHandle;
	FDelegateHandle LocalFurnitureCanceledHandle;
	FDelegateHandle ServerFurnitureCanceledHandle;
	TWeakObjectPtr<class UCB_InteractionMotionComponent> BoundLocalMotionComponent;
	TWeakObjectPtr<class UCB_InteractionMotionComponent> BoundServerMotionComponent;
	bool bLocalSessionActive = false;
	bool bLocalTableCameraActivated = false;
	bool bAppliedMoveIgnoreLock = false;
	bool bFirstPersonPawnHideArmed = false;
	float LocalSessionElapsed = 0.0f;
	double LastCardTableLeaveRealTime = -10.0;
};
