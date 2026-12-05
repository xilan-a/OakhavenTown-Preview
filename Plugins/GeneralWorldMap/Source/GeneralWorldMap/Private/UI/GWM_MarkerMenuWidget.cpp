// Copyright @Xilan

#include "UI/GWM_MarkerMenuWidget.h"
#include "UI/GWM_MarkerMenuItemWidget.h"
#include "Components/PanelWidget.h"
#include "Settings/GWM_MapSettings.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Data/GWM_MapDataAsset.h"
#include "Engine/World.h"

void UGWM_MarkerMenuWidget::InitMenu(const FVector2D& InTargetUV)
{
	TargetUV = InTargetUV;
}

void UGWM_MarkerMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();

	bHasBroadcastMenuClosed = false;

	if (!UGWM_MapSettings::GetActiveConfig().bEnableCustomMarkers)
	{
		RemoveFromParent();
		NotifyMenuClosed();
		return;
	}

	int32 AddedOptionCount = 0;
	if (MenuContainer && MenuItemClass)
	{
		MenuContainer->ClearChildren();
		if (UWorld* World = GetWorld())
		{
			if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
			{
				if (UGWM_MapDataAsset* DataAsset = MapSubsystem->GetMapDataAsset())
				{
					for (const FGameplayTag& MarkerTag : DataAsset->CustomMarkerOptions)
					{
						if (!MarkerTag.IsValid()) continue;
						if (UGWM_MarkerMenuItemWidget* MenuItem = CreateWidget<UGWM_MarkerMenuItemWidget>(this, MenuItemClass))
						{
							const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(MarkerTag);
							MenuContainer->AddChild(MenuItem);
							MenuItem->InitMenuItem(this, MarkerTag, Config);
							++AddedOptionCount;
						}
					}
				}
			}
		}
	}

	// 若未配置任何有效标记选项，立即关闭避免弹出空壳菜单
	if (AddedOptionCount == 0)
	{
		RemoveFromParent();
		NotifyMenuClosed();
	}
}

void UGWM_MarkerMenuWidget::NativeDestruct()
{
	NotifyMenuClosed();
	Super::NativeDestruct();
}

void UGWM_MarkerMenuWidget::NotifyMenuClosed()
{
	if (bHasBroadcastMenuClosed) return;
	bHasBroadcastMenuClosed = true;
	OnMenuClosed.Broadcast();
}

void UGWM_MarkerMenuWidget::ExecuteAddMarker(FGameplayTag MarkerTag)
{
	// 1. 获取 Subsystem，查找本地玩家代理，发送创建自定义标记的请求
	if (UGWM_MapSettings::GetActiveConfig().bEnableCustomMarkers && MarkerTag.IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
			{
				// 通过地图管理器子系统获取本地玩家的代理组件
				if (UGWM_MapPlayerProxyComponent* LocalProxy = MapSubsystem->GetLocalPlayerProxy())
				{
					// 调用 Server RPC 同步创建标记
					LocalProxy->Server_AddCustomMarker(TargetUV, MarkerTag);
				}
			}
		}
	}

	// 2. 交互完毕后从屏幕上移除（销毁）菜单并通知宿主清空引用
	RemoveFromParent();
	NotifyMenuClosed();
}
