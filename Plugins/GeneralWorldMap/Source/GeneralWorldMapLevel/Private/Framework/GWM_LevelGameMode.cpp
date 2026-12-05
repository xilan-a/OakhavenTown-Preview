// Copyright @Xilan. Showcase Level & QA Testbed GameMode. (Cooker Build)

#include "Framework/GWM_LevelGameMode.h"
#include "Framework/GWM_LevelPlayerController.h"
#include "Framework/GWM_LevelCharacter.h"
#include "Actors/GWM_LevelArenaBuilder.h"
#include "Utils/GWM_LevelTags.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Data/GWM_MapDataAsset.h"
#include "Types/GWM_Tags.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TextureResource.h"

#define LOCTEXT_NAMESPACE "GWM_Showcase"

AGWM_LevelGameMode::AGWM_LevelGameMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultPawnClass = AGWM_LevelCharacter::StaticClass();
	PlayerControllerClass = AGWM_LevelPlayerController::StaticClass();
}

void AGWM_LevelGameMode::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();
	if (World)
	{
		const bool bIsDedicatedServer = IsRunningDedicatedServer() || World->IsNetMode(NM_DedicatedServer);

		bool bFoundBuilder = false;
		for (TActorIterator<AGWM_LevelArenaBuilder> It(World); It; ++It)
		{
			if (!IsValid(*It)) continue;
			bFoundBuilder = true;
			if (!bIsDedicatedServer && It->bSpawnDirectionalLighting) It->EnsureArenaLighting();
		}
		if (!bFoundBuilder)
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			World->SpawnActor<AGWM_LevelArenaBuilder>(AGWM_LevelArenaBuilder::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		}
	}

	RuntimeMapDataAsset = EnsureRuntimeMapDataAsset(World);
	EnsureRuntimeQuestSources(World);
	if (!RuntimeMapDataAsset) return;

	ProceduralTileTextures.Reset();
	for (const FGWM_MapTileConfig& Tile : RuntimeMapDataAsset->MapTiles)
	{
		if (UTexture2D* TileTex = Tile.TileTexture.Get()) ProceduralTileTextures.Add(TileTex);
	}
}

