// ============================================================================
// 文件说明：SideWallRunComponent.cpp
// 功能概述：实现“侧墙跑（Side Wall Run）”组件的完整逻辑。
//          涵盖场景墙体几何解析（DescribeWall）、地面入墙检测（FindEntryWall）、
//          对侧切墙检测（FindSwitchWall）、120Hz 采样轨迹手动驱动动态蒙太奇、
//          墙面奔跑/腾空切墙/蹬墙跳出三段状态机的运动扭曲计算，以及碰撞忽略与收尾恢复。
// ============================================================================

// 引入对应的类声明头文件（UE 规范要求 .cpp 第一行必须包含自身对应的 .h）
#include "Traversal/SideWallRun/SideWallRunComponent.h"
// 引入穿越协调器组件（用于检查动作互斥以及读取玩家移动打断输入）
#include "Core/TraversalCoordinatorComponent.h"
// 引入角色基类 ACharacter
#include "GameFramework/Character.h"
// 引入骨骼网格体组件（用于设置 Tick 先后依赖并获取 AnimInstance）
#include "Components/SkeletalMeshComponent.h"
// 引入动画实例类（用于播放动态蒙太奇、手动定位播放头与停止蒙太奇）
#include "Animation/AnimInstance.h"
// 引入动画蒙太奇类
#include "Animation/AnimMontage.h"
// 引入动画序列类
#include "Animation/AnimSequence.h"
// 引入胶囊体组件（用于读取角色胶囊体半高以及设置移动时忽略指定墙体碰撞）
#include "Components/CapsuleComponent.h"
// 引入静态网格体组件（用于读取墙体本地包围盒 Bounds 以解析墙面尺寸与朝向）
#include "Components/StaticMeshComponent.h"
// 引入世界对象 UWorld（用于执行跳出落点射线探测）
#include "Engine/World.h"
// 引入关卡 Actor 迭代器 TActorIterator（用于扫描场景中带 "SideRunWall" 标签的墙体）
#include "EngineUtils.h"
// 引入角色移动组件（用于查询是否在地面、获取速度/加速度、禁用及恢复移动）
#include "GameFramework/CharacterMovementComponent.h"

// 匿名命名空间：仅在当前编译单元（本 .cpp 文件）内部可见的私有常量与辅助数学函数
namespace
{
// 评估入墙候选墙体时的理想横向离墙距离参考半径（单位：cm）
constexpr double SideRunWallRadius = 141.0;

// 根据给定的水平前向向量 Forward2D 计算对应的水平右侧单位向量
FVector RightOf2D(const FVector &Forward2D)
{
    // UE 使用左手 Z 朝上坐标系：Up (0, 0, 1) × Forward (Fx, Fy, 0) = Right (-Fy, Fx, 0)，随后归一化确保为单位向量
    return FVector(-Forward2D.Y, Forward2D.X, 0.0).GetSafeNormal();
}
} // namespace

// 构造函数：声明支持 Tick 但默认关闭，只有在触发侧墙跑期间才开启以节省性能
USideWallRunComponent::USideWallRunComponent()
{
    // 允许本组件参与 Tick 更新
    PrimaryComponentTick.bCanEverTick = true;
    // 默认关闭 Tick，空闲时不执行任何每帧逻辑
    PrimaryComponentTick.bStartWithTickEnabled = false;
}

// 游戏开始生命周期：缓存角色指针并设置严格的组件 Tick 执行先后顺序
void USideWallRunComponent::BeginPlay()
{
    // 调用父类 UActorComponent::BeginPlay
    Super::BeginPlay();
    // 强制校验并转换所属 Actor 为 ACharacter（若不是 ACharacter 将在调试期触发断言崩溃，提醒挂载错误）
    Pawn = CastChecked<ACharacter>(GetOwner());
    // 令本组件在角色移动组件之后 Tick，确保本组件写入的胶囊体位置不会被默认移动逻辑覆写
    AddTickPrerequisiteComponent(Pawn->GetCharacterMovement());
    // 令角色骨骼网格体在本组件之后 Tick，确保骨骼动画在当帧立即按最新蒙太奇时间点解算，消除一帧延迟
    Pawn->GetMesh()->AddTickPrerequisiteComponent(this);
}

// 生命周期结束回调：若销毁或切换关卡时仍处于侧墙跑中，先执行完整清理恢复状态
void USideWallRunComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    // 只要当前非 Idle 状态，就立即调用 Finish 还原碰撞忽略、蒙太奇与移动组件
    if (Active())
        Finish();
    // 调用父类结束逻辑
    Super::EndPlay(Reason);
}

