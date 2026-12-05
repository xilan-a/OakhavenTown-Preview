// Copyright Cooker. All Rights Reserved.

#pragma once

#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerState.h"
#include "AbilitySystemInterface.h"

/**
 * 统一标准属性访问宏，生成 Get/Set/Init 以及静态 PropertyGetter 函数。
 * 使用方式：
 *   UPROPERTY(...)
 *   FGameplayAttributeData Health;
 *   ATTRIBUTE_ACCESSORS(UMySet, Health)
 */
#define ATTRIBUTE_ACCESSORS(ClassName, PropertyName) \
	GAMEPLAYATTRIBUTE_PROPERTY_GETTER(ClassName, PropertyName) \
	GAMEPLAYATTRIBUTE_VALUE_GETTER(PropertyName) \
	GAMEPLAYATTRIBUTE_VALUE_SETTER(PropertyName) \
	GAMEPLAYATTRIBUTE_VALUE_INITTER(PropertyName)

namespace CGASAttributePrivate
{
	FORCEINLINE UAbilitySystemComponent* ResolveAbilitySystemComponent(const UAttributeSet* AttributeSet)
	{
		if (!AttributeSet) return nullptr;

		// 1. 安全向上查找 OwningActor，避免直接调用 AttributeSet->GetOwningActor() 因 GetOuter() 非 Actor (如 Component、Package 或 nullptr) 触发 CastChecked 致命崩溃
		const AActor* OwningActor = nullptr;
		for (const UObject* CurrentOuter = AttributeSet->GetOuter(); CurrentOuter; CurrentOuter = CurrentOuter->GetOuter())
		{
			if (const AActor* Actor = Cast<AActor>(CurrentOuter))
			{
				OwningActor = Actor;
				break;
			}
			if (const UActorComponent* Component = Cast<UActorComponent>(CurrentOuter))
			{
				OwningActor = Component->GetOwner();
				if (OwningActor) break;
			}
		}

		if (!OwningActor) return nullptr;

		// 2. 优先通过 AbilitySystemGlobals 从 OwningActor 解析（覆盖直接挂载 ASC 的 Actor 以及实现 IAbilitySystemInterface 的 PlayerState）
		if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(OwningActor)) return ASC;

		// 3. 若 OwningActor 为 Pawn，尝试提取 PlayerState 或 Controller->PlayerState 的 ASC
		if (const APawn* Pawn = Cast<APawn>(OwningActor))
		{
			if (const IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(Pawn->GetPlayerState())) return ASI->GetAbilitySystemComponent();
			if (const AController* Controller = Pawn->GetController())
			{
				if (const IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(Controller->PlayerState)) return ASI->GetAbilitySystemComponent();
				if (const IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(Controller)) return ASI->GetAbilitySystemComponent();
			}
		}

		return nullptr;
	}
}

/**
 * 安全的网络复制通知宏。
 * 当客户端在初次同步时尚未完成 PlayerState 绑定或 ASC 解析时，
 * 避免直接调用引擎内部的 GetOwningAbilitySystemComponentChecked() 触发 check(Result) 断言崩溃。
 */
#define CGAS_ATTRIBUTE_REPNOTIFY(ClassName, PropertyName, OldValue) \
{ \
	static FProperty* ThisProperty = FindFieldChecked<FProperty>(ClassName::StaticClass(), GET_MEMBER_NAME_CHECKED(ClassName, PropertyName)); \
	if (UAbilitySystemComponent* RepNotifyASC = CGASAttributePrivate::ResolveAbilitySystemComponent(this)) \
	{ \
		RepNotifyASC->SetBaseAttributeValueFromReplication(FGameplayAttribute(ThisProperty), PropertyName, OldValue); \
	} \
}
