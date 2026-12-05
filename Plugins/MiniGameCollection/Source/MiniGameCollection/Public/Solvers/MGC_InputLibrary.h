// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "MGC_InputLibrary.generated.h"

class UInputAction;
class UInputMappingContext;
class APlayerController;

/**
 * 小游戏输入构建工具：在代码里动态构造 EnhancedInput 的 IA/IMC（键位映射内建），
 * 使纯 C++ 小游戏角色无需项目侧任何 Input 资产即可被操控，
 * 也天然遵守"大厅独占 IMC 屏蔽"架构（只有小游戏自己的 PC/Pawn 会添加本上下文）。
 */
UCLASS()
class MINIGAMECOLLECTION_API UMGC_InputLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** 构建基础移动上下文（WASD/手柄左摇杆 + 跳跃），返回 IMC；Out 参数带回动作实例（Outer 归调用者） */
	static UInputMappingContext* BuildMoveContext(UObject* Outer, TObjectPtr<UInputAction>& OutMove, TObjectPtr<UInputAction>& OutJump);

	/** 构建射击上下文（移动/视角/开火/开镜/换弹/跳跃），返回 IMC；Out 参数带回动作实例 */
	static UInputMappingContext* BuildShooterContext(UObject* Outer, TObjectPtr<UInputAction>& OutMove, TObjectPtr<UInputAction>& OutLook, TObjectPtr<UInputAction>& OutFire, TObjectPtr<UInputAction>& OutAds, TObjectPtr<UInputAction>& OutReload, TObjectPtr<UInputAction>& OutJump);

	/** 构建桌面视角上下文（滚轮缩放 Axis1D + 主键点击 + 鼠标增量 Axis2D + 右键拖拽），返回 IMC；Out 参数带回动作实例 */
	static UInputMappingContext* BuildTableContext(UObject* Outer, TObjectPtr<UInputAction>& OutZoom, TObjectPtr<UInputAction>& OutPrimary, TObjectPtr<UInputAction>& OutLook, TObjectPtr<UInputAction>& OutOrbit);

	/**
	 * 构建牌类上下文：出牌(Space/X)、过牌(P/B)、要牌(H/A)、停牌(S/B)、双倍(D/Y)、下注档(1/2/3)。
	 * 两款牌局各自只绑定自己需要的动作，共用键不冲突。返回 IMC；Out 参数带回动作实例。
	 */
	static UInputMappingContext* BuildCardContext(UObject* Outer,
		TObjectPtr<UInputAction>& OutPlay, TObjectPtr<UInputAction>& OutPass,
		TObjectPtr<UInputAction>& OutHit, TObjectPtr<UInputAction>& OutStand, TObjectPtr<UInputAction>& OutDouble,
		TObjectPtr<UInputAction>& OutBid1, TObjectPtr<UInputAction>& OutBid2, TObjectPtr<UInputAction>& OutBid3);

	/** 把上下文加到本地玩家（服务器端 PC 无 LocalPlayer，自动跳过） */
	static void AddContextToLocalPlayer(UInputMappingContext* Context, APlayerController* PlayerController, int32 Priority = 0);

	/** 从本地玩家移除上下文 */
	static void RemoveContextFromLocalPlayer(UInputMappingContext* Context, APlayerController* PlayerController);
};
