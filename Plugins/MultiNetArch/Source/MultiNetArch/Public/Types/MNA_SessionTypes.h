// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Engine/NetSerialization.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "Moderation/MNA_ChatModerationLibrary.h"
#include "UObject/SoftObjectPtr.h"
#include "MNA_SessionTypes.generated.h"

class AActor;
class APawn;
class UStaticMesh;
class UMaterialInterface;
class UMNA_LobbyStateComponent;

/**
 * Authoritative multiplayer lobby phase.
 */
UENUM(BlueprintType)
enum class EMNA_LobbyPhase : uint8
{
	None        UMETA(DisplayName = "非大厅"),
	Lobby       UMETA(DisplayName = "大厅准备中"),
	Countdown   UMETA(DisplayName = "开局倒计时"),
	Starting    UMETA(DisplayName = "正在进入游戏"),
	InGame      UMETA(DisplayName = "游戏中(白名单锁定)")
};

/**
 * Per-player online presence / activity status in multiplayer sessions.
 */
UENUM(BlueprintType)
enum class EMNA_PlayerOnlineStatus : uint8
{
	Online            UMETA(DisplayName = "在线 (Online)"),
	Ready             UMETA(DisplayName = "已准备 (Ready)"),
	Busy              UMETA(DisplayName = "忙碌/菜单中 (Busy)"),
	AFK               UMETA(DisplayName = "暂离 (AFK)"),
	DisconnectedGrace UMETA(DisplayName = "断线保留中 (Disconnected Grace)"),
	Spectating        UMETA(DisplayName = "观战中 (Spectating)")
};

/**
 * Semantic category of a 3D tactical world ping / waypoint marker.
 */
UENUM(BlueprintType)
enum class EMNA_PingType : uint8
{
	Location    UMETA(DisplayName = "位置标记 (Go Here)"),
	Danger      UMETA(DisplayName = "危险警报 (Danger/Enemy)"),
	Item        UMETA(DisplayName = "物资标记 (Item/Resource)"),
	Help        UMETA(DisplayName = "请求支援 (Need Help)"),
	Acknowledge UMETA(DisplayName = "收到确认 (On My Way)")
};

/**
 * Built-in 3D procedural shape silhouette or custom mesh selector for AMNA_WorldPingActor.
 */
UENUM(BlueprintType)
enum class EMNA_PingVisualShape : uint8
{
	DownwardCone    UMETA(DisplayName = "下指圆锥箭头 (Downward Arrow)"),
	ExclamationMark UMETA(DisplayName = "立体感叹号 (Exclamation Mark)"),
	RotatingDiamond UMETA(DisplayName = "旋转菱形水晶 (Rotating Diamond)"),
	PlusCross       UMETA(DisplayName = "立体十字徽标 (Plus Cross)"),
	RallyFlag       UMETA(DisplayName = "集结战旗 (Rally Flag)"),
	Sphere          UMETA(DisplayName = "高亮球体 (Glowing Sphere)"),
	CustomMesh      UMETA(DisplayName = "自定义静态网格 (Custom StaticMesh)")
};

/**
 * Configurable per-type 3D & 2D visual style stored in UMNA_DeveloperSettings / UMNA_ConfigDataAsset.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_WorldPingTypeStyle
{
	GENERATED_BODY()

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "MNA|Ping|Style")
	EMNA_PingType PingType = EMNA_PingType::Location;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "MNA|Ping|Style")
	FString DisplayLabel = TEXT("1 · 位置标记");

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "MNA|Ping|Style")
	FString SubtitleText = TEXT("集合 / 前往此处");

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "MNA|Ping|Style")
	FLinearColor ThemeColor = FLinearColor(0.122f, 0.839f, 1.000f, 1.0f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "MNA|Ping|Style")
	EMNA_PingVisualShape ShapePreset = EMNA_PingVisualShape::DownwardCone;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "MNA|Ping|Style")
	TSoftObjectPtr<UStaticMesh> CustomStaticMesh;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "MNA|Ping|Style")
	TSoftObjectPtr<UMaterialInterface> CustomMaterial;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "MNA|Ping|Style")
	FVector MeshScale = FVector::OneVector;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "MNA|Ping|Style", meta = (ClampMin = "0.2", ClampMax = "5.0"))
	float BeaconScale = 1.0f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "MNA|Ping|Style", meta = (ClampMin = "60.0", ClampMax = "800.0"))
	float LabelHeightOffset = 368.0f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "MNA|Ping|Style")
	bool bShowGroundRing = true;
};

/**
 * Replicated 3D tactical world ping item broadcast to all session players via FFastArraySerializer.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_WorldPingItem : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping")
	int32 PingId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping")
	FString SenderStableId;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping")
	FString SenderNickname;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping")
	EMNA_PingType PingType = EMNA_PingType::Location;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping")
	FVector_NetQuantize WorldLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping")
	FVector_NetQuantizeNormal SurfaceNormal = FVector::UpVector;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping")
	TWeakObjectPtr<AActor> TargetActor = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping")
	FString TargetLabel;

	/** Synchronized server world time (seconds) when ping was created */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping")
	double ServerTimestamp = 0.0;

	/** Synchronized server world time (seconds) when ping expires */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping")
	double ExpiresServerTime = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping")
	float DurationSeconds = 10.f;

	/** Copy payload fields in-place without overwriting FFastArraySerializerItem::ReplicationID */
	void CopyPayloadFrom(const FMNA_WorldPingItem& Other)
	{
		PingId = Other.PingId;
		SenderStableId = Other.SenderStableId;
		SenderNickname = Other.SenderNickname;
		PingType = Other.PingType;
		WorldLocation = Other.WorldLocation;
		SurfaceNormal = Other.SurfaceNormal;
		TargetActor = Other.TargetActor;
		TargetLabel = Other.TargetLabel;
		ServerTimestamp = Other.ServerTimestamp;
		ExpiresServerTime = Other.ExpiresServerTime;
		DurationSeconds = Other.DurationSeconds;
	}
};

