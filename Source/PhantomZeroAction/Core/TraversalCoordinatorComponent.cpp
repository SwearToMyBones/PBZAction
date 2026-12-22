// ============================================================================
// 文件说明：TraversalCoordinatorComponent.cpp
// 作用：实现穿越总协调组件的无状态实时活跃查询、按优先级检测可交互锚点以及 E 键交互分派逻辑。
// ============================================================================

// 引入自身头文件（必须置于第一位）
#include "Core/TraversalCoordinatorComponent.h"
#include "AbilitySystemComponent.h"
#include "Abilities/TraversalTags.h"
#include "CombatTags.h"
// 引入峭壁插刀滑降组件
#include "Traversal/DownSlide/DownSlideComponent.h"
// 引入斜坡/沙坡滑行组件
#include "Traversal/SlopeSlide/SlopeSlideComponent.h"
// 引入绳索摆荡组件
#include "Traversal/RopeSwing/RopeSwingComponent.h"
// 引入梯子场景 Actor（用于读取梯子变换与顶部平台高度 DeckHeight）
#include "Traversal/Ladder/LadderActor.h"
// 引入跨沟槽穿越组件
#include "Traversal/Gap/GapTraversalComponent.h"
// 引入跨沟槽点位 Actor（用于读取抓取点组件 GrabPoint 的世界坐标）
#include "Traversal/Gap/GapTraversalPoint.h"
// 引入梯子攀爬组件（含 ELadderState 枚举）
#include "Traversal/Ladder/LadderTraversalComponent.h"
// 引入梅花桩穿越组件（含 EPlumPoleState 枚举）
#include "Traversal/PlumPole/PlumPoleTraversalComponent.h"
// 引入侧跑墙组件
#include "Traversal/SideWallRun/SideWallRunComponent.h"
// 引入翻墙/蹬墙攀爬组件
#include "Traversal/Wall/WallTraversalComponent.h"
// 引入 AActor 完整定义（用于调用 FindComponentByClass、GetActorLocation 等）
#include "GameFramework/Actor.h"

// 静态方法：实时检查指定 Actor 上所有穿越组件的当前状态，返回正在激活的穿越动作类型
ETraversalAction UTraversalCoordinatorComponent::ActiveOn(const AActor *Owner)
{
    // 若传入的 Owner 为空，直接返回无激活动作
    if (!Owner)
        return ETraversalAction::None;

    // 关键设计：直接读取各组件的实时运行状态而非维护一份额外缓存锁，
    // 这样即便动作自然结束、被外部打断或组件被销毁，也绝不会遗留「脏锁（stale lock）」导致角色卡死
    // 1. 检查跨沟槽组件是否处于激活状态（Idle 以外阶段）
    const auto *Gap = Owner->FindComponentByClass<UGapTraversalComponent>();
    if (Gap && Gap->Active())
        return ETraversalAction::Gap;
    // 2. 检查梅花桩组件是否已离开地面（非 Grounded 即处于上桩/站桩/跳跃/攻击等阶段）
    const auto *Pole = Owner->FindComponentByClass<UPlumPoleTraversalComponent>();
    if (Pole && Pole->State != EPlumPoleState::Grounded)
        return ETraversalAction::PlumPole;
    // 3. 检查梯子组件是否已离开地面（非 Ground 即处于上梯/握梯/攀爬/下梯等阶段）
    const auto *Ladder = Owner->FindComponentByClass<ULadderTraversalComponent>();
    if (Ladder && Ladder->State != ELadderState::Ground)
        return ETraversalAction::Ladder;
    // 4. 检查侧跑墙组件是否正在运行（跑墙/切墙/跳出）
    const auto *Side = Owner->FindComponentByClass<USideWallRunComponent>();
    if (Side && Side->Active())
        return ETraversalAction::SideWallRun;
    // 5. 检查峭壁滑降组件是否正在运行
    const auto *Slide = Owner->FindComponentByClass<UDownSlideComponent>();
    if (Slide && Slide->Active())
        return ETraversalAction::DownSlide;
    // 6. 检查斜坡滑行组件是否正在运行
    const auto *Slope = Owner->FindComponentByClass<USlopeSlideComponent>();
    if (Slope && Slope->Active())
        return ETraversalAction::SlopeSlide;
    // 7. 检查绳索摆荡组件是否正在运行
    const auto *Rope = Owner->FindComponentByClass<URopeSwingComponent>();
    if (Rope && Rope->Active())
        return ETraversalAction::RopeSwing;
    // 8. 最后检查翻墙组件是否正在运行，若都未激活则返回 None
    const auto *Wall = Owner->FindComponentByClass<UWallTraversalComponent>();
    return Wall && Wall->Active() ? ETraversalAction::Wall : ETraversalAction::None;
}

