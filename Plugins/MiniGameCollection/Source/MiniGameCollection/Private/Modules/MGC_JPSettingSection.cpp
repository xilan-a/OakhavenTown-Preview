// Copyright @Cooker Dev

#include "Modules/MGC_JPSettingSection.h"

UMGC_JPSettingSection::UMGC_JPSettingSection()
{
	GameId = TEXT("JokerPoker");
	DisplayName = FText::AsCultureInvariant(TEXT("小丑扑克"));
	Config = FMGC_JPConfig::MakeDefaultConfig();
}

FText UMGC_JPSettingSection::GetSectionDescription() const
{
	return FText::AsCultureInvariant(TEXT("肉鸽扑克：出牌 1..5 张计分过盲注、商店买小丑/星球、Boss 盲注禁花色；规则配置与桌面布局参数。"));
}

FText UMGC_JPSettingSection::GetSectionSummary() const
{
	return FText::AsCultureInvariant(FString::Printf(TEXT("盲注 %d 关 · 手牌 %d 张"), Config.Blinds.Num(), Config.HandSize));
}
