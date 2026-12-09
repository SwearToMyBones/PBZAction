// ============================================================================
// DownSlideComponent.cpp
// 功能概述：
//   UDownSlideComponent 峭壁/陡坡插刃速降组件的完整运行时实现。
//   主要涵盖以下五大模块：
//     1. 生命周期与视觉道具：动态构建挂载于右手（hand_r）的匕首模型与世界空间火星拖尾池，并按帧投影到岩面迸发火花。
//     2. 岩壁几何解析与触发筛选：从带 "DownSlideWall" 标签的静态网格解析正交斜面坐标系，区分悬崖顶缘（CliffEdge）与对面高台（OppositeWall）两种入场方式。
//     3. 120Hz 预烘焙轨道采样与动态蒙太奇同步：冻结动画自动播放，由采样时钟手动驱动蒙太奇帧位置与根位移积分。
//     4. 完整状态机驱动：Entering（迈步/飞跃/入刃）-> TwoHands -> Switching -> OneHand -> Landing（着陆扭曲对齐或高空跳出自由落体）。
//     5. 退出清理：恢复胶囊体碰撞、摆正角色姿态、停止蒙太奇并交还移动控制权。
// ============================================================================

// 引入本组件对应的头文件（UE 规范要求 .cpp 中匹配头文件必须排在所有 #include 的第一行，以验证其自包含性）
#include "Traversal/DownSlide/DownSlideComponent.h"
// 引入遍历动作协调器，用于查询当前角色是否已处于其它遍历动作互斥状态以及检测玩家移动输入
#include "Core/TraversalCoordinatorComponent.h"
// 引入动画实例基类，用于播放动态蒙太奇并手动控制播放位置与播放速率
#include "Animation/AnimInstance.h"
// 引入动画蒙太奇类，管理运行时动态创建的临时动作片段
#include "Animation/AnimMontage.h"
// 引入动画序列类，作为各速降阶段预烘焙轨道对应的源动画资产
#include "Animation/AnimSequence.h"
// 引入角色胶囊体组件，用于读取角色半高并临时忽略目标岩壁的移动碰撞
#include "Components/CapsuleComponent.h"
// 引入骨骼网格体组件，用于获取 AnimInstance、右手插槽 hand_r 世界坐标以及设置 Tick 先后依赖
#include "Components/SkeletalMeshComponent.h"
// 引入静态网格体组件，用于读取岩壁局部包围盒以及动态创建匕首和火星模型
#include "Components/StaticMeshComponent.h"
// 引入静态网格资产类，用于加载引擎内置的基础立方体网格
#include "Engine/StaticMesh.h"
// 引入世界上下文类，用于发起场景射线检测（LineTraceSingleByChannel）与 Actor 遍历
#include "Engine/World.h"
// 引入引擎工具头文件，提供高效遍历关卡中指定类型 Actor 的 TActorIterator 模板
#include "EngineUtils.h"
// 引入角色基类 ACharacter
#include "GameFramework/Character.h"
// 引入角色移动组件，用于查询是否在地面、禁用/恢复移动模式及设置高空跳出初速度
#include "GameFramework/CharacterMovementComponent.h"
// 引入材质基类接口，用于为动态创建的匕首和火星组件赋予自定义材质
#include "Materials/MaterialInterface.h"

// 匿名命名空间：仅在当前编译单元（本 .cpp 文件）内可见的内部常量与纯数学辅助函数
namespace
{
// 距离底部地面剩余沿斜面长度小于等于 140.3 cm 时，自动触发蹬壁落地（Landing）动作
constexpr float DefaultLandTriggerHeight = 140.3f;
// 双手切单手（Switch）过渡动画本身大约消耗的下坠斜长（377 cm），用于倒推开始切换的触发高度
constexpr float DefaultSwitchDrop = 377.0f;
// 世界空间火星拖尾静态网格池的数量（同时循环复用 8 根火星拉丝）
constexpr int32 SparkCount = 8;

// 四次方缓入缓出曲线（Ease-In-Out Quartic）：将归一化时间 T ∈ [0, 1] 映射为“极慢起步 -> 急剧加速 -> 急剧减速 -> 平稳停住”的权重
float QuarticInOut(float T)
{
    // 将输入参数严格钳制在 [0, 1] 区间，防止越界导致曲线值发散
    T = FMath::Clamp(T, 0.f, 1.f);
    // 前半段（0 <= T < 0.5）：y = 8 * T^4，在 T = 0.5 处平滑到达 0.5
    if (T < 0.5f)
        return 8.f * T * T * T * T;
    // 后半段（0.5 <= T <= 1）：令 U = -2*T + 2 = 2*(1 - T)，对称映射到 y = 1 - U^4 / 2，在 T = 1 处平滑到达 1
    const float U = -2.f * T + 2.f;
    return 1.f - (U * U * U * U) * 0.5f;
}
} // namespace

// 构造函数：配置组件 Tick 属性
UDownSlideComponent::UDownSlideComponent()
{
    // 允许本组件在需要时注册到引擎的每帧 Tick 调度列表中
    PrimaryComponentTick.bCanEverTick = true;
    // 初始默认关闭 Tick，仅在触发速降进入激活状态后才动态开启，避免平时闲置消耗 CPU
    PrimaryComponentTick.bStartWithTickEnabled = false;
}

// 游戏开始生命周期回调：初始化角色引用、建立严格的 Tick 先后依赖链并预生成匕首与火星道具
void UDownSlideComponent::BeginPlay()
{
    // 调用父类 UActorComponent::BeginPlay() 完成基础组件初始化
    Super::BeginPlay();
    // 获取组件所属 Actor 并断言强制转换为 ACharacter（本组件只允许挂载到角色类上）
    Pawn = CastChecked<ACharacter>(GetOwner());
    // 设定 Tick 顺序：本组件必须在 CharacterMovementComponent 之后 Tick，防止角色移动组件覆盖我们本帧写入的位置
    AddTickPrerequisiteComponent(Pawn->GetCharacterMovement());
    // 设定 Tick 顺序：角色骨骼网格体必须在本组件之后 Tick，确保本帧刚更新完蒙太奇进度和角色位姿后，骨骼姿态与 hand_r 插槽立即在同一帧更新（消除 1 帧滞后）
    Pawn->GetMesh()->AddTickPrerequisiteComponent(this);
    // 动态创建并挂接匕首三件套与火星拖尾模型（初始全部隐藏）
    CreateVisualProps();
}

// 组件结束/销毁生命周期回调：确保安全退出速降并释放所有动态创建的静态网格组件
void UDownSlideComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    // 若销毁时仍处于速降激活状态，先执行完整退出清理（恢复碰撞、移动模式等）
    if (Active())
        Finish();
    // 依次检查有效性并销毁匕首刀刃、护手、刀柄三个动态静态网格组件
    if (IsValid(BladeMesh))
        BladeMesh->DestroyComponent();
    if (IsValid(GuardMesh))
        GuardMesh->DestroyComponent();
    if (IsValid(HiltMesh))
        HiltMesh->DestroyComponent();
    // 遍历销毁世界空间火星拖尾池中的全部动态网格组件
    for (auto &Spark : SparkMeshes)
    {
        if (IsValid(Spark))
            Spark->DestroyComponent();
    }
    // 清空火星组件指针数组
    SparkMeshes.Empty();
    // 调用父类 EndPlay 完成最终收尾
    Super::EndPlay(Reason);
}

