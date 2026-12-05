// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_PlayerControllerBase.h"
#include "Types/MGC_ShooterTypes.h"
#include "MGC_ShooterPlayerController.generated.h"

class UInputAction;
class UInputMappingContext;

/**
 * 《射击对决》PlayerController：只转发"意图"（开火请求/换弹/选枪），
 * 射速、弹药、命中全部服务器裁决（客户端从不发结果）。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_ShooterPlayerController : public AMGC_PlayerControllerBase
{
	GENERATED_BODY()

public:
	virtual void SetupInputComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	/** 客户端入口：上报开火意图（按下沿/按住/松开由 Character 组装） */
	UFUNCTION(BlueprintCallable, Category = "MGC|Shooter")
	void SendFireCommand(UPARAM(ref) const FMGC_ShooterFireCommand& Command)
	{
		// 按下沿或松开扳机走 Reliable 保证必达；按住保活走 Unreliable 避免可靠通道队头阻塞
		if (Command.bTriggerDown || !Command.bTriggerHeld)
		{
			Server_Fire(Command);
		}
		else
		{
			Server_FireKeepalive(Command);
		}
	}

	/** 客户端入口：请求换弹 */
	UFUNCTION(BlueprintCallable, Category = "MGC|Shooter")
	void RequestReload() { Server_Reload(); }

	/** 客户端入口：配装期选主武器（服务器校验重武器上限） */
	UFUNCTION(BlueprintCallable, Category = "MGC|Shooter")
	void SelectWeapon(FName WeaponId) { Server_SelectWeapon(WeaponId); }

	/** 客户端入口：上报开镜状态（服务器用于移速与散布裁决） */
	UFUNCTION(BlueprintCallable, Category = "MGC|Shooter")
	void SetAds(bool bNewAds) { Server_SetAds(bNewAds); }

	// ---------------- 命中反馈（服务器命中事件桥调用；纯本地表现，Unreliable 允许丢弃） ----------------

	/** 服务器→攻击者：命中确认（准星方向弹着点 "HIT -X" 金字） */
	UFUNCTION(Client, Unreliable)
	void Client_HitConfirm(const FMGC_ShooterDamageFeedback& Feedback);

	/** 服务器→受害者（击杀时攻击者也收）：头顶 "-X HP" 红字；击杀为受害者位置 "ELIMINATED" 红大字 */
	UFUNCTION(Client, Unreliable)
	void Client_TookDamage(const FMGC_ShooterDamageFeedback& Feedback);

protected:
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_Fire(const FMGC_ShooterFireCommand& Command);

	UFUNCTION(Server, Unreliable, WithValidation)
	void Server_FireKeepalive(const FMGC_ShooterFireCommand& Command);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_Reload();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SelectWeapon(FName WeaponId);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SetAds(bool bNewAds);

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> LoadoutContext;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInputAction>> LoadoutActions;
};
