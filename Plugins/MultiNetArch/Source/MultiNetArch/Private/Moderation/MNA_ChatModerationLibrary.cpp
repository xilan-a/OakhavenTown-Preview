// Copyright Cooker Team. All Rights Reserved.

#include "Moderation/MNA_ChatModerationLibrary.h"
#include "MultiNetArch.h"
#include "Settings/MNA_ConfigDataAsset.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Algo/Sort.h"
#include "Async/Async.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"

namespace MNA_ModerationInternal
{
	struct FRawDecodedCodepoint
	{
		uint32 Codepoint = 0;
		uint32 FoldedCodepoint = 0;
		int32 RawStart = 0;
		int32 RawEnd = 0;
		bool bMalformedSurrogate = false;
	};

	struct FNormalizedCharSlot
	{
		uint32 Codepoint = 0;
		int32 RawStart = 0;
		int32 RawEnd = 0;
		int32 DecodedStart = 0;
		int32 DecodedEnd = 0;
	};

	struct FTextSpan
	{
		int32 Start = 0;
		int32 End = 0;
	};

	struct FAhoPatternMeta
	{
		int32 NormalizedLength = 0;
		bool bPureAscii = false;
		bool bHasAsciiDigit = false;
		bool bRequireAsciiWordBoundary = false;
		bool bDisallowCrossSpaceForShortAcronym = false;
	};

	struct FAhoNode
	{
		TMap<uint32, int32> Transitions;
		int32 FailureLink = 0;
		int32 DictSuffixLink = INDEX_NONE;
		TArray<int32> PatternIds;
	};

	class FAhoCorasickAutomaton
	{
	public:
		void Reset()
		{
			Nodes.Reset();
			Patterns.Reset();
			Nodes.AddDefaulted();
		}

		void AddPattern(const TArray<uint32>& Codepoints, bool bRequireWordBoundary, bool bNoCrossSpaceShort)
		{
			if (Codepoints.Num() == 0) return;
			if (Nodes.Num() == 0) Nodes.AddDefaulted();

			int32 State = 0;
			bool bAllAscii = true;
			bool bHasDigit = false;
			for (uint32 Cp : Codepoints)
			{
				if (Cp > 0x7Fu) bAllAscii = false;
				if (Cp >= '0' && Cp <= '9') bHasDigit = true;
				if (const int32* NextPtr = Nodes[State].Transitions.Find(Cp))
				{
					State = *NextPtr;
				}
				else
				{
					const int32 NewState = Nodes.AddDefaulted();
					Nodes[State].Transitions.Add(Cp, NewState);
					State = NewState;
				}
			}

			FAhoPatternMeta Meta;
			Meta.NormalizedLength = Codepoints.Num();
			Meta.bPureAscii = bAllAscii;
			Meta.bHasAsciiDigit = bHasDigit;
			Meta.bRequireAsciiWordBoundary = bRequireWordBoundary;
			Meta.bDisallowCrossSpaceForShortAcronym = bNoCrossSpaceShort;
			const int32 PatternId = Patterns.Add(Meta);
			Nodes[State].PatternIds.Add(PatternId);
		}

		void FinalizeFailureLinks()
		{
			if (Nodes.Num() == 0) Nodes.AddDefaulted();

			TArray<int32> Queue;
			Queue.Reserve(Nodes.Num());

			for (const TPair<uint32, int32>& Pair : Nodes[0].Transitions)
			{
				const int32 Child = Pair.Value;
				Nodes[Child].FailureLink = 0;
				Nodes[Child].DictSuffixLink = INDEX_NONE;
				Queue.Add(Child);
			}

			int32 Head = 0;
			while (Head < Queue.Num())
			{
				const int32 Current = Queue[Head++];
				for (const TPair<uint32, int32>& Pair : Nodes[Current].Transitions)
				{
					const uint32 EdgeCp = Pair.Key;
					const int32 Child = Pair.Value;

					int32 Fallback = Nodes[Current].FailureLink;
					while (Fallback != 0 && !Nodes[Fallback].Transitions.Contains(EdgeCp))
					{
						Fallback = Nodes[Fallback].FailureLink;
					}

					const int32* TargetPtr = Nodes[Fallback].Transitions.Find(EdgeCp);
					const int32 ResolvedFail = (TargetPtr && *TargetPtr != Child) ? *TargetPtr : 0;
					Nodes[Child].FailureLink = ResolvedFail;
					Nodes[Child].DictSuffixLink = (Nodes[ResolvedFail].PatternIds.Num() > 0)
						? ResolvedFail
						: Nodes[ResolvedFail].DictSuffixLink;

					Queue.Add(Child);
				}
			}
		}

		int32 StepState(int32 CurrentState, uint32 Codepoint) const
		{
			if (Nodes.Num() == 0) return 0;
			int32 State = CurrentState;
			while (State != 0 && !Nodes[State].Transitions.Contains(Codepoint))
			{
				State = Nodes[State].FailureLink;
			}
			const int32* NextPtr = Nodes[State].Transitions.Find(Codepoint);
			return NextPtr ? *NextPtr : 0;
		}

		template <typename TCallback>
		void VisitMatchesAtState(int32 State, TCallback&& Callback) const
		{
			int32 Cursor = State;
			while (Cursor != INDEX_NONE && Cursor != 0)
			{
				for (int32 PatId : Nodes[Cursor].PatternIds)
				{
					Callback(Patterns[PatId]);
				}
				Cursor = Nodes[Cursor].DictSuffixLink;
			}
		}

		bool HasPatterns() const { return Patterns.Num() > 0; }
		int32 GetPatternCount() const { return Patterns.Num(); }

	private:
		TArray<FAhoNode> Nodes;
		TArray<FAhoPatternMeta> Patterns;
	};

	struct FCachedLexiconBundle
	{
		FString SignatureKey;
		uint32 ReloadEpoch = 0;
		FAhoCorasickAutomaton SensitiveAutomaton;
		FAhoCorasickAutomaton AllowlistAutomaton;
	};

	struct FLexiconCacheEntry
	{
		FString SignatureKey;
		uint32 ReloadEpoch = 0;
		TSharedPtr<const FCachedLexiconBundle, ESPMode::ThreadSafe> Bundle;
	};

	struct FScopedExternalHookEntry
	{
		FDelegateHandle Handle;
		TWeakObjectPtr<const UObject> ScopeObject;
		FMNA_OnExternalChatModerationHook::FDelegate Delegate;
	};

	enum class ELeetFoldMode : uint8
	{
		None,
		LeetOneAsI,
		LeetOneAsL
	};

	enum class ERepeatCollapseMode : uint8
	{
		CollapseAllTo1,
		CollapseRuns3PlusTo1,
		CollapseRuns3PlusTo2
	};

	static FCriticalSection GLexiconMutex;
	static TArray<FLexiconCacheEntry> GLexiconLruCache;
	static TSet<FString> GInFlightPrewarmKeys;
	static uint32 GLexiconReloadEpoch = 1;
	static constexpr int32 MaxLexiconLruEntries = 4;

	static FCriticalSection GExternalHookMutex;
	static FMNA_OnExternalChatModerationHook GExternalModerationHook;
	static TArray<FScopedExternalHookEntry> GScopedExternalHooks;

	FORCEINLINE bool IsAsciiAlpha(uint32 Cp)
	{
		return (Cp >= 'a' && Cp <= 'z') || (Cp >= 'A' && Cp <= 'Z');
	}

	FORCEINLINE bool IsAsciiDigit(uint32 Cp)
	{
		return Cp >= '0' && Cp <= '9';
	}

	FORCEINLINE bool IsAsciiAlnum(uint32 Cp)
	{
		return IsAsciiAlpha(Cp) || IsAsciiDigit(Cp);
	}

	FORCEINLINE bool IsCjkIdeograph(uint32 Cp)
	{
		return (Cp >= 0x4E00u && Cp <= 0x9FFFu) ||
			(Cp >= 0x3400u && Cp <= 0x4DBFu) ||
			(Cp >= 0x20000u && Cp <= 0x2A6DFu);
	}

	FORCEINLINE bool IsWhitespaceCodepoint(uint32 Cp)
	{
		return Cp == ' ' || Cp == '\t' || Cp == '\n' || Cp == '\r' || Cp == 0x00A0u || Cp == 0x3000u;
	}

	FORCEINLINE bool IsBidiControlCodepoint(uint32 Cp)
	{
		return Cp == 0x061Cu ||
			Cp == 0x200Eu ||
			Cp == 0x200Fu ||
			(Cp >= 0x202Au && Cp <= 0x202Eu) ||
			(Cp >= 0x2066u && Cp <= 0x2069u);
	}

	FORCEINLINE bool IsAlwaysStripInvisibleCodepoint(uint32 Cp)
	{
		if (IsBidiControlCodepoint(Cp)) return true;
		if (Cp < 0x0020u && Cp != '\t' && Cp != '\n' && Cp != '\r') return true;
		if (Cp >= 0x007Fu && Cp <= 0x009Fu) return true;
		return Cp == 0x00ADu ||
			Cp == 0x034Fu ||
			Cp == 0x115Fu || Cp == 0x1160u ||
			Cp == 0x17B4u || Cp == 0x17B5u ||
			Cp == 0x180Eu ||
			Cp == 0x200Bu || Cp == 0x200Cu ||
			(Cp >= 0x2060u && Cp <= 0x206Fu) ||
			(Cp >= 0xFE00u && Cp <= 0xFE0Eu) ||
			Cp == 0xFEFFu ||
			(Cp >= 0xE0100u && Cp <= 0xE01EFu);
	}

	FORCEINLINE bool IsZeroWidthOrInvisibleFormatChar(uint32 Cp)
	{
		return IsAlwaysStripInvisibleCodepoint(Cp) ||
			Cp == 0x200Du ||
			(Cp >= 0xFE00u && Cp <= 0xFE0Fu) ||
			(Cp >= 0xE0100u && Cp <= 0xE01EFu);
	}

	FORCEINLINE bool IsEmojiContextCodepoint(uint32 Cp)
	{
		return (Cp >= 0x1F300u && Cp <= 0x1FAFFu) ||
			(Cp >= 0x1F000u && Cp <= 0x1F0FFu) ||
			(Cp >= 0x1F1E6u && Cp <= 0x1F1FFu) ||
			(Cp >= 0x1F210u && Cp <= 0x1F251u) ||
			(Cp >= 0x2600u && Cp <= 0x27BFu) ||
			(Cp >= 0x2300u && Cp <= 0x23FFu) ||
			(Cp >= 0x2B00u && Cp <= 0x2BFFu) ||
			(Cp >= 0x2190u && Cp <= 0x21FFu) ||
			(Cp >= 0x25A0u && Cp <= 0x25FFu) ||
			Cp == 0x00A9u || Cp == 0x00AEu || Cp == 0x2122u ||
			Cp == 0x203Cu || Cp == 0x2049u || Cp == 0x3030u ||
			Cp == 0x303Du || Cp == 0x3297u || Cp == 0x3299u;
	}

	FORCEINLINE bool IsKeycapBaseCodepoint(uint32 Cp)
	{
		return IsAsciiDigit(Cp) || Cp == '#' || Cp == '*';
	}

