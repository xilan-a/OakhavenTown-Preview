// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/HB_GhostPreviewActor.h"

#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Solvers/HB_FootprintHelper.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	UMaterialInterface* ResolveGhostTintableMaterial(UMaterialInterface* PreferredBase)
	{
		auto HasAnyVectorParam = [](UMaterialInterface* Mat) -> bool
		{
			if (!Mat) return false;
			TArray<FMaterialParameterInfo> Params;
			TArray<FGuid> Ids;
			Mat->GetAllVectorParameterInfo(Params, Ids);
			return Params.Num() > 0;
		};

		if (HasAnyVectorParam(PreferredBase)) return PreferredBase;

		if (UMaterialInterface* SolidBlue = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/MI_HB_Solid_Blue.MI_HB_Solid_Blue")))
		{
			if (HasAnyVectorParam(SolidBlue)) return SolidBlue;
		}
		if (UMaterialInterface* BasicShapeMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			return BasicShapeMat;
		}
		return PreferredBase;
	}

	void ApplyGhostVariantTintToMID(UMaterialInstanceDynamic* MID, const FLinearColor& Tint)
	{
		if (!MID) return;

		TArray<FMaterialParameterInfo> VectorParams;
		TArray<FGuid> ParamIds;
		MID->GetAllVectorParameterInfo(VectorParams, ParamIds);
		for (const FMaterialParameterInfo& Info : VectorParams)
		{
			const FString ParamStr = Info.Name.ToString();
			if (VectorParams.Num() == 1 ||
				ParamStr.Contains(TEXT("Color"), ESearchCase::IgnoreCase) ||
				ParamStr.Contains(TEXT("Tint"), ESearchCase::IgnoreCase) ||
				ParamStr.Contains(TEXT("Albedo"), ESearchCase::IgnoreCase) ||
				ParamStr.Contains(TEXT("Diffuse"), ESearchCase::IgnoreCase))
			{
				MID->SetVectorParameterValueByInfo(Info, Tint);
			}
		}

		MID->SetVectorParameterValue(TEXT("Color"), Tint);
		MID->SetVectorParameterValue(TEXT("BaseColor"), Tint);
		MID->SetVectorParameterValue(TEXT("Tint"), Tint);
		MID->SetVectorParameterValue(TEXT("TintColor"), Tint);
		MID->SetVectorParameterValue(TEXT("PreviewTint"), Tint);
	}
}

AHB_GhostPreviewActor::AHB_GhostPreviewActor()
{
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	PreviewMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PreviewMeshComponent"));
	PreviewMeshComponent->SetupAttachment(SceneRoot);
	PreviewMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PreviewMeshComponent->SetGenerateOverlapEvents(false);
	PreviewMeshComponent->SetMobility(EComponentMobility::Movable);
	PreviewMeshComponent->SetCastShadow(false);
	PreviewMeshComponent->SetReceivesDecals(false);

	FootprintPreviewComponent = CreateDefaultSubobject<UBoxComponent>(TEXT("FootprintPreviewComponent"));
	FootprintPreviewComponent->SetupAttachment(SceneRoot);
	FootprintPreviewComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FootprintPreviewComponent->SetGenerateOverlapEvents(false);
	FootprintPreviewComponent->SetMobility(EComponentMobility::Movable);
	FootprintPreviewComponent->SetHiddenInGame(false);
	FootprintPreviewComponent->SetVisibility(true);
	FootprintPreviewComponent->SetCanEverAffectNavigation(false);
	FootprintPreviewComponent->ShapeColor = LegalFootprintColor;
}

void AHB_GhostPreviewActor::SetPreviewAsset(UBuildingAssetDefinition* InAssetDefinition)
{
	if (PreviewAssetDefinition == InAssetDefinition) return;

	PreviewAssetDefinition = InAssetDefinition;
	RefreshMesh();
	RefreshFootprintPreview();
	RefreshMaterialState();
}

void AHB_GhostPreviewActor::SetPreviewVariantBits(int32 InVariantBits)
{
	if (PreviewVariantBits == InVariantBits) return;

	PreviewVariantBits = InVariantBits;
	RefreshMesh();
	RefreshFootprintPreview();
	RefreshMaterialState();
}

void AHB_GhostPreviewActor::SetPreviewTransform(const FTransform& InTransform)
{
	SetActorTransform(InTransform, false, nullptr, ETeleportType::TeleportPhysics);
}

void AHB_GhostPreviewActor::ApplyValidationState(const FBuildPlacementValidationResult& InValidationState)
{
	ValidationState = InValidationState;
	RefreshMaterialState();
	RefreshFootprintPreview();
}

