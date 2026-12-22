// 防止头文件在同一次编译中被重复包含
#pragma once
#include "Abilities/TraversalActionComponent.h"

// 引入虚幻引擎核心基础头文件
#include "CoreMinimal.h"
// 引入 Actor 组件基类 UActorComponent
#include "Components/ActorComponent.h"
// 引入 UHT 自动生成的反射头文件，必须放在最后一行 #include
#include "LadderTraversalComponent.generated.h"

// 文件说明：定义梯子攀爬状态机枚举 ELadderState 与梯子攀爬控制组件 ULadderTraversalComponent

// 前置声明相关引擎类与项目类，减少头文件依赖
class ACharacter;
class ALadderActor;
class ULadderMotionProfile;
class UAnimMontage;
struct FLadderMotionClip;

// 梯子攀爬状态枚举（暴露给蓝图使用，底层为 uint8）
UENUM(BlueprintType)
enum class ELadderState : uint8
{
    // 地面常态：未在梯子上
    Ground,
    // 进入梯子：正在从底部正面、底部背面绕侧或顶部平台爬上梯子
    Entering,
    // 梯上停留：抓住横档保持静止待机（IdleL 或 IdleR）
    Holding,
    // 梯上攀爬：正在向上快速攀爬（FastUpL / FastUpR）或向下快速滑降/爬下（FastDown）
    Climbing,
    // 离开梯子：正在从顶部爬上平台（ExitTopL / ExitTopR）或从底部下到地面（ExitBottom）
    Exiting
};

// 梯子攀爬控制组件：挂载在 ACharacter 上，负责梯子交互检测、多方向上下梯、逐档攀爬同步、提前停降及相机臂平滑调节
UCLASS(ClassGroup = (Traversal), meta = (BlueprintSpawnableComponent))
class PHANTOMZEROACTION_API ULadderTraversalComponent : public UTraversalActionComponent
{
    // 展开 UHT 反射与序列化样板代码
    GENERATED_BODY()
    virtual void AbortTraversal() override { Release(); }
    virtual bool StartTraversal() override;

  public:
    // 构造函数：开启 Tick 能力但默认关闭，上梯及相机臂恢复期间才启用 Tick
    ULadderTraversalComponent();
    // 游戏开始回调：缓存所属角色并建立 CharacterMovement -> 本组件 -> Mesh 的 Tick 先后链
    virtual void BeginPlay() override;
    // 结束回调：若销毁时角色仍在梯子上，先调用 Release 清理状态与碰撞忽略
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // 每帧更新：平滑插值相机弹簧臂、推进蒙太奇采样、处理下爬中途停靠、背面绕杆曲线与结束切换
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction *Tick) override;

    // 尝试与附近最近的合法梯子交互并开始上梯，成功返回 true
    UFUNCTION(BlueprintCallable, Category = "Ladder") bool TryInteract();
    // 扫描周围可交互的梯子，返回最佳梯子指针并通过输出参数告知是否为顶部进入（bTop）及背面进入侧向（Side：0正面，+1右侧/-1左侧）
    ALadderActor *FindInteraction(bool &bTop, int32 &Side) const;
    // 由角色输入控制器调用，传入前后/左右移动输入轴值：Forward 控制上爬（>0）/下爬（<0），同时记录是否按住任意移动键
    void SetClimbInput(float Forward, float Right)
    {
        // 记录纵向攀爬输入（正值向上、负值向下）
        Input = Forward;
        // 二维输入向量长度平方 >= 0.04（即模长 >= 0.2）视为玩家正在按住移动输入，用于下梯收尾提前取消
        bMoveHeld = FVector2D(Forward, Right).SizeSquared() >= .04;
    }
    // 梯子动作配置数据资产引用，在蓝图默认属性中配置
    UPROPERTY(EditDefaultsOnly, Category = "Ladder") TObjectPtr<ULadderMotionProfile> Profile;
    // 当前梯子攀爬状态机的状态，默认为 Ground
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Ladder") ELadderState State = ELadderState::Ground;
    // 当前正在攀爬或刚交互绑定的梯子 Actor 指针
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Ladder") TObjectPtr<ALadderActor> Ladder;
    // 当前正在播放的动作剪辑名称（对应 ULadderMotionProfile::Clips 中的键）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Ladder") FName Action;
    // 角色当前所在的梯子横档台阶编号（0 为最底档，Ladder->Steps 为最顶档）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Ladder") int32 Step = 0;

  private:
    // 启动指定动作剪辑、切入目标状态 Next 并设定目标落脚世界坐标 Destination
    bool Play(FName Clip, ELadderState Next, FVector Destination);
    // 抵达目标横档后调用：更新 Step，若玩家仍持续输入上下方向则无缝继续攀爬，否则切入 Holding 待机
    void Hold();
    // 根据当前上下输入 Input 决定下一动作：到达顶端/底端则退出梯子，否则计算目标档位并开始上下攀爬
    void Decide();
    // 退出梯子状态：恢复相机延迟设置、恢复梯子碰撞、淡出蒙太奇、切回 MOVE_Falling 并按需保持 Tick 等待相机臂复位
    void Release();
    // 缓存的所属角色指针（Transient 不存盘）
    UPROPERTY(Transient) TObjectPtr<ACharacter> Character;
    // 当前受本组件驱动播放进度的动态动画蒙太奇实例
    UPROPERTY(Transient) TObjectPtr<UAnimMontage> Montage;
    // Start：当前动作段角色起始世界坐标；End：当前动作段角色目标世界坐标（已含胶囊体半高偏移）
    FVector Start, End;
    // Elapsed：当前动作已播放秒数；Input：当前纵向攀爬输入值；StartingYaw：当前动作段起播时的角色偏航角（度）
    float Elapsed = 0, Input = 0, StartingYaw = 0;
    // 可选值：记录上梯前弹簧臂原本的 TargetArmLength；下梯后在相机臂平滑恢复完毕之前一直有值
    TOptional<float> GroundCameraArm;
    // 背面入梯的侧向标记：0 表示正面或顶部进入，+1 表示从梯子背面局部 +Y 侧绕入，-1 表示从 -Y 侧绕入
    int32 RearSide = 0;
    // TargetStep：本次攀爬段的目标档位；FullStepCount：单个完整攀爬动画片段跨越的标准档数
    int32 TargetStep = 0, FullStepCount = 1;
    // bMoveHeld：玩家是否按住方向键；bLeftHigh：当前是否左手高位；bHadCameraLag：上梯前弹簧臂原本是否开启相机延迟
    bool bMoveHeld = false, bLeftHigh = true, bHadCameraLag = false;
};
