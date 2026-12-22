// 防止头文件在同一次编译中被重复包含
#pragma once
#include "Abilities/TraversalActionComponent.h"
// 引入虚幻引擎核心基础头文件
#include "CoreMinimal.h"
// 引入 Actor 组件基类 UActorComponent，用于将梅花桩跑酷逻辑挂载到角色身上
#include "Components/ActorComponent.h"
// 引入 UHT 自动生成的反射头文件，必须放在所有 #include 的最后一行
#include "PlumPoleTraversalComponent.generated.h"

// 文件说明：定义梅花桩跑酷状态枚举 EPlumPoleState 与核心控制组件 UPlumPoleTraversalComponent

// 前置声明相关引擎类与项目类，加快头文件编译速度并避免循环引用
class ACharacter;
class APlumPoleActor;
class UAnimSequence;
class UAnimMontage;
class USkeletalMeshComponent;
class UPlumPoleMotionProfile;
struct FPlumPoleMotionTrack;
// 梅花桩跑酷状态机枚举（暴露给蓝图使用，底层采用 uint8 节省内存）
UENUM(BlueprintType)
enum class EPlumPoleState : uint8
{
    // 地面常态：未处于梅花桩系统中
    Grounded,
    // 上桩起跳：从地面跃向第一根梅花桩
    Entry,
    // 桩顶驻留：在梅花桩顶部保持单脚平衡待机（Idle_L 或 Idle_R）
    Perched,
    // 近距离跳桩：在近距范围内向相邻梅花桩进行短跳（Jump_L / Jump_R）
    NearJump,
    // 远距离翻跃：在远距范围或按住冲刺时向目标梅花桩进行翻滚冲刺跳（Dash）
    FarFlip,
    // 平台退出：跳向标记为退出平台（bExitPlatform）的目标桩，到达后恢复地面移动
    PlatformExit,
    // 主动下桩：从梅花桩跳回普通可行走地面（JumpOff）
    Dismount,
    // 桩顶攻击：持有舞狮狮头时在桩顶发动的攻击动作（Attack_L / Attack_R）
    Attack,
    // 桩顶受击：站在梅花桩上受到打击时的硬直受击动作（Hit_L / Hit_R）
    Hit,
    // 跳出攻击：未持狮头时从梅花桩向地面发起的跳下攻击动作（JumpOutAttack）
    JumpOutAttack
};

// 梅花桩跑酷控制组件：挂载在 ACharacter 上，负责选桩、状态切换、轨迹采样驱动角色位姿与动态蒙太奇同步
// ClassGroup=(Traversal) 用于在编辑器添加组件菜单中归类，BlueprintSpawnableComponent 允许在蓝图中添加该组件
UCLASS(ClassGroup = (Traversal), meta = (BlueprintSpawnableComponent))
class PHANTOMZEROACTION_API UPlumPoleTraversalComponent : public UTraversalActionComponent
{
    // 展开 UHT 反射与序列化样板代码
    GENERATED_BODY()
    virtual void AbortTraversal() override { ReleaseToGround(); }

  public:
    // 构造函数：开启 Tick 能力但默认关闭 Tick，进入梅花桩后按需开启以节省性能
    UPlumPoleTraversalComponent();
    // 生命周期开始回调：缓存所属角色指针，并设置与移动组件、骨骼网格体的 Tick 先后依赖顺序
    virtual void BeginPlay() override;
    // 生命周期结束回调：释放当前预约占用的梅花桩标记，防止悬空占用
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // 每帧更新函数：按当前轨道采样点推进动画进度、更新狮头握持、计算角色飞行位姿并处理连段缓冲与落地切换
    virtual void TickComponent(float DeltaTime, ELevelTick TickType,
                               FActorComponentTickFunction *TickFunction) override;

    // 尝试朝指定世界方向跳上或跳往下一根梅花桩；bFar 为 true 时优先触发远距翻跃/冲刺，返回是否成功起跳
    UFUNCTION(BlueprintCallable, Category = "Pole") bool TryTraverse(FVector Direction, bool bFar);
    // 尝试朝指定方向从当前梅花桩跳下到普通地面，返回是否成功触发下桩
    UFUNCTION(BlueprintCallable, Category = "Pole") bool TryDismount(FVector Direction);
    // 尝试在桩顶发动舞狮狮头攻击，返回是否成功触发（未到窗口时可能会写入攻击预缓冲）
    UFUNCTION(BlueprintCallable, Category = "Pole") bool TryPoleAttack();
    // 尝试触发桩顶受击动作，返回是否成功进入受击状态
    UFUNCTION(BlueprintCallable, Category = "Pole") bool TryPoleHit();
    // 尝试朝指定方向发动跳出攻击（落地到地面），仅在未持狮头时允许，返回是否成功触发
    UFUNCTION(BlueprintCallable, Category = "Pole") bool TryJumpOutAttack(FVector Direction);
    // 桩上保护标记：为 true 时禁止主动下桩（Dismount）和跳出攻击（JumpOutAttack），避免误跳出战斗区域
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pole") bool bPoleProtected = false;
    // 开启或关闭角色的舞狮狮头道具（动态创建或销毁挂在 hand_r 上的骨骼网格组件，并无缝切换当前待机轨道）
    UFUNCTION(BlueprintCallable, Category = "Pole") void SetLionHeadEnabled(bool bEnabled);
    // 当前是否处于持有舞狮狮头状态（实例运行时只读）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Pole") bool bHasLionHead = false;
    // 动态创建并挂载在右手上的狮头骨骼网格组件指针（Transient 表示无需序列化存盘）
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Pole") TObjectPtr<USkeletalMeshComponent> LionHead;
    // 当前梅花桩状态机所处的状态，默认为 Grounded（地面常态）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Pole")
    EPlumPoleState State = EPlumPoleState::Grounded;
    // 当前所在或正在飞往的目标梅花桩 Actor 指针
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Pole") TObjectPtr<APlumPoleActor> TargetPole;
    // 支撑脚标志：true 表示当前/落地后为左脚支撑（对应 _L 动作与 Idle_L），false 表示右脚支撑（_R）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Pole") bool bLeftSupport = true;
    // 近距离跳桩搜索半径（单位：厘米），仅在蓝图类默认值中配置，最小值为 1
    UPROPERTY(EditDefaultsOnly, Category = "Selection", meta = (ClampMin = "1")) float NearRange = 350.f;
    // 远距离翻跃/上桩搜索半径（单位：厘米），仅在蓝图类默认值中配置，最小值为 1
    UPROPERTY(EditDefaultsOnly, Category = "Selection", meta = (ClampMin = "1")) float FarRange = 500.f;
    // 选桩扇形视锥总张角（单位：度，范围 0~360），目标桩方向需落在输入方向左右各半角之内
    UPROPERTY(EditDefaultsOnly, Category = "Selection", meta = (ClampMin = "0", ClampMax = "360"))
    float ConeDegrees = 90.f;
    // 指向梅花桩动作配置数据资产（包含所有动作轨道、狮头模型和握持变换）
    UPROPERTY(EditDefaultsOnly, Category = "Animation") TObjectPtr<UPlumPoleMotionProfile> MotionProfile;
    // 当前正在播放的动作时间轴名称（例如 "Dash"、"Jump_L"、"Idle_R" 等）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Animation") FName Timeline;

