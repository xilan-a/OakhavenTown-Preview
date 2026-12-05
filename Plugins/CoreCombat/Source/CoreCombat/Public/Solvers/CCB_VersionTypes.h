// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CCB_VersionTypes.generated.h"

#ifndef CCB_NET_PROTOCOL_VERSION
#define CCB_NET_PROTOCOL_VERSION 0x00010000u
#endif
#define CCB_PHASE6_RELEASE_REVISION 0x00060001u // Phase 6 Revision

/**
 * 版本清单、握手校验与 Schema 迁移策略 (WP6.7 / R24 铁律)
 */
UCLASS()
class CORECOMBAT_API UCCB_VersionManager : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 获取当前编译的网络协议版本
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Version")
	static int64 GetCurrentProtocolVersion() { return static_cast<int64>(CCB_NET_PROTOCOL_VERSION); }

	/**
	 * 客户端与服务器登录握手时校验协议版本兼容性
	 * @return 主版本号一致且非零、且客户端副版本号不超过服务端时返回 true
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Version")
	static bool ValidateProtocolHandshake(
		int64 ClientVersion,
		int64 ServerVersion,
		FString& OutRejectionReason)
	{
		if (ClientVersion <= 0 || ServerVersion <= 0)
		{
			OutRejectionReason = TEXT("无效的协议版本号 (必须大于 0 且包含非零主版本号)");
			return false;
		}

		const uint32 ClientU32 = static_cast<uint32>(ClientVersion);
		const uint32 ServerU32 = static_cast<uint32>(ServerVersion);
		const uint16 ClientMajor = static_cast<uint16>((ClientU32 >> 16) & 0xFFFFu);
		const uint16 ClientMinor = static_cast<uint16>(ClientU32 & 0xFFFFu);
		const uint16 ServerMajor = static_cast<uint16>((ServerU32 >> 16) & 0xFFFFu);
		const uint16 ServerMinor = static_cast<uint16>(ServerU32 & 0xFFFFu);

		if (ClientMajor == 0 || ServerMajor == 0)
		{
			OutRejectionReason = FString::Printf(TEXT("非法主协议版本号 0: 客户端 v%u.%u, 服务端 v%u.%u"),
				ClientMajor, ClientMinor, ServerMajor, ServerMinor);
			return false;
		}

		if (ClientMajor != ServerMajor)
		{
			OutRejectionReason = FString::Printf(TEXT("主协议版本不匹配: 客户端 v%u.%u, 服务端 v%u.%u"),
				ClientMajor, ClientMinor, ServerMajor, ServerMinor);
			return false;
		}

		if (ClientMinor > ServerMinor)
		{
			OutRejectionReason = FString::Printf(TEXT("客户端副协议版本高于服务端: 客户端 v%u.%u, 服务端 v%u.%u"),
				ClientMajor, ClientMinor, ServerMajor, ServerMinor);
			return false;
		}

		OutRejectionReason.Reset();
		return true;
	}
};
