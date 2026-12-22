#include "ComboEditor/CombatComboGraph.h"
#include "ComboEditor/CombatComboGraphNode.h"
#include "Combo/CombatComboConfig.h"
#include "Combo/CombatComboTypes.h"
#include "CombatTags.h"
#include "Engine/DataTable.h"

void UCombatComboGraph::RebuildFromComboConfig(bool bForceAutoLayout)
{
	// 清空旧节点
	TArray<UEdGraphNode*> OldNodes = Nodes;
	for (UEdGraphNode* N : OldNodes)
	{
		if (N)
		{
			RemoveNode(N);
		}
	}
	NextReferenceCounter = 1;

	if (!ComboConfig || !ComboConfig->NodesTable)
	{
		NotifyGraphChanged();
		return;
	}

	UDataTable* DT = ComboConfig->NodesTable;
	const FGameplayTag EntryTag = ComboConfig->EntryComboTag.IsValid()
		? ComboConfig->EntryComboTag
		: PBZCombatTags::Combo_Node_Entry;

	TArray<FName> RowNames = DT->GetRowNames();
	TMap<FGameplayTag, UCombatComboGraphNode_State*> StateByTag;
	TMap<FGameplayTag, const FCombatComboNodeRow*> RowByTag;

	bool bAllPositionsZero = true;
	for (const FName& RN : RowNames)
	{
		const FCombatComboNodeRow* Row = DT->FindRow<FCombatComboNodeRow>(RN, TEXT("RebuildComboGraph"), false);
		if (!Row || !Row->ComboTag.IsValid())
		{
			continue;
		}
		if (!Row->EditorPosition.IsNearlyZero())
		{
			bAllPositionsZero = false;
		}
		const bool bIsEntry = (Row->ComboTag == EntryTag);
		UCombatComboGraphNode_State* Node = CreateSkillNode(RN, Row->ComboTag, Row->AbilityTag, Row->EditorPosition, bIsEntry);
		Node->GrantedTags = Row->GrantedTags;
		StateByTag.Add(Row->ComboTag, Node);
		RowByTag.Add(Row->ComboTag, Row);
	}

	// 计算从 Entry 出发的 BFS 树深度，用来识别哪些边属于「循环回环边」（自动折叠为紫色 Reference 节点，彻底杜绝蜘蛛网！）
	TMap<FGameplayTag, int32> DepthMap;
	TArray<FGameplayTag> Queue;
	if (StateByTag.Contains(EntryTag))
	{
		DepthMap.Add(EntryTag, 0);
		Queue.Add(EntryTag);
	}
	for (int32 Head = 0; Head < Queue.Num(); ++Head)
	{
		const FGameplayTag CurTag = Queue[Head];
		const int32 CurDepth = DepthMap[CurTag];
		if (const FCombatComboNodeRow** FoundRow = RowByTag.Find(CurTag))
		{
			for (const FCombatComboTransition& Tr : (*FoundRow)->Transitions)
			{
				if (Tr.TargetComboTag.IsValid() && StateByTag.Contains(Tr.TargetComboTag) && !DepthMap.Contains(Tr.TargetComboTag))
				{
					DepthMap.Add(Tr.TargetComboTag, CurDepth + 1);
					Queue.Add(Tr.TargetComboTag);
				}
			}
		}
	}

	// 建立全部连线：前进树边直连正式节点；回环/重复汇合边自动创建紫色 Reference 节点！
	TSet<FGameplayTag> ClaimedTreeChildren;
	ClaimedTreeChildren.Add(EntryTag);

	for (const FName& RN : RowNames)
	{
		const FCombatComboNodeRow* Row = DT->FindRow<FCombatComboNodeRow>(RN, TEXT("RebuildComboEdges"), false);
		if (!Row || !Row->ComboTag.IsValid())
		{
			continue;
		}
		UCombatComboGraphNode_State* SrcNode = StateByTag.FindRef(Row->ComboTag);
		if (!SrcNode)
		{
			continue;
		}

		// 将指向同一 TargetComboTag 的多条 Transition 合并到同一目标节点（形成堆叠徽章）
		TArray<FGameplayTag> OrderedTargets;
		TMap<FGameplayTag, TArray<FCombatComboTransition>> GroupedTransitions;
		for (const FCombatComboTransition& Tr : Row->Transitions)
		{
			if (!Tr.TargetComboTag.IsValid())
			{
				continue;
			}
			if (!GroupedTransitions.Contains(Tr.TargetComboTag))
			{
				OrderedTargets.Add(Tr.TargetComboTag);
			}
			GroupedTransitions.FindOrAdd(Tr.TargetComboTag).Add(Tr);
		}

		int32 LocalRefRow = 0;
		const int32 SrcDepth = DepthMap.Contains(Row->ComboTag) ? DepthMap[Row->ComboTag] : 1;

		for (const FGameplayTag& TargetTag : OrderedTargets)
		{
			UCombatComboGraphNode_State* RealTarget = StateByTag.FindRef(TargetTag);
			const int32 TargetDepth = DepthMap.Contains(TargetTag) ? DepthMap[TargetTag] : 99;

			// 判定是否折叠为紫色引用节点：
			// 1) 目标深度 <= 当前深度（如 AAAAA -> A, AABB -> A/B, B -> A, Dash -> A/B 等循环回环）
			// 2) 或者该目标节点已经被另一条树边认领过（多分支汇合到同一招式时避免长距离交叉线！）
			// 3) 或者目标标签在表中不存在（断链时保留引用节点便于高亮纠错）
			const bool bUseReference =
				(!RealTarget) ||
				(TargetDepth <= SrcDepth) ||
				ClaimedTreeChildren.Contains(TargetTag);

			UCombatComboGraphNode_Base* DestNode = nullptr;
			if (bUseReference)
			{
				const FVector2D RefPos(SrcNode->NodePosX + 275.0f, SrcNode->NodePosY + LocalRefRow * 74.0f);
				DestNode = CreateReferenceNode(TargetTag, RefPos);
				++LocalRefRow;
			}
			else
			{
				ClaimedTreeChildren.Add(TargetTag);
				DestNode = RealTarget;
			}

			for (const FCombatComboTransition& Tr : GroupedTransitions[TargetTag])
			{
				ConnectNodes(SrcNode, DestNode, Tr);
			}
		}
	}

	if (bForceAutoLayout || bAllPositionsZero)
	{
		AutoLayoutTree();
	}
	else
	{
		// 即使保留了 DT 中保存的正式节点位置，也自动整齐排列新生成的紫色引用节点与跳转徽章
		AutoLayoutTree();
	}

	RefreshVisualMetadata();
	NotifyGraphChanged();
}

