#include "ComboEditor/SCombatComboGraphNode.h"
#include "ComboEditor/CombatComboGraphNode.h"
#include "SGraphPin.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

// 简洁的连招引脚圆点控件
class SCombatComboGraphPin : public SGraphPin
{
public:
	SLATE_BEGIN_ARGS(SCombatComboGraphPin) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InPin)
	{
		SetCursor(EMouseCursor::Crosshairs);
		bShowLabel = false;
		GraphPinObj = InPin;
		SBorder::Construct(SBorder::FArguments()
			.BorderImage(FAppStyle::GetBrush("NoBorder"))
			.Padding(FMargin(2.0f))
			.OnMouseButtonDown(this, &SCombatComboGraphPin::OnPinMouseDown)
			[
				SNew(SBox)
				.WidthOverride(10.0f)
				.HeightOverride(10.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor_Lambda([this]()
					{
						return IsHovered()
							? FLinearColor(1.0f, 0.85f, 0.30f, 1.0f)
							: FLinearColor(0.55f, 0.85f, 0.96f, 0.90f);
					})
				]
			]);
	}
};

// ============================================================================
// SCombatComboStateNode
// ============================================================================
void SCombatComboStateNode::Construct(const FArguments& InArgs, UCombatComboGraphNode_State* InNode)
{
	GraphNode = InNode;
	StateNode = InNode;
	SetCursor(EMouseCursor::CardinalCross);
	UpdateGraphNode();
}

FSlateColor SCombatComboStateNode::GetCardBorderColor() const
{
	if (const UCombatComboGraphNode_State* N = StateNode.Get())
	{
		if (N->bIsPIEActive)
		{
			return FLinearColor(1.0f, 0.78f, 0.16f, 1.0f);
		}
		if (N->bIsEntryNode)
		{
			return FLinearColor(0.24f, 0.84f, 0.56f, 1.0f);
		}
	}
	return FLinearColor(0.28f, 0.66f, 0.84f, 0.95f);
}

FSlateColor SCombatComboStateNode::GetCardFillColor() const
{
	if (const UCombatComboGraphNode_State* N = StateNode.Get())
	{
		if (N->bIsPIEActive)
		{
			return FLinearColor(0.28f, 0.22f, 0.08f, 0.98f);
		}
		if (N->bIsEntryNode)
		{
			return FLinearColor(0.08f, 0.28f, 0.20f, 0.96f);
		}
	}
	return FLinearColor(0.10f, 0.22f, 0.31f, 0.96f);
}

void SCombatComboStateNode::UpdateGraphNode()
{
	InputPins.Empty();
	OutputPins.Empty();
	RightNodeBox.Reset();
	LeftNodeBox.Reset();

	const UCombatComboGraphNode_State* N = StateNode.Get();
	const FString TitleStr = N ? N->GetNodeTitle(ENodeTitleType::FullTitle).ToString() : TEXT("Node");
	const FString SubStr = (N && !N->bIsEntryNode)
		? (TEXT("技能: ") + UCombatComboGraphNode_State::ShortTag(N->AbilityTag))
		: TEXT("连招起点 (Entry)");
	const bool bHasLoopBadge = (N && !N->LoopPresetBadge.IsEmpty());

	TSharedRef<SVerticalBox> RootVBox = SNew(SVerticalBox);

	if (bHasLoopBadge)
	{
		RootVBox->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(8.0f, 0.0f, 0.0f, 2.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.16f, 0.56f, 0.44f, 0.95f))
			.Padding(FMargin(6.0f, 1.5f))
			[
				SNew(STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
				.ColorAndOpacity(FLinearColor(0.92f, 1.0f, 0.96f, 1.0f))
				.Text(FText::FromString(N->LoopPresetBadge))
			]
		];
	}

	RootVBox->AddSlot().AutoHeight()
	[
		SNew(SBox)
		.MinDesiredWidth(164.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(this, &SCombatComboStateNode::GetCardBorderColor)
			.Padding(2.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(this, &SCombatComboStateNode::GetCardFillColor)
				.Padding(FMargin(6.0f, 6.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SAssignNew(LeftNodeBox, SVerticalBox)
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(6.0f, 0.0f).VAlign(VAlign_Center)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
						[
							SNew(STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
							.ColorAndOpacity(FLinearColor::White)
							.Text(FText::FromString(TitleStr))
						]
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 2.0f, 0.0f, 0.0f)
						[
							SNew(STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
							.ColorAndOpacity(FLinearColor(0.70f, 0.86f, 0.94f, 1.0f))
							.Text(FText::FromString(SubStr))
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SAssignNew(RightNodeBox, SVerticalBox)
					]
				]
			]
		]
	];

	GetOrAddSlot(ENodeZone::Center)
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		RootVBox
	];

	CreatePinWidgets();
}