UGWM_MapDataAsset* AGWM_LevelGameMode::EnsureRuntimeMapDataAsset(UWorld* World)
{
	if (!World) return nullptr;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!MapSub) return nullptr;

	const bool bIsDedicatedServer = IsRunningDedicatedServer() || World->IsNetMode(NM_DedicatedServer);
	const FGameplayTag ShowcaseMapTag = GWM_LevelTags::Map::World::ShowcaseArena.GetTag();
	const FGuid RequiredShrineId(0xBA5E0001, 0x00000000, 0x00000000, 0x00000001);
	const FGuid RequiredCarrierId(0xFA150000, 0x00000000, 0x00000000, 0x00000001);
	UGWM_MapDataAsset* Existing = MapSub->GetMapDataAsset();
	if (Existing && Existing->MapId == ShowcaseMapTag && Existing->MapTiles.Num() >= 4)
	{
		const bool bHasShrine = Existing->BakedStaticPOIs.ContainsByPredicate([&](const FGWM_BakedPOIEntry& E)
		{
			return E.StablePOIId == RequiredShrineId && E.bShowWhenUnrevealed;
		});
		const bool bHasCarrier = Existing->BakedStaticPOIs.ContainsByPredicate([&](const FGWM_BakedPOIEntry& E)
		{
			return E.StablePOIId == RequiredCarrierId;
		});
		if (bHasShrine && bHasCarrier) return Existing;
	}

	// 使用 World / MapSub 作为 Outer，确保切图或销毁 World 时与世界生命周期对齐，不在 GameInstance 滞留
	UObject* Outer = static_cast<UObject*>(MapSub);
	const FName UniqueAssetName = MakeUniqueObjectName(Outer, UGWM_MapDataAsset::StaticClass(), FName(TEXT("RuntimeMapDataAsset_Showcase")));
	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(Outer, UniqueAssetName, RF_Transient);
	if (!DataAsset) return nullptr;

	DataAsset->MapId = ShowcaseMapTag;
	DataAsset->SchemaVersion = 1;
	DataAsset->TrackingArrivalDistance = 500.0f;
	DataAsset->FastTravelSafetyOffset = FVector(0.0f, 0.0f, 120.0f);

	// 全局理论边界：240m x 240m (Center: 0, 0, Extent: 12000, 12000)
	DataAsset->GlobalMapBounds.Center = FVector2D(0.0f, 0.0f);
	DataAsset->GlobalMapBounds.Extent = FVector2D(12000.0f, 12000.0f);

	// 本地化区域展示名（替代已从 Core 移除的硬编码文案）
	DataAsset->RegionDisplayNames.Reset();
	DataAsset->RegionDisplayNames.Add(GWM_Tags::Map::Region::MainIsland.GetTag(), LOCTEXT("RegionDisplayMainIsland", "主岛区 (MainIsland)"));
	DataAsset->RegionDisplayNames.Add(GWM_Tags::Map::Region::SnowMountain.GetTag(), LOCTEXT("RegionDisplaySnowMountain", "东北雪山 (SnowMountain)"));
	DataAsset->RegionDisplayNames.Add(GWM_Tags::Map::Region::Ruins.GetTag(), LOCTEXT("RegionDisplayRuins", "西南废墟 (Ruins)"));

	UTexture2D* TexNW = nullptr;
	UTexture2D* TexNE = nullptr;
	UTexture2D* TexSW = nullptr;
	UTexture2D* TexSE = nullptr;
	UTexture2D* TexChevron = nullptr;
	UTexture2D* TexCircle = nullptr;
	UTexture2D* TexDiamond = nullptr;

	// DedicatedServer 跳过全部渲染级程序化纹理创建，避免无意义的 CPU/内存开销
	if (!bIsDedicatedServer)
	{
		TexNW = CreateProceduralTileTexture(512, 512, FColor(45, 135, 60, 255), FColor(20, 70, 30, 255));
		TexNE = CreateProceduralTileTexture(512, 512, FColor(230, 240, 250, 255), FColor(160, 180, 205, 255));
		TexSW = CreateProceduralTileTexture(512, 512, FColor(145, 95, 65, 255), FColor(75, 45, 30, 255));
		TexSE = CreateProceduralTileTexture(512, 512, FColor(220, 200, 90, 255), FColor(140, 120, 45, 255));

		TexChevron = CreateChevronTexture(64, 64);
		TexCircle = CreateCircleBadgeTexture(64, 64);
		TexDiamond = CreateDiamondPinTexture(64, 64);

		DataAsset->PlayerArrowBrush.SetResourceObject(TexChevron);
		DataAsset->PlayerArrowBrush.ImageSize = FVector2D(32.f, 32.f);

		DataAsset->ClusterPOIBrush.SetResourceObject(TexCircle);
		DataAsset->ClusterPOIBrush.ImageSize = FVector2D(48.f, 48.f);

		DataAsset->DefaultPOIBrush.SetResourceObject(TexDiamond);
		DataAsset->DefaultPOIBrush.ImageSize = FVector2D(32.f, 32.f);

		DataAsset->QuestPOIBrush.SetResourceObject(TexCircle);
		DataAsset->QuestPOIBrush.ImageSize = FVector2D(36.f, 36.f);

		DataAsset->DefaultIconConfig.IconBrush.SetResourceObject(TexDiamond);
		DataAsset->DefaultIconConfig.IconSize = FVector2D(32.f, 32.f);

		DataAsset->PlaceholderTileTexture = TexNW;
	}

	// 3. 填充 2x2 切片定义 (MapTiles)
	DataAsset->MapTiles.Reset();

	// 切片 0_0 (西北)：X: +6000, Y: -6000, Extent: 6000, 6000
	{
		FGWM_MapTileConfig TileNW;
		TileNW.RegionTag = GWM_Tags::Map::Region::MainIsland;
		TileNW.TileTexture = TexNW;
		TileNW.WorldCenter = FVector2D(6000.0f, -6000.0f);
		TileNW.WorldExtent = FVector2D(6000.0f, 6000.0f);
		TileNW.ZOrder = 0;
		DataAsset->MapTiles.Add(TileNW);
	}

	// 切片 0_1 (东北)：X: +6000, Y: +6000, Extent: 6000, 6000
	{
		FGWM_MapTileConfig TileNE;
		TileNE.RegionTag = GWM_Tags::Map::Region::SnowMountain;
		TileNE.TileTexture = TexNE;
		TileNE.WorldCenter = FVector2D(6000.0f, 6000.0f);
		TileNE.WorldExtent = FVector2D(6000.0f, 6000.0f);
		TileNE.ZOrder = 0;
		DataAsset->MapTiles.Add(TileNE);
	}

	// 切片 1_0 (西南)：X: -6000, Y: -6000, Extent: 6000, 6000
	{
		FGWM_MapTileConfig TileSW;
		TileSW.RegionTag = GWM_Tags::Map::Region::Ruins;
		TileSW.TileTexture = TexSW;
		TileSW.WorldCenter = FVector2D(-6000.0f, -6000.0f);
		TileSW.WorldExtent = FVector2D(6000.0f, 6000.0f);
		TileSW.ZOrder = 0;
		DataAsset->MapTiles.Add(TileSW);
	}

	// 切片 1_1 (东南)：X: -6000, Y: +6000, Extent: 6000, 6000 (常开常亮切片)
	{
		FGWM_MapTileConfig TileSE;
		TileSE.RegionTag = FGameplayTag();
		TileSE.TileTexture = TexSE;
		TileSE.WorldCenter = FVector2D(-6000.0f, 6000.0f);
		TileSE.WorldExtent = FVector2D(6000.0f, 6000.0f);
		TileSE.ZOrder = 0;
		DataAsset->MapTiles.Add(TileSE);
	}

	// 4. 配置自定义标记白名单
	DataAsset->CustomMarkerOptions.Reset();
	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Chest);
	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Dungeon);
	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Shop);
	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Town);

	// 5. 配置常用 POI 图标属性与聚类豁免
	{
		FGWM_POIIconConfig QuestConfig;
		QuestConfig.DisplayName = LOCTEXT("POIDisplayQuestTracking", "任务追踪 (Quest Tracking)");
		QuestConfig.bNeverCluster = true;
		QuestConfig.IconColor = FLinearColor(1.0f, 0.85f, 0.2f, 1.0f);
		if (TexCircle) QuestConfig.IconBrush.SetResourceObject(TexCircle);
		QuestConfig.IconSize = FVector2D(36.f, 36.f);
		DataAsset->POIIconConfigs.Add(GWM_Tags::Map::POI::QuestTracking, QuestConfig);

		FGWM_POIIconConfig TownConfig;
		TownConfig.DisplayName = LOCTEXT("POIDisplayTown", "城镇 (Town)");
		TownConfig.IconColor = FLinearColor(0.2f, 0.7f, 1.0f, 1.0f);
		if (TexDiamond) TownConfig.IconBrush.SetResourceObject(TexDiamond);
		TownConfig.IconSize = FVector2D(32.f, 32.f);
		DataAsset->POIIconConfigs.Add(GWM_Tags::Map::POI::Town, TownConfig);

		FGWM_POIIconConfig DungeonConfig;
		DungeonConfig.DisplayName = LOCTEXT("POIDisplayDungeon", "地牢 (Dungeon)");
		DungeonConfig.IconColor = FLinearColor(0.9f, 0.2f, 0.2f, 1.0f);
		if (TexDiamond) DungeonConfig.IconBrush.SetResourceObject(TexDiamond);
		DungeonConfig.IconSize = FVector2D(32.f, 32.f);
		DataAsset->POIIconConfigs.Add(GWM_Tags::Map::POI::Dungeon, DungeonConfig);

		FGWM_POIIconConfig ChestConfig;
		ChestConfig.DisplayName = LOCTEXT("POIDisplayChest", "宝箱 (Chest)");
		ChestConfig.IconColor = FLinearColor(1.0f, 0.6f, 0.1f, 1.0f);
		if (TexDiamond) ChestConfig.IconBrush.SetResourceObject(TexDiamond);
		ChestConfig.IconSize = FVector2D(32.f, 32.f);
		DataAsset->POIIconConfigs.Add(GWM_Tags::Map::POI::Chest, ChestConfig);

		FGWM_POIIconConfig ShopConfig;
		ShopConfig.DisplayName = LOCTEXT("POIDisplayShop", "商铺 (Shop)");
		ShopConfig.IconColor = FLinearColor(0.3f, 0.9f, 0.4f, 1.0f);
		if (TexDiamond) ShopConfig.IconBrush.SetResourceObject(TexDiamond);
		ShopConfig.IconSize = FVector2D(32.f, 32.f);
		DataAsset->POIIconConfigs.Add(GWM_Tags::Map::POI::Shop, ShopConfig);

		FGWM_POIIconConfig MerchantConfig;
		MerchantConfig.DisplayName = LOCTEXT("POIDisplayMerchant", "商人 (Merchant)");
		MerchantConfig.IconColor = FLinearColor(0.8f, 0.4f, 0.9f, 1.0f);
		if (TexDiamond) MerchantConfig.IconBrush.SetResourceObject(TexDiamond);
		MerchantConfig.IconSize = FVector2D(32.f, 32.f);
		DataAsset->POIIconConfigs.Add(GWM_Tags::Map::POI::Merchant, MerchantConfig);

		FGWM_POIIconConfig PlayerConfig;
		PlayerConfig.DisplayName = LOCTEXT("POIDisplayPlayer", "玩家 (Player)");
		PlayerConfig.bNeverCluster = true;
		PlayerConfig.IconColor = FLinearColor(0.1f, 0.9f, 0.2f, 1.0f);
		if (TexChevron) PlayerConfig.IconBrush.SetResourceObject(TexChevron);
		PlayerConfig.IconSize = FVector2D(32.f, 32.f);
		DataAsset->POIIconConfigs.Add(GWM_Tags::Map::POI::Player, PlayerConfig);

		FGWM_POIIconConfig OtherPlayerConfig;
		OtherPlayerConfig.DisplayName = LOCTEXT("POIDisplayOtherPlayer", "队友 (Other Player)");
		OtherPlayerConfig.bNeverCluster = true;
		OtherPlayerConfig.IconColor = FLinearColor(0.3f, 0.5f, 1.0f, 1.0f);
		if (TexChevron) OtherPlayerConfig.IconBrush.SetResourceObject(TexChevron);
		OtherPlayerConfig.IconSize = FVector2D(32.f, 32.f);
		DataAsset->POIIconConfigs.Add(GWM_Tags::Map::POI::OtherPlayer, OtherPlayerConfig);

		FGWM_POIIconConfig QuestConcaveConfig;
		QuestConcaveConfig.DisplayName = LOCTEXT("POIDisplayQuestConcave", "凹多边形搜索区 (Concave Search Area)");
		QuestConcaveConfig.bNeverCluster = true;
		QuestConcaveConfig.IconColor = FLinearColor(1.0f, 0.85f, 0.2f, 1.0f);
		if (TexCircle) QuestConcaveConfig.IconBrush.SetResourceObject(TexCircle);
		QuestConcaveConfig.IconSize = FVector2D(36.f, 36.f);
		DataAsset->POIIconConfigs.Add(GWM_LevelTags::Map::POI::QuestConcave, QuestConcaveConfig);
	}

	// 6. 添加 Zone 6 与 Zone 3/5 离线烘焙 POI 预设
	{
		FGWM_BakedPOIEntry BakedShrine;
		BakedShrine.StablePOIId = RequiredShrineId;
		BakedShrine.POIType = GWM_Tags::Map::POI::Town;
		BakedShrine.LocationName = LOCTEXT("BakedShrineName", "远古圣殿 (Ancient Shrine) [离线烘焙]");
		BakedShrine.RegionTag = GWM_Tags::Map::Region::MainIsland;
		BakedShrine.WorldLocation = FVector(8000.0f, -5500.0f, 0.0f);
		BakedShrine.bCanFastTravel = true;
		BakedShrine.bCanTrack = true;
		BakedShrine.bShowWhenUnrevealed = true;
		BakedShrine.ArrivalRadius = 500.0f;
		DataAsset->BakedStaticPOIs.Add(BakedShrine);
	}

	// 6.1 添加 Zone 5 1.5km 远距空天母舰信标 (R4)
	{
		FGWM_BakedPOIEntry BakedCarrier;
		BakedCarrier.StablePOIId = RequiredCarrierId;
		BakedCarrier.POIType = GWM_Tags::Map::POI::QuestTracking;
		BakedCarrier.LocationName = LOCTEXT("BakedCarrierName", "1.5km 空天母舰信标");
		BakedCarrier.RegionTag = FGameplayTag();
		BakedCarrier.WorldLocation = FVector(-150000.0f, 0.0f, 15000.0f);
		BakedCarrier.bCanFastTravel = true;
		BakedCarrier.bCanTrack = true;
		BakedCarrier.bShowWhenUnrevealed = true;
		DataAsset->BakedStaticPOIs.Add(BakedCarrier);
	}

	// 6.2 添加 Zone 3 迷雾隐藏宝箱离线烘焙条目
	{
		FGWM_BakedPOIEntry BakedHiddenChest;
		BakedHiddenChest.StablePOIId = FGuid(0xC8E50001, 0x00000000, 0x00000000, 0x00000001);
		BakedHiddenChest.POIType = GWM_Tags::Map::POI::Chest;
		BakedHiddenChest.LocationName = LOCTEXT("BakedHiddenChestName", "迷雾隐藏宝箱 (Hidden In Fog)");
		BakedHiddenChest.RegionTag = GWM_Tags::Map::Region::SnowMountain.GetTag();
		BakedHiddenChest.WorldLocation = FVector(1500.0f, 7500.0f, 0.0f);
		BakedHiddenChest.bCanFastTravel = true;
		BakedHiddenChest.bCanTrack = true;
		BakedHiddenChest.bShowWhenUnrevealed = false;
		BakedHiddenChest.ArrivalRadius = 500.0f;
		DataAsset->BakedStaticPOIs.Add(BakedHiddenChest);
	}

	// 6.3 添加 Zone 5 45m 活跃信标离线烘焙条目
	{
		FGWM_BakedPOIEntry BakedBeacon45m;
		BakedBeacon45m.StablePOIId = FGuid(0xBEAC0045, 0x00000000, 0x00000000, 0x00000001);
		BakedBeacon45m.POIType = GWM_Tags::Map::POI::QuestTracking;
		BakedBeacon45m.LocationName = LOCTEXT("BakedBeacon45mName", "活跃信标目标 (Active Beacon 45m)");
		BakedBeacon45m.RegionTag = FGameplayTag();
		BakedBeacon45m.WorldLocation = FVector(-9000.0f, 0.0f, 0.0f);
		BakedBeacon45m.bCanFastTravel = false;
		BakedBeacon45m.bCanTrack = true;
		BakedBeacon45m.bShowWhenUnrevealed = true;
		BakedBeacon45m.ArrivalRadius = 500.0f;
		DataAsset->BakedStaticPOIs.Add(BakedBeacon45m);
	}

	DataAsset->UpdateBakedPOIsNormalized2D();

	// 7. 注入到全局地图管理器子系统（非 DS 路径会自动将瞬态切片纹理登记进 LoadedTileTextures 强引用表）
	MapSub->SetMapDataAsset(DataAsset);

	return DataAsset;
}

