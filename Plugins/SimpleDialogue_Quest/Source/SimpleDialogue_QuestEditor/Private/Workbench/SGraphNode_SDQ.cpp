#include "Workbench/SGraphNode_SDQ.h"

#include "Brushes/SlateImageBrush.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Localization/SDQ_EditorLoc.h"
#include "ScopedTransaction.h"
#include "SGraphPin.h"
#include "Solvers/SDQ_ItemAssetHelpers.h"
#include "Styling/AppStyle.h"
#include "Types/SDQ_DialogueAction.h"
#include "Types/SDQ_DialogueCondition.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Workbench/Graph/SDQ_StructSummaryUtils.h"
#include "Workbench/SDQ_EditorGraph.h"
#include "Workbench/Style/SDQ_EditorStyle.h"
#include "Workbench/Widgets/SDQ_NodeStructGetters.h"
#include "Workbench/Widgets/SDQ_NodeWidgetHelpers.h"

#define LOCTEXT_NAMESPACE "SGraphNode_SDQ"

namespace SDQGraphNodeInternal
{
	struct FStructListCache
	{
		uint64 CachedClassesVersion = MAX_uint64;
		TArray<TWeakObjectPtr<UScriptStruct>> CachedStructs;
	};

	static FStructListCache GActionStructCache;
	static FStructListCache GConditionStructCache;

	static bool IsEligibleSDQStruct(const UScriptStruct* Struct, const UScriptStruct* BaseStruct)
	{
		if (!IsValid(Struct) || !BaseStruct || Struct == BaseStruct || !Struct->IsChildOf(BaseStruct)) return false;
		if (Struct->HasMetaData(TEXT("Hidden")) || Struct->HasMetaData(TEXT("Deprecated")) || Struct->HasMetaData(TEXT("DeprecatedStruct"))) return false;
		const FString StructName = Struct->GetName();
		if (StructName.StartsWith(TEXT("REINST_")) || StructName.StartsWith(TEXT("SKEL_")) || StructName.StartsWith(TEXT("TRASHSTRUCT_"))) return false;
		return true;
	}

	static TArray<UScriptStruct*> GetAvailableStructsCached(FStructListCache& Cache, UScriptStruct* BaseStruct)
	{
		const uint64 CurrentVersion = GetRegisteredClassesVersionNumber();
		bool bNeedsRebuild = (Cache.CachedClassesVersion != CurrentVersion) || Cache.CachedStructs.IsEmpty();

		if (!bNeedsRebuild)
		{
			for (const TWeakObjectPtr<UScriptStruct>& WeakStruct : Cache.CachedStructs)
			{
				if (!WeakStruct.IsValid())
				{
					bNeedsRebuild = true;
					break;
				}
			}
		}

		if (bNeedsRebuild)
		{
			Cache.CachedStructs.Reset();
			for (TObjectIterator<UScriptStruct> It; It; ++It)
			{
				UScriptStruct* Struct = *It;
				if (IsEligibleSDQStruct(Struct, BaseStruct))
				{
					Cache.CachedStructs.Add(Struct);
				}
			}
			Cache.CachedClassesVersion = CurrentVersion;
		}

		TArray<UScriptStruct*> Result;
		Result.Reserve(Cache.CachedStructs.Num());
		for (const TWeakObjectPtr<UScriptStruct>& WeakStruct : Cache.CachedStructs)
		{
			if (UScriptStruct* Struct = WeakStruct.Get())
			{
				Result.Add(Struct);
			}
		}

		Result.Sort([](const UScriptStruct& A, const UScriptStruct& B)
		{
			return A.GetDisplayNameText().ToString() < B.GetDisplayNameText().ToString();
		});
		return Result;
	}

	static UTexture2D* ResolveIconFromStruct(const FInstancedStruct& Item)
	{
		const UScriptStruct* Struct = Item.GetScriptStruct();
		if (!Struct) return nullptr;

		if (Struct == FSDQ_Action_GiveItem::StaticStruct())
		{
			if (const FSDQ_Action_GiveItem* Action = Item.GetPtr<FSDQ_Action_GiveItem>())
			{
				if (IsValid(Action->ItemDef)) return SDQ::ItemAssetHelpers::ResolveItemIcon(Action->ItemDef);
			}
		}
		else if (Struct == FSDQ_Action_RemoveItem::StaticStruct())
		{
			if (const FSDQ_Action_RemoveItem* Action = Item.GetPtr<FSDQ_Action_RemoveItem>())
			{
				if (IsValid(Action->ItemDef)) return SDQ::ItemAssetHelpers::ResolveItemIcon(Action->ItemDef);
			}
		}
		else if (Struct == FSDQ_Condition_HasItem::StaticStruct())
		{
			if (const FSDQ_Condition_HasItem* Cond = Item.GetPtr<FSDQ_Condition_HasItem>())
			{
				if (IsValid(Cond->ItemDef)) return SDQ::ItemAssetHelpers::ResolveItemIcon(Cond->ItemDef);
			}
		}
		return nullptr;
	}
}

