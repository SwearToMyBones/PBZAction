#include "AbilityEditor/CombatAbilityEditorToolkit.h"
#include "AbilityEditor/SCombatAbilityPreviewViewport.h"
#include "AbilityEditor/SCombatTimelineWidget.h"
#include "CombatTags.h"
#include "Data/CombatAbilityDefinition.h"
#include "Tasks/CombatTimelineTasks.h"
#include "Animation/AnimMontage.h"
#include "Editor.h"
#include "IDetailsView.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "PBZCombatAbilityEditor"

const FName FCombatAbilityEditorToolkit::ToolkitFName(TEXT("PBZCombatAbilityEditor"));
const FName FCombatAbilityEditorToolkit::DetailsTabId(TEXT("PBZCombatAbility_Details"));
const FName FCombatAbilityEditorToolkit::ViewportTabId(TEXT("PBZCombatAbility_Viewport"));
const FName FCombatAbilityEditorToolkit::TimelineTabId(TEXT("PBZCombatAbility_Timeline"));
const FName FCombatAbilityEditorToolkit::InspectorTabId(TEXT("PBZCombatAbility_Inspector"));
const FName FCombatAbilityEditorToolkit::ValidationTabId(TEXT("PBZCombatAbility_Validation"));

FCombatAbilityEditorToolkit::~FCombatAbilityEditorToolkit()
{
	if (GEditor)
	{
		GEditor->UnregisterForUndo(this);
	}
}

void FCombatAbilityEditorToolkit::InitAbilityEditor(
	const EToolkitMode::Type Mode,
	const TSharedPtr<IToolkitHost>& InitToolkitHost,
	UCombatAbilityDefinition* InAbility)
{
	EditedAbility = InAbility;

	if (GEditor)
	{
		GEditor->RegisterForUndo(this);
	}

	FPropertyEditorModule& PropModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

	FDetailsViewArgs AbilityArgs;
	AbilityArgs.bUpdatesFromSelection = false;
	AbilityArgs.bLockable = false;
	AbilityArgs.bAllowSearch = true;
	AbilityArgs.bShowOptions = false;
	AbilityArgs.NotifyHook = this;
	AbilityDetailsView = PropModule.CreateDetailView(AbilityArgs);
	AbilityDetailsView->SetObject(EditedAbility);

	FDetailsViewArgs TaskArgs;
	TaskArgs.bUpdatesFromSelection = false;
	TaskArgs.bLockable = false;
	TaskArgs.bAllowSearch = true;
	TaskArgs.bShowOptions = false;
	TaskArgs.NotifyHook = this;
	SelectedTaskDetailsView = PropModule.CreateDetailView(TaskArgs);

	const TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout("PBZCombatAbilityEditor_Layout_v1")
		->AddArea
		(
			FTabManager::NewPrimaryArea()
			->SetOrientation(Orient_Horizontal)
			->Split
			(
				// 左栏：技能基础配置 Details (24%)
				FTabManager::NewStack()
				->SetSizeCoefficient(0.24f)
				->AddTab(DetailsTabId, ETabState::OpenedTab)
				->SetHideTabWell(false)
			)
			->Split
			(
				// 中栏：上 3D 预览视口 + 下多轨时间轴 (50%)
				FTabManager::NewSplitter()
				->SetSizeCoefficient(0.50f)
				->SetOrientation(Orient_Vertical)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.54f)
					->AddTab(ViewportTabId, ETabState::OpenedTab)
					->SetHideTabWell(true)
				)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.46f)
					->AddTab(TimelineTabId, ETabState::OpenedTab)
					->SetHideTabWell(true)
				)
			)
			->Split
			(
				// 右栏：上选中项属性检查器 + 下实时校验与 30 FPS 帧数总览 (26%)
				FTabManager::NewSplitter()
				->SetSizeCoefficient(0.26f)
				->SetOrientation(Orient_Vertical)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.56f)
					->AddTab(InspectorTabId, ETabState::OpenedTab)
				)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.44f)
					->AddTab(ValidationTabId, ETabState::OpenedTab)
				)
			)
		);

	InitAssetEditor(
		Mode, InitToolkitHost, ToolkitFName, Layout,
		/*bCreateDefaultStandaloneMenu=*/true,
		/*bCreateDefaultToolbar=*/true,
		InAbility);

	RefreshAllPanels();
}

FText FCombatAbilityEditorToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("BaseToolkitName", "PBZ Combat Skill Editor");
}

void FCombatAbilityEditorToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(LOCTEXT("WorkspaceMenuCat", "PBZ Combat Skill Editor"));
	FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

	InTabManager->RegisterTabSpawner(DetailsTabId, FOnSpawnTab::CreateSP(this, &FCombatAbilityEditorToolkit::SpawnDetailsTab))
		.SetDisplayName(LOCTEXT("DetailsTab", "技能配置 (Details)"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef());

	InTabManager->RegisterTabSpawner(ViewportTabId, FOnSpawnTab::CreateSP(this, &FCombatAbilityEditorToolkit::SpawnViewportTab))
		.SetDisplayName(LOCTEXT("ViewportTab", "3D 动作预览视口"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef());

	InTabManager->RegisterTabSpawner(TimelineTabId, FOnSpawnTab::CreateSP(this, &FCombatAbilityEditorToolkit::SpawnTimelineTab))
		.SetDisplayName(LOCTEXT("TimelineTab", "多轨技能时间轴"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef());

	InTabManager->RegisterTabSpawner(InspectorTabId, FOnSpawnTab::CreateSP(this, &FCombatAbilityEditorToolkit::SpawnInspectorTab))
		.SetDisplayName(LOCTEXT("InspectorTab", "轨道检查器 (Inspector)"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef());

	InTabManager->RegisterTabSpawner(ValidationTabId, FOnSpawnTab::CreateSP(this, &FCombatAbilityEditorToolkit::SpawnValidationTab))
		.SetDisplayName(LOCTEXT("ValidationTab", "校验与帧数总览"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef());
}

void FCombatAbilityEditorToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);
	InTabManager->UnregisterTabSpawner(DetailsTabId);
	InTabManager->UnregisterTabSpawner(ViewportTabId);
	InTabManager->UnregisterTabSpawner(TimelineTabId);
	InTabManager->UnregisterTabSpawner(InspectorTabId);
	InTabManager->UnregisterTabSpawner(ValidationTabId);
}

void FCombatAbilityEditorToolkit::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(EditedAbility);
}

void FCombatAbilityEditorToolkit::NotifyPostChange(const FPropertyChangedEvent& PropertyChangedEvent, FProperty* PropertyThatChanged)
{
	if (EditedAbility)
	{
		EditedAbility->MarkPackageDirty();
	}
	if (PreviewViewport.IsValid())
	{
		PreviewViewport->RefreshPreviewAssets();
	}
	RebuildValidationContent();
}

void FCombatAbilityEditorToolkit::PostUndo(bool bSuccess)
{
	if (bSuccess)
	{
		RefreshAllPanels();
	}
}

void FCombatAbilityEditorToolkit::PostRedo(bool bSuccess)
{
	if (bSuccess)
	{
		RefreshAllPanels();
	}
}

TSharedRef<SDockTab> FCombatAbilityEditorToolkit::SpawnDetailsTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.Label(LOCTEXT("DetailsTabLabel", "技能配置"))
		[
			AbilityDetailsView.ToSharedRef()
		];
}