// 运行时程序化创建匕首视觉模型（挂载于右手 hand_r）以及火星飞溅拖尾组件池
void UDownSlideComponent::CreateVisualProps()
{
    // 若角色或骨骼网格体尚未就绪，则直接跳过创建
    if (!Pawn || !Pawn->GetMesh())
        return;

    // 加载引擎内置的 100×100×100 cm 标准基础立方体静态网格（后续通过非均匀缩放拼出刀柄、护手、刀刃和细长火星）
    UStaticMesh *Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!Cube)
        return;

    // 局部辅助 Lambda：创建一个挂载到角色右手骨骼插槽 hand_r 上的无碰撞静态网格部件并默认隐藏
    const auto MakeHandPart = [&](const TCHAR *Name, const FVector &RelLoc, const FRotator &RelRot,
                                  const FVector &RelScale, UMaterialInterface *Mat) -> UStaticMeshComponent * {
        // 以 Pawn 为 Outer 动态实例化静态网格组件，指定可读组件名称便于调试观察
        auto *Comp = NewObject<UStaticMeshComponent>(Pawn, Name);
        // 赋予引擎基础立方体网格
        Comp->SetStaticMesh(Cube);
        // 彻底关闭物理碰撞，纯作视觉表现道具
        Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        // 关闭动态阴影投射以减少小道具阴影伪影与渲染开销
        Comp->SetCastShadow(false);
        // 设置相对于 hand_r 插槽的局部偏移位置（单位：cm）
        Comp->SetRelativeLocation(RelLoc);
        // 设置相对于 hand_r 插槽的局部旋转角度
        Comp->SetRelativeRotation(RelRot);
        // 设置相对于 hand_r 插槽的非均匀缩放（Cube 默认边长 100 cm，故缩放 0.01 对应 1 cm）
        Comp->SetRelativeScale3D(RelScale);
        // 若传入了有效材质，则覆盖第 0 号材质槽
        if (Mat)
            Comp->SetMaterial(0, Mat);
        // 将部件附着到角色骨骼网格体的右手骨骼插槽 "hand_r" 上，随手部动画同步运动
        Comp->SetupAttachment(Pawn->GetMesh(), TEXT("hand_r"));
        // 动态创建的组件必须显式调用 RegisterComponent() 才会注册到场景并参与渲染
        Comp->RegisterComponent();
        // 初始隐藏该部件（第二个参数 true 表示递归应用到子组件）
        Comp->SetVisibility(false, true);
        return Comp;
    };

    // 匕首装配布局：紧贴右手 hand_r 掌心，刀刃沿手部局部 -Z 轴向下刺出并直扎岩壁
    // （与原版 PBZ 的 WeaponParticle hand_r 偏移 (0, 0, -30) 及 UE5 Manny 重定向骨骼朝向完全一致）
    // 刀柄：位于掌心偏 +Z（4.5 cm），尺寸约 2.6 × 2.6 × 15 cm；若未配刀柄材质则回退使用刀刃材质
    HiltMesh = MakeHandPart(TEXT("DownSlideDaggerHilt"), FVector(0.f, 0.8f, 4.5f), FRotator::ZeroRotator,
                            FVector(0.026f, 0.026f, 0.15f), HiltMaterial ? HiltMaterial.Get() : BladeMaterial.Get());
    // 护手（刀格）：位于刀柄与刀刃交界处（-3.5 cm），尺寸约 3.8 × 11 × 2.0 cm，横向挡在掌底
    GuardMesh = MakeHandPart(TEXT("DownSlideDaggerGuard"), FVector(0.f, 0.8f, -3.5f), FRotator::ZeroRotator,
                             FVector(0.038f, 0.11f, 0.020f), HiltMaterial ? HiltMaterial.Get() : BladeMaterial.Get());
    // 刀刃：沿 hand_r 局部 -Z 向下延伸（中心位于 -21.5 cm），尺寸约 3.8 × 1.2 × 36 cm，形成锋利扁平短刃
    BladeMesh = MakeHandPart(TEXT("DownSlideDaggerBlade"), FVector(0.f, 0.8f, -21.5f), FRotator::ZeroRotator,
                             FVector(0.038f, 0.012f, 0.36f), BladeMaterial.Get());

    // 预分配并创建 SparkCount（8 个）世界空间火星拖尾组件，运行时动态定位到刀刃刮擦岩壁的精确切点处
    SparkMeshes.Reserve(SparkCount);
    for (int32 I = 0; I < SparkCount; ++I)
    {
        // 创建匿名静态网格组件作为单根火星拉丝
        auto *Spark = NewObject<UStaticMeshComponent>(Pawn);
        // 复用基础立方体，后续按飞行方向拉长压细成火星光条
        Spark->SetStaticMesh(Cube);
        // 关闭碰撞与阴影
        Spark->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Spark->SetCastShadow(false);
        // 启用世界绝对坐标/旋转/缩放：使火星虽然挂在 RootComponent 下受生命周期管理，但变换完全脱离角色朝向独立控制
        Spark->SetUsingAbsoluteLocation(true);
        Spark->SetUsingAbsoluteRotation(true);
        Spark->SetUsingAbsoluteScale(true);
        // 赋予高亮火星材质
        if (SparkMaterial)
            Spark->SetMaterial(0, SparkMaterial);
        // 挂接到角色根组件，注册并默认隐藏
        Spark->SetupAttachment(Pawn->GetRootComponent());
        Spark->RegisterComponent();
        Spark->SetVisibility(false, true);
        // 加入火星组件对象池数组
        SparkMeshes.Add(Spark);
    }
}

// 每帧刷新匕首显隐状态，并在启用火星时计算刀刃与岩壁的精确接触点与 8 根火星的高速飞溅轨迹
void UDownSlideComponent::UpdateVisualProps(bool bShowDagger, bool bShowSparks, float Delta)
{
    // 同步控制匕首刀刃、护手、刀柄三部件的可见性
    if (IsValid(BladeMesh))
        BladeMesh->SetVisibility(bShowDagger, true);
    if (IsValid(GuardMesh))
        GuardMesh->SetVisibility(bShowDagger, true);
    if (IsValid(HiltMesh))
        HiltMesh->SetVisibility(bShowDagger, true);

    // 若当前阶段不需要火星（如尚未插壁或已拔刃落地），或角色/骨骼无效，则立刻隐藏全部火星并提前返回
    if (!bShowSparks || !Pawn || !Pawn->GetMesh())
    {
        for (auto &Spark : SparkMeshes)
        {
            if (IsValid(Spark))
                Spark->SetVisibility(false, true);
        }
        return;
    }

    // 推进火星效果累计计时器（秒）
    SparkTimer += Delta;
    // 读取右手插槽 "hand_r" 当前帧的实时世界坐标
    const FVector HandWorld = Pawn->GetMesh()->GetSocketLocation(TEXT("hand_r"));
    // 计算右手位置到当前滑降平面的有符号垂直距离（正值表示在岩面外侧，负值表示在岩面内侧）
    const double SignedDist = SignedDistanceToActiveSurface(HandWorld);
    // 将右手沿岩壁外法线正交投影到紧贴岩壁外侧 2 cm 处的精确表面点，确保火星直接从刀刃切入岩石的刮擦点喷涌而出
    const FVector ContactPoint = HandWorld - CurrentSurf.SurfaceNormal * (SignedDist - 2.0);

    // 逐根更新 8 条火星拖尾的生命周期、飞溅方向、位置与拉丝尺寸
    for (int32 I = 0; I < SparkMeshes.Num(); ++I)
    {
        auto *Spark = SparkMeshes[I].Get();
        if (!IsValid(Spark))
            continue;
        // 为第 I 根火星生成确定性的快速循环进度 Cycle ∈ [0, 1)：
        // 每根火星拥有不同的循环频率（7.5 + 1.15*I 次/秒）和错开的初始相位（0.137*I），避免同步闪烁显得呆板
        const float Cycle = FMath::Frac(SparkTimer * (7.5f + I * 1.15f) + I * 0.137f);
        // 计算沿峭壁横向（LatAxis）的扇形散射偏移：按索引均匀向左右展开，并叠加高频正弦微抖动增强自然感
        const float AngleSpread = (float(I) - 3.5f) * 0.20f + FMath::Sin(SparkTimer * 25.f + I * 3.1f) * 0.10f;
        // 合成火星飞溅单位方向向量：
        //   - UpAxis（权重约 0.88 ± 0.12）：角色高速向下滑降，火星相对刀尖猛烈向上喷射；
        //   - SurfaceNormal（权重 0.30 + 0.28*Cycle）：随飞行进程逐渐向岩壁外侧弹开；
        //   - LatAxis（权重 AngleSpread）：左右呈扇形散射
        const FVector StreakDir = (CurrentSurf.UpAxis * (0.88f + 0.12f * FMath::Cos(I * 2.1f)) +
                                   CurrentSurf.SurfaceNormal * (0.30f + 0.28f * Cycle) +
                                   CurrentSurf.LatAxis * AngleSpread)
                                      .GetSafeNormal();
        // 计算本根火星沿飞行方向已飞出的距离：从起始 5 cm 快速冲出至约 57 / 73 / 89 cm（按 I % 3 分三档射程）
        const float Travel = 5.f + Cycle * (52.f + (I % 3) * 16.f);
        // 算出火星中心当前世界坐标
        const FVector Pos = ContactPoint + StreakDir * Travel;
        // 随生命周期从 22 cm 拉丝逐渐衰减缩短到 7 cm，粗细从 1.6 cm 变细到 0.8 cm，模拟火星飞散冷却消逝
        const float Length = FMath::Lerp(0.22f, 0.07f, Cycle);
        const float Thick = FMath::Lerp(0.016f, 0.008f, Cycle);
        // 设置火星世界位置与朝向（StreakDir.Rotation() 使立方体局部 X 轴对准飞行方向，配合 X 轴缩放 Length 形成光条）
        Spark->SetWorldLocationAndRotation(Pos, StreakDir.Rotation());
        Spark->SetWorldScale3D(FVector(Length, Thick, Thick));
        // 显示当前火星光条
        Spark->SetVisibility(true, true);
    }
}

// 计算任意世界空间坐标点到当前激活滑降平面的有符号垂直距离（单位：cm）
// 原理：平面点法式方程 d = (P - P0) · N，其中 N 为单位外法线；d > 0 在岩壁外侧，d = 0 在表面上，d < 0 穿透进岩壁内
double UDownSlideComponent::SignedDistanceToActiveSurface(const FVector &WorldPoint) const
{
    return FVector::DotProduct(WorldPoint - CurrentSurf.TopFaceCenter, CurrentSurf.SurfaceNormal);
}

