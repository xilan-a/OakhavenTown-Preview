// Copyright Cooker Project. All Rights Reserved.

#include "AI/EGA_SmartObjectSkillData.h"

#include "Data/EGA_SkillDataAsset.h"
#include "SmartObjectDefinition.h"

FSmartObjectDefinitionDataProxy FEGA_SmartObjectSkillDefinitionData::ToDefinitionDataProxy() const
{
	return FSmartObjectDefinitionDataProxy::Make<FEGA_SmartObjectSkillDefinitionData>(*this);
}

bool FEGA_SmartObjectSkillDefinitionData::ExtractSkillsFromSmartObjectDefinition(
	const USmartObjectDefinition* Definition,
	int32 SlotIndex,
	TArray<const UEGA_SkillDataAsset*>& OutSkills,
	FGameplayTag& OutLocationTag)
{
	return ::ExtractSkillsFromSmartObjectDefinition(Definition, SlotIndex, OutSkills, OutLocationTag);
}

bool ExtractSkillsFromSmartObjectDefinition(
	const USmartObjectDefinition* Definition,
	int32 SlotIndex,
	TArray<const UEGA_SkillDataAsset*>& OutSkills,
	FGameplayTag& OutLocationTag)
{
	OutSkills.Reset();
	OutLocationTag = FGameplayTag();

	if (!IsValid(Definition)) return false;

	const FEGA_SmartObjectSkillDefinitionData* ObjectSkillData =
		Definition->GetDefinitionDataPtr<FEGA_SmartObjectSkillDefinitionData>();

	const FEGA_SmartObjectSkillDefinitionData* SlotSkillData = nullptr;
	if (Definition->IsValidSlotIndex(SlotIndex))
	{
		SlotSkillData = Definition->GetSlot(SlotIndex).GetDefinitionDataPtr<FEGA_SmartObjectSkillDefinitionData>();
	}

	if (!ObjectSkillData && !SlotSkillData) return false;

	if (ObjectSkillData)
	{
		if (ObjectSkillData->StationLocationTag.IsValid())
		{
			OutLocationTag = ObjectSkillData->StationLocationTag;
		}
		for (const TObjectPtr<UEGA_SkillDataAsset>& SkillPtr : ObjectSkillData->ProgressiveSkills)
		{
			if (IsValid(SkillPtr))
			{
				OutSkills.AddUnique(SkillPtr.Get());
			}
		}
	}

	if (SlotSkillData)
	{
		if (SlotSkillData->StationLocationTag.IsValid())
		{
			OutLocationTag = SlotSkillData->StationLocationTag;
		}
		for (const TObjectPtr<UEGA_SkillDataAsset>& SkillPtr : SlotSkillData->ProgressiveSkills)
		{
			if (IsValid(SkillPtr))
			{
				OutSkills.AddUnique(SkillPtr.Get());
			}
		}
	}

	return true;
}