TSharedRef<SDockTab> FCombatAbilityEditorToolkit::SpawnViewportTab(const FSpawnTabArgs& Args)
{
	SAssignNew(PreviewViewport, SCombatAbilityPreviewViewport)
		.AbilityDefinition(EditedAbility);

	return SNew(SDockTab)
		.Label(LOCTEXT("ViewportTabLabel", "3D 动作预览"))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				BuildTransportToolbar()
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				PreviewViewport.ToSharedRef()
			]
		];
}

TSharedRef<SDockTab> FCombatAbilityEditorToolkit::SpawnTimelineTab(const FSpawnTabArgs& Args)
{
	SAssignNew(TimelineWidget, SCombatTimelineWidget)
		.AbilityDefinition(EditedAbility)
		.CurrentTime_Lambda([this]() { return GetPreviewTime(); })
		.SnapEnabled_Lambda([this]() { return bSnapEnabled; })
		.SnapFPS_Lambda([this]() { return SnapFPS; })
		.OnTimeChanged_Lambda([this](float NewTime)
		{
			if (PreviewViewport.IsValid())
			{
				PreviewViewport->SetPlaying(false);
				PreviewViewport->SetPreviewTime(NewTime, false);
			}
		})
		.OnSelectionChanged_Raw(this, &FCombatAbilityEditorToolkit::HandleSelectionChanged)
		.OnTimelineModified_Raw(this, &FCombatAbilityEditorToolkit::HandleTimelineModified)
		.OnTogglePlay_Lambda([this]()
		{
			if (PreviewViewport.IsValid())
			{
				PreviewViewport->TogglePlay();
			}
		})
		.OnDeleteSelection_Raw(this, &FCombatAbilityEditorToolkit::DeleteSelection);

	return SNew(SDockTab)
		.Label(LOCTEXT("TimelineTabLabel", "多轨时间轴"))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				BuildTimelineActionBar()
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				TimelineWidget.ToSharedRef()
			]
		];
}

TSharedRef<SDockTab> FCombatAbilityEditorToolkit::SpawnInspectorTab(const FSpawnTabArgs& Args)
{
	SAssignNew(InspectorHost, SBox);
	RebuildInspectorContent();

	return SNew(SDockTab)
		.Label(LOCTEXT("InspectorTabLabel", "轨道属性检查器"))
		[
			InspectorHost.ToSharedRef()
		];
}

TSharedRef<SDockTab> FCombatAbilityEditorToolkit::SpawnValidationTab(const FSpawnTabArgs& Args)
{
	SAssignNew(ValidationHost, SVerticalBox);
	RebuildValidationContent();

	return SNew(SDockTab)
		.Label(LOCTEXT("ValidationTabLabel", "校验与 30FPS 帧数总览"))
		[
			SNew(SBorder)
			.Padding(6.0f)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					ValidationHost.ToSharedRef()
				]
			]
		];
}

