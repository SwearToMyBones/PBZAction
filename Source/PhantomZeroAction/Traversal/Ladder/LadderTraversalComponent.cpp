// 文件说明：实现 ULadderTraversalComponent 梯子攀爬系统，涵盖多方位交互检测（正面/背面/顶部）、无缝循环攀爬、下爬中途急停、背面绕杆轨迹与相机弹簧臂平滑过渡
// 首先包含本文件对应的头文件
#include "Traversal/Ladder/LadderTraversalComponent.h"
// 引入梯子场景对象类定义
#include "Traversal/Ladder/LadderActor.h"
// 引入梯子动作配置数据资产与剪辑结构
#include "Traversal/Ladder/LadderMotionProfile.h"
// 引入跑酷动作协调器组件，防止与其他跑酷动作冲突
#include "Core/TraversalCoordinatorComponent.h"
// 引入角色基类 ACharacter
#include "GameFramework/Character.h"
// 引入骨骼网格体组件类定义
#include "Components/SkeletalMeshComponent.h"
// 引入动画蓝图实例类定义，用于播放和手动定位动态蒙太奇
#include "Animation/AnimInstance.h"
// 引入动画蒙太奇类定义
#include "Animation/AnimMontage.h"
// 引入动画序列类定义
#include "Animation/AnimSequence.h"
// 引入胶囊体碰撞组件类定义，用于获取角色半高、半径及忽略梯子碰撞
#include "Components/CapsuleComponent.h"
// 引入骨骼网格体组件类定义（保持原文件既有包含顺序）
#include "Components/SkeletalMeshComponent.h"
// 引入 TActorIterator 迭代器，用于遍历世界中的所有梯子对象
#include "EngineUtils.h"
// 引入角色移动组件，用于接管和恢复地面移动模式
#include "GameFramework/CharacterMovementComponent.h"
// 引入相机弹簧臂组件，用于在攀爬期间缩短臂长、开启相机延迟并在下梯后平滑恢复
#include "GameFramework/SpringArmComponent.h"

// 构造函数：开启 Tick 支持，但开局处于地面态时先关闭 Tick 以减少开销
ULadderTraversalComponent::ULadderTraversalComponent()
{
    // 允许组件接收每帧 Tick 回调
    PrimaryComponentTick.bCanEverTick = true;
    // 初始默认禁用 Tick，直到上梯交互时再启用
    PrimaryComponentTick.bStartWithTickEnabled = false;
}

// 游戏开始初始化：缓存所属角色并确立组件间的 Tick 先后顺序
void ULadderTraversalComponent::BeginPlay()
{
    // 调用父类 BeginPlay
    Super::BeginPlay();
    // 校验并缓存所属的 ACharacter 指针
    Character = CastChecked<ACharacter>(GetOwner());
    // 确保本组件在角色移动组件之后更新，避免被普通移动覆盖位置
    AddTickPrerequisiteComponent(Character->GetCharacterMovement());
    // 确保角色骨骼网格体在本组件之后更新，使本帧设定的动画时间与角色位姿当帧同步渲染
    Character->GetMesh()->AddTickPrerequisiteComponent(this);
}

// 组件销毁或关卡卸载时清理：若仍挂在梯子上则主动释放恢复状态
void ULadderTraversalComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    // 若非地面状态，先执行释放逻辑以还原碰撞忽略和相机参数
    if (State != ELadderState::Ground)
        Release();
    // 调用父类 EndPlay
    Super::EndPlay(Reason);
}

