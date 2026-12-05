// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Types/MNA_IdentityTypes.h"
#include "MNA_PlayerIdentityComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMNA_OnStableIdChangedSignature, UMNA_PlayerIdentityComponent*, IdentityComponent, const FString&, NewStableId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMNA_OnIdentityVerifiedSignature, UMNA_PlayerIdentityComponent*, IdentityComponent);

/**
 * Replicated component mounted on APlayerState that holds the authoritative cross-session StablePlayerId
 * and verified player nickname.
 */
UCLASS(ClassGroup = (MultiNetArch), meta = (BlueprintSpawnableComponent))
class MULTINETARCH_API UMNA_PlayerIdentityComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMNA_PlayerIdentityComponent();

	/** Resolve the identity component from a PlayerState, Controller, or Pawn */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	static UMNA_PlayerIdentityComponent* FindPlayerIdentityComponent(const AActor* Actor);

	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	const FString& GetStablePlayerId() const { return StablePlayerId; }

	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	const FString& GetVerifiedNickname() const { return VerifiedNickname; }

	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	bool IsIdentityVerified() const { return bIdentityVerified; }

	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	bool HasPreLoginVerifiedIdentity() const { return bHasPreLoginVerifiedIdentity; }

	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	FMNA_PlayerIdentityData GetIdentityData() const;

	/** Server-authoritative assignment of the persistent StablePlayerId (locked once bIdentityVerified or bHasPreLoginVerifiedIdentity is true) */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Identity")
	void SetStablePlayerId_Authority(const FString& InId);

	/** Server-authoritative lock of a PreLogin-verified StablePlayerId (prevents later client RPC overwrite) */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Identity")
	void SetPreLoginVerifiedIdentity_Authority(const FString& InVerifiedStableId);

	/** Server-authoritative assignment of both client GUID fallback and sanitized nickname */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MNA|Identity")
	void ApplyClientIdentity_Authority(const FString& InClientGuid, const FString& InClientNickname);

	/** Copy replicated identity state across SeamlessTravel PlayerState transition */
	void CopyPropertiesFrom_Authority(const UMNA_PlayerIdentityComponent* SourceComp);

	UPROPERTY(BlueprintAssignable, Category = "MNA|Identity")
	FMNA_OnStableIdChangedSignature OnStableIdChanged;

	UPROPERTY(BlueprintAssignable, Category = "MNA|Identity")
	FMNA_OnIdentityVerifiedSignature OnIdentityVerified;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(ReplicatedUsing = OnRep_StablePlayerId)
	FString StablePlayerId;

	UPROPERTY(ReplicatedUsing = OnRep_VerifiedNickname)
	FString VerifiedNickname;

	UPROPERTY(ReplicatedUsing = OnRep_IdentityVerified)
	bool bIdentityVerified = false;

	UPROPERTY(Replicated)
	bool bHasPreLoginVerifiedIdentity = false;

	UFUNCTION()
	void OnRep_StablePlayerId();

	UFUNCTION()
	void OnRep_VerifiedNickname();

	UFUNCTION()
	void OnRep_IdentityVerified();
};
