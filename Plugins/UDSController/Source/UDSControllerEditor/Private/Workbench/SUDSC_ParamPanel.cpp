// Copyright @Cooker Dev

#include "Workbench/SUDSC_ParamPanel.h"

#include "Containers/Ticker.h"
#include "Editor.h"
#include "Rendering/DrawElements.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "UObject/EnumProperty.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"
#include "UObject/WeakFieldPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUDSC_ParamPanel"

namespace
{
	const UEnum* GetEnumOf(const FProperty* Property)
	{
		if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Property)) return EnumProp->GetEnum();
		if (const FByteProperty* ByteProp = CastField<FByteProperty>(Property)) return ByteProp->Enum;
		return nullptr;
	}

	bool IsSupportedProperty(const FProperty* Property)
	{
		if (!Property || !Property->HasAnyPropertyFlags(CPF_Edit)) return false;
		if (CastField<FBoolProperty>(Property)) return true;
		if (GetEnumOf(Property)) return true;
		if (const FNumericProperty* Numeric = CastField<FNumericProperty>(Property)) return Numeric->IsFloatingPoint() || Numeric->IsInteger();
		return false;
	}
}

// ================================================================================================
// SUDSC_CompassDial
// ================================================================================================

void SUDSC_CompassDial::Construct(const FArguments& InArgs)
{
	Angle = InArgs._Angle;
	OnAngleChanged = InArgs._OnAngleChanged;
	OnDragBeginDelegate = InArgs._OnDragBegin;
	OnDragEndDelegate = InArgs._OnDragEnd;
}

FVector2D SUDSC_CompassDial::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	return FVector2D(46.0, 46.0);
}

int32 SUDSC_CompassDial::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FVector2f Size = FVector2f(AllottedGeometry.GetLocalSize());
	const FVector2f Center = Size * 0.5f;
	const float Radius = FMath::Min(Size.X, Size.Y) * 0.5f - 3.0f;

	TArray<FVector2f> Circle;
	constexpr int32 Segments = 40;
	for (int32 i = 0; i <= Segments; ++i)
	{
		const float A = 2.0f * PI * static_cast<float>(i) / Segments;
		Circle.Add(Center + FVector2f(FMath::Sin(A), -FMath::Cos(A)) * Radius);
	}
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Circle, ESlateDrawEffect::None, FLinearColor(0.75f, 0.78f, 0.85f, 0.9f), true, 1.5f);

	// 正北刻度
	TArray<FVector2f> NorthTick;
	NorthTick.Add(Center + FVector2f(0.0f, -Radius));
	NorthTick.Add(Center + FVector2f(0.0f, -Radius + 5.0f));
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(), NorthTick, ESlateDrawEffect::None, FLinearColor(1.0f, 0.4f, 0.35f, 1.0f), true, 2.0f);

	// 指针
	const float Rad = FMath::DegreesToRadians(FMath::Fmod(Angle.Get(0.0f), 360.0f));
	TArray<FVector2f> Needle;
	Needle.Add(Center);
	Needle.Add(Center + FVector2f(FMath::Sin(Rad), -FMath::Cos(Rad)) * (Radius - 2.0f));
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(), Needle, ESlateDrawEffect::None, FLinearColor(1.0f, 0.72f, 0.2f, 1.0f), true, 2.5f);

	return LayerId + 2;
}

void SUDSC_CompassDial::UpdateFromMouse(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FVector2D Local = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	const FVector2D Center = FVector2D(MyGeometry.GetLocalSize()) * 0.5;
	const FVector2D Delta = Local - Center;
	if (Delta.SizeSquared() < 1.0) return;
	float Degrees = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Delta.X), static_cast<float>(-Delta.Y)));
	if (Degrees < 0.0f) Degrees += 360.0f;
	OnAngleChanged.ExecuteIfBound(Degrees);
}

FReply SUDSC_CompassDial::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
	bDragging = true;
	OnDragBeginDelegate.ExecuteIfBound();
	UpdateFromMouse(MyGeometry, MouseEvent);
	return FReply::Handled().CaptureMouse(SharedThis(this));
}

FReply SUDSC_CompassDial::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bDragging) return FReply::Unhandled();
	UpdateFromMouse(MyGeometry, MouseEvent);
	return FReply::Handled();
}

