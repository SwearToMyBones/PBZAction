// ============================================================================
// 文件说明：GapTetherComponent.cpp
// 功能概述：实现沟壑跨越锁链/绳索视觉组件（UGapTetherComponent）。
//          通过程序化几何算法将单个基础立方体实例化为交替旋转 90° 的互锁金属链环，
//          在每帧骨骼动画姿态解算后实时连接角色手部插槽与场景抓钩锚点。
// ============================================================================

// 引入对应的类声明头文件（UE 规范要求 .cpp 第一行必须包含自身对应的 .h）
#include "Traversal/Gap/GapTetherComponent.h"
// 引入骨骼网格体组件头文件（用于查询手部插槽的实时世界坐标 GetSocketLocation）
#include "Components/SkeletalMeshComponent.h"
// 引入静态网格体资源类（用于加载基础立方体模型）
#include "Engine/StaticMesh.h"
// 引入角色基类 ACharacter（用于从组件 Owner 获取角色及其骨骼网格体）
#include "GameFramework/Character.h"
// 引入构造期静态资源查找器 ConstructorHelpers::FObjectFinder
#include "UObject/ConstructorHelpers.h"

// 构造函数：设置组件纯视觉属性、更新时机并绑定引擎内置立方体静态网格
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
    // 查找并加载虚幻引擎自带的 100x100x100 cm 基础立方体网格
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    // 将该立方体设为实例化网格组件的基础绘制单元
    SetStaticMesh(Cube.Object);
}

// 静态工具函数：沿由单位正交轴 X、Y 构成的平面，以 Center 为中心生成由 Sides 段直条首尾相连组成的闭合椭圆/圆环
// 参数说明：
//   Parts     - 输出变换数组，新生成的 Sides 个小段变换会直接追加到末尾
//   Center    - 环中心点坐标（调用者决定是局部空间还是世界空间）
//   X, Y      - 环所在平面的两个正交方向基向量
//   Length    - 环沿 X 方向的总直径/长度（cm）
//   Width     - 环沿 Y 方向的总宽度（cm）
//   Thickness - 环体横截面的粗细边长（cm）
//   Sides     - 近似椭圆的多边形边数（边数越多越圆滑，实例数也越多）
void UGapTetherComponent::AppendRing(TArray<FTransform> &Parts, const FVector &Center, const FVector &X,
                                    const FVector &Y, double Length, double Width, double Thickness, int32 Sides)
{
    // 计算角度为 0 时的环上起始顶点（即 +X 半长轴端点），作为第一条边的起点 Prev
    FVector Prev = Center + X * (Length * .5);
    // 按逆时针依次遍历多边形的每一条边（共 Sides 条）
    for (int32 I = 1; I <= Sides; ++I)
    {
        // 计算第 I 个顶点的极角弧度 A = 2π * (I / Sides)
        const double A = 2 * UE_DOUBLE_PI * I / Sides;
        // 按椭圆参数方程求出当前顶点位置 Next = Center + X*(a*cosA) + Y*(b*sinA)
        const FVector Next = Center + X * (Length * .5 * FMath::Cos(A)) + Y * (Width * .5 * FMath::Sin(A));
        // 追加本段小长方体的 FTransform：
        //   1) 旋转：(Next - Prev).Rotation() 使立方体的局部 +X 轴严格对准本条边方向
        //   2) 位置：(Next + Prev) * 0.5 置于起点与终点的几何中点
        //   3) 缩放：引擎 Cube 边长是 100cm，因此除以 100 转换为厘米尺寸；长度额外加 0.4*Thickness 稍微重叠以封住拐角缝隙
        Parts.Emplace((Next - Prev).Rotation(), (Next + Prev) * .5,
                      FVector((Next - Prev).Size() + Thickness * .4, Thickness, Thickness) / 100.);
        // 将当前终点推进为下一条边的起点
        Prev = Next;
    }
}

// 启动或刷新锁链的显示参数，并确保组件处于 Tick 激活状态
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
    // 清空所有已提交的立方体实例使锁链从画面中消失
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
    // 按每节链环约 13cm 估算所需链环数量，并限制在 [1, 220] 节之间以防极端距离导致实例过多
    const int32 Count = FMath::Clamp(FMath::RoundToInt(Distance / 13.), 1, 220);
    // 计算每一节链环沿锁链方向均分到的实际步距（cm）
    const double Pitch = Distance / Count;
    // 清空上一帧的变换列表但保留底层已分配内存容量（Reset 不释放 Heap 内存，零 GC/分配抖动）
    Transforms.Reset();
    // 依次沿锁链生成每一节椭圆链环：
    //   - 中心位于第 I 节中点 Start + X * ((I + 0.5) * Pitch)
    //   - 偶/奇数节交替使用 Y 与 Z 作为环面法向轴 ((I & 1) ? Y : Z)，令相邻链环互成 90° 十字扣接
    //   - 单节环长 Pitch + 4cm（每侧重叠约 2cm 实现环环相扣），环宽 6cm，粗细 1.7cm，8 边形近似
    for (int32 I = 0; I < Count; ++I)
        AppendRing(Transforms, Start + X * ((I + .5) * Pitch), X, (I & 1) ? Y : Z, Pitch + 4., 6., 1.7, 8);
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