// 解析场景中的单个墙体 Actor，将其静态网格体包围盒抽象为奔跑所需的面原点、前进方向、外法线、长度与左右侧信息
bool USideWallRunComponent::DescribeWall(AActor *WallActor, const FVector &RefPos, const FVector &RefForward,
                                         FSideRunWallInfo &Out) const
{
    // 仅处理有效且带有 "SideRunWall" Actor 标签的对象
    if (!IsValid(WallActor) || !WallActor->ActorHasTag(TEXT("SideRunWall")))
        return false;
    // 查找该墙体上的静态网格体组件，用于获取精确的局部包围盒与世界变换
    const UStaticMeshComponent *Mesh = WallActor->FindComponentByClass<UStaticMeshComponent>();
    if (!Mesh)
        return false;

    // 读取静态网格体的世界变换矩阵（位置、旋转、缩放）
    const FTransform Xf = Mesh->GetComponentTransform();
    // 声明用于接收网格体局部空间最小/最大包围盒顶点的向量
    FVector LocalMin, LocalMax;
    // 获取静态网格体未变换时的局部轴对齐包围盒（Local AABB）
    Mesh->GetLocalBounds(LocalMin, LocalMax);
    // 计算局部包围盒的几何中心点与三轴半尺寸
    const FVector LocalCenter = (LocalMin + LocalMax) * 0.5;
    const FVector LocalHalf = (LocalMax - LocalMin) * 0.5;
    // 取组件世界缩放的绝对值（防止负缩放镜像导致半尺寸为负）
    const FVector Scale = Xf.GetScale3D().GetAbs();
    // 计算经世界缩放后的实际 X、Y、Z 三轴半尺寸（单位：cm）
    const double HalfX = LocalHalf.X * Scale.X;
    const double HalfY = LocalHalf.Y * Scale.Y;
    const double HalfZ = LocalHalf.Z * Scale.Z;
    // 过滤尺寸过小的装饰物：要求水平较长边总长至少 240cm（半长 >= 120）且墙高至少 120cm（半高 >= 60）
    if (FMath::Max(HalfX, HalfY) < 120.0 || HalfZ < 60.0)
        return false;

    // 将局部包围盒中心转换到世界空间，得到墙体的实际世界几何中心
    const FVector WorldCenter = Xf.TransformPosition(LocalCenter);
    // 提取组件在世界水平面（XY）上的局部 X 轴与 Y 轴单位方向向量
    const FVector AxisX = Xf.GetUnitAxis(EAxis::X).GetSafeNormal2D();
    const FVector AxisY = Xf.GetUnitAxis(EAxis::Y).GetSafeNormal2D();

    // 比较水平两轴长度，自动区分墙体的“长度方向（LongAxis）”与“厚度方向（ThinAxis）”
    const bool bLongX = HalfX >= HalfY;
    // 较长水平轴作为奔跑切向轴 LongAxis，较短水平轴作为墙面法向轴 ThinAxis
    FVector LongAxis = bLongX ? AxisX : AxisY;
    FVector ThinAxis = bLongX ? AxisY : AxisX;
    // 对应记录墙体半长与半厚
    const double HalfLen = bLongX ? HalfX : HalfY;
    const double HalfThick = bLongX ? HalfY : HalfX;

    // 使前进切向轴 LongAxis 与参考前向向量 RefForward 保持同向（点积小于 0 则反向）
    if (FVector::DotProduct(LongAxis, RefForward) < 0.0)
        LongAxis = -LongAxis;
    // 使墙面外法线 ThinAxis 指向参考位置 RefPos（即奔跑者）所在的一侧（点积小于 0 则反向）
    if (FVector::DotProduct(ThinAxis, RefPos - WorldCenter) < 0.0)
        ThinAxis = -ThinAxis;

    // 计算沿 LongAxis 奔跑时的水平右侧单位方向 RightDir
    const FVector RightDir = RightOf2D(LongAxis);
    // 用点积判断墙面外法线 ThinAxis 是指向奔跑者右侧还是左侧：
    //   - 墙在角色左侧（Side = -1）=> 外法线从墙指向角色，即指向右侧（+RightDir，点积 >= 0）
    //   - 墙在角色右侧（Side = +1）=> 外法线从墙指向角色，即指向左侧（-RightDir，点积 < 0）
    const double NormalRightDot = FVector::DotProduct(RightDir, ThinAxis);
    // 填充输出结构体 FSideRunWallInfo 的各项几何属性
    Out.Actor = WallActor;
    Out.RunDir = LongAxis;
    Out.WallNormal = ThinAxis;
    Out.Length = HalfLen * 2.0;
    Out.MinZ = WorldCenter.Z - HalfZ;
    Out.MaxZ = WorldCenter.Z + HalfZ;
    Out.Side = NormalRightDot >= 0.0 ? -1 : 1;
    // 计算奔跑墙面的近端起点坐标：从墙中心沿 -LongAxis 退回半长到近端边界，再沿 +ThinAxis 推出半厚至可跑表面
    Out.FaceOrigin = WorldCenter - LongAxis * HalfLen + ThinAxis * HalfThick;
    // 将 FaceOrigin 的 Z 分量统一规范为墙体底边高度 MinZ，便于后续计算相对高度
    Out.FaceOrigin.Z = Out.MinZ;
    return true;
}

// 在角色处于地面空闲状态时，扫描周围所有侧墙，选出最适合起跑上墙的目标墙体、对应入墙动画片段与提示锚点
bool USideWallRunComponent::FindEntryWall(FSideRunWallInfo &OutWall, FName &OutClip, FVector &OutPrompt) const
{
    // 前置条件：角色有效、当前没有其他穿越动作处于激活状态、且角色正位于地面上
    if (!Pawn || UTraversalCoordinatorComponent::ActiveOn(Pawn) != ETraversalAction::None ||
        !Pawn->GetCharacterMovement()->IsMovingOnGround())
        return false;

    // 获取角色胶囊体与缩放半高，据此算出当前脚底坐标与水平面朝方向
    const auto *Capsule = Pawn->GetCapsuleComponent();
    const double Half = Capsule->GetScaledCapsuleHalfHeight();
    const FVector Pos = Pawn->GetActorLocation();
    const FVector Feet = Pos - FVector::UpVector * Half;
    const FVector Facing = Pawn->GetActorForwardVector().GetSafeNormal2D();
    // 判断角色当前是否处于奔跑助跑状态：水平速度平方 > 9（即速率 > 3 cm/s）且玩家当前仍在输入移动加速度
    const bool bRunning = Pawn->GetVelocity().SizeSquared2D() > 9.0 &&
                          !Pawn->GetCharacterMovement()->GetCurrentAcceleration().IsNearlyZero();

    // 初始化候选筛选的最优评分与结果缓存（评分越低越优先）
    double BestScore = TNumericLimits<double>::Max();
    FSideRunWallInfo BestWall;
    FVector BestPrompt = FVector::ZeroVector;
    bool bFound = false;

    // 遍历世界中的全部 Actor（DescribeWall 内部会先快速按 "SideRunWall" 标签过滤）
    for (TActorIterator<AActor> It(GetWorld()); It; ++It)
    {
        FSideRunWallInfo Info;
        // 尝试按当前角色位置与面朝方向解析该墙体
        if (!DescribeWall(*It, Pos, Facing, Info))
            continue;
        // 校验角色朝向与墙体奔跑方向的夹角：点积 < 0.55（夹角大于约 56.6°）则不触发
        if (FVector::DotProduct(Facing, Info.RunDir) < 0.55)
            continue;
        // 校验竖直高度重叠：确保角色脚底上方 30~180cm 的侧墙跑高度带与墙体 [MinZ, MaxZ] 存在交集
        if (Feet.Z + 180.0 < Info.MinZ || Feet.Z + 30.0 > Info.MaxZ)
            continue;

        // 将角色相对墙面近端原点的位移投影到墙面局部坐标系：Along（沿墙纵向）与 Outward（离墙法向）
        const FVector Delta = Pos - Info.FaceOrigin;
        const double Along = FVector::DotProduct(Delta, Info.RunDir);
        const double Outward = FVector::DotProduct(Delta, Info.WallNormal);

        // 允许在墙体前端一定助跑距离之前就触发上墙：奔跑状态放宽到 450cm，站立起步为 280cm
        const double MaxApproach = bRunning ? 450.0 : 280.0;
        // 纵向范围校验：不能离墙头太远（< -MaxApproach），且剩余墙长必须大于 420cm 才够完成上墙与跑动
        if (Along < -MaxApproach || Along > Info.Length - 420.0)
            continue;
        // 横向离墙距离校验：必须在 [25cm, 290cm] 之间（既不能贴死穿墙，也不能离墙过远）
        if (Outward < 25.0 || Outward > 290.0)
            continue;

        // 计算候选评分（越小越佳）：越接近理想离墙半径 141cm、且墙前提前助跑距离越短者越优先
        const double Score = FMath::Abs(Outward - SideRunWallRadius) + FMath::Max(0.0, -Along) * 0.6;
        if (Score < BestScore)
        {
            BestScore = Score;
            BestWall = Info;
            // 计算交互提示 UI 锚点位置：沿墙向前偏移 160cm 并钳制在墙体起止安全边距内，略微浮离墙面 12cm
            const double PromptAlong = FMath::Clamp(Along + 160.0, 90.0, Info.Length - 120.0);
            BestPrompt = Info.FaceOrigin + Info.RunDir * PromptAlong + Info.WallNormal * 12.0;
            // 提示点高度取脚底上方 145cm 并限制在墙体上下边缘内缩 40cm 范围内
            BestPrompt.Z = FMath::Clamp(Feet.Z + 145.0, Info.MinZ + 40.0, Info.MaxZ - 40.0);
            bFound = true;
        }
    }

    // 若未找到任何满足条件的候选侧墙，返回 false
    if (!bFound)
        return false;

    // 根据墙体在左侧（Side < 0）还是右侧、以及角色是助跑中还是原地静止，匹配对应的 4 个入墙片段之一
    const FName Clip = BestWall.Side < 0 ? (bRunning ? TEXT("EntryRunL") : TEXT("EntryIdleL"))
                                         : (bRunning ? TEXT("EntryRunR") : TEXT("EntryIdleR"));
    // 确认组件 Motions 映射表中已配置该动作片段
    if (!GetMotions().Contains(Clip))
        return false;

    // 写入输出结果并返回成功
    OutWall = BestWall;
    OutClip = Clip;
    OutPrompt = BestPrompt;
    return true;
}

