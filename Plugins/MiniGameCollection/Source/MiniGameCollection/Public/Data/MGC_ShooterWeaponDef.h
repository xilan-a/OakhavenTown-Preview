// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Types/MGC_ShooterTypes.h"
#include "MGC_ShooterWeaponDef.generated.h"

class AActor;

/**
 * 武器数据资产：加新枪只需新建资产填数值，零代码。
 * 纯数值在 Stats（规则层消费）；表现层配置（枪模型/特效）同样只依赖引擎类型，
 * 项目可用任何 BP（包括 CCB 驱动的枪 BP）实现 ViewClass，本插件不引用其类型。
 */
UCLASS(BlueprintType)
class MINIGAMECOLLECTION_API UMGC_ShooterWeaponDef : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** 武器数值（规则层唯一数据源） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter")
	FMGC_ShooterWeaponStats Stats;

	/**
	 * 枪械表现体（可选）：装备时生成并挂到角色的枪位；
	 * 不填则用插件的占位箱体。项目可指向 CCB 枪械 BP（只当表现体，弹道仍由 MGC 服务器裁决）。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Visual")
	TSubclassOf<AActor> ViewClass;

	/** 表现体挂点相对枪位的偏移（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Shooter|Visual")
	FVector ViewOffset = FVector::ZeroVector;
};
