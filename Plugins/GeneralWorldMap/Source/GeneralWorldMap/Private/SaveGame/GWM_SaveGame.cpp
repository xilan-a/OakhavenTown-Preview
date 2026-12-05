// Copyright @Xilan

#include "SaveGame/GWM_SaveGame.h"

#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	const FName GWM_StandalonePlayerPersistentId(TEXT("StandaloneLocalPlayer"));

	void AddPlayerPersistentIdCandidate(TArray<FName>& OutCandidates, FName Candidate)
	{
		if (!Candidate.IsNone())
		{
			OutCandidates.AddUnique(Candidate);
		}
	}

	void BuildPlayerPersistentIdCandidates(
		const UGWM_MapPlayerProxyComponent* PlayerProxy,
		TArray<FName>& OutCandidates)
	{
		OutCandidates.Reset();
		if (!IsValid(PlayerProxy)) return;

		AddPlayerPersistentIdCandidate(
			OutCandidates,
			PlayerProxy->GetResolvedPlayerPersistentId());

		APlayerState* PS = Cast<APlayerState>(PlayerProxy->GetOwner());
		if (!PS)
		{
			if (const APawn* PawnOwner = Cast<APawn>(PlayerProxy->GetOwner()))
			{
				PS = PawnOwner->GetPlayerState();
			}
			else if (const AController* CtrlOwner = Cast<AController>(PlayerProxy->GetOwner()))
			{
				PS = CtrlOwner->PlayerState;
			}
		}

		if (!PS) return;

		const FUniqueNetIdRepl UniqueId = PS->GetUniqueId();
		if (UniqueId.IsValid())
		{
			AddPlayerPersistentIdCandidate(OutCandidates, FName(*UniqueId.ToString()));
		}

		const FString PlayerName = PS->GetPlayerName();
		if (!PlayerName.IsEmpty())
		{
			AddPlayerPersistentIdCandidate(OutCandidates, FName(*PlayerName));
		}

		AddPlayerPersistentIdCandidate(
			OutCandidates,
			FName(*FString::Printf(TEXT("PlayerId_%d"), PS->GetPlayerId())));
		AddPlayerPersistentIdCandidate(OutCandidates, PS->GetFName());
	}

	bool CanUseSingleSavedPlayerFallback(const UGWM_MapPlayerProxyComponent* PlayerProxy)
	{
		if (!IsValid(PlayerProxy) || PlayerProxy->IsBotProxy()) return false;

		const UWorld* World = PlayerProxy->GetWorld();
		// 单条存档回退严格限定单机模式，防止多人 ListenServer 下将他人或历史单条档案错灌给当前房主
		return World && World->GetNetMode() == NM_Standalone;
	}

	const FGWM_PlayerMapSaveData* FindStandaloneSubsystemFallbackData(
		const TArray<FGWM_PlayerMapSaveData>& PlayerMapData)
	{
		if (const FGWM_PlayerMapSaveData* StandaloneData = PlayerMapData.FindByPredicate(
			[](const FGWM_PlayerMapSaveData& SaveData)
			{
				return SaveData.PlayerPersistentId == GWM_StandalonePlayerPersistentId;
			})) return StandaloneData;

		return PlayerMapData.Num() == 1 ? &PlayerMapData[0] : nullptr;
	}

	void CollectProxiesFromActor(AActor* Actor, TSet<UGWM_MapPlayerProxyComponent*>& Seen, TArray<UGWM_MapPlayerProxyComponent*>& OutProxies)
	{
		if (!IsValid(Actor)) return;

		TInlineComponentArray<UGWM_MapPlayerProxyComponent*> Components;
		Actor->GetComponents(Components);
		for (UGWM_MapPlayerProxyComponent* Proxy : Components)
		{
			if (!IsValid(Proxy) || Seen.Contains(Proxy)) continue;
			Seen.Add(Proxy);
			OutProxies.Add(Proxy);
		}
	}

	void CollectWorldPlayerProxies(UWorld* World, TArray<UGWM_MapPlayerProxyComponent*>& OutProxies)
	{
		OutProxies.Reset();
		if (!World) return;

		TSet<UGWM_MapPlayerProxyComponent*> Seen;

		if (const UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			for (const TWeakObjectPtr<UGWM_MapPlayerProxyComponent>& ProxyWeak : MapSubsystem->GetPlayerProxyCache())
			{
				UGWM_MapPlayerProxyComponent* Proxy = ProxyWeak.Get();
				if (!IsValid(Proxy) || Seen.Contains(Proxy)) continue;
				Seen.Add(Proxy);
				OutProxies.Add(Proxy);
			}
		}

		if (const AGameStateBase* GameState = World->GetGameState())
		{
			for (APlayerState* PS : GameState->PlayerArray)
			{
				CollectProxiesFromActor(PS, Seen, OutProxies);
				if (PS) CollectProxiesFromActor(PS->GetPawn(), Seen, OutProxies);
			}
		}

		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (APlayerController* PC = It->Get())
			{
				CollectProxiesFromActor(PC, Seen, OutProxies);
				CollectProxiesFromActor(PC->PlayerState, Seen, OutProxies);
				CollectProxiesFromActor(PC->GetPawn(), Seen, OutProxies);
			}
		}

		// 兜底覆盖未关联 Controller/PlayerState 但直接挂在 Pawn 上的代理，避免全图 TActorIterator<AActor> 扫描卡顿
		for (TActorIterator<APawn> PawnIt(World); PawnIt; ++PawnIt)
		{
			CollectProxiesFromActor(*PawnIt, Seen, OutProxies);
		}
	}

	void SanitizePlayerMapSaveEntry(FGWM_PlayerMapSaveData& Entry)
	{
		TArray<FGameplayTag> ValidRegions;
		ValidRegions.Reserve(Entry.UnlockedRegions.Num());
		for (const FGameplayTag& Tag : Entry.UnlockedRegions)
		{
			if (Tag.IsValid()) ValidRegions.AddUnique(Tag);
		}
		Entry.UnlockedRegions = MoveTemp(ValidRegions);

		TArray<FGWM_CustomMarkerSaveData> ValidMarkers;
		ValidMarkers.Reserve(Entry.CustomMarkers.Num());
		TSet<FGuid> SeenMarkerIds;
		for (const FGWM_CustomMarkerSaveData& Marker : Entry.CustomMarkers)
		{
			if (!Marker.MarkerID.IsValid() || SeenMarkerIds.Contains(Marker.MarkerID)) continue;
			if (!Marker.IconTag.IsValid()) continue;
			if (!FMath::IsFinite(Marker.Normalized2D.X) || !FMath::IsFinite(Marker.Normalized2D.Y)) continue;
			if (Marker.Normalized2D.X < 0.0f || Marker.Normalized2D.X > 1.0f || Marker.Normalized2D.Y < 0.0f || Marker.Normalized2D.Y > 1.0f) continue;

			SeenMarkerIds.Add(Marker.MarkerID);
			ValidMarkers.Add(Marker);
		}
		Entry.CustomMarkers = MoveTemp(ValidMarkers);
	}
}

