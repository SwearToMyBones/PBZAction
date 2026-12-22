#include "AbilityEditor/SCombatTimelineWidget.h"
#include "Data/CombatAbilityDefinition.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"

#define LOCTEXT_NAMESPACE "PBZCombatTimeline"

void SCombatTimelineWidget::Construct(const FArguments& InArgs)
{
	AbilityDef = InArgs._AbilityDefinition;
	CurrentTimeAttr = InArgs._CurrentTime;
	SnapEnabledAttr = InArgs._SnapEnabled;
	SnapFPSAttr = InArgs._SnapFPS;
	OnTimeChanged = InArgs._OnTimeChanged;
	OnSelectionChanged = InArgs._OnSelectionChanged;
	OnTimelineModified = InArgs._OnTimelineModified;
	OnTogglePlay = InArgs._OnTogglePlay;
	OnDeleteSelection = InArgs._OnDeleteSelection;
}

void SCombatTimelineWidget::SetSelection(const FCombatTimelineSelection& InSelection, bool bNotify)
{
	if (Selection != InSelection)
	{
		Selection = InSelection;
		if (bNotify)
		{
			OnSelectionChanged.ExecuteIfBound(Selection);
		}
	}
}

void SCombatTimelineWidget::ZoomIn()
{
	PixelsPerSecond = FMath::Clamp(PixelsPerSecond * 1.25f, 80.0f, 1600.0f);
}

void SCombatTimelineWidget::ZoomOut()
{
	PixelsPerSecond = FMath::Clamp(PixelsPerSecond / 1.25f, 80.0f, 1600.0f);
}

void SCombatTimelineWidget::FitToView()
{
	const float Dur = FMath::Max(0.25f, GetEffectiveDuration());
	if (LastCanvasWidth <= HeaderWidth + 80.0f)
	{
		bPendingInitialFit = true;
		return;
	}
	const float TrackW = FMath::Max(180.0f, (LastCanvasWidth - HeaderWidth - 36.0f) * 0.90f);
	PixelsPerSecond = FMath::Clamp(TrackW / Dur, 80.0f, 1600.0f);
	ViewStartTime = 0.0f;
	ScrollOffsetY = 0.0f;
	bPendingInitialFit = false;
}

float SCombatTimelineWidget::GetEffectiveDuration() const
{
	if (const UCombatAbilityDefinition* Def = AbilityDef.Get())
	{
		return FMath::Max(0.1f, Def->GetEffectiveDuration());
	}
	return 1.0f;
}

float SCombatTimelineWidget::TimeToX(float TimeSeconds) const
{
	return HeaderWidth + (TimeSeconds - ViewStartTime) * PixelsPerSecond;
}

float SCombatTimelineWidget::XToTime(float LocalX) const
{
	return ViewStartTime + (LocalX - HeaderWidth) / FMath::Max(1.0f, PixelsPerSecond);
}

float SCombatTimelineWidget::SnapTime(float InTime) const
{
	const float Clamped = FMath::Max(0.0f, InTime);
	if (!SnapEnabledAttr.Get(true))
	{
		return FMath::RoundToFloat(Clamped * 1000.0f) / 1000.0f;
	}
	const float Fps = FMath::Max(1.0f, SnapFPSAttr.Get(30.0f));
	return FMath::RoundToFloat(Clamped * Fps) / Fps;
}

