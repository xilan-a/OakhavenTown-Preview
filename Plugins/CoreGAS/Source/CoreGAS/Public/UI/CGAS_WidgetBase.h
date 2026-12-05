#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CGAS_WidgetBase.generated.h"

class UCGAS_ViewModelBase;

/**
 * Base User Widget for CoreGAS UI
 */
UCLASS()
class COREGAS_API UCGAS_WidgetBase : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Optionally bind a ViewModel dynamically */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|UI")
	virtual void SetViewModel(UCGAS_ViewModelBase* InViewModel);

	UFUNCTION(BlueprintPure, Category = "CoreGAS|UI")
	UCGAS_ViewModelBase* GetViewModel() const { return ViewModel; }

protected:
	virtual void NativeConstruct() override;

	/** [CGAS-P2-03] 暴露给蓝图配置的 MVVM ViewModel 绑定名称，避免硬编码不匹配导致静默绑定失败 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "CoreGAS|UI")
	FName ViewModelName = FName(TEXT("AttributeVM"));

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|UI")
	TObjectPtr<UCGAS_ViewModelBase> ViewModel;

	/** Called when a new ViewModel is set, allowing Blueprints to respond */
	UFUNCTION(BlueprintImplementableEvent, Category = "CoreGAS|UI", meta = (DisplayName = "On ViewModel Set"))
	void K2_OnViewModelSet();

private:
	bool TryBindViewModelToMVVM(UCGAS_ViewModelBase* InViewModel);
	bool bViewModelBoundToMVVM = false;
};
