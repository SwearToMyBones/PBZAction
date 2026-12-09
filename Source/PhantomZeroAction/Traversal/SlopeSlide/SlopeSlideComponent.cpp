// ============================================================================
// 文件名：SlopeSlideComponent.cpp
// 功能说明：实现角色斜坡滑沙系统组件（USlopeSlideComponent）的完整运行逻辑。
// 核心算法与工程要点：
//   1. 帧内 Tick 顺序编排：CharacterMovement -> SlopeSlideComponent -> SkeletalMesh，
//      保证位置、旋转与蒙太奇采样在同一帧内完成，再由骨骼网格评估最新姿势。
//   2. 30° 美术制作基准坡度差值俯仰贴合：仅叠加真实坡度与 30° 的差值，避免重复叠加导致穿模。
//   3. 样条回中弹簧：无转向输入时按指数阻尼自动拉回中心线，有输入时限幅在安全半宽内。
//   4. 台阶安全退出扫掠：使用抬升且缩高的探测胶囊体仅拦截垂直墙体，防止在坡脚接缝处误卡死。
// ============================================================================

// 引入自身对应的头文件（UE IWYU 规定 .cpp 首行必须包含自身头文件）
#include "Traversal/SlopeSlide/SlopeSlideComponent.h"
// 引入滑沙赛道 Actor 头文件，用于访问样条组件、退出类型及物理参数
#include "Traversal/SlopeSlide/SlopeSlideTrack.h"
// 引入遍历协调器组件头文件，用于检查与其他特殊移动动作的互斥关系以及查询玩家移动输入
#include "Core/TraversalCoordinatorComponent.h"
// 引入动画实例头文件，用于播放动态蒙太奇与手动设置蒙太奇时间位置
#include "Animation/AnimInstance.h"
// 引入动画蒙太奇头文件，用于配置 bEnableAutoBlendOut 等属性
#include "Animation/AnimMontage.h"
// 引入动画序列头文件，用于引用烘焙轨道中的 UAnimSequence 资产
#include "Animation/AnimSequence.h"
// 引入胶囊体组件头文件，用于获取角色缩放后的胶囊体半高（确定脚底位置）
#include "Components/CapsuleComponent.h"
// 引入骨骼网格组件头文件，用于获取动画实例、手脚插槽坐标及设置 Tick 依赖
#include "Components/SkeletalMeshComponent.h"
// 引入样条组件头文件，用于沿赛道查询最近点、弧长距离、世界坐标与切线方向
#include "Components/SplineComponent.h"
// 引入静态网格组件头文件，用于动态构建程序化扬沙特效网格池
#include "Components/StaticMeshComponent.h"
// 引入静态网格资产头文件，用于加载引擎内置基础立方体网格
#include "Engine/StaticMesh.h"
// 引入世界场景头文件，用于执行射线检测（LineTrace）与胶囊体扫掠（Sweep）
#include "Engine/World.h"
// 引入引擎工具头文件，提供 TActorIterator 模板以遍历关卡中的所有滑沙赛道
#include "EngineUtils.h"
// 引入角色基类头文件，用于获取胶囊体、骨骼网格、速度和移动组件
#include "GameFramework/Character.h"
// 引入角色移动组件头文件，用于在滑沙期间禁用/恢复移动模式及交接退出速度
#include "GameFramework/CharacterMovementComponent.h"
// 引入材质接口头文件，用于将沙漠扬沙材质赋予动态生成的沙尘网格
#include "Materials/MaterialInterface.h"

// 匿名命名空间：限定以下内部编译期常量仅在当前 .cpp 翻译单元可见，避免全局符号污染
namespace
{
// 经实测 Manny_A_Hun_HuaSha_Loop 滑沙循环动画在 ActorPitch = 0° 时，左右前脚掌（ball_l/ball_r）
// 天然贴合 30.0° 的下坡斜面；运行时只需对“实际坡度 - 30°”的残余角度差进行俯仰补偿
// Measured from Manny_A_Hun_HuaSha_Loop: ball_l/r sit flush on a 30.0 deg downhill slope at ActorPitch = 0.
constexpr double AuthoredSlopeDeg = 30.0;
// 玩家满舵左右转向时的最大横向移动速度（单位：cm/s）
constexpr double LateralSteerSpeed = 420.0;
// 地面射线检测起点向上抬升的距离（单位：cm），防止角色脚底轻微埋入沙面时起点穿透
constexpr double GroundTraceUp = 180.0;
// 地面射线检测向下探测的最大距离（单位：cm），与 PBZ 蓝图 BP_SpecialMove_SlopeSlide 的 GroundTraceDistance = 500.0 一致
constexpr double GroundTraceDown = 500.0; // Matches PBZ BP_SpecialMove_SlopeSlide GroundTraceDistance = 500.0
// 程序化沙尘网格对象池的数量（12 块交替从左脚靴尖与拖地右手向后上方喷射）
constexpr int32 DustPuffCount = 12;
} // namespace

// 构造函数：配置组件 Tick 策略
USlopeSlideComponent::USlopeSlideComponent()
{
    // 允许本组件参与每帧 Tick 更新
    PrimaryComponentTick.bCanEverTick = true;
    // 默认启用 Tick：空闲状态下每帧执行极轻量的赛道自动入坡检测（还原 PBZ 触发体积自动进入滑沙的体验）
    // Lightweight idle tick checks auto-entry onto any ASlopeSlideTrack (matches PBZ trigger-volume entry).
    PrimaryComponentTick.bStartWithTickEnabled = true;
}

// BeginPlay：组件进入游戏世界时执行一次性初始化
void USlopeSlideComponent::BeginPlay()
{
    // 调用父类初始化逻辑
    Super::BeginPlay();
    // 强校验并缓存宿主角色指针（若组件被误挂载到非 ACharacter 上，CastChecked 会立即触发断言暴露问题）
    Pawn = CastChecked<ACharacter>(GetOwner());
    // 设置 Tick 先决条件：确保 CharacterMovementComponent 先完成 Tick，本组件再执行，避免位置被移动组件覆盖
    AddTickPrerequisiteComponent(Pawn->GetCharacterMovement());
    // 设置骨骼网格 Tick 先决条件：确保本组件先更新完 Actor 位置与蒙太奇时间，骨骼网格再评估本帧骨骼变换
    Pawn->GetMesh()->AddTickPrerequisiteComponent(this);
    // 预先创建沙尘粒子静态网格池，避免滑行中运行时频繁生成 UObject 引起卡顿
    CreateDustProps();
}

// EndPlay：组件销毁或关卡卸载时执行清理
void USlopeSlideComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    // 如果销毁时角色仍处于滑沙状态，先执行正常退出流程恢复移动模式与动画状态
    if (Active())
        Finish();
    // 遍历并销毁动态创建的全部扬沙网格组件，防止场景残留孤儿组件
    for (auto &Puff : DustMeshes)
    {
        // 使用 IsValid 确认组件尚未被 GC 标记销毁
        if (IsValid(Puff))
            Puff->DestroyComponent();
    }
    // 清空对象池数组
    DustMeshes.Empty();
    // 调用父类 EndPlay
    Super::EndPlay(Reason);
}

