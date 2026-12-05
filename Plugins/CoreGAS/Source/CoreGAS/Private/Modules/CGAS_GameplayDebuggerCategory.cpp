// Copyright Cooker. All Rights Reserved.

#include "Modules/CGAS_GameplayDebuggerCategory.h"

#if WITH_GAMEPLAY_DEBUGGER

#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Solvers/CGAS_AttributeLibrary.h"
#include "Ports/CGAS_AttributeSourceInterface.h"
#include "Actors/CGAS_CharacterBase.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_TagRegistry.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystemInterface.h"

namespace
{
	FString ResolveSoftClassInfoName(const TSoftObjectPtr<UCGAS_CharacterClassInfo>& SoftInfo, const UCGAS_CharacterClassInfo* HardInfo)
	{
		if (const UCGAS_CharacterClassInfo* Loaded = SoftInfo.Get())
		{
			return Loaded->GetName();
		}
		if (!SoftInfo.IsNull())
		{
			return SoftInfo.GetAssetName();
		}
		return HardInfo ? HardInfo->GetName() : FString();
	}
}

void FCGAS_GameplayDebuggerCategory::FRepData::Serialize(FArchive& Ar)
{
	Ar << ActorName;
	Ar << ModeName;
	Ar << ClassInfoName;
	Ar << StatLines;
	Ar << TagLines;
	Ar << bValidActor;
}

FCGAS_GameplayDebuggerCategory::FCGAS_GameplayDebuggerCategory()
{
	bShowOnlyWithDebugActor = false;
	// [CGAS-P1-10] 注册数据包网络复制，使联机客户端 GameplayDebugger 可正确同步服务端采集数据
	SetDataPackReplication<FRepData>(&Data);
}

TSharedRef<FGameplayDebuggerCategory> FCGAS_GameplayDebuggerCategory::MakeInstance()
{
	return MakeShareable(new FCGAS_GameplayDebuggerCategory());
}

void FCGAS_GameplayDebuggerCategory::CollectData(APlayerController* OwnerPC, AActor* DebugActor)
{
	Data = FRepData();
	if (!DebugActor) return;

	Data.bValidActor = true;
	Data.ActorName = DebugActor->GetName();

	TScriptInterface<ICGAS_AttributeSource> Source = UCGAS_AttributeLibrary::FindAttributeSource(DebugActor);
	if (!Source)
	{
		Data.ModeName = TEXT("Non-CoreGAS Actor");
		return;
	}

	// 1. 优先判定是否为未晋升的 SimulatedNPC
	USGAS_NPCComponent* NPCComp = DebugActor->FindComponentByClass<USGAS_NPCComponent>();
	if (NPCComp && !NPCComp->IsPromotedToFullGAS())
	{
		Data.ModeName = TEXT("SimulatedNPC (Lightweight)");
		// [CGAS-P1-10] 优先读取已同步的 GetReplicatedPawnInitData().ClassInfo，兼容未加载软引用
		Data.ClassInfoName = ResolveSoftClassInfoName(NPCComp->GetReplicatedPawnInitData().ClassInfo, NPCComp->CharacterClassInfo);

		for (uint8 i = 0; i < static_cast<uint8>(ESGAS_Stat::MAX_STATS); ++i)
		{
			const ESGAS_Stat Stat = static_cast<ESGAS_Stat>(i);
			const uint8 RawVal = NPCComp->GetStat(Stat);
			const float NormVal = NPCComp->GetStatNormalized(Stat);
			const FString StatName = UEnum::GetValueAsString(Stat);
			const FString ShortName = StatName.RightChop(StatName.Find(TEXT("::")) + 2);
			Data.StatLines.Add(FString::Printf(TEXT("%s: %d (%.0f%%)"), *ShortName, RawVal, NormVal * 100.0f));
		}

		const FSGAS_TagMask Mask = NPCComp->GetActiveSimTags();
		if (const USGAS_TagRegistry* TagReg = NPCComp->TagRegistry)
		{
			for (const FSGAS_TagBinding& Binding : TagReg->TagBindings)
			{
				if (Mask.Has(Binding.Bit))
				{
					Data.TagLines.Add(FString::Printf(TEXT("[%s (Bit %d)]"), *Binding.Tag.ToString(), Binding.Bit));
				}
			}
		}
		return;
	}

	// 2. 判定是否为 FullGAS
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(DebugActor);
	if (ASC)
	{
		Data.ModeName = NPCComp
			? TEXT("FullGAS (Promoted from Sim)")
			: TEXT("FullGAS (Heavyweight ASC)");

		if (NPCComp)
		{
			Data.ClassInfoName = ResolveSoftClassInfoName(NPCComp->GetReplicatedPawnInitData().ClassInfo, NPCComp->CharacterClassInfo);
		}
		else if (const ACGAS_CharacterBase* CharBase = Cast<ACGAS_CharacterBase>(DebugActor))
		{
			Data.ClassInfoName = ResolveSoftClassInfoName(CharBase->GetReplicatedCharacterInitData().ClassInfo, nullptr);
			if (Data.ClassInfoName.IsEmpty())
			{
				Data.ClassInfoName = ResolveSoftClassInfoName(CharBase->CharacterClassInfoSoft, nullptr);
			}
		}
		
		// 收集主要 GameplayTags
		FGameplayTagContainer OwnedTags;
		ASC->GetOwnedGameplayTags(OwnedTags);
		for (const FGameplayTag& Tag : OwnedTags)
		{
			Data.TagLines.Add(Tag.ToString());
		}

		// 收集主要常见属性
		TArray<FGameplayAttribute> Attributes;
		ASC->GetAllAttributes(Attributes);
		for (const FGameplayAttribute& Attr : Attributes)
		{
			const float Val = ASC->GetNumericAttribute(Attr);
			Data.StatLines.Add(FString::Printf(TEXT("%s: %.1f"), *Attr.GetName(), Val));
		}
		return;
	}

	Data.ModeName = TEXT("Generic AttributeSource");
}

