// Copyright @Xilan


#include "Subsystems/GWM_MapManagerSubsystem.h"

#include "Settings/GWM_MapSettings.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PawnMovementComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Materials/MaterialInterface.h"
#include "Math/MathFwd.h"

namespace
{
	constexpr int32 GWM_PendingSyncRetryAttempts = 30;
	constexpr float GWM_PendingSyncRetryIntervalSeconds = 0.2f;

	const AController* ResolveProxyOwningController(const UGWM_MapPlayerProxyComponent* PlayerProxy)
	{
		if (!PlayerProxy) return nullptr;
		const AActor* OwnerActor = PlayerProxy->GetOwner();
		if (!OwnerActor) return nullptr;

		if (const APlayerState* PS = Cast<APlayerState>(OwnerActor)) return PS->GetOwningController();
		if (const APawn* Pawn = Cast<APawn>(OwnerActor)) return Pawn->GetController();
		if (const AController* Ctrl = Cast<AController>(OwnerActor)) return Ctrl;
		return nullptr;
	}

	APlayerController* FindMatchingLocalPlayerController(const UWorld* World, const UGWM_MapPlayerProxyComponent* PlayerProxy)
	{
		if (!World || !PlayerProxy) return nullptr;
		const AActor* OwnerActor = PlayerProxy->GetOwner();
		if (!OwnerActor) return nullptr;

		if (const AController* DirectCtrl = ResolveProxyOwningController(PlayerProxy))
		{
			if (DirectCtrl->IsLocalController()) return Cast<APlayerController>(const_cast<AController*>(DirectCtrl));
		}

		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PC = It->Get();
			if (!PC || !PC->IsLocalController()) continue;
			if (PC == OwnerActor || PC->PlayerState == OwnerActor || PC->GetPawn() == OwnerActor) return PC;
		}
		return nullptr;
	}

	bool IsPrimaryLocalPlayer(const UWorld* World, const ULocalPlayer* CandidateLocalPlayer)
	{
		if (!World || !CandidateLocalPlayer) return true;
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* PC = It->Get();
			if (!PC || !PC->IsLocalController()) continue;
			if (const ULocalPlayer* FirstLP = PC->GetLocalPlayer()) return FirstLP == CandidateLocalPlayer;
		}
		return true;
	}
}

bool UGWM_MapManagerSubsystem::IsDedicatedServerWorld() const
{
	const UWorld* World = GetWorld();
	return IsRunningDedicatedServer() || (World && World->IsNetMode(NM_DedicatedServer));
}

void UGWM_MapManagerSubsystem::HandleActiveConfigChanged()
{
	bVisibleCustomMarkerCacheDirty = true;
	bRegisteredPOICacheDirty = true;
}

void UGWM_MapManagerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	ConfigChangedHandle = UGWM_MapSettings::OnActiveConfigChanged.AddUObject(this, &UGWM_MapManagerSubsystem::HandleActiveConfigChanged);

	// #1 修复：MapDataAsset 的稳定初始化路径。
	// CDO 级的 MapDataAsset 没有显式注入时，回退到 UGWM_MapSettings::DefaultMapDataAsset
	// （Project Settings 里绑的 SoftObjectPtr）同步加载。
	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	if (!MapDataAsset)
	{
		if (!ActiveConfig.DefaultMapDataAsset.IsNull())
		{
			MapDataAsset = ActiveConfig.DefaultMapDataAsset.LoadSynchronous();
		}
	}

	if (!IsDedicatedServerWorld())
	{
		if (MapDataAsset)
		{
			RequestAsyncLoadTileTextures();
		}

		if (!ActiveConfig.DefaultTileFogMaterial.IsNull())
		{
			LoadedDefaultFogMaterial = ActiveConfig.DefaultTileFogMaterial.LoadSynchronous();
		}
	}

	if (MapDataAsset)
	{
		SetMapBounds(MapDataAsset->GlobalMapBounds);
	}
}

void UGWM_MapManagerSubsystem::Deinitialize()
{
	if (ConfigChangedHandle.IsValid())
	{
		UGWM_MapSettings::OnActiveConfigChanged.Remove(ConfigChangedHandle);
		ConfigChangedHandle.Reset();
	}

	if (AsyncLoadHandle.IsValid())
	{
		AsyncLoadHandle->CancelHandle();
		AsyncLoadHandle.Reset();
	}
	AsyncLoadTargetAsset.Reset();
	PendingTileLoadCallbacks.Empty();
	LoadedTileTextures.Empty();

	StopRetryTimer();
	PendingSyncProxies.Empty();
	PerLocalPlayerUnlockedRegions.Empty();

	RegisteredPOIs.Empty();
	CachedRegisteredPOIs.Empty();
	bRegisteredPOICacheDirty = true;

	RegisteredPlayerProxies.Empty();
	CachedPlayerProxies.Empty();
	bPlayerProxyCacheDirty = true;

	CachedVisibleCustomMarkers.Empty();
	bVisibleCustomMarkerCacheDirty = true;

	LoadedDefaultFogMaterial = nullptr;

	Super::Deinitialize();
}

void UGWM_MapManagerSubsystem::SetMapBounds(const FGWM_MapBounds& InBounds)
{
	CurrentMapBounds = InBounds;

	// 先拷贝有效 POI / Proxy 指针快照再遍历更新，防止委托监听者重入 RegisterPOI/UnregisterPOI 导致 TMap 迭代器失效
	const TArray<UGWM_MapPOIComponent*> POISnapshot = GetAllRegisteredPOIs();
	for (UGWM_MapPOIComponent* POI : POISnapshot)
	{
		if (IsValid(POI)) POI->UpdateCachedLocation();
	}

	const TArray<UGWM_MapPlayerProxyComponent*> ProxySnapshot = GetAllPlayerProxies();
	for (UGWM_MapPlayerProxyComponent* Proxy : ProxySnapshot)
	{
		if (IsValid(Proxy)) Proxy->RefreshCachedNormalizedLocation();
	}

	// 联动通知任务追踪子系统基于新地图边界重算所有任务目标与多边形 UV 缓存
	if (UWorld* World = GetWorld())
	{
		if (UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>())
		{
			QuestSub->ForceRefresh();
		}
	}

	bRegisteredPOICacheDirty = true;
	bVisibleCustomMarkerCacheDirty = true;
	OnMapBoundsChanged.Broadcast();
}