void SCombatComboStateNode::CreatePinWidgets()
{
	if (UEdGraphNode* Node = GraphNode)
	{
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && !Pin->bHidden)
			{
				AddPin(SNew(SCombatComboGraphPin, Pin));
			}
		}
	}
}

void SCombatComboStateNode::AddPin(const TSharedRef<SGraphPin>& PinToAdd)
{
	PinToAdd->SetOwner(SharedThis(this));
	if (PinToAdd->GetDirection() == EGPD_Input)
	{
		LeftNodeBox->AddSlot().AutoHeight().VAlign(VAlign_Center) [ PinToAdd ];
		InputPins.Add(PinToAdd);
	}
	else
	{
		RightNodeBox->AddSlot().AutoHeight().VAlign(VAlign_Center) [ PinToAdd ];
		OutputPins.Add(PinToAdd);
	}
}

// ============================================================================
// SCombatComboReferenceNode
// ============================================================================
void SCombatComboReferenceNode::Construct(const FArguments& InArgs, UCombatComboGraphNode_Reference* InNode)
{
	GraphNode = InNode;
	RefNode = InNode;
	SetCursor(EMouseCursor::CardinalCross);
	UpdateGraphNode();
}

FSlateColor SCombatComboReferenceNode::GetBorderColor() const
{
	return FLinearColor(0.62f, 0.42f, 0.94f, 0.96f);
}

void SCombatComboReferenceNode::UpdateGraphNode()
{
	InputPins.Empty();
	OutputPins.Empty();
	LeftNodeBox.Reset();
	RightNodeBox.Reset();

	const UCombatComboGraphNode_Reference* N = RefNode.Get();
	const FString TargetShort = N ? UCombatComboGraphNode_State::ShortTag(N->ReferencedComboTag) : TEXT("None");
	const FString SubStr = FString::Printf(TEXT("引用 (Ref%d) → %s"), N ? N->RefIndex : 1, *TargetShort);

	GetOrAddSlot(ENodeZone::Center)
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(8.0f, 0.0f, 0.0f, 1.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.48f, 0.28f, 0.80f, 0.95f))
			.Padding(FMargin(5.0f, 1.0f))
			[
				SNew(STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 7))
				.ColorAndOpacity(FLinearColor(0.95f, 0.90f, 1.0f, 1.0f))
				.Text(FText::FromString(TEXT("引用")))
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox)
			.MinDesiredWidth(148.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(this, &SCombatComboReferenceNode::GetBorderColor)
				.Padding(1.5f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.20f, 0.13f, 0.34f, 0.96f))
					.Padding(FMargin(5.0f, 4.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							SAssignNew(LeftNodeBox, SVerticalBox)
						]
						+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(5.0f, 0.0f).VAlign(VAlign_Center)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
							[
								SNew(STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
								.ColorAndOpacity(FLinearColor(0.96f, 0.92f, 1.0f, 1.0f))
								.Text(FText::FromString(TargetShort))
							]
							+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
							[
								SNew(STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 7))
								.ColorAndOpacity(FLinearColor(0.78f, 0.68f, 0.96f, 1.0f))
								.Text(FText::FromString(SubStr))
							]
						]
					]
				]
			]
		]
	];

	CreatePinWidgets();
}

void SCombatComboReferenceNode::CreatePinWidgets()
{
	if (UEdGraphNode* Node = GraphNode)
	{
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && !Pin->bHidden)
			{
				AddPin(SNew(SCombatComboGraphPin, Pin));
			}
		}
	}
}

