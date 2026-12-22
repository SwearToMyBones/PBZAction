// 文件说明：实现 UPlumPoleTraversalComponent 梅花桩跑酷系统，包含选桩算法、状态流转、舞狮狮头联动、输入预缓冲与逐帧采样位姿控制
// 首先包含本文件对应的头文件
#include "Traversal/PlumPole/PlumPoleTraversalComponent.h"
// 引入梅花桩场景对象类定义
#include "Traversal/PlumPole/PlumPoleActor.h"
// 引入跑酷动作协调器组件，用于检查角色是否正在执行其他跑酷动作（防止状态冲突）
#include "Core/TraversalCoordinatorComponent.h"
// 引入骨骼动画序列类
#include "Animation/AnimSequence.h"
// 引入动画实例类，用于播放动态蒙太奇与手动设置蒙太奇播放位置
#include "Animation/AnimInstance.h"
// 引入动画蒙太奇类
#include "Animation/AnimMontage.h"
// 引入梅花桩动作配置数据资产及轨道结构体定义
#include "Traversal/PlumPole/PlumPoleMotionProfile.h"
// 引入胶囊体碰撞组件，用于读取角色半高和临时忽略梅花桩碰撞
#include "Components/CapsuleComponent.h"
// 引入骨骼网格体组件，用于获取动画实例、挂载狮头及配置 Tick 顺序
#include "Components/SkeletalMeshComponent.h"
// 引入 TActorIterator 迭代器，用于高效遍历场景中所有梅花桩实例
#include "EngineUtils.h"
// 引入角色基类 ACharacter
#include "GameFramework/Character.h"
// 引入角色移动组件，用于在飞行期间禁用/恢复常规地面物理移动
#include "GameFramework/CharacterMovementComponent.h"

// 构造函数：允许组件 Tick，但初始关闭 Tick，直到角色真正上桩时再启用
UPlumPoleTraversalComponent::UPlumPoleTraversalComponent()
{
    // 允许引擎将该组件注册到 Tick 调度系统中
    PrimaryComponentTick.bCanEverTick = true;
    // 默认处于地面状态无需每帧更新，因此开局时关闭 Tick 以节省 CPU 开销
    PrimaryComponentTick.bStartWithTickEnabled = false;
}

// 游戏开始初始化：缓存所属角色并建立严格的组件 Tick 执行先后链
void UPlumPoleTraversalComponent::BeginPlay()
{
    // 调用父类 UActorComponent::BeginPlay
    Super::BeginPlay();
    // 强转并校验所属 Actor 必为 ACharacter（若不是则触发断言，尽早暴露配置错误）
    Character = CastChecked<ACharacter>(GetOwner());
    // 声明本组件必须在 CharacterMovementComponent 之后 Tick，避免常规移动覆盖跑酷位置
    AddTickPrerequisiteComponent(Character->GetCharacterMovement());
    // 声明角色骨骼网格体必须在组件之后 Tick，确保本帧写入的蒙太奇时间和角色位姿立刻生效，消除一帧延迟
    Character->GetMesh()->AddTickPrerequisiteComponent(this);
}

// 开关角色的舞狮狮头状态：动态生成或销毁挂在右手上的狮头骨骼组件
void UPlumPoleTraversalComponent::SetLionHeadEnabled(bool bEnabled)
{
    // 若目标状态与当前一致，或角色与动作配置尚未就绪，则直接忽略
    if (bEnabled == bHasLionHead || !Character || !MotionProfile)
        return;
    // 开启舞狮模式分支
    if (bEnabled)
    {
        // 若配置资产中未指定狮头骨骼网格，则无法创建直接返回
        if (!MotionProfile->LionHeadMesh)
            return;
        // 以角色为 Outer 动态实例化一个新的骨骼网格体组件
        LionHead = NewObject<USkeletalMeshComponent>(Character);
        // 关闭狮头碰撞，避免道具模型卡住地形或干扰射线检测
        LionHead->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        // 禁止生成重叠事件，减少不必要的物理查询
        LionHead->SetGenerateOverlapEvents(false);
        // 禁止影响 AI 寻路导航网格
        LionHead->SetCanEverAffectNavigation(false);
        // 指定要渲染的狮头骨骼网格资产
        LionHead->SetSkeletalMeshAsset(MotionProfile->LionHeadMesh);
        // 将狮头挂载到角色主骨骼网格体的右手骨骼/插槽（"hand_r"）上
        LionHead->SetupAttachment(Character->GetMesh(), TEXT("hand_r"));
        // 设置初始相对变换为地面常态握持姿态
        LionHead->SetRelativeTransform(MotionProfile->GroundGrip);
        // 将运行时动态创建的组件注册到世界，使其开始渲染和参与变换更新
        LionHead->RegisterComponent();
    }
    // 关闭舞狮模式分支：若存在已创建的狮头组件则销毁并置空指针
    else if (LionHead)
    {
        LionHead->DestroyComponent();
        LionHead = nullptr;
    }
    // 更新当前持有狮头的标记
    bHasLionHead = bEnabled;
    // 切换武器/道具形态后清空未消费的攻击预缓冲
    bBufferedAttack = false;
    // 保持飞行中的轨迹连续不断裂：下一个动作会在状态切换时再挑选对应变体；
    // 若当前正处于桩顶平衡待机（Perched），则保持相同的源时间相位（SourceTime）立即无缝切到新姿态。
    if (State == EPlumPoleState::Perched)
        StartTimeline(Timeline, SourceTime);
}