/**
 * Delta-serialized FastArray container for active 3D tactical world pings.
 */
USTRUCT()
struct MULTINETARCH_API FMNA_WorldPingArray : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FMNA_WorldPingItem> Items;

	UPROPERTY(Transient, NotReplicated)
	TObjectPtr<UMNA_LobbyStateComponent> OwningLobbyComponent = nullptr;

	void PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters);

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FMNA_WorldPingItem, FMNA_WorldPingArray>(Items, DeltaParms, *this);
	}
};

template<>
struct TStructOpsTypeTraits<FMNA_WorldPingArray> : public TStructOpsTypeTraitsBase2<FMNA_WorldPingArray>
{
	enum
	{
		WithNetDeltaSerializer = true,
	};
};

/**
 * Category of a multiplayer collective vote or ready check.
 */
UENUM(BlueprintType)
enum class EMNA_VoteType : uint8
{
	ReadyCheck  UMETA(DisplayName = "全员就绪确认 (Ready Check)"),
	KickPlayer  UMETA(DisplayName = "投票移出玩家 (Vote Kick)"),
	MapTravel   UMETA(DisplayName = "投票切换关卡 (Vote Map Travel)"),
	Custom      UMETA(DisplayName = "自定义提案 (Custom Proposal)")
};

/**
 * Resolution outcome of a multiplayer vote session.
 */
UENUM(BlueprintType)
enum class EMNA_VoteResult : uint8
{
	None        UMETA(DisplayName = "进行中/无"),
	Passed      UMETA(DisplayName = "投票通过 (Passed)"),
	Failed      UMETA(DisplayName = "投票否决 (Failed)"),
	Timeout     UMETA(DisplayName = "超时未通过 (Timeout)"),
	Cancelled   UMETA(DisplayName = "已取消 (Cancelled)")
};

/**
 * Configuration options for starting an authoritative mandatory blocking vote session.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_MandatoryVoteOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Vote")
	EMNA_VoteType VoteType = EMNA_VoteType::ReadyCheck;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Vote")
	FString TopicTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Vote")
	FString TargetPayload;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Vote")
	FString InitiatorStableId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Vote")
	FString InitiatorNickname;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Vote")
	int32 OverrideRequiredVoters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Vote")
	bool bPauseWorld = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Vote")
	bool bAllowDisconnectShrink = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Vote")
	bool bPreemptNonMandatoryVote = false;

	/** Explicit server-only flag for trusted gameplay/system-initiated mandatory votes (bypasses player role checks) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Vote")
	bool bAuthoritySystemInitiated = false;
};

/**
 * Replicated state of an active or recently resolved multiplayer vote session.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_VoteSessionState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	int32 VoteId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	bool bIsActive = false;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	bool bIsMandatoryBlocking = false;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	bool bNoTimeLimit = false;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	bool bPauseWorld = true;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	bool bAllowDisconnectShrink = true;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	EMNA_VoteType VoteType = EMNA_VoteType::ReadyCheck;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	FString TopicTitle;

	/** Optional target payload (e.g. TargetStableId for KickPlayer, or MapPath for MapTravel) */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	FString TargetPayload;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	FString InitiatorStableId;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	FString InitiatorNickname;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	int32 RemainingSeconds = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	double EndServerWorldTimeSeconds = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	int32 RequiredVoterCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	TArray<FString> YesVoterIds;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	TArray<FString> NoVoterIds;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Vote")
	EMNA_VoteResult LastResult = EMNA_VoteResult::None;
};

