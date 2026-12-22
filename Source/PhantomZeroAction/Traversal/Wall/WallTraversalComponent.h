// 防止头文件在同一次编译中被重复包含
#pragma once
#include "Engine/DataAsset.h"
#include "Abilities/TraversalActionComponent.h"
// 引入虚幻引擎核心基础头文件
#include "CoreMinimal.h"
// 引入 Actor 组件基类 UActorComponent
#include "Components/ActorComponent.h"
// 引入 UHT 自动生成的反射头文件，必须位于最后一条 #include
#include "WallTraversalComponent.generated.h"

// 文件说明：定义翻墙/跑墙攀爬的动作数据结构 FWallMotion 与核心控制组件 UWallTraversalComponent

// 前置声明相关引擎类，降低头文件耦合度
class UAnimSequence;
class UAnimMontage;
class ACharacter;

// 声明为蓝图可用的虚幻反射结构体：单条墙面跨越/攀爬动作轨迹数据结构体
USTRUCT(BlueprintType)
struct FWallMotion
{
    // 展开结构体反射所需的 UHT 样板代码
    GENERATED_BODY()
    // 该墙面跑酷动作对应的源骨骼动画序列（UAnimSequence）资产
    UPROPERTY(EditAnywhere) TObjectPtr<UAnimSequence> Animation;
    // 以 120Hz 固定采样率预烘焙的运动采样数组，每个 FVector 三个分量依次代表：
    // X = 相对墙体正面的前向有符号水平偏移（厘米，墙前为负、越过墙面为正）；
    // Y = 归一化竖直爬升进度（0..1）；
    // Z = 对应的源动画时间（秒）。
    UPROPERTY(EditAnywhere) TArray<FVector> Samples;
    // 手/脚蹬墙发力点（Plant）对应的源动画时间（秒）：在此之前完成水平起跑偏差吸收与朝向对齐，且裁剪助跑时会保留其前 0.14 秒的蹬墙缓冲
    UPROPERTY(EditAnywhere) float PlantTime = 0;
    // 越墙后的提前取消时间点（源动画秒数，负值表示禁用）：在身体越过墙沿且到达此时间后，有移动输入（或 LowRun 动作）可提前交还角色控制权
    UPROPERTY(EditAnywhere) float CancelTime = -1;
    // 奔跑上墙后的停步过渡时间点（源动画秒数，负值表示禁用）：若未提前取消且到达此时间，自动衔接 "RunStop" 刹车停步动画
    UPROPERTY(EditAnywhere) float StopTime = -1;
};

// 墙面跨越/爬墙控制组件：挂载在 ACharacter 上，支持矮墙翻越（Vault）、低台/高台攀登（Low/High）及中高层跑墙上攀（UpMid/UpHigh）
// Height range is [MinHeight, MaxHeight), except the inclusive global ceiling.
USTRUCT(BlueprintType)
struct FWallTraversalRule
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, Category="Geometry") double MinHeight = 0;
    UPROPERTY(EditAnywhere, Category="Geometry") double MaxHeight = 0;
    UPROPERTY(EditAnywhere, Category="Geometry") bool bPlatform = true;
    UPROPERTY(EditAnywhere, Category="Standing") double StandDistance = 0;
    UPROPERTY(EditAnywhere, Category="Standing") FName StandClip;
    UPROPERTY(EditAnywhere, Category="Running") double RunDistance = 0;
    UPROPERTY(EditAnywhere, Category="Running") FName RunClip;
};

UCLASS(BlueprintType)
class PHANTOMZEROACTION_API UWallMotionProfile : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Motion")
    TMap<FName, FWallMotion> Motions;

    UPROPERTY(EditAnywhere, Category="Detection", meta=(TitleProperty="StandClip"))
    TArray<FWallTraversalRule> Rules;
    UPROPERTY(EditAnywhere, Category="Detection", meta=(ClampMin="1"))
    double DepthProbe = 150;
    UPROPERTY(EditAnywhere, Category="Detection", meta=(ClampMin="0", ClampMax="1"))
    double FacingThreshold = 0.7;
    UPROPERTY(EditAnywhere, Category="Alignment")
    FVector2D LiftWindow = FVector2D(0.42, 0.67);
};

