// ============================================================================
// 文件名：SlopeSlideComponent.h
// 功能说明：定义挂载在玩家角色上的斜坡滑沙系统组件（USlopeSlideComponent），
//           以及滑沙状态机枚举（ESlopeSlideState）和 120 Hz 烘焙动画采样数据结构。
// 核心机制：
//   1. 自动进入检测：空闲状态下轻量级扫描场景中的 ASlopeSlideTrack 样条赛道。
//   2. 120 Hz 烘焙时间轴驱动：冻结蒙太奇自动播放速率，由 Tick 手动驱动采样表，
//      精确复刻《影之刃零》（PBZ）蒙太奇分段变速与 Timeline Cubic Rate 曲线。
//   3. 30° 美术基准坡度差值贴合、样条回中弹簧、台阶安全退出扫掠与程序化扬沙拖尾。
// ============================================================================

// 防止头文件被重复包含
#pragma once
#include "Engine/DataAsset.h"
#include "Abilities/TraversalActionComponent.h"
// 引入 UE5 核心最小头文件（基础类型、容器 TArray/TMap、数学库、TObjectPtr 等）
#include "CoreMinimal.h"
// 引入 UActorComponent 基类头文件（本类作为可挂载到角色身上的 Actor 组件）
#include "Components/ActorComponent.h"
// 引入 UHT 自动生成的反射代码头文件（必须位于所有 #include 之后）
#include "SlopeSlideComponent.generated.h"

// 前向声明依赖类，降低头文件耦合度并加快增量编译
class ACharacter;
class ASlopeSlideTrack;
class UAnimMontage;
class UAnimSequence;
class UMaterialInterface;
class UStaticMeshComponent;

// 滑沙系统有限状态机枚举；BlueprintType 允许蓝图读取或判断当前滑沙阶段
UENUM(BlueprintType)
enum class ESlopeSlideState : uint8
{
    // 空闲状态：未在滑沙中，仅在 Tick 中轻量检测角色是否踏入可滑行的赛道坡面
    Idle,
    // 进入过渡阶段：正在播放地面切入（GroundEnter）或空中切入（FallEnter）过渡动画
    Entering,
    // 持续滑行阶段：循环播放滑沙主循环动作（Loop），支持左右转向与顺坡加速
    Sliding,
    // 平地滑出收尾阶段：到达 RunOut 型赛道坡底，播放站立减速收步动画（GroundExit）
    GroundExiting,
    // 悬崖飞跃阶段：到达 CliffLaunch 型赛道坡底，播放腾空跃出动画（CliffExit）
    CliffLaunching,
    // 主动跳离阶段：玩家在滑行中途按下跳跃键触发 TryJumpOut()，播放跳离动画（Jump）
    JumpingOut
};

// 单个 120 Hz 烘焙动画采样点数据结构；用于在运行时线性插值还原根位移与源动画时间
USTRUCT(BlueprintType)
struct FSlopeSlideSample
{
    // UE 结构体反射生成宏
    GENERATED_BODY()
    // 该采样帧下的动画根骨骼位移（动画局部坐标系：通常 +Y 为前向，+Z 为竖直向上，单位：cm）
    UPROPERTY(EditAnywhere) FVector Root = FVector::ZeroVector;
    // 该采样点映射回原始 UAnimSequence 资产中的精确播放时间（单位：秒）
    UPROPERTY(EditAnywhere) float SourceTime = 0.f;
};

// 单条滑沙动作轨道配置数据结构（例如 GroundEnter / FallEnter / Loop / GroundExit / CliffExit / Jump）
USTRUCT(BlueprintType)
struct FSlopeSlideMotion
{
    // UE 结构体反射生成宏
    GENERATED_BODY()
    // 对应的原始骨骼动画序列资产指针
    UPROPERTY(EditAnywhere) TObjectPtr<UAnimSequence> Animation;
    // 以 120 Hz 频率离线烘焙好的时间-根位移采样数组，已将原版 PBZ 蒙太奇分段播放速率与 Cubic Rate 曲线积分在内
    // 120 Hz baked samples with PBZ Montage segment playrates + Timeline Cubic Rate curve integrated.
    UPROPERTY(EditAnywhere) TArray<FSlopeSlideSample> Samples;
    // 进入动画中开始令角色贴合坡度倾角并触发扬沙特效的源动画时间点（单位：秒，默认 1.335 秒）
    UPROPERTY(EditAnywhere) float GroundConformTime = 1.335f;
    // 平地退出动画中允许玩家通过方向移动输入提前取消收招的源动画时间点（单位：秒，默认 1.59 秒）
    UPROPERTY(EditAnywhere) float CancelTime = 1.59f;
    // 悬崖飞跃动画中脚部正式离开坡唇腾空的源动画时间点（单位：秒，默认 2.00 秒）
    UPROPERTY(EditAnywhere) float LaunchTime = 2.00f;
};