/**
 * Server-authoritative record of a disconnected player's preserved Pawn during ReconnectGracePeriod.
 * When a client disconnects unexpectedly, the server unpossesses and retains their Pawn in-place for N seconds;
 * if the client reconnects within the grace window, their controller directly re-possesses the preserved Pawn.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_DisconnectedPawnRecord : public FFastArraySerializerItem
{
	GENERATED_BODY()

	/** Persistent cross-session StablePlayerId of the disconnected player */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Reconnect")
	FString StablePlayerId;

	/** Last known verified display nickname */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Reconnect")
	FString PlayerNickname;

	/** Preserved physical Pawn retained in the level during the grace window */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Reconnect")
	TWeakObjectPtr<APawn> PreservedPawn = nullptr;

	/** Snapshot of the Pawn's world transform at the moment of disconnect */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Reconnect")
	FTransform SavedTransform = FTransform::Identity;

	/** Snapshot of the Controller's view rotation at the moment of disconnect */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Reconnect")
	FRotator SavedControlRotation = FRotator::ZeroRotator;

	/** Synchronized server world time (seconds) when disconnect occurred */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Reconnect")
	double DisconnectServerTime = 0.0;

	/** Synchronized server world time (seconds) when the grace period expires */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Reconnect")
	double ExpirationServerTime = 0.0;

	/** Remaining grace seconds snapshot for UI / Scoreboard display (clients compute live countdown from ExpirationServerTime) */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Reconnect")
	int32 RemainingGraceSeconds = 0;

	/** Copy payload fields in-place without overwriting FFastArraySerializerItem::ReplicationID */
	void CopyPayloadFrom(const FMNA_DisconnectedPawnRecord& Other)
	{
		StablePlayerId = Other.StablePlayerId;
		PlayerNickname = Other.PlayerNickname;
		PreservedPawn = Other.PreservedPawn;
		SavedTransform = Other.SavedTransform;
		SavedControlRotation = Other.SavedControlRotation;
		DisconnectServerTime = Other.DisconnectServerTime;
		ExpirationServerTime = Other.ExpirationServerTime;
		RemainingGraceSeconds = Other.RemainingGraceSeconds;
	}
};

/**
 * Delta-serialized FastArray container for active disconnected reconnect-grace records.
 */
USTRUCT()
struct MULTINETARCH_API FMNA_DisconnectedPawnArray : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FMNA_DisconnectedPawnRecord> Items;

	UPROPERTY(Transient, NotReplicated)
	TObjectPtr<UMNA_LobbyStateComponent> OwningLobbyComponent = nullptr;

	void PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters);

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FMNA_DisconnectedPawnRecord, FMNA_DisconnectedPawnArray>(Items, DeltaParms, *this);
	}
};

template<>
struct TStructOpsTypeTraits<FMNA_DisconnectedPawnArray> : public TStructOpsTypeTraitsBase2<FMNA_DisconnectedPawnArray>
{
	enum
	{
		WithNetDeltaSerializer = true,
	};
};

/**
 * Packed spectator & late-join holding state replicated atomically by UMNA_LobbyPlayerComponent.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_SpectatorPlayerState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Spectator")
	bool bIsSpectating = false;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Spectator")
	bool bWaitingForLateJoinDeploy = false;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Spectator")
	FString SpectatedTargetStableId;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Spectator")
	FString SpectatedTargetNickname;

	bool operator==(const FMNA_SpectatorPlayerState& Other) const
	{
		return bIsSpectating == Other.bIsSpectating &&
			bWaitingForLateJoinDeploy == Other.bWaitingForLateJoinDeploy &&
			SpectatedTargetStableId == Other.SpectatedTargetStableId &&
			SpectatedTargetNickname == Other.SpectatedTargetNickname;
	}

	bool operator!=(const FMNA_SpectatorPlayerState& Other) const
	{
		return !(*this == Other);
	}
};

/**
 * Parameters for creating a commercial-grade multiplayer lobby session.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_SessionCreateParams
{
	GENERATED_BODY()

	/** Display name for the room in the server browser */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Session")
	FString RoomName;

	/** Optional room password (empty = public room) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Session")
	FString Password;

	/** Maximum player slots */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Session", meta = (ClampMin = "1", ClampMax = "64"))
	int32 MaxPlayers = 4;

	/** Whether to advertise over LAN instead of internet/Steam */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Session")
	bool bIsLAN = false;

	/** Lobby map package path (if empty, uses UMNA_Settings::DefaultLobbyMapPath) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Session")
	FString LobbyMapPath;

	/** Target gameplay map package path (if empty, uses UMNA_Settings::DefaultGameMapPath) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Session")
	FString GameMapPath;

	/** Gameplay mode tag advertised in session settings */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Session", meta = (Categories = "MNA.Lobby.Mode"))
	FGameplayTag ModeTag;

	/** Arbitrary key-value metadata advertised with the session */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Session")
	TMap<FString, FString> CustomMetadata;
};

