// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_PlayerControllerBase.h"
#include "InputActionValue.h"
#include "MGC_BlackjackPlayerController.generated.h"

class AMGC_BlackjackTable;
class UInputAction;
class UInputMappingContext;

/**
 * 21点玩家控制器：键位路由。H=要牌、S=停牌、D=双倍（玩家行动阶段）；
 * 1/2/3=下注档（MinBet×1/×2/×4，下注阶段）。服务端裁决阶段与合法性。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_BlackjackPlayerController : public AMGC_PlayerControllerBase
{
	GENERATED_BODY()

public:
	virtual void SetupInputComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(BlueprintPure, Category = "MGC|BJ")
	AMGC_BlackjackTable* GetTable() const;

	UFUNCTION(BlueprintCallable, Category = "MGC|BJ")
	void HandleHit();

	UFUNCTION(BlueprintCallable, Category = "MGC|BJ")
	void HandleStand();

	UFUNCTION(BlueprintCallable, Category = "MGC|BJ")
	void HandleDouble();

	UFUNCTION(BlueprintCallable, Category = "MGC|BJ")
	void HandleBet(int32 Tier);

	UFUNCTION()
	void HandleBet1();

	UFUNCTION()
	void HandleBet2();

	UFUNCTION()
	void HandleBet3();

	/** 滚轮缩放 → TablePawn->AddZoomInput */
	UFUNCTION()
	void HandleZoom(const FInputActionValue& Value);

	/** 右键拖拽增量 → TablePawn->AddLookInput */
	UFUNCTION()
	void HandleLook(const FInputActionValue& Value);

	/** 右键按住/抬起 → TablePawn->SetOrbitHeld */
	UFUNCTION()
	void HandleOrbitStarted();

	UFUNCTION()
	void HandleOrbitStopped();

protected:
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_BJHit();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_BJStand();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_BJDouble();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_BJBet(int32 Tier);

	int32 ResolvePlayerIndex() const;

	/** 桌面视角上下文（滚轮缩放 + 右键环绕；主键占位不绑定——21点无点击拾取） */
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> TableContext;

	/** BuildTableContext 出参：主键占位（不绑定，避免与牌类键位冲突） */
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Primary;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Zoom;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Look;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Orbit;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> InputContext;

	/** BuildCardContext Play/Pass 出参：独立未绑定占位动作（BUG-3：旧写法复用 IA_Hit 导致 B 键同时触发要牌+停牌） */
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Play;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Pass;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Hit;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Stand;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Double;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Bet1;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Bet2;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Bet3;
};
