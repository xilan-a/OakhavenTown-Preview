// Copyright @Cooker Dev

#include "Actors/MGC_PHPropActor.h"

#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Net/UnrealNetwork.h"

AMGC_PHPropActor::AMGC_PHPropActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	PropMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PropMeshComponent"));
	SetRootComponent(PropMeshComponent);
	// BlockAllDynamic：可被猎人 ECC_Visibility 射线命中（遮挡/误射），也是伪装者变身选中的实体
	PropMeshComponent->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	PropMeshComponent->SetGenerateOverlapEvents(false);

	NameText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("NameText"));
	NameText->SetupAttachment(PropMeshComponent);
	NameText->SetRelativeLocation(FVector(0.f, 0.f, 80.f));
	NameText->SetHorizontalAlignment(EHTA_Center);
	NameText->SetTextRenderColor(FColor(190, 255, 130, 255));
	// 不参与射线与阻挡，避免顶部文字挡住对道具本体的命中
	NameText->SetCollisionProfileName(TEXT("NoCollision"));

	// 统一标记：变形校验（客户端选中与服务端复核）都以该 Tag 识别道具
	Tags.Add(TEXT("MGCProp"));
}

void AMGC_PHPropActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AMGC_PHPropActor, PropMesh);
	DOREPLIFETIME(AMGC_PHPropActor, PropScale);
}

void AMGC_PHPropActor::BeginPlay()
{
	Super::BeginPlay();

	// 两端各自解析：引擎/地图内已存在网格 LoadSynchronous 即得同一外观
	if (PropMeshComponent)
	{
		if (UStaticMesh* Mesh = PropMesh.LoadSynchronous())
		{
			PropMeshComponent->SetStaticMesh(Mesh);
			PropMeshComponent->SetWorldScale3D(PropScale);

			// 顶部物品名跟随道具实际高度
			const float TopZ = Mesh->GetBounds().BoxExtent.Z * PropScale.Z + 40.f;
			if (NameText)
			{
				NameText->SetRelativeLocation(FVector(0.f, 0.f, TopZ));
				NameText->SetText(FText::AsCultureInvariant(PropMesh.ToSoftObjectPath().GetAssetName()));
			}
		}
		else if (NameText)
		{
			NameText->SetText(FText::AsCultureInvariant(TEXT("?")));
		}
	}
}