// 在墙面奔跑状态（Running）下，扫描对侧相对平行墙面，寻找可腾空切换的目标墙体、目标落点纵向距离与提示锚点
bool USideWallRunComponent::FindSwitchWall(FSideRunWallInfo &OutWall, double &OutLatchAlong, FVector &OutPrompt) const
{
    // 仅在角色有效且正处于墙面奔跑状态时才允许检测切墙
    if (!Pawn || State != ESideWallRunState::Running)
        return false;
    // 查找当前正在播放的墙跑轨迹数据
    const auto *Track = GetMotions().Find(Action);
    if (!Track || Track->Samples.Num() < 2)
        return false;
    // 读取当前采样时钟对应的源动画播放时间 W
    const int32 Idx = FMath::Clamp(FMath::FloorToInt(Clock), 0, Track->Samples.Num() - 1);
    const float AnimTime = Track->Samples[Idx].W;
    // 对齐原版 PBZ 的 ReadyJumpOut 窗口规则：必须等到双脚真正踏上当前墙面（AnimTime >= WallAttachTime）后才允许切墙
    if (AnimTime < Track->WallAttachTime)
        return false;

    // 确定切墙动画片段名：左墙切右墙用 SwitchLToR，右墙切左墙用 SwitchRToL
    const FName SwitchClip = WallSide < 0 ? TEXT("SwitchLToR") : TEXT("SwitchRToL");
    // 确认 Motions 中已配置该切墙片段
    if (!GetMotions().Contains(SwitchClip))
        return false;

    // 读取角色当前位置与脚底世界高度
    const FVector Pos = Pawn->GetActorLocation();
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const double FeetZ = Pos.Z - Half;

    // 初始化最优切墙候选缓存
    double BestScore = TNumericLimits<double>::Max();
    FSideRunWallInfo BestWall;
    double BestLatch = 0.0;
    FVector BestPrompt = FVector::ZeroVector;
    bool bFound = false;

    // 遍历关卡中的所有 Actor 寻找对侧目标墙
    for (TActorIterator<AActor> It(GetWorld()); It; ++It)
    {
        // 排除角色当前正在奔跑的同一面墙
        if (*It == CurrentWall.Actor)
            continue;
        FSideRunWallInfo Info;
        // 以当前墙体前进方向 CurrentWall.RunDir 作为参考方向解析候选墙体
        if (!DescribeWall(*It, Pos, CurrentWall.RunDir, Info))
            continue;
        // 目标墙必须位于角色的另一侧（Side 恰好相反：左墙只能切右墙，右墙只能切左墙）
        if (Info.Side != -WallSide)
            continue;
        // 目标墙的前进切向必须与当前墙大致同向（点积 >= 0.70，夹角 <= 约 45.6°）
        if (FVector::DotProduct(Info.RunDir, CurrentWall.RunDir) < 0.70)
            continue;
        // 校验高度带重叠，确保对侧墙体在当前奔跑高度处有可落脚的墙面
        if (FeetZ + 150.0 < Info.MinZ || FeetZ - 80.0 > Info.MaxZ)
            continue;

        // 将角色当前位置投影到候选对侧墙的局部坐标系
        const FVector Delta = Pos - Info.FaceOrigin;
        const double AlongOnTarget = FVector::DotProduct(Delta, Info.RunDir);
        const double AcrossDist = FVector::DotProduct(Delta, Info.WallNormal);
        // AcrossDist 表示从候选墙面垂直指向当前奔跑者的横跨走廊距离，限制在 [120cm, 680cm] 之间
        if (AcrossDist < 120.0 || AcrossDist > 680.0)
            continue;

        // 计算期望在对侧墙上的挂墙落点纵向坐标：默认向前跃进 470cm，并钳制在墙头后 140cm 至墙尾前 320cm 之间
        const double DesiredLatch = FMath::Clamp(AlongOnTarget + 470.0, 140.0, Info.Length - 320.0);
        // 算出实际的纵向向前飞跃距离，需落在合理动作拉伸范围 [200cm, 960cm] 内
        const double ForwardLeap = DesiredLatch - AlongOnTarget;
        if (ForwardLeap < 200.0 || ForwardLeap > 960.0)
            continue;
        // 若角色沿目标墙方向的投影已经逼近其尾部 360cm 内，说明快跑过头了，不再提供向该墙切换
        if (AlongOnTarget > Info.Length - 360.0)
            continue;

        // 综合评分（越低越优）：前跃距离越接近 480cm、横跨宽度越接近 300cm 的墙体越优先
        const double Score = FMath::Abs(ForwardLeap - 480.0) + FMath::Abs(AcrossDist - 300.0);
        if (Score < BestScore)
        {
            BestScore = Score;
            BestWall = Info;
            BestLatch = DesiredLatch;
            // 将切墙 UI 提示锚点放在目标墙的预期落点处，浮离墙面 15cm
            BestPrompt = Info.FaceOrigin + Info.RunDir * DesiredLatch + Info.WallNormal * 15.0;
            // 提示高度参考起跑地面基准高度上方 155cm，并限制在目标墙安全高度边界内
            BestPrompt.Z = FMath::Clamp(BaseFloorZ + 155.0, Info.MinZ + 40.0, Info.MaxZ - 40.0);
            bFound = true;
        }
    }

    // 若未找到合适的对侧切墙目标，返回 false
    if (!bFound)
        return false;

    // 写入目标墙信息、落点纵向距离与提示位置
    OutWall = BestWall;
    OutLatchAlong = BestLatch;
    OutPrompt = BestPrompt;
    return true;
}