TSharedRef<SWidget> FCombatAbilityEditorToolkit::BuildTransportToolbar()
{
	return SNew(SBorder)
		.Padding(FMargin(6.0f, 4.0f))
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			SNew(SHorizontalBox)
			// Play / Pause
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton)
				.Text_Lambda([this]()
				{
					return (PreviewViewport.IsValid() && PreviewViewport->IsPlaying())
						? LOCTEXT("PauseBtn", "⏸ 暂停")
						: LOCTEXT("PlayBtn", "▶ 播放");
				})
				.OnClicked_Lambda([this]()
				{
					if (PreviewViewport.IsValid()) PreviewViewport->TogglePlay();
					return FReply::Handled();
				})
			]
			// Step -1/60
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("StepBackBtn", "-1/60"))
				.OnClicked_Lambda([this]()
				{
					SetPreviewTime(GetPreviewTime() - 1.0f / 60.0f);
					return FReply::Handled();
				})
			]
			// Step +1/60
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("StepFwdBtn", "+1/60"))
				.OnClicked_Lambda([this]()
				{
					SetPreviewTime(GetPreviewTime() + 1.0f / 60.0f);
					return FReply::Handled();
				})
			]
			// Reset
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("ResetBtn", "↺ 重置"))
				.OnClicked_Lambda([this]()
				{
					if (PreviewViewport.IsValid()) PreviewViewport->ResetPreview();
					return FReply::Handled();
				})
			]
			// 时间读数
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f)
			[
				SNew(STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
				.Text_Lambda([this]()
				{
					const float T = GetPreviewTime();
					const float D = EditedAbility ? EditedAbility->GetEffectiveDuration() : 1.0f;
					return FText::FromString(FString::Printf(TEXT("%.3f / %.3fs (%d/%dF)"),
						T, D, FMath::RoundToInt(T * 30.0f), FMath::RoundToInt(D * 30.0f)));
				})
			]
			// 吸附开关 & FPS 切换
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f)
			[
				SNew(SButton)
				.Text_Lambda([this]()
				{
					if (!bSnapEnabled) return LOCTEXT("SnapOff", "吸附:关");
					return FText::FromString(FString::Printf(TEXT("吸附:%dFPS"), FMath::RoundToInt(SnapFPS)));
				})
				.OnClicked_Lambda([this]()
				{
					if (!bSnapEnabled) { bSnapEnabled = true; SnapFPS = 30.0f; }
					else if (SnapFPS < 45.0f) { SnapFPS = 60.0f; }
					else { bSnapEnabled = false; }
					return FReply::Handled();
				})
			]
			// 判定框显示开关
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return (PreviewViewport.IsValid() && PreviewViewport->GetShowHitboxes()) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { if (PreviewViewport.IsValid()) PreviewViewport->SetShowHitboxes(State == ECheckBoxState::Checked); })
				[ SNew(STextBlock).Text(LOCTEXT("HitboxChk", "判定框")) ]
			]
			// 根运动预览开关
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return (PreviewViewport.IsValid() && PreviewViewport->GetPreviewRootMotion()) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { if (PreviewViewport.IsValid()) PreviewViewport->SetPreviewRootMotion(State == ECheckBoxState::Checked); })
				[ SNew(STextBlock).Text(LOCTEXT("RMChk", "根运动")) ]
			]
			// 木桩开关与距离调节
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return (PreviewViewport.IsValid() && PreviewViewport->GetShowDummy()) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { if (PreviewViewport.IsValid()) PreviewViewport->SetShowDummy(State == ECheckBoxState::Checked); })
				[ SNew(STextBlock).Text(LOCTEXT("DummyChk", "木桩:")) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2.0f, 0.0f)
			[
				SNew(SBox).WidthOverride(64.0f)
				[
					SNew(SSpinBox<float>)
					.MinValue(80.0f).MaxValue(500.0f)
					.Value_Lambda([this]() { return PreviewViewport.IsValid() ? PreviewViewport->GetDummyDistance() : 250.0f; })
					.OnValueChanged_Lambda([this](float V) { if (PreviewViewport.IsValid()) PreviewViewport->SetDummyDistance(V); })
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f) [ SNullWidget::NullWidget ]
			// 重置视角
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("FocusCamBtn", "复位镜头"))
				.OnClicked_Lambda([this]()
				{
					if (PreviewViewport.IsValid()) PreviewViewport->FocusCamera();
					return FReply::Handled();
				})
			]
		];
}

TSharedRef<SWidget> FCombatAbilityEditorToolkit::BuildTimelineActionBar()
{
	auto MakeWinBtn = [this](const FText& Label, FName WinName, const FGameplayTag& Tag, FLinearColor Col) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.ContentPadding(FMargin(4.0f, 1.5f))
			.Text(Label)
			.OnClicked_Lambda([this, WinName, Tag, Col]()
			{
				AddPresetWindow(WinName, Tag, Col);
				return FReply::Handled();
			});
	};

	auto MakeTaskBtn = [this](const FText& Label, TSubclassOf<UCombatTimelineTask> Cls) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.ContentPadding(FMargin(5.0f, 1.5f))
			.Text(Label)
			.OnClicked_Lambda([this, Cls]()
			{
				AddTimelineTask(Cls);
				return FReply::Handled();
			});
	};

	return SNew(SBorder)
		.Padding(FMargin(6.0f, 4.0f))
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			SNew(SVerticalBox)
			// 第一行：窗口预设 + 事件 + 缩放/复制/删除
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 1.0f)
			[
				SNew(SWrapBox).UseAllottedSize(true)
				+ SWrapBox::Slot().Padding(2.0f) [ MakeWinBtn(LOCTEXT("AddComboWin", "+ Combo"), TEXT("Combo Window"), PBZCombatTags::Combo_Window_Combo, FLinearColor(0.24f, 0.80f, 0.56f)) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeWinBtn(LOCTEXT("AddPreWin", "+ Preinput"), TEXT("Preinput Window"), PBZCombatTags::Combo_Window_Preinput, FLinearColor(0.42f, 0.68f, 0.92f)) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeWinBtn(LOCTEXT("AddTurnWin", "+ AttackTurn"), TEXT("AttackTurn Window"), PBZCombatTags::Combo_Window_AttackTurn, FLinearColor(0.92f, 0.80f, 0.26f)) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeWinBtn(LOCTEXT("AddDodgeWin", "+ DodgeCancel"), TEXT("DodgeCancel Window"), PBZCombatTags::Combo_Window_DodgeCancel, FLinearColor(0.64f, 0.46f, 0.88f)) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeWinBtn(LOCTEXT("AddMoveWin", "+ MovingCancel"), TEXT("MovingCancel Window"), PBZCombatTags::Combo_Window_MovingCancel, FLinearColor(0.36f, 0.78f, 0.94f)) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeWinBtn(LOCTEXT("AddArmorWin", "+ HyperArmor"), TEXT("HyperArmor Window"), PBZCombatTags::Combo_Window_HyperArmor, FLinearColor(0.95f, 0.52f, 0.22f)) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeWinBtn(LOCTEXT("AddParryWin", "+ Parry"), TEXT("Parry Window"), PBZCombatTags::Combo_Window_Parry, FLinearColor(0.98f, 0.82f, 0.22f)) ]
				+ SWrapBox::Slot().Padding(1.5f)
				[
					SNew(SButton).ContentPadding(FMargin(4.0f, 1.5f))
					.Text(LOCTEXT("AddEvBtn", "+ 事件"))
					.OnClicked_Lambda([this]()
					{
						AddEventPoint(TEXT("Combat Event"), PBZCombatTags::Event_LightHit);
						return FReply::Handled();
					})
				]
				+ SWrapBox::Slot().Padding(4.0f, 1.5f, 1.5f, 1.5f)
				[
					SNew(SButton).ContentPadding(FMargin(4.0f, 1.5f))
					.Text(LOCTEXT("FitBtn", "全景"))
					.OnClicked_Lambda([this]() { if (TimelineWidget.IsValid()) TimelineWidget->FitToView(); return FReply::Handled(); })
				]
				+ SWrapBox::Slot().Padding(1.5f)
				[
					SNew(SButton).ContentPadding(FMargin(4.0f, 1.5f))
					.Text(LOCTEXT("ZoomOutBtn", "缩小"))
					.OnClicked_Lambda([this]() { if (TimelineWidget.IsValid()) TimelineWidget->ZoomOut(); return FReply::Handled(); })
				]
				+ SWrapBox::Slot().Padding(1.5f)
				[
					SNew(SButton).ContentPadding(FMargin(4.0f, 1.5f))
					.Text(LOCTEXT("ZoomInBtn", "放大"))
					.OnClicked_Lambda([this]() { if (TimelineWidget.IsValid()) TimelineWidget->ZoomIn(); return FReply::Handled(); })
				]
				+ SWrapBox::Slot().Padding(1.5f)
				[
					SNew(SButton).ContentPadding(FMargin(4.0f, 1.5f))
					.Text(LOCTEXT("DupBtn", "复制"))
					.IsEnabled_Lambda([this]() { return CurrentSelection.IsValid(); })
					.OnClicked_Lambda([this]() { DuplicateSelection(); return FReply::Handled(); })
				]
				+ SWrapBox::Slot().Padding(1.5f)
				[
					SNew(SButton).ContentPadding(FMargin(4.0f, 1.5f))
					.Text(LOCTEXT("DelBtn", "删除"))
					.IsEnabled_Lambda([this]() { return CurrentSelection.IsValid(); })
					.OnClicked_Lambda([this]() { DeleteSelection(CurrentSelection); return FReply::Handled(); })
				]
			]
			// 第二行：8 类内置 Timeline Task 快捷添加栏
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 0.0f)
			[
				SNew(SWrapBox).UseAllottedSize(true)
				+ SWrapBox::Slot().Padding(2.0f) [ MakeTaskBtn(LOCTEXT("AddHitTask", "+ 近战判定"), UCombatTask_MeleeHitbox::StaticClass()) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeTaskBtn(LOCTEXT("AddVfxTask", "+ 特效 VFX"), UCombatTask_NiagaraVFX::StaticClass()) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeTaskBtn(LOCTEXT("AddSfxTask", "+ 音效 Sound"), UCombatTask_PlaySound::StaticClass()) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeTaskBtn(LOCTEXT("AddStopTask", "+ 顿帧 HitStop"), UCombatTask_HitStop::StaticClass()) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeTaskBtn(LOCTEXT("AddWarpTask", "+ 攻击吸附"), UCombatTask_MotionWarp::StaticClass()) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeTaskBtn(LOCTEXT("AddCamTask", "+ 镜头表现"), UCombatTask_CameraFeedback::StaticClass()) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeTaskBtn(LOCTEXT("AddRMTask", "+ 根运动缩放"), UCombatTask_RootMotionScale::StaticClass()) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeTaskBtn(LOCTEXT("AddGravTask", "+ 重力缩放"), UCombatTask_GravityScale::StaticClass()) ]
				+ SWrapBox::Slot().Padding(2.0f) [ MakeTaskBtn(LOCTEXT("AddGETask", "+ GE / GC"), UCombatTask_GameplayEffect::StaticClass()) ]
			]
		];
}

