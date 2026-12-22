#if WITH_DEV_AUTOMATION_TESTS

#include "AbilityEditor/CombatAbilityEditorToolkit.h"
#include "AbilityEditor/SCombatAbilityPreviewViewport.h"
#include "AbilityEditor/SCombatTimelineWidget.h"
#include "CombatTags.h"
#include "Data/CombatAbilityDefinition.h"
#include "Tasks/CombatTimelineTasks.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DataTable.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "ImageUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/SWindow.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPBZCombatPhase4SkillEditorTest,
	"PBZCombatEditor.Phase4.SkillTimelineEditorWorkflow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPBZCombatPhase4SkillEditorTest::RunTest(const FString& Parameters)
{
	if (!TestNotNull(TEXT("GEditor is available"), GEditor))
	{
		return false;
	}

	UAssetEditorSubsystem* AssetEditorSub = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!TestNotNull(TEXT("UAssetEditorSubsystem is available"), AssetEditorSub))
	{
		return false;
	}

	// 1. 加载真实的黑魔伤 DA_Ability_HeiMoShang_AttackA 并复制为临时副本，确保测试绝不污染磁盘资产
	UCombatAbilityDefinition* SrcAbility = LoadObject<UCombatAbilityDefinition>(
		nullptr, TEXT("/Game/Combat/Data/Abilities/DA_Ability_HeiMoShang_AttackA.DA_Ability_HeiMoShang_AttackA"));
	if (!TestNotNull(TEXT("Loaded real DA_Ability_HeiMoShang_AttackA"), SrcAbility))
	{
		return false;
	}

	UCombatAbilityDefinition* TestAbility = DuplicateObject<UCombatAbilityDefinition>(SrcAbility, GetTransientPackage(), TEXT("DA_Ability_Phase4TestCopy"));
	TestAbility->SetFlags(RF_Transactional);
	for (TObjectPtr<UCombatTimelineTask>& T : TestAbility->Tasks)
	{
		if (T)
		{
			T->SetFlags(RF_Transactional);
		}
	}

	// 2. 通过 AssetEditorSubsystem 打开资产，验证路由到我们的自定义可视化技能时间轴编辑器
	const bool bOpened = AssetEditorSub->OpenEditorForAsset(TestAbility);
	TestTrue(TEXT("OpenEditorForAsset succeeded"), bOpened);

	IAssetEditorInstance* RawInst = AssetEditorSub->FindEditorForAsset(TestAbility, false);
	if (!TestNotNull(TEXT("FindEditorForAsset returned toolkit instance"), RawInst))
	{
		return false;
	}
	TestEqual(TEXT("Opened custom PBZCombatAbilityEditor toolkit"), RawInst->GetEditorName(), FCombatAbilityEditorToolkit::ToolkitFName);

	FCombatAbilityEditorToolkit* Toolkit = static_cast<FCombatAbilityEditorToolkit*>(RawInst);
	TSharedPtr<SCombatAbilityPreviewViewport> VP = Toolkit->GetPreviewViewport();
	TSharedPtr<SCombatTimelineWidget> Timeline = Toolkit->GetTimelineWidget();
	TestTrue(TEXT("PreviewViewport spawned"), VP.IsValid());
	TestTrue(TEXT("TimelineWidget spawned"), Timeline.IsValid());

	// 3. 验证 3D 预览视口中 Manny 角色、黑魔伤剑、250cm 木桩已就位，且 Scrub 姿态 & 武器曲线正常推进
	if (VP.IsValid())
	{
		TestNotNull(TEXT("Preview Attacker SkeletalMesh spawned"), VP->GetAttackerMeshComponent());
		TestNotNull(TEXT("Preview HeiMoShang WeaponMesh spawned"), VP->GetWeaponMeshComponent());
		TestNotNull(TEXT("Preview 250cm Dummy SkeletalMesh spawned"), VP->GetDummyMeshComponent());
		TestEqual(TEXT("Default Dummy distance is 250 cm"), VP->GetDummyDistance(), 250.0f);

		Toolkit->SetPreviewTime(0.0f);
		const FVector Origin0 = VP->GetAttackerWorldOrigin();
		const FRotator WeaponRot0 = VP->GetWeaponMeshComponent() ? VP->GetWeaponMeshComponent()->GetRelativeRotation() : FRotator::ZeroRotator;

		Toolkit->SetPreviewTime(0.45f);
		TestTrue(TEXT("PreviewTime updated to ~0.45s"), FMath::IsNearlyEqual(Toolkit->GetPreviewTime(), 0.45f, 0.01f));
		const FVector OriginMid = VP->GetAttackerWorldOrigin();
		const FRotator WeaponRotMid = VP->GetWeaponMeshComponent() ? VP->GetWeaponMeshComponent()->GetRelativeRotation() : FRotator::ZeroRotator;

		TestTrue(TEXT("Root motion preview advanced attacker toward dummy without penetrating spacing"),
			OriginMid.X >= Origin0.X && OriginMid.X <= (VP->GetDummyDistance() - TestAbility->MinTargetSpacing + 1.0f));
		TestTrue(TEXT("Weapon curve updated blade rotation during AttackA swing"),
			!WeaponRotMid.Equals(WeaponRot0, 1.0f));
	}

	// 4. 验证添加窗口 / 事件点 / Task + 实时校验联动（空 NiagaraVFX 必须报错！）+ Undo/Redo
	const int32 OrigWins = TestAbility->Windows.Num();
	const int32 OrigEvents = TestAbility->Events.Num();
	const int32 OrigTasks = TestAbility->Tasks.Num();

	TArray<FString> Errors;
	TestTrue(TEXT("Initial AttackA ability validates cleanly"), TestAbility->ValidateDefinition(Errors));

	const int32 NewWinIdx = Toolkit->AddPresetWindow(TEXT("TestParryWin"), PBZCombatTags::Combo_Window_Parry, FLinearColor::Yellow);
	TestEqual(TEXT("Window added"), TestAbility->Windows.Num(), OrigWins + 1);
	TestEqual(TEXT("Window index matches"), NewWinIdx, OrigWins);

	const int32 NewEvIdx = Toolkit->AddEventPoint(TEXT("TestSlashCue"), PBZCombatTags::Event_LightHit);
	TestEqual(TEXT("Event added"), TestAbility->Events.Num(), OrigEvents + 1);
	TestEqual(TEXT("Event index matches"), NewEvIdx, OrigEvents);

	// 添加未配 NiagaraSystem 的特效任务 -> 校验面板应实时报告不合法
	const int32 NewVfxIdx = Toolkit->AddTimelineTask(UCombatTask_NiagaraVFX::StaticClass());
	TestEqual(TEXT("Task added"), TestAbility->Tasks.Num(), OrigTasks + 1);
	TestEqual(TEXT("Task index matches"), NewVfxIdx, OrigTasks);
	Errors.Reset();
	TestFalse(TEXT("Empty NiagaraVFX task triggers live validation failure"), TestAbility->ValidateDefinition(Errors));
	TestTrue(TEXT("Validation returned specific error message"), Errors.Num() >= 1);

	// 测试复制 & 删除
	Toolkit->DuplicateSelection();
	TestEqual(TEXT("DuplicateSelection cloned task"), TestAbility->Tasks.Num(), OrigTasks + 2);
	Toolkit->DeleteSelection({ ECombatTimelineItemKind::Task, OrigTasks + 1 });
	TestEqual(TEXT("DeleteSelection removed cloned task"), TestAbility->Tasks.Num(), OrigTasks + 1);

	// 测试 Undo 撤销回退（撤销删除 -> 撤销复制 -> 撤销新增空 VFX -> 恢复合法！）
	TestTrue(TEXT("Undo 1 (restore deleted clone)"), GEditor->UndoTransaction());
	TestEqual(TEXT("Task count after Undo 1"), TestAbility->Tasks.Num(), OrigTasks + 2);
	TestTrue(TEXT("Undo 2 (undo duplicate)"), GEditor->UndoTransaction());
	TestEqual(TEXT("Task count after Undo 2"), TestAbility->Tasks.Num(), OrigTasks + 1);
	TestTrue(TEXT("Undo 3 (undo empty VFX task)"), GEditor->UndoTransaction());
	TestEqual(TEXT("Task count restored to original"), TestAbility->Tasks.Num(), OrigTasks);
	Errors.Reset();
	TestTrue(TEXT("After Undo empty VFX, ability validates cleanly again"), TestAbility->ValidateDefinition(Errors));

	// 测试 Redo 重做
	TestTrue(TEXT("Redo empty VFX task"), GEditor->RedoTransaction());
	TestEqual(TEXT("Task count after Redo"), TestAbility->Tasks.Num(), OrigTasks + 1);

	// 清理关闭编辑器
	AssetEditorSub->CloseAllEditorsForAsset(TestAbility);
	TestNull(TEXT("Editor closed cleanly"), AssetEditorSub->FindEditorForAsset(TestAbility, false));

	UE_LOG(LogTemp, Display, TEXT("PBZCOMBAT_PHASE4_EDITOR_TEST_PASS"));
	return true;
}