// 滑沙行为组件类；归入 Traversal 组件分组，并支持在蓝图编辑器组件树中直接添加
UCLASS(BlueprintType)
class PHANTOMZEROACTION_API USlopeSlideMotionProfile : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Motion")
    TMap<FName, FSlopeSlideMotion> Motions;
};

UCLASS(ClassGroup = (Traversal), meta = (BlueprintSpawnableComponent))
class PHANTOMZEROACTION_API USlopeSlideComponent : public UTraversalActionComponent
{
    // UE 类反射系统宏
    GENERATED_BODY()
    virtual void AbortTraversal() override { Finish(); }

  public:
    // 构造函数：开启组件 Tick 以便在空闲时自动监测赛道进入条件
    USlopeSlideComponent();
    // 生命周期回调：游戏开始时缓存宿主角色、配置组件 Tick 依赖顺序并生成扬沙特效网格池
    virtual void BeginPlay() override;
    // 生命周期回调：结束/销毁时安全退出滑沙状态并销毁动态创建的扬沙网格组件
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // 每帧更新函数：根据当前 State 驱动自动入坡、样条滑行物理、平地滑出或悬崖起跳逻辑
    virtual void TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick) override;

    // 供玩家控制器/角色输入回调传入左右转向输入（左为负、右为正），自动钳制在 [-1, 1] 范围内
    void SetSteerInput(float Right) { SteerInput = FMath::Clamp(Right, -1.f, 1.f); }
    // 尝试在滑行中途主动跳离赛道；成功触发返回 true，当前状态不允许跳出返回 false
    bool TryJumpOut();
    // 查询当前是否处于活跃的滑沙相关状态（除 Idle 之外的任意阶段均返回 true）
    bool Active() const { return State != ESlopeSlideState::Idle; }

    // 当前滑沙状态机阶段；仅在运行时实例细节面板中只读显示，供调试与蓝图状态查询
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "SlopeSlide")
    ESlopeSlideState State = ESlopeSlideState::Idle;

    // 当前正在播放的动作键名（对应 Motions 映射表中的 Key，如 "GroundEnter"、"Loop" 等）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "SlopeSlide")
    FName Action;

    // 当前沿赛道样条切线方向的前进滑行速度（单位：cm/s）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "SlopeSlide")
    float CurrentSpeed = 0.f;

    // 当前角色相对于赛道中心样条线的横向偏移距离（单位：cm，正值偏右、负值偏左）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "SlopeSlide")
    float LateralOffset = 0.f;

    // 动作名称到烘焙轨道数据的映射表（在角色蓝图或构建脚本中填入各个滑沙阶段动作资产与采样点）
    UPROPERTY(EditDefaultsOnly, Category="Traversal|Motion")
    TObjectPtr<USlopeSlideMotionProfile> MotionProfile;

#if WITH_EDITORONLY_DATA
    // Used only by Tools/TraversalAssets/Migrate.py when upgrading an old Blueprint.
    UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category="Migration")
    TMap<FName, FSlopeSlideMotion> Motions;
