#if WITH_DEV_AUTOMATION_TESTS

#include "ComboEditor/CombatComboEditorToolkit.h"
#include "ComboEditor/CombatComboGraph.h"
#include "ComboEditor/CombatComboGraphNode.h"
#include "Monitor/SCombatMonitorPanel.h"
#include "Combo/CombatComboConfig.h"
#include "Combo/CombatComboTypes.h"
#include "CombatTags.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "ImageUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SWindow.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPBZCombatPhase5ComboEditorTest,
	"PBZCombatEditor.Phase5.ComboTreeAndMonitorWorkflow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPBZCombatPhase5ComboEditorTest::RunTest(const FString& Parameters)
{
	if (!TestNotNull(TEXT("GEditor is available"), GEditor))
	{
		return false;
	}
	UAssetEditorSubsystem* AssetSub = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!TestNotNull(TEXT("AssetEditorSubsystem available"), AssetSub))
	{
		return false;
	}

	// 1. 复制真实 DA_Combo_HeiMoShang 与 DT_ComboDefinitions 到瞬态包，绝不污染磁盘资产
	UCombatComboConfig* SrcCfg = LoadObject<UCombatComboConfig>(
		nullptr, TEXT("/Game/Combat/Data/DA_Combo_HeiMoShang.DA_Combo_HeiMoShang"));
	if (!TestNotNull(TEXT("Loaded real DA_Combo_HeiMoShang"), SrcCfg) || !TestNotNull(TEXT("Loaded DT_ComboDefinitions"), SrcCfg->NodesTable.Get()))
	{
		return false;
	}

	UDataTable* TempDT = DuplicateObject<UDataTable>(SrcCfg->NodesTable, GetTransientPackage(), TEXT("DT_Combo_Phase5TestCopy"));
	UCombatComboConfig* TempCfg = DuplicateObject<UCombatComboConfig>(SrcCfg, GetTransientPackage(), TEXT("DA_Combo_Phase5TestCopy"));
	TempCfg->NodesTable = TempDT;
	TempDT->SetFlags(RF_Transactional);
	TempCfg->SetFlags(RF_Transactional);

	// 2. 通过 AssetEditorSubsystem 打开 DA_Combo，验证路由到自定义可视化连招树编辑器
	TestTrue(TEXT("OpenEditorForAsset succeeded for UCombatComboConfig"), AssetSub->OpenEditorForAsset(TempCfg));
	IAssetEditorInstance* RawInst = AssetSub->FindEditorForAsset(TempCfg, false);
	if (!TestNotNull(TEXT("FindEditorForAsset returned combo toolkit"), RawInst))
	{
		return false;
	}
	TestEqual(TEXT("Opened custom PBZCombatComboEditor toolkit"), RawInst->GetEditorName(), FCombatComboEditorToolkit::ToolkitFName);

	FCombatComboEditorToolkit* Toolkit = static_cast<FCombatComboEditorToolkit*>(RawInst);
	UCombatComboGraph* Graph = Toolkit->GetComboGraph();
	if (!TestNotNull(TEXT("ComboGraph created"), Graph))
	{
		AssetSub->CloseAllEditorsForAsset(TempCfg);
		return false;
	}

	// 3. 验证 21 个正式节点、自动折叠紫色引用节点与 ⇄ 跳转边均已正确生成
	int32 StateCount = 0, RefCount = 0, EdgeCount = 0;
	for (UEdGraphNode* N : Graph->Nodes)
	{
		if (Cast<UCombatComboGraphNode_State>(N)) ++StateCount;
		else if (Cast<UCombatComboGraphNode_Reference>(N)) ++RefCount;
		else if (Cast<UCombatComboGraphNode_Transition>(N)) ++EdgeCount;
	}
	TestEqual(TEXT("21 real combo state nodes reconstructed from DT"), StateCount, 21);
	TestTrue(TEXT("Loop-back cycles automatically folded into purple Reference nodes (>= 8)"), RefCount >= 8);
	TestTrue(TEXT("Transition badge edge nodes created (>= 25)"), EdgeCount >= 25);

	// 4. 验证「节点图 -> DataTable」双向同步：新增一个技能节点并连出紫色引用节点，同步后 DT 行数增加且引用正确解析为真实 Tag
	UCombatComboGraphNode_State* NewNode = Toolkit->AddNewSkillNode();
	TestNotNull(TEXT("AddNewSkillNode created new state node"), NewNode);
	if (NewNode)
	{
		NewNode->RowName = TEXT("Attack_Phase5Test");
		NewNode->ComboTag = FGameplayTag::RequestGameplayTag(TEXT("CombatCombo.Node.HeiMoShang.Skill01"), false);
		NewNode->AbilityTag = FGameplayTag::RequestGameplayTag(TEXT("CombatCombo.Ability.HeiMoShang.Skill01"), false);

		const FGameplayTag TagA = FGameplayTag::RequestGameplayTag(TEXT("CombatCombo.Node.HeiMoShang.AttackA"), false);
		UCombatComboGraphNode_Reference* RefA = Graph->CreateReferenceNode(TagA, FVector2D(NewNode->NodePosX + 260, NewNode->NodePosY));
		FCombatComboTransition Tr;
		Tr.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Light;
		Tr.TargetComboTag = TagA;
		Tr.RequiredWindowTags.AddTag(PBZCombatTags::Combo_Window_Combo);
		Graph->ConnectNodes(NewNode, RefA, Tr);

		TestTrue(TEXT("SyncToDataTable succeeded"), Graph->SyncToDataTable());
		TestEqual(TEXT("DT row count grew to 22 after adding node"), TempDT->GetRowNames().Num(), 22);

		const FCombatComboNodeRow* WrittenRow = TempDT->FindRow<FCombatComboNodeRow>(TEXT("Attack_Phase5Test"), TEXT("Phase5Verify"), false);
		TestNotNull(TEXT("New row written back to DT_ComboDefinitions"), WrittenRow);
		if (WrittenRow)
		{
			TestEqual(TEXT("Reference node edge resolved to real TargetComboTag in DT"),
				WrittenRow->Transitions.Num() > 0 ? WrittenRow->Transitions[0].TargetComboTag : FGameplayTag(), TagA);
		}
	}

	// 5. 验证自动排版与 PIE 实时高亮状态切换
	Toolkit->AutoLayoutAndSync();
	const FGameplayTag TagA = FGameplayTag::RequestGameplayTag(TEXT("CombatCombo.Node.HeiMoShang.AttackA"), false);
	Graph->UpdatePIEHighlight(TagA, PBZCombatTags::Combo_Node_Entry, TagA, true);
	UCombatComboGraphNode_State* NodeA = Graph->FindStateNodeByTag(TagA);
	TestTrue(TEXT("PIE highlight lit up active AttackA node"), NodeA && NodeA->bIsPIEActive);

	AssetSub->CloseAllEditorsForAsset(TempCfg);
	TestNull(TEXT("Combo Editor closed cleanly"), AssetSub->FindEditorForAsset(TempCfg, false));

	// 6. 验证 PBZ Combat Monitor 独立调试面板注册与唤起
	TSharedPtr<SDockTab> MonitorTab = FGlobalTabmanager::Get()->TryInvokeTab(SCombatMonitorPanel::TabId);
	TestTrue(TEXT("PBZ Combat Monitor Nomad Tab invoked cleanly"), MonitorTab.IsValid());
	if (MonitorTab.IsValid())
	{
		MonitorTab->RequestCloseTab();
	}

	UE_LOG(LogTemp, Display, TEXT("PBZCOMBAT_PHASE5_EDITOR_TEST_PASS States=%d Refs=%d Edges=%d"), StateCount, RefCount, EdgeCount);
	return true;
}

