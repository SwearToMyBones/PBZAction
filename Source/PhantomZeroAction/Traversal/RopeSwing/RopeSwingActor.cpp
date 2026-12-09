// ============================================================================
// 文件名：RopeSwingActor.cpp
// 功能说明：实现悬挂荡绳关卡 Actor（ARopeSwingActor）的程序化建模、TG_PostPhysics
//           双手零延迟锁定以及脱手/空闲状态下的阻尼受迫单摆物理仿真。
// 核心原理：
//   1. TG_PostPhysics 手锁：将 Tick 分组置于物理与骨骼更新之后，同时把抓握角色的
//      SkeletalMeshComponent 设为 Tick 先决条件，确保读取 hand_r/hand_l 插槽时
//      拿到的是本帧最终骨骼矩阵，杜绝 1 帧视觉滞后。
//   2. 阻尼单摆常微分方程（ODE）：
//      α = -(g / L) * sin(θ - θ_breeze) - c * ω
//      采用半隐式欧拉积分（先更新 ω 再更新 θ），兼具物理真实感与数值稳定性。
// ============================================================================

// 引入自身对应的头文件（UE IWYU 要求 .cpp 文件首行必须包含匹配头文件）
#include "Traversal/RopeSwing/RopeSwingActor.h"
// 引入场景组件头文件，用于创建枢轴与 A/B 锚点（USceneComponent）
#include "Components/SceneComponent.h"
// 引入骨骼网格组件头文件，用于读取抓握角色的 hand_r/hand_l 插槽位置及管理 Tick 依赖
#include "Components/SkeletalMeshComponent.h"
// 引入静态网格组件头文件，用于程序化构建绳段、挂环和绳结网格
#include "Components/StaticMeshComponent.h"
// 引入静态网格资产头文件，用于加载引擎内置 Cylinder 和 Sphere 基础几何体
#include "Engine/StaticMesh.h"
// 引入材质接口头文件，用于给绳身和绳结赋予可配置的视觉材质
#include "Materials/MaterialInterface.h"

// 匿名命名空间：限定绳索几何常量仅在当前翻译单元内部可见
namespace
{
// 枢轴到抓握点之间上段主绳的分段数量（10 节圆柱拼接成紧绷主绳）
constexpr int32 UpperSegmentCount = 10;
// 抓握点下方自然垂出的尾绳分段数量（2 节圆柱）
constexpr int32 TailSegmentCount = 2;
// 尾绳总长度（单位：cm，默认 72 cm）
constexpr float TailLength = 72.f;
// 绳身截面缩放系数：UE 基础圆柱体默认直径为 100 cm，缩放 0.055 即约 5.5 cm 粗的编织麻绳，在天空和峡谷背景下清晰可见
constexpr float RopeThickness = 0.055f; // ~5.5 cm thick braided hemp rope (clearly visible against sky/chasm)
} // namespace

// 构造函数：配置 PostPhysics Tick 组并初始化组件层次结构与默认锚点布局
ARopeSwingActor::ARopeSwingActor()
{
    // 允许绳索每帧更新（抓取时实时跟随双手，空闲/脱手时模拟单摆晃动）
    PrimaryActorTick.bCanEverTick = true;
    // 关键设置：将 Tick 分组设为 TG_PostPhysics（物理与骨骼动画评估之后），
    // 确保本帧读取角色骨骼网格的 hand_r / hand_l 插槽位置时 100% 是最新变换，避免手绳错位！
    // Tick in PostPhysics so skeletal mesh bone transforms (hand_r/hand_l) are 100% up-to-date this frame!
    PrimaryActorTick.TickGroup = TG_PostPhysics;

    // 创建顶部悬挂枢轴并设为根组件
    PivotRoot = CreateDefaultSubobject<USceneComponent>(TEXT("PivotRoot"));
    RootComponent = PivotRoot;

    // 创建 A 端平台锚点挂载在枢轴下，默认位于枢轴左侧 490 cm、下方 595 cm 处
    AnchorA = CreateDefaultSubobject<USceneComponent>(TEXT("AnchorA"));
    AnchorA->SetupAttachment(PivotRoot);
    AnchorA->SetRelativeLocation(FVector(-490.f, 0.f, -595.f));

    // 创建 B 端平台锚点挂载在枢轴下，默认位于枢轴右侧 490 cm、下方 595 cm 处（与 AnchorA 对称跨度约 9.8 米）
    AnchorB = CreateDefaultSubobject<USceneComponent>(TEXT("AnchorB"));
    AnchorB->SetupAttachment(PivotRoot);
    AnchorB->SetRelativeLocation(FVector(490.f, 0.f, -595.f));
}

