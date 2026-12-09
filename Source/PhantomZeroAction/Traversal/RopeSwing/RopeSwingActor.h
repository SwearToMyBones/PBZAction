// ============================================================================
// 文件名：RopeSwingActor.h
// 功能说明：定义可双向平台间荡跃的悬挂绳索关卡 Actor（ARopeSwingActor）。
// 设计对照：还原《影之刃零》（PBZ）中的 BP_ASM_RopeSwing_Base，支持 A/B 双向触发。
// 核心机制：
//   1. 编辑器与运行时程序化拼装分节麻绳（10 段主绳 + 2 段尾绳 + 顶环 + 尾结）。
//   2. 抓握期间在 TG_PostPhysics 阶段并依赖角色骨骼组件完成更新后，直接将绳索抓握点
//      锁定到双手（hand_r / hand_l）中点，彻底消除 1 帧滞后造成的手绳分离。
//   3. 脱手与空闲期间通过阻尼受迫单摆常微分方程（ODE）模拟自然重力回摆与微风轻晃。
// ============================================================================

// 防止头文件被重复包含
#pragma once
// 引入 UE5 核心最小头文件（基础数学、容器、智能指针 TObjectPtr/TWeakObjectPtr 等）
#include "CoreMinimal.h"
// 引入 AActor 基类头文件，因为 ARopeSwingActor 是可放置在关卡中的场景物体
#include "GameFramework/Actor.h"
// 引入 UHT 自动生成的反射代码头文件（UE 规定必须作为最后一个 #include）
#include "RopeSwingActor.generated.h"

// 前向声明依赖组件与材质类，降低头文件编译耦合
class UMaterialInterface;
class USceneComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;

// 悬挂荡绳 Actor 类；Blueprintable 允许在蓝图编辑器中派生定制外观或挂点预设
// Mirrors PBZ BP_ASM_RopeSwing_Base: two-way platform-to-platform hanging rope with live pendulum physics.
UCLASS(Blueprintable)
class PHANTOMZEROACTION_API ARopeSwingActor : public AActor
{
    // UE 反射系统宏：生成类反射信息与默认构造函数样板代码
    GENERATED_BODY()
  public:
    // 构造函数：设置 TG_PostPhysics Tick 组，并创建顶部枢轴与 A/B 两端平台锚点
    ARopeSwingActor();
    // 编辑器构造脚本回调：在编辑器中摆放或修改绳长/材质等属性时实时刷新绳索模型
    virtual void OnConstruction(const FTransform &Transform) override;
    // 游戏开始回调：计算摆动平面主轴 SwingAxis 并初始化静止垂直悬挂状态
    virtual void BeginPlay() override;
    // 每帧更新回调（运行在 TG_PostPhysics）：抓取时锁定双手位置，空闲/脱手时积分单摆物理
    virtual void Tick(float DeltaTime) override;

    // 查询世界空间中的顶部挂点（枢轴）、A/B 平台锚点以及绳索自然垂落时的抓握点高度
    // World-space positions for the overhead pivot, two platform anchors, and idle hanging grab height.
    // 返回顶部悬挂枢轴点（PivotRoot）的世界坐标
    FVector GetPivotLocation() const;
    // 返回 A 端平台起跳/着陆锚点（AnchorA）的世界坐标
    FVector GetAnchorALocation() const;
    // 返回 B 端平台起跳/着陆锚点（AnchorB）的世界坐标
    FVector GetAnchorBLocation() const;
    // 返回绳索自然垂挂时的静态抓握点世界坐标（同时用作 3D 交互提示标位置）
    FVector GetIdleGrabPoint() const;

    // 手部锁定生命周期接口，由角色身上的 URopeSwingComponent 在精确动画时间点调用
    // Hand-lock lifecycle driven by URopeSwingComponent.
    // 角色抓住绳索时调用：绑定抓握骨骼网格、添加 Tick 先决依赖并立刻对齐双手位置
    void BeginGrab(USkeletalMeshComponent *InHolderMesh);
    // 角色松手跃出时调用：解除骨骼依赖并按牛顿第三定律衰减向前摆动角速度，转入自由单摆
    void ReleaseGrab();
    // 查询当前绳索是否正被角色抓握
    bool IsGrabbed() const { return bGrabbed; }
    // 获取当前绳索相对竖直方向的摆动角度（从弧度转换为角度，供调试/测试检查）
    float GetSwingAngleDeg() const { return FMath::RadiansToDegrees(SwingAngle); }
    // 获取当前帧绳索抓握点（上段主绳末端）的世界坐标
    FVector GetCurrentGrabPoint() const { return CurrentGrabWorld; }
    // 获取最近一帧角色双手中心与实际渲染上绳段末端之间的距离误差（单位：cm，用于自动化测试验收手绳贴合度）
    double GetLastVisualGrabGap() const { return LastVisualGrabGap; }

