// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/StrongObjectPtr.h"

class UCCB_WeaponDefinition;
class UCCB_AttachmentDefinition;

struct FCCB_WeaponCatalogEntry
{
	FName CategoryGroup; // "Firearm", "ShotgunSniper", "HeavyThrown", "Melee"
	FText CategoryTitle;
	FText DisplayName;
	FText Description;
	TObjectPtr<UCCB_WeaponDefinition> WeaponDef = nullptr;
};

/**
 * 试验场全武器与全槽位配件统一目录（双端共享初始化，支持 UI 随时检索与网络按名解析）
 */
class CORECOMBATLEVEL_API FCCB_ProvingGroundsCatalog
{
public:
	static void EnsureInitialized();
	static void Shutdown();

	static const TArray<FCCB_WeaponCatalogEntry>& GetAllWeapons();
	static UCCB_WeaponDefinition* FindWeaponByName(FName WeaponObjName);

	static const TArray<TObjectPtr<UCCB_AttachmentDefinition>>& GetAllAttachments();
	static TArray<UCCB_AttachmentDefinition*> GetAttachmentsForSlot(const FGameplayTag& SlotTag);
	static const TArray<TPair<FGameplayTag, FText>>& GetStandardAttachmentSlots();

private:
	static bool bInitialized;
	static TArray<FCCB_WeaponCatalogEntry> WeaponEntries;
	static TArray<TObjectPtr<UCCB_AttachmentDefinition>> AttachmentEntries;
	static TArray<TPair<FGameplayTag, FText>> SlotDefinitions;
	static TArray<TStrongObjectPtr<UObject>> OwnedTransientObjects;
};
