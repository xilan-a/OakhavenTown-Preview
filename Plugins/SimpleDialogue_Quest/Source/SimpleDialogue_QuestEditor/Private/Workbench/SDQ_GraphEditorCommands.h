// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"

/** Custom commands + shortcuts for the SDQ dialogue/quest graph editor. */
class FSDQ_GraphEditorCommands : public TCommands<FSDQ_GraphEditorCommands>
{
public:
	FSDQ_GraphEditorCommands();

	virtual void RegisterCommands() override;

	TSharedPtr<FUICommandInfo> AutoLayout;
	TSharedPtr<FUICommandInfo> FindInGraph;
	TSharedPtr<FUICommandInfo> JumpToEntry;
	TSharedPtr<FUICommandInfo> FrameAll;
	TSharedPtr<FUICommandInfo> ValidateNow;
	TSharedPtr<FUICommandInfo> StartPreview;
	TSharedPtr<FUICommandInfo> CollapseAllNodes;
	TSharedPtr<FUICommandInfo> ExpandAllNodes;
	TSharedPtr<FUICommandInfo> ToggleNodeCollapse;
};