	uint32 FoldTraditionalChineseChar(uint32 Cp)
	{
		switch (Cp)
		{
		case 0x4E82: return 0x4E71; // 亂 -> 乱
		case 0x4E9E: return 0x4E9A; // 亞 -> 亚
		case 0x4F86: return 0x6765; // 來 -> 来
		case 0x500B: return 0x4E2A; // 個 -> 个
		case 0x5011: return 0x4EEC; // 們 -> 们
		case 0x502B: return 0x4F26; // 倫 -> 伦
		case 0x507D: return 0x4F2A; // 僞 -> 伪
		case 0x5099: return 0x5907; // 備 -> 备
		case 0x50B3: return 0x4F20; // 傳 -> 传
		case 0x50B7: return 0x4F24; // 傷 -> 伤
		case 0x50C5: return 0x4EC5; // 僅 -> 仅
		case 0x50DE: return 0x4F2A; // 偽 -> 伪
		case 0x50F9: return 0x4EF7; // 價 -> 价
		case 0x5104: return 0x4EBF; // 億 -> 亿
		case 0x512A: return 0x4F18; // 優 -> 优
		case 0x5132: return 0x50A8; // 儲 -> 储
		case 0x514C: return 0x5151; // 兌 -> 兑
		case 0x5152: return 0x513F; // 兒 -> 儿
		case 0x5167: return 0x5185; // 內 -> 内
		case 0x5169: return 0x4E24; // 兩 -> 两
		case 0x518A: return 0x518C; // 冊 -> 册
		case 0x51CD: return 0x51BB; // 凍 -> 冻
		case 0x522A: return 0x5220; // 刪 -> 删
		case 0x5275: return 0x521B; // 創 -> 创
		case 0x5283: return 0x5212; // 劃 -> 划
		case 0x5287: return 0x5267; // 劇 -> 剧
		case 0x528D: return 0x5251; // 劍 -> 剑
		case 0x5291: return 0x5242; // 劑 -> 剂
		case 0x52C1: return 0x52B2; // 勁 -> 劲
		case 0x52D5: return 0x52A8; // 動 -> 动
		case 0x52D9: return 0x52A1; // 務 -> 务
		case 0x52DD: return 0x80DC; // 勝 -> 胜
		case 0x52DE: return 0x52B3; // 勞 -> 劳
		case 0x52E2: return 0x52BF; // 勢 -> 势
		case 0x52F5: return 0x52B1; // 勵 -> 励
		case 0x52F8: return 0x529D; // 勸 -> 劝
		case 0x532F: return 0x6C47; // 匯 -> 汇
		case 0x5340: return 0x533A; // 區 -> 区
		case 0x5354: return 0x534F; // 協 -> 协
		case 0x537B: return 0x5374; // 卻 -> 却
		case 0x53B2: return 0x5389; // 厲 -> 厉
		case 0x53C3: return 0x53C2; // 參 -> 参
		case 0x53E2: return 0x4E1B; // 叢 -> 丛
		case 0x54E1: return 0x5458; // 員 -> 员
		case 0x554F: return 0x95EE; // 問 -> 问
		case 0x555E: return 0x54D1; // 啞 -> 哑
		case 0x555F: return 0x542F; // 啟 -> 启
		case 0x55AE: return 0x5355; // 單 -> 单
		case 0x55CE: return 0x5417; // 嗎 -> 吗
		case 0x5606: return 0x53F9; // 嘆 -> 叹
		case 0x562F: return 0x5578; // 嘯 -> 啸
		case 0x5641: return 0x6076; // 噁 -> 恶
		case 0x5674: return 0x55B7; // 噴 -> 喷
		case 0x5687: return 0x5413; // 嚇 -> 吓
		case 0x56B4: return 0x4E25; // 嚴 -> 严
		case 0x570B: return 0x56FD; // 國 -> 国
		case 0x570D: return 0x56F4; // 圍 -> 围
		case 0x5712: return 0x56ED; // 園 -> 园
		case 0x5713: return 0x5706; // 圓 -> 圆
		case 0x5716: return 0x56FE; // 圖 -> 图
		case 0x5718: return 0x56E2; // 團 -> 团
		case 0x5805: return 0x575A; // 堅 -> 坚
		case 0x5831: return 0x62A5; // 報 -> 报
		case 0x5834: return 0x573A; // 場 -> 场
		case 0x58AE: return 0x5815; // 墮 -> 堕
		case 0x58B3: return 0x575F; // 墳 -> 坟
		case 0x58D3: return 0x538B; // 壓 -> 压
		case 0x58DE: return 0x574F; // 壞 -> 坏
		case 0x58DF: return 0x5784; // 壟 -> 垄
		case 0x58FD: return 0x5BFF; // 壽 -> 寿
		case 0x5920: return 0x591F; // 夠 -> 够
		case 0x5922: return 0x68A6; // 夢 -> 梦
		case 0x593E: return 0x5939; // 夾 -> 夹
		case 0x5967: return 0x5965; // 奧 -> 奥
		case 0x596A: return 0x593A; // 奪 -> 夺
		case 0x596E: return 0x594B; // 奮 -> 奋
		case 0x599D: return 0x5986; // 妝 -> 妆
		case 0x59E6: return 0x5978; // 姦 -> 奸
		case 0x5A1B: return 0x5A31; // 娛 -> 娱
		case 0x5A66: return 0x5987; // 婦 -> 妇
		case 0x5ABD: return 0x5988; // 媽 -> 妈
		case 0x5B30: return 0x5A74; // 嬰 -> 婴
		case 0x5B6B: return 0x5B59; // 孫 -> 孙
		case 0x5B78: return 0x5B66; // 學 -> 学
		case 0x5BE6: return 0x5B9E; // 實 -> 实
		case 0x5BE7: return 0x5B81; // 寧 -> 宁
		case 0x5BE9: return 0x5BA1; // 審 -> 审
		case 0x5BEB: return 0x5199; // 寫 -> 写
		case 0x5BEC: return 0x5BBD; // 寬 -> 宽
		case 0x5BF5: return 0x5BA0; // 寵 -> 宠
		case 0x5BF6: return 0x5B9D; // 寶 -> 宝
		case 0x5C07: return 0x5C06; // 將 -> 将
		case 0x5C08: return 0x4E13; // 專 -> 专
		case 0x5C0D: return 0x5BF9; // 對 -> 对
		case 0x5C0E: return 0x5BFC; // 導 -> 导
		case 0x5C46: return 0x5C4A; // 屆 -> 届
		case 0x5C4D: return 0x5C38; // 屍 -> 尸
		case 0x5C64: return 0x5C42; // 層 -> 层
		case 0x5C6C: return 0x5C5E; // 屬 -> 属
		case 0x5CF6: return 0x5C9B; // 島 -> 岛
		case 0x5D17: return 0x5C97; // 崗 -> 岗
		case 0x5DBA: return 0x5CAD; // 嶺 -> 岭
		case 0x5E2B: return 0x5E08; // 師 -> 师
		case 0x5E33: return 0x8D26; // 帳 -> 账
		case 0x5E36: return 0x5E26; // 帶 -> 带
		case 0x5E63: return 0x5E01; // 幣 -> 币
		case 0x5E6B: return 0x5E2E; // 幫 -> 帮
		case 0x5E79: return 0x5E72; // 幹 -> 干
		case 0x5E7E: return 0x51E0; // 幾 -> 几
		case 0x5EAB: return 0x5E93; // 庫 -> 库
		case 0x5EC2: return 0x53A2; // 廂 -> 厢
		case 0x5EDF: return 0x5E99; // 廟 -> 庙
		case 0x5EE0: return 0x5382; // 廠 -> 厂
		case 0x5EE2: return 0x5E9F; // 廢 -> 废
		case 0x5EE3: return 0x5E7F; // 廣 -> 广
		case 0x5EF3: return 0x5385; // 廳 -> 厅
		case 0x5F35: return 0x5F20; // 張 -> 张
		case 0x5F37: return 0x5F3A; // 強 -> 强
		case 0x5F48: return 0x5F39; // 彈 -> 弹
		case 0x5F8C: return 0x540E; // 後 -> 后
		case 0x5F91: return 0x5F84; // 徑 -> 径
		case 0x5F9E: return 0x4ECE; // 從 -> 从
		case 0x5FA9: return 0x590D; // 復 -> 复
		case 0x5FB5: return 0x5F81; // 徵 -> 征
		case 0x5FB9: return 0x5F7B; // 徹 -> 彻
		case 0x6065: return 0x803B; // 恥 -> 耻
		case 0x60E1: return 0x6076; // 惡 -> 恶
		case 0x60F1: return 0x607C; // 惱 -> 恼
		case 0x611B: return 0x7231; // 愛 -> 爱
		case 0x614B: return 0x6001; // 態 -> 态
		case 0x6158: return 0x60E8; // 慘 -> 惨
		case 0x6163: return 0x60EF; // 慣 -> 惯
		case 0x6182: return 0x5FE7; // 憂 -> 忧
		case 0x6191: return 0x51ED; // 憑 -> 凭
		case 0x61B6: return 0x5FC6; // 憶 -> 忆
		case 0x61C9: return 0x5E94; // 應 -> 应
		case 0x61F2: return 0x60E9; // 懲 -> 惩
		case 0x61F6: return 0x61D2; // 懶 -> 懒
		case 0x61F7: return 0x6000; // 懷 -> 怀
		case 0x61F8: return 0x60AC; // 懸 -> 悬
		case 0x6200: return 0x604B; // 戀 -> 恋
		case 0x6230: return 0x6218; // 戰 -> 战
		case 0x6232: return 0x620F; // 戲 -> 戏
		case 0x6236: return 0x6237; // 戶 -> 户
		case 0x62CB: return 0x629B; // 拋 -> 抛
		case 0x6383: return 0x626B; // 掃 -> 扫
		case 0x6399: return 0x6323; // 掙 -> 挣
		case 0x639B: return 0x6302; // 掛 -> 挂
		case 0x63A1: return 0x91C7; // 採 -> 采
		case 0x63C0: return 0x62E3; // 揀 -> 拣
		case 0x63DA: return 0x626C; // 揚 -> 扬
		case 0x63DB: return 0x6362; // 換 -> 换
		case 0x640D: return 0x635F; // 損 -> 损
		case 0x6416: return 0x6447; // 搖 -> 摇
		case 0x6436: return 0x62A2; // 搶 -> 抢
		case 0x64CA: return 0x51FB; // 擊 -> 击
		case 0x64DA: return 0x636E; // 據 -> 据
		case 0x64E0: return 0x6324; // 擠 -> 挤
		case 0x64EC: return 0x62DF; // 擬 -> 拟
		case 0x64F4: return 0x6269; // 擴 -> 扩
		case 0x64FA: return 0x6446; // 擺 -> 摆
		case 0x64FE: return 0x6270; // 擾 -> 扰
		case 0x651C: return 0x643A; // 攜 -> 携
		case 0x651D: return 0x6444; // 攝 -> 摄
		case 0x6524: return 0x644A; // 攤 -> 摊
		case 0x6557: return 0x8D25; // 敗 -> 败
		case 0x6575: return 0x654C; // 敵 -> 敌
		case 0x6578: return 0x6570; // 數 -> 数
		case 0x65AC: return 0x65A9; // 斬 -> 斩
		case 0x65B7: return 0x65AD; // 斷 -> 断
		case 0x6642: return 0x65F6; // 時 -> 时
		case 0x665D: return 0x663C; // 晝 -> 昼
		case 0x6688: return 0x6655; // 暈 -> 晕
		case 0x66A2: return 0x7545; // 暢 -> 畅
		case 0x66AB: return 0x6682; // 暫 -> 暂
		case 0x66C6: return 0x5386; // 曆 -> 历
		case 0x66C9: return 0x6653; // 曉 -> 晓
		case 0x66F8: return 0x4E66; // 書 -> 书
		case 0x6703: return 0x4F1A; // 會 -> 会
		case 0x6771: return 0x4E1C; // 東 -> 东
		case 0x689D: return 0x6761; // 條 -> 条
		case 0x68C4: return 0x5F03; // 棄 -> 弃
		case 0x696D: return 0x4E1A; // 業 -> 业
		case 0x6975: return 0x6781; // 極 -> 极
		case 0x69CB: return 0x6784; // 構 -> 构
		case 0x69CD: return 0x67AA; // 槍 -> 枪
		case 0x6A02: return 0x4E50; // 樂 -> 乐
		case 0x6A13: return 0x697C; // 樓 -> 楼
		case 0x6A19: return 0x6807; // 標 -> 标
		case 0x6A23: return 0x6837; // 樣 -> 样
		case 0x6A39: return 0x6811; // 樹 -> 树
		case 0x6A4B: return 0x6865; // 橋 -> 桥
		case 0x6A5F: return 0x673A; // 機 -> 机
		case 0x6A94: return 0x6863; // 檔 -> 档
		case 0x6AA2: return 0x68C0; // 檢 -> 检
		case 0x6AC3: return 0x67DC; // 櫃 -> 柜
		case 0x6B0A: return 0x6743; // 權 -> 权
		case 0x6B50: return 0x6B27; // 歐 -> 欧
		case 0x6B61: return 0x6B22; // 歡 -> 欢
		case 0x6B72: return 0x5C81; // 歲 -> 岁
		case 0x6B77: return 0x5386; // 歷 -> 历
		case 0x6B78: return 0x5F52; // 歸 -> 归
		case 0x6B98: return 0x6B8B; // 殘 -> 残
		case 0x6BBA: return 0x6740; // 殺 -> 杀
		case 0x6BBC: return 0x58F3; // 殼 -> 壳
		case 0x6BC0: return 0x6BC1; // 毀 -> 毁
		case 0x6C23: return 0x6C14; // 氣 -> 气
		case 0x6C59: return 0x6C61; // 汙 -> 污
		case 0x6C7A: return 0x51B3; // 決 -> 决
		case 0x6C92: return 0x6CA1; // 沒 -> 没
		case 0x6C96: return 0x51B2; // 沖 -> 冲
		case 0x6CC1: return 0x51B5; // 況 -> 况
		case 0x6D29: return 0x6CC4; // 洩 -> 泄
		case 0x6DE8: return 0x51C0; // 淨 -> 净
		case 0x6DFA: return 0x6D45; // 淺 -> 浅
		case 0x6E2C: return 0x6D4B; // 測 -> 测
		case 0x6E3E: return 0x6D51; // 渾 -> 浑
		case 0x6E67: return 0x6D8C; // 湧 -> 涌
		case 0x6E6F: return 0x6C64; // 湯 -> 汤
		case 0x6E96: return 0x51C6; // 準 -> 准
		case 0x6E9D: return 0x6C9F; // 溝 -> 沟
		case 0x6EAB: return 0x6E29; // 溫 -> 温
		case 0x6EC5: return 0x706D; // 滅 -> 灭
		case 0x6EEF: return 0x6EDE; // 滯 -> 滞
		case 0x6EFE: return 0x6EDA; // 滾 -> 滚
		case 0x6EFF: return 0x6EE1; // 滿 -> 满
		case 0x6F22: return 0x6C49; // 漢 -> 汉
		case 0x6F32: return 0x6DA8; // 漲 -> 涨
		case 0x6F38: return 0x6E10; // 漸 -> 渐
		case 0x6F3F: return 0x6D46; // 漿 -> 浆
		case 0x6F51: return 0x6CFC; // 潑 -> 泼
		case 0x6F54: return 0x6D01; // 潔 -> 洁
		case 0x6F5B: return 0x6F5C; // 潛 -> 潜
		case 0x6F64: return 0x6DA6; // 潤 -> 润
		case 0x6FA4: return 0x6CFD; // 澤 -> 泽
		case 0x6FC3: return 0x6D53; // 濃 -> 浓
		case 0x6FD5: return 0x6E7F; // 濕 -> 湿
		case 0x6FDF: return 0x6D4E; // 濟 -> 济
		case 0x6FEB: return 0x6EE5; // 濫 -> 滥
		case 0x6FF1: return 0x6EE8; // 濱 -> 滨
		case 0x7063: return 0x6E7E; // 灣 -> 湾
		case 0x707D: return 0x707E; // 災 -> 灾
		case 0x70BA: return 0x4E3A; // 為 -> 为
		case 0x7121: return 0x65E0; // 無 -> 无
		case 0x7149: return 0x70BC; // 煉 -> 炼
		case 0x7159: return 0x70DF; // 煙 -> 烟
		case 0x7169: return 0x70E6; // 煩 -> 烦
		case 0x71B1: return 0x70ED; // 熱 -> 热
		case 0x71C8: return 0x706F; // 燈 -> 灯
		case 0x71D2: return 0x70E7; // 燒 -> 烧
		case 0x71DF: return 0x8425; // 營 -> 营
		case 0x721B: return 0x70C2; // 爛 -> 烂
		case 0x722D: return 0x4E89; // 爭 -> 争
		case 0x7232: return 0x4E3A; // 爲 -> 为
		case 0x723A: return 0x7237; // 爺 -> 爷
		case 0x723E: return 0x5C14; // 爾 -> 尔
		case 0x7246: return 0x5899; // 牆 -> 墙
		case 0x72A7: return 0x727A; // 犧 -> 牺
		case 0x72C0: return 0x72B6; // 狀 -> 状
		case 0x7336: return 0x72B9; // 猶 -> 犹
		case 0x7344: return 0x72F1; // 獄 -> 狱
		case 0x734E: return 0x5956; // 獎 -> 奖
		case 0x7368: return 0x72EC; // 獨 -> 独
		case 0x7372: return 0x83B7; // 獲 -> 获
		case 0x7375: return 0x730E; // 獵 -> 猎
		case 0x7378: return 0x517D; // 獸 -> 兽
		case 0x737B: return 0x732E; // 獻 -> 献
		case 0x73FE: return 0x73B0; // 現 -> 现
		case 0x7463: return 0x7410; // 瑣 -> 琐
		case 0x74B0: return 0x73AF; // 環 -> 环
		case 0x7522: return 0x4EA7; // 產 -> 产
		case 0x7562: return 0x6BD5; // 畢 -> 毕
		case 0x756B: return 0x753B; // 畫 -> 画
		case 0x7570: return 0x5F02; // 異 -> 异
		case 0x7576: return 0x5F53; // 當 -> 当
		case 0x760B: return 0x75AF; // 瘋 -> 疯
		case 0x7642: return 0x7597; // 療 -> 疗
		case 0x7661: return 0x75F4; // 癡 -> 痴
		case 0x7671: return 0x762B; // 癱 -> 瘫
		case 0x767C: return 0x53D1; // 發 -> 发
		case 0x76DC: return 0x76D7; // 盜 -> 盗
		case 0x76E1: return 0x5C3D; // 盡 -> 尽
		case 0x76E3: return 0x76D1; // 監 -> 监
		case 0x76E4: return 0x76D8; // 盤 -> 盘
		case 0x773E: return 0x4F17; // 眾 -> 众
		case 0x775C: return 0x7741; // 睜 -> 睁
		case 0x779E: return 0x7792; // 瞞 -> 瞒
		case 0x7832: return 0x70AE; // 砲 -> 炮
		case 0x78BA: return 0x786E; // 確 -> 确
		case 0x78BC: return 0x7801; // 碼 -> 码
		case 0x78DA: return 0x7816; // 磚 -> 砖
		case 0x7919: return 0x788D; // 礙 -> 碍
		case 0x7926: return 0x77FF; // 礦 -> 矿
		case 0x798D: return 0x7978; // 禍 -> 祸
		case 0x79AA: return 0x7985; // 禪 -> 禅
		case 0x79AE: return 0x793C; // 禮 -> 礼
		case 0x7A2E: return 0x79CD; // 種 -> 种
		case 0x7A31: return 0x79F0; // 稱 -> 称
		case 0x7A4D: return 0x79EF; // 積 -> 积
		case 0x7A69: return 0x7A33; // 穩 -> 稳
		case 0x7AAE: return 0x7A77; // 窮 -> 穷
		case 0x7ACA: return 0x7A83; // 竊 -> 窃
		case 0x7AF6: return 0x7ADE; // 競 -> 竞
		case 0x7B46: return 0x7B14; // 筆 -> 笔
		case 0x7BC0: return 0x8282; // 節 -> 节
		case 0x7BC4: return 0x8303; // 範 -> 范
		case 0x7BC9: return 0x7B51; // 築 -> 筑
		case 0x7C21: return 0x7B80; // 簡 -> 简
		case 0x7C3D: return 0x7B7E; // 簽 -> 签
		case 0x7C43: return 0x7BEE; // 籃 -> 篮
		case 0x7C4C: return 0x7B79; // 籌 -> 筹
		case 0x7CDE: return 0x7CAA; // 糞 -> 粪
		case 0x7CE7: return 0x7CAE; // 糧 -> 粮
		case 0x7D00: return 0x7EAA; // 紀 -> 纪
		case 0x7D04: return 0x7EA6; // 約 -> 约
		case 0x7D05: return 0x7EA2; // 紅 -> 红
		case 0x7D0D: return 0x7EB3; // 納 -> 纳
		case 0x7D14: return 0x7EAF; // 純 -> 纯
		case 0x7D19: return 0x7EB8; // 紙 -> 纸
		case 0x7D1A: return 0x7EA7; // 級 -> 级
		case 0x7D1B: return 0x7EB7; // 紛 -> 纷
		case 0x7D30: return 0x7EC6; // 細 -> 细
		case 0x7D39: return 0x7ECD; // 紹 -> 绍
		case 0x7D42: return 0x7EC8; // 終 -> 终
		case 0x7D44: return 0x7EC4; // 組 -> 组
		case 0x7D50: return 0x7ED3; // 結 -> 结
		case 0x7D55: return 0x7EDD; // 絕 -> 绝
		case 0x7D61: return 0x7EDC; // 絡 -> 络
		case 0x7D66: return 0x7ED9; // 給 -> 给
		case 0x7D71: return 0x7EDF; // 統 -> 统
		case 0x7D72: return 0x4E1D; // 絲 -> 丝
		case 0x7D81: return 0x7ED1; // 綁 -> 绑
		case 0x7D93: return 0x7ECF; // 經 -> 经
		case 0x7D9C: return 0x7EFC; // 綜 -> 综
		case 0x7DA0: return 0x7EFF; // 綠 -> 绿
		case 0x7DAD: return 0x7EF4; // 維 -> 维
		case 0x7DB2: return 0x7F51; // 網 -> 网
		case 0x7DCA: return 0x7D27; // 緊 -> 紧
		case 0x7DDA: return 0x7EBF; // 線 -> 线
		case 0x7DF4: return 0x7EC3; // 練 -> 练
		case 0x7E31: return 0x7EB5; // 縱 -> 纵
		case 0x7E3D: return 0x603B; // 總 -> 总
		case 0x7E3E: return 0x7EE9; // 績 -> 绩
		case 0x7E5E: return 0x7ED5; // 繞 -> 绕
		case 0x7E6A: return 0x7ED8; // 繪 -> 绘
		case 0x7E6B: return 0x7CFB; // 繫 -> 系
		case 0x7E7C: return 0x7EE7; // 繼 -> 继
		case 0x7E8C: return 0x7EED; // 續 -> 续
		case 0x7F70: return 0x7F5A; // 罰 -> 罚
		case 0x7F75: return 0x9A82; // 罵 -> 骂
		case 0x7F77: return 0x7F62; // 罷 -> 罢
		case 0x7F85: return 0x7F57; // 羅 -> 罗
		case 0x7FA9: return 0x4E49; // 義 -> 义
		case 0x7FD2: return 0x4E60; // 習 -> 习
		case 0x8056: return 0x5723; // 聖 -> 圣
		case 0x806F: return 0x8054; // 聯 -> 联
		case 0x8077: return 0x804C; // 職 -> 职
		case 0x807D: return 0x542C; // 聽 -> 听
		case 0x8085: return 0x8083; // 肅 -> 肃
		case 0x8105: return 0x80C1; // 脅 -> 胁
		case 0x8108: return 0x8109; // 脈 -> 脉
		case 0x812B: return 0x8131; // 脫 -> 脱
		case 0x8166: return 0x8111; // 腦 -> 脑
		case 0x816B: return 0x80BF; // 腫 -> 肿
		case 0x8173: return 0x811A; // 腳 -> 脚
		case 0x8178: return 0x80A0; // 腸 -> 肠
		case 0x819A: return 0x80A4; // 膚 -> 肤
		case 0x81A0: return 0x80F6; // 膠 -> 胶
		case 0x81A9: return 0x817B; // 膩 -> 腻
		case 0x81BD: return 0x80C6; // 膽 -> 胆
		case 0x81C9: return 0x8138; // 臉 -> 脸
		case 0x81DF: return 0x810F; // 臟 -> 脏
		case 0x81FA: return 0x53F0; // 臺 -> 台
		case 0x8207: return 0x4E0E; // 與 -> 与
		case 0x8208: return 0x5174; // 興 -> 兴
		case 0x8209: return 0x4E3E; // 舉 -> 举
		case 0x820A: return 0x65E7; // 舊 -> 旧
		case 0x8259: return 0x8231; // 艙 -> 舱
		case 0x8266: return 0x8230; // 艦 -> 舰
		case 0x8396: return 0x830E; // 莖 -> 茎
		case 0x83EF: return 0x534E; // 華 -> 华
		case 0x842C: return 0x4E07; // 萬 -> 万
		case 0x8449: return 0x53F6; // 葉 -> 叶
		case 0x8477: return 0x8364; // 葷 -> 荤
		case 0x8569: return 0x8361; // 蕩 -> 荡
		case 0x85CD: return 0x84DD; // 藍 -> 蓝
		case 0x85DD: return 0x827A; // 藝 -> 艺
		case 0x85E5: return 0x836F; // 藥 -> 药
		case 0x8607: return 0x82CF; // 蘇 -> 苏
		case 0x8655: return 0x5904; // 處 -> 处
		case 0x865B: return 0x865A; // 虛 -> 虚
		case 0x865F: return 0x53F7; // 號 -> 号
		case 0x8667: return 0x4E8F; // 虧 -> 亏
		case 0x87F2: return 0x866B; // 蟲 -> 虫
		case 0x883B: return 0x86EE; // 蠻 -> 蛮
		case 0x885B: return 0x536B; // 衛 -> 卫
		case 0x885D: return 0x51B2; // 衝 -> 冲
		case 0x88CF: return 0x91CC; // 裏 -> 里
		case 0x88DC: return 0x8865; // 補 -> 补
		case 0x88DD: return 0x88C5; // 裝 -> 装
		case 0x88E1: return 0x91CC; // 裡 -> 里
		case 0x88FD: return 0x5236; // 製 -> 制
		case 0x8907: return 0x590D; // 複 -> 复
		case 0x8932: return 0x88E4; // 褲 -> 裤
		case 0x8972: return 0x88AD; // 襲 -> 袭
		case 0x898B: return 0x89C1; // 見 -> 见
		case 0x898F: return 0x89C4; // 規 -> 规
		case 0x8996: return 0x89C6; // 視 -> 视
		case 0x89AA: return 0x4EB2; // 親 -> 亲
		case 0x89BA: return 0x89C9; // 覺 -> 觉
		case 0x89BD: return 0x89C8; // 覽 -> 览
		case 0x89C0: return 0x89C2; // 觀 -> 观
		case 0x89F8: return 0x89E6; // 觸 -> 触
		case 0x8A02: return 0x8BA2; // 訂 -> 订
		case 0x8A08: return 0x8BA1; // 計 -> 计
		case 0x8A0A: return 0x8BAF; // 訊 -> 讯
		case 0x8A0E: return 0x8BA8; // 討 -> 讨
		case 0x8A13: return 0x8BAD; // 訓 -> 训
		case 0x8A17: return 0x6258; // 託 -> 托
		case 0x8A18: return 0x8BB0; // 記 -> 记
		case 0x8A2D: return 0x8BBE; // 設 -> 设
		case 0x8A31: return 0x8BB8; // 許 -> 许
		case 0x8A34: return 0x8BC9; // 訴 -> 诉
		case 0x8A50: return 0x8BC8; // 詐 -> 诈
		case 0x8A55: return 0x8BC4; // 評 -> 评
		case 0x8A5E: return 0x8BCD; // 詞 -> 词
		case 0x8A62: return 0x8BE2; // 詢 -> 询
		case 0x8A66: return 0x8BD5; // 試 -> 试
		case 0x8A71: return 0x8BDD; // 話 -> 话
		case 0x8A72: return 0x8BE5; // 該 -> 该
		case 0x8A73: return 0x8BE6; // 詳 -> 详
		case 0x8A8D: return 0x8BA4; // 認 -> 认
		case 0x8A98: return 0x8BF1; // 誘 -> 诱
		case 0x8A9E: return 0x8BED; // 語 -> 语
		case 0x8AA4: return 0x8BEF; // 誤 -> 误
		case 0x8AAA: return 0x8BF4; // 說 -> 说
		case 0x8AB2: return 0x8BFE; // 課 -> 课
		case 0x8ABF: return 0x8C03; // 調 -> 调
		case 0x8AC7: return 0x8C08; // 談 -> 谈
		case 0x8ACB: return 0x8BF7; // 請 -> 请
		case 0x8AD6: return 0x8BBA; // 論 -> 论
		case 0x8B00: return 0x8C0B; // 謀 -> 谋
		case 0x8B0A: return 0x8C0E; // 謊 -> 谎
		case 0x8B0E: return 0x8C1C; // 謎 -> 谜
		case 0x8B1B: return 0x8BB2; // 講 -> 讲
		case 0x8B1D: return 0x8C22; // 謝 -> 谢
		case 0x8B49: return 0x8BC1; // 證 -> 证
		case 0x8B58: return 0x8BC6; // 識 -> 识
		case 0x8B77: return 0x62A4; // 護 -> 护
		case 0x8B7D: return 0x8A89; // 譽 -> 誉
		case 0x8B80: return 0x8BFB; // 讀 -> 读
		case 0x8B8A: return 0x53D8; // 變 -> 变
		case 0x8B93: return 0x8BA9; // 讓 -> 让
		case 0x8C6C: return 0x732A; // 豬 -> 猪
		case 0x8C93: return 0x732B; // 貓 -> 猫
		case 0x8C9E: return 0x8D1E; // 貞 -> 贞
		case 0x8CA0: return 0x8D1F; // 負 -> 负
		case 0x8CA1: return 0x8D22; // 財 -> 财
		case 0x8CA2: return 0x8D21; // 貢 -> 贡
		case 0x8CA7: return 0x8D2B; // 貧 -> 贫
		case 0x8CA8: return 0x8D27; // 貨 -> 货
		case 0x8CA9: return 0x8D29; // 販 -> 贩
		case 0x8CAA: return 0x8D2A; // 貪 -> 贪
		case 0x8CAC: return 0x8D23; // 責 -> 责
		case 0x8CB4: return 0x8D35; // 貴 -> 贵
		case 0x8CB7: return 0x4E70; // 買 -> 买
		case 0x8CBB: return 0x8D39; // 費 -> 费
		case 0x8CBC: return 0x8D34; // 貼 -> 贴
		case 0x8CC0: return 0x8D3A; // 賀 -> 贺
		case 0x8CC2: return 0x8D42; // 賂 -> 赂
		case 0x8CC4: return 0x8D3F; // 賄 -> 贿
		case 0x8CC7: return 0x8D44; // 資 -> 资
		case 0x8CCA: return 0x8D3C; // 賊 -> 贼
		case 0x8CD3: return 0x5BBE; // 賓 -> 宾
		case 0x8CDC: return 0x8D50; // 賜 -> 赐
		case 0x8CDE: return 0x8D4F; // 賞 -> 赏
		case 0x8CE0: return 0x8D54; // 賠 -> 赔
		case 0x8CE2: return 0x8D24; // 賢 -> 贤
		case 0x8CE3: return 0x5356; // 賣 -> 卖
		case 0x8CE4: return 0x8D31; // 賤 -> 贱
		case 0x8CE6: return 0x8D4B; // 賦 -> 赋
		case 0x8CEA: return 0x8D28; // 質 -> 质
		case 0x8CEC: return 0x8D26; // 賬 -> 账
		case 0x8CED: return 0x8D4C; // 賭 -> 赌
		case 0x8CF4: return 0x8D56; // 賴 -> 赖
		case 0x8CFA: return 0x8D5A; // 賺 -> 赚
		case 0x8CFC: return 0x8D2D; // 購 -> 购
		case 0x8CFD: return 0x8D5B; // 賽 -> 赛
		case 0x8D08: return 0x8D60; // 贈 -> 赠
		case 0x8D0F: return 0x8D62; // 贏 -> 赢
		case 0x8D95: return 0x8D76; // 趕 -> 赶
		case 0x8ECA: return 0x8F66; // 車 -> 车
		case 0x8ECD: return 0x519B; // 軍 -> 军
		case 0x8EDF: return 0x8F6F; // 軟 -> 软
		case 0x8F14: return 0x8F85; // 輔 -> 辅
		case 0x8F15: return 0x8F7B; // 輕 -> 轻
		case 0x8F2A: return 0x8F6E; // 輪 -> 轮
		case 0x8F38: return 0x8F93; // 輸 -> 输
		case 0x8F49: return 0x8F6C; // 轉 -> 转
		case 0x8FA6: return 0x529E; // 辦 -> 办
		case 0x9019: return 0x8FD9; // 這 -> 这
		case 0x9023: return 0x8FDE; // 連 -> 连
		case 0x9032: return 0x8FDB; // 進 -> 进
		case 0x904B: return 0x8FD0; // 運 -> 运
		case 0x904E: return 0x8FC7; // 過 -> 过
		case 0x9054: return 0x8FBE; // 達 -> 达
		case 0x9055: return 0x8FDD; // 違 -> 违
		case 0x9060: return 0x8FDC; // 遠 -> 远
		case 0x9072: return 0x8FDF; // 遲 -> 迟
		case 0x9078: return 0x9009; // 選 -> 选
		case 0x9084: return 0x8FD8; // 還 -> 还
		case 0x908A: return 0x8FB9; // 邊 -> 边
		case 0x90F5: return 0x90AE; // 郵 -> 邮
		case 0x919C: return 0x4E11; // 醜 -> 丑
		case 0x91AB: return 0x533B; // 醫 -> 医
		case 0x91CB: return 0x91CA; // 釋 -> 释
		case 0x91DD: return 0x9488; // 針 -> 针
		case 0x91E3: return 0x9493; // 釣 -> 钓
		case 0x9280: return 0x94F6; // 銀 -> 银
		case 0x9304: return 0x5F55; // 錄 -> 录
		case 0x9322: return 0x94B1; // 錢 -> 钱
		case 0x932F: return 0x9519; // 錯 -> 错
		case 0x9375: return 0x952E; // 鍵 -> 键
		case 0x937E: return 0x949F; // 鍾 -> 钟
		case 0x9396: return 0x9501; // 鎖 -> 锁
		case 0x9435: return 0x94C1; // 鐵 -> 铁
		case 0x947D: return 0x94BB; // 鑽 -> 钻
		case 0x9577: return 0x957F; // 長 -> 长
		case 0x9580: return 0x95E8; // 門 -> 门
		case 0x9583: return 0x95EA; // 閃 -> 闪
		case 0x9589: return 0x95ED; // 閉 -> 闭
		case 0x958B: return 0x5F00; // 開 -> 开
		case 0x9592: return 0x95F2; // 閒 -> 闲
		case 0x9593: return 0x95F4; // 間 -> 间
		case 0x95DC: return 0x5173; // 關 -> 关
		case 0x9670: return 0x9634; // 陰 -> 阴
		case 0x9673: return 0x9648; // 陳 -> 陈
		case 0x9678: return 0x9646; // 陸 -> 陆
		case 0x967D: return 0x9633; // 陽 -> 阳
		case 0x968A: return 0x961F; // 隊 -> 队
		case 0x968E: return 0x9636; // 階 -> 阶
		case 0x969B: return 0x9645; // 際 -> 际
		case 0x96A8: return 0x968F; // 隨 -> 随
		case 0x96AA: return 0x9669; // 險 -> 险
		case 0x96B1: return 0x9690; // 隱 -> 隐
		case 0x96D9: return 0x53CC; // 雙 -> 双
		case 0x96DC: return 0x6742; // 雜 -> 杂
		case 0x96DE: return 0x9E21; // 雞 -> 鸡
		case 0x96E2: return 0x79BB; // 離 -> 离
		case 0x96E3: return 0x96BE; // 難 -> 难
		case 0x96F2: return 0x4E91; // 雲 -> 云
		case 0x96FB: return 0x7535; // 電 -> 电
		case 0x9748: return 0x7075; // 靈 -> 灵
		case 0x975C: return 0x9759; // 靜 -> 静
		case 0x97D3: return 0x97E9; // 韓 -> 韩
		case 0x97FF: return 0x54CD; // 響 -> 响
		case 0x9801: return 0x9875; // 頁 -> 页
		case 0x9802: return 0x9876; // 頂 -> 顶
		case 0x9805: return 0x9879; // 項 -> 项
		case 0x9806: return 0x987A; // 順 -> 顺
		case 0x9808: return 0x987B; // 須 -> 须
		case 0x9810: return 0x9884; // 預 -> 预
		case 0x9818: return 0x9886; // 領 -> 领
		case 0x982D: return 0x5934; // 頭 -> 头
		case 0x984C: return 0x9898; // 題 -> 题
		case 0x984D: return 0x989D; // 額 -> 额
		case 0x984F: return 0x989C; // 顏 -> 颜
		case 0x9858: return 0x613F; // 願 -> 愿
		case 0x985E: return 0x7C7B; // 類 -> 类
		case 0x9867: return 0x987E; // 顧 -> 顾
		case 0x98A8: return 0x98CE; // 風 -> 风
		case 0x98DB: return 0x98DE; // 飛 -> 飞
		case 0x98EF: return 0x996D; // 飯 -> 饭
		case 0x98F2: return 0x996E; // 飲 -> 饮
		case 0x98FE: return 0x9970; // 飾 -> 饰
		case 0x990A: return 0x517B; // 養 -> 养
		case 0x9913: return 0x997F; // 餓 -> 饿
		case 0x9918: return 0x4F59; // 餘 -> 余
		case 0x9928: return 0x9986; // 館 -> 馆
		case 0x99AC: return 0x9A6C; // 馬 -> 马
		case 0x9A19: return 0x9A97; // 騙 -> 骗
		case 0x9A37: return 0x9A9A; // 騷 -> 骚
		case 0x9A45: return 0x9A71; // 驅 -> 驱
		case 0x9A57: return 0x9A8C; // 驗 -> 验
		case 0x9A5A: return 0x60CA; // 驚 -> 惊
		case 0x9AD4: return 0x4F53; // 體 -> 体
		case 0x9B27: return 0x95F9; // 鬧 -> 闹
		case 0x9B5A: return 0x9C7C; // 魚 -> 鱼
		case 0x9BAE: return 0x9C9C; // 鮮 -> 鲜
		case 0x9CE5: return 0x9E1F; // 鳥 -> 鸟
		case 0x9E7D: return 0x76D0; // 鹽 -> 盐
		case 0x9EA5: return 0x9EA6; // 麥 -> 麦
		case 0x9EB5: return 0x9762; // 麵 -> 面
		case 0x9EBC: return 0x4E48; // 麼 -> 么
		case 0x9EC3: return 0x9EC4; // 黃 -> 黄
		case 0x9EDE: return 0x70B9; // 點 -> 点
		case 0x9EE8: return 0x515A; // 黨 -> 党
		case 0x9F4A: return 0x9F50; // 齊 -> 齐
		case 0x9F52: return 0x9F7F; // 齒 -> 齿
		case 0x9F8D: return 0x9F99; // 龍 -> 龙
		case 0x9F9C: return 0x9F9F; // 龜 -> 龟
		default: return Cp;
		}
	}