/**
 * Filter parameters when searching for multiplayer sessions.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_SessionSearchFilter
{
	GENERATED_BODY()

	/** Substring filter on RoomName or HostName (case-insensitive) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Session")
	FString Keyword;

	/** Exclude rooms that have no open slots */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Session")
	bool bExcludeFull = false;

	/** Exclude rooms that require a password */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Session")
	bool bExcludePasswordProtected = false;

	/** Optional required mode tag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Session", meta = (Categories = "MNA.Lobby.Mode"))
	FGameplayTag RequiredModeTag;

	/** Max search results requested from OnlineSubsystem */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Session", meta = (ClampMin = "1", ClampMax = "500"))
	int32 MaxSearchResults = 50;
};

/**
 * Blueprint-friendly search result entry for the session browser UI.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_SessionSearchResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Session")
	int32 ResultIndex = -1;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Session")
	FString SessionName;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Session")
	FString HostName;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Session")
	int32 CurrentPlayers = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Session")
	int32 MaxPlayers = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Session")
	int32 PingInMs = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Session")
	bool bHasPassword = false;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Session", meta = (Categories = "MNA.Lobby.Mode"))
	FGameplayTag ModeTag;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Session")
	TMap<FString, FString> CustomMetadata;
};

/**
 * Authoritative room privilege tier assigned to each player.
 */
UENUM(BlueprintType)
enum class EMNA_PlayerPrivilegeRole : uint8
{
	Host        UMETA(DisplayName = "房主 (最高权限)"),
	Moderator   UMETA(DisplayName = "协管员 (副管理)"),
	Member      UMETA(DisplayName = "普通玩家"),
	Restricted  UMETA(DisplayName = "受限玩家")
};

/**
 * Per-player authoritative permission record replicated by UMNA_LobbyStateComponent via FFastArraySerializer.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_PlayerPermissionRecord : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	FString StablePlayerId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	FString LastKnownNickname;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	EMNA_PlayerPrivilegeRole Role = EMNA_PlayerPrivilegeRole::Member;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	bool bCanSendChat = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	bool bCanPlaceWorldPing = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	bool bCanInitiateVote = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	bool bCanToggleReady = true;

	/** Synchronized server world time (seconds) until which chat sending is muted */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	double ChatMutedUntilServerTime = 0.0;

	/** Copy payload fields in-place without overwriting FFastArraySerializerItem::ReplicationID */
	void CopyPayloadFrom(const FMNA_PlayerPermissionRecord& Other)
	{
		StablePlayerId = Other.StablePlayerId;
		LastKnownNickname = Other.LastKnownNickname;
		Role = Other.Role;
		bCanSendChat = Other.bCanSendChat;
		bCanPlaceWorldPing = Other.bCanPlaceWorldPing;
		bCanInitiateVote = Other.bCanInitiateVote;
		bCanToggleReady = Other.bCanToggleReady;
		ChatMutedUntilServerTime = Other.ChatMutedUntilServerTime;
	}
};

/**
 * Delta-serialized FastArray container for per-player room permissions.
 */
USTRUCT()
struct MULTINETARCH_API FMNA_PlayerPermissionArray : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FMNA_PlayerPermissionRecord> Items;

	UPROPERTY(Transient, NotReplicated)
	TObjectPtr<UMNA_LobbyStateComponent> OwningLobbyComponent = nullptr;

	void PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters);

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FMNA_PlayerPermissionRecord, FMNA_PlayerPermissionArray>(Items, DeltaParms, *this);
	}
};

template<>
struct TStructOpsTypeTraits<FMNA_PlayerPermissionArray> : public TStructOpsTypeTraitsBase2<FMNA_PlayerPermissionArray>
{
	enum
	{
		WithNetDeltaSerializer = true,
	};
};

/**
 * Server-only persistent anti-spam / auto-mute tracking record keyed by StablePlayerId
 * so reconnecting clients cannot wash away active chat auto-mutes or strike counts.
 */
