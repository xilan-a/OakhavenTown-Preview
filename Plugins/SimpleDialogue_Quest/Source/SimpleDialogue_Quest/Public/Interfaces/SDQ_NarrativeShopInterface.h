// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "SDQ_NarrativeShopInterface.generated.h"

class AActor;

UINTERFACE(MinimalAPI, BlueprintType)
class USDQ_NarrativeShopInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * 商店打开与交互抽象接口。
 * 允许对话 Action_OpenShop 与外部任意商店系统（NI_ShopInteractionComponent、独立商城、UMG 商店等）
 * 完全解耦。
 */
class SIMPLEDIALOGUE_QUEST_API ISDQ_NarrativeShopInterface
{
	GENERATED_BODY()

public:
	/** 检查是否允许对指定顾客打开商店 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Shop")
	bool SDQ_CanOpenShop(AActor* Customer, FName ShopIdentifier = NAME_None) const;
	virtual bool SDQ_CanOpenShop_Implementation(AActor* Customer, FName ShopIdentifier = NAME_None) const { return true; }

	/** 为顾客打开商店界面 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Shop")
	bool SDQ_OpenShop(AActor* Customer, FName ShopIdentifier = NAME_None);
	virtual bool SDQ_OpenShop_Implementation(AActor* Customer, FName ShopIdentifier = NAME_None) { return false; }

	static inline bool SafeCanOpenShop(const UObject* O, AActor* Customer, FName ShopIdentifier = NAME_None)
	{
		if (!IsValid(O) || !O->GetClass()->ImplementsInterface(USDQ_NarrativeShopInterface::StaticClass())) return false;
		return Execute_SDQ_CanOpenShop(O, Customer, ShopIdentifier);
	}

	static inline bool SafeOpenShop(UObject* O, AActor* Customer, FName ShopIdentifier = NAME_None)
	{
		if (!IsValid(O) || !O->GetClass()->ImplementsInterface(USDQ_NarrativeShopInterface::StaticClass())) return false;
		return Execute_SDQ_OpenShop(O, Customer, ShopIdentifier);
	}
};