// 对外统一的 UI 交互提示查询入口：根据当前状态自动决定检测“切墙提示”还是“入墙提示”
bool USideWallRunComponent::FindPrompt(FVector &OutAnchor) const
{
    // 若正在墙面上奔跑，查询是否存在可切换的对侧墙体
    if (State == ESideWallRunState::Running)
    {
        FSideRunWallInfo NextWall;
        double LatchAlong = 0.0;
        return FindSwitchWall(NextWall, LatchAlong, OutAnchor);
    }
    // 若当前空闲，查询地面附近是否存在可起跑上墙的侧墙
    if (State == ESideWallRunState::Idle)
    {
        FSideRunWallInfo EntryWall;
        FName Clip;
        return FindEntryWall(EntryWall, Clip, OutAnchor);
    }
    // 正在切墙或跳出过渡期间不显示新提示
    return false;
}

// 将指定名称的动画序列封装为动态蒙太奇并在 DefaultSlot 上播放，同时将播放速率冻结为 0 以便由时钟手动推进
bool USideWallRunComponent::PlayClip(FName Clip, float SourceStartTime, float BlendIn)
{
    // 查找轨迹数据及角色骨骼动画实例
    const auto *Track = GetMotions().Find(Clip);
    auto *Anim = Pawn->GetMesh()->GetAnimInstance();
    // 校验轨迹、源动画、采样点数（至少 2 帧）及动画实例均有效
    if (!Track || !Track->Animation || Track->Samples.Num() < 2 || !Anim)
        return false;
    // 在 "DefaultSlot" 动画插槽上创建并播放动态蒙太奇（混入 BlendIn，混出 0.14s，起始时间 SourceStartTime）
    auto *Next = Anim->PlaySlotAnimationAsDynamicMontage(Track->Animation, TEXT("DefaultSlot"), BlendIn, 0.14f, 1.f, 1,
                                                         -1.f, SourceStartTime);
    if (!Next)
        return false;
    // 禁用自动混出，确保尾帧交由状态机统一衔接或收尾而不会提前跳回常规站立动画
    Next->bEnableAutoBlendOut = false;
    // 将蒙太奇播放速率设为 0（暂停自动播放），后续每帧在 TickComponent 中用 Montage_SetPosition 精确同步
    Anim->Montage_SetPlayRate(Next, 0.f);
    // 记录当前活跃蒙太奇指针、动作名称及该片段起始源动画时间
    Montage = Next;
    Action = Clip;
    StartTime = SourceStartTime;
    return true;
}

// 在有序采样数组中线性查找第一个源动画时间 W >= SourceTime 的采样点下标
int32 USideWallRunComponent::FindSampleIndexByTime(const FSideRunMotion &Track, float SourceTime) const
{
    int32 Best = 0;
    // 从前往后扫描每个采样点（W 分量存储源动画时间秒数）
    for (int32 I = 0; I < Track.Samples.Num(); ++I)
    {
        // 一旦找到首个大于等于目标时间的采样点，记录下标并立即跳出循环
        if (Track.Samples[I].W >= SourceTime)
        {
            Best = I;
            break;
        }
        // 若所有采样点均小于 SourceTime，则最终返回最后一个合法下标
        Best = I;
    }
    return Best;
}

// 控制角色胶囊体在移动扫掠时是否忽略指定墙体 Actor 的碰撞（防止紧贴或斜向切入墙面时被墙体阻挡弹开）
void USideWallRunComponent::SetIgnoredWall(AActor *Wall, bool bIgnore)
{
    // 角色或墙体无效时安全跳过
    if (!Pawn || !IsValid(Wall))
        return;
    // 调用 UE 原生接口设置/取消移动忽略列表中的该墙体
    Pawn->GetCapsuleComponent()->IgnoreActorWhenMoving(Wall, bIgnore);
}

// 启动或无缝接续在指定墙面上的奔跑状态（供地面初次上墙与切墙落地接跑两处复用）
void USideWallRunComponent::StartRunningOnWall(const FSideRunWallInfo &Wall, FName Clip, int32 StartSample,
                                               float BlendIn, double StartOutward, double StartRelZ)
{
    // 取出目标片段数据（FindChecked 假定调用方已确认该键存在于 Motions 中）
    const auto &Track = GetMotions().FindChecked(Clip);
    // 将起始采样下标安全钳制在 [0, Num - 2]，保证后续插值 I 与 I + 1 不越界
    StartSample = FMath::Clamp(StartSample, 0, Track.Samples.Num() - 2);
    // 读取起始采样点数据 S0（X=沿墙位移, Y=离墙距离, Z=相对高度, W=源动画时间）
    const FVector4 &S0 = Track.Samples[StartSample];
    // 从 S0.W 时刻启动对应动态蒙太奇；若播放失败则直接退出整个侧墙跑
    if (!PlayClip(Clip, S0.W, BlendIn))
    {
        Finish();
        return;
    }

    // 记录当前奔跑墙面几何信息、强引用 Actor 指针及左右侧标记
    CurrentWall = Wall;
    CurrentWallActor = Wall.Actor;
    WallSide = Wall.Side;
    // 忽略当前所跑墙体的移动碰撞，避免贴墙奔跑时胶囊体刮擦停顿
    SetIgnoredWall(Wall.Actor, true);
    // 维护忽略墙槽位 A：若换了新墙，则先恢复旧 IgnoredWallA 的碰撞（前提是它未被槽位 B 占用）
    if (IgnoredWallA != Wall.Actor)
    {
        if (IsValid(IgnoredWallA) && IgnoredWallA != IgnoredWallB)
            SetIgnoredWall(IgnoredWallA, false);
        IgnoredWallA = Wall.Actor;
    }

    // 读取角色当前位置并投影得到沿新墙的当前纵向位置 CurAlong
    const FVector Pos = Pawn->GetActorLocation();
    const double CurAlong = FVector::DotProduct(Pos - Wall.FaceOrigin, Wall.RunDir);
    // 计算轨迹样本 X=0 对应的墙面起始原点偏移，使得在起始帧 OriginAlong + S0.X == CurAlong（位置连续无跳变）
    OriginAlong = CurAlong - S0.X;
    // 计算起始瞬间离墙距离偏差与相对高度偏差，后续在 AlignDuration 内按 SmoothStep 平滑衰减为 0
    EntryOutwardOffset = StartOutward - S0.Y;
    EntryHeightOffset = StartRelZ - S0.Z;
    // 记录入墙瞬间的初始偏航角 Yaw，用于平滑旋转至墙面奔跑方向
    InitialYaw = Pawn->GetActorRotation().Yaw;
    // 计算对齐过渡时长：取“上墙贴合时刻 - 起始源动画时间”且不短于 0.12 秒，确保过渡柔和自然
    AlignDuration = FMath::Max(0.12f, Track.WallAttachTime - S0.W);
    // 将 120Hz 浮点采样时钟初始化到起始采样下标
    Clock = static_cast<float>(StartSample);
    // 切换状态机进入 Running
    State = ESideWallRunState::Running;
}