int32 FCombatAbilityEditorToolkit::AddPresetWindow(FName WindowName, FGameplayTag WindowTag, FLinearColor Color)
{
	if (!EditedAbility)
	{
		return INDEX_NONE;
	}
	const FScopedTransaction Tx(LOCTEXT("AddWindowTx", "Add Combat Timeline Window"));
	EditedAbility->Modify();

	const float Dur = FMath::Max(0.2f, EditedAbility->GetEffectiveDuration());
	const float Start = FMath::Clamp(GetPreviewTime(), 0.0f, FMath::Max(0.0f, Dur - 0.15f));
	const float End = FMath::Min(Dur, Start + 0.25f);

	FCombatTimelineWindow NewWin;
	NewWin.WindowName = WindowName;
	NewWin.WindowTag = WindowTag;
	NewWin.StartTime = Start;
	NewWin.EndTime = End;
	NewWin.TrackColor = Color;

	const int32 NewIdx = EditedAbility->Windows.Add(NewWin);
	EditedAbility->MarkPackageDirty();

	const FCombatTimelineSelection Sel{ ECombatTimelineItemKind::Window, NewIdx };
	if (TimelineWidget.IsValid()) TimelineWidget->SetSelection(Sel, false);
	HandleSelectionChanged(Sel);
	RebuildValidationContent();
	return NewIdx;
}

int32 FCombatAbilityEditorToolkit::AddEventPoint(FName EventName, FGameplayTag EventTag)
{
	if (!EditedAbility)
	{
		return INDEX_NONE;
	}
	const FScopedTransaction Tx(LOCTEXT("AddEventTx", "Add Combat Timeline Event"));
	EditedAbility->Modify();

	FCombatTimelineEventPoint Ev;
	Ev.EventName = EventName;
	Ev.EventTag = EventTag;
	Ev.TriggerTime = FMath::Clamp(GetPreviewTime(), 0.0f, EditedAbility->GetEffectiveDuration());

	const int32 NewIdx = EditedAbility->Events.Add(Ev);
	EditedAbility->MarkPackageDirty();

	const FCombatTimelineSelection Sel{ ECombatTimelineItemKind::Event, NewIdx };
	if (TimelineWidget.IsValid()) TimelineWidget->SetSelection(Sel, false);
	HandleSelectionChanged(Sel);
	RebuildValidationContent();
	return NewIdx;
}

