// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Misc/Guid.h"

struct CORECOMBAT_API FCCBCustomVersion
{
	enum Type
	{
		// Before any version changes were made in the plugin
		BeforeCustomVersionWasAdded = 0,

		// Migration of legacy recoil properties and spread ownership to WeaponHandlingConfiguration
		MigrateLegacyRecoilAndSpread = 1,

		// Migration from hardcoded WeaponMass==0 ApplyPreset branches to WeaponArchetype assets
		MigrateWeaponArchetypePresets = 2,

		// -----<new versions can be added above this line>-------------------------------------------------
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	// The GUID for CCB CustomVersion
	static const FGuid GUID;

private:
	FCCBCustomVersion() {}
};
