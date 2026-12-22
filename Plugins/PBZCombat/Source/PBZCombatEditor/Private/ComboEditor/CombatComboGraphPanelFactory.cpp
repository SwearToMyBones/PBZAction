#include "ComboEditor/CombatComboGraphPanelFactory.h"
#include "ComboEditor/CombatComboGraphNode.h"
#include "ComboEditor/CombatComboGraphSchema.h"
#include "ComboEditor/SCombatComboGraphNode.h"
#include "SGraphNode.h"
#include "Layout/ArrangedChildren.h"

TSharedPtr<SGraphNode> FCombatComboGraphNodeFactory::CreateNode(UEdGraphNode* Node) const
{
	if (UCombatComboGraphNode_State* StateNode = Cast<UCombatComboGraphNode_State>(Node))
	{
		return SNew(SCombatComboStateNode, StateNode);
	}
	if (UCombatComboGraphNode_Reference* RefNode = Cast<UCombatComboGraphNode_Reference>(Node))
	{
		return SNew(SCombatComboReferenceNode, RefNode);
	}
	if (UCombatComboGraphNode_Transition* TrNode = Cast<UCombatComboGraphNode_Transition>(Node))
	{
		return SNew(SCombatComboTransitionNode, TrNode);
	}
	return nullptr;
}

FConnectionDrawingPolicy* FCombatComboPinConnectionFactory::CreateConnectionPolicy(
	const UEdGraphSchema* Schema, int32 InBackLayerID, int32 InFrontLayerID,
	float ZoomFactor, const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements, UEdGraph* InGraphObj) const
{
	if (Schema && Schema->IsA<UCombatComboGraphSchema>())
	{
		return new FCombatComboConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, ZoomFactor, InClippingRect, InDrawElements, InGraphObj);
	}
	return nullptr;
}

FCombatComboConnectionDrawingPolicy::FCombatComboConnectionDrawingPolicy(
	int32 InBackLayerID, int32 InFrontLayerID, float ZoomFactor,
	const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements, UEdGraph* InGraphObj)
	: FConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, ZoomFactor, InClippingRect, InDrawElements)
	, GraphObj(InGraphObj)
{
}

void FCombatComboConnectionDrawingPolicy::DetermineWiringStyle(UEdGraphPin* OutputPin, UEdGraphPin* InputPin, FConnectionParams& Params)
{
	Params.WireColor = FLinearColor(0.76f, 0.84f, 0.92f, 0.88f);
	Params.WireThickness = 2.0f;
}

void FCombatComboConnectionDrawingPolicy::Draw(
	TMap<TSharedRef<SWidget>, FArrangedWidget>& InPinGeometries, FArrangedChildren& ArrangedNodes)
{
	if (!GraphObj)
	{
		return;
	}

	// 建立 Node -> FArrangedWidget 映射，精准绘制源节点右边界 -> 目标节点左边界的顺滑贝塞尔连线
	TMap<UEdGraphNode*, FArrangedWidget> NodeGeoms;
	for (int32 i = 0; i < ArrangedNodes.Num(); ++i)
	{
		const FArrangedWidget& Cur = ArrangedNodes[i];
		TSharedRef<SGraphNode> NodeWidget = StaticCastSharedRef<SGraphNode>(Cur.Widget);
		if (UEdGraphNode* Obj = NodeWidget->GetNodeObj())
		{
			NodeGeoms.Add(Obj, Cur);
		}
	}

	for (UEdGraphNode* N : GraphObj->Nodes)
	{
		UCombatComboGraphNode_Transition* Tr = Cast<UCombatComboGraphNode_Transition>(N);
		if (!Tr)
		{
			continue;
		}
		UCombatComboGraphNode_State* Prev = Tr->GetPreviousState();
		UCombatComboGraphNode_Base* Next = Tr->GetNextNode();
		if (!Prev || !Next)
		{
			continue;
		}

		const FArrangedWidget* PrevGeom = NodeGeoms.Find(Prev);
		const FArrangedWidget* NextGeom = NodeGeoms.Find(Next);
		if (!PrevGeom || !NextGeom)
		{
			continue;
		}

		const FVector2D StartPt(
			PrevGeom->Geometry.AbsolutePosition.X + PrevGeom->Geometry.GetAbsoluteSize().X,
			PrevGeom->Geometry.AbsolutePosition.Y + PrevGeom->Geometry.GetAbsoluteSize().Y * 0.5f);
		const FVector2D EndPt(
			NextGeom->Geometry.AbsolutePosition.X,
			NextGeom->Geometry.AbsolutePosition.Y + NextGeom->Geometry.GetAbsoluteSize().Y * 0.5f);

		const bool bIsRef = (Cast<UCombatComboGraphNode_Reference>(Next) != nullptr);
		FConnectionParams Params;
		if (Tr->bIsPIEActive)
		{
			Params.WireColor = FLinearColor(1.0f, 0.78f, 0.16f, 1.0f);
			Params.WireThickness = 3.5f;
		}
		else if (bIsRef)
		{
			Params.WireColor = FLinearColor(0.64f, 0.48f, 0.94f, 0.85f);
			Params.WireThickness = 1.8f;
		}
		else
		{
			Params.WireColor = FLinearColor(0.76f, 0.86f, 0.94f, 0.90f);
			Params.WireThickness = 2.0f;
		}

		DrawSplineWithArrow(FGeometryHelper::FindClosestPointOnGeom(PrevGeom->Geometry, StartPt),
			FGeometryHelper::FindClosestPointOnGeom(NextGeom->Geometry, EndPt), Params);
	}
}
