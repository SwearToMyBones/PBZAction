// ============================================================================
// 文件名：RopeSwingComponent.cpp
// 功能说明：实现角色荡绳系统组件（URopeSwingComponent）的完整运行逻辑。
// 核心架构与数学原理：
//   1. 四级零延迟帧内 Tick 流水线：
//      CharacterMovement -> URopeSwingComponent -> SkeletalMesh -> ARopeSwingActor (TG_PostPhysics)
//      本组件更新完角色坐标与蒙太奇时间后，骨骼网格评估最新手部骨骼位置，随后绳索在
//      PostPhysics 阶段直接读取该帧手部插槽坐标并锁死绳端，实现毫米级手绳同步。
//   2. 双向候选加权评分：综合水平距离与面朝方向余弦，自动挑选最符合玩家意图的绳索与方向。
//   3. 两段式轨迹空间变形（Motion Warping）：
//      - 空中段（SourceTime <= TouchdownTime）：把动画前向位移归一化为进度 u ∈ [0, 1]，
//        分离出相对起止连线的弧线高度残差 ArcZ 与侧摆残差 Lat，叠加到实测起止点之间，
//        使不同跨度与高低差的平台都能严丝合缝精准落地。
//      - 落地收步段（SourceTime > TouchdownTime）：以目标平台地面为锚点播放战斗收招位移，
//        开启胶囊体扫掠防止穿墙，并在到达 CancelTime 后支持移动输入随时取消。
// ============================================================================

// 引入自身匹配头文件（UE IWYU 规则要求 .cpp 文件首行必须包含自身头文件）
#include "Traversal/RopeSwing/RopeSwingComponent.h"
// 引入悬挂绳索 Actor 头文件，用于查询锚点、偏好风格以及触发 BeginGrab/ReleaseGrab
#include "Traversal/RopeSwing/RopeSwingActor.h"
// 引入遍历协调器组件头文件，用于互斥检查（ActiveOn）及查询玩家移动输入（HasMoveInput）
#include "Core/TraversalCoordinatorComponent.h"
// 引入动画实例头文件，用于播放动态蒙太奇、冻结速率与每帧精准定位播放时间
#include "Animation/AnimInstance.h"
// 引入动画蒙太奇头文件，用于禁用自动淡出
#include "Animation/AnimMontage.h"
// 引入动画序列头文件，用于引用 StyleA / StyleB 动画序列资产
#include "Animation/AnimSequence.h"
// 引入胶囊体组件头文件，用于获取角色胶囊体半高以便在胶囊中心与脚底坐标间换算
#include "Components/CapsuleComponent.h"
// 引入骨骼网格组件头文件，用于获取动画实例、配置 Tick 依赖并传递给绳索锁手
#include "Components/SkeletalMeshComponent.h"
// 引入世界场景头文件，用于在目标锚点执行落地地板射线探测
#include "Engine/World.h"
// 引入引擎工具头文件，提供 TActorIterator 模板遍历关卡中所有 ARopeSwingActor
#include "EngineUtils.h"
// 引入角色基类头文件，用于获取宿主角色各核心子组件
#include "GameFramework/Character.h"
// 引入角色移动组件头文件，用于检测是否在地面、禁用/恢复移动模式及清除残余速度
#include "GameFramework/CharacterMovementComponent.h"

// 构造函数：配置组件按需 Tick（空闲时关闭 Tick 零性能消耗）
URopeSwingComponent::URopeSwingComponent()
{
    // 允许本组件具备每帧 Tick 能力
    PrimaryComponentTick.bCanEverTick = true;
    // 默认关闭 Tick，直到 TryInteract() 成功启动荡绳后再开启，Finish() 时再重新关闭
    PrimaryComponentTick.bStartWithTickEnabled = false;
}

// BeginPlay：缓存宿主角色并建立严格的帧内组件 Tick 依赖链
void URopeSwingComponent::BeginPlay()
{
    // 调用父类 BeginPlay
    Super::BeginPlay();
    // 断言并缓存宿主角色指针
    Pawn = CastChecked<ACharacter>(GetOwner());
    // 依赖顺序 1：先让 CharacterMovementComponent 完成 Tick，再执行本组件，防止位移被覆盖
    AddTickPrerequisiteComponent(Pawn->GetCharacterMovement());
    // 依赖顺序 2：让骨骼网格在本组件之后 Tick，确保本帧写入的角色坐标与蒙太奇时间立刻体现在同一帧骨骼姿势上
    Pawn->GetMesh()->AddTickPrerequisiteComponent(this);
}

