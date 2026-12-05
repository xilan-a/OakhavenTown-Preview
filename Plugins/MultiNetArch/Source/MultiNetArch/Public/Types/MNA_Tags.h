// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NativeGameplayTags.h"

namespace MNA_Tags
{
	// Chat Channel Tags (Root: MNA.Chat.Channel)
	MULTINETARCH_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Chat_Channel_Global);
	MULTINETARCH_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Chat_Channel_Party);
	MULTINETARCH_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Chat_Channel_Whisper);
	MULTINETARCH_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Chat_Channel_System);
	MULTINETARCH_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Chat_Channel_Announcement);

	// Lobby Mode Tags (Root: MNA.Lobby.Mode)
	MULTINETARCH_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Lobby_Mode_Standard);
	MULTINETARCH_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Lobby_Mode_Coop);
	MULTINETARCH_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Lobby_Mode_Competitive);

	// Gameplay State & Snapshot Tags (Root: MNA.State)
	MULTINETARCH_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Reconnect_Restored);
	MULTINETARCH_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Spectator_Active);
	MULTINETARCH_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Spectator_LateJoinHold);
}