// 解析单个带 "DownSlideWall" 标签的岩壁静态网格 Actor，提取其斜坡/峭壁的局部正交坐标系与几何边界
bool UDownSlideComponent::DescribeSurface(AActor *WallActor, const FVector &RefPos, const FVector &RefForward,
                                          FDownSlideSurface &Out) const
{
    // 校验 Actor 有效性，并确认其带有速降岩壁专用标签 "DownSlideWall"
    if (!IsValid(WallActor) || !WallActor->ActorHasTag(TEXT("DownSlideWall")))
        return false;
    // 查找该岩壁 Actor 身上的静态网格体组件，若没有静态网格则无法解析尺寸
    const UStaticMeshComponent *Mesh = WallActor->FindComponentByClass<UStaticMeshComponent>();
    if (!Mesh)
        return false;

    // 获取岩壁静态网格体的世界变换矩阵（含世界位置、旋转与缩放）
    const FTransform Xf = Mesh->GetComponentTransform();
    // 读取网格体在自身局部空间中的轴对齐包围盒（AABB）最小点与最大点
    FVector LocalMin, LocalMax;
    Mesh->GetLocalBounds(LocalMin, LocalMax);
    // 计算局部包围盒的几何中心与三轴局部半尺寸
    const FVector LocalCenter = (LocalMin + LocalMax) * 0.5;
    const FVector LocalHalf = (LocalMax - LocalMin) * 0.5;
    // 取世界缩放的绝对值（防止关卡中镜像负缩放导致半尺寸变成负数）
    const FVector Scale = Xf.GetScale3D().GetAbs();

    // 提取岩壁局部 X、Y、Z 三个正交主轴在世界空间中的单位方向向量
    const FVector Axes[3] = {
        Xf.GetUnitAxis(EAxis::X).GetSafeNormal(),
        Xf.GetUnitAxis(EAxis::Y).GetSafeNormal(),
        Xf.GetUnitAxis(EAxis::Z).GetSafeNormal(),
    };
    // 计算三个主轴经世界缩放后的真实物理半长度（单位：cm）
    const double Halves[3] = {
        LocalHalf.X * Scale.X,
        LocalHalf.Y * Scale.Y,
        LocalHalf.Z * Scale.Z,
    };

    // 第一步：识别“沿斜面向上轴（UpIdx）”——三根局部主轴中世界 Z 分量绝对值最大的那一根即为高度/斜坡方向轴
    int32 UpIdx = 0;
    for (int32 I = 1; I < 3; ++I)
    {
        if (FMath::Abs(Axes[I].Z) > FMath::Abs(Axes[UpIdx].Z))
            UpIdx = I;
    }
    // 取出斜坡轴，若其指向斜下方（Z < 0）则取反，确保 UpAxis 始终指向斜上方
    FVector UpAxis = Axes[UpIdx];
    if (UpAxis.Z < 0.0)
        UpAxis = -UpAxis;
    // 记录斜面总长的一半；若半斜长不足 160 cm（总长不足 3.2 m）或坡度过缓（UpAxis.Z < 0.55，即与水平夹角低于约 33°），视为无效速降面
    const double HalfSlopeLen = Halves[UpIdx];
    if (HalfSlopeLen < 160.0 || UpAxis.Z < 0.55)
        return false;

    // 第二步：从剩余两根正交轴中区分“岩壁厚度/法线轴”与“岩壁横向宽度轴”
    // 几何约定：较薄的一维为法线方向（ThinIdx），较宽的一维为峭壁横向宽度（WideIdx）
    int32 RemA = (UpIdx + 1) % 3;
    int32 RemB = (UpIdx + 2) % 3;
    const int32 ThinIdx = Halves[RemA] <= Halves[RemB] ? RemA : RemB;
    const int32 WideIdx = ThinIdx == RemA ? RemB : RemA;

    // 提取法线候选方向、墙体半厚度以及横向半宽度
    FVector Normal = Axes[ThinIdx];
    const double HalfThick = Halves[ThinIdx];
    const double HalfWidth = Halves[WideIdx];
    // 若峭壁半宽不足 60 cm（总宽小于 1.2 m，容不下角色安全滑行），直接过滤掉
    if (HalfWidth < 60.0)
        return false;

    // 将局部包围盒中心变换到世界空间，得到岩壁几何体的世界中心点
    const FVector WorldCenter = Xf.TransformPosition(LocalCenter);
    // 第三步：确定外法线 Normal 的正负指向（让它始终指向角色可以贴附的可滑外表面一侧）
    if (FMath::Abs(Normal.Z) > 0.02)
    {
        // 情况 A（倾斜陡坡，法线存在明显竖直分量）：朝向天空的外滑面法线 Z 分量必然为正，若为负则取反
        if (Normal.Z < 0.0)
            Normal = -Normal;
    }
    else
    {
        // 情况 B（纯 90° 竖直峭壁，法线几乎完全水平）：结合参考点（玩家位置与朝向）决定哪一面是外表面
        const double SideDot = FVector::DotProduct(Normal, RefPos - WorldCenter);
        if (FMath::Abs(SideDot) > HalfThick + 15.0)
        {
            // 若玩家明显处于岩壁某一侧外部（超出墙面 15 cm 以上），让法线指向玩家所在的那一侧
            if (SideDot < 0.0)
                Normal = -Normal;
        }
        else if (FVector::DotProduct(Normal, RefForward) < 0.0)
        {
            // 若玩家正站在崖顶正上方难以靠侧向位置区分，则以玩家面朝方向 RefForward 为准（指向玩家望出去的悬崖外侧）
            Normal = -Normal;
        }
    }

    // 将三维外法线投影到水平 XY 平面并单位化，得到纯水平向外法线（用于水平距离、朝向判定与落地外推）
    const FVector HorizNormal = FVector(Normal.X, Normal.Y, 0.0).GetSafeNormal();
    // 若投影后接近零向量（意味着接近纯水平地板而非峭壁），判定为非法表面
    if (HorizNormal.IsNearlyZero())
        return false;

    // 利用叉积计算沿峭壁横向宽度的单位切线轴 LatAxis（同时垂直于 UpAxis 和 Normal，构成标准正交局部基）
    FVector LatAxis = FVector::CrossProduct(UpAxis, Normal).GetSafeNormal();

    // 汇总写入解析完成的结构体输出 Out
    Out.Actor = WallActor;
    Out.SurfaceNormal = Normal;
    Out.HorizNormal = HorizNormal;
    Out.UpAxis = UpAxis;
    Out.DownDir = -UpAxis;
    Out.LatAxis = LatAxis;
    Out.HalfWidth = HalfWidth;
    Out.SlopeLength = HalfSlopeLen * 2.0;
    // 计算斜面偏离纯竖直方向（世界 +Z）的倾角（度）：cos(θ) = UpAxis · (0,0,1) = UpAxis.Z
    Out.SlopeAngleDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(UpAxis.Z, 0.0, 1.0)));
    // 崖顶滑降面中心 = 墙体世界中心 + 沿斜面向上半斜长 + 沿外法线向外半厚度
    Out.TopFaceCenter = WorldCenter + UpAxis * HalfSlopeLen + Normal * HalfThick;
    // 崖底滑降面中心 = 墙体世界中心 - 沿斜面向上半斜长 + 沿外法线向外半厚度
    Out.BottomFaceCenter = WorldCenter - UpAxis * HalfSlopeLen + Normal * HalfThick;
    return true;
}

