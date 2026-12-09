// ============================================================================
// 文件说明：GapTraversalComponent.cpp
// 功能概述：实现“沟壑/间隙绳索跨越（Gap Traversal）”组件的完整运行时逻辑。
//          包括组件 Tick 依赖编排、场景跨越点筛选与落点安全探测、三阶段动态蒙太奇
//          无缝串联、基于接触点的运动扭曲（Motion Warping）位置计算，以及锁链伸展/收回控制。
// ============================================================================

// 引入对应的类声明头文件（UE 规范要求 .cpp 第一行必须包含自身对应的 .h）
#include "Traversal/Gap/GapTraversalComponent.h"
// 引入动作配置数据资产定义（获取三阶段采样片段、ContactRoot 与锁链时序节点）
#include "Traversal/Gap/GapMotionProfile.h"
// 引入锁链视觉渲染组件定义
#include "Traversal/Gap/GapTetherComponent.h"
// 引入场景跨越点 Actor 定义（查询 EntryArea、LandArea、GrabPoint）
#include "Traversal/Gap/GapTraversalPoint.h"
// 引入穿越协调器组件（用于查询是否已有其他穿越动作激活，以及检测玩家是否有移动打断输入）
#include "Core/TraversalCoordinatorComponent.h"
// 引入动画实例类（用于播放动态蒙太奇、手动设置蒙太奇时间与停止蒙太奇）
#include "Animation/AnimInstance.h"
// 引入动画蒙太奇类
#include "Animation/AnimMontage.h"
// 引入动画序列类
#include "Animation/AnimSequence.h"
// 引入盒体组件类（读取 LandArea 盒体半高以确定落点地面射线探测范围）
#include "Components/BoxComponent.h"
// 引入胶囊体组件类（读取角色胶囊体半高与碰撞形状以做落点空间防穿模检测）
#include "Components/CapsuleComponent.h"
// 引入骨骼网格体组件类（用于设置 Tick 依赖并获取 AnimInstance）
#include "Components/SkeletalMeshComponent.h"
// 引入世界对象 UWorld（用于发射射线检测与胶囊体重叠测试）
#include "Engine/World.h"
// 引入关卡 Actor 迭代器 TActorIterator（用于遍历世界中的 AGapTraversalPoint）
#include "EngineUtils.h"
// 引入角色基类 ACharacter
#include "GameFramework/Character.h"
// 引入角色移动组件（用于查询地面状态、禁用/恢复移动以及判断斜坡是否可行走）
#include "GameFramework/CharacterMovementComponent.h"

// 构造函数：允许组件 Tick，但默认关闭，仅在执行沟壑跨越期间才启用
UGapTraversalComponent::UGapTraversalComponent()
{
    // 声明本组件支持逐帧 Tick
    PrimaryComponentTick.bCanEverTick = true;
    // 默认关闭 Tick 以节省空闲状态下的 CPU 性能
    PrimaryComponentTick.bStartWithTickEnabled = false;
}

// 游戏开始生命周期：缓存角色指针、搭建精确的 Tick 执行顺序链并生成锁链组件
void UGapTraversalComponent::BeginPlay()
{
    // 调用父类 UActorComponent::BeginPlay
    Super::BeginPlay();
    // 将所属 Actor 转为 ACharacter；若挂载在非角色对象上则安全返回
    Pawn = Cast<ACharacter>(GetOwner());
    if (!Pawn)
        return;
    // 建立严格的单帧更新先后链条：CharacterMovement -> 本组件 -> SkeletalMesh -> Tether
    // 1) 让本组件在角色移动组件之后 Tick，确保本组件写入的位置不会被移动组件覆盖
    AddTickPrerequisiteComponent(Pawn->GetCharacterMovement());
    // 2) 让角色骨骼网格体在本组件之后 Tick，确保骨骼在当帧立即按本组件刚设置的蒙太奇时间点解算姿态
    Pawn->GetMesh()->AddTickPrerequisiteComponent(this);
    // 3) 运行时动态创建锁链视觉组件并挂载在角色对象下（作为 Outer）
    Tether = NewObject<UGapTetherComponent>(Pawn);
    // 向世界注册该动态创建的组件，使其能够参与渲染与 Tick
    Tether->RegisterComponent();
    // 4) 让锁链组件在骨骼网格体之后 Tick，从而 GetSocketLocation 读取到当帧最新手部位置，消除一帧拖影
    Tether->AddTickPrerequisiteComponent(Pawn->GetMesh());
}