UGWM_SaveGame::UGWM_SaveGame()
{
	SaveVersion = LatestSaveVersion;
}

void UGWM_SaveGame::MigrateLoadedData()
{
	if (SaveVersion > LatestSaveVersion)
	{
		UE_LOG(LogTemp, Warning, TEXT("[GWM] Loaded UGWM_SaveGame version %d is newer than supported LatestSaveVersion %d; applying compatible fields."), SaveVersion, LatestSaveVersion);
	}

	if (SaveVersion < 1)
	{
		SaveVersion = 1;
	}

	if (SaveVersion < 2)
	{
		// V1 -> V2：确保 V1 存档缺少 SavedPrimaryTargetId 时初始化为空并清洗无效标记/区域
		for (FGWM_PlayerMapSaveData& Entry : PlayerMapData)
		{
			Entry.SavedPrimaryTargetId = FGWM_TrackableId();
			SanitizePlayerMapSaveEntry(Entry);
		}
		SaveVersion = 2;
	}
	else
	{
		for (FGWM_PlayerMapSaveData& Entry : PlayerMapData)
		{
			SanitizePlayerMapSaveEntry(Entry);
		}
	}
}

void UGWM_SaveGame::ResetPlayerMapData()
{
	PlayerMapData.Reset();
}

bool UGWM_SaveGame::CapturePlayerProxy(UGWM_MapPlayerProxyComponent* PlayerProxy)
{
	if (!IsValid(PlayerProxy) || PlayerProxy->IsBotProxy()) return false;

	FGWM_PlayerMapSaveData SaveData = PlayerProxy->CaptureMapSaveData();
	if (SaveData.PlayerPersistentId.IsNone()) return false;

	const int32 ExistingIndex = FindPlayerDataIndex(SaveData.PlayerPersistentId);
	if (ExistingIndex != INDEX_NONE)
	{
		PlayerMapData[ExistingIndex] = MoveTemp(SaveData);
	}
	else
	{
		PlayerMapData.Add(MoveTemp(SaveData));
	}

	return true;
}