FReply SUDSC_CompassDial::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bDragging || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
	bDragging = false;
	OnDragEndDelegate.ExecuteIfBound();
	return FReply::Handled().ReleaseMouseCapture();
}

void SUDSC_CompassDial::OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	SLeafWidget::OnMouseCaptureLost(CaptureLostEvent);
	if (!bDragging) return;
	bDragging = false;
	OnDragEndDelegate.ExecuteIfBound();
}

// ================================================================================================
// SUDSC_ParamPanel
// ================================================================================================

void SUDSC_ParamPanel::Construct(const FArguments& InArgs)
{
	PropTarget.Bind(InArgs._Owner, InArgs._Struct, InArgs._Container);
	OnChanged = InArgs._OnChanged;
	OnDragBegin = InArgs._OnDragBegin;
	OnDragEnd = InArgs._OnDragEnd;

	if (const UStruct* Struct = PropTarget.WeakStruct.Get())
	{
		if (IsValid(Struct) && !Struct->IsA<UClass>())
		{
			DefaultStruct = MakeShared<FStructOnScope>(Struct);
		}
	}

	ChildSlot
	[
		SAssignNew(RootBox, SVerticalBox)
	];
	Rebuild();
}

SUDSC_ParamPanel::~SUDSC_ParamPanel()
{
	CancelPulseFocus();
	if (bEditing)
	{
		bEditing = false;
		if (bPreEditChangeCalled)
		{
			if (UObject* Owner = PropTarget.WeakOwner.Get(); IsValid(Owner)) Owner->PostEditChange();
			bPreEditChangeCalled = false;
		}
		ActiveTransaction.Reset();
		OnDragEnd.ExecuteIfBound();
	}
	else
	{
		bPreEditChangeCalled = false;
		ActiveTransaction.Reset();
	}
}

const void* SUDSC_ParamPanel::ResolveDefaultContainer() const
{
	const UStruct* Struct = PropTarget.WeakStruct.Get();
	if (!IsValid(Struct)) return nullptr;
	if (const UClass* AsClass = Cast<UClass>(Struct))
	{
		const UObject* DefaultObject = AsClass->GetDefaultObject(false);
		return IsValid(DefaultObject) ? DefaultObject : nullptr;
	}
	return DefaultStruct.IsValid() ? DefaultStruct->GetStructMemory() : nullptr;
}

void SUDSC_ParamPanel::Rebuild()
{
	CancelPulseFocus();
	if (bEditing) EndEdit();
	if (!RootBox.IsValid()) return;
	RootBox->ClearChildren();

	const UObject* Owner = nullptr;
	const UStruct* Struct = nullptr;
	const void* Container = PropTarget.ResolveConst(Owner, Struct);
	if (!Struct || !Container)
	{
		RootBox->AddSlot().AutoHeight()[ SNew(STextBlock).Text(LOCTEXT("NoData", "没有可编辑的数据。")) ];
		return;
	}

	TArray<const FProperty*> Common;
	TArray<const FProperty*> Advanced;
	for (TFieldIterator<FProperty> It(Struct, EFieldIterationFlags::None); It; ++It)
	{
		if (!IsSupportedProperty(*It)) continue;
		(FUDSC_ParamMeta::Read(*It).bAdvanced ? Advanced : Common).Add(*It);
	}

	for (const FProperty* Property : Common) AddRow(RootBox.ToSharedRef(), Property);

	if (Advanced.Num() > 0)
	{
		TSharedRef<SVerticalBox> AdvancedBox = SNew(SVerticalBox);
		for (const FProperty* Property : Advanced) AddRow(AdvancedBox, Property);
		RootBox->AddSlot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)
		[
			SNew(SExpandableArea)
			.InitiallyCollapsed(true)
			.AreaTitle(LOCTEXT("Advanced", "高级"))
			.BodyContent()[ AdvancedBox ]
		];
	}
}

