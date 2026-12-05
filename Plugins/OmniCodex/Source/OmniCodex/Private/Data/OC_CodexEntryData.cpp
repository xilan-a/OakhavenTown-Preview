// Copyright Cooker Project. All Rights Reserved.

#include "Data/OC_CodexEntryData.h"

#include "Engine/Texture2D.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/Package.h"

const FPrimaryAssetType UOC_CodexEntryData::PrimaryAssetType(TEXT("CodexEntry"));
const FName UOC_CodexEntryData::EntryTagAssetRegistryTag(TEXT("OC_EntryTag"));
const FName UOC_CodexEntryData::CategoryTagAssetRegistryTag(TEXT("OC_CategoryTag"));
const FName UOC_CodexEntryData::RelatedItemTagAssetRegistryTag(TEXT("OC_RelatedItemTag"));
const FName UOC_CodexEntryData::UnlockOnFirstAcquisitionAssetRegistryTag(TEXT("OC_UnlockOnFirstAcquisition"));

UOC_CodexEntryData::UOC_CodexEntryData() = default;

FPrimaryAssetId UOC_CodexEntryData::GetPrimaryAssetId() const
{
	if (HasAnyFlags(RF_ClassDefaultObject)) return Super::GetPrimaryAssetId();
	return FPrimaryAssetId(PrimaryAssetType, GetFName());
}

void UOC_CodexEntryData::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);

	auto AddGameplayTag = [&Context](const FName RegistryTag, const FGameplayTag GameplayTag)
	{
		const FName TagName = GameplayTag.GetTagName();
		Context.AddTag(FAssetRegistryTag(
			RegistryTag,
			TagName.IsNone() ? FString() : TagName.ToString(),
			FAssetRegistryTag::TT_Alphabetical));
	};

	AddGameplayTag(EntryTagAssetRegistryTag, EntryTag);
	AddGameplayTag(CategoryTagAssetRegistryTag, CategoryTag);
	AddGameplayTag(RelatedItemTagAssetRegistryTag, RelatedItemTag);
	Context.AddTag(FAssetRegistryTag(
		UnlockOnFirstAcquisitionAssetRegistryTag,
		bUnlockOnFirstAcquisition ? TEXT("True") : TEXT("False"),
		FAssetRegistryTag::TT_Alphabetical));
}

void UOC_CodexEntryData::PostLoad()
{
#if WITH_EDITOR
	bool bMigratedLegacyIcon = false;
#endif

#if WITH_EDITORONLY_DATA
	// Preserve old assets without keeping two live UI authorities.
	// Migrate before Super::PostLoad() so UPrimaryDataAsset::UpdateAssetBundleData() captures IconThumbnail.
	if (IconThumbnail.IsNull() && IsValid(IconTexture))
	{
		IconThumbnail = TSoftObjectPtr<UTexture2D>(IconTexture);
		IconTexture = nullptr;
#if WITH_EDITOR
		bMigratedLegacyIcon = true;
#endif
	}
#endif

	Super::PostLoad();

#if WITH_EDITOR
	if (bMigratedLegacyIcon
		&& GIsEditor
		&& !IsRunningCommandlet()
		&& !IsRunningCookCommandlet()
		&& !UE::GetIsCookerLoadingPackage()
		&& !HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
	{
		if (UPackage* Pkg = GetOutermost())
		{
			constexpr uint32 DisallowedDirtyFlags =
				PKG_PlayInEditor | PKG_CompiledIn | PKG_Cooked | PKG_ForDiffing | PKG_ReloadingForCooker | PKG_CookGenerated;
			if (Pkg != GetTransientPackage() && !Pkg->bIsCookedForEditor && !Pkg->HasAnyPackageFlags(DisallowedDirtyFlags))
			{
				MarkPackageDirty();
			}
		}
	}
#endif
}