	uint32 FoldBasicCodepoint(uint32 Cp)
	{
		if (Cp == 0x3000u || Cp == 0x00A0u) Cp = 0x0020u;
		else if (Cp >= 0xFF01u && Cp <= 0xFF5Eu) Cp -= 0xFEE0u;
		else if (Cp >= 0x1F110u && Cp <= 0x1F129u) Cp = 'a' + (Cp - 0x1F110u);
		else if (Cp >= 0x1F130u && Cp <= 0x1F149u) Cp = 'a' + (Cp - 0x1F130u);
		else if (Cp >= 0x1F150u && Cp <= 0x1F169u) Cp = 'a' + (Cp - 0x1F150u);
		else if (Cp >= 0x1F170u && Cp <= 0x1F189u) Cp = 'a' + (Cp - 0x1F170u);
		else if (Cp >= 0x24B6u && Cp <= 0x24CFu) Cp = 'a' + (Cp - 0x24B6u);
		else if (Cp >= 0x24D0u && Cp <= 0x24E9u) Cp = 'a' + (Cp - 0x24D0u);

		if (Cp >= 'A' && Cp <= 'Z') Cp = Cp - 'A' + 'a';
		Cp = FoldTraditionalChineseChar(Cp);
		return Cp;
	}

	void DecodeAllCodepoints(const FString& Text, TArray<FRawDecodedCodepoint>& OutTokens)
	{
		OutTokens.Reset();
		OutTokens.Reserve(Text.Len());

		int32 Index = 0;
		const int32 Len = Text.Len();
		while (Index < Len)
		{
			FRawDecodedCodepoint Tok;
			Tok.RawStart = Index;
			const uint16 First = static_cast<uint16>(Text[Index]);

			if (First >= 0xD800u && First <= 0xDBFFu)
			{
				if (Index + 1 < Len)
				{
					const uint16 Second = static_cast<uint16>(Text[Index + 1]);
					if (Second >= 0xDC00u && Second <= 0xDFFFu)
					{
						Tok.Codepoint = 0x10000u + (((static_cast<uint32>(First) - 0xD800u) << 10) | (static_cast<uint32>(Second) - 0xDC00u));
						Tok.RawEnd = Index + 2;
						Tok.FoldedCodepoint = FoldBasicCodepoint(Tok.Codepoint);
						OutTokens.Add(Tok);
						Index += 2;
						continue;
					}
				}
				Tok.Codepoint = First;
				Tok.FoldedCodepoint = First;
				Tok.RawEnd = Index + 1;
				Tok.bMalformedSurrogate = true;
				OutTokens.Add(Tok);
				++Index;
			}
			else if (First >= 0xDC00u && First <= 0xDFFFu)
			{
				Tok.Codepoint = First;
				Tok.FoldedCodepoint = First;
				Tok.RawEnd = Index + 1;
				Tok.bMalformedSurrogate = true;
				OutTokens.Add(Tok);
				++Index;
			}
			else
			{
				Tok.Codepoint = First;
				Tok.FoldedCodepoint = FoldBasicCodepoint(First);
				Tok.RawEnd = Index + 1;
				OutTokens.Add(Tok);
				++Index;
			}
		}
	}

	void AppendCodepoint(FString& Out, uint32 Cp)
	{
		if (Cp <= 0xFFFFu)
		{
			Out.AppendChar(static_cast<TCHAR>(Cp));
		}
		else if (Cp <= 0x10FFFFu)
		{
			const uint32 U = Cp - 0x10000u;
			Out.AppendChar(static_cast<TCHAR>(0xD800u + (U >> 10)));
			Out.AppendChar(static_cast<TCHAR>(0xDC00u + (U & 0x3FFu)));
		}
	}

	bool IsValidEmojiModifierAt(const TArray<FRawDecodedCodepoint>& Decoded, int32 Index)
	{
		if (!Decoded.IsValidIndex(Index)) return false;
		const uint32 Cp = Decoded[Index].Codepoint;

		if (Cp == 0x200Du) // ZWJ: must bridge two valid Emoji codepoints (never ordinary letters or consecutive ZWJ)
		{
			if (Index <= 0 || Index + 1 >= Decoded.Num()) return false;
			const uint32 PrevCp = Decoded[Index - 1].Codepoint;
			const bool bValidPrev = IsEmojiContextCodepoint(PrevCp) ||
				(PrevCp == 0xFE0Fu && Index >= 2 && IsEmojiContextCodepoint(Decoded[Index - 2].Codepoint));
			const bool bValidNext = IsEmojiContextCodepoint(Decoded[Index + 1].Codepoint);
			return bValidPrev && bValidNext;
		}

		if (Cp == 0xFE0Fu) // Emoji Variation Selector-16: only valid immediately after Emoji base or inside keycap [0-9#*] FE0F 20E3
		{
			if (Index <= 0) return false;
			const uint32 PrevCp = Decoded[Index - 1].Codepoint;
			if (IsEmojiContextCodepoint(PrevCp)) return true;
			if (IsKeycapBaseCodepoint(PrevCp) && Index + 1 < Decoded.Num() && Decoded[Index + 1].Codepoint == 0x20E3u) return true;
			return false;
		}

		if (Cp == 0x20E3u) // Combining Enclosing Keycap: only valid after [0-9#*] (with optional single FE0F)
		{
			if (Index <= 0) return false;
			const uint32 PrevCp = Decoded[Index - 1].Codepoint;
			if (IsKeycapBaseCodepoint(PrevCp)) return true;
			if (PrevCp == 0xFE0Fu && Index >= 2 && IsKeycapBaseCodepoint(Decoded[Index - 2].Codepoint)) return true;
			return false;
		}

		return false;
	}

	bool IsValidRegionalIndicatorPairAt(const TArray<FRawDecodedCodepoint>& Decoded, int32 Index)
	{
		if (!Decoded.IsValidIndex(Index)) return false;
		const uint32 Cp = Decoded[Index].Codepoint;
		if (Cp < 0x1F1E6u || Cp > 0x1F1FFu) return false;

		int32 RunStart = Index;
		while (RunStart > 0 && Decoded[RunStart - 1].Codepoint >= 0x1F1E6u && Decoded[RunStart - 1].Codepoint <= 0x1F1FFu)
		{
			--RunStart;
		}
		int32 RunEnd = Index + 1;
		while (RunEnd < Decoded.Num() && Decoded[RunEnd].Codepoint >= 0x1F1E6u && Decoded[RunEnd].Codepoint <= 0x1F1FFu)
		{
			++RunEnd;
		}
		const int32 RunLen = RunEnd - RunStart;
		return RunLen >= 2 && (RunLen % 2 == 0);
	}