FBuildPlacementValidationResult AHB_GhostPreviewActor::GetValidationState() const
{
	return ValidationState;
}

UBuildingAssetDefinition* AHB_GhostPreviewActor::GetPreviewAsset() const
{
	return PreviewAssetDefinition;
}

FVector AHB_GhostPreviewActor::GetResolvedFootprintSize() const
{
	// 统一委托到 HB_FootprintHelper（优先级：BoxComponent → FootprintSize → PreviewMesh → fallback）。
	if (PreviewAssetDefinition)
	{
		const FVector Resolved = HB_FootprintHelper::ResolveFootprintSize(PreviewAssetDefinition);
		if (!Resolved.IsNearlyZero())
		{
			return Resolved;
		}
	}

	// 兜底：PreviewMeshComponent 上挂的 StaticMesh bounds（Ghost actor 自己的 mesh）。
	if (PreviewMeshComponent)
	{
		if (const UStaticMesh* PreviewMesh = PreviewMeshComponent->GetStaticMesh())
		{
			return (PreviewMesh->GetBounds().BoxExtent * 2.f).GetAbs();
		}
	}

	return FVector::ZeroVector;
}

FVector AHB_GhostPreviewActor::GetFootprintPreviewExtent() const
{
	return FootprintPreviewComponent ? FootprintPreviewComponent->GetUnscaledBoxExtent() : FVector::ZeroVector;
}

const FBuildVariantDefinition* AHB_GhostPreviewActor::ResolvePreviewVariant() const
{
	return PreviewAssetDefinition ? PreviewAssetDefinition->FindMatchingVariant(PreviewVariantBits) : nullptr;
}

void AHB_GhostPreviewActor::RefreshMesh()
{
	if (!PreviewMeshComponent) return;

	UStaticMesh* DesiredMesh = nullptr;
	FVector MeshScale = FVector::OneVector;
	FVector MeshLocation = FVector::ZeroVector;
	FRotator MeshRotation = FRotator::ZeroRotator;
	bool bCameFromActorCDO = false;

	const FBuildVariantDefinition* Variant = ResolvePreviewVariant();
	if (Variant)
	{
		DesiredMesh = Variant->MeshOverride.Get();
		if (!DesiredMesh && !Variant->MeshOverride.IsNull())
		{
			DesiredMesh = Variant->MeshOverride.LoadSynchronous();
		}
	}

	// 1. 若配置了 ActorClass，优先从 CDO 获取放置 Actor 的实际静态网格、缩放、偏移和旋转
	if (PreviewAssetDefinition && !PreviewAssetDefinition->ActorClass.IsNull())
	{
		UClass* ActorClass = PreviewAssetDefinition->ActorClass.Get();
		if (!ActorClass) ActorClass = PreviewAssetDefinition->ActorClass.LoadSynchronous();
		if (ActorClass)
		{
			if (AActor* CDO = ActorClass->GetDefaultObject<AActor>())
			{
				if (UStaticMeshComponent* CDOMeshComp = CDO->FindComponentByClass<UStaticMeshComponent>())
				{
					bCameFromActorCDO = true;
					if (!DesiredMesh && CDOMeshComp->GetStaticMesh())
					{
						DesiredMesh = CDOMeshComp->GetStaticMesh();
					}
					MeshScale = CDOMeshComp->GetRelativeScale3D();
					MeshLocation = CDOMeshComp->GetRelativeLocation();
					MeshRotation = CDOMeshComp->GetRelativeRotation();
				}
			}
		}
	}

	// 2. 若未从 CDO 获取网格，回退到 PreviewMesh
	if (!DesiredMesh && PreviewAssetDefinition)
	{
		DesiredMesh = PreviewAssetDefinition->PreviewMesh.Get();
		if (!DesiredMesh && !PreviewAssetDefinition->PreviewMesh.IsNull())
		{
			DesiredMesh = PreviewAssetDefinition->PreviewMesh.LoadSynchronous();
		}
	}

	// 3. 仅对非 Actor CDO 的 /Engine/BasicShapes/ 兜底基础几何体应用 FootprintSize 缩放与半高抬升，
	//    防止拉扯或抬高 Scale=1 的真实美术网格 (P1-17)
	if (DesiredMesh && !bCameFromActorCDO && MeshScale == FVector::OneVector && PreviewAssetDefinition
		&& DesiredMesh->GetPathName().StartsWith(TEXT("/Engine/BasicShapes/")))
	{
		const FVector Footprint = PreviewAssetDefinition->FootprintSize;
		if (!Footprint.IsNearlyZero())
		{
			const FVector MeshBounds = DesiredMesh->GetBounds().BoxExtent * 2.0f;
			if (!MeshBounds.IsNearlyZero())
			{
				MeshScale = FVector(
					Footprint.X / FMath::Max(MeshBounds.X, 1.0f),
					Footprint.Y / FMath::Max(MeshBounds.Y, 1.0f),
					Footprint.Z / FMath::Max(MeshBounds.Z, 1.0f));
				MeshLocation = FVector(0.0f, 0.0f, Footprint.Z * 0.5f);
			}
		}
	}

	if (PreviewMeshComponent->GetStaticMesh() != DesiredMesh)
	{
		PreviewMeshComponent->EmptyOverrideMaterials();
		PreviewMeshComponent->SetOverlayMaterial(nullptr);
	}
	PreviewMeshComponent->SetStaticMesh(DesiredMesh);
	PreviewMeshComponent->SetRelativeScale3D(MeshScale);
	PreviewMeshComponent->SetRelativeLocation(MeshLocation);
	PreviewMeshComponent->SetRelativeRotation(MeshRotation);
}

