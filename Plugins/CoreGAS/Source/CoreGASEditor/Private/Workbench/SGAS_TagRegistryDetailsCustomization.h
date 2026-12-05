// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"

class IDetailLayoutBuilder;

/**
 * USGAS_TagRegistry 属性面板定制 (P2 / 原草案 WP4.3)
 * 在属性视图顶部集成 64 位占用网格控件 (SSGAS_TagBitGrid)
 */
class FSGAS_TagRegistryDetailsCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
};