// EnsureRopeVisuals：确保程序化分节绳索及挂环/绳结网格已创建，并在已存在时仅刷新材质
void ARopeSwingActor::EnsureRopeVisuals()
{
    // 同步加载引擎内置基础圆柱体（高 100 cm、直径 100 cm）与基础球体（直径 100 cm）资产
    UStaticMesh *Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    UStaticMesh *Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    // 若任一基础资产加载失败则直接中止构建
    if (!Cyl || !Sphere)
        return;

    // 总绳段数 = 10 节上段主绳 + 2 节尾绳 = 12 节
    const int32 TotalSegs = UpperSegmentCount + TailSegmentCount;
    // 若绳段数组已构建完毕且首元素有效（例如编辑器反复触发 OnConstruction 时），仅更新材质后直接返回避免重复创建
    if (RopeSegments.Num() == TotalSegs && IsValid(RopeSegments[0]))
    {
        for (auto &Seg : RopeSegments)
        {
            if (IsValid(Seg) && RopeMaterial)
                Seg->SetMaterial(0, RopeMaterial);
        }
        if (IsValid(KnotMesh) && KnotMaterial)
            KnotMesh->SetMaterial(0, KnotMaterial);
        if (IsValid(RingMesh) && KnotMaterial)
            RingMesh->SetMaterial(0, KnotMaterial);
        return;
    }

    // 首次创建或失效重建：清空旧数组后循环创建全部 12 节绳段静态网格组件
    RopeSegments.Empty();
    for (int32 I = 0; I < TotalSegs; ++I)
    {
        // 以当前 Actor 为 Outer 动态实例化静态网格组件
        auto *Seg = NewObject<UStaticMeshComponent>(this);
        // 绑定圆柱体网格
        Seg->SetStaticMesh(Cyl);
        // 绳体纯属视觉表现，禁用碰撞避免阻挡角色胶囊体或相机弹簧臂
        Seg->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        // 开启阴影投射，让悬空绳索在崖壁和地面上投出真实影子增强空间纵深感
        Seg->SetCastShadow(true);
        // 启用绝对世界位置、旋转、缩放，后续由 LayoutRope 直接写入精确的世界变换，不受父节点变换干扰
        Seg->SetUsingAbsoluteLocation(true);
        Seg->SetUsingAbsoluteRotation(true);
        Seg->SetUsingAbsoluteScale(true);
        // 若配置了麻绳材质则应用到第 0 号材质槽
        if (RopeMaterial)
            Seg->SetMaterial(0, RopeMaterial);
        // 挂载到枢轴根组件并手动注册到场景渲染系统
        Seg->SetupAttachment(PivotRoot);
        Seg->RegisterComponent();
        RopeSegments.Add(Seg);
    }

    // 创建顶部悬挂固定环（用球体网格缩放模拟），关闭阴影以免遮挡顶部支点视觉
    RingMesh = NewObject<UStaticMeshComponent>(this);
    RingMesh->SetStaticMesh(Sphere);
    RingMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    RingMesh->SetCastShadow(false);
    RingMesh->SetUsingAbsoluteLocation(true);
    RingMesh->SetUsingAbsoluteRotation(true);
    RingMesh->SetUsingAbsoluteScale(true);
    if (KnotMaterial)
        RingMesh->SetMaterial(0, KnotMaterial);
    RingMesh->SetupAttachment(PivotRoot);
    RingMesh->RegisterComponent();

    // 创建绳尾防滑绳结球（用球体网格略微拉长模拟），开启阴影投射
    KnotMesh = NewObject<UStaticMeshComponent>(this);
    KnotMesh->SetStaticMesh(Sphere);
    KnotMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    KnotMesh->SetCastShadow(true);
    KnotMesh->SetUsingAbsoluteLocation(true);
    KnotMesh->SetUsingAbsoluteRotation(true);
    KnotMesh->SetUsingAbsoluteScale(true);
    if (KnotMaterial)
        KnotMesh->SetMaterial(0, KnotMaterial);
    KnotMesh->SetupAttachment(PivotRoot);
    KnotMesh->RegisterComponent();
}

