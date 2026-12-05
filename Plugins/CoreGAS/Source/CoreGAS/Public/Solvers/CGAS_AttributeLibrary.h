// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "GameplayTagContainer.h"
#include "Ports/CGAS_AttributeSourceInterface.h"
#include "CGAS_AttributeLibrary.generated.h"

/**
 * 统一属性门面蓝图函数库 (WP2.3)
 *
 * 允许上层 UI/蓝图系统直接向任意 AActor* 查询属性与状态标签，
 * 内部自动解析其所属的 FullGAS ASC 或 SimGAS NPCComponent。
 */
UCLASS()
class COREGAS_API UCGAS_AttributeLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 从指定的 Actor 解析其持有的 ICGAS_AttributeSource 门面。
	 * 检索顺序：Actor 本身 -> Actor 组件 -> PlayerState -> ASC。
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|Attributes")
	static TScriptInterface<ICGAS_AttributeSource> FindAttributeSource(AActor* TargetActor);

	/**
	 * 从目标 Actor 读取指定属性绝对值。
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Attributes")
	static bool GetAttributeValue(AActor* TargetActor, UPARAM(meta = (Categories = "Attribute,Sim.Stat")) FGameplayTag AttrId, float& OutValue);

	/**
	 * 从目标 Actor 读取指定属性归一化比例 (0.0f ~ 1.0f)。
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Attributes")
	static bool GetAttributeNormalized(AActor* TargetActor, UPARAM(meta = (Categories = "Attribute,Sim.Stat")) FGameplayTag AttrId, float& OutNormalized);

	/**
	 * 查询目标 Actor 是否拥有指定的状态标签。
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|Attributes")
	static bool HasStateTag(AActor* TargetActor, UPARAM(meta = (Categories = "State,Sim,Status,CoreGAS")) FGameplayTag Tag);

	/**
	 * 使用属性注册表对指定属性数值进行文本格式化。
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|Attributes")
	static bool FormatAttributeValue(const class UCGAS_AttributeRegistry* Registry, UPARAM(meta = (Categories = "Attribute,Sim.Stat")) FGameplayTag AttrId, float Value, FText& OutFormatted);

	/**
	 * 使用属性注册表对指定属性数值按 ClampPolicy 进行截断。
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|Attributes")
	static bool ClampAttributeValue(const class UCGAS_AttributeRegistry* Registry, UPARAM(meta = (Categories = "Attribute,Sim.Stat")) FGameplayTag AttrId, float Value, float& OutClamped);

	/**
	 * 从属性注册表中获取指定属性的默认初始值。
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|Attributes")
	static bool GetAttributeDefaultValue(const class UCGAS_AttributeRegistry* Registry, UPARAM(meta = (Categories = "Attribute,Sim.Stat")) FGameplayTag AttrId, float& OutDefaultValue);
};