void SCombatTimelineWidget::BuildRowLayouts(TArray<FTrackRowLayout>& OutRows) const
{
	OutRows.Reset();
	const UCombatAbilityDefinition* Def = AbilityDef.Get();
	float Y = RulerHeight - ScrollOffsetY;

	// 1. 状态窗口分段
	{
		FTrackRowLayout Sec;
		Sec.RowType = FTrackRowLayout::ERowType::SectionHeader;
		Sec.TopY = Y;
		Sec.Height = SectionHeight;
		Sec.Label = FString::Printf(TEXT("状态窗口 WINDOWS (%d)"), Def ? Def->Windows.Num() : 0);
		Sec.AccentColor = FLinearColor(0.24f, 0.80f, 0.56f, 1.0f);
		OutRows.Add(Sec);
		Y += SectionHeight;
	}

	if (Def)
	{
		for (int32 i = 0; i < Def->Windows.Num(); ++i)
		{
			const FCombatTimelineWindow& Win = Def->Windows[i];
			FTrackRowLayout Row;
			Row.RowType = FTrackRowLayout::ERowType::WindowRow;
			Row.ItemIndex = i;
			Row.TopY = Y;
			Row.Height = WindowRowHeight;
			Row.Label = !Win.WindowName.IsNone() ? Win.WindowName.ToString()
				: (Win.WindowTag.IsValid() ? Win.WindowTag.ToString() : FString::Printf(TEXT("Window %d"), i));
			Row.AccentColor = Win.TrackColor;
			OutRows.Add(Row);
			Y += WindowRowHeight;
		}
	}

	// 2. 单帧事件点分段
	{
		FTrackRowLayout Sec;
		Sec.RowType = FTrackRowLayout::ERowType::SectionHeader;
		Sec.TopY = Y;
		Sec.Height = SectionHeight;
		Sec.Label = FString::Printf(TEXT("事件点 EVENTS (%d)"), Def ? Def->Events.Num() : 0);
		Sec.AccentColor = FLinearColor(0.96f, 0.78f, 0.24f, 1.0f);
		OutRows.Add(Sec);
		Y += SectionHeight;

		FTrackRowLayout EvRow;
		EvRow.RowType = FTrackRowLayout::ERowType::EventRow;
		EvRow.TopY = Y;
		EvRow.Height = EventRowHeight;
		EvRow.Label = TEXT("Gameplay Events");
		EvRow.AccentColor = FLinearColor(0.96f, 0.78f, 0.24f, 1.0f);
		OutRows.Add(EvRow);
		Y += EventRowHeight;
	}

	// 3. 行为任务分段
	{
		FTrackRowLayout Sec;
		Sec.RowType = FTrackRowLayout::ERowType::SectionHeader;
		Sec.TopY = Y;
		Sec.Height = SectionHeight;
		Sec.Label = FString::Printf(TEXT("行为任务 TIMELINE TASKS (%d)"), Def ? Def->Tasks.Num() : 0);
		Sec.AccentColor = FLinearColor(0.92f, 0.38f, 0.38f, 1.0f);
		OutRows.Add(Sec);
		Y += SectionHeight;
	}

	if (Def)
	{
		for (int32 i = 0; i < Def->Tasks.Num(); ++i)
		{
			const UCombatTimelineTask* Task = Def->Tasks[i].Get();
			FTrackRowLayout Row;
			Row.RowType = FTrackRowLayout::ERowType::TaskRow;
			Row.ItemIndex = i;
			Row.TopY = Y;
			Row.Height = TaskRowHeight;
			Row.Label = Task
				? (!Task->TaskName.IsNone() ? Task->TaskName.ToString() : Task->GetClass()->GetName())
				: FString::Printf(TEXT("<Null Task %d>"), i);
			Row.AccentColor = Task ? Task->TrackColor : FLinearColor(0.6f, 0.2f, 0.2f, 1.0f);
			OutRows.Add(Row);
			Y += TaskRowHeight;
		}
	}
}

SCombatTimelineWidget::FHitInfo SCombatTimelineWidget::HitTest(const FVector2D& LocalPos) const
{
	FHitInfo Result;
	if (LocalPos.Y <= RulerHeight && LocalPos.X >= HeaderWidth)
	{
		Result.HitAction = EDragMode::ScrubPlayhead;
		return Result;
	}

	const UCombatAbilityDefinition* Def = AbilityDef.Get();
	if (!Def)
	{
		return Result;
	}

	TArray<FTrackRowLayout> Rows;
	BuildRowLayouts(Rows);

	for (const FTrackRowLayout& Row : Rows)
	{
		if (LocalPos.Y < Row.TopY || LocalPos.Y >= Row.TopY + Row.Height)
		{
			continue;
		}

		if (Row.RowType == FTrackRowLayout::ERowType::WindowRow && Def->Windows.IsValidIndex(Row.ItemIndex))
		{
			const FCombatTimelineWindow& Win = Def->Windows[Row.ItemIndex];
			Result.Item = { ECombatTimelineItemKind::Window, Row.ItemIndex };
			if (LocalPos.X < HeaderWidth)
			{
				Result.HitAction = EDragMode::None;
				return Result;
			}
			const float X0 = TimeToX(Win.StartTime);
			const float X1 = FMath::Max(X0 + 8.0f, TimeToX(Win.EndTime));
			if (FMath::Abs(LocalPos.X - X0) <= EdgeGrabHalfPx)
			{
				Result.HitAction = EDragMode::ResizeStart;
				return Result;
			}
			if (FMath::Abs(LocalPos.X - X1) <= EdgeGrabHalfPx)
			{
				Result.HitAction = EDragMode::ResizeEnd;
				return Result;
			}
			if (LocalPos.X >= X0 && LocalPos.X <= X1)
			{
				Result.HitAction = EDragMode::MoveItem;
				return Result;
			}
			// 点击空白轨区域：直接擦洗时间指针
			Result.Item = {};
			Result.HitAction = EDragMode::ScrubPlayhead;
			return Result;
		}

		if (Row.RowType == FTrackRowLayout::ERowType::EventRow && LocalPos.X >= HeaderWidth)
		{
			for (int32 Ei = 0; Ei < Def->Events.Num(); ++Ei)
			{
				const float EX = TimeToX(Def->Events[Ei].TriggerTime);
				if (FMath::Abs(LocalPos.X - EX) <= 9.0f)
				{
					Result.Item = { ECombatTimelineItemKind::Event, Ei };
					Result.HitAction = EDragMode::MoveEvent;
					return Result;
				}
			}
			Result.HitAction = EDragMode::ScrubPlayhead;
			return Result;
		}

		if (Row.RowType == FTrackRowLayout::ERowType::TaskRow && Def->Tasks.IsValidIndex(Row.ItemIndex))
		{
			const UCombatTimelineTask* Task = Def->Tasks[Row.ItemIndex].Get();
			Result.Item = { ECombatTimelineItemKind::Task, Row.ItemIndex };
			if (LocalPos.X < HeaderWidth || !Task)
			{
				Result.HitAction = EDragMode::None;
				return Result;
			}
			const float X0 = TimeToX(Task->StartTime);
			const float X1 = FMath::Max(X0 + 8.0f, TimeToX(Task->EndTime));
			if (FMath::Abs(LocalPos.X - X0) <= EdgeGrabHalfPx)
			{
				Result.HitAction = EDragMode::ResizeStart;
				return Result;
			}
			if (FMath::Abs(LocalPos.X - X1) <= EdgeGrabHalfPx)
			{
				Result.HitAction = EDragMode::ResizeEnd;
				return Result;
			}
			if (LocalPos.X >= X0 && LocalPos.X <= X1)
			{
				Result.HitAction = EDragMode::MoveItem;
				return Result;
			}
			Result.Item = {};
			Result.HitAction = EDragMode::ScrubPlayhead;
			return Result;
		}
	}

	if (LocalPos.X >= HeaderWidth)
	{
		Result.HitAction = EDragMode::ScrubPlayhead;
	}
	return Result;
}