// 生命周期结束：强制收尾当前跨越状态并销毁运行时创建的锁链组件
void UGapTraversalComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    // 若当前仍处于跨越中，则立刻恢复角色状态并清理蒙太奇
    Finish();
    // 销毁在 BeginPlay 中动态创建的锁链组件，避免残留
    if (IsValid(Tether))
        Tether->DestroyComponent();
    // 调用父类结束逻辑
    Super::EndPlay(Reason);
}

// 筛选当前最适合触发的沟壑跨越点，并计算精确的落点胶囊体中心坐标 LandingCenter
AGapTraversalPoint *UGapTraversalComponent::FindInteraction(FVector &LandingCenter) const
{
    // 前置资格检查：角色有效、Profile 已配置且就绪、角色正站在地面上、且没有其他穿越动作正在运行
    if (!Pawn || !Profile || !Profile->Ready() || !Pawn->GetCharacterMovement()->IsMovingOnGround() ||
        UTraversalCoordinatorComponent::ActiveOn(Pawn) != ETraversalAction::None)
        return nullptr;

    // 获取角色胶囊体组件及其缩放后的半高（胶囊体中心到脚底的竖直距离）
    const auto *Capsule = Pawn->GetCapsuleComponent();
    const double Half = Capsule->GetScaledCapsuleHalfHeight();
    // 计算角色当前双脚着地点的世界坐标
    const FVector Feet = Pawn->GetActorLocation() - FVector::UpVector * Half;
    // 配置碰撞查询参数：命名统计标签为 GapEntry、使用简单碰撞（false）、忽略角色自身（Pawn）
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(GapEntry), false, Pawn);
    // 初始化最优候选跨越点及其评分（评分越小越优先）
    AGapTraversalPoint *Best = nullptr;
    double BestScore = TNumericLimits<double>::Max();
    // 遍历当前关卡中摆放的所有 AGapTraversalPoint 实例
    for (TActorIterator<AGapTraversalPoint> It(GetWorld()); It; ++It)
    {
        // 解引用迭代器拿到当前候选跨越点
        auto *Candidate = *It;
        // 若候选对象无效，或角色脚底未进入其起跳入口盒体 EntryArea，则跳过
        if (!IsValid(Candidate) || !Candidate->ContainsFeet(Feet))
            continue;
        // 读取抓钩锚点世界坐标与对岸落地区中心世界坐标
        const FVector Anchor = Candidate->GrabPoint->GetComponentLocation();
        const FVector Center = Candidate->LandArea->GetComponentLocation();
        // 计算角色水平朝向与“脚底指向落地区中心”2D 方向的点积（cosθ，越接近 1 表示正对落点）
        const double Facing = FVector::DotProduct((Center - Feet).GetSafeNormal2D(), Pawn->GetActorForwardVector());
        // 综合过滤条件：
        //   1) Facing < 0.55：角色面朝方向与目标方向夹角大于约 56.6°，不算正对
        //   2) DistSquared2D > 2500^2：到抓钩锚点的水平距离超过 25 米（2500cm）
        //   3) LineTraceTestByChannel 返回 true：从角色眼睛视角位置到锚点之间存在视线遮挡物
        if (Facing < .55 || FVector::DistSquared2D(Feet, Anchor) > FMath::Square(2500.) ||
            GetWorld()->LineTraceTestByChannel(Pawn->GetPawnViewLocation(), Anchor, ECC_Visibility, Query))
            continue;

        // 构造落地区域垂直射线探测的上下半高偏移向量
        const FVector Up = FVector::UpVector * Candidate->LandArea->GetScaledBoxExtent().Z;
        // 存放地面射线命中结果
        FHitResult Floor;
        // 在 LandArea 盒体内自顶向下沿 ECC_Pawn 通道发射射线探测真实落脚地面，并校验该坡面可行走（IsWalkable）
        if (!GetWorld()->LineTraceSingleByChannel(Floor, Center + Up, Center - Up, ECC_Pawn, Query) ||
            !Pawn->GetCharacterMovement()->IsWalkable(Floor))
            continue;
        // 计算角色落地时的目标胶囊体中心：在地面命中点上方抬高胶囊体半高 + 2cm 安全余量防止嵌地
        const FVector Destination = Floor.ImpactPoint + FVector::UpVector * (Half + 2.);
        // 用角色胶囊体形状在目标位置做一次重叠阻挡检测，确保落地空间没有墙壁或障碍物卡死角色
        if (GetWorld()->OverlapBlockingTestByChannel(Destination, FQuat::Identity, ECC_Pawn,
                                                     Capsule->GetCollisionShape(), Query))
            continue;
        // 计算综合候选评分（越低越优）：朝向偏差权重 500 + 脚底到跨越点起跳原点的水平距离
        const double Score = (1. - Facing) * 500. + FVector::Dist2D(Feet, Candidate->GetActorLocation());
        // 若优于当前最佳候选，则更新最优跨越点与输出的目标落点中心
        if (Score < BestScore)
        {
            BestScore = Score;
            Best = Candidate;
            LandingCenter = Destination;
        }
    }
    // 返回最终选中的最佳跨越点（若未找到则为 nullptr）
    return Best;
}