void SUDSC_ParamPanel::AddRow(TSharedRef<SVerticalBox> Box, const FProperty* Property)
{
	const FUDSC_ParamMeta Meta = FUDSC_ParamMeta::Read(Property);
	TSharedRef<SWidget> Content = SNullWidget::NullWidget;
	if (CastField<FBoolProperty>(Property)) Content = MakeBoolRow(Property, Meta);
	else if (GetEnumOf(Property)) Content = MakeEnumRow(Property, Meta);
	else Content = MakeNumericRow(Property, Meta);

	Box->AddSlot().AutoHeight().Padding(0.0f, 3.0f)
	[
		WrapRow(Property, Meta, Content)
	];
}

TSharedRef<SWidget> SUDSC_ParamPanel::WrapRow(const FProperty* Property, const FUDSC_ParamMeta& Meta, TSharedRef<SWidget> Content)
{
	const FString Condition = Meta.EditCondition;
	const TWeakFieldPtr<const FProperty> WeakProp(Property);
	return SNew(SVerticalBox)
		.IsEnabled_Lambda([this, Condition]() { return EvaluateEditCondition(Condition); })
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(SBox).WidthOverride(120.0f)
				[
					SNew(STextBlock)
					.Text(Meta.Label)
					.ToolTipText(Meta.ToolTip)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				Content
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
				.ContentPadding(FMargin(4.0f, 0.0f))
				.ToolTipText(LOCTEXT("ResetTip", "恢复默认值"))
				.Visibility_Lambda([this, WeakProp]() { return IsDefaultValue(WeakProp.Get()) ? EVisibility::Hidden : EVisibility::Visible; })
				.OnClicked_Lambda([this, WeakProp]() { ResetToDefault(WeakProp.Get()); return FReply::Handled(); })
				[
					SNew(STextBlock).Text(FText::AsCultureInvariant(TEXT("↺")))
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(128.0f, 0.0f, 0.0f, 0.0f)
		[
			SNew(STextBlock)
			.Visibility(Meta.ToolTip.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
			.Text(Meta.ToolTip)
			.AutoWrapText(true)
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
		];
}

TSharedRef<SWidget> SUDSC_ParamPanel::MakeNumericRow(const FProperty* Property, const FUDSC_ParamMeta& Meta)
{
	const FNumericProperty* Numeric = CastField<FNumericProperty>(Property);
	const bool bInteger = Numeric && Numeric->IsInteger();
	const double Delta = bInteger ? 1.0 : FMath::Max((Meta.UIMax - Meta.UIMin) / 200.0, 0.001);
	const TWeakFieldPtr<const FProperty> WeakProp(Property);

	TSharedRef<SSpinBox<double>> Spin = SNew(SSpinBox<double>)
		.MinValue(Meta.bHasClampMin ? TOptional<double>(Meta.ClampMin) : TOptional<double>())
		.MaxValue(Meta.bHasClampMax ? TOptional<double>(Meta.ClampMax) : TOptional<double>())
		.MinSliderValue(TOptional<double>(Meta.UIMin))
		.MaxSliderValue(TOptional<double>(Meta.UIMax))
		.Delta(Delta)
		.MinFractionalDigits(TOptional<int32>(bInteger ? 0 : 1))
		.MaxFractionalDigits(TOptional<int32>(bInteger ? 0 : 3))
		.Value_Lambda([this, WeakProp]() { return ReadNumber(WeakProp.Get()); })
		.OnBeginSliderMovement_Lambda([this, Meta]() { BeginEdit(Meta); })
		.OnEndSliderMovement_Lambda([this](double) { EndEdit(); })
		.OnValueChanged_Lambda([this, WeakProp, Meta](double NewValue)
		{
			if (bEditing)
			{
				WriteNumber(WeakProp.Get(), NewValue);
				return;
			}
			// 键入数值：单独开一个事务，保证 Ctrl+Z 可用。
			BeginEdit(Meta);
			WriteNumber(WeakProp.Get(), NewValue);
			EndEdit();
		});

	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	if (Meta.bCompass)
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
		[
			SNew(SUDSC_CompassDial)
			.Angle_Lambda([this, WeakProp]() { return static_cast<float>(ReadNumber(WeakProp.Get())); })
			.OnAngleChanged_Lambda([this, WeakProp](float NewAngle) { WriteNumber(WeakProp.Get(), NewAngle); })
			.OnDragBegin_Lambda([this, Meta]() { BeginEdit(Meta); })
			.OnDragEnd_Lambda([this]() { EndEdit(); })
		];
	}
	if (!Meta.HintLow.IsEmpty())
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SNew(STextBlock).Text(Meta.HintLow).ColorAndOpacity(FSlateColor::UseSubduedForeground())
		];
	}
	Row->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center)[ Spin ];
	if (!Meta.HintHigh.IsEmpty())
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)
		[
			SNew(STextBlock).Text(Meta.HintHigh).ColorAndOpacity(FSlateColor::UseSubduedForeground())
		];
	}
	if (!Meta.Unit.IsEmpty())
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)
		[
			SNew(STextBlock).Text(FText::AsCultureInvariant(Meta.Unit)).ColorAndOpacity(FSlateColor::UseSubduedForeground())
		];
	}
	return Row;
}