// 查找角色脚下附近最合适的可交互梯子，并通过引用参数返回是否顶部进入（bTop）以及背面侧向（SelectedSide）
ALadderActor *ULadderTraversalComponent::FindInteraction(bool &bTop, int32 &SelectedSide) const
{
    // 仅在地面常态下允许搜索并触发上梯交互
    if (State != ELadderState::Ground)
        return nullptr;
    // 校验动作配置有效、角色有效、没有其他正在进行的跑酷动作，且角色正稳稳站在地面上
    if (!Profile || !Character || UTraversalCoordinatorComponent::ActiveOn(Character) != ETraversalAction::None ||
        !Character->GetCharacterMovement()->IsMovingOnGround())
        return nullptr;
    // 计算角色脚底的世界坐标：胶囊体中心向下减去缩放后的胶囊体半高
    const FVector Feet = Character->GetActorLocation() -
                         FVector::UpVector * Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    // 最大允许的水平交互距离设为 110cm，使用平方距离进行比较避免开方运算
    double Best = FMath::Square(110.);
    // 记录当前找到的最优梯子指针
    ALadderActor *BestLadder = nullptr;
    // 遍历当前世界中的所有 ALadderActor 实例
    for (TActorIterator<ALadderActor> It(GetWorld()); It; ++It)
    {
        // 将角色脚底世界坐标变换到该梯子的局部坐标系中，便于按梯子自身朝向判断方位
        const FVector Local = It->GetActorTransform().InverseTransformPosition(Feet);
        // 若脚底高度与顶部平台顶面高度（DeckHeight）相差小于 24cm，则判定为顶部交互
        const bool Top = FMath::Abs(Local.Z - It->DeckHeight()) < 24.;
        // 若不在顶部且角色位于梯子后侧（局部 X > 0），判定为底部背面绕侧入梯
        const bool Rear = !Top && Local.X > 0.;
        // 背面入梯时根据局部 Y 符号决定从右侧（+1）还是左侧（-1）绕杆；正面/顶部则为 0
        const int32 Side = Rear ? (Local.Y >= 0. ? 1 : -1) : 0;
        // 正面与顶部保持原有的训练场标准落点交互区（Landing）；背面入梯则以梯后偏移点 (100, Side * 65, 0) 作为基准交互点
        const FVector Approach =
            Rear ? It->GetActorTransform().TransformPosition(FVector(100, Side * 65, 0)) : It->Landing(Top);
        // 计算角色脚底相对于交互基准点的世界偏移向量
        const FVector Delta = Feet - Approach;
        // 过滤非法位置：
        // 1. 顶部交互时角色必须在平台一侧（不能悬空在梯子正面 Local.X < 0）；
        // 2. 横向偏移不能超出梯宽容差（背面允许 110cm，正面/顶部允许 72cm）；
        // 3. 竖直高度差不得超过 24cm；
        // 4. 水平距离平方必须严格小于当前最佳值 Best
        if ((Top && Local.X < 0) || FMath::Abs(Local.Y) > (Rear ? 110. : 72.) || FMath::Abs(Delta.Z) > 24 ||
            Delta.SizeSquared2D() >= Best)
            continue;
        // 记录更近的候选梯子及其交互方位参数
        BestLadder = *It;
        bTop = Top;
        SelectedSide = Side;
        Best = Delta.SizeSquared2D();
    }
    // 返回最近且符合条件的梯子指针（未找到返回 nullptr）
    return BestLadder;
}

// 尝试与附近梯子开始交互并播放对应的入梯动画
bool ULadderTraversalComponent::TryInteract()
{
    return RequestTraversal();
}