void AGWM_LevelGameMode::EnsureRuntimeQuestSources(UWorld* World)
{
	if (!World) return;

	UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!QuestSub) return;

	const FVector Vertices[6] = {
		FVector(-4000.0f, 4000.0f, 0.0f),
		FVector(-4000.0f, 7000.0f, 0.0f),
		FVector(-5500.0f, 7000.0f, 0.0f),
		FVector(-5500.0f, 5500.0f, 0.0f),
		FVector(-7000.0f, 5500.0f, 0.0f),
		FVector(-7000.0f, 4000.0f, 0.0f)
	};

	const FGameplayTag DummyTags[5] = {
		GWM_Tags::Map::POI::Town.GetTag(),
		GWM_Tags::Map::POI::Dungeon.GetTag(),
		GWM_Tags::Map::POI::Shop.GetTag(),
		GWM_Tags::Map::POI::Chest.GetTag(),
		GWM_Tags::Map::POI::Merchant.GetTag()
	};

	FGWM_QuestSourceData ConcaveQuest;
	ConcaveQuest.QuestTag = GWM_LevelTags::Map::POI::QuestConcave.GetTag();
	ConcaveQuest.QuestTitle = LOCTEXT("ConcaveQuestTitle", "调查凹多边形禁区 / Investigate Concave Area");
	ConcaveQuest.ObjectiveText = LOCTEXT("ConcaveQuestDesc", "探索 6 根金柱标定边界的 L 型搜索区域 / Explore the L-shaped boundary marked by 6 gold pillars");
	ConcaveQuest.bIsSearchArea = true;
	ConcaveQuest.WorldLocations.Append(Vertices, 6);
	ConcaveQuest.StageOrdinal = 1;

	FGWM_QuestSourceData NPCTrackingQuest;
	NPCTrackingQuest.QuestTag = GWM_Tags::Map::POI::QuestTracking.GetTag();
	NPCTrackingQuest.QuestTitle = LOCTEXT("NPCTrackingQuestTitle", "5通道动态 NPC 追踪 / 5-Channel Dynamic NPC Tracking");
	NPCTrackingQuest.ObjectiveText = LOCTEXT("NPCTrackingQuestDesc", "追踪靶标 A~E 并在世界地图与小地图上实时定位 / Track dummies A~E and locate them on map");
	for (int32 i = 0; i < 5; ++i)
	{
		NPCTrackingQuest.DynamicTargetTags.Add(DummyTags[i]);
	}
	NPCTrackingQuest.StageOrdinal = 1;

	QuestSub->UpdateQuestSources(World, { ConcaveQuest, NPCTrackingQuest });
}