void AHB_GhostPreviewActor::SetAttachedChildrenPreview(const TArray<FHB_GhostChildPreviewEntry>& InChildren)
{
	CachedAttachedChildren = InChildren;
	const int32 NumChildren = InChildren.Num();

	while (AttachedChildMeshComponents.Num() < NumChildren)
	{
		const FName CompName = *FString::Printf(TEXT("AttachedChildMesh_%d"), AttachedChildMeshComponents.Num());
		UStaticMeshComponent* NewChildComp = NewObject<UStaticMeshComponent>(this, CompName);
		if (!NewChildComp) break;
		NewChildComp->SetupAttachment(SceneRoot);
		NewChildComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		NewChildComp->SetGenerateOverlapEvents(false);
		NewChildComp->SetMobility(EComponentMobility::Movable);
		NewChildComp->SetCastShadow(false);
		NewChildComp->SetReceivesDecals(false);
		NewChildComp->RegisterComponent();
		AttachedChildMeshComponents.Add(NewChildComp);
	}
	AttachedChildVariantTintMIDs.SetNum(AttachedChildMeshComponents.Num());

	for (int32 i = NumChildren; i < AttachedChildMeshComponents.Num(); ++i)
	{
		if (AttachedChildMeshComponents[i])
		{
			AttachedChildMeshComponents[i]->EmptyOverrideMaterials();
			AttachedChildMeshComponents[i]->SetOverlayMaterial(nullptr);
			AttachedChildMeshComponents[i]->SetVisibility(false);
			AttachedChildMeshComponents[i]->SetHiddenInGame(true);
		}
	}

	for (int32 i = 0; i < NumChildren; ++i)
	{
		UStaticMeshComponent* ChildComp = AttachedChildMeshComponents[i];
		if (!ChildComp) continue;

		const FHB_GhostChildPreviewEntry& Entry = InChildren[i];
		UBuildingAssetDefinition* ChildDef = Entry.AssetDefinition;
		UStaticMesh* ChildMesh = nullptr;
		FVector ChildScale = FVector::OneVector;
		FVector ChildLocation = FVector::ZeroVector;
		FRotator ChildRotation = FRotator::ZeroRotator;
		bool bChildCameFromCDO = false;

		if (const FBuildVariantDefinition* ChildVariant = ChildDef ? ChildDef->FindMatchingVariant(Entry.VariantBits) : nullptr)
		{
			ChildMesh = ChildVariant->MeshOverride.Get();
			if (!ChildMesh && !ChildVariant->MeshOverride.IsNull())
			{
				ChildMesh = ChildVariant->MeshOverride.LoadSynchronous();
			}
		}

		if (ChildDef && !ChildDef->ActorClass.IsNull())
		{
			UClass* ActorClass = ChildDef->ActorClass.Get();
			if (!ActorClass) ActorClass = ChildDef->ActorClass.LoadSynchronous();
			if (ActorClass)
			{
				if (AActor* CDO = ActorClass->GetDefaultObject<AActor>())
				{
					if (UStaticMeshComponent* CDOMesh = CDO->FindComponentByClass<UStaticMeshComponent>())
					{
						bChildCameFromCDO = true;
						if (!ChildMesh && CDOMesh->GetStaticMesh())
						{
							ChildMesh = CDOMesh->GetStaticMesh();
						}
						ChildScale = CDOMesh->GetRelativeScale3D();
						ChildLocation = CDOMesh->GetRelativeLocation();
						ChildRotation = CDOMesh->GetRelativeRotation();
					}
				}
			}
		}

		if (!ChildMesh && ChildDef)
		{
			ChildMesh = ChildDef->PreviewMesh.Get();
			if (!ChildMesh && !ChildDef->PreviewMesh.IsNull())
			{
				ChildMesh = ChildDef->PreviewMesh.LoadSynchronous();
			}
		}

		if (ChildMesh && !bChildCameFromCDO && ChildScale == FVector::OneVector && ChildDef
			&& ChildMesh->GetPathName().StartsWith(TEXT("/Engine/BasicShapes/")))
		{
			const FVector Footprint = ChildDef->FootprintSize;
			if (!Footprint.IsNearlyZero())
			{
				const FVector MeshBounds = ChildMesh->GetBounds().BoxExtent * 2.0f;
				if (!MeshBounds.IsNearlyZero())
				{
					ChildScale = FVector(
						Footprint.X / FMath::Max(MeshBounds.X, 1.0f),
						Footprint.Y / FMath::Max(MeshBounds.Y, 1.0f),
						Footprint.Z / FMath::Max(MeshBounds.Z, 1.0f));
					ChildLocation = FVector(0.0f, 0.0f, Footprint.Z * 0.5f);
				}
			}
		}

		if (ChildComp->GetStaticMesh() != ChildMesh)
		{
			ChildComp->EmptyOverrideMaterials();
			ChildComp->SetOverlayMaterial(nullptr);
		}
		ChildComp->SetStaticMesh(ChildMesh);
		// 保留 ChildScale 构造 CDOOffset，避免 SetRelativeTransform 覆盖子物体 CDO 缩放 (P1-17)
		const FTransform CDOOffset(ChildRotation, ChildLocation, ChildScale);
		const FTransform FinalChildTransform = CDOOffset * Entry.RelativeTransform;
		ChildComp->SetRelativeTransform(FinalChildTransform);
		ChildComp->SetVisibility(true);
		ChildComp->SetHiddenInGame(false);
	}

	RefreshMaterialState();
}