// 遍历场景中的候选峭壁，综合位置范围与朝向角度评分，筛选最匹配的可触发滑降面与入场模式
bool UDownSlideComponent::FindSurface(FDownSlideSurface &OutSurf, EDownSlideEntryMode &OutMode, double &OutLat,
                                      FVector &OutPrompt) const
{
    // 前置互斥检查：角色必须有效、当前未处于任何其它遍历动作中（由协调器统一仲裁），且角色必须在地面上（不允许空中直接触发）
    if (!Pawn || UTraversalCoordinatorComponent::ActiveOn(Pawn) != ETraversalAction::None ||
        !Pawn->GetCharacterMovement()->IsMovingOnGround())
        return false;
    // 数据完整性检查：至少需要配置 Start / TwoHands / OneHand / Land 四条核心预烘焙轨道（Switch 轨道可选）
    if (!Motions.Contains(TEXT("Start")) || !Motions.Contains(TEXT("TwoHands")) ||
        !Motions.Contains(TEXT("OneHand")) || !Motions.Contains(TEXT("Land")))
        return false;

    // 计算角色胶囊体半高、中心世界坐标、脚底世界坐标以及水平面朝单位方向向量
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const FVector Pos = Pawn->GetActorLocation();
    const FVector Feet = Pos - FVector::UpVector * Half;
    const FVector Facing = Pawn->GetActorForwardVector().GetSafeNormal2D();

    // 记录当前最佳（最低）评分与是否命中至少一个合法目标
    double BestScore = TNumericLimits<double>::Max();
    bool bFound = false;

    // 使用 TActorIterator 遍历当前世界中的所有 Actor，筛选带有 "DownSlideWall" 标签的峭壁
    for (TActorIterator<AActor> It(GetWorld()); It; ++It)
    {
        FDownSlideSurface Surf;
        // 尝试解析该 Actor 的滑降面几何信息，不满足条件则跳过
        if (!DescribeSurface(*It, Pos, Facing, Surf))
            continue;
        // 要求峭壁顶缘到底缘的垂直落差至少达到 320 cm，确保具备完整的插壁滑降空间
        if (Surf.TopFaceCenter.Z - Surf.BottomFaceCenter.Z < 320.0)
            continue;

        // 计算角色脚底相对于峭壁顶缘中心的向量，并投影到横向宽度轴上得到横向偏移 Lat
        const FVector RelTop = Feet - Surf.TopFaceCenter;
        const double Lat = FVector::DotProduct(RelTop, Surf.LatAxis);
        // 若角色超出了峭壁左右有效宽度（距左右边缘留出 35 cm 判定余量），则忽略该面
        if (FMath::Abs(Lat) > Surf.HalfWidth - 35.0)
            continue;

        // OutwardHoriz：脚底沿水平外法线距崖唇的距离（负值表示站在崖顶平台内侧，正值表示在悬崖外侧空中/对岸）
        const double OutwardHoriz = FVector::DotProduct(RelTop, Surf.HorizNormal);
        // DeltaZ：脚底相对崖顶边缘的高度差（正值高于崖顶，负值低于崖顶）
        const double DeltaZ = Feet.Z - Surf.TopFaceCenter.Z;
        // 将实际滑行锁定的横向坐标向左右内缩 55 cm 安全边距，防止角色贴着岩壁最边缘滑行而悬空
        const double ClampedLat = FMath::Clamp(Lat, -(Surf.HalfWidth - 55.0), Surf.HalfWidth - 55.0);

        // --- 入场模式 1（CliffEdge）：角色站在悬崖顶缘平台，朝外俯瞰陡峭深谷 ---
        // 高度需大致与崖顶平齐（[-70, +95] cm），水平位置处于崖唇后方 280 cm 至略探出 55 cm 范围内
        if (DeltaZ >= -70.0 && DeltaZ <= 95.0 && OutwardHoriz >= -280.0 && OutwardHoriz <= 55.0)
        {
            // 计算角色面朝方向与悬崖外法线的点积（cos 夹角），>= 0.45 对应面向崖外约 ±63° 扇形内
            const double FacingOut = FVector::DotProduct(Facing, Surf.HorizNormal);
            if (FacingOut >= 0.45)
            {
                // 评分函数（越小越优）：距崖唇内侧 90 cm 处最理想，同时朝向越正对崖外惩罚越小
                const double Score = FMath::Abs(OutwardHoriz + 90.0) + (1.0 - FacingOut) * 200.0;
                if (Score < BestScore)
                {
                    BestScore = Score;
                    OutSurf = Surf;
                    OutMode = EDownSlideEntryMode::CliffEdge;
                    OutLat = ClampedLat;
                    // 严格对齐原版 PBZ 交互提示偏移 UIOffset = (0, 0, 40)，锚定在崖顶边缘正上方 40 cm 处
                    OutPrompt = Surf.TopFaceCenter + Surf.LatAxis * ClampedLat + FVector::UpVector * 40.0;
                    bFound = true;
                }
            }
        }

        // --- 入场模式 2（OppositeWall）：角色站在对面高台，隔着沟壑正面对着目标峭壁 ---
        // 允许脚底比目标崖顶低最多 700 cm 或高最多 180 cm，但必须高于崖底至少 380 cm，且隔沟水平距离在 [120, 480] cm 之间
        if (DeltaZ >= -700.0 && DeltaZ <= 180.0 && (Feet.Z - Surf.BottomFaceCenter.Z) >= 380.0 &&
            OutwardHoriz >= 120.0 && OutwardHoriz <= 480.0)
        {
            // 计算角色面朝方向与岩壁内侧方向（-HorizNormal）的点积，>= 0.55 对应大致正对岩壁约 ±56.6° 范围内
            const double FacingIn = FVector::DotProduct(Facing, -Surf.HorizNormal);
            if (FacingIn >= 0.55)
            {
                // 评分函数（越小越优）：隔沟水平距离接近 340 cm 且正对岩壁时得分最低
                const double Score = FMath::Abs(OutwardHoriz - 340.0) + (1.0 - FacingIn) * 200.0;
                if (Score < BestScore)
                {
                    BestScore = Score;
                    OutSurf = Surf;
                    OutMode = EDownSlideEntryMode::OppositeWall;
                    OutLat = ClampedLat;
                    // 将提示点高度置于角色视线高度附近（脚底 + 140 cm），换算到沿斜面的距离 PromptS 并钳制在有效岩壁范围内
                    const double PromptZ = Feet.Z + 140.0;
                    const double PromptS = FMath::Clamp(
                        (Surf.TopFaceCenter.Z - PromptZ) / FMath::Max(0.5, Surf.UpAxis.Z), 120.0,
                        FMath::Max(130.0, Surf.SlopeLength - 220.0));
                    // 交互图标落于岩壁外表面法线前方 18 cm 处，避免被岩石几何体遮挡
                    OutPrompt = Surf.TopFaceCenter + Surf.LatAxis * ClampedLat + Surf.DownDir * PromptS +
                                Surf.SurfaceNormal * 18.0;
                    bFound = true;
                }
            }
        }
    }

    return bFound;
}

// 对外提供给交互提示 UI 系统调用：在空闲状态下检测可交互峭壁并输出提示锚点世界坐标
bool UDownSlideComponent::FindPrompt(FVector &OutAnchor) const
{
    // 非空闲状态下（正在速降中）不再显示入场交互提示
    if (State != EDownSlideState::Idle)
        return false;
    FDownSlideSurface Surf;
    EDownSlideEntryMode Mode;
    double Lat = 0.0;
    return FindSurface(Surf, Mode, Lat, OutAnchor);
}

// 启动指定动作名的动态蒙太奇，并将自动播放速率归零以便每帧按预烘焙采样表手动精确控制动画时间
bool UDownSlideComponent::PlayClip(FName Clip, float BlendIn, bool bLoop)
{
    // 从配置表中查找目标轨道，并获取角色骨骼网格体的动画实例
    const auto *Track = Motions.Find(Clip);
    auto *Anim = Pawn ? Pawn->GetMesh()->GetAnimInstance() : nullptr;
    // 轨道、动画资产、采样数据（至少 2 帧以便插值）以及动画实例均必须有效
    if (!Track || !Track->Animation || Track->Samples.Num() < 2 || !Anim)
        return false;
    // 将静态 AnimSequence 包装为动态蒙太奇在 "DefaultSlot" 槽位播放：
    // 参数依次为：源动画、槽位名、淡入时长、淡出时长(0.14s)、播放速率(1.0)、循环次数(循环态设 999 次)、淡出触发时间(-1 表示默认)、起始时间
    auto *Next = Anim->PlaySlotAnimationAsDynamicMontage(Track->Animation, TEXT("DefaultSlot"), BlendIn, 0.14f, 1.f,
                                                         bLoop ? 999 : 1, -1.f, Track->Samples[0].SourceTime);
    if (!Next)
        return false;
    // 关闭蒙太奇自动淡出：防止动画到达末尾瞬间自行切回 Locomotion，由本状态机完全掌控切换与退出时机
    Next->bEnableAutoBlendOut = false;
    // 将蒙太奇播放速率设为 0：彻底冻结动画系统自身的自动推进，转由 TickComponent 每帧手动调用 Montage_SetPosition 驱动
    Anim->Montage_SetPlayRate(Next, 0.f);
    // 更新当前蒙太奇、动作名、采样时钟（清零）以及上一帧根骨骼 Z 坐标缓存
    Montage = Next;
    Action = Clip;
    Clock = 0.f;
    PrevSampleZ = Track->Samples[0].Root.Z;
    return true;
}

// 按 120Hz 连续浮点采样时钟 SampleClock 对预烘焙轨道执行线性插值，返回平滑的当前帧运动样本
FDownSlideSample UDownSlideComponent::SampleTrack(const FDownSlideMotion &Track, float SampleClock) const
{
    // 计算最后一个合法采样索引，并将输入时钟安全钳制到 [0, Last] 区间
    const int32 Last = Track.Samples.Num() - 1;
    const float Clamped = FMath::Clamp(SampleClock, 0.f, float(Last));
    // 取左邻整数索引 I（上限为 Last - 1，保证右邻 I + 1 绝不越界），Alpha ∈ [0, 1] 为插值权重
    const int32 I = FMath::Min(FMath::FloorToInt(Clamped), Last - 1);
    const float Alpha = Clamped - float(I);
    const auto &A = Track.Samples[I];
    const auto &B = Track.Samples[I + 1];
    // 分别对根骨骼局部位置、展开偏航角与源动画时间做线性插值
    FDownSlideSample Out;
    Out.Root = FMath::Lerp(A.Root, B.Root, Alpha);
    Out.Yaw = FMath::Lerp(A.Yaw, B.Yaw, Alpha);
    Out.SourceTime = FMath::Lerp(A.SourceTime, B.SourceTime, Alpha);
    return Out;
}

// 在轨道采样数组中线性查找第一个 SourceTime >= 指定时间点的采样索引（用于定位 WarpStart / WarpEnd / Touchdown 等关键帧）
int32 UDownSlideComponent::FindSampleIndexByTime(const FDownSlideMotion &Track, float SourceTime) const
{
    for (int32 I = 0; I < Track.Samples.Num(); ++I)
    {
        if (Track.Samples[I].SourceTime >= SourceTime)
            return I;
    }
    // 若目标时间超出了全轨末尾，返回最后一帧的索引
    return Track.Samples.Num() - 1;
}

// 向下射线探测岩壁底部的真实着陆地面高度，并换算为从崖顶沿斜面滑降到地面的总斜长 S（单位：cm）
double UDownSlideComponent::ProbeSlopeGroundS(const FDownSlideSurface &Surf, double Lat) const
{
    // 构造碰撞查询参数：使用性能分析标签，忽略角色自身以及正在滑降的岩壁 Actor（防止射线打在岩壁底部斜面自身）
    FCollisionQueryParams Query(SCENE_QUERY_STAT(DownSlideGroundProbe), false, Pawn);
    Query.AddIgnoredActor(Surf.Actor);

    // 基准点取在岩壁底缘对应横向位置、再沿外法线外推 WallStandOff（角色站立中心线）处
    const FVector BasePoint = Surf.BottomFaceCenter + Surf.LatAxis * Lat + Surf.SurfaceNormal * WallStandOff;
    // 从基准点上方 180 cm 竖直向下探测到下方 600 cm 处，兼容底部地面略高于或低于岩壁底缘的地形摆放
    const FVector TraceStart = BasePoint + FVector::UpVector * 180.0;
    const FVector TraceEnd = BasePoint - FVector::UpVector * 600.0;
    FHitResult Hit;
    // 若未探到有效地面，则默认回退使用岩壁几何底缘高度
    double GroundZ = Surf.BottomFaceCenter.Z;
    // 仅采纳非初始穿透且坡度足够平缓可站立（法线 Z > 0.7，即倾斜角小于约 45°）的命中表面
    if (GetWorld()->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility, Query) &&
        !Hit.bStartPenetrating && Hit.ImpactNormal.Z > 0.7f)
    {
        GroundZ = Hit.ImpactPoint.Z;
    }

    // 计算从崖顶到实测地面的垂直落差（最小保底 160 cm 防止异常零值）
    const double DropZ = FMath::Max(160.0, Surf.TopFaceCenter.Z - GroundZ);
    // UpAxis.Z 等于斜面与竖直线夹角的余弦 cos(θ)，故沿斜面总长度 S = 垂直落差 / cos(θ)
    const double CosSlope = FMath::Max(0.5, Surf.UpAxis.Z);
    return DropZ / CosSlope;
}

