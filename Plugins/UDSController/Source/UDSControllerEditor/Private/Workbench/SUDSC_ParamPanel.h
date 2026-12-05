// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "UObject/Class.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Workbench/UDSC_WorkbenchCommon.h"
#include <cstdint>

class FProperty;
class FScopedTransaction;
class FStructOnScope;
class SVerticalBox;
class UObject;
class UStruct;

DECLARE_DELEGATE_OneParam(FUDSC_OnParamDragBegin, EUDSC_Focus);

/**
 * GC 安全的属性目标：使用弱引用持有 Owner 与 Struct，并记录属性容器相对 Owner 起始地址的字节偏移。
 * 每次读写均先校验 IsValid(Owner) 与 IsValid(Struct)，避免资产被 GC 回收后发生悬垂指针访问（UAF）。
 */
struct FUDSC_PropTarget
{
	TWeakObjectPtr<UObject> WeakOwner;
	TWeakObjectPtr<const UStruct> WeakStruct;
	ptrdiff_t ContainerOffset = 0;
	bool bBound = false;

	void Bind(UObject* InOwner, const UStruct* InStruct, const void* InContainer)
	{
		WeakOwner = InOwner;
		WeakStruct = InStruct;
		ContainerOffset = 0;
		bBound = false;
		if (!IsValid(InOwner) || !IsValid(InStruct) || !InContainer) return;

		const uintptr_t OwnerAddr = reinterpret_cast<uintptr_t>(InOwner);
		const uintptr_t ContainerAddr = reinterpret_cast<uintptr_t>(InContainer);
		const int32 OwnerSize = InOwner->GetClass()->GetStructureSize();
		const int32 StructSize = InStruct->GetStructureSize();
		if (OwnerSize <= 0 || StructSize <= 0 || ContainerAddr < OwnerAddr) return;
		const uintptr_t Offset = ContainerAddr - OwnerAddr;
		if (Offset > static_cast<uintptr_t>(OwnerSize) || static_cast<uintptr_t>(StructSize) > static_cast<uintptr_t>(OwnerSize) - Offset) return;

		ContainerOffset = static_cast<ptrdiff_t>(Offset);
		bBound = true;
	}

	void* ResolveMutable(UObject*& OutOwner, const UStruct*& OutStruct) const
	{
		OutOwner = nullptr;
		OutStruct = nullptr;
		if (!bBound) return nullptr;
		UObject* Owner = WeakOwner.Get();
		if (!IsValid(Owner)) return nullptr;
		const UStruct* Struct = WeakStruct.Get();
		if (!IsValid(Struct)) return nullptr;
		OutOwner = Owner;
		OutStruct = Struct;
		return reinterpret_cast<uint8*>(Owner) + ContainerOffset;
	}

	const void* ResolveConst(const UObject*& OutOwner, const UStruct*& OutStruct) const
	{
		UObject* MutableOwner = nullptr;
		void* Ptr = ResolveMutable(MutableOwner, OutStruct);
		OutOwner = MutableOwner;
		return Ptr;
	}
};

/**
 * 按 UPROPERTY 元数据自动生成参数行的面板：中文标签、一句话提示、滑块两端语义词、单位、
 * ↺ 重置、罗盘、枚举按钮，“高级”项折叠。可编辑 USTRUCT 实例或 UObject（Container 指向实例）。
 * 新增字段只要带元数据就会自动出现，不用改 UI 代码。
 */
class SUDSC_ParamPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUDSC_ParamPanel)
		: _Owner(nullptr), _Struct(nullptr), _Container(nullptr)
	{}
		/** 持有这块内存的资产，用于撤销和标脏。 */
		SLATE_ARGUMENT(UObject*, Owner)
		SLATE_ARGUMENT(const UStruct*, Struct)
		SLATE_ARGUMENT(void*, Container)
		/** 每次数值变化后（拖动中也会触发），用于把参数推送到关卡预览。 */
		SLATE_EVENT(FSimpleDelegate, OnChanged)
		/** 开始拖动某个参数，参数是该参数的视口机位。 */
		SLATE_EVENT(FUDSC_OnParamDragBegin, OnDragBegin)
		/** 松手。 */
		SLATE_EVENT(FSimpleDelegate, OnDragEnd)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SUDSC_ParamPanel() override;

	/** 资产内容被外部改动（如应用起点预设）后，重建所有行。 */
	void Rebuild();

#if WITH_DEV_AUTOMATION_TESTS
	bool IsPulseFocusPendingForTests() const { return bPulseFocusPending; }
	void TriggerPulseFocusForTests(EUDSC_Focus Focus);
	void BeginEditForTests(EUDSC_Focus Focus);
	void EndEditForTests();
#endif

private:
	void AddRow(TSharedRef<SVerticalBox> Box, const FProperty* Property);
	TSharedRef<SWidget> MakeNumericRow(const FProperty* Property, const FUDSC_ParamMeta& Meta);
	TSharedRef<SWidget> MakeBoolRow(const FProperty* Property, const FUDSC_ParamMeta& Meta);
	TSharedRef<SWidget> MakeEnumRow(const FProperty* Property, const FUDSC_ParamMeta& Meta);
	TSharedRef<SWidget> WrapRow(const FProperty* Property, const FUDSC_ParamMeta& Meta, TSharedRef<SWidget> Content);

	const void* ResolveDefaultContainer() const;

	double ReadNumber(const FProperty* Property) const;
	void WriteNumber(const FProperty* Property, double Value);
	bool ReadBool(const FProperty* Property) const;
	void WriteBool(const FProperty* Property, bool bValue);
	int64 ReadEnum(const FProperty* Property) const;
	void WriteEnum(const FProperty* Property, int64 Value);

	bool IsDefaultValue(const FProperty* Property) const;
	void ResetToDefault(const FProperty* Property);
	bool EvaluateEditCondition(const FString& Condition) const;

	void BeginEdit(const FUDSC_ParamMeta& Meta);
	void EndEdit();
	void NotifyChanged();
	void PulseFocus(const FUDSC_ParamMeta& Meta);
	void CancelPulseFocus();

	FUDSC_PropTarget PropTarget;
	TSharedPtr<FStructOnScope> DefaultStruct;
	TUniquePtr<FScopedTransaction> ActiveTransaction;

	FSimpleDelegate OnChanged;
	FUDSC_OnParamDragBegin OnDragBegin;
	FSimpleDelegate OnDragEnd;

	TSharedPtr<SVerticalBox> RootBox;
	bool bEditing = false;
	bool bPreEditChangeCalled = false;
	bool bPulseFocusPending = false;
	FTSTicker::FDelegateHandle PulseFocusHandle;
};

/** 带数值读写的小罗盘（0°=正北，顺时针）。拖动圆盘设置方向。 */
class SUDSC_CompassDial : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SUDSC_CompassDial)
		: _Angle(0.0f)
	{}
		SLATE_ATTRIBUTE(float, Angle)
		SLATE_EVENT(FOnFloatValueChanged, OnAngleChanged)
		SLATE_EVENT(FSimpleDelegate, OnDragBegin)
		SLATE_EVENT(FSimpleDelegate, OnDragEnd)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

	bool IsDragging() const { return bDragging; }

private:
	void UpdateFromMouse(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent);

	TAttribute<float> Angle;
	FOnFloatValueChanged OnAngleChanged;
	FSimpleDelegate OnDragBeginDelegate;
	FSimpleDelegate OnDragEndDelegate;
	bool bDragging = false;
};
