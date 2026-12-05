// Copyright @Xilan

#include "Workbench/SDQ_GraphEditorCommands.h"

#include "Framework/Commands/UICommandInfo.h"
#include "InputCoreTypes.h"
#include "Workbench/Style/SDQ_EditorStyle.h"

#define LOCTEXT_NAMESPACE "SDQGraphEditorCommands"

FSDQ_GraphEditorCommands::FSDQ_GraphEditorCommands()
	: TCommands<FSDQ_GraphEditorCommands>(
		TEXT("SDQGraphEditor"),
		LOCTEXT("SDQGraphEditorCommands", "SDQ Graph Editor"),
		NAME_None,
		FSDQ_EditorStyle::GetStyleSetName())
{
}

void FSDQ_GraphEditorCommands::RegisterCommands()
{
	UI_COMMAND(AutoLayout, "Auto Layout", "Arrange nodes left-to-right by flow (selected nodes only if 2+ are selected).", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control | EModifierKey::Shift, EKeys::L));
	UI_COMMAND(FindInGraph, "Find", "Search node IDs, speakers, dialogue text, options and directives.", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control, EKeys::F));
	UI_COMMAND(JumpToEntry, "Go To Entry", "Jump to the default entry node / initial stage.", EUserInterfaceActionType::Button, FInputChord(EKeys::Home));
	UI_COMMAND(FrameAll, "Frame All", "Zoom the graph to fit all nodes.", EUserInterfaceActionType::Button, FInputChord());
	UI_COMMAND(ValidateNow, "Validate", "Run validation now and show the results.", EUserInterfaceActionType::Button, FInputChord(EKeys::F7));
	UI_COMMAND(StartPreview, "Preview", "Walk through the dialogue inside the editor.", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Alt, EKeys::P));
	UI_COMMAND(CollapseAllNodes, "Collapse All", "Collapse every node to its compact form.", EUserInterfaceActionType::Button, FInputChord());
	UI_COMMAND(ExpandAllNodes, "Expand All", "Expand every node.", EUserInterfaceActionType::Button, FInputChord());
	UI_COMMAND(ToggleNodeCollapse, "Toggle Collapse", "Collapse or expand the selected nodes.", EUserInterfaceActionType::Button, FInputChord());
}

#undef LOCTEXT_NAMESPACE