// 开启或关闭角色胶囊体在移动检测时对当前滑降岩壁的碰撞忽略
void UDownSlideComponent::SetIgnoredSurface(AActor *SurfaceActor, bool bIgnore)
{
    if (!Pawn || !IsValid(SurfaceActor))
        return;
    // 调用 UE 胶囊体接口动态增删忽略 Actor 列表，避免贴壁精确定位时发生物理挤压弹开
    Pawn->GetCapsuleComponent()->IgnoreActorWhenMoving(SurfaceActor, bIgnore);
}

// 尝试触发峭壁速降：筛选目标表面、计算起跳点与贴壁点坐标、接管移动控制权并切入 Entering 状态
bool UDownSlideComponent::TryInteract()
{
    // 仅允许角色有效且处于 Idle 空闲态时触发
    if (!Pawn || State != EDownSlideState::Idle)
        return false;

    // 探测当前可触发的最佳滑降表面、入场模式、安全横向坐标与提示点
    FDownSlideSurface Surf;
    EDownSlideEntryMode Mode;
    double Lat = 0.0;
    FVector Prompt;
    if (!FindSurface(Surf, Mode, Lat, Prompt))
        return false;

    // 尝试启动入场轨道 "Start"（0.08s 快速淡入，单次播放不循环），失败则放弃触发
    if (!PlayClip(TEXT("Start"), 0.08f, false))
        return false;

    // 缓存本次速降所绑定的岩壁表面、入场模式、横向位置以及探测得到的地面总斜长
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    CurrentSurf = Surf;
    EntryMode = Mode;
    SlideLat = Lat;
    GroundSlopeS = ProbeSlopeGroundS(Surf, Lat);

    // 记录起跳瞬间的脚底世界坐标、初始朝向、面朝岩壁内部的目标偏航角（-HorizNormal 方向），并归零俯仰与火星计时
    StartRootWorld = Pawn->GetActorLocation() - FVector::UpVector * Half;
    InitialYaw = Pawn->GetActorRotation().Yaw;
    InwardYaw = (-Surf.HorizNormal).Rotation().Yaw;
    CurrentPitch = 0.f;
    SparkTimer = 0.f;

    // 计算首次贴壁入刃深度上限：在地面上方至少保留 320 cm 余量，但不小于最小贴壁深度 StartWarpDrop
    const double MaxAttachS = FMath::Max(double(StartWarpDrop), GroundSlopeS - 320.0);
    if (EntryMode == EDownSlideEntryMode::CliffEdge)
    {
        // 悬崖顶缘入场：直接沿斜面下移 StartWarpDrop（默认 235 cm）作为贴壁点，确保高举的右手（+195 cm）完全扎在崖唇以下的实体岩面上
        StartAttachS = FMath::Clamp(double(StartWarpDrop), 80.0, MaxAttachS);
    }
    else
    {
        // 对面高台入场：保留原版 IdleStart_Far 跨沟飞跃自然向上爬升约 +95 cm 的根骨骼高度，
        // 反算对应沿斜面深度后再钳制到 [StartWarpDrop, MaxAttachS]，既维持跃起弧线又防止右手超出崖顶扎空
        const double NaturalAttachZ = StartRootWorld.Z + 95.0;
        const double NaturalAttachS = (Surf.TopFaceCenter.Z - NaturalAttachZ) / FMath::Max(0.5, Surf.UpAxis.Z);
        StartAttachS = FMath::Clamp(NaturalAttachS, double(StartWarpDrop), MaxAttachS);
    }

    // 初始化当前沿斜面下滑深度为首次贴壁深度，并算出贴壁瞬间的脚底目标世界坐标（沿法线外离 WallStandOff 贴壁间距）
    SlideS = StartAttachS;
    AttachRootWorld = Surf.TopFaceCenter + Surf.LatAxis * SlideLat + Surf.DownDir * StartAttachS +
                      Surf.SurfaceNormal * WallStandOff;

    // 计算 Segment A（迈步预备段）结束时的起跳离地脚底坐标 TakeoffRootWorld
    if (EntryMode == EDownSlideEntryMode::CliffEdge)
    {
        // 悬崖顶缘模式：计算当前距崖唇的水平距离，向前迈进最多 70 cm 但最远只停在崖唇内侧 -18 cm 处，保证起跳前双脚仍在崖顶
        const double CurOut = FVector::DotProduct(StartRootWorld - Surf.TopFaceCenter, Surf.HorizNormal);
        const double StepOut = FMath::Clamp(CurOut + 70.0, CurOut, -18.0);
        TakeoffRootWorld = Surf.TopFaceCenter + Surf.LatAxis * SlideLat + Surf.HorizNormal * StepOut;
        TakeoffRootWorld.Z = StartRootWorld.Z;
    }
    else
    {
        // 对面高台模式：朝向目标峭壁方向（-HorizNormal）依次按 75/50/30/15 cm 由远及近向下做地面射线探测，
        // 挑选最靠前且脚下仍是坚实平坦台面（法线 Z > 0.7）的点作为起跳点，防止迈步踩空掉入沟壑
        FCollisionQueryParams StepQuery(SCENE_QUERY_STAT(DownSlideOppositeStep), false, Pawn);
        TakeoffRootWorld = StartRootWorld;
        for (double StepDist : {75.0, 50.0, 30.0, 15.0})
        {
            const FVector Cand = StartRootWorld - Surf.HorizNormal * StepDist;
            FHitResult FloorHit;
            if (GetWorld()->LineTraceSingleByChannel(FloorHit, Cand + FVector::UpVector * 60.0,
                                                     Cand - FVector::UpVector * 60.0, ECC_Visibility, StepQuery) &&
                !FloorHit.bStartPenetrating && FloorHit.ImpactNormal.Z > 0.7f)
            {
                TakeoffRootWorld = FVector(Cand.X, Cand.Y, FloorHit.ImpactPoint.Z);
                break;
            }
        }
    }

    // 临时忽略角色胶囊体对当前峭壁的碰撞检测，并记录引用以便 Finish() 时成对恢复
    SetIgnoredSurface(Surf.Actor, true);
    IgnoredSurface = Surf.Actor;

    // 立刻清空角色当前速度并禁用 CharacterMovementComponent（切为 MOVE_None），由本组件完全接管角色位移与旋转
    Pawn->GetCharacterMovement()->StopMovementImmediately();
    Pawn->GetCharacterMovement()->DisableMovement();
    // 开启本组件每帧 Tick，状态机切入 Entering，并确保入场迈步初始瞬间匕首与火星处于隐藏态
    SetComponentTickEnabled(true);
    State = EDownSlideState::Entering;
    UpdateVisualProps(false, false, 0.f);
    return true;
}

// 尝试在贴壁滑降途中主动蹬墙跳出（通常绑定到跳跃键）
bool UDownSlideComponent::TryJumpOut()
{
    // 仅允许在已稳定贴壁滑降的三个阶段触发，入场飞跃与落地期间不可重复触发
    if (State != EDownSlideState::TwoHands && State != EDownSlideState::Switching && State != EDownSlideState::OneHand)
        return false;
    // 传入 true 表示这是玩家主动中途跳出（若距离地面过高则会转入高空脱壁自由落体）
    BeginLanding(true);
    return true;
}

// 进入双手滑降阶段：根据当前剩余可滑斜长智能决定走完整流程还是跳过前期阶段以适配短峭壁
void UDownSlideComponent::BeginTwoHands()
{
    // 计算从当前位置到底部实测地面的剩余沿斜面长度
    const double RemainingS = GroundSlopeS - SlideS;
    // 计算应当开始“双手切单手”的触发阈值 = 落地触发高度 + 单手滑行段长度 + 切换过渡自身消耗的下坠斜长
    const double SwitchTriggerS = double(DefaultLandTriggerHeight) + double(OneHandLength) + double(DefaultSwitchDrop);
    // 情况 1：剩余斜长已经非常接近地面（<= 165.3 cm），直接衔接蹬壁落地
    if (RemainingS <= DefaultLandTriggerHeight + 25.0)
    {
        BeginLanding(false);
        return;
    }
    // 情况 2：剩余斜长不足以走完切手过渡（<= 落地高度 + 65% 单手长度），直接进入单手滑降收尾
    if (RemainingS <= double(DefaultLandTriggerHeight) + double(OneHandLength) * 0.65)
    {
        BeginOneHand();
        return;
    }
    // 情况 3：剩余斜长刚好进入切手区间且配置了 Switch 轨道，直接开始双手切单手过渡
    if (RemainingS <= SwitchTriggerS && Motions.Contains(TEXT("Switch")))
    {
        BeginSwitch();
        return;
    }
    // 情况 4：峭壁足够高，循环播放 "TwoHands" 轨道并进入双手滑降状态（若播放失败则安全退出）
    if (!PlayClip(TEXT("TwoHands"), 0.08f, true))
    {
        Finish();
        return;
    }
    State = EDownSlideState::TwoHands;
}

