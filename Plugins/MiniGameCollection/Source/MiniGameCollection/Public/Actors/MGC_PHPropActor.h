// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MGC_PHPropActor.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UTextRenderComponent;

/**
 * 《物品躲猫猫》道具 Actor：场景中的可变身物件（Tags 含 "MGCProp"）。
 *
 * - 根为 BlockAllDynamic 的静态网格组件：伪装者靠近可变身，猎人可被其遮挡/误射命中
 * - PropMesh/PropScale 复制：服务端 GameMode 生成道具场时随机指定，客户端 BeginPlay
 *   解析同一软引用（引擎/地图内已存在网格 LoadSynchronous 即得）呈现相同外观
 * - 顶部 TextRender 物品名为占位表现
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_PHPropActor : public AActor
{
	GENERATED_BODY()

public:
	AMGC_PHPropActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;

	/** 根网格组件（变形校验与体积换算用） */
	UFUNCTION(BlueprintPure, Category = "MGC|PropHunt")
	UStaticMeshComponent* GetPropMeshComponent() const { return PropMeshComponent; }

	/** 道具网格（引擎/地图内已存在静态网格的软引用） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "MGC|PropHunt")
	TSoftObjectPtr<UStaticMesh> PropMesh;

	/** 道具世界缩放 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "MGC|PropHunt")
	FVector PropScale = FVector::OneVector;

protected:
	/** 根：可被 ECC_Visibility 命中的实体道具 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TObjectPtr<UStaticMeshComponent> PropMeshComponent;

	/** 顶部物品名（占位表现） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TObjectPtr<UTextRenderComponent> NameText;
};
