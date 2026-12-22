#include "ComboEditor/CombatComboEditorToolkit.h"
#include "ComboEditor/CombatComboGraph.h"
#include "ComboEditor/CombatComboGraphNode.h"
#include "ComboEditor/CombatComboGraphSchema.h"
#include "Combo/CombatComboConfig.h"
#include "Combo/CombatComboComponent.h"
#include "Combo/CombatComboTypes.h"
#include "CombatTags.h"
#include "Data/CombatAbilityDefinition.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "Framework/Commands/GenericCommands.h"
#include "GraphEditor.h"
#include "IDetailsView.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "PBZCombatComboEditor"

const FName FCombatComboEditorToolkit::ToolkitFName(TEXT("PBZCombatComboEditor"));
const FName FCombatComboEditorToolkit::GraphTabId(TEXT("PBZCombatCombo_Graph"));
const FName FCombatComboEditorToolkit::DetailsTabId(TEXT("PBZCombatCombo_Details"));
const FName FCombatComboEditorToolkit::ValidationTabId(TEXT("PBZCombatCombo_Validation"));

FCombatComboEditorToolkit::~FCombatComboEditorToolkit()
{
	if (GEditor)
	{
		GEditor->UnregisterForUndo(this);
	}
}

void FCombatComboEditorToolkit::InitComboEditor(
	const EToolkitMode::Type Mode,
	const TSharedPtr<IToolkitHost>& InitToolkitHost,
	UCombatComboConfig* InComboConfig)
{
	EditedComboConfig = InComboConfig;

	if (GEditor)
	{
		GEditor->RegisterForUndo(this);
	}

	// 构建瞬态连招图对象并从 DT_ComboDefinitions 填充节点与自动引用节点
	ComboGraph = NewObject<UCombatComboGraph>(GetTransientPackage(), NAME_None, RF_Transactional);
	ComboGraph->Schema = UCombatComboGraphSchema::StaticClass();
	ComboGraph->ComboConfig = EditedComboConfig;
	ComboGraph->RebuildFromComboConfig(false);

	// 绑定键盘删除快捷键
	GraphCommands = MakeShared<FUICommandList>();
	GraphCommands->MapAction(
		FGenericCommands::Get().Delete,
		FExecuteAction::CreateSP(this, &FCombatComboEditorToolkit::DeleteSelectedNodes));

	FPropertyEditorModule& PropModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	FDetailsViewArgs DetailsArgs;
	DetailsArgs.bUpdatesFromSelection = false;
	DetailsArgs.bLockable = false;
	DetailsArgs.bAllowSearch = true;
	DetailsArgs.bShowOptions = false;
	DetailsArgs.NotifyHook = this;
	DetailsView = PropModule.CreateDetailView(DetailsArgs);
	DetailsView->SetObject(EditedComboConfig);

	const TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout("PBZCombatComboEditor_Layout_v1")
		->AddArea
		(
			FTabManager::NewPrimaryArea()
			->SetOrientation(Orient_Horizontal)
			->Split
			(
				// 左侧主画布（72%）：顶栏 + 全局技能栏 + 可视化连招树图
				FTabManager::NewStack()
				->SetSizeCoefficient(0.72f)
				->AddTab(GraphTabId, ETabState::OpenedTab)
				->SetHideTabWell(true)
			)
			->Split
			(
				// 右侧栏（28%）：上总配置/节点详情 + 下 PIE 追踪与合法性校验
				FTabManager::NewSplitter()
				->SetSizeCoefficient(0.28f)
				->SetOrientation(Orient_Vertical)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.68f)
					->AddTab(DetailsTabId, ETabState::OpenedTab)
				)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.32f)
					->AddTab(ValidationTabId, ETabState::OpenedTab)
				)
			)
		);

	InitAssetEditor(
		Mode, InitToolkitHost, ToolkitFName, Layout,
		/*bCreateDefaultStandaloneMenu=*/true,
		/*bCreateDefaultToolbar=*/true,
		InComboConfig);

	RefreshAll();
}

FText FCombatComboEditorToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("ComboBaseName", "PBZ Combat Combo Tree Editor");
}

void FCombatComboEditorToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(LOCTEXT("ComboWorkspaceCat", "PBZ Combat Combo Tree"));
	FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

	InTabManager->RegisterTabSpawner(GraphTabId, FOnSpawnTab::CreateSP(this, &FCombatComboEditorToolkit::SpawnGraphTab))
		.SetDisplayName(LOCTEXT("GraphTabName", "可视化连招树 (Combo Tree)"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef());

	InTabManager->RegisterTabSpawner(DetailsTabId, FOnSpawnTab::CreateSP(this, &FCombatComboEditorToolkit::SpawnDetailsTab))
		.SetDisplayName(LOCTEXT("DetailsTabName", "连招总配置 (DA_Combo)"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef());

	InTabManager->RegisterTabSpawner(ValidationTabId, FOnSpawnTab::CreateSP(this, &FCombatComboEditorToolkit::SpawnValidationTab))
		.SetDisplayName(LOCTEXT("ValTabName", "PIE 追踪与校验"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef());
}

void FCombatComboEditorToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);
	InTabManager->UnregisterTabSpawner(GraphTabId);
	InTabManager->UnregisterTabSpawner(DetailsTabId);
	InTabManager->UnregisterTabSpawner(ValidationTabId);
}

void FCombatComboEditorToolkit::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(EditedComboConfig);
	Collector.AddReferencedObject(ComboGraph);
}

void FCombatComboEditorToolkit::NotifyPostChange(const FPropertyChangedEvent& PropertyChangedEvent, FProperty* PropertyThatChanged)
{
	if (!EditedComboConfig)
	{
		return;
	}

	if (SelectedGraphObject.IsValid() && Cast<UEdGraphNode>(SelectedGraphObject.Get()))
	{
		// 编辑了连招节点或跳转边属性 -> 同步写回 DT_ComboDefinitions 并刷新节点卡片外观
		if (ComboGraph)
		{
			ComboGraph->SyncToDataTable();
			ComboGraph->NotifyGraphChanged();
		}
	}
	else
	{
		// 编辑了 DA_Combo 总配置（如切换了 DT / 注册表 / 全局技能）
		EditedComboConfig->MarkPackageDirty();
		const FName PropName = PropertyThatChanged ? PropertyThatChanged->GetFName() : NAME_None;
		if (PropName == GET_MEMBER_NAME_CHECKED(UCombatComboConfig, NodesTable) ||
			PropName == GET_MEMBER_NAME_CHECKED(UCombatComboConfig, EntryComboTag))
		{
			if (ComboGraph)
			{
				ComboGraph->RebuildFromComboConfig(false);
			}
		}
		RebuildGlobalAbilitiesBarContent();
	}

	RebuildValidationAndPIEContent();
}

void FCombatComboEditorToolkit::PostUndo(bool bSuccess)
{
	if (bSuccess)
	{
		if (ComboGraph)
		{
			ComboGraph->SyncToDataTable();
			ComboGraph->NotifyGraphChanged();
		}
		RefreshAll();
	}
}

void FCombatComboEditorToolkit::PostRedo(bool bSuccess)
{
	if (bSuccess)
	{
		if (ComboGraph)
		{
			ComboGraph->SyncToDataTable();
			ComboGraph->NotifyGraphChanged();
		}
		RefreshAll();
	}
}

void FCombatComboEditorToolkit::Tick(float DeltaTime)
{
	PIEPollAccumulator += DeltaTime;
	if (PIEPollAccumulator < 0.08f)
	{
		return;
	}
	PIEPollAccumulator = 0.0f;

	UCombatComboComponent* PIECombo = FindActivePIEComboComponent();
	TrackedPIECombo = PIECombo;

	if (!ComboGraph)
	{
		return;
	}

	if (PIECombo)
	{
		const FGameplayTag CurNode = PIECombo->GetCurrentComboTag();
		const FGameplayTag LastFrom = PIECombo->GetLastTransitionFromTag();
		const FGameplayTag LastTo = PIECombo->GetLastTransitionToTag();
		const UWorld* W = PIECombo->GetWorld();
		const double Now = W ? W->GetTimeSeconds() : 0.0;
		const bool bRecent = (Now - PIECombo->GetLastTransitionTimeSeconds()) <= 0.65;
		ComboGraph->UpdatePIEHighlight(CurNode, LastFrom, LastTo, bRecent);

		const FString Telemetry = FString::Printf(TEXT("PIE 追踪 [%s] | 节点: %s | 技能: %s | 窗口: %s | 缓冲: %s"),
			*GetNameSafe(PIECombo->GetOwner()),
			*UCombatComboGraphNode_State::ShortTag(CurNode),
			*UCombatComboGraphNode_State::ShortTag(PIECombo->GetActiveAbilityTag()),
			*PIECombo->GetActiveWindowTags().ToStringSimple(),
			*UCombatComboGraphNode_State::ShortTag(PIECombo->GetBufferedIntentTag()));
		if (Telemetry != LastPIETelemetryLine)
		{
			LastPIETelemetryLine = Telemetry;
			RebuildValidationAndPIEContent();
		}
	}
	else if (!LastPIETelemetryLine.IsEmpty())
	{
		LastPIETelemetryLine.Empty();
		ComboGraph->UpdatePIEHighlight(FGameplayTag(), FGameplayTag(), FGameplayTag(), false);
		RebuildValidationAndPIEContent();
	}
}

