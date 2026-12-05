// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"
#include "Ports/CCB_PortVersions.h"
#include "CCB_PortD_Gating.generated.h"

UENUM(BlueprintType)
enum class ECCB_HitReactionType : uint8
{
	Flinch = 0,
	Stagger = 1,
	Knockdown = 2,
	Knockback = 3
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_HitReactionRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|HitReaction")
	ECCB_HitReactionType Type = ECCB_HitReactionType::Flinch;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|HitReaction")
	FVector Direction = FVector::ForwardVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|HitReaction")
	float Magnitude = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|HitReaction")
	float Duration = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|HitReaction")
	int32 Priority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|HitReaction")
	TWeakObjectPtr<UObject> Instigator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|HitReaction", meta = (Categories = "CCB"))
	FGameplayTag SourceTag;
};

UINTERFACE(BlueprintType, meta=(CannotImplementInterfaceInBlueprint))
class CORECOMBAT_API UCCB_HitReactionReceiver : public UInterface
{
	GENERATED_BODY()
};

class CORECOMBAT_API ICCB_HitReactionReceiver
{
	GENERATED_BODY()

public:
	virtual int32 GetPortVersion() const { return CCB_Ports::PortD_Gating_Version; }
	virtual bool RequestHitReaction(const FCCB_HitReactionRequest& Request) = 0;
	virtual bool RequestKnockback(const FVector& Direction, float Magnitude, TWeakObjectPtr<UObject> Instigator) { return false; }
};
