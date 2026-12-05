// Copyright Cooker Team. All Rights Reserved.

#include "Types/MNA_Tags.h"

namespace MNA_Tags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Chat_Channel_Global, "MNA.Chat.Channel.Global", "Global public world chat channel");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Chat_Channel_Party, "MNA.Chat.Channel.Party", "Lobby or team party chat channel");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Chat_Channel_Whisper, "MNA.Chat.Channel.Whisper", "Direct private whisper channel between two players");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Chat_Channel_System, "MNA.Chat.Channel.System", "System notification and command feedback channel");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Chat_Channel_Announcement, "MNA.Chat.Channel.Announcement", "Server-wide authoritative announcement channel");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Lobby_Mode_Standard, "MNA.Lobby.Mode.Standard", "Standard multiplayer session mode");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Lobby_Mode_Coop, "MNA.Lobby.Mode.Coop", "Cooperative multiplayer session mode");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Lobby_Mode_Competitive, "MNA.Lobby.Mode.Competitive", "Competitive multiplayer session mode");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Reconnect_Restored, "MNA.State.Reconnect.Restored", "Player gameplay snapshot captured/restored across reconnect grace");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Spectator_Active, "MNA.State.Spectator.Active", "Player is currently spectating live teammates");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Spectator_LateJoinHold, "MNA.State.Spectator.LateJoinHold", "Late-joining player is held in spectator awaiting host deployment");
}