bool UCombatComboGraph::SyncToDataTable()
{
	if (!ComboConfig || !ComboConfig->NodesTable)
	{
		return false;
	}

	UDataTable* DT = ComboConfig->NodesTable;
	if (DT->GetRowStruct() != FCombatComboNodeRow::StaticStruct())
	{
		return false;
	}

	DT->Modify();

	// 1. 收集当前图中的全部正式状态节点（按 Entry 优先 + 原有顺序排列）
	TArray<UCombatComboGraphNode_State*> StateNodes;
	for (UEdGraphNode* N : Nodes)
	{
		if (UCombatComboGraphNode_State* SN = Cast<UCombatComboGraphNode_State>(N))
		{
			StateNodes.Add(SN);
		}
	}
	StateNodes.Sort([](const UCombatComboGraphNode_State& A, const UCombatComboGraphNode_State& B)
	{
		if (A.bIsEntryNode != B.bIsEntryNode) return A.bIsEntryNode;
		return A.RowName.FastLess(B.RowName);
	});

	// 2. 重建 DataTable 全部行
	DT->EmptyTable();
	TSet<FName> UsedRowNames;

	for (UCombatComboGraphNode_State* SN : StateNodes)
	{
		FName RowName = SN->RowName;
		if (RowName.IsNone())
		{
			RowName = FName(*UCombatComboGraphNode_State::ShortTag(SN->ComboTag));
		}
		if (RowName.IsNone())
		{
			RowName = FName(*FString::Printf(TEXT("Node_%d"), UsedRowNames.Num() + 1));
		}
		int32 Suffix = 1;
		FName UniqueName = RowName;
		while (UsedRowNames.Contains(UniqueName))
		{
			UniqueName = FName(*FString::Printf(TEXT("%s_%d"), *RowName.ToString(), Suffix++));
		}
		UsedRowNames.Add(UniqueName);
		SN->RowName = UniqueName;

		FCombatComboNodeRow RowData;
		RowData.ComboTag = SN->ComboTag;
		RowData.AbilityTag = SN->AbilityTag;
		RowData.GrantedTags = SN->GrantedTags;
		RowData.EditorPosition = FVector2D(SN->NodePosX, SN->NodePosY);

		// 遍历该节点的全部出边（TransitionNode），将正式目标与紫色引用目标统一解析为真实 TargetComboTag
		if (UEdGraphPin* OutPin = SN->GetOutputPin())
		{
			for (UEdGraphPin* Linked : OutPin->LinkedTo)
			{
				if (!Linked) continue;
				if (UCombatComboGraphNode_Transition* TrNode = Cast<UCombatComboGraphNode_Transition>(Linked->GetOwningNode()))
				{
					const UCombatComboGraphNode_Base* Dest = TrNode->GetNextNode();
					const FGameplayTag ResolvedTarget = Dest ? Dest->GetResolvedComboTag() : FGameplayTag();
					for (FCombatComboTransition Tr : TrNode->Transitions)
					{
						if (ResolvedTarget.IsValid())
						{
							Tr.TargetComboTag = ResolvedTarget;
						}
						RowData.Transitions.Add(Tr);
					}
				}
			}
		}

		// 按优先级降序排列，保持表中可读性
		RowData.Transitions.Sort([](const FCombatComboTransition& A, const FCombatComboTransition& B)
		{
			return A.TransitionPriority > B.TransitionPriority;
		});

		DT->AddRow(UniqueName, RowData);
	}

	DT->MarkPackageDirty();
	DT->OnDataTableChanged().Broadcast();
	RefreshVisualMetadata();
	return true;
}