void AHB_GhostPreviewActor::ClearAttachedChildrenPreview()
{
	CachedAttachedChildren.Reset();
	for (UStaticMeshComponent* Comp : AttachedChildMeshComponents)
	{
		if (Comp)
		{
			Comp->EmptyOverrideMaterials();
			Comp->SetOverlayMaterial(nullptr);
			Comp->SetVisibility(false);
			Comp->SetHiddenInGame(true);
		}
	}
}

void AHB_GhostPreviewActor::RefreshMaterialState()
{
	if (!PreviewMeshComponent) return;

	const bool bLegal = ValidationState.IsAllowed();
	const FBuildVariantDefinition* Variant = ResolvePreviewVariant();

	if (!LegalPreviewMaterial && !bAttemptedLegalMaterialLoad)
	{
		bAttemptedLegalMaterialLoad = true;
		LegalPreviewMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/M_LegalPreview.M_LegalPreview"));
	}
	if (!IllegalPreviewMaterial && !bAttemptedIllegalMaterialLoad)
	{
		bAttemptedIllegalMaterialLoad = true;
		IllegalPreviewMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/M_IllegalPreview.M_IllegalPreview"));
	}

	UMaterialInterface* LegalityMaterial = bLegal ? LegalPreviewMaterial.Get() : IllegalPreviewMaterial.Get();

	auto ApplyPreviewMaterialState = [this, bLegal, LegalityMaterial](
		UStaticMeshComponent* TargetComp,
		const FBuildVariantDefinition* TargetVariant,
		TObjectPtr<UMaterialInstanceDynamic>& InOutTintMID)
	{
		if (!TargetComp) return;

		// 先清空旧覆盖材质与 Overlay，杜绝切换资产或变体回退时旧 VariantTintPreviewMID 残留串色 (P1-17)
		TargetComp->EmptyOverrideMaterials();
		TargetComp->SetOverlayMaterial(nullptr);

		UMaterialInterface* VariantOverrideMaterial = nullptr;
		if (TargetVariant)
		{
			VariantOverrideMaterial = TargetVariant->MaterialOverride.Get();
			if (!VariantOverrideMaterial && !TargetVariant->MaterialOverride.IsNull())
			{
				VariantOverrideMaterial = TargetVariant->MaterialOverride.LoadSynchronous();
			}
		}
		const bool bHasVariantTint = TargetVariant && !TargetVariant->Tint.Equals(FLinearColor::White, 1e-3f);

		if (VariantOverrideMaterial != nullptr || bHasVariantTint)
		{
			UMaterialInterface* SlotMaterial = VariantOverrideMaterial;
			if (bHasVariantTint)
			{
				UMaterialInterface* DefaultSlotMat = VariantOverrideMaterial;
				if (!DefaultSlotMat && TargetComp->GetStaticMesh())
				{
					DefaultSlotMat = TargetComp->GetStaticMesh()->GetMaterial(0);
				}
				if (UMaterialInterface* TintParent = ResolveGhostTintableMaterial(DefaultSlotMat))
				{
					if (!InOutTintMID || InOutTintMID->Parent != TintParent)
					{
						InOutTintMID = UMaterialInstanceDynamic::Create(TintParent, this);
					}
					ApplyGhostVariantTintToMID(InOutTintMID, TargetVariant->Tint);
					SlotMaterial = InOutTintMID;
				}
			}

			if (SlotMaterial)
			{
				const int32 MaterialCount = TargetComp->GetNumMaterials();
				for (int32 Index = 0; Index < MaterialCount; ++Index)
				{
					TargetComp->SetMaterial(Index, SlotMaterial);
				}
			}
			TargetComp->SetOverlayMaterial(LegalityMaterial);
		}
		else
		{
			if (LegalityMaterial)
			{
				const int32 MaterialCount = TargetComp->GetNumMaterials();
				for (int32 Index = 0; Index < MaterialCount; ++Index)
				{
					TargetComp->SetMaterial(Index, LegalityMaterial);
				}
			}
			else
			{
				const FLinearColor Tint = bLegal ? LegalTint : IllegalTint;
				TargetComp->SetVectorParameterValueOnMaterials(TEXT("PreviewTint"), FVector(Tint.R, Tint.G, Tint.B));
				TargetComp->SetScalarParameterValueOnMaterials(TEXT("PreviewOpacity"), Tint.A);
			}
		}

		TargetComp->SetRenderCustomDepth(true);
		TargetComp->SetCustomDepthStencilValue(bLegal ? 1 : 2);
	};

	ApplyPreviewMaterialState(PreviewMeshComponent, Variant, VariantTintPreviewMID);

	AttachedChildVariantTintMIDs.SetNum(AttachedChildMeshComponents.Num());
	for (int32 i = 0; i < AttachedChildMeshComponents.Num(); ++i)
	{
		UStaticMeshComponent* ChildComp = AttachedChildMeshComponents[i];
		if (!ChildComp || ChildComp->bHiddenInGame) continue;

		const FBuildVariantDefinition* ChildVariant = nullptr;
		if (CachedAttachedChildren.IsValidIndex(i) && CachedAttachedChildren[i].AssetDefinition)
		{
			ChildVariant = CachedAttachedChildren[i].AssetDefinition->FindMatchingVariant(CachedAttachedChildren[i].VariantBits);
		}
		ApplyPreviewMaterialState(ChildComp, ChildVariant, AttachedChildVariantTintMIDs[i]);
	}
}