int32 FCombatAbilityEditorToolkit::AddTimelineTask(TSubclassOf<UCombatTimelineTask> TaskClass)
{
	if (!EditedAbility || !TaskClass)
	{
		return INDEX_NONE;
	}
	const FScopedTransaction Tx(LOCTEXT("AddTaskTx", "Add Combat Timeline Task"));
	EditedAbility->Modify();

	UCombatTimelineTask* NewTask = NewObject<UCombatTimelineTask>(EditedAbility, TaskClass, NAME_None, RF_Transactional);
	if (!NewTask)
	{
		return INDEX_NONE;
	}
	const float Dur = FMath::Max(0.2f, EditedAbility->GetEffectiveDuration());
	NewTask->StartTime = FMath::Clamp(GetPreviewTime(), 0.0f, FMath::Max(0.0f, Dur - 0.12f));
	NewTask->EndTime = FMath::Min(Dur, NewTask->StartTime + 0.18f);

	const int32 NewIdx = EditedAbility->Tasks.Add(NewTask);
	EditedAbility->MarkPackageDirty();

	const FCombatTimelineSelection Sel{ ECombatTimelineItemKind::Task, NewIdx };
	if (TimelineWidget.IsValid()) TimelineWidget->SetSelection(Sel, false);
	HandleSelectionChanged(Sel);
	RebuildValidationContent();
	return NewIdx;
}

void FCombatAbilityEditorToolkit::DuplicateSelection()
{
	if (!EditedAbility || !CurrentSelection.IsValid())
	{
		return;
	}
	const FScopedTransaction Tx(LOCTEXT("DupItemTx", "Duplicate Timeline Item"));
	EditedAbility->Modify();

	FCombatTimelineSelection NewSel;
	if (CurrentSelection.Kind == ECombatTimelineItemKind::Window && EditedAbility->Windows.IsValidIndex(CurrentSelection.Index))
	{
		FCombatTimelineWindow Copy = EditedAbility->Windows[CurrentSelection.Index];
		Copy.StartTime += 0.05f;
		Copy.EndTime += 0.05f;
		NewSel = { ECombatTimelineItemKind::Window, EditedAbility->Windows.Add(Copy) };
	}
	else if (CurrentSelection.Kind == ECombatTimelineItemKind::Event && EditedAbility->Events.IsValidIndex(CurrentSelection.Index))
	{
		FCombatTimelineEventPoint Copy = EditedAbility->Events[CurrentSelection.Index];
		Copy.TriggerTime += 0.05f;
		NewSel = { ECombatTimelineItemKind::Event, EditedAbility->Events.Add(Copy) };
	}
	else if (CurrentSelection.Kind == ECombatTimelineItemKind::Task && EditedAbility->Tasks.IsValidIndex(CurrentSelection.Index) && EditedAbility->Tasks[CurrentSelection.Index])
	{
		UCombatTimelineTask* Copy = DuplicateObject<UCombatTimelineTask>(EditedAbility->Tasks[CurrentSelection.Index], EditedAbility);
		if (Copy)
		{
			Copy->SetFlags(RF_Transactional);
			Copy->StartTime += 0.05f;
			Copy->EndTime += 0.05f;
			NewSel = { ECombatTimelineItemKind::Task, EditedAbility->Tasks.Add(Copy) };
		}
	}

	if (NewSel.IsValid())
	{
		EditedAbility->MarkPackageDirty();
		if (TimelineWidget.IsValid()) TimelineWidget->SetSelection(NewSel, false);
		HandleSelectionChanged(NewSel);
		RebuildValidationContent();
	}
}

void FCombatAbilityEditorToolkit::DeleteSelection(FCombatTimelineSelection InSelection)
{
	if (!EditedAbility || !InSelection.IsValid())
	{
		return;
	}
	const FScopedTransaction Tx(LOCTEXT("DelItemTx", "Delete Timeline Item"));
	EditedAbility->Modify();

	if (InSelection.Kind == ECombatTimelineItemKind::Window && EditedAbility->Windows.IsValidIndex(InSelection.Index))
	{
		EditedAbility->Windows.RemoveAt(InSelection.Index);
	}
	else if (InSelection.Kind == ECombatTimelineItemKind::Event && EditedAbility->Events.IsValidIndex(InSelection.Index))
	{
		EditedAbility->Events.RemoveAt(InSelection.Index);
	}
	else if (InSelection.Kind == ECombatTimelineItemKind::Task && EditedAbility->Tasks.IsValidIndex(InSelection.Index))
	{
		EditedAbility->Tasks.RemoveAt(InSelection.Index);
	}

	EditedAbility->MarkPackageDirty();
	CurrentSelection = {};
	if (TimelineWidget.IsValid()) TimelineWidget->SetSelection({}, false);
	RebuildInspectorContent();
	RebuildValidationContent();
}

void FCombatAbilityEditorToolkit::SetPreviewTime(float NewTimeSeconds)
{
	if (PreviewViewport.IsValid())
	{
		PreviewViewport->SetPlaying(false);
		PreviewViewport->SetPreviewTime(NewTimeSeconds, false);
	}
}

float FCombatAbilityEditorToolkit::GetPreviewTime() const
{
	return PreviewViewport.IsValid() ? PreviewViewport->GetPreviewTime() : 0.0f;
}

void FCombatAbilityEditorToolkit::RefreshAllPanels()
{
	ValidateSelectionBounds();
	if (AbilityDetailsView.IsValid())
	{
		AbilityDetailsView->ForceRefresh();
	}
	if (PreviewViewport.IsValid())
	{
		PreviewViewport->RefreshPreviewAssets();
	}
	RebuildInspectorContent();
	RebuildValidationContent();
}

void FCombatAbilityEditorToolkit::ValidateSelectionBounds()
{
	if (!EditedAbility)
	{
		CurrentSelection = {};
		return;
	}
	bool bValid = false;
	if (CurrentSelection.Kind == ECombatTimelineItemKind::Window)
		bValid = EditedAbility->Windows.IsValidIndex(CurrentSelection.Index);
	else if (CurrentSelection.Kind == ECombatTimelineItemKind::Event)
		bValid = EditedAbility->Events.IsValidIndex(CurrentSelection.Index);
	else if (CurrentSelection.Kind == ECombatTimelineItemKind::Task)
		bValid = EditedAbility->Tasks.IsValidIndex(CurrentSelection.Index) && EditedAbility->Tasks[CurrentSelection.Index] != nullptr;

	if (!bValid)
	{
		CurrentSelection = {};
		if (TimelineWidget.IsValid()) TimelineWidget->SetSelection({}, false);
	}
}

