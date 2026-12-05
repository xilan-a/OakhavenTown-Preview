// Copyright Cooker Team. All Rights Reserved.

#include "Framework/MNA_LevelPlayerState.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Net/UnrealNetwork.h"

AMNA_LevelPlayerState::AMNA_LevelPlayerState()
{
	MNAIdentityComponent = CreateDefaultSubobject<UMNA_PlayerIdentityComponent>(TEXT("MNAIdentityComponent"));
	MNALobbyPlayerComponent = CreateDefaultSubobject<UMNA_LobbyPlayerComponent>(TEXT("MNALobbyPlayerComponent"));
}

void AMNA_LevelPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMNA_LevelPlayerState, ShowcaseColorSlotIndex);
}

FString AMNA_LevelPlayerState::GetMNAStablePlayerId() const
{
	if (!MNAIdentityComponent) return FString();
	return MNAIdentityComponent->GetStablePlayerId();
}

void AMNA_LevelPlayerState::SetMNAStablePlayerId_Authority(const FString& InId)
{
	if (!HasAuthority() || !MNAIdentityComponent) return;
	MNAIdentityComponent->SetStablePlayerId_Authority(InId);
}

void AMNA_LevelPlayerState::SetShowcaseColorSlotIndex_Authority(int32 InSlotIndex)
{
	if (!HasAuthority()) return;
	const int32 NormalizedSlot = (InSlotIndex >= 0) ? (InSlotIndex % 4) : 0;
	if (ShowcaseColorSlotIndex == NormalizedSlot) return;
	ShowcaseColorSlotIndex = NormalizedSlot;
	ForceNetUpdate();
}

FLinearColor AMNA_LevelPlayerState::GetPaletteColorForSlot(int32 SlotIndex)
{
	static const FLinearColor PlayerPalette[4] = {
		FLinearColor(0.14f, 0.68f, 0.98f, 1.0f),
		FLinearColor(0.18f, 0.88f, 0.50f, 1.0f),
		FLinearColor(0.98f, 0.68f, 0.16f, 1.0f),
		FLinearColor(0.78f, 0.40f, 0.98f, 1.0f)
	};
	const int32 SafeSlot = FMath::Max(0, SlotIndex) % 4;
	return PlayerPalette[SafeSlot];
}

void AMNA_LevelPlayerState::CopyProperties(APlayerState* PlayerState)
{
	Super::CopyProperties(PlayerState);
	if (!PlayerState) return;

	if (AMNA_LevelPlayerState* DestLevelPS = Cast<AMNA_LevelPlayerState>(PlayerState))
	{
		DestLevelPS->ShowcaseColorSlotIndex = ShowcaseColorSlotIndex;
	}

	if (UMNA_PlayerIdentityComponent* DestIdentity = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PlayerState))
	{
		if (MNAIdentityComponent) DestIdentity->CopyPropertiesFrom_Authority(MNAIdentityComponent);
	}

	if (UMNA_LobbyPlayerComponent* DestLobby = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PlayerState))
	{
		if (MNALobbyPlayerComponent) DestLobby->CopyPropertiesFrom_Authority(MNALobbyPlayerComponent);
	}
}
