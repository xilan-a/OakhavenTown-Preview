// Copyright @Xilan

#include "SaveGame/CCB_CustomVersion.h"
#include "Serialization/CustomVersion.h"

const FGuid FCCBCustomVersion::GUID(0x3B6C9A20, 0x8D4E4A1B, 0x9F3C2E1D, 0x5A7B8C9D);

// Register the custom version with the engine serialization system
FCustomVersionRegistration GRegisterCCBCustomVersion(
	FCCBCustomVersion::GUID,
	FCCBCustomVersion::LatestVersion,
	TEXT("CCBCustomVersion")
);
