// Copyright Cooker. All Rights Reserved.

#include "Solvers/CGAS_AttributeLibrary.h"
#include "Data/CGAS_AttributeRegistry.h"
#include "Components/SGAS_NPCComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystemInterface.h"
#include "AbilitySystemComponent.h"

TScriptInterface<ICGAS_AttributeSource> UCGAS_AttributeLibrary::FindAttributeSource(AActor* TargetActor)
{
	if (!IsValid(TargetActor)) return nullptr;

	// 1. 优先检查 TargetActor 本身是否实现接口
	if (TargetActor->GetClass()->ImplementsInterface(UCGAS_AttributeSource::StaticClass()))
	{
		return TScriptInterface<ICGAS_AttributeSource>(TargetActor);
	}

	// [CGAS-P2-09] 确定性优先级解析，消除 Actor::GetComponents TSet 遍历顺序随机性：
	// 同时解析 SimComp 与 ASC，兼顾纯 FullGAS、纯 SimGAS、晋升/降级 SimNPC 以及双挂休眠 SimComp 的原生 FullGAS 角色
	USGAS_NPCComponent* SimComp = TargetActor->FindComponentByClass<USGAS_NPCComponent>();
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(TargetActor);
	const bool bHasInterfaceASC = ASC && ASC->GetClass()->ImplementsInterface(UCGAS_AttributeSource::StaticClass());
	const bool bASCHasAttributes = bHasInterfaceASC && !ASC->GetSpawnedAttributes().IsEmpty();

	// 2. 若挂载 SimGAS 组件且未晋升：当 ASC 未挂载属性集，或 SimComp 已配置（StatRegistry / ReplicatedInitData，含降级后残留空闲 ASC 的 NPC）时优先返回 SimComp
	if (SimComp && !SimComp->IsPromotedToFullGAS())
	{
		const bool bSimCompConfigured = (SimComp->StatRegistry != nullptr)
			|| !SimComp->GetReplicatedPawnInitData().ClassInfo.IsNull();
		if (!bASCHasAttributes || bSimCompConfigured)
		{
			return TScriptInterface<ICGAS_AttributeSource>(SimComp);
		}
	}

	// 3. 通过 GAS 标准路径返回实现接口的 ASC（同时兼容 PlayerState 承载的 ASC 与 Actor 直挂 ASC）
	if (bHasInterfaceASC)
	{
		return TScriptInterface<ICGAS_AttributeSource>(ASC);
	}

	// 4. 若为 Pawn，检查其 PlayerState 及其组件
	if (const APawn* Pawn = Cast<APawn>(TargetActor))
	{
		if (APlayerState* PS = Pawn->GetPlayerState())
		{
			if (PS->GetClass()->ImplementsInterface(UCGAS_AttributeSource::StaticClass()))
			{
				return TScriptInterface<ICGAS_AttributeSource>(PS);
			}

			if (UActorComponent* PSComp = PS->FindComponentByInterface(UCGAS_AttributeSource::StaticClass()))
			{
				return TScriptInterface<ICGAS_AttributeSource>(PSComp);
			}
		}
	}

	// 5. 检查 TargetActor 上其他自定义实现接口的组件（按组件 FName 字典序确定性挑选，跳过 SimComp）
	TInlineComponentArray<UActorComponent*, 8> Comps;
	TargetActor->GetComponents(Comps);
	UActorComponent* BestCustomComp = nullptr;
	for (UActorComponent* Comp : Comps)
	{
		if (!Comp || Comp == SimComp) continue;
		if (!Comp->GetClass()->ImplementsInterface(UCGAS_AttributeSource::StaticClass())) continue;
		if (!BestCustomComp || Comp->GetFName().FastLess(BestCustomComp->GetFName()))
		{
			BestCustomComp = Comp;
		}
	}
	if (BestCustomComp) return TScriptInterface<ICGAS_AttributeSource>(BestCustomComp);

	// 6. 兜底：若已晋升但 ASC 尚未就绪，回退到 SimComp
	if (SimComp) return TScriptInterface<ICGAS_AttributeSource>(SimComp);

	return nullptr;
}

bool UCGAS_AttributeLibrary::GetAttributeValue(AActor* TargetActor, FGameplayTag AttrId, float& OutValue)
{
	OutValue = 0.0f;
	TScriptInterface<ICGAS_AttributeSource> Source = FindAttributeSource(TargetActor);
	if (!Source.GetInterface()) return false;
	return Source->GetAttributeValue(AttrId, OutValue);
}

bool UCGAS_AttributeLibrary::GetAttributeNormalized(AActor* TargetActor, FGameplayTag AttrId, float& OutNormalized)
{
	OutNormalized = 0.0f;
	TScriptInterface<ICGAS_AttributeSource> Source = FindAttributeSource(TargetActor);
	if (!Source.GetInterface()) return false;
	return Source->GetAttributeNormalized(AttrId, OutNormalized);
}

bool UCGAS_AttributeLibrary::HasStateTag(AActor* TargetActor, FGameplayTag Tag)
{
	TScriptInterface<ICGAS_AttributeSource> Source = FindAttributeSource(TargetActor);
	if (!Source.GetInterface()) return false;
	return Source->HasStateTag(Tag);
}

bool UCGAS_AttributeLibrary::FormatAttributeValue(const UCGAS_AttributeRegistry* Registry, FGameplayTag AttrId, float Value, FText& OutFormatted)
{
	if (!Registry) return false;
	return Registry->FormatValue(AttrId, Value, OutFormatted);
}

bool UCGAS_AttributeLibrary::ClampAttributeValue(const UCGAS_AttributeRegistry* Registry, FGameplayTag AttrId, float Value, float& OutClamped)
{
	if (!Registry) return false;
	return Registry->ClampValue(AttrId, Value, OutClamped);
}

bool UCGAS_AttributeLibrary::GetAttributeDefaultValue(const UCGAS_AttributeRegistry* Registry, FGameplayTag AttrId, float& OutDefaultValue)
{
	if (!Registry) return false;
	return Registry->GetDefaultValue(AttrId, OutDefaultValue);
}