// ----------------------------------------------------------------------------
// 视觉验收截图专用测试：在 GUI 模式下打开 DA_Ability_HeiMoShang_AttackA 技能编辑器并截取完整 Slate UI
// ----------------------------------------------------------------------------
namespace
{
class FCaptureSkillEditorUICommand : public IAutomationLatentCommand
{
public:
	explicit FCaptureSkillEditorUICommand(FAutomationTestBase* InTest) : Test(InTest) {}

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
			Ability = LoadObject<UCombatAbilityDefinition>(
				nullptr, TEXT("/Game/Combat/Data/Abilities/DA_Ability_HeiMoShang_AttackA.DA_Ability_HeiMoShang_AttackA"));
			if (!Ability)
			{
				Test->AddError(TEXT("Failed loading DA_Ability_HeiMoShang_AttackA"));
				return true;
			}
			Sub->OpenEditorForAsset(Ability);
			if (IAssetEditorInstance* Inst = Sub->FindEditorForAsset(Ability, false))
			{
				FCombatAbilityEditorToolkit* TK = static_cast<FCombatAbilityEditorToolkit*>(Inst);
				// 定位到 AttackA 第一刀判定激活时刻（约 0.34s），选中「近战判定 #1」以便右侧展示近战参数且 3D 视口展示红色判定胶囊 + 250cm 木桩！
				TK->SetPreviewTime(0.34f);
				if (TK->GetTimelineWidget().IsValid())
				{
					TK->GetTimelineWidget()->SetSelection({ ECombatTimelineItemKind::Task, 2 }, true);
					TK->GetTimelineWidget()->FitToView();
				}
			}
			return false;
		}