// 进入双手切单手的过渡动画阶段
void UDownSlideComponent::BeginSwitch()
{
    // 若未配置可选的 "Switch" 过渡轨道，则无停顿直接进入单手滑降
    if (!Motions.Contains(TEXT("Switch")))
    {
        BeginOneHand();
        return;
    }
    // 单次播放 "Switch" 动画，若播放失败则降级回退至单手滑降
    if (!PlayClip(TEXT("Switch"), 0.08f, false))
    {
        BeginOneHand();
        return;
    }
    State = EDownSlideState::Switching;
}

// 进入单手贴壁滑降循环阶段
void UDownSlideComponent::BeginOneHand()
{
    // 循环播放 "OneHand" 轨道；若播放失败则直接转入落地收尾
    if (!PlayClip(TEXT("OneHand"), 0.08f, true))
    {
        BeginLanding(false);
        return;
    }
    State = EDownSlideState::OneHand;
}

// 进入蹬壁落地阶段：探测岩壁下方理想着陆点，并决定是“扭曲对齐地面着陆”还是“高空蹬壁自由落体”
void UDownSlideComponent::BeginLanding(bool bFromJumpOut)
{
    // 查找并单次播放 "Land" 落地轨道，无效或播放失败则直接退出速降
    const auto *Track = Motions.Find(TEXT("Land"));
    if (!Track || Track->Samples.Num() < 2 || !PlayClip(TEXT("Land"), 0.08f, false))
    {
        Finish();
        return;
    }

    // 计算进入落地瞬间的脚底世界坐标：注意沿角色当前（可能已贴坡倾斜的）局部上向量 CurUp 下移半高，确保斜坡上脚底位置精确
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const FVector CurUp = Pawn->GetActorRotation().RotateVector(FVector::UpVector);
    LandStartRoot = Pawn->GetActorLocation() - CurUp * Half;
    // 缓存开始落地时的俯仰倾角与是否属于中途主动跳出
    LandStartPitch = CurrentPitch;
    bJumpOutBail = bFromJumpOut;

    // 定位落地动画中的双脚触地采样帧索引（若未配置 TouchdownTime 则默认取 0.93s）
    const int32 TouchIdx = FindSampleIndexByTime(*Track, Track->TouchdownTime > 0.f ? Track->TouchdownTime : 0.93f);
    // 计算蹬壁远离岩壁的理想水平外推距离（至少 120 cm）：
    // 在动画局部空间中 +Y 指向岩壁内部，因此蹬墙后退时 Root.Y 减小，S0.Root.Y - ST.Root.Y 即为正向向外蹬出的距离
    const double KickBackDist = FMath::Max(120.0, double(Track->Samples[0].Root.Y - Track->Samples[TouchIdx].Root.Y));

    // 在理想蹬壁落点周围做网格射线探测，寻找真实可着陆地面（对应原版 PBZ SkewWarp -> DownSlidingLandTarget）
    FCollisionQueryParams Query(SCENE_QUERY_STAT(DownSlideLand), false, Pawn);
    Query.AddIgnoredActor(CurrentSurf.Actor);

    // 理想落点 XY 坐标 = 起跳点沿水平外法线外推 KickBackDist
    const FVector IdealLandXY = LandStartRoot + CurrentSurf.HorizNormal * KickBackDist;
    // 默认回退落点高度取岩壁底缘高度
    FVector BestLand = FVector(IdealLandXY.X, IdealLandXY.Y, CurrentSurf.BottomFaceCenter.Z);
    double BestDistSq = TNumericLimits<double>::Max();
    bool bHitFloor = false;

    // 4 × 3 探测网格：沿外推方向偏移 {0, +60, -60, +120} cm，沿岩壁横向偏移 {0, -50, +50} cm
    for (double OutOff : {0.0, 60.0, -60.0, 120.0})
    {
        for (double LatOff : {0.0, -50.0, 50.0})
        {
            const FVector ProbeXY =
                LandStartRoot + CurrentSurf.HorizNormal * (KickBackDist + OutOff) + CurrentSurf.LatAxis * LatOff;
            // 从当前起跳高度上方 120 cm 向下追踪至岩壁底缘下方 400 cm
            const FVector TraceStart(ProbeXY.X, ProbeXY.Y, LandStartRoot.Z + 120.0);
            const FVector TraceEnd(ProbeXY.X, ProbeXY.Y, CurrentSurf.BottomFaceCenter.Z - 400.0);
            FHitResult Hit;
            // 筛选非起始穿透且坡度平坦（法线 Z > 0.72）的地面命中点，并挑选 2D 水平距离最接近 IdealLandXY 的最佳落点
            if (GetWorld()->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility, Query) &&
                !Hit.bStartPenetrating && Hit.ImpactNormal.Z > 0.72f)
            {
                const double D2 = FVector::DistSquared2D(Hit.ImpactPoint, IdealLandXY);
                if (D2 < BestDistSq)
                {
                    BestDistSq = D2;
                    BestLand = Hit.ImpactPoint;
                    bHitFloor = true;
                }
            }
        }
    }

    // 计算起跳点到实测最佳落脚地面的垂直落差
    const double DropToFloor = LandStartRoot.Z - BestLand.Z;
    // 若是高空（垂直落差 > 420 cm）中途主动跳出，则关闭地面吸附，改走高空蹬壁后在 0.762s 切入 MOVE_Falling 的自由落体逻辑
    bWarpToGround = bHitFloor && (!bFromJumpOut || DropToFloor <= 420.0);
    // 目标着陆脚底坐标向上微抬 2 cm，防止落地瞬间角色脚掌与地面轻微穿插
    LandTouchdownRoot = BestLand + FVector::UpVector * 2.0;

    State = EDownSlideState::Landing;
}

