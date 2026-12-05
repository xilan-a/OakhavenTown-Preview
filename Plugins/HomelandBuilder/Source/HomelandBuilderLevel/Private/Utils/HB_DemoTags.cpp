// Copyright Epic Games, Inc. All Rights Reserved.

#include "Utils/HB_DemoTags.h"

namespace HB_DemoTags
{
	namespace Tools
	{
		UE_DEFINE_GAMEPLAY_TAG(WateringCan,       "GameItems.Tools.WateringCan");
		UE_DEFINE_GAMEPLAY_TAG(GoldenWateringCan, "GameItems.Tools.GoldenWateringCan");
	}

	namespace Seed
	{
		UE_DEFINE_GAMEPLAY_TAG(Carrot,            "GameItems.Seed.Carrot");
		UE_DEFINE_GAMEPLAY_TAG(Blueberry,         "GameItems.Seed.Blueberry");
		UE_DEFINE_GAMEPLAY_TAG(AppleSapling,      "GameItems.Seed.AppleSapling");
		UE_DEFINE_GAMEPLAY_TAG(Pumpkin,           "GameItems.Seed.Pumpkin");
	}

	namespace Crop
	{
		UE_DEFINE_GAMEPLAY_TAG(Carrot,            "GameItems.Crop.Carrot");
		UE_DEFINE_GAMEPLAY_TAG(Blueberry,         "GameItems.Crop.Blueberry");
		UE_DEFINE_GAMEPLAY_TAG(Apple,             "GameItems.Crop.Apple");
		UE_DEFINE_GAMEPLAY_TAG(Pumpkin,           "GameItems.Crop.Pumpkin");
		UE_DEFINE_GAMEPLAY_TAG(Mushroom,          "GameItems.Crop.Mushroom");
	}

	namespace Fertilizer
	{
		UE_DEFINE_GAMEPLAY_TAG(Speed,             "Farming.Fertilizer.Speed");
		UE_DEFINE_GAMEPLAY_TAG(Yield,             "Farming.Fertilizer.Yield");
		UE_DEFINE_GAMEPLAY_TAG(Luck,              "Farming.Fertilizer.Luck");
		UE_DEFINE_GAMEPLAY_TAG(Quality,           "Farming.Fertilizer.Quality");
		UE_DEFINE_GAMEPLAY_TAG(WaterRetention,    "Farming.Fertilizer.WaterRetention");

		namespace Item
		{
			UE_DEFINE_GAMEPLAY_TAG(Speed,         "GameItems.Fertilizer.Speed");
			UE_DEFINE_GAMEPLAY_TAG(Yield,         "GameItems.Fertilizer.Yield");
			UE_DEFINE_GAMEPLAY_TAG(Luck,          "GameItems.Fertilizer.Luck");
			UE_DEFINE_GAMEPLAY_TAG(Quality,       "GameItems.Fertilizer.Quality");
			UE_DEFINE_GAMEPLAY_TAG(WaterRetention, "GameItems.Fertilizer.WaterRetention");
		}
	}

	namespace Build
	{
		UE_DEFINE_GAMEPLAY_TAG(Floor,             "GameItems.Build.Floor");
		UE_DEFINE_GAMEPLAY_TAG(Wall,              "GameItems.Build.Wall");
		UE_DEFINE_GAMEPLAY_TAG(WallDecor,         "GameItems.Build.WallDecor");
		UE_DEFINE_GAMEPLAY_TAG(Ceiling,           "GameItems.Build.Ceiling");
		UE_DEFINE_GAMEPLAY_TAG(Lamp,              "GameItems.Build.Lamp");
		UE_DEFINE_GAMEPLAY_TAG(Table,             "GameItems.Build.Table");
		UE_DEFINE_GAMEPLAY_TAG(TableDecor,        "GameItems.Build.TableDecor");
		UE_DEFINE_GAMEPLAY_TAG(SlopePillar,       "GameItems.Build.SlopePillar");
		UE_DEFINE_GAMEPLAY_TAG(Beacon,            "GameItems.Build.Beacon");
		UE_DEFINE_GAMEPLAY_TAG(Soil,              "GameItems.Build.Soil");
	}

	namespace Mat
	{
		UE_DEFINE_GAMEPLAY_TAG(Wood,              "GameItems.Mat.Wood");
		UE_DEFINE_GAMEPLAY_TAG(Stone,             "GameItems.Mat.Stone");
	}

	namespace Template
	{
		namespace Type
		{
			UE_DEFINE_GAMEPLAY_TAG(Shop,          "Template.Type.Shop");
			UE_DEFINE_GAMEPLAY_TAG(Warehouse,     "Template.Type.Warehouse");
			UE_DEFINE_GAMEPLAY_TAG(House,         "Template.Type.House");
		}
	}
}
