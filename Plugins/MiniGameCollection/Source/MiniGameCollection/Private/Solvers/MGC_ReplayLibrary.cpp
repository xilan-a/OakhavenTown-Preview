// Copyright @Cooker Dev

#include "Solvers/MGC_ReplayLibrary.h"

#include "Engine/DemoNetDriver.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Settings/MGC_DeveloperSettings.h"

bool UMGC_ReplayLibrary::StartReplayRecording(const UObject* WorldContextObject, const FString& ReplayName, const FString& FriendlyName)
{
	if (!GEngine || !UMGC_DeveloperSettings::GetActiveConfig().bEnableReplayRecording) return false;

	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull);
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	if (!GameInstance || ReplayName.IsEmpty()) return false;

	GameInstance->StartRecordingReplay(ReplayName, FriendlyName);
	return World->IsRecordingReplay();
}

void UMGC_ReplayLibrary::StopReplayRecording(const UObject* WorldContextObject)
{
	if (!GEngine) return;
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull);
	if (UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr)
	{
		GameInstance->StopRecordingReplay();
	}
}

bool UMGC_ReplayLibrary::PlayReplay(const UObject* WorldContextObject, const FString& ReplayName)
{
	if (!GEngine) return false;
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull);
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	if (!GameInstance || ReplayName.IsEmpty()) return false;

	return GameInstance->PlayReplay(ReplayName);
}

bool UMGC_ReplayLibrary::IsRecordingReplay(const UObject* WorldContextObject)
{
	if (!GEngine) return false;
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull);
	return World ? World->IsRecordingReplay() : false;
}
