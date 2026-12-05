#pragma once

#include "CoreMinimal.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/Texture2D.h"
#include "Types/NI_ItemFragment.h"
#include "Styling/SlateBrush.h"
#include "UObject/WeakObjectPtr.h"
#include "Components/Widget.h"

namespace NI_InventoryIconLoader
{
	namespace Private
	{
		/** 进程级缓存：SoftObjectPath -> 加载句柄。持有句柄即保持 Texture 驻留。 */
		NORMALINVENTORY_API TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>>& GetHandleCache();

		/** 等待异步加载回调队列：SoftObjectPath -> 回调函数列表（解决同帧高频请求导致的重复异步加载与 Handle 覆盖）。 */
		NORMALINVENTORY_API TMap<FSoftObjectPath, TArray<TFunction<void()>>>& GetPendingCallbacks();

		/** 记录每个 Widget 当前期望加载的图标路径，防止异步回调返回时槽位已被其他物品复用导致 ABA 串图标 Bug。 */
		NORMALINVENTORY_API TMap<TWeakObjectPtr<const UWidget>, FSoftObjectPath>& GetWidgetExpectedIconMap();
	}

	/** 清理全局句柄缓存与等待队列，释放所有异步加载句柄引用的纹理资产。在子系统反初始化或切换关卡时调用。 */
	NORMALINVENTORY_API void ClearHandleCache();

	/**
	 * 为任意暴露 SetImageBrush(const FSlateBrush&) 的 Widget 异步设置图标 Brush。
	 * @param Widget          目标 Widget，必须非空；会以 TWeakObjectPtr 捕获以避免悬挂回调。
	 * @param ImageFragment   物品 Image Fragment，必须非空；nullptr 时函数直接返回。
	 * @param ImageSize       Brush.ImageSize。
	 */
	template <typename WidgetType>
	void ApplyIconBrushAsync(WidgetType* Widget,
		const FNI_ImageFragment* ImageFragment, const FVector2D& ImageSize)
	{
		if (!IsValid(Widget)) return;

		if (!ImageFragment)
		{
			Private::GetWidgetExpectedIconMap().Add(Cast<const UWidget>(Widget), FSoftObjectPath());
			FSlateBrush EmptyBrush;
			EmptyBrush.DrawAs = ESlateBrushDrawType::NoDrawType;
			EmptyBrush.ImageSize = ImageSize;
			Widget->SetImageBrush(EmptyBrush);
			return;
		}

		auto ApplyBrush = [ImageSize](WidgetType* W, UTexture2D* Texture)
		{
			if (!IsValid(W) || !IsValid(Texture)) return;
			FSlateBrush Brush;
			Brush.SetResourceObject(Texture);
			Brush.DrawAs = ESlateBrushDrawType::Image;
			Brush.ImageSize = ImageSize;
			W->SetImageBrush(Brush);
		};

		const TSoftObjectPtr<UTexture2D> IconSoft = ImageFragment->GetIconSoft();
		const FSoftObjectPath IconPath = IconSoft.ToSoftObjectPath();

		// 记录当前 Widget 期望加载的图标路径（无论路径是否有效都无条件写入覆盖历史旧路径，
		// 防止槽位换成无图标物品时，旧的在途异步回调完成后发生 ABA 串图标）
		TMap<TWeakObjectPtr<const UWidget>, FSoftObjectPath>& ExpectedMap = Private::GetWidgetExpectedIconMap();
		if (ExpectedMap.Num() > 256)
		{
			for (auto It = ExpectedMap.CreateIterator(); It; ++It)
			{
				if (!It.Key().IsValid())
				{
					It.RemoveCurrent();
				}
			}
		}
		ExpectedMap.Add(Cast<const UWidget>(Widget), IconPath);

		// 1) 已经同步可用：优先走快路径。
		if (UTexture2D* LoadedIcon = ImageFragment->GetIcon())
		{
			ApplyBrush(Widget, LoadedIcon);
			return;
		}

		if (IconSoft.IsNull() || !IconPath.IsValid())
		{
			FSlateBrush EmptyBrush;
			EmptyBrush.DrawAs = ESlateBrushDrawType::NoDrawType;
			EmptyBrush.ImageSize = ImageSize;
			Widget->SetImageBrush(EmptyBrush);
			return;
		}

		// 若资产已经在内存中加载完成（例如其他地方同步加载或之前的异步加载已完结）
		if (UTexture2D* LoadedIcon = IconSoft.Get())
		{
			ApplyBrush(Widget, LoadedIcon);
			return;
		}

		TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>>& Cache =
			Private::GetHandleCache();
		TMap<FSoftObjectPath, TArray<TFunction<void()>>>& PendingCallbacks =
			Private::GetPendingCallbacks();

		if (Cache.Num() > 128)
		{
			for (auto It = Cache.CreateIterator(); It; ++It)
			{
				if (It.Value().IsValid() && It.Value()->HasLoadCompleted())
				{
					It.RemoveCurrent();
					if (Cache.Num() <= 96) break;
				}
			}
		}

		// 2) 缓存命中：若已完成直接应用；若已完成但纹理为空则清空画笔并驱逐过期缓存条目
		if (const TSharedPtr<FStreamableHandle>* Existing = Cache.Find(IconPath))
		{
			if (Existing && Existing->IsValid() && (*Existing)->HasLoadCompleted())
			{
				if (UTexture2D* LoadedIcon = IconSoft.Get())
				{
					ApplyBrush(Widget, LoadedIcon);
					return;
				}
				Cache.Remove(IconPath);
				FSlateBrush EmptyBrush;
				EmptyBrush.DrawAs = ESlateBrushDrawType::NoDrawType;
				EmptyBrush.ImageSize = ImageSize;
				Widget->SetImageBrush(EmptyBrush);
				return;
			}
		}

		// 异步加载前清空画笔，避免复用槽位展示前一个物品的残留残影
		FSlateBrush EmptyBrush;
		EmptyBrush.DrawAs = ESlateBrushDrawType::NoDrawType;
		EmptyBrush.ImageSize = ImageSize;
		Widget->SetImageBrush(EmptyBrush);

		TWeakObjectPtr<WidgetType> WeakWidget = Widget;
		auto Callback = [WeakWidget, IconSoft, IconPath, ApplyBrush]()
		{
			if (!WeakWidget.IsValid()) return;
			const FSoftObjectPath* ExpectedPath = Private::GetWidgetExpectedIconMap().Find(Cast<const UWidget>(WeakWidget.Get()));
			if (!ExpectedPath || *ExpectedPath != IconPath) return; // 槽位已被复用或期望已被清除，放弃过期的旧图标回调
			if (UTexture2D* LoadedIcon = IconSoft.Get())
			{
				ApplyBrush(WeakWidget.Get(), LoadedIcon);
			}
		};

		if (TArray<TFunction<void()>>* Pending = PendingCallbacks.Find(IconPath))
		{
			Pending->Add(MoveTemp(Callback));
			return;
		}

		// 3) 首次加载：创建等待队列并启动 RequestAsyncLoad
		TArray<TFunction<void()>>& Callbacks = PendingCallbacks.Add(IconPath);
		Callbacks.Add(MoveTemp(Callback));

		TSharedPtr<FStreamableHandle> Handle =
			UAssetManager::GetStreamableManager().RequestAsyncLoad(
				IconPath,
				FStreamableDelegate::CreateLambda(
					[IconPath]()
					{
						TArray<TFunction<void()>> ExecutingCallbacks;
						if (TArray<TFunction<void()>>* Found = Private::GetPendingCallbacks().Find(IconPath))
						{
							ExecutingCallbacks = MoveTemp(*Found);
							Private::GetPendingCallbacks().Remove(IconPath);
						}
						for (const auto& CB : ExecutingCallbacks)
						{
							CB();
						}
					}));

		if (Handle.IsValid())
		{
			Cache.Add(IconPath, MoveTemp(Handle));
		}
		else
		{
			Private::GetPendingCallbacks().Remove(IconPath);
		}
	}
}