// 启动从当前墙面腾空跃向对侧目标墙面 NextWall 的切墙阶段
void USideWallRunComponent::StartSwitch(const FSideRunWallInfo &NextWall, double LatchAlong)
{
    // 按当前所跑墙的左右侧选择左切右或右切左动画片段
    const FName Clip = WallSide < 0 ? TEXT("SwitchLToR") : TEXT("SwitchRToL");
    const auto *Track = GetMotions().Find(Clip);
    if (!Track || Track->Samples.Num() < 2)
        return;
    // 以 0.08s 快速混入播放切墙动态蒙太奇
    if (!PlayClip(Clip, Track->Samples[0].W, 0.08f))
        return;

    // 获取胶囊体半高，记录切墙起点世界坐标与初始偏航角
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    SwitchStartPos = Pawn->GetActorLocation();
    InitialYaw = Pawn->GetActorRotation().Yaw;

    // 计算对侧目标墙上的理想挂墙落点：
    //   先沿目标墙切向走 LatchAlong 找到墙面对应点 FaceLatch，再沿墙面外法线推出 55cm（使角色双脚刚好贴平墙面），
    //   高度设为起跑基准地面上方 Half + 114cm 的标准墙跑高度
    const FVector FaceLatch = NextWall.FaceOrigin + NextWall.RunDir * LatchAlong;
    SwitchTargetPos = FaceLatch + NextWall.WallNormal * 55.0;
    SwitchTargetPos.Z = BaseFloorZ + Half + 114.0;

    // 缓存待接管的目标墙信息与预期纵向落点
    PendingWall = NextWall;
    PendingLatchAlong = LatchAlong;
    // 提前将对侧目标墙加入移动忽略列表并记录于槽位 B，防止靠近目标墙时被提前顶开
    SetIgnoredWall(NextWall.Actor, true);
    IgnoredWallB = NextWall.Actor;
    // 重置采样时钟并切入 Switching 状态
    Clock = 0.f;
    State = ESideWallRunState::Switching;
}

// 启动蹬墙跳出阶段：播放跳出动画，并在前方/外侧网格采样地面射线以寻找最佳落地平台
void USideWallRunComponent::StartJumpOut()
{
    // 根据当前墙在左侧还是右侧选择对应的跳出动画片段
    const FName Clip = WallSide < 0 ? TEXT("JumpOutL") : TEXT("JumpOutR");
    const auto *Track = GetMotions().Find(Clip);
    // 若缺少跳出片段数据则直接结束侧墙跑恢复常规下落
    if (!Track || Track->Samples.Num() < 2)
    {
        Finish();
        return;
    }
    // 以 0.08s 混入播放跳出蒙太奇；失败则直接收尾
    if (!PlayClip(Clip, Track->Samples[0].W, 0.08f))
    {
        Finish();
        return;
    }

    // 记录起跳瞬间的胶囊体半高、世界位置与初始朝向
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    JumpStartPos = Pawn->GetActorLocation();
    InitialYaw = Pawn->GetActorRotation().Yaw;

    // 在前方与离墙外侧区域探测可落地平台（复现原版 PBZ SkewWarpPlus 的 JumpOut 落点吸附逻辑）：
    // 若未显式配置 TouchdownTime，则回退使用默认触地时刻 3.50 秒
    const int32 TouchIdx = FindSampleIndexByTime(*Track, Track->TouchdownTime > 0 ? Track->TouchdownTime : 3.50f);
    // 取出首帧样本 S0 与触地帧样本 ST，计算动画原始录制的前向与外侧净位移
    const FVector4 &S0 = Track->Samples[0];
    const FVector4 &ST = Track->Samples[TouchIdx];
    const double DefaultFwd = ST.X - S0.X;
    const double DefaultOut = ST.Y - S0.Y;

    // 构造射线查询参数：使用简单碰撞，忽略角色自身以及刚刚蹬离的当前墙体
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SideWallRunJumpOut), false, Pawn);
    Query.AddIgnoredActor(CurrentWall.Actor);

    // 初始化落点搜索结果与最短 2D 距离平方（用于挑选最接近理想默认落点的真实平台表面）
    bHasLandingTarget = false;
    double BestDistSq = TNumericLimits<double>::Max();
    // 按动画原始净位移算出无障碍时的理想落地水平位置 IdealLand
    const FVector IdealLand = JumpStartPos + CurrentWall.RunDir * DefaultFwd + CurrentWall.WallNormal * DefaultOut;

    // 在理想落点附近沿前向（5 档偏移）× 外侧（4 档偏移）共 20 个网格点发射竖直向下的地面探测射线
    for (double FwdOff : {0.0, -100.0, 100.0, -180.0, 180.0})
    {
        for (double OutOff : {0.0, -60.0, 60.0, -120.0})
        {
            // 计算当前探测网格点的水平坐标 ProbeXY
            const FVector ProbeXY =
                JumpStartPos + CurrentWall.RunDir * (DefaultFwd + FwdOff) + CurrentWall.WallNormal * (DefaultOut + OutOff);
            // 射线从起跑基准面上方 220cm 垂直向下打到基准面下方 260cm，覆盖高台与低台落差
            const FVector TraceStart(ProbeXY.X, ProbeXY.Y, BaseFloorZ + 220.0);
            const FVector TraceEnd(ProbeXY.X, ProbeXY.Y, BaseFloorZ - 260.0);
            FHitResult Hit;
            // 命中可见表面、非起始穿透且表面法线 Z > 0.75（坡度小于约 41°，可视为平稳落脚面）才采纳
            if (GetWorld()->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility, Query) &&
                !Hit.bStartPenetrating && Hit.ImpactNormal.Z > 0.75f)
            {
                // 计算该候选平台对应的角色胶囊体中心坐标（命中点抬高半高 + 2cm 安全余量）
                const FVector Candidate(Hit.ImpactPoint.X, Hit.ImpactPoint.Y, Hit.ImpactPoint.Z + Half + 2.0);
                // 按到 IdealLand 的 2D 平面距离平方择优，尽量减少对原动画跳出距离的拉伸失真
                const double D2 = FVector::DistSquared2D(Candidate, IdealLand);
                if (D2 < BestDistSq)
                {
                    BestDistSq = D2;
                    JumpTouchdownPos = Candidate;
                    bHasLandingTarget = true;
                }
            }
        }
    }

    // 如果周围 20 个探测点均未命中可行走平台（例如跳向深渊或平台超出探测范围），则回退至基准地面高度的默认落点
    if (!bHasLandingTarget)
    {
        JumpTouchdownPos = IdealLand;
        JumpTouchdownPos.Z = BaseFloorZ + Half + 2.0;
    }

    // 重置采样时钟并切入 JumpOut 状态
    Clock = 0.f;
    State = ESideWallRunState::JumpOut;
}

