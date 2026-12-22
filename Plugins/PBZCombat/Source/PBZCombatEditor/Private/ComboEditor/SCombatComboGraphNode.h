#pragma once

#include "CoreMinimal.h"
#include "SGraphNode.h"

class UCombatComboGraphNode_State;
class UCombatComboGraphNode_Reference;
class UCombatComboGraphNode_Transition;

/** 正式技能节点与 Entry 节点的自定义蓝绿卡片控件（支持 PIE 实时金边高亮与顶部循环预设绿标）。 */
class SCombatComboStateNode : public SGraphNode
{
public:
	SLATE_BEGIN_ARGS(SCombatComboStateNode) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UCombatComboGraphNode_State* InNode);

	virtual void UpdateGraphNode() override;
	virtual void CreatePinWidgets() override;
	virtual void AddPin(const TSharedRef<SGraphPin>& PinToAdd) override;

private:
	FSlateColor GetCardBorderColor() const;
	FSlateColor GetCardFillColor() const;
	TWeakObjectPtr<UCombatComboGraphNode_State> StateNode;
};

/** 紫色快捷引用节点控件（显示「引用」紫标与目标连招名，消除蜘蛛网回环连线）。 */
class SCombatComboReferenceNode : public SGraphNode
{
public:
	SLATE_BEGIN_ARGS(SCombatComboReferenceNode) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UCombatComboGraphNode_Reference* InNode);

	virtual void UpdateGraphNode() override;
	virtual void CreatePinWidgets() override;
	virtual void AddPin(const TSharedRef<SGraphPin>& PinToAdd) override;

private:
	FSlateColor GetBorderColor() const;
	TWeakObjectPtr<UCombatComboGraphNode_Reference> RefNode;
};

/** 位于连线中点的派生跳转徽章节点（堆叠显示 Light/Heavy/SkillE 标签 + ⇄ 圆钮，支持点击编辑规则与 PIE 触发高亮）。 */
class SCombatComboTransitionNode : public SGraphNode
{
public:
	SLATE_BEGIN_ARGS(SCombatComboTransitionNode) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UCombatComboGraphNode_Transition* InNode);

	virtual void UpdateGraphNode() override;
	virtual bool RequiresSecondPassLayout() const override { return true; }
	virtual void PerformSecondPassLayout(const TMap<UObject*, TSharedRef<SNode>>& NodeToWidgetLookup) const override;

private:
	FSlateColor GetPillColor() const;
	TWeakObjectPtr<UCombatComboGraphNode_Transition> TransitionNode;
};
