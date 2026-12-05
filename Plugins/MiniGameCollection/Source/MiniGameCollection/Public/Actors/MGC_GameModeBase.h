// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameMode.h"
#include "Types/MGC_Types.h"
#include "MGC_GameModeBase.generated.h"

class AActor;
class APawn;
class AMGC_PlayerStateBase;
class AMGC_RoomState;
class UMGC_MinigameSettings;

/**
 * 小游戏框架 GameMode 基类（编排层，仅服务端逻辑）。
 *
 * 职责：
 * - InitGame 生成 AMGC_RoomState 并挂到 GameState.Room
 * - PostLogin：重连恢复 > 大厅入座 > 观战兜底（并支持 MGCStart=1 自动就绪与开局）
 * - Logout：席位快照 + 重连宽限期（超时释放座位）；可配置无人时自动中止
 * - TryStartMatchFromLobby / StartMatchFromLobby：大厅 → 开局（校验人数/就绪）
 * - SettleMatch：结算 → 奖励回调（HandleGrantRewards / OnRewardsRequested）→ 延时关房
 * - HandleRoomClosed：默认解析返回大厅 URL 并执行 ServerTravel
 * - bAutoRecordReplay：开局自动录制回放、结算自动停止
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_GameModeBase : public AGameMode
{
	GENERATED_BODY()

public:
	AMGC_GameModeBase();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void InitGameState() override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual AActor* FindPlayerStart_Implementation(AController* Player, const FString& IncomingName = TEXT("")) override;

	// ---------------- 配置（派生 GameMode 蓝图可调） ----------------

	/** 席位数量 */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Room", meta = (ClampMin = "1", ClampMax = "16"))
	int32 DefaultSeats = 8;

	/** 开局最小在线入座人数 */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Room", meta = (ClampMin = "1"))
	int32 MinPlayersToStart = 1;

	/** 是否要求所有在线入座玩家就绪后才能开局 */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Room")
	bool bRequireAllReady = true;

	/** 玩家断线时的处理策略 */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Disconnect")
	EMGC_DisconnectPolicy DisconnectPolicy = EMGC_DisconnectPolicy::KeepRunning;

	/** 断线重连宽限秒数，超时释放座位；0 表示无宽限（断线立即释放座位） */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Disconnect", meta = (ClampMin = "0"))
	float ReconnectGraceSeconds = 60.f;

	/** 结算完成到关房的延时秒数（给玩家看结算 UI） */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Settle", meta = (ClampMin = "0"))
	float SettleToCloseDelaySeconds = 5.f;

	/** 开局自动录制回放、结算自动停止 */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Replay")
	bool bAutoRecordReplay = false;

	/** 回放文件名前缀（自动追加时间戳） */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Replay")
	FString ReplayNamePrefix = TEXT("MGC_Match");

	// ---------------- 流程控制 ----------------

	/** 当前房间（服务端） */
	UFUNCTION(BlueprintPure, Category = "MGC")
	AMGC_RoomState* GetRoom() const;

	/**
	 * 校验大厅能否开局。返回 false 时 OutError 给出原因。
	 * 玩家请求开局（Server_RequestStartMatch）走该入口，拒绝原因会回传客户端。
	 */
	UFUNCTION(BlueprintCallable, Category = "MGC")
	bool TryStartMatchFromLobby(FString& OutError);

	/** 从大厅开始比赛：Lobby → Starting →（引擎 StartMatch）→ Playing，并按配置启动回放录制 */
	UFUNCTION(BlueprintCallable, Category = "MGC")
	void StartMatchFromLobby();

	/**
	 * 结算比赛（服务端）：写入结果 → 触发 OnMatchSettled → 奖励回调 → Finished → 延时 CloseRoom。
	 * 仅 Starting/Playing 阶段有效。
	 */
	UFUNCTION(BlueprintCallable, Category = "MGC")
	void SettleMatch(UPARAM(ref) const FMGC_MatchResult& Result);

	/** 中止比赛：以 Aborted 结局走结算流程（默认不发奖励）。与引擎无参 AbortMatch 不同，本方法走框架结算。 */
	UFUNCTION(BlueprintCallable, Category = "MGC")
	void AbortMatchWithReason(const FString& Reason);

	/** 关闭房间：Room → Closed，触发 OnRoomClosed 与 HandleRoomClosed */
	UFUNCTION(BlueprintCallable, Category = "MGC")
	void CloseRoom();

	// ---------------- 结算与奖励回调 ----------------

	/**
	 * 奖励发放（服务端，可覆写）。
	 * 默认实现：Outcome 为 Completed 时触发 OnRewardsRequested（外层游戏绑定它对接背包/经济系统）；
	 * Aborted 跳过奖励。派生类可整体覆写以自定义发放逻辑。
	 */
	UFUNCTION(BlueprintNativeEvent, Category = "MGC")
	void HandleGrantRewards(const FMGC_MatchResult& Result);

	/** 房间关闭（服务端，可覆写）。默认按 LobbyTravelURL / LoadedSettings 返回大厅。 */
	UFUNCTION(BlueprintNativeEvent, Category = "MGC")
	void HandleRoomClosed();

	/** 结算结果就绪（服务端触发；外层游戏可据此刷新排行榜等） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|Settle")
	FMGC_OnRewardsRequested OnRewardsRequested;

	/** 房间已关闭（服务端触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|Settle")
	FMGC_OnRoomClosed OnRoomClosed;

protected:
	// ---------------- 通用流转与配置属性（8 子游戏共用） ----------------

	/** 默认设置合集资产（未通过 URL ?MGCSettings= 指定时回退到此资产或 DefaultCollectionPath） */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Flow")
	TObjectPtr<UMGC_MinigameSettings> DefaultSettings;

	/** 房间关闭时是否自动 ServerTravel 返回大厅 */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Flow")
	bool bReturnToLobbyOnClose = true;

	/** 覆写返回大厅 URL（留空则使用 UMGC_MinigameSettings::DefaultLobbyTravelURL 或 DefaultGame.ini 配置） */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Flow", meta = (MultiLine = "true"))
	FString LobbyTravelURL;

	/** 自动开局等待凑齐人数的超时秒数（超时后若满足最低人数则强制开局） */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Flow", meta = (ClampMin = "1.0"))
	float AutoStartWaitSeconds = 10.f;

	/** 运行时加载的统一设置合集 */
	UPROPERTY(Transient)
	TObjectPtr<UMGC_MinigameSettings> LoadedSettings = nullptr;

	/** 本局是否已完成结算 */
	bool bResultSettled = false;

	/** 是否处于 URL ?MGCStart=1 触发的自动开局等待中 */
	bool bAutoStartPending = false;

	/** 自动开局期望凑齐的玩家数（?MGCPlayers=N） */
	int32 ExpectedPlayers = 1;

	/** 自动开局等待截止时间戳（World->GetTimeSeconds()） */
	float AutoStartDeadline = -1.f;

	/** 从 URL ?MGCReturn= 解析的来源大厅关卡路径（无显式 LobbyTravelURL 时优先返回来源地图） */
	FString ReturnLobbyURL;

	// ---------------- 通用流转、配置与席位寻址工具 ----------------

	/** 解析 URL 中的 MGCStart 与 MGCPlayers 选项 */
	void ParseOptions(const FString& Options, int32 DefaultExpectedPlayers = 1);

	/** 加载 UMGC_MinigameSettings（优先 ?MGCSettings= 路径 -> DefaultSettings -> DefaultCollectionPath） */
	void LoadSettings(const FString& Options);

	/** 检查是否达到 ExpectedPlayers 并尝试自动开局 */
	void TryAutoStart();

	/** 检查自动开局是否到达 AutoStartDeadline 超时并尝试开局 */
	void TickAutoStartTimeout();

	/** 子类可覆写以附加额外的自动开局前置条件（如 Rules / TablePtr / BoardPtr 已就绪） */
	virtual bool CanAutoStartMatch() const;

	/** 查找指定席位对应的出生点 Actor */
	AActor* FindSeatStart(int32 Seat) const;

	/** 获取指定席位当前关联的 Pawn */
	APawn* GetPawnAtSeat(int32 Seat) const;

	/** 获取指定席位的基础 PlayerState */
	AMGC_PlayerStateBase* GetBasePlayerStateAtSeat(int32 Seat) const;

	/** 泛型获取指定席位的派生 PlayerState */
	template <typename TPlayerState = AMGC_PlayerStateBase>
	TPlayerState* GetPlayerStateAtSeat(int32 Seat) const
	{
		return Cast<TPlayerState>(GetBasePlayerStateAtSeat(Seat));
	}

	/**
	 * 桌面类游戏通用工具：若场景内未手动摆放某席位的 AMGC_PlayerStart，
	 * 则按 SeatTransforms 自动生成对应出生点并将已入座玩家的 TablePawn 重定位到席位机位。
	 */
	void EnsureTableSeatStartsAndRespawn(const TArray<FTransform>& SeatTransforms);

	/** 为桌面类游戏配置统一的 TablePawn 相机视距与俯角（自动应用于初始生成、中途加入与断线重连的 TablePawn） */
	void SetTableViewOverride(float InArmLength, float InZoomMin, float InZoomMax, float InTablePitch);
	void ApplyTableViewOverrideIfNeeded(APawn* Pawn) const;

	/** 重连宽限到期：座位仍处于断线则释放 */
	void HandleReconnectTimeout(int32 SeatIndex);

	/** 席位玩家断线回调（Logout 内 MarkDisconnected 之后调用，仅席位有效时；默认空实现，派生可覆写做 HUD 断线提示等） */
	virtual void HandleSeatDisconnected(int32 SeatIndex);

	/** 断线席位释放回调（HandleReconnectTimeout 内 ReleaseDisconnectedSeat 之后调用；默认实现：Playing 阶段且无在线入座玩家时自动中止比赛） */
	virtual void HandleSeatReleased(int32 SeatIndex);

	/** 生成自动回放文件名 */
	FString BuildReplayName() const;

	/** 断线重连时，是否允许/需要为该玩家保留或生成 Pawn（默认为 TablePawn 等桌面类游戏保留，淘汰制动作游戏淘汰后不生成） */
	virtual bool ShouldSpawnPawnForReconnectingPlayer(const AMGC_PlayerStateBase* PS) const;

	TWeakObjectPtr<AMGC_RoomState> RoomPtr;

	/** 座位号 → 重连宽限定时器 */
	TMap<int32, FTimerHandle> ReconnectTimers;

	FTimerHandle SettleCloseTimerHandle;
	FTimerHandle DirectPIEStartTimerHandle;

	bool bOverrideTableView = false;
	float TableViewArmLength = 550.f;
	float TableViewZoomMin = 260.f;
	float TableViewZoomMax = 900.f;
	float TableViewPitch = -55.f;

	void HandleDirectPIEAutoStart();

#if WITH_DEV_AUTOMATION_TESTS
	friend class FMGC_FrameworkSettleRewardsTest;
	friend class FMGC_FrameworkSeatReleasedTest;
#endif
};
