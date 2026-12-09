// 文件说明：实现 UWallTraversalComponent 翻墙与跑墙攀爬系统，包含多段射线墙体探测与高度分级、助跑段智能裁剪、低墙高度自适应拉伸、防卡墙安全回退及提前取消/刹车衔接
// 首先包含本文件对应的头文件
#include "Traversal/Wall/WallTraversalComponent.h"
// 引入跑酷动作协调器组件，用于检查动作互斥以及读取玩家是否保持移动输入
#include "Core/TraversalCoordinatorComponent.h"
// 引入角色基类 ACharacter
#include "GameFramework/Character.h"
// 引入骨骼网格体组件类定义
#include "Components/SkeletalMeshComponent.h"
// 引入动画蓝图实例类定义
#include "Animation/AnimInstance.h"
// 引入动画蒙太奇类定义
#include "Animation/AnimMontage.h"
// 引入动画序列类定义
#include "Animation/AnimSequence.h"
// 引入胶囊体碰撞组件类定义，用于获取半高、半径、碰撞形状以及忽略墙体碰撞
#include "Components/CapsuleComponent.h"
// 引入角色移动组件类定义，用于在动作期间停用与恢复地面物理移动
#include "GameFramework/CharacterMovementComponent.h"
// 引入世界类 UWorld，用于发起射线检测（LineTrace）与胶囊体重叠测试（OverlapBlockingTest）
#include "Engine/World.h"

// 构造函数：开启组件 Tick 能力，但默认禁用，进入翻墙/爬墙后才按需开启
UWallTraversalComponent::UWallTraversalComponent()
{
    // 允许组件接收每帧 Tick
    PrimaryComponentTick.bCanEverTick = true;
    // 平时不消耗 Tick 性能，初始关闭
    PrimaryComponentTick.bStartWithTickEnabled = false;
}

// 游戏开始初始化：缓存所属角色并配置严格的 Tick 先后依赖链
void UWallTraversalComponent::BeginPlay()
{
    // 调用父类 BeginPlay
    Super::BeginPlay();
    // 强转并校验所属 Actor 必为 ACharacter
    Pawn = CastChecked<ACharacter>(GetOwner());
    // 确保本组件在 CharacterMovementComponent 之后 Tick，避免常规移动覆盖跑酷位移
    AddTickPrerequisiteComponent(Pawn->GetCharacterMovement());
    // 确保角色骨骼网格体在本组件之后 Tick，使本帧设定的动画进度与角色变换当帧生效
    Pawn->GetMesh()->AddTickPrerequisiteComponent(this);
}

// 组件销毁或退出关卡时的安全清理
void UWallTraversalComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    // 若销毁时仍在翻墙/爬墙过程中，先调用 Finish 还原状态与碰撞
    if (Active())
        Finish();
    // 调用父类 EndPlay
    Super::EndPlay(Reason);
}