void FCGAS_GameplayDebuggerCategory::DrawData(APlayerController* OwnerPC, FGameplayDebuggerCanvasContext& CanvasContext)
{
	if (!Data.bValidActor)
	{
		CanvasContext.Printf(TEXT("{yellow}CoreGAS: No Actor Selected."));
		return;
	}

	CanvasContext.Printf(TEXT("{cyan}=== CoreGAS Debugger: {green}%s {cyan}=== (Mode: {yellow}%s{cyan})"), *Data.ActorName, *Data.ModeName);
	if (!Data.ClassInfoName.IsEmpty())
	{
		CanvasContext.Printf(TEXT("ClassInfo: {white}%s"), *Data.ClassInfoName);
	}

	// 绘制属性列表
	if (Data.StatLines.Num() > 0)
	{
		CanvasContext.Printf(TEXT("{white}--- Attributes / Stats ---"));
		FString Row;
		for (int32 i = 0; i < Data.StatLines.Num(); ++i)
		{
			Row += Data.StatLines[i] + TEXT("  ");
			if ((i + 1) % 4 == 0 || i == Data.StatLines.Num() - 1)
			{
				CanvasContext.Printf(TEXT("  {cyan}%s"), *Row);
				Row.Empty();
			}
		}
	}

	// 绘制标签列表
	if (Data.TagLines.Num() > 0)
	{
		CanvasContext.Printf(TEXT("{white}--- Active Tags (%d) ---"), Data.TagLines.Num());
		FString TagRow;
		for (int32 i = 0; i < Data.TagLines.Num(); ++i)
		{
			TagRow += Data.TagLines[i] + TEXT(" ");
			if ((i + 1) % 3 == 0 || i == Data.TagLines.Num() - 1)
			{
				CanvasContext.Printf(TEXT("  {yellow}%s"), *TagRow);
				TagRow.Empty();
			}
		}
	}
	else
	{
		CanvasContext.Printf(TEXT("{grey}Active Tags: None"));
	}
}

#endif // WITH_GAMEPLAY_DEBUGGER
