// ============================================================================
// 文件说明：SideWallRunComponent.h
// 功能概述：定义“侧墙跑（Side Wall Run）”穿越组件及其状态枚举、动画轨迹数据
//          结构体与墙面几何描述结构体。
//          角色可在带有 "SideRunWall" 标签的墙体侧面奔跑、在相对的两面侧墙之间
//          腾空切换（Wall Switch），以及主动或到达墙尾时蹬墙跳出（JumpOut）。
// ============================================================================

// 防止同一个头文件在单次编译单元中被重复包含
#pragma once
#include "Engine/DataAsset.h"
#include "Abilities/TraversalActionComponent.h"
// 引入虚幻引擎核心基础类型（FVector、FName、TArray、TMap、FMath 等）
#include "CoreMinimal.h"
// 引入 Actor 组件基类 UActorComponent 的声明
#include "Components/ActorComponent.h"
// 引入由 Unreal Header Tool (UHT) 自动生成的反射代码（必须放在所有 #include 的最后一行）
#include "SideWallRunComponent.generated.h"

// 前向声明：动画序列资源类（仅使用指针时前向声明可加快编译速度）
class UAnimSequence;
// 前向声明：动画蒙太奇类（运行时用于动态播放并手动逐帧驱动动画进度）
class UAnimMontage;
// 前向声明：角色基类 ACharacter（本组件挂载并控制的目标角色）
class ACharacter;

// 侧墙跑有限状态机（FSM）的当前状态枚举，暴露给蓝图读取（BlueprintType）
UENUM(BlueprintType)
enum class ESideWallRunState : uint8
{
    // 空闲状态：未在进行侧墙跑，正常由角色移动组件接管
    Idle,
    // 墙面奔跑状态：角色正沿当前侧墙表面高速奔跑
    Running,
    // 墙面切换状态：角色正从当前侧墙腾空跃向对侧另一面侧墙
    Switching,
    // 蹬墙跳出状态：角色从侧墙向外跳出并过渡到目标落地点/落地缓冲
    JumpOut
};

// 单段侧墙跑动作的离线采样轨迹数据，可在编辑器与蓝图中配置
USTRUCT(BlueprintType)
struct FSideRunMotion
{
    // 虚幻反射系统必需宏，自动生成结构体反射与序列化支持
    GENERATED_BODY()
    // 该动作对应的源动画序列资源（TObjectPtr 为 UE5 推荐的垃圾回收安全指针包装）
    UPROPERTY(EditAnywhere) TObjectPtr<UAnimSequence> Animation;
    // 以 120 Hz 采样、并已积分 PBZ Cubic Rate（变速曲线）后的根骨骼轨迹采样数组：
    //   X = 沿墙面前进方向的累计位移（单位：厘米 cm）
    //   Y = 垂直墙面向外偏移的距离（单位：cm；在墙面切换动作中表示带符号的横向位移）
    //   Z = 相对起跑地面基准高度的竖直偏移（单位：cm）
    //   W = 对应的源动画播放时间点（单位：秒 s）
    UPROPERTY(EditAnywhere) TArray<FVector4> Samples;
    // 角色双脚正式贴合到墙面的源动画时间点（秒），到达此时刻后才允许切墙或蹬墙跳出
    UPROPERTY(EditAnywhere) float WallAttachTime = 0.f;
    // 角色应脱离当前墙面的源动画时间点（秒），到达此时刻将自动触发 JumpOut
    UPROPERTY(EditAnywhere) float WallDetachTime = 0.f;
    // 跳出动作中角色双脚触地的源动画时间点（秒）；小于 0 表示未显式配置（使用代码默认值）
    UPROPERTY(EditAnywhere) float TouchdownTime = -1.f;
    // 落地后允许玩家通过移动输入提前打断收尾动作的源动画时间点（秒）；小于 0 表示不可提前打断
    UPROPERTY(EditAnywhere) float CancelTime = -1.f;
};

// 运行时临时解析出的单面可奔跑侧墙的几何信息（非 USTRUCT，仅 C++ 内部计算使用）
struct FSideRunWallInfo
{
    // 指向场景中对应墙体的 Actor 指针
    AActor *Actor = nullptr;
    // 奔跑墙面的起始原点：XY 位于可跑墙面的近端边界表面上，Z 为墙体底边高度 MinZ
    FVector FaceOrigin = FVector::ZeroVector;
    // 沿墙面水平前进方向的单位 2D 切向量（已与参考朝向对齐）
    FVector RunDir = FVector::ForwardVector;
    // 垂直墙面指向角色所在一侧的单位 2D 外法线向量
    FVector WallNormal = FVector::RightVector;
    // 墙体沿奔跑方向的总长度（单位：cm）
    double Length = 0.0;
    // 墙体在世界空间中的最低高度 Z（单位：cm）
    double MinZ = 0.0;
    // 墙体在世界空间中的最高高度 Z（单位：cm）
    double MaxZ = 0.0;
    // 墙体位于奔跑者哪一侧：-1 表示墙在角色左侧，+1 表示墙在角色右侧，0 表示未确定
    int32 Side = 0;
};

