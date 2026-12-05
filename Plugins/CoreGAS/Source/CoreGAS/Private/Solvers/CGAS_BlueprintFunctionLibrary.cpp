#include "Solvers/CGAS_BlueprintFunctionLibrary.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Modules/CGAS_CharacterInitializer.h"
#include "Types/CGAS_Tags.h"
#include "GameplayEffect.h"

void UCGAS_BlueprintFunctionLibrary::InitializeCharacterClassInfo(AActor* AvatarActor, UCGAS_AbilitySystemComponent* ASC, UCGAS_CharacterClassInfo* ClassInfo, int32 Level)
{
	if (!AvatarActor || !ASC || !ClassInfo) return;
	if (!AvatarActor->HasAuthority()) return;

	if (!ensureMsgf(ASC->AbilityActorInfo.IsValid() && ASC->AbilityActorInfo->OwnerActor.IsValid(),
		TEXT("[CoreGAS] InitializeCharacterClassInfo called before UCGAS_AbilitySystemComponent::InitAbilityActorInfo. Avatar=%s"),
		*GetNameSafe(AvatarActor)))
	{
		return;
	}

	UCGAS_CharacterInitializer::ApplyClassInfoAttributeDefaults(AvatarActor, ASC, ClassInfo, Level);
	UCGAS_CharacterInitializer::GrantClassInfoAbilities(ASC, ClassInfo, Level);
}

void UCGAS_BlueprintFunctionLibrary::HandleDeath(UCGAS_AbilitySystemComponent* ASC, bool bClearAbilities)
{
	if (!ASC) return;

	const AActor* Owner = ASC->GetOwnerActor();
	if (!Owner || !Owner->HasAuthority()) return;

	ASC->CancelAllAbilities();

	// [CGAS-P1-13] 清理非持久化的持续型效果（如 HoT/DoT），避免死亡后持续治疗误复活或残余跳伤
	FGameplayEffectQuery ClearOnDeathQuery;
	ClearOnDeathQuery.CustomMatchDelegate.BindLambda([](const FActiveGameplayEffect& ActiveEffect) -> bool
	{
		FGameplayTagContainer OwnedTags;
		ActiveEffect.Spec.GetAllGrantedTags(OwnedTags);
		FGameplayTagContainer AssetTags;
		ActiveEffect.Spec.GetAllAssetTags(AssetTags);
		return !OwnedTags.HasTag(CGAS_Tags::Persistence::SaveEffect) && !AssetTags.HasTag(CGAS_Tags::Persistence::SaveEffect);
	});
	ASC->RemoveActiveEffects(ClearOnDeathQuery);

	ASC->SetReplicatedLooseTagCount(CGAS_Tags::State::Dead, 1);

	if (bClearAbilities)
	{
		ASC->ClearAllAbilities();
	}
}

void UCGAS_BlueprintFunctionLibrary::HandleRespawn(AActor* AvatarActor, UCGAS_AbilitySystemComponent* ASC, UCGAS_CharacterClassInfo* ClassInfo, int32 Level, bool bRegrantAbilities)
{
	// [CGAS-P1-13] 前置校验 AvatarActor 与 ASC，避免先清标签/效果后因 Avatar 无效滞留半残复活态
	if (!IsValid(AvatarActor) || !ASC) return;

	const AActor* Owner = ASC->GetOwnerActor();
	if (!Owner || !Owner->HasAuthority()) return;

	ASC->SetReplicatedLooseTagCount(CGAS_Tags::State::Dead, 0);

	FGameplayEffectQuery RemoveAllQuery;
	ASC->RemoveActiveEffects(RemoveAllQuery);

	if (UCGAS_VitalSet* VitalSet = const_cast<UCGAS_VitalSet*>(ASC->GetSet<UCGAS_VitalSet>()))
	{
		VitalSet->ResetOutOfHealthState();
	}
	if (UCGAS_AttributeSet* LegacySet = const_cast<UCGAS_AttributeSet*>(ASC->GetSet<UCGAS_AttributeSet>()))
	{
		LegacySet->ResetOutOfHealthState();
	}

	if (ClassInfo)
	{
		if (bRegrantAbilities)
		{
			InitializeCharacterClassInfo(AvatarActor, ASC, ClassInfo, Level);
		}
		else
		{
			UCGAS_CharacterInitializer::ApplyClassInfoAttributeDefaults(AvatarActor, ASC, ClassInfo, Level);
		}
	}
}
