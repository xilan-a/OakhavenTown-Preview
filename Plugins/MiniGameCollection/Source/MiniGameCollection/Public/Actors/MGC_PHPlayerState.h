// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "MGC_PHPlayerState.generated.h"

/**
 * 《物品躲猫猫》PlayerState：队伍直接沿用基类 TeamId（0=伪装者 1=猎人），
 * 新增血量/血量上限/存活公开复制（客户端 UI 用）。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_PHPlayerState : public AMGC_PlayerStateBase
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---------------- 服务端写入 ----------------

	/** 服务端写入血量三元组（GameMode 每帧同步规则层权威值） */
	void ServerSetHealth(float InHp, float InMaxHp, bool bInAlive)
	{
		Hp = InHp;
		MaxHp = InMaxHp;
		bAlive = bInAlive;
	}

	// ---------------- 各端读取（客户端 UI 用） ----------------

	UFUNCTION(BlueprintPure, Category = "MGC|PropHunt")
	float GetHp() const { return Hp; }

	UFUNCTION(BlueprintPure, Category = "MGC|PropHunt")
	float GetMaxHp() const { return MaxHp; }

	UFUNCTION(BlueprintPure, Category = "MGC|PropHunt")
	bool IsAlive() const { return bAlive; }

protected:
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|PropHunt")
	float Hp = 0.f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|PropHunt")
	float MaxHp = 0.f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|PropHunt")
	bool bAlive = false;
};