SGraphNode_SDQ::~SGraphNode_SDQ()
{
	CachedAvatarBrush.Reset();
	CachedAvatarTexture.Reset();
	OwnedIconBrushes.Reset();
}

void SGraphNode_SDQ::Construct(const FArguments& InArgs, USDQ_EditorGraphNode* InNode)
{
	GraphNode = InNode;
	SetIsEditable(true);
	UpdateGraphNode();
}

void SGraphNode_SDQ::ClearStructCaches()
{
	SDQGraphNodeInternal::GActionStructCache.CachedStructs.Reset();
	SDQGraphNodeInternal::GActionStructCache.CachedClassesVersion = MAX_uint64;
	SDQGraphNodeInternal::GConditionStructCache.CachedStructs.Reset();
	SDQGraphNodeInternal::GConditionStructCache.CachedClassesVersion = MAX_uint64;
}

USDQ_EditorGraphNode* SGraphNode_SDQ::GetSDQNode() const
{
	return IsValid(GraphNode) ? Cast<USDQ_EditorGraphNode>(GraphNode) : nullptr;
}

bool SGraphNode_SDQ::IsCompact() const
{
	const USDQ_EditorGraphNode* Node = GetSDQNode();
	if (Node && Node->bEditorCollapsed) return true;
	return GetCurrentLOD() <= EGraphRenderingLOD::MediumDetail;
}

EVisibility SGraphNode_SDQ::GetFullVisibility() const
{
	return IsCompact() ? EVisibility::Collapsed : EVisibility::Visible;
}

EVisibility SGraphNode_SDQ::GetCompactVisibility() const
{
	return IsCompact() ? EVisibility::Visible : EVisibility::Collapsed;
}

FSlateColor SGraphNode_SDQ::GetNodeBodyColor() const
{
	return FSlateColor(SDQNodeUI::Col(TEXT("SDQ.Surface.0")));
}

UTexture2D* SGraphNode_SDQ::ResolveNPCIconOnce(const USDQ_NPCDefinition* Def)
{
	if (!IsValid(Def)) return nullptr;

	if (UTexture2D* Loaded = Def->GetLoadedIcon()) return Loaded;

	auto TryLoadSoftIcon = [this](const TSoftObjectPtr<UTexture2D>& SoftIcon) -> UTexture2D*
	{
		if (SoftIcon.IsNull()) return nullptr;
		const FSoftObjectPath Path = SoftIcon.ToSoftObjectPath();
		if (FailedIconPaths.Contains(Path)) return nullptr;
		if (UTexture2D* LoadedTex = SoftIcon.LoadSynchronous()) return LoadedTex;
		FailedIconPaths.Add(Path);
		return nullptr;
	};

	if (UTexture2D* IconTex = TryLoadSoftIcon(Def->Icon)) return IconTex;
	return TryLoadSoftIcon(Def->Portrait);
}

void SGraphNode_SDQ::RefreshCachedTitleVisuals(USDQ_EditorGraphNode* Node)
{
	CachedAvatarTexture.Reset();
	CachedAvatarBrush.Reset();
	CachedSubtitleText = FText::GetEmpty();

	if (!Node) return;

	const bool bDialogue = Node->GraphKind == ESDQ_EditorGraphKind::Dialogue;
	CachedFallbackAvatarBrushKey = bDialogue ? TEXT("SDQ.Icon.NPC") : TEXT("SDQ.Icon.Quest");

	const USDQ_NPCDefinition* Def = bDialogue ? Node->NPCDef.Get() : Node->StageTargetNPC.Get();
	if (UTexture2D* Tex = ResolveNPCIconOnce(Def))
	{
		CachedAvatarTexture = Tex;
		CachedAvatarBrush = MakeShared<FSlateImageBrush>(Tex, FVector2D(20.0f, 20.0f));
	}

	if (bDialogue)
	{
		if (IsValid(Node->NPCDef))
		{
			const FText Name = !Node->NPCDef->DisplayName.IsEmpty() ? Node->NPCDef->DisplayName : FText::FromString(Node->NPCDef->GetName());
			CachedSubtitleText = FSDQ_EditorLoc::Format(TEXT("Sub_Speaker"), INVTEXT("Speaker: {0}"), Name);
		}
		else
		{
			CachedSubtitleText = SDQ_ED_LOC("Sub_Narrator", "Narrator / Unspecified");
		}
		return;
	}

	CachedSubtitleText = Node->QuestStageTag.IsValid()
		? FText::FromName(Node->QuestStageTag.GetTagName())
		: SDQ_ED_LOC("Sub_AutoStage", "(Auto-assigned Stage Tag)");
}