// EndPlay：组件销毁或关卡切换时做防御性清理
void URopeSwingComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    // 若角色销毁时正处于荡绳中途，必须先调用 Finish() 解除绳索抓握依赖并恢复状态
    if (Active())
        Finish();
    // 调用父类 EndPlay
    Super::EndPlay(Reason);
}

// FindRope：遍历场景内所有荡绳 Actor 及其 A/B 双向入口，按距离与朝向加权打分选出最佳目标
bool URopeSwingComponent::FindRope(ARopeSwingActor *&OutRope, FVector &OutStartAnchor, FVector &OutEndAnchor,
                                   FVector &OutPrompt) const
{
    // 前置拦截：宿主无效、遍历协调器已有其他特殊移动动作激活、或角色当前不在地面上时不可起跳荡绳
    if (!Pawn || UTraversalCoordinatorComponent::ActiveOn(Pawn) != ETraversalAction::None ||
        !Pawn->GetCharacterMovement()->IsMovingOnGround())
        return false;
    // 至少要配置 StyleA 或 StyleB 之一才能执行荡绳动作
    if (!GetMotions().Contains(TEXT("StyleA")) && !GetMotions().Contains(TEXT("StyleB")))
        return false;

    // 计算角色脚底世界坐标与水平面内的单位朝向向量
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const FVector Feet = Pawn->GetActorLocation() - FVector::UpVector * Half;
    const FVector Facing = Pawn->GetActorForwardVector().GetSafeNormal2D();

    // 初始化最优代价值为 double 最大值（分数越低越优）及命中标记
    double BestScore = TNumericLimits<double>::Max();
    bool bFound = false;

    // 使用 TActorIterator 遍历当前世界中全部 ARopeSwingActor 实例
    for (TActorIterator<ARopeSwingActor> It(GetWorld()); It; ++It)
    {
        ARopeSwingActor *Rope = *It;
        // 跳过已被销毁或无效的绳索 Actor
        if (!IsValid(Rope))
            continue;

        // 读取该绳索两端的世界空间平台锚点与触发半径
        const FVector A = Rope->GetAnchorALocation();
        const FVector B = Rope->GetAnchorBLocation();
        const double Range = double(Rope->TriggerRange);

        // 定义局部 Lambda 辅助函数，统一校验某个单向入口（From -> To）是否符合交互条件并参与竞争打分
        const auto CheckEnd = [&](bool bEnabled, const FVector &From, const FVector &To) {
            // 若该端方向被策划禁用，则直接跳过
            if (!bEnabled)
                return;
            // 计算角色脚底到起点锚点的 2D 水平距离和竖直高度差
            const double Dist2D = FVector::Dist2D(Feet, From);
            const double Dz = FMath::Abs(Feet.Z - From.Z);
            // 超过水平触发半径或高度差超过 120 cm（防止站在悬崖下方或过高平台上误触发）则淘汰
            if (Dist2D > Range || Dz > 120.0)
                return;
            // 计算从当前起跳锚点指向对岸目标锚点的水平单位方向向量
            const FVector Dir = (To - From).GetSafeNormal2D();
            // 起止锚点水平重合的非法配置直接跳过
            if (Dir.IsNearlyZero())
                return;
            // 计算角色朝向与荡跃方向的点积（夹角余弦）
            const double FaceDot = FVector::DotProduct(Facing, Dir);
            // 要求点积 >= 0.45（即角色面朝对岸的夹角在约 63° 半锥角以内），背对悬崖时不弹提示
            if (FaceDot < 0.45)
                return;
            // 综合代价评分公式：水平距离 + 朝向偏差惩罚（偏差最大惩罚 260 cm 等效距离），分数越低优先级越高
            const double Score = Dist2D + (1.0 - FaceDot) * 260.0;
            // 若优于当前全局最佳候选，则刷新输出结果
            if (Score < BestScore)
            {
                BestScore = Score;
                OutRope = Rope;
                OutStartAnchor = From;
                OutEndAnchor = To;
                // 交互提示 UI 标默认锚定在绳索自然垂挂时的静态抓握点处，指引玩家视线
                OutPrompt = Rope->GetIdleGrabPoint();
                bFound = true;
            }
        };

        // 分别检查 A 端 -> B 端 与 B 端 -> A 端两个方向，完整支持双向荡跃
        CheckEnd(Rope->bEnableA, A, B);
        CheckEnd(Rope->bEnableB, B, A);
    }

    // 返回是否找到了至少一个满足条件的荡绳入口
    return bFound;
}