// OnConstruction：在编辑器中放置、移动或修改属性时自动调用，实时预览绳索垂挂造型
void ARopeSwingActor::OnConstruction(const FTransform &Transform)
{
    // 调用父类构造脚本
    Super::OnConstruction(Transform);
    // 确保所有程序化绳段与装饰球均已创建并同步最新材质
    EnsureRopeVisuals();
    // 获取顶部挂点并计算默认垂挂抓握点，沿竖直向下（-UpVector）摆放绳索便于关卡编辑直观查看
    const FVector Pivot = GetPivotLocation();
    CurrentGrabWorld = GetIdleGrabPoint();
    LayoutRope(Pivot, CurrentGrabWorld, -FVector::UpVector);
}

// BeginPlay：运行时初始化摆动平面主轴和绳索静态垂挂参数
void ARopeSwingActor::BeginPlay()
{
    // 调用父类 BeginPlay
    Super::BeginPlay();
    // 确保运行时可视化绳段完整就绪
    EnsureRopeVisuals();
    // 根据 A、B 两端锚点在水平面内的连线确定主摆动平面轴向 SwingAxis
    SwingAxis = (GetAnchorBLocation() - GetAnchorALocation()).GetSafeNormal2D();
    // 若 A、B 锚点水平坐标意外重合，回退为世界 X 轴正向以防零向量异常
    if (SwingAxis.IsNearlyZero())
        SwingAxis = FVector::ForwardVector;
    // 计算自然状态下的上段主绳长度（总长减去尾绳长，保底至少 100 cm）
    CurrentUpperLen = FMath::Max(100.f, RopeLength - TailLength);
    // 初始化抓握点为静止垂挂位置并排布首帧绳体
    CurrentGrabWorld = GetIdleGrabPoint();
    LayoutRope(GetPivotLocation(), CurrentGrabWorld, -FVector::UpVector);
}

// GetPivotLocation：安全返回顶部枢轴的世界坐标（组件无效时回退到 Actor 原点）
FVector ARopeSwingActor::GetPivotLocation() const
{
    return PivotRoot ? PivotRoot->GetComponentLocation() : GetActorLocation();
}

// GetAnchorALocation：安全返回 A 端平台锚点的世界坐标
FVector ARopeSwingActor::GetAnchorALocation() const
{
    return AnchorA ? AnchorA->GetComponentLocation() : GetActorLocation();
}

// GetAnchorBLocation：安全返回 B 端平台锚点的世界坐标
FVector ARopeSwingActor::GetAnchorBLocation() const
{
    return AnchorB ? AnchorB->GetComponentLocation() : GetActorLocation();
}

// GetIdleGrabPoint：计算绳索自然垂直垂挂时的抓握点世界坐标（顶部枢轴正下方 RopeLength - TailLength 处）
FVector ARopeSwingActor::GetIdleGrabPoint() const
{
    return GetPivotLocation() - FVector::UpVector * (RopeLength - TailLength);
}

// BeginGrab：角色在动画 GrabTime 瞬间抓住绳索时调用，建立双手锁定与 Tick 依赖关系
void ARopeSwingActor::BeginGrab(USkeletalMeshComponent *InHolderMesh)
{
    // 弱引用保存抓握角色的骨骼网格指针，标记为已抓握状态并清零手绳间距诊断值
    HolderMesh = InHolderMesh;
    bGrabbed = true;
    LastVisualGrabGap = 0.0;
    // 若传入骨骼网格有效，将其加入本 Actor 的 Tick 先决条件列表：
    // 与构造函数中的 TG_PostPhysics 形成双重保障，确保骨骼动画本帧求值完毕后再执行本绳索的 Tick
    if (IsValid(InHolderMesh))
        AddTickPrerequisiteComponent(InHolderMesh);
    // 重新刷新摆动平面水平主轴（兼容动态移动过的锚点）
    SwingAxis = (GetAnchorBLocation() - GetAnchorALocation()).GetSafeNormal2D();
    if (SwingAxis.IsNearlyZero())
        SwingAxis = FVector::ForwardVector;
    // 立即在同一帧内把绳索吸附到角色双手中心，避免第一帧出现视觉跳变
    if (IsValid(InHolderMesh))
    {
        const FVector Pivot = GetPivotLocation();
        // 读取右手（hand_r）与左手（hand_l）插槽的世界坐标并取中点，作为双手紧握的绳索着力点
        const FVector HandMid = (InHolderMesh->GetSocketLocation(TEXT("hand_r")) +
                                 InHolderMesh->GetSocketLocation(TEXT("hand_l"))) *
                                0.5f;
        // 计算从顶部挂点指向双手中心的向量
        const FVector Vec = HandMid - Pivot;
        CurrentGrabWorld = HandMid;
        // 按实际枢轴-手距更新当前上段主绳长度（下限 100 cm）
        CurrentUpperLen = FMath::Max(100.f, float(Vec.Size()));
        // 用反正切函数 atan2(水平摆幅分量, 竖直向下分量) 计算初始摆角（竖直分量下限 20 cm 防止平举时畸变）
        SwingAngle = FMath::Atan2(float(FVector::DotProduct(Vec, SwingAxis)), FMath::Max(20.f, float(-Vec.Z)));
        // 刚抓握瞬间角速度清零，后续帧通过手部摆角变化率重新估算
        SwingOmega = 0.f;
        // 计算抓握点下方尾绳的自然垂偏方向：72% 顺着主绳惯性方向 + 28% 受重力竖直向下拉扯
        const FVector TailDir = (Vec.GetSafeNormal() * 0.72f - FVector::UpVector * 0.28f).GetSafeNormal();
        // 立刻刷新所有绳段网格到双手位置
        LayoutRope(Pivot, HandMid, TailDir);
    }
}