bool ULadderTraversalComponent::StartTraversal()
{
    // 准备接收顶部标志与背面侧向标志
    bool bTop = false;
    int32 SelectedSide = 0;
    // 搜索当前最合适的交互梯子
    ALadderActor *Candidate = FindInteraction(bTop, SelectedSide);
    // 若周围无可交互梯子则返回失败
    if (!Candidate)
        return false;
    // 绑定目标梯子与背面入梯侧向标记
    Ladder = Candidate;
    RearSide = SelectedSide;
    // 默认按顶部或底部正面选择入口动作名（"EnterTop" 或 "EnterBottom"）
    FName Entry = bTop ? TEXT("EnterTop") : TEXT("EnterBottom");
    // 顶部入梯从最高档 Steps 开始，底部正面入梯从第 0 档开始
    Step = bTop ? Ladder->Steps : 0;
    // 如果是从梯子底部背面绕入，根据角色是否处于奔跑状态及左右侧挑选专用的背面绕杆入梯动画
    if (RearSide)
    {
        // 读取角色移动组件以判断当前是否正在奔跑
        const auto *Movement = Character->GetCharacterMovement();
        // 水平速度平方 > 9（即速度 > 3cm/s）且当前有持续加速度输入时，判定为跑动中切入（bCycle = true）
        const bool bCycle =
            Movement->Velocity.SizeSquared2D() > 9.f && !Movement->GetCurrentAcceleration().IsNearlyZero();
        // 说明：原技能（GA）资源中 Left 片段实际对应的是 BottomBackRightFinish 收尾，反之亦然，
        // 因此 RearSide > 0 选用 Left 变体，RearSide < 0 选用 Right 变体，并区分奔跑（_Run）与站立版本
        Entry = RearSide > 0 ? (bCycle ? TEXT("Start_BottomBack_Left_Run") : TEXT("Start_BottomBack_Left"))
                             : (bCycle ? TEXT("Start_BottomBack_Right_Run") : TEXT("Start_BottomBack_Right"));
    }
    // 在动作配置表中查找选定的入口剪辑
    const auto *Track = Profile->Clips.Find(Entry);
    // 若配置缺失，清空梯子绑定并返回失败
    if (!Track)
    {
        Ladder = nullptr;
        return false;
    }
    // 背面入梯动作本身带有一定的初始攀升高度（SourceRise），据此换算结束时实际落到的起始档位 Step：
    // (SourceRise - 第0档局部高度) / 横档间距，四舍五入并钳制在 [0, Steps] 内
    if (RearSide)
        Step =
            FMath::Clamp(FMath::RoundToInt((Track->SourceRise -
                                            Ladder->GetActorTransform().InverseTransformPosition(Ladder->Hold(0)).Z) /
                                           Ladder->RungSpacing),
                         0, Ladder->Steps);
    // 初始化目标档位、标准跨档数与入梯结束时的左右手高位状态
    TargetStep = Step;
    FullStepCount = 1;
    bLeftHigh = Track->bLeftHighAtEnd;
    // 若角色挂载了相机弹簧臂（USpringArmComponent），保存原参数并在爬梯期间开启相机平滑滞后（CameraLag）
    if (auto *Boom = Character->FindComponentByClass<USpringArmComponent>())
    {
        // 仅在尚未保存地面臂长时记录原始臂长，避免连贯上下梯时覆盖真实的地面默认值
        if (!GroundCameraArm.IsSet())
            GroundCameraArm = Boom->TargetArmLength;
        // 备份原先的相机滞后开关状态，退出梯子时原样还原
        bHadCameraLag = Boom->bEnableCameraLag;
        // 强制开启相机滞后，让上下攀爬时镜头柔和跟随不生硬抖动
        Boom->bEnableCameraLag = true;
    }
    // 立即清零移动速度并关闭常规物理移动模式，由本组件接管角色轨迹
    Character->GetCharacterMovement()->StopMovementImmediately();
    Character->GetCharacterMovement()->DisableMovement();
    // 让角色胶囊体在移动扫掠时暂时忽略该梯子，防止贴近梯身或绕杆时被梯子自身碰撞卡住
    Character->GetCapsuleComponent()->IgnoreActorWhenMoving(Ladder, true);
    // 启动入梯动画，目标位置为起始档位对应的握持点 Hold(Step)；若播放失败则立即清理回滚
    if (!Play(Entry, ELadderState::Entering, Ladder->Hold(Step)))
    {
        Release();
        return false;
    }
    // 开启组件每帧 Tick 开始驱动攀爬逻辑
    SetComponentTickEnabled(true);
    return true;
}

