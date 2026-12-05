// Copyright @Xilan

#include "Types/SDQ_Tags.h"

namespace SDQ_Tags
{
	namespace Dialogue
	{
		UE_DEFINE_GAMEPLAY_TAG(Daily, "Dialogue.Daily");
		UE_DEFINE_GAMEPLAY_TAG(Quest, "Dialogue.Quest");
		UE_DEFINE_GAMEPLAY_TAG(Function, "Dialogue.Function");
	}

	namespace Quest
	{
		UE_DEFINE_GAMEPLAY_TAG(MainRoot, "Quest.Main");
		UE_DEFINE_GAMEPLAY_TAG(SideRoot, "Quest.Side");

		namespace Main
		{
			UE_DEFINE_GAMEPLAY_TAG(FindBlacksmith, "Quest.Main.FindBlacksmith");
			namespace Stage
			{
				UE_DEFINE_GAMEPLAY_TAG(GoToForge, "Quest.Main.FindBlacksmith.Stage.GoToForge");
				UE_DEFINE_GAMEPLAY_TAG(TalkToSmith, "Quest.Main.FindBlacksmith.Stage.TalkToSmith");
				UE_DEFINE_GAMEPLAY_TAG(GetSword, "Quest.Main.FindBlacksmith.Stage.GetSword");
				UE_DEFINE_GAMEPLAY_TAG(GiveSword, "Quest.Main.FindBlacksmith.Stage.GiveSword");
			}
		}

		namespace Stage
		{
			UE_DEFINE_GAMEPLAY_TAG(Return, "Quest.Stage.Return");
			UE_DEFINE_GAMEPLAY_TAG(Success, "Quest.Stage.Success");
			UE_DEFINE_GAMEPLAY_TAG(Complete, "Quest.Stage.Complete");
			UE_DEFINE_GAMEPLAY_TAG(Failed, "Quest.Stage.Failed");
		}

		namespace Location
		{
			UE_DEFINE_GAMEPLAY_TAG(Forge, "Quest.Location.Forge");
		}
	}

	namespace NPC
	{
		UE_DEFINE_GAMEPLAY_TAG(Blacksmith, "NPC.Blacksmith");
	}
}