	bool IsAllowedWhitelistCodepointAt(const TArray<FRawDecodedCodepoint>& Decoded, int32 Index)
	{
		const FRawDecodedCodepoint& Tok = Decoded[Index];
		if (Tok.bMalformedSurrogate) return false;

		const uint32 Cp = Tok.Codepoint;

		// 1. Printable ASCII + standard whitespace (\t, \n, \r) + NBSP (normalized to space)
		if ((Cp >= 0x0020u && Cp <= 0x007Eu) || Cp == 0x0009u || Cp == 0x000Au || Cp == 0x000Du || Cp == 0x00A0u) return true;

		// 2. Chinese CJK Unified Ideographs (4E00..9FFF), Ext-A (3400..4DBF), and Ext-B (20000..2A6DF)
		if (IsCjkIdeograph(Cp)) return true;

		// 3. Chinese CJK Symbols & Punctuation (3000..303F) & Full-width ASCII/Chinese punctuation (FF01..FF5E, ￥)
		//    Strictly excludes Hiragana (3040..309F), Katakana (30A0..30FF), and Halfwidth Katakana (FF65..FF9F)!
		if ((Cp >= 0x3000u && Cp <= 0x303Fu) || (Cp >= 0xFF01u && Cp <= 0xFF5Eu) || Cp == 0xFFE5u) return true;

		// 4. Common typography, math, currency & punctuation (· – — ‘ ’ “ ” • … ‰ ℃ × ÷ ± ° ¥ € £ § ≠ ≤ ≥ ≈ ∞ √)
		if (Cp == 0x00A3u || Cp == 0x00A5u || Cp == 0x00A7u || Cp == 0x00A9u || Cp == 0x00AEu ||
			Cp == 0x00B0u || Cp == 0x00B1u || Cp == 0x00B7u || Cp == 0x00D7u || Cp == 0x00F7u ||
			Cp == 0x2013u || Cp == 0x2014u || (Cp >= 0x2018u && Cp <= 0x201Du) ||
			Cp == 0x2022u || Cp == 0x2026u || Cp == 0x2030u || Cp == 0x20ACu ||
			Cp == 0x2103u || Cp == 0x2122u ||
			Cp == 0x221Au || Cp == 0x221Eu || Cp == 0x2248u || Cp == 0x2260u || Cp == 0x2264u || Cp == 0x2265u)
		{
			return true;
		}

		// 5. Contextual Emoji sequence modifiers (ZWJ / VS-16 / Keycap)
		if (Cp == 0x200Du || Cp == 0xFE0Fu || Cp == 0x20E3u) return IsValidEmojiModifierAt(Decoded, Index);

		// 6. Regional Indicator flag pairs (1F1E6..1F1FF) - excludes enclosed Latin block 1F100..1F1E5 (e.g. 🅵🆄🅲🅺)
		if (Cp >= 0x1F1E6u && Cp <= 0x1F1FFu) return IsValidRegionalIndicatorPairAt(Decoded, Index);

		// 7. Emoji & Symbol blocks (excludes 1F200..1F20F squared Japanese kana & 1F100..1F1E5 enclosed Latin)
		if ((Cp >= 0x1F300u && Cp <= 0x1FAFFu) ||
			(Cp >= 0x1F000u && Cp <= 0x1F0FFu) ||
			(Cp >= 0x1F210u && Cp <= 0x1F251u) ||
			(Cp >= 0x2190u && Cp <= 0x21FFu) ||
			(Cp >= 0x2300u && Cp <= 0x23FFu) ||
			(Cp >= 0x25A0u && Cp <= 0x25FFu) ||
			(Cp >= 0x2600u && Cp <= 0x27BFu) ||
			(Cp >= 0x2B00u && Cp <= 0x2BFFu) ||
			Cp == 0x203Cu || Cp == 0x2049u || Cp == 0x3030u ||
			Cp == 0x303Du || Cp == 0x3297u || Cp == 0x3299u)
		{
			return true;
		}

		return false;
	}

	uint32 MapLeetChar(uint32 Cp, ELeetFoldMode Mode)
	{
		switch (Cp)
		{
		case '0': return 'o';
		case '1': return (Mode == ELeetFoldMode::LeetOneAsL) ? 'l' : 'i';
		case '3': return 'e';
		case '4': return 'a';
		case '5': return 's';
		case '7': return 't';
		case '@': return 'a';
		case '$': return 's';
		case '!': return 'i';
		case '|': return 'l';
		default: return Cp;
		}
	}

	FORCEINLINE bool IsLeetSymbol(uint32 Cp)
	{
		return Cp == '@' || Cp == '$' || Cp == '!' || Cp == '|';
	}

	FORCEINLINE bool IsLeetSymbolOrDigit(uint32 Cp)
	{
		return IsAsciiDigit(Cp) || IsLeetSymbol(Cp);
	}

	void BuildNormalizedSlots(
		const TArray<FRawDecodedCodepoint>& Decoded,
		TArray<FNormalizedCharSlot>& OutSlots,
		ELeetFoldMode LeetMode,
		bool* OutHasDigitOneInAlphaCluster = nullptr)
	{
		OutSlots.Reset();
		OutSlots.Reserve(Decoded.Num());
		if (OutHasDigitOneInAlphaCluster) *OutHasDigitOneInAlphaCluster = false;

		TArray<int32> CandidateIndices;
		CandidateIndices.Reserve(Decoded.Num());
		for (int32 i = 0; i < Decoded.Num(); ++i)
		{
			const uint32 Cp = Decoded[i].FoldedCodepoint;
			if (IsCjkIdeograph(Cp) || IsAsciiAlpha(Cp) || IsAsciiDigit(Cp) || IsLeetSymbol(Cp))
			{
				CandidateIndices.Add(i);
			}
		}

		if (LeetMode == ELeetFoldMode::None)
		{
			for (int32 DecodedIdx : CandidateIndices)
			{
				const FRawDecodedCodepoint& Tok = Decoded[DecodedIdx];
				const uint32 Cp = Tok.FoldedCodepoint;
				if (IsLeetSymbol(Cp)) continue;

				FNormalizedCharSlot Slot;
				Slot.Codepoint = Cp;
				Slot.RawStart = Tok.RawStart;
				Slot.RawEnd = Tok.RawEnd;
				Slot.DecodedStart = DecodedIdx;
				Slot.DecodedEnd = DecodedIdx;
				OutSlots.Add(Slot);
			}
			return;
		}

		auto HasWhitespaceBetweenDecoded = [&Decoded](int32 LeftDecodedIdx, int32 RightDecodedIdx) -> bool
		{
			for (int32 d = LeftDecodedIdx + 1; d < RightDecodedIdx; ++d)
			{
				if (IsWhitespaceCodepoint(Decoded[d].FoldedCodepoint)) return true;
			}
			return false;
		};

		// Partition candidate indices into CJK singles vs ASCII/Leet tokens (contiguous without intervening whitespace)
		// and merge adjacent 1-char spaced ASCII/Leet tokens (e.g. "$ h 1 7", "5 3 x") into one Leet cluster
		// while keeping multi-char words separated by spaces (e.g. "/roll 100") isolated.
		int32 k = 0;
		const int32 NumCand = CandidateIndices.Num();
		while (k < NumCand)
		{
			const int32 DecodedIdx = CandidateIndices[k];
			const uint32 FirstCp = Decoded[DecodedIdx].FoldedCodepoint;
			if (IsCjkIdeograph(FirstCp))
			{
				FNormalizedCharSlot Slot;
				Slot.Codepoint = FirstCp;
				Slot.RawStart = Decoded[DecodedIdx].RawStart;
				Slot.RawEnd = Decoded[DecodedIdx].RawEnd;
				Slot.DecodedStart = DecodedIdx;
				Slot.DecodedEnd = DecodedIdx;
				OutSlots.Add(Slot);
				++k;
				continue;
			}

			// Measure first non-whitespace ASCII/Leet token [TokStart, TokEnd)
			const int32 ClusterStart = k;
			int32 TokEnd = k + 1;
			while (TokEnd < NumCand &&
				!IsCjkIdeograph(Decoded[CandidateIndices[TokEnd]].FoldedCodepoint) &&
				!HasWhitespaceBetweenDecoded(CandidateIndices[TokEnd - 1], CandidateIndices[TokEnd]))
			{
				++TokEnd;
			}

			int32 ClusterEnd = TokEnd;
			// If this token is a single character, greedily merge subsequent adjacent single-character ASCII/Leet tokens
			if ((TokEnd - ClusterStart) == 1)
			{
				while (ClusterEnd < NumCand && !IsCjkIdeograph(Decoded[CandidateIndices[ClusterEnd]].FoldedCodepoint))
				{
					int32 NextTokEnd = ClusterEnd + 1;
					while (NextTokEnd < NumCand &&
						!IsCjkIdeograph(Decoded[CandidateIndices[NextTokEnd]].FoldedCodepoint) &&
						!HasWhitespaceBetweenDecoded(CandidateIndices[NextTokEnd - 1], CandidateIndices[NextTokEnd]))
					{
						++NextTokEnd;
					}
					if ((NextTokEnd - ClusterEnd) == 1)
					{
						ClusterEnd = NextTokEnd;
					}
					else
					{
						break;
					}
				}
			}

			bool bClusterHasAlpha = false;
			for (int32 c = ClusterStart; c < ClusterEnd; ++c)
			{
				if (IsAsciiAlpha(Decoded[CandidateIndices[c]].FoldedCodepoint))
				{
					bClusterHasAlpha = true;
					break;
				}
			}

			for (int32 c = ClusterStart; c < ClusterEnd; ++c)
			{
				const int32 CurDecodedIdx = CandidateIndices[c];
				const FRawDecodedCodepoint& Tok = Decoded[CurDecodedIdx];
				uint32 Cp = Tok.FoldedCodepoint;

				if (bClusterHasAlpha)
				{
					// Trailing exclamation mark(s) at the end of an English word (e.g. "Hello!", "Ready!!!")
					// are sentence punctuation rather than Leet 'i'; only fold '!' when followed by non-'!' cluster chars.
					if (Cp == '!')
					{
						bool bHasFollowingNonBang = false;
						for (int32 f = c + 1; f < ClusterEnd; ++f)
						{
							if (Decoded[CandidateIndices[f]].FoldedCodepoint != '!')
							{
								bHasFollowingNonBang = true;
								break;
							}
						}
						if (!bHasFollowingNonBang) continue;
					}

					if (Cp == '1' && OutHasDigitOneInAlphaCluster) *OutHasDigitOneInAlphaCluster = true;
					if (IsLeetSymbolOrDigit(Cp)) Cp = MapLeetChar(Cp, LeetMode);
				}
				else if (IsLeetSymbol(Cp))
				{
					// Standalone @ / $ / ! / | between CJK chars (e.g. 傻@逼, 傻!逼) acts as noise separator
					continue;
				}

				FNormalizedCharSlot Slot;
				Slot.Codepoint = Cp;
				Slot.RawStart = Tok.RawStart;
				Slot.RawEnd = Tok.RawEnd;
				Slot.DecodedStart = CurDecodedIdx;
				Slot.DecodedEnd = CurDecodedIdx;
				OutSlots.Add(Slot);
			}

			k = ClusterEnd;
		}
	}

	bool BuildDeduplicatedSlots(
		const TArray<FNormalizedCharSlot>& InSlots,
		TArray<FNormalizedCharSlot>& OutSlots,
		ERepeatCollapseMode Mode)
	{
		OutSlots.Reset();
		if (InSlots.Num() < 2) return false;

		OutSlots.Reserve(InSlots.Num());
		bool bChanged = false;
		int32 i = 0;
		while (i < InSlots.Num())
		{
			int32 RunEnd = i + 1;
			while (RunEnd < InSlots.Num() && InSlots[RunEnd].Codepoint == InSlots[i].Codepoint)
			{
				++RunEnd;
			}
			const int32 RunLen = RunEnd - i;

			if (Mode == ERepeatCollapseMode::CollapseAllTo1)
			{
				FNormalizedCharSlot Merged = InSlots[i];
				Merged.RawEnd = InSlots[RunEnd - 1].RawEnd;
				Merged.DecodedEnd = InSlots[RunEnd - 1].DecodedEnd;
				OutSlots.Add(Merged);
				if (RunLen >= 2) bChanged = true;
			}
			else if (Mode == ERepeatCollapseMode::CollapseRuns3PlusTo1)
			{
				if (RunLen >= 3)
				{
					FNormalizedCharSlot Merged = InSlots[i];
					Merged.RawEnd = InSlots[RunEnd - 1].RawEnd;
					Merged.DecodedEnd = InSlots[RunEnd - 1].DecodedEnd;
					OutSlots.Add(Merged);
					bChanged = true;
				}
				else
				{
					for (int32 r = i; r < RunEnd; ++r) OutSlots.Add(InSlots[r]);
				}
			}
			else // CollapseRuns3PlusTo2
			{
				if (RunLen >= 3)
				{
					OutSlots.Add(InSlots[i]);
					FNormalizedCharSlot Tail = InSlots[i + 1];
					Tail.RawEnd = InSlots[RunEnd - 1].RawEnd;
					Tail.DecodedEnd = InSlots[RunEnd - 1].DecodedEnd;
					OutSlots.Add(Tail);
					bChanged = true;
				}
				else
				{
					for (int32 r = i; r < RunEnd; ++r) OutSlots.Add(InSlots[r]);
				}
			}

			i = RunEnd;
		}
		return bChanged;
	}

	void ExtractPatternCodepoints(const FString& RawWord, TArray<uint32>& OutCodepoints)
	{
		OutCodepoints.Reset();
		TArray<FRawDecodedCodepoint> Decoded;
		DecodeAllCodepoints(RawWord, Decoded);
		TArray<FNormalizedCharSlot> Slots;
		BuildNormalizedSlots(Decoded, Slots, ELeetFoldMode::None);
		OutCodepoints.Reserve(Slots.Num());
		for (const FNormalizedCharSlot& S : Slots)
		{
			OutCodepoints.Add(S.Codepoint);
		}
	}

	const TArray<FString>& GetBuiltInSensitiveWords()
	{
		static const TArray<FString> BuiltInWords = {
			// --- English Profanity, Insults & Slurs (70+) ---
			TEXT("fuck"), TEXT("fucker"), TEXT("fucking"), TEXT("motherfucker"), TEXT("motherfucking"),
			TEXT("fck"), TEXT("fvck"), TEXT("phuck"), TEXT("fuk"), TEXT("fuxk"),
			TEXT("shit"), TEXT("bullshit"), TEXT("dipshit"), TEXT("horseshit"), TEXT("shitty"), TEXT("shithead"),
			TEXT("bitch"), TEXT("bitches"), TEXT("sonofabitch"), TEXT("bastard"),
			TEXT("asshole"), TEXT("arsehole"), TEXT("asshat"), TEXT("dumbass"), TEXT("jackass"), TEXT("fatass"), TEXT("ass"),
			TEXT("dick"), TEXT("dickhead"), TEXT("suckmydick"), TEXT("cock"), TEXT("cocksucker"),
			TEXT("pussy"), TEXT("cunt"), TEXT("twat"), TEXT("wanker"), TEXT("bollocks"), TEXT("bellend"),
			TEXT("whore"), TEXT("slut"), TEXT("skank"), TEXT("hooker"), TEXT("prostitute"),
			TEXT("blowjob"), TEXT("handjob"), TEXT("rimjob"), TEXT("cumshot"), TEXT("creampie"), TEXT("cum"),
			TEXT("deepthroat"), TEXT("gangbang"), TEXT("masturbate"), TEXT("orgasm"),
			TEXT("pornhub"), TEXT("xvideos"), TEXT("xnxx"), TEXT("onlyfans"), TEXT("hentai"), TEXT("dildo"), TEXT("porn"),
			TEXT("nigger"), TEXT("nigga"), TEXT("faggot"), TEXT("fag"), TEXT("dyke"), TEXT("tranny"),
			TEXT("retard"), TEXT("retarded"), TEXT("chink"), TEXT("gook"), TEXT("spic"), TEXT("kike"), TEXT("wetback"),
			TEXT("killyourself"), TEXT("killurself"), TEXT("kys"), TEXT("stfu"), TEXT("gtfo"), TEXT("wtf"),

			// --- Chinese Pinyin & Acronym Profanities (24+) ---
			TEXT("cnm"), TEXT("cnmb"), TEXT("nmsl"), TEXT("mlgb"), TEXT("wqnmlgb"),
			TEXT("qnmd"), TEXT("wdnmd"), TEXT("nmb"), TEXT("tmd"), TEXT("nnnd"), TEXT("mmp"),
			TEXT("sb"), TEXT("dsb"), TEXT("shabi"), TEXT("caonima"), TEXT("nimasile"),
			TEXT("malegobi"), TEXT("gouri"), TEXT("biaozi"), TEXT("jianren"), TEXT("naocan"), TEXT("zhizhang"),

			// --- Chinese Profanity, Vulgarities & Personal Attacks (90+) ---
			TEXT("傻逼"), TEXT("煞笔"), TEXT("沙比"), TEXT("傻比"), TEXT("傻屄"), TEXT("傻b"), TEXT("大傻逼"), TEXT("臭傻逼"), TEXT("死傻逼"),
			TEXT("蠢货"), TEXT("蠢猪"), TEXT("脑残"), TEXT("智障"), TEXT("弱智"), TEXT("低能儿"),
			TEXT("贱人"), TEXT("犯贱"), TEXT("下贱"), TEXT("贱货"), TEXT("贱婢"),
			TEXT("婊子"), TEXT("臭婊子"), TEXT("绿茶婊"), TEXT("荡妇"), TEXT("骚货"), TEXT("骚逼"), TEXT("浪蹄子"), TEXT("烂货"),
			TEXT("操你"), TEXT("操你妈"), TEXT("操他妈"), TEXT("操全家"), TEXT("肏你"), TEXT("肏你妈"),
			TEXT("草泥马"), TEXT("曹尼玛"), TEXT("日你妈"), TEXT("干你娘"), TEXT("干你妈"), TEXT("淦你娘"), TEXT("淦你妈"),
			TEXT("妈的"), TEXT("他妈"), TEXT("你妈的"), TEXT("尼玛"), TEXT("妈卖批"), TEXT("妈批"),
			TEXT("你妈死了"), TEXT("全家死光"), TEXT("死全家"), TEXT("死妈"), TEXT("死爹"), TEXT("不得好死"), TEXT("暴毙"),
			TEXT("去死"), TEXT("滚蛋"), TEXT("滚粗"), TEXT("废物"), TEXT("人渣"), TEXT("败类"),
			TEXT("杂种"), TEXT("狗杂种"), TEXT("野种"), TEXT("杂碎"), TEXT("狗娘养"), TEXT("狗日的"), TEXT("狗日"), TEXT("狗东西"),
			TEXT("王八蛋"), TEXT("王八羔子"), TEXT("龟孙子"), TEXT("畜生"), TEXT("衣冠禽兽"), TEXT("死变态"),
			TEXT("鸡巴"), TEXT("鸡吧"), TEXT("傻屌"), TEXT("屌丝"), TEXT("老子日"),
			TEXT("肉棒"), TEXT("阴茎"), TEXT("阴道"), TEXT("阴蒂"), TEXT("龟头"),
			TEXT("肛交"), TEXT("口交"), TEXT("群交"), TEXT("乱伦"), TEXT("强奸"), TEXT("轮奸"), TEXT("迷奸"),
			TEXT("卖淫"), TEXT("嫖娼"), TEXT("援交"), TEXT("约炮"), TEXT("一夜情"), TEXT("裸聊"),
			TEXT("色情"), TEXT("黄片"), TEXT("毛片"), TEXT("成人片"), TEXT("无码"),

			// --- Commercial RMT, Cheat/Hack, Scam, Gambling & Contraband Ads (65+) ---
			TEXT("外挂"), TEXT("开挂"), TEXT("透视挂"), TEXT("自瞄挂"), TEXT("自瞄"), TEXT("锁头挂"), TEXT("无后座挂"), TEXT("加速挂"),
			TEXT("外挂群"), TEXT("辅助群"), TEXT("卖挂"), TEXT("稳大号"), TEXT("防封号"), TEXT("过检测"), TEXT("内存挂"), TEXT("脚本挂"),
			TEXT("代练"), TEXT("低价代练"), TEXT("刷钻"), TEXT("刷金币"), TEXT("刷点券"), TEXT("刷元宝"),
			TEXT("黑卡充值"), TEXT("低价充值"), TEXT("折扣充值"), TEXT("首充号"), TEXT("买号"), TEXT("卖号"), TEXT("收号"), TEXT("盗号"),
			TEXT("加微信"), TEXT("加vx"), TEXT("加v信"), TEXT("加威信"), TEXT("加qq"), TEXT("加q群"), TEXT("加扣扣"), TEXT("私聊加v"),
			TEXT("免费领皮肤"), TEXT("中奖领取"), TEXT("兼职刷单"), TEXT("日结工资"), TEXT("足不出户日赚"), TEXT("杀猪盘"), TEXT("电诈"),
			TEXT("博彩"), TEXT("赌博"), TEXT("网赌"), TEXT("百家乐"), TEXT("六合彩"), TEXT("时时彩"), TEXT("幸运飞艇"), TEXT("北京赛车"),
			TEXT("皇冠体育"), TEXT("亚博体育"), TEXT("澳门赌场"), TEXT("在线荷官"), TEXT("性感荷官"), TEXT("在线发牌"),
			TEXT("冰毒"), TEXT("海洛因"), TEXT("大麻交易"), TEXT("摇头丸"), TEXT("迷魂药"), TEXT("代开发票"), TEXT("假证办理"), TEXT("枪支弹药"), TEXT("法轮功"), TEXT("邪教")
		};
		return BuiltInWords;
	}