FVector2D SCombatTimelineWidget::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	return FVector2D(640.0f, 260.0f);
}

int32 SCombatTimelineWidget::OnPaint(
	const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FVector2D Size = AllottedGeometry.GetLocalSize();
	LastCanvasWidth = Size.X;
	if (bPendingInitialFit && Size.X > HeaderWidth + 80.0f)
	{
		const float Dur = FMath::Max(0.25f, GetEffectiveDuration());
		const float TrackW = FMath::Max(180.0f, (Size.X - HeaderWidth - 36.0f) * 0.90f);
		PixelsPerSecond = FMath::Clamp(TrackW / Dur, 80.0f, 1600.0f);
		bPendingInitialFit = false;
	}

	const FSlateBrush* WhiteBrush = FAppStyle::GetBrush("WhiteBrush");
	const FSlateFontInfo SmallFont = FCoreStyle::GetDefaultFontStyle("Regular", 9);
	const FSlateFontInfo BoldFont = FCoreStyle::GetDefaultFontStyle("Bold", 9);
	const FSlateFontInfo TinyFont = FCoreStyle::GetDefaultFontStyle("Regular", 8);

	const UCombatAbilityDefinition* Def = AbilityDef.Get();
	const float Duration = GetEffectiveDuration();
	const float CurTime = CurrentTimeAttr.Get(0.0f);
	const float EndX = TimeToX(Duration);

	// 1. 整体背景与左轨道头底色
	FSlateDrawElement::MakeBox(
		OutDrawElements, LayerId,
		AllottedGeometry.ToPaintGeometry(Size, FSlateLayoutTransform()),
		WhiteBrush, ESlateDrawEffect::None, FLinearColor(0.065f, 0.072f, 0.088f, 1.0f));

	FSlateDrawElement::MakeBox(
		OutDrawElements, LayerId + 1,
		AllottedGeometry.ToPaintGeometry(FVector2D(HeaderWidth, Size.Y), FSlateLayoutTransform()),
		WhiteBrush, ESlateDrawEffect::None, FLinearColor(0.090f, 0.098f, 0.118f, 1.0f));

	// 超出有效时长的灰暗遮罩
	if (EndX < Size.X)
	{
		const float MaskStart = FMath::Max(HeaderWidth, EndX);
		FSlateDrawElement::MakeBox(
			OutDrawElements, LayerId + 1,
			AllottedGeometry.ToPaintGeometry(FVector2D(Size.X - MaskStart, Size.Y - RulerHeight), FSlateLayoutTransform(FVector2D(MaskStart, RulerHeight))),
			WhiteBrush, ESlateDrawEffect::None, FLinearColor(0.035f, 0.038f, 0.046f, 0.85f));
	}

	// 2. 自动计算标尺刻度间隔
	float MajorStep = 0.2f;
	if (PixelsPerSecond >= 600.0f) MajorStep = 0.1f;
	else if (PixelsPerSecond < 160.0f) MajorStep = 0.5f;
	const float MinorStep = MajorStep * 0.25f;

	// 垂直网格线（先画在轨道底层）
	const int32 MaxTickCount = FMath::Min(600, FMath::CeilToInt((XToTime(Size.X) + MajorStep) / MinorStep));
	for (int32 t = 0; t <= MaxTickCount; ++t)
	{
		const float Sec = t * MinorStep;
		const float X = TimeToX(Sec);
		if (X < HeaderWidth || X > Size.X)
		{
			continue;
		}
		const bool bMajor = (t % 4 == 0);
		TArray<FVector2D> GridLine = { FVector2D(X, RulerHeight), FVector2D(X, Size.Y) };
		FSlateDrawElement::MakeLines(
			OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(), GridLine,
			ESlateDrawEffect::None,
			bMajor ? FLinearColor(0.18f, 0.20f, 0.25f, 0.65f) : FLinearColor(0.12f, 0.13f, 0.17f, 0.35f),
			false, 1.0f);
	}

	// 3. 逐行绘制轨道内容（裁剪在 RulerHeight 下方）
	const FSlateClippingZone BodyClip(AllottedGeometry.MakeChild(
		FVector2D(Size.X, FMath::Max(0.0f, Size.Y - RulerHeight)),
		FSlateLayoutTransform(FVector2D(0.0f, RulerHeight))).GetLayoutBoundingRect());
	OutDrawElements.PushClip(BodyClip);

	TArray<FTrackRowLayout> Rows;
	BuildRowLayouts(Rows);

	for (int32 RowIdx = 0; RowIdx < Rows.Num(); ++RowIdx)
	{
		const FTrackRowLayout& Row = Rows[RowIdx];
		if (Row.TopY + Row.Height < RulerHeight || Row.TopY > Size.Y)
		{
			continue;
		}

		if (Row.RowType == FTrackRowLayout::ERowType::SectionHeader)
		{
			FSlateDrawElement::MakeBox(
				OutDrawElements, LayerId + 3,
				AllottedGeometry.ToPaintGeometry(FVector2D(Size.X, Row.Height), FSlateLayoutTransform(FVector2D(0.0f, Row.TopY))),
				WhiteBrush, ESlateDrawEffect::None, FLinearColor(0.115f, 0.125f, 0.155f, 1.0f));
			FSlateDrawElement::MakeBox(
				OutDrawElements, LayerId + 4,
				AllottedGeometry.ToPaintGeometry(FVector2D(3.0f, Row.Height), FSlateLayoutTransform(FVector2D(0.0f, Row.TopY))),
				WhiteBrush, ESlateDrawEffect::None, Row.AccentColor);
			FSlateDrawElement::MakeText(
				OutDrawElements, LayerId + 4,
				AllottedGeometry.ToPaintGeometry(FVector2D(HeaderWidth + 160.0f, Row.Height), FSlateLayoutTransform(FVector2D(10.0f, Row.TopY + 3.0f))),
				Row.Label, BoldFont, ESlateDrawEffect::None, FLinearColor(0.84f, 0.88f, 0.94f, 1.0f));
			continue;
		}

		// 交替行底色 + 底部分隔线
		const FLinearColor RowBg = (RowIdx % 2 == 0)
			? FLinearColor(0.075f, 0.082f, 0.100f, 0.70f)
			: FLinearColor(0.060f, 0.066f, 0.082f, 0.70f);
		FSlateDrawElement::MakeBox(
			OutDrawElements, LayerId + 3,
			AllottedGeometry.ToPaintGeometry(FVector2D(Size.X - HeaderWidth, Row.Height), FSlateLayoutTransform(FVector2D(HeaderWidth, Row.TopY))),
			WhiteBrush, ESlateDrawEffect::None, RowBg);

		const bool bRowSelected =
			(Row.RowType == FTrackRowLayout::ERowType::WindowRow && Selection.Kind == ECombatTimelineItemKind::Window && Selection.Index == Row.ItemIndex) ||
			(Row.RowType == FTrackRowLayout::ERowType::TaskRow && Selection.Kind == ECombatTimelineItemKind::Task && Selection.Index == Row.ItemIndex);

		// 左侧轨道名高亮与色条
		if (bRowSelected)
		{
			FSlateDrawElement::MakeBox(
				OutDrawElements, LayerId + 3,
				AllottedGeometry.ToPaintGeometry(FVector2D(HeaderWidth, Row.Height), FSlateLayoutTransform(FVector2D(0.0f, Row.TopY))),
				WhiteBrush, ESlateDrawEffect::None, FLinearColor(0.18f, 0.28f, 0.42f, 0.75f));
		}
		FSlateDrawElement::MakeBox(
			OutDrawElements, LayerId + 4,
			AllottedGeometry.ToPaintGeometry(FVector2D(4.0f, Row.Height - 6.0f), FSlateLayoutTransform(FVector2D(8.0f, Row.TopY + 3.0f))),
			WhiteBrush, ESlateDrawEffect::None, Row.AccentColor);
		FSlateDrawElement::MakeText(
			OutDrawElements, LayerId + 4,
			AllottedGeometry.ToPaintGeometry(FVector2D(HeaderWidth - 22.0f, Row.Height), FSlateLayoutTransform(FVector2D(18.0f, Row.TopY + 5.0f))),
			Row.Label, SmallFont, ESlateDrawEffect::None,
			bRowSelected ? FLinearColor::White : FLinearColor(0.80f, 0.84f, 0.90f, 1.0f));

		// 行底分隔线
		TArray<FVector2D> SepLine = { FVector2D(0.0f, Row.TopY + Row.Height), FVector2D(Size.X, Row.TopY + Row.Height) };
		FSlateDrawElement::MakeLines(
			OutDrawElements, LayerId + 4, AllottedGeometry.ToPaintGeometry(), SepLine,
			ESlateDrawEffect::None, FLinearColor(0.14f, 0.15f, 0.19f, 0.8f), false, 1.0f);

		auto DrawClipBar = [&](float StartS, float EndS, const FLinearColor& Color, const FString& Text, bool bSel)
		{
			const float RawX0 = TimeToX(StartS);
			const float RawX1 = FMath::Max(RawX0 + 8.0f, TimeToX(EndS));
			const float X0 = FMath::Max(HeaderWidth, RawX0);
			const float X1 = FMath::Min(Size.X, RawX1);
			if (X1 <= X0)
			{
				return;
			}
			const float BarY = Row.TopY + 3.0f;
			const float BarH = Row.Height - 6.0f;

			// 选中高亮外框
			if (bSel)
			{
				FSlateDrawElement::MakeBox(
					OutDrawElements, LayerId + 5,
					AllottedGeometry.ToPaintGeometry(FVector2D(X1 - X0 + 2.0f, BarH + 2.0f), FSlateLayoutTransform(FVector2D(X0 - 1.0f, BarY - 1.0f))),
					WhiteBrush, ESlateDrawEffect::None, FLinearColor(1.0f, 0.96f, 0.72f, 1.0f));
			}

			// 主色块
			const FLinearColor FillCol = bSel ? (Color * 1.18f) : Color;
			FSlateDrawElement::MakeBox(
				OutDrawElements, LayerId + 6,
				AllottedGeometry.ToPaintGeometry(FVector2D(X1 - X0, BarH), FSlateLayoutTransform(FVector2D(X0, BarY))),
				WhiteBrush, ESlateDrawEffect::None, FLinearColor(FillCol.R, FillCol.G, FillCol.B, 0.88f));

			// 左右拉伸抓手亮条
			if (RawX0 >= HeaderWidth && (X1 - X0) >= 14.0f)
			{
				FSlateDrawElement::MakeBox(
					OutDrawElements, LayerId + 7,
					AllottedGeometry.ToPaintGeometry(FVector2D(3.0f, BarH), FSlateLayoutTransform(FVector2D(X0, BarY))),
					WhiteBrush, ESlateDrawEffect::None, FLinearColor(1.0f, 1.0f, 1.0f, 0.65f));
			}
			if (RawX1 <= Size.X && (X1 - X0) >= 14.0f)
			{
				FSlateDrawElement::MakeBox(
					OutDrawElements, LayerId + 7,
					AllottedGeometry.ToPaintGeometry(FVector2D(3.0f, BarH), FSlateLayoutTransform(FVector2D(X1 - 3.0f, BarY))),
					WhiteBrush, ESlateDrawEffect::None, FLinearColor(1.0f, 1.0f, 1.0f, 0.65f));
			}

			// 轨道条内标签（严格裁剪在条内，避免文字溢出到暗色背景上）
			const float BarW = X1 - X0;
			if (BarW > 42.0f)
			{
				const FString DisplayText = (BarW < 115.0f)
					? FString::Printf(TEXT("%.2f~%.2fs"), StartS, EndS)
					: Text;
				const FSlateClippingZone BarClip(AllottedGeometry.MakeChild(
					FVector2D(FMath::Max(0.0f, BarW - 8.0f), BarH),
					FSlateLayoutTransform(FVector2D(X0 + 4.0f, BarY))).GetLayoutBoundingRect());
				OutDrawElements.PushClip(BarClip);
				FSlateDrawElement::MakeText(
					OutDrawElements, LayerId + 8,
					AllottedGeometry.ToPaintGeometry(FVector2D(BarW - 8.0f, BarH), FSlateLayoutTransform(FVector2D(X0 + 5.0f, BarY + 1.0f))),
					DisplayText, TinyFont, ESlateDrawEffect::None, FLinearColor(0.04f, 0.05f, 0.07f, 1.0f));
				OutDrawElements.PopClip();
			}
		};

		if (Def && Row.RowType == FTrackRowLayout::ERowType::WindowRow && Def->Windows.IsValidIndex(Row.ItemIndex))
		{
			const FCombatTimelineWindow& Win = Def->Windows[Row.ItemIndex];
			const int32 F0 = FMath::RoundToInt(Win.StartTime * 30.0f);
			const int32 F1 = FMath::RoundToInt(Win.EndTime * 30.0f);
			const FString BarText = FString::Printf(TEXT("%.2fs - %.2fs (%d~%dF)"), Win.StartTime, Win.EndTime, F0, F1);
			DrawClipBar(Win.StartTime, Win.EndTime, Win.TrackColor, BarText, bRowSelected);
		}
		else if (Def && Row.RowType == FTrackRowLayout::ERowType::TaskRow && Def->Tasks.IsValidIndex(Row.ItemIndex))
		{
			if (const UCombatTimelineTask* Task = Def->Tasks[Row.ItemIndex].Get())
			{
				const int32 F0 = FMath::RoundToInt(Task->StartTime * 30.0f);
				const int32 F1 = FMath::RoundToInt(Task->EndTime * 30.0f);
				const FString BarText = FString::Printf(TEXT("%s (%.2f-%.2fs | %d~%dF)"), *Row.Label, Task->StartTime, Task->EndTime, F0, F1);
				DrawClipBar(Task->StartTime, Task->EndTime, Task->TrackColor, BarText, bRowSelected);
			}
		}
		else if (Def && Row.RowType == FTrackRowLayout::ERowType::EventRow)
		{
			const float MidY = Row.TopY + Row.Height * 0.5f;
			for (int32 Ei = 0; Ei < Def->Events.Num(); ++Ei)
			{
				const FCombatTimelineEventPoint& Ev = Def->Events[Ei];
				const float EX = TimeToX(Ev.TriggerTime);
				if (EX < HeaderWidth - 6.0f || EX > Size.X + 6.0f)
				{
					continue;
				}
				const bool bEvSel = (Selection.Kind == ECombatTimelineItemKind::Event && Selection.Index == Ei);
				const float R = bEvSel ? 7.0f : 5.5f;
				TArray<FVector2D> Diamond = {
					FVector2D(EX, MidY - R), FVector2D(EX + R, MidY),
					FVector2D(EX, MidY + R), FVector2D(EX - R, MidY), FVector2D(EX, MidY - R)
				};
				FSlateDrawElement::MakeLines(
					OutDrawElements, LayerId + 7, AllottedGeometry.ToPaintGeometry(), Diamond,
					ESlateDrawEffect::None,
					bEvSel ? FLinearColor(1.0f, 1.0f, 0.7f, 1.0f) : FLinearColor(0.98f, 0.78f, 0.22f, 1.0f),
					true, bEvSel ? 2.5f : 2.0f);

				const FString EvLabel = !Ev.EventName.IsNone() ? Ev.EventName.ToString() : Ev.EventTag.ToString();
				FSlateDrawElement::MakeText(
					OutDrawElements, LayerId + 8,
					AllottedGeometry.ToPaintGeometry(FVector2D(140.0f, 16.0f), FSlateLayoutTransform(FVector2D(EX + 9.0f, MidY - 7.0f))),
					FString::Printf(TEXT("%s (%.2fs)"), *EvLabel, Ev.TriggerTime),
					TinyFont, ESlateDrawEffect::None, FLinearColor(0.98f, 0.88f, 0.52f, 1.0f));
			}
		}
	}

	OutDrawElements.PopClip();

	// 4. 顶部固定时间标尺
	FSlateDrawElement::MakeBox(
		OutDrawElements, LayerId + 9,
		AllottedGeometry.ToPaintGeometry(FVector2D(Size.X, RulerHeight), FSlateLayoutTransform()),
		WhiteBrush, ESlateDrawEffect::None, FLinearColor(0.11f, 0.12f, 0.145f, 1.0f));

	FSlateDrawElement::MakeText(
		OutDrawElements, LayerId + 10,
		AllottedGeometry.ToPaintGeometry(FVector2D(HeaderWidth - 16.0f, RulerHeight), FSlateLayoutTransform(FVector2D(10.0f, 7.0f))),
		FString::Printf(TEXT("轨道总览 (%.2fs / %dF)"), Duration, FMath::RoundToInt(Duration * 30.0f)),
		BoldFont, ESlateDrawEffect::None, FLinearColor(0.86f, 0.90f, 0.96f, 1.0f));

	for (int32 t = 0; t <= MaxTickCount; ++t)
	{
		const float Sec = t * MinorStep;
		const float X = TimeToX(Sec);
		if (X < HeaderWidth || X > Size.X)
		{
			continue;
		}
		const bool bMajor = (t % 4 == 0);
		TArray<FVector2D> Tick = {
			FVector2D(X, bMajor ? 14.0f : 22.0f),
			FVector2D(X, RulerHeight)
		};
		FSlateDrawElement::MakeLines(
			OutDrawElements, LayerId + 10, AllottedGeometry.ToPaintGeometry(), Tick,
			ESlateDrawEffect::None, FLinearColor(0.55f, 0.60f, 0.70f, 0.9f), false, 1.0f);

		if (bMajor)
		{
			FSlateDrawElement::MakeText(
				OutDrawElements, LayerId + 10,
				AllottedGeometry.ToPaintGeometry(FVector2D(64.0f, 14.0f), FSlateLayoutTransform(FVector2D(X + 3.0f, 3.0f))),
				FString::Printf(TEXT("%.2fs"), Sec),
				TinyFont, ESlateDrawEffect::None, FLinearColor(0.76f, 0.80f, 0.88f, 1.0f));
		}
	}

	// 左栏竖向分割线 & 标尺底线
	TArray<FVector2D> HeaderDiv = { FVector2D(HeaderWidth, 0.0f), FVector2D(HeaderWidth, Size.Y) };
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 11, AllottedGeometry.ToPaintGeometry(), HeaderDiv,
		ESlateDrawEffect::None, FLinearColor(0.24f, 0.27f, 0.34f, 1.0f), false, 1.5f);
	TArray<FVector2D> RulerDiv = { FVector2D(0.0f, RulerHeight), FVector2D(Size.X, RulerHeight) };
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 11, AllottedGeometry.ToPaintGeometry(), RulerDiv,
		ESlateDrawEffect::None, FLinearColor(0.24f, 0.27f, 0.34f, 1.0f), false, 1.5f);

	// 有效时长结束线（蓝色虚边界）
	if (EndX >= HeaderWidth && EndX <= Size.X)
	{
		TArray<FVector2D> EndLine = { FVector2D(EndX, RulerHeight), FVector2D(EndX, Size.Y) };
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 11, AllottedGeometry.ToPaintGeometry(), EndLine,
			ESlateDrawEffect::None, FLinearColor(0.35f, 0.68f, 0.96f, 0.85f), false, 1.5f);
	}

	// 5. 红色播放头（Playhead）
	const float PlayX = TimeToX(CurTime);
	if (PlayX >= HeaderWidth && PlayX <= Size.X)
	{
		FSlateDrawElement::MakeBox(
			OutDrawElements, LayerId + 12,
			AllottedGeometry.ToPaintGeometry(FVector2D(10.0f, 12.0f), FSlateLayoutTransform(FVector2D(PlayX - 5.0f, RulerHeight - 12.0f))),
			WhiteBrush, ESlateDrawEffect::None, FLinearColor(0.98f, 0.26f, 0.28f, 1.0f));
		TArray<FVector2D> PlayLine = { FVector2D(PlayX, RulerHeight), FVector2D(PlayX, Size.Y) };
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 12, AllottedGeometry.ToPaintGeometry(), PlayLine,
			ESlateDrawEffect::None, FLinearColor(0.98f, 0.26f, 0.28f, 1.0f), false, 2.0f);
	}

	return LayerId + 13;
}