		// 等待几帧让 Slate 布局与 3D 预览视口完全渲染稳定
		if (TickCount < 20)
		{
			return false;
		}

		if (FSlateApplication::IsInitialized())
		{
			TSharedPtr<SWindow> TargetWin;
			if (IAssetEditorInstance* Inst = Sub->FindEditorForAsset(Ability, false))
			{
				FCombatAbilityEditorToolkit* TK = static_cast<FCombatAbilityEditorToolkit*>(Inst);
				if (TK->GetTabManager().IsValid())
				{
					if (TSharedPtr<SDockTab> Tab = TK->GetTabManager()->FindExistingLiveTab(FCombatAbilityEditorToolkit::ViewportTabId))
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
					const FString OutPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("CombatAbilityEditor_QA.png"));
					FImageView View(Pixels.GetData(), ImgSize.X, ImgSize.Y);
					const bool bSaved = FImageUtils::SaveImageByExtension(*OutPath, View);
					Test->TestTrue(TEXT("Saved Skill Editor QA screenshot"), bSaved);
					UE_LOG(LogTemp, Display, TEXT("SKILL_EDITOR_SCREENSHOT_SAVED path=%s size=%dx%d"), *OutPath, ImgSize.X, ImgSize.Y);
				}
				else
				{
					Test->AddError(TEXT("TakeScreenshot failed on Skill Editor window"));
				}
			}
		}

		Sub->CloseAllEditorsForAsset(Ability);
		return true;
	}

private:
	FAutomationTestBase* Test = nullptr;
	TObjectPtr<UCombatAbilityDefinition> Ability = nullptr;
	int32 TickCount = 0;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPBZCombatPhase4CaptureEditorUITest,
	"PBZCombatEditor.Phase4.CaptureEditorUI",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPBZCombatPhase4CaptureEditorUITest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FCaptureSkillEditorUICommand(this));
	return true;
}

namespace
{
class FCaptureComboTableUICommand : public IAutomationLatentCommand
{
public:
	explicit FCaptureComboTableUICommand(FAutomationTestBase* InTest) : Test(InTest) {}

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
			Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/Combat/Data/DT_ComboDefinitions.DT_ComboDefinitions"));
			if (!Table)
			{
				Test->AddError(TEXT("Failed loading DT_ComboDefinitions"));
				return true;
			}
			Sub->OpenEditorForAsset(Table);
			return false;
		}

		if (TickCount < 25)
		{
			return false;
		}

		if (FSlateApplication::IsInitialized())
		{
			TSharedPtr<SWindow> TargetWin = FSlateApplication::Get().GetActiveTopLevelWindow();
			if (TargetWin.IsValid())
			{
				TArray<FColor> Pixels;
				FIntVector ImgSize;
				if (FSlateApplication::Get().TakeScreenshot(TargetWin.ToSharedRef(), Pixels, ImgSize) && ImgSize.X > 0 && ImgSize.Y > 0)
				{
					for (FColor& C : Pixels) { C.A = 255; }
					const FString OutPath = FPaths::Combine(FPaths::ProjectDir(), TEXT("Reference/DT_ComboDefinitions_Preview.png"));
					FImageView View(Pixels.GetData(), ImgSize.X, ImgSize.Y);
					const bool bSaved = FImageUtils::SaveImageByExtension(*OutPath, View);
					Test->TestTrue(TEXT("Saved DT_ComboDefinitions screenshot"), bSaved);
					UE_LOG(LogTemp, Display, TEXT("COMBO_TABLE_SCREENSHOT_SAVED path=%s size=%dx%d rows=%d"),
						*OutPath, ImgSize.X, ImgSize.Y, Table->GetRowNames().Num());
				}
			}
		}

		Sub->CloseAllEditorsForAsset(Table);
		return true;
	}

private:
	FAutomationTestBase* Test = nullptr;
	TObjectPtr<UDataTable> Table = nullptr;
	int32 TickCount = 0;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPBZCombatCaptureComboTableUITest,
	"PBZCombatEditor.Phase4.CaptureComboTableUI",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPBZCombatCaptureComboTableUITest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FCaptureComboTableUICommand(this));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