#endif

    const TMap<FName, FSlopeSlideMotion>& GetMotions() const
    {
        static const TMap<FName, FSlopeSlideMotion> Empty;
        return MotionProfile ? MotionProfile->Motions : Empty;
    }

    // 暖色调沙漠扬沙粒子网格所使用的材质（通常由自动化构建脚本 BuildSlopeSlideCourse.py 赋值）

    // 自动化测试与诊断辅助函数：计算给定世界坐标点沿沙面法线方向的离地高度间隙（单位：cm）
    // Diagnostic ground clearance helper for automated tests.
    double CurrentGroundClearance(const FVector &WorldPoint) const;

  private:
    UPROPERTY(Transient) TObjectPtr<class USandTrailComponent> ContactFX;

    // 空闲状态下扫描场景中所有 ASlopeSlideTrack，满足位置、高度与朝向条件时自动切入滑沙
    bool TryAutoEnter();
    // 将 Motions 中指定名称的动画序列包装为动态蒙太奇并冻结播放速率，改由手动采样驱动
    bool PlayClip(FName Clip, float BlendIn, bool bLoop = false);
    // 根据 120 Hz 浮点时钟索引对采样数组执行线性插值，返回平滑的根位移与源动画时间
    FSlopeSlideSample SampleTrack(const FSlopeSlideMotion &Track, float SampleClock) const;
    // 在指定世界查询点上下发射射线，检测真实沙面交点与坡面法线
    bool TraceSandFloor(const FVector &QueryPos, FVector &OutPoint, FVector &OutNormal) const;
    // 从进入过渡阶段无缝切换到循环滑沙阶段（Loop）
    void StartSlidingLoop();
    // 到达 RunOut 赛道坡底时启动平地滑出收尾动作（GroundExit）
    void StartGroundExit();
    // 到达 CliffLaunch 赛道坡底时启动悬崖飞跃起跳动作（CliffExit）
    void StartCliffLaunch();
    // 结束滑沙并清理所有状态、停止蒙太奇、按需将角色交回行走或下落移动模式并赋予出口速度
    void Finish(const FVector &ExitVelocity = FVector::ZeroVector, bool bKeepGroundMode = false);

    // 缓存的宿主角色指针（Transient 表示运行时临时指针，不序列化保存，但受 UE 垃圾回收管理）
    UPROPERTY(Transient) TObjectPtr<ACharacter> Pawn;
    // 当前正在滑行的赛道 Actor 指针（离开赛道后置空）
    UPROPERTY(Transient) TObjectPtr<ASlopeSlideTrack> ActiveTrack;
    // 当前正在播放的动态动画蒙太奇实例指针
    UPROPERTY(Transient) TObjectPtr<UAnimMontage> Montage;

    // 120 Hz 采样表浮点索引游标（每帧累加 Delta * 120.f）
    float Clock = 0.f;
    // 外部传入的原始左右转向目标值（范围 [-1, 1]）
    float SteerInput = 0.f;
    // 经过指数平滑滤波后的当前转向值，用于驱动横向速度、车身摆头与压弯侧倾
    float SteerSmooth = 0.f;
    // 滑沙结束后的重新进入冷却倒计时（单位：秒），防止刚退出瞬间被同一条赛道再次吸回
    float Cooldown = 0.f;

    // 角色当前沿样条曲线行进的弧长距离（单位：cm，采用 double 保持大世界高精度）
    double SplineDistance = 0.0;
    // 当前激活赛道样条的总长度（单位：cm）
    double TrackLength = 0.0;
    // 当前平滑后的角色俯仰角 Pitch（单位：度，用于贴合坡面倾角差值）
    float CurrentPitch = 0.f;
    // 当前平滑后的角色翻滚角 Roll（单位：度，用于转向时的车身侧倾）
    float CurrentRoll = 0.f;
    // 当前平滑后的角色偏航角 Yaw（单位：度，对齐赛道前进方向并叠加转向微偏）
    float CurrentYaw = 0.f;

    // 退出 / 飞跃阶段的运动参考系缓存
    // Exit / launch frame
    // 退出阶段持续追踪的角色脚底世界坐标基准点
    FVector ExitOrigin = FVector::ZeroVector;
    // 退出阶段锁定的水平前进单位方向向量
    FVector ExitForward = FVector::ForwardVector;
    // 退出阶段锁定的水平右侧单位方向向量
    FVector ExitRight = FVector::RightVector;
    // 上一帧采样到的动画根骨骼位移，用于计算本帧与上一帧之间的根运动增量
    FVector PrevExitRoot = FVector::ZeroVector;
    // 进入退出或起跳瞬间记录的滑行速度（单位：cm/s），用于平滑衔接退出动量
    float ExitStartSpeed = 0.f;
};