void AHB_GhostPreviewActor::RefreshFootprintPreview()
{
	if (!FootprintPreviewComponent) return;

	const FVector FootprintSize = GetResolvedFootprintSize();
	if (!bShowFootprintPreview || FootprintSize.IsNearlyZero())
	{
		FootprintPreviewComponent->SetHiddenInGame(true);
		FootprintPreviewComponent->SetVisibility(false, true);
		FootprintPreviewComponent->SetBoxExtent(FVector::ZeroVector);
		FootprintPreviewComponent->SetRelativeLocation(FVector::ZeroVector);
		return;
	}

	const float HalfHeight = FMath::Max(FootprintPreviewHeight * 0.5f, KINDA_SMALL_NUMBER);
	FootprintPreviewComponent->SetHiddenInGame(false);
	FootprintPreviewComponent->SetVisibility(true, true);
	FootprintPreviewComponent->SetBoxExtent(FVector(FootprintSize.X * 0.5f, FootprintSize.Y * 0.5f, HalfHeight));
	FootprintPreviewComponent->SetRelativeLocation(FVector(0.f, 0.f, HalfHeight));
	FootprintPreviewComponent->ShapeColor = ValidationState.IsAllowed() ? LegalFootprintColor : IllegalFootprintColor;
	FootprintPreviewComponent->MarkRenderStateDirty();
}