void FCombatAbilityEditorToolkit::HandleSelectionChanged(FCombatTimelineSelection NewSelection)
{
	CurrentSelection = NewSelection;
	RebuildInspectorContent();
}

void FCombatAbilityEditorToolkit::HandleTimelineModified()
{
	if (SelectedTaskDetailsView.IsValid() && CurrentSelection.Kind == ECombatTimelineItemKind::Task)
	{
		SelectedTaskDetailsView->ForceRefresh();
	}
	RebuildValidationContent();
	if (CurrentSelection.Kind == ECombatTimelineItemKind::Window || CurrentSelection.Kind == ECombatTimelineItemKind::Event)
	{
		// SpinBox 数值通过 Attribute 动态拉取，无需重建控件树以防打断焦点
	}
}

void FCombatAbilityEditorToolkit::RebuildInspectorContent()
{
	if (!InspectorHost.IsValid())
	{
		return;
	}
	ValidateSelectionBounds();

	const FSlateFontInfo HeaderFont = FCoreStyle::GetDefaultFontStyle("Bold", 10);
	const FSlateFontInfo NormalFont = FCoreStyle::GetDefaultFontStyle("Regular", 9);

	// 1. 选中 Timeline Task -> 直接挂载原生反射 DetailsView，支持任意 C++/蓝图子类属性编辑
	if (EditedAbility && CurrentSelection.Kind == ECombatTimelineItemKind::Task &&
		EditedAbility->Tasks.IsValidIndex(CurrentSelection.Index) && EditedAbility->Tasks[CurrentSelection.Index])
	{
		UCombatTimelineTask* Task = EditedAbility->Tasks[CurrentSelection.Index].Get();
		SelectedTaskDetailsView->SetObject(Task, true);

		InspectorHost->SetContent(
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(6.0f, 6.0f, 6.0f, 4.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Font(HeaderFont)
					.Text(FText::FromString(FString::Printf(TEXT("Task: %s (%s)"),
						*Task->TaskName.ToString(), *Task->GetClass()->GetName())))
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("BackToList", "全部列表"))
					.OnClicked_Lambda([this]() { HandleSelectionChanged({}); return FReply::Handled(); })
				]
			]
			+ SVerticalBox::Slot().FillHeight(1.0f)
			[
				SelectedTaskDetailsView.ToSharedRef()
			]
		);
		return;
	}

	// 2. 选中 Window -> 内联属性编辑面板（带 Undo 事务）
	if (EditedAbility && CurrentSelection.Kind == ECombatTimelineItemKind::Window &&
		EditedAbility->Windows.IsValidIndex(CurrentSelection.Index))
	{
		const int32 Idx = CurrentSelection.Index;
		InspectorHost->SetContent(
			SNew(SBorder).Padding(8.0f).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
					[ SNew(STextBlock).Font(HeaderFont).Text(LOCTEXT("WinInspTitle", "状态窗口属性 (Window)")) ]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text(LOCTEXT("BackToListW", "全部列表"))
						.OnClicked_Lambda([this]() { HandleSelectionChanged({}); return FReply::Handled(); })
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
				[
					SNew(STextBlock).Font(NormalFont).Text(LOCTEXT("WinNameLbl", "窗口名称"))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 6)
				[
					SNew(SEditableTextBox)
					.Text_Lambda([this, Idx]()
					{
						return (EditedAbility && EditedAbility->Windows.IsValidIndex(Idx))
							? FText::FromName(EditedAbility->Windows[Idx].WindowName) : FText::GetEmpty();
					})
					.OnTextCommitted_Lambda([this, Idx](const FText& NewText, ETextCommit::Type)
					{
						if (EditedAbility && EditedAbility->Windows.IsValidIndex(Idx))
						{
							const FScopedTransaction Tx(LOCTEXT("RenameWinTx", "Rename Timeline Window"));
							EditedAbility->Modify();
							EditedAbility->Windows[Idx].WindowName = FName(*NewText.ToString());
							EditedAbility->MarkPackageDirty();
							RebuildValidationContent();
						}
					})
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
				[
					SNew(STextBlock).Font(NormalFont).Text(LOCTEXT("WinTagLbl", "窗口标签 (GameplayTag)"))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 6)
				[
					SNew(SEditableTextBox)
					.Text_Lambda([this, Idx]()
					{
						return (EditedAbility && EditedAbility->Windows.IsValidIndex(Idx))
							? FText::FromString(EditedAbility->Windows[Idx].WindowTag.ToString()) : FText::GetEmpty();
					})
					.OnTextCommitted_Lambda([this, Idx](const FText& NewText, ETextCommit::Type)
					{
						if (EditedAbility && EditedAbility->Windows.IsValidIndex(Idx))
						{
							const FScopedTransaction Tx(LOCTEXT("EditWinTagTx", "Edit Window Tag"));
							EditedAbility->Modify();
							EditedAbility->Windows[Idx].WindowTag = FGameplayTag::RequestGameplayTag(FName(*NewText.ToString()), false);
							EditedAbility->MarkPackageDirty();
							RebuildValidationContent();
						}
					})
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(0, 0, 4, 0)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight() [ SNew(STextBlock).Font(NormalFont).Text(LOCTEXT("StartLbl", "起始时间 (s)")) ]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
						[
							SNew(SSpinBox<float>).MinValue(0.0f).MaxValue(10.0f)
							.Value_Lambda([this, Idx]() { return (EditedAbility && EditedAbility->Windows.IsValidIndex(Idx)) ? EditedAbility->Windows[Idx].StartTime : 0.0f; })
							.OnValueCommitted_Lambda([this, Idx](float V, ETextCommit::Type)
							{
								if (EditedAbility && EditedAbility->Windows.IsValidIndex(Idx))
								{
									const FScopedTransaction Tx(LOCTEXT("WinStartTx", "Edit Window StartTime"));
									EditedAbility->Modify();
									EditedAbility->Windows[Idx].StartTime = FMath::Max(0.0f, V);
									EditedAbility->MarkPackageDirty();
									RebuildValidationContent();
								}
							})
						]
					]
					+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(4, 0, 0, 0)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight() [ SNew(STextBlock).Font(NormalFont).Text(LOCTEXT("EndLbl", "结束时间 (s)")) ]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
						[
							SNew(SSpinBox<float>).MinValue(0.0f).MaxValue(10.0f)
							.Value_Lambda([this, Idx]() { return (EditedAbility && EditedAbility->Windows.IsValidIndex(Idx)) ? EditedAbility->Windows[Idx].EndTime : 0.2f; })
							.OnValueCommitted_Lambda([this, Idx](float V, ETextCommit::Type)
							{
								if (EditedAbility && EditedAbility->Windows.IsValidIndex(Idx))
								{
									const FScopedTransaction Tx(LOCTEXT("WinEndTx", "Edit Window EndTime"));
									EditedAbility->Modify();
									EditedAbility->Windows[Idx].EndTime = FMath::Max(0.0f, V);
									EditedAbility->MarkPackageDirty();
									RebuildValidationContent();
								}
							})
						]
					]
				]
			]
		);
		return;
	}

	// 3. 选中 Event -> 内联属性编辑
	if (EditedAbility && CurrentSelection.Kind == ECombatTimelineItemKind::Event &&
		EditedAbility->Events.IsValidIndex(CurrentSelection.Index))
	{
		const int32 Idx = CurrentSelection.Index;
		InspectorHost->SetContent(
			SNew(SBorder).Padding(8.0f).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
					[ SNew(STextBlock).Font(HeaderFont).Text(LOCTEXT("EvInspTitle", "事件点属性 (Event Point)")) ]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text(LOCTEXT("BackToListE", "全部列表"))
						.OnClicked_Lambda([this]() { HandleSelectionChanged({}); return FReply::Handled(); })
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 3) [ SNew(STextBlock).Font(NormalFont).Text(LOCTEXT("EvNameLbl", "事件名称")) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 6)
				[
					SNew(SEditableTextBox)
					.Text_Lambda([this, Idx]() { return (EditedAbility && EditedAbility->Events.IsValidIndex(Idx)) ? FText::FromName(EditedAbility->Events[Idx].EventName) : FText::GetEmpty(); })
					.OnTextCommitted_Lambda([this, Idx](const FText& NewText, ETextCommit::Type)
					{
						if (EditedAbility && EditedAbility->Events.IsValidIndex(Idx))
						{
							const FScopedTransaction Tx(LOCTEXT("RenameEvTx", "Rename Timeline Event"));
							EditedAbility->Modify();
							EditedAbility->Events[Idx].EventName = FName(*NewText.ToString());
							EditedAbility->MarkPackageDirty();
							RebuildValidationContent();
						}
					})
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 3) [ SNew(STextBlock).Font(NormalFont).Text(LOCTEXT("EvTrigLbl", "触发时间 (s)")) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
				[
					SNew(SSpinBox<float>).MinValue(0.0f).MaxValue(10.0f)
					.Value_Lambda([this, Idx]() { return (EditedAbility && EditedAbility->Events.IsValidIndex(Idx)) ? EditedAbility->Events[Idx].TriggerTime : 0.0f; })
					.OnValueCommitted_Lambda([this, Idx](float V, ETextCommit::Type)
					{
						if (EditedAbility && EditedAbility->Events.IsValidIndex(Idx))
						{
							const FScopedTransaction Tx(LOCTEXT("EditEvTimeTx", "Edit Event TriggerTime"));
							EditedAbility->Modify();
							EditedAbility->Events[Idx].TriggerTime = FMath::Max(0.0f, V);
							EditedAbility->MarkPackageDirty();
							RebuildValidationContent();
						}
					})
				]
			]
		);
		return;
	}

	// 4. 默认未选中任何轨 -> 展示点击直达的快速轨道索引列表（对应视频右上角任务列表）
	TSharedRef<SVerticalBox> ListBox = SNew(SVerticalBox);
	ListBox->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
	[
		SNew(STextBlock).Font(HeaderFont).Text(LOCTEXT("QuickListHdr", "轨道快速索引（点击任意条目编辑详情）"))
	];

	if (EditedAbility)
	{
		for (int32 i = 0; i < EditedAbility->Tasks.Num(); ++i)
		{
			const UCombatTimelineTask* T = EditedAbility->Tasks[i].Get();
			const FString Name = T ? FString::Printf(TEXT("[Task] %s (%.2f~%.2fs)"), *T->TaskName.ToString(), T->StartTime, T->EndTime)
				: FString::Printf(TEXT("[Task] <Null #%d>"), i);
			ListBox->AddSlot().AutoHeight().Padding(0, 2)
			[
				SNew(SButton)
				.HAlign(HAlign_Left)
				.Text(FText::FromString(Name))
				.OnClicked_Lambda([this, i]()
				{
					const FCombatTimelineSelection Sel{ ECombatTimelineItemKind::Task, i };
					if (TimelineWidget.IsValid()) TimelineWidget->SetSelection(Sel, false);
					HandleSelectionChanged(Sel);
					return FReply::Handled();
				})
			];
		}

		for (int32 i = 0; i < EditedAbility->Windows.Num(); ++i)
		{
			const FCombatTimelineWindow& W = EditedAbility->Windows[i];
			const FString Name = FString::Printf(TEXT("[Window] %s (%.2f~%.2fs)"), *W.WindowName.ToString(), W.StartTime, W.EndTime);
			ListBox->AddSlot().AutoHeight().Padding(0, 2)
			[
				SNew(SButton)
				.HAlign(HAlign_Left)
				.Text(FText::FromString(Name))
				.OnClicked_Lambda([this, i]()
				{
					const FCombatTimelineSelection Sel{ ECombatTimelineItemKind::Window, i };
					if (TimelineWidget.IsValid()) TimelineWidget->SetSelection(Sel, false);
					HandleSelectionChanged(Sel);
					return FReply::Handled();
				})
			];
		}
	}

	InspectorHost->SetContent(
		SNew(SBorder).Padding(8.0f).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot() [ ListBox ]
		]
	);
}