FReply SCombatTimelineWidget::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	const FVector2D LocalPos = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	const FHitInfo Hit = HitTest(LocalPos);

	if (Hit.Item.IsValid())
	{
		SetSelection(Hit.Item, true);
	}
	else if (Hit.HitAction == EDragMode::ScrubPlayhead)
	{
		const float NewTime = FMath::Clamp(XToTime(LocalPos.X), 0.0f, GetEffectiveDuration());
		OnTimeChanged.ExecuteIfBound(NewTime);
	}

	ActiveDragMode = Hit.HitAction;
	DragItem = Hit.Item;
	DragAnchorMouseX = LocalPos.X;
	bDragModified = false;
	ActiveTransaction.Reset();

	if (UCombatAbilityDefinition* Def = AbilityDef.Get())
	{
		if (ActiveDragMode == EDragMode::MoveItem || ActiveDragMode == EDragMode::ResizeStart || ActiveDragMode == EDragMode::ResizeEnd)
		{
			if (DragItem.Kind == ECombatTimelineItemKind::Window && Def->Windows.IsValidIndex(DragItem.Index))
			{
				DragOrigStart = Def->Windows[DragItem.Index].StartTime;
				DragOrigEnd = Def->Windows[DragItem.Index].EndTime;
				ActiveTransaction = MakeUnique<FScopedTransaction>(LOCTEXT("EditWindowTx", "Edit Combat Timeline Window"));
				Def->Modify();
			}
			else if (DragItem.Kind == ECombatTimelineItemKind::Task && Def->Tasks.IsValidIndex(DragItem.Index) && Def->Tasks[DragItem.Index])
			{
				DragOrigStart = Def->Tasks[DragItem.Index]->StartTime;
				DragOrigEnd = Def->Tasks[DragItem.Index]->EndTime;
				ActiveTransaction = MakeUnique<FScopedTransaction>(LOCTEXT("EditTaskTx", "Edit Combat Timeline Task"));
				Def->Modify();
				Def->Tasks[DragItem.Index]->Modify();
			}
		}
		else if (ActiveDragMode == EDragMode::MoveEvent && DragItem.Kind == ECombatTimelineItemKind::Event && Def->Events.IsValidIndex(DragItem.Index))
		{
			DragOrigStart = Def->Events[DragItem.Index].TriggerTime;
			ActiveTransaction = MakeUnique<FScopedTransaction>(LOCTEXT("EditEventTx", "Move Combat Timeline Event"));
			Def->Modify();
		}
	}

	if (ActiveDragMode != EDragMode::None)
	{
		return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this));
	}
	return FReply::Handled().SetUserFocus(SharedThis(this));
}

