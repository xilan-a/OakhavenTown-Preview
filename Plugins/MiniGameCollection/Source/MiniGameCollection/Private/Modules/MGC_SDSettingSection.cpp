// Copyright @Cooker Dev

#include "Modules/MGC_SDSettingSection.h"

UMGC_SDSettingSection::UMGC_SDSettingSection()
{
	GameId = TEXT("SocialDeduction");
	DisplayName = FText::AsCultureInvariant(TEXT("太空狼人杀"));
}

FText UMGC_SDSettingSection::GetSectionDescription() const
{
	return FText::AsCultureInvariant(
		TEXT("太空狼人杀：船员做任务/报告尸体/投票，内鬼击杀/破坏；平票或弃票最多则无人放逐。")
		TEXT("任务点环、会议环、移速与长按时长在本分区直配，规则数值见 Config。"));
}

FText UMGC_SDSettingSection::GetSectionSummary() const
{
	// 内鬼人数规则（与 FMGC_SDRules 构造同源）：席位数 <=6 → 1 内鬼，>= TwoImpostorMinPlayers → 2 内鬼
	const FString ImpostorRule = FString::Printf(TEXT("≤%d人1名/≥%d人2名"),
		FMath::Max(Config.TwoImpostorMinPlayers - 1, 1), FMath::Max(Config.TwoImpostorMinPlayers, 2));
	return FText::AsCultureInvariant(FString::Printf(TEXT("任务点 %d · 内鬼 %s"), NumTaskStations, *ImpostorRule));
}
