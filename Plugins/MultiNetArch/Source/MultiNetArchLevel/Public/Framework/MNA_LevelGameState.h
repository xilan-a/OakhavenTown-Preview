// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "Actors/MNA_LevelTestActors.h"
#include "Settings/MNA_ConfigDataAsset.h"
#include "MNA_LevelGameState.generated.h"

class UMNA_LobbyStateComponent;
class UMNA_ChatStateComponent;

/** Atomic replicated bundle for live feature config overrides (avoids split multi-property OnRep triggers) */
USTRUCT()
struct FMNA_ReplicatedFeatureConfigState
{
	GENERATED_BODY()

	UPROPERTY()
	bool bHasOverride = false;

	UPROPERTY()
	FMNA_FeatureConfig FeatureConfig;
};

/**
 * MultiNetArch Showcase Level GameState.
 * Mounts UMNA_LobbyStateComponent and UMNA_ChatStateComponent, replicates runtime FMNA_FeatureConfig overrides,
 * manages single-ended server weak-network simulation presets, and replicates the Listen Server's active listen port for [F6] reconnect.
 */
UCLASS()
class MULTINETARCHLEVEL_API AMNA_LevelGameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	AMNA_LevelGameState();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	UMNA_LobbyStateComponent* GetLobbyStateComponent() const { return MNALobbyStateComponent; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	UMNA_ChatStateComponent* GetChatStateComponent() const { return MNAChatStateComponent; }

	void SetShowcaseFeatureConfigOverride_Authority(const FMNA_FeatureConfig& NewConfig);
	void ClearShowcaseFeatureConfigOverride_Authority();

	void SetShowcaseNetSimPreset_Authority(EMNA_NetSimPreset NewPreset);

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	EMNA_NetSimPreset GetShowcaseNetSimPreset() const { return ReplicatedNetSimPreset; }

	void SetReplicatedServerListenPort_Authority(int32 InPort);

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	int32 GetReplicatedServerListenPort() const { return ReplicatedServerListenPort; }

	void SetDisconnectedStandalonePreview(bool bInDisconnected) { bIsDisconnectedStandalonePreview = bInDisconnected; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	bool IsDisconnectedStandalonePreview() const { return bIsDisconnectedStandalonePreview; }

protected:
	UFUNCTION()
	void OnRep_ReplicatedConfigState();

	UFUNCTION()
	void OnRep_ReplicatedNetSimPreset();

	void RefreshLocalControlCenterWidgets();

	static bool HasOtherActiveAuthorityShowcaseWorld(const AMNA_LevelGameState* ExcludingGameState);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UMNA_LobbyStateComponent> MNALobbyStateComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UMNA_ChatStateComponent> MNAChatStateComponent;

	UPROPERTY(ReplicatedUsing = OnRep_ReplicatedConfigState)
	FMNA_ReplicatedFeatureConfigState ReplicatedConfigState;

	UPROPERTY(ReplicatedUsing = OnRep_ReplicatedNetSimPreset)
	EMNA_NetSimPreset ReplicatedNetSimPreset = EMNA_NetSimPreset::Off;

	UPROPERTY(Replicated)
	int32 ReplicatedServerListenPort = 7777;

	bool bIsDisconnectedStandalonePreview = false;
};