void SCombatComboReferenceNode::AddPin(const TSharedRef<SGraphPin>& PinToAdd)
{
	PinToAdd->SetOwner(SharedThis(this));
	LeftNodeBox->AddSlot().AutoHeight().VAlign(VAlign_Center) [ PinToAdd ];
	InputPins.Add(PinToAdd);
}

// ============================================================================
// SCombatComboTransitionNode
// ============================================================================
void SCombatComboTransitionNode::Construct(const FArguments& InArgs, UCombatComboGraphNode_Transition* InNode)
{
	GraphNode = InNode;
	TransitionNode = InNode;
	SetCursor(EMouseCursor::Hand);
	UpdateGraphNode();
}

FSlateColor SCombatComboTransitionNode::GetPillColor() const
{
	if (const UCombatComboGraphNode_Transition* Tr = TransitionNode.Get())
	{
		if (Tr->bIsPIEActive)
		{
			return FLinearColor(1.0f, 0.78f, 0.16f, 1.0f);
		}
	}
	return FLinearColor(0.28f, 0.34f, 0.42f, 0.96f);
}

void SCombatComboTransitionNode::UpdateGraphNode()
{
	InputPins.Empty();
	OutputPins.Empty();

	TSharedRef<SVerticalBox> Stack = SNew(SVerticalBox);
	if (const UCombatComboGraphNode_Transition* Tr = TransitionNode.Get())
	{
		for (const FString& Badge : Tr->GetDisplayBadgeLabels())
		{
			Stack->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 1.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(0.09f, 0.11f, 0.15f, 0.94f))
				.Padding(FMargin(5.0f, 1.5f))
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
					.ColorAndOpacity(FLinearColor(0.92f, 0.96f, 1.0f, 1.0f))
					.Text(FText::FromString(Badge))
				]
			];
		}
	}

	// 经典双向切换圆钮徽标（⇄）
	Stack->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 2.0f, 0.0f, 0.0f)
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
		.BorderBackgroundColor(this, &SCombatComboTransitionNode::GetPillColor)
		.Padding(FMargin(6.0f, 2.0f))
		[
			SNew(STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
			.ColorAndOpacity(FLinearColor::White)
			.Text(FText::FromString(TEXT("⇄")))
		]
	];

	GetOrAddSlot(ENodeZone::Center)
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		Stack
	];
}

void SCombatComboTransitionNode::PerformSecondPassLayout(const TMap<UObject*, TSharedRef<SNode>>& NodeToWidgetLookup) const
{
	UCombatComboGraphNode_Transition* Tr = TransitionNode.Get();
	if (!Tr)
	{
		return;
	}
	UCombatComboGraphNode_State* Prev = Tr->GetPreviousState();
	UCombatComboGraphNode_Base* Next = Tr->GetNextNode();
	if (!Prev || !Next)
	{
		return;
	}
	const TSharedRef<SNode>* PrevWidget = NodeToWidgetLookup.Find(Prev);
	const TSharedRef<SNode>* NextWidget = NodeToWidgetLookup.Find(Next);
	if (PrevWidget && NextWidget)
	{
		const FVector2D PrevPos((*PrevWidget)->GetPosition2f());
		const FVector2D PrevSz = (*PrevWidget)->GetDesiredSize();
		const FVector2D NextPos((*NextWidget)->GetPosition2f());
		const FVector2D NextSz = (*NextWidget)->GetDesiredSize();
		const FVector2D MySz = GetDesiredSize();

		const FVector2D StartPt(PrevPos.X + PrevSz.X, PrevPos.Y + PrevSz.Y * 0.5f);
		const FVector2D EndPt(NextPos.X, NextPos.Y + NextSz.Y * 0.5f);
		const FVector2D MidPt = (StartPt + EndPt) * 0.5f - MySz * 0.5f;
		Tr->NodePosX = FMath::RoundToInt(MidPt.X);
		Tr->NodePosY = FMath::RoundToInt(MidPt.Y);
	}
}