// ReleaseGrab：角色在动画 ReleaseTime 瞬间撒手跃向对岸时调用，解除手部锁定并转入自由阻尼单摆
void ARopeSwingActor::ReleaseGrab()
{
    // 若先前注册过骨骼网格 Tick 先决条件，先解除依赖关系恢复独立调度
    if (HolderMesh.IsValid())
        RemoveTickPrerequisiteComponent(HolderMesh.Get());
    // 清空弱引用与抓握标志
    HolderMesh = nullptr;
    bGrabbed = false;
    // 依据牛顿第三定律：角色向前蹬离松手时给绳索施加向后的反作用力，
    // 因此将绳索原有的向前摆动角速度衰减至 15% 并限幅在 [-0.55, 0.55] rad/s 内，
    // 让绳索平缓让开正在空翻的角色并在重力作用下自然回摆，避免高速前甩穿透角色双腿
    // Newton's 3rd law: pushing off forward dampens forward rope momentum so the rope clears the flipping character
    // cleanly and swings back smoothly under gravity instead of whipping through the character's legs.
    SwingOmega = FMath::Clamp(SwingOmega * 0.15f, -0.55f, 0.55f);
}

// LayoutRope：将顶部挂环、10 节上段主绳、2 节下段尾绳以及底部绳结精确排布到世界空间
void ARopeSwingActor::LayoutRope(const FVector &Pivot, const FVector &GrabPoint, const FVector &TailDir)
{
    // 防御性校验：确认绳段组件数组长度齐全
    if (RopeSegments.Num() < UpperSegmentCount + TailSegmentCount)
        return;

    // 摆放顶部悬挂固定环球在 Pivot 处，缩放 0.16（基础球直径 100 cm -> 实际直径 16 cm）
    if (IsValid(RingMesh))
    {
        RingMesh->SetWorldLocationAndRotation(Pivot, FRotator::ZeroRotator);
        RingMesh->SetWorldScale3D(FVector(0.16f, 0.16f, 0.16f));
    }

    // 计算从枢轴指向抓握点的主绳矢量及其长度（下限 20 cm 防除零）与单位方向
    const FVector Span = GrabPoint - Pivot;
    const float UpperLen = FMath::Max(20.f, Span.Size());
    const FVector UpperDir = Span / UpperLen;
    // 构造旋转四元数：让 UE 基础圆柱体默认的局部 Z 轴（圆柱中轴线）精准对齐主绳方向 UpperDir
    // Slight natural slack/catenary when idle, taut straight line while bearing weight!
    const FQuat UpperRot = FRotationMatrix::MakeFromZ(UpperDir).ToQuat();
    // 计算每一节上段主绳的理论分段长度
    const float SegLen = UpperLen / float(UpperSegmentCount);

    // 依次排布 10 节上段主绳圆柱体
    for (int32 I = 0; I < UpperSegmentCount; ++I)
    {
        auto *Seg = RopeSegments[I].Get();
        if (!IsValid(Seg))
            continue;
        // 第 I 节的几何中心位于距枢轴 (I + 0.5) * SegLen 处
        const FVector Mid = Pivot + UpperDir * ((float(I) + 0.5f) * SegLen);
        // 写入该节绳段的世界坐标与朝向
        Seg->SetWorldLocationAndRotation(Mid, UpperRot);
        // 写入世界缩放：X/Y 为绳粗，Z 轴按基础圆柱高度 100 cm 换算，并额外加 1.5 cm 轻微重叠以彻底遮住节间缝隙
        Seg->SetWorldScale3D(FVector(RopeThickness, RopeThickness, (SegLen + 1.5f) / 100.f));
    }

    // 归一化尾绳方向并构造尾绳旋转四元数
    const FVector CleanTail = TailDir.GetSafeNormal();
    const FQuat TailRot = FRotationMatrix::MakeFromZ(CleanTail).ToQuat();
    // 计算每节尾绳的理论长度
    const float TailSegLen = TailLength / float(TailSegmentCount);
    // 依次排布抓握点下方的 2 节尾绳圆柱体
    for (int32 I = 0; I < TailSegmentCount; ++I)
    {
        auto *Seg = RopeSegments[UpperSegmentCount + I].Get();
        if (!IsValid(Seg))
            continue;
        // 第 I 节尾绳的中心位于抓握点沿 CleanTail 方向 (I + 0.5) * TailSegLen 处
        const FVector Mid = GrabPoint + CleanTail * ((float(I) + 0.5f) * TailSegLen);
        Seg->SetWorldLocationAndRotation(Mid, TailRot);
        // 尾绳比主绳略细 8%（RopeThickness * 0.92），Z 轴加 1.0 cm 重叠消除接缝
        Seg->SetWorldScale3D(FVector(RopeThickness * 0.92f, RopeThickness * 0.92f, (TailSegLen + 1.0f) / 100.f));
    }

    // 摆放尾绳最末端的防滑绳结球，缩成长椭球造型（13×13×16 cm）并对齐尾绳朝向
    if (IsValid(KnotMesh))
    {
        const FVector Tip = GrabPoint + CleanTail * TailLength;
        KnotMesh->SetWorldLocationAndRotation(Tip, TailRot);
        KnotMesh->SetWorldScale3D(FVector(0.13f, 0.13f, 0.16f));
    }
}