// FindPrompt：轻量级包装接口，供 HUD/协调器在空闲时查询可交互的荡绳提示标坐标
bool URopeSwingComponent::FindPrompt(FVector &OutAnchor) const
{
    // 非空闲状态（已经在荡绳中）不再显示交互提示
    if (State != ERopeSwingState::Idle)
        return false;
    ARopeSwingActor *Rope = nullptr;
    FVector StartA, EndA;
    // 复用 FindRope 的搜索和筛选逻辑，仅对外暴露提示锚点 OutAnchor
    return FindRope(Rope, StartA, EndA, OutAnchor);
}

// SampleTrack：在 120 Hz 烘焙采样表上按浮点游标执行边界钳制与线性插值
FRopeSwingSample URopeSwingComponent::SampleTrack(const FRopeSwingMotion &Track, float SampleClock) const
{
    // 采样数组尾帧下标
    const int32 Last = Track.Samples.Num() - 1;
    // 将游标限制在合法区间 [0, Last] 内
    const float Clamped = FMath::Clamp(SampleClock, 0.f, float(Last));
    // 向下取整得到左相邻帧下标 I，上限钳制为 Last - 1 保证访问 I + 1 不越界
    const int32 I = FMath::Min(FMath::FloorToInt(Clamped), Last - 1);
    // 计算两帧之间的插值权重 Alpha ∈ [0, 1]
    const float Alpha = Clamped - float(I);
    const auto &A = Track.Samples[I];
    const auto &B = Track.Samples[I + 1];
    // 线性插值根骨骼位移向量与对应源动画时间
    FRopeSwingSample Out;
    Out.Root = FMath::Lerp(A.Root, B.Root, Alpha);
    Out.SourceTime = FMath::Lerp(A.SourceTime, B.SourceTime, Alpha);
    return Out;
}

// FindSampleIndexByTime：按源动画时间顺序扫描查找对应的首个采样帧下标（用于定位着陆基准帧 ST）
int32 URopeSwingComponent::FindSampleIndexByTime(const FRopeSwingMotion &Track, float SourceTime) const
{
    // 从头遍历单调递增的采样表，返回第一个 SourceTime 大于等于目标时间的索引
    for (int32 I = 0; I < Track.Samples.Num(); ++I)
    {
        if (Track.Samples[I].SourceTime >= SourceTime)
            return I;
    }
    // 若目标时间超过尾帧，则安全回退到最后一帧索引
    return Track.Samples.Num() - 1;
}

// TryInteract：响应玩家交互按键，启动从当前位置跨越峡谷到达目标平台的完整荡绳流程
bool URopeSwingComponent::TryInteract()
{
    return RequestTraversal();
}

