// Copyright Cooker. All Rights Reserved.

#include "Workbench/SGAS_TagRegistryDetailsCustomization.h"
#include "Workbench/SSGAS_TagBitGrid.h"
#include "Data/SGAS_TagRegistry.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "DetailWidgetRow.h"
#include "PropertyHandle.h"

TSharedRef<IDetailCustomization> FSGAS_TagRegistryDetailsCustomization::MakeInstance()
{
	return MakeShareable(new FSGAS_TagRegistryDetailsCustomization());
}

void FSGAS_TagRegistryDetailsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailBuilder.GetObjectsBeingCustomized(Objects);

	if (Objects.Num() != 1) return;
	USGAS_TagRegistry* Registry = Cast<USGAS_TagRegistry>(Objects[0].Get());
	if (!Registry) return;

	TSharedRef<SSGAS_TagBitGrid> BitGrid = SNew(SSGAS_TagBitGrid)
		.Registry(Registry);

	// 绑定 TagBindings 属性与子元素变更回调，保证编辑时自动刷新 64 位占用网格
	const TSharedRef<IPropertyHandle> TagBindingsHandle = DetailBuilder.GetProperty(
		GET_MEMBER_NAME_CHECKED(USGAS_TagRegistry, TagBindings));
	if (TagBindingsHandle->IsValidHandle())
	{
		const FSimpleDelegate RefreshDelegate = FSimpleDelegate::CreateSP(BitGrid, &SSGAS_TagBitGrid::RefreshGrid);
		TagBindingsHandle->SetOnPropertyValueChanged(RefreshDelegate);
		TagBindingsHandle->SetOnChildPropertyValueChanged(RefreshDelegate);
	}

	// 在顶部插入位图分配网格 Category
	IDetailCategoryBuilder& GridCategory = DetailBuilder.EditCategory(
		"BitAllocationGrid",
		NSLOCTEXT("CoreGAS", "BitAllocationGridCat", "位图分配网格 (64-Bit Allocation)"),
		ECategoryPriority::Important
	);

	GridCategory.AddCustomRow(NSLOCTEXT("CoreGAS", "BitGridFilter", "BitGrid"))
	.WholeRowContent()
	[
		BitGrid
	];
}