// 辅助映射函数：根据当前跨越阶段返回数据资产中对应的动作片段引用
const FGapMotionClip &UGapTraversalComponent::Clip(EGapPhase InPhase) const
{
    // 断言保护：绝不应在 Idle 状态下查询动作片段
    check(InPhase != EGapPhase::Idle);
    // Start 阶段返回起跳片段
    if (InPhase == EGapPhase::Start)
        return Profile->Start;
    // Flight 阶段返回飞行片段，否则（即 Landing 阶段）返回落地片段
    return InPhase == EGapPhase::Flight ? Profile->Flight : Profile->Landing;
}

// 切换并播放指定阶段的动态蒙太奇，将其自动播放速率置 0 交由 Tick 精确控制采样帧时间
bool UGapTraversalComponent::Play(EGapPhase Next)
{
    // 获取角色骨骼网格体的动画实例
    auto *Anim = Pawn->GetMesh()->GetAnimInstance();
    // 查找目标阶段对应的轨迹片段
    const auto &Track = Clip(Next);
    // 校验动画实例和片段数据均有效
    if (!Anim || !Track.Ready())
        return false;
    // 在 "DefaultSlot" 动画插槽上以动态蒙太奇形式播放该动画序列：
    //   - 混入时间：起跳阶段用 0.10s 平滑切入，空中阶段间衔接用更紧凑的 0.05s
    //   - 混出时间：0.13s；起始播放位置：该片段首采样点记录的 SourceTime
    auto *NewMontage = Anim->PlaySlotAnimationAsDynamicMontage(Track.Animation, TEXT("DefaultSlot"),
        Next == EGapPhase::Start ? .10f : .05f, .13f, 1.f, 1, -1.f, Track.Samples[0].SourceTime);
    // 若动态蒙太奇创建/播放失败则返回 false
    if (!NewMontage)
        return false;
    // 关闭自动混出，避免动画播放至尾帧时自行退出导致姿态瞬间弹回 Locomotion
    NewMontage->bEnableAutoBlendOut = false;
    // 将蒙太奇自动播放速率设为 0（冻结），完全由本组件 TickComponent 用 Montage_SetPosition 逐帧驱动
    Anim->Montage_SetPlayRate(NewMontage, 0.f);
    // 缓存当前活跃蒙太奇并更新状态机阶段
    Montage = NewMontage;
    Phase = Next;
    return true;
}

// 响应玩家交互请求：搜索可用跨越点、启动起跳动画并接管角色运动
bool UGapTraversalComponent::TryInteract()
{
    // 接收 FindInteraction 探测出的对岸落点胶囊体中心坐标
    FVector Destination;
    // 搜索最佳沟壑跨越点
    auto *Candidate = FindInteraction(Destination);
    // 若未找到符合条件的跨越点，或起跳动画播放失败，则交互失败
    if (!Candidate || !Play(EGapPhase::Start))
        return false;
    // 记录本次跨越锁定的目标跨越点
    Point = Candidate;
    // 记录起跳瞬间的角色胶囊体中心世界坐标
    StartCenter = Pawn->GetActorLocation();
    // 记录落地目标胶囊体中心世界坐标
    TargetCenter = Destination;
    // 计算从起跳点指向目标点的单位 2D 水平前向向量（作为运动扭曲与转向的基准轴）
    Forward = (Destination - StartCenter).GetSafeNormal2D();
    // 记录起跳前角色的初始水平朝向 Yaw
    InitialYaw = Pawn->GetActorRotation().Yaw;
    // 将当前阶段流逝计时清零
    Elapsed = 0;
    // 立即清空角色残留速度与加速度
    Pawn->GetCharacterMovement()->StopMovementImmediately();
    // 禁用默认角色移动组件（MOVE_None），防止重力和常规移动与本组件冲突
    Pawn->GetCharacterMovement()->DisableMovement();
    // 开启本组件 Tick，从下一帧开始逐帧驱动跨越轨迹
    SetComponentTickEnabled(true);
    return true;
}

