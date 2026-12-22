#include "PBZCombatEditorModule.h"
#include "ComboEditor/CombatComboGraphPanelFactory.h"
#include "Monitor/SCombatMonitorPanel.h"
#include "EdGraphUtilities.h"
#include "Framework/Docking/TabManager.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

DEFINE_LOG_CATEGORY(LogPBZCombatEditor);

#define LOCTEXT_NAMESPACE "PBZCombatEditor"

void FPBZCombatEditorModule::StartupModule()
{
	// 注册阶段 5 连招树节点与连线绘制工厂
	ComboNodeFactory = MakeShared<FCombatComboGraphNodeFactory>();
	ComboConnectionFactory = MakeShared<FCombatComboPinConnectionFactory>();
	FEdGraphUtilities::RegisterVisualNodeFactory(ComboNodeFactory);
	FEdGraphUtilities::RegisterVisualPinConnectionFactory(ComboConnectionFactory);

	// 注册独立调试监视器 PBZ Combat Monitor Nomad Tab
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		SCombatMonitorPanel::TabId,
		FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
		{
			return SNew(SDockTab)
				.TabRole(ETabRole::NomadTab)
				[
					SNew(SCombatMonitorPanel)
				];
		}))
		.SetDisplayName(LOCTEXT("CombatMonitorTabTitle", "PBZ Combat Monitor"))
		.SetTooltipText(LOCTEXT("CombatMonitorTabTip", "打开 GAS 动作战斗实时状态机/属性/窗口监视器"))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetDeveloperToolsDebugCategory());

	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FPBZCombatEditorModule::RegisterMenus));

	UE_LOG(LogPBZCombatEditor, Display, TEXT("PBZCombatEditor started (Skill Timeline Editor + Combo Tree Graph Editor + Combat Monitor registered)."));
}

void FPBZCombatEditorModule::ShutdownModule()
{
	UToolMenus::UnRegisterStartupCallback(this);
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(SCombatMonitorPanel::TabId);

	if (ComboNodeFactory.IsValid())
	{
		FEdGraphUtilities::UnregisterVisualNodeFactory(ComboNodeFactory);
		ComboNodeFactory.Reset();
	}
	if (ComboConnectionFactory.IsValid())
	{
		FEdGraphUtilities::UnregisterVisualPinConnectionFactory(ComboConnectionFactory);
		ComboConnectionFactory.Reset();
	}
}

void FPBZCombatEditorModule::RegisterMenus()
{
	if (UToolMenu* ToolsMenu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools"))
	{
		FToolMenuSection& Section = ToolsMenu->FindOrAddSection("PBZCombat");
		Section.Label = LOCTEXT("PBZCombatMenuSec", "PBZ Combat");
		Section.AddMenuEntry(
			"OpenPBZCombatMonitor",
			LOCTEXT("OpenCombatMonitorLabel", "PBZ Combat Monitor"),
			LOCTEXT("OpenCombatMonitorTip", "打开实时动作战斗状态机、血量/架势与窗口监视面板"),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([]()
			{
				FGlobalTabmanager::Get()->TryInvokeTab(SCombatMonitorPanel::TabId);
			}))
		);
	}
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FPBZCombatEditorModule, PBZCombatEditor)