void UCombatComboGraph::AutoLayoutTree()
{
	// 收集所有正式节点与每条边对应的子节点列表（正式节点优先在上，紫色引用节点紧随其后）
	UCombatComboGraphNode_State* EntryNode = nullptr;
	TArray<UCombatComboGraphNode_State*> AllStates;
	for (UEdGraphNode* N : Nodes)
	{
		if (UCombatComboGraphNode_State* SN = Cast<UCombatComboGraphNode_State>(N))
		{
			AllStates.Add(SN);
			if (SN->bIsEntryNode) EntryNode = SN;
		}
	}

	auto GetDirectChildren = [](UCombatComboGraphNode_State* Parent) -> TArray<UCombatComboGraphNode_Base*>
	{
		TArray<UCombatComboGraphNode_Base*> RealKids;
		TArray<UCombatComboGraphNode_Base*> RefKids;
		if (UEdGraphPin* OutPin = Parent ? Parent->GetOutputPin() : nullptr)
		{
			for (UEdGraphPin* Linked : OutPin->LinkedTo)
			{
				if (UCombatComboGraphNode_Transition* Tr = Linked ? Cast<UCombatComboGraphNode_Transition>(Linked->GetOwningNode()) : nullptr)
				{
					if (UCombatComboGraphNode_Base* Next = Tr->GetNextNode())
					{
						if (Cast<UCombatComboGraphNode_Reference>(Next))
						{
							RefKids.AddUnique(Next);
						}
						else
						{
							RealKids.AddUnique(Next);
						}
					}
				}
			}
		}
		// 正式子节点里按名字排序，确保轻击主干 (A -> AA -> AAA -> AAAA -> AAAAA) 稳居顶部直线展开！
		RealKids.Sort([](const UCombatComboGraphNode_Base& A, const UCombatComboGraphNode_Base& B)
		{
			return A.GetNodeTitle(ENodeTitleType::FullTitle).ToString() < B.GetNodeTitle(ENodeTitleType::FullTitle).ToString();
		});
		RealKids.Append(RefKids);
		return RealKids;
	};

	constexpr float ColStepX = 295.0f;
	constexpr float StateRowH = 92.0f;
	constexpr float RefRowH = 68.0f;

	TSet<UCombatComboGraphNode_Base*> Visited;

	TFunction<float(UCombatComboGraphNode_Base*, int32, float)> LayoutSubtree =
		[&](UCombatComboGraphNode_Base* Node, int32 Depth, float StartY) -> float
	{
		if (!Node || Visited.Contains(Node))
		{
			return 0.0f;
		}
		Visited.Add(Node);
		Node->NodePosX = FMath::RoundToInt(Depth * ColStepX);

		UCombatComboGraphNode_State* StateNode = Cast<UCombatComboGraphNode_State>(Node);
		if (!StateNode)
		{
			Node->NodePosY = FMath::RoundToInt(StartY);
			return RefRowH;
		}

		TArray<UCombatComboGraphNode_Base*> Children = GetDirectChildren(StateNode);
		TArray<UCombatComboGraphNode_Base*> UnvisitedKids;
		for (UCombatComboGraphNode_Base* K : Children)
		{
			if (!Visited.Contains(K))
			{
				UnvisitedKids.Add(K);
			}
		}

		if (UnvisitedKids.IsEmpty())
		{
			Node->NodePosY = FMath::RoundToInt(StartY);
			return StateRowH;
		}

		float CurY = StartY;
		for (UCombatComboGraphNode_Base* Kid : UnvisitedKids)
		{
			CurY += LayoutSubtree(Kid, Depth + 1, CurY);
		}
		const float SubtreeHeight = FMath::Max(StateRowH, CurY - StartY);

		// Entry 节点居中于全部根分支；普通招式节点与第一条主干子节点齐平（保持 A->AA->AAA->AAAA->AAAAA 笔直水平！）
		if (StateNode->bIsEntryNode)
		{
			Node->NodePosY = FMath::RoundToInt(StartY + (SubtreeHeight - StateRowH) * 0.5f);
		}
		else
		{
			Node->NodePosY = UnvisitedKids[0]->NodePosY;
		}
		return SubtreeHeight;
	};

	float CursorY = 0.0f;
	if (EntryNode)
	{
		CursorY += LayoutSubtree(EntryNode, 0, CursorY);
	}

	// 布局未从 Entry 直接连出的独立节点（例如 Dash_Forward）
	for (UCombatComboGraphNode_State* SN : AllStates)
	{
		if (!Visited.Contains(SN))
		{
			CursorY += 24.0f;
			CursorY += LayoutSubtree(SN, 1, CursorY);
		}
	}

	RefreshVisualMetadata();
}