const FSlateBrush* SGraphNode_SDQ::GetCachedAvatarBrush() const
{
	if (CachedAvatarBrush.IsValid())
	{
		if (CachedAvatarTexture.IsValid()) return CachedAvatarBrush.Get();
		CachedAvatarBrush->SetResourceObject(nullptr);
	}
	return FSDQ_EditorStyle::GetBrush(CachedFallbackAvatarBrushKey);
}

int32 SGraphNode_SDQ::RegisterOwnedIconBrush(UTexture2D* Texture, const FVector2D& Size)
{
	if (!IsValid(Texture)) return INDEX_NONE;
	FOwnedIconBrush& Entry = OwnedIconBrushes.AddDefaulted_GetRef();
	Entry.Texture = Texture;
	Entry.Brush = MakeShared<FSlateImageBrush>(Texture, Size);
	return OwnedIconBrushes.Num() - 1;
}

const FSlateBrush* SGraphNode_SDQ::GetListKindFallbackIcon(ESDQ_StructListKind ListKind)
{
	if (ListKind == ESDQ_StructListKind::Action) return FSDQ_EditorStyle::GetBrush(TEXT("SDQ.Icon.Action"));
	if (ListKind == ESDQ_StructListKind::FailureCondition) return FAppStyle::GetBrush("Icons.Error");
	return FAppStyle::GetBrush("Icons.Filter");
}

const FSlateBrush* SGraphNode_SDQ::GetOwnedIconBrushOrFallback(int32 BrushIndex, ESDQ_StructListKind ListKind) const
{
	if (OwnedIconBrushes.IsValidIndex(BrushIndex))
	{
		const FOwnedIconBrush& Entry = OwnedIconBrushes[BrushIndex];
		if (Entry.Brush.IsValid())
		{
			if (Entry.Texture.IsValid()) return Entry.Brush.Get();
			Entry.Brush->SetResourceObject(nullptr);
		}
	}
	return GetListKindFallbackIcon(ListKind);
}

FSlateColor SGraphNode_SDQ::GetOwnedIconTintOrFallback(int32 BrushIndex, FName FallbackTintKey) const
{
	if (OwnedIconBrushes.IsValidIndex(BrushIndex) && OwnedIconBrushes[BrushIndex].Texture.IsValid()) return FSlateColor(FLinearColor::White);
	return FSlateColor(FSDQ_EditorStyle::GetColor(FallbackTintKey));
}

TSharedRef<SWidget> SGraphNode_SDQ::CreateTitleWidget(TSharedPtr<SNodeTitle> NodeTitle)
{
	TSharedRef<SWidget> BaseTitleWidget = SGraphNode::CreateTitleWidget(NodeTitle);

	USDQ_EditorGraphNode* Node = GetSDQNode();
	if (!Node) return BaseTitleWidget;

	RefreshCachedTitleVisuals(Node);

	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 8.0f, 0.0f)
		[
			SNew(SBox)
			.WidthOverride(26.0f)
			.HeightOverride(26.0f)
			[
				SNew(SBorder)
				.BorderImage(SDQNodeUI::CardBrush())
				.BorderBackgroundColor(SDQNodeUI::Col(TEXT("SDQ.Surface.0")))
				.Padding(3.0f)
				[
					SNew(SImage)
					.Image(this, &SGraphNode_SDQ::GetCachedAvatarBrush)
				]
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				BaseTitleWidget
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 1.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(CachedSubtitleText)
				.Font(FAppStyle::GetFontStyle("SmallFont"))
				.ColorAndOpacity(FSlateColor(SDQNodeUI::Col(TEXT("SDQ.Text.Secondary"))))
			]
		];
}