bool URopeSwingComponent::StartTraversal()
{
    // 仅在宿主有效且处于空闲状态时允许触发
    if (!Pawn || State != ERopeSwingState::Idle)
        return false;

    // 搜索当前最优的可交互绳索及对应的起止平台锚点
    ARopeSwingActor *Rope = nullptr;
    FVector StartAnchor, EndAnchor, Prompt;
    if (!FindRope(Rope, StartAnchor, EndAnchor, Prompt))
        return false;

    // 按绳索的 PreferredStyle 设置选择动作风格（StyleA = Hun_Rope_Swing_1，StyleB = Hun_Rope_Swing_2），
    // 若设为 0 则按 SwingCounter 奇偶性自动交替播放以提升视觉丰富度
    // Pick StyleA (Hun_Rope_Swing_1) or StyleB (Hun_Rope_Swing_2) per rope preference or alternating.
    FName Clip = TEXT("StyleA");
    if (Rope->PreferredStyle == 2 && GetMotions().Contains(TEXT("StyleB")))
        Clip = TEXT("StyleB");
    else if (Rope->PreferredStyle == 1 && GetMotions().Contains(TEXT("StyleA")))
        Clip = TEXT("StyleA");
    else if ((SwingCounter % 2 == 1) && GetMotions().Contains(TEXT("StyleB")))
        Clip = TEXT("StyleB");

    // 获取对应风格的烘焙轨道及角色动画实例，校验资源完整性
    const auto *Track = GetMotions().Find(Clip);
    auto *Anim = Pawn->GetMesh()->GetAnimInstance();
    if (!Track || !Track->Animation || Track->Samples.Num() < 2 || !Anim)
        return false;

    // 将源动画序列包装为动态蒙太奇在 DefaultSlot 槽位播放（0.08s 淡入、0.14s 淡出、单次播放，起始时间为首帧烘焙源时间）
    auto *Next = Anim->PlaySlotAnimationAsDynamicMontage(Track->Animation, TEXT("DefaultSlot"), 0.08f, 0.14f, 1.f, 1,
                                                         -1.f, Track->Samples[0].SourceTime);
    if (!Next)
        return false;
    // 禁用自动淡出并把播放速率冻结为 0：由 TickComponent 按 120 Hz 采样表手动驱动 Montage_SetPosition
    Next->bEnableAutoBlendOut = false;
    Anim->Montage_SetPlayRate(Next, 0.f);

    // 记录起跳瞬间的角色脚底世界坐标作为空间变形起点 StartRootWorld
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    StartRootWorld = Pawn->GetActorLocation() - FVector::UpVector * Half;

    // 在对岸终点锚点 EndAnchor 处发射垂直射线探测真实平台地板高度，确保角色落地时双脚严丝合缝贴合平台 B 地面
    // Probe exact landing floor at EndAnchor so feet always plant flush on Platform B!
    FCollisionQueryParams Query(SCENE_QUERY_STAT(RopeSwingLand), false, Pawn);
    FHitResult FloorHit;
    // 默认先以 EndAnchor 为保底落点
    DestRootWorld = EndAnchor;
    // 从 EndAnchor 上方 140 cm 向下探测至下方 160 cm；命中非穿透且法线 Z > 0.72（坡度约 44° 以内较平坦表面）时采用实测交点
    if (GetWorld()->LineTraceSingleByChannel(FloorHit, EndAnchor + FVector::UpVector * 140.0,
                                             EndAnchor - FVector::UpVector * 160.0, ECC_Visibility, Query) &&
        !FloorHit.bStartPenetrating && FloorHit.ImpactNormal.Z > 0.72f)
    {
        DestRootWorld = FloorHit.ImpactPoint;
    }
    // 落脚目标高度微抬 2.0 cm 作为鞋底防穿模安全裕量
    DestRootWorld.Z += 2.0;

    // 构造荡跃局部水平坐标系：SwingForward 从起跳点指向目标落点，SwingRight = Up × SwingForward
    SwingForward = (DestRootWorld - StartRootWorld).GetSafeNormal2D();
    // 极端情况下起终点水平重合时回退为角色当前朝向
    if (SwingForward.IsNearlyZero())
        SwingForward = Pawn->GetActorForwardVector().GetSafeNormal2D();
    SwingRight = FVector::CrossProduct(FVector::UpVector, SwingForward).GetSafeNormal();
    // 记录起步偏航角与对岸目标偏航角，用于前 0.35 秒平滑转向对齐
    InitialYaw = Pawn->GetActorRotation().Yaw;
    TargetYaw = SwingForward.Rotation().Yaw;

    // 锁存本次荡绳上下文并复位单次事件标志，递增交替风格计数器
    Montage = Next;
    ActiveRope = Rope;
    Action = Clip;
    Clock = 0.f;
    bRopeGrabbed = false;
    bRopeReleased = false;
    ++SwingCounter;

    // 清零原有移动速度并禁用内置 CharacterMovement（置为 MOVE_None），由本组件接管精确轨迹控制
    Pawn->GetCharacterMovement()->StopMovementImmediately();
    Pawn->GetCharacterMovement()->DisableMovement();
    // 激活组件每帧 Tick 并切入 Swinging 状态
    SetComponentTickEnabled(true);
    State = ERopeSwingState::Swinging;
    return true;
}

