// ============================================================================
// DownSlideComponent.h
// 功能概述：
//   实现《影之刃零》(Phantom Blade Zero, PBZ) 风格的“峭壁/陡坡插刃速降（DownSlide）”角色移动组件。
//   支持两种入场触发模式：
//     1. CliffEdge（悬崖顶缘入场）：站在崖顶面向深谷起跳，翻越崖唇并在空中平滑旋转 180° 转为面朝岩壁插刃。
//     2. OppositeWall（对面平台入场）：站在对岸高台面向岩壁起跳，保留完整 360° 空中回旋跨越沟壑直接插壁。
//   整体状态机流转：
//     Idle（空闲） -> Entering（助跑/飞跃/入刃） -> TwoHands（双手插壁滑降）
//     -> Switching（双手切单手过渡） -> OneHand（单手插壁滑降） -> Landing（蹬壁落地/高空跳出） -> Idle
//   动画与位移驱动原理：
//     使用 120Hz 预烘焙采样轨道（FDownSlideMotion / FDownSlideSample）记录根骨骼位移、偏航角及变速后的源动画时间，
//     在运行时通过动态蒙太奇冻结自动播放并每帧手动同步时间，同时按岩壁几何坐标系精准约束角色贴壁间距与坡度倾角，
//     并同步驱动右手匕首模型与岩壁摩擦火星拖尾的实时渲染。
// ============================================================================

// 头文件防重复包含指令，保证在同一编译单元内本头文件仅被解析一次
#pragma once
// 引入 UE 核心精简基础库（提供 FVector、FRotator、FName、TArray、TMap、FMath 等基础类型与数学函数）
#include "CoreMinimal.h"
// 引入 Actor 组件基类 UActorComponent，使本组件可挂载到角色 Actor 上运行
#include "Components/ActorComponent.h"
// 引入由 Unreal Header Tool (UHT) 自动生成的反射代码头文件（必须固定放在所有 #include 的最后一行）
#include "DownSlideComponent.generated.h"

// 前向声明：仅声明外部类名称，避免在头文件中引入完整头文件，降低编译耦合与编译耗时
class ACharacter;           // 角色类，作为本组件的拥有者 Pawn
class UAnimMontage;         // 动画蒙太奇类，用于在运行时以动态蒙太奇方式精准控制动画播放进度
class UAnimSequence;        // 骨骼动画序列资产类，作为各速降阶段轨道的源动画
class UMaterialInterface;   // 材质基类接口，用于配置匕首刀刃、刀柄与火星拖尾材质
class UStaticMeshComponent; // 静态网格体组件类，用于运行时动态拼接匕首部件与火星拖尾模型

// 速降动作状态机枚举（BlueprintType 允许蓝图将其作为变量与节点引脚类型使用，底层占 1 字节 uint8）
UENUM(BlueprintType)
enum class EDownSlideState : uint8
{
    Idle,      // 空闲状态：未在执行峭壁速降，组件 Tick 处于关闭状态
    Entering,  // 入场阶段：包含向边缘迈步对齐、空中 SkewWarp 飞跃上墙、以及短刃切入岩壁三段动作
    TwoHands,  // 双手滑降阶段：双手紧握匕首插入岩壁高速循环下滑（高峭壁的初始主滑降段）
    Switching, // 切换过渡阶段：接近底部前从双手握刃过渡到单手握刃的一次性衔接动画
    OneHand,   // 单手滑降阶段：单手插刃贴壁循环滑降（即将落地前的收尾滑降段）
    Landing    // 落地/脱壁阶段：抵达底部蹬墙翻转落地，或中途主动跳出时高空蹬离进入自由落体
};

// 速降入场模式枚举，区分角色起跳时与目标峭壁的相对位置关系
UENUM(BlueprintType)
enum class EDownSlideEntryMode : uint8
{
    CliffEdge,   // 悬崖顶缘模式：角色站在峭壁顶部边缘面向悬崖外侧，起跳翻出崖唇并空中转身 180° 贴壁
    OppositeWall // 对面平台模式：角色站在对岸高台隔沟面向峭壁，保留原版 360° 空中回旋大跳跨沟直接插壁
};