	const TArray<FString>& GetBuiltInAllowlistWords()
	{
		static const TArray<FString> BuiltInAllowlist = {
			TEXT("class"), TEXT("classic"), TEXT("classical"), TEXT("classify"), TEXT("classroom"), TEXT("classmate"),
			TEXT("assassin"), TEXT("assassinate"), TEXT("assassination"),
			TEXT("pass"), TEXT("passage"), TEXT("passenger"), TEXT("passion"), TEXT("passive"), TEXT("passport"), TEXT("password"),
			TEXT("grass"), TEXT("grassland"), TEXT("glass"), TEXT("glasses"),
			TEXT("mass"), TEXT("massive"), TEXT("bass"), TEXT("brass"), TEXT("compass"), TEXT("bypass"), TEXT("surpass"),
			TEXT("trespass"), TEXT("embassy"), TEXT("ambassador"), TEXT("cassette"), TEXT("chassis"), TEXT("harass"), TEXT("cuirass"),
			TEXT("assault"), TEXT("assemble"), TEXT("assembly"), TEXT("assert"), TEXT("assess"), TEXT("asset"),
			TEXT("assign"), TEXT("assist"), TEXT("assistant"), TEXT("associate"), TEXT("assume"), TEXT("assure"),
			TEXT("document"), TEXT("documentation"), TEXT("circumstance"), TEXT("cumulative"), TEXT("accumulate"),
			TEXT("button"), TEXT("analysis"), TEXT("analytic"), TEXT("analytics"), TEXT("analyze"),
			TEXT("canal"), TEXT("banal"), TEXT("arsenal"),
			TEXT("title"), TEXT("subtitle"), TEXT("entitle"),
			TEXT("scrap"), TEXT("scrape"), TEXT("scraper"), TEXT("scunthorpe"),
			TEXT("cockpit"), TEXT("peacock"), TEXT("cockroach"), TEXT("cocktail"), TEXT("cocktails"), TEXT("hancock"), TEXT("shuttlecock"),
			TEXT("dickens"), TEXT("prickly"), TEXT("therapist"), TEXT("grape"), TEXT("grapefruit"), TEXT("shiitake"), TEXT("specialist"),
			// Cooker culinary, kitchen & everyday Scunthorpe-safe allowlist
			TEXT("spice"), TEXT("spicy"), TEXT("spices"), TEXT("spiced"), TEXT("spiciness"), TEXT("allspice"), TEXT("fivespice"),
			TEXT("saltwater"), TEXT("freshwater"), TEXT("seawater"), TEXT("sweetwater"), TEXT("dishwater"), TEXT("hotwater"), TEXT("rainwater"), TEXT("wastewater"),
			TEXT("watermelon"), TEXT("watercress"),
			TEXT("suspicious"), TEXT("auspicious"), TEXT("conspicuous"), TEXT("despicable"), TEXT("perspicacious"),
			TEXT("trustful"), TEXT("boastful"), TEXT("wistful"), TEXT("zestful"), TEXT("mistful"),
			TEXT("nightwatch"), TEXT("stopwatch"), TEXT("wristwatch"), TEXT("overwatch"), TEXT("outwatch"), TEXT("baywatch"),
			TEXT("cook"), TEXT("cooker"), TEXT("cooking"), TEXT("cooked"), TEXT("cooks"), TEXT("cookbook"), TEXT("cookware"),
			TEXT("good"), TEXT("goods"), TEXT("goodbye"), TEXT("book"), TEXT("books"), TEXT("booking"),
			TEXT("food"), TEXT("foods"), TEXT("seafood"), TEXT("coffee"),
			TEXT("butter"), TEXT("buttermilk"), TEXT("butterscotch"),
			TEXT("pepper"), TEXT("peppercorn"), TEXT("peppermint"), TEXT("pepperoni"),
			TEXT("noodle"), TEXT("noodles"),
			TEXT("snigger"), TEXT("sniggers"), TEXT("sniggering"),
			TEXT("basement"), TEXT("trimming"), TEXT("master"), TEXT("drape"), TEXT("trapeze"),
			TEXT("kitchen"), TEXT("recipe"), TEXT("ingredient"), TEXT("ingredients"), TEXT("seasoning"),
			TEXT("saucepan"), TEXT("skillet"), TEXT("spatula"), TEXT("dessert"), TEXT("appetizer"), TEXT("beverage")
		};
		return BuiltInAllowlist;
	}

	bool IsUnambiguousCompoundProfanityStem(const FString& Key)
	{
		static const TSet<FString> CompoundStems = {
			TEXT("fuck"), TEXT("fvck"), TEXT("phuck"), TEXT("fuxk"), TEXT("fucker"), TEXT("fucking"),
			TEXT("motherfucker"), TEXT("motherfucking"),
			TEXT("shit"), TEXT("bullshit"), TEXT("dipshit"), TEXT("horseshit"), TEXT("shitty"), TEXT("shithead"),
			TEXT("bitch"), TEXT("bitches"), TEXT("sonofabitch"), TEXT("bastard"),
			TEXT("asshole"), TEXT("arsehole"), TEXT("asshat"), TEXT("dumbass"), TEXT("jackass"), TEXT("fatass"),
			TEXT("dickhead"), TEXT("suckmydick"), TEXT("cocksucker"),
			TEXT("pussy"), TEXT("whore"), TEXT("slut"), TEXT("prostitute"),
			TEXT("blowjob"), TEXT("handjob"), TEXT("rimjob"), TEXT("cumshot"), TEXT("creampie"),
			TEXT("deepthroat"), TEXT("gangbang"), TEXT("masturbate"), TEXT("orgasm"),
			TEXT("pornhub"), TEXT("xvideos"), TEXT("xnxx"), TEXT("onlyfans"), TEXT("hentai"), TEXT("dildo"), TEXT("porn"),
			TEXT("nigger"), TEXT("nigga"), TEXT("faggot"), TEXT("retard"), TEXT("retarded"), TEXT("wetback"),
			TEXT("killyourself"), TEXT("killurself"),
			TEXT("shabi"), TEXT("caonima"), TEXT("nimasile"), TEXT("malegobi"),
			TEXT("jianren"), TEXT("naocan"), TEXT("zhizhang")
		};
		return CompoundStems.Contains(Key);
	}