// 侧墙跑组件类：归类于 Traversal 分组，并允许在蓝图编辑器中直接添加到 Actor 上
UCLASS(BlueprintType)
class PHANTOMZEROACTION_API USideWallRunMotionProfile : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Motion")
    TMap<FName, FSideRunMotion> Motions;
};

UCLASS(ClassGroup = (Traversal), meta = (BlueprintSpawnableComponent))
class PHANTOMZEROACTION_API USideWallRunComponent : public UTraversalActionComponent
{
    // 虚幻反射系统必需宏，生成类的默认构造支持、反射元数据与父类型别名 Super
    GENERATED_BODY()
    virtual void AbortTraversal() override { Finish(); }
    virtual bool StartTraversal() override;

  public:
    // 构造函数：配置组件默认 Tick 属性（默认关闭 Tick，仅在动作激活期间开启）
    USideWallRunComponent();
    // 生命周期回调：游戏开始时缓存角色指针并建立与移动组件、骨骼网格体的 Tick 先后依赖
    virtual void BeginPlay() override;
    // 生命周期回调：组件销毁或关卡结束时确保安全退出侧墙跑状态并恢复碰撞与移动
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // 每帧更新回调：在激活期间推进 120Hz 采样时钟、同步动画进度并驱动角色空间位置与朝向
    virtual void TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick) override;

    // 查询当前是否存在可交互的侧墙跑入口或切墙目标，若存在则输出 UI 提示锚点的世界坐标
    bool FindPrompt(FVector &OutAnchor) const;
    // 尝试响应交互按键：空闲时尝试上墙起跑，奔跑中则尝试跃向对侧墙面
    bool TryInteract();
    // 尝试主动触发蹬墙跳出（仅在奔跑状态且已进入上墙有效窗口后成功）
    bool TryJumpOut();
    // 判断当前侧墙跑组件是否处于激活状态（非 Idle 即视为正在接管角色运动）
    bool Active() const
    {
        return State != ESideWallRunState::Idle;
    }

    // 当前侧墙跑状态（仅在实例运行期可见、蓝图只读）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly) ESideWallRunState State = ESideWallRunState::Idle;
    // 当前正在播放的动作片段键名（例如 EntryRunL、SwitchLToR、JumpOutR 等）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly) FName Action;
    // 当前所跑墙体位于角色哪一侧：-1 = 左侧墙，+1 = 右侧墙，0 = 无
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly) int32 WallSide = 0;
    // 动作名称到采样轨迹数据（FSideRunMotion）的映射表，在编辑器中配置各方向进墙/切墙/跳出数据
    UPROPERTY(EditDefaultsOnly, Category="Traversal|Motion")
    TObjectPtr<USideWallRunMotionProfile> MotionProfile;

#if WITH_EDITORONLY_DATA
    // Used only by Tools/TraversalAssets/Migrate.py when upgrading an old Blueprint.
    UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category="Migration")
    TMap<FName, FSideRunMotion> Motions;