// CreateDustProps：预先生成 12 个无碰撞、使用绝对世界变换的基础立方体作为程序化沙尘拖尾池
void USlopeSlideComponent::CreateDustProps()
{
    // 防御性检查：宿主角色为空则无法作为 Outer 创建子组件
    if (!Pawn)
        return;
    // 同步加载引擎内置的基础立方体静态网格资产（默认边长 100 cm）
    UStaticMesh *Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    // 若基础网格加载失败则直接返回
    if (!Cube)
        return;

    // 预分配数组容量，避免循环添加时的多次扩容拷贝
    DustMeshes.Reserve(DustPuffCount);
    // 循环创建 DustPuffCount 个沙尘静态网格组件
    for (int32 I = 0; I < DustPuffCount; ++I)
    {
        // 以宿主角色为 Outer 动态实例化一个静态网格组件
        auto *Puff = NewObject<UStaticMeshComponent>(Pawn);
        // 设置基础立方体网格（后续通过非均匀缩放拉成长条沙流）
        Puff->SetStaticMesh(Cube);
        // 完全关闭碰撞，避免沙尘特效阻挡相机、射线或角色移动
        Puff->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        // 关闭阴影投射，既减少渲染开销又避免空中沙粒投出不自然的方块硬影
        Puff->SetCastShadow(false);
        // 启用绝对世界位置：不受父组件移动偏移牵连，完全由每帧世界坐标驱动
        Puff->SetUsingAbsoluteLocation(true);
        // 启用绝对世界旋转：不受角色朝向倾斜牵连，直接对齐沙粒喷射方向
        Puff->SetUsingAbsoluteRotation(true);
        // 启用绝对世界缩放：不受角色整体缩放影响
        Puff->SetUsingAbsoluteScale(true);
        // 若外部配置了沙漠扬沙材质，则覆盖第 0 号材质槽
        if (DustMaterial)
            Puff->SetMaterial(0, DustMaterial);
        // 挂载到角色根组件下以保持生命周期同步
        Puff->SetupAttachment(Pawn->GetRootComponent());
        // 手动注册动态创建的组件到世界渲染/场景系统中（NewObject 创建的组件必须注册才会渲染）
        Puff->RegisterComponent();
        // 初始设为隐藏（连同子级一起隐藏），仅在贴地滑沙期间显示
        Puff->SetVisibility(false, true);
        // 加入对象池数组统一管理
        DustMeshes.Add(Puff);
    }
}

// UpdateDustProps：根据当前是否扬沙，实时计算并刷新沙尘网格的喷射轨迹与尺寸衰减
void USlopeSlideComponent::UpdateDustProps(bool bShowDust, float Delta)
{
    // 若不需要显示扬沙，或宿主角色/骨骼网格无效，则立即隐藏所有沙尘网格并提前返回
    if (!bShowDust || !Pawn || !Pawn->GetMesh())
    {
        for (auto &Puff : DustMeshes)
        {
            if (IsValid(Puff))
                Puff->SetVisibility(false, true);
        }
        return;
    }

    // 推进沙尘循环动画时钟
    DustTimer += Delta;
    // 对标 PBZ 表现：从贴沙拖地的右手（hand_r）和前端切沙的左脚掌（ball_l）向后上方喷出细长沙流尾迹
    // Match PBZ: sleek sand-spray rooster tail streaming off trailing hand_r and front carving boot ball_l!
    // 获取右手骨骼插槽的世界坐标
    const FVector HandR = Pawn->GetMesh()->GetSocketLocation(TEXT("hand_r"));
    // 获取左脚前掌骨骼插槽的世界坐标
    const FVector BallL = Pawn->GetMesh()->GetSocketLocation(TEXT("ball_l"));
    // 计算角色当前水平面内的单位前向向量（剔除 Z 分量后归一化）
    const FVector Fwd2D = Pawn->GetActorForwardVector().GetSafeNormal2D();
    // 根据 UE 左手坐标系规则（Up × Forward = Right）计算水平右侧单位向量
    const FVector RightDir = FVector::CrossProduct(FVector::UpVector, Fwd2D).GetSafeNormal();

    // 遍历对象池中的每一块沙尘条，按各自相位计算空间轨迹
    for (int32 I = 0; I < DustMeshes.Num(); ++I)
    {
        // 从 TObjectPtr 获取原始组件指针
        auto *Puff = DustMeshes[I].Get();
        // 跳过无效组件
        if (!IsValid(Puff))
            continue;
        // 偶数编号从左脚靴尖喷出，奇数编号从右手喷出，两处发射源交替分布
        const bool bFromBoot = (I % 2 == 0);
        // 计算发射源微调坐标：脚掌略向上抬 5 cm，右手略向下压 4 cm 以紧贴沙面接触点
        const FVector Origin = bFromBoot ? (BallL + FVector::UpVector * 5.0) : (HandR - FVector::UpVector * 4.0);
        // 计算每块沙尘独立的归一化循环生命周期 Cycle ∈ [0, 1)：
        // 通过 (I % 4) 错开循环速率（5.8 ~ 8.35 周/秒）并以 I * 0.091 错开初始相位，消除整齐同步的机械感
        const float Cycle = FMath::Frac(DustTimer * (5.8f + (I % 4) * 0.85f) + I * 0.091f);
        // 计算横向扇形散射分量 Fan：5 档静态扇面角度分布 [-0.28, +0.28] 叠加高频正弦微颤
        const float Fan = (float((I % 5) - 2) * 0.14f) + FMath::Sin(DustTimer * 17.f + I * 2.3f) * 0.05f;
        // 合成沙尘喷射单位方向向量：主方向逆着滑行方向（-Fwd2D * 0.80），同时向上扬起（随生命周期渐升）并带左右扇形展开
        const FVector SprayDir =
            (-Fwd2D * 0.80f + FVector::UpVector * (0.52f + 0.14f * Cycle) + RightDir * Fan).GetSafeNormal();
        // 计算沿喷射方向飞出的距离：起步 6 cm，随 Cycle 推进脚部最多飞 88 cm，手部最多飞 105 cm
        const float Travel = 6.f + Cycle * (bFromBoot ? 88.f : 105.f);
        // 求得当前帧该块沙尘的世界坐标
        const FVector Pos = Origin + SprayDir * Travel;
        // 沿飞行方向的长度缩放：从刚扬起时的 0.30（30 cm）线性衰减消散至 0.10（10 cm）
        const float Len = FMath::Lerp(0.30f, 0.10f, Cycle);
        // 截面粗细缩放：从 0.022（2.2 cm）逐渐拉细消散至 0.008（0.8 cm）
        const float Thick = FMath::Lerp(0.022f, 0.008f, Cycle);
        // 更新世界坐标并将局部 X 轴对齐喷射方向
        Puff->SetWorldLocationAndRotation(Pos, SprayDir.Rotation());
        // 应用非均匀缩放形成细长流线型沙流（Y 轴略宽 1.4 倍增强视觉层次）
        Puff->SetWorldScale3D(FVector(Len, Thick * 1.4f, Thick));
        // 确保网格处于可见状态
        Puff->SetVisibility(true, true);
    }
}