bool UGWM_SaveGame::ApplyToPlayerProxy(UGWM_MapPlayerProxyComponent* PlayerProxy) const
{
	if (!IsValid(PlayerProxy) || PlayerProxy->IsBotProxy()) return false;

	if (SaveVersion > LatestSaveVersion)
	{
		UE_LOG(LogTemp, Warning, TEXT("[GWM] Applying UGWM_SaveGame with future SaveVersion %d (Latest=%d)."), SaveVersion, LatestSaveVersion);
	}

	FGWM_PlayerMapSaveData SaveData;
	TArray<FName> CandidateIds;
	BuildPlayerPersistentIdCandidates(PlayerProxy, CandidateIds);
	for (const FName CandidateId : CandidateIds)
	{
		if (FindPlayerData(CandidateId, SaveData)) return PlayerProxy->ApplyMapSaveData(SaveData);
	}

	if (PlayerMapData.Num() == 1 && CanUseSingleSavedPlayerFallback(PlayerProxy)) return PlayerProxy->ApplyMapSaveData(PlayerMapData[0]);

	FGWM_PlayerMapSaveData EmptyData;
	EmptyData.PlayerPersistentId = PlayerProxy->GetResolvedPlayerPersistentId();
	return PlayerProxy->ApplyMapSaveData(EmptyData);
}

int32 UGWM_SaveGame::CaptureFromWorld(const UObject* WorldContextObject,
	bool bRequireExplicitId)
{
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return 0;

	// 单机模式清空旧槽数据；多人模式保留已载入的离线队友条目，仅按稳定 ID 合并更新在线玩家
	if (World->GetNetMode() == NM_Standalone)
	{
		PlayerMapData.Reset();
	}

	int32 CapturedCount = 0;
	TArray<UGWM_MapPlayerProxyComponent*> WorldProxies;
	CollectWorldPlayerProxies(World, WorldProxies);

	for (UGWM_MapPlayerProxyComponent* Proxy : WorldProxies)
	{
		if (!IsValid(Proxy) || Proxy->IsBotProxy()) continue;
		if (bRequireExplicitId && !Proxy->HasExplicitPersistentId()) continue;

		if (CapturePlayerProxy(Proxy))
		{
			++CapturedCount;
		}
	}

	if (CapturedCount == 0 && World->GetNetMode() == NM_Standalone)
	{
		if (const UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			TArray<FGameplayTag> LocalUnlockedRegions = MapSubsystem->GetUnlockedRegionsSnapshot();
			FGWM_TrackableId LocalPrimaryTarget;
			if (const UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>())
			{
				LocalPrimaryTarget = TrackingSub->GetPrimaryTargetId();
			}

			if (LocalUnlockedRegions.Num() > 0 || LocalPrimaryTarget.IsValid())
			{
				FGWM_PlayerMapSaveData FallbackData;
				FallbackData.PlayerPersistentId = GWM_StandalonePlayerPersistentId;
				FallbackData.UnlockedRegions = MoveTemp(LocalUnlockedRegions);
				FallbackData.SavedPrimaryTargetId = LocalPrimaryTarget;
				PlayerMapData.Add(MoveTemp(FallbackData));
				++CapturedCount;
			}
		}
	}

	return CapturedCount;
}

int32 UGWM_SaveGame::ApplyToWorld(const UObject* WorldContextObject) const
{
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return 0;

	int32 AppliedCount = 0;
	TArray<UGWM_MapPlayerProxyComponent*> WorldProxies;
	CollectWorldPlayerProxies(World, WorldProxies);

	for (UGWM_MapPlayerProxyComponent* Proxy : WorldProxies)
	{
		if (!IsValid(Proxy) || Proxy->IsBotProxy()) continue;
		if (ApplyToPlayerProxy(Proxy)) ++AppliedCount;
	}

	if (AppliedCount == 0 && World->GetNetMode() == NM_Standalone)
	{
		if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();
			if (const FGWM_PlayerMapSaveData* FallbackData = FindStandaloneSubsystemFallbackData(PlayerMapData))
			{
				MapSubsystem->ReplaceUnlockedRegions(FallbackData->UnlockedRegions);
				if (TrackingSub)
				{
					if (FallbackData->SavedPrimaryTargetId.IsValid())
					{
						TrackingSub->SetPrimaryTarget(FallbackData->SavedPrimaryTargetId);
					}
					else
					{
						TrackingSub->ClearPrimaryTarget();
					}
				}
				++AppliedCount;
			}
			else if (PlayerMapData.IsEmpty())
			{
				// 加载单机空档时必须回滚已解锁迷雾并清空主追踪目标，避免残留旧局状态
				MapSubsystem->ReplaceUnlockedRegions(TArray<FGameplayTag>());
				if (TrackingSub) TrackingSub->ClearPrimaryTarget();
				++AppliedCount;
			}
		}
	}

	return AppliedCount;
}

