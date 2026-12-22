#include "WeaponAnimationTools.h"
#include "Combo/CombatWeaponDefinition.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimSequence.h"
#include "AnimGraphNode_WeaponTransition.h"
#include "AnimGraphNode_Slot.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"

bool UWeaponAnimationTools::InstallTransitionLayer(UAnimBlueprint* Blueprint)
{
    if (!Blueprint) return false;
    TArray<UEdGraph*> Graphs;
    Blueprint->GetAllGraphs(Graphs);
    for (UEdGraph* Graph : Graphs)
    {
        TArray<UAnimGraphNode_Slot*> Slots;
        Graph->GetNodesOfClass(Slots);
        for (auto* Slot : Slots)
        {
            if (Slot->Node.SlotName != FName("DefaultSlot")) continue;
            UEdGraphPin* Out = Slot->FindPin(TEXT("Pose"), EGPD_Output);
            if (!Out || Out->LinkedTo.Num() != 1) continue;
            UEdGraphPin* Result = Out->LinkedTo[0];
            if (Result->GetOwningNode()->IsA<UAnimGraphNode_WeaponTransition>()) return true;
            if (Result->GetOwningNode()->GetClass()->GetFName() != TEXT("AnimGraphNode_Root")) continue;
            Blueprint->Modify();
            Graph->Modify();
            FGraphNodeCreator<UAnimGraphNode_WeaponTransition> Creator(*Graph);
            auto* Layer = Creator.CreateNode();
            Layer->NodePosX = Slot->NodePosX + 340;
            Layer->NodePosY = Slot->NodePosY;
            Creator.Finalize();
            Result->GetOwningNode()->NodePosX = Layer->NodePosX + 320;
            auto* InPin = Layer->FindPin(TEXT("Source"), EGPD_Input);
            auto* OutPin = Layer->FindPin(TEXT("Pose"), EGPD_Output);
            if (!InPin || !OutPin) return false;
            Out->BreakLinkTo(Result);
            Out->MakeLinkTo(InPin);
            OutPin->MakeLinkTo(Result);
            FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
            FKismetEditorUtilities::CompileBlueprint(Blueprint);
            return Blueprint->Status != BS_Error;
        }
    }
    return false;
}
