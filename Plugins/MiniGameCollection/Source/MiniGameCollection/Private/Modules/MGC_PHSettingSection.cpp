// Copyright @Cooker Dev

#include "Modules/MGC_PHSettingSection.h"

#include "Engine/StaticMesh.h"

UMGC_PHSettingSection::UMGC_PHSettingSection()
{
	GameId = TEXT("PropHunt");
	DisplayName = FText::AsCultureInvariant(TEXT("物品躲猫猫"));

	// 引擎基础形状 5 件套（与 PropScales 一一对应；开箱可玩，零资产依赖）
	PropMeshes = {
		TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube"))),
		TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Sphere.Sphere"))),
		TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"))),
		TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cone.Cone"))),
		TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Plane.Plane"))),
	};
	PropScales = {
		FVector(1.f, 1.f, 1.f),
		FVector(0.8f, 0.8f, 0.8f),
		FVector(0.6f, 1.2f, 0.6f),
		FVector(1.5f, 1.5f, 1.5f),
		FVector(2.f, 2.f, 0.08f),
	};
}

FText UMGC_PHSettingSection::GetSectionDescription() const
{
	return FText::AsCultureInvariant(TEXT("躲藏/猎杀流程、口哨周期、战斗与变身体积血量映射；默认道具场（网格池/缩放池）与队伍移速。"));
}

FText UMGC_PHSettingSection::GetSectionSummary() const
{
	return FText::AsCultureInvariant(FString::Printf(TEXT("道具 %d · 躲藏 %ds · 搜捕 %ds"),
		NumDefaultProps,
		FMath::RoundToInt(Config.HidingSeconds),
		FMath::RoundToInt(Config.HuntingSeconds)));
}