void UGWM_MapManagerSubsystem::SetMapDataAsset(UGWM_MapDataAsset* InAsset)
{
	if (MapDataAsset != InAsset)
	{
		// 切换或置空地图资产时取消在途异步加载并清空旧纹理缓存，防止旧地图纹理常驻显存泄漏
		if (AsyncLoadHandle.IsValid())
		{
			AsyncLoadHandle->CancelHandle();
			AsyncLoadHandle.Reset();
		}
		AsyncLoadTargetAsset.Reset();
		TArray<TFunction<void()>> CancelledCallbacks = MoveTemp(PendingTileLoadCallbacks);
		PendingTileLoadCallbacks.Reset();
		LoadedTileTextures.Empty();
		for (TFunction<void()>& Callback : CancelledCallbacks)
		{
			if (Callback) Callback();
		}
	}

	MapDataAsset = InAsset;
	if (MapDataAsset)
	{
		if (!IsDedicatedServerWorld())
		{
			RequestAsyncLoadTileTextures();
		}
		// 当配置了 DataAsset 时，自动从它的全局边界中更新子系统的当前边界
		SetMapBounds(MapDataAsset->GlobalMapBounds);
	}
	OnMapDataAssetChanged.Broadcast(MapDataAsset);
}

void UGWM_MapManagerSubsystem::PreloadTileTexturesForAsset(const UGWM_MapDataAsset* InAsset)
{
	if (!InAsset || IsDedicatedServerWorld()) return;

	for (const FGWM_MapTileConfig& TileConfig : InAsset->MapTiles)
	{
		if (TileConfig.TileTexture.IsNull()) continue;
		UTexture2D* Tex = TileConfig.TileTexture.Get();
		if (!Tex) Tex = TileConfig.TileTexture.LoadSynchronous();
		if (Tex)
		{
			LoadedTileTextures.Add(TileConfig.TileTexture.ToSoftObjectPath(), Tex);
		}
	}

	if (!InAsset->PlaceholderTileTexture.IsNull())
	{
		UTexture2D* PlaceholderTex = InAsset->PlaceholderTileTexture.Get();
		if (!PlaceholderTex) PlaceholderTex = InAsset->PlaceholderTileTexture.LoadSynchronous();
		if (PlaceholderTex)
		{
			LoadedTileTextures.Add(InAsset->PlaceholderTileTexture.ToSoftObjectPath(), PlaceholderTex);
		}
	}
}

UTexture2D* UGWM_MapManagerSubsystem::GetLoadedPlaceholderTexture(const TSoftObjectPtr<UTexture2D>& PlaceholderRef) const
{
	if (PlaceholderRef.IsNull()) return nullptr;
	if (const TObjectPtr<UTexture2D>* Cached = LoadedTileTextures.Find(PlaceholderRef.ToSoftObjectPath())) return Cached->Get();
	return PlaceholderRef.Get();
}

void UGWM_MapManagerSubsystem::RequestAsyncLoadTileTextures(TFunction<void()> OnComplete)
{
	if (!MapDataAsset || IsDedicatedServerWorld())
	{
		if (OnComplete) OnComplete();
		return;
	}

	TArray<FSoftObjectPath> TargetsToStream;
	for (const FGWM_MapTileConfig& TileConfig : MapDataAsset->MapTiles)
	{
		if (TileConfig.TileTexture.IsValid() && TileConfig.TileTexture.Get() != nullptr)
		{
			LoadedTileTextures.Add(TileConfig.TileTexture.ToSoftObjectPath(), TileConfig.TileTexture.Get());
		}
		else if (!TileConfig.TileTexture.IsNull())
		{
			TargetsToStream.AddUnique(TileConfig.TileTexture.ToSoftObjectPath());
		}
	}
	if (MapDataAsset->PlaceholderTileTexture.IsValid() && MapDataAsset->PlaceholderTileTexture.Get() != nullptr)
	{
		LoadedTileTextures.Add(MapDataAsset->PlaceholderTileTexture.ToSoftObjectPath(), MapDataAsset->PlaceholderTileTexture.Get());
	}
	else if (!MapDataAsset->PlaceholderTileTexture.IsNull())
	{
		TargetsToStream.AddUnique(MapDataAsset->PlaceholderTileTexture.ToSoftObjectPath());
	}

	if (TargetsToStream.IsEmpty())
	{
		OnTileTexturesLoaded.Broadcast();
		if (OnComplete) OnComplete();
		return;
	}

	if (!UGWM_MapSettings::GetActiveConfig().bEnableAsyncTileTextureStreaming)
	{
		PreloadTileTexturesForAsset(MapDataAsset);
		OnTileTexturesLoaded.Broadcast();
		if (OnComplete) OnComplete();
		return;
	}

	// 同资产并发请求合并到回调队列，绝不 CancelHandle 吞掉前序调用者的 OnComplete
	if (AsyncLoadHandle.IsValid() && !AsyncLoadHandle->HasLoadCompleted() && AsyncLoadTargetAsset.Get() == MapDataAsset)
	{
		if (OnComplete) PendingTileLoadCallbacks.Add(MoveTemp(OnComplete));
		return;
	}

	if (AsyncLoadHandle.IsValid() && !AsyncLoadHandle->HasLoadCompleted())
	{
		AsyncLoadHandle->CancelHandle();
		AsyncLoadHandle.Reset();
	}
	TArray<TFunction<void()>> PreviousCallbacks = MoveTemp(PendingTileLoadCallbacks);
	PendingTileLoadCallbacks.Reset();
	for (TFunction<void()>& PrevCb : PreviousCallbacks)
	{
		if (PrevCb) PrevCb();
	}

	AsyncLoadTargetAsset = MapDataAsset;
	if (OnComplete) PendingTileLoadCallbacks.Add(MoveTemp(OnComplete));

	FStreamableManager& Streamable = UAssetManager::GetStreamableManager();
	TWeakObjectPtr<UGWM_MapManagerSubsystem> WeakThis(this);
	TWeakObjectPtr<UGWM_MapDataAsset> RequestedAsset(MapDataAsset);
	AsyncLoadHandle = Streamable.RequestAsyncLoad(TargetsToStream, [WeakThis, RequestedAsset]()
	{
		if (UGWM_MapManagerSubsystem* StrongThis = WeakThis.Get())
		{
			if (StrongThis->MapDataAsset && StrongThis->MapDataAsset == RequestedAsset.Get())
			{
				for (const FGWM_MapTileConfig& TileConfig : StrongThis->MapDataAsset->MapTiles)
				{
					if (UTexture2D* Tex = TileConfig.TileTexture.Get())
					{
						StrongThis->LoadedTileTextures.Add(TileConfig.TileTexture.ToSoftObjectPath(), Tex);
					}
				}
				if (UTexture2D* PlaceholderTex = StrongThis->MapDataAsset->PlaceholderTileTexture.Get())
				{
					StrongThis->LoadedTileTextures.Add(StrongThis->MapDataAsset->PlaceholderTileTexture.ToSoftObjectPath(), PlaceholderTex);
				}
			}

			StrongThis->AsyncLoadTargetAsset.Reset();
			TArray<TFunction<void()>> CallbacksToRun = MoveTemp(StrongThis->PendingTileLoadCallbacks);
			StrongThis->PendingTileLoadCallbacks.Reset();

			StrongThis->OnTileTexturesLoaded.Broadcast();
			for (TFunction<void()>& Cb : CallbacksToRun)
			{
				if (Cb) Cb();
			}
		}
	});
}