// 单个预烘焙运动采样点（对应 120Hz 采样频率下的 1 帧运动数据）
USTRUCT(BlueprintType)
struct FDownSlideSample
{
    // UE 结构体反射代码生成宏
    GENERATED_BODY()
    // 根骨骼（Root）在 UE5 Manny 动画局部空间中的位移（单位：厘米；+X 向左，+Y 向前指向岩壁内部，+Z 向上）
    UPROPERTY(EditAnywhere) FVector Root = FVector::ZeroVector;
    // 未折叠的连续根骨骼偏航角（单位：度；正常滑降期间为 0°，在 Land 蹬壁落地过程中从 0° 旋转至 -180° 背离岩壁）
    UPROPERTY(EditAnywhere) float Yaw = 0.f;
    // 积分原版 PBZ 三次方速率曲线（Cubic Rate）后对应的源 AnimSequence 动画播放时间（单位：秒）
    UPROPERTY(EditAnywhere) float SourceTime = 0.f;
};

// 单段速降动作（如 Start / TwoHands / Switch / OneHand / Land）的完整预烘焙轨道配置
USTRUCT(BlueprintType)
struct FDownSlideMotion
{
    // UE 结构体反射代码生成宏
    GENERATED_BODY()
    // 该阶段实际播放的源骨骼动画序列资产（TObjectPtr 为 UE5 推荐的 UObject 包装指针）
    UPROPERTY(EditAnywhere) TObjectPtr<UAnimSequence> Animation;
    // 按 120Hz 预烘焙的采样点数组，已融合原版 PBZ 变速曲线与 Montage 片段时间缩放
    UPROPERTY(EditAnywhere) TArray<FDownSlideSample> Samples;
    // 入场动画中开始执行 SkewWarp 空中飞跃的时间点（秒）；此前为向崖边/台边迈步阶段
    UPROPERTY(EditAnywhere) float WarpStartTime = 0.379f;
    // 入场动画中结束空中飞跃、身体贴壁开始插刃的时间点（秒）
    UPROPERTY(EditAnywhere) float WarpEndTime = 0.984f;
    // 落地动画（Land）中双脚接触地面的时刻（秒），用于计算蹬壁外推距离与落地空间对齐
    UPROPERTY(EditAnywhere) float TouchdownTime = 0.93f;
    // 落地动画中允许玩家推移动输入提前打断落地后摇、恢复自由移动的时间点（秒）
    UPROPERTY(EditAnywhere) float CancelTime = 1.105f;
};

// 运行时从场景岩壁静态网格解析出的滑降面几何描述（纯 C++ 内部结构体，无需 UE 反射）
struct FDownSlideSurface
{
    AActor *Actor = nullptr;                        // 目标峭壁对应的场景 Actor 指针（须带有 "DownSlideWall" 标签）
    FVector TopFaceCenter = FVector::ZeroVector;    // 滑降外表面顶部边缘（崖唇）中心点的世界坐标
    FVector BottomFaceCenter = FVector::ZeroVector; // 滑降外表面底部边缘（崖底）中心点的世界坐标
    FVector SurfaceNormal = FVector::ForwardVector; // 垂直于滑降面的单位外法线向量（指向岩壁外侧/朝向天空一侧）
    FVector HorizNormal = FVector::ForwardVector;   // 将外法线投影到水平 XY 平面并归一化得到的 2D 水平外法线（远离峭壁）
    FVector UpAxis = FVector::UpVector;             // 沿滑降斜面笔直指向斜上方的单位方向向量
    FVector DownDir = -FVector::UpVector;           // 沿滑降斜面笔直指向斜下方的单位方向向量（等于 -UpAxis）
    FVector LatAxis = FVector::RightVector;         // 沿峭壁横向宽度方向的水平单位切线向量（与 UpAxis 和 SurfaceNormal 正交）
    double HalfWidth = 0.0;                         // 峭壁滑降面的横向半宽（单位：厘米，总宽的一半）
    double SlopeLength = 0.0;                       // 峭壁滑降面从顶缘到底缘的沿斜面总长度（单位：厘米）
    double SlopeAngleDeg = 0.0;                     // 斜面相对纯竖直面（90°）的倾斜角（度；0° 为纯垂直绝壁，>0° 为陡坡，如 12° 表示 78° 坡面）
};

