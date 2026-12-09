// ============================================================================
// 文件说明：TraversalCoordinatorComponent.h
// 作用：声明穿越动作类型枚举 ETraversalAction 与穿越总协调组件 UTraversalCoordinatorComponent。
//      作为全角色 8 套穿越子系统的统一裁判：负责实时汇总当前独占移动权的动作、
//      检测优先级最高的可交互目标与 HUD 提示锚点，以及将 E 键交互精确分派到唯一目标组件。
// ============================================================================

// 防止头文件在同一编译单元中被重复包含
#pragma once

// 引入 UE 核心最小头文件集
#include "CoreMinimal.h"
// 引入 UActorComponent 基类（可挂载到任意 Actor 上的无场景变换功能组件）
#include "Components/ActorComponent.h"
// 引入 UHT 自动生成的反射代码头文件（必须位于最后一个 #include）
#include "TraversalCoordinatorComponent.generated.h"

// 定义所有穿越动作的类型枚举：BlueprintType 允许在蓝图中作为变量、参数和 Switch 节点使用；底层类型 uint8 为 UE 蓝图枚举必需
UENUM(BlueprintType)
enum class ETraversalAction : uint8
{
    // 无激活的穿越动作（角色处于常规地面/空中自由状态）
    None,
    // 梅花桩穿越与桩上战斗
    PlumPole,
    // 梯子攀爬
    Ladder,
    // 侧跑墙（蹬壁横跑与墙间切换）
    SideWallRun,
    // 峭壁/陡墙插刀下滑
    DownSlide,
    // 斜坡/沙坡滑行
    SlopeSlide,
    // 绳索摆荡
    RopeSwing,
    // 翻墙/蹬墙攀爬
    Wall,
    // 跨沟槽/钩索腾跃
    Gap
};

// 设计原则：当前处于激活状态的穿越动作独占角色移动权；各动作内部的具体阶段仍由对应组件自身权威管理。
// ClassGroup = (Traversal) 指定在编辑器添加组件面板中的分类；BlueprintSpawnableComponent 允许在蓝图中直接添加该组件
UCLASS(ClassGroup = (Traversal), meta = (BlueprintSpawnableComponent))
class PHANTOMZEROACTION_API UTraversalCoordinatorComponent : public UActorComponent
{
    // UE 反射代码生成宏
    GENERATED_BODY()

  public:
    // 查询所属角色当前正在执行的穿越动作（BlueprintPure 表示无副作用的纯查询节点，蓝图连线无需执行引脚）
    UFUNCTION(BlueprintPure, Category = "Traversal")
    ETraversalAction GetActiveAction() const;

    // 查询当前可按 E 键触发的最高优先级穿越动作，并通过引用参数 Anchor 输出其 3D 世界空间提示锚点坐标
    // （HUD 用此锚点绘制「E」图标；若当前无可交互目标则返回 ETraversalAction::None）
    UFUNCTION(BlueprintCallable, Category = "Traversal")
    ETraversalAction QueryInteraction(FVector &Anchor) const;

    // 尝试执行一次上下文交互（按下 E 键时调用）：重新判定当前最高优先级动作并调用对应组件的 TryInteract()
    // 返回 true 表示成功启动该穿越动作，false 表示无可用目标或触发失败
    UFUNCTION(BlueprintCallable, Category = "Traversal")
    bool TryInteract();

    // 静态查询接口：供各个独立穿越组件内部或蓝图直接入口在无需持有协调器指针时，直接按 Owner 查询当前激活的穿越动作
    static ETraversalAction ActiveOn(const AActor *Owner);
    // 静态查询接口：查询指定 Actor 的玩家当前是否持续按住了有效移动输入（常用于判定收招阶段的提前取消）
    static bool HasMoveInput(const AActor *Owner);

    // 设置移动键是否处于按住状态（由 APBZPlayerCharacter::DoMove 与 ReleaseMove 实时更新）
    UFUNCTION(BlueprintCallable, Category = "Traversal")
    void SetMoveInput(bool bHeld) { bMoveHeld = bHeld; }

  private:
    // 标志位：记录玩家当前帧是否持续输入了非零移动方向（默认 false）
    bool bMoveHeld = false;
};