UTexture2D* UGWM_MapManagerSubsystem::GetLoadedTileTexture(const FGWM_MapTileConfig& TileConfig) const
{
	if (TileConfig.TileTexture.IsNull()) return nullptr;

	const FSoftObjectPath TexturePath = TileConfig.TileTexture.ToSoftObjectPath();
	if (const TObjectPtr<UTexture2D>* LoadedTexture = LoadedTileTextures.Find(TexturePath)) return LoadedTexture->Get();

	return TileConfig.TileTexture.Get();
}

bool UGWM_MapManagerSubsystem::IsTileTextureLoaded(const FGWM_MapTileConfig& TileConfig) const
{
	if (TileConfig.TileTexture.IsNull()) return false;
	return LoadedTileTextures.Contains(TileConfig.TileTexture.ToSoftObjectPath()) || TileConfig.TileTexture.IsValid();
}

bool UGWM_MapManagerSubsystem::AreAllTilesLoaded() const
{
	if (!MapDataAsset) return true;
	for (const FGWM_MapTileConfig& TileConfig : MapDataAsset->MapTiles)
	{
		if (!TileConfig.TileTexture.IsNull() && !IsTileTextureLoaded(TileConfig)) return false;
	}
	return true;
}

FVector2D UGWM_MapManagerSubsystem::ConvertWorldToNormalized2D(const FVector& WorldLocation) const
{
	// 防止 NaN/Inf 或 Extent <= 0 导致异常坐标扩散至 UI 与缓存
	if (WorldLocation.ContainsNaN() || !FMath::IsFinite(WorldLocation.X) || !FMath::IsFinite(WorldLocation.Y)) return FVector2D(0.5f, 0.5f);
	if (CurrentMapBounds.Center.ContainsNaN() || CurrentMapBounds.Extent.ContainsNaN() || CurrentMapBounds.Extent.X <= 0.f || CurrentMapBounds.Extent.Y <= 0.f) return FVector2D(0.5f, 0.5f);

	const FVector2D MinBounds = CurrentMapBounds.Center - CurrentMapBounds.Extent;
	const FVector2D MaxBounds = CurrentMapBounds.Center + CurrentMapBounds.Extent;

	// 1. 横向 U：World Y 映射至 U。左侧(Min.Y)->0，右侧(Max.Y)->1
	const float U = FMath::GetMappedRangeValueClamped(
		FVector2D(MinBounds.Y, MaxBounds.Y), 
		FVector2D(0.f, 1.f), 
		WorldLocation.Y
	);

	// 2. 纵向 V：World X 映射至 V。
	// UE中，X正向为"上(北)"，UI坐标V的0在"上"。
	// 因此，Max.X(北) -> V=0，Min.X(南) -> V=1
	const float V = FMath::GetMappedRangeValueClamped(
		FVector2D(MaxBounds.X, MinBounds.X), 
		FVector2D(0.f, 1.f), 
		WorldLocation.X
	);

	return FVector2D(U, V);
}

FVector UGWM_MapManagerSubsystem::ConvertNormalized2DToWorld(const FVector2D& NormalizedUV, float WorldZ) const
{
	const float SafeZ = FMath::IsFinite(WorldZ) ? WorldZ : 0.0f;
	if (NormalizedUV.ContainsNaN() || !FMath::IsFinite(NormalizedUV.X) || !FMath::IsFinite(NormalizedUV.Y)) return FVector(0.f, 0.f, SafeZ);
	if (CurrentMapBounds.Center.ContainsNaN() || CurrentMapBounds.Extent.ContainsNaN() || CurrentMapBounds.Extent.X <= 0.f || CurrentMapBounds.Extent.Y <= 0.f) return FVector(0.f, 0.f, SafeZ);

	const FVector2D MinBounds = CurrentMapBounds.Center - CurrentMapBounds.Extent;
	const FVector2D MaxBounds = CurrentMapBounds.Center + CurrentMapBounds.Extent;

	// U -> World Y (0 -> Min.Y, 1 -> Max.Y)
	const float WorldY = FMath::Lerp(MinBounds.Y, MaxBounds.Y, NormalizedUV.X);

	// V -> World X (0 -> Max.X, 1 -> Min.X)
	const float WorldX = FMath::Lerp(MaxBounds.X, MinBounds.X, NormalizedUV.Y);

	return FVector(WorldX, WorldY, SafeZ);
}

EGWM_POIRegisterResult UGWM_MapManagerSubsystem::RegisterPOI(UGWM_MapPOIComponent* InPOI)
{
	if (!UGWM_MapSettings::GetActiveConfig().bEnablePOIRegistration) return EGWM_POIRegisterResult::InvalidComponent;
	if (!InPOI) return EGWM_POIRegisterResult::InvalidComponent;
	if (!IsValid(InPOI->GetOwner())) return EGWM_POIRegisterResult::InvalidOwner;
	if (InPOI->GetWorld() != GetWorld()) return EGWM_POIRegisterResult::WorldMismatch;

	const FGuid POIKey = InPOI->GetStablePOIId();
	if (!POIKey.IsValid()) return EGWM_POIRegisterResult::InvalidId;
	if (!InPOI->POIType.IsValid()) return EGWM_POIRegisterResult::InvalidPOIType;

	// 幂等性检查：如果该组件实例已被注册且键值匹配，标记缓存脏并广播以同步属性更新（如客户端 OnRep 后的优先级重排）
	if (const TObjectPtr<UGWM_MapPOIComponent>* ExistingPOI = RegisteredPOIs.Find(POIKey))
	{
		if (ExistingPOI->Get() == InPOI)
		{
			bRegisteredPOICacheDirty = true;
			OnPOIRegistered.Broadcast(InPOI);
			return EGWM_POIRegisterResult::AlreadyRegistered;
		}

		// 若存在同 ID 的另一有效组件实例（无论是否同属一个 Actor），均按 DuplicateId 拒绝，防止静默覆盖
		if (UGWM_MapPOIComponent* Other = ExistingPOI->Get())
		{
			if (IsValid(Other) && IsValid(Other->GetOwner()))
			{
				UE_LOG(LogTemp, Warning, TEXT("[GWM] Duplicate POI StableId '%s' collision between '%s.%s' and '%s.%s'!"),
					*POIKey.ToString(EGuidFormats::DigitsWithHyphens),
					*Other->GetOwner()->GetName(), *Other->GetName(),
					*InPOI->GetOwner()->GetName(), *InPOI->GetName());
				return EGWM_POIRegisterResult::DuplicateId;
			}
		}
	}

	RegisteredPOIs.Add(POIKey, InPOI);
	bRegisteredPOICacheDirty = true;
	OnPOIRegistered.Broadcast(InPOI);
	return EGWM_POIRegisterResult::Success;
}