TSharedRef<SWidget> SGraphNode_SDQ::CreateTitleRightWidget()
{
	USDQ_EditorGraphNode* Node = GetSDQNode();
	if (!Node) return SNullWidget::NullWidget;

	TSharedRef<SHorizontalBox> RightBox = SNew(SHorizontalBox);

	auto AddBadge = [&RightBox](const TSharedRef<SWidget>& Badge)
	{
		RightBox->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)[Badge];
	};

	if (Node->bDefaultEntry)
	{
		AddBadge(SDQNodeUI::MakeChip(
			Node->GraphKind == ESDQ_EditorGraphKind::Dialogue ? SDQ_ED_LOC("Badge_Entry", "Start") : SDQ_ED_LOC("Badge_Initial", "Initial"),
			TEXT("SDQ.Accent.Entry"), TEXT("SDQ.Text.Primary"), FAppStyle::GetBrush("Icons.Play"),
			Node->GraphKind == ESDQ_EditorGraphKind::Dialogue ? SDQ_ED_TIP("Badge_Entry", "Default entry node of this dialogue") : SDQ_ED_TIP("Badge_Initial", "Initial stage of this quest")));
	}

	if (Node->GraphKind == ESDQ_EditorGraphKind::Quest)
	{
		if (Node->QuestStateIfReached == ESDQ_QuestState::Succeeded)
		{
			AddBadge(SDQNodeUI::MakeChip(SDQ_ED_LOC("Badge_Success", "Success"), TEXT("SDQ.Accent.Terminal.Success"), TEXT("SDQ.Text.Primary"), FAppStyle::GetBrush("Icons.Check")));
		}
		else if (Node->QuestStateIfReached == ESDQ_QuestState::Failed)
		{
			AddBadge(SDQNodeUI::MakeChip(SDQ_ED_LOC("Badge_Fail", "Failed"), TEXT("SDQ.Accent.Terminal.Fail"), TEXT("SDQ.Text.Primary"), FAppStyle::GetBrush("Icons.Error")));
		}
	}

	if (Node->GraphKind == ESDQ_EditorGraphKind::Dialogue)
	{
		RightBox->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(SCheckBox)
				.IsChecked(Node->bAutoSkip ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
				.OnCheckStateChanged(this, &SGraphNode_SDQ::OnAutoSkipToggled)
				.ToolTipText(SDQ_ED_TIP("Btn_AutoSkip", "Silently executes without opening dialogue UI"))
				[
					SNew(STextBlock)
					.Text(SDQ_ED_LOC("Btn_AutoSkip", "Auto Skip"))
					.Font(FAppStyle::GetFontStyle("SmallFont"))
					.ColorAndOpacity(FSlateColor(SDQNodeUI::Col(Node->bAutoSkip ? TEXT("SDQ.Accent.AutoSkip") : TEXT("SDQ.Text.Secondary"))))
				]
			];
	}

	RightBox->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.ContentPadding(FMargin(2.0f))
			.ToolTipText(SDQ_ED_TIP("Btn_ToggleCollapse", "Collapse / expand this node"))
			.OnClicked(this, &SGraphNode_SDQ::OnToggleNodeCollapsed)
			[
				SNew(SBox)
				.WidthOverride(14.0f)
				.HeightOverride(14.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush(Node->bEditorCollapsed ? "Icons.ChevronRight" : "Icons.ChevronDown"))
					.ColorAndOpacity(FSlateColor(SDQNodeUI::Col(TEXT("SDQ.Text.Primary"))))
				]
			]
		];

	return RightBox;
}

void SGraphNode_SDQ::CreatePinWidgets()
{
	// The engine creates pin widgets before CreateBelowPinControls(), so the body (which owns the pin slots) must be built first.
	OwnedIconBrushes.Reset();
	OutputPinSlots.Reset();
	BuiltBody.Reset();
	if (USDQ_EditorGraphNode* Node = GetSDQNode())
	{
		BuiltBody = Node->GraphKind == ESDQ_EditorGraphKind::Dialogue ? CreateDialogueBodyWidget(Node) : CreateQuestBodyWidget(Node);
	}
	SGraphNode::CreatePinWidgets();
}

void SGraphNode_SDQ::AddPin(const TSharedRef<SGraphPin>& PinToAdd)
{
	const UEdGraphPin* Pin = PinToAdd->GetPinObj();
	if (Pin && Pin->Direction == EGPD_Output)
	{
		if (const TSharedPtr<SBox>* Slot = OutputPinSlots.Find(Pin->PinName))
		{
			PinToAdd->SetOwner(SharedThis(this));
			PinToAdd->SetShowLabel(false);
			(*Slot)->SetContent(PinToAdd);
			OutputPins.Add(PinToAdd);
			return;
		}
	}
	SGraphNode::AddPin(PinToAdd);
}

void SGraphNode_SDQ::CreateBelowPinControls(TSharedPtr<SVerticalBox> MainBox)
{
	if (!MainBox.IsValid() || !BuiltBody.IsValid()) return;

	MainBox->AddSlot()
		.AutoHeight()
		.Padding(FMargin(6.0f, 2.0f, 6.0f, 6.0f))
		[
			SNew(SBox)
			.MinDesiredWidth(360.0f)
			[
				BuiltBody.ToSharedRef()
			]
		];
	BuiltBody.Reset();
}

TSharedRef<SWidget> SGraphNode_SDQ::MakePinSlot(FName PinName)
{
	TSharedRef<SBox> Slot = SNew(SBox)
		.MinDesiredWidth(18.0f)
		.MinDesiredHeight(18.0f)
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center);
	OutputPinSlots.Add(PinName, Slot);
	return Slot;
}