UTexture2D* AGWM_LevelGameMode::CreateProceduralTileTexture(int32 Width, int32 Height, const FColor& BaseColor, const FColor& BorderColor)
{
	if (Width <= 0 || Height <= 0) return nullptr;

	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
	if (!Texture) return nullptr;

	Texture->SRGB = true;
	Texture->CompressionSettings = TC_Default;
	Texture->Filter = TF_Bilinear;

	if (FTexturePlatformData* PlatformData = Texture->GetPlatformData())
	{
		if (PlatformData->Mips.Num() > 0)
		{
			FTexture2DMipMap& Mip = PlatformData->Mips[0];
			void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
			if (Data)
			{
				FColor* Pixels = static_cast<FColor*>(Data);
				const int32 BorderThickness = 12;
				const int32 GridSpacing = 64;

				for (int32 Y = 0; Y < Height; ++Y)
				{
					for (int32 X = 0; X < Width; ++X)
					{
						const int32 Index = Y * Width + X;
						const bool bIsBorder = (X < BorderThickness || X >= Width - BorderThickness ||
							Y < BorderThickness || Y >= Height - BorderThickness);
						const bool bIsCenterCrosshair = (X == Width / 2 || Y == Height / 2);
						const bool bIsGrid = ((X % GridSpacing == 0) || (Y % GridSpacing == 0));

						if (bIsBorder)
						{
							Pixels[Index] = BorderColor;
						}
						else if (bIsCenterCrosshair)
						{
							Pixels[Index] = FColor((uint8)(255 - BorderColor.R), (uint8)(255 - BorderColor.G), (uint8)(255 - BorderColor.B), 255);
						}
						else if (bIsGrid)
						{
							Pixels[Index] = FColor(
								(uint8)FMath::Clamp(BaseColor.R + 25, 0, 255),
								(uint8)FMath::Clamp(BaseColor.G + 25, 0, 255),
								(uint8)FMath::Clamp(BaseColor.B + 25, 0, 255),
								255);
						}
						else
						{
							Pixels[Index] = BaseColor;
						}
					}
				}
				Mip.BulkData.Unlock();
			}
		}
	}

	Texture->UpdateResource();
	return Texture;
}

