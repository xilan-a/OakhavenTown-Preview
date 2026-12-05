#include "Library/CCB_EditorAssetLibrary.h"

FGameplayTag UCCB_EditorAssetLibrary::RequestGameplayTag(FName TagName, bool bErrorIfNotFound)
{
	return FGameplayTag::RequestGameplayTag(TagName, bErrorIfNotFound);
}

FGameplayTagContainer UCCB_EditorAssetLibrary::MakeGameplayTagContainer(
	const TArray<FName>& TagNames,
	bool bErrorIfNotFound)
{
	FGameplayTagContainer Result;
	for (const FName TagName : TagNames)
	{
		const FGameplayTag Tag = RequestGameplayTag(TagName, bErrorIfNotFound);
		if (Tag.IsValid()) Result.AddTag(Tag);
	}
	return Result;
}