TSharedRef<SWidget> SUDSC_ParamPanel::MakeBoolRow(const FProperty* Property, const FUDSC_ParamMeta& Meta)
{
	const TWeakFieldPtr<const FProperty> WeakProp(Property);
	return SNew(SCheckBox)
		.IsChecked_Lambda([this, WeakProp]() { return ReadBool(WeakProp.Get()) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this, WeakProp, Meta](ECheckBoxState NewState)
		{
			BeginEdit(Meta);
			WriteBool(WeakProp.Get(), NewState == ECheckBoxState::Checked);
			EndEdit();
			PulseFocus(Meta);
		})
		[
			SNew(STextBlock).Text_Lambda([this, WeakProp]() { return ReadBool(WeakProp.Get()) ? LOCTEXT("On", "已开启") : LOCTEXT("Off", "已关闭"); })
		];
}

TSharedRef<SWidget> SUDSC_ParamPanel::MakeEnumRow(const FProperty* Property, const FUDSC_ParamMeta& Meta)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	const UEnum* Enum = GetEnumOf(Property);
	if (!Enum) return Row;

	const TWeakFieldPtr<const FProperty> WeakProp(Property);
	for (int32 Index = 0; Index < Enum->NumEnums(); ++Index)
	{
		if (Enum->HasMetaData(TEXT("Hidden"), Index)) continue;
		if (Enum->GetNameStringByIndex(Index).EndsWith(TEXT("_MAX"))) continue;
		const int64 Value = Enum->GetValueByIndex(Index);

		Row->AddSlot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SButton)
			.ToolTipText(Enum->GetToolTipTextByIndex(Index))
			.ButtonColorAndOpacity_Lambda([this, WeakProp, Value]() -> FSlateColor
			{
				return ReadEnum(WeakProp.Get()) == Value ? FSlateColor(FLinearColor(0.15f, 0.45f, 0.95f)) : FSlateColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.6f));
			})
			.OnClicked_Lambda([this, WeakProp, Value, Meta]()
			{
				BeginEdit(Meta);
				WriteEnum(WeakProp.Get(), Value);
				EndEdit();
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Text(Enum->GetDisplayNameTextByIndex(Index))
			]
		];
	}
	return Row;
}

double SUDSC_ParamPanel::ReadNumber(const FProperty* Property) const
{
	const UObject* Owner = nullptr;
	const UStruct* Struct = nullptr;
	const void* Container = PropTarget.ResolveConst(Owner, Struct);
	if (!Container || !Property) return 0.0;
	const FNumericProperty* Numeric = CastField<FNumericProperty>(Property);
	if (!Numeric) return 0.0;
	const void* ValuePtr = Numeric->ContainerPtrToValuePtr<void>(Container);
	return Numeric->IsFloatingPoint() ? Numeric->GetFloatingPointPropertyValue(ValuePtr) : static_cast<double>(Numeric->GetSignedIntPropertyValue(ValuePtr));
}

