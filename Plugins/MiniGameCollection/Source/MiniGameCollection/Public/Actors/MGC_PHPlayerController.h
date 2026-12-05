// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_PlayerControllerBase.h"
#include "MGC_PHPlayerController.generated.h"

class AMGC_PHPlayerState;

/**
 * 《物品躲猫猫》PlayerController：只转发"意图"（猎人开火/伪装者变身/定格锁定），
 * 命中、误射惩罚、距离与网格校验全部服务器裁决（客户端从不发结果）。
 *
 * 本地 Tick：躲藏期猎人黑屏（不许偷看变身过程），其余阶段正常画面。
 * 打磨波（本地表现，零新增复制通道）：每帧轮询各伪装者 PS 的复制血量/存活——
 * 受击头顶红 "-N" + 白 "HP cur/max"（1.5s）、阵亡其位置红大字 "CAUGHT!"（各端各自生成 → 全场可见）。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_PHPlayerController : public AMGC_PlayerControllerBase
{
	GENERATED_BODY()

public:
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ---------------- 服务端 RPC（客户端 Character 输入直接调用） ----------------

	/** 猎人开火意图：服务器从其 Pawn 视点射线裁决命中/误射 */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_PHFire();

	/** 伪装者变身请求：Target 为本地射线选中的道具 Actor（服务端复核标签/距离/网格） */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_PHMorph(AActor* TargetProp);

	/** 伪装者定格锁定切换（服务端写入角色 bPropLocked） */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_PHSetPropLocked(bool bLocked);

	// ---------------- 客户端回执（服务端拒绝反馈） ----------------

	/** 变身被服务端拒绝（距离过远）：本地头顶提示 + 控制台消息（审计 P5 静默死区回执） */
	UFUNCTION(Client, Reliable)
	void Client_PHMorphRejected();

protected:
	/** 血量/存活轮询快照（首帧只建快照不出反馈） */
	struct FPHHealthSnapshot
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		bool bAlive = false;
		bool bValid = false;
	};

	/**
	 * 每帧对比所有伪装者 PS 的复制血量/存活（本地端）：
	 * 阵亡（存活→否）→ 其位置 "CAUGHT!" 红大字；血量下降（变身换上限除外）→ 头顶红 "-N" + 白 "HP cur/max"。
	 * 键用弱引用：PlayerState 销毁后残留键不命中新对象，仅重连场景有微量残留可忽略。
	 */
	void PollHealthFeedback();

	TMap<TWeakObjectPtr<const AMGC_PHPlayerState>, FPHHealthSnapshot> HealthSnapshots;
};