USTRUCT()
struct MULTINETARCH_API FMNA_ServerChatModerationRecord
{
	GENERATED_BODY()

	FMNA_ChatSpamState SpamState;
	double LastActivityServerTime = 0.0;

	void Reset()
	{
		SpamState.Reset();
		LastActivityServerTime = 0.0;
	}
};

/**
 * Server-authoritative & persisted blacklist entry managed by the room Host (not replicated to non-admin clients).
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_HostBanRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	FString StablePlayerId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	FString Nickname;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	FString Reason;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	FString BannedByNickname;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	FString BanTimestampUtc;

	/** Optional linked platform UniqueNetId captured at ban time to prevent login-option evasion */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	FString BannedUniqueNetId;
};

/**
 * Replicated room base settings controlled exclusively by the Host.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_RoomBaseSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	FString RoomName = TEXT("MultiNetArch 联机房间");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority", meta = (ClampMin = "1", ClampMax = "64"))
	int32 MaxPlayers = 4;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	bool bRoomLocked = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	bool bAllowNonHostStartVote = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	bool bAllowWorldPing = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority", meta = (ClampMin = "0.0", ClampMax = "60.0"))
	float ChatSlowModeSeconds = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority", meta = (ClampMin = "0", ClampMax = "30"))
	int32 ReadyCountdownSeconds = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority", meta = (ClampMin = "0.0", ClampMax = "600.0"))
	float ReconnectGraceSeconds = 60.0f;

	/** When true during InGame phase, newly joined non-reconnecting players enter Spectator mode awaiting Host deployment */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|HostAuthority")
	bool bHoldLateJoinersInSpectator = false;
};

/**
 * Server-authoritative gameplay state handoff snapshot captured before PlayerState/PlayerController destruction
 * on unexpected disconnect, and restored onto the recreated PlayerController/PlayerState upon grace-period reconnect.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_ReconnectPlayerSnapshot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Reconnect")
	FString StablePlayerId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Reconnect")
	FString PlayerNickname;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Reconnect")
	float SavedScore = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Reconnect")
	FTransform SavedTransform = FTransform::Identity;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Reconnect")
	FRotator SavedControlRotation = FRotator::ZeroRotator;

	/** Arbitrary gameplay key-value attributes (e.g. Gold, Kills, TeamId, SelectedHero) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Reconnect")
	TMap<FName, FString> CustomKeyValues;

	/** Binary archive of APlayerState properties marked UPROPERTY(SaveGame) captured via ArIsSaveGame */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Reconnect")
	TArray<uint8> PlayerStateSaveGameBytes;

	/** Optional custom binary payload written by gameplay systems via IMNA_PlayerIdentityInterface or delegates */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Reconnect")
	TArray<uint8> CustomPayloadBytes;

	/** Gameplay state tags preserved across disconnect/reconnect */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Reconnect", meta = (Categories = "MNA.State"))
	FGameplayTagContainer StateTags;
};

/**
 * Real-time client network quality classification for UMNA_NetHealthWidget.
 */
UENUM(BlueprintType)
enum class EMNA_NetHealthLevel : uint8
{
	Good     UMETA(DisplayName = "网络极佳 (Good)"),
	Warning  UMETA(DisplayName = "弱网波动预警 (Warning)"),
	Critical UMETA(DisplayName = "严重高延迟/丢包 (Critical)")
};

/**
 * One-click weak-network emulation presets backed by UNetDriver::SetPacketSimulationSettings.
 */
UENUM(BlueprintType)
enum class EMNA_NetSimPreset : uint8
{
	Off              UMETA(DisplayName = "正常网络 (0ms / 0% 丢包)"),
	MildJitter       UMETA(DisplayName = "轻度波动 (80ms RTT / ±20ms / 1% 丢包)"),
	HighLatency      UMETA(DisplayName = "高延迟跨区 (180ms RTT / ±38ms / 3% 丢包)"),
	SeverePacketLoss UMETA(DisplayName = "恶劣弱网 (300ms RTT / ±70ms / 12% 丢包)")
};

/**
 * Sampled network telemetry snapshot for the local player connection.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_NetHealthSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Diagnostics")
	int32 PingMs = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Diagnostics")
	float JitterMs = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Diagnostics")
	float PacketLossPercent = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Diagnostics")
	EMNA_NetHealthLevel HealthLevel = EMNA_NetHealthLevel::Good;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Diagnostics")
	EMNA_NetSimPreset ActiveSimPreset = EMNA_NetSimPreset::Off;
};
