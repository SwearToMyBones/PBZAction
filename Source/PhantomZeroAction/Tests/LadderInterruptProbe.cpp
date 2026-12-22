// 仅在启用开发自动化测试的构建下编译此文件
#if WITH_DEV_AUTOMATION_TESTS
// 引入梯子场景 Actor 头文件，用于查找场景中的梯子并查询其落脚点坐标
#include "Traversal/Ladder/LadderActor.h"
// 引入梯子攀爬组件头文件，用于访问梯子状态机（ELadderState）、当前梯子引用及交互接口
#include "Traversal/Ladder/LadderTraversalComponent.h"
// 引入项目统一玩家角色类头文件，用于获取玩家操控的 Pawn 及其各翻越组件
#include "Core/PBZPlayerCharacter.h"
// 引入动画实例头文件，用于查询和强制打断当前正在播放的蒙太奇（AnimMontage）
#include "Animation/AnimInstance.h"
#include "AbilitySystemComponent.h"
#include "Abilities/TraversalGameplayAbility.h"
#include "Abilities/TraversalTags.h"
#include "Core/TraversalCoordinatorComponent.h"
#include "Traversal/Wall/WallTraversalComponent.h"
// 引入胶囊体组件头文件，用于获取角色胶囊半高以及检查移动忽略碰撞列表
#include "Components/CapsuleComponent.h"
// 引入骨骼网格体组件头文件，用于从角色模型获取 AnimInstance
#include "Components/SkeletalMeshComponent.h"
// 引入引擎全局对象（GEngine）头文件，用于获取当前游戏视口
#include "Engine/Engine.h"
// 引入游戏视口客户端头文件，用于从视口获取当前运行的 UWorld
#include "Engine/GameViewportClient.h"
// 引入 Actor 迭代器工具头文件（TActorIterator），用于遍历场景中的 ALadderActor
#include "EngineUtils.h"
// 引入角色移动组件头文件，用于检查/控制地面行走、坠落及停止速度
#include "GameFramework/CharacterMovementComponent.h"
// 引入玩家控制器头文件，用于获取当前本地玩家控制的 Pawn
#include "GameFramework/PlayerController.h"
// 引入弹簧臂组件头文件，用于检查爬梯前后摄像机延迟（bEnableCameraLag）是否被正确恢复
#include "GameFramework/SpringArmComponent.h"
// 引入 Unreal 自动化测试框架核心头文件
#include "Misc/AutomationTest.h"