UTexture2D* AGWM_LevelGameMode::CreateChevronTexture(int32 Width, int32 Height)
{
	if (Width <= 0 || Height <= 0) return nullptr;

	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
	if (!Texture) return nullptr;

	Texture->SRGB = true;
	Texture->CompressionSettings = TC_Default;
	Texture->Filter = TF_Bilinear;

	if (FTexturePlatformData* PlatformData = Texture->GetPlatformData())
	{
		if (PlatformData->Mips.Num() > 0)
		{
			FTexture2DMipMap& Mip = PlatformData->Mips[0];
			void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
			if (Data)
			{
				FColor* Pixels = static_cast<FColor*>(Data);
				const float CenterX = (Width - 1) * 0.5f;
				const float CenterY = (Height - 1) * 0.5f;
				const float Scale = static_cast<float>(FMath::Min(Width, Height)) * 0.45f;

				for (int32 Y = 0; Y < Height; ++Y)
				{
					for (int32 X = 0; X < Width; ++X)
					{
						const int32 Index = Y * Width + X;
						const float NormX = (X - CenterX) / Scale;
						const float NormY = (Y - CenterY) / Scale;

						float MinDist = 1e6f;
						const float ArrowTipY = -1.0f;
						const float ArrowBaseY = 0.85f;
						const float ArrowIndentY = 0.35f;

						const float AbsX = FMath::Abs(NormX);
						bool bInsideArrow = false;

						if (NormY >= ArrowTipY && NormY <= ArrowBaseY)
						{
							const float ExpectedX = (NormY - ArrowTipY) / (ArrowBaseY - ArrowTipY) * 0.85f;
							const float BottomCutX = (NormY - ArrowIndentY) / (ArrowBaseY - ArrowIndentY) * 0.85f;
							if (AbsX <= ExpectedX)
							{
								if (NormY < ArrowIndentY || AbsX >= BottomCutX)
								{
									bInsideArrow = true;
									MinDist = FMath::Min(ExpectedX - AbsX, (NormY >= ArrowIndentY) ? (AbsX - BottomCutX) : (ExpectedX - AbsX));
								}
							}
						}

						if (bInsideArrow)
						{
							const float Alpha = FMath::Clamp(MinDist * Scale * 1.5f, 0.1f, 1.0f);
							Pixels[Index] = FColor(255, 255, 255, (uint8)(Alpha * 255));
						}
						else
						{
							Pixels[Index] = FColor(0, 0, 0, 0);
						}
					}
				}
				Mip.BulkData.Unlock();
			}
		}
	}

	Texture->UpdateResource();
	return Texture;
}