// 运动扭曲（Motion Warping）位置映射：把动画采样得到的相对根位移 Root 拉伸/对齐到真实场景落点
FVector UGapTraversalComponent::PositionFor(const FVector &Root) const
{
    // 仅对“从起跳到双脚触地（ContactRoot）”这段空中位移做扭曲拉伸；落地之后的收尾缓冲步伐保持原动画 1:1 位移
    const FVector Contact = Profile->ContactRoot;
    // 计算前向进度 Progress = Clamp(Root.X / Contact.X, 0, 1)：
    //   起跳时为 0，双脚触地瞬间到达 1，之后保持为 1 不再继续放大落地后的滑步距离
    const double Progress = FMath::Clamp(Root.X / Contact.X, 0., 1.);
    // 对进度施加 SmoothStep（三次平滑 S 曲线）作为高度差补偿权重，避免起跳/着陆瞬间出现竖直速度突变
    const double HeightWeight = FMath::SmoothStep(0., 1., Progress);
    // 按 UE 左手 Z 朝上坐标系，Up × Forward 得到垂直于前进方向的右侧单位向量 Right
    const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
    // 合成最终世界坐标：
    //   1) 前向分量：原采样 Root.X + (实际水平跨度 - 原始接触跨度 Contact.X) * Progress
    //      -> 当 Root.X == Contact.X 时，恰好等于真实水平跨度 Dist2D(StartCenter, TargetCenter)
    //   2) 横向分量：原采样 Root.Y - Contact.Y * Progress
    //      -> 保留动作中的横向摆动质感，同时在触地瞬间将原始横向漂移 Contact.Y 刚好归零，精准落到 TargetCenter 轴线上
    //   3) 竖直分量：原采样 Root.Z + (实际高度差 - 原始接触高度差 Contact.Z) * HeightWeight
    //      -> 完整保留原始抛物线弧度，且在触地瞬间精准落到 TargetCenter.Z
    return StartCenter + Forward * (Root.X + (FVector::Dist2D(StartCenter, TargetCenter) - Contact.X) * Progress)
        + Right * (Root.Y - Contact.Y * Progress)
        + FVector::UpVector * (Root.Z + (TargetCenter.Z - StartCenter.Z - Contact.Z) * HeightWeight);
}

