#include "ComboEditor/CombatComboGraphNode.h"
#include "EdGraph/EdGraphPin.h"

namespace
{
	const FName PinCategory_Combo(TEXT("ComboTransition"));
}

// ============================================================================
// UCombatComboGraphNode_State
// ============================================================================
FString UCombatComboGraphNode_State::ShortTag(const FGameplayTag& Tag)
{
	if (!Tag.IsValid())
	{
		return TEXT("None");
	}
	const FString Full = Tag.ToString();
	int32 DotIdx = INDEX_NONE;
	return Full.FindLastChar(TEXT('.'), DotIdx) ? Full.Mid(DotIdx + 1) : Full;
}

void UCombatComboGraphNode_State::AllocateDefaultPins()
{
	if (!bIsEntryNode)
	{
		UEdGraphPin* InPin = CreatePin(EGPD_Input, PinCategory_Combo, TEXT("In"));
		InPin->PinFriendlyName = FText::GetEmpty();
	}
	UEdGraphPin* OutPin = CreatePin(EGPD_Output, PinCategory_Combo, TEXT("Out"));
	OutPin->PinFriendlyName = FText::GetEmpty();
}

FText UCombatComboGraphNode_State::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	if (bIsEntryNode)
	{
		return FText::FromString(TEXT("Entry (起点)"));
	}
	if (!RowName.IsNone())
	{
		return FText::FromName(RowName);
	}
	return FText::FromString(ShortTag(ComboTag));
}

FLinearColor UCombatComboGraphNode_State::GetNodeTitleColor() const
{
	return bIsEntryNode
		? FLinearColor(0.18f, 0.72f, 0.48f, 1.0f)
		: FLinearColor(0.20f, 0.56f, 0.72f, 1.0f);
}

UEdGraphPin* UCombatComboGraphNode_State::GetInputPin() const
{
	for (UEdGraphPin* Pin : Pins)
	{
		if (Pin && Pin->Direction == EGPD_Input)
		{
			return Pin;
		}
	}
	return nullptr;
}

UEdGraphPin* UCombatComboGraphNode_State::GetOutputPin() const
{
	for (UEdGraphPin* Pin : Pins)
	{
		if (Pin && Pin->Direction == EGPD_Output)
		{
			return Pin;
		}
	}
	return nullptr;
}

// ============================================================================
// UCombatComboGraphNode_Reference
// ============================================================================
void UCombatComboGraphNode_Reference::AllocateDefaultPins()
{
	UEdGraphPin* InPin = CreatePin(EGPD_Input, PinCategory_Combo, TEXT("In"));
	InPin->PinFriendlyName = FText::GetEmpty();
}

FText UCombatComboGraphNode_Reference::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return FText::FromString(UCombatComboGraphNode_State::ShortTag(ReferencedComboTag));
}

FLinearColor UCombatComboGraphNode_Reference::GetNodeTitleColor() const
{
	return FLinearColor(0.56f, 0.34f, 0.86f, 1.0f);
}

UEdGraphPin* UCombatComboGraphNode_Reference::GetInputPin() const
{
	return Pins.Num() > 0 ? Pins[0] : nullptr;
}

// ============================================================================
// UCombatComboGraphNode_Transition
// ============================================================================
void UCombatComboGraphNode_Transition::AllocateDefaultPins()
{
	UEdGraphPin* InPin = CreatePin(EGPD_Input, PinCategory_Combo, TEXT("In"));
	InPin->bHidden = true;
	UEdGraphPin* OutPin = CreatePin(EGPD_Output, PinCategory_Combo, TEXT("Out"));
	OutPin->bHidden = true;
}

FText UCombatComboGraphNode_Transition::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	const TArray<FString> Labels = GetDisplayBadgeLabels();
	return FText::FromString(Labels.IsEmpty() ? TEXT("Transition") : FString::Join(Labels, TEXT(" / ")));
}

UEdGraphPin* UCombatComboGraphNode_Transition::GetInputPin() const
{
	return Pins.Num() > 0 ? Pins[0] : nullptr;
}

UEdGraphPin* UCombatComboGraphNode_Transition::GetOutputPin() const
{
	return Pins.Num() > 1 ? Pins[1] : nullptr;
}

UCombatComboGraphNode_State* UCombatComboGraphNode_Transition::GetPreviousState() const
{
	UEdGraphPin* InPin = GetInputPin();
	if (InPin && InPin->LinkedTo.Num() > 0 && InPin->LinkedTo[0])
	{
		return Cast<UCombatComboGraphNode_State>(InPin->LinkedTo[0]->GetOwningNode());
	}
	return nullptr;
}

UCombatComboGraphNode_Base* UCombatComboGraphNode_Transition::GetNextNode() const
{
	UEdGraphPin* OutPin = GetOutputPin();
	if (OutPin && OutPin->LinkedTo.Num() > 0 && OutPin->LinkedTo[0])
	{
		return Cast<UCombatComboGraphNode_Base>(OutPin->LinkedTo[0]->GetOwningNode());
	}
	return nullptr;
}

void UCombatComboGraphNode_Transition::CreateConnections(UCombatComboGraphNode_State* PrevState, UCombatComboGraphNode_Base* NextNode)
{
	if (!PrevState || !NextNode)
	{
		return;
	}
	UEdGraphPin* PrevOut = PrevState->GetOutputPin();
	UEdGraphPin* NextIn = NextNode->GetInputPin();
	UEdGraphPin* MyIn = GetInputPin();
	UEdGraphPin* MyOut = GetOutputPin();

	if (PrevOut && MyIn)
	{
		PrevOut->MakeLinkTo(MyIn);
	}
	if (MyOut && NextIn)
	{
		MyOut->MakeLinkTo(NextIn);
	}
	PositionBetweenTwoNodes();
}

void UCombatComboGraphNode_Transition::PositionBetweenTwoNodes()
{
	const UCombatComboGraphNode_State* Prev = GetPreviousState();
	const UCombatComboGraphNode_Base* Next = GetNextNode();
	if (!Prev || !Next)
	{
		return;
	}
	const float PrevRight = Prev->NodePosX + 165.0f;
	const float NextLeft = Next->NodePosX;
	const float MidX = (PrevRight + NextLeft) * 0.5f - 26.0f;
	const float MidY = (Prev->NodePosY + Next->NodePosY) * 0.5f + 6.0f;
	NodePosX = FMath::RoundToInt(MidX);
	NodePosY = FMath::RoundToInt(MidY);
}

TArray<FString> UCombatComboGraphNode_Transition::GetDisplayBadgeLabels() const
{
	TArray<FString> Result;
	for (const FCombatComboTransition& Tr : Transitions)
	{
		FString Label;
		if (Tr.TriggerInputIntentTag.IsValid())
		{
			Label = UCombatComboGraphNode_State::ShortTag(Tr.TriggerInputIntentTag);
		}
		else if (Tr.TriggerEventTag.IsValid())
		{
			Label = TEXT("Ev:") + UCombatComboGraphNode_State::ShortTag(Tr.TriggerEventTag);
		}
		else
		{
			Label = TEXT("Auto");
		}
		if (!Tr.RequiredSourceTags.IsEmpty())
		{
			TArray<FGameplayTag> ReqArr;
			Tr.RequiredSourceTags.GetGameplayTagArray(ReqArr);
			if (ReqArr.Num() > 0)
			{
				Label += TEXT(" [") + UCombatComboGraphNode_State::ShortTag(ReqArr[0]) + TEXT("]");
			}
		}
		Result.AddUnique(Label);
	}
	return Result;
}
