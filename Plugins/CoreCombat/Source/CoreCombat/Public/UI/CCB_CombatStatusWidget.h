#pragma once

#include "Blueprint/UserWidget.h"
#include "CoreMinimal.h"
#include "CCB_CombatStatusWidget.generated.h"

class UProgressBar;
class UTextBlock;
class UFont;
class UTextRenderComponent;

/** Compact world-space status readout for repeatable combat testing. */
UCLASS(Blueprintable)
class CORECOMBAT_API UCCB_CombatStatusWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** 获取支持 CJK 字符集的 Runtime 中文字体（自动绑定 NotoSansSC-Black FontFace 与 DroidSansFallback 兜底） */
	static UFont* GetChineseFont();

	/** 模块卸载时释放缓存的临时运行时字体与材质引用 */
	static void CleanupCachedResources();

	/** 将原生 UTextRenderComponent 转换为高清 3D Slate WidgetComponent 渲染并隐藏原生乱码组件 */
	static void ApplyChinese3DText(UTextRenderComponent* TextComp, float WorldSize = -1.0f);

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Testing")
	void SetHealth(float CurrentHealth, float MaxHealth);

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Testing")
	void SetPoise(float CurrentPoise, float MaxPoise, bool bBroken);

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Testing")
	void ShowDamage(float Damage);

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Testing")
	void HideDamage();

protected:
	virtual void NativeConstruct() override;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UProgressBar> HealthBar;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> HealthText;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> DamageText;

private:
	void RefreshHealthDisplay();
	void RefreshDamageDisplay();

	float CachedCurrentHealth = 0.0f;
	float CachedMaxHealth = 1.0f;
	float CachedCurrentPoise = 0.0f;
	float CachedMaxPoise = 0.0f;
	bool bCachedPoiseBroken = false;
	float CachedDamage = 0.0f;
	bool bDamageVisible = false;
};