// ----------------------------------------------------------------------------
// 视觉验收截图测试：在真实 GUI 编辑器中打开 DA_Combo_HeiMoShang 连招树编辑器并截取高清实拍图
// ----------------------------------------------------------------------------
namespace
{
class FCaptureComboTreeUICommand : public IAutomationLatentCommand
{
public:
	explicit FCaptureComboTreeUICommand(FAutomationTestBase* InTest) : Test(InTest) {}

	virtual bool Update() override
	{
		++TickCount;
		UAssetEditorSubsystem* Sub = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!Sub)
		{
			Test->AddError(TEXT("No AssetEditorSubsystem"));
			return true;
		}

		if (TickCount == 1)
		{
			WeaponKey = TEXT("HeiMoShang");
			FParse::Value(FCommandLine::Get(), TEXT("ComboWeapon="), WeaponKey);
			const FString AssetPath = FString::Printf(TEXT("/Game/Combat/Data/DA_Combo_%s.DA_Combo_%s"), *WeaponKey, *WeaponKey);
			Cfg = LoadObject<UCombatComboConfig>(nullptr, *AssetPath);
			if (!Cfg)
			{
				Test->AddError(FString::Printf(TEXT("Failed loading %s"), *AssetPath));
				return true;
			}
			Sub->OpenEditorForAsset(Cfg);
			if (IAssetEditorInstance* Inst = Sub->FindEditorForAsset(Cfg, false))
			{
				FCombatComboEditorToolkit* TK = static_cast<FCombatComboEditorToolkit*>(Inst);
				TK->ZoomToFitGraph();
			}
			return false;
		}