// 响应交互按键：奔跑中尝试切向对侧墙，地面空闲时尝试助跑上墙
bool USideWallRunComponent::TryInteract()
{
    if (State == ESideWallRunState::Running)
        return StartTraversal();
    return RequestTraversal();
}

bool USideWallRunComponent::StartTraversal()
{
    if (!Pawn)
        return false;

    // 分支一：当前已经在侧墙奔跑，按下交互键时尝试向对侧墙面腾空切换
    if (State == ESideWallRunState::Running)
    {
        FSideRunWallInfo NextWall;
        double LatchAlong = 0.0;
        FVector Prompt;
        // 若未找到合格的对侧墙则返回 false
        if (!FindSwitchWall(NextWall, LatchAlong, Prompt))
            return false;
        // 启动切墙动作
        StartSwitch(NextWall, LatchAlong);
        return true;
    }

    // 若正处于 Switching 或 JumpOut 过渡阶段，忽略重复交互输入
    if (State != ESideWallRunState::Idle)
        return false;

    // 分支二：当前空闲，尝试搜索附近的入墙目标墙体
    FSideRunWallInfo EntryWall;
    FName Clip;
    FVector Prompt;
    if (!FindEntryWall(EntryWall, Clip, Prompt))
        return false;

    // 取出匹配到的入墙动画轨迹数据，并记录起跑瞬间的脚底基准高度 BaseFloorZ
    const auto &Track = GetMotions().FindChecked(Clip);
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const FVector Pos = Pawn->GetActorLocation();
    BaseFloorZ = Pos.Z - Half;

    // 计算角色当前相对墙面近端原点的沿墙距离 CurAlong 与离墙距离 CurOutward
    const FVector Delta = Pos - EntryWall.FaceOrigin;
    const double CurAlong = FVector::DotProduct(Delta, EntryWall.RunDir);
    const double CurOutward = FVector::DotProduct(Delta, EntryWall.WallNormal);

    // 裁剪多余的平地助跑前摇帧，使双脚恰好在墙体起端附近干净踏上墙面（模拟原版 PBZ 的 PoseSearch 入墙剪裁行为）：
    // 先查出动画中双脚贴墙的采样下标 AttachIdx 及该时刻累计前向位移 AttachFwd
    const int32 AttachIdx = FindSampleIndexByTime(Track, Track.WallAttachTime);
    const double AttachFwd = Track.Samples[AttachIdx].X;
    // 根据角色离墙头的实际距离算出期望保留的助跑长度（至少保留 160cm，若在墙前则覆盖至墙头内 110cm 处）
    const double DesiredApproach = FMath::Max(160.0, -CurAlong + 110.0);
    int32 First = 0;
    // 不断前移起始采样点 First，只要距离贴墙仍保留至少 0.25s 缓冲且剩余助跑距离仍大于 DesiredApproach 就继续裁剪
    while (First + 1 < AttachIdx && Track.Samples[First + 1].W < Track.WallAttachTime - 0.25f &&
           (AttachFwd - Track.Samples[First + 1].X) > DesiredApproach)
    {
        ++First;
    }

    // 接管角色控制权：立刻清除当前速度与加速度并禁用默认角色移动组件
    Pawn->GetCharacterMovement()->StopMovementImmediately();
    Pawn->GetCharacterMovement()->DisableMovement();
    // 开启本组件 Tick 开始逐帧驱动侧墙跑
    SetComponentTickEnabled(true);
    // 从裁剪后的 First 采样点正式开始沿 EntryWall 奔跑（初始相对高度偏移为 0）
    StartRunningOnWall(EntryWall, Clip, First, 0.09f, CurOutward, 0.0);
    // 返回最终是否成功进入激活状态
    return Active();
}

// 主动触发蹬墙跳出接口（例如玩家在侧墙跑途中按下跳跃键）
bool USideWallRunComponent::TryJumpOut()
{
    // 仅在墙面奔跑状态（Running）下允许主动跳出
    if (State != ESideWallRunState::Running)
        return false;
    // 校验当前播放轨迹有效
    const auto *Track = GetMotions().Find(Action);
    if (!Track || Track->Samples.Num() < 2)
        return false;
    // 检查当前源动画时间是否已到达双脚踏墙时刻 WallAttachTime（未真正上墙前不允许立刻蹬墙跳出）
    const int32 Idx = FMath::Clamp(FMath::FloorToInt(Clock), 0, Track->Samples.Num() - 1);
    if (Track->Samples[Idx].W < Track->WallAttachTime)
        return false;
    // 启动蹬墙跳出流程
    StartJumpOut();
    return true;
}