  private:
    // 缓存的所属角色（ACharacter）指针，在 BeginPlay 中获取
    UPROPERTY() TObjectPtr<ACharacter> Character;
    // 当前正在由本组件手动控制进度的动态动画蒙太奇实例（Transient 不存盘）
    UPROPERTY(Transient) TObjectPtr<UAnimMontage> Montage;
    // 本次飞行起跳离开的原梅花桩指针（用于在准备阶段打断时回到原桩出发，以及飞行期间暂时忽略碰撞）
    UPROPERTY(Transient) TObjectPtr<APlumPoleActor> DeparturePole;
    // 在指定方向、最大距离与扇形张角内筛选最近的合法梅花桩，ExcludedPole 会被排除在外
    APlumPoleActor *SelectPole(FVector Direction, float Range, const APlumPoleActor *ExcludedPole) const;
    // 启动一次飞行类状态（上桩、近跳、远翻、退出平台、下桩、跳出攻击），设置起终点、朝向、碰撞忽略与时间轴
    bool BeginFlight(EPlumPoleState Next, FName TrackName, APlumPoleActor *Pole, FVector End, APlumPoleActor *From);
    // 判断当前动作时间轴是否已到达可移动/可取消/可连段的时间点
    bool CanMoveFromTimeline() const;
    // 检测落地方向的可行走地面，并启动下桩或跳出攻击飞行轨迹
    bool StartGroundExit(FVector Direction, EPlumPoleState Next, FName Name);
    // 在桩顶启动原地动作（攻击或受击），处理准备期回退原桩并切换到指定动作轨道
    bool StartStandingAction(EPlumPoleState Action, FName Name);
    // 根据轨道名查找动作数据：持有狮头时优先从 LionHeadTracks 查找，否则回退到普通 Tracks
    const FPlumPoleMotionTrack *FindTrack(FName Name) const;
    // 获取当前正在播放的活动轨道引用（根据 bUsingLionHeadTrack 决定查哪张表）
    const FPlumPoleMotionTrack &ActiveTrack() const;
    // 标记当前正在播放的轨道是否来自 LionHeadTracks，保证中途开关狮头时 ActiveTrack() 仍能命中原表
    bool bUsingLionHeadTrack = false;
    // 启动指定名称的动作时间轴并创建暂停播放的动态蒙太奇；StartAt > 0 时会跳至对应源时间相位起播
    void StartTimeline(FName TrackName, float StartAt = -1.f);
    // 根据当前采样索引 Lower 与插值小数 Fraction，对狮头相对右手的变换做线性混合并应用
    void UpdateLionHeadGrip(const FPlumPoleMotionTrack &Track, int32 Lower, double Fraction);
    // 更新梅花桩占用预约：先释放旧 ReservedPole 的 bOccupied，再将新 Pole 设为已占用
    void ReservePole(APlumPoleActor *Pole);
    // 当前由本组件预约占用的梅花桩指针（用于退出或换桩时归还占用权）
    UPROPERTY(Transient) TObjectPtr<APlumPoleActor> ReservedPole;
    // 恢复角色胶囊体对 DeparturePole 与 TargetPole 的碰撞检测
    void RestorePoleCollision();
    // 结束梅花桩状态：恢复碰撞与地面移动模式、停止蒙太奇、释放桩占用、重置狮头握持并关闭 Tick
    void ReleaseToGround();
    // StartPoint：本次飞行起始世界坐标；EndPoint：本次飞行目标世界坐标；BufferedHeading：预缓冲的远跳方向
    FVector StartPoint, EndPoint, BufferedHeading;
    // StartRotation：飞行起始四元数朝向；EndRotation：飞行目标四元数朝向
    FQuat StartRotation, EndRotation;
    // Elapsed：当前轨道已播放的游戏秒数；SourceTime：当前采样点对应的源动画时间（秒）
    float Elapsed = 0, SourceTime = 0;
    // 是否缓存了一次远距冲刺跳输入，将在到达 ComboTime 时自动消费执行
    bool bBufferedDash = false;
    // 是否缓存了一次桩顶攻击输入，将在到达 ComboTime 时优先自动消费执行
    bool bBufferedAttack = false;
};