UTexture2D* AGWM_LevelGameMode::CreateCircleBadgeTexture(int32 Width, int32 Height)
{
	if (Width <= 0 || Height <= 0) return nullptr;

	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
	if (!Texture) return nullptr;

	Texture->SRGB = true;
	Texture->CompressionSettings = TC_Default;
	Texture->Filter = TF_Bilinear;

	if (FTexturePlatformData* PlatformData = Texture->GetPlatformData())
	{
		if (PlatformData->Mips.Num() > 0)
		{
			FTexture2DMipMap& Mip = PlatformData->Mips[0];
			void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
			if (Data)
			{
				FColor* Pixels = static_cast<FColor*>(Data);
				const float MinDim = static_cast<float>(FMath::Min(Width, Height));
				const float Radius = MinDim * 0.42f;
				const float InnerRadius = MinDim * 0.24f;
				const float CenterX = Width * 0.5f;
				const float CenterY = Height * 0.5f;

				for (int32 Y = 0; Y < Height; ++Y)
				{
					for (int32 X = 0; X < Width; ++X)
					{
						const int32 Index = Y * Width + X;
						const float Dist = FMath::Sqrt(FMath::Square(X - CenterX) + FMath::Square(Y - CenterY));

						if (Dist <= Radius)
						{
							const float EdgeDist = Radius - Dist;
							const float Alpha = FMath::Clamp(EdgeDist * 2.0f, 0.0f, 1.0f);
							if (Dist >= InnerRadius)
							{
								Pixels[Index] = FColor(255, 255, 255, (uint8)(Alpha * 255));
							}
							else
							{
								const float InnerAlpha = FMath::Clamp((InnerRadius - Dist) * 2.0f, 0.0f, 1.0f);
								const uint8 InnerShade = (uint8)(180 + 75 * InnerAlpha);
								Pixels[Index] = FColor(InnerShade, InnerShade, InnerShade, (uint8)(Alpha * 255));
							}
						}
						else
						{
							Pixels[Index] = FColor(0, 0, 0, 0);
						}
					}
				}
				Mip.BulkData.Unlock();
			}
		}
	}

	Texture->UpdateResource();
	return Texture;
}