// 组件核心每帧更新函数：按当前状态驱动 120Hz 预烘焙轨道采样、动态蒙太奇同步、空间轨迹变换与特效更新
void UDownSlideComponent::TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick)
{
    Super::TickComponent(Delta, Type, Tick);
    // 安全性检查：若角色失效、动画实例失效或当前动态蒙太奇意外停止（如被外部强行打断），立刻收尾退出速降
    auto *Anim = Pawn ? Pawn->GetMesh()->GetAnimInstance() : nullptr;
    if (!Pawn || !Anim || !Anim->Montage_IsActive(Montage))
    {
        Finish();
        return;
    }

    // 查找当前动作对应的预烘焙轨道，校验其至少包含 2 帧采样数据
    const auto *Track = Motions.Find(Action);
    if (!Track || Track->Samples.Num() < 2)
    {
        Finish();
        return;
    }

    // 读取角色胶囊体半高
    const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    // 计算贴合岩壁的目标俯仰角（负值）：
    // 几何原理：角色面朝岩壁内部（-HorizNormal）时，在 UE 坐标系中绕局部 Y 轴施加负 Pitch (-θ) 会使角色局部 UpVector
    // 向前（朝山体内侧）倾斜 θ 度，恰好与向外倾斜的陡坡表面切线方向 UpAxis 完全平行；纯 90° 竖壁时 θ = 0°
    const float TargetSlopePitch = -float(CurrentSurf.SlopeAngleDeg);
    // 当前轨道采样数组的最大有效索引
    const int32 LastIdx = Track->Samples.Num() - 1;

    // ========================================================================
    // 阶段 1：Entering（入场三段式：A 迈步对齐 -> B 空中 SkewWarp 飞跃 -> C 入刃切壁缓冲）
    // ========================================================================
    if (State == EDownSlideState::Entering)
    {
        // 按 120Hz 采样率推进轨道时钟并钳制在末帧，采样当前帧并将源动画时间同步给已冻结播放速率的动态蒙太奇
        Clock = FMath::Min(Clock + Delta * 120.f, float(LastIdx));
        const FDownSlideSample S = SampleTrack(*Track, Clock);
        Anim->Montage_SetPosition(Montage, S.SourceTime);

        // 读取飞跃起止时间点与整个入场轨道末尾源时间
        const float WarpStart = Track->WarpStartTime;
        const float WarpEnd = Track->WarpEndTime;
        const float EndTime = Track->Samples.Last().SourceTime;

        FVector RootPos = StartRootWorld;
        float Yaw = InitialYaw;
        float Pitch = 0.f;

        if (S.SourceTime < WarpStart)
        {
            // --- Segment A：起跳前向悬崖边缘（或对岸台边）快步跨出并转向对齐 ---
            const float u = FMath::Clamp(S.SourceTime / FMath::Max(0.05f, WarpStart), 0.f, 1.f);
            // SmoothStep 提供起步与停步柔和的三次 Hermite 平滑曲线
            const float uSmooth = FMath::SmoothStep(0.f, 1.f, u);
            // 脚底位置从触发点平滑过渡到起跳点
            RootPos = FMath::Lerp(StartRootWorld, TakeoffRootWorld, uSmooth);
            // 预备朝向：悬崖顶缘入场先转正面向悬崖外侧（HorizNormal），对面高台入场则先转正面向目标峭壁（InwardYaw）
            const float PreYaw =
                (EntryMode == EDownSlideEntryMode::CliffEdge) ? CurrentSurf.HorizNormal.Rotation().Yaw : InwardYaw;
            // 使用 FindDeltaAngleDegrees 计算最短角度差，避免跨越 ±180° 边界时发生绕大圈旋转
            Yaw = InitialYaw + FMath::FindDeltaAngleDegrees(InitialYaw, PreYaw) * uSmooth;
            Pitch = 0.f;
        }
        else if (S.SourceTime <= WarpEnd)
        {
            // --- Segment B：PBZ SkewWarp 空中飞跃上墙段 ---
            const float u = FMath::Clamp((S.SourceTime - WarpStart) / FMath::Max(0.05f, WarpEnd - WarpStart), 0.f, 1.f);
            const float uSmooth = FMath::SmoothStep(0.f, 1.f, u);

            if (EntryMode == EDownSlideEntryMode::CliffEdge)
            {
                // [悬崖顶缘飞跃] 先迅速向外越过崖唇凸角再加速下落贴壁，防止身体或小腿擦穿崖角岩石
                // 外推进度曲线 uOut = 1 - (1 - u)^2.2（先快后慢的减速幂函数），确保起跳前半段立刻脱离崖顶边缘
                const float uOut = 1.f - FMath::Pow(1.f - u, 2.2f);
                // 分别投影起跳点与贴壁点到水平外法线上，用 uOut 插值当前水平外离距离 CurOut
                const double StartOut = FVector::DotProduct(TakeoffRootWorld - CurrentSurf.TopFaceCenter,
                                                            CurrentSurf.HorizNormal);
                const double AttachOut = FVector::DotProduct(AttachRootWorld - CurrentSurf.TopFaceCenter,
                                                             CurrentSurf.HorizNormal);
                const double CurOut = FMath::Lerp(StartOut, AttachOut, double(uOut));
                // 竖直高度 = 二次方加速下坠基准高度 BaseZ(u^2) + 半周期正弦起跳拱高 ArcZ（最高抬升 68 cm 跃出崖唇）
                const double ArcZ = 68.0 * FMath::Sin(PI * double(u));
                const double BaseZ = FMath::Lerp(TakeoffRootWorld.Z, AttachRootWorld.Z, double(u * u));
                // 合成当前帧空中脚底世界坐标（横向锁定在 SlideLat）
                RootPos = CurrentSurf.TopFaceCenter + CurrentSurf.LatAxis * SlideLat +
                          CurrentSurf.HorizNormal * CurOut;
                RootPos.Z = BaseZ + ArcZ;

                // 空中 180° 无折返丝滑转身技巧：
                // 原版 IdleStart_Far 动画骨骼自身带 -360°（逆时针/向左）整圈自转；
                // 在 Actor Yaw 上从面向崖外（StartLeapYaw）正向叠加 +180° * uSmooth，
                // 两者叠加后净旋转为 -180°（单向平滑半圈），毫无反向抖动地转为正面朝向岩壁！
                const float StartLeapYaw = CurrentSurf.HorizNormal.Rotation().Yaw;
                Yaw = StartLeapYaw + 180.f * uSmooth;
                // 飞跃后半段（u ∈ [0.45, 1.0]）开始平滑将身体俯仰角倾斜贴向岩壁坡度
                Pitch = FMath::Lerp(0.f, TargetSlopePitch, FMath::SmoothStep(0.45f, 1.f, u));
            }
            else
            {
                // [对面高台隔沟飞跃] 完整保留原版动画的 360° 空中回旋跨越沟壑直插峭壁！
                const int32 W0 = FindSampleIndexByTime(*Track, WarpStart);
                const int32 W1 = FindSampleIndexByTime(*Track, WarpEnd);
                // 计算原动画在飞跃段内的前向（+Y）总跨度，并求当前帧的前向归一化进度 uFwd ∈ [0, 1]
                const float FwdSpan = FMath::Max(1.f, Track->Samples[W1].Root.Y - Track->Samples[W0].Root.Y);
                const float uFwd = FMath::Clamp((S.Root.Y - Track->Samples[W0].Root.Y) / FwdSpan, 0.f, 1.f);
                // 提取动画原生的纯跳跃拱高偏差 ArcZ（当前 Z 减去起终点线性连线），叠加到空间扭曲插值位置上
                const float ArcZ = S.Root.Z - FMath::Lerp(Track->Samples[W0].Root.Z, Track->Samples[W1].Root.Z, uFwd);
                RootPos = FMath::Lerp(TakeoffRootWorld, AttachRootWorld, double(uFwd));
                RootPos.Z += double(ArcZ);
                // Actor Yaw 全程锁定面朝岩壁（InwardYaw），从而原汁原味呈现骨骼自带的 360° 空中旋身
                Yaw = InwardYaw;
                // 飞跃后半段（u ∈ [0.5, 1.0]）逐渐将身体倾角对齐到岩壁斜面
                Pitch = FMath::Lerp(0.f, TargetSlopePitch, FMath::SmoothStep(0.5f, 1.f, u));
            }
        }
        else
        {
            // --- Segment C：短刃扎入岩壁后的下切缓冲段（还原 PBZ Additive Z = -50 cm 的 QuarticInOut 阻力下划感）---
            const float u = FMath::Clamp((S.SourceTime - WarpEnd) / FMath::Max(0.05f, EndTime - WarpEnd), 0.f, 1.f);
            // 用四次方缓入缓出曲线映射下切附加距离 StartBiteDrop，并防止下切深度直接越过落地触发线
            const double BiteS = StartAttachS + double(StartBiteDrop) * double(QuarticInOut(u));
            SlideS = FMath::Min(BiteS, GroundSlopeS - DefaultLandTriggerHeight);
            // 按贴壁几何公式锁定位置：顶缘中心 + 横向锁定 + 沿斜面下滑 SlideS + 沿法线外离 WallStandOff
            RootPos = CurrentSurf.TopFaceCenter + CurrentSurf.LatAxis * SlideLat + CurrentSurf.DownDir * SlideS +
                      CurrentSurf.SurfaceNormal * WallStandOff;
            Yaw = InwardYaw;
            Pitch = TargetSlopePitch;
        }

        // 记录实时俯仰角，根据脚底坐标 RootPos 沿当前倾斜后的局部上向量 ActorUp 上移胶囊体半高 Half，设置角色最终世界位姿（bSweep = false 避免贴壁阻挡）
        CurrentPitch = Pitch;
        const FRotator ActorRot(Pitch, Yaw, 0.f);
        const FVector ActorUp = ActorRot.RotateVector(FVector::UpVector);
        Pawn->SetActorLocationAndRotation(RootPos + ActorUp * Half, ActorRot, false);

        // 特效时机控制：0.42s 起跳拔刀显示匕首；0.96s 贴壁落刃瞬间开启岩壁摩擦火星
        const bool bShowBlade = S.SourceTime >= 0.42f;
        const bool bShowSparks = S.SourceTime >= 0.96f;
        UpdateVisualProps(bShowBlade, bShowSparks, Delta);

        // 入场轨道播放完毕后，按剩余峭壁高度转入双手滑降（或智能跳至切手/单手/落地）
        if (Clock >= float(LastIdx))
        {
            BeginTwoHands();
        }
        return;
    }

    // ========================================================================
    // 阶段 2：TwoHands / Switching / OneHand（贴壁插刃持续滑降与中途切换阶段）
    // ========================================================================
    if (State == EDownSlideState::TwoHands || State == EDownSlideState::Switching || State == EDownSlideState::OneHand)
    {
        // 双手与单手阶段为循环轨道，切换过渡（Switching）为一次性单次播放轨道
        const bool bLooping = (State == EDownSlideState::TwoHands || State == EDownSlideState::OneHand);
        float NextClock = Clock + Delta * 120.f;
        // 本帧从根骨骼下降变化量积分得到的沿斜面位移增量（单位：cm）
        double dS = 0.0;

        if (bLooping && NextClock >= float(LastIdx))
        {
            // 跨循环接缝无缝累加：先吃掉从上一帧到尾帧的最后一段下降量，再取模绕回轨道开头累加新循环首段的下降量，
            // 避免循环衔接帧丢位移或出现一帧速度卡顿
            const float EndZ = Track->Samples.Last().Root.Z;
            dS += FMath::Max(0.0, double(PrevSampleZ - EndZ));
            NextClock = FMath::Fmod(NextClock, float(LastIdx));
            const FDownSlideSample Wrapped = SampleTrack(*Track, NextClock);
            dS += FMath::Max(0.0, double(Track->Samples[0].Root.Z - Wrapped.Root.Z));
            PrevSampleZ = Wrapped.Root.Z;
            Clock = NextClock;
            Anim->Montage_SetPosition(Montage, Wrapped.SourceTime);
        }
        else
        {
            // 常规帧推进：钳制时钟至末帧，用上一帧与当前帧根骨骼 Z 坐标之差作为单帧下降斜长（只进不退）
            Clock = FMath::Min(NextClock, float(LastIdx));
            const FDownSlideSample S = SampleTrack(*Track, Clock);
            dS = FMath::Max(0.0, double(PrevSampleZ - S.Root.Z));
            PrevSampleZ = S.Root.Z;
            Anim->Montage_SetPosition(Montage, S.SourceTime);
        }

        // 累加总下滑斜长并更新距底部实测地面的剩余斜长
        SlideS += dS;
        const double RemainingS = GroundSlopeS - SlideS;

        // 按斜面局部基定位角色脚底：紧贴岩壁法线外侧 WallStandOff，面朝岩壁（InwardYaw）且俯仰角贴合斜面（TargetSlopePitch）
        const FVector RootPos = CurrentSurf.TopFaceCenter + CurrentSurf.LatAxis * SlideLat +
                                CurrentSurf.DownDir * SlideS + CurrentSurf.SurfaceNormal * WallStandOff;
        CurrentPitch = TargetSlopePitch;
        const FRotator ActorRot(CurrentPitch, InwardYaw, 0.f);
        const FVector ActorUp = ActorRot.RotateVector(FVector::UpVector);
        Pawn->SetActorLocationAndRotation(RootPos + ActorUp * Half, ActorRot, false);
        // 整个贴壁滑降期间全程显示手中匕首并持续从切壁点迸发摩擦火星
        UpdateVisualProps(true, true, Delta);

        // 状态转移检查 1（最高优先级）：剩余高度达到底部落地触发线，立刻切入蹬壁落地
        if (RemainingS <= double(DefaultLandTriggerHeight))
        {
            BeginLanding(false);
            return;
        }
        // 状态转移检查 2：双手滑降进入切单手触发区间时，切入 Switching 过渡阶段
        if (State == EDownSlideState::TwoHands)
        {
            const double SwitchTriggerS =
                double(DefaultLandTriggerHeight) + double(OneHandLength) + double(DefaultSwitchDrop);
            if (RemainingS <= SwitchTriggerS)
            {
                BeginSwitch();
                return;
            }
        }
        // 状态转移检查 3：切单手过渡动画播至尾帧后，无缝转入单手循环滑降
        else if (State == EDownSlideState::Switching && Clock >= float(LastIdx))
        {
            BeginOneHand();
            return;
        }
        return;
    }

    // ========================================================================
    // 阶段 3：Landing（蹬壁翻转着陆 / 高空主动跳出脱壁阶段）
    // ========================================================================
    if (State == EDownSlideState::Landing)
    {
        // 按 120Hz 推进落地轨道时钟并同步蒙太奇播放进度
        Clock = FMath::Min(Clock + Delta * 120.f, float(LastIdx));
        const FDownSlideSample S = SampleTrack(*Track, Clock);
        Anim->Montage_SetPosition(Montage, S.SourceTime);

        // 取出落地轨道起跳首帧 S0 与双脚触地关键帧 ST，作为空间扭曲对齐的参照端点
        const FDownSlideSample &S0 = Track->Samples[0];
        const int32 TouchIdx = FindSampleIndexByTime(*Track, Track->TouchdownTime > 0.f ? Track->TouchdownTime : 0.93f);
        const FDownSlideSample &ST = Track->Samples[TouchIdx];

        // 姿态回正与空中转身：
        // 在起跳后的前 0.38s 内把身体俯仰角从贴坡角度 LandStartPitch 平滑摆正回竖直 0°；
        // Yaw 在面朝岩壁 InwardYaw 基础上叠加采样自带的 S.Yaw（从 0° 旋至 -180°），完成蹬壁 180° 转身背对岩壁落地
        const float StraightenAlpha = FMath::SmoothStep(0.f, 0.38f, S.SourceTime);
        CurrentPitch = FMath::Lerp(LandStartPitch, 0.f, StraightenAlpha);
        const float Yaw = InwardYaw + S.Yaw;
        const FRotator ActorRot(CurrentPitch, Yaw, 0.f);
        const FVector ActorUp = ActorRot.RotateVector(FVector::UpVector);

        FVector RootPos = LandStartRoot;
        // 空中腾跃阶段关闭扫掠以严格跟随抛物线，落地后的缓冲迈步阶段开启物理扫掠防穿入地面前方障碍物
        bool bSweep = false;

        if (bWarpToGround)
        {
            if (S.SourceTime <= ST.SourceTime)
            {
                // [触地前空中段] 用动画原生的向外蹬壁进度 uOut 对起点和探测着陆点做空间扭曲插值，
                // 并叠加上动画原本的抛物线拱高偏差 ArcZ 与横向摆动偏差 LatDelta，做到弧线逼真且双脚精准落点
                const double KickSpan = FMath::Max(1.0, double(S0.Root.Y - ST.Root.Y));
                const double uOut = FMath::Clamp(double(S0.Root.Y - S.Root.Y) / KickSpan, 0.0, 1.0);
                const double ArcZ = double(S.Root.Z) - FMath::Lerp(double(S0.Root.Z), double(ST.Root.Z), uOut);
                const double LatDelta = double(S.Root.X) - FMath::Lerp(double(S0.Root.X), double(ST.Root.X), uOut);
                RootPos = FMath::Lerp(LandStartRoot, LandTouchdownRoot, uOut) + CurrentSurf.LatAxis * LatDelta;
                RootPos.Z += ArcZ;
            }
            else
            {
                // [触地后收势滑步段] 沿背离岩壁方向（+HorizNormal）与横向轴累加触地后的战斗落地前冲步，
                // 高度不低于地面（Max(0, ...)），并启用 bSweep 物理扫掠阻挡
                const double PostOut = double(ST.Root.Y - S.Root.Y);
                const double PostLat = double(S.Root.X - ST.Root.X);
                RootPos = LandTouchdownRoot + CurrentSurf.HorizNormal * PostOut + CurrentSurf.LatAxis * PostLat;
                RootPos.Z = LandTouchdownRoot.Z + FMath::Max(0.0, double(S.Root.Z - ST.Root.Z));
                bSweep = true;
            }
        }
        else
        {
            // [高空中途主动跳出脱壁] 按原版 PBZ JumpOut 缩放倍率 (1.3, 1.3, 1.0) 放大向外与横向蹬离位移，脱离岩壁抛向空中
            const double OutDisp = double(S0.Root.Y - S.Root.Y) * 1.3;
            const double LatDisp = double(S.Root.X - S0.Root.X) * 1.3;
            const double ZDisp = double(S.Root.Z - S0.Root.Z);
            RootPos = LandStartRoot + CurrentSurf.HorizNormal * OutDisp + CurrentSurf.LatAxis * LatDisp +
                      FVector::UpVector * ZDisp;
        }

        // 应用本帧角色位置与旋转（若 bSweep 为 true 则接受碰撞阻挡）
        FHitResult Hit;
        Pawn->SetActorLocationAndRotation(RootPos + ActorUp * Half, ActorRot, bSweep, &Hit);

        // 特效收尾：一旦拔刀离壁立即熄灭火星（false），并在 0.65s 时收起匕首，保证双脚落地前完成收刃
        UpdateVisualProps(S.SourceTime < 0.65f, false, Delta);

        // 退出条件 1（高空主动跳出）：在动画 0.762s 处结束速降，切回常规自由落体并赋予向外 280 cm/s、向下 -240 cm/s 的脱壁初速度
        if (!bWarpToGround && S.SourceTime >= 0.762f)
        {
            const FVector ExitVel = CurrentSurf.HorizNormal * 280.0 + FVector(0.0, 0.0, -240.0);
            Finish();
            if (Pawn && Pawn->GetCharacterMovement())
                Pawn->GetCharacterMovement()->Velocity = ExitVel;
            return;
        }

        // 退出条件 2（落地后摇打断）：已双脚触地且到达 CancelTime 后，若玩家持续按下方向键/推摇杆则提前取消落地硬直恢复移动
        if (bWarpToGround && S.SourceTime > ST.SourceTime && Track->CancelTime >= 0.f &&
            S.SourceTime >= Track->CancelTime && UTraversalCoordinatorComponent::HasMoveInput(Pawn))
        {
            Finish();
            return;
        }
        // 退出条件 3（自然播完）：落地动画播放至最后一帧时正式结束速降
        if (Clock >= float(LastIdx))
        {
            Finish();
            return;
        }
    }
}

