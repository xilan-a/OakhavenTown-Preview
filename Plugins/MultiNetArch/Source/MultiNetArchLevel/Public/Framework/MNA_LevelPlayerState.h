// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "Ports/MNA_PlayerIdentityInterface.h"
#include "MNA_LevelPlayerState.generated.h"

class UMNA_PlayerIdentityComponent;
class UMNA_LobbyPlayerComponent;

/**
 * MultiNetArch Showcase Level PlayerState.
 * Mounts UMNA_PlayerIdentityComponent and UMNA_LobbyPlayerComponent, implements IMNA_PlayerIdentityInterface,
 * persists slot accent color across respawns/reconnects, and preserves identity & lobby flags across SeamlessTravel via CopyProperties.
 */
UCLASS()
class MULTINETARCHLEVEL_API AMNA_LevelPlayerState : public APlayerState, public IMNA_PlayerIdentityInterface
{
	GENERATED_BODY()

public:
	AMNA_LevelPlayerState();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ~IMNA_PlayerIdentityInterface
	virtual FString GetMNAStablePlayerId() const override;
	virtual void SetMNAStablePlayerId_Authority(const FString& InId) override;

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	UMNA_PlayerIdentityComponent* GetIdentityComponent() const { return MNAIdentityComponent; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	UMNA_LobbyPlayerComponent* GetLobbyPlayerComponent() const { return MNALobbyPlayerComponent; }

	/** Persistent player color slot index (0..3) preserved across spectator respawns, reconnect snapshots, and SeamlessTravel */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	int32 GetShowcaseColorSlotIndex() const { return ShowcaseColorSlotIndex; }

	void SetShowcaseColorSlotIndex_Authority(int32 InSlotIndex);

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	static FLinearColor GetPaletteColorForSlot(int32 SlotIndex);

protected:
	virtual void CopyProperties(APlayerState* PlayerState) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UMNA_PlayerIdentityComponent> MNAIdentityComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase")
	TObjectPtr<UMNA_LobbyPlayerComponent> MNALobbyPlayerComponent;

	UPROPERTY(Replicated, SaveGame)
	int32 ShowcaseColorSlotIndex = INDEX_NONE;
};