bool UGWM_SaveGame::FindPlayerData(FName PlayerPersistentId,
	FGWM_PlayerMapSaveData& OutData) const
{
	const int32 FoundIndex = FindPlayerDataIndex(PlayerPersistentId);
	if (FoundIndex == INDEX_NONE) return false;

	OutData = PlayerMapData[FoundIndex];
	return true;
}

bool UGWM_SaveGame::RemovePlayerData(FName PlayerPersistentId)
{
	const int32 FoundIndex = FindPlayerDataIndex(PlayerPersistentId);
	if (FoundIndex == INDEX_NONE) return false;

	PlayerMapData.RemoveAt(FoundIndex);
	return true;
}

bool UGWM_SaveGame::SaveToSlot(const FString& SlotName, int32 UserIndex)
{
	if (SlotName.IsEmpty()) return false;

	SaveVersion = LatestSaveVersion;
	return UGameplayStatics::SaveGameToSlot(this, SlotName, UserIndex);
}

UGWM_SaveGame* UGWM_SaveGame::LoadFromSlot(const FString& SlotName,
	int32 UserIndex, bool bCreateIfMissing)
{
	if (!SlotName.IsEmpty() && UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
	{
		if (UGWM_SaveGame* LoadedSave = Cast<UGWM_SaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, UserIndex)))
		{
			LoadedSave->MigrateLoadedData();
			return LoadedSave;
		}
	}

	if (!bCreateIfMissing) return nullptr;

	return Cast<UGWM_SaveGame>(
		UGameplayStatics::CreateSaveGameObject(UGWM_SaveGame::StaticClass()));
}

bool UGWM_SaveGame::SaveWorldMapToSlot(const UObject* WorldContextObject,
	const FString& SlotName, int32 UserIndex, bool bRequireExplicitId)
{
	if (SlotName.IsEmpty()) return false;

	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return false;

	UGWM_SaveGame* SaveGame = nullptr;
	// 多人模式下优先加载旧槽再合并更新在线玩家，避免队友离线时保存抹除其存档进度
	if (World->GetNetMode() != NM_Standalone && UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
	{
		SaveGame = LoadFromSlot(SlotName, UserIndex, true);
	}
	else
	{
		SaveGame = Cast<UGWM_SaveGame>(UGameplayStatics::CreateSaveGameObject(UGWM_SaveGame::StaticClass()));
	}
	if (!IsValid(SaveGame)) return false;

	SaveGame->CaptureFromWorld(World, bRequireExplicitId);
	return SaveGame->SaveToSlot(SlotName, UserIndex);
}

int32 UGWM_SaveGame::LoadWorldMapFromSlot(const UObject* WorldContextObject,
	const FString& SlotName, int32 UserIndex)
{
	// 客户端直接早退，避免无意义的同步磁盘 IO
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World || World->GetNetMode() == NM_Client) return 0;

	UGWM_SaveGame* SaveGame = LoadFromSlot(SlotName, UserIndex, false);
	return IsValid(SaveGame) ? SaveGame->ApplyToWorld(World) : 0;
}

int32 UGWM_SaveGame::FindPlayerDataIndex(FName PlayerPersistentId) const
{
	if (PlayerPersistentId.IsNone()) return INDEX_NONE;

	return PlayerMapData.IndexOfByPredicate(
		[PlayerPersistentId](const FGWM_PlayerMapSaveData& SaveData)
		{
			return SaveData.PlayerPersistentId == PlayerPersistentId;
		});
}

UWorld* UGWM_SaveGame::ResolveWorld(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;

	if (UWorld* DirectWorld = Cast<UWorld>(const_cast<UObject*>(WorldContextObject))) return DirectWorld;

	if (GEngine) return GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);

	return WorldContextObject->GetWorld();
}