bool UGWM_MapManagerSubsystem::UnregisterPOI(UGWM_MapPOIComponent* InPOI)
{
	if (!InPOI) return false;

	const FGuid POIKey = InPOI->GetStablePOIId();
	bool bRemoved = false;

	if (POIKey.IsValid() && RegisteredPOIs.Contains(POIKey) && RegisteredPOIs[POIKey] == InPOI)
	{
		RegisteredPOIs.Remove(POIKey);
		bRemoved = true;
	}
	else
	{
		// 备用兜底检索，防止运行时 ID 突变导致注销失效
		for (auto It = RegisteredPOIs.CreateIterator(); It; ++It)
		{
			if (It.Value() == InPOI)
			{
				It.RemoveCurrent();
				bRemoved = true;
				break;
			}
		}
	}

	if (bRemoved)
	{
		bRegisteredPOICacheDirty = true;
		OnPOIUnregistered.Broadcast(InPOI);
	}
	return bRemoved;
}

bool UGWM_MapManagerSubsystem::UnregisterPOIById(const FGuid& InStableId, UGWM_MapPOIComponent* ExpectedPOI)
{
	if (!InStableId.IsValid()) return false;

	if (const TObjectPtr<UGWM_MapPOIComponent>* Found = RegisteredPOIs.Find(InStableId))
	{
		UGWM_MapPOIComponent* FoundPOI = Found->Get();
		if (ExpectedPOI && FoundPOI != ExpectedPOI) return UnregisterPOI(ExpectedPOI);

		RegisteredPOIs.Remove(InStableId);
		bRegisteredPOICacheDirty = true;
		if (FoundPOI) OnPOIUnregistered.Broadcast(FoundPOI);
		return true;
	}

	return ExpectedPOI ? UnregisterPOI(ExpectedPOI) : false;
}

void UGWM_MapManagerSubsystem::NotifyPOILocationChanged(UGWM_MapPOIComponent* InPOI)
{
	if (!InPOI) return;
	OnPOILocationChanged.Broadcast(InPOI);
}

UGWM_MapPOIComponent* UGWM_MapManagerSubsystem::FindPOIByStableId(const FGuid& InStableId) const
{
	if (!InStableId.IsValid()) return nullptr;
	if (const TObjectPtr<UGWM_MapPOIComponent>* Found = RegisteredPOIs.Find(InStableId))
	{
		if (UGWM_MapPOIComponent* POI = Found->Get())
		{
			if (IsValid(POI) && IsValid(POI->GetOwner())) return POI;
		}
	}
	return nullptr;
}

TArray<UGWM_MapPOIComponent*> UGWM_MapManagerSubsystem::GetAllRegisteredPOIs() const
{
	TArray<UGWM_MapPOIComponent*> OutArray;
	const TArray<TWeakObjectPtr<UGWM_MapPOIComponent>>& POICache = GetRegisteredPOICache();
	OutArray.Reserve(POICache.Num());
	for (const TWeakObjectPtr<UGWM_MapPOIComponent>& POI : POICache)
	{
		if (UGWM_MapPOIComponent* POIPtr = POI.Get())
		{
			OutArray.Add(POIPtr);
		}
	}
	return OutArray;
}

bool UGWM_MapManagerSubsystem::RequestFastTravelToPOI(APlayerController* PC, const FGuid& StablePOIId)
{
	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableFastTravel) return false;
	if (!PC || !StablePOIId.IsValid()) return false;

	// 优先通过玩家的 UGWM_MapPlayerProxyComponent 统一走校验与扩展点（兼容挂载于 PlayerState / Pawn / Controller）
	UGWM_MapPlayerProxyComponent* Proxy = GetLocalPlayerProxyForController(PC);

	// 客户端路径直接向服务端发送 Server_RequestFastTravelById，避免尚未进入客户端网络相关性的远端动态 POI 被本地提前拦死
	if (!PC->HasAuthority() && PC->GetNetMode() != NM_Standalone)
	{
		if (!Proxy) return false;
		Proxy->Server_RequestFastTravelById(StablePOIId);
		return true;
	}

	UGWM_MapPOIComponent* TargetPOI = FindPOIByStableId(StablePOIId);
	FGWM_BakedPOIEntry BakedEntry;
	const bool bHasBaked = (!TargetPOI && FindBakedPOIByStableId(StablePOIId, BakedEntry));
	if (!TargetPOI && !bHasBaked) return false;

	if (Proxy)
	{
		const FVector FallbackLocation = TargetPOI ? TargetPOI->GetWorldLocation() : BakedEntry.WorldLocation;
		return Proxy->Internal_ExecuteFastTravel(TargetPOI, bHasBaked ? &BakedEntry : nullptr, FallbackLocation);
	}

	// 单机或无 Proxy 场景下的保底直传实现（仅服务端权威）
	const bool bPOIAllowsFastTravel = TargetPOI ? TargetPOI->bCanFastTravel : BakedEntry.bCanFastTravel;
	if (!bPOIAllowsFastTravel) return false;

	const FVector POIWorldLoc = TargetPOI ? TargetPOI->GetWorldLocation() : BakedEntry.WorldLocation;
	const FGameplayTag POIRegion = TargetPOI ? TargetPOI->RegionTag : BakedEntry.RegionTag;
	const bool bShowWhenUnrevealed = TargetPOI ? TargetPOI->bShowWhenUnrevealed : BakedEntry.bShowWhenUnrevealed;
	const FVector TeleportOffset = TargetPOI ? TargetPOI->TeleportOffset : BakedEntry.TeleportOffset;

	const bool bAllowUndiscovered = ActiveConfig.bAllowFastTravelToUndiscoveredOverride || (MapDataAsset && MapDataAsset->bAllowFastTravelToUndiscovered);
	const bool bRequireUnlocked = !bAllowUndiscovered;
	if (bRequireUnlocked && !bShowWhenUnrevealed && POIRegion.IsValid())
	{
		if (!IsRegionUnlockedForPlayer(PC, POIRegion)) return false;
	}

	APawn* Pawn = PC->GetPawn();
	if (!Pawn) return false;

	if (UPawnMovementComponent* MoveComp = Pawn->GetMovementComponent())
	{
		MoveComp->StopMovementImmediately();
	}

	FVector SafeOffset = TeleportOffset;
	if (SafeOffset.IsNearlyZero() && MapDataAsset) SafeOffset = MapDataAsset->FastTravelSafetyOffset;
	if (SafeOffset.IsNearlyZero()) SafeOffset = FVector(0.0f, 0.0f, 100.0f);

	const FVector TargetLocation = POIWorldLoc + SafeOffset;
	const FRotator TargetRotation(0.0f, TargetPOI && TargetPOI->GetOwner() ? TargetPOI->GetOwner()->GetActorRotation().Yaw : Pawn->GetActorRotation().Yaw, 0.0f);

	FVector SpotLocation = TargetLocation;
	if (UWorld* World = GetWorld())
	{
		World->FindTeleportSpot(Pawn, SpotLocation, TargetRotation);
	}

	const bool bTeleported = Pawn->TeleportTo(SpotLocation, TargetRotation, false, false);
	if (bTeleported)
	{
		PC->SetControlRotation(TargetRotation);
		PC->ClientSetRotation(TargetRotation);
	}
	return bTeleported;
}