UTexture2D* AGWM_LevelGameMode::CreateDiamondPinTexture(int32 Width, int32 Height)
{
	if (Width <= 0 || Height <= 0) return nullptr;

	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
	if (!Texture) return nullptr;

	Texture->SRGB = true;
	Texture->CompressionSettings = TC_Default;
	Texture->Filter = TF_Bilinear;

	if (FTexturePlatformData* PlatformData = Texture->GetPlatformData())
	{
		if (PlatformData->Mips.Num() > 0)
		{
			FTexture2DMipMap& Mip = PlatformData->Mips[0];
			void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
			if (Data)
			{
				FColor* Pixels = static_cast<FColor*>(Data);
				const float MinDim = static_cast<float>(FMath::Min(Width, Height));
				const float CenterX = Width * 0.5f;
				const float CenterY = Height * 0.5f;
				const float HalfSize = MinDim * 0.40f;
				const float DotRadius = MinDim * 0.08f;

				for (int32 Y = 0; Y < Height; ++Y)
				{
					for (int32 X = 0; X < Width; ++X)
					{
						const int32 Index = Y * Width + X;
						const float ManhattanDist = FMath::Abs(X - CenterX) + FMath::Abs(Y - CenterY);
						const float DotDist = FMath::Sqrt(FMath::Square(X - (CenterX - 0.5f)) + FMath::Square(Y - (CenterY - 0.5f)));

						if (ManhattanDist <= HalfSize)
						{
							if (DotDist <= DotRadius)
							{
								Pixels[Index] = FColor(20, 25, 35, 255);
							}
							else
							{
								const float EdgeDist = HalfSize - ManhattanDist;
								const float Alpha = FMath::Clamp(EdgeDist * 2.0f, 0.0f, 1.0f);
								Pixels[Index] = FColor(255, 255, 255, (uint8)(Alpha * 255));
							}
						}
						else
						{
							Pixels[Index] = FColor(0, 0, 0, 0);
						}
					}
				}
				Mip.BulkData.Unlock();
			}
		}
	}

	Texture->UpdateResource();
	return Texture;
}

#undef LOCTEXT_NAMESPACE
