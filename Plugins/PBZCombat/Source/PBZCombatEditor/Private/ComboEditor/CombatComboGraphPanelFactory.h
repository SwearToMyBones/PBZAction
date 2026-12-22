#pragma once

#include "CoreMinimal.h"
#include "EdGraphUtilities.h"
#include "ConnectionDrawingPolicy.h"

/** 注册连招树节点自定义 Slate 工厂（State / Reference / Transition）。 */
class FCombatComboGraphNodeFactory : public FGraphPanelNodeFactory
{
public:
	virtual TSharedPtr<SGraphNode> CreateNode(UEdGraphNode* Node) const override;
};

/** 注册连招树自定义引脚连线绘制策略工厂（带箭头与 PIE 高亮金线）。 */
class FCombatComboPinConnectionFactory : public FGraphPanelPinConnectionFactory
{
public:
	virtual FConnectionDrawingPolicy* CreateConnectionPolicy(
		const UEdGraphSchema* Schema, int32 InBackLayerID, int32 InFrontLayerID,
		float ZoomFactor, const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements, UEdGraph* InGraphObj) const override;
};

/** 自定义连招树连线绘制器：直接从源节点右边界平滑指向目标节点左边界，PIE 触发时点亮粗金线。 */
class FCombatComboConnectionDrawingPolicy : public FConnectionDrawingPolicy
{
public:
	FCombatComboConnectionDrawingPolicy(
		int32 InBackLayerID, int32 InFrontLayerID, float ZoomFactor,
		const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements, UEdGraph* InGraphObj);

	virtual void DetermineWiringStyle(UEdGraphPin* OutputPin, UEdGraphPin* InputPin, FConnectionParams& Params) override;
	virtual void Draw(TMap<TSharedRef<SWidget>, FArrangedWidget>& InPinGeometries, FArrangedChildren& ArrangedNodes) override;

private:
	UEdGraph* GraphObj = nullptr;
};