// TraceSandFloor：在指定查询点处垂直向下发射射线，探测真实沙面接触点与表面法线
bool USlopeSlideComponent::TraceSandFloor(const FVector &QueryPos, FVector &OutPoint, FVector &OutNormal) const
{
    // 配置碰撞查询参数：附带性能分析标签 SlopeSlideGround，使用简单碰撞（bTraceComplex=false），并忽略角色自身
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SlopeSlideGround), false, Pawn);
    // 用于接收射线命中信息的结果结构体
    FHitResult Hit;
    // 射线起点：查询点上方 180 cm（留足余量防止角色处于凹坡时起点直接陷入地表）
    const FVector Start = QueryPos + FVector::UpVector * GroundTraceUp;
    // 射线终点：查询点下方 500 cm（匹配 PBZ 地面探测距离）
    const FVector End = QueryPos - FVector::UpVector * GroundTraceDown;
    // 沿可见性通道（ECC_Visibility）执行单次射线检测，并要求：
    // 1. 成功命中表面；2. 起点未处于穿透状态；3. 命中法线竖直分量 Z > 0.45（即坡度不超过约 63°，滤除近垂直墙体）
    if (GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Query) && !Hit.bStartPenetrating &&
        Hit.ImpactNormal.Z > 0.45f)
    {
        // 输出精确命中点世界坐标
        OutPoint = Hit.ImpactPoint;
        // 输出归一化后的真实坡面法线向量
        OutNormal = Hit.ImpactNormal.GetSafeNormal();
        // 探测成功
        return true;
    }
    // 未命中有效可滑行地面
    return false;
}

// CurrentGroundClearance：诊断辅助函数，返回任意世界坐标点到下方沙面的法向有符号高度间隙
double USlopeSlideComponent::CurrentGroundClearance(const FVector &WorldPoint) const
{
    // 准备接收沙面交点与法线
    FVector FloorPt, FloorNorm;
    // 若下方探测不到有效沙面，返回一个极大哨兵值 999.0 表示悬空/无地面
    if (!TraceSandFloor(WorldPoint, FloorPt, FloorNorm))
        return 999.0;
    // 将点到交点的向量投影到地面单位法线上：点积 > 0 表示高于沙面，< 0 表示陷入沙面内部
    return FVector::DotProduct(WorldPoint - FloorPt, FloorNorm);
}

// PlayClip：根据动作键名启动动态蒙太奇，并冻结自动播放速率以交由 120 Hz 采样表精确步进
bool USlopeSlideComponent::PlayClip(FName Clip, float BlendIn, bool bLoop)
{
    // 在 Motions 配置表中查找目标动作轨道
    const auto *Track = Motions.Find(Clip);
    // 获取角色骨骼网格当前的动画实例（UAnimInstance）
    auto *Anim = Pawn ? Pawn->GetMesh()->GetAnimInstance() : nullptr;
    // 校验轨道存在、动画资产有效、至少包含 2 帧采样点（保证线性插值安全）以及动画实例有效
    if (!Track || !Track->Animation || Track->Samples.Num() < 2 || !Anim)
        return false;
    // 调用 UE 动态蒙太奇接口，将 UAnimSequence 包装后播放在 DefaultSlot 动画槽位中：
    // 参数依次为：动画资产、槽名、淡入时长、淡出时长(0.14s)、初始速率(1.0)、循环次数(循环态给 999 次否则 1 次)、
    // 淡出触发时间(-1 表示默认)、起始播放位置(首帧烘焙源时间)
    auto *Next = Anim->PlaySlotAnimationAsDynamicMontage(Track->Animation, TEXT("DefaultSlot"), BlendIn, 0.14f, 1.f,
                                                         bLoop ? 999 : 1, -1.f, Track->Samples[0].SourceTime);
    // 若蒙太奇创建或播放失败则返回 false
    if (!Next)
        return false;
    // 禁用自动淡出：防止动画到达末尾瞬间被引擎自动切走，交由状态机统一衔接下一个动作或 Finish()
    Next->bEnableAutoBlendOut = false;
    // 将蒙太奇播放速率设为 0：彻底冻结引擎默认线性推进，由 TickComponent 每帧手动调用 Montage_SetPosition 精确同步
    Anim->Montage_SetPlayRate(Next, 0.f);
    // 记录当前活跃蒙太奇指针、动作名称并复位 120 Hz 采样时钟
    Montage = Next;
    Action = Clip;
    Clock = 0.f;
    return true;
}

// SampleTrack：在 120 Hz 离散烘焙采样表上按连续浮点索引执行线性插值
FSlopeSlideSample USlopeSlideComponent::SampleTrack(const FSlopeSlideMotion &Track, float SampleClock) const
{
    // 采样数组最后一个有效下标
    const int32 Last = Track.Samples.Num() - 1;
    // 将输入浮点游标钳制在合法索引区间 [0, Last] 内
    const float Clamped = FMath::Clamp(SampleClock, 0.f, float(Last));
    // 向下取整得到左端点下标 I，并限制最大为 Last - 1，保证右端点 I + 1 绝对不会数组越界
    const int32 I = FMath::Min(FMath::FloorToInt(Clamped), Last - 1);
    // 计算两个相邻采样帧之间的插值权重 Alpha ∈ [0, 1]
    const float Alpha = Clamped - float(I);
    // 取出相邻前后两帧的烘焙采样数据
    const auto &A = Track.Samples[I];
    const auto &B = Track.Samples[I + 1];
    // 构造输出结构体并分别对根位移向量与源动画时间做线性插值
    FSlopeSlideSample Out;
    Out.Root = FMath::Lerp(A.Root, B.Root, Alpha);
    Out.SourceTime = FMath::Lerp(A.SourceTime, B.SourceTime, Alpha);
    return Out;
}