const TArray<TWeakObjectPtr<UGWM_MapPOIComponent>>& UGWM_MapManagerSubsystem::GetRegisteredPOICache() const
{
	if (bRegisteredPOICacheDirty)
	{
		RebuildRegisteredPOICache();
	}
	return CachedRegisteredPOIs;
}

void UGWM_MapManagerSubsystem::UnlockRegion(FGameplayTag RegionTag)
{
	AddUnlockedRegionToLocalCache(RegionTag);
}

bool UGWM_MapManagerSubsystem::IsRegionUnlocked(FGameplayTag RegionTag) const
{
	if (!RegionTag.IsValid()) return false;
	if (!UGWM_MapSettings::GetActiveConfig().bEnableFogOfWar) return true;

	return UnlockedRegions.Contains(RegionTag);
}

bool UGWM_MapManagerSubsystem::IsRegionUnlockedForPlayer(const APlayerController* PC, FGameplayTag RegionTag) const
{
	if (!RegionTag.IsValid()) return false;
	if (!UGWM_MapSettings::GetActiveConfig().bEnableFogOfWar) return true;

	if (PC)
	{
		if (const ULocalPlayer* LocalPlayer = PC->GetLocalPlayer())
		{
			if (const TSet<FGameplayTag>* PlayerRegions = PerLocalPlayerUnlockedRegions.Find(TWeakObjectPtr<ULocalPlayer>(const_cast<ULocalPlayer*>(LocalPlayer)))) return PlayerRegions->Contains(RegionTag);
		}
		if (const UGWM_MapPlayerProxyComponent* Proxy = GetLocalPlayerProxyForController(PC)) return Proxy->HasUnlockedRegion(RegionTag);
	}

	return UnlockedRegions.Contains(RegionTag);
}

TArray<FGameplayTag> UGWM_MapManagerSubsystem::GetUnlockedRegionsSnapshot() const
{
	TArray<FGameplayTag> Snapshot;
	Snapshot.Reserve(UnlockedRegions.Num());
	for (const FGameplayTag& RegionTag : UnlockedRegions)
	{
		if (RegionTag.IsValid())
		{
			Snapshot.Add(RegionTag);
		}
	}

	Snapshot.Sort([](const FGameplayTag& A, const FGameplayTag& B)
	{
		return A.GetTagName().LexicalLess(B.GetTagName());
	});
	return Snapshot;
}

void UGWM_MapManagerSubsystem::ReplaceUnlockedRegions(const TArray<FGameplayTag>& InUnlockedRegions)
{
	UnlockedRegions.Reset();
	for (const FGameplayTag& RegionTag : InUnlockedRegions)
	{
		if (RegionTag.IsValid())
		{
			UnlockedRegions.Add(RegionTag);
		}
	}

	OnUnlockedRegionsReplaced.Broadcast();
}

bool UGWM_MapManagerSubsystem::SyncUnlockedRegionsFromProxy(const UGWM_MapPlayerProxyComponent* PlayerProxy)
{
	if (!PlayerProxy) return false;

	// #3 修复：直接判断 Proxy 是否属于本地 PC，避免 "LocalProxy 尚未注册 → 解析失败 →
	// 灌别人的 UnlockedRegions" 时序污染。案例：Split-screen 下也以 PC->IsLocalController 为准。
	if (!IsProxyLocalPlayer(PlayerProxy))
	{
		const UWorld* World = GetWorld();
		const bool bIsDedicated = IsDedicatedServerWorld();
		const AController* OwnerCtrl = ResolveProxyOwningController(PlayerProxy);
		const bool bIsRemoteClientOnServer = (PlayerProxy->GetOwnerRole() == ROLE_Authority && World && World->GetNetMode() != NM_Standalone && OwnerCtrl && !OwnerCtrl->IsLocalController());

		if (bIsDedicated || bIsRemoteClientOnServer || PlayerProxy->IsBotProxy()) return false;

		UGWM_MapPlayerProxyComponent* NonConstProxy = const_cast<UGWM_MapPlayerProxyComponent*>(PlayerProxy);
		FPendingSyncEntry& Entry = PendingSyncProxies.FindOrAdd(NonConstProxy);
		if (Entry.RemainingRetries <= 0)
		{
			Entry.RemainingRetries = GWM_PendingSyncRetryAttempts;
		}
		Entry.bPendingBroadcastNewlyUnlocked = true;
		StartRetryTimer();
		return false;
	}

	PendingSyncProxies.Remove(const_cast<UGWM_MapPlayerProxyComponent*>(PlayerProxy));

	ApplyUnlockedRegionsFromProxy(PlayerProxy);
	return true;
}

