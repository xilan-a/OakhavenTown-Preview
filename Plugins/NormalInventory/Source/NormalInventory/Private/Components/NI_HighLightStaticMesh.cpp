// Copyright @Xilan

#include "Components/NI_HighLightStaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Settings/NI_DeveloperSettings.h"

void UNI_HighLightStaticMesh::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() == NM_DedicatedServer) return;

	if (!IsValid(HighlightBaseMaterial))
	{
		const TSoftObjectPtr<UMaterialInterface>& DefaultMatRef =
			UNI_DeveloperSettings::GetActiveConfig().DefaultHighlightMaterial;
		HighlightBaseMaterial = DefaultMatRef.Get();
		if (!IsValid(HighlightBaseMaterial) && !DefaultMatRef.IsNull())
		{
			HighlightBaseMaterial = DefaultMatRef.LoadSynchronous();
		}
	}
	if (IsValid(HighlightBaseMaterial))
	{
		HighlightDynamicMaterial = UMaterialInstanceDynamic::Create(HighlightBaseMaterial, this);
	}
}

UMaterialInterface* UNI_HighLightStaticMesh::GetHighlightMaterial(ENI_ItemQuality ItemQuality)
{
	if (GetNetMode() == NM_DedicatedServer) return nullptr;

	if (!IsValid(HighlightBaseMaterial))
	{
		const TSoftObjectPtr<UMaterialInterface>& DefaultMatRef =
			UNI_DeveloperSettings::GetActiveConfig().DefaultHighlightMaterial;
		HighlightBaseMaterial = DefaultMatRef.Get();
		if (!IsValid(HighlightBaseMaterial) && !DefaultMatRef.IsNull())
		{
			HighlightBaseMaterial = DefaultMatRef.LoadSynchronous();
		}
	}
	if (!IsValid(HighlightDynamicMaterial) && IsValid(HighlightBaseMaterial))
	{
		HighlightDynamicMaterial = UMaterialInstanceDynamic::Create(HighlightBaseMaterial, this);
	}
	if (!IsValid(HighlightDynamicMaterial)) return nullptr;

	switch (ItemQuality)
	{
	case ENI_ItemQuality::Common:
		HighlightDynamicMaterial->SetVectorParameterValue(TEXT("OutlineColor"), FLinearColor(1.0f, 1.0f, 1.0f, 1.0f));
		break;
	case ENI_ItemQuality::Uncommon:
		HighlightDynamicMaterial->SetVectorParameterValue(TEXT("OutlineColor"), FLinearColor(0.12f, 1.0f, 0.25f, 1.0f));
		break;
	case ENI_ItemQuality::Rare:
		HighlightDynamicMaterial->SetVectorParameterValue(TEXT("OutlineColor"), FLinearColor(0.15f, 0.55f, 1.0f, 1.0f));
		break;
	case ENI_ItemQuality::Epic:
		HighlightDynamicMaterial->SetVectorParameterValue(TEXT("OutlineColor"), FLinearColor(0.72f, 0.18f, 1.0f, 1.0f));
		break;
	case ENI_ItemQuality::Legendary:
		HighlightDynamicMaterial->SetVectorParameterValue(TEXT("OutlineColor"), FLinearColor(1.0f, 0.50f, 0.05f, 1.0f));
		break;
	case ENI_ItemQuality::Mythic:
		HighlightDynamicMaterial->SetVectorParameterValue(TEXT("OutlineColor"), FLinearColor(1.0f, 0.10f, 0.12f, 1.0f));
		break;
	default:
		HighlightDynamicMaterial->SetVectorParameterValue(TEXT("OutlineColor"), FLinearColor::White);
		break;
	}
	
	return HighlightDynamicMaterial;
}
