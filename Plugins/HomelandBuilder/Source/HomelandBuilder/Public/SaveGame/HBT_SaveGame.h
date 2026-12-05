// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "SaveGame/HBT_TemplateSaveData.h"
#include "HBT_SaveGame.generated.h"

class AHBT_TemplateParcelActor;

/**
 * HomelandBuilder Templates 子系统的存档容器。
 *
 * - 与 UHB_SaveGame / UHBF_SaveGame 同形式：Capture / Apply API + SaveToSlot / LoadFromSlot helpers。
 * - 主项目 UC_SaveSubsystem 可调 CaptureFromWorld / ApplyToWorld 把订单数组并入统一存档槽。
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHBT_SaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 LatestSaveVersion = 1;

	UHBT_SaveGame();

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="HomelandBuilder|Template|SaveGame",
		meta=(ToolTip="Bumped when the on-disk schema changes."))
	int32 SaveVersion = 1;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="HomelandBuilder|Template|SaveGame",
		meta=(ToolTip="One entry per parcel that has (or had) a template order; Empty parcels can be omitted."))
	TArray<FHBT_OrderSaveEntry> Orders;

	// ==================== Single-parcel operations ====================

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|SaveGame")
	void ResetOrders();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|SaveGame")
	bool CaptureFromParcel(AHBT_TemplateParcelActor* Parcel);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|SaveGame")
	bool ApplyToParcel(AHBT_TemplateParcelActor* Parcel) const;

	// ==================== Batch world operations ====================

	/** 通过 UHBT_TemplateParcelRegistry 遍历世界所有 HBT Parcel，捕捉其当前订单。返回写入条目数。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|SaveGame",
		meta=(WorldContext="WorldContextObject"))
	int32 CaptureFromWorld(const UObject* WorldContextObject);

	/** 把已保存条目写回各匹配 Parcel。返回成功匹配的条目数。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|SaveGame",
		meta=(WorldContext="WorldContextObject"))
	int32 ApplyToWorld(const UObject* WorldContextObject) const;

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|SaveGame")
	bool FindOrderEntry(FParcelId ParcelId, FHBT_OrderSaveEntry& OutEntry) const;

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|SaveGame")
	bool RemoveOrderEntry(FParcelId ParcelId);

	// ==================== Disk I/O ====================

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|SaveGame")
	bool SaveToSlot(const FString& SlotName, int32 UserIndex = 0);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|SaveGame")
	static UHBT_SaveGame* LoadFromSlot(const FString& SlotName, int32 UserIndex = 0, bool bCreateIfMissing = true);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|SaveGame",
		meta=(WorldContext="WorldContextObject"))
	static bool SaveWorldTemplatesToSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex = 0);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|SaveGame",
		meta=(WorldContext="WorldContextObject"))
	static int32 LoadWorldTemplatesFromSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex = 0);

private:
	int32 FindOrderEntryIndex(const FParcelId& ParcelId) const;
	static UWorld* ResolveWorld(const UObject* WorldContextObject);
};