	FString ResolvePluginBaseDirectory()
	{
		if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("MultiNetArch")))
		{
			return Plugin->GetBaseDir();
		}
		return FPaths::Combine(FPaths::ProjectPluginsDir(), TEXT("MultiNetArch"));
	}

	FString ResolveBundledLexiconFilePathWithBase(const FString& PluginBaseDir)
	{
		static const TCHAR* RelBundled = TEXT("Resources/Lexicons/MNA_SensitiveLexicon_CN_EN.txt");
		IFileManager& FileManager = IFileManager::Get();

		const FString DirectPluginPath = FPaths::Combine(PluginBaseDir, RelBundled);
		const FString FullPluginPath = FPaths::ConvertRelativePathToFull(DirectPluginPath);
		if (FileManager.FileExists(*FullPluginPath)) return FullPluginPath;
		if (FileManager.FileExists(*DirectPluginPath)) return DirectPluginPath;

		const FString DirectProjPluginPath = FPaths::Combine(FPaths::ProjectPluginsDir(), TEXT("MultiNetArch"), RelBundled);
		const FString FullProjPluginPath = FPaths::ConvertRelativePathToFull(DirectProjPluginPath);
		if (FileManager.FileExists(*FullProjPluginPath)) return FullProjPluginPath;
		if (FileManager.FileExists(*DirectProjPluginPath)) return DirectProjPluginPath;

		return FullPluginPath;
	}

	bool CanonicalizeDirectoryPath(const FString& InDir, FString& OutNormalizedDir)
	{
		if (InDir.IsEmpty()) return false;
		OutNormalizedDir = FPaths::ConvertRelativePathToFull(InDir);
		FPaths::NormalizeDirectoryName(OutNormalizedDir);
		FPaths::RemoveDuplicateSlashes(OutNormalizedDir);
		return FPaths::CollapseRelativeDirectories(OutNormalizedDir) && !OutNormalizedDir.Contains(TEXT(".."));
	}

	bool NormalizeCandidateLexiconPath(const FString& CandidatePath, FString& OutCanonicalFullPath)
	{
		OutCanonicalFullPath.Reset();
		if (CandidatePath.IsEmpty()) return false;
		if (CandidatePath.StartsWith(TEXT("\\\\?\\")) || CandidatePath.StartsWith(TEXT("\\\\.\\"))) return false;

		FString Normalized = FPaths::ConvertRelativePathToFull(CandidatePath);
		FPaths::NormalizeFilename(Normalized);
		FPaths::RemoveDuplicateSlashes(Normalized);
		if (!FPaths::CollapseRelativeDirectories(Normalized) || Normalized.Contains(TEXT(".."))) return false;

		OutCanonicalFullPath = MoveTemp(Normalized);
		return true;
	}

	bool IsPathUnderDirectoryRoot(const FString& CanonicalFullPath, const FString& RootDir)
	{
		FString NormalizedRoot;
		if (!CanonicalizeDirectoryPath(RootDir, NormalizedRoot)) return false;
		return FPaths::IsUnderDirectory(CanonicalFullPath, NormalizedRoot);
	}

	bool IsPathUnderAllowedLexiconRoots(const FString& CandidatePath, const FString& PluginBaseDir, FString& OutCanonicalFullPath)
	{
		if (!NormalizeCandidateLexiconPath(CandidatePath, OutCanonicalFullPath)) return false;

		if (IsPathUnderDirectoryRoot(OutCanonicalFullPath, FPaths::ProjectDir()) ||
			IsPathUnderDirectoryRoot(OutCanonicalFullPath, FPaths::ProjectSavedDir()) ||
			IsPathUnderDirectoryRoot(OutCanonicalFullPath, PluginBaseDir))
		{
			return true;
		}
		OutCanonicalFullPath.Reset();
		return false;
	}

	FString ResolveExternalLexiconFilePath(const FString& InPath, const FString& PluginBaseDir, bool bLogWarnings)
	{
		const FString TrimmedPath = InPath.TrimStartAndEnd();
		if (TrimmedPath.IsEmpty()) return FString();

		if (TrimmedPath.StartsWith(TEXT("\\\\?\\")) || TrimmedPath.StartsWith(TEXT("\\\\.\\")))
		{
			if (bLogWarnings)
			{
				UE_LOG(LogMNA, Warning, TEXT("[MNA Moderation] Rejected external lexicon device/UNC path: %s"), *TrimmedPath);
			}
			return FString();
		}

		IFileManager& FileManager = IFileManager::Get();

		if (!FPaths::IsRelative(TrimmedPath))
		{
			FString SafeAbsolute;
			if (!IsPathUnderAllowedLexiconRoots(TrimmedPath, PluginBaseDir, SafeAbsolute))
			{
				if (bLogWarnings)
				{
					UE_LOG(LogMNA, Warning,
						TEXT("[MNA Moderation] Rejected external lexicon path outside project/plugin directories: %s"),
						*TrimmedPath);
				}
				return FString();
			}
			return SafeAbsolute;
		}

		// Project directory takes priority for relative paths, followed by plugin base directory (UFS-compatible).
		// Each root-relative join must stay strictly inside its own root so "../" cannot pivot out of PluginBaseDir.
		// Also accept UE engine-relative paths (e.g. FPaths::ProjectSavedDir()/...) only when they resolve inside allowed roots.
		const FString ProjectPluginRoot = FPaths::Combine(FPaths::ProjectPluginsDir(), TEXT("MultiNetArch"));
		struct FScopedCandidate
		{
			FString RawPath;
			FString RequiredRoot;
		};
		const FScopedCandidate Candidates[] = {
			{ FPaths::Combine(FPaths::ProjectDir(), TrimmedPath), FPaths::ProjectDir() },
			{ FPaths::Combine(PluginBaseDir, TrimmedPath), PluginBaseDir },
			{ FPaths::Combine(ProjectPluginRoot, TrimmedPath), ProjectPluginRoot },
			{ TrimmedPath, FString() }
		};

		FString FirstAllowedFallback;
		for (const FScopedCandidate& Cand : Candidates)
		{
			FString SafeCand;
			const bool bAllowed = Cand.RequiredRoot.IsEmpty()
				? IsPathUnderAllowedLexiconRoots(Cand.RawPath, PluginBaseDir, SafeCand)
				: (NormalizeCandidateLexiconPath(Cand.RawPath, SafeCand) && IsPathUnderDirectoryRoot(SafeCand, Cand.RequiredRoot));
			if (!bAllowed) continue;

			if (FirstAllowedFallback.IsEmpty()) FirstAllowedFallback = SafeCand;
			if (FileManager.FileExists(*SafeCand)) return SafeCand;
			if (FileManager.FileExists(*Cand.RawPath)) return Cand.RawPath;
		}

		if (FirstAllowedFallback.IsEmpty() && bLogWarnings)
		{
			UE_LOG(LogMNA, Warning,
				TEXT("[MNA Moderation] Rejected external lexicon relative path traversal outside project/plugin directories: %s"),
				*TrimmedPath);
		}
		return FirstAllowedFallback;
	}

	void AppendFileMetadataToSignature(FString& OutSig, const FString& FilePath)
	{
		if (FilePath.IsEmpty())
		{
			OutSig.Append(TEXT("0:|0|-1|"));
			return;
		}
		IFileManager& FileManager = IFileManager::Get();
		const bool bExists = FileManager.FileExists(*FilePath);
		const int64 ModTicks = bExists ? FileManager.GetTimeStamp(*FilePath).GetTicks() : 0;
		const int64 SizeBytes = bExists ? FileManager.FileSize(*FilePath) : -1;
		OutSig.Appendf(TEXT("%d:%s|%lld|%lld|"), FilePath.Len(), *FilePath, static_cast<long long>(ModTicks), static_cast<long long>(SizeBytes));
	}

	FString ComputeLexiconSignatureKey(const FMNA_FeatureConfig& Config, const FString& PluginBaseDir)
	{
		FString Sig;
		Sig.Reserve(256 + Config.BlockedProfanityWords.Num() * 16 + Config.AllowlistedWords.Num() * 16);
		Sig.Append(Config.bEnableBuiltInSensitiveLexicon ? TEXT("B1|") : TEXT("B0|"));

		if (Config.bEnableBuiltInSensitiveLexicon)
		{
			AppendFileMetadataToSignature(Sig, ResolveBundledLexiconFilePathWithBase(PluginBaseDir));
		}
		else
		{
			AppendFileMetadataToSignature(Sig, FString());
		}

		const FString ResolvedExtPath = ResolveExternalLexiconFilePath(Config.ExternalSensitiveLexiconPath, PluginBaseDir, false);
		AppendFileMetadataToSignature(Sig, ResolvedExtPath);

		Sig.Appendf(TEXT("W%d|"), Config.BlockedProfanityWords.Num());
		for (const FString& Word : Config.BlockedProfanityWords)
		{
			Sig.Appendf(TEXT("%d:%s|"), Word.Len(), *Word);
		}

		Sig.Appendf(TEXT("A%d|"), Config.AllowlistedWords.Num());
		for (const FString& Allow : Config.AllowlistedWords)
		{
			Sig.Appendf(TEXT("%d:%s|"), Allow.Len(), *Allow);
		}
		return Sig;
	}

	void BuildAutomatonFromConfig(const FMNA_FeatureConfig& Config, const FString& PluginBaseDir, FCachedLexiconBundle& OutBundle)
	{
		OutBundle.SensitiveAutomaton.Reset();
		OutBundle.AllowlistAutomaton.Reset();

		TSet<FString> AddedNormalizedPatterns;
		auto AddSensitiveWordEntry = [&](const FString& Word, bool bFromBuiltIn)
		{
			TArray<uint32> Codepoints;
			ExtractPatternCodepoints(Word, Codepoints);
			if (Codepoints.Num() == 0) return;

			FString Key;
			Key.Reserve(Codepoints.Num() * 2);
			bool bPureAscii = true;
			for (uint32 Cp : Codepoints)
			{
				if (Cp > 0x7Fu) bPureAscii = false;
				AppendCodepoint(Key, Cp);
			}

			if (AddedNormalizedPatterns.Contains(Key)) return;
			AddedNormalizedPatterns.Add(Key);

			// Only unambiguous built-in compound profanity stems match inside larger ASCII tokens;
			// short/ambiguous stems (spic/twat/stfu/cock/etc.) and all external lexicon ASCII entries
			// enforce strict ASCII letter word boundaries to protect Cooker culinary & everyday words.
			const bool bRequireWordBoundary = bPureAscii && (!bFromBuiltIn || !IsUnambiguousCompoundProfanityStem(Key));
			const bool bNoCrossSpaceShort = bPureAscii && (bFromBuiltIn ? (Codepoints.Num() <= 2) : (Codepoints.Num() <= 3));
			OutBundle.SensitiveAutomaton.AddPattern(Codepoints, bRequireWordBoundary, bNoCrossSpaceShort);
		};

		TSet<FString> LoadedLexiconFiles;
		auto LoadWordsFromLexiconFile = [&](const FString& FilePath, bool bIsBundled)
		{
			if (FilePath.IsEmpty()) return;

			IFileManager& FileManager = IFileManager::Get();
			if (!FileManager.FileExists(*FilePath))
			{
				UE_LOG(LogMNA, Warning,
					TEXT("[MNA Moderation] Sensitive lexicon file not found (%s): %s"),
					bIsBundled ? TEXT("Bundled") : TEXT("External"),
					*FilePath);
				return;
			}

			FString CanonicalPath = FPaths::ConvertRelativePathToFull(FilePath);
			FPaths::NormalizeFilename(CanonicalPath);
			CanonicalPath.ToLowerInline();
			if (LoadedLexiconFiles.Contains(CanonicalPath)) return;
			LoadedLexiconFiles.Add(CanonicalPath);

			TArray<FString> ExternalLines;
			if (!FFileHelper::LoadFileToStringArray(ExternalLines, *FilePath))
			{
				UE_LOG(LogMNA, Error,
					TEXT("[MNA Moderation] Failed to read sensitive lexicon file (%s): %s"),
					bIsBundled ? TEXT("Bundled") : TEXT("External"),
					*FilePath);
				return;
			}

			for (const FString& Line : ExternalLines)
			{
				const FString TrimmedLine = Line.TrimStartAndEnd();
				if (TrimmedLine.IsEmpty() || TrimmedLine.StartsWith(TEXT("#")) || TrimmedLine.StartsWith(TEXT("//"))) continue;
				AddSensitiveWordEntry(TrimmedLine, false);
			}
		};

		if (Config.bEnableBuiltInSensitiveLexicon)
		{
			for (const FString& BuiltIn : GetBuiltInSensitiveWords())
			{
				AddSensitiveWordEntry(BuiltIn, true);
			}
			LoadWordsFromLexiconFile(ResolveBundledLexiconFilePathWithBase(PluginBaseDir), true);
		}

		for (const FString& CustomWord : Config.BlockedProfanityWords)
		{
			AddSensitiveWordEntry(CustomWord, false);
		}

		const FString ResolvedExtPath = ResolveExternalLexiconFilePath(Config.ExternalSensitiveLexiconPath, PluginBaseDir, true);
		if (!ResolvedExtPath.IsEmpty())
		{
			LoadWordsFromLexiconFile(ResolvedExtPath, false);
		}

		TSet<FString> AddedAllowPatterns;
		auto AddAllowWordEntry = [&](const FString& AllowWord)
		{
			TArray<uint32> Codepoints;
			ExtractPatternCodepoints(AllowWord, Codepoints);
			if (Codepoints.Num() == 0) return;

			FString Key;
			for (uint32 Cp : Codepoints)
			{
				AppendCodepoint(Key, Cp);
			}
			if (AddedAllowPatterns.Contains(Key)) return;
			AddedAllowPatterns.Add(Key);
			OutBundle.AllowlistAutomaton.AddPattern(Codepoints, false, false);
		};

		for (const FString& DefaultAllow : GetBuiltInAllowlistWords())
		{
			AddAllowWordEntry(DefaultAllow);
		}
		for (const FString& CustomAllow : Config.AllowlistedWords)
		{
			AddAllowWordEntry(CustomAllow);
		}

		OutBundle.SensitiveAutomaton.FinalizeFailureLinks();
		OutBundle.AllowlistAutomaton.FinalizeFailureLinks();
	}

	TSharedPtr<const FCachedLexiconBundle, ESPMode::ThreadSafe> GetOrBuildLexiconBundle(
		const FMNA_FeatureConfig& Config,
		const FString& PluginBaseDir)
	{
		const FString SigKey = ComputeLexiconSignatureKey(Config, PluginBaseDir);
		uint32 TargetEpoch = 0;

		{
			FScopeLock Lock(&GLexiconMutex);
			TargetEpoch = GLexiconReloadEpoch;
			for (int32 i = 0; i < GLexiconLruCache.Num(); ++i)
			{
				if (GLexiconLruCache[i].ReloadEpoch == TargetEpoch && GLexiconLruCache[i].SignatureKey == SigKey)
				{
					TSharedPtr<const FCachedLexiconBundle, ESPMode::ThreadSafe> Hit = GLexiconLruCache[i].Bundle;
					if (i > 0)
					{
						FLexiconCacheEntry Moved = MoveTemp(GLexiconLruCache[i]);
						GLexiconLruCache.RemoveAt(i);
						GLexiconLruCache.Insert(MoveTemp(Moved), 0);
					}
					return Hit;
				}
			}
		}

		// Compile automaton outside the mutex so concurrent readers and other PIE configs are never blocked
		TSharedRef<FCachedLexiconBundle, ESPMode::ThreadSafe> NewBundle = MakeShared<FCachedLexiconBundle, ESPMode::ThreadSafe>();
		BuildAutomatonFromConfig(Config, PluginBaseDir, *NewBundle);
		NewBundle->SignatureKey = SigKey;
		NewBundle->ReloadEpoch = TargetEpoch;

		{
			FScopeLock Lock(&GLexiconMutex);
			if (TargetEpoch == GLexiconReloadEpoch)
			{
				for (int32 i = 0; i < GLexiconLruCache.Num(); ++i)
				{
					if (GLexiconLruCache[i].ReloadEpoch == TargetEpoch && GLexiconLruCache[i].SignatureKey == SigKey)
					{
						return GLexiconLruCache[i].Bundle;
					}
				}

				FLexiconCacheEntry Entry;
				Entry.SignatureKey = SigKey;
				Entry.ReloadEpoch = TargetEpoch;
				Entry.Bundle = NewBundle;
				GLexiconLruCache.Insert(MoveTemp(Entry), 0);
				if (GLexiconLruCache.Num() > MaxLexiconLruEntries)
				{
					GLexiconLruCache.SetNum(MaxLexiconLruEntries);
				}
			}
		}

		return NewBundle;
	}

	void CollectAllowlistedSpans(
		const TArray<FRawDecodedCodepoint>& Decoded,
		const FAhoCorasickAutomaton& AllowAutomaton,
		TArray<FTextSpan>& OutAllowSpans)
	{
		OutAllowSpans.Reset();
		if (!AllowAutomaton.HasPatterns() || Decoded.Num() == 0) return;

		// Match allowlisted words on contiguous alphanumeric/CJK runs (never across spaces)
		int32 State = 0;
		for (int32 i = 0; i < Decoded.Num(); ++i)
		{
			const uint32 Cp = Decoded[i].FoldedCodepoint;
			if (!IsAsciiAlnum(Cp) && !IsCjkIdeograph(Cp))
			{
				State = 0;
				continue;
			}

			State = AllowAutomaton.StepState(State, Cp);
			AllowAutomaton.VisitMatchesAtState(State, [&](const FAhoPatternMeta& Meta)
			{
				const int32 StartTokenIdx = i - Meta.NormalizedLength + 1;
				if (StartTokenIdx >= 0)
				{
					FTextSpan Span;
					Span.Start = Decoded[StartTokenIdx].RawStart;
					Span.End = Decoded[i].RawEnd;
					OutAllowSpans.Add(Span);
				}
			});
		}
	}

	int32 CountVisibleNonSpaceInDecodedRange(
		const TArray<FRawDecodedCodepoint>& Decoded,
		int32 StartDecoded,
		int32 EndDecoded)
	{
		int32 VisibleCount = 0;
		for (int32 idx = StartDecoded; idx <= EndDecoded; ++idx)
		{
			const FRawDecodedCodepoint& Tok = Decoded[idx];
			if (Tok.bMalformedSurrogate) continue;
			if (IsZeroWidthOrInvisibleFormatChar(Tok.Codepoint)) continue;
			if (IsWhitespaceCodepoint(Tok.FoldedCodepoint)) continue;
			++VisibleCount;
		}
		return VisibleCount;
	}

	void ScanNormalizedSlots(
		const TArray<FRawDecodedCodepoint>& Decoded,
		const TArray<FNormalizedCharSlot>& NormSlots,
		const FAhoCorasickAutomaton& SensitiveAutomaton,
		const TArray<FTextSpan>& AllowSpans,
		TArray<FTextSpan>& InOutRawHits)
	{
		if (NormSlots.Num() == 0 || !SensitiveAutomaton.HasPatterns()) return;

		int32 State = 0;
		for (int32 i = 0; i < NormSlots.Num(); ++i)
		{
			State = SensitiveAutomaton.StepState(State, NormSlots[i].Codepoint);
			SensitiveAutomaton.VisitMatchesAtState(State, [&](const FAhoPatternMeta& Meta)
			{
				const int32 StartNorm = i - Meta.NormalizedLength + 1;
				if (StartNorm < 0) return;

				const int32 RawStart = NormSlots[StartNorm].RawStart;
				const int32 RawEnd = NormSlots[i].RawEnd;
				const int32 StartDecoded = NormSlots[StartNorm].DecodedStart;
				const int32 EndDecoded = NormSlots[i].DecodedEnd;
				if (RawEnd <= RawStart) return;

				// Measure span stretch exclusively by visible non-whitespace codepoints so zero-width stuffing cannot bypass
				const int32 VisibleSpanCount = CountVisibleNonSpaceInDecodedRange(Decoded, StartDecoded, EndDecoded);
				if (VisibleSpanCount > (Meta.NormalizedLength * 6 + 4)) return;

				if (Meta.bRequireAsciiWordBoundary)
				{
					int32 PrevIdx = StartDecoded - 1;
					while (PrevIdx >= 0 && IsZeroWidthOrInvisibleFormatChar(Decoded[PrevIdx].Codepoint)) --PrevIdx;
					if (PrevIdx >= 0)
					{
						const uint32 PrevCp = Decoded[PrevIdx].FoldedCodepoint;
						if (Meta.bHasAsciiDigit ? IsAsciiAlnum(PrevCp) : IsAsciiAlpha(PrevCp)) return;
					}

					int32 NextIdx = EndDecoded + 1;
					while (NextIdx < Decoded.Num() && IsZeroWidthOrInvisibleFormatChar(Decoded[NextIdx].Codepoint)) ++NextIdx;
					if (NextIdx < Decoded.Num())
					{
						const uint32 NextCp = Decoded[NextIdx].FoldedCodepoint;
						if (Meta.bHasAsciiDigit ? IsAsciiAlnum(NextCp) : IsAsciiAlpha(NextCp)) return;
					}
				}

				if (Meta.bDisallowCrossSpaceForShortAcronym)
				{
					for (int32 d = StartDecoded; d <= EndDecoded; ++d)
					{
						if (IsWhitespaceCodepoint(Decoded[d].FoldedCodepoint)) return;
					}
				}

				for (const FTextSpan& Allow : AllowSpans)
				{
					if (RawStart >= Allow.Start && RawEnd <= Allow.End) return;
				}

				InOutRawHits.Add({ RawStart, RawEnd });
			});
		}
	}

	void FindSensitiveMatchSpans(
		const FString& RawText,
		const FMNA_FeatureConfig& Config,
		TArray<FTextSpan>& OutMergedSpans)
	{
		OutMergedSpans.Reset();
		if (RawText.IsEmpty()) return;

		TArray<FRawDecodedCodepoint> Decoded;
		DecodeAllCodepoints(RawText, Decoded);
		if (Decoded.Num() == 0) return;

		const TSharedPtr<const FCachedLexiconBundle, ESPMode::ThreadSafe> Bundle =
			GetOrBuildLexiconBundle(Config, ResolvePluginBaseDirectory());
		if (!Bundle.IsValid() || !Bundle->SensitiveAutomaton.HasPatterns()) return;

		// Lock-free matching on immutable bundle snapshot
		TArray<FTextSpan> AllowSpans;
		CollectAllowlistedSpans(Decoded, Bundle->AllowlistAutomaton, AllowSpans);

		TArray<FTextSpan> RawHits;

		// Channel 1: Direct normalized channel (no Leet substitution) - accurately hits digit-bearing rules like 1m1j / 2g1c
		TArray<FNormalizedCharSlot> RawSlots;
		BuildNormalizedSlots(Decoded, RawSlots, ELeetFoldMode::None);
		ScanNormalizedSlots(Decoded, RawSlots, Bundle->SensitiveAutomaton, AllowSpans, RawHits);

		// Channel 2: Cluster-aware Leet channel ('1' -> 'i', '!' -> 'i', '|' -> 'l')
		bool bHasDigitOneInAlphaCluster = false;
		TArray<FNormalizedCharSlot> LeetISlots;
		BuildNormalizedSlots(Decoded, LeetISlots, ELeetFoldMode::LeetOneAsI, &bHasDigitOneInAlphaCluster);
		ScanNormalizedSlots(Decoded, LeetISlots, Bundle->SensitiveAutomaton, AllowSpans, RawHits);

		// Dedup stretching passes on Channel 2 (catches fuuck, 傻傻逼, shiiit, asssshole, asshoooole, $h1117)
		TArray<FNormalizedCharSlot> DedupSlots;
		if (BuildDeduplicatedSlots(LeetISlots, DedupSlots, ERepeatCollapseMode::CollapseAllTo1))
		{
			ScanNormalizedSlots(Decoded, DedupSlots, Bundle->SensitiveAutomaton, AllowSpans, RawHits);
		}
		if (BuildDeduplicatedSlots(LeetISlots, DedupSlots, ERepeatCollapseMode::CollapseRuns3PlusTo1))
		{
			ScanNormalizedSlots(Decoded, DedupSlots, Bundle->SensitiveAutomaton, AllowSpans, RawHits);
		}
		if (BuildDeduplicatedSlots(LeetISlots, DedupSlots, ERepeatCollapseMode::CollapseRuns3PlusTo2))
		{
			ScanNormalizedSlots(Decoded, DedupSlots, Bundle->SensitiveAutomaton, AllowSpans, RawHits);
		}

		// Channel 3: Alternate Leet channel ('1' -> 'l') only when '1' appears in an alpha/leet cluster (e.g. a$$h013, s1ut)
		if (bHasDigitOneInAlphaCluster)
		{
			TArray<FNormalizedCharSlot> LeetLSlots;
			BuildNormalizedSlots(Decoded, LeetLSlots, ELeetFoldMode::LeetOneAsL);
			ScanNormalizedSlots(Decoded, LeetLSlots, Bundle->SensitiveAutomaton, AllowSpans, RawHits);

			if (BuildDeduplicatedSlots(LeetLSlots, DedupSlots, ERepeatCollapseMode::CollapseAllTo1))
			{
				ScanNormalizedSlots(Decoded, DedupSlots, Bundle->SensitiveAutomaton, AllowSpans, RawHits);
			}
			if (BuildDeduplicatedSlots(LeetLSlots, DedupSlots, ERepeatCollapseMode::CollapseRuns3PlusTo1))
			{
				ScanNormalizedSlots(Decoded, DedupSlots, Bundle->SensitiveAutomaton, AllowSpans, RawHits);
			}
			if (BuildDeduplicatedSlots(LeetLSlots, DedupSlots, ERepeatCollapseMode::CollapseRuns3PlusTo2))
			{
				ScanNormalizedSlots(Decoded, DedupSlots, Bundle->SensitiveAutomaton, AllowSpans, RawHits);
			}
		}

		if (RawHits.Num() == 0) return;

		Algo::Sort(RawHits, [](const FTextSpan& A, const FTextSpan& B)
		{
			if (A.Start != B.Start) return A.Start < B.Start;
			return A.End > B.End;
		});

		FTextSpan Current = RawHits[0];
		for (int32 i = 1; i < RawHits.Num(); ++i)
		{
			if (RawHits[i].Start < Current.End)
			{
				Current.End = FMath::Max(Current.End, RawHits[i].End);
			}
			else
			{
				OutMergedSpans.Add(Current);
				Current = RawHits[i];
			}
		}
		OutMergedSpans.Add(Current);
	}

	const TSet<FString>& GetHighConfidenceTlds()
	{
		static const TSet<FString> HighTlds = {
			TEXT("com"), TEXT("cn"), TEXT("net"), TEXT("org"), TEXT("io"),
			TEXT("xyz"), TEXT("cc"), TEXT("vip"), TEXT("info"), TEXT("co"),
			TEXT("icu"), TEXT("jp"), TEXT("kr"), TEXT("ru"), TEXT("uk"),
			TEXT("gov"), TEXT("edu"), TEXT("hk"), TEXT("tw"), TEXT("app"),
			TEXT("dev"), TEXT("club"), TEXT("shop"), TEXT("site"), TEXT("online"),
			TEXT("ltd"), TEXT("ai"), TEXT("pro"), TEXT("biz"), TEXT("ly")
		};
		return HighTlds;
	}

	const TSet<FString>& GetSpacedObfuscationTlds()
	{
		static const TSet<FString> SpacedTlds = {
			TEXT("com"), TEXT("cn"), TEXT("net"), TEXT("org"), TEXT("io"),
			TEXT("xyz"), TEXT("cc"), TEXT("vip"), TEXT("info"), TEXT("icu"),
			TEXT("gov"), TEXT("edu"), TEXT("ai"), TEXT("pro"), TEXT("ly")
		};
		return SpacedTlds;
	}

	const TSet<FString>& GetAmbiguousTlds()
	{
		static const TSet<FString> AmbiguousTlds = {
			TEXT("gg"), TEXT("me"), TEXT("tv"), TEXT("top"), TEXT("be"), TEXT("gl")
		};
		return AmbiguousTlds;
	}

	bool IsKnownPlatformDomainPair(const FString& Label, const FString& Tld)
	{
		if (Tld == TEXT("gg"))
		{
			return Label == TEXT("discord") || Label == TEXT("op") || Label == TEXT("u") ||
				Label == TEXT("blitz") || Label == TEXT("tracker") || Label == TEXT("roblox");
		}
		if (Tld == TEXT("me"))
		{
			return Label == TEXT("t") || Label == TEXT("tg") || Label == TEXT("wa") ||
				Label == TEXT("fb") || Label == TEXT("m") || Label == TEXT("line") || Label == TEXT("paypal");
		}
		if (Tld == TEXT("tv"))
		{
			return Label == TEXT("twitch") || Label == TEXT("b23") || Label == TEXT("bilibili") ||
				Label == TEXT("douyu") || Label == TEXT("huya") || Label == TEXT("kick");
		}
		if (Tld == TEXT("be")) return Label == TEXT("youtu");
		if (Tld == TEXT("gl")) return Label == TEXT("goo");
		if (Tld == TEXT("ly")) return Label == TEXT("bit") || Label == TEXT("ow") || Label == TEXT("cutt");
		return false;
	}

	bool IsDotSeparatorCodepoint(uint32 RawCp, uint32 FoldedCp)
	{
		return FoldedCp == '.' || RawCp == 0x3002u /*。*/ || RawCp == 0xFF0Eu /*．*/ || RawCp == 0xFF61u /*｡*/;
	}

	bool IsChineseDianCodepoint(uint32 RawCp, uint32 FoldedCp)
	{
		return RawCp == 0x70B9u /*点*/ || RawCp == 0x9EDEu /*點*/ || FoldedCp == 0x70B9u;
	}

	bool IsWellKnownDnsIpv4(int32 O0, int32 O1, int32 O2, int32 O3)
	{
		return (O0 == 8 && O1 == 8 && ((O2 == 8 && O3 == 8) || (O2 == 4 && O3 == 4))) ||
			(O0 == 1 && ((O1 == 1 && O2 == 1 && O3 == 1) || (O1 == 0 && O2 == 0 && O3 == 1))) ||
			(O0 == 9 && O1 == 9 && O2 == 9 && O3 == 9);
	}

	bool DetectIpv4Address(const TArray<FRawDecodedCodepoint>& CleanDecoded)
	{
		for (int32 i = 0; i < CleanDecoded.Num(); ++i)
		{
			if (!IsAsciiDigit(CleanDecoded[i].FoldedCodepoint)) continue;
			if (i > 0 && (IsAsciiAlnum(CleanDecoded[i - 1].FoldedCodepoint) || CleanDecoded[i - 1].FoldedCodepoint == '.')) continue;

			int32 Cursor = i;
			bool bValidIpv4 = true;
			bool bHasObfuscatedDot = false;
			int32 Octets[4] = { 0, 0, 0, 0 };

			for (int32 Octet = 0; Octet < 4; ++Octet)
			{
				int32 Digits = 0;
				int32 Val = 0;
				while (Cursor < CleanDecoded.Num() && IsAsciiDigit(CleanDecoded[Cursor].FoldedCodepoint) && Digits < 4)
				{
					Val = Val * 10 + static_cast<int32>(CleanDecoded[Cursor].FoldedCodepoint - '0');
					++Digits;
					++Cursor;
				}
				if (Digits == 0 || Digits > 3 || Val > 255)
				{
					bValidIpv4 = false;
					break;
				}
				Octets[Octet] = Val;
				if (Octet < 3)
				{
					if (Cursor >= CleanDecoded.Num() || !IsDotSeparatorCodepoint(CleanDecoded[Cursor].Codepoint, CleanDecoded[Cursor].FoldedCodepoint))
					{
						bValidIpv4 = false;
						break;
					}
					if (CleanDecoded[Cursor].Codepoint != '.') bHasObfuscatedDot = true;
					++Cursor;
				}
			}

			if (!bValidIpv4) continue;
			if (Cursor < CleanDecoded.Num() && (IsAsciiAlnum(CleanDecoded[Cursor].FoldedCodepoint) || CleanDecoded[Cursor].FoldedCodepoint == '.')) continue;

			const bool bHasPortOrPath = (Cursor + 1 < CleanDecoded.Num()) &&
				((CleanDecoded[Cursor].FoldedCodepoint == ':' && IsAsciiDigit(CleanDecoded[Cursor + 1].FoldedCodepoint)) ||
				 (CleanDecoded[Cursor].FoldedCodepoint == '/' && !IsWhitespaceCodepoint(CleanDecoded[Cursor + 1].FoldedCodepoint)));

			// Exclude ordinary software version numbers (e.g. 5.9.0.1, 1.2.3.4, 0.1.0.2) unless port/path/obfuscation/routable IP signal exists
			const int32 MaxTrailingOctet = FMath::Max3(Octets[1], Octets[2], Octets[3]);
			if (!bHasPortOrPath && !bHasObfuscatedDot && !IsWellKnownDnsIpv4(Octets[0], Octets[1], Octets[2], Octets[3]))
			{
				if (Octets[0] == 0) continue;
				if (Octets[0] < 10 && MaxTrailingOctet < 100) continue;
			}
			return true;
		}
		return false;
	}

	int32 CountMaxRepeatedCharRun(const TArray<FRawDecodedCodepoint>& Decoded)
	{
		int32 MaxRun = 0;
		int32 CurRun = 0;
		uint32 PrevCp = 0;

		for (const FRawDecodedCodepoint& Tok : Decoded)
		{
			if (Tok.bMalformedSurrogate || IsZeroWidthOrInvisibleFormatChar(Tok.Codepoint)) continue;
			const uint32 Cp = Tok.FoldedCodepoint;
			if (IsWhitespaceCodepoint(Cp)) continue;

			if (CurRun > 0 && Cp == PrevCp)
			{
				++CurRun;
			}
			else
			{
				PrevCp = Cp;
				CurRun = 1;
			}
			MaxRun = FMath::Max(MaxRun, CurRun);
		}
		return MaxRun;
	}

	FMNA_ChatModerationResult ApplySpamViolationAndBuildResult(
		EMNA_ChatModerationVerdict ViolationVerdict,
		const FString& BaseReasonText,
		const FMNA_FeatureConfig& Config,
		FMNA_ChatSpamState& InOutSpamState,
		double NowSeconds)
	{
		FMNA_ChatModerationResult Result;
		Result.Verdict = ViolationVerdict;
		Result.FeedbackText = BaseReasonText;

		++InOutSpamState.StrikeCount;
		InOutSpamState.LastStrikeTimeSeconds = NowSeconds;

		const int32 Threshold = FMath::Max(1, Config.SpamStrikesBeforeAutoMute);
		if (Config.bEnableSpamAutoMute && InOutSpamState.StrikeCount >= Threshold)
		{
			const int32 EscalationLevel = FMath::Clamp(InOutSpamState.StrikeCount - Threshold, 0, 8);
			const double BaseSeconds = FMath::Max<double>(1.0, Config.SpamAutoMuteBaseSeconds);
			const double MuteDuration = BaseSeconds * static_cast<double>(1 << EscalationLevel);
			InOutSpamState.AutoMuteUntilSeconds = FMath::Max(InOutSpamState.AutoMuteUntilSeconds, NowSeconds + MuteDuration);
			Result.MuteRemainingSeconds = static_cast<float>(InOutSpamState.AutoMuteUntilSeconds - NowSeconds);
			Result.FeedbackText = FString::Printf(
				TEXT("%s（累计违规 %d 次，已自动禁言 %.0f 秒）"),
				*BaseReasonText,
				InOutSpamState.StrikeCount,
				Result.MuteRemainingSeconds);
		}
		return Result;
	}

	const UObject* ResolveCanonicalHookScope(const UObject* ScopeContextObject)
	{
		if (!IsValid(ScopeContextObject)) return nullptr;
		if (const UGameInstance* GI = Cast<UGameInstance>(ScopeContextObject)) return GI;
		if (const UWorld* World = Cast<UWorld>(ScopeContextObject)) return World;
		if (const UWorld* ObjWorld = ScopeContextObject->GetWorld()) return ObjWorld;
		return ScopeContextObject;
	}
}