TSharedRef<SWidget> SGraphNode_SDQ::MakeSectionToggle(const FSectionKey& SectionKey, const TSharedRef<SWidget>& ControlledContent)
{
	const USDQ_EditorGraphNode* Node = GetSDQNode();
	const UObject* GraphContext = Node ? Node->GetGraph() : nullptr;
	const bool bInitiallyExpanded = SDQNodeUI::IsSectionExpanded(GraphContext, SectionKey);
	ControlledContent->SetVisibility(bInitiallyExpanded ? EVisibility::Visible : EVisibility::Collapsed);

	TSharedRef<SImage> ChevronImage = SNew(SImage)
		.Image(FAppStyle::GetBrush(bInitiallyExpanded ? "Icons.ChevronDown" : "Icons.ChevronRight"))
		.ColorAndOpacity(FSlateColor(SDQNodeUI::Col(TEXT("SDQ.Text.Secondary"))));

	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.ContentPadding(FMargin(1.0f, 0.0f))
		.Visibility(this, &SGraphNode_SDQ::GetFullVisibility)
		.ToolTipText(SDQ_ED_TIP("Btn_ToggleSection", "Show / hide the details of this section"))
		.OnClicked(this, &SGraphNode_SDQ::OnSectionToggleClicked, SectionKey, TWeakPtr<SWidget>(ControlledContent), TWeakPtr<SImage>(ChevronImage))
		[
			SNew(SBox)
			.WidthOverride(12.0f)
			.HeightOverride(12.0f)
			[
				ChevronImage
			]
		];
}

FReply SGraphNode_SDQ::OnSectionToggleClicked(FSectionKey SectionKey, TWeakPtr<SWidget> ControlledContentWeak, TWeakPtr<SImage> ChevronImageWeak)
{
	const USDQ_EditorGraphNode* Node = GetSDQNode();
	const UObject* GraphContext = Node ? Node->GetGraph() : nullptr;
	const bool bNextExpanded = !SDQNodeUI::IsSectionExpanded(GraphContext, SectionKey);
	SDQNodeUI::SetSectionExpanded(GraphContext, SectionKey, bNextExpanded);

	if (const TSharedPtr<SWidget> Content = ControlledContentWeak.Pin())
	{
		Content->SetVisibility(bNextExpanded ? EVisibility::Visible : EVisibility::Collapsed);
	}
	if (const TSharedPtr<SImage> Chevron = ChevronImageWeak.Pin())
	{
		Chevron->SetImage(FAppStyle::GetBrush(bNextExpanded ? "Icons.ChevronDown" : "Icons.ChevronRight"));
	}
	return FReply::Handled();
}

