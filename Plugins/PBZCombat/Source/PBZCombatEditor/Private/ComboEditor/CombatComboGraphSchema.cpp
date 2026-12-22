#include "ComboEditor/CombatComboGraphSchema.h"
#include "ComboEditor/CombatComboGraph.h"
#include "ComboEditor/CombatComboGraphNode.h"
#include "CombatTags.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "PBZCombatComboSchema"

namespace
{
	struct FComboGraphAction_NewSkillNode : public FEdGraphSchemaAction
	{
		FComboGraphAction_NewSkillNode()
			: FEdGraphSchemaAction(
				LOCTEXT("CatNode", "连招节点"),
				LOCTEXT("NewSkill", "新增技能节点 (Skill Node)"),
				LOCTEXT("NewSkillTip", "创建一个新的连招状态节点并可连线派生"),
				0)
		{}

		virtual UEdGraphNode* PerformAction(UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2D Location, bool bSelectNewNode) override
		{
			UCombatComboGraph* Graph = Cast<UCombatComboGraph>(ParentGraph);
			if (!Graph) return nullptr;

			const FScopedTransaction Tx(LOCTEXT("AddSkillNodeTx", "Add Combo Skill Node"));
			Graph->Modify();

			const FName RowName(*FString::Printf(TEXT("Attack_New_%d"), Graph->Nodes.Num() + 1));
			UCombatComboGraphNode_State* Node = Graph->CreateSkillNode(RowName, FGameplayTag(), FGameplayTag(), Location, false);

			if (FromPin && FromPin->Direction == EGPD_Output)
			{
				if (UCombatComboGraphNode_State* Src = Cast<UCombatComboGraphNode_State>(FromPin->GetOwningNode()))
				{
					FCombatComboTransition DefaultTr;
					DefaultTr.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Light;
					if (!Src->bIsEntryNode)
					{
						DefaultTr.RequiredWindowTags.AddTag(PBZCombatTags::Combo_Window_Combo);
					}
					Graph->ConnectNodes(Src, Node, DefaultTr);
				}
			}
			Graph->SyncToDataTable();
			return Node;
		}
	};

	struct FComboGraphAction_NewRefNode : public FEdGraphSchemaAction
	{
		FGameplayTag TargetTag;

		FComboGraphAction_NewRefNode(FGameplayTag InTargetTag, const FText& InTitle)
			: FEdGraphSchemaAction(
				LOCTEXT("CatRef", "引用节点 (防连线交叉)"),
				InTitle,
				LOCTEXT("NewRefTip", "创建紫色快捷引用节点，写回 DataTable 时解析为目标连招标签"),
				0)
			, TargetTag(InTargetTag)
		{}

		virtual UEdGraphNode* PerformAction(UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2D Location, bool bSelectNewNode) override
		{
			UCombatComboGraph* Graph = Cast<UCombatComboGraph>(ParentGraph);
			if (!Graph) return nullptr;

			const FScopedTransaction Tx(LOCTEXT("AddRefNodeTx", "Add Combo Reference Node"));
			Graph->Modify();

			UCombatComboGraphNode_Reference* RefNode = Graph->CreateReferenceNode(TargetTag, Location);
			if (FromPin && FromPin->Direction == EGPD_Output)
			{
				if (UCombatComboGraphNode_State* Src = Cast<UCombatComboGraphNode_State>(FromPin->GetOwningNode()))
				{
					FCombatComboTransition DefaultTr;
					DefaultTr.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Light;
					DefaultTr.TargetComboTag = TargetTag;
					if (!Src->bIsEntryNode)
					{
						DefaultTr.RequiredWindowTags.AddTag(PBZCombatTags::Combo_Window_Combo);
					}
					Graph->ConnectNodes(Src, RefNode, DefaultTr);
				}
			}
			Graph->SyncToDataTable();
			return RefNode;
		}
	};
}

const FPinConnectionResponse UCombatComboGraphSchema::CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const
{
	if (!A || !B || A == B)
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, TEXT("无效引脚"));
	}
	if (A->GetOwningNode() == B->GetOwningNode())
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, TEXT("不能自连接，请使用紫色引用节点"));
	}
	if (A->Direction == B->Direction)
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, TEXT("需要由输出引脚连向输入引脚"));
	}

	const UEdGraphPin* OutPin = (A->Direction == EGPD_Output) ? A : B;
	const UEdGraphPin* InPin = (A->Direction == EGPD_Input) ? A : B;

	if (!Cast<UCombatComboGraphNode_State>(OutPin->GetOwningNode()))
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, TEXT("仅正式技能节点可发出连招派生"));
	}
	if (!Cast<UCombatComboGraphNode_Base>(InPin->GetOwningNode()) || Cast<UCombatComboGraphNode_Transition>(InPin->GetOwningNode()))
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, TEXT("目标必须是技能节点或引用节点"));
	}

	return FPinConnectionResponse(CONNECT_RESPONSE_MAKE, TEXT("创建连招派生规则"));
}

bool UCombatComboGraphSchema::TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const
{
	if (CanCreateConnection(A, B).Response != CONNECT_RESPONSE_MAKE)
	{
		return false;
	}

	UEdGraphPin* OutPin = (A->Direction == EGPD_Output) ? A : B;
	UEdGraphPin* InPin = (A->Direction == EGPD_Input) ? A : B;

	UCombatComboGraphNode_State* Src = Cast<UCombatComboGraphNode_State>(OutPin->GetOwningNode());
	UCombatComboGraphNode_Base* Dst = Cast<UCombatComboGraphNode_Base>(InPin->GetOwningNode());
	UCombatComboGraph* Graph = Src ? Cast<UCombatComboGraph>(Src->GetGraph()) : nullptr;
	if (!Src || !Dst || !Graph)
	{
		return false;
	}

	const FScopedTransaction Tx(LOCTEXT("ConnectComboNodesTx", "Connect Combo Nodes"));
	Graph->Modify();

	FCombatComboTransition DefaultTr;
	DefaultTr.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Light;
	DefaultTr.TargetComboTag = Dst->GetResolvedComboTag();
	if (!Src->bIsEntryNode)
	{
		DefaultTr.RequiredWindowTags.AddTag(PBZCombatTags::Combo_Window_Combo);
	}
	Graph->ConnectNodes(Src, Dst, DefaultTr);
	Graph->SyncToDataTable();
	return true;
}

void UCombatComboGraphSchema::GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const
{
	ContextMenuBuilder.AddAction(MakeShared<FComboGraphAction_NewSkillNode>());

	if (const UCombatComboGraph* Graph = Cast<UCombatComboGraph>(ContextMenuBuilder.CurrentGraph))
	{
		for (UEdGraphNode* N : Graph->Nodes)
		{
			if (const UCombatComboGraphNode_State* SN = Cast<UCombatComboGraphNode_State>(N))
			{
				if (!SN->bIsEntryNode && SN->ComboTag.IsValid())
				{
					const FText Title = FText::FromString(FString::Printf(TEXT("引用 -> %s"), *SN->RowName.ToString()));
					ContextMenuBuilder.AddAction(MakeShared<FComboGraphAction_NewRefNode>(SN->ComboTag, Title));
				}
			}
		}
	}
}

FLinearColor UCombatComboGraphSchema::GetPinTypeColor(const FEdGraphPinType& PinType) const
{
	return FLinearColor(0.35f, 0.85f, 0.92f, 1.0f);
}

#undef LOCTEXT_NAMESPACE