// 实例方法：查询当前组件所属 Actor 的激活穿越动作
ETraversalAction UTraversalCoordinatorComponent::GetActiveAction() const
{
    // 直接复用静态函数 ActiveOn，保证实例调用与静态调用逻辑完全一致
    return ActiveOn(GetOwner());
}

// 静态方法：查询指定 Actor 上协调器记录的「是否正按住移动键」状态
bool UTraversalCoordinatorComponent::HasMoveInput(const AActor *Owner)
{
    // 若 Owner 有效则查找其上的协调器组件，否则置空
    const auto *Coordinator = Owner ? Owner->FindComponentByClass<UTraversalCoordinatorComponent>() : nullptr;
    // 仅当找到协调器且 bMoveHeld 为 true 时返回 true
    return Coordinator && Coordinator->bMoveHeld;
}

// 查询当前可按 E 键交互的最高优先级穿越动作，并计算其 3D 世界空间提示锚点 Anchor（供 HUD 显示「E」键）
ETraversalAction UTraversalCoordinatorComponent::QueryInteraction(FVector &Anchor) const
{
    // 先将输出锚点重置为零向量，避免失败分支遗留未初始化或旧值
    Anchor = FVector::ZeroVector;
    // 获取所属角色 Actor，若不存在则无交互可用
    const auto *Owner = GetOwner();
    if (!Owner)
        return ETraversalAction::None;

    const auto* ASC = Owner->FindComponentByClass<UAbilitySystemComponent>();
    if (!ASC || ASC->HasMatchingGameplayTag(TraversalTags::BlockInteract) ||
        ASC->HasMatchingGameplayTag(PBZCombatTags::State_Active))
        return ETraversalAction::None;

    // 获取当前正在执行的穿越动作
    const auto Active = GetActiveAction();
    // 预先查找侧跑墙组件（既用于跑墙中切换对面墙，也用于空闲时检测入墙点）
    const auto *Side = Owner->FindComponentByClass<USideWallRunComponent>();
    // 特例：正在侧跑墙（SideWallRun）时，允许按 E 键切换跳向对面另一面墙，因此仍查询 Side->FindPrompt(Anchor)
    if (Active == ETraversalAction::SideWallRun)
        return Side && Side->FindPrompt(Anchor) ? Active : ETraversalAction::None;
    // 除侧跑墙切墙外，只要当前有任何其他穿越动作正在执行，均不显示新的交互提示
    if (Active != ETraversalAction::None || ASC->HasMatchingGameplayTag(TraversalTags::BlockTraversal) ||
        ASC->HasMatchingGameplayTag(TraversalTags::Active))
        return ETraversalAction::None;

    // ---- 以下为空闲状态下，按固定优先级依次检测各类可交互穿越目标 ----
    // 优先级 1：梯子攀爬（Ladder）
    if (const auto *Climb = Owner->FindComponentByClass<ULadderTraversalComponent>())
    {
        // bTop 输出是从梯子顶部向下进入还是底部向上进入；EntrySide 输出进入侧标识
        bool bTop = false;
        int32 EntrySide = 0;
        // 检测角色附近是否存在满足角度与距离条件的可交互梯子
        if (const auto *Ladder = Climb->FindInteraction(bTop, EntrySide))
        {
            // 在梯子局部坐标系下计算提示图标高度：顶部进入时放在平台高度 DeckHeight() 上方 16 cm，底部进入时放在 112 cm 处，
            // 再通过 TransformPosition 转换到世界坐标系作为 HUD 投影锚点
            Anchor = Ladder->GetActorTransform().TransformPosition(
                FVector(0, 0, bTop ? Ladder->DeckHeight() + 16.f : 112.f));
            return ETraversalAction::Ladder;
        }
    }
    // 优先级 2：侧跑墙（SideWallRun）
    if (Side && Side->FindPrompt(Anchor))
        return ETraversalAction::SideWallRun;
    // 优先级 3：峭壁插刀滑降（DownSlide，使用 C++17 带初始化语句的 if 缩小指针作用域）
    if (const auto *Slide = Owner->FindComponentByClass<UDownSlideComponent>(); Slide && Slide->FindPrompt(Anchor))
        return ETraversalAction::DownSlide;
    // 优先级 4：绳索摆荡（RopeSwing）
    if (const auto *Rope = Owner->FindComponentByClass<URopeSwingComponent>(); Rope && Rope->FindPrompt(Anchor))
        return ETraversalAction::RopeSwing;
    // 优先级 5：跨沟槽/钩索腾跃（Gap）
    if (const auto *Gap = Owner->FindComponentByClass<UGapTraversalComponent>())
    {
        // Landing 用于接收对岸着陆点坐标（此处仅检测是否可交互，不直接使用着陆点）
        FVector Landing;
        // 查找满足起跳区域条件的可交互跨沟点位 Actor
        if (const auto *Point = Gap->FindInteraction(Landing))
        {
            // 将提示锚点置于沟槽抓取点（GrabPoint）世界位置正上方 42 cm 处，避免与场景模型重叠
            Anchor = Point->GrabPoint->GetComponentLocation() + FVector::UpVector * 42.;
            return ETraversalAction::Gap;
        }
    }
    // 优先级 6：翻墙/蹬墙攀爬（Wall）
    const auto *Wall = Owner->FindComponentByClass<UWallTraversalComponent>();
    // 准备 FindWall 所需的输出参数：墙面法向/行进方向、障碍物 Actor 指针、匹配的翻墙动画片段名
    FVector Direction;
    AActor *Obstacle = nullptr;
    FName Clip;
    // 若角色前方检测到可翻越的墙体边缘，FindWall 会将墙沿坐标写入 Anchor
    if (Wall && Wall->FindWall(Anchor, Direction, Obstacle, Clip))
    {
        // 锚点高度取「墙顶边缘上方 20 cm」与「角色当前位置上方 95 cm」的较小值，
        // 防止面对高墙时「E」提示飘得过高超出视野
        Anchor.Z = FMath::Min(Anchor.Z + 20., Owner->GetActorLocation().Z + 95.);
        return ETraversalAction::Wall;
    }
    // 所有可交互穿越目标均未命中，重置锚点并返回 None
    Anchor = FVector::ZeroVector;
    return ETraversalAction::None;
}