// TryAutoEnter：空闲状态下遍历关卡所有滑沙赛道，判断角色是否满足自动滑入条件
bool USlopeSlideComponent::TryAutoEnter()
{
    // 前置拦截条件：宿主无效、处于退坡后的冷却期、或协调器正在执行其他特殊移动动作（如攀爬/荡绳）时不允许触发
    if (!Pawn || Cooldown > 0.f || UTraversalCoordinatorComponent::ActiveOn(Pawn) != ETraversalAction::None)
        return false;
    // 确保核心动作资产 GroundEnter（入坡）和 Loop（循环滑行）均已配置
    if (!Motions.Contains(TEXT("GroundEnter")) || !Motions.Contains(TEXT("Loop")))
        return false;

    // 获取角色胶囊体缩放后的半高，用于由胶囊体中心换算脚底世界坐标
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    // 角色当前胶囊体中心的世界位置
    const FVector Pos = Pawn->GetActorLocation();
    // 角色当前脚底的世界坐标
    const FVector Feet = Pos - FVector::UpVector * Half;
    // 角色当前水平面内的单位朝向向量
    const FVector Facing = Pawn->GetActorForwardVector().GetSafeNormal2D();
    // 查询角色当前是否踩在地面上（用于区分地面切入 GroundEnter 与空中切入 FallEnter）
    const bool bGrounded = Pawn->GetCharacterMovement()->IsMovingOnGround();

    // 使用 TActorIterator 遍历当前世界中全部 ASlopeSlideTrack 滑沙赛道实例
    for (TActorIterator<ASlopeSlideTrack> It(GetWorld()); It; ++It)
    {
        // 解引用迭代器获取当前赛道指针
        ASlopeSlideTrack *Track = *It;
        // 跳过无效赛道或缺少样条组件的赛道
        if (!IsValid(Track) || !Track->Spline)
            continue;
        // 查询赛道样条总长度（单位：cm）
        const float Len = Track->Spline->GetSplineLength();
        // 过滤长度小于 5 米（500 cm）的过短无效样条
        if (Len < 500.f)
            continue;

        // 在样条曲线上寻找距离角色脚底最近的样条输入键（Spline Input Key，连续浮点参数）
        const float Key = Track->Spline->FindInputKeyClosestToWorldLocation(Feet);
        // 将样条输入键换算为从样条起点起算的实际弧长距离（单位：cm）
        const float Dist = Track->Spline->GetDistanceAlongSplineAtSplineInputKey(Key);
        // 只允许在有效主坡段范围内触发入坡（排除最前端 15 cm 边缘以及坡底 360 cm 退出平缓区，避免在坡底反复吸入）
        // Only enter on the active slope span (not right at the bottom exit apron!).
        if (Dist < 15.f || Dist > Len - 360.f)
            continue;

        // 获取该弧长处样条中心线的世界位置
        const FVector SplinePt = Track->Spline->GetLocationAtDistanceAlongSpline(Dist, ESplineCoordinateSpace::World);
        // 获取该弧长处样条顺坡向下的单位切线方向
        const FVector SplineDir =
            Track->Spline->GetDirectionAtDistanceAlongSpline(Dist, ESplineCoordinateSpace::World).GetSafeNormal();
        // 将样条切线投影到水平面并归一化，得到赛道水平前向向量
        const FVector HorizFwd = FVector(SplineDir.X, SplineDir.Y, 0.0).GetSafeNormal();
        // 通过叉乘（Up × HorizFwd）构造赛道水平右侧单位向量
        const FVector HorizRight = FVector::CrossProduct(FVector::UpVector, HorizFwd).GetSafeNormal();

        // 计算角色脚底相对样条最近点的位移向量
        const FVector Delta = Feet - SplinePt;
        // 投影到赛道右侧轴得到横向偏移量 Lat（单位：cm）
        const double Lat = FVector::DotProduct(Delta, HorizRight);
        // 计算角色脚底相对样条点的竖直高度差 Dz（单位：cm）
        const double Dz = Feet.Z - SplinePt.Z;
        // 允许自动触发进入的最大横向半宽（比赛道半宽内缩 35 cm 作为触发边缘安全裕量）
        const double MaxLat = double(Track->TrackWidth) * 0.5 - 35.0;
        // 若超出横向宽度、低于样条 75 cm 以上或高于样条 190 cm 以上，则跳过此赛道
        if (FMath::Abs(Lat) > MaxLat || Dz < -75.0 || Dz > 190.0)
            continue;

        // 校验角色朝向与赛道顺坡方向的夹角余弦：小于 0.35（夹角大于约 69.5°）时不触发，防止逆向爬坡或横穿时误入
        if (FVector::DotProduct(Facing, HorizFwd) < 0.35)
            continue;

        // 若角色处于空中且配置了 FallEnter 动作，则播空中切入动画；否则播放地面切入动画 GroundEnter
        const FName EnterClip = (!bGrounded && Motions.Contains(TEXT("FallEnter"))) ? TEXT("FallEnter")
                                                                                     : TEXT("GroundEnter");
        // 启动切入动态蒙太奇（0.10 秒淡入，单次播放）；若播放失败则放弃进入
        if (!PlayClip(EnterClip, 0.10f, false))
            return false;

        // 锁定当前激活赛道并初始化轨道行进参数
        ActiveTrack = Track;
        TrackLength = double(Len);
        SplineDistance = double(Dist);
        LateralOffset = float(Lat);
        // 将角色入坡前的速度投影到样条切线方向作为初始滑行速度，并钳制在赛道配置的 [MinSlideSpeed, MaxSlideSpeed] 区间内
        const float InitFwdVel = float(FVector::DotProduct(Pawn->GetVelocity(), SplineDir));
        CurrentSpeed = FMath::Clamp(InitFwdVel, Track->MinSlideSpeed, Track->MaxSlideSpeed);
        // 记录当前偏航角，俯仰角、翻滚角、平滑转向值与沙尘计时器归零
        CurrentYaw = Pawn->GetActorRotation().Yaw;
        CurrentPitch = 0.f;
        CurrentRoll = 0.f;
        SteerSmooth = 0.f;
        DustTimer = 0.f;

        // 立即清零原角色移动速度并禁用内置 CharacterMovement（置为 MOVE_None），由本组件全权驱动位移与朝向
        Pawn->GetCharacterMovement()->StopMovementImmediately();
        Pawn->GetCharacterMovement()->DisableMovement();
        // 切换状态机至进入过渡阶段
        State = ESlopeSlideState::Entering;
        return true;
    }

    // 所有赛道均不满足进入条件
    return false;
}

// StartSlidingLoop：进入动画播完后无缝切换到持续循环滑沙阶段
void USlopeSlideComponent::StartSlidingLoop()
{
    // 尝试以 0.08 秒淡入循环播放 Loop 动作；失败则兜底退出滑沙
    if (!PlayClip(TEXT("Loop"), 0.08f, true))
    {
        Finish();
        return;
    }
    // 切换状态为持续滑行
    State = ESlopeSlideState::Sliding;
}