// 每帧主循环：推进 120Hz 轨迹采样时钟、同步蒙太奇播放时间，并依据当前状态（Running/Switching/JumpOut）更新角色位姿
void USideWallRunComponent::TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick)
{
    // 调用父类 TickComponent
    Super::TickComponent(Delta, Type, Tick);
    // 安全获取动画实例；若角色失效或当前蒙太奇已被外部打断结束，则立刻收尾退出
    auto *Anim = Pawn ? Pawn->GetMesh()->GetAnimInstance() : nullptr;
    if (!Pawn || !Anim || !Anim->Montage_IsActive(Montage))
    {
        Finish();
        return;
    }

    // 查找当前动作键对应的采样轨迹，无效则退出
    const auto *Track = GetMotions().Find(Action);
    if (!Track || Track->Samples.Num() < 2)
    {
        Finish();
        return;
    }

    // 轨迹数据按 120Hz（每秒 120 个采样点）离线采样，因此每帧将浮点时钟推进 Delta * 120，上限钳制到尾帧下标
    Clock = FMath::Min(Clock + Delta * 120.f, float(Track->Samples.Num() - 1));
    // 取整得到左采样点索引 I（上限为 Num - 2 确保 I + 1 不越界）
    const int32 I = FMath::Min(FMath::FloorToInt(Clock), Track->Samples.Num() - 2);
    // 在相邻两帧采样数据之间按小数部分（Clock - I）进行四维线性插值，得到平滑的当前帧采样向量 Sample
    const FVector4 Sample = FMath::Lerp(Track->Samples[I], Track->Samples[I + 1], Clock - I);
    // 将动态蒙太奇的播放头精确同步到插值后的源动画时间 Sample.W
    Anim->Montage_SetPosition(Montage, Sample.W);

    // 预读取胶囊体半高与角色当前位置、偏航角
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    FVector Position = Pawn->GetActorLocation();
    float Yaw = Pawn->GetActorRotation().Yaw;

    // ========================================================================
    // 状态 1：Running —— 沿当前侧墙表面奔跑
    // ========================================================================
    if (State == ESideWallRunState::Running)
    {
        // 计算从起跑时刻到完全贴合墙面轨道的归一化对齐进度 [0, 1]（防止 AlignDuration 过小导致除零）
        const float Align =
            FMath::Clamp(float(Sample.W - StartTime) / FMath::Max(0.05f, AlignDuration), 0.f, 1.f);
        // 使用 SmoothStep（三次平滑 S 曲线）柔化入墙收敛过程，消除瞬移感
        const float SmoothAlign = FMath::SmoothStep(0.f, 1.f, Align);
        // 沿墙纵向位移 = 起始原点偏移 + 当前采样累计前进位移
        const double Along = OriginAlong + Sample.X;
        // 离墙法向距离 = 采样理想离墙距离 + 随 SmoothAlign 逐渐归零的初始离墙误差
        const double Outward = Sample.Y + EntryOutwardOffset * (1.0 - SmoothAlign);
        // 相对起跑地面的竖直高度 = 采样高度 + 随 SmoothAlign 逐渐归零的初始高度误差
        const double RelZ = Sample.Z + EntryHeightOffset * (1.0 - SmoothAlign);

        // 在当前墙面局部坐标系（FaceOrigin, RunDir, WallNormal）中合成角色世界位置
        Position = CurrentWall.FaceOrigin + CurrentWall.RunDir * Along + CurrentWall.WallNormal * Outward;
        // 设置角色胶囊体中心的绝对世界高度（地面基准 + 半高 + 相对抬升高度）
        Position.Z = BaseFloorZ + Half + RelZ;
        // 将角色朝向按最短角度差从 InitialYaw 平滑旋转对齐至沿墙奔跑方向 RunDir
        const float TargetYaw = CurrentWall.RunDir.Rotation().Yaw;
        Yaw = InitialYaw + FMath::FindDeltaAngleDegrees(InitialYaw, TargetYaw) * SmoothAlign;

        // 更新角色位姿（关闭扫掠 bSweep=false，因为墙跑轨道已由精确几何与忽略列表约束，避免贴墙微碰造成抖动）
        Pawn->SetActorLocationAndRotation(Position, FRotator(0.f, Yaw, 0.f), false);

        // 自动跳出触发检测：当已过贴墙时刻 WallAttachTime 后，满足以下任一条件即自动衔接 PBZ JumpOut：
        //   1) 距离当前墙体末端不足 210cm
        //   2) 源动画已达到预设脱离墙面时间 WallDetachTime
        //   3) 采样时钟已到达动画尾帧
        if (Sample.W >= Track->WallAttachTime &&
            (Along >= CurrentWall.Length - 210.0 || Sample.W >= Track->WallDetachTime ||
             Clock >= Track->Samples.Num() - 1))
        {
            StartJumpOut();
            return;
        }
    }
    // ========================================================================
    // 状态 2：Switching —— 在两面相对侧墙之间腾空跃迁切换
    // ========================================================================
    else if (State == ESideWallRunState::Switching)
    {
        // 读取切墙动作的首帧与尾帧样本，算出原始动画的前向总跨度与横向总跨度（加下限保护防止除零）
        const FVector4 &S0 = Track->Samples[0];
        const FVector4 &S1 = Track->Samples.Last();
        const double FwdSpan = FMath::Max(1.0, double(S1.X - S0.X));
        const double LatSpan = FMath::Abs(double(S1.Y - S0.Y)) > 1.0 ? double(S1.Y - S0.Y) : 1.0;

        // 分别提取动画原始前向进度 uFwd 与横向跨越进度 uLat（二者解耦，完整保留原动画的变速节奏曲线）
        const double uFwd = FMath::Clamp(double(Sample.X - S0.X) / FwdSpan, 0.0, 1.0);
        const double uLat = FMath::Clamp(double(Sample.Y - S0.Y) / LatSpan, 0.0, 1.0);
        // 提取原动画中纯抛物线跳跃弧高残差 ArcZ（即扣除首尾线性高度连线后的额外腾空拱高）
        const double ArcZ = double(Sample.Z) - FMath::Lerp(double(S0.Z), double(S1.Z), uFwd);

        // 将起止总位移向量 TotalDelta 分解到目标墙前进方向 FwdDir 与垂直横向 AcrossDir 两个正交轴上
        const FVector FwdDir = PendingWall.RunDir;
        const FVector AcrossDir = RightOf2D(FwdDir);
        const FVector TotalDelta = SwitchTargetPos - SwitchStartPos;
        const double TotalFwd = FVector::DotProduct(TotalDelta, FwdDir);
        const double TotalAcross = FVector::DotProduct(TotalDelta, AcrossDir);

        // 按原动画的 (uFwd, uLat) 进度分别扭曲拉伸前向与横跨位移，使角色精准落到对侧墙目标点 SwitchTargetPos
        Position = SwitchStartPos + FwdDir * (TotalFwd * uFwd) + AcrossDir * (TotalAcross * uLat);
        // 竖直高度 = 起止高度线性插值 + 原动画腾空抛物线拱高 ArcZ
        Position.Z = FMath::Lerp(SwitchStartPos.Z, SwitchTargetPos.Z, uFwd) + ArcZ;
        // 随前向进度 uFwd 平滑将朝向过渡到对侧墙前进方向
        const float TargetYaw = PendingWall.RunDir.Rotation().Yaw;
        Yaw = InitialYaw + FMath::FindDeltaAngleDegrees(InitialYaw, TargetYaw) * float(uFwd);

        // 应用本帧切墙位置与朝向
        Pawn->SetActorLocationAndRotation(Position, FRotator(0.f, Yaw, 0.f), false);

        // 当切墙动画播放至尾帧时，无缝衔接到对侧目标墙继续侧墙奔跑！
        if (Clock >= Track->Samples.Num() - 1)
        {
            // 按目标墙的左右侧挑选对应的基础侧墙跑动画（EntryIdleL / EntryIdleR）
            const FName NextClip = PendingWall.Side < 0 ? TEXT("EntryIdleL") : TEXT("EntryIdleR");
            if (const auto *NextTrack = GetMotions().Find(NextClip))
            {
                // 直接从 1.15 秒（已经处于墙面稳态奔跑的中段姿态）切入，跳过地面起跳前摇
                const int32 ContIdx = FindSampleIndexByTime(*NextTrack, 1.15f);
                // 读取当前时刻相对新墙的实际离墙距离与相对高度，交由 StartRunningOnWall 平滑消除微小误差
                const double StartOut =
                    FVector::DotProduct(Position - PendingWall.FaceOrigin, PendingWall.WallNormal);
                const double StartRelZ = Position.Z - (BaseFloorZ + Half);
                // 以 0.10s 短混入时间无缝转入目标墙的 Running 状态
                StartRunningOnWall(PendingWall, NextClip, ContIdx, 0.10f, StartOut, StartRelZ);
            }
            else
            {
                // 若缺少对应接续奔跑片段，则安全退出结束动作
                Finish();
            }
            return;
        }
    }
    // ========================================================================
    // 状态 3：JumpOut —— 蹬墙跳出空中弧线 + 落地后翻滚/滑步收尾
    // ========================================================================
    else if (State == ESideWallRunState::JumpOut)
    {
        // 读取起跳首帧样本 S0 与触地瞬间样本 ST（用于将动作拆分为“空中段”与“着陆收尾段”）
        const FVector4 &S0 = Track->Samples[0];
        const int32 TouchIdx = FindSampleIndexByTime(*Track, Track->TouchdownTime > 0 ? Track->TouchdownTime : 3.50f);
        const FVector4 &ST = Track->Samples[TouchIdx];

        if (Sample.W <= ST.W)
        {
            // 子阶段 A（触地前）：将空中蹬墙跳出抛物线平滑运动扭曲（Warp）到射线探测出的目标落点 JumpTouchdownPos
            const double FwdSpan = FMath::Max(1.0, double(ST.X - S0.X));
            const double OutSpan = FMath::Abs(double(ST.Y - S0.Y)) > 1.0 ? double(ST.Y - S0.Y) : 1.0;
            // 计算当前帧在空中段内的前向归一化进度 uFwd 与外弹归一化进度 uOut
            const double uFwd = FMath::Clamp(double(Sample.X - S0.X) / FwdSpan, 0.0, 1.0);
            const double uOut = FMath::Clamp(double(Sample.Y - S0.Y) / OutSpan, 0.0, 1.0);
            // 提取空中段额外的抛物线拱高 ArcZ，保留自然腾空曲线
            const double ArcZ = double(Sample.Z) - FMath::Lerp(double(S0.Z), double(ST.Z), uFwd);

            // 将起跳点到落点的总位移分解至沿墙前向与离墙外法向
            const FVector TotalDelta = JumpTouchdownPos - JumpStartPos;
            const double TotalFwd = FVector::DotProduct(TotalDelta, CurrentWall.RunDir);
            const double TotalOut = FVector::DotProduct(TotalDelta, CurrentWall.WallNormal);

            // 合成运动扭曲后的空中世界坐标与高度
            Position = JumpStartPos + CurrentWall.RunDir * (TotalFwd * uFwd) +
                       CurrentWall.WallNormal * (TotalOut * uOut);
            Position.Z = FMath::Lerp(JumpStartPos.Z, JumpTouchdownPos.Z, uFwd) + ArcZ;
        }
        else
        {
            // 子阶段 B（触地后）：不再扭曲拉伸，沿落点平台按原动画 1:1 增量播放落地翻滚/收步缓冲位移
            const double PostFwd = double(Sample.X - ST.X);
            const double PostOut = double(Sample.Y - ST.Y);
            Position = JumpTouchdownPos + CurrentWall.RunDir * PostFwd + CurrentWall.WallNormal * PostOut;
            // 仅叠加非负高度差，防止收尾动画骨骼微沉导致胶囊体穿透地面
            Position.Z = JumpTouchdownPos.Z + FMath::Max(0.0, double(Sample.Z - ST.Z));
        }

        // 跳出与落地收尾期间保持朝向与原墙奔跑方向一致
        const float TargetYaw = CurrentWall.RunDir.Rotation().Yaw;
        Yaw = TargetYaw;
        FHitResult Hit;
        // 空中段关闭扫掠确保精确按弧线飞抵落点，触地后（Sample.W > ST.W）开启扫掠以防落地翻滚穿墙或穿障
        Pawn->SetActorLocationAndRotation(Position, FRotator(0.f, Yaw, 0.f), Sample.W > ST.W, &Hit);

        // 落地提前打断（Early Cancel）检查：触地之后到达 CancelTime 且玩家有移动输入时，立刻退出收尾恢复自由控制
        if (Sample.W > ST.W && Track->CancelTime >= 0.f && Sample.W >= Track->CancelTime &&
            UTraversalCoordinatorComponent::HasMoveInput(Pawn))
        {
            Finish();
            return;
        }
        // 当整个跳出动作播放至采样尾帧时，正常结束侧墙跑
        if (Clock >= Track->Samples.Num() - 1)
        {
            Finish();
            return;
        }
    }
}

