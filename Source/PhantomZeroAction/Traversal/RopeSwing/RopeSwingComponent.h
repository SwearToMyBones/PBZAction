// ============================================================================
// 文件名：RopeSwingComponent.h
// 功能说明：定义挂载在玩家角色上的荡绳系统组件（URopeSwingComponent）、荡绳状态枚举
//           （ERopeSwingState）以及 120 Hz 烘焙动作采样数据结构。
// 核心机制：
//   1. 双向候选搜索与打分：扫描场景中 ARopeSwingActor 的 A/B 两端，结合距离与面朝角
//      挑选最优荡绳目标，并向 UI 返回交互提示标世界坐标。
//   2. 120 Hz 烘焙时间轴 + 精确手锁事件：冻结蒙太奇自动速率，按采样表精确驱动动画，
//      并在 GrabTime / ReleaseTime 触发绳索的 BeginGrab / ReleaseGrab。
//   3. 两段式空间变形（Motion Warping）：空中段将起跳-摆荡-着陆弧线自适应缩放对齐到
//      实际起点与探测到的目标平台地面；着陆后段保留战斗收步并开启碰撞扫掠。
// ============================================================================

// 防止头文件在同一个编译单元中被重复包含
#pragma once
#include "Engine/DataAsset.h"
#include "Abilities/TraversalActionComponent.h"
// 引入 UE5 核心最小头文件（基础类型、容器、数学库、TObjectPtr 等）
#include "CoreMinimal.h"
// 引入 UActorComponent 基类头文件
#include "Components/ActorComponent.h"
// 引入 UHT 自动生成的反射胶水代码（UE 规定必须放在所有 #include 最后）
#include "RopeSwingComponent.generated.h"

// 前向声明依赖类型，减少头文件编译依赖
class ACharacter;
class ARopeSwingActor;
class UAnimMontage;
class UAnimSequence;

// 荡绳组件有限状态机枚举；BlueprintType 允许蓝图直接读取和判断当前荡绳状态
UENUM(BlueprintType)
enum class ERopeSwingState : uint8
{
    // 空闲状态：未处于荡绳过程中，组件 Tick 关闭以实现零开销待机
    Idle,
    // 荡绳激活状态：正在执行完整的起跳 -> 抓绳摆荡 -> 撒手翻腾 -> 落地收步流程
    Swinging
};

// 单个 120 Hz 烘焙动画采样点数据结构
USTRUCT(BlueprintType)
struct FRopeSwingSample
{
    // UE 结构体反射宏
    GENERATED_BODY()
    // 该采样帧下的动画根骨骼位移（动画局部坐标系：+Y 为前向、+X 为左侧、+Z 为竖直向上，单位：cm）
    UPROPERTY(EditAnywhere) FVector Root = FVector::ZeroVector;
    // 该采样点映射回原始 UAnimSequence 资产中的精确播放时间（单位：秒）
    UPROPERTY(EditAnywhere) float SourceTime = 0.f;
};

// 单套荡绳动作风格（如 StyleA / StyleB）的完整烘焙轨道配置
USTRUCT(BlueprintType)
struct FRopeSwingMotion
{
    // UE 结构体反射宏
    GENERATED_BODY()
    // 对应的原始骨骼动画序列资产指针（如 Hun_Rope_Swing_1 / Hun_Rope_Swing_2）
    UPROPERTY(EditAnywhere) TObjectPtr<UAnimSequence> Animation;
    // 以 120 Hz 离线烘焙好的采样点数组：已跳过 PBZ 的 SkipSection 起始段，并完整积分了 PBZ Cubic Rate 速率曲线
    // 120 Hz baked samples starting after PBZ SkipSection with exact PBZ Cubic Rate curve applied.
    UPROPERTY(EditAnywhere) TArray<FRopeSwingSample> Samples;
    // 角色双手抓住绳索的源动画时间点（单位：秒，默认 2.161 秒），到达时触发 ARopeSwingActor::BeginGrab
    UPROPERTY(EditAnywhere) float GrabTime = 2.161f;
    // 角色松开绳索跃向对岸的源动画时间点（单位：秒，默认 3.263 秒），到达时触发 ARopeSwingActor::ReleaseGrab
    UPROPERTY(EditAnywhere) float ReleaseTime = 3.263f;
    // 角色双脚踩上目标平台的源动画时间点（单位：秒，默认 3.85 秒），作为空中变形段与落地收步段的分界点
    UPROPERTY(EditAnywhere) float TouchdownTime = 3.85f;
    // 落地收步后允许玩家输入移动方向提前取消收招的源动画时间点（单位：秒，默认 4.169 秒）
    UPROPERTY(EditAnywhere) float CancelTime = 4.169f;
};

// 荡绳行为组件类；归属 Traversal 分组并允许在蓝图编辑器中添加到角色组件树
UCLASS(BlueprintType)
class PHANTOMZEROACTION_API URopeSwingMotionProfile : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Motion")
    TMap<FName, FRopeSwingMotion> Motions;
};

UCLASS(ClassGroup = (Traversal), meta = (BlueprintSpawnableComponent))
class PHANTOMZEROACTION_API URopeSwingComponent : public UTraversalActionComponent
{
    // UE 类反射系统宏
    GENERATED_BODY()
    virtual void AbortTraversal() override { Finish(); }
    virtual bool StartTraversal() override;