bool UGWM_MapManagerSubsystem::ReplaceUnlockedRegionsFromProxy(const UGWM_MapPlayerProxyComponent* PlayerProxy, bool bRequireLocalPlayer, bool bBroadcastNewlyUnlocked)
{
	if (!PlayerProxy) return false;

	if (bRequireLocalPlayer && !IsProxyLocalPlayer(PlayerProxy))
	{
		const UWorld* World = GetWorld();
		const bool bIsDedicated = IsDedicatedServerWorld();
		const AController* OwnerCtrl = ResolveProxyOwningController(PlayerProxy);
		const bool bIsRemoteClientOnServer = (PlayerProxy->GetOwnerRole() == ROLE_Authority && World && World->GetNetMode() != NM_Standalone && OwnerCtrl && !OwnerCtrl->IsLocalController());

		if (bIsDedicated || bIsRemoteClientOnServer || PlayerProxy->IsBotProxy()) return false;

		UGWM_MapPlayerProxyComponent* NonConstProxy = const_cast<UGWM_MapPlayerProxyComponent*>(PlayerProxy);
		FPendingSyncEntry& Entry = PendingSyncProxies.FindOrAdd(NonConstProxy);
		if (Entry.RemainingRetries <= 0)
		{
			Entry.RemainingRetries = GWM_PendingSyncRetryAttempts;
		}
		Entry.bPendingBroadcastNewlyUnlocked |= bBroadcastNewlyUnlocked;
		StartRetryTimer();
		return false;
	}

	PendingSyncProxies.Remove(const_cast<UGWM_MapPlayerProxyComponent*>(PlayerProxy));
	const_cast<UGWM_MapPlayerProxyComponent*>(PlayerProxy)->BindLocalTrackingDelegates();

	ApplyUnlockedRegionsFromProxy(PlayerProxy, bBroadcastNewlyUnlocked);
	return true;
}

void UGWM_MapManagerSubsystem::ApplyUnlockedRegionsFromProxy(const UGWM_MapPlayerProxyComponent* PlayerProxy, bool bBroadcastNewlyUnlocked)
{
	// 清理失效分屏 LocalPlayer 弱引用条目
	for (auto It = PerLocalPlayerUnlockedRegions.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}

	const UWorld* World = GetWorld();
	const APlayerController* MatchingPC = FindMatchingLocalPlayerController(World, PlayerProxy);
	ULocalPlayer* MatchingLP = MatchingPC ? MatchingPC->GetLocalPlayer() : nullptr;
	const bool bUpdatesPrimaryCache = IsPrimaryLocalPlayer(World, MatchingLP);

	// 决定对比基线：分屏非主玩家以各自 LocalPlayer 集合为基线，主玩家/单机以 UnlockedRegions 为基线
	TSet<FGameplayTag>* TargetPlayerSet = MatchingLP ? &PerLocalPlayerUnlockedRegions.FindOrAdd(MatchingLP) : nullptr;
	const TSet<FGameplayTag>& BaselineSet = (bUpdatesPrimaryCache || !TargetPlayerSet) ? UnlockedRegions : *TargetPlayerSet;

	TArray<FGameplayTag> NewlyUnlocked;
	if (PlayerProxy)
	{
		for (const FGameplayTag& RegionTag : PlayerProxy->GetUnlockedRegions())
		{
			if (RegionTag.IsValid() && !BaselineSet.Contains(RegionTag))
			{
				NewlyUnlocked.Add(RegionTag);
			}
		}
	}

	if (TargetPlayerSet)
	{
		TargetPlayerSet->Reset();
		if (PlayerProxy)
		{
			for (const FGameplayTag& RegionTag : PlayerProxy->GetUnlockedRegions())
			{
				if (RegionTag.IsValid()) TargetPlayerSet->Add(RegionTag);
			}
		}
	}

	if (bUpdatesPrimaryCache)
	{
		UnlockedRegions.Reset();
		if (PlayerProxy)
		{
			for (const FGameplayTag& RegionTag : PlayerProxy->GetUnlockedRegions())
			{
				if (RegionTag.IsValid()) UnlockedRegions.Add(RegionTag);
			}
		}
	}

	if (bBroadcastNewlyUnlocked && bUpdatesPrimaryCache)
	{
		for (const FGameplayTag& NewTag : NewlyUnlocked)
		{
			OnRegionUnlocked.Broadcast(NewTag);
			OnRegionUnlockedNative.Broadcast(NewTag);
		}
	}
	if (bUpdatesPrimaryCache)
	{
		OnUnlockedRegionsReplaced.Broadcast();
	}
}

void UGWM_MapManagerSubsystem::RegisterPlayerProxy(UGWM_MapPlayerProxyComponent* InProxy)
{
	if (InProxy)
	{
		RegisteredPlayerProxies.AddUnique(InProxy);
		bPlayerProxyCacheDirty = true;
		bVisibleCustomMarkerCacheDirty = true;
		ReplaceUnlockedRegionsFromProxy(InProxy, /*bRequireLocalPlayer*/ true, /*bBroadcastNewlyUnlocked*/ false);
	}
}

void UGWM_MapManagerSubsystem::UnregisterPlayerProxy(UGWM_MapPlayerProxyComponent* InProxy)
{
	if (InProxy)
	{
		RegisteredPlayerProxies.Remove(InProxy);
		PendingSyncProxies.Remove(InProxy);
		if (PendingSyncProxies.Num() == 0)
		{
			StopRetryTimer();
		}
		bPlayerProxyCacheDirty = true;
		bVisibleCustomMarkerCacheDirty = true;
	}
}

TArray<UGWM_MapPlayerProxyComponent*> UGWM_MapManagerSubsystem::GetAllPlayerProxies() const
{
	TArray<UGWM_MapPlayerProxyComponent*> OutArray;
	const TArray<TWeakObjectPtr<UGWM_MapPlayerProxyComponent>>& ProxyCache = GetPlayerProxyCache();
	OutArray.Reserve(ProxyCache.Num());
	for (const TWeakObjectPtr<UGWM_MapPlayerProxyComponent>& Proxy : ProxyCache)
	{
		if (UGWM_MapPlayerProxyComponent* ProxyPtr = Proxy.Get())
		{
			OutArray.Add(ProxyPtr);
		}
	}
	return OutArray;
}

const TArray<TWeakObjectPtr<UGWM_MapPlayerProxyComponent>>& UGWM_MapManagerSubsystem::GetPlayerProxyCache() const
{
	if (bPlayerProxyCacheDirty)
	{
		RebuildPlayerProxyCache();
	}
	return CachedPlayerProxies;
}

TArray<FGWM_CustomMarker> UGWM_MapManagerSubsystem::GetAllVisibleCustomMarkers() const
{
	return GetVisibleCustomMarkerCache();
}

const TArray<FGWM_CustomMarker>& UGWM_MapManagerSubsystem::GetVisibleCustomMarkerCache() const
{
	if (bVisibleCustomMarkerCacheDirty)
	{
		RebuildVisibleCustomMarkerCache();
	}
	return CachedVisibleCustomMarkers;
}

void UGWM_MapManagerSubsystem::MarkCustomMarkerCacheDirty()
{
	bVisibleCustomMarkerCacheDirty = true;
}

void UGWM_MapManagerSubsystem::HideCustomMarkerLocally(FGuid MarkerID)
{
	LocalHiddenMarkers.Add(MarkerID);
	bVisibleCustomMarkerCacheDirty = true;
}