void SUDSC_ParamPanel::WriteNumber(const FProperty* Property, double Value)
{
	UObject* Owner = nullptr;
	const UStruct* Struct = nullptr;
	void* Container = PropTarget.ResolveMutable(Owner, Struct);
	if (!Container || !Property) return;
	const FNumericProperty* Numeric = CastField<FNumericProperty>(Property);
	if (!Numeric) return;
	void* ValuePtr = Numeric->ContainerPtrToValuePtr<void>(Container);
	if (Numeric->IsFloatingPoint()) Numeric->SetFloatingPointPropertyValue(ValuePtr, Value);
	else Numeric->SetIntPropertyValue(ValuePtr, static_cast<int64>(FMath::RoundToDouble(Value)));
	NotifyChanged();
}

bool SUDSC_ParamPanel::ReadBool(const FProperty* Property) const
{
	const UObject* Owner = nullptr;
	const UStruct* Struct = nullptr;
	const void* Container = PropTarget.ResolveConst(Owner, Struct);
	if (!Container || !Property) return false;
	const FBoolProperty* BoolProp = CastField<FBoolProperty>(Property);
	return BoolProp && BoolProp->GetPropertyValue_InContainer(Container);
}

void SUDSC_ParamPanel::WriteBool(const FProperty* Property, bool bValue)
{
	UObject* Owner = nullptr;
	const UStruct* Struct = nullptr;
	void* Container = PropTarget.ResolveMutable(Owner, Struct);
	if (!Container || !Property) return;
	const FBoolProperty* BoolProp = CastField<FBoolProperty>(Property);
	if (!BoolProp) return;
	BoolProp->SetPropertyValue_InContainer(Container, bValue);
	NotifyChanged();
}

int64 SUDSC_ParamPanel::ReadEnum(const FProperty* Property) const
{
	const UObject* Owner = nullptr;
	const UStruct* Struct = nullptr;
	const void* Container = PropTarget.ResolveConst(Owner, Struct);
	if (!Container || !Property) return 0;
	if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Property))
	{
		return EnumProp->GetUnderlyingProperty()->GetSignedIntPropertyValue(EnumProp->ContainerPtrToValuePtr<void>(Container));
	}
	if (const FByteProperty* ByteProp = CastField<FByteProperty>(Property)) return ByteProp->GetPropertyValue_InContainer(Container);
	return 0;
}

void SUDSC_ParamPanel::WriteEnum(const FProperty* Property, int64 Value)
{
	UObject* Owner = nullptr;
	const UStruct* Struct = nullptr;
	void* Container = PropTarget.ResolveMutable(Owner, Struct);
	if (!Container || !Property) return;
	if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Property))
	{
		EnumProp->GetUnderlyingProperty()->SetIntPropertyValue(EnumProp->ContainerPtrToValuePtr<void>(Container), Value);
	}
	else if (const FByteProperty* ByteProp = CastField<FByteProperty>(Property))
	{
		ByteProp->SetPropertyValue_InContainer(Container, static_cast<uint8>(Value));
	}
	NotifyChanged();
}

bool SUDSC_ParamPanel::IsDefaultValue(const FProperty* Property) const
{
	const UObject* Owner = nullptr;
	const UStruct* Struct = nullptr;
	const void* Container = PropTarget.ResolveConst(Owner, Struct);
	const void* DefaultContainer = ResolveDefaultContainer();
	if (!Container || !DefaultContainer || !Property) return true;
	return Property->Identical_InContainer(Container, DefaultContainer);
}

void SUDSC_ParamPanel::ResetToDefault(const FProperty* Property)
{
	UObject* Owner = nullptr;
	const UStruct* Struct = nullptr;
	void* Container = PropTarget.ResolveMutable(Owner, Struct);
	const void* DefaultContainer = ResolveDefaultContainer();
	if (!Container || !DefaultContainer || !Property) return;
	const FUDSC_ParamMeta Meta = FUDSC_ParamMeta::Read(Property);
	BeginEdit(Meta);
	Property->CopyCompleteValue(Property->ContainerPtrToValuePtr<void>(Container), Property->ContainerPtrToValuePtr<void>(DefaultContainer));
	NotifyChanged();
	EndEdit();
	PulseFocus(Meta);
}

