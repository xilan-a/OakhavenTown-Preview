// Copyright @Xilan

#include "Types/CCB_CollisionChannels.h"
#include "Settings/CCB_DeveloperSettings.h"

namespace CCB_Collision
{
	static TOptional<ECollisionChannel> ChannelOverride;

	ECollisionChannel GetCombatTraceChannel()
	{
		if (ChannelOverride.IsSet()) return ChannelOverride.GetValue();
		return UCCB_DeveloperSettings::GetActiveConfig().NetworkAndLagComp.CombatTraceChannel;
	}

	void SetCombatTraceChannelOverride(ECollisionChannel NewChannel)
	{
		ChannelOverride = NewChannel;
	}
}