bool UGWM_MapManagerSubsystem::ToggleCustomMarkerDimmedLocally(FGuid MarkerID)
{
	if (!MarkerID.IsValid()) return false;
	if (LocalDimmedMarkers.Contains(MarkerID))
	{
		LocalDimmedMarkers.Remove(MarkerID);
		return false;
	}
	LocalDimmedMarkers.Add(MarkerID);
	return true;
}

bool UGWM_MapManagerSubsystem::IsCustomMarkerDimmedLocally(FGuid MarkerID) const
{
	return LocalDimmedMarkers.Contains(MarkerID);
}

UGWM_MapPlayerProxyComponent* UGWM_MapManagerSubsystem::GetLocalPlayerProxyForController(const APlayerController* PC) const
{
	if (!PC) return nullptr;

	// 统一支持 PlayerState / Pawn / Controller 三种挂载位置
	if (APlayerState* PS = PC->PlayerState)
	{
		if (UGWM_MapPlayerProxyComponent* Proxy = PS->FindComponentByClass<UGWM_MapPlayerProxyComponent>()) return Proxy;
	}
	if (APawn* Pawn = PC->GetPawn())
	{
		if (UGWM_MapPlayerProxyComponent* Proxy = Pawn->FindComponentByClass<UGWM_MapPlayerProxyComponent>()) return Proxy;
	}
	if (UGWM_MapPlayerProxyComponent* Proxy = PC->FindComponentByClass<UGWM_MapPlayerProxyComponent>()) return Proxy;

	return nullptr;
}

UGWM_MapPlayerProxyComponent* UGWM_MapManagerSubsystem::GetLocalPlayerProxy() const
{
	// 纯只读查询（严禁在 BlueprintPure const 内使用 const_cast 触发同步、广播委托或发 RPC）
	if (const UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* PC = It->Get();
			if (!PC || !PC->IsLocalController()) continue;

			if (UGWM_MapPlayerProxyComponent* Proxy = GetLocalPlayerProxyForController(PC)) return Proxy;
		}

		for (const TWeakObjectPtr<UGWM_MapPlayerProxyComponent>& ProxyWeak : GetPlayerProxyCache())
		{
			if (UGWM_MapPlayerProxyComponent* Proxy = ProxyWeak.Get())
			{
				if (IsProxyLocalPlayer(Proxy)) return Proxy;
			}
		}

		if (World->GetNetMode() == NM_Standalone && RegisteredPlayerProxies.Num() == 1 && IsValid(RegisteredPlayerProxies[0].Get()))
		{
			UGWM_MapPlayerProxyComponent* FallbackProxy = RegisteredPlayerProxies[0].Get();
			if (FallbackProxy->IsBotProxy()) return nullptr;
			return FallbackProxy;
		}
	}
	return nullptr;
}

bool UGWM_MapManagerSubsystem::IsProxyLocalPlayer(const UGWM_MapPlayerProxyComponent* PlayerProxy) const
{
	if (!PlayerProxy || PlayerProxy->IsBotProxy()) return false;

	const AActor* OwnerActor = PlayerProxy->GetOwner();
	if (!OwnerActor) return false;

	if (const AController* OwnerCtrl = ResolveProxyOwningController(PlayerProxy))
	{
		if (OwnerCtrl->IsLocalController()) return true;
	}

	const UWorld* World = GetWorld();
	if (!World) return false;

	// 遍历所有本地 PlayerController（同时兼容 split-screen 与挂载在 PlayerState / Pawn / Controller 上）
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (!PC || !PC->IsLocalController()) continue;

		if (PC == OwnerActor || PC->PlayerState == OwnerActor || PC->GetPawn() == OwnerActor) return true;
	}

	return false;
}

UGWM_MapPOIComponent* UGWM_MapManagerSubsystem::FindFastTravelPOINearLocation(const FVector& WorldLocation, float Radius) const
{
	if (Radius <= 0.0f) return nullptr;

	const float MaxDistSq = FMath::Square(Radius);
	float BestDistSq = MaxDistSq;
	UGWM_MapPOIComponent* BestPOI = nullptr;

	for (const TWeakObjectPtr<UGWM_MapPOIComponent>& POIWeak : GetRegisteredPOICache())
	{
		UGWM_MapPOIComponent* POI = POIWeak.Get();
		if (!POI || !POI->bCanFastTravel) continue;

		const AActor* POIOwner = POI->GetOwner();
		if (!POIOwner) continue;

		const float DistSq = FVector::DistSquared(POIOwner->GetActorLocation(), WorldLocation);
		if (DistSq <= BestDistSq)
		{
			BestDistSq = DistSq;
			BestPOI = POI;
		}
	}

	return BestPOI;
}

void UGWM_MapManagerSubsystem::AddUnlockedRegionToLocalCache(FGameplayTag RegionTag)
{
	if (RegionTag.IsValid() && !UnlockedRegions.Contains(RegionTag))
	{
		UnlockedRegions.Add(RegionTag);
		OnRegionUnlocked.Broadcast(RegionTag);
		OnRegionUnlockedNative.Broadcast(RegionTag);
	}
}

void UGWM_MapManagerSubsystem::RebuildRegisteredPOICache() const
{
	CachedRegisteredPOIs.Reset(RegisteredPOIs.Num());
	for (auto It = const_cast<TMap<FGuid, TObjectPtr<UGWM_MapPOIComponent>>&>(RegisteredPOIs).CreateIterator(); It; ++It)
	{
		UGWM_MapPOIComponent* POI = It.Value().Get();
		if (!IsValid(POI) || !IsValid(POI->GetOwner()))
		{
			It.RemoveCurrent();
			continue;
		}
		CachedRegisteredPOIs.Add(POI);
	}

	// 按 DisplayPriority 升序排序（保证绘制时低优先级先画、高优先级覆盖在顶层；聚类时高优先级优先成为代表）
	CachedRegisteredPOIs.Sort([](const TWeakObjectPtr<UGWM_MapPOIComponent>& A, const TWeakObjectPtr<UGWM_MapPOIComponent>& B)
	{
		const UGWM_MapPOIComponent* POIA = A.Get();
		const UGWM_MapPOIComponent* POIB = B.Get();
		if (!POIA || !POIB) return POIA != nullptr;
		return POIA->DisplayPriority < POIB->DisplayPriority;
	});

	bRegisteredPOICacheDirty = false;
}

void UGWM_MapManagerSubsystem::RebuildPlayerProxyCache() const
{
	CachedPlayerProxies.Reset(RegisteredPlayerProxies.Num());
	for (const TObjectPtr<UGWM_MapPlayerProxyComponent>& Proxy : RegisteredPlayerProxies)
	{
		if (UGWM_MapPlayerProxyComponent* ProxyPtr = Proxy.Get())
		{
			CachedPlayerProxies.Add(ProxyPtr);
		}
	}
	bPlayerProxyCacheDirty = false;
}

