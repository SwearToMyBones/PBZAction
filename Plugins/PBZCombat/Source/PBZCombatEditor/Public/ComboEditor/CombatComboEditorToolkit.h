#pragma once

#include "CoreMinimal.h"
#include "EditorUndoClient.h"
#include "GameplayTagContainer.h"
#include "Misc/NotifyHook.h"
#include "TickableEditorObject.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "UObject/GCObject.h"

class UCombatComboConfig;
class UCombatComboGraph;
class UCombatComboComponent;
class UCombatComboGraphNode_State;
class UCombatComboGraphNode_Reference;
class SGraphEditor;
class IDetailsView;
class SVerticalBox;
class SWrapBox;

/**
 * 阶段 5 核心资产编辑器：UCombatComboConfig (DA_Combo_*) 可视化连招树编辑器。
 * 特性：
 * - 顶部操作栏（新增技能节点 / 自动排版 / +引用预设 / 适应视图 / 删除选中 / 打开 DT / 保存全部 / PIE 调试对象）
 * - 第二行独立「全局 / 反应技能栏」（闪避、格挡、完美弹反、破防、重受击，点击直达阶段 4 技能时间轴编辑器）
 * - 中间 UEdGraph 连招节点图（蓝绿正式节点 + 紫色快捷引用节点 + ⇄ 跳转规则徽章 + 双击跳转时间轴）
 * - 右栏上下分区：总配置/选中节点 Details + PIE 实时追踪状态栏与实时合法性校验
 */
class PBZCOMBATEDITOR_API FCombatComboEditorToolkit
	: public FAssetEditorToolkit
	, public FGCObject
	, public FNotifyHook
	, public FEditorUndoClient
	, public FTickableEditorObject
{
public:
	static const FName ToolkitFName;
	static const FName GraphTabId;
	static const FName DetailsTabId;
	static const FName ValidationTabId;

	virtual ~FCombatComboEditorToolkit() override;

	void InitComboEditor(
		const EToolkitMode::Type Mode,
		const TSharedPtr<IToolkitHost>& InitToolkitHost,
		UCombatComboConfig* InComboConfig);

	// FAssetEditorToolkit
	virtual FName GetToolkitFName() const override { return ToolkitFName; }
	virtual FText GetBaseToolkitName() const override;
	virtual FString GetWorldCentricTabPrefix() const override { return TEXT("PBZComboTree "); }
	virtual FLinearColor GetWorldCentricTabColorScale() const override { return FLinearColor(0.22f, 0.72f, 0.88f, 0.5f); }
	virtual void RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
	virtual void UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;

	// FGCObject
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FCombatComboEditorToolkit"); }

	// FNotifyHook
	virtual void NotifyPostChange(const FPropertyChangedEvent& PropertyChangedEvent, FProperty* PropertyThatChanged) override;

	// FEditorUndoClient
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override;

	// FTickableEditorObject (PIE 实时高亮追踪)
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return EditedComboConfig != nullptr; }

	// 工具栏与测试可编程操作接口
	UCombatComboGraphNode_State* AddNewSkillNode();
	void AutoLayoutAndSync();
	void AddLoopBackABPreset();
	void ZoomToFitGraph();
	void DeleteSelectedNodes();
	void OpenDataTableAsset();
	bool SaveAllComboAssets();
	void AddGlobalAbilityEntry();
	void OpenAbilityDefinitionByTag(FGameplayTag AbilityTag);
	void RefreshAll();

	UCombatComboConfig* GetEditedComboConfig() const { return EditedComboConfig; }
	UCombatComboGraph* GetComboGraph() const { return ComboGraph; }
	TSharedPtr<SGraphEditor> GetGraphEditor() const { return GraphEditor; }

private:
	TSharedRef<SDockTab> SpawnGraphTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnDetailsTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnValidationTab(const FSpawnTabArgs& Args);

	TSharedRef<SWidget> BuildTopToolbar();
	TSharedRef<SWidget> BuildGlobalAbilitiesBar();
	void RebuildGlobalAbilitiesBarContent();
	void RebuildValidationAndPIEContent();
	void OnSelectedNodesChanged(const TSet<UObject*>& NewSelection);
	void OnNodeDoubleClicked(UEdGraphNode* Node);
	UCombatComboComponent* FindActivePIEComboComponent() const;

	TObjectPtr<UCombatComboConfig> EditedComboConfig = nullptr;
	TObjectPtr<UCombatComboGraph> ComboGraph = nullptr;

	TSharedPtr<SGraphEditor> GraphEditor;
	TSharedPtr<IDetailsView> DetailsView;
	TSharedPtr<SWrapBox> GlobalAbilitiesHost;
	TSharedPtr<SVerticalBox> ValidationHost;
	TSharedPtr<FUICommandList> GraphCommands;

	TWeakObjectPtr<UObject> SelectedGraphObject;
	TWeakObjectPtr<UCombatComboComponent> TrackedPIECombo;
	float PIEPollAccumulator = 0.0f;
	FString LastPIETelemetryLine;
};
