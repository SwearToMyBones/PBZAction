#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphNode.h"
#include "Combo/CombatComboTypes.h"
#include "CombatComboGraphNode.generated.h"

class UCombatComboGraphNode_Transition;

/** 连招树节点基类。 */
UCLASS(Abstract)
class PBZCOMBATEDITOR_API UCombatComboGraphNode_Base : public UEdGraphNode
{
	GENERATED_BODY()

public:
	virtual UEdGraphPin* GetInputPin() const { return nullptr; }
	virtual UEdGraphPin* GetOutputPin() const { return nullptr; }
	virtual FGameplayTag GetResolvedComboTag() const { return FGameplayTag(); }

	/** 运行期 PIE 实时高亮状态（不持久化）。 */
	UPROPERTY(Transient)
	bool bIsPIEActive = false;

	UPROPERTY(Transient)
	float PIEHighlightAlpha = 0.0f;
};

/**
 * 正式连招技能节点（对应 DT_ComboDefinitions 中的一行，含 Entry 起点节点与 Attack_* 技能节点）。
 * 双击可直接打开对应的 DA_Ability_* 阶段 4 技能时间轴编辑器。
 */
UCLASS()
class PBZCOMBATEDITOR_API UCombatComboGraphNode_State : public UCombatComboGraphNode_Base
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "ComboNode")
	FName RowName = NAME_None;

	UPROPERTY(EditAnywhere, Category = "ComboNode", meta = (Categories = "CombatCombo.Node"))
	FGameplayTag ComboTag;

	UPROPERTY(EditAnywhere, Category = "ComboNode")
	FGameplayTag AbilityTag;

	UPROPERTY(EditAnywhere, Category = "ComboNode")
	FGameplayTagContainer GrantedTags;

	UPROPERTY(VisibleAnywhere, Category = "ComboNode")
	bool bIsEntryNode = false;

	/** 供节点卡片顶部展示绿标（如 "预设: 循环回 A/B"）。 */
	UPROPERTY(Transient)
	FString LoopPresetBadge;

	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual bool CanUserDeleteNode() const override { return !bIsEntryNode; }
	virtual UEdGraphPin* GetInputPin() const override;
	virtual UEdGraphPin* GetOutputPin() const override;
	virtual FGameplayTag GetResolvedComboTag() const override { return ComboTag; }

	static FString ShortTag(const FGameplayTag& Tag);
};

/**
 * 紫色快捷引用节点（Reference Node）：
 * 消除「循环回 Attack_A / Attack_B / Dash_Forward」带来的蜘蛛网回环连线；
 * 写回 DT_ComboDefinitions 时仍解析为真正的 ReferencedComboTag。
 */
UCLASS()
class PBZCOMBATEDITOR_API UCombatComboGraphNode_Reference : public UCombatComboGraphNode_Base
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Reference", meta = (Categories = "CombatCombo.Node"))
	FGameplayTag ReferencedComboTag;

	UPROPERTY(VisibleAnywhere, Category = "Reference")
	int32 RefIndex = 1;

	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual UEdGraphPin* GetInputPin() const override;
	virtual FGameplayTag GetResolvedComboTag() const override { return ReferencedComboTag; }
};

/**
 * 连招派生跳转边节点（位于两节点连线中点的 ⇄ 胶囊徽章）：
 * 承载该条边上的一组 FCombatComboTransition 规则（如 Light / Heavy / InAir 等）。
 */
UCLASS()
class PBZCOMBATEDITOR_API UCombatComboGraphNode_Transition : public UCombatComboGraphNode_Base
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Transition")
	TArray<FCombatComboTransition> Transitions;

	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual UEdGraphPin* GetInputPin() const override;
	virtual UEdGraphPin* GetOutputPin() const override;

	UCombatComboGraphNode_State* GetPreviousState() const;
	UCombatComboGraphNode_Base* GetNextNode() const;
	void CreateConnections(UCombatComboGraphNode_State* PrevState, UCombatComboGraphNode_Base* NextNode);
	void PositionBetweenTwoNodes();
	TArray<FString> GetDisplayBadgeLabels() const;
};