void UGWM_MapManagerSubsystem::RebuildVisibleCustomMarkerCache() const
{
	CachedVisibleCustomMarkers.Reset();
	if (!UGWM_MapSettings::GetActiveConfig().bEnableCustomMarkers)
	{
		bVisibleCustomMarkerCacheDirty = false;
		return;
	}
	TSet<FGuid> CurrentMarkerIds;
	for (const TWeakObjectPtr<UGWM_MapPlayerProxyComponent>& ProxyWeak : GetPlayerProxyCache())
	{
		if (const UGWM_MapPlayerProxyComponent* Proxy = ProxyWeak.Get())
		{
			for (const FGWM_CustomMarker& Marker : Proxy->CustomMarkers)
			{
				if (Marker.MarkerID.IsValid())
				{
					CurrentMarkerIds.Add(Marker.MarkerID);
				}

				if (!LocalHiddenMarkers.Contains(Marker.MarkerID))
				{
					CachedVisibleCustomMarkers.Add(Marker);
				}
			}
		}
	}

	for (auto It = LocalHiddenMarkers.CreateIterator(); It; ++It)
	{
		if (!CurrentMarkerIds.Contains(*It)) It.RemoveCurrent();
	}
	// 同步清理已失效/已删除标记对应的弱化状态，避免 LocalDimmedMarkers 内存慢增长
	for (auto It = LocalDimmedMarkers.CreateIterator(); It; ++It)
	{
		if (!CurrentMarkerIds.Contains(*It)) It.RemoveCurrent();
	}

	bVisibleCustomMarkerCacheDirty = false;
}

void UGWM_MapManagerSubsystem::StartRetryTimer()
{
	UWorld* World = GetWorld();
	if (World && !RetryTimerHandle.IsValid())
	{
		World->GetTimerManager().SetTimer(
			RetryTimerHandle,
			this,
			&UGWM_MapManagerSubsystem::RetryPendingSyncs,
			GWM_PendingSyncRetryIntervalSeconds,
			true
		);
	}
}

void UGWM_MapManagerSubsystem::StopRetryTimer()
{
	UWorld* World = GetWorld();
	if (World && RetryTimerHandle.IsValid())
	{
		World->GetTimerManager().ClearTimer(RetryTimerHandle);
	}
}

void UGWM_MapManagerSubsystem::RetryPendingSyncs()
{
	TArray<TPair<TWeakObjectPtr<UGWM_MapPlayerProxyComponent>, bool>> ReadyProxies;
	TArray<TWeakObjectPtr<UGWM_MapPlayerProxyComponent>> ExpiredProxies;

	for (auto It = PendingSyncProxies.CreateIterator(); It; ++It)
	{
		TWeakObjectPtr<UGWM_MapPlayerProxyComponent> WeakProxy = It.Key();
		FPendingSyncEntry& Entry = It.Value();

		UGWM_MapPlayerProxyComponent* Proxy = WeakProxy.Get();
		if (!Proxy || Proxy->IsBotProxy())
		{
			It.RemoveCurrent();
			continue;
		}

		if (IsProxyLocalPlayer(Proxy))
		{
			ReadyProxies.Emplace(WeakProxy, Entry.bPendingBroadcastNewlyUnlocked);
		}
		else
		{
			const UWorld* World = GetWorld();
			const bool bIsDedicated = IsDedicatedServerWorld();
			const AController* OwnerCtrl = ResolveProxyOwningController(Proxy);
			const bool bIsRemoteClientOnServer = (Proxy->GetOwnerRole() == ROLE_Authority && World && World->GetNetMode() != NM_Standalone && OwnerCtrl && !OwnerCtrl->IsLocalController());
			if (bIsDedicated || bIsRemoteClientOnServer)
			{
				ExpiredProxies.Add(WeakProxy);
			}
			else
			{
				Entry.RemainingRetries--;
				if (Entry.RemainingRetries <= 0) ExpiredProxies.Add(WeakProxy);
			}
		}
	}

	for (const TWeakObjectPtr<UGWM_MapPlayerProxyComponent>& WeakProxy : ExpiredProxies)
	{
		PendingSyncProxies.Remove(WeakProxy);
	}

	for (const TPair<TWeakObjectPtr<UGWM_MapPlayerProxyComponent>, bool>& ReadyEntry : ReadyProxies)
	{
		if (UGWM_MapPlayerProxyComponent* Proxy = ReadyEntry.Key.Get())
		{
			ReplaceUnlockedRegionsFromProxy(Proxy, /*bRequireLocalPlayer*/ true, /*bBroadcastNewlyUnlocked*/ ReadyEntry.Value);
			Proxy->BindLocalTrackingDelegates();
			Proxy->OnRep_PrimaryTargetId();
			Proxy->SetComponentTickEnabled(true);
			Proxy->RefreshCachedNormalizedLocation();
		}
	}

	if (PendingSyncProxies.Num() == 0)
	{
		StopRetryTimer();
	}
}

bool UGWM_MapManagerSubsystem::FindBakedPOIByStableId(const FGuid& StablePOIId, FGWM_BakedPOIEntry& OutBakedEntry) const
{
	if (!StablePOIId.IsValid() || !MapDataAsset) return false;
	for (const FGWM_BakedPOIEntry& Entry : MapDataAsset->BakedStaticPOIs)
	{
		if (Entry.StablePOIId == StablePOIId)
		{
			OutBakedEntry = Entry;
			return true;
		}
	}
	return false;
}

const TArray<FGWM_BakedPOIEntry>& UGWM_MapManagerSubsystem::GetBakedStaticPOIs() const
{
	static const TArray<FGWM_BakedPOIEntry> EmptyArray;
	if (MapDataAsset) return MapDataAsset->BakedStaticPOIs;
	return EmptyArray;
}

bool UGWM_MapManagerSubsystem::FindBakedPOINearLocation(const FVector& WorldLocation, float Radius, FGWM_BakedPOIEntry& OutBakedEntry) const
{
	if (Radius <= 0.0f || !MapDataAsset) return false;
	const float MaxDistSq = FMath::Square(Radius);
	float BestDistSq = MaxDistSq;
	bool bFound = false;

	for (const FGWM_BakedPOIEntry& Entry : MapDataAsset->BakedStaticPOIs)
	{
		if (!Entry.bCanFastTravel) continue;
		const float DistSq = FVector::DistSquared(Entry.WorldLocation, WorldLocation);
		if (DistSq <= BestDistSq)
		{
			BestDistSq = DistSq;
			OutBakedEntry = Entry;
			bFound = true;
		}
	}
	return bFound;
}