FReply SCombatTimelineWidget::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FVector2D LocalPos = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());

	if (ActiveDragMode == EDragMode::None)
	{
		HoveredHit = HitTest(LocalPos);
		return FReply::Unhandled();
	}

	const float Duration = GetEffectiveDuration();
	if (ActiveDragMode == EDragMode::ScrubPlayhead)
	{
		const float NewTime = FMath::Clamp(XToTime(LocalPos.X), 0.0f, Duration);
		OnTimeChanged.ExecuteIfBound(NewTime);
		return FReply::Handled();
	}

	UCombatAbilityDefinition* Def = AbilityDef.Get();
	if (!Def)
	{
		return FReply::Handled();
	}

	const float DeltaSec = (LocalPos.X - DragAnchorMouseX) / FMath::Max(1.0f, PixelsPerSecond);
	constexpr float MinSpan = 0.02f;

	auto ApplyRange = [&](float& OutStart, float& OutEnd)
	{
		if (ActiveDragMode == EDragMode::MoveItem)
		{
			const float Span = FMath::Max(MinSpan, DragOrigEnd - DragOrigStart);
			const float NewStart = FMath::Clamp(SnapTime(DragOrigStart + DeltaSec), 0.0f, FMath::Max(0.0f, Duration - Span));
			OutStart = NewStart;
			OutEnd = NewStart + Span;
		}
		else if (ActiveDragMode == EDragMode::ResizeStart)
		{
			OutStart = FMath::Clamp(SnapTime(DragOrigStart + DeltaSec), 0.0f, FMath::Max(0.0f, DragOrigEnd - MinSpan));
			OutEnd = DragOrigEnd;
		}
		else if (ActiveDragMode == EDragMode::ResizeEnd)
		{
			OutStart = DragOrigStart;
			OutEnd = FMath::Clamp(SnapTime(DragOrigEnd + DeltaSec), DragOrigStart + MinSpan, FMath::Max(Duration, DragOrigEnd + 1.0f));
		}
	};

	if (DragItem.Kind == ECombatTimelineItemKind::Window && Def->Windows.IsValidIndex(DragItem.Index))
	{
		FCombatTimelineWindow& Win = Def->Windows[DragItem.Index];
		ApplyRange(Win.StartTime, Win.EndTime);
		bDragModified = true;
		OnTimelineModified.ExecuteIfBound();
	}
	else if (DragItem.Kind == ECombatTimelineItemKind::Task && Def->Tasks.IsValidIndex(DragItem.Index) && Def->Tasks[DragItem.Index])
	{
		UCombatTimelineTask* Task = Def->Tasks[DragItem.Index].Get();
		ApplyRange(Task->StartTime, Task->EndTime);
		bDragModified = true;
		OnTimelineModified.ExecuteIfBound();
	}
	else if (ActiveDragMode == EDragMode::MoveEvent && DragItem.Kind == ECombatTimelineItemKind::Event && Def->Events.IsValidIndex(DragItem.Index))
	{
		Def->Events[DragItem.Index].TriggerTime = FMath::Clamp(SnapTime(DragOrigStart + DeltaSec), 0.0f, Duration);
		bDragModified = true;
		OnTimelineModified.ExecuteIfBound();
	}

	return FReply::Handled();
}