FString UMNA_ChatModerationLibrary::TruncateUtf16Safe(const FString& InText, int32 MaxCodeUnits)
{
	if (MaxCodeUnits <= 0 || InText.IsEmpty()) return FString();
	if (InText.Len() <= MaxCodeUnits) return InText;

	int32 CutLen = MaxCodeUnits;
	const uint16 LastUnit = static_cast<uint16>(InText[CutLen - 1]);
	if (LastUnit >= 0xD800u && LastUnit <= 0xDBFFu) --CutLen;
	return (CutLen > 0) ? InText.Left(CutLen) : FString();
}

FString UMNA_ChatModerationLibrary::StripUnsafeInvisibleChars(const FString& InText)
{
	using namespace MNA_ModerationInternal;
	if (InText.IsEmpty()) return FString();

	TArray<FRawDecodedCodepoint> Decoded;
	DecodeAllCodepoints(InText, Decoded);

	FString Output;
	Output.Reserve(InText.Len());
	for (int32 i = 0; i < Decoded.Num(); ++i)
	{
		const FRawDecodedCodepoint& Tok = Decoded[i];
		if (Tok.bMalformedSurrogate) continue;
		const uint32 Cp = Tok.Codepoint;
		if (Cp == 0x00A0u)
		{
			Output.AppendChar(TEXT(' '));
			continue;
		}
		if (IsAlwaysStripInvisibleCodepoint(Cp)) continue;
		if ((Cp == 0x200Du || Cp == 0xFE0Fu || Cp == 0x20E3u) && !IsValidEmojiModifierAt(Decoded, i)) continue;
		AppendCodepoint(Output, Cp);
	}
	return Output;
}

bool UMNA_ChatModerationLibrary::ContainsDisallowedCharacters(const FString& Text, FString& OutFirstBadChar)
{
	using namespace MNA_ModerationInternal;
	OutFirstBadChar.Empty();
	if (Text.IsEmpty()) return false;

	TArray<FRawDecodedCodepoint> Decoded;
	DecodeAllCodepoints(Text, Decoded);

	for (int32 i = 0; i < Decoded.Num(); ++i)
	{
		if (!IsAllowedWhitelistCodepointAt(Decoded, i))
		{
			const FRawDecodedCodepoint& Tok = Decoded[i];
			const uint32 Cp = Tok.Codepoint;
			const bool bIsInvisibleOrCombining =
				Tok.bMalformedSurrogate ||
				IsZeroWidthOrInvisibleFormatChar(Cp) ||
				Cp == 0x20E3u ||
				(Cp >= 0x0300u && Cp <= 0x036Fu);

			OutFirstBadChar = bIsInvisibleOrCombining
				? FString::Printf(TEXT("U+%04X"), Cp)
				: Text.Mid(Tok.RawStart, Tok.RawEnd - Tok.RawStart);
			return true;
		}
	}
	return false;
}

bool UMNA_ChatModerationLibrary::ContainsUrl(const FString& Text)
{
	using namespace MNA_ModerationInternal;
	if (Text.IsEmpty()) return false;

	TArray<FRawDecodedCodepoint> RawDecoded;
	DecodeAllCodepoints(Text, RawDecoded);
	if (RawDecoded.Num() == 0) return false;

	// Strip all zero-width, BiDi, variation selector & invisible control chars BEFORE all 4 detection stages
	TArray<FRawDecodedCodepoint> CleanDecoded;
	CleanDecoded.Reserve(RawDecoded.Num());
	FString Folded;
	Folded.Reserve(RawDecoded.Num());
	FString FoldedNoSpaces;
	FoldedNoSpaces.Reserve(RawDecoded.Num());

	for (const FRawDecodedCodepoint& Tok : RawDecoded)
	{
		if (Tok.bMalformedSurrogate || IsZeroWidthOrInvisibleFormatChar(Tok.Codepoint)) continue;
		CleanDecoded.Add(Tok);
		const uint32 Cp = Tok.FoldedCodepoint;
		AppendCodepoint(Folded, Cp);
		if (!IsWhitespaceCodepoint(Cp)) AppendCodepoint(FoldedNoSpaces, Cp);
	}
	if (CleanDecoded.Num() == 0) return false;

	// 1. Explicit URL schemes & well-known shortlink prefixes (including spaced obfuscations like "https : //")
	static const TCHAR* BlockedSchemes[] = {
		TEXT("http://"), TEXT("https://"), TEXT("ftp://"), TEXT("ftps://"),
		TEXT("steam://"), TEXT("discord.gg/"), TEXT("t.me/"),
		TEXT("bit.ly/"), TEXT("youtu.be/"), TEXT("tinyurl.com/"), TEXT("b23.tv/")
	};
	for (const TCHAR* Scheme : BlockedSchemes)
	{
		if (Folded.Contains(Scheme, ESearchCase::CaseSensitive) ||
			FoldedNoSpaces.Contains(Scheme, ESearchCase::CaseSensitive))
		{
			return true;
		}
	}

	// 2. IPv4 links (e.g. 123.45.67.89 or 123。45。67。89, excluding version numbers like 5.9.0.1)
	if (DetectIpv4Address(CleanDecoded)) return true;

	// 3. www. / www。 / www． / www点 prefix (allowing whitespace/newline obfuscation around dot)
	for (int32 i = 0; i + 4 < CleanDecoded.Num(); ++i)
	{
		if (CleanDecoded[i].FoldedCodepoint == 'w' &&
			CleanDecoded[i + 1].FoldedCodepoint == 'w' &&
			CleanDecoded[i + 2].FoldedCodepoint == 'w')
		{
			if (i > 0 && IsAsciiAlpha(CleanDecoded[i - 1].FoldedCodepoint)) continue;
			int32 SepIdx = i + 3;
			while (SepIdx < CleanDecoded.Num() && IsWhitespaceCodepoint(CleanDecoded[SepIdx].FoldedCodepoint)) ++SepIdx;
			if (SepIdx >= CleanDecoded.Num()) continue;

			const FRawDecodedCodepoint& Sep = CleanDecoded[SepIdx];
			if (!IsDotSeparatorCodepoint(Sep.Codepoint, Sep.FoldedCodepoint) && !IsChineseDianCodepoint(Sep.Codepoint, Sep.FoldedCodepoint)) continue;

			int32 AfterIdx = SepIdx + 1;
			while (AfterIdx < CleanDecoded.Num() && IsWhitespaceCodepoint(CleanDecoded[AfterIdx].FoldedCodepoint)) ++AfterIdx;
			if (AfterIdx < CleanDecoded.Num() && IsAsciiAlnum(CleanDecoded[AfterIdx].FoldedCodepoint)) return true;
		}
	}

	// 4. Domain <label><dot/。/．/点><tld> with high-confidence vs ambiguous TLD separation
	const TSet<FString>& HighTlds = GetHighConfidenceTlds();
	const TSet<FString>& SpacedTlds = GetSpacedObfuscationTlds();
	const TSet<FString>& AmbiguousTlds = GetAmbiguousTlds();

	for (int32 i = 0; i < CleanDecoded.Num(); ++i)
	{
		const uint32 RawCp = CleanDecoded[i].Codepoint;
		const uint32 FoldCp = CleanDecoded[i].FoldedCodepoint;
		const bool bIsDot = IsDotSeparatorCodepoint(RawCp, FoldCp);
		const bool bIsChineseDian = IsChineseDianCodepoint(RawCp, FoldCp);
		if (!bIsDot && !bIsChineseDian) continue;

		// Scan left for domain label (allowing whitespace/newline obfuscation around both '.' and '点')
		int32 LeftIdx = i - 1;
		bool bHadSpaceAroundDot = false;
		while (LeftIdx >= 0 && IsWhitespaceCodepoint(CleanDecoded[LeftIdx].FoldedCodepoint))
		{
			bHadSpaceAroundDot = true;
			--LeftIdx;
		}
		if (LeftIdx < 0 || !IsAsciiAlnum(CleanDecoded[LeftIdx].FoldedCodepoint)) continue;

		const int32 LabelEnd = LeftIdx;
		int32 LabelStart = LeftIdx;
		bool bLabelHasAlpha = false;
		while (LabelStart >= 0)
		{
			const uint32 LCp = CleanDecoded[LabelStart].FoldedCodepoint;
			if (IsAsciiAlpha(LCp))
			{
				bLabelHasAlpha = true;
				--LabelStart;
			}
			else if (IsAsciiDigit(LCp) || LCp == '-')
			{
				--LabelStart;
			}
			else
			{
				break;
			}
		}
		++LabelStart;
		const int32 LabelLen = LabelEnd - LabelStart + 1;
		if (!bLabelHasAlpha && LabelLen < 2) continue;
		if (bHadSpaceAroundDot && LabelLen < 2) continue;

		FString LabelText;
		LabelText.Reserve(LabelLen);
		for (int32 l = LabelStart; l <= LabelEnd; ++l)
		{
			LabelText.AppendChar(static_cast<TCHAR>(CleanDecoded[l].FoldedCodepoint));
		}

		// Detect multi-level subdomain prefix (e.g. shop.foo.top)
		bool bHasSubdomainPrefix = false;
		if (LabelStart >= 2)
		{
			const FRawDecodedCodepoint& PreSep = CleanDecoded[LabelStart - 1];
			if ((IsDotSeparatorCodepoint(PreSep.Codepoint, PreSep.FoldedCodepoint) || IsChineseDianCodepoint(PreSep.Codepoint, PreSep.FoldedCodepoint)) &&
				IsAsciiAlnum(CleanDecoded[LabelStart - 2].FoldedCodepoint))
			{
				bHasSubdomainPrefix = true;
			}
		}

		// Scan right for TLD letters (allowing whitespace/newline obfuscation around dot/点)
		int32 RightIdx = i + 1;
		while (RightIdx < CleanDecoded.Num() && IsWhitespaceCodepoint(CleanDecoded[RightIdx].FoldedCodepoint))
		{
			bHadSpaceAroundDot = true;
			++RightIdx;
		}
		if (RightIdx >= CleanDecoded.Num() || !IsAsciiAlpha(CleanDecoded[RightIdx].FoldedCodepoint)) continue;

		FString TldCandidate;
		int32 TldCursor = RightIdx;
		while (TldCursor < CleanDecoded.Num() && IsAsciiAlpha(CleanDecoded[TldCursor].FoldedCodepoint) && TldCandidate.Len() < 10)
		{
			TldCandidate.AppendChar(static_cast<TCHAR>(CleanDecoded[TldCursor].FoldedCodepoint));
			++TldCursor;
		}

		// Right boundary of TLD must NOT be digits, '_', or '-' (e.g. v1.2 or foo.bar_baz)
		if (TldCursor < CleanDecoded.Num())
		{
			const uint32 AfterTld = CleanDecoded[TldCursor].FoldedCodepoint;
			if (IsAsciiAlnum(AfterTld) || AfterTld == '_' || AfterTld == '-') continue;
		}

		const bool bHasUrlPathOrPort = (TldCursor + 1 < CleanDecoded.Num()) &&
			((CleanDecoded[TldCursor].FoldedCodepoint == '/' && !IsWhitespaceCodepoint(CleanDecoded[TldCursor + 1].FoldedCodepoint)) ||
			 (CleanDecoded[TldCursor].FoldedCodepoint == '?' && IsAsciiAlnum(CleanDecoded[TldCursor + 1].FoldedCodepoint)) ||
			 (CleanDecoded[TldCursor].FoldedCodepoint == ':' && IsAsciiDigit(CleanDecoded[TldCursor + 1].FoldedCodepoint)));

		const bool bKnownPlatform = IsKnownPlatformDomainPair(LabelText, TldCandidate);

		if (HighTlds.Contains(TldCandidate))
		{
			if (!bHadSpaceAroundDot || SpacedTlds.Contains(TldCandidate) || bKnownPlatform || bHasUrlPathOrPort)
			{
				return true;
			}
		}
		else if (AmbiguousTlds.Contains(TldCandidate))
		{
			// Ambiguous TLDs (gg/me/tv/top/be/gl) require strong URL context: known platform domain, path/port, or subdomain
			// Excludes innocent phrases like ok.gg, help.me, go.top, 10点top, Nice match. gg
			if (bKnownPlatform || bHasUrlPathOrPort || (bHasSubdomainPrefix && !bHadSpaceAroundDot))
			{
				return true;
			}
		}
	}

	return false;
}

bool UMNA_ChatModerationLibrary::ContainsSensitiveWords(const FString& Text)
{
	using namespace MNA_ModerationInternal;
	if (Text.IsEmpty()) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	TArray<FTextSpan> Spans;
	FindSensitiveMatchSpans(Text, Config, Spans);
	return Spans.Num() > 0;
}

FString UMNA_ChatModerationLibrary::MaskSensitiveWords(const FString& Text, int32& OutHitCount)
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	return MaskSensitiveWordsWithConfig(Text, Config, OutHitCount);
}

FString UMNA_ChatModerationLibrary::MaskSensitiveWordsWithConfig(const FString& Text, const FMNA_FeatureConfig& Config, int32& OutHitCount)
{
	using namespace MNA_ModerationInternal;
	OutHitCount = 0;
	if (Text.IsEmpty()) return Text;

	TArray<FTextSpan> Spans;
	FindSensitiveMatchSpans(Text, Config, Spans);
	OutHitCount = Spans.Num();
	if (OutHitCount == 0) return Text;

	const FString Mask = Config.ProfanityMaskString.IsEmpty() ? TEXT("***") : Config.ProfanityMaskString;
	FString Output;
	Output.Reserve(Text.Len() + OutHitCount * Mask.Len());

	int32 Cursor = 0;
	for (const FTextSpan& Span : Spans)
	{
		if (Span.Start > Cursor)
		{
			Output.AppendChars(*Text + Cursor, Span.Start - Cursor);
		}
		Output.Append(Mask);
		Cursor = Span.End;
	}
	if (Cursor < Text.Len())
	{
		Output.AppendChars(*Text + Cursor, Text.Len() - Cursor);
	}
	return Output;
}

FString UMNA_ChatModerationLibrary::SanitizeNicknameForDisplay(const FString& Nickname)
{
	using namespace MNA_ModerationInternal;
	if (Nickname.IsEmpty()) return FString();

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();

	TArray<FRawDecodedCodepoint> Decoded;
	DecodeAllCodepoints(Nickname, Decoded);

	FString FilteredChars;
	FilteredChars.Reserve(Nickname.Len());
	for (int32 i = 0; i < Decoded.Num(); ++i)
	{
		const FRawDecodedCodepoint& Tok = Decoded[i];
		const uint32 Cp = Tok.Codepoint;
		if (Tok.bMalformedSurrogate) continue;
		if (Cp == '\r' || Cp == '\n' || Cp == '\t' || Cp == '?' || Cp == '&' || Cp == '=') continue;
		if (Cp == 0x00A0u)
		{
			FilteredChars.AppendChar(TEXT(' '));
			continue;
		}
		if (IsAlwaysStripInvisibleCodepoint(Cp)) continue;
		if ((Cp == 0x200Du || Cp == 0xFE0Fu || Cp == 0x20E3u) && !IsValidEmojiModifierAt(Decoded, i)) continue;
		if (Config.bEnableCharsetWhitelist && !IsAllowedWhitelistCodepointAt(Decoded, i)) continue;
		AppendCodepoint(FilteredChars, Cp);
	}

	FilteredChars.TrimStartAndEndInline();
	if (FilteredChars.IsEmpty()) return FString();

	if (Config.bBlockChatUrls && ContainsUrl(FilteredChars))
	{
		FilteredChars.ReplaceInline(TEXT("."), TEXT("_"));
		FilteredChars.ReplaceInline(TEXT("。"), TEXT("_"));
		FilteredChars.ReplaceInline(TEXT("．"), TEXT("_"));
		FilteredChars.ReplaceInline(TEXT("｡"), TEXT("_"));
		FilteredChars.ReplaceInline(TEXT("点"), TEXT("_"));
		FilteredChars.ReplaceInline(TEXT("點"), TEXT("_"));
		FilteredChars.ReplaceInline(TEXT("://"), TEXT("_"));
	}

	if (Config.bEnableProfanityFilter)
	{
		int32 HitCount = 0;
		FilteredChars = MaskSensitiveWordsWithConfig(FilteredChars, Config, HitCount);
	}

	const int32 MaxLen = FMath::Max(3, Config.MaxNicknameLength);
	if (FilteredChars.Len() > MaxLen)
	{
		FilteredChars = TruncateUtf16Safe(FilteredChars, MaxLen);
		FilteredChars.TrimEndInline();
	}
	return FilteredChars;
}

FString UMNA_ChatModerationLibrary::NormalizeForMatching(const FString& Text)
{
	using namespace MNA_ModerationInternal;
	if (Text.IsEmpty()) return FString();

	TArray<FRawDecodedCodepoint> Decoded;
	DecodeAllCodepoints(Text, Decoded);

	TArray<FNormalizedCharSlot> Slots;
	BuildNormalizedSlots(Decoded, Slots, ELeetFoldMode::LeetOneAsI);

	FString Normalized;
	Normalized.Reserve(Slots.Num());
	for (const FNormalizedCharSlot& Slot : Slots)
	{
		AppendCodepoint(Normalized, Slot.Codepoint);
	}
	return Normalized;
}

