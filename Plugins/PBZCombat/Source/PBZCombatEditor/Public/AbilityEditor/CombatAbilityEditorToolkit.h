#pragma once

#include "CoreMinimal.h"
#include "EditorUndoClient.h"
#include "GameplayTagContainer.h"
#include "Misc/NotifyHook.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "UObject/GCObject.h"
#include "AbilityEditor/SCombatTimelineWidget.h"

class UCombatAbilityDefinition;
class UCombatTimelineTask;
class IDetailsView;
class SCombatAbilityPreviewViewport;
class SBox;
class SVerticalBox;

/**
 * 阶段 4 核心资产编辑器：UCombatAbilityDefinition 可视化技能时间轴编辑器。
 * 三栏停靠布局：
 * - 左栏：技能基础配置 Details（蒙太奇、区间、倍率、蓄力、GAS 标签、防穿模间距）
 * - 中上：实时 3D 预览视口（Manny + 黑魔伤 + 250cm 木桩 + 近战判定胶囊 + 吸附线 + 特效/音效）
 * - 中下：多轨时间轴（状态窗口 / 事件点 / 8 类内置 Task，支持拖拽平移、边缘拉伸、帧吸附、Undo/Redo）
 * - 右上：选中项属性检查器（Task 原生 DetailsView / Window & Event 内联编辑）
 * - 右下：实时配置校验与 30 FPS 帧数总览面板
 */
class PBZCOMBATEDITOR_API FCombatAbilityEditorToolkit
	: public FAssetEditorToolkit
	, public FGCObject
	, public FNotifyHook
	, public FEditorUndoClient
{
public:
	static const FName ToolkitFName;
	static const FName DetailsTabId;
	static const FName ViewportTabId;
	static const FName TimelineTabId;
	static const FName InspectorTabId;
	static const FName ValidationTabId;

	virtual ~FCombatAbilityEditorToolkit() override;

	void InitAbilityEditor(
		const EToolkitMode::Type Mode,
		const TSharedPtr<IToolkitHost>& InitToolkitHost,
		UCombatAbilityDefinition* InAbility);

	// FAssetEditorToolkit overrides
	virtual FName GetToolkitFName() const override { return ToolkitFName; }
	virtual FText GetBaseToolkitName() const override;
	virtual FString GetWorldCentricTabPrefix() const override { return TEXT("PBZCombatAbility "); }
	virtual FLinearColor GetWorldCentricTabColorScale() const override { return FLinearColor(0.90f, 0.36f, 0.24f, 0.5f); }
	virtual void RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
	virtual void UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;

	// FGCObject
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FCombatAbilityEditorToolkit"); }

	// FNotifyHook
	virtual void NotifyPostChange(const FPropertyChangedEvent& PropertyChangedEvent, FProperty* PropertyThatChanged) override;

	// FEditorUndoClient
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override;

	// 可编程操作接口（供工具栏按钮与阶段 4 自动化测试调用）
	int32 AddPresetWindow(FName WindowName, FGameplayTag WindowTag, FLinearColor Color);
	int32 AddEventPoint(FName EventName, FGameplayTag EventTag);
	int32 AddTimelineTask(TSubclassOf<UCombatTimelineTask> TaskClass);
	void DuplicateSelection();
	void DeleteSelection(FCombatTimelineSelection InSelection);

	void SetPreviewTime(float NewTimeSeconds);
	float GetPreviewTime() const;
	void RefreshAllPanels();

	UCombatAbilityDefinition* GetEditedAbility() const { return EditedAbility; }
	TSharedPtr<SCombatAbilityPreviewViewport> GetPreviewViewport() const { return PreviewViewport; }
	TSharedPtr<SCombatTimelineWidget> GetTimelineWidget() const { return TimelineWidget; }

private:
	TSharedRef<SDockTab> SpawnDetailsTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnViewportTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnTimelineTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnInspectorTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnValidationTab(const FSpawnTabArgs& Args);

	TSharedRef<SWidget> BuildTransportToolbar();
	TSharedRef<SWidget> BuildTimelineActionBar();
	void RebuildInspectorContent();
	void RebuildValidationContent();
	void HandleSelectionChanged(FCombatTimelineSelection NewSelection);
	void HandleTimelineModified();
	void ValidateSelectionBounds();

	TObjectPtr<UCombatAbilityDefinition> EditedAbility = nullptr;

	TSharedPtr<IDetailsView> AbilityDetailsView;
	TSharedPtr<IDetailsView> SelectedTaskDetailsView;
	TSharedPtr<SCombatAbilityPreviewViewport> PreviewViewport;
	TSharedPtr<SCombatTimelineWidget> TimelineWidget;
	TSharedPtr<SBox> InspectorHost;
	TSharedPtr<SVerticalBox> ValidationHost;

	FCombatTimelineSelection CurrentSelection;
	bool bSnapEnabled = true;
	float SnapFPS = 30.0f;
};