UCLASS(ClassGroup = (Traversal), meta = (BlueprintSpawnableComponent))
class PHANTOMZEROACTION_API UWallTraversalComponent : public UTraversalActionComponent
{
    // 展开 UHT 反射与序列化样板代码
    GENERATED_BODY()
    virtual void AbortTraversal() override { Finish(); }
    virtual bool StartTraversal() override;

  public:
    // 构造函数：开启 Tick 能力但默认关闭，仅在执行翻墙/爬墙期间启用
    UWallTraversalComponent();
    // 游戏开始回调：缓存所属角色指针并配置 CharacterMovement -> 本组件 -> Mesh 的 Tick 先后依赖
    virtual void BeginPlay() override;
    // 结束回调：若销毁时仍处于翻墙/爬墙状态，调用 Finish 恢复碰撞和状态
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // 每帧更新：以 120Hz 速率推进采样时钟、同步蒙太奇时间、计算高度拉伸与平滑对齐位姿并处理提前取消/停步过渡
    virtual void TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick) override;
    // 探测角色前方是否面对带有 "TraversalWall" 标签的可交互墙体，输出墙顶前沿 Edge、垂直入墙方向 Direction、墙体 Wall 及匹配动作名 Clip
    bool FindWall(FVector &Edge, FVector &Direction, AActor *&Wall, FName &Clip) const;
    // 尝试执行墙面跨越/攀爬：先调用 FindWall 探测，裁剪已跑完的助跑前段，启动动态蒙太奇并接管移动控制
    bool TryInteract();
    // 返回当前是否正处于墙面跑酷动作激活状态（Action 不为 NAME_None 即表示激活）
    bool Active() const
    {
        return !Action.IsNone();
    }
    // 当前正在执行的墙面动作名称（如 "VaultRun"、"HighStand"、"UpMidRun"、"RunStop" 等），未激活时为 NAME_None
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly) FName Action;
    // 动作名称到 FWallMotion 轨迹配置的映射表，在蓝图或编辑器实例中配置各类翻墙与爬墙数据
    UPROPERTY(EditDefaultsOnly, Category="Traversal|Motion")
    TObjectPtr<UWallMotionProfile> MotionProfile;

#if WITH_EDITORONLY_DATA
    // Used only by Tools/TraversalAssets/Migrate.py when upgrading an old Blueprint.
    UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category="Migration")
    TMap<FName, FWallMotion> Motions;
#endif

    const TMap<FName, FWallMotion>& GetMotions() const
    {
        static const TMap<FName, FWallMotion> Empty;
        return MotionProfile ? MotionProfile->Motions : Empty;
    }

  private:
    // 在 "DefaultSlot" 插槽上播放指定动作 Clip 的暂停式动态蒙太奇，并从源时间 StartTime 切入
    bool Play(FName Clip, float StartTime);
    // 结束当前墙面动作：恢复墙体碰撞、检测防卡墙安全回退、淡出蒙太奇、恢复 MOVE_Falling 并关闭 Tick
    void Finish();
    // 缓存的所属角色（ACharacter）指针
    UPROPERTY() TObjectPtr<ACharacter> Pawn;
    // 当前由本组件手动控制进度的动态动画蒙太奇实例
    UPROPERTY() TObjectPtr<UAnimMontage> Montage;
    // 当前正在翻越或攀爬的目标墙体 Actor 指针（动作期间暂时对其忽略碰撞）
    UPROPERTY() TObjectPtr<AActor> Obstacle;
    // Origin：起始高度投影到墙正面的参考原点；Forward：垂直指向墙体内部的水平单位方向；ApproachLocation：起跳前安全位置（用于意外穿墙打断时回退防卡死）
    FVector Origin, Forward, ApproachLocation;
    // Height：目标总抬升高度差（厘米）；Clock：按 120Hz 计数的浮点采样帧时钟；Offset：起跳瞬间水平距墙误差（将在 PlantTime 前吸收归零）；
    // StartTime：裁剪助跑后的起始源动画秒数；InitialYaw：动作开始时的角色初始偏航角（度）
    float Height = 0, Clock = 0, Offset = 0, StartTime = 0, InitialYaw = 0;
};