TStatId FCombatComboEditorToolkit::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(FCombatComboEditorToolkit, STATGROUP_Tickables);
}

TSharedRef<SDockTab> FCombatComboEditorToolkit::SpawnGraphTab(const FSpawnTabArgs& Args)
{
	SGraphEditor::FGraphEditorEvents Events;
	Events.OnSelectionChanged = SGraphEditor::FOnSelectionChanged::CreateSP(this, &FCombatComboEditorToolkit::OnSelectedNodesChanged);
	Events.OnNodeDoubleClicked = FSingleNodeEvent::CreateSP(this, &FCombatComboEditorToolkit::OnNodeDoubleClicked);

	FGraphAppearanceInfo Appearance;
	Appearance.CornerText = LOCTEXT("GraphCorner", "PBZ COMBO TREE");

	SAssignNew(GraphEditor, SGraphEditor)
		.AdditionalCommands(GraphCommands)
		.IsEditable(true)
		.Appearance(Appearance)
		.GraphToEdit(ComboGraph)
		.GraphEvents(Events)
		.ShowGraphStateOverlay(false);

	return SNew(SDockTab)
		.Label(LOCTEXT("ComboGraphTab", "连招树编辑器"))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				BuildTopToolbar()
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				BuildGlobalAbilitiesBar()
			]
			+ SVerticalBox::Slot().FillHeight(1.0f)
			[
				GraphEditor.ToSharedRef()
			]
		];
}

TSharedRef<SDockTab> FCombatComboEditorToolkit::SpawnDetailsTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.Label(LOCTEXT("ComboDetailsTab", "连招总配置 (DA_Combo)"))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
					.Text_Lambda([this]()
					{
						if (UCombatComboGraphNode_State* SN = Cast<UCombatComboGraphNode_State>(SelectedGraphObject.Get()))
						{
							return FText::FromString(TEXT("当前选中节点: ") + SN->GetNodeTitle(ENodeTitleType::FullTitle).ToString());
						}
						if (UCombatComboGraphNode_Reference* RN = Cast<UCombatComboGraphNode_Reference>(SelectedGraphObject.Get()))
						{
							return FText::FromString(TEXT("当前选中引用: ") + RN->GetNodeTitle(ENodeTitleType::FullTitle).ToString());
						}
						if (Cast<UCombatComboGraphNode_Transition>(SelectedGraphObject.Get()))
						{
							return LOCTEXT("SelTransHdr", "当前选中跳转连线规则 (Transitions)");
						}
						return LOCTEXT("SelRootHdr", "连招总配置 (DA_Combo)");
					})
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Visibility_Lambda([this]() { return SelectedGraphObject.IsValid() ? EVisibility::Visible : EVisibility::Collapsed; })
					.Text(LOCTEXT("BackToRootCfg", "返回总配置"))
					.OnClicked_Lambda([this]()
					{
						SelectedGraphObject.Reset();
						if (DetailsView.IsValid()) DetailsView->SetObject(EditedComboConfig, true);
						return FReply::Handled();
					})
				]
			]
			+ SVerticalBox::Slot().FillHeight(1.0f)
			[
				DetailsView.ToSharedRef()
			]
		];
}

TSharedRef<SDockTab> FCombatComboEditorToolkit::SpawnValidationTab(const FSpawnTabArgs& Args)
{
	SAssignNew(ValidationHost, SVerticalBox);
	RebuildValidationAndPIEContent();

	return SNew(SDockTab)
		.Label(LOCTEXT("ComboValTab", "PIE 追踪与校验"))
		[
			SNew(SBorder)
			.Padding(6.0f)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot() [ ValidationHost.ToSharedRef() ]
			]
		];
}