FReply SCombatTimelineWidget::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && ActiveDragMode != EDragMode::None)
	{
		if (bDragModified)
		{
			if (UCombatAbilityDefinition* Def = AbilityDef.Get())
			{
				Def->MarkPackageDirty();
			}
			OnTimelineModified.ExecuteIfBound();
		}
		ActiveTransaction.Reset();
		ActiveDragMode = EDragMode::None;
		bDragModified = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

FReply SCombatTimelineWidget::OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const float Wheel = MouseEvent.GetWheelDelta();
	const FVector2D LocalPos = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	if (MouseEvent.IsControlDown() || LocalPos.Y <= RulerHeight)
	{
		if (Wheel > 0.0f) ZoomIn();
		else if (Wheel < 0.0f) ZoomOut();
	}
	else
	{
		ScrollOffsetY = FMath::Max(0.0f, ScrollOffsetY - Wheel * 28.0f);
	}
	return FReply::Handled();
}

FReply SCombatTimelineWidget::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::SpaceBar)
	{
		OnTogglePlay.ExecuteIfBound();
		return FReply::Handled();
	}
	if ((Key == EKeys::Delete || Key == EKeys::BackSpace) && Selection.IsValid())
	{
		OnDeleteSelection.ExecuteIfBound(Selection);
		return FReply::Handled();
	}
	if (Key == EKeys::Left)
	{
		OnTimeChanged.ExecuteIfBound(FMath::Max(0.0f, CurrentTimeAttr.Get(0.0f) - 1.0f / 60.0f));
		return FReply::Handled();
	}
	if (Key == EKeys::Right)
	{
		OnTimeChanged.ExecuteIfBound(FMath::Min(GetEffectiveDuration(), CurrentTimeAttr.Get(0.0f) + 1.0f / 60.0f));
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FCursorReply SCombatTimelineWidget::OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const
{
	const EDragMode Mode = (ActiveDragMode != EDragMode::None) ? ActiveDragMode : HoveredHit.HitAction;
	if (Mode == EDragMode::ResizeStart || Mode == EDragMode::ResizeEnd)
	{
		return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
	}
	if (Mode == EDragMode::MoveItem || Mode == EDragMode::MoveEvent)
	{
		return FCursorReply::Cursor(EMouseCursor::GrabHand);
	}
	return FCursorReply::Unhandled();
}

#undef LOCTEXT_NAMESPACE
