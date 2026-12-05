// Copyright @Xilan

#pragma once

#include "Types/HB_ParcelTypes.h"
#include "GameplayTagContainer.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UObject/PrimaryAssetId.h"
#include "HBT_TemplateRegistry.generated.h"

class UHBT_TemplateAssetDefinition;

/**
 * 模板建造（HBT）资产索引。
 *
 * 启动时从 AssetManager 拉取所有 HBT_TemplateAssetDefinition 类型 Primary Asset。
 * 提供按 Parcel 过滤候选模板的查询接口。
 *
 * DefaultGame.ini 中通过
 * `+PrimaryAssetTypesToScan=(PrimaryAssetType="HBT_TemplateAssetDefinition", ...)`
 * 注册扫描路径。
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHBT_TemplateRegistry : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 强制重新扫描 AssetManager，重建索引。资产被编辑后可手动调用。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template")
	void RebuildIndex();

	/** 索引内的模板数量。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template")
	int32 GetIndexedEntryCount() const { return AssetIdToDefinition.Num(); }

	/** 通过 PrimaryAssetId 查找模板定义；未命中返回 nullptr。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template")
	UHBT_TemplateAssetDefinition* FindByAssetId(const FPrimaryAssetId& AssetId) const;

	/** 返回所有已索引的模板定义（按 Tag 过滤可在调用方做）。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template")
	TArray<UHBT_TemplateAssetDefinition*> GetAllTemplates() const;

	/**
	 * 返回指定地皮可下单的所有候选模板。
	 *
	 * 过滤规则：
	 *  - 若 ParcelDefinition.AllowedTemplateTags 非空，则模板必须命中（HasAny）；
	 *  - 若 ParcelDefinition.AllowedTemplateTypes 非空，则模板的 PrimaryAssetType 必须命中。
	 *  - 否则不过滤（默认所有模板皆可）。
	 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template")
	TArray<UHBT_TemplateAssetDefinition*> GetCandidatesForParcel(const FParcelDefinition& ParcelDefinition) const;

	static UHBT_TemplateRegistry* Get(const UObject* WorldContext);

private:
	UPROPERTY(Transient)
	TMap<FPrimaryAssetId, TObjectPtr<UHBT_TemplateAssetDefinition>> AssetIdToDefinition;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FHBT_TemplateRegistryRoundTripTest;
	friend class FHBT_TemplateRegistryParcelFilterTest;
	friend class FHBT_CancelOrderRefundFailureKeepsOrderTest;
	friend class FCB_HBTCancelOrderRefundFailureKeepsOrderTest;
	friend class FHBT_Audit2_RepairNeededScaffoldPriorityTest;
#endif
};