// 根据当前帧采样索引 Lower 和小数权重 Fraction，插值更新狮头相对于右手的握持变换
void UPlumPoleTraversalComponent::UpdateLionHeadGrip(const FPlumPoleMotionTrack &Track, int32 Lower, double Fraction)
{
    // 未持有狮头，或该轨道没有录制的狮头握持采样（或索引越界），则直接返回
    if (!LionHead || !Track.LionHeadGrip.IsValidIndex(Lower + 1))
        return;
    // 声明临时变换结果，用于在相邻两个采样点之间做平滑混合
    FTransform Grip;
    // 使用 UE 内置 FTransform::Blend 对平移、旋转（四元数最短路径）和缩放执行插值
    Grip.Blend(Track.LionHeadGrip[Lower], Track.LionHeadGrip[Lower + 1], Fraction);
    // 将插值后的握持变换应用到挂载在 hand_r 上的狮头组件
    LionHead->SetRelativeTransform(Grip);
}

// 预约并占用指定的梅花桩，同时释放此前预约的旧梅花桩
void UPlumPoleTraversalComponent::ReservePole(APlumPoleActor *Pole)
{
    // 若先前已占用某根有效梅花桩，先清除其占用标记
    if (IsValid(ReservedPole))
        ReservedPole->bOccupied = false;
    // 记录新的预约目标桩（允许传入 nullptr 表示释放全部占用）
    ReservedPole = Pole;
    // 若新目标有效，将其标记为已被占用
    if (IsValid(ReservedPole))
        ReservedPole->bOccupied = true;
}

// 组件销毁或退出关卡时的清理逻辑
void UPlumPoleTraversalComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    // 释放本组件预约的梅花桩，避免角色销毁后桩体永久卡在已占用状态
    ReservePole(nullptr);
    // 调用父类 UActorComponent::EndPlay
    Super::EndPlay(Reason);
}

// 在给定方向、水平最大半径 Range 与视锥张角 ConeDegrees 内，挑选最近且符合条件的梅花桩
APlumPoleActor *UPlumPoleTraversalComponent::SelectPole(FVector Direction, float Range,
                                                        const APlumPoleActor *ExcludedPole) const
{
    // 将输入方向投影到水平面并归一化，得到安全的单位方向向量
    const FVector Heading = Direction.GetSafeNormal2D();
    // 计算视锥半角的余弦值作为点积下限：两个单位向量点积 >= cos(θ/2) 即表示夹角 <= θ/2
    const double MinDot = FMath::Cos(FMath::DegreesToRadians(ConeDegrees * 0.5f));
    // 使用距离平方进行比较以省去开方运算，初始最佳距离设为最大允许范围的平方
    double BestDistance = FMath::Square(Range);
    // 记录当前筛选出的最优候选梅花桩
    APlumPoleActor *Best = nullptr;
    // 遍历当前游戏世界中的所有 APlumPoleActor 实例
    for (TActorIterator<APlumPoleActor> It(GetWorld()); It; ++It)
    {
        // 取出当前遍历到的梅花桩指针
        APlumPoleActor *Pole = *It;
        // 过滤非法候选：排除指定桩（通常是脚下原桩）、排除已被他人占用的桩（自己预约的除外）、
        // 且当角色在地面上时不允许直接跳上退出平台（bExitPlatform）
        if (Pole == ExcludedPole || (Pole->bOccupied && Pole != ReservedPole) ||
            (State == EPlumPoleState::Grounded && Pole->bExitPlatform))
            continue;
        // 计算从角色当前位置指向该桩顶部站立点的位移向量
        const FVector Offset = Pole->GetStandPoint() - Character->GetActorLocation();
        // 计算两者的水平（XY 平面）距离平方
        const double Distance = Offset.SizeSquared2D();
        // 若超出当前最佳/最大距离，或水平方向与输入方向的点积小于视锥阈值（不在扇形内），则跳过
        if (Distance > BestDistance || FVector::DotProduct(Offset.GetSafeNormal2D(), Heading) < MinDot)
            continue;
        // 当两根候选桩水平距离完全相等时，按 PoleId 字典序较小者优先，确保选桩结果严格确定可复现
        if (Best && Distance == BestDistance && !Pole->PoleId.LexicalLess(Best->PoleId))
            continue;
        // 更新最优候选梅花桩及其水平距离平方
        Best = Pole;
        BestDistance = Distance;
    }
    // 返回找到的最佳梅花桩（若范围内无合适目标则返回 nullptr）
    return Best;
}

