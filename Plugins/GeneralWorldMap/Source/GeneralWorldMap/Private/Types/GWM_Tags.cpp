// Copyright @Xilan


#include "Types/GWM_Tags.h"

namespace GWM_Tags
{
	namespace Map
	{
		namespace POI
		{
			UE_DEFINE_GAMEPLAY_TAG(Root, "Map.POI");
			UE_DEFINE_GAMEPLAY_TAG(Town, "Map.POI.Town");
			UE_DEFINE_GAMEPLAY_TAG(Dungeon, "Map.POI.Dungeon");
			UE_DEFINE_GAMEPLAY_TAG(Shop, "Map.POI.Shop");
			UE_DEFINE_GAMEPLAY_TAG(Chest, "Map.POI.Chest");
			UE_DEFINE_GAMEPLAY_TAG(QuestGiver, "Map.POI.QuestGiver");
			UE_DEFINE_GAMEPLAY_TAG(Merchant, "Map.POI.Merchant");
			UE_DEFINE_GAMEPLAY_TAG(Player, "Map.POI.Player");
			UE_DEFINE_GAMEPLAY_TAG(OtherPlayer, "Map.POI.OtherPlayer");
			UE_DEFINE_GAMEPLAY_TAG(QuestTracking, "Map.POI.QuestTracking");
		}

		namespace Region
		{
			UE_DEFINE_GAMEPLAY_TAG(MainIsland, "Map.Region.MainIsland");
			UE_DEFINE_GAMEPLAY_TAG(SnowMountain, "Map.Region.SnowMountain");
			UE_DEFINE_GAMEPLAY_TAG(Ruins, "Map.Region.Ruins");
		}

		namespace World
		{
			UE_DEFINE_GAMEPLAY_TAG(DefaultFallback, "Map.World.DefaultFallback");
		}
	}
	//UE_DEFINE_GAMEPLAY_TAG(Blacksmith, "NPC.Blacksmith");
}