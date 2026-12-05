// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/StreamableManager.h"
#include "Data/CGAS_CharacterClassInfo.h"

class UCGAS_CharacterClassInfo;

/**
 * 角色类资产异步/流式加载与句柄管理工具类 (WP2.2)
 *
 * 封装 FStreamableManager，支持异步加载 ClassInfo 自身以及根据 Bundle (Server/Client/Sim)
 * 异步预加载引用的能力、属性集和规则集资产。加载未就绪时保证不阻塞，加载完成后回调。
 */
class COREGAS_API FCGAS_CharacterAssetLoader
{
public:
	/** 获取全局可用的 StreamableManager (若引擎 AssetManager 不可用则 Fallback 到模块托管实例) */
	static FStreamableManager& GetStreamableManager();

	/** 在模块卸载时安全释放 Fallback StreamableManager (CGAS-P3-06) */
	static void ShutdownFallbackStreamableManager();

	/**
	 * 异步加载指定的 CharacterClassInfo 及其关联的 Bundles 资源。
	 *
	 * @param ClassInfoPtr 待加载的 ClassInfo 软指针
	 * @param Bundles 需要随 ClassInfo 一起预加载的 Bundle 列表 (Server, Client, Sim)；空数组表示根据 Profile 加载全部相关资源
	 * @param OnComplete 加载完成回调，参数为解析就绪的 UCGAS_CharacterClassInfo 指针
	 * @return 可用于取消或追踪进度的 FStreamableHandle 智能指针
	 */
	static TSharedPtr<FStreamableHandle> LoadClassInfoAsync(
		const TSoftObjectPtr<UCGAS_CharacterClassInfo>& ClassInfoPtr,
		const TArray<FName>& Bundles,
		TFunction<void(UCGAS_CharacterClassInfo*)> OnComplete);

	/**
	 * 同步加载指定的 CharacterClassInfo 及其关联 Bundles (用于编辑器、自动化测试或离线模式)
	 */
	static UCGAS_CharacterClassInfo* LoadClassInfoSync(
		const TSoftObjectPtr<UCGAS_CharacterClassInfo>& ClassInfoPtr,
		const TArray<FName>& Bundles = TArray<FName>());
};