// 尝试沿指定方向起跳上桩或在桩间连续跳跃；bFar 表示是否请求远距翻跃/冲刺跳
bool UPlumPoleTraversalComponent::TryTraverse(FVector Direction, bool bFar)
{
    // 判断本次调用是否是从地面首次进入梅花桩
    const bool bEntry = State == EPlumPoleState::Grounded;
    // 若缺少动作配置资产或所属角色指针，直接失败
    if (!MotionProfile || !Character)
        return false;
    // 地面进入前必须确保没有其他跑酷动作正在激活，且角色当前稳稳站在地面上
    if (bEntry && (UTraversalCoordinatorComponent::ActiveOn(Character) != ETraversalAction::None ||
                   !Character->GetCharacterMovement()->IsMovingOnGround()))
        return false;
    // 默认以当前目标桩作为起跳出发桩
    APlumPoleActor *From = TargetPole;
    // 如果既不是地面初次进入，也不是在桩顶待机（说明正在跳跃、攻击或受击等动作中途），需要检查打断与缓冲规则
    if (!bEntry && State != EPlumPoleState::Perched)
    {
        // 获取当前正在播放的轨道配置
        const FPlumPoleMotionTrack *Current = &ActiveTrack();
        // 正在下桩、退出平台或跳出攻击时不可中途折返继续跳桩
        if (State == EPlumPoleState::Dismount || State == EPlumPoleState::PlatformExit ||
            State == EPlumPoleState::JumpOutAttack)
            return false;
        // 普通近跳要求当前时间轴已经达到可移动/取消/连段窗口，否则直接拒绝
        if (!bFar && !CanMoveFromTimeline())
            return false;
        // 检查当前是否处于远跳冲刺的准备期打断窗口 [DashInterruptWindow.X, DashInterruptWindow.Y) 内
        const bool bInterrupt = bFar && Current->DashInterruptWindow.X >= 0 &&
                                SourceTime >= Current->DashInterruptWindow.X &&
                                SourceTime < Current->DashInterruptWindow.Y;
        // 若既不满足准备期打断，又未到通用可移动时间点，且未到远跳连段点（ComboTime），则暂不能立即执行
        if (!bInterrupt && !CanMoveFromTimeline() &&
            !(bFar && Current->ComboTime >= 0 && SourceTime >= Current->ComboTime))
        {
            // 若是远跳请求且已超过预缓冲起始点（ActTime），则记下本次输入方向待 ComboTime 到达后自动触发
            if (bFar && Current->ActTime >= 0 && SourceTime >= Current->ActTime)
            {
                BufferedHeading = Direction;
                bBufferedDash = true;
                // 新的冲刺预缓冲会覆盖之前的攻击预缓冲
                bBufferedAttack = false;
            }
            return false;
        }
        // 在准备阶段被远跳冲刺打断时，实际起跳参考桩仍应是原来的出发支撑桩（DeparturePole）
        if (bInterrupt && IsValid(DeparturePole))
        {
            From = DeparturePole;
        }
    }
    // 地面上桩或显式请求远跳时使用长距模式（FarRange）
    bool bLong = bEntry || bFar;
    // 先按对应半径搜索目标梅花桩（排除当前出发桩 From）
    APlumPoleActor *Selected = SelectPole(Direction, bLong ? FarRange : NearRange, From);
    // 如果近距搜索未找到任何梅花桩，自动降级放宽到远距搜索并切换为远跳动作
    if (!Selected && !bLong)
    {
        bLong = true;
        Selected = SelectPole(Direction, FarRange, From);
    }
    // 若最终仍未找到合适的目标梅花桩，则跳跃请求失败
    if (!Selected)
        return false;
    // 若目标桩处于“采青/白菜激活”状态，强制转为长距冲刺跳动作
    bLong |= Selected->bCabbageActivated;
    // 计算角色胶囊体中心的落点位置：桩顶站立点向上抬高（胶囊体缩放半高 + 2cm 安全间隙）
    const FVector End = Selected->GetStandPoint() +
                        FVector::UpVector * (Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f);
    // 如果选中的目标是退出平台，执行平台退出分支
    if (Selected->bExitPlatform)
    {
        // 计算起跳前所在的平面高度（有出发桩取出发桩顶，否则取上一次起点 Z）
        const double PreviousSurfaceZ = From ? From->GetStandPoint().Z : StartPoint.Z;
        // 当目标平台与当前高度差达到或超过 200cm 时视为大落差，使用下跳动作 JumpOff；否则按支撑脚选用 JumpToPlatform_L/R
        const bool bDrop = FMath::Abs(Selected->GetStandPoint().Z - PreviousSurfaceZ) >= 200.f;
        return BeginFlight(EPlumPoleState::PlatformExit,
                           bDrop ? TEXT("JumpOff")
                                 : (bLeftSupport ? TEXT("JumpToPlatform_L") : TEXT("JumpToPlatform_R")),
                           Selected, End, From);
    }
    // 远跳或地面上桩统一播放 "Dash" 轨道，状态分别进入 Entry 或 FarFlip
    if (bEntry)
    {
        if (!RequestTraversal())
            return false;
        if (BeginFlight(EPlumPoleState::Entry, TEXT("Dash"), Selected, End, From))
            return true;
        CompleteTraversal();
        return false;
    }
    if (bLong)
        return BeginFlight(EPlumPoleState::FarFlip, TEXT("Dash"), Selected, End, From);
    // 近距跳桩按当前左右支撑脚选择 "Jump_L" 或 "Jump_R" 轨道，进入 NearJump 状态
    return BeginFlight(EPlumPoleState::NearJump, bLeftSupport ? TEXT("Jump_L") : TEXT("Jump_R"), Selected, End, From);
}

// 尝试从梅花桩跳回普通地面：需满足当前时间轴允许移动，然后播放 "JumpOff" 落地
bool UPlumPoleTraversalComponent::TryDismount(FVector Direction)
{
    // 利用短路与运算符：先判断时间轴许可，再执行地面探测并起跳下桩
    return CanMoveFromTimeline() && StartGroundExit(Direction, EPlumPoleState::Dismount, TEXT("JumpOff"));
}

