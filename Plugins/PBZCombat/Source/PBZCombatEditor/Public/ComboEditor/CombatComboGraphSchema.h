#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphSchema.h"
#include "CombatComboGraphSchema.generated.h"

/**
 * 连招树图模式（UEdGraphSchema）：
 * 控制合法连线规则（仅允许 State -> State/Reference）、自动创建带 ⇄ 徽章的 Transition 边节点、
 * 提供右键快捷新建技能节点 / 引用节点上下文菜单。
 */
UCLASS()
class PBZCOMBATEDITOR_API UCombatComboGraphSchema : public UEdGraphSchema
{
	GENERATED_BODY()

public:
	virtual const FPinConnectionResponse CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const override;
	virtual bool TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const override;
	virtual void GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const override;
	virtual FLinearColor GetPinTypeColor(const FEdGraphPinType& PinType) const override;
	virtual bool ShouldHidePinDefaultValue(UEdGraphPin* Pin) const override { return true; }
};
