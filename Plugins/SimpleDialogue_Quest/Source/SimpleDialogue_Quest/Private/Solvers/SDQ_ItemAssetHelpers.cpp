// Copyright @Xilan

#include "Solvers/SDQ_ItemAssetHelpers.h"

#include "Data/SDQ_ItemDefinition.h"
#include "Engine/Texture2D.h"
#include "Interfaces/SDQ_ItemAssetInterface.h"
#include "UObject/UnrealType.h"

namespace SDQ::ItemAssetHelpers
{
	FSDQ_ResolveExternalItemName GExternalItemNameResolver;

	namespace
	{
		struct FNamedItemNameResolverEntry
		{
			FName ProviderName;
			FSDQ_ResolveExternalItemName Resolver;
		};

		TArray<FNamedItemNameResolverEntry>& GetNamedItemNameResolvers()
		{
			static TArray<FNamedItemNameResolverEntry> Resolvers;
			return Resolvers;
		}
	}

	void RegisterExternalItemNameResolver(FName ProviderName, FSDQ_ResolveExternalItemName Resolver)
	{
		if (ProviderName.IsNone() || !Resolver.IsBound()) return;

		TArray<FNamedItemNameResolverEntry>& Resolvers = GetNamedItemNameResolvers();
		for (FNamedItemNameResolverEntry& Entry : Resolvers)
		{
			if (Entry.ProviderName == ProviderName)
			{
				Entry.Resolver = MoveTemp(Resolver);
				return;
			}
		}

		FNamedItemNameResolverEntry NewEntry;
		NewEntry.ProviderName = ProviderName;
		NewEntry.Resolver = MoveTemp(Resolver);
		Resolvers.Add(MoveTemp(NewEntry));
	}

	void UnregisterExternalItemNameResolver(FName ProviderName)
	{
		if (ProviderName.IsNone()) return;

		GetNamedItemNameResolvers().RemoveAll([ProviderName](const FNamedItemNameResolverEntry& Entry)
		{
			return Entry.ProviderName == ProviderName;
		});
	}

	void ClearExternalItemNameResolvers()
	{
		GetNamedItemNameResolvers().Reset();
	}

	FGameplayTag ResolveItemTag(const UObject* ItemAsset)
	{
		if (!IsValid(ItemAsset)) return FGameplayTag();

		// 1. Check ISDQ_ItemAssetInterface
		if (ItemAsset->GetClass()->ImplementsInterface(USDQ_ItemAssetInterface::StaticClass()))
		{
			const FGameplayTag Tag = ISDQ_ItemAssetInterface::Execute_SDQ_GetItemTag(ItemAsset);
			if (Tag.IsValid()) return Tag;
		}

		// 2. Reflection fallback: check for ItemTag (FGameplayTag)
		if (const FStructProperty* StructProp = CastField<FStructProperty>(ItemAsset->GetClass()->FindPropertyByName(TEXT("ItemTag"))))
		{
			if (StructProp->Struct == FGameplayTag::StaticStruct())
			{
				const FGameplayTag* TagPtr = StructProp->ContainerPtrToValuePtr<FGameplayTag>(ItemAsset);
				if (TagPtr && TagPtr->IsValid()) return *TagPtr;
			}
		}

		return FGameplayTag();
	}

	TSoftObjectPtr<UTexture2D> ResolveItemIconSoftPtr(const UObject* ItemAsset)
	{
		if (!IsValid(ItemAsset)) return TSoftObjectPtr<UTexture2D>();

		// 1. Fast path for native USDQ_ItemDefinition
		if (const USDQ_ItemDefinition* SDQItem = Cast<USDQ_ItemDefinition>(ItemAsset)) return SDQItem->GetIconSoftPtr();

		// 2. Reflection fallback: check for TSoftObjectPtr<UTexture2D> or UTexture2D* / TObjectPtr<UTexture2D> Icon
		if (const FProperty* IconProp = ItemAsset->GetClass()->FindPropertyByName(TEXT("Icon")))
		{
			if (const FSoftObjectProperty* SoftObjProp = CastField<FSoftObjectProperty>(IconProp))
			{
				if (SoftObjProp->PropertyClass && SoftObjProp->PropertyClass->IsChildOf(UTexture2D::StaticClass()))
				{
					const FSoftObjectPtr SoftVal = SoftObjProp->GetPropertyValue_InContainer(ItemAsset);
					if (!SoftVal.IsNull()) return TSoftObjectPtr<UTexture2D>(SoftVal.ToSoftObjectPath());
				}
			}
			else if (const FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(IconProp))
			{
				if (ObjProp->PropertyClass && ObjProp->PropertyClass->IsChildOf(UTexture2D::StaticClass()))
				{
					if (UTexture2D* Tex = Cast<UTexture2D>(ObjProp->GetObjectPropertyValue_InContainer(ItemAsset)); IsValid(Tex))
					{
						return TSoftObjectPtr<UTexture2D>(Tex);
					}
				}
			}
		}

		return TSoftObjectPtr<UTexture2D>();
	}