// StartGroundExit：到达 RunOut 型赛道坡底时切入平地减速站立滑出阶段
void USlopeSlideComponent::StartGroundExit()
{
    // 尝试以 0.08 秒淡入播放单次 GroundExit 动作；失败则直接退出
    if (!PlayClip(TEXT("GroundExit"), 0.08f, false))
    {
        Finish();
        return;
    }
    // 获取已确认存在的 GroundExit 轨道配置引用
    const auto &Track = Motions.FindChecked(TEXT("GroundExit"));
    // 计算角色脚底世界坐标作为平地滑出位移积分的基准起点 ExitOrigin
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    ExitOrigin = Pawn->GetActorLocation() - FVector::UpVector * Half;
    // 取样条终点处的切线方向并投影至水平面，确定平地滑出的固定前进轴与右侧轴
    const FVector SplineDir =
        ActiveTrack->Spline->GetDirectionAtDistanceAlongSpline(float(TrackLength), ESplineCoordinateSpace::World)
            .GetSafeNormal();
    ExitForward = FVector(SplineDir.X, SplineDir.Y, 0.0).GetSafeNormal();
    ExitRight = FVector::CrossProduct(FVector::UpVector, ExitForward).GetSafeNormal();
    // 记录首帧动画根位移，供后续每帧差分计算增量步长
    PrevExitRoot = Track.Samples[0].Root;
    // 锁存进入平地滑出瞬间的滑行速度，用于平滑衰减动量
    ExitStartSpeed = CurrentSpeed;
    // 切换状态至平地滑出阶段
    State = ESlopeSlideState::GroundExiting;
}

// StartCliffLaunch：到达 CliffLaunch 型赛道坡底时切入悬崖飞跃起跳阶段
void USlopeSlideComponent::StartCliffLaunch()
{
    // 尝试以 0.08 秒淡入播放单次 CliffExit 动作；失败则直接退出
    if (!PlayClip(TEXT("CliffExit"), 0.08f, false))
    {
        Finish();
        return;
    }
    // 获取 CliffExit 轨道配置引用
    const auto &Track = Motions.FindChecked(TEXT("CliffExit"));
    // 记录当前脚底位置作为飞跃轨迹积分起点
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    ExitOrigin = Pawn->GetActorLocation() - FVector::UpVector * Half;
    // 使用样条终点切线的水平投影作为飞跃前进基准方向
    const FVector SplineDir =
        ActiveTrack->Spline->GetDirectionAtDistanceAlongSpline(float(TrackLength), ESplineCoordinateSpace::World)
            .GetSafeNormal();
    ExitForward = FVector(SplineDir.X, SplineDir.Y, 0.0).GetSafeNormal();
    ExitRight = FVector::CrossProduct(FVector::UpVector, ExitForward).GetSafeNormal();
    // 初始化首帧动画根位移与起跳初速
    PrevExitRoot = Track.Samples[0].Root;
    ExitStartSpeed = CurrentSpeed;
    // 切换状态至悬崖飞跃阶段
    State = ESlopeSlideState::CliffLaunching;
}

// TryJumpOut：玩家在滑行中途按下跳跃键时主动跳离赛道
bool USlopeSlideComponent::TryJumpOut()
{
    // 仅允许在进入过渡（Entering）或主滑行（Sliding）阶段主动跳出，退出/起跳途中不可重复触发
    if (State != ESlopeSlideState::Entering && State != ESlopeSlideState::Sliding)
        return false;
    // 若未配置 Jump 动画或播放失败，则执行保底物理抛射：保留至少 600 cm/s（或 70% 当前滑速）的水平速度并叠加 520 cm/s 向上起跳速度
    if (!Motions.Contains(TEXT("Jump")) || !PlayClip(TEXT("Jump"), 0.08f, false))
    {
        const FVector LaunchVel = Pawn->GetActorForwardVector().GetSafeNormal2D() * FMath::Max(600.f, CurrentSpeed * 0.7f) +
                                  FVector::UpVector * 520.f;
        // 交回空中下落模式（bKeepGroundMode = false）
        Finish(LaunchVel, false);
        return true;
    }
    // 配置有专用 Jump 动作时，以角色当前朝向建立起跳局部坐标系并进入 JumpingOut 动画驱动阶段
    const auto &Track = Motions.FindChecked(TEXT("Jump"));
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    ExitOrigin = Pawn->GetActorLocation() - FVector::UpVector * Half;
    ExitForward = Pawn->GetActorForwardVector().GetSafeNormal2D();
    ExitRight = FVector::CrossProduct(FVector::UpVector, ExitForward).GetSafeNormal();
    PrevExitRoot = Track.Samples[0].Root;
    ExitStartSpeed = CurrentSpeed;
    State = ESlopeSlideState::JumpingOut;
    return true;
}