// 播放指定的梯子动作剪辑并切换状态与目标位置
bool ULadderTraversalComponent::Play(FName Name, ELadderState Next, FVector Destination)
{
    // 查找动作配置数据并获取角色动画实例
    const auto *Track = Profile->Clips.Find(Name);
    UAnimInstance *Anim = Character->GetMesh()->GetAnimInstance();
    // 校验剪辑、动画实例、动画序列、采样点数（>= 2）以及时长（> 0）均有效
    if (!Track || !Anim || !Track->Animation || Track->Samples.Num() < 2 || Track->Duration <= 0)
        return false;
    // 循环无缝衔接优化：如果当前已经在 Climbing 状态且要续播的还是同一个动画资源，且当前蒙太奇仍然激活，
    // 则直接复用现有动态蒙太奇只重置播放位置，避免重新创建蒙太奇产生淡入淡出接缝抖动
    const bool bContinueLoop = Next == ELadderState::Climbing && State == Next && Montage &&
                               Montage->GetFirstAnimReference() == Track->Animation && Anim->Montage_IsActive(Montage);
    // 需要切换新动画或首次播放时，创建新的动态蒙太奇
    if (!bContinueLoop)
    {
        // 在 "DefaultSlot" 插槽上播放动态蒙太奇，起点为首个采样点的源时间 Samples[0].W
        UAnimMontage *NewMontage = Anim->PlaySlotAnimationAsDynamicMontage(
            Track->Animation, TEXT("DefaultSlot"), Track->BlendIn, Track->BlendOut, 1.f, 1, -1.f, Track->Samples[0].W);
        // 播放失败直接返回 false
        if (!NewMontage)
            return false;
        // 禁用末尾自动淡出，防止在换档瞬间意外退回地面站姿
        NewMontage->bEnableAutoBlendOut = false;
        // 将自动播放速率设为 0，由 TickComponent 每帧手动驱动动画时间
        Anim->Montage_SetPlayRate(NewMontage, 0.f);
        // 保存当前蒙太奇句柄
        Montage = NewMontage;
    }
    // 将蒙太奇位置精确定位到起始采样点的源动画时间
    Anim->Montage_SetPosition(Montage, Track->Samples[0].W);
    // 更新当前动作名、状态并归零段内计时器
    Action = Name;
    State = Next;
    Elapsed = 0;
    // 记录起播时的角色偏航角与世界坐标，作为本段位置/旋转插值的起点
    StartingYaw = Character->GetActorRotation().Yaw;
    Start = Character->GetActorLocation();
    // 计算胶囊体中心终点：目标脚部基准点向上偏移（缩放后胶囊体半高 + 2cm 安全间隙）
    End = Destination + FVector::UpVector * (Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f);
    return true;
}

// 抵达一个目标横档后的衔接处理：若持续有上下输入则直接连爬，否则进入梯上静止待机
void ULadderTraversalComponent::Hold()
{
    // 将当前所处档位正式推进到刚刚到达的 TargetStep
    Step = TargetStep;
    // 如果玩家仍推着上/下方向键（输入绝对值 >= 0.2 死区），立刻决策下一段攀爬或上下梯，不插入停顿
    if (FMath::Abs(Input) >= .2f)
    {
        Decide();
        return;
    }
    // 无有效输入时，按当前左右手高位状态播放 "IdleL" 或 "IdleR" 待机循环动画；失败则安全释放
    if (!Play(bLeftHigh ? TEXT("IdleL") : TEXT("IdleR"), ELadderState::Holding, Ladder->Hold(Step)))
        Release();
}

// 根据当前上下方向输入 Input 决定继续向上爬、向下爬，或从顶端/底端退出梯子
void ULadderTraversalComponent::Decide()
{
    // 输入量在死区 [-0.2, 0.2] 内时不执行动作切换
    if (FMath::Abs(Input) < 0.2f)
        return;
    // 判断输入方向：正值表示向上爬，负值表示向下爬
    const bool bUp = Input > 0;
    // 边界检查：已在最顶档还继续按上，或已在最底档（0）还继续按下时，触发退出梯子动作
    if ((bUp && Step == Ladder->Steps) || (!bUp && Step == 0))
    {
        // 顶部退出按左右手高位选择 "ExitTopL" 或 "ExitTopR"，底部退出统一使用 "ExitBottom"
        const FName Clip = bUp ? (bLeftHigh ? TEXT("ExitTopL") : TEXT("ExitTopR")) : TEXT("ExitBottom");
        // 向对应顶部平台或底部地面的 Landing 点播放退出动画；失败则直接释放
        if (!Play(Clip, ELadderState::Exiting, Ladder->Landing(bUp)))
            Release();
        return;
    }
    // 梯身中段攀爬：向上按左右手交替选择 "FastUpL"/"FastUpR"，向下统一选用 "FastDown"
    const FName Clip = bUp ? (bLeftHigh ? TEXT("FastUpL") : TEXT("FastUpR")) : TEXT("FastDown");
    // 查找所选攀爬动作剪辑
    const auto *Track = Profile->Clips.Find(Clip);
    if (!Track)
    {
        Release();
        return;
    }
    // 根据该动画录制的竖直爬升量除以横档间距，计算单次完整动画对应的标准跨越档数（至少 1 档）
    FullStepCount = FMath::Max(1, FMath::RoundToInt(FMath::Abs(Track->SourceRise) / Ladder->RungSpacing));
    if (bUp)
    {
        // 向上攀爬时将剩余横档数均匀分配到若干次完整动作段（Bounds）中，
        // 避免倒数第二段爬得太满导致最后一段只剩极微小高度而显得动作原地空挥
        const int Remaining = Ladder->Steps - Step;
        const int Bounds = FMath::Max(1, FMath::RoundToInt(float(Remaining) / FullStepCount));
        TargetStep = Step + FMath::DivideAndRoundNearest(Remaining, Bounds);
    }
    else
    {
        // 向下攀爬时直接减去一个完整动画档数，并钳制不低于最底档 0
        TargetStep = FMath::Max(0, Step - FullStepCount);
    }
    // 启动攀爬动画并朝目标档位握持点移动；失败则释放回地面
    if (!Play(Clip, ELadderState::Climbing, Ladder->Hold(TargetStep)))
        Release();
}