// 判断当前时间轴进度是否允许玩家发起新的移动、跳桩或下桩操作
bool UPlumPoleTraversalComponent::CanMoveFromTimeline() const
{
    // 处于桩顶平衡待机状态时随时可以行动
    if (State == EPlumPoleState::Perched)
        return true;
    // 处于地面态或不可逆的退出/落地动作中时，一律不允许再触发桩上移动
    if (State == EPlumPoleState::Grounded || State == EPlumPoleState::Dismount ||
        State == EPlumPoleState::PlatformExit || State == EPlumPoleState::JumpOutAttack)
        return false;
    // 读取当前活动轨道配置
    const auto &Track = ActiveTrack();
    // 满足以下任一条件即可行动：
    // 1. 已到达显式取消时间点（CancelTime）；
    // 2. 非受击状态且已到达连段衔接点（ComboTime）
    return (Track.CancelTime >= 0 && SourceTime >= Track.CancelTime) ||
           (State != EPlumPoleState::Hit && Track.ComboTime >= 0 && SourceTime >= Track.ComboTime);
}

// 尝试朝指定方向发动跳出攻击（直接从桩上跃向地面攻击）
bool UPlumPoleTraversalComponent::TryJumpOutAttack(FVector Direction)
{
    // 持有舞狮狮头时不允许发动普通跳出攻击；未关联有效梅花桩时也不能发动
    if (bHasLionHead || !TargetPole)
        return false;
    // 获取当前活动轨道
    const auto &Track = ActiveTrack();
    // 检查当前是否处于准备阶段打断窗口内
    const bool bPreparing = Track.DashInterruptWindow.X >= 0 && SourceTime >= Track.DashInterruptWindow.X &&
                            SourceTime < Track.DashInterruptWindow.Y;
    // 在可移动时机或准备期打断窗口内时，尝试探测落点并启动 "JumpOutAttack" 轨道
    return (CanMoveFromTimeline() || bPreparing) &&
           StartGroundExit(Direction, EPlumPoleState::JumpOutAttack, TEXT("JumpOutAttack"));
}

// 探测目标方向上是否存在合法的可行走地面落点，并启动退出梅花桩的飞行动作
bool UPlumPoleTraversalComponent::StartGroundExit(FVector Direction, EPlumPoleState Next, FName Name)
{
    // 必须站在允许跳出的梅花桩上，且未开启桩上保护（bPoleProtected）
    if (!TargetPole || !TargetPole->bAllowJumpOut || bPoleProtected)
        return false;
    // 将退出方向归一化到水平平面
    const FVector Forward = Direction.GetSafeNormal2D();
    // 查找对应的退出动作轨道（例如 "JumpOff" 或 "JumpOutAttack"）
    const auto *Off = FindTrack(Name);
    // 找不到对应轨道配置则无法退出
    if (!Off)
        return false;
    // 沿目标方向前移该动作源位移的绝对距离，作为向下射线检测的起始探测点
    const FVector Probe = Character->GetActorLocation() + Forward * FMath::Abs(Off->ForwardDistance);
    // 保存地面射线命中结果
    FHitResult Ground;
    // 构建碰撞查询参数：带性能统计标签 PlumPoleExit，使用简单碰撞，忽略角色自身
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PlumPoleExit), false, Character);
    // 从探测点竖直向下做 1000cm（10米）可见通道射线检测；
    // 必须命中表面、该表面坡度满足可行走条件（IsWalkable），且不能落到另一根梅花桩上
    if (!GetWorld()->LineTraceSingleByChannel(Ground, Probe, Probe - FVector::UpVector * 1000.f, ECC_Visibility,
                                              Query) ||
        !Character->GetCharacterMovement()->IsWalkable(Ground) || Cast<APlumPoleActor>(Ground.GetActor()))
        return false;
    // 计算最终胶囊体中心落点：命中点向上偏移（缩放后胶囊体半高 + 2cm 安全余量）
    const FVector End =
        Ground.ImpactPoint + FVector::UpVector * (Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f);
    // 以当前 TargetPole 作为起跳桩并启动飞行退出轨迹
    return BeginFlight(Next, Name, TargetPole, End, TargetPole);
}

// 按名称查找动作轨道：持有狮头时优先查找 LionHeadTracks，未配置该变体时自动回退到普通 Tracks
const FPlumPoleMotionTrack *UPlumPoleTraversalComponent::FindTrack(FName Name) const
{
    // 缺少配置资产时返回空指针
    if (!MotionProfile)
        return nullptr;
    // 持有狮头时先尝试检索狮头专用轨道表
    if (bHasLionHead)
        if (const auto *Variant = MotionProfile->LionHeadTracks.Find(Name))
            return Variant;
    // 回退到默认普通轨道表
    return MotionProfile->Tracks.Find(Name);
}

// 返回当前正在播放的活动轨道常引用（要求 Timeline 必定存在于对应的轨道映射表中）
const FPlumPoleMotionTrack &UPlumPoleTraversalComponent::ActiveTrack() const
{
    // 根据启动当前时间轴时记录的标志，选择狮头轨道表或普通轨道表
    const auto &Tracks = bUsingLionHeadTrack ? MotionProfile->LionHeadTracks : MotionProfile->Tracks;
    // 查表并断言存在（FindChecked 若找不到会直接触发崩溃提示配置问题）
    return Tracks.FindChecked(Timeline);
}