  public:
    // 构造函数：允许组件 Tick，但初始关闭 Tick，仅在荡绳激活期间开启
    URopeSwingComponent();
    // 生命周期回调：缓存宿主角色并配置 CharacterMovement -> RopeSwingComponent -> SkeletalMesh 的 Tick 顺序
    virtual void BeginPlay() override;
    // 生命周期回调：销毁时若仍在荡绳则安全解绑绳索并恢复角色移动状态
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // 每帧更新函数（仅在 Swinging 状态下启用）：推进 120 Hz 动画、触发抓放事件并执行根位移空间变形
    virtual void TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick) override;

    // 供 UI 或协调器查询当前附近是否存在可交互的荡绳点；若存在则通过 OutAnchor 返回绳索空闲抓握点世界坐标
    bool FindPrompt(FVector &OutAnchor) const;
    // 玩家按下交互键时调用：搜索最优可用绳索、探测对岸落脚地面并启动荡绳流程；成功返回 true
    bool TryInteract();
    // 查询当前是否正在荡绳中（State != Idle）
    bool Active() const { return State != ERopeSwingState::Idle; }

    // 当前荡绳状态机状态；运行时在实例细节面板只读显示，供蓝图与调试工具检查
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "RopeSwing")
    ERopeSwingState State = ERopeSwingState::Idle;

    // 当前正在播放的荡绳动作风格名称（通常为 "StyleA" 或 "StyleB"）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "RopeSwing")
    FName Action;

    // 荡绳动作风格映射表（键为 "StyleA" / "StyleB"，值为对应的动画资产与 120 Hz 烘焙轨道）
    UPROPERTY(EditDefaultsOnly, Category="Traversal|Motion")
    TObjectPtr<URopeSwingMotionProfile> MotionProfile;

#if WITH_EDITORONLY_DATA
    // Used only by Tools/TraversalAssets/Migrate.py when upgrading an old Blueprint.
    UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category="Migration")
    TMap<FName, FRopeSwingMotion> Motions;
#endif

    const TMap<FName, FRopeSwingMotion>& GetMotions() const
    {
        static const TMap<FName, FRopeSwingMotion> Empty;
        return MotionProfile ? MotionProfile->Motions : Empty;
    }

    // 获取当前正在交互/抓握的绳索 Actor 原始指针（供外部 HUD、相机或自动化测试查询绳索状态）
    ARopeSwingActor *GetActiveRope() const { return ActiveRope.Get(); }

  private:
    // 遍历关卡内全部 ARopeSwingActor 及其双向端点，综合距离与朝向评分找出最佳可交互绳索与起止锚点
    bool FindRope(ARopeSwingActor *&OutRope, FVector &OutStartAnchor, FVector &OutEndAnchor, FVector &OutPrompt) const;
    // 根据 120 Hz 浮点时钟索引对采样数组进行钳制与线性插值，返回平滑的根位移与源动画时间
    FRopeSwingSample SampleTrack(const FRopeSwingMotion &Track, float SampleClock) const;
    // 在采样数组中线性查找首个 SourceTime >= 目标时间的采样下标（用于定位着陆基准帧 TouchdownTime）
    int32 FindSampleIndexByTime(const FRopeSwingMotion &Track, float SourceTime) const;
    // 结束荡绳流程：防御性释放绳索、停止蒙太奇、恢复角色移动模式并关闭组件 Tick
    void Finish();

    // 缓存的宿主角色指针（Transient 标记运行时临时状态，不参与保存但受 UE GC 追踪）
    UPROPERTY(Transient) TObjectPtr<ACharacter> Pawn;
    // 当前正在使用的绳索关卡 Actor 指针
    UPROPERTY(Transient) TObjectPtr<ARopeSwingActor> ActiveRope;
    // 当前正在播放的动态荡绳蒙太奇实例指针
    UPROPERTY(Transient) TObjectPtr<UAnimMontage> Montage;

    // 120 Hz 采样表浮点游标索引（每帧累加 Delta * 120.f）
    float Clock = 0.f;
    // 触发荡绳瞬间的角色初始偏航角（单位：度），用于在开场 0.35 秒内平滑转向对岸
    float InitialYaw = 0.f;
    // 从起跳点指向落脚点的目标偏航角（单位：度）
    float TargetYaw = 0.f;
    // 本次荡绳是否已触发过 ARopeSwingActor::BeginGrab（单次触发防重入标志）
    bool bRopeGrabbed = false;
    // 本次荡绳是否已触发过 ARopeSwingActor::ReleaseGrab（单次触发防重入标志）
    bool bRopeReleased = false;
    // 累计荡绳次数计数器：当绳索 PreferredStyle == 0 时通过奇偶交替切换 StyleA 与 StyleB 丰富动作变化
    int32 SwingCounter = 0;

    // 起跳瞬间的角色脚底世界坐标（空间变形的起点基准）
    FVector StartRootWorld = FVector::ZeroVector;
    // 经射线实测得到的目标平台脚底落点世界坐标（空间变形的终点基准）
    FVector DestRootWorld = FVector::ZeroVector;
    // 从 StartRootWorld 指向 DestRootWorld 的水平单位前向向量
    FVector SwingForward = FVector::ForwardVector;
    // 垂直于 SwingForward 的水平单位右侧向量（用于还原动画侧向摆动残差）
    FVector SwingRight = FVector::RightVector;
};