// 扫描角色正前方是否存在符合条件的可翻越/可攀爬墙体，按墙体高度和厚度分类并返回对应动作名称
bool UWallTraversalComponent::FindWall(FVector &Edge, FVector &Direction, AActor *&Wall, FName &Clip) const
{
    // 必须角色有效、没有其他正在激活的跑酷动作，且角色正稳稳站在地面上
    if (!Pawn || UTraversalCoordinatorComponent::ActiveOn(Pawn) != ETraversalAction::None ||
        !Pawn->GetCharacterMovement()->IsMovingOnGround())
        return false;
    // 获取角色胶囊体组件与缩放后半高
    const auto *Capsule = Pawn->GetCapsuleComponent();
    const double Half = Capsule->GetScaledCapsuleHalfHeight();
    // 计算角色脚底世界坐标
    const FVector Feet = Pawn->GetActorLocation() - FVector::UpVector * Half;
    // 获取角色当前正面朝向单位向量
    const FVector Facing = Pawn->GetActorForwardVector();
    // 判定角色当前是否处于奔跑态：水平速度平方 > 9（速度 > 3cm/s）且有持续移动加速度输入
    const bool Running = Pawn->GetVelocity().SizeSquared2D() > 9 &&
                         !Pawn->GetCharacterMovement()->GetCurrentAcceleration().IsNearlyZero();
    // 构造碰撞查询参数：带性能统计名 WallTraversal，使用简单碰撞，忽略角色自身
    FCollisionQueryParams Query(SCENE_QUERY_STAT(WallTraversal), false, Pawn);
    // 准备四次射线检测的结果容器：正面墙体 Face、墙顶前沿 Top、墙后落点 Far、上方天花板遮挡 Ceiling
    FHitResult Face, Top, Far, Ceiling;
    // 第 1 步（正面探测）：从脚底上方 65cm（约腰部高度）沿朝向发射水平射线；奔跑探测距离 460cm，站立为 170cm
    const FVector Start = Feet + FVector::UpVector * 65;
    if (!GetWorld()->LineTraceSingleByChannel(Face, Start, Start + Facing * (Running ? 460. : 170.), ECC_Visibility,
                                              Query))
        return false;
    // 取出命中的墙体 Actor，并计算垂直指向墙体内部的水平单位方向（法线反方向并压平到 XY 平面）
    Wall = Face.GetActor();
    Direction = -Face.ImpactNormal.GetSafeNormal2D();
    // 校验墙体必须带有 "TraversalWall" 标签，且角色朝向与入墙方向的点积 >= 0.7（夹角不超过约 45.6 度，确保正面迎墙）
    if (!Wall || !Wall->ActorHasTag(TEXT("TraversalWall")) || FVector::DotProduct(Facing, Direction) < .7)
        return false;
    // 允许攀爬的最大墙高上限（780cm，即 7.8 米）
    const double MaxWallHeight = 780.0;
    // 第 2 步（顶部遮挡探测）：从墙面前 20cm 处竖直向上发射射线至 MaxWallHeight + 40，防止头顶有低矮天花板或屋檐挡路
    const FVector FrontUpStart = Face.ImpactPoint - Direction * 20;
    const double MaxScanZ = GetWorld()->LineTraceSingleByChannel(
                                Ceiling, FrontUpStart, FrontUpStart + FVector::UpVector * (MaxWallHeight + 40),
                                ECC_Visibility, Query)
                                ? Ceiling.ImpactPoint.Z - 5
                                : Feet.Z + MaxWallHeight + 40;
    // 读取墙体的世界轴对齐包围盒，将向下探测墙顶的起点 Z 限制在天花板与“墙体最高点 + 30cm”的较小值，提高精度
    const FBox WallBox = Wall->GetComponentsBoundingBox(false);
    const double TopStartZ = FMath::Min(MaxScanZ, WallBox.Max.Z + 30.0);
    // 若可探测高度不足脚底上方 70cm，说明空间过矮无法上墙
    if (TopStartZ <= Feet.Z + 70)
        return false;
    // 第 3 步（墙顶沿定位）：向墙体内部偏移 5cm，从 TopStartZ 竖直向下发射射线至脚底上方 40cm 处，精确定位墙顶表面高度
    const FVector Above(Face.ImpactPoint.X + Direction.X * 5, Face.ImpactPoint.Y + Direction.Y * 5, TopStartZ);
    if (!GetWorld()->LineTraceSingleByChannel(Top, Above, FVector(Above.X, Above.Y, Feet.Z + 40), ECC_Visibility,
                                              Query) ||
        Top.bStartPenetrating || Top.GetActor() != Wall)
        return false;
    // 组合得到墙顶前沿参考点 Edge（XY 取墙面命中点，Z 取墙顶命中高度）
    Edge = Face.ImpactPoint;
    Edge.Z = Top.ImpactPoint.Z;
    // 计算墙顶相对于角色脚底的净高度差 Rise（单位：厘米）
    const double Rise = Edge.Z - Feet.Z;
    // 第 4 步（墙体厚度/落点探测）：沿入墙方向再深入 150cm、高于墙顶 30cm 处竖直向下探测（深度 Rise + 60），
    // 用以区分厚平台（爬上去站立）与薄矮墙（直接翻越到墙另一侧地面）
    const FVector Probe = Edge + Direction * 150 + FVector::UpVector * 30;
    if (!GetWorld()->LineTraceSingleByChannel(Far, Probe, Probe - FVector::UpVector * (Rise + 60), ECC_Visibility,
                                              Query) ||
        Far.bStartPenetrating)
        return false;
    // 若远端探测依然命中同一墙体且高度与墙顶沿相差不到 25cm，判定为可站立的宽平台（Platform）；否则为可翻越的薄墙
    const bool Platform = Far.GetActor() == Wall && FMath::Abs(Far.ImpactPoint.Z - Edge.Z) < 25;
    // 计算角色探测起点到墙正面的垂直水平距离 Distance
    const double Distance = FVector::DotProduct(Face.ImpactPoint - Start, Direction);
    // 按墙高 Rise 分四个高度档位，结合是否奔跑、是否为平台及允许的起跳距离上限挑选动作 Clip：
    if (Rise >= 80 && Rise < 150)
    {
        // 第一档（0.8m ~ 1.5m 矮墙/低台）：奔跑最大距离 310cm，站立 145cm
        if (Distance > (Running ? 310. : 145.))
            return false;
        // 宽平台选用 LowRun/LowStand 登上，薄墙选用 VaultRun/VaultStand 翻越
        Clip = Platform ? (Running ? TEXT("LowRun") : TEXT("LowStand"))
                        : (Running ? TEXT("VaultRun") : TEXT("VaultStand"));
    }
    else if (Platform && Rise >= 150 && Rise < 265)
    {
        // 第二档（1.5m ~ 2.65m 较高平台）：奔跑最大距离 310cm，站立 145cm，选用 HighRun/HighStand
        if (Distance > (Running ? 310. : 145.))
            return false;
        Clip = Running ? TEXT("HighRun") : TEXT("HighStand");
    }
    else if (Platform && Rise >= 265 && Rise < 480)
    {
        // 第三档（2.65m ~ 4.8m 中墙跑墙上攀）：奔跑最大距离 460cm，站立 170cm，选用 UpMidRun/UpMidStand
        if (Distance > (Running ? 460. : 170.))
            return false;
        Clip = Running ? TEXT("UpMidRun") : TEXT("UpMidStand");
    }
    else if (Platform && Rise >= 480 && Rise <= MaxWallHeight)
    {
        // 第四档（4.8m ~ 7.8m 高墙长距跑墙上攀）：奔跑最大距离 460cm，站立 170cm，选用 UpHighRun/UpHighStand
        if (Distance > (Running ? 460. : 170.))
            return false;
        Clip = Running ? TEXT("UpHighRun") : TEXT("UpHighStand");
    }
    else
        // 高度不在任何合法档位内（或高薄墙无法翻越），判定失败
        return false;
    // 若是薄墙翻越（非平台），要求墙体另一侧的落脚地面高度与起跳前脚底高度基本齐平（误差 <= 8cm）
    if (!Platform && FMath::Abs(Far.ImpactPoint.Z - Feet.Z) > 8)
        return false;
    // 第 5 步（落点净空校验）：计算终点落脚处胶囊体中心 Landing，确认 Motions 表中配置了该 Clip
    // 且落点处放得下角色整个胶囊体（无阻挡重叠，防止翻墙后卡进墙后物体内）
    const FVector Landing = Far.ImpactPoint + FVector::UpVector * (Half + 2);
    return Motions.Contains(Clip) && !GetWorld()->OverlapBlockingTestByChannel(Landing, FQuat::Identity, ECC_Pawn,
                                                                               Capsule->GetCollisionShape(), Query);
}