TSharedRef<SWidget> FCombatComboEditorToolkit::BuildTopToolbar()
{
	return SNew(SBorder)
		.Padding(FMargin(6.0f, 4.0f))
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton).ContentPadding(FMargin(6.0f, 2.0f))
				.Text(LOCTEXT("AddNodeBtn", "+ 新增技能节点"))
				.OnClicked_Lambda([this]() { AddNewSkillNode(); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton).ContentPadding(FMargin(6.0f, 2.0f))
				.Text(LOCTEXT("AutoLayoutBtn", "自动排版"))
				.OnClicked_Lambda([this]() { AutoLayoutAndSync(); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton).ContentPadding(FMargin(6.0f, 2.0f))
				.Text(LOCTEXT("RefPresetBtn", "+ 引用预设 (循环 A/B)"))
				.OnClicked_Lambda([this]() { AddLoopBackABPreset(); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton).ContentPadding(FMargin(6.0f, 2.0f))
				.Text(LOCTEXT("ZoomFitBtn", "适应视图"))
				.OnClicked_Lambda([this]() { ZoomToFitGraph(); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton).ContentPadding(FMargin(6.0f, 2.0f))
				.Text(LOCTEXT("DelNodeBtn", "删除选中"))
				.OnClicked_Lambda([this]() { DeleteSelectedNodes(); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(6.0f, 0.0f, 2.0f, 0.0f)
			[
				SNew(SButton).ContentPadding(FMargin(6.0f, 2.0f))
				.Text(LOCTEXT("OpenDTBtn", "打开 DT_ComboDefinitions"))
				.OnClicked_Lambda([this]() { OpenDataTableAsset(); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f, 0.0f)
			[
				SNew(SButton).ContentPadding(FMargin(6.0f, 2.0f))
				.Text(LOCTEXT("SaveAllBtn", "保存全部 (DA+DT)"))
				.OnClicked_Lambda([this]() { SaveAllComboAssets(); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f) [ SNullWidget::NullWidget ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f)
			[
				SNew(STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
				.ColorAndOpacity_Lambda([this]()
				{
					return TrackedPIECombo.IsValid()
						? FLinearColor(0.35f, 0.95f, 0.58f, 1.0f)
						: FLinearColor(0.68f, 0.72f, 0.80f, 1.0f);
				})
				.Text_Lambda([this]()
				{
					if (UCombatComboComponent* C = TrackedPIECombo.Get())
					{
						return FText::FromString(FString::Printf(TEXT("● 调试对象 (PIE): %s"), *GetNameSafe(C->GetOwner())));
					}
					return LOCTEXT("PIEWaiting", "○ 调试对象 (PIE): 等待 PIE 运行...");
				})
			]
		];
}

TSharedRef<SWidget> FCombatComboEditorToolkit::BuildGlobalAbilitiesBar()
{
	SAssignNew(GlobalAbilitiesHost, SWrapBox).UseAllottedSize(true);
	RebuildGlobalAbilitiesBarContent();

	return SNew(SBorder)
		.Padding(FMargin(6.0f, 4.0f))
		.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.075f, 0.085f, 0.110f, 1.0f))
		[
			GlobalAbilitiesHost.ToSharedRef()
		];
}

void FCombatComboEditorToolkit::RebuildGlobalAbilitiesBarContent()
{
	if (!GlobalAbilitiesHost.IsValid())
	{
		return;
	}
	GlobalAbilitiesHost->ClearChildren();

	GlobalAbilitiesHost->AddSlot().VAlign(VAlign_Center).Padding(2.0f, 2.0f, 8.0f, 2.0f)
	[
		SNew(STextBlock)
		.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
		.ColorAndOpacity(FLinearColor(0.76f, 0.82f, 0.90f, 1.0f))
		.Text(LOCTEXT("GlobalBarLbl", "全局 / 反应技能栏 (独立于连招树):"))
	];

	if (EditedComboConfig)
	{
		for (const FCombatGlobalAbilityEntry& Entry : EditedComboConfig->GlobalAbilities)
		{
			FString Prefix;
			FLinearColor PillBg;
			switch (Entry.Kind)
			{
			case ECombatGlobalAbilityKind::Active:
				Prefix = TEXT("[主动] ");
				PillBg = FLinearColor(0.14f, 0.34f, 0.56f, 0.95f);
				break;
			case ECombatGlobalAbilityKind::State:
				Prefix = TEXT("[状态] ");
				PillBg = FLinearColor(0.12f, 0.42f, 0.38f, 0.95f);
				break;
			default:
				Prefix = TEXT("[反应] ");
				PillBg = FLinearColor(0.42f, 0.20f, 0.48f, 0.95f);
				break;
			}

			const FString Label = Prefix + (!Entry.DisplayName.IsEmpty()
				? Entry.DisplayName.ToString()
				: UCombatComboGraphNode_State::ShortTag(Entry.AbilityTag)) + TEXT(" [DA+GA]");
			const FGameplayTag AbTag = Entry.AbilityTag;

			GlobalAbilitiesHost->AddSlot().Padding(3.0f, 2.0f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(PillBg)
				.ContentPadding(FMargin(6.0f, 2.0f))
				.ToolTipText(LOCTEXT("OpenGlobalTip", "点击直接打开该技能的时间轴编辑器"))
				.OnClicked_Lambda([this, AbTag]()
				{
					OpenAbilityDefinitionByTag(AbTag);
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
					.ColorAndOpacity(FLinearColor::White)
					.Text(FText::FromString(Label))
				]
			];
		}
	}

	GlobalAbilitiesHost->AddSlot().Padding(6.0f, 2.0f, 2.0f, 2.0f)
	[
		SNew(SButton)
		.ContentPadding(FMargin(6.0f, 2.0f))
		.Text(LOCTEXT("AddGlobalBtn", "+ 配置全局技能"))
		.OnClicked_Lambda([this]() { AddGlobalAbilityEntry(); return FReply::Handled(); })
	];
}

void FCombatComboEditorToolkit::RebuildValidationAndPIEContent()
{
	if (!ValidationHost.IsValid())
	{
		return;
	}
	ValidationHost->ClearChildren();

	const FSlateFontInfo BoldFont = FCoreStyle::GetDefaultFontStyle("Bold", 9);
	const FSlateFontInfo SmallFont = FCoreStyle::GetDefaultFontStyle("Regular", 9);

	// 1. PIE 实时追踪状态框
	const bool bInPIE = TrackedPIECombo.IsValid();
	ValidationHost->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
	[
		SNew(SBorder)
		.Padding(FMargin(8.0f, 6.0f))
		.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
		.BorderBackgroundColor(bInPIE ? FLinearColor(0.10f, 0.24f, 0.36f, 0.95f) : FLinearColor(0.12f, 0.13f, 0.16f, 0.95f))
		[
			SNew(STextBlock)
			.Font(SmallFont)
			.AutoWrapText(true)
			.ColorAndOpacity(bInPIE ? FLinearColor(0.68f, 0.94f, 1.0f, 1.0f) : FLinearColor(0.74f, 0.78f, 0.84f, 1.0f))
			.Text(FText::FromString(bInPIE
				? LastPIETelemetryLine
				: TEXT("未运行游戏：点击 PIE 运行后，打开本编辑器即可实时追踪角色状态机、当前开放窗口与触发连线。")))
		]
	];

	// 2. 合法性实时校验横幅
	if (!EditedComboConfig)
	{
		return;
	}

	TArray<FString> Errors;
	const bool bValid = EditedComboConfig->ValidateComboConfig(Errors);
	const FLinearColor ValBg = bValid
		? FLinearColor(0.10f, 0.36f, 0.22f, 0.95f)
		: FLinearColor(0.46f, 0.12f, 0.12f, 0.95f);

	ValidationHost->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
	[
		SNew(SBorder)
		.Padding(FMargin(8.0f, 6.0f))
		.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
		.BorderBackgroundColor(ValBg)
		[
			SNew(STextBlock)
			.Font(BoldFont)
			.ColorAndOpacity(FLinearColor::White)
			.Text(FText::FromString(bValid
				? TEXT("VALID: 派生表与技能注册表校验通过。")
				: FString::Printf(TEXT("INVALID: 发现 %d 项连招配置错误"), Errors.Num())))
		]
	];

	for (const FString& Err : Errors)
	{
		ValidationHost->AddSlot().AutoHeight().Padding(4, 1)
		[
			SNew(STextBlock)
			.Font(SmallFont)
			.AutoWrapText(true)
			.ColorAndOpacity(FLinearColor(1.0f, 0.56f, 0.56f, 1.0f))
			.Text(FText::FromString(TEXT("• ") + Err))
		];
	}

	// 3. 节点图统计摘要
	int32 StateCount = 0, RefCount = 0, EdgeCount = 0;
	if (ComboGraph)
	{
		for (UEdGraphNode* N : ComboGraph->Nodes)
		{
			if (Cast<UCombatComboGraphNode_State>(N)) ++StateCount;
			else if (Cast<UCombatComboGraphNode_Reference>(N)) ++RefCount;
			else if (Cast<UCombatComboGraphNode_Transition>(N)) ++EdgeCount;
		}
	}

	ValidationHost->AddSlot().AutoHeight().Padding(0, 6) [ SNew(SSeparator) ];
	ValidationHost->AddSlot().AutoHeight().Padding(2, 2)
	[
		SNew(STextBlock)
		.Font(SmallFont)
		.ColorAndOpacity(FLinearColor(0.76f, 0.84f, 0.92f, 1.0f))
		.Text(FText::FromString(FString::Printf(
			TEXT("正式节点: %d   |   紫色引用: %d   |   派生连线: %d   |   全局技能: %d"),
			StateCount, RefCount, EdgeCount, EditedComboConfig->GlobalAbilities.Num())))
	];
	ValidationHost->AddSlot().AutoHeight().Padding(2, 2)
	[
		SNew(STextBlock)
		.Font(SmallFont)
		.ColorAndOpacity(FLinearColor(0.60f, 0.68f, 0.78f, 1.0f))
		.Text(LOCTEXT("GraphHint", "提示：双击蓝绿技能节点直达时间轴编辑器；双击紫色引用节点定位原节点；选中 ⇄ 徽章编辑跳转规则。"))
	];
}

void FCombatComboEditorToolkit::OnSelectedNodesChanged(const TSet<UObject*>& NewSelection)
{
	if (NewSelection.Num() == 1)
	{
		UObject* First = *NewSelection.CreateConstIterator();
		SelectedGraphObject = First;
		if (DetailsView.IsValid())
		{
			DetailsView->SetObject(First, true);
		}
	}
	else
	{
		SelectedGraphObject.Reset();
		if (DetailsView.IsValid())
		{
			DetailsView->SetObject(EditedComboConfig, true);
		}
	}
}

void FCombatComboEditorToolkit::OnNodeDoubleClicked(UEdGraphNode* Node)
{
	if (UCombatComboGraphNode_State* SN = Cast<UCombatComboGraphNode_State>(Node))
	{
		if (SN->AbilityTag.IsValid())
		{
			OpenAbilityDefinitionByTag(SN->AbilityTag);
		}
	}
	else if (UCombatComboGraphNode_Reference* RN = Cast<UCombatComboGraphNode_Reference>(Node))
	{
		// 双击紫色引用节点 -> 镜头平滑跳转并选中目标正式节点
		if (ComboGraph && GraphEditor.IsValid())
		{
			if (UCombatComboGraphNode_State* TargetState = ComboGraph->FindStateNodeByTag(RN->ReferencedComboTag))
			{
				GraphEditor->JumpToNode(TargetState, false);
			}
		}
	}
}

UCombatComboComponent* FCombatComboEditorToolkit::FindActivePIEComboComponent() const
{
	if (!GEditor || !GEditor->PlayWorld)
	{
		return nullptr;
	}
	UWorld* PIEWorld = GEditor->PlayWorld;
	// 优先追踪本地玩家控制的带有匹配 ComboConfig 的角色
	if (APlayerController* PC = PIEWorld->GetFirstPlayerController())
	{
		if (APawn* Pawn = PC->GetPawn())
		{
			if (UCombatComboComponent* Comp = Pawn->FindComponentByClass<UCombatComboComponent>())
			{
				return Comp;
			}
		}
	}
	for (TActorIterator<AActor> It(PIEWorld); It; ++It)
	{
		if (UCombatComboComponent* Comp = It->FindComponentByClass<UCombatComboComponent>())
		{
			if (!EditedComboConfig || Comp->ComboConfig == EditedComboConfig)
			{
				return Comp;
			}
		}
	}
	return nullptr;
}

UCombatComboGraphNode_State* FCombatComboEditorToolkit::AddNewSkillNode()
{
	if (!ComboGraph)
	{
		return nullptr;
	}
	const FScopedTransaction Tx(LOCTEXT("AddComboNodeBtnTx", "Add Combo Skill Node"));
	ComboGraph->Modify();

	FVector2D SpawnPos(320.0f, 120.0f);
	if (UCombatComboGraphNode_State* Sel = Cast<UCombatComboGraphNode_State>(SelectedGraphObject.Get()))
	{
		SpawnPos = FVector2D(Sel->NodePosX + 295.0f, Sel->NodePosY);
	}

	const FName NewName(*FString::Printf(TEXT("Attack_Custom_%d"), ComboGraph->Nodes.Num() + 1));
	UCombatComboGraphNode_State* Node = ComboGraph->CreateSkillNode(NewName, FGameplayTag(), FGameplayTag(), SpawnPos, false);

	if (UCombatComboGraphNode_State* Sel = Cast<UCombatComboGraphNode_State>(SelectedGraphObject.Get()))
	{
		FCombatComboTransition Tr;
		Tr.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Light;
		if (!Sel->bIsEntryNode)
		{
			Tr.RequiredWindowTags.AddTag(PBZCombatTags::Combo_Window_Combo);
		}
		ComboGraph->ConnectNodes(Sel, Node, Tr);
	}

	ComboGraph->SyncToDataTable();
	ComboGraph->NotifyGraphChanged();
	RebuildValidationAndPIEContent();
	return Node;
}

void FCombatComboEditorToolkit::AutoLayoutAndSync()
{
	if (!ComboGraph)
	{
		return;
	}
	const FScopedTransaction Tx(LOCTEXT("AutoLayoutComboTx", "Auto Layout Combo Tree"));
	ComboGraph->Modify();
	ComboGraph->AutoLayoutTree();
	ComboGraph->SyncToDataTable();
	ComboGraph->NotifyGraphChanged();
	ZoomToFitGraph();
}

void FCombatComboEditorToolkit::AddLoopBackABPreset()
{
	if (!ComboGraph)
	{
		return;
	}
	UCombatComboGraphNode_State* Src = Cast<UCombatComboGraphNode_State>(SelectedGraphObject.Get());
	if (!Src || Src->bIsEntryNode)
	{
		return;
	}

	const FScopedTransaction Tx(LOCTEXT("AddLoopABPresetTx", "Add Loop-Back A/B Reference Preset"));
	ComboGraph->Modify();

	const FGameplayTag TagA = FGameplayTag::RequestGameplayTag(TEXT("CombatCombo.Node.HeiMoShang.AttackA"), false);
	const FGameplayTag TagB = FGameplayTag::RequestGameplayTag(TEXT("CombatCombo.Node.HeiMoShang.AttackB"), false);

	if (TagA.IsValid())
	{
		UCombatComboGraphNode_Reference* RefA = ComboGraph->CreateReferenceNode(TagA, FVector2D(Src->NodePosX + 280.0f, Src->NodePosY));
		FCombatComboTransition TrA;
		TrA.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Light;
		TrA.TargetComboTag = TagA;
		TrA.RequiredWindowTags.AddTag(PBZCombatTags::Combo_Window_Combo);
		TrA.TransitionPriority = 90;
		ComboGraph->ConnectNodes(Src, RefA, TrA);
	}
	if (TagB.IsValid())
	{
		UCombatComboGraphNode_Reference* RefB = ComboGraph->CreateReferenceNode(TagB, FVector2D(Src->NodePosX + 280.0f, Src->NodePosY + 68.0f));
		FCombatComboTransition TrB;
		TrB.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Heavy;
		TrB.TargetComboTag = TagB;
		TrB.RequiredWindowTags.AddTag(PBZCombatTags::Combo_Window_Combo);
		TrB.TransitionPriority = 90;
		ComboGraph->ConnectNodes(Src, RefB, TrB);
	}

	ComboGraph->SyncToDataTable();
	ComboGraph->NotifyGraphChanged();
	RebuildValidationAndPIEContent();
}

void FCombatComboEditorToolkit::ZoomToFitGraph()
{
	if (GraphEditor.IsValid())
	{
		GraphEditor->ZoomToFit(/*bOnlySelection=*/false);
	}
}

void FCombatComboEditorToolkit::DeleteSelectedNodes()
{
	if (!ComboGraph || !GraphEditor.IsValid())
	{
		return;
	}
	const FGraphPanelSelectionSet Sel = GraphEditor->GetSelectedNodes();
	if (Sel.IsEmpty())
	{
		return;
	}

	const FScopedTransaction Tx(LOCTEXT("DelComboNodesTx", "Delete Combo Nodes"));
	ComboGraph->Modify();

	TArray<UEdGraphNode*> ToDelete;
	for (UObject* Obj : Sel)
	{
		if (UEdGraphNode* N = Cast<UEdGraphNode>(Obj))
		{
			if (N->CanUserDeleteNode())
			{
				ToDelete.AddUnique(N);
				// 删除状态/引用节点时，连带清理挂在它身上的 Transition 边节点
				for (UEdGraphPin* Pin : N->Pins)
				{
					if (!Pin) continue;
					for (UEdGraphPin* Linked : Pin->LinkedTo)
					{
						if (UCombatComboGraphNode_Transition* Tr = Linked ? Cast<UCombatComboGraphNode_Transition>(Linked->GetOwningNode()) : nullptr)
						{
							ToDelete.AddUnique(Tr);
						}
					}
				}
			}
		}
	}

	for (UEdGraphNode* N : ToDelete)
	{
		N->BreakAllNodeLinks();
		ComboGraph->RemoveNode(N);
	}

	SelectedGraphObject.Reset();
	if (DetailsView.IsValid())
	{
		DetailsView->SetObject(EditedComboConfig, true);
	}
	ComboGraph->SyncToDataTable();
	ComboGraph->NotifyGraphChanged();
	RebuildValidationAndPIEContent();
}

void FCombatComboEditorToolkit::OpenDataTableAsset()
{
	if (EditedComboConfig && EditedComboConfig->NodesTable && GEditor)
	{
		if (UAssetEditorSubsystem* Sub = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			Sub->OpenEditorForAsset(EditedComboConfig->NodesTable);
		}
	}
}

bool FCombatComboEditorToolkit::SaveAllComboAssets()
{
	if (!EditedComboConfig)
	{
		return false;
	}
	if (ComboGraph)
	{
		ComboGraph->SyncToDataTable();
	}
	TArray<UPackage*> Packages;
	if (UPackage* P1 = EditedComboConfig->GetOutermost()) Packages.AddUnique(P1);
	if (EditedComboConfig->NodesTable)
	{
		if (UPackage* P2 = EditedComboConfig->NodesTable->GetOutermost()) Packages.AddUnique(P2);
	}
	if (EditedComboConfig->AbilityRegistry)
	{
		if (UPackage* P3 = EditedComboConfig->AbilityRegistry->GetOutermost()) Packages.AddUnique(P3);
	}
	return FEditorFileUtils::PromptForCheckoutAndSave(Packages, /*bCheckDirty=*/false, /*bPromptToSave=*/false) == FEditorFileUtils::PR_Success;
}

void FCombatComboEditorToolkit::AddGlobalAbilityEntry()
{
	if (!EditedComboConfig)
	{
		return;
	}
	const FScopedTransaction Tx(LOCTEXT("AddGlobalAbTx", "Add Global Combat Ability"));
	EditedComboConfig->Modify();

	FCombatGlobalAbilityEntry Entry;
	Entry.DisplayName = LOCTEXT("NewGlobalName", "新全局技能");
	Entry.Kind = ECombatGlobalAbilityKind::Active;
	Entry.Priority = 200;
	EditedComboConfig->GlobalAbilities.Add(Entry);
	EditedComboConfig->MarkPackageDirty();

	RebuildGlobalAbilitiesBarContent();
	if (DetailsView.IsValid())
	{
		SelectedGraphObject.Reset();
		DetailsView->SetObject(EditedComboConfig, true);
	}
	RebuildValidationAndPIEContent();
}

void FCombatComboEditorToolkit::OpenAbilityDefinitionByTag(FGameplayTag AbilityTag)
{
	if (!EditedComboConfig || !EditedComboConfig->AbilityRegistry || !AbilityTag.IsValid() || !GEditor)
	{
		return;
	}
	if (UCombatAbilityDefinition* Def = EditedComboConfig->AbilityRegistry->FindDefinition(AbilityTag))
	{
		if (UAssetEditorSubsystem* Sub = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			Sub->OpenEditorForAsset(Def);
		}
	}
}

void FCombatComboEditorToolkit::RefreshAll()
{
	RebuildGlobalAbilitiesBarContent();
	RebuildValidationAndPIEContent();
	if (DetailsView.IsValid())
	{
		DetailsView->ForceRefresh();
	}
}

#undef LOCTEXT_NAMESPACE
