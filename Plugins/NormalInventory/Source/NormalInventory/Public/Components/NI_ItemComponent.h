// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Types/NI_ItemManifest.h"
#include "NI_ItemComponent.generated.h"

class UNI_ItemDefinition;

DECLARE_MULTICAST_DELEGATE(FNI_OnItemManifestChanged);

UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class NORMALINVENTORY_API UNI_ItemComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	UNI_ItemComponent();
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void InitItemManifest(FNI_ItemManifest CopyOfManifest);
	const FString& GetPickupMessage() const { return PickupMessage; }
	UFUNCTION(BlueprintPure, Category = "Inventory")
	int32 GetPickupQuantity() const { return FMath::Max(1, PickupQuantity); }

	UFUNCTION(BlueprintCallable, Category = "Inventory")
	void SetPickupQuantity(int32 InQuantity);

	FNI_ItemManifest GetItemManifest() const { return ItemManifest; }
	FNI_OnItemManifestChanged& OnItemManifestChanged() {
		return ItemManifestChanged;
	}

	void Pickup();

	UFUNCTION(BlueprintPure, Category = "Inventory|Persistence")
	FName GetPersistentPickupId() const { return PersistentPickupId; }

	UFUNCTION(BlueprintCallable, Category = "Inventory|Persistence")
	void SetPersistentPickupId(FName InPickupId) { PersistentPickupId = InPickupId; }

	/** 允许显式标记的动态生成拾取物（配合非空 PersistentPickupId）参与世界拾取持久化，无需伪造 bNetStartup。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NormalInventory|Persistence",
		meta = (ToolTip = "是否允许该动态生成的拾取物在配置非空 PersistentPickupId 时参与世界拾取持久化。"))
	bool bPersistDynamicPickup = false;

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|Persistence")
	void SetPersistDynamicPickup(bool bInPersist) { bPersistDynamicPickup = bInPersist; }

	UFUNCTION(BlueprintPure, Category = "NormalInventory|Persistence")
	bool ShouldPersistDynamicPickup() const { return bPersistDynamicPickup; }

	bool GetInitialSpawnLocation(FVector& OutLocation) const { if (!bHasInitialSpawnLocation) return false; OutLocation = InitialSpawnLocation; return true; }

private:
	UFUNCTION()
	void OnRep_ItemManifest();

	UPROPERTY(Transient)
	FVector InitialSpawnLocation = FVector::ZeroVector;

	UPROPERTY(Transient)
	bool bHasInitialSpawnLocation = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, SaveGame, Category = "Inventory|Persistence",
		meta = (AllowPrivateAccess = "true",
			ToolTip = "设计时稳定拾取物 ID。若配置，场景拾取持久化将优先以该 ID 作为主键，防止关卡重构后重复刷新。"))
	FName PersistentPickupId = NAME_None;

	UPROPERTY(EditAnywhere, Category = "Inventory",
		meta = (ToolTip = "拾取提示文本。用于交互 UI 显示，例如“拾取药水”或“拾取武器”。"))
	FString PickupMessage;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ToolTip = "物品定义资产。放在世界中的拾取物通常只需要配置这里，BeginPlay 会自动生成 Manifest。"))
	TSoftObjectPtr<UNI_ItemDefinition> ItemDefinition;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, SaveGame, Category = "Inventory",
		meta = (AllowPrivateAccess = "true", ClampMin = "1", UIMin = "1",
			ToolTip = "该世界拾取物提供的物品数量。运行时会限制在 1 到 ItemDefinition 最大堆叠数量之间。"))
	int32 PickupQuantity = 1;

	UPROPERTY(SaveGame, ReplicatedUsing=OnRep_ItemManifest,
		meta = (ToolTip = "运行时物品数据。通常由 ItemDefinition 自动生成或由掉落逻辑写入，不建议在普通蓝图中手动编辑。"))
	FNI_ItemManifest ItemManifest;

	FNI_OnItemManifestChanged ItemManifestChanged;

};