		if (TickCount == 12)
		{
			if (IAssetEditorInstance* Inst = Sub->FindEditorForAsset(Cfg, false))
			{
				static_cast<FCombatComboEditorToolkit*>(Inst)->ZoomToFitGraph();
			}
			return false;
		}

		if (TickCount < 26)
		{
			return false;
		}

		if (FSlateApplication::IsInitialized())
		{
			TSharedPtr<SWindow> TargetWin;
			if (IAssetEditorInstance* Inst = Sub->FindEditorForAsset(Cfg, false))
			{
				FCombatComboEditorToolkit* TK = static_cast<FCombatComboEditorToolkit*>(Inst);
				if (TK->GetTabManager().IsValid())
				{
					if (TSharedPtr<SDockTab> Tab = TK->GetTabManager()->FindExistingLiveTab(FCombatComboEditorToolkit::GraphTabId))
					{
						TargetWin = FSlateApplication::Get().FindWidgetWindow(Tab.ToSharedRef());
					}
				}
			}
			if (!TargetWin.IsValid())
			{
				TargetWin = FSlateApplication::Get().GetActiveTopLevelWindow();
			}

			if (TargetWin.IsValid())
			{
				TArray<FColor> Pixels;
				FIntVector ImgSize;
				if (FSlateApplication::Get().TakeScreenshot(TargetWin.ToSharedRef(), Pixels, ImgSize) && ImgSize.X > 0 && ImgSize.Y > 0)
				{
					for (FColor& C : Pixels) { C.A = 255; }
					const FString FileName = (WeaponKey == TEXT("HeiMoShang"))
						? TEXT("Reference/ComboTreeEditor_Preview.png")
						: FString::Printf(TEXT("Reference/ComboTree_%s_Preview.png"), *WeaponKey);
					const FString OutPath = FPaths::Combine(FPaths::ProjectDir(), FileName);
					FImageView View(Pixels.GetData(), ImgSize.X, ImgSize.Y);
					const bool bSaved = FImageUtils::SaveImageByExtension(*OutPath, View);
					Test->TestTrue(TEXT("Saved Combo Tree Editor QA screenshot"), bSaved);
					UE_LOG(LogTemp, Display, TEXT("COMBO_TREE_SCREENSHOT_SAVED path=%s size=%dx%d"), *OutPath, ImgSize.X, ImgSize.Y);
				}
			}
		}

		Sub->CloseAllEditorsForAsset(Cfg);
		return true;
	}

private:
	FAutomationTestBase* Test = nullptr;
	TObjectPtr<UCombatComboConfig> Cfg = nullptr;
	FString WeaponKey;
	int32 TickCount = 0;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPBZCombatPhase5CaptureComboTreeUITest,
	"PBZCombatEditor.Phase5.CaptureComboTreeUI",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPBZCombatPhase5CaptureComboTreeUITest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FCaptureComboTreeUICommand(this));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