// 在梅花桩顶部原地发动动作（如桩顶攻击 Attack 或受击 Hit）
bool UPlumPoleTraversalComponent::StartStandingAction(EPlumPoleState Action, FName Name)
{
    // 查找请求播放的动作轨道
    const auto *Track = FindTrack(Name);
    // 校验目标桩有效、轨道与动画有效且至少包含 2 个采样点（用于线性插值）
    if (!IsValid(TargetPole) || !Track || !Track->Animation || Track->Samples.Num() < 2)
        return false;
    // 恢复此前飞行期间可能被临时忽略的梅花桩碰撞
    RestorePoleCollision();
    // 如果是在跳跃起跳准备期（尚未离开原桩的 DashInterruptWindow.Y 之前）被打断进入原地动作，
    // 则将当前目标桩回退还原为原出发桩 DeparturePole，并重新预约原桩
    if (State != EPlumPoleState::Perched && DeparturePole && SourceTime < ActiveTrack().DashInterruptWindow.Y)
    {
        TargetPole = DeparturePole;
        ReservePole(TargetPole);
    }
    // 清空出发桩引用与所有未消费的输入预缓冲
    DeparturePole = nullptr;
    bBufferedAttack = false;
    bBufferedDash = false;
    // 切换到指定的原地动作状态（Attack 或 Hit）
    State = Action;
    // 根据该轨道衔接的下一待机轨道名更新支撑脚标记（"Idle_L" 为左脚支撑）
    bLeftSupport = Track->NextTimeline == TEXT("Idle_L");
    // 从头启动目标时间轴
    StartTimeline(Name);
    return true;
}

// 尝试发动桩顶舞狮狮头攻击
bool UPlumPoleTraversalComponent::TryPoleAttack()
{
    // 仅在持有舞狮狮头且当前关联了梅花桩时才允许发动桩顶攻击
    if (!bHasLionHead || !TargetPole)
        return false;
    // 获取当前活动轨道
    const auto &Track = ActiveTrack();
    // 检查是否处于非攻击动作的准备期打断窗口内（允许从跳跃准备期直接转入攻击）
    const bool bPreparing = State != EPlumPoleState::Attack && Track.DashInterruptWindow.X >= 0 &&
                            SourceTime >= Track.DashInterruptWindow.X && SourceTime < Track.DashInterruptWindow.Y;
    // 如果既不能立即移动/取消，也不在准备期打断窗口内
    if (!CanMoveFromTimeline() && !bPreparing)
    {
        // 若未处于受击或退出动作中，且已超过预缓冲起点（ActTime），则记录攻击预缓冲等待 ComboTime 自动触发
        if (State != EPlumPoleState::Hit && State != EPlumPoleState::PlatformExit &&
            State != EPlumPoleState::Dismount && State != EPlumPoleState::JumpOutAttack && Track.ActTime >= 0 &&
            SourceTime >= Track.ActTime)
        {
            bBufferedAttack = true;
            // 新的攻击预缓冲覆盖先前的冲刺预缓冲
            bBufferedDash = false;
        }
        return false;
    }
    // 按当前左右支撑脚触发 "Attack_L" 或 "Attack_R"
    return StartStandingAction(EPlumPoleState::Attack, bLeftSupport ? TEXT("Attack_L") : TEXT("Attack_R"));
}

// 尝试在梅花桩上触发受击动作
bool UPlumPoleTraversalComponent::TryPoleHit()
{
    // 只要当前在桩上且未进入退出地面/平台流程，就按支撑脚播放 "Hit_L" 或 "Hit_R"
    return TargetPole && State != EPlumPoleState::Dismount && State != EPlumPoleState::PlatformExit &&
           State != EPlumPoleState::JumpOutAttack &&
           StartStandingAction(EPlumPoleState::Hit, bLeftSupport ? TEXT("Hit_L") : TEXT("Hit_R"));
}

