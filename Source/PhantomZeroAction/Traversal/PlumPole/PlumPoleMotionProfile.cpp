// 文件说明：实现 UPlumPoleMotionProfile 的编辑器辅助功能，用于自动修复动画蓝图节点顺序及完成动画轨道导入
// 首先包含本文件对应的头文件
#include "Traversal/PlumPole/PlumPoleMotionProfile.h"
// 引入动画序列类 UAnimSequence，用于访问动画数据控制器
#include "Animation/AnimSequence.h"
// 仅在编辑器编译目标下启用动画图编辑和导入通知逻辑
#if WITH_EDITOR
// 引入 UE5 动画数据控制器接口，用于通知导入轨道构建完成
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Curves/RichCurve.h"
// 引入动画蓝图类定义，用于遍历其中的动画图表
#include "Animation/AnimBlueprint.h"
// 引入编辑器通用图表类 UEdGraph
#include "EdGraph/EdGraph.h"
// 引入图表节点类 UEdGraphNode 及其引脚 UEdGraphPin
#include "EdGraph/EdGraphNode.h"
// 引入蓝图编辑器工具类，用于标记蓝图结构已修改从而触发重新编译
#include "Kismet2/BlueprintEditorUtils.h"

// 调整动画蓝图中的节点顺序：地面足部 IK（ControlRig）必须在全身跑酷插槽（DefaultSlot）之前求值，
// 否则角色在桩间起跳滞空时，地面射线检测 IK 会错误地将悬空脚强行钉回桩顶。
bool UPlumPoleMotionProfile::ConfigureTraversalSlot(UAnimBlueprint *Blueprint)
{
    // 若传入的动画蓝图指针为空，直接返回失败
    if (!Blueprint)
        return false;
    // 收集该动画蓝图中的所有图表（包括事件图表、AnimGraph 等）
    TArray<UEdGraph *> Graphs;
    Blueprint->GetAllGraphs(Graphs);
    // 遍历所有图表，寻找名为 "AnimGraph" 的主动画求值图
    for (UEdGraph *Graph : Graphs)
    {
        // 跳过非主动画图的其他图表
        if (Graph->GetFName() != TEXT("AnimGraph"))
            continue;
        // 分别记录 Slot 节点与 ControlRig 节点的 PoseLink 输入/输出引脚指针
        UEdGraphPin *SlotInput = nullptr;
        UEdGraphPin *SlotOutput = nullptr;
        UEdGraphPin *RigInput = nullptr;
        UEdGraphPin *RigOutput = nullptr;
        // 遍历 AnimGraph 中的每一个节点
        for (UEdGraphNode *Node : Graph->Nodes)
        {
            // 遍历当前节点上的每一个引脚
            for (UEdGraphPin *Pin : Node->Pins)
            {
                // 仅关注类型为结构体且子类型对象为 "PoseLink"（动画姿态连接线）的引脚，其他引脚全部忽略
                if (Pin->PinType.PinCategory != TEXT("struct") || !Pin->PinType.PinSubCategoryObject.IsValid() ||
                    Pin->PinType.PinSubCategoryObject->GetFName() != TEXT("PoseLink"))
                    continue;
                // 打印当前姿态引脚的所有连线关系到日志，便于排查动画图拓扑结构
                for (UEdGraphPin *Peer : Pin->LinkedTo)
                    UE_LOG(LogTemp, Display, TEXT("POLE_GRAPH %s.%s -> %s.%s"), *Node->GetName(),
                           *Pin->PinName.ToString(), *Peer->GetOwningNode()->GetName(), *Peer->PinName.ToString());
                // 如果该节点是插槽节点（AnimGraphNode_Slot），按引脚方向分别保存到 SlotInput 或 SlotOutput
                if (Node->GetClass()->GetFName() == TEXT("AnimGraphNode_Slot"))
                    (Pin->Direction == EGPD_Input ? SlotInput : SlotOutput) = Pin;
                // 如果该节点是控制绑定节点（AnimGraphNode_ControlRig），按引脚方向保存到 RigInput 或 RigOutput
                if (Node->GetClass()->GetFName() == TEXT("AnimGraphNode_ControlRig"))
                    (Pin->Direction == EGPD_Input ? RigInput : RigOutput) = Pin;
            }
        }
        // 若动画图中缺少 Slot 或 ControlRig 任一姿态引脚，说明图结构不符合预期，返回失败
        if (!SlotInput || !SlotOutput || !RigInput || !RigOutput)
            return false;
        // 如果 Slot 的输入已经直接连着 ControlRig 的输出（即 Rig -> Slot 顺序已正确），无需修改直接返回成功
        if (SlotInput->LinkedTo.Contains(RigOutput))
            return true;
        // 校验当前连线是否为待交换的旧拓扑（GroundPose -> Slot -> Rig -> Result），且两端均为单线连接
        if (!RigInput->LinkedTo.Contains(SlotOutput) || SlotInput->LinkedTo.Num() != 1 ||
            RigOutput->LinkedTo.Num() != 1)
            return false;
        // 取出原上游姿态输出引脚（GroundPose，原本连到 SlotInput）
        UEdGraphPin *GroundPose = SlotInput->LinkedTo[0];
        // 取出原下游姿态输入引脚（Result，原本由 RigOutput 连入）
        UEdGraphPin *Result = RigOutput->LinkedTo[0];
        // 断开原有的三条连线：GroundPose -> Slot、Slot -> Rig、Rig -> Result
        GroundPose->BreakLinkTo(SlotInput);
        SlotOutput->BreakLinkTo(RigInput);
        RigOutput->BreakLinkTo(Result);
        // 重新按正确顺序连接：GroundPose -> Rig -> Slot -> Result，让插槽动画覆盖在地面 IK 之上
        GroundPose->MakeLinkTo(RigInput);
        RigOutput->MakeLinkTo(SlotInput);
        SlotOutput->MakeLinkTo(Result);
        // 通知蓝图系统结构已发生变化，使其标脏并准备重新编译
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
        // 调整成功
        return true;
    }
    // 遍历完所有图表未找到有效的 AnimGraph，返回失败
    return false;
}

// 完成动画序列的外部轨道导入：通知 UE5 动画数据模型刷新并提交数据
void UPlumPoleMotionProfile::FinalizeImportedTracks(UAnimSequence *Sequence)
{
    // 若动画序列有效，调用其控制器的 NotifyPopulated() 触发内部轨道验证与重建
    if (Sequence)
        Sequence->GetController().NotifyPopulated();
}

void UPlumPoleMotionProfile::SetFloatCurveKeys(UAnimSequence *Sequence, FName CurveName, const TArray<float> &Times, const TArray<float> &Values)
{
    if (!Sequence || Times.IsEmpty() || Times.Num() != Values.Num())
        return;
    IAnimationDataController &Ctrl = Sequence->GetController();
    const FAnimationCurveIdentifier CurveId(CurveName, ERawCurveTrackTypes::RCT_Float);
    if (!Sequence->GetDataModel() || !Sequence->GetDataModel()->FindCurve(CurveId))
    {
        Ctrl.AddCurve(CurveId, AACF_Editable, false);
    }
    TArray<FRichCurveKey> Keys;
    Keys.Reserve(Times.Num());
    for (int32 i = 0; i < Times.Num(); ++i)
    {
        Keys.Add(FRichCurveKey(Times[i], Values[i]));
    }
    Ctrl.SetCurveKeys(CurveId, Keys, false);
}
// 结束编辑器条件编译块
#endif