// 在 "DefaultSlot" 插槽上为指定墙面动作创建并启动暂停式动态蒙太奇，起点为源动画时间 Time
bool UWallTraversalComponent::Play(FName Clip, float Time)
{
    // 查找对应轨迹数据并获取角色动画蓝图实例
    const auto *Track = Motions.Find(Clip);
    auto *Anim = Pawn->GetMesh()->GetAnimInstance();
    // 校验轨迹、动画资产、采样点数（至少 2 点）与动画实例均有效
    if (!Track || !Track->Animation || Track->Samples.Num() < 2 || !Anim)
        return false;
    // 播放动态蒙太奇：淡入 0.09s，淡出 0.15s，播放倍率 1，循环 1 次，从源动画时间 Time 处切入
    auto *Next =
        Anim->PlaySlotAnimationAsDynamicMontage(Track->Animation, TEXT("DefaultSlot"), .09f, .15f, 1, 1, -1, Time);
    if (!Next)
        return false;
    // 禁止蒙太奇播完后自动淡出，避免交接瞬间动作突兀跳回站姿
    Next->bEnableAutoBlendOut = false;
    // 将蒙太奇自动播放速率设为 0，改由 TickComponent 按 120Hz 采样帧精确同步
    Anim->Montage_SetPlayRate(Next, 0);
    // 记录活动蒙太奇、动作名与切入源时间
    Montage = Next;
    Action = Clip;
    StartTime = Time;
    return true;
}

