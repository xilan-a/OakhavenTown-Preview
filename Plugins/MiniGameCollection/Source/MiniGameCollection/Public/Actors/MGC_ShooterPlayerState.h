// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "MGC_ShooterPlayerState.generated.h"

/**
 * 《射击对决》PlayerState：血量/存活/战绩公开复制；
 * 弹药仅同步给 Owner（对手不需要知道你的弹量，见方案 §8.3）。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_ShooterPlayerState : public AMGC_PlayerStateBase
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---------------- 服务端写入 ----------------

	void ServerSetCombatState(float InHealth, bool bInAlive);
	void ServerAddKill() { ++Kills; }
	void ServerAddDeath() { ++Deaths; }
	void ServerSetLoadout(FName WeaponId) { CurrentWeaponId = WeaponId; }
	void ServerSetAmmo(int32 InMag, int32 InReserve, bool bInReloading = false) { MagAmmo = InMag; ReserveAmmo = InReserve; bReloading = bInReloading; }
	void ServerSetAds(bool bInAds) { bAds = bInAds; }

	// ---------------- 查询 ----------------

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	float GetHealth() const { return Health; }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	bool IsAlive() const { return bAlive; }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	int32 GetKills() const { return Kills; }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	int32 GetDeaths() const { return Deaths; }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	FName GetCurrentWeaponId() const { return CurrentWeaponId; }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	bool IsAds() const { return bAds; }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	int32 GetMagAmmo() const { return MagAmmo; }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	int32 GetReserveAmmo() const { return ReserveAmmo; }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	bool IsReloading() const { return bReloading; }

protected:
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	float Health = 0.f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	bool bAlive = false;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	int32 Kills = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	int32 Deaths = 0;

	/** 当前武器（回合冻结期锁定） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	FName CurrentWeaponId;

	/** 开镜中（公开复制：移速/表现各端可见） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	bool bAds = false;

	/** 弹匣 / 备弹 / 换弹态（仅 Owner 可见） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	int32 MagAmmo = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	int32 ReserveAmmo = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	bool bReloading = false;
};