// TickComponent：荡绳激活期间的每帧驱动逻辑（动画步进、抓放事件触发、两段式空间变形与提前取消）
void URopeSwingComponent::TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick)
{
    // 调用父类 TickComponent
    Super::TickComponent(Delta, Type, Tick);
    // 获取动画实例与当前风格轨道，若角色、蒙太奇或采样表任一异常则立即安全退出
    auto *Anim = Pawn ? Pawn->GetMesh()->GetAnimInstance() : nullptr;
    const auto *Track = GetMotions().Find(Action);
    if (!Pawn || !Anim || !Montage || !Anim->Montage_IsActive(Montage) || !Track || Track->Samples.Num() < 2)
    {
        Finish();
        return;
    }

    // 按 120 Hz 频率推进采样游标并钳制到尾帧，插值采样并手动同步蒙太奇时间位置
    const int32 LastIdx = Track->Samples.Num() - 1;
    Clock = FMath::Min(Clock + Delta * 120.f, float(LastIdx));
    const FRopeSwingSample S = SampleTrack(*Track, Clock);
    Anim->Montage_SetPosition(Montage, S.SourceTime);

    // 精确复刻 PBZ 的 RopeSwing.Grab 与 RopeSwing.Release 手部锁定通知事件：
    // Trigger exact PBZ RopeSwing.Grab and RopeSwing.Release hand-lock events!
    // 当源动画到达抓绳时间 GrabTime 时，通知绳索锁定角色骨骼网格的双手位置
    if (!bRopeGrabbed && S.SourceTime >= Track->GrabTime && IsValid(ActiveRope))
    {
        bRopeGrabbed = true;
        ActiveRope->BeginGrab(Pawn->GetMesh());
    }
    // 当源动画到达撒手时间 ReleaseTime 时，通知绳索释放手锁并转入阻尼单摆物理摆动
    if (bRopeGrabbed && !bRopeReleased && S.SourceTime >= Track->ReleaseTime && IsValid(ActiveRope))
    {
        bRopeReleased = true;
        ActiveRope->ReleaseGrab();
    }

    // 取出首帧基准样本 S0，以及着陆瞬间（TouchdownTime）对应的基准样本 ST
    const FRopeSwingSample &S0 = Track->Samples[0];
    const int32 TouchIdx = FindSampleIndexByTime(*Track, Track->TouchdownTime);
    const FRopeSwingSample &ST = Track->Samples[TouchIdx];

    // 准备角色胶囊体半高、脚底目标坐标 RootPos 以及碰撞扫掠开关
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    FVector RootPos = StartRootWorld;
    bool bSweep = false;

    // ========================================================================
    // 两段式根运动空间变形（Motion Warping）
    // ========================================================================
    if (S.SourceTime <= ST.SourceTime)
    {
        // 阶段 A（空中飞跃段：助跑起跳 -> 抓绳荡跃 -> 松手着陆）：
        // 将动画原轨迹平滑变形对齐到 StartRootWorld -> DestRootWorld，兼容任意跨度与平台高低差
        // Warp takeoff -> rope swing -> release landing cleanly from StartRootWorld to DestRootWorld!
        // 计算原动画从起跳到触地的总前向跨度 SpanY（下限 1.0 cm 防除零）
        const double SpanY = FMath::Max(1.0, double(ST.Root.Y - S0.Root.Y));
        // 将当前帧前向位移归一化为进距比例 u ∈ [0, 1]
        const double u = FMath::Clamp(double(S.Root.Y - S0.Root.Y) / SpanY, 0.0, 1.0);
        // 提取竖直弧线残差 ArcZ：当前动画高度减去起止点线性基线高度，保留起跳腾空与悬荡最低点的自然弧度
        const double ArcZ = double(S.Root.Z) - FMath::Lerp(double(S0.Root.Z), double(ST.Root.Z), u);
        // 提取侧向摆动残差 Lat：当前动画 X 偏移减去起止点线性基线，保留角色起跳扭身与侧摆韵律
        const double Lat = double(S.Root.X) - FMath::Lerp(double(S0.Root.X), double(ST.Root.X), u);

        // 水平位置由 StartRootWorld 到 DestRootWorld 按 u 线性插值，并叠加侧向残差
        // （注意 UE 骨骼根运动导出坐标系约定 +Y 为前进、+X 为左侧，因此施加侧偏时沿 -SwingRight 方向）
        const FVector FlatPos = FMath::Lerp(StartRootWorld, DestRootWorld, u) - SwingRight * Lat;
        // 基准高度用 SmoothStep(0, 1, u) S 型平滑曲线连接起止平台高度差，使不同高度平台间过渡自然
        const double SmoothZ = FMath::Lerp(StartRootWorld.Z, DestRootWorld.Z, FMath::SmoothStep(0.0, 1.0, u));
        // 合成最终世界脚底坐标：水平变形坐标 + 平滑基准高度 + 原动画弧线残差 ArcZ
        RootPos = FVector(FlatPos.X, FlatPos.Y, SmoothZ + ArcZ);
    }
    else
    {
        // 阶段 B（触地后收步段）：角色双脚已踏上目标平台，按原始动画增量播放落地缓冲前冲收步
        // Post-touchdown combat landing step settle on destination platform!
        // 计算当前帧相对着陆基准帧 ST 的前向与侧向位移增量
        const double PostFwd = double(S.Root.Y - ST.Root.Y);
        const double PostLat = double(S.Root.X - ST.Root.X);
        // 以实测目标平台落点 DestRootWorld 为锚点叠加落地收步位移
        RootPos = DestRootWorld + SwingForward * PostFwd - SwingRight * PostLat;
        // 高度取 Max(0, ...) 仅允许相对地面抬升、禁止下沉穿地
        RootPos.Z = DestRootWorld.Z + FMath::Max(0.0, double(S.Root.Z - ST.Root.Z));
        // 地面收步阶段开启胶囊体碰撞扫掠，防止角色冲出狭小平台撞穿墙体
        bSweep = true;
    }

    // 偏航角平滑转向：在开场前 0.35 秒内通过 SmoothStep 曲线沿最短角差从 InitialYaw 顺滑转向对岸 TargetYaw
    const float TurnAlpha = FMath::SmoothStep(0.f, 0.35f, S.SourceTime - S0.SourceTime);
    const float Yaw = InitialYaw + FMath::FindDeltaAngleDegrees(InitialYaw, TargetYaw) * TurnAlpha;

    // 脚底基准点抬升胶囊体半高 Half 得到胶囊体中心，写入世界位置与水平朝向（保持直立 Pitch=0, Roll=0）
    FHitResult Hit;
    Pawn->SetActorLocationAndRotation(RootPos + FVector::UpVector * Half, FRotator(0.f, Yaw, 0.f), bSweep, &Hit);

    // 落地提前取消判定：已越过着陆点 ST 且到达 CancelTime 后，只要玩家输入移动方向就立即结束收招恢复自由操控
    if (S.SourceTime > ST.SourceTime && Track->CancelTime >= 0.f && S.SourceTime >= Track->CancelTime &&
        UTraversalCoordinatorComponent::HasMoveInput(Pawn))
    {
        Finish();
        return;
    }
    // 动画完整播至尾帧时正常结束荡绳流程
    if (Clock >= float(LastIdx))
    {
        Finish();
        return;
    }
}