// 尝试触发墙面跨越/攀爬交互
bool UWallTraversalComponent::TryInteract()
{
    // 准备接收 FindWall 探测得到的墙沿、入墙方向、墙体 Actor 与动作名称
    FVector Edge, Direction;
    AActor *Wall = nullptr;
    FName Clip;
    // 若前方无合法墙体则直接返回失败
    if (!FindWall(Edge, Direction, Wall, Clip))
        return false;
    // 取出匹配动作的轨迹数据并校验采样点数
    const auto &Track = Motions.FindChecked(Clip);
    if (Track.Samples.Num() < 2)
        return false;
    // 记录角色当前的起跳起始位置，并计算到墙面沿的垂直水平距离 Distance
    const FVector Start = Pawn->GetActorLocation();
    const double Distance = FVector::DotProduct(Edge - Start, Direction);
    // 裁剪掉玩家已经亲自跑完的助跑前段帧，同时始终保留蹬墙发力点（PlantTime）之前至少 0.14 秒的起跳缓冲；
    // Samples[k].X 在墙前为负值，当它小于 -Distance 时说明该帧还在角色当前位置后方，可以安全跳过。
    int32 First = 0;
    while (First + 1 < Track.Samples.Num() && Track.Samples[First + 1].Z < Track.PlantTime - .14f &&
           Track.Samples[First + 1].X < -Distance)
        ++First;
    // 从裁剪后的起始帧源时间开始播放动态蒙太奇
    if (!Play(Clip, Track.Samples[First].Z))
        return false;
    // 备份起跳前安全站立位置（一旦动作中途意外被打断卡进墙内，Finish 会把角色瞬移回此处）
    ApproachLocation = Start;
    // 将 120Hz 采样帧时钟初始化到裁剪后的首帧下标 First
    Clock = First;
    // 记录垂直入墙单位方向与起跳初始偏航角
    Forward = Direction;
    InitialYaw = Pawn->GetActorRotation().Yaw;
    // 计算墙面参考原点 Origin：把起始位置沿 Forward 水平推到墙正面位置（保留 Start.Z 作为高度零点）
    Origin = Start + Forward * Distance;
    // 计算角色胶囊体中心需要抬升的总高度差 Height（目标墙顶 Edge.Z + 半高 + 2cm 安全余量 - 起点 Z）
    Height = Edge.Z + Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2 - Start.Z;
    // 计算起跳瞬间实际水平偏移 (-Distance) 与动画起始帧 X 偏移之间的差值 Offset（将在 PlantTime 前平滑吸收）
    Offset = -Distance - Track.Samples[First].X;
    // 保存目标墙体引用，并让胶囊体在动作期间临时忽略该墙体碰撞以便越过墙沿
    Obstacle = Wall;
    Pawn->GetCapsuleComponent()->IgnoreActorWhenMoving(Wall, true);
    // 清空常规速度并禁用 CharacterMovementComponent 的物理移动，改由本组件接管位移
    Pawn->GetCharacterMovement()->StopMovementImmediately();
    Pawn->GetCharacterMovement()->DisableMovement();
    // 启用每帧 Tick 开始驱动翻墙/爬墙轨迹
    SetComponentTickEnabled(true);
    return true;
}