UCombatComboGraphNode_State* UCombatComboGraph::CreateSkillNode(
	FName RowName, FGameplayTag ComboTag, FGameplayTag AbilityTag, const FVector2D& Pos, bool bIsEntry)
{
	UCombatComboGraphNode_State* Node = NewObject<UCombatComboGraphNode_State>(this, NAME_None, RF_Transactional);
	Node->CreateNewGuid();
	Node->RowName = RowName;
	Node->ComboTag = ComboTag;
	Node->AbilityTag = AbilityTag;
	Node->bIsEntryNode = bIsEntry;
	Node->NodePosX = FMath::RoundToInt(Pos.X);
	Node->NodePosY = FMath::RoundToInt(Pos.Y);
	Node->AllocateDefaultPins();
	AddNode(Node, false, false);
	return Node;
}

UCombatComboGraphNode_Reference* UCombatComboGraph::CreateReferenceNode(FGameplayTag TargetComboTag, const FVector2D& Pos)
{
	UCombatComboGraphNode_Reference* Node = NewObject<UCombatComboGraphNode_Reference>(this, NAME_None, RF_Transactional);
	Node->CreateNewGuid();
	Node->ReferencedComboTag = TargetComboTag;
	Node->RefIndex = NextReferenceCounter++;
	Node->NodePosX = FMath::RoundToInt(Pos.X);
	Node->NodePosY = FMath::RoundToInt(Pos.Y);
	Node->AllocateDefaultPins();
	AddNode(Node, false, false);
	return Node;
}