bool SUDSC_ParamPanel::EvaluateEditCondition(const FString& Condition) const
{
	FString C = Condition.TrimStartAndEnd();
	if (C.IsEmpty()) return true;
	const UObject* Owner = nullptr;
	const UStruct* Struct = nullptr;
	const void* Container = PropTarget.ResolveConst(Owner, Struct);
	if (!Struct || !Container) return true;

	bool bNegate = false;
	if (C.StartsWith(TEXT("!")))
	{
		bNegate = true;
		C.RightChopInline(1);
		C.TrimStartInline();
	}

	FString Left, Right;
	if (C.Split(TEXT("=="), &Left, &Right))
	{
		Left.TrimStartAndEndInline();
		Right.TrimStartAndEndInline();
		const FProperty* Prop = Struct->FindPropertyByName(FName(*Left));
		const UEnum* Enum = GetEnumOf(Prop);
		if (!Prop || !Enum) return true;
		FString ValueName = Right;
		Right.Split(TEXT("::"), nullptr, &ValueName, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		return (Enum->GetNameStringByValue(ReadEnum(Prop)) == ValueName) != bNegate;
	}

	const FProperty* Prop = Struct->FindPropertyByName(FName(*C));
	if (CastField<FBoolProperty>(Prop)) return ReadBool(Prop) != bNegate;
	return true;
}

void SUDSC_ParamPanel::BeginEdit(const FUDSC_ParamMeta& Meta)
{
	if (bEditing) return;
	CancelPulseFocus();
	bEditing = true;
	bPreEditChangeCalled = false;
	UObject* Owner = PropTarget.WeakOwner.Get();
	if (IsValid(Owner))
	{
		ActiveTransaction = MakeUnique<FScopedTransaction>(LOCTEXT("EditTransaction", "编辑环境参数"));
		Owner->Modify();
		Owner->PreEditChange(nullptr);
		bPreEditChangeCalled = true;
	}
	OnDragBegin.ExecuteIfBound(Meta.Focus);
}

void SUDSC_ParamPanel::EndEdit()
{
	if (!bEditing) return;
	bEditing = false;
	UObject* Owner = PropTarget.WeakOwner.Get();
	if (IsValid(Owner))
	{
		Owner->MarkPackageDirty();
		if (bPreEditChangeCalled) Owner->PostEditChange();
	}
	bPreEditChangeCalled = false;
	ActiveTransaction.Reset();
	OnDragEnd.ExecuteIfBound();
}

void SUDSC_ParamPanel::NotifyChanged()
{
	OnChanged.ExecuteIfBound();
}

void SUDSC_ParamPanel::CancelPulseFocus()
{
	if (PulseFocusHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(PulseFocusHandle);
		PulseFocusHandle.Reset();
	}
	if (bPulseFocusPending)
	{
		bPulseFocusPending = false;
		OnDragEnd.ExecuteIfBound();
	}
}

void SUDSC_ParamPanel::PulseFocus(const FUDSC_ParamMeta& Meta)
{
	// 开关类参数没有“拖动”，机位短暂切过去再回来，让你看到变化。
	if (Meta.Focus == EUDSC_Focus::None) return;
	CancelPulseFocus();
	bPulseFocusPending = true;
	OnDragBegin.ExecuteIfBound(Meta.Focus);
	const TWeakPtr<SUDSC_ParamPanel> WeakSelf = StaticCastSharedRef<SUDSC_ParamPanel>(AsShared());
	PulseFocusHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakSelf](float)
	{
		if (const TSharedPtr<SUDSC_ParamPanel> Self = WeakSelf.Pin())
		{
			Self->PulseFocusHandle.Reset();
			if (Self->bPulseFocusPending)
			{
				Self->bPulseFocusPending = false;
				Self->OnDragEnd.ExecuteIfBound();
			}
		}
		return false;
	}), 1.2f);
}

#if WITH_DEV_AUTOMATION_TESTS
void SUDSC_ParamPanel::TriggerPulseFocusForTests(EUDSC_Focus Focus)
{
	FUDSC_ParamMeta Meta;
	Meta.Focus = Focus;
	PulseFocus(Meta);
}

void SUDSC_ParamPanel::BeginEditForTests(EUDSC_Focus Focus)
{
	FUDSC_ParamMeta Meta;
	Meta.Focus = Focus;
	BeginEdit(Meta);
}

void SUDSC_ParamPanel::EndEditForTests()
{
	EndEdit();
}
#endif

#undef LOCTEXT_NAMESPACE