// 启动指定名称的时间轴并创建暂停播放的动态蒙太奇；可选参数 StartAt 用于从指定源时间点切入
void UPlumPoleTraversalComponent::StartTimeline(FName TrackName, float StartAt)
{
    // 记录本次时间轴是否实际命中了狮头专用轨道表
    bUsingLionHeadTrack = bHasLionHead && MotionProfile->LionHeadTracks.Contains(TrackName);
    // 保存当前时间轴名称
    Timeline = TrackName;
    // 取出对应的活动轨道引用
    const auto &Track = ActiveTrack();
    // 初始化已播放游戏时间为 0
    Elapsed = 0.f;
    // 初始化起始采样下标
    int32 First = 0;
    // 如果指定了晚于首帧源时间（Samples[0].W）的切入时间 StartAt，则反推出对应的游戏耗时 Elapsed
    if (StartAt > Track.Samples[0].W)
    {
        // 线性扫描找到首个满足下一个采样点源时间 >= StartAt 的区间左端点 First
        while (First + 1 < Track.Samples.Num() && Track.Samples[First + 1].W < StartAt)
            ++First;
        // 计算区间右端点 Upper（防止越界）
        const int32 Upper = FMath::Min(First + 1, Track.Samples.Num() - 1);
        // 计算该相邻采样区间跨越的源动画时间长度
        const double Span = Track.Samples[Upper].W - Track.Samples[First].W;
        // 计算 StartAt 在该区间内的归一化插值比例 Fraction（[0, 1]）
        const double Fraction = Span > 0 ? FMath::Clamp((StartAt - Track.Samples[First].W) / Span, 0., 1.) : 0.;
        // 将带小数的采样下标按均匀采样比例换算成对应的游戏流逝秒数 Elapsed
        Elapsed = Track.Seconds * (First + Fraction) / (Track.Samples.Num() - 1);
    }
    // 确定初始源时间（不早于首帧源时间）
    SourceTime = FMath::Max<double>(Track.Samples[0].W, StartAt);
    // 获取角色骨骼网格体当前的动画蓝图实例
    UAnimInstance *Anim = Character->GetMesh()->GetAnimInstance();
    // 配置淡入混合参数，若轨道勾选 bCircularBlend 则切换为圆弧缓入曲线（CircularIn）
    FAlphaBlendArgs In(Track.BlendIn);
    if (Track.bCircularBlend)
        In.BlendOption = EAlphaBlendOption::CircularIn;
    // 在 "DefaultSlot" 全身插槽上把静态 UAnimSequence 包装成动态蒙太奇并播放；
    // 若轨道提供了 ClipTimes 重映射数组，则以 ClipTimes[0] 作为初始播放位置，否则以 SourceTime 起播
    Montage = Anim->PlaySlotAnimationAsDynamicMontage_WithBlendArgs(
        Track.Animation, TEXT("DefaultSlot"), In, FAlphaBlendArgs(Track.BlendOut), 1.f, 1, -1.f,
        Track.ClipTimes.IsEmpty() ? SourceTime : Track.ClipTimes[0]);
    // 成功创建动态蒙太奇后，接管其时间推进权
    if (Montage)
    {
        // 禁止蒙太奇在末尾自动淡出，防止动画在组件切换下一状态前提前掉回地面默认姿势
        Montage->bEnableAutoBlendOut = false;
        // 将引擎自带的播放速率设为 0（暂停自动推进），改由 TickComponent 每帧精确同步到采样时间
        Anim->Montage_SetPlayRate(Montage, 0.f);
    }
    // 开启组件每帧 Tick，开始驱动轨迹与动画
    SetComponentTickEnabled(true);
}

// 启动一次从当前点飞向目标位置 End 的轨迹动作
bool UPlumPoleTraversalComponent::BeginFlight(EPlumPoleState Next, FName TrackName, APlumPoleActor *Pole, FVector End,
                                              APlumPoleActor *From)
{
    // 查找轨道配置并校验动画序列、采样点数（至少 2 点）以及动画实例均有效
    const auto *Track = FindTrack(TrackName);
    if (!Track || !Track->Animation || Track->Samples.Num() < 2 || !Character->GetMesh()->GetAnimInstance())
        return false;
    // 判断上一个动作是否是桩间跳跃/冲刺（连续跳桩连段）
    const bool bChained = Timeline == TEXT("Dash") || Timeline == TEXT("Jump_L") || Timeline == TEXT("Jump_R");
    // 判断下一个目标状态是否是跳往另一根桩或退出平台
    const bool bNextPole =
        Next == EPlumPoleState::NearJump || Next == EPlumPoleState::FarFlip || Next == EPlumPoleState::PlatformExit;
    // 若是连续跳桩，裁剪掉新动作开头冗余的静止预备帧使连跳更干脆：
    // 冲刺或采青激活桩从 0.2s 切入，普通近跳从 0.32s 切入；非连跳则传 -1.f 从头播放
    const float StartAt =
        bChained && bNextPole ? (TrackName == TEXT("Dash") || Pole->bCabbageActivated ? 0.2f : 0.32f) : -1.f;
    // 若目标状态是离开桩体回到地面，则释放梅花桩占用；否则提前预约占住目标桩 Pole
    ReservePole(Next == EPlumPoleState::Dismount || Next == EPlumPoleState::JumpOutAttack ? nullptr : Pole);
    // 先恢复上一趟飞行中被忽略的旧桩碰撞，避免残留忽略关系
    RestorePoleCollision();
    // 更新出发桩、目标桩与新状态
    DeparturePole = From;
    TargetPole = Pole;
    State = Next;
    // 记录飞行起点（角色当前位置）和终点
    StartPoint = Character->GetActorLocation();
    EndPoint = End;
    // 记录起始朝向四元数
    StartRotation = Character->GetActorQuat();
    // 计算从起点指向终点的水平单位前进方向
    const FVector TravelHeading = (End - StartPoint).GetSafeNormal2D();
    // 若源轨道的 ForwardDistance 为负（例如向后跳下桩 JumpOff），角色正面需背对位移方向（取反向量），否则面向前进方向
    EndRotation = (Track->ForwardDistance < 0 ? -TravelHeading : TravelHeading).Rotation().Quaternion();
    // 若轨道指定了落地后的衔接待机轨道，据此提前确定落桩支撑脚
    if (!Track->NextTimeline.IsNone())
        bLeftSupport = Track->NextTimeline == TEXT("Idle_L");
    // 立即清空常规移动速度，避免残留动量干扰
    Character->GetCharacterMovement()->StopMovementImmediately();
    // 禁用 CharacterMovementComponent 的物理移动模拟，由本组件完全接管角色位置更新
    Character->GetCharacterMovement()->DisableMovement();
    // 角色腾空高度体现在骨盆（Pelvis）骨骼动画上，胶囊体本身沿直线插值易擦碰桩沿；
    // 因此临时让胶囊体忽略出发桩和目标桩的碰撞，使其顺利越过桩顶边缘，同时仍会对其他场景障碍物进行扫掠阻挡检测。
    if (DeparturePole)
        Character->GetCapsuleComponent()->IgnoreActorWhenMoving(DeparturePole, true);
    Character->GetCapsuleComponent()->IgnoreActorWhenMoving(TargetPole, true);
    // 清空上一阶段的冲刺和攻击预缓冲
    bBufferedDash = false;
    bBufferedAttack = false;
    // 启动对应时间轴并按 StartAt 切入动画
    StartTimeline(TrackName, StartAt);
    // 输出调试日志，记录当前切换到的梅花桩状态、时间轴名称与目标桩 ID
    UE_LOG(LogTemp, Display, TEXT("PlumPole %s timeline=%s target=%s"), *UEnum::GetValueAsString(State),
           *Timeline.ToString(), *Pole->PoleId.ToString());
    return true;
}