void FCombatAbilityEditorToolkit::RebuildValidationContent()
{
	if (!ValidationHost.IsValid())
	{
		return;
	}
	ValidationHost->ClearChildren();

	const FSlateFontInfo BoldFont = FCoreStyle::GetDefaultFontStyle("Bold", 9);
	const FSlateFontInfo SmallFont = FCoreStyle::GetDefaultFontStyle("Regular", 9);

	if (!EditedAbility)
	{
		ValidationHost->AddSlot().AutoHeight() [ SNew(STextBlock).Text(LOCTEXT("NoAbility", "未加载技能资产")) ];
		return;
	}

	// 1. 实时合法性校验结果横幅
	TArray<FString> Errors;
	const bool bValid = EditedAbility->ValidateDefinition(Errors);
	const FLinearColor BannerBg = bValid
		? FLinearColor(0.10f, 0.34f, 0.20f, 0.95f)
		: FLinearColor(0.45f, 0.12f, 0.12f, 0.95f);
	const FString BannerText = bValid
		? TEXT("VALID: 配置校验全部通过")
		: FString::Printf(TEXT("INVALID: 发现 %d 项配置错误"), Errors.Num());

	ValidationHost->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
	[
		SNew(SBorder)
		.Padding(FMargin(8.0f, 6.0f))
		.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
		.BorderBackgroundColor(BannerBg)
		[
			SNew(STextBlock)
			.Font(BoldFont)
			.ColorAndOpacity(FLinearColor::White)
			.Text(FText::FromString(BannerText))
		]
	];

	for (const FString& Err : Errors)
	{
		ValidationHost->AddSlot().AutoHeight().Padding(4, 1)
		[
			SNew(STextBlock)
			.Font(SmallFont)
			.AutoWrapText(true)
			.ColorAndOpacity(FLinearColor(1.0f, 0.55f, 0.55f, 1.0f))
			.Text(FText::FromString(TEXT("• ") + Err))
		];
	}

	ValidationHost->AddSlot().AutoHeight().Padding(0, 6) [ SNew(SSeparator) ];

	// 2. 30 FPS 帧数总览表（对应参考视频右下角帧数汇总面板）
	const float EffDur = EditedAbility->GetEffectiveDuration();
	const FString MtgName = EditedAbility->Montage ? EditedAbility->Montage->GetName() : TEXT("<未配置 Montage>");
	ValidationHost->AddSlot().AutoHeight().Padding(0, 2)
	[
		SNew(STextBlock)
		.Font(BoldFont)
		.Text(FText::FromString(FString::Printf(TEXT("蒙太奇: %s   |   倍率: %.2fx"), *MtgName, EditedAbility->PlayRate)))
	];
	ValidationHost->AddSlot().AutoHeight().Padding(0, 1, 0, 4)
	[
		SNew(STextBlock)
		.Font(SmallFont)
		.ColorAndOpacity(FLinearColor(0.75f, 0.85f, 0.96f, 1.0f))
		.Text(FText::FromString(FString::Printf(TEXT("有效时长: %.3fs (%d 帧 @ 30FPS)  |  防穿模间距: %.0fcm"),
			EffDur, FMath::RoundToInt(EffDur * 30.0f), EditedAbility->MinTargetSpacing)))
	];

	// 窗口汇总
	FString WinSummary = TEXT("窗口 (30FPS): ");
	for (int32 i = 0; i < EditedAbility->Windows.Num(); ++i)
	{
		const FCombatTimelineWindow& W = EditedAbility->Windows[i];
		if (i > 0) WinSummary += TEXT(" | ");
		WinSummary += FString::Printf(TEXT("%s %d~%dF"),
			*W.WindowName.ToString(), FMath::RoundToInt(W.StartTime * 30.0f), FMath::RoundToInt(W.EndTime * 30.0f));
	}
	if (EditedAbility->Windows.IsEmpty()) WinSummary += TEXT("无");

	ValidationHost->AddSlot().AutoHeight().Padding(0, 2)
	[
		SNew(STextBlock)
		.Font(SmallFont)
		.AutoWrapText(true)
		.ColorAndOpacity(FLinearColor(0.62f, 0.92f, 0.74f, 1.0f))
		.Text(FText::FromString(WinSummary))
	];

	// 任务汇总
	for (int32 i = 0; i < EditedAbility->Tasks.Num(); ++i)
	{
		const UCombatTimelineTask* T = EditedAbility->Tasks[i].Get();
		if (!T) continue;
		const int32 F0 = FMath::RoundToInt(T->StartTime * 30.0f);
		const int32 F1 = FMath::RoundToInt(T->EndTime * 30.0f);
		FString Extra;
		if (const UCombatTask_MeleeHitbox* H = Cast<UCombatTask_MeleeHitbox>(T))
		{
			Extra = FString::Printf(TEXT(" [HP=%.0f 架势=%.0f 半径=%.0f 长度=%.0f]"),
				H->HealthDamage, H->PostureDamage, H->HitRadius, H->ReachLength);
		}
		else if (const UCombatTask_MotionWarp* W = Cast<UCombatTask_MotionWarp>(T))
		{
			Extra = FString::Printf(TEXT(" [搜索=%.0f 停靠=%.0f]"), W->SearchRadius, W->DesiredStopDistance);
		}
		else if (const UCombatTask_HitStop* S = Cast<UCombatTask_HitStop>(T))
		{
			Extra = FString::Printf(TEXT(" [时缓=%.2fx]"), S->TimeDilation);
		}
		ValidationHost->AddSlot().AutoHeight().Padding(0, 1)
		[
			SNew(STextBlock)
			.Font(SmallFont)
			.AutoWrapText(true)
			.ColorAndOpacity(FLinearColor(0.95f, 0.86f, 0.65f, 1.0f))
			.Text(FText::FromString(FString::Printf(TEXT("• %s: %d~%dF (%.2f~%.2fs)%s"),
				*T->TaskName.ToString(), F0, F1, T->StartTime, T->EndTime, *Extra)))
		];
	}
}

#undef LOCTEXT_NAMESPACE
