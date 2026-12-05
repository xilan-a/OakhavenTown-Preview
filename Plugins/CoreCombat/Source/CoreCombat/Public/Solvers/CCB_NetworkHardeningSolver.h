// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Types/CCB_WeaponRuntimeState.h"
#include "CCB_NetworkHardeningSolver.generated.h"

/**
 * 网络异常场景、序列号回绕与监听服务器加固解算器 (WP6.5)
 */
UCLASS()
class CORECOMBAT_API UCCB_NetworkHardeningSolver : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 安全判定 16 位循环序列号的新旧 (支持 0xFFFF -> 0x0000 边界回绕)
	 * @return 当 NewSeq 逻辑上晚于 OldSeq 时返回 true
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Network")
	static bool IsSequenceNewerU16(int32 NewSeq, int32 OldSeq);

	/**
	 * 计算 32 位毫秒时钟有符号增量 (支持 uint32 49.7 天边界自然回绕；Current < Previous 时返回负值)
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Network")
	static int32 ComputeClockDeltaU32(int64 CurrentMs, int64 PreviousMs);

	/**
	 * 监听服务器 (Listen Server) 房主路径审计:
	 * 当同时具备 Authority 且为本地主控时，旁路预测与网络 RPC，直接执行权威逻辑
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Network")
	static bool ShouldBypassPredictionRpc(bool bHasAuthority, bool bIsLocallyControlled);

	/**
	 * 校验断线重连前后武器状态 Blob 序列化的无损一致性
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Network")
	static bool VerifyReconnectionBlobParity(
		const FCCB_WeaponPublicState& SourceState,
		const FCCB_WeaponPublicState& RestoredState);
};