// 峭壁/陡坡插刃速降组件：归类于 Traversal 分组，支持在蓝图编辑器中直接添加到角色上
UCLASS(ClassGroup = (Traversal), meta = (BlueprintSpawnableComponent))
class PHANTOMZEROACTION_API UDownSlideComponent : public UActorComponent
{
    // UE 类反射代码生成宏
    GENERATED_BODY()
  public:
    // 构造函数：开启 Tick 能力但默认关闭 Tick，仅在触发速降时启用以节省空闲性能开销
    UDownSlideComponent();
    // 生命周期回调：游戏开始时缓存角色引用、设置 Tick 依赖顺序并预创建匕首与火星视觉组件
    virtual void BeginPlay() override;
    // 生命周期回调：组件结束/销毁时安全退出速降状态并销毁所有动态创建的静态网格视觉组件
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // 每帧更新回调：仅在速降激活时执行，按当前状态机阶段驱动动画采样、空间位移、姿态旋转及火星特效
    virtual void TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick) override;

    // 查询当前附近是否存在可触发速降的峭壁，若存在则返回 true 并通过 OutAnchor 输出交互提示 UI 的世界坐标
    bool FindPrompt(FVector &OutAnchor) const;
    // 尝试触发峭壁速降（通常由遍历协调器在玩家按下交互键时调用），成功进入 Entering 状态返回 true
    bool TryInteract();
    // 尝试在贴壁滑降途中（TwoHands/Switching/OneHand）主动蹬墙跳出，提前进入 Landing 脱壁阶段
    bool TryJumpOut();
    // 查询当前组件是否正处于速降激活状态（只要不是 Idle 即视为激活）
    bool Active() const { return State != EDownSlideState::Idle; }

    // 当前速降状态机的实时状态（仅在运行时实例详情面板可见，蓝图只读）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "DownSlide")
    EDownSlideState State = EDownSlideState::Idle;

    // 当前正在播放的动作轨道名称（对应 Motions 映射表的 Key，如 "Start"、"TwoHands"、"Switch"、"OneHand"、"Land"）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "DownSlide")
    FName Action;

    // 各阶段动作名到预烘焙轨道数据（FDownSlideMotion）的映射表，可在蓝图/编辑器中配置
    UPROPERTY(EditAnywhere, Category = "DownSlide")
    TMap<FName, FDownSlideMotion> Motions;

    // 底部单手滑降阶段预留的沿斜面滑行长度（厘米），对齐原版 PBZ GA_SpecialMove_DownSliding 的 OneHandLength = 500 cm
    UPROPERTY(EditAnywhere, Category = "DownSlide")
    float OneHandLength = 500.f;

    // 角色根骨骼与岩壁外表面沿法线方向的贴壁保持间距（厘米）；针对 UE5 Manny 骨架实测为 45 cm，保证双脚脚掌（ball_l/r 约 +44.5~+45.0 cm）与刀刃恰好贴合岩壁而不穿模
    UPROPERTY(EditAnywhere, Category = "DownSlide")
    float WallStandOff = 45.f;

    // 空中飞跃结束贴壁时距离崖顶的最小斜向深度（厘米）；因为高举的右手 hand_r 位于根骨骼上方约 +195 cm，下移 235 cm 可保证短刃稳稳扎入崖唇以下的实体岩石中
    UPROPERTY(EditAnywhere, Category = "DownSlide")
    float StartWarpDrop = 235.f;

    // 入场末段（Segment C）短刃切入岩壁并借势下划缓冲的额外斜向滑落距离（厘米）
    UPROPERTY(EditAnywhere, Category = "DownSlide")
    float StartBiteDrop = 60.f;

    // 匕首刀刃视觉材质（默认由关卡构建脚本 BuildDownSlideCourse.py 自动配置）
    UPROPERTY(EditAnywhere, Category = "DownSlide|Visual")
    TObjectPtr<UMaterialInterface> BladeMaterial;

    // 匕首刀柄与护手视觉材质（若为空则自动回退使用 BladeMaterial）
    UPROPERTY(EditAnywhere, Category = "DownSlide|Visual")
    TObjectPtr<UMaterialInterface> HiltMaterial;

    // 刀刃刮擦岩石所迸发火星拖尾的自发光视觉材质
    UPROPERTY(EditAnywhere, Category = "DownSlide|Visual")
    TObjectPtr<UMaterialInterface> SparkMaterial;

    // 计算任意世界坐标点到当前激活滑降平面的有符号垂直距离（厘米；正值在岩壁外侧，负值在岩壁内部），供测试诊断与火星投影使用
    double SignedDistanceToActiveSurface(const FVector &WorldPoint) const;

  private:
    // 解析单个带 "DownSlideWall" 标签的静态网格 Actor，根据局部包围盒与参考位置/朝向提取标准化的滑降面几何信息
    bool DescribeSurface(AActor *WallActor, const FVector &RefPos, const FVector &RefForward,
                         FDownSlideSurface &Out) const;
    // 遍历场景内全部可滑岩壁，结合距离与面朝夹角评分选出最优目标，并判定入场模式、安全横向坐标与提示点位置
    bool FindSurface(FDownSlideSurface &OutSurf, EDownSlideEntryMode &OutMode, double &OutLat,
                     FVector &OutPrompt) const;
    // 从 Motions 查找并启动指定动作的动态蒙太奇（自动播放速率置 0，后续每帧由采样时钟精确同步播放位置）
    bool PlayClip(FName Clip, float BlendIn, bool bLoop = false);
    // 根据 120Hz 浮点时钟 SampleClock 在轨道采样数组中执行线性插值，返回平滑的根位移、偏航角与动画源时间
    FDownSlideSample SampleTrack(const FDownSlideMotion &Track, float SampleClock) const;
    // 在轨道采样数组中线性查找第一个 SourceTime >= 指定目标时间的采样索引
    int32 FindSampleIndexByTime(const FDownSlideMotion &Track, float SourceTime) const;
    // 从目标岩壁底缘沿外推贴壁线竖直向下做射线检测，探明真实着陆地面高度并换算为沿斜面的总滑行长度 S
    double ProbeSlopeGroundS(const FDownSlideSurface &Surf, double Lat) const;
    // 进入双手滑降阶段（若剩余斜长较短则自动按高度阈值跳过双手/切换，直接衔接单手滑降或落地）
    void BeginTwoHands();
    // 进入双手切单手的过渡动画阶段（若未配置 Switch 轨道或播放失败则直接转入单手阶段）
    void BeginSwitch();
    // 进入单手贴壁滑降循环阶段（播放失败则转入落地阶段）
    void BeginOneHand();
    // 进入蹬壁落地阶段；bFromJumpOut 为 true 表示由玩家滑降途中主动按跳跃触发的脱壁跳出
    void BeginLanding(bool bFromJumpOut);
    // 结束整个速降流程：恢复碰撞、隐藏特效、摆正角色姿态、停止蒙太奇、恢复常规移动模式并关闭组件 Tick
    void Finish();
    // 运行时基于引擎基础立方体动态创建挂载在右手插槽 hand_r 的匕首三件套以及世界空间火星拖尾网格
    void CreateVisualProps();
    // 按当前阶段切换匕首与火星可见性，并将右手位置投影至岩壁表面实时更新火星向上/向外飞溅的拖尾变换
    void UpdateVisualProps(bool bShowDagger, bool bShowSparks, float Delta);
    // 开启或关闭角色胶囊体在移动时对目标岩壁 Actor 的碰撞忽略，防止贴壁手动定位时被物理碰撞弹开
    void SetIgnoredSurface(AActor *SurfaceActor, bool bIgnore);

    // 所属角色指针（Transient 表示仅运行时存在不序列化，UPROPERTY 保证受 UE 垃圾回收器安全追踪）
    UPROPERTY(Transient) TObjectPtr<ACharacter> Pawn;
    // 当前正在播放的动态动画蒙太奇实例指针
    UPROPERTY(Transient) TObjectPtr<UAnimMontage> Montage;
    // 当前被角色胶囊体临时忽略碰撞的岩壁 Actor，便于退出时成对恢复
    UPROPERTY(Transient) TObjectPtr<AActor> IgnoredSurface;
    // 运行时动态创建的匕首刀刃静态网格组件（挂载于 hand_r）
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> BladeMesh;
    // 运行时动态创建的匕首护手静态网格组件（挂载于 hand_r）
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> GuardMesh;
    // 运行时动态创建的匕首刀柄静态网格组件（挂载于 hand_r）
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HiltMesh;
    // 运行时动态创建的一组世界空间火星拖尾静态网格组件池（共 SparkCount 根）
    UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> SparkMeshes;

    // 当前正在滑降的岩壁表面几何描述缓存
    FDownSlideSurface CurrentSurf;
    // 本次触发速降所使用的入场模式（悬崖顶缘 CliffEdge 或对面高台 OppositeWall）
    EDownSlideEntryMode EntryMode = EDownSlideEntryMode::CliffEdge;

    float Clock = 0.f;        // 当前动作轨道的 120Hz 浮点采样时钟（每秒递增 120.0，对应 Samples 数组的连续索引）
    float PrevSampleZ = 0.f;  // 上一帧采样到的根骨骼局部 Z 坐标，用于通过前后帧差值积分下滑斜长增量 dS
    float SparkTimer = 0.f;   // 火星飞溅效果累计运行时间（秒），用于驱动多根火星错峰循环发射
    float InitialYaw = 0.f;   // 触发速降瞬间角色的初始世界偏航角（度）
    float InwardYaw = 0.f;    // 面朝岩壁内部（即 -HorizNormal 方向）的标准贴壁世界偏航角（度）
    float CurrentPitch = 0.f; // 角色当前实时世界俯仰角（度；贴合陡坡时为 -SlopeAngleDeg，落地后回正为 0°）

    // --- 入场阶段（Entering）空间参考帧缓存 ---
    FVector StartRootWorld = FVector::ZeroVector;   // 触发速降瞬间角色脚底（根骨骼基准点）的世界坐标
    FVector TakeoffRootWorld = FVector::ZeroVector; // Segment A 迈步结束后，起跳离地瞬间的脚底世界坐标
    FVector AttachRootWorld = FVector::ZeroVector;  // Segment B 空中飞跃结束后，首次贴壁入刃时的脚底世界坐标
    double SlideLat = 0.0;                          // 角色沿岩壁横向轴 LatAxis 的锁定偏移距离（厘米）
    double StartAttachS = 0.0;                      // 首次贴壁入刃点距离崖顶的沿斜面深度 S（厘米）
    double SlideS = 0.0;                            // 当前角色已沿斜面下滑的累计斜向距离 S（从崖顶起算，厘米）
    double GroundSlopeS = 0.0;                      // 从崖顶到实测底部着陆地面的总沿斜面可用长度（厘米）

    // --- 落地阶段（Landing）空间参考帧缓存 ---
    FVector LandStartRoot = FVector::ZeroVector;     // 进入 Landing 瞬间角色脚底的世界坐标（蹬壁起点）
    FVector LandTouchdownRoot = FVector::ZeroVector; // 射线探测并微抬 2 cm 后的目标着陆点脚底世界坐标
    float LandStartPitch = 0.f;                      // 进入 Landing 瞬间角色的倾斜俯仰角（度），用于前 0.38s 平滑回正
    bool bWarpToGround = true;                       // 是否将落地抛物线扭曲对齐到地面（false 表示高空主动跳出，蹬墙后进入自由落体）
    bool bJumpOutBail = false;                       // 标记本次落地是否源自滑降途中的主动跳出（TryJumpOut）
};