// 使用匿名命名空间限制辅助潜伏命令类的作用域仅在当前编译单元内，避免符号冲突
namespace
{
// 潜伏自动化测试命令（IAutomationLatentCommand）：
// 引擎会在游戏主循环中每帧调用 Update()，返回 false 表示下一帧继续，返回 true 表示测试命令结束
// 该探测命令用于验证：当角色在梯子上处于抓取静止状态（Holding）时，若蒙太奇被外部强制打断，
// 梯子组件能否安全清理所有状态并恢复角色移动、碰撞和摄像机延迟，避免角色卡死
class FLadderInterruptProbe : public IAutomationLatentCommand
{
  public:
    // 构造函数：保存所属自动化测试对象指针，用于记录断言和错误信息
    explicit FLadderInterruptProbe(FAutomationTestBase *InTest, bool bCancel = false) : Test(InTest), bCancelAbility(bCancel) {}
    // 每帧更新函数：按 Phase 0 -> 1 -> 2 -> 3 顺序推进梯子打断验证状态机
    bool Update() override
    {
        // 通过全局引擎的游戏视口获取当前运行的世界指针（无视口时返回 nullptr）
        UWorld *World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        // 获取世界中的第一个本地玩家控制器
        auto *PC = World ? World->GetFirstPlayerController() : nullptr;
        // 获取玩家控制器当前操控的 Pawn，并安全转换为项目角色类 APBZPlayerCharacter
        auto *Pawn = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
        // 断言玩家角色存在；若为空则直接结束潜伏命令（避免空指针崩溃）
        if (!Test->TestNotNull(TEXT("Training pawn"), Pawn))
            return true;
        // 获取角色移动组件，用于查询移动模式（如 MOVE_Falling、MOVE_None、IsMovingOnGround）
        auto *ASC = Pawn->GetAbilitySystemComponent();
        const FGameplayTag Tag = TraversalTags::Active;
        auto *Move = Pawn->GetCharacterMovement();
        // 获取角色挂载的梯子攀爬组件
        auto *Climb = Pawn->LadderTraversal.Get();
        // 获取角色骨骼网格体上的动画实例，用于检查和打断蒙太奇
        auto *Anim = Pawn->GetMesh()->GetAnimInstance();
        // 断言动画实例有效；若为空则立即终止测试
        if (!Test->TestNotNull(TEXT("Animation instance"), Anim))
            return true;
        // 获取当前游戏世界已运行的时间（秒），用于超时判断与观察延时
        const double Now = World->GetTimeSeconds();
        // 当已进入阶段 1 及以后且当前时间超过截止时间 Deadline 时，判定超时失败并退出
        if (Phase && Now > Deadline)
        {
            // 向测试框架报告超时错误：在观测到打断恢复前已超时
            Test->AddError(TEXT("Timed out before interrupt observation"));
            return true;
        }
        // 根据当前状态机阶段 Phase 执行对应的准备、交互、打断和验收逻辑
        switch (Phase)
        {
        // 阶段 0：寻找测试场景中的梯子，记录初始摄像机状态，并将角色传送到梯子底部落脚点上方准备落地
        case 0:
        {
            // 使用 TActorIterator 查找世界中的第一个梯子 Actor
            TActorIterator<ALadderActor> Ladder(World);
            // 若场景中没有任何梯子，报错并终止测试
            if (!Ladder)
            {
                Test->AddError(TEXT("No ladder"));
                return true;
            }
            // 用弱指针保存目标梯子，便于后续阶段核对附着对象与碰撞忽略状态
            Target = *Ladder;
            // 记录爬梯前弹簧臂是否开启了摄像机延迟（Camera Lag），用于打断后比对是否还原
            bCameraLag = Pawn->GetCameraBoom()->bEnableCameraLag;
            // 获取缩放后的角色胶囊体半高，以便准确算出胶囊中心应放置的 Z 高度
            const double Half = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
            // 将角色传送到梯子底部落脚点（Landing(false)）正上方略高 2cm 处，确保不嵌地并自然落到地面
            Pawn->SetActorLocation(Ladder->Landing(false) + FVector::UpVector * (Half + 2));
            // 立即清零角色当前残留线速度与加速度
            Move->StopMovementImmediately();
            // 将移动模式设为坠落，使角色在重力下迅速贴合到梯子前方的地面
            Move->SetMovementMode(MOVE_Falling);
            // 设置整个探测流程的全局超时时间为当前时间起 12 秒
            Deadline = Now + 12;
            break;
        }
        // 阶段 1：等待角色稳定落地后，主动触发梯子交互进入爬梯状态
        case 1:
            // 若角色仍在空中未落地，返回 false 等待下一帧
            if (!Move->IsMovingOnGround()) return false;
            // 调用梯子组件的 TryInteract() 尝试抓住梯子，并断言必须成功进入；失败则终止测试
            {
                FVector Anchor;
                auto* Coordinator = Pawn->TraversalCoordinator.Get();
                Test->TestTrue(TEXT("Ladder is available before blocking"),
                    Coordinator->QueryInteraction(Anchor) == ETraversalAction::Ladder);
                ASC->AddLooseGameplayTag(TraversalTags::BlockInteract);
                Test->TestFalse(TEXT("Manual input blocked"), Coordinator->TryInteract());
                Test->TestTrue(TEXT("Prompt suppressed"), Coordinator->QueryInteraction(Anchor) == ETraversalAction::None);
                ASC->RemoveLooseGameplayTag(TraversalTags::BlockInteract);
                ASC->AddLooseGameplayTag(TraversalTags::BlockTraversal);
                Test->TestFalse(TEXT("GAS rejects even direct entry"), Climb->TryInteract());
                ASC->RemoveLooseGameplayTag(TraversalTags::BlockTraversal);
                Test->TestEqual(TEXT("Rejected activation leaves no lock"), ASC->GetTagCount(Tag), 0);
                if (!Test->TestTrue(TEXT("Enter ladder"), Climb->TryInteract())) return true;
                ASC->AddLooseGameplayTag(TraversalTags::BlockJump);
            }
            break;
        // 阶段 2：等待进入梯子静止抓握状态（Holding），校验附着状态后立刻强制停止蒙太奇以模拟异常打断
        case 2:
            // 尚未完成上梯进入动画并切换到 Holding 状态时，继续等待下一帧
            if (Climb->State != ELadderState::Holding) return false;
            // 断言：梯子组件已绑定到目标梯子 Target，且角色胶囊体已将 Target 加入移动忽略列表（防止攀爬时与梯子碰撞卡住）
            if (!Test->TestTrue(TEXT("Attached to target"), Climb->Ladder.Get() == Target.Get() &&
                                Pawn->GetCapsuleComponent()->GetMoveIgnoreActors().Contains(Target.Get())))
                return true;
            // 断言：在执行强制打断前，角色确实正在播放抓握/悬停蒙太奇
            if (!Test->TestTrue(TEXT("Holding montage active before stop"), Anim->IsAnyMontagePlaying()))
                return true;
            // 以 0 秒混出时间立即强制停止所有正在播放的蒙太奇，模拟受击/外部系统打断动画
            Test->TestEqual(TEXT("GAS owns traversal"), ASC->GetTagCount(Tag), 1);
            Test->TestEqual(TEXT("Ladder identity"), ASC->GetTagCount(TraversalTags::Ladder), 1);
            Test->TestEqual(TEXT("Jump restrictions stack"), ASC->GetTagCount(TraversalTags::BlockJump), 2);
            Test->TestEqual(TEXT("Normal move blocked"), ASC->GetTagCount(TraversalTags::BlockMove), 1);
            Test->TestEqual(TEXT("Ground dash blocked"), ASC->GetTagCount(TraversalTags::BlockDash), 1);
            {
                int32 TraversalSpecCount = 0;
                for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
                {
                    if (Spec.Ability && Spec.Ability->IsA<UTraversalGameplayAbility>())
                        ++TraversalSpecCount;
                }
                Test->TestEqual(TEXT("Eight traversal specs granted"), TraversalSpecCount, 8);
            }
            Test->TestFalse(TEXT("Reject second traversal"), Pawn->WallTraversal->TryInteract());
            if (bCancelAbility)
                ASC->CancelAllAbilities();
            else
                Anim->Montage_Stop(0.f);
            // 设置观测时间点为 1 秒后，留出足够帧数让组件检测蒙太奇中断并完成状态清理
            ObserveAt = Now + 1.;
            break;
        // 阶段 3：等待 1 秒观测期满，验证打断后各项角色与组件状态是否全部正确恢复
        case 3:
        {
            // 尚未到达观测时间点时继续等待
            if (Now < ObserveAt) return false;
            // 查询当前是否仍有蒙太奇在播放（用于日志诊断）
            const bool Playing = Anim->IsAnyMontagePlaying();
            // 检查角色移动模式是否仍处于禁用状态（MOVE_None 表示移动未恢复，属于卡死 Bug）
            const bool Disabled = Move->MovementMode == MOVE_None;
            // 打印打断恢复后的诊断日志：梯子状态、动作名、蒙太奇播放标记、移动禁用标记及梯子指针是否仍有效
            UE_LOG(LogTemp, Display, TEXT("INTERRUPT state=%s action=%s playing=%d disabled=%d ladder=%d"),
                   *UEnum::GetValueAsString(Climb->State), *Climb->Action.ToString(), Playing, Disabled,
                   IsValid(Climb->Ladder.Get()));
            // 断言：角色移动模式必须已恢复（不再是 MOVE_None）
            Test->TestEqual(TEXT("GAS releases traversal"), ASC->GetTagCount(Tag), 0);
            Test->TestEqual(TEXT("Release ladder identity"), ASC->GetTagCount(TraversalTags::Ladder), 0);
            Test->TestEqual(TEXT("Release normal move"), ASC->GetTagCount(TraversalTags::BlockMove), 0);
            Test->TestEqual(TEXT("Release ground dash"), ASC->GetTagCount(TraversalTags::BlockDash), 0);
            Test->TestEqual(TEXT("External jump restriction survives"), ASC->GetTagCount(TraversalTags::BlockJump), 1);
            ASC->RemoveLooseGameplayTag(TraversalTags::BlockJump);
            Test->TestEqual(TEXT("Last owner releases jump"), ASC->GetTagCount(TraversalTags::BlockJump), 0);
            Test->TestTrue(TEXT("Restore movement"), !Disabled);
            // 断言：梯子状态必须完全释放，回到 Ground、梯子指针置空且动作名称为空（None）
            Test->TestTrue(TEXT("Release ladder state"), Climb->State == ELadderState::Ground &&
                           !Climb->Ladder && Climb->Action.IsNone());
            // 断言：角色胶囊体必须已从移动忽略列表中移除该梯子，恢复正常碰撞
            Test->TestFalse(TEXT("Restore ladder collision"),
                            Pawn->GetCapsuleComponent()->GetMoveIgnoreActors().Contains(Target.Get()));
            // 断言：弹簧臂的摄像机延迟开关必须恢复到爬梯前的原始设置 bCameraLag
            Test->TestTrue(TEXT("Restore camera lag"), Pawn->GetCameraBoom()->bEnableCameraLag == bCameraLag);
            // 所有验证执行完毕，返回 true 结束潜伏测试命令
            return true;
        }
        }
        // 当前阶段顺利完成，推进到下一阶段（Phase + 1）
        ++Phase;
        // 返回 false 表示测试尚未全部完成，下一帧继续执行 Update()
        return false;
    }
  private:
    // 所属自动化测试基类指针，用于调用 TestTrue/TestFalse/TestNotNull/AddError
    FAutomationTestBase *Test;
    bool bCancelAbility;
    // 本次探测选中的目标梯子弱引用，避免持有强引用影响 GC
    TWeakObjectPtr<ALadderActor> Target;
    // 记录进入梯子前摄像机弹簧臂的 bEnableCameraLag 原始布尔值
    bool bCameraLag = false;
    // 状态机当前阶段编号（0=定位落点, 1=落地并上梯, 2=确认抓握并强制停播蒙太奇, 3=延时验收恢复状态）
    int32 Phase = 0;
    // Deadline 为整体超时时间戳（秒），ObserveAt 为蒙太奇打断后的延迟验收时间戳（秒）
    double Deadline = 0, ObserveAt = 0;
};
}

// 注册自动化测试：
// - 测试类名：FLadderInterruptAudit
// - 测试名称："PhantomZeroAction.Traversal.LadderInterrupt"
// - 标记：客户端上下文 + 产品测试过滤器
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLadderInterruptAudit, "PhantomZeroAction.Traversal.LadderInterrupt",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
// 测试入口：将潜伏命令 FLadderInterruptProbe 加入队列，由引擎在后续游戏帧中逐步驱动执行
bool FLadderInterruptAudit::RunTest(const FString &Parameters)
{
    // 添加潜伏测试命令实例（传入 this 以便命令内部回报断言结果）
    ADD_LATENT_AUTOMATION_COMMAND(FLadderInterruptProbe(this));
    // 返回 true 表示潜伏命令已成功排队
    return true;
}
// 结束 WITH_DEV_AUTOMATION_TESTS 条件编译块
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTraversalCancelAudit, "PhantomZeroAction.Traversal.AbilityCancel",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FTraversalCancelAudit::RunTest(const FString& Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FLadderInterruptProbe(this, true));
    return true;
}
#endif