UCombatComboGraphNode_Transition* UCombatComboGraph::ConnectNodes(
	UCombatComboGraphNode_State* PrevState, UCombatComboGraphNode_Base* NextNode, const FCombatComboTransition& Transition)
{
	if (!PrevState || !NextNode)
	{
		return nullptr;
	}

	// 若 PrevState -> NextNode 之间已有跳转边节点，直接追加到其 Transitions 数组
	if (UEdGraphPin* OutPin = PrevState->GetOutputPin())
	{
		for (UEdGraphPin* Linked : OutPin->LinkedTo)
		{
			if (UCombatComboGraphNode_Transition* Existing = Linked ? Cast<UCombatComboGraphNode_Transition>(Linked->GetOwningNode()) : nullptr)
			{
				if (Existing->GetNextNode() == NextNode)
				{
					Existing->Transitions.Add(Transition);
					return Existing;
				}
			}
		}
	}

	UCombatComboGraphNode_Transition* TrNode = NewObject<UCombatComboGraphNode_Transition>(this, NAME_None, RF_Transactional);
	TrNode->CreateNewGuid();
	TrNode->Transitions.Add(Transition);
	TrNode->AllocateDefaultPins();
	AddNode(TrNode, false, false);
	TrNode->CreateConnections(PrevState, NextNode);
	return TrNode;
}

UCombatComboGraphNode_State* UCombatComboGraph::FindStateNodeByTag(FGameplayTag ComboTag) const
{
	for (UEdGraphNode* N : Nodes)
	{
		if (UCombatComboGraphNode_State* SN = Cast<UCombatComboGraphNode_State>(N))
		{
			if (SN->ComboTag == ComboTag)
			{
				return SN;
			}
		}
	}
	return nullptr;
}

void UCombatComboGraph::RefreshVisualMetadata()
{
	// 1. 刷新所有正式节点上的「预设: 循环回 ...」徽标
	for (UEdGraphNode* N : Nodes)
	{
		if (UCombatComboGraphNode_State* SN = Cast<UCombatComboGraphNode_State>(N))
		{
			TArray<FString> RefTargets;
			if (UEdGraphPin* OutPin = SN->GetOutputPin())
			{
				for (UEdGraphPin* Linked : OutPin->LinkedTo)
				{
					if (UCombatComboGraphNode_Transition* Tr = Linked ? Cast<UCombatComboGraphNode_Transition>(Linked->GetOwningNode()) : nullptr)
					{
						if (UCombatComboGraphNode_Reference* Ref = Cast<UCombatComboGraphNode_Reference>(Tr->GetNextNode()))
						{
							FString Short = UCombatComboGraphNode_State::ShortTag(Ref->ReferencedComboTag);
							Short.RemoveFromStart(TEXT("Attack"));
							RefTargets.AddUnique(Short.IsEmpty() ? TEXT("A") : Short);
						}
					}
				}
			}
			SN->LoopPresetBadge = RefTargets.IsEmpty()
				? FString()
				: (TEXT("预设: 循环回 ") + FString::Join(RefTargets, TEXT("_")));
		}
	}

	// 2. 更新全部跳转边节点的中点坐标
	for (UEdGraphNode* N : Nodes)
	{
		if (UCombatComboGraphNode_Transition* Tr = Cast<UCombatComboGraphNode_Transition>(N))
		{
			Tr->PositionBetweenTwoNodes();
		}
	}
}

void UCombatComboGraph::UpdatePIEHighlight(
	FGameplayTag ActiveNodeTag, FGameplayTag LastFromTag, FGameplayTag LastToTag, bool bRecentTransition)
{
	for (UEdGraphNode* N : Nodes)
	{
		if (UCombatComboGraphNode_Base* Base = Cast<UCombatComboGraphNode_Base>(N))
		{
			Base->bIsPIEActive = false;
			Base->PIEHighlightAlpha = 0.0f;

			if (UCombatComboGraphNode_State* SN = Cast<UCombatComboGraphNode_State>(Base))
			{
				if (ActiveNodeTag.IsValid() && SN->ComboTag == ActiveNodeTag)
				{
					SN->bIsPIEActive = true;
					SN->PIEHighlightAlpha = 1.0f;
				}
			}
			else if (UCombatComboGraphNode_Transition* Tr = Cast<UCombatComboGraphNode_Transition>(Base))
			{
				if (bRecentTransition && LastFromTag.IsValid() && LastToTag.IsValid())
				{
					const UCombatComboGraphNode_State* Prev = Tr->GetPreviousState();
					const UCombatComboGraphNode_Base* Next = Tr->GetNextNode();
					if (Prev && Next && Prev->ComboTag == LastFromTag && Next->GetResolvedComboTag() == LastToTag)
					{
						Tr->bIsPIEActive = true;
						Tr->PIEHighlightAlpha = 1.0f;
					}
				}
			}
		}
	}
}