TSharedRef<SWidget> SGraphNode_SDQ::CreateInstancedStructListWidget(
	const FText& HeaderTitle,
	FSDQ_StructArrayGetter ArrayGetter,
	ESDQ_StructListKind ListKind,
	const FText& AddButtonText,
	FName SectionId)
{
	const USDQ_EditorGraphNode* Node = GetSDQNode();
	const FSectionKey SectionKey = SDQNodeUI::MakeSectionKey(Node ? Node->ModelGuid : FGuid(), SectionId);
	const TArray<FInstancedStruct>* Items = ArrayGetter ? ArrayGetter() : nullptr;
	const int32 ItemCount = Items ? Items->Num() : 0;

	const bool bIsAction = ListKind == ESDQ_StructListKind::Action;
	const bool bIsFailCond = ListKind == ESDQ_StructListKind::FailureCondition;
	const TCHAR* ChipBgKey = bIsAction ? TEXT("SDQ.Chip.Action") : (bIsFailCond ? TEXT("SDQ.Chip.Failure") : TEXT("SDQ.Chip.Condition"));
	const TCHAR* ChipTextKey = bIsAction ? TEXT("SDQ.Chip.Action.Text") : (bIsFailCond ? TEXT("SDQ.Chip.Failure.Text") : TEXT("SDQ.Chip.Condition.Text"));
	const FSlateBrush* ListIcon = GetListKindFallbackIcon(ListKind);

	TSharedRef<SVerticalBox> Container = SNew(SVerticalBox);
	TSharedRef<SVerticalBox> ItemsBox = SNew(SVerticalBox);

	// Header: [toggle] [icon] Title (count) ......... [+ add]
	Container->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 1.0f, 0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 3.0f, 0.0f)
			[
				MakeSectionToggle(SectionKey, ItemsBox)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SBox)
				.WidthOverride(12.0f)
				.HeightOverride(12.0f)
				[
					SNew(SImage)
					.Image(ListIcon)
					.ColorAndOpacity(FSlateColor(SDQNodeUI::Col(ChipTextKey)))
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("StructListHeaderFmt", "{0} ({1})"), HeaderTitle, FText::AsNumber(ItemCount)))
				.Font(FAppStyle::GetFontStyle("SmallFont"))
				.ColorAndOpacity(FSlateColor(SDQNodeUI::Col(ChipTextKey)))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.HAlign(HAlign_Right)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ContentPadding(FMargin(0.0f))
				.ToolTipText(FText::Format(SDQ_ED_TIP("Btn_AddStructFmt", "Add new {0}"), HeaderTitle))
				.OnClicked(this, &SGraphNode_SDQ::OnAddStructButtonClicked, ArrayGetter, ListKind, SectionKey)
				[
					SDQNodeUI::MakeChip(AddButtonText, ChipBgKey, ChipTextKey, FAppStyle::GetBrush("Icons.Plus"))
				]
			]
		];

	// Items (visibility driven directly by MakeSectionToggle)
	for (int32 ItemIdx = 0; ItemIdx < ItemCount; ++ItemIdx)
	{
		const FInstancedStruct& Item = (*Items)[ItemIdx];
		UTexture2D* ResolvedIcon = SDQGraphNodeInternal::ResolveIconFromStruct(Item);
		const int32 OwnedBrushIdx = RegisterOwnedIconBrush(ResolvedIcon, FVector2D(14.0f, 14.0f));

		TSharedRef<SImage> ItemIconWidget = (OwnedBrushIdx != INDEX_NONE)
			? SNew(SImage)
				.Image(this, &SGraphNode_SDQ::GetOwnedIconBrushOrFallback, OwnedBrushIdx, ListKind)
				.ColorAndOpacity(this, &SGraphNode_SDQ::GetOwnedIconTintOrFallback, OwnedBrushIdx, FName(ChipTextKey))
			: SNew(SImage)
				.Image(ListIcon)
				.ColorAndOpacity(FSlateColor(SDQNodeUI::Col(ChipTextKey)));

		ItemsBox->AddSlot()
			.AutoHeight()
			.Padding(1.0f, 1.5f)
			[
				SNew(SBorder)
				.BorderImage(SDQNodeUI::CardBrush())
				.BorderBackgroundColor(SDQNodeUI::Col(ChipBgKey))
				.Padding(FMargin(5.0f, 2.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(SBox)
						.WidthOverride(14.0f)
						.HeightOverride(14.0f)
						[
							ItemIconWidget
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(GetStructDisplayName(Item))
						.Font(FAppStyle::GetFontStyle("SmallFont"))
						.ColorAndOpacity(FSlateColor(SDQNodeUI::Col(TEXT("SDQ.Text.Primary"))))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(4.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(1.0f))
						.ToolTipText(SDQ_ED_TIP("Btn_RemoveItem", "Remove this item"))
						.OnClicked(this, &SGraphNode_SDQ::OnRemoveStructItemClicked, ArrayGetter, ItemIdx)
						[
							SNew(SBox)
							.WidthOverride(12.0f)
							.HeightOverride(12.0f)
							[
								SNew(SImage)
								.Image(FAppStyle::GetBrush("Icons.Delete"))
								.ColorAndOpacity(FSlateColor(SDQNodeUI::Col(TEXT("SDQ.Icon.Delete"))))
							]
						]
					]
				]
			];
	}

	Container->AddSlot().AutoHeight()[ItemsBox];

	// The whole list is an editing affordance: hide it in compact mode.
	Container->SetVisibility(TAttribute<EVisibility>::CreateSP(this, &SGraphNode_SDQ::GetFullVisibility));
	return Container;
}

FReply SGraphNode_SDQ::OnAddStructButtonClicked(FSDQ_StructArrayGetter ArrayGetter, ESDQ_StructListKind ListKind, FSectionKey SectionKey)
{
	FMenuBuilder MenuBuilder(true, nullptr);
	const TArray<UScriptStruct*> Structs = ListKind == ESDQ_StructListKind::Action ? GetAvailableActionStructs() : GetAvailableConditionStructs();

	for (UScriptStruct* Struct : Structs)
	{
		if (!IsValid(Struct)) continue;
		const FName StructKey = FName(*FString::Printf(TEXT("Struct_%s"), *Struct->GetName()));
		FText Label = FSDQ_EditorLoc::GetText(StructKey, Struct->GetDisplayNameText());
		if (Label.IsEmpty()) Label = FText::FromName(Struct->GetFName());
		const FText Tooltip = FSDQ_EditorLoc::GetTooltip(StructKey, Struct->GetToolTipText());

		MenuBuilder.AddMenuEntry(
			Label,
			Tooltip,
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateSP(this, &SGraphNode_SDQ::OnSelectStructType, ArrayGetter, TWeakObjectPtr<UScriptStruct>(Struct), SectionKey))
		);
	}

	FSlateApplication::Get().PushMenu(
		AsShared(),
		FWidgetPath(),
		MenuBuilder.MakeWidget(),
		FSlateApplication::Get().GetCursorPos(),
		FPopupTransitionEffect(FPopupTransitionEffect::ContextMenu)
	);
	return FReply::Handled();
}