#endif

    const TMap<FName, FSideRunMotion>& GetMotions() const
    {
        static const TMap<FName, FSideRunMotion> Empty;
        return MotionProfile ? MotionProfile->Motions : Empty;
    }

  private:
    // 从墙体 Actor 的静态网格体包围盒解析出局部坐标系下的墙面描述信息（长度、法线、切向、左右侧等）
    bool DescribeWall(AActor *WallActor, const FVector &RefPos, const FVector &RefForward, FSideRunWallInfo &Out) const;
    // 在地面状态下搜索最合适的入墙目标墙体，输出墙面信息、对应起跑片段名与交互提示位置
    bool FindEntryWall(FSideRunWallInfo &OutWall, FName &OutClip, FVector &OutPrompt) const;
    // 在墙面奔跑状态下搜索对侧可切换的墙体，输出目标墙面、目标挂墙纵向距离与提示位置
    bool FindSwitchWall(FSideRunWallInfo &OutWall, double &OutLatchAlong, FVector &OutPrompt) const;
    // 将指定动作键名对应的动画序列以动态蒙太奇形式播放，并将自动播放速率设为 0 交由 Tick 手动逐帧驱动
    bool PlayClip(FName Clip, float SourceStartTime, float BlendIn = 0.09f);
    // 在轨迹采样数组中查找首个源动画时间 W >= SourceTime 的采样索引
    int32 FindSampleIndexByTime(const FSideRunMotion &Track, float SourceTime) const;
    // 进入并初始化在指定墙面上沿轨道奔跑的状态（记录对齐误差、忽略墙体碰撞、设置初始时钟）
    void StartRunningOnWall(const FSideRunWallInfo &Wall, FName Clip, int32 StartSample, float BlendIn,
                            double StartOutward, double StartRelZ);
    // 启动从当前墙面腾空切换至对侧目标墙面的过渡动画与运动插值参数
    void StartSwitch(const FSideRunWallInfo &NextWall, double LatchAlong);
    // 启动蹬墙跳出动作，并通过网格射线探测前方最优落脚平台位置
    void StartJumpOut();
    // 结束侧墙跑：恢复被忽略的墙体碰撞、停止蒙太奇、恢复角色移动模式并关闭组件 Tick
    void Finish();
    // 设置或取消角色胶囊体在移动扫掠时对指定墙体 Actor 的碰撞忽略
    void SetIgnoredWall(AActor *Wall, bool bIgnore);

    // 所属角色缓存指针（UPROPERTY 确保受 UE 垃圾回收系统跟踪，避免悬空指针）
    UPROPERTY() TObjectPtr<ACharacter> Pawn;
    // 当前正在播放的动态动画蒙太奇实例指针
    UPROPERTY() TObjectPtr<UAnimMontage> Montage;
    // 当前所跑墙体 Actor 的强引用缓存（防止墙体在运行中被销毁导致野指针）
    UPROPERTY() TObjectPtr<AActor> CurrentWallActor;
    // 槽位 A：当前已设置忽略碰撞的墙体 Actor（通常为当前正在跑的墙）
    UPROPERTY() TObjectPtr<AActor> IgnoredWallA;
    // 槽位 B：第二个已设置忽略碰撞的墙体 Actor（通常为切墙时的目标墙）
    UPROPERTY() TObjectPtr<AActor> IgnoredWallB;

    // 当前正在奔跑或刚跳离的墙面几何信息
    FSideRunWallInfo CurrentWall;
    // 切墙过程中准备接手奔跑的目标对侧墙面几何信息
    FSideRunWallInfo PendingWall;

    // 当前在 120 Hz 采样数组中的浮点采样索引时钟（每秒递增 120.0）
    float Clock = 0.f;
    // 当前播放片段起始时刻对应的源动画时间（秒），用于计算平滑对齐进度
    float StartTime = 0.f;
    // 上墙时将角色横向距离、高度与朝向平滑对齐到理想墙面轨道所需的时长（秒）
    float AlignDuration = 0.15f;
    // 进入当前阶段（奔跑或切墙或跳出）瞬间角色的初始偏航角 Yaw（度）
    float InitialYaw = 0.f;

    // ---- 墙面奔跑阶段（Running）坐标系参数 ----
    // 起跑瞬间角色脚底的世界高度 Z，用作整个侧墙跑及切墙过程的高度基准面
    double BaseFloorZ = 0.0;
    // 轨迹样本 X=0 在当前墙面 RunDir 方向上的起始投影偏移量（cm）
    double OriginAlong = 0.0;
    // 起跑时角色实际离墙距离与首帧样本 Y 之间的初始偏差（会在 AlignDuration 内平滑消除）
    double EntryOutwardOffset = 0.0;
    // 起跑时角色实际相对高度与首帧样本 Z 之间的初始偏差（会在 AlignDuration 内平滑消除）
    double EntryHeightOffset = 0.0;

    // ---- 墙面切换阶段（Switching）插值参数 ----
    // 开始切墙瞬间角色的世界坐标
    FVector SwitchStartPos = FVector::ZeroVector;
    // 切墙结束时角色在对侧墙面上的目标世界坐标
    FVector SwitchTargetPos = FVector::ZeroVector;
    // 预定的对侧墙面落点沿目标墙 RunDir 方向的距离（cm）
    double PendingLatchAlong = 0.0;

    // ---- 蹬墙跳出阶段（JumpOut）落点参数 ----
    // 开始蹬墙跳出瞬间角色的世界坐标
    FVector JumpStartPos = FVector::ZeroVector;
    // 射线探测（或默认回退）得到的落地瞬间角色胶囊体中心世界坐标
    FVector JumpTouchdownPos = FVector::ZeroVector;
    // 是否成功通过射线探测找到了真实的落地平台表面
    bool bHasLandingTarget = false;
};