// Tick：每帧（TG_PostPhysics 阶段）更新绳索姿态——抓握时锁手，自由时解算阻尼单摆微分方程
void ARopeSwingActor::Tick(float DeltaTime)
{
    // 调用父类 Tick
    Super::Tick(DeltaTime);
    // 获取当前顶部挂点坐标与静止上段主绳基准长度
    const FVector Pivot = GetPivotLocation();
    const float UpperRestLen = FMath::Max(100.f, RopeLength - TailLength);

    // ========================================================================
    // 分支 1：角色抓握中（TG_PostPhysics 双手零延迟锁定模式）
    // ========================================================================
    if (bGrabbed && HolderMesh.IsValid())
    {
        // 读取本帧骨骼更新后的右手与左手插槽最新世界坐标
        const FVector HandR = HolderMesh->GetSocketLocation(TEXT("hand_r"));
        const FVector HandL = HolderMesh->GetSocketLocation(TEXT("hand_l"));
        // 直接锁定到双手插槽的中点（荡绳动作中左右手紧握在绳体同一点上）
        // Lock directly onto midpoint between hands (hand_r & hand_l clasp right together on the rope!).
        const FVector HandMid = (HandR + HandL) * 0.5f;
        CurrentGrabWorld = HandMid;

        // 计算从挂点到双手中心的矢量并更新实时上段绳长
        const FVector Vec = HandMid - Pivot;
        CurrentUpperLen = FMath::Max(100.f, float(Vec.Size()));
        // 缓存上一帧摆角，用于有限差分估算当前摆动角速度
        const float PrevAngle = SwingAngle;
        // 将绳索矢量投影到水平摆动主轴 SwingAxis 与竖直向下轴 -Z 上
        const float Along = float(FVector::DotProduct(Vec, SwingAxis));
        const float Down = FMath::Max(20.f, float(-Vec.Z));
        // 计算最新摆角 SwingAngle = atan2(Along, Down)（弧度）
        SwingAngle = FMath::Atan2(Along, Down);
        // 避免帧间隔过小时除零：估算瞬时角速度并通过指数平滑滤波（速率 14）抑制骨骼微抖，为脱手瞬间提供平滑初速度
        if (DeltaTime > SMALL_NUMBER)
        {
            const float RawOmega = (SwingAngle - PrevAngle) / DeltaTime;
            SwingOmega = FMath::Lerp(SwingOmega, RawOmega, FMath::Min(1.f, DeltaTime * 14.f));
        }

        // 计算尾绳倾斜方向（72% 顺主绳切向 + 28% 竖直重力方向）并刷新整根绳体模型
        const FVector TailDir = (Vec.GetSafeNormal() * 0.72f - FVector::UpVector * 0.28f).GetSafeNormal();
        LayoutRope(Pivot, HandMid, TailDir);

        // 实时测量角色双手中心与实际渲染出的第 10 节上段主绳末端之间的几何间距（供自动化验证断言手绳紧贴）
        // Measure genuine rendered distance between Manny's hands and the last upper rope segment endpoint.
        if (RopeSegments.Num() >= UpperSegmentCount && IsValid(RopeSegments[UpperSegmentCount - 1]))
        {
            const auto *LastSeg = RopeSegments[UpperSegmentCount - 1].Get();
            // 从实际组件 Z 缩放值反推出去掉 1.5 cm 接缝重叠量后的真实分段长度
            const float SegLen = FMath::Max(0.f, float(LastSeg->GetComponentScale().Z) * 100.f - 1.5f);
            // 沿最后一节圆柱体的局部 +Z 轴（GetUpVector）从其中心推进半个段长，即得到实际渲染末端坐标
            const FVector RenderedTip = LastSeg->GetComponentLocation() + LastSeg->GetUpVector() * (SegLen * 0.5f);
            // 计算双手中心到实际渲染末端的欧氏距离（理想情况下趋近 0 cm）
            LastVisualGrabGap = FVector::Dist(HandMid, RenderedTip);
        }
        return;
    }

    // ========================================================================
    // 分支 2：脱手后或空闲状态（阻尼受迫单摆常微分方程 ODE 物理仿真）
    // ========================================================================
    // Free physical damped pendulum after release (or gentle ambient breeze sway when idle!).
    // 累加空闲时钟用于驱动微风正弦波
    IdleTime += DeltaTime;
    // 将抓握时可能略微伸缩的上段主绳长度平滑恢复回自然绳长 UpperRestLen
    CurrentUpperLen = FMath::FInterpTo(CurrentUpperLen, UpperRestLen, DeltaTime, 5.f);
    // 单摆固有角频率平方 ω_0² = g / L：UE5 使用厘米为单位，故标准重力加速度 g = 980 cm/s²，摆长下限 120 cm 防过快震荡
    const float GravityOverL = 980.f / FMath::Max(120.f, RopeLength);
    // 线性空气与绳结粘滞阻尼系数 c = 0.72（决定脱手后大幅摆动衰减归稳的快慢）
    const float Damping = 0.72f;
    // 环境微风扰动目标平衡角 θ_breeze：以 1.35 rad/s 频率在 ±2.4° 之间做柔和正弦摆动，让静止场景富有生机
    const float BreezeTarget = FMath::Sin(IdleTime * 1.35f) * FMath::DegreesToRadians(2.4f);
    // 阻尼受迫单摆常微分方程（Damped Pendulum ODE）：
    //   θ'' = α = -(g / L) * sin(θ - θ_breeze) - Damping * θ'
    const float Alpha = -GravityOverL * FMath::Sin(SwingAngle - BreezeTarget) - Damping * SwingOmega;
    // 采用半隐式欧拉积分（Symplectic Euler）：先用角加速度更新角速度 ω，再用新角速度推进摆角 θ，比显式欧拉更不易能量发散
    SwingOmega += Alpha * DeltaTime;
    SwingAngle += SwingOmega * DeltaTime;

    // 将单摆极坐标摆角 SwingAngle 投影回三维世界单位方向向量：
    //   水平分量 = SwingAxis * sin(θ)，竖直向下分量 = -UpVector * cos(θ)
    const FVector PendulumDir = (SwingAxis * FMath::Sin(SwingAngle) - FVector::UpVector * FMath::Cos(SwingAngle))
                                    .GetSafeNormal();
    // 沿摆杆方向推进 CurrentUpperLen 得到当前帧抓握点世界坐标，并令尾绳顺着摆杆方向自然延展排布全绳
    CurrentGrabWorld = Pivot + PendulumDir * CurrentUpperLen;
    LayoutRope(Pivot, CurrentGrabWorld, PendulumDir);
}
