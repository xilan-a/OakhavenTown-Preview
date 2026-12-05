// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CGAS_StateTreePromotionLibrary.generated.h"

class AActor;
class UCGAS_CharacterClassInfo;

/**
 * 专为 StateTree 状态机过渡、Task 或行为树准备的 CoreGAS 双模式动态晋升与降级函数库 (WP5.4)
 */
UCLASS()
class COREGAS_API UCGAS_StateTreePromotionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 将 NPC 动态晋升为 FullGAS 模式 (挂载 ASC，授予属性集与能力，迁移 Tag 状态，挂起轻量模拟)
	 * 可在 StateTree Transition 或 EnterState 节点直接调用
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|StateTree", meta = (DefaultToSelf = "TargetActor"))
	static bool PromoteToFullGAS(AActor* TargetActor, UCGAS_CharacterClassInfo* ClassInfo = nullptr);

	/**
	 * 将 NPC 从 FullGAS 降级回 SimGAS 模式 (回写状态 Tag，清理能力，恢复轻量模拟)
	 * 可在 StateTree Transition 或 ExitState 节点直接调用
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|StateTree", meta = (DefaultToSelf = "TargetActor"))
	static bool DemoteToSimGAS(AActor* TargetActor, UCGAS_CharacterClassInfo* ClassInfo = nullptr);

	/** 判定目标 Actor 当前是否处于 FullGAS 模式 (拥有激活的 ASC 且 Sim 模拟被挂起) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|StateTree", meta = (DefaultToSelf = "TargetActor"))
	static bool IsFullGAS(const AActor* TargetActor);

	/** 判定目标 Actor 当前是否处于 SimGAS 模式 (拥有轻量 NPCComponent 且 Sim 处于激活模拟状态) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|StateTree", meta = (DefaultToSelf = "TargetActor"))
	static bool IsSimGAS(const AActor* TargetActor);
};