// 每帧更新：以 120Hz 推进采样、计算自适应拉伸高度和对齐位姿、检测阻挡、处理提前取消与 RunStop 衔接
void UWallTraversalComponent::TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick)
{
    // 调用父类 TickComponent
    Super::TickComponent(Delta, Type, Tick);
    // 校验目标墙体、动画实例有效且动态蒙太奇仍处于激活状态（未被其他高优先级动作覆盖）
    auto *Anim = Pawn->GetMesh()->GetAnimInstance();
    if (!IsValid(Obstacle) || !Anim || !Anim->Montage_IsActive(Montage))
    {
        Finish();
        return;
    }
    // 读取当前动作轨迹配置
    const auto &Track = Motions.FindChecked(Action);
    // 按 120Hz 采样频率累加浮点帧时钟，并封顶在最后一个有效样本下标 (Num - 1)
    Clock = FMath::Min(Clock + Delta * 120.f, float(Track.Samples.Num() - 1));
    // 向下取整得到左采样索引 I（限制 <= Num - 2 防越界），在 I 与 I + 1 之间线性插值得到本帧采样点 Sample
    const int32 I = FMath::Min(FMath::FloorToInt(Clock), Track.Samples.Num() - 2);
    const FVector Sample = FMath::Lerp(Track.Samples[I], Track.Samples[I + 1], Clock - I);
    // 将动态蒙太奇时间精确同步到采样点的源动画秒数（Sample.Z）
    Anim->Montage_SetPosition(Montage, Sample.Z);
    // 计算从起播时间 StartTime 到蹬墙发力点 PlantTime 的对齐进度 Align（[0, 1]），用于平滑消除水平误差和旋转偏差
    const float Align =
        FMath::Clamp(float(Sample.Z - StartTime) / FMath::Max(.01f, Track.PlantTime - StartTime), 0.f, 1.f);
    // 仅当把约 2m 级的低高台攀登动作（HighStand / HighRun）拉伸到约 2.25m~2.65m 时，
    // 才把超出 2m 的那部分额外高度差（ExtraRise）集中叠加在蹬墙发力窗口（0.42s ~ 0.67s）里；
    // 而中墙（3.5m 级 UpMid）与高墙（7m 级 UpHigh）跑墙动作则在整个跑墙过程中按 Sample.Y 等比例缩放高度。
    const bool bStretchLowWall = Action == TEXT("HighStand") || Action == TEXT("HighRun");
    const double ExtraRise = (bStretchLowWall && Height > 225.0) ? Height - 200.0 : 0.0;
    // 使用三次埃尔米特平滑阶跃函数 SmoothStep 在源动画 0.42s ~ 0.67s 之间生成 0 到 1 的平滑发力抬升权重 Lift
    const double Lift = FMath::SmoothStep(0.42, 0.67, Sample.Z);
    // 综合计算本帧竖直总位移：基础高度随 Sample.Y 增长，额外拉伸高度随 Lift 集中补齐
    const double Vertical = (Height - ExtraRise) * Sample.Y + ExtraRise * Lift;
    // 合成角色世界坐标：墙面参考原点 + 沿入墙方向（采样 X + 随 Align 衰减的起跳偏差 Offset） + 竖直抬升 Vertical
    const FVector Position =
        Origin + Forward * (Sample.X + Offset * (1 - Align)) + FVector::UpVector * Vertical;
    // 按最短角度差从初始偏航角 InitialYaw 平滑插值到正对墙面的偏航角 Forward.Rotation().Yaw
    const float Yaw = InitialYaw + FMath::FindDeltaAngleDegrees(InitialYaw, Forward.Rotation().Yaw) * Align;
    // 接收扫掠移动的碰撞结果
    FHitResult Hit;
    // 开启扫掠（bSweep = true）更新角色位置与朝向，防止穿入其他非目标障碍物
    Pawn->SetActorLocationAndRotation(Position, FRotator(0, Yaw, 0), true, &Hit);
    // 若被其他阻挡物卡住且实际位置偏离目标位置超过 2cm，立刻中止动作并触发 Finish 安全处理
    if (Hit.bBlockingHit && !Pawn->GetActorLocation().Equals(Position, 2))
    {
        Finish();
        return;
    }
    // 判断胶囊体是否已完全越过墙体前缘（处于 RunStop 刹车阶段，或水平前进距离 Sample.X 已大于胶囊体缩放半径）
    const bool ClearOfEdge = Action == TEXT("RunStop") || Sample.X > Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius();
    // 提前交还控制权检查：当身体越过墙沿且源时间达到 CancelTime 时，
    // 若玩家按着方向键，或当前是 LowRun（避免低台奔跑惯性把松手停步的玩家直接带出窄台边缘），则立刻结束动作恢复自由移动
    if (ClearOfEdge && Track.CancelTime >= 0 && Sample.Z >= Track.CancelTime &&
        (UTraversalCoordinatorComponent::HasMoveInput(Pawn) || Action == TEXT("LowRun")))
    {
        Finish();
        return;
    }
    // 若未提前取消且到达了停步切换点（StopTime），说明玩家未按移动键，原地衔接 "RunStop" 减速刹车动画
    if (Track.StopTime >= 0 && Sample.Z >= Track.StopTime)
    {
        // 以当前已到达的位置和朝向作为 "RunStop" 新起点，清零水平误差与时钟
        Origin = Position;
        Offset = Clock = 0;
        InitialYaw = Yaw;
        // 尝试从 0 秒起播 "RunStop" 动作；若配置缺失则直接结束动作
        if (!Play(TEXT("RunStop"), 0))
            Finish();
        return;
    }
    // 采样时钟走到最后一帧时，正常结束本次墙面跑酷动作
    if (Clock >= Track.Samples.Num() - 1)
        Finish();
}

