// ============================================================================
// 文件说明：GapTraversalComponent.h
// 功能概述：声明“沟壑/间隙绳索跨越（Gap Traversal）”动作控制组件。
//          负责检测附近可交互的 AGapTraversalPoint、按三阶段（Start/Flight/Landing）
//          手动驱动动态蒙太奇与运动扭曲（Motion Warping）位移，并联动 UGapTetherComponent
//          呈现手部到抓钩锚点的锁链伸展与收回动画。
// ============================================================================

// 防止同一个头文件在单次编译单元中被重复包含
#pragma once
#include "Abilities/TraversalActionComponent.h"

// 引入虚幻引擎核心基础类型
#include "CoreMinimal.h"
// 引入 Actor 组件基类 UActorComponent
#include "Components/ActorComponent.h"
// 引入 UHT 自动生成的反射代码头文件（必须位于所有 #include 的最后一行）
#include "GapTraversalComponent.generated.h"

// 前向声明：所属角色类
class ACharacter;
// 前向声明：场景中的沟壑跨越点 Actor
class AGapTraversalPoint;
// 前向声明：运行时动态动画蒙太奇
class UAnimMontage;
// 前向声明：跨越动作三阶段轨迹与时序配置数据资产
class UGapMotionProfile;
// 前向声明：程序化锁链视觉表现组件
class UGapTetherComponent;
// 前向声明：单阶段动画与根位移采样结构体
struct FGapMotionClip;

// 沟壑跨越有限状态机的当前阶段枚举（暴露给蓝图读取）
//   Idle    = 空闲未激活
//   Start   = 起跳抛绳准备阶段
//   Flight  = 空中荡跃飞行阶段
//   Landing = 着陆与缓冲恢复阶段
UENUM(BlueprintType)
enum class EGapPhase : uint8 { Idle, Start, Flight, Landing };

// 沟壑跨越组件类：归类于 Traversal 分组，可在蓝图编辑器中添加到角色上
UCLASS(ClassGroup=(Traversal), meta=(BlueprintSpawnableComponent))
class PHANTOMZEROACTION_API UGapTraversalComponent : public UTraversalActionComponent
{
    // 虚幻类反射宏
    GENERATED_BODY()
    virtual void AbortTraversal() override { Finish(); }
    virtual bool StartTraversal() override;

  public:
    // 构造函数：配置组件支持 Tick 且初始关闭 Tick
    UGapTraversalComponent();
    // 生命周期回调：缓存角色指针、设置 Tick 先后依赖链，并动态创建挂接锁链视觉组件
    virtual void BeginPlay() override;
    // 生命周期回调：销毁时确保安全结束跨越动作并清理动态创建的锁链组件
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // 每帧更新回调：推进阶段时钟、切换三阶段动画、计算运动扭曲位置并同步更新锁链伸缩
    virtual void TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction *Tick) override;

    // 指向沟壑跨越动作配置数据资产（仅在蓝图类默认值中配置，蓝图只读）
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Gap") TObjectPtr<UGapMotionProfile> Profile;
    // 当前所处的跨越状态阶段（仅实例运行期可见，蓝图只读）
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Gap") EGapPhase Phase = EGapPhase::Idle;
    // 判断当前是否正在执行沟壑跨越动作（只要不是 Idle 即为激活中）
    bool Active() const { return Phase != EGapPhase::Idle; }
    // 搜索当前角色脚底所处且满足朝向、视线与落点可行性校验的最佳跨越点，同时输出落点胶囊体中心坐标
    AGapTraversalPoint *FindInteraction(FVector &LandingCenter) const;
    // 尝试触发沟壑跨越：若找到可用跨越点并成功启动起跳动画，则接管角色移动并返回 true
    bool TryInteract();
    // 供蓝图或外部逻辑主动取消当前沟壑跨越动作的接口
    UFUNCTION(BlueprintCallable, Category="Gap") void Cancel();

  private:
    // 根据指定阶段枚举返回 Profile 中对应的动画采样片段引用（Start / Flight / Landing）
    const FGapMotionClip &Clip(EGapPhase InPhase) const;
    // 将指定阶段的源动画序列以动态蒙太奇播放，并暂停其自动步进以便由 Tick 精确同步时间
    bool Play(EGapPhase Next);
    // 结束沟壑跨越：重置状态、关闭 Tick、隐藏锁链、淡出停止蒙太奇并恢复角色移动模式
    void Finish();
    // 运动扭曲（Motion Warping）核心映射函数：将采样得到的相对根位移 Root 映射为精确落到目标点的世界坐标
    FVector PositionFor(const FVector &Root) const;
    // 所属角色引用（Transient 表示运行时临时状态，不参与资产序列化保存）
    UPROPERTY(Transient) TObjectPtr<ACharacter> Pawn;
    // 当前正在跨越的目标 AGapTraversalPoint 引用
    UPROPERTY(Transient) TObjectPtr<AGapTraversalPoint> Point;
    // 当前正在播放的动态动画蒙太奇引用
    UPROPERTY(Transient) TObjectPtr<UAnimMontage> Montage;
    // 运行时动态创建于角色上的锁链视觉渲染组件引用
    UPROPERTY(Transient) TObjectPtr<UGapTetherComponent> Tether;
    // 起跳瞬间角色胶囊体中心世界坐标、目标落点胶囊体中心世界坐标、以及从起跳点指向目标点的单位 2D 水平前向向量
    FVector StartCenter, TargetCenter, Forward;
    // 起跳瞬间角色原本的水平朝向偏航角 Yaw（度），用于在起跳初期平滑转向目标方向
    float InitialYaw = 0;
    // 当前所处阶段（Start/Flight/Landing）内已经过的时间（秒）
    float Elapsed = 0;
};