// Finish：结束荡绳并执行完整状态清理，安全将角色控制权交还给 CharacterMovementComponent
void URopeSwingComponent::Finish()
{
    // 防御性清理：若因异常中断退出时绳索仍处于已抓握但未释放状态，强制补调 ReleaseGrab 防止绳索永久卡死在手上
    if (bRopeGrabbed && !bRopeReleased && IsValid(ActiveRope))
        ActiveRope->ReleaseGrab();
    // 复位抓放标记并清空当前绳索引用
    bRopeGrabbed = false;
    bRopeReleased = false;
    ActiveRope = nullptr;

    // 若宿主角色仍有效，淡出停止蒙太奇并恢复角色移动模式
    if (Pawn)
    {
        // 以 0.15 秒淡出时间平滑停止动态蒙太奇，过渡回常规移动动画状态机
        if (auto *Anim = Pawn->GetMesh()->GetAnimInstance())
            Anim->Montage_Stop(0.15f, Montage);
        // 若移动模式仍为之前 DisableMovement() 设定的 MOVE_None，切回 MOVE_Falling（若正贴地则下一帧会自动切回 MOVE_Walking）
        if (Pawn->GetCharacterMovement()->MovementMode == MOVE_None)
            Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    }
    // 清空临时引用、状态机复位为 Idle，并关闭组件 Tick 恢复零开销待机
    Montage = nullptr;
    Action = NAME_None;
    State = ERopeSwingState::Idle;
    SetComponentTickEnabled(false);
    CompleteTraversal();
}