void UMNA_ChatModerationLibrary::ReloadSensitiveLexicon()
{
	using namespace MNA_ModerationInternal;
	FScopeLock Lock(&GLexiconMutex);
	++GLexiconReloadEpoch;
	GLexiconLruCache.Reset();
	GInFlightPrewarmKeys.Reset();
}

void UMNA_ChatModerationLibrary::PrewarmSensitiveLexiconAsync()
{
	const FMNA_FeatureConfig ConfigSnapshot = UMNA_DeveloperSettings::GetActiveConfig();
	PrewarmSensitiveLexiconWithConfigAsync(ConfigSnapshot);
}

void UMNA_ChatModerationLibrary::PrewarmSensitiveLexiconWithConfigAsync(const FMNA_FeatureConfig& Config)
{
	using namespace MNA_ModerationInternal;
	if (!Config.bEnableProfanityFilter || IsEngineExitRequested()) return;

	const FString PluginBaseDir = ResolvePluginBaseDirectory();
	const FString SigKey = ComputeLexiconSignatureKey(Config, PluginBaseDir);
	uint32 TargetEpoch = 0;

	{
		FScopeLock Lock(&GLexiconMutex);
		TargetEpoch = GLexiconReloadEpoch;
		for (const FLexiconCacheEntry& Entry : GLexiconLruCache)
		{
			if (Entry.ReloadEpoch == TargetEpoch && Entry.SignatureKey == SigKey) return;
		}
		if (GInFlightPrewarmKeys.Contains(SigKey)) return;
		GInFlightPrewarmKeys.Add(SigKey);
	}

	FMNA_FeatureConfig ConfigCopy = Config;
	Async(EAsyncExecution::ThreadPool, [ConfigCopy = MoveTemp(ConfigCopy), PluginBaseDir, SigKey, TargetEpoch]()
	{
		ON_SCOPE_EXIT
		{
			FScopeLock Lock(&GLexiconMutex);
			GInFlightPrewarmKeys.Remove(SigKey);
		};

		if (IsEngineExitRequested()) return;

		TSharedRef<FCachedLexiconBundle, ESPMode::ThreadSafe> NewBundle = MakeShared<FCachedLexiconBundle, ESPMode::ThreadSafe>();
		BuildAutomatonFromConfig(ConfigCopy, PluginBaseDir, *NewBundle);
		NewBundle->SignatureKey = SigKey;
		NewBundle->ReloadEpoch = TargetEpoch;

		if (IsEngineExitRequested()) return;

		FScopeLock Lock(&GLexiconMutex);
		if (TargetEpoch != GLexiconReloadEpoch) return;
		for (const FLexiconCacheEntry& Existing : GLexiconLruCache)
		{
			if (Existing.ReloadEpoch == TargetEpoch && Existing.SignatureKey == SigKey) return;
		}

		FLexiconCacheEntry Entry;
		Entry.SignatureKey = SigKey;
		Entry.ReloadEpoch = TargetEpoch;
		Entry.Bundle = NewBundle;
		GLexiconLruCache.Insert(MoveTemp(Entry), 0);
		if (GLexiconLruCache.Num() > MaxLexiconLruEntries)
		{
			GLexiconLruCache.SetNum(MaxLexiconLruEntries);
		}
	});
}

int32 UMNA_ChatModerationLibrary::GetLoadedSensitiveWordCount()
{
	using namespace MNA_ModerationInternal;
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const TSharedPtr<const FCachedLexiconBundle, ESPMode::ThreadSafe> Bundle =
		GetOrBuildLexiconBundle(Config, ResolvePluginBaseDirectory());
	return Bundle.IsValid() ? Bundle->SensitiveAutomaton.GetPatternCount() : 0;
}

FString UMNA_ChatModerationLibrary::GetBundledLexiconFilePath()
{
	using namespace MNA_ModerationInternal;
	return ResolveBundledLexiconFilePathWithBase(ResolvePluginBaseDirectory());
}

FMNA_OnExternalChatModerationHook& UMNA_ChatModerationLibrary::GetExternalModerationHook()
{
	return MNA_ModerationInternal::GExternalModerationHook;
}

FDelegateHandle UMNA_ChatModerationLibrary::RegisterExternalModerationHook(
	const UObject* ScopeContextObject,
	const FMNA_OnExternalChatModerationHook::FDelegate& Delegate)
{
	using namespace MNA_ModerationInternal;
	const UObject* CanonicalScope = ResolveCanonicalHookScope(ScopeContextObject);
	if (!CanonicalScope || !Delegate.IsBound()) return FDelegateHandle();

	FScopeLock Lock(&GExternalHookMutex);
	GScopedExternalHooks.RemoveAll([](const FScopedExternalHookEntry& Entry)
	{
		return !Entry.ScopeObject.IsValid() || !Entry.Delegate.IsBound();
	});

	FScopedExternalHookEntry NewEntry;
	NewEntry.Handle = FDelegateHandle(FDelegateHandle::GenerateNewHandle);
	NewEntry.ScopeObject = CanonicalScope;
	NewEntry.Delegate = Delegate;
	const FDelegateHandle IssuedHandle = NewEntry.Handle;
	GScopedExternalHooks.Add(MoveTemp(NewEntry));
	return IssuedHandle;
}

void UMNA_ChatModerationLibrary::UnregisterExternalModerationHook(FDelegateHandle Handle)
{
	using namespace MNA_ModerationInternal;
	if (!Handle.IsValid()) return;

	FScopeLock Lock(&GExternalHookMutex);
	GScopedExternalHooks.RemoveAll([Handle](const FScopedExternalHookEntry& Entry)
	{
		return Entry.Handle == Handle || !Entry.ScopeObject.IsValid();
	});
}

void UMNA_ChatModerationLibrary::ClearExternalModerationHooksForContext(const UObject* ScopeContextObject)
{
	using namespace MNA_ModerationInternal;
	if (!IsValid(ScopeContextObject)) return;

	const UObject* CanonicalScope = ResolveCanonicalHookScope(ScopeContextObject);
	const UWorld* ContextWorld = Cast<UWorld>(ScopeContextObject);
	if (!ContextWorld) ContextWorld = ScopeContextObject->GetWorld();
	const UGameInstance* ContextGI = Cast<UGameInstance>(ScopeContextObject);
	if (!ContextGI && ContextWorld) ContextGI = ContextWorld->GetGameInstance();

	FScopeLock Lock(&GExternalHookMutex);
	GScopedExternalHooks.RemoveAll([ScopeContextObject, CanonicalScope, ContextWorld, ContextGI](const FScopedExternalHookEntry& Entry)
	{
		const UObject* EntryScope = Entry.ScopeObject.Get();
		if (!EntryScope) return true;
		return EntryScope == ScopeContextObject || EntryScope == CanonicalScope ||
			(ContextWorld && EntryScope == ContextWorld) ||
			(ContextGI && EntryScope == ContextGI);
	});
}

FMNA_ChatModerationResult UMNA_ChatModerationLibrary::ModerateChatMessage(
	const FString& RawText,
	const FMNA_FeatureConfig& Config,
	FMNA_ChatSpamState& InOutSpamState,
	double NowSeconds,
	float RoomSlowModeSeconds,
	const UObject* WorldContextObject)
{
	using namespace MNA_ModerationInternal;
	FMNA_ChatModerationResult Result;

	// Handle SeamlessTravel / world clock reset safely
	if (InOutSpamState.LastStrikeTimeSeconds > NowSeconds + 1.0 ||
		(InOutSpamState.LastAcceptedSendTimeSeconds > 0.0 && InOutSpamState.LastAcceptedSendTimeSeconds > NowSeconds + 1.0))
	{
		InOutSpamState.Reset();
	}

	// Decay old strikes after a sustained clean quiet window (300s after last strike / auto-mute end)
	if (InOutSpamState.StrikeCount > 0 &&
		NowSeconds >= InOutSpamState.AutoMuteUntilSeconds &&
		(NowSeconds - FMath::Max(InOutSpamState.LastStrikeTimeSeconds, InOutSpamState.AutoMuteUntilSeconds)) > 300.0)
	{
		InOutSpamState.StrikeCount = 0;
	}

	// 1. Active auto-mute check
	if (Config.bEnableSpamAutoMute && InOutSpamState.AutoMuteUntilSeconds > NowSeconds)
	{
		Result.Verdict = EMNA_ChatModerationVerdict::RejectedMuted;
		Result.MuteRemainingSeconds = static_cast<float>(InOutSpamState.AutoMuteUntilSeconds - NowSeconds);
		Result.FeedbackText = FString::Printf(
			TEXT("【系统禁言】您因频繁刷屏已被自动禁言，剩余 %.1f 秒。"),
			Result.MuteRemainingSeconds);
		return Result;
	}

	// Normalize CRLF/CR -> LF and NBSP (U+00A0) -> ASCII space, then trim leading/trailing whitespace
	FString Trimmed;
	Trimmed.Reserve(RawText.Len());
	for (int32 i = 0; i < RawText.Len(); ++i)
	{
		const TCHAR Ch = RawText[i];
		if (Ch == TEXT('\r'))
		{
			if (i + 1 < RawText.Len() && RawText[i + 1] == TEXT('\n')) continue;
			Trimmed.AppendChar(TEXT('\n'));
			continue;
		}
		if (static_cast<uint16>(Ch) == 0x00A0u)
		{
			Trimmed.AppendChar(TEXT(' '));
			continue;
		}
		Trimmed.AppendChar(Ch);
	}
	Trimmed.TrimStartAndEndInline();

	// 2. Empty / invisible-only check
	auto HasVisibleGlyph = [](const FString& InStr) -> bool
	{
		TArray<FRawDecodedCodepoint> Tokens;
		DecodeAllCodepoints(InStr, Tokens);
		for (const FRawDecodedCodepoint& Tok : Tokens)
		{
			if (Tok.bMalformedSurrogate) continue;
			if (IsZeroWidthOrInvisibleFormatChar(Tok.Codepoint)) continue;
			if (!IsWhitespaceCodepoint(Tok.FoldedCodepoint)) return true;
		}
		return false;
	};
	if (Trimmed.IsEmpty() || !HasVisibleGlyph(Trimmed))
	{
		Result.Verdict = EMNA_ChatModerationVerdict::RejectedEmpty;
		Result.FeedbackText = TEXT("【系统提示】发送的消息内容不能为空。");
		return Result;
	}

	// 3. Room slow-mode check
	if (RoomSlowModeSeconds > 0.0f)
	{
		const double ElapsedSinceLast = NowSeconds - InOutSpamState.LastAcceptedSendTimeSeconds;
		if (ElapsedSinceLast < static_cast<double>(RoomSlowModeSeconds))
		{
			Result.Verdict = EMNA_ChatModerationVerdict::RejectedSlowMode;
			Result.MuteRemainingSeconds = static_cast<float>(static_cast<double>(RoomSlowModeSeconds) - ElapsedSinceLast);
			Result.FeedbackText = FString::Printf(
				TEXT("【慢速模式】当前房间已开启慢速发言，请等待 %.1f 秒后再试。"),
				Result.MuteRemainingSeconds);
			return Result;
		}
	}

	// 4. Max UTF-16 length check
	const int32 MaxLen = FMath::Max(16, Config.MaxChatMessageLength);
	if (Trimmed.Len() > MaxLen)
	{
		Result.Verdict = EMNA_ChatModerationVerdict::RejectedTooLong;
		Result.FeedbackText = FString::Printf(
			TEXT("【系统拦截】单条消息长度超出上限（%d / %d 字符）。"),
			Trimmed.Len(),
			MaxLen);
		return Result;
	}

	// 5. Strict script/character whitelist check (before unconditional BiDi stripping so BiDi/invalid scripts return RejectedCharset)
	if (Config.bEnableCharsetWhitelist)
	{
		FString BadChar;
		if (ContainsDisallowedCharacters(Trimmed, BadChar))
		{
			Result.Verdict = EMNA_ChatModerationVerdict::RejectedCharset;
			Result.FeedbackText = FString::Printf(
				TEXT("【系统拦截】仅允许输入中文、英文、数字及 Emoji 表情，包含不支持的字符「%s」"),
				*BadChar);
			return Result;
		}
	}

	// Unconditionally strip BiDi reversal controls, malformed surrogates & isolated zero-width chars even when whitelist is disabled
	Trimmed = StripUnsafeInvisibleChars(Trimmed);
	Trimmed.TrimStartAndEndInline();
	if (Trimmed.IsEmpty() || !HasVisibleGlyph(Trimmed))
	{
		Result.Verdict = EMNA_ChatModerationVerdict::RejectedEmpty;
		Result.FeedbackText = TEXT("【系统提示】发送的消息内容不能为空。");
		return Result;
	}

	// 6. Strict URL / external link blocker
	if (Config.bBlockChatUrls && ContainsUrl(Trimmed))
	{
		Result.Verdict = EMNA_ChatModerationVerdict::RejectedUrl;
		Result.FeedbackText = TEXT("【系统拦截】为保障账号安全，聊天中禁止发送任何网址或外部链接！");
		return Result;
	}

	// 7. Max line count check
	int32 LineCount = 1;
	for (TCHAR Ch : Trimmed)
	{
		if (Ch == TEXT('\n')) ++LineCount;
	}
	const int32 MaxLines = FMath::Max(1, Config.MaxChatMessageLines);
	if (LineCount > MaxLines)
	{
		return ApplySpamViolationAndBuildResult(
			EMNA_ChatModerationVerdict::RejectedSpamFlood,
			FString::Printf(TEXT("【系统拦截】单条消息行数过多（最多允许 %d 行），请勿多行刷屏！"), MaxLines),
			Config,
			InOutSpamState,
			NowSeconds);
	}

	// 8. Single-character repeated run check (e.g. "aaaaaaaaaaa")
	TArray<FRawDecodedCodepoint> Decoded;
	DecodeAllCodepoints(Trimmed, Decoded);
	if (Config.MaxRepeatedCharRun > 0 && CountMaxRepeatedCharRun(Decoded) > Config.MaxRepeatedCharRun)
	{
		return ApplySpamViolationAndBuildResult(
			EMNA_ChatModerationVerdict::RejectedSpamFlood,
			FString::Printf(TEXT("【系统拦截】单字符连续重复超过 %d 次，请勿无意义刷屏！"), Config.MaxRepeatedCharRun),
			Config,
			InOutSpamState,
			NowSeconds);
	}

	// 9. Sliding-window flood check
	const double FloodWindow = FMath::Max<double>(0.5, Config.FloodWindowSeconds);
	InOutSpamState.RecentSendTimestamps.RemoveAll([NowSeconds, FloodWindow](double Ts)
	{
		return (NowSeconds - Ts) > FloodWindow;
	});
	if (Config.FloodMessageCount > 0 && InOutSpamState.RecentSendTimestamps.Num() >= Config.FloodMessageCount)
	{
		return ApplySpamViolationAndBuildResult(
			EMNA_ChatModerationVerdict::RejectedSpamFlood,
			TEXT("【系统拦截】短时间内发言过于密集，请放慢发言频率！"),
			Config,
			InOutSpamState,
			NowSeconds);
	}

	// 10. Duplicate normalized message check
	FString NormMessage = NormalizeForMatching(Trimmed);
	if (NormMessage.IsEmpty()) NormMessage = Trimmed;

	const double DupWindow = FMath::Max<double>(1.0, Config.DuplicateMessageWindowSeconds);
	InOutSpamState.RecentNormalizedMessages.RemoveAll([NowSeconds, DupWindow](const FMNA_RecentNormalizedChatEntry& Entry)
	{
		return (NowSeconds - Entry.TimestampSeconds) > DupWindow;
	});

	if (Config.bEnableSpamDuplicateDetection)
	{
		int32 IdenticalCount = 0;
		for (const FMNA_RecentNormalizedChatEntry& Entry : InOutSpamState.RecentNormalizedMessages)
		{
			if (Entry.NormalizedText == NormMessage)
			{
				++IdenticalCount;
			}
		}
		if (IdenticalCount >= FMath::Max(1, Config.MaxIdenticalMessagesInWindow))
		{
			return ApplySpamViolationAndBuildResult(
				EMNA_ChatModerationVerdict::RejectedSpamDuplicate,
				TEXT("【系统拦截】请勿在短时间内重复发送相同内容！"),
				Config,
				InOutSpamState,
				NowSeconds);
		}
	}

	// 11. Sensitive-word matching (mask or reject)
	if (Config.bEnableProfanityFilter)
	{
		int32 HitCount = 0;
		FString Masked = MaskSensitiveWordsWithConfig(Trimmed, Config, HitCount);
		Result.MaskedHitCount = HitCount;
		if (HitCount > 0)
		{
			if (Config.bRejectMessagesWithSensitiveWords)
			{
				Result.Verdict = EMNA_ChatModerationVerdict::RejectedSensitive;
				Result.FeedbackText = TEXT("【系统拦截】消息包含违禁或敏感词汇，已被拒绝发送。");
				return Result;
			}
			if (Masked.Len() > MaxLen) Masked = TruncateUtf16Safe(Masked, MaxLen);
			Result.Verdict = EMNA_ChatModerationVerdict::AllowedMasked;
			Result.SanitizedText = MoveTemp(Masked);
		}
		else
		{
			Result.Verdict = EMNA_ChatModerationVerdict::Allowed;
			Result.SanitizedText = Trimmed;
		}
	}
	else
	{
		Result.Verdict = EMNA_ChatModerationVerdict::Allowed;
		Result.SanitizedText = Trimmed;
	}

	// 12. Optional external/cloud moderation hooks (World/GameInstance scoped first, then legacy global hook)
	{
		TArray<FMNA_OnExternalChatModerationHook::FDelegate> MatchedScopedHooks;
		if (IsValid(WorldContextObject))
		{
			const UObject* CanonicalScope = ResolveCanonicalHookScope(WorldContextObject);
			const UWorld* ContextWorld = Cast<UWorld>(WorldContextObject);
			if (!ContextWorld) ContextWorld = WorldContextObject->GetWorld();
			const UGameInstance* ContextGI = Cast<UGameInstance>(WorldContextObject);
			if (!ContextGI && ContextWorld) ContextGI = ContextWorld->GetGameInstance();

			FScopeLock Lock(&GExternalHookMutex);
			GScopedExternalHooks.RemoveAll([](const FScopedExternalHookEntry& Entry)
			{
				return !Entry.ScopeObject.IsValid() || !Entry.Delegate.IsBound();
			});
			for (const FScopedExternalHookEntry& Entry : GScopedExternalHooks)
			{
				const UObject* EntryScope = Entry.ScopeObject.Get();
				if (EntryScope == WorldContextObject || EntryScope == CanonicalScope ||
					(ContextWorld && EntryScope == ContextWorld) ||
					(ContextGI && EntryScope == ContextGI))
				{
					MatchedScopedHooks.Add(Entry.Delegate);
				}
			}
		}

		for (const FMNA_OnExternalChatModerationHook::FDelegate& HookDelegate : MatchedScopedHooks)
		{
			HookDelegate.ExecuteIfBound(Trimmed, Config, Result);
			if (!Result.IsAllowed()) return Result;
		}

		{
			FScopeLock Lock(&GExternalHookMutex);
			if (GExternalModerationHook.IsBound())
			{
				GExternalModerationHook.Broadcast(Trimmed, Config, Result);
				if (!Result.IsAllowed()) return Result;
			}
		}
	}

	// Record accepted send in sliding windows
	InOutSpamState.LastAcceptedSendTimeSeconds = NowSeconds;
	InOutSpamState.RecentSendTimestamps.Add(NowSeconds);
	InOutSpamState.RecentNormalizedMessages.Add({ NormMessage, NowSeconds });
	return Result;
}