// 玩家按下 E 键时调用：精确触发当前优先级命中的那一个穿越组件的交互方法
bool UTraversalCoordinatorComponent::TryInteract()
{
    // 在按键瞬间重新评估 QueryInteraction（避免与上一帧 HUD 显示脱节）；
    // 一旦选定目标类型，即便该组件的 TryInteract 返回 false，也绝不穿透（fall through）去尝试其它动作，保证交互行为确定可控
    FVector Anchor;
    switch (QueryInteraction(Anchor))
    {
    case ETraversalAction::Ladder:
        // 触发梯子攀爬交互
        return GetOwner()->FindComponentByClass<ULadderTraversalComponent>()->TryInteract();
    case ETraversalAction::SideWallRun:
        // 触发侧跑墙入墙或墙间切换交互
        return GetOwner()->FindComponentByClass<USideWallRunComponent>()->TryInteract();
    case ETraversalAction::DownSlide:
        // 触发峭壁插刀滑降交互
        return GetOwner()->FindComponentByClass<UDownSlideComponent>()->TryInteract();
    case ETraversalAction::RopeSwing:
        // 触发绳索摆荡交互
        return GetOwner()->FindComponentByClass<URopeSwingComponent>()->TryInteract();
    case ETraversalAction::Gap:
        // 触发跨沟槽/钩索腾跃交互
        return GetOwner()->FindComponentByClass<UGapTraversalComponent>()->TryInteract();
    case ETraversalAction::Wall:
        // 触发翻墙/蹬墙攀爬交互
        return GetOwner()->FindComponentByClass<UWallTraversalComponent>()->TryInteract();
    default:
        // 当前无可交互的穿越目标，返回 false
        return false;
    }
}