// TickComponent：滑沙组件主循环，按有限状态机驱动各个阶段的动画、物理与碰撞检测
void USlopeSlideComponent::TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick)
{
    // 调用父类 TickComponent
    Super::TickComponent(Delta, Type, Tick);
    // 防御性检查：宿主角色为空则直接返回
    if (!Pawn)
        return;

    // 递减滑沙结束后的重新触发冷却计时器（下限钳制为 0）
    if (Cooldown > 0.f)
        Cooldown = FMath::Max(0.f, Cooldown - Delta);

    // 空闲状态：仅尝试检测是否自动进入某条滑沙赛道，随后结束本帧 Tick
    if (State == ESlopeSlideState::Idle)
    {
        TryAutoEnter();
        return;
    }

    // 非空闲状态下统一获取动画实例与当前动作轨道，做完备性检查
    auto *Anim = Pawn->GetMesh()->GetAnimInstance();
    const auto *Track = Motions.Find(Action);
    // 若赛道失效、样条缺失、蒙太奇已被外部打断或采样表不足 2 帧，立即安全退出恢复角色控制权
    if (!IsValid(ActiveTrack) || !ActiveTrack->Spline || !Anim || !Montage || !Anim->Montage_IsActive(Montage) ||
        !Track || Track->Samples.Num() < 2)
    {
        Finish();
        return;
    }

    // 预计算角色胶囊体半高与当前动作采样表尾帧下标
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const int32 LastIdx = Track->Samples.Num() - 1;

    // ========================================================================
    // 分支 1：进入过渡（Entering）与主循环滑行（Sliding）
    // ========================================================================
    if (State == ESlopeSlideState::Entering || State == ESlopeSlideState::Sliding)
    {
        // 主滑行阶段循环播放，进入阶段单次播放至尾帧
        const bool bLoop = (State == ESlopeSlideState::Sliding);
        if (bLoop)
        {
            // 按 120 Hz 速率推进游标，并对尾帧下标取模实现无接缝循环
            Clock = FMath::Fmod(Clock + Delta * 120.f, float(LastIdx));
        }
        else
        {
            // 按 120 Hz 速率推进游标，到达尾帧下标时钳制停止
            Clock = FMath::Min(Clock + Delta * 120.f, float(LastIdx));
        }
        // 线性插值采样本帧对应的根位移与源动画时间
        const FSlopeSlideSample S = SampleTrack(*Track, Clock);
        // 手动同步蒙太奇播放进度到烘焙后的精确源动画时间
        Anim->Montage_SetPosition(Montage, S.SourceTime);

        // 顺坡加速与距离积分：对标 PBZ DA_SlopeSlide_Common（最小 500、最大 1500、加速度 600、回中刚度 1.0）
        // Physics matching PBZ DA_SlopeSlide_Common (Min 500, Max 1500, Accel 600, CenteringStiffness 1.0).
        CurrentSpeed = FMath::Clamp(CurrentSpeed + ActiveTrack->SlideAcceleration * Delta, ActiveTrack->MinSlideSpeed,
                                    ActiveTrack->MaxSlideSpeed);
        // 按当前速度积分推进沿样条行进的总弧长距离
        SplineDistance += double(CurrentSpeed) * double(Delta);

        // 对原始转向输入做指数平滑（插值速率 8），使转向手感顺滑柔和
        SteerSmooth = FMath::FInterpTo(SteerSmooth, SteerInput, Delta, 8.f);
        // 计算滑行中允许的最大横向安全偏移（赛道半宽内缩 65 cm，避免角色贴墙刮擦边界）
        const double MaxLat = double(ActiveTrack->TrackWidth) * 0.5 - 65.0;
        // 若存在有效转向输入（大于 0.05 死区阈值）
        if (FMath::Abs(SteerInput) > 0.05f)
        {
            // 按平滑转向值乘以最大横向速度积分更新横向偏移，并钳制在 [-MaxLat, +MaxLat] 安全带宽内
            LateralOffset = float(FMath::Clamp(double(LateralOffset) + double(SteerSmooth) * LateralSteerSpeed * Delta,
                                               -MaxLat, MaxLat));
        }
        else
        {
            // 无主动转向输入时启用样条自动回中弹簧（Spline Centering）：
            // 使用一阶指数插值 FInterpTo 以刚度系数 CenteringStiffness * 0.85（下限 0.1）将 LateralOffset 柔和拉回 0
            // Gentle PBZ spline-centering spring when not actively steering.
            LateralOffset =
                FMath::FInterpTo(LateralOffset, 0.f, Delta, FMath::Max(0.1f, ActiveTrack->CenteringStiffness * 0.85f));
        }

        // 将累计弧长钳制在 [0, TrackLength] 合法范围内再查询样条几何信息
        const float ClampedDist = float(FMath::Clamp(SplineDistance, 0.0, TrackLength));
        // 查询当前弧长对应的样条中心世界位置
        const FVector SplinePt =
            ActiveTrack->Spline->GetLocationAtDistanceAlongSpline(ClampedDist, ESplineCoordinateSpace::World);
        // 查询当前弧长对应的样条顺坡单位切线向量
        const FVector SplineDir =
            ActiveTrack->Spline->GetDirectionAtDistanceAlongSpline(ClampedDist, ESplineCoordinateSpace::World)
                .GetSafeNormal();
        // 提取水平前向单位向量与水平右侧单位向量
        const FVector HorizFwd = FVector(SplineDir.X, SplineDir.Y, 0.0).GetSafeNormal();
        const FVector HorizRight = FVector::CrossProduct(FVector::UpVector, HorizFwd).GetSafeNormal();
        // 在样条中心点基础上叠加横向偏移，得到当前角色脚下待检测的沙面基准查询点
        const FVector SurfaceQuery = SplinePt + HorizRight * double(LateralOffset);

        // 先使用样条几何构造保底地面接触点与理论法线（防止射线偶发漏检时丢失朝向）
        FVector FloorPt = SurfaceQuery;
        FVector FloorNorm = FVector::CrossProduct(HorizRight, SplineDir).GetSafeNormal();
        // 确保保底法线始终朝向上方（Z >= 0）
        if (FloorNorm.Z < 0.0)
            FloorNorm = -FloorNorm;
        // 发射垂直射线检测真实地形沙面，若命中则用实测 FloorPt 与 FloorNorm 覆盖保底值
        TraceSandFloor(SurfaceQuery, FloorPt, FloorNorm);

        // 将水平前向向量投影到真实沙面切平面上并归一化，得到沿真实坡面向下延伸的单位切向量 SlopeDown
        const FVector SlopeDown = FVector::VectorPlaneProject(HorizFwd, FloorNorm).GetSafeNormal();
        // 坡面真实倾角计算公式：因为 SlopeDown 为单位向量且下坡时 Z 为负，故 -SlopeDown.Z = sin(坡角)；
        // 先将 sin 值钳制在 [0, 0.85]（约 0° ~ 58.2° 防极端跳变），再通过反正弦转角度得到 ActualSlopeDeg
        const double ActualSlopeDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(-SlopeDown.Z, 0.0, 0.85)));

        // 判断当前帧是否应贴合坡度并扬沙：主滑行全程贴合，进入动画则在越过 GroundConformTime 后才开始贴合
        const bool bConform = (State == ESlopeSlideState::Sliding) || (S.SourceTime >= Track->GroundConformTime);
        // 30° 美术制作基准坡度残余差值公式（30-deg Authored Slope Pitch Delta）：
        // 由于 HuaSha_Loop 动画制作时已默认自带 30.0° 下坡双脚姿态，故只施加 (ActualSlopeDeg - 30°) 的差值；
        // UE 中 Pitch 为负表示向前低头，因此取负号：坡度比 30° 更陡时略低头，比 30° 更缓（或平地）时略抬头恢复贴地
        // HuaSha_Loop is natively authored for a 30.0 deg slope; apply only residual pitch delta!
        const float TargetPitch = bConform ? -float(ActualSlopeDeg - AuthoredSlopeDeg) : 0.f;
        // 目标偏航角：对齐赛道水平方向，并根据平滑转向值顺势微偏 ±14° 增强切弯动感
        const float TargetYaw = HorizFwd.Rotation().Yaw + SteerSmooth * 14.f;
        // 目标翻滚角：贴地滑行时随转向压弯侧倾 ±9°，未贴地前保持水平 0°
        const float TargetRoll = bConform ? SteerSmooth * 9.f : 0.f;

        // 分别对俯仰角与翻滚角做指数平滑插值，消除地形三角面法线突变带来的抖动
        CurrentPitch = FMath::FInterpTo(CurrentPitch, TargetPitch, Delta, 10.f);
        CurrentRoll = FMath::FInterpTo(CurrentRoll, TargetRoll, Delta, 9.f);
        // 使用 FindDeltaAngleDegrees 计算最短偏航角差（正确处理 -180°/+180° 边界跨越），再按比例步进平滑
        const float YawDelta = FMath::FindDeltaAngleDegrees(CurrentYaw, TargetYaw);
        CurrentYaw += YawDelta * FMath::Min(1.f, Delta * 8.f);

        // 组装本帧最终世界旋转欧拉角（Pitch, Yaw, Roll）
        const FRotator ActorRot(CurrentPitch, CurrentYaw, CurrentRoll);
        // 计算旋转后胶囊体自身的局部向上轴，保证倾斜状态下胶囊体中心沿身体中轴线抬升而非竖直抬升
        const FVector ActorUp = ActorRot.RotateVector(FVector::UpVector);
        // 将脚底基准点在沙面命中点基础上微抬 1.5 cm 防止靴底穿模
        const FVector RootWorld = FloorPt + FVector::UpVector * 1.5;
        // 直接设置角色世界位置与旋转（滑坡阶段已由样条与沙面射线约束，关闭碰撞扫掠以避免沙坡网格接缝卡顿）
        Pawn->SetActorLocationAndRotation(RootWorld + ActorUp * Half, ActorRot, false);

        // 贴地期间刷新沙尘拖尾，未贴地时自动隐藏
        UpdateDustProps(bConform, Delta);

        // 终点提前切换距离：悬崖飞跃在距终点 65 cm 时起跳，平地滑出在距终点 120 cm 时提前开始收招站立
        const double ExitLead = (ActiveTrack->ExitType == ESlopeSlideExitType::CliffLaunch) ? 65.0 : 120.0;
        // 若已滑至赛道终点触发线，则按赛道配置的退出类型转入相应收尾阶段
        if (SplineDistance >= TrackLength - ExitLead)
        {
            if (ActiveTrack->ExitType == ESlopeSlideExitType::CliffLaunch)
                StartCliffLaunch();
            else
                StartGroundExit();
            return;
        }

        // 若当前为进入阶段且单次入坡动画已播到尾帧，则无缝切入持续循环滑行阶段
        if (State == ESlopeSlideState::Entering && Clock >= float(LastIdx))
        {
            StartSlidingLoop();
        }
        return;
    }

    // ========================================================================
    // 分支 2：平地滑出收尾阶段（GroundExiting）
    // ========================================================================
    if (State == ESlopeSlideState::GroundExiting)
    {
        // 按 120 Hz 步进时钟并钳制在尾帧，同步蒙太奇播放位置
        Clock = FMath::Min(Clock + Delta * 120.f, float(LastIdx));
        const FSlopeSlideSample S = SampleTrack(*Track, Clock);
        Anim->Montage_SetPosition(Montage, S.SourceTime);

        // 将高速滑行残余动量平滑融合到站立冲刺收步位移中，避免坡底刹停过于生硬
        // Blend out high slide momentum smoothly into the stand-up sprint displacement!
        // 提取本帧相对上一帧的动画根骨骼正向位移增量（下限取 0 防回退）
        const double AnimFwdStep = FMath::Max(0.0, double(S.Root.Y - PrevExitRoot.Y));
        // 更新上一帧根位移缓存
        PrevExitRoot = S.Root;
        // 计算动量衰减融合系数：在源动画 0.84s ~ 1.69s 区间内从 0 线性递增到 1
        const float BlendOutAlpha = FMath::Clamp((S.SourceTime - 0.84f) / 0.85f, 0.f, 1.f);
        // 将退出瞬间的 72% 滑行速度随 BlendOutAlpha 线性衰减至 0，并乘以 Delta 得到本帧惯性步长
        const double MomentumStep = double(FMath::Lerp(ExitStartSpeed * 0.72f, 0.f, BlendOutAlpha)) * double(Delta);
        // 取动画根位移步长与惯性步长的较大值：前段靠惯性顺滑滑出，后段由站立奔跑动画步伐自然接管
        const double ForwardStep = FMath::Max(AnimFwdStep, MomentumStep);

        // 沿锁定好的退出水平前向推进脚底基准坐标
        ExitOrigin += ExitForward * ForwardStep;
        // 向下发射射线探测坡底/平地真实高度，若命中则将脚底高度紧贴地表
        FVector FloorPt = ExitOrigin;
        FVector FloorNorm = FVector::UpVector;
        if (TraceSandFloor(ExitOrigin, FloorPt, FloorNorm))
            ExitOrigin.Z = FloorPt.Z;

        // 快速将角色俯仰角与翻滚角平滑归零摆正，同时将偏航角对齐退出前进方向
        CurrentPitch = FMath::FInterpTo(CurrentPitch, 0.f, Delta, 12.f);
        CurrentRoll = FMath::FInterpTo(CurrentRoll, 0.f, Delta, 12.f);
        const float TargetYaw = ExitForward.Rotation().Yaw;
        CurrentYaw += FMath::FindDeltaAngleDegrees(CurrentYaw, TargetYaw) * FMath::Min(1.f, Delta * 10.f);

        // 组装本帧角色旋转并计算目标胶囊体中心位置（脚底基准加 1.5 cm 防穿地）
        const FRotator ActorRot(CurrentPitch, CurrentYaw, CurrentRoll);
        const FVector ActorUp = ActorRot.RotateVector(FVector::UpVector);
        const FVector TargetLoc = ExitOrigin + ActorUp * (Half + 1.5);
        // 台阶安全退出扫掠（Step-Safe Exit Sweep）：
        // 不直接对整个角色胶囊体开 bSweep，以免底部边缘在坡底与平地/低台阶的接缝处误卡住；
        // 而是构造一个抬高 18 cm、半径 28 cm、高度缩为 65% 的探测胶囊体沿 ECC_Pawn 通道扫掠，
        // 仅当撞到法线竖直分量 Z < 0.45 的近垂直障碍墙体（且非初始穿透）时才阻止前进
        FHitResult WallHit;
        FCollisionQueryParams WallQuery(SCENE_QUERY_STAT(SlopeExitWall), false, Pawn);
        const bool bHitWall =
            GetWorld()->SweepSingleByChannel(WallHit, Pawn->GetActorLocation() + FVector::UpVector * 18.0,
                                             TargetLoc + FVector::UpVector * 18.0, FQuat::Identity, ECC_Pawn,
                                             FCollisionShape::MakeCapsule(28.f, float(Half * 0.65)), WallQuery) &&
            !WallHit.bStartPenetrating && WallHit.ImpactNormal.Z < 0.45f;
        // 确认前方无垂直挡墙时再应用新位置与旋转
        if (!bHitWall)
            Pawn->SetActorLocationAndRotation(TargetLoc, ActorRot, false);

        // 在源动画 1.25 秒之前继续维持刹停扬沙尾迹，之后角色起身停止扬沙
        UpdateDustProps(S.SourceTime < 1.25f, Delta);

        // 提前取消收招判定：若已到达 CancelTime 且玩家正在输入移动方向，立即以 580 cm/s 冲刺速度交回地面行走模式
        if (Track->CancelTime >= 0.f && S.SourceTime >= Track->CancelTime &&
            UTraversalCoordinatorComponent::HasMoveInput(Pawn))
        {
            Finish(ExitForward * 580.0, true);
            return;
        }
        // 动画完整播至尾帧时，以 360 cm/s 温和前速交回地面行走模式
        if (Clock >= float(LastIdx))
        {
            Finish(ExitForward * 360.0, true);
            return;
        }
        return;
    }

    // ========================================================================
    // 分支 3：悬崖飞跃（CliffLaunching）与滑行中主动跳离（JumpingOut）
    // ========================================================================
    if (State == ESlopeSlideState::CliffLaunching || State == ESlopeSlideState::JumpingOut)
    {
        // 按 120 Hz 步进时钟并钳制在尾帧，同步蒙太奇时间位置
        Clock = FMath::Min(Clock + Delta * 120.f, float(LastIdx));
        const FSlopeSlideSample S = SampleTrack(*Track, Clock);
        Anim->Montage_SetPosition(Montage, S.SourceTime);

        // 提取本帧相对上一帧的动画前向位移增量（Y 轴）与竖直位移增量（Z 轴）
        const double AnimFwd = double(S.Root.Y - PrevExitRoot.Y);
        const double AnimUp = double(S.Root.Z - PrevExitRoot.Z);
        // 更新上一帧根位移缓存
        PrevExitRoot = S.Root;

        // 计算保底水平携带惯性步长：悬崖飞跃保留 68% 起跳初速，主动跳离保留 62% 起跳初速
        const double MinCarryFwd = double(ExitStartSpeed) * (State == ESlopeSlideState::CliffLaunching ? 0.68 : 0.62) * double(Delta);
        // 水平步进取动画前移与保底惯性的较大值，防止高空动作中段突然失速
        const double FwdStep = FMath::Max(AnimFwd, MinCarryFwd);
        // 累加水平位移与原始动画竖直位移，完整保留 Hun_Huasha_End_ToJump / SlopeJump 强烈的腾空起跳弧线
        // Preserve the dramatic upward launch boost from Hun_Huasha_End_ToJump / SlopeJump!
        ExitOrigin += ExitForward * FwdStep + FVector::UpVector * AnimUp;

        // 空中期间将俯仰角与翻滚角平滑恢复至 0° 水平姿态
        CurrentPitch = FMath::FInterpTo(CurrentPitch, 0.f, Delta, 10.f);
        CurrentRoll = FMath::FInterpTo(CurrentRoll, 0.f, Delta, 10.f);
        const FRotator ActorRot(CurrentPitch, CurrentYaw, CurrentRoll);

        // 碰撞扫掠开关控制：主动跳离全程开启扫掠；悬崖飞跃在离坡时间 LaunchTime 之后再延后 0.20 秒开启，
        // 避免起跳离坡瞬间胶囊体刮蹭悬崖坡唇而提前卡断飞跃
        FHitResult Hit;
        const bool bEnableSweep = (State == ESlopeSlideState::JumpingOut) || (S.SourceTime >= Track->LaunchTime + 0.20f);
        // 设置角色世界位置与旋转，必要时由引擎执行胶囊体扫掠并填充命中结果 Hit
        Pawn->SetActorLocationAndRotation(ExitOrigin + FVector::UpVector * (Half + 1.5), ActorRot, bEnableSweep, &Hit);

        // 悬崖飞跃尚未越过 LaunchTime（仍处于坡唇助跑滑行段）时继续显示沙尘特效
        const bool bStillOnRamp = (State == ESlopeSlideState::CliffLaunching) && (S.SourceTime < Track->LaunchTime);
        UpdateDustProps(bStillOnRamp, Delta);

        // 若下落期间（AnimUp <= 0）扫掠提前撞击可站立地面（法线 Z > 0.65），或动画已播完尾帧，则平滑交接回引擎物理
        // If descending and capsule hits floor early, or clip finishes, hand cleanly to gravity/falling!
        if ((Hit.bBlockingHit && Hit.ImpactNormal.Z > 0.65f && AnimUp <= 0.0) || Clock >= float(LastIdx))
        {
            // 计算交接速度：水平保留至少 480 cm/s（或 55% 起跳初速）；竖直速度取 <= 0 的向下分量（防止交接瞬间误触发二次上弹），
            // 分母用 Max(0.005, Delta) 防止极小帧时间导致除零爆炸
            const FVector HandoffVel = ExitForward * FMath::Max(480.f, ExitStartSpeed * 0.55f) +
                                       FVector::UpVector * FMath::Min(0.f, float(AnimUp / FMath::Max(0.005f, Delta)));
            // 若已撞击可站立地面则直接切回地面行走模式（MOVE_Walking），否则切回自由落体模式（MOVE_Falling）
            Finish(HandoffVel, Hit.bBlockingHit && Hit.ImpactNormal.Z > 0.65f);
            return;
        }
    }
}