// 每帧主循环：推进阶段时间、衔接三阶段动画、驱动角色移动与朝向、更新锁链表现并处理落地提前打断
void UGapTraversalComponent::TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick)
{
    // 调用父类 TickComponent
    Super::TickComponent(Delta, Type, Tick);
    // 获取角色骨骼网格体的动画实例
    auto *Anim = Pawn->GetMesh()->GetAnimInstance();
    // 安全性兜底检查：若跨越点被销毁、配置缺失、或蒙太奇被外部打断而不再激活，则立即安全收尾
    if (!IsValid(Point) || !Profile || !Anim || !Montage || !Anim->Montage_IsActive(Montage))
    {
        Finish();
        return;
    }
    // 累加本阶段已流逝时间
    Elapsed += Delta;
    // 用 while 循环处理跨阶段推进（支持极端低帧率大 Delta 时连续跨越阶段且不丢失溢出时间）
    while (Elapsed >= Clip(Phase).Duration)
    {
        // 扣除当前阶段时长，把溢出时间带入下一阶段以保证动作时间轴连贯无卡顿
        Elapsed -= Clip(Phase).Duration;
        // 若当前已是最后的 Landing 阶段，或切换到下一阶段（Start->Flight、Flight->Landing）播放失败，则结束整个动作
        if (Phase == EGapPhase::Landing || !Play(Phase == EGapPhase::Start ? EGapPhase::Flight : EGapPhase::Landing))
        {
            Finish();
            return;
        }
    }

    // 在当前阶段片段中按 Elapsed 线性插值采样出此刻的根位移 Root 与源动画时间 SourceTime
    const auto Sample = Clip(Phase).Sample(Elapsed);
    // 手动将动态蒙太奇的播放头精准对齐到 SourceTime
    Anim->Montage_SetPosition(Montage, Sample.SourceTime);
    // 通过运动扭曲将相对根位移转换为角色胶囊体此刻应处的世界坐标
    const FVector Position = PositionFor(Sample.Root);
    // 计算水平转向混合因子：仅在 Start 阶段的前 0.25 秒内用 SmoothStep 平滑转正，此后保持完全朝向目标
    const float Turn = Phase == EGapPhase::Start ? FMath::SmoothStep(0.f, .25f, Elapsed) : 1.f;
    // 利用最短角度差 FindDeltaAngleDegrees 计算当前帧的平滑偏航角 Yaw（避免跨越 ±180° 时绕远圈）
    const float Yaw = InitialYaw + Turn * FMath::FindDeltaAngleDegrees(InitialYaw, Forward.Rotation().Yaw);
    // 存放扫掠移动的碰撞结果
    FHitResult Hit;
    // 启用扫掠（bSweep = true）移动并旋转角色，防止飞行途中强行穿透中途出现的动态障碍物
    Pawn->SetActorLocationAndRotation(Position, FRotator(0, Yaw, 0), true, &Hit);
    // 如果发生了阻挡碰撞且角色实际停留位置与目标位置偏差超过 2cm，说明路径被卡阻，立即中止跨越交还控制权
    if (Hit.bBlockingHit && !Pawn->GetActorLocation().Equals(Position, 2.))
    {
        Finish();
        return;
    }

    // 计算当前帧锁链的伸展比例 Fraction（0 = 隐藏，1 = 完全拉直连到锚点）
    float Fraction = 0;
    // 起跳阶段：在 ExtendStart ~ ExtendEnd 源动画时间区间内平滑将锁链从 0 伸出至 1
    if (Phase == EGapPhase::Start)
        Fraction = FMath::SmoothStep(Profile->ExtendStart, Profile->ExtendEnd, Sample.SourceTime);
    // 飞行阶段：在 RetractStart ~ RetractEnd 源动画时间区间内平滑将锁链从 1 收回至 0
    else if (Phase == EGapPhase::Flight)
        Fraction = 1.f - FMath::SmoothStep(Profile->RetractStart, Profile->RetractEnd, Sample.SourceTime);
    // 只要伸展比例大于 0 就驱动锁链组件显示并实时跟踪抓钩点；否则若锁链仍在 Tick 则将其隐藏
    if (Fraction > 0)
        Tether->ShowLine(Profile->HandSocket, Point->GrabPoint->GetComponentLocation(), Fraction);
    else if (Tether->IsComponentTickEnabled())
        Tether->HideLine();

    // 落地收尾的提前取消（Early Cancel）判定：
    // 进入 Landing 阶段且源动画播放超过 ResumeTime 后，只要玩家有移动输入即可立刻打断剩余收尾动作，提升操作手感
    if (Phase == EGapPhase::Landing && Sample.SourceTime >= Profile->ResumeTime &&
        UTraversalCoordinatorComponent::HasMoveInput(Pawn))
        Finish();
}

// 外部或蓝图触发的取消接口：直接复用 Finish() 执行完整清理
void UGapTraversalComponent::Cancel()
{
    Finish();
}

// 统一收尾逻辑：重置状态机、关闭锁链与 Tick、平滑淡出蒙太奇并恢复角色默认移动能力
void UGapTraversalComponent::Finish()
{
    // 若当前已处于 Idle 空闲状态则直接返回，确保 Finish 具备幂等性（可安全重复调用）
    if (!Active())
        return;
    // 将状态机重置为空闲
    Phase = EGapPhase::Idle;
    // 关闭每帧 Tick
    SetComponentTickEnabled(false);
    // 隐藏锁链视觉组件
    if (IsValid(Tether))
        Tether->HideLine();
    // C++17 带初始化的 if 语句：若动画实例有效且当前蒙太奇仍在播放，则以 0.13s 淡出时间平滑停止它
    if (auto *Anim = Pawn->GetMesh()->GetAnimInstance(); Anim && Montage && Anim->Montage_IsActive(Montage))
        Anim->Montage_Stop(.13f, Montage);
    // 若角色移动组件仍处于被禁用的 MOVE_None 模式，则恢复为 MOVE_Falling（贴地时引擎下帧会自动切回 Walking）
    if (Pawn->GetCharacterMovement()->MovementMode == MOVE_None)
        Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    // 清空临时蒙太奇与跨越点引用，避免持有过期的对象指针
    Montage = nullptr;
    Point = nullptr;
}