// 每帧更新：同步采样动画时间、更新狮头姿态、消费连段缓冲、驱动角色飞行位姿并检测落桩/落地结束
void UPlumPoleTraversalComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                                FActorComponentTickFunction *TickFunction)
{
    // 调用父类 UActorComponent::TickComponent
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    // 如果目标梅花桩在运行时被销毁或失效，立即安全释放角色回地面
    if (!IsValid(TargetPole))
    {
        ReleaseToGround();
        return;
    }
    // 获取当前正在播放的活动轨道配置
    const auto &Track = ActiveTrack();
    // 累加本帧流逝的游戏时间
    Elapsed += DeltaTime;
    // 在桩顶待机状态下对时间取模，使待机动画循环播放
    if (State == EPlumPoleState::Perched)
        Elapsed = FMath::Fmod(Elapsed, Track.Seconds);
    // 将归一化进度 [0, 1] 映射到采样数组的浮点索引位置
    const double Index = FMath::Min(Elapsed / Track.Seconds, 1.f) * (Track.Samples.Num() - 1);
    // 向下取整得到左采样点索引 Lower，并封顶至 Num - 2 确保 Lower + 1 不越界
    const int32 Lower = FMath::Min(FMath::FloorToInt(Index), Track.Samples.Num() - 2);
    // 在相邻两个采样点之间按小数部分 (Index - Lower) 执行线性插值，得到当前帧平滑采样值
    const FVector4 Sample = FMath::Lerp(Track.Samples[Lower], Track.Samples[Lower + 1], Index - Lower);
    // 更新当前对应的源动画时间（W 分量）
    SourceTime = Sample.W;
    // 同步插值更新右手舞狮狮头的相对握持变换
    UpdateLionHeadGrip(Track, Lower, Index - Lower);
    // 计算实际要喂给动态蒙太奇的播放时间：若存在 ClipTimes 重映射表则对其插值，否则直接使用 SourceTime
    const float ClipTime = Track.ClipTimes.IsEmpty()
                               ? SourceTime
                               : FMath::Lerp(Track.ClipTimes[Lower], Track.ClipTimes[Lower + 1], Index - Lower);
    // 将动态蒙太奇精确拖放到本帧对应的动画时刻，保证位移曲线与骨骼姿态严格帧同步
    if (Montage)
        Character->GetMesh()->GetAnimInstance()->Montage_SetPosition(Montage, ClipTime);
    // 桩顶待机状态无需移动角色位置或检测飞行结束，直接返回
    if (State == EPlumPoleState::Perched)
        return;
    // 当播放进度越过连段点（ComboTime）时，按“攻击优先于冲刺”的顺序自动消费预缓冲输入
    if (Track.ComboTime >= 0 && SourceTime >= Track.ComboTime)
    {
        // 若存在攻击预缓冲，清除标记并尝试触发桩顶攻击；成功后立即结束本帧后续逻辑
        if (bBufferedAttack)
        {
            bBufferedAttack = false;
            if (TryPoleAttack())
                return;
        }
        // 若存在远跳冲刺预缓冲，清除标记并尝试沿缓冲方向起跳；成功后立即结束本帧后续逻辑
        if (bBufferedDash)
        {
            bBufferedDash = false;
            if (TryTraverse(BufferedHeading, true))
                return;
        }
    }
    // 桩顶原地动作（攻击或受击）：不改变角色世界坐标，仅等待播放完毕后回归桩顶待机
    if (State == EPlumPoleState::Attack || State == EPlumPoleState::Hit)
    {
        if (Elapsed >= Track.Seconds)
        {
            // 按轨道声明的后续待机名刷新支撑脚，切回 Perched 并开始循环播放待机动画
            bLeftSupport = Track.NextTimeline == TEXT("Idle_L");
            State = EPlumPoleState::Perched;
            StartTimeline(Track.NextTimeline);
        }
        return;
    }
    // 以下为飞行类状态的轨迹位置计算：
    // 计算从起点到终点的水平单位前进方向
    const FVector Direction = (EndPoint - StartPoint).GetSafeNormal2D();
    // 计算起点到终点的实际水平直线距离
    const double Distance = FVector::Dist2D(StartPoint, EndPoint);
    // 取源动画录制的水平前向参考距离（取绝对值兼容倒跳）
    const double SourceDistance = FMath::Abs(Track.ForwardDistance);
    // 原始梅花桩动画的根骨骼沿单一水平轴运动：
    // 若开启 bWarpToLand，则先按源动画真实水平位移（SourceDistance * Sample.X）运动，
    // 再把实际桩距与源距离的差值（Distance - SourceDistance）按落地曲线权重 Sample.Z 平滑补偿到落点；
    // 否则直接把实际水平距离按 Sample.X 等比例缩放。
    const double Forward =
        Track.bWarpToLand ? SourceDistance * Sample.X + (Distance - SourceDistance) * Sample.Z : Distance * Sample.X;
    // 沿前向轴推进计算基础水平位置
    FVector Position = StartPoint + Direction * Forward;
    // 通过 Up × Direction 得到右侧正交水平轴，叠加动画录制的侧向摆动偏移（Sample.Y，单位厘米）
    Position += FVector::CrossProduct(FVector::UpVector, Direction) * Sample.Y;
    // 竖直高度 Z 按采样点 Z 进度（0..1）在起点和终点之间线性插值
    Position.Z = FMath::Lerp(StartPoint.Z, EndPoint.Z, Sample.Z);
    // 准备接收扫掠移动产生的碰撞命中结果
    FHitResult Hit;
    // 计算朝向插值比例 TurnAlpha：若设置了 TurnEndTime 则在 [0, TurnEndTime] 内平滑转向，否则直接取 1（立刻对齐）
    const float TurnAlpha = Track.TurnEndTime > 0 ? FMath::Clamp(SourceTime / Track.TurnEndTime, 0.f, 1.f) : 1.f;
    // 使用球面线性插值（FQuat::Slerp）过渡旋转，并以开启扫掠（bSweep = true）的方式移动角色，防止穿墙
    Character->SetActorLocationAndRotation(Position, FQuat::Slerp(StartRotation, EndRotation, TurnAlpha), true, &Hit);
    // 若移动过程中撞到阻挡物且角色尚未抵达目标终点附近（误差 > 2cm），说明飞行被场景遮挡打断，立刻释放回地面自由下落
    if (Hit.bBlockingHit && !Character->GetActorLocation().Equals(EndPoint, 2.f))
    {
        ReleaseToGround();
        return;
    }
    // 飞行尚未播放完整个时长，等待下一帧继续推进
    if (Elapsed < Track.Seconds)
        return;
    // 飞行播放完成：若当前是退出平台、主动下桩或跳出攻击，释放回地面移动状态
    if (State == EPlumPoleState::PlatformExit || State == EPlumPoleState::Dismount ||
        State == EPlumPoleState::JumpOutAttack)
    {
        ReleaseToGround();
        return;
    }
    // 成功落到目标梅花桩顶部：恢复桩体碰撞、清空出发桩、切入 Perched 状态并按支撑脚播放待机动画
    RestorePoleCollision();
    DeparturePole = nullptr;
    State = EPlumPoleState::Perched;
    StartTimeline(bLeftSupport ? TEXT("Idle_L") : TEXT("Idle_R"));
}

