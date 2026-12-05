// Copyright Cooker Team. All Rights Reserved.

#include "Framework/MNA_LevelShowcaseSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/PackageName.h"

UMNA_LevelShowcaseSubsystem* UMNA_LevelShowcaseSubsystem::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	const UWorld* World = WorldContextObject->GetWorld();
	if (!World) return nullptr;
	UGameInstance* GI = World->GetGameInstance();
	if (!GI) return nullptr;
	return GI->GetSubsystem<UMNA_LevelShowcaseSubsystem>();
}

void UMNA_LevelShowcaseSubsystem::Deinitialize()
{
	RememberedServerHost.Reset();
	RememberedServerPort = 0;
	RememberedMapPath.Reset();
	SavedPIEInstanceIndex = INDEX_NONE;
	bDisconnectedStandalone = false;
	bHasRememberedServerEndpoint = false;
	Super::Deinitialize();
}

void UMNA_LevelShowcaseSubsystem::RememberServerEndpoint(const FString& InHost, int32 InPort, const FString& InMapPath)
{
	const FString CleanHost = SanitizeEndpointHost(InHost);
	if (!CleanHost.IsEmpty()) RememberedServerHost = CleanHost;
	if (InPort > 0 && InPort <= 65535)
	{
		RememberedServerPort = InPort;
		bHasRememberedServerEndpoint = true;
	}
	const FString TrimmedMap = InMapPath.TrimStartAndEnd();
	if (!TrimmedMap.IsEmpty() && TrimmedMap.StartsWith(TEXT("/")))
	{
		RememberedMapPath = TrimmedMap;
	}
}

void UMNA_LevelShowcaseSubsystem::MarkDisconnectedStandalone(
	const FString& InHost,
	int32 InPort,
	const FString& InMapPath,
	int32 InPIEInstanceIndex)
{
	RememberServerEndpoint(InHost, InPort, InMapPath);
	if (InPIEInstanceIndex >= 0) SavedPIEInstanceIndex = InPIEInstanceIndex;
	bDisconnectedStandalone = true;
}

void UMNA_LevelShowcaseSubsystem::ClearDisconnectedStandalone()
{
	bDisconnectedStandalone = false;
}

FString UMNA_LevelShowcaseSubsystem::FormatRememberedEndpoint() const
{
	const int32 Port = RememberedServerPort > 0 ? RememberedServerPort : 7777;
	return FString::Printf(TEXT("%s:%d"), *GetRememberedServerHost(), Port);
}

FString UMNA_LevelShowcaseSubsystem::SanitizeEndpointHost(const FString& RawHost)
{
	const FString Trimmed = RawHost.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return FString();

	FString Cleaned;
	Cleaned.Reserve(FMath::Min(128, Trimmed.Len()));
	for (TCHAR Ch : Trimmed)
	{
		if (Cleaned.Len() >= 128) break;
		const bool bAllowed =
			(Ch >= TEXT('A') && Ch <= TEXT('Z')) ||
			(Ch >= TEXT('a') && Ch <= TEXT('z')) ||
			(Ch >= TEXT('0') && Ch <= TEXT('9')) ||
			Ch == TEXT('.') ||
			Ch == TEXT('-') ||
			Ch == TEXT(':') ||
			Ch == TEXT('[') ||
			Ch == TEXT(']');
		if (bAllowed) Cleaned.AppendChar(Ch);
	}
	return Cleaned;
}

FString UMNA_LevelShowcaseSubsystem::ResolveCleanMapPath(const UWorld* World)
{
	if (!World) return FString();

	FString PackageName;
	if (const UPackage* Outermost = World->GetOutermost())
	{
		PackageName = UWorld::RemovePIEPrefix(Outermost->GetName());
	}
	if (PackageName.IsEmpty() || PackageName.StartsWith(TEXT("/Engine/Transient")))
	{
		FString MapName = UWorld::RemovePIEPrefix(World->GetMapName());
		if (!MapName.IsEmpty())
		{
			if (MapName.StartsWith(TEXT("/")))
			{
				PackageName = FPackageName::ObjectPathToPackageName(MapName);
			}
			else
			{
				PackageName = MapName;
			}
		}
	}
	return PackageName;
}