// 每帧更新：驱动相机臂平滑缩放、同步蒙太奇时间、计算梯上移动与背面绕杆曲线并处理状态流转
void ULadderTraversalComponent::TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick)
{
    // 调用父类 TickComponent
    Super::TickComponent(Delta, Type, Tick);
    // 查找角色身上的相机弹簧臂组件，用于动态拉近或恢复视距
    auto *Boom = Character->FindComponentByClass<USpringArmComponent>();
    if (!Boom)
    {
        // 若角色没有弹簧臂组件，清空记录的地面臂长；若此时已在地面态则可直接关闭 Tick
        GroundCameraArm.Reset();
        if (State == ELadderState::Ground)
            SetComponentTickEnabled(false);
    }
    else if (GroundCameraArm.IsSet())
    {
        // 取出上梯前记录的原始地面相机臂长
        const float Arm = GroundCameraArm.GetValue();
        // 地面态目标是恢复原始臂长 Arm；在梯子上时将臂长限制在不超过 330cm 以获得紧凑贴身的攀爬视角
        const float Target = State == ELadderState::Ground ? Arm : FMath::Min(Arm, 330.f);
        // 使用帧率无关的指数阻尼插值（alpha = 1 - e^(-8 * Delta)）平滑调整弹簧臂长度
        Boom->TargetArmLength = FMath::Lerp(Boom->TargetArmLength, Target, 1.f - FMath::Exp(-8.f * Delta));
        // 若已回到地面且弹簧臂长度已非常接近原始值（误差 <= 0.25cm），直接对齐终点、重置记录并彻底关闭 Tick
        if (State == ELadderState::Ground && FMath::IsNearlyEqual(Boom->TargetArmLength, Arm, .25f))
        {
            Boom->TargetArmLength = Arm;
            GroundCameraArm.Reset();
            SetComponentTickEnabled(false);
        }
    }
    // 如果已回到地面（本帧仅用于完成相机臂平滑复位），跳过后续所有攀爬逻辑
    if (State == ELadderState::Ground) return;
    // 处于暂停速率的跑酷动态蒙太奇在动画系统中仍属于 Active 状态；
    // 若被其他高优先级蒙太奇（如受击/技能）打断覆盖，Montage_IsActive 会返回 false，此时说明已失去姿态控制权。
    UAnimInstance *Anim = Character->GetMesh()->GetAnimInstance();
    if (!IsValid(Ladder) || !Anim || !Montage || !Anim->Montage_IsActive(Montage))
    {
        Release();
        return;
    }
    // 获取当前正在播放的梯子剪辑配置
    const auto &Track = Profile->Clips.FindChecked(Action);
    // 累加当前剪辑已播放的游戏时间
    Elapsed += Delta;
    // 在梯上待机（Holding）状态下对时间取模，实现无缝循环播放
    if (State == ELadderState::Holding)
        Elapsed = FMath::Fmod(Elapsed, Track.Duration);
    // 按当前耗时采样轨迹数据（X=前向进度，Y=竖直进度，Z=根骨骼偏航角，W=源动画时间）
    const FVector4 Sample = Track.Sample(Elapsed);
    // 强制将蒙太奇定格到本帧对应的源动画时刻
    Anim->Montage_SetPosition(Montage, Sample.W);
    // 待机状态下每帧检查是否有新的上下攀爬输入，有则立即起爬，无则保持原地
    if (State == ELadderState::Holding)
    {
        Decide();
        return;
    }
    // 默认竖直插值进度取自采样点的 Y 分量
    double ZAlpha = Sample.Y;
    // 判断本段动作是否已播满完整时长
    bool bFinished = Elapsed >= Track.Duration;
    // 针对向下快爬（FastDown）支持中途松手就近停档：
    if (State == ELadderState::Climbing && Action == TEXT("FastDown"))
    {
        // 计算到目前为止已经累计下降的连续档数 Travel
        const double Travel = FMath::Max(0., ZAlpha * FullStepCount);
        // 如果玩家松开了向下输入（Input > -0.2f），动态将目标档位缩短为前方最近的整数横档（向上取整）
        if (Input > -.2f)
        {
            const int NextRung = FMath::Clamp(FMath::CeilToInt(Travel), 1, Step - TargetStep);
            TargetStep = Step - NextRung;
            // 同步修正终点高度 End.Z 到新的停靠横档位置
            End.Z = Start.Z - NextRung * Ladder->RungSpacing;
        }
        // 将实际已下降档数重映射到新的起止档差 (Step - TargetStep) 上得到缩放后的竖直进度 ZAlpha
        ZAlpha = FMath::Min(1., Travel / (Step - TargetStep));
        // 若提前抵达新目标档（ZAlpha >= 1），立刻视为本段下降完成
        bFinished |= ZAlpha >= 1.;
    }
    // 水平 XY 坐标按 Sample.X 在起点 Start 与终点 End 之间线性插值
    FVector Position = FMath::Lerp(Start, End, Sample.X);
    // 竖直 Z 坐标单独使用 ZAlpha 在 Start.Z 与 End.Z 之间线性插值
    Position.Z = FMath::Lerp(Start.Z, End.Z, ZAlpha);
    // 判断当前是否正处于底部背面绕侧入梯阶段
    const bool bRearEntry = State == ELadderState::Entering && RearSide != 0;
    if (bRearEntry)
    {
        // 为避免直线插值直接穿过梯身，将位置转换到梯子局部空间中构造绕过侧边竖杆的弧形轨迹：
        const FTransform Frame = Ladder->GetActorTransform();
        FVector Local = Frame.InverseTransformPosition(Position);
        // 读取起点的局部横向坐标 StartY
        const double StartY = Frame.InverseTransformPosition(Start).Y;
        // 计算绕杆外缘的横向安全坐标 Edge：竖杆位置 40cm + 角色胶囊体缩放半径，乘以左右侧向符号 RearSide
        const double Edge = RearSide * (40. + Character->GetCapsuleComponent()->GetScaledCapsuleRadius());
        // 在前 35% 的水平进度内，让角色横向先贴近侧边绕杆外缘（Approach 从 0 增至 1）
        const double Approach = FMath::Clamp(Sample.X / .35, 0., 1.);
        // 在源动画时间进入 FinishWindow 区间后，Finish 从 0 增至 1，将横向位置平滑归中回到梯子正面中心（Y = 0）
        const double Finish = FMath::GetMappedRangeValueClamped(Track.FinishWindow, FVector2D(0., 1.), Sample.W);
        // 综合计算绕杆并归中的局部 Y 坐标
        Local.Y = FMath::Lerp(StartY, Edge, Approach) * (1. - Finish);
        // 将修正后的局部坐标重新转换回世界空间
        Position = Frame.TransformPosition(Local);
    }
    // 退出动作在收尾时需保留动画本身走出平台标记点后的几步自然过渡，因此仅对非 Exiting 状态在结束帧强制对齐到 End
    if (bFinished && State != ELadderState::Exiting)
        Position = End;
    // 计算本帧目标偏航角 Yaw：梯子朝向 + 采样根骨骼偏航角；
    // 背面入梯时减去末帧的根骨骼偏航角，确保动画结束时角色恰好正对梯子攀爬面
    const float Yaw = Ladder->GetActorRotation().Yaw + Sample.Z - (bRearEntry ? Track.Samples.Last().Z : 0.);
    // 在 BlendIn（保底 0.08s）时间内将角色初始朝向 StartingYaw 平滑对齐到目标 Yaw
    const float Align = FMath::Clamp(Elapsed / FMath::Max(Track.BlendIn, 0.08f), 0.f, 1.f);
    // 接收扫掠移动的碰撞结果
    FHitResult Hit;
    // 使用 FindDeltaAngleDegrees 按最短角度路径插值偏航角，并开启扫掠（bSweep = true）移动角色防穿模
    Character->SetActorLocationAndRotation(
        Position, FRotator(0, StartingYaw + Align * FMath::FindDeltaAngleDegrees(StartingYaw, Yaw), 0), true, &Hit);
    // 若被梯子以外的场景障碍物挡住导致偏离目标位置超过 2cm，安全释放角色回地面
    if (Hit.bBlockingHit && !Character->GetActorLocation().Equals(Position, 2.f))
    {
        Release();
        return;
    }
    // 退出梯子状态结束判定：播完整个剪辑，或满足提前取消条件（按住方向键且源时间达到 CancelTime）
    if (State == ELadderState::Exiting)
    {
        const bool bCanResume = bMoveHeld && Track.CancelTime >= 0.f && Sample.W >= Track.CancelTime;
        if (bFinished || bCanResume)
        {
            // 输出详细级别（Verbose）诊断日志，记录退出动作、当前/末帧源时间及移动输入状态
            UE_LOG(LogTemp, Verbose, TEXT("Ladder exit %s source %.3f / %.3f, move %d"),
                   *Action.ToString(), Sample.W, Track.Samples.Last().W, bMoveHeld);
            // 释放回地面移动控制
            Release();
        }
        return;
    }
    // 非退出状态下若本段动作尚未结束，直接返回等待下一帧
    if (!bFinished)
        return;
    // 若刚完成一段上下攀爬，按剪辑结束时的手位记录刷新 bLeftHigh（决定下一次换手方向）
    if (State == ELadderState::Climbing)
        bLeftHigh = Track.bLeftHighAtEnd;
    // 记录本帧超过剪辑总时长的多余零头时间 Remainder，以便带入下一段连爬消除跨帧时间漂移
    const float Remainder = FMath::Max(0.f, Elapsed - Track.Duration);
    // 切换至待机或直接触发下一段连续攀爬
    Hold();
    // 若仍留在梯子上，将溢出余数补入新动作的 Elapsed，确保连续攀爬节奏丝滑不丢帧
    if (State != ELadderState::Ground)
        Elapsed = Remainder;
}