// 恢复角色胶囊体对出发桩和目标桩的碰撞检测
void UPlumPoleTraversalComponent::RestorePoleCollision()
{
    // 获取角色胶囊体碰撞组件
    auto *Capsule = Character->GetCapsuleComponent();
    // 取消对出发桩的移动忽略标记
    if (DeparturePole)
        Capsule->IgnoreActorWhenMoving(DeparturePole, false);
    // 取消对目标桩的移动忽略标记
    if (TargetPole)
        Capsule->IgnoreActorWhenMoving(TargetPole, false);
}

// 彻底退出梅花桩状态，清理所有运行时引用并将角色控制权交还给常规移动组件
void UPlumPoleTraversalComponent::ReleaseToGround()
{
    // 恢复此前被临时忽略的梅花桩碰撞
    RestorePoleCollision();
    // 若当前存在动态蒙太奇，以当前轨道配置的 BlendOut 时长平滑淡出停止
    if (Montage)
        Character->GetMesh()->GetAnimInstance()->Montage_Stop(ActiveTrack().BlendOut, Montage);
    // 释放本组件对梅花桩的占用标记
    ReservePole(nullptr);
    // 若正持有舞狮狮头，将其相对握持变换重置为地面常态握持（GroundGrip）
    if (LionHead)
        LionHead->SetRelativeTransform(MotionProfile->GroundGrip);
    // 重置状态机、梅花桩引用、蒙太奇、时间轴名及缓冲标志
    State = EPlumPoleState::Grounded;
    TargetPole = nullptr;
    DeparturePole = nullptr;
    Montage = nullptr;
    Timeline = NAME_None;
    bBufferedDash = false;
    // 关闭每帧 Tick，回到零开销待命状态
    SetComponentTickEnabled(false);
    // 将移动模式从 MOVE_None 切回 MOVE_Falling，让 CharacterMovementComponent 自动接管落地与重力
    Character->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    CompleteTraversal();
}
