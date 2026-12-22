#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"
#include "ScopedTransaction.h"

class UCombatAbilityDefinition;

enum class ECombatTimelineItemKind : uint8
{
	None,
	Window,
	Event,
	Task
};

struct FCombatTimelineSelection
{
	ECombatTimelineItemKind Kind = ECombatTimelineItemKind::None;
	int32 Index = INDEX_NONE;

	bool IsValid() const { return Kind != ECombatTimelineItemKind::None && Index != INDEX_NONE; }
	bool operator==(const FCombatTimelineSelection& Other) const { return Kind == Other.Kind && Index == Other.Index; }
	bool operator!=(const FCombatTimelineSelection& Other) const { return !(*this == Other); }
};

DECLARE_DELEGATE_OneParam(FOnCombatTimelineTimeChanged, float /*NewTime*/);
DECLARE_DELEGATE_OneParam(FOnCombatTimelineSelectionChanged, FCombatTimelineSelection /*Selection*/);
DECLARE_DELEGATE(FOnCombatTimelineModified);
DECLARE_DELEGATE(FOnCombatTimelineTogglePlay);
DECLARE_DELEGATE_OneParam(FOnCombatTimelineDeleteSelection, FCombatTimelineSelection /*Selection*/);

/**
 * 剪映/Sequencer 风格的多轨技能时间轴画布控件：
 * 支持时间标尺拖拽擦洗、窗口/事件/Task 轨道可视化渲染、整体平移与左右边缘拉伸缩放、
 * 30/60 FPS 帧吸附、滚轮缩放、Delete 删除以及完整 UE Undo/Redo 事务。
 */
class SCombatTimelineWidget : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SCombatTimelineWidget) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UCombatAbilityDefinition>, AbilityDefinition)
		SLATE_ATTRIBUTE(float, CurrentTime)
		SLATE_ATTRIBUTE(bool, SnapEnabled)
		SLATE_ATTRIBUTE(float, SnapFPS)
		SLATE_EVENT(FOnCombatTimelineTimeChanged, OnTimeChanged)
		SLATE_EVENT(FOnCombatTimelineSelectionChanged, OnSelectionChanged)
		SLATE_EVENT(FOnCombatTimelineModified, OnTimelineModified)
		SLATE_EVENT(FOnCombatTimelineTogglePlay, OnTogglePlay)
		SLATE_EVENT(FOnCombatTimelineDeleteSelection, OnDeleteSelection)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetSelection(const FCombatTimelineSelection& InSelection, bool bNotify = true);
	FCombatTimelineSelection GetSelection() const { return Selection; }

	void ZoomIn();
	void ZoomOut();
	void FitToView();
	float GetPixelsPerSecond() const { return PixelsPerSecond; }

	// SWidget overrides
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	virtual int32 OnPaint(
		const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;

private:
	enum class EDragMode : uint8
	{
		None,
		ScrubPlayhead,
		MoveItem,
		ResizeStart,
		ResizeEnd,
		MoveEvent
	};

	struct FTrackRowLayout
	{
		enum class ERowType : uint8 { SectionHeader, WindowRow, EventRow, TaskRow };
		ERowType RowType = ERowType::SectionHeader;
		int32 ItemIndex = INDEX_NONE;
		float TopY = 0.0f;
		float Height = 26.0f;
		FString Label;
		FLinearColor AccentColor = FLinearColor::White;
	};

	struct FHitInfo
	{
		EDragMode HitAction = EDragMode::None;
		FCombatTimelineSelection Item;
	};

	static constexpr float HeaderWidth = 168.0f;
	static constexpr float RulerHeight = 26.0f;
	static constexpr float SectionHeight = 19.0f;
	static constexpr float WindowRowHeight = 23.0f;
	static constexpr float EventRowHeight = 22.0f;
	static constexpr float TaskRowHeight = 24.0f;
	static constexpr float EdgeGrabHalfPx = 7.0f;

	float GetEffectiveDuration() const;
	float TimeToX(float TimeSeconds) const;
	float XToTime(float LocalX) const;
	float SnapTime(float InTime) const;
	void BuildRowLayouts(TArray<FTrackRowLayout>& OutRows) const;
	FHitInfo HitTest(const FVector2D& LocalPos) const;

	TWeakObjectPtr<UCombatAbilityDefinition> AbilityDef;
	TAttribute<float> CurrentTimeAttr;
	TAttribute<bool> SnapEnabledAttr;
	TAttribute<float> SnapFPSAttr;

	FOnCombatTimelineTimeChanged OnTimeChanged;
	FOnCombatTimelineSelectionChanged OnSelectionChanged;
	FOnCombatTimelineModified OnTimelineModified;
	FOnCombatTimelineTogglePlay OnTogglePlay;
	FOnCombatTimelineDeleteSelection OnDeleteSelection;

	FCombatTimelineSelection Selection;
	mutable float LastCanvasWidth = 700.0f;
	mutable float PixelsPerSecond = 340.0f;
	mutable bool bPendingInitialFit = true;
	float ViewStartTime = 0.0f;
	float ScrollOffsetY = 0.0f;

	// 拖拽状态
	EDragMode ActiveDragMode = EDragMode::None;
	FCombatTimelineSelection DragItem;
	float DragAnchorMouseX = 0.0f;
	float DragOrigStart = 0.0f;
	float DragOrigEnd = 0.0f;
	bool bDragModified = false;
	TUniquePtr<FScopedTransaction> ActiveTransaction;
	FHitInfo HoveredHit;
};
