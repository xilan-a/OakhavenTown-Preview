// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/HB_PlacedActorBase.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Misc/App.h"

AHB_PlacedActorBase::AHB_PlacedActorBase()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	RootMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RootMeshComponent"));
	RootMeshComponent->SetupAttachment(SceneRoot);
	RootMeshComponent->SetMobility(EComponentMobility::Movable);
	RootMeshComponent->SetGenerateOverlapEvents(false);
	RootMeshComponent->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	RootMeshComponent->SetCanEverAffectNavigation(false);
}

void AHB_PlacedActorBase::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

#if WITH_EDITOR
	if (GIsEditor && !FApp::IsGame() && !PlacedObjectId.IsValid())
	{
		PlacedObjectId = FGuid::NewGuid();
		Modify();
		MarkPackageDirty();
	}
#endif
}

#if WITH_EDITOR
void AHB_PlacedActorBase::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);

	// 仅在编辑器正常复制 Actor 时重新生成 GUID；World/PIE 复制必须保留原 PlacedObjectId，避免破坏布局与存档映射 (P1-20)。
	if (DuplicateMode == EDuplicateMode::Normal && GIsEditor && !FApp::IsGame())
	{
		PlacedObjectId = FGuid::NewGuid();
		Modify();
		MarkPackageDirty();
	}
}
#endif

void AHB_PlacedActorBase::OnPlacedFromLayout_Implementation(const FGuid& InObjectId, int32 InVariantBits, const TArray<uint8>& InRuntimeState)
{
	PlacedObjectId = InObjectId;
	CachedVariantBits = InVariantBits;
	CachedRuntimeState = InRuntimeState;
	OnPlacedFromLayoutNative.Broadcast(InObjectId, InVariantBits, InRuntimeState);
	K2_OnPlacedFromLayout(InObjectId, InVariantBits, InRuntimeState);
}

void AHB_PlacedActorBase::OnRuntimeStateChanged_Implementation(const TArray<uint8>& InRuntimeState)
{
	CachedRuntimeState = InRuntimeState;
	K2_OnRuntimeStateChanged(InRuntimeState);
}

void AHB_PlacedActorBase::OnVariantChanged_Implementation(int32 InNewVariantBits)
{
	CachedVariantBits = InNewVariantBits;
	OnVariantChangedNative.Broadcast(InNewVariantBits);
	K2_OnVariantChanged(InNewVariantBits);
}

void AHB_PlacedActorBase::OnRemovedFromLayout_Implementation()
{
	K2_OnRemovedFromLayout();
}

UStaticMesh* AHB_PlacedActorBase::GetHighlightStaticMesh_Implementation() const
{
	return RootMeshComponent ? RootMeshComponent->GetStaticMesh() : nullptr;
}

TArray<uint8> AHB_PlacedActorBase::CaptureRuntimeStateForSave_Implementation() const
{
	return CachedRuntimeState;
}