	UTexture2D* ResolveItemIcon(const UObject* ItemAsset)
	{
		if (!IsValid(ItemAsset)) return nullptr;

		// 1. Check ISDQ_ItemAssetInterface
		if (ItemAsset->GetClass()->ImplementsInterface(USDQ_ItemAssetInterface::StaticClass()))
		{
			if (UTexture2D* Icon = ISDQ_ItemAssetInterface::Execute_SDQ_GetItemIcon(ItemAsset); IsValid(Icon))
			{
				return Icon;
			}
		}

		// 2. Reflection fallback: check for TSoftObjectPtr<UTexture2D> or UTexture2D* / TObjectPtr<UTexture2D> Icon
		if (const FProperty* IconProp = ItemAsset->GetClass()->FindPropertyByName(TEXT("Icon")))
		{
			if (const FSoftObjectProperty* SoftObjProp = CastField<FSoftObjectProperty>(IconProp))
			{
				if (SoftObjProp->PropertyClass && SoftObjProp->PropertyClass->IsChildOf(UTexture2D::StaticClass()))
				{
					const FSoftObjectPtr SoftVal = SoftObjProp->GetPropertyValue_InContainer(ItemAsset);
					if (!SoftVal.IsNull())
					{
						if (UTexture2D* Loaded = Cast<UTexture2D>(SoftVal.LoadSynchronous()); IsValid(Loaded))
						{
							return Loaded;
						}
					}
				}
			}
			else if (const FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(IconProp))
			{
				if (ObjProp->PropertyClass && ObjProp->PropertyClass->IsChildOf(UTexture2D::StaticClass()))
				{
					if (UTexture2D* Loaded = Cast<UTexture2D>(ObjProp->GetObjectPropertyValue_InContainer(ItemAsset)); IsValid(Loaded))
					{
						return Loaded;
					}
				}
			}
		}

		return nullptr;
	}

	FText ResolveItemDisplayName(const UObject* ItemAsset, const FText& FallbackName)
	{
		if (!IsValid(ItemAsset)) return FallbackName;

		// 1. Check ISDQ_ItemAssetInterface
		if (ItemAsset->GetClass()->ImplementsInterface(USDQ_ItemAssetInterface::StaticClass()))
		{
			const FText Name = ISDQ_ItemAssetInterface::Execute_SDQ_GetItemDisplayName(ItemAsset);
			if (!Name.IsEmpty()) return Name;
		}

		// 2. Reflection fallback: check for FText DisplayName
		if (const FTextProperty* TextProp = CastField<FTextProperty>(ItemAsset->GetClass()->FindPropertyByName(TEXT("DisplayName"))))
		{
			const FText* TextPtr = TextProp->ContainerPtrToValuePtr<FText>(ItemAsset);
			if (TextPtr && !TextPtr->IsEmpty()) return *TextPtr;
		}

		// 3. External bridge resolvers (named registry first, then legacy single-cast delegate)
		const TArray<FNamedItemNameResolverEntry>& Resolvers = GetNamedItemNameResolvers();
		for (int32 Index = Resolvers.Num() - 1; Index >= 0; --Index)
		{
			if (!Resolvers[Index].Resolver.IsBound()) continue;
			const FText ExternalName = Resolvers[Index].Resolver.Execute(ItemAsset);
			if (!ExternalName.IsEmpty()) return ExternalName;
		}

		if (GExternalItemNameResolver.IsBound())
		{
			const FText ExternalName = GExternalItemNameResolver.Execute(ItemAsset);
			if (!ExternalName.IsEmpty()) return ExternalName;
		}

		return FallbackName;
	}
}