// 结束侧墙跑并彻底清理全部运行时状态、碰撞忽略、动画蒙太奇及组件 Tick
void USideWallRunComponent::Finish()
{
    // 取消对所有曾参与侧墙跑/切墙墙体的移动碰撞忽略，恢复正常物理碰撞阻挡
    SetIgnoredWall(IgnoredWallA, false);
    SetIgnoredWall(IgnoredWallB, false);
    SetIgnoredWall(CurrentWallActor, false);
    // 清空墙体 Actor 缓存指针与墙面几何信息结构体
    IgnoredWallA = nullptr;
    IgnoredWallB = nullptr;
    CurrentWallActor = nullptr;
    CurrentWall = FSideRunWallInfo();
    PendingWall = FSideRunWallInfo();

    // 若角色仍有效，平滑淡出动态蒙太奇并将移动模式恢复为 Falling（贴地时引擎下帧会自动转为 Walking）
    if (Pawn)
    {
        if (auto *Anim = Pawn->GetMesh()->GetAnimInstance())
            Anim->Montage_Stop(0.15f, Montage);
        Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    }
    // 重置蒙太奇指针、动作名、墙侧标志、状态机枚举，并关闭组件 Tick 回到空闲低功耗状态
    Montage = nullptr;
    Action = NAME_None;
    WallSide = 0;
    State = ESideWallRunState::Idle;
    SetComponentTickEnabled(false);
    CompleteTraversal();
}
