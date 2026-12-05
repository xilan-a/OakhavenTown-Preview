// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_PlayerControllerBase.h"
#include "Types/MGC_ChessTypes.h"
#include "InputActionValue.h"
#include "MGC_ChessPlayerController.generated.h"

class AMGC_ChessBoardActor;
class AMGC_FloatingTextActor;
class UInputAction;
class UInputMappingContext;
class UMGC_TablePawn;

/**
 * 国际象棋玩家控制器：**输入绑定在本控制器上**（SetupInputComponent——PC 的输入组件由引擎
 * 保证在所有本地端创建，不依赖 Pawn 占有确认流程），把桌面视角的点击路由到棋盘。
 * - 左键：光标线迹 → 命中棋盘 → 格子号 → Server_TableClick（服务端按 PlayerState 席位裁决）
 * - 升变（招牌功能，本地检测）：选中己方兵且高亮含末行格时显示 "PROMOTE: 1=Q 2=R 3=B 4=N" 提示；
 *   点击该末行目标格进入本地待发（不发 RPC），按 1-4 后经 Server_TableClickWithPromotion 携带升变枚举走子
 * - 滚轮/右键拖拽：转发给桌面视角 Pawn（AMGC_TablePawn 执行体）
 * - 服务端：按 PlayerState.SeatIndex（0=白 1=黑）调 Board->ServerTryMove；观战者被拒
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_ChessPlayerController : public AMGC_PlayerControllerBase
{
	GENERATED_BODY()

public:
	AMGC_ChessPlayerController();

	virtual void SetupInputComponent() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	/** 当前棋盘（定位本世界的实例） */
	UFUNCTION(BlueprintPure, Category = "MGC|Chess")
	AMGC_ChessBoardActor* GetBoard() const;

	/** 客户端点击入口（光标线迹 → 服务端 RPC） */
	UFUNCTION(BlueprintCallable, Category = "MGC|Chess")
	void HandleTableClick();

protected:
	// ---------------- 输入回调（转发给 Pawn 执行体 / 本地点击） ----------------

	void HandlePrimaryStarted();
	void OnZoom(const FInputActionValue& Value);
	void OnLook(const FInputActionValue& Value);
	void OnOrbitStarted();
	void OnOrbitStopped();
	void OnPrimaryReleased();

	// ---------------- 升变选择（招牌功能：本地检测 + 数字键待发，纯本地表现） ----------------

	/** 数字键 1-4 回调（Digit 0..3 → Q/R/B/N；仅在升变待发时发出走子 RPC） */
	void HandlePromoteDigit(int32 Digit);

	void HandlePromoteQ();
	void HandlePromoteR();
	void HandlePromoteB();
	void HandlePromoteN();

	/** 本地：该目标格点击是否应进入升变待发（选中己方兵 + 目标在复制高亮中且位于己方末行） */
	bool ShouldEnterPromotionPending(int32 SquareIndex) const;

	/** 本地：当前是否应显示升变提示（选中己方兵且高亮含末行格；观战者/非行动方不显示） */
	bool IsPromotionAvailable() const;

	/** 本地：升变提示显隐（棋盘中心常驻浮动文字，随选择状态自动出现/消失） */
	void UpdatePromotionHint();

	/** 棋盘 OnStateChanged（两端均触发）：驱动升变提示显隐 */
	UFUNCTION()
	void HandleBoardStateChangedLocal();

	// ---------------- 服务端 RPC ----------------

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_TableClick(int32 SquareIndex);

	/** 服务端：带升变等级的走子点击（本地数字键 1-4 选择后发出；非法等级在 Validate 层拒绝） */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_TableClickWithPromotion(int32 SquareIndex, EMGC_ChessRank Promotion);

	/** 服务端：解析点击者的棋盘席位号（未入座返回 INDEX_NONE） */
	int32 ResolveBoardPlayerIndex() const;

	/** 本地：光标线迹命中的格子号 */
	int32 TraceSquareUnderCursor() const;

private:
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> InputContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Zoom;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Primary;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Look;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Orbit;

	// ---------------- 升变待发状态（本地，不复制） ----------------

	/** 升变待发格（INDEX_NONE = 无待发；数字键按下后以此格发出带升变走子 RPC） */
	int32 PendingPromotionSquare = INDEX_NONE;

	/** 常驻升变提示（本地浮动文字；显隐随选择状态，RiseSpeed=0 不上浮） */
	UPROPERTY(Transient)
	TWeakObjectPtr<AMGC_FloatingTextActor> PromotionHint = nullptr;

	/** 升变数字上下文（1=Q 2=R 3=B 4=N；代码构建，与桌面上下文并存） */
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> PromotionContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_PromoteQ;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_PromoteR;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_PromoteB;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_PromoteN;

	/** 棋盘 OnStateChanged 绑定哨兵（惰性一次；开局后棋盘才存在，Tick 节流重试） */
	bool bBoardStateObserverBound = false;

	/** 棋盘绑定重试计时（秒） */
	float BoardBindRetryElapsed = 0.f;

	/** TablePawn 主键事件的绑定句柄（委托绑定） */
	FDelegateHandle PrimaryStartedHandle;
};