// Finish：结束滑沙状态，清理所有运行时变量并将控制权安全交还给 CharacterMovementComponent
void USlopeSlideComponent::Finish(const FVector &ExitVelocity, bool bKeepGroundMode)
{
    // 立即隐藏全部程序化沙尘网格
    UpdateDustProps(false, 0.f);
    // 解除当前赛道引用
    ActiveTrack = nullptr;
    // 设置 0.65 秒冷却时间，防止角色刚退出赛道就立刻被重新吸回滑沙状态
    Cooldown = 0.65f;
    // 重置所有滑行运动学与姿态插值变量
    CurrentSpeed = 0.f;
    LateralOffset = 0.f;
    SteerSmooth = 0.f;
    CurrentPitch = 0.f;
    CurrentRoll = 0.f;

    // 若宿主角色仍然有效，则恢复姿态、停止蒙太奇并移交移动模式与速度
    if (Pawn)
    {
        // 检查角色是否还残留非零的 Pitch 或 Roll 倾角，若是则强制摆正只保留 Yaw 朝向
        const FRotator Cur = Pawn->GetActorRotation();
        if (!FMath::IsNearlyZero(Cur.Pitch) || !FMath::IsNearlyZero(Cur.Roll))
            Pawn->SetActorRotation(FRotator(0.f, Cur.Yaw, 0.f));

        // 以 0.16 秒淡出时间平滑停止当前滑沙动态蒙太奇，过渡回常规移动混合空间
        if (auto *Anim = Pawn->GetMesh()->GetAnimInstance())
            Anim->Montage_Stop(0.16f, Montage);

        // 获取角色移动组件，将之前被 DisableMovement() 置为 MOVE_None 的移动模式恢复正常
        auto *Move = Pawn->GetCharacterMovement();
        if (Move->MovementMode == MOVE_None)
            Move->SetMovementMode(bKeepGroundMode ? MOVE_Walking : MOVE_Falling);
        // 若调用方指定了非零的退出交接速度，则直接写入移动组件速度矢量实现动量继承
        if (!ExitVelocity.IsNearlyZero())
            Move->Velocity = ExitVelocity;
    }

    // 清空蒙太奇指针与动作名称，状态机复位为 Idle
    Montage = nullptr;
    Action = NAME_None;
    State = ESlopeSlideState::Idle;
}