void SGraphNode_SDQ::OnSelectStructType(FSDQ_StructArrayGetter ArrayGetter, TWeakObjectPtr<UScriptStruct> SelectedStructWeak, FSectionKey SectionKey)
{
	UScriptStruct* SelectedStruct = SelectedStructWeak.Get();
	if (!ArrayGetter || !IsValid(SelectedStruct)) return;
	USDQ_EditorGraphNode* Node = GetSDQNode();
	if (!Node) return;
	TArray<FInstancedStruct>* TargetArray = ArrayGetter();
	if (!TargetArray) return;

	const FScopedTransaction Transaction(LOCTEXT("AddStructInstance", "Add SDQ Feature"));
	Node->Modify();
	TargetArray = ArrayGetter();
	if (!TargetArray) return;
	FInstancedStruct NewInstance;
	NewInstance.InitializeAs(SelectedStruct);
	TargetArray->Add(NewInstance);

	// Show the freshly added item right away.
	SDQNodeUI::SetSectionExpanded(Node->GetGraph(), SectionKey, true);
	CommitNodeEdit();
}

FReply SGraphNode_SDQ::OnRemoveStructItemClicked(FSDQ_StructArrayGetter ArrayGetter, int32 Index)
{
	if (!ArrayGetter) return FReply::Handled();
	USDQ_EditorGraphNode* Node = GetSDQNode();
	if (!Node) return FReply::Handled();
	TArray<FInstancedStruct>* TargetArray = ArrayGetter();
	if (!TargetArray || !TargetArray->IsValidIndex(Index)) return FReply::Handled();

	const FScopedTransaction Transaction(LOCTEXT("RemoveStructInstance", "Remove SDQ Feature"));
	Node->Modify();
	TargetArray = ArrayGetter();
	if (!TargetArray || !TargetArray->IsValidIndex(Index)) return FReply::Handled();
	TargetArray->RemoveAt(Index);
	CommitNodeEdit();
	return FReply::Handled();
}

FReply SGraphNode_SDQ::OnToggleNodeCollapsed()
{
	USDQ_EditorGraphNode* Node = GetSDQNode();
	if (!Node) return FReply::Handled();

	const FScopedTransaction Transaction(LOCTEXT("ToggleNodeCollapse", "Toggle Node Collapse"));
	Node->Modify();
	Node->bEditorCollapsed = !Node->bEditorCollapsed;
	CommitNodeEdit();
	return FReply::Handled();
}

void SGraphNode_SDQ::CommitNodeEdit()
{
	USDQ_EditorGraphNode* Node = GetSDQNode();
	if (!Node) return;

	UpdateGraphNode();
	if (UEdGraph* Graph = Node->GetGraph()) Graph->NotifyNodeChanged(Node);
}

void SGraphNode_SDQ::OnOptionLockedReasonCommitted(const FText& NewText, ETextCommit::Type CommitInfo, FGuid OptionGuid)
{
	if (CommitInfo == ETextCommit::OnCleared) return;
	USDQ_EditorGraphNode* Node = GetSDQNode();
	FSDQ_DialogueOption* Option = SDQStructGetters::FindOption(Node, OptionGuid);
	if (!Option || Option->LockedReasonText.EqualTo(NewText)) return;

	const FScopedTransaction Transaction(LOCTEXT("CommitLockedReason", "Edit Locked Reason"));
	Node->Modify();
	Option = SDQStructGetters::FindOption(Node, OptionGuid);
	if (!Option) return;
	Option->LockedReasonText = NewText;
	CommitNodeEdit();
}

void SGraphNode_SDQ::OnOptionTrackReadToggled(ECheckBoxState NewState, FGuid OptionGuid)
{
	USDQ_EditorGraphNode* Node = GetSDQNode();
	FSDQ_DialogueOption* Option = SDQStructGetters::FindOption(Node, OptionGuid);
	const bool bNewChecked = (NewState == ECheckBoxState::Checked);
	if (!Option || Option->bTrackReadState == bNewChecked) return;

	const FScopedTransaction Transaction(LOCTEXT("ToggleTrackRead", "Toggle Track Read State"));
	Node->Modify();
	Option = SDQStructGetters::FindOption(Node, OptionGuid);
	if (!Option) return;
	Option->bTrackReadState = bNewChecked;
	CommitNodeEdit();
}

FReply SGraphNode_SDQ::OnAddOptionClicked()
{
	USDQ_EditorGraphNode* Node = GetSDQNode();
	if (!Node) return FReply::Handled();
	Node->AddDialogueOption();
	return FReply::Handled();
}

FReply SGraphNode_SDQ::OnRemoveOptionClicked(FGuid OptionGuid)
{
	USDQ_EditorGraphNode* Node = GetSDQNode();
	const int32 OptionIndex = SDQStructGetters::FindOptionIndex(Node, OptionGuid);
	if (OptionIndex == INDEX_NONE) return FReply::Handled();
	Node->RemoveDialogueOption(OptionIndex);
	return FReply::Handled();
}

FReply SGraphNode_SDQ::OnAddTransitionClicked()
{
	USDQ_EditorGraphNode* Node = GetSDQNode();
	if (!Node) return FReply::Handled();
	Node->AddQuestTransition();
	return FReply::Handled();
}

