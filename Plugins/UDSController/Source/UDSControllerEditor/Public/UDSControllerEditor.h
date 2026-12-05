// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

class SWidget;
class UObject;

UDSCONTROLLEREDITOR_API DECLARE_LOG_CATEGORY_EXTERN(LogUDSControllerEditor, Log, All);

class FUDSControllerEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** 打开 UDSC 环境工作台；FocusAsset 不为空时把它设为当前编辑对象。 */
	UDSCONTROLLEREDITOR_API static void OpenWorkbench(UObject* FocusAsset);

	/** 工作台测试与程序化创建辅助接口 */
	UDSCONTROLLEREDITOR_API static TSharedRef<SWidget> CreateWorkbenchWidget();
	UDSCONTROLLEREDITOR_API static void FocusWorkbenchAsset(const TSharedRef<SWidget>& WorkbenchWidget, UObject* Asset);
	UDSCONTROLLEREDITOR_API static void SelectWorkbenchPage(const TSharedRef<SWidget>& WorkbenchWidget, int32 PageIndex);
	UDSCONTROLLEREDITOR_API static int32 GetWorkbenchPageCount();

private:
	void RegisterMenus();
};
