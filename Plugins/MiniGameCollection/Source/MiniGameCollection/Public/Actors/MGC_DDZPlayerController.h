// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_PlayerControllerBase.h"
#include "InputActionValue.h"
#include "MGC_DDZPlayerController.generated.h"

class AMGC_DDZTable;
class UInputAction;
class UInputMappingContext;

/**
 * 斗地主玩家控制器：桌面视角点击选牌（本地，抬起表示选中）+ 键位路由。
 * 键位：Space=出牌（送选中手牌）、P=不出、1/2/3=叫分，滚轮=缩放视角（转发 TablePawn，同 Chess）。
 * 出牌/叫分由服务端权威裁决：拒绝经 Client_DDZRejected 回执本机（红色 INVALID 提示 + 恢复选中）；
 * 本地选中在服务端成功确认（OnStateChanged）时才清除。
 * 输入在 PC 侧 SetupInputComponent 绑定（同 Chess 模式），不依赖 Pawn 占有流程。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_DDZPlayerController : public AMGC_PlayerControllerBase
{
	GENERATED_BODY()

public:
	virtual void SetupInputComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(BlueprintPure, Category = "MGC|DDZ")
	AMGC_DDZTable* GetTable() const;

	/** 客户端点击：光标线迹命中本地卡牌 → 切换选中态 */
	UFUNCTION(BlueprintCallable, Category = "MGC|DDZ")
	void HandleTableClick();

	/** 出牌（送当前选中手牌） */
	UFUNCTION(BlueprintCallable, Category = "MGC|DDZ")
	void HandlePlay();

	/** 不出 */
	UFUNCTION(BlueprintCallable, Category = "MGC|DDZ")
	void HandlePass();

	UFUNCTION(BlueprintCallable, Category = "MGC|DDZ")
	void HandleBid(int32 Score);

protected:
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_DDZPlay(const TArray<int32>& CardIds);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_DDZPass();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_DDZBid(int32 Score);

	UFUNCTION()
	void HandlePrimaryStarted();

	UFUNCTION()
	void HandleBid1();

	UFUNCTION()
	void HandleBid2();

	UFUNCTION()
	void HandleBid3();

	/** 服务端：点击者的席位号（未入座返回 INDEX_NONE） */
	int32 ResolvePlayerIndex() const;

	/** 切换本地手牌选中态 */
	void ToggleLocalSelection(int32 CardId);

	void ClearSelection();

	/** 首次出牌请求时惰性绑定 Table.OnStateChanged（成功确认信号，见 HandleTableStateChanged） */
	void EnsureTableStateChangedBound();

	// ---------------- 本地输入回调 ----------------

	/** 滚轮缩放视角（转发 TablePawn 执行体，同 Chess PC） */
	void OnZoom(const FInputActionValue& Value);
	void OnLook(const FInputActionValue& Value);
	void OnOrbitStarted();
	void OnOrbitStopped();
	void OnPrimaryReleased();

	UFUNCTION()
	void HandleTableStateChanged();

	// ---------------- 服务端拒绝回执 ----------------

	/** 出牌/叫分被服务端拒绝（权威裁决未通过）：本机红色提示 + 恢复选中抬起显示 */
	UFUNCTION(Client, Reliable)
	void Client_DDZRejected(const FString& Reason);

	/** 桌面视角上下文（主键点击 + 滚轮缩放视角） */
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> TableContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> InputContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Primary;

	/** 滚轮缩放（转发 TablePawn->AddZoomInput，同 Chess PC） */
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Zoom;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Look;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Orbit;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Play;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Pass;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Bid1;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Bid2;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Bid3;

	/** 出牌请求已发出待裁决：成功确认（OnStateChanged）才清选中；失败（Client_DDZRejected）恢复显示 */
	bool bPendingPlayResult = false;

	/** OnStateChanged 绑定标记（首次出牌请求时惰性绑定） */
	bool bBoundTableStateChanged = false;
};
