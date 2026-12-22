// ============================================================================
// 文件说明：GapTetherComponent.cpp
// 功能概述：实现沟壑跨越锁链/绳索视觉组件（UGapTetherComponent）。
//          在每帧骨骼动画姿态解算后实时连接角色手部插槽与场景抓钩锚点。
// ============================================================================

// 引入对应的类声明头文件（UE 规范要求 .cpp 第一行必须包含自身对应的 .h）
#include "Traversal/Gap/GapTetherComponent.h"
// 引入骨骼网格体组件头文件（用于查询手部插槽的实时世界坐标 GetSocketLocation）
#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMesh.h"
// 引入角色基类 ACharacter（用于从组件 Owner 获取角色及其骨骼网格体）
#include "GameFramework/Character.h"

UGapTetherComponent::UGapTetherComponent()
{
    // 允许组件具备 Tick 能力
    PrimaryComponentTick.bCanEverTick = true;
    // 初始默认关闭 Tick，仅在 ShowLine 显示锁链期间才开启，空闲时零 CPU 消耗
    PrimaryComponentTick.bStartWithTickEnabled = false;
    // 将 Tick 分组设为 TG_PostPhysics（物理与常规骨骼动画更新之后），尽量保证读取到当帧最终手部位置
    PrimaryComponentTick.TickGroup = TG_PostPhysics;
    // 禁用全部物理碰撞查询与刚体阻挡
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    // 禁用重叠事件触发
    SetGenerateOverlapEvents(false);
    // 声明不影响 NavMesh 导航网格重建
    SetCanEverAffectNavigation(false);
    // 关闭动态阴影投射以节省渲染开销（避免细碎链环造成阴影闪烁与性能浪费）
    SetCastShadow(false);
}

void UGapTetherComponent::ShowLine(FName Socket, FVector Target, float Fraction)
{
    // 记录手部骨骼插槽名称
    Hand = Socket;
    // 记录目标抓钩锚点世界坐标
    Anchor = Target;
    // 将伸展进度钳制在 [0, 1] 合法区间内
    Extension = FMath::Clamp(Fraction, 0.f, 1.f);
    // 开启组件每帧 Tick 以持续跟随手部位置刷新链环
    SetComponentTickEnabled(true);
}

// 隐藏锁链并释放当前帧的渲染实例
void UGapTetherComponent::HideLine()
{
    // 关闭每帧 Tick 停止更新
    SetComponentTickEnabled(false);
    ClearInstances();
}

// 每帧更新：根据手部最新插槽位置与伸展比例重新拼装整条锁链并同步到 GPU 实例化缓冲区
void UGapTetherComponent::TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick)
{
    // 调用父类 UInstancedStaticMeshComponent 的基础 Tick
    Super::TickComponent(Delta, Type, Tick);
    // 将组件所属 Actor 转换为 ACharacter 以便访问骨骼网格体
    auto *Pawn = Cast<ACharacter>(GetOwner());
    // 若角色或骨骼网格体无效则直接跳过本帧更新
    if (!Pawn || !Pawn->GetMesh())
        return;
    // 查询当帧骨骼动画更新后的手部插槽实时世界坐标，作为锁链起点
    const FVector Start = Pawn->GetMesh()->GetSocketLocation(Hand);
    // 计算当前伸展比例下锁链实际覆盖的世界位移向量（Extension=1 时正好抵达 Anchor）
    const FVector Span = (Anchor - Start) * Extension;
    // 计算当前锁链总长度（单位：cm）
    const double Distance = Span.Size();
    // 若长度不足 2cm（几乎缩回或重合），清空实例并提前返回，避免后续除以极小值
    if (Distance < 2.)
    {
        ClearInstances();
        return;
    }
    // 归一化得到沿锁链延伸方向的单位向量 X
    const FVector X = Span / Distance;
    // 声明两个与 X 正交的横向基向量 Y、Z
    FVector Y, Z;
    // 调用 UE 内置工具自动构造与 X 互相垂直的单位正交基 (X, Y, Z)
    X.FindBestAxisVectors(Y, Z);
    const int32 Count = FMath::Clamp(FMath::RoundToInt(Distance / FMath::Max(1.f, LinkSpacing)), 1, 220);
    // 计算每一节链环沿锁链方向均分到的实际步距（cm）
    const double Pitch = Distance / Count;
    // 清空上一帧的变换列表但保留底层已分配内存容量（Reset 不释放 Heap 内存，零 GC/分配抖动）
    Transforms.Reset();
    const UStaticMesh* Mesh = GetStaticMesh();
    if (!Mesh)
        return;
    const FVector Size = Mesh->GetBoundingBox().GetSize().ComponentMax(FVector(0.01));
    const FVector Scale((Pitch + 4.) / Size.X, LinkWidth / Size.Y, LinkWidth / Size.Y);
    for (int32 I = 0; I < Count; ++I)
    {
        const FQuat Rotation = FRotationMatrix::MakeFromXY(X, (I & 1) ? Y : Z).ToQuat();
        Transforms.Emplace(Rotation, Start + X * ((I + .5) * Pitch), Scale);
    }
    // 如果本帧所需实例总数恰好与上一帧相同，则直接原地批量更新变换（无需销毁重建实例，性能最优）
    if (GetInstanceCount() == Transforms.Num())
        BatchUpdateInstancesTransforms(0, Transforms, true, true, true);
    else
    {
        // 若链环数量发生变化（例如锁链正在伸长或缩短），则先清空旧实例再按世界空间变换批量重建
        ClearInstances();
        AddInstances(Transforms, false, true, false);
    }
}
