// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_PlayerControllerBase.h"
#include "InputActionValue.h"
#include "MGC_JPPlayerController.generated.h"

class AMGC_JPTable;
class UInputAction;
class UInputMappingContext;

/**
 * 小丑扑克玩家控制器：桌面视角点击选牌（本地，最多 5 张）+ 键位路由。
 * Space=出牌（送选中手牌计分）、P=弃牌换牌、1/2/3=商店购买货架 0/1/2（服务端裁决）。
 * 输入在 PC 侧 SetupInputComponent 绑定双上下文（同 DDZ 模式），不依赖 Pawn 占有流程。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_JPPlayerController : public AMGC_PlayerControllerBase
{
	GENERATED_BODY()

public:
	virtual void SetupInputComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintPure, Category = "MGC|JP")
	AMGC_JPTable* GetTable() const;

	/** 客户端点击：光标线迹命中本机手牌 → 切换选中态（最多 5 张）；命中商品卡 → 购买该货架槽位 */
	UFUNCTION(BlueprintCallable, Category = "MGC|JP")
	void HandleTableClick();

	/** 出牌（送当前选中手牌计分） */
	UFUNCTION(BlueprintCallable, Category = "MGC|JP")
	void HandlePlaySelected();

	/** 弃牌换牌（送当前选中手牌，不计分不耗出牌次数） */
	UFUNCTION(BlueprintCallable, Category = "MGC|JP")
	void HandleDiscardSelected();

	/** 商店购买货架槽位（OfferIndex 指 PS->ShopOffers 当前下标，0..2；
	 *  请求自动附带本地所见货品身份，服务端校验一致才成交，防下标前移竞态买错货） */
	UFUNCTION(BlueprintCallable, Category = "MGC|JP")
	void HandleShopBuy(int32 OfferIndex);

	/** 商店阶段提前准备进入下一关（N / Enter 键） */
	UFUNCTION(BlueprintCallable, Category = "MGC|JP")
	void HandleNextRound();

protected:
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_JPPlay(const TArray<int32>& CardIds);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_JPDiscard(const TArray<int32>& CardIds);

	/** ExpectedItem = 客户端下单时看到的货品身份（服务端校验 OfferIndex 处一致才成交） */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_JPShopBuy(int32 OfferIndex, const FMGC_JPShopItem& ExpectedItem);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_JPNextRound();

	UFUNCTION()
	void HandlePrimaryStarted();

	void OnPrimaryReleased();
	void OnZoom(const FInputActionValue& Value);
	void OnLook(const FInputActionValue& Value);
	void OnOrbitStarted();
	void OnOrbitStopped();

	/** 牌桌阶段变化（OnStateChanged）：进入新盲注/商店时清空残留选中（BUG-6，防同 id 新牌被误出） */
	UFUNCTION()
	void HandleTableStateChanged();

	UFUNCTION()
	void HandleShopBuy1();

	UFUNCTION()
	void HandleShopBuy2();

	UFUNCTION()
	void HandleShopBuy3();

	/** 服务端：点击者的席位号（未入座返回 INDEX_NONE） */
	int32 ResolvePlayerIndex() const;

	/** 切换本地手牌选中态（最多 5 张） */
	void ToggleLocalSelection(int32 CardId);

	void ClearSelection();

	/** 桌面视角上下文（主键点击；缩放/环绕牌局不绑定） */
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> TableContext;

	/** OnStateChanged 是否已挂到牌桌（Table 为晚到复制 Actor，Tick 内幂等补挂） */
	bool bTableDelegateBound = false;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> InputContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Primary;

	// 占位（BuildTableContext 出参，牌局不绑定）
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
	TObjectPtr<UInputAction> IA_ShopBuy1;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_ShopBuy2;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_ShopBuy3;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_NextRound;
};
