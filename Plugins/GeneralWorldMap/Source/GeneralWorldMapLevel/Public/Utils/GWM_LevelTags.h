// Copyright @Xilan. Showcase Level & QA Testbed Native Gameplay Tags.

#pragma once

#include "CoreMinimal.h"
#include "NativeGameplayTags.h"

namespace GWM_LevelTags
{
	namespace Map
	{
		namespace POI
		{
			GENERALWORLDMAPLEVEL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(BossLate);
			GENERALWORLDMAPLEVEL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(QuestConcave);
			GENERALWORLDMAPLEVEL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Error);
			GENERALWORLDMAPLEVEL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LateBossStage);
		}

		namespace Region
		{
			GENERALWORLDMAPLEVEL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Root);
			GENERALWORLDMAPLEVEL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Error);
		}

		namespace World
		{
			GENERALWORLDMAPLEVEL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(ShowcaseArena);
		}
	}
}