// 结束翻墙/爬墙状态：恢复墙体碰撞、执行防卡墙瞬移保底、停止蒙太奇并将控制权交还给移动组件
void UWallTraversalComponent::Finish()
{
    // 若目标墙体仍有效，先恢复角色胶囊体对它的碰撞检测
    if (IsValid(Obstacle))
    {
        auto *Capsule = Pawn->GetCapsuleComponent();
        Capsule->IgnoreActorWhenMoving(Obstacle, false);
        // 动作如果在中途被打断，恢复碰撞后角色胶囊体可能正嵌套在刚才被临时忽略的墙体内部；
        // 因此做一次重叠阻挡检测，一旦检测到卡模重叠，立即将角色安全传回起跳前的 ApproachLocation。
        FCollisionQueryParams Query(SCENE_QUERY_STAT(WallRelease), false, Pawn);
        if (GetWorld()->OverlapBlockingTestByChannel(Pawn->GetActorLocation(), FQuat::Identity, ECC_Pawn,
                                                      Capsule->GetCollisionShape(), Query))
            Pawn->TeleportTo(ApproachLocation, Pawn->GetActorRotation());
    }
    // 若动画实例有效，以 0.15 秒淡出时间平滑停止动态蒙太奇
    if (auto *Anim = Pawn->GetMesh()->GetAnimInstance())
        Anim->Montage_Stop(.15f, Montage);
    // 将移动组件模式恢复为 MOVE_Falling（若已在平台或地面上，下一帧移动组件会自动落地转为 MOVE_Walking）
    Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    // 清空运行时引用与状态名称，并关闭每帧 Tick
    Montage = nullptr;
    Obstacle = nullptr;
    Action = NAME_None;
    SetComponentTickEnabled(false);
}