    // 顶部悬挂枢轴根组件：决定绳索固定在空中横梁或岩壁上的支点位置
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RopeSwing")
    TObjectPtr<USceneComponent> PivotRoot;

    // A 端平台锚点子组件：标注一侧悬崖/平台的起跳触发中心与对向飞跃落点
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RopeSwing")
    TObjectPtr<USceneComponent> AnchorA;

    // B 端平台锚点子组件：标注另一侧悬崖/平台的起跳触发中心与对向飞跃落点
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RopeSwing")
    TObjectPtr<USceneComponent> AnchorB;

    // 对标 PBZ BP_ASM_RopeSwing_Base 的双向启用开关与交互参数
    // Matches PBZ BP_ASM_RopeSwing_Base two-way enable flags and ranges.
    // 是否允许玩家从 A 端平台起跳荡向 B 端（关闭可配置为单向绳索）
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RopeSwing")
    bool bEnableA = true;

    // 是否允许玩家从 B 端平台起跳荡向 A 端
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RopeSwing")
    bool bEnableB = true;

    // 玩家在 AnchorA / AnchorB 附近可触发交互提示和起跳的最大水平距离（单位：cm，默认 420 cm = 4.2 米）
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RopeSwing")
    float TriggerRange = 420.f;

    // 绳索自然总长度（包含上段主绳与下方 72 cm 尾绳，单位：cm，默认 450 cm = 4.5 米）
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RopeSwing")
    float RopeLength = 450.f;

    // 荡绳动作风格偏好：0 = 自动交替，1 = 固定使用 StyleA（Hun_Rope_Swing_1），2 = 固定使用 StyleB（Hun_Rope_Swing_2）
    // 0 = Auto/Alternate, 1 = StyleA (Hun_Rope_Swing_1), 2 = StyleB (Hun_Rope_Swing_2)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RopeSwing")
    int32 PreferredStyle = 0;

    // 绳身圆柱分段网格使用的麻绳材质资产
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RopeSwing|Visual")
    TObjectPtr<UMaterialInterface> RopeMaterial;

    // 顶部挂环球与绳尾绳结球使用的金属/绳结材质资产
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RopeSwing|Visual")
    TObjectPtr<UMaterialInterface> KnotMaterial;

  private:
    // 惰性创建或更新分节绳身、顶部挂环与底部绳结等程序化静态网格组件
    void EnsureRopeVisuals();
    // 根据顶部枢轴 Pivot、当前抓握点 GrabPoint 与尾绳方向 TailDir 排布全部绳段与装饰球的变换
    void LayoutRope(const FVector &Pivot, const FVector &GrabPoint, const FVector &TailDir);

    // 动态生成的绳身分段网格组件数组（前 10 节为上段受力主绳，后 2 节为下方垂落尾绳；Transient 不参与磁盘序列化）
    UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> RopeSegments;
    // 动态生成的绳尾绳结球静态网格组件
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> KnotMesh;
    // 动态生成的顶部悬挂固定环球静态网格组件
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> RingMesh;
    // 当前正在抓握该绳索的角色骨骼网格组件弱引用（使用 TWeakObjectPtr 避免阻止角色被垃圾回收，并能安全检测失效）
    UPROPERTY(Transient) TWeakObjectPtr<USkeletalMeshComponent> HolderMesh;

    // 当前是否正处于角色抓握锁定状态
    bool bGrabbed = false;
    // 水平摆动平面主轴方向（由 AnchorA 指向 AnchorB 的水平单位向量）
    FVector SwingAxis = FVector::ForwardVector; // Horizontal swing plane direction
    // 当前帧绳索抓握点（上段主绳末端）的世界坐标
    FVector CurrentGrabWorld = FVector::ZeroVector;
    // 当前上段主绳的实际实时长度（单位：cm，抓握时随手部距离拉伸，松手后平滑恢复至 RopeLength - TailLength）
    float CurrentUpperLen = 380.f;
    // 当前绳索相对竖直向下轴（-Z）沿 SwingAxis 方向的偏转摆角（单位：弧度 rad）
    float SwingAngle = 0.f;    // radians from vertical (-Z) along SwingAxis
    // 当前单摆运动的角速度（单位：rad/s）
    float SwingOmega = 0.f;    // rad/s angular velocity
    // 空闲状态累计时钟（单位：秒），用于驱动环境微风的正弦轻晃目标角
    float IdleTime = 0.f;
    // 最近一帧抓握状态下，角色双手中心点与实际渲染上绳段末端之间的实测距离误差（单位：cm）
    double LastVisualGrabGap = 0.0;
};