FReply SGraphNode_SDQ::OnRemoveTransitionClicked(FGuid TransitionGuid)
{
	USDQ_EditorGraphNode* Node = GetSDQNode();
	const int32 TransitionIndex = SDQStructGetters::FindTransitionIndex(Node, TransitionGuid);
	if (TransitionIndex == INDEX_NONE) return FReply::Handled();
	Node->RemoveQuestTransition(TransitionIndex);
	return FReply::Handled();
}

void SGraphNode_SDQ::OnDialogueTextCommitted(const FText& NewText, ETextCommit::Type CommitInfo)
{
	if (CommitInfo == ETextCommit::OnCleared) return;
	USDQ_EditorGraphNode* Node = GetSDQNode();
	if (!Node || Node->DialogueText.EqualTo(NewText)) return;

	const FScopedTransaction Transaction(LOCTEXT("CommitDialogueText", "Edit Dialogue Text"));
	Node->Modify();
	Node->DialogueText = NewText;
	CommitNodeEdit();
}

void SGraphNode_SDQ::OnDirectiveTextCommitted(const FText& NewText, ETextCommit::Type CommitInfo)
{
	if (CommitInfo == ETextCommit::OnCleared) return;
	USDQ_EditorGraphNode* Node = GetSDQNode();
	if (!Node || Node->ShortDirective.EqualTo(NewText)) return;

	const FScopedTransaction Transaction(LOCTEXT("CommitDirectiveText", "Edit Directive Text"));
	Node->Modify();
	Node->ShortDirective = NewText;
	CommitNodeEdit();
}

void SGraphNode_SDQ::OnOptionTextCommitted(const FText& NewText, ETextCommit::Type CommitInfo, FGuid OptionGuid)
{
	if (CommitInfo == ETextCommit::OnCleared) return;
	USDQ_EditorGraphNode* Node = GetSDQNode();
	const int32 OptionIndex = SDQStructGetters::FindOptionIndex(Node, OptionGuid);
	if (OptionIndex == INDEX_NONE) return;
	if (Node->DialogueOptions[OptionIndex].OptionText.EqualTo(NewText)) return;

	const FScopedTransaction Transaction(LOCTEXT("CommitOptionText", "Edit Option Text"));
	Node->Modify();
	const int32 ResolvedIdx = SDQStructGetters::FindOptionIndex(Node, OptionGuid);
	if (ResolvedIdx == INDEX_NONE) return;
	Node->DialogueOptions[ResolvedIdx].OptionText = NewText;

	if (UEdGraphPin* OptionPin = Node->FindOptionPin(OptionGuid))
	{
		OptionPin->PinFriendlyName = NewText.IsEmpty()
			? FSDQ_EditorLoc::Format(TEXT("Pin_OptionFmt"), INVTEXT("Option {0}"), FText::AsNumber(ResolvedIdx + 1))
			: NewText;
	}

	CommitNodeEdit();
}

void SGraphNode_SDQ::OnAutoSkipToggled(ECheckBoxState NewState)
{
	USDQ_EditorGraphNode* Node = GetSDQNode();
	const bool bNewChecked = (NewState == ECheckBoxState::Checked);
	if (!Node || Node->bAutoSkip == bNewChecked) return;

	const FScopedTransaction Transaction(LOCTEXT("ToggleAutoSkip", "Toggle Auto Skip"));
	Node->Modify();
	Node->bAutoSkip = bNewChecked;
	CommitNodeEdit();
}

void SGraphNode_SDQ::OnTimeLimitValueCommitted(float NewValue, ETextCommit::Type CommitInfo)
{
	if (CommitInfo == ETextCommit::OnCleared) return;
	USDQ_EditorGraphNode* Node = GetSDQNode();
	if (!Node) return;

	const float ClampedLimit = FMath::IsFinite(NewValue) ? FMath::Max(0.0f, NewValue) : 0.0f;
	if (FMath::IsNearlyEqual(Node->TimeLimit, ClampedLimit)) return;

	const FScopedTransaction Transaction(LOCTEXT("EditTimeLimit", "Edit Quest Time Limit"));
	Node->Modify();
	Node->TimeLimit = ClampedLimit;
	CommitNodeEdit();
}

TArray<UScriptStruct*> SGraphNode_SDQ::GetAvailableActionStructs()
{
	return SDQGraphNodeInternal::GetAvailableStructsCached(SDQGraphNodeInternal::GActionStructCache, FSDQ_DialogueActionBase::StaticStruct());
}

TArray<UScriptStruct*> SGraphNode_SDQ::GetAvailableConditionStructs()
{
	return SDQGraphNodeInternal::GetAvailableStructsCached(SDQGraphNodeInternal::GConditionStructCache, FSDQ_DialogueConditionBase::StaticStruct());
}

FText SGraphNode_SDQ::GetStructDisplayName(const FInstancedStruct& Item)
{
	return SDQ::StructSummary::GetStructDisplayName(Item);
}

#undef LOCTEXT_NAMESPACE
