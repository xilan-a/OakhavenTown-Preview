// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "NI_ItemDescription.generated.h"

class UImage;
class USizeBox;
class UTextBlock;
class UTexture2D;
struct FSlateBrush;

UCLASS(abstract)
class NORMALINVENTORY_API UNI_CompositeBase : public UUserWidget
{
	GENERATED_BODY()
public:
	FGameplayTag GetFragmentTag() const { return FragmentTag; }
	void SetFragmentTag(const FGameplayTag& Tag) { FragmentTag = Tag; }
	virtual void Collapse();
	void Expand();

	using FuncType = TFunction<void(UNI_CompositeBase*)>;
	virtual void ApplyFunction(FuncType Function) {}

private:
	UPROPERTY(EditAnywhere, Category = "Inventory",
		meta = (Categories = "FragmentTags",
			ToolTip = "该描述组件对应的 Fragment 标签。ItemFragment 会按这个标签把数据写入正确的 UI Leaf。"))
	FGameplayTag FragmentTag;
};

UCLASS()
class NORMALINVENTORY_API UNI_Composite : public UNI_CompositeBase
{
	GENERATED_BODY()

public:
	virtual void NativeOnInitialized() override;

	virtual void Collapse() override;
	virtual void ApplyFunction(FuncType Function) override;
private:
	UPROPERTY()
	TArray<TObjectPtr<UNI_CompositeBase>> Children;
};

UCLASS()
class NORMALINVENTORY_API UNI_Leaf : public UNI_CompositeBase
{
	GENERATED_BODY()
public:
	virtual void ApplyFunction(FuncType Function) override;
};

UCLASS()
class NORMALINVENTORY_API UNI_Leaf_Image : public UNI_Leaf
{
	GENERATED_BODY()

public:
	void SetImage(UTexture2D* Texture);
	void SetImage(const TSoftObjectPtr<UTexture2D>& Texture);
	void SetImageBrush(const FSlateBrush& Brush);
	void SetBoxSize(const FVector2D& Size);
	void SetImageSize(const FVector2D& Size);
	FVector2D GetImageSize() const;

private:
	FVector2D DesiredImageSize = FVector2D::ZeroVector;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> Image_Icon;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USizeBox> SizeBox_Icon;
};

UCLASS()
class NORMALINVENTORY_API UNI_Leaf_LabeledValue : public UNI_Leaf
{
	GENERATED_BODY()

public:
	virtual void NativePreConstruct() override;
	void SetText_Label(const FText& Text, bool bCollapse) const;
	void SetText_Value(const FText& Text, bool bCollapse) const;

private:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_Label;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_Value;

	UPROPERTY(EditAnywhere, Category = "Inventory",
		meta = (ToolTip = "标签文本字体大小。例如“伤害”“重量”等名称部分的字号。"))
	int32 FontSize_Label = 12;

	UPROPERTY(EditAnywhere, Category = "Inventory",
		meta = (ToolTip = "数值文本字体大小。例如 10、25.5 等数值部分的字号。"))
	int32 FontSize_Value = 18;
};

UCLASS()
class NORMALINVENTORY_API UNI_Leaf_Text : public UNI_Leaf
{
	GENERATED_BODY()

public:
	virtual void NativePreConstruct() override;
	void SetText(const FText& Text) const;

private:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_LeafText;

	UPROPERTY(EditAnywhere, Category = "Inventory",
		meta = (ToolTip = "文本 Leaf 的字体大小。用于控制物品描述中文本内容的显示尺寸。"))
	int32 FontSize = 12;
};

UCLASS()
class NORMALINVENTORY_API UNI_ItemDescription : public UNI_Composite
{
	GENERATED_BODY()
public:
	FVector2D GetBoxSize() const;
	void ResetDescription();

private:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USizeBox> SizeBox;
};