// 统一收尾与状态重置函数：无论正常落地、主动跳出还是外部打断退出，均通过此处恢复角色与组件到干净的空闲状态
void UDownSlideComponent::Finish()
{
    // 恢复角色胶囊体对所滑岩壁的正常物理碰撞并清空缓存引用
    SetIgnoredSurface(IgnoredSurface, false);
    IgnoredSurface = nullptr;
    // 清空当前滑降表面几何缓存，并彻底隐藏匕首与全部火星模型
    CurrentSurf = FDownSlideSurface();
    UpdateVisualProps(false, false, 0.f);

    if (Pawn)
    {
        // 强制兜底摆正姿态：无论从哪个倾斜陡坡阶段退出，都将 Pitch 和 Roll 严格归零，确保角色 100% 竖直站立
        const FRotator CurRot = Pawn->GetActorRotation();
        if (!FMath::IsNearlyZero(CurRot.Pitch) || !FMath::IsNearlyZero(CurRot.Roll))
        {
            Pawn->SetActorRotation(FRotator(0.f, CurRot.Yaw, 0.f));
        }
        // 以 0.15s 柔和淡出时间停止当前速降动态蒙太奇，平滑过渡回角色常规动画蓝图状态机
        if (auto *Anim = Pawn->GetMesh()->GetAnimInstance())
            Anim->Montage_Stop(0.15f, Montage);
        // 若角色移动组件仍处于我们接管时设置的 MOVE_None 禁用态，则恢复为 MOVE_Falling（若脚下有地，UE 下一帧会自动吸附切为 MOVE_Walking）
        if (Pawn->GetCharacterMovement()->MovementMode == MOVE_None)
            Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    }

    // 重置运行时句柄、状态机枚举与俯仰缓存，并关闭本组件每帧 Tick 节省空闲 CPU 开销
    Montage = nullptr;
    Action = NAME_None;
    CurrentPitch = 0.f;
    State = EDownSlideState::Idle;
    SetComponentTickEnabled(false);
}
