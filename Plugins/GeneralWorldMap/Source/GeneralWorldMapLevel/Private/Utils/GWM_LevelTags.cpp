// Copyright @Xilan. Showcase Level & QA Testbed Native Gameplay Tags.

#include "Utils/GWM_LevelTags.h"

namespace GWM_LevelTags
{
	namespace Map
	{
		namespace POI
		{
			UE_DEFINE_GAMEPLAY_TAG(BossLate, "Map.POI.BossLate");
			UE_DEFINE_GAMEPLAY_TAG(QuestConcave, "Map.POI.QuestConcave");
			UE_DEFINE_GAMEPLAY_TAG(Error, "Map.POI.Error");
			UE_DEFINE_GAMEPLAY_TAG(LateBossStage, "Map.POI.LateBossStage");
		}

		namespace Region
		{
			UE_DEFINE_GAMEPLAY_TAG(Root, "Map.Region");
			UE_DEFINE_GAMEPLAY_TAG(Error, "Map.Region.Error");
		}

		namespace World
		{
			UE_DEFINE_GAMEPLAY_TAG(ShowcaseArena, "Map.World.ShowcaseArena");
		}
	}
}
