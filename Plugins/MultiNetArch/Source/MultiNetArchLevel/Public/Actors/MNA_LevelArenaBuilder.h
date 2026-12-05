// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Actors/MNA_LevelTestActors.h"
#include "MNA_LevelArenaBuilder.generated.h"

class APlayerController;

/**
 * Metadata describing one of the 10 bidirectional playtest stations
 * (Forward Stations 0..5 along +X `X = 0..9000` and Rear Expansion Stations B1..B4 along -X `X = -1800..-7200`).
 */
USTRUCT(BlueprintType)
struct MULTINETARCHLEVEL_API FMNA_ShowcaseZoneDescriptor
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	int32 ZoneIndex = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	FString ZoneTitle;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	FString ZoneSummary;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	FString HudStepGuide;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	FVector CenterLocation = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	FVector TeleportLandingLocation = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	FRotator TeleportLandingRotation = FRotator::ZeroRotator;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	FLinearColor AccentColor = FLinearColor::White;
};

/**
 * Connected 10-Station Bidirectional Multi-Window Guided Playtest Hall Builder for MultiNetArch (`L_MNA_Showcase`).
 * Generates a bright, continuous walkway along X (`X = -8200` to `+10000`, `Y = -900` to `+900`, `Z = 0`)
 * with 6 forward stations (`0..5` along `+X`) and 4 rear expansion stations (`6..9` along `-X`) spaced every 1800 cm,
 * operating 100% on real connected player windows.
 */
UCLASS()
class MULTINETARCHLEVEL_API AMNA_LevelArenaBuilder : public AActor
{
	GENERATED_BODY()

public:
	static constexpr int32 ExpectedArenaConsoleCount = 30;
	static constexpr int32 ExpectedTotalStationCount = 10;

	AMNA_LevelArenaBuilder();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase", meta = (WorldContext = "WorldContextObject"))
	static AMNA_LevelArenaBuilder* Get(const UObject* WorldContextObject);

	/** Single source of truth for all 10 bidirectional station descriptors (shared by ArenaBuilder, HUD, and ControlCenter) */
	static const TArray<FMNA_ShowcaseZoneDescriptor>& GetDefaultZoneDescriptors();

	/** Build or rebuild the entire 10-station bidirectional playtest hall */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "MNA|Showcase")
	void BuildShowcaseArena();

	/** Clear all procedurally spawned hall actors (including MNA_ArenaGenerated-tagged actors across reloads) */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "MNA|Showcase")
	void ClearSpawnedArenaActors();

	/** Ensure directional light, skylight, sky atmosphere, and height fog exist in the level (works on clients too) */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "MNA|Showcase")
	void EnsureArenaLighting();

	/** Execute server-authoritative real-player console actions and return localized feedback */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase")
	FString ExecuteServerConsoleAction(EMNA_LevelConsoleAction Action, APlayerController* InteractingPC, bool& bOutSuccess);

	/** Get all 10 bidirectional station descriptors (0..9) */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	const TArray<FMNA_ShowcaseZoneDescriptor>& GetZoneDescriptors() const { return ZoneDescriptors; }

	/** Resolve which station (0..9) a world location belongs to along the bidirectional corridor */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	int32 ResolveNearestZoneIndex(const FVector& WorldLocation) const;

	/** Find the spawned interactive console matching a specific action (O(1) cached lookup) */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	AMNA_LevelActionConsole* FindConsoleByAction(EMNA_LevelConsoleAction Action) const;

	/** Cached list of spawned consoles for proximity lookup without TActorIterator */
	const TArray<TObjectPtr<AMNA_LevelActionConsole>>& GetCachedConsoles() const { return CachedConsoles; }

protected:
	void InitializeZoneDescriptors();
	void RebuildConsoleCache() const;
	void BuildCorridorStructureAndRails();
	void SpawnStationPlatformAndArch(const FMNA_ShowcaseZoneDescriptor& Station);
	void BuildStation0_StartAndOverview();
	void BuildStation1_IdentityScoreboardAFK();
	void BuildStation2_ReadyGateCountdownHost();
	void BuildStation3_RealDisconnectReconnect();
	void BuildStation4_WorldPingAndMandatoryVote();
	void BuildStation5_ChatFadeCommandsSave();
	void BuildRearStationB1_ModerationAndHostAuthority();
	void BuildRearStationB2_PingWheelOffScreenAndStyles();
	void BuildRearStationB3_ReconnectGameplaySnapshot();
	void BuildRearStationB4_SpectatorDeployAndNetHealth();
	void SyncWorldPingBeacons();

	AMNA_LevelSignboard* SpawnSignboard(
		int32 StationIdx,
		const FVector& Location,
		const FRotator& Rotation,
		const FString& Title,
		const FString& Description,
		const FLinearColor& Color);

	AMNA_LevelActionConsole* SpawnConsole(
		int32 StationIdx,
		const FVector& Location,
		const FRotator& Rotation,
		EMNA_LevelConsoleAction Action,
		const FString& Title,
		const FString& Description,
		const FLinearColor& Color);

	AMNA_LevelWorldBanner* SpawnWorldBanner(
		const FVector& Location,
		const FRotator& Rotation,
		const FString& Title,
		const FString& Subtitle,
		const FString& Footer,
		const FLinearColor& Color,
		float WorldScale = 0.34f);

	AActor* SpawnStaticDecorationBox(
		const FVector& Location,
		const FRotator& Rotation,
		const FVector& Scale3D,
		const FLinearColor& Color,
		bool bEnableCollision = true);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Showcase")
	bool bAutoBuildOnBeginPlay = true;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TArray<FMNA_ShowcaseZoneDescriptor> ZoneDescriptors;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> SpawnedArenaActors;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AMNA_LevelWorldPingBeacon>> ActivePingBeaconActors;

	UPROPERTY(Transient)
	mutable TArray<TObjectPtr<AMNA_LevelActionConsole>> CachedConsoles;

	mutable TMap<EMNA_LevelConsoleAction, TWeakObjectPtr<AMNA_LevelActionConsole>> ConsoleByActionCache;

private:
	int32 NicknameSampleCycleIndex = 0;
	int32 PingStylePresetCycleIndex = 0;
	double LastSaveRoundTripServerTime = -100.0;
	double LastSurroundPingServerTime = -100.0;
	TMap<FString, double> LastGrantStateTimeByPlayer;
	TMap<FString, double> LastFadeAnnouncementTimeByPlayer;
	TMap<FString, double> LastNicknameCycleTimeByPlayer;
};