// 退出梯子攀爬状态：还原相机延迟开关、梯子碰撞、淡出动画并交还控制权给 CharacterMovementComponent
void ULadderTraversalComponent::Release()
{
    // 若存在弹簧臂组件，将相机滞后开关恢复为上梯前的原始设置
    if (auto *Boom = Character->FindComponentByClass<USpringArmComponent>())
        Boom->bEnableCameraLag = bHadCameraLag;
    // 恢复角色胶囊体对当前梯子的碰撞检测
    if (IsValid(Ladder))
        Character->GetCapsuleComponent()->IgnoreActorWhenMoving(Ladder, false);
    // 若动态蒙太奇仍在播放，按当前动作配置的 BlendOut 时长柔和淡出停止
    if (Montage && Character->GetMesh()->GetAnimInstance())
        Character->GetMesh()->GetAnimInstance()->Montage_Stop(Profile->Clips.FindChecked(Action).BlendOut, Montage);
    // 清空运行时引用与状态机变量
    Montage = nullptr;
    Ladder = nullptr;
    State = ELadderState::Ground;
    Action = NAME_None;
    // 仅当相机臂长尚未恢复完毕（GroundCameraArm 仍有值）时继续保留 Tick，用于把镜头平滑推回原位
    SetComponentTickEnabled(GroundCameraArm.IsSet());
    // 恢复常规移动组件的下落/接地检测模式（MOVE_Falling）
    Character->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    CompleteTraversal();
}
