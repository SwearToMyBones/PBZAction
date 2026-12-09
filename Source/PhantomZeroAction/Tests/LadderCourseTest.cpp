// 仅在启用开发自动化测试的构建中编译此测试文件
#if WITH_DEV_AUTOMATION_TESTS
// 引入 Unreal 自动化测试框架核心头文件
#include "Misc/AutomationTest.h"
// 引入梯子场景 Actor 头文件，用于查询梯子横档间距、总阶数、抓握点 Hold() 及上下落脚点 Landing()
#include "Traversal/Ladder/LadderActor.h"
// 引入梯子攀爬组件头文件，用于检测 ELadderState、当前动作 Action、当前横档编号 Step 等状态
#include "Traversal/Ladder/LadderTraversalComponent.h"
// 引入项目玩家角色类头文件
#include "Core/PBZPlayerCharacter.h"
// 引入梅花桩组件头文件，用于在从出生点走向梯子时验证不会误触发梅花桩状态
#include "Traversal/PlumPole/PlumPoleTraversalComponent.h"
// 引入相机 Actor 头文件，用于在抓拍模式下生成固定视角的录像机位
#include "Camera/CameraActor.h"
// 引入相机组件头文件，用于配置视场角（FOV）
#include "Camera/CameraComponent.h"
// 引入胶囊体组件头文件，用于根据角色胶囊半高校验脚底与顶部平台的贴合高度
#include "Components/CapsuleComponent.h"
// 引入动画实例头文件，用于读取当前播放的蒙太奇
#include "Animation/AnimInstance.h"
// 引入动画蒙太奇头文件，用于检查实际播放的重定向动画序列名称
#include "Animation/AnimMontage.h"
// 引入引擎全局对象指针头文件
#include "Engine/Engine.h"
// 引入游戏视口客户端头文件，用于获取 UWorld
#include "Engine/GameViewportClient.h"
// 引入 Actor 迭代器工具头文件（TActorIterator），用于遍历场景中所有 ALadderActor
#include "EngineUtils.h"
// 引入角色移动组件头文件，用于判断地面行走、跳跃坠落等物理移动状态
#include "GameFramework/CharacterMovementComponent.h"
// 引入玩家控制器头文件，用于控制镜头方向、切换观察视角及发送模拟输入事件
#include "GameFramework/PlayerController.h"
// 引入模拟按键事件参数结构体头文件
#include "InputKeyEventArgs.h"
// 引入截图请求接口头文件（FScreenshotRequest）
#include "UnrealClient.h"

// 第一组匿名命名空间：封装标准梯子与加长梯子的完整攀爬往返自动化潜伏测试命令
namespace
{
// 梯子完整攀爬流程潜伏命令：
// 支持标准训练梯（bLongCourse = false）和加长高梯（bLongCourse = true，带 ExtendedTrainingLadder 标签）两种模式，
// 依次验证：跑向梯底不误触梅花桩 -> 跑动中正面按 E 上梯 -> 向上连跃与松键停驻 -> 手指与前脚掌紧贴真实横档 ->
// 快速下滑急停 -> 上爬途中反向下滑再切回上爬 -> 登顶平台高度与边缘按空格不误抓梯 -> 顶部重新按 E 下梯 ->
// 滑至梯底 -> 再次全程无修饰键交替左右手爬到顶并无输入自动走上顶台
class FPlayLadderCourse : public IAutomationLatentCommand
{
  public:
    // 构造函数：InTest 为所属测试实例，bLongCourse 决定寻找普通梯子还是加长训练梯子
    explicit FPlayLadderCourse(FAutomationTestBase *InTest, bool bLongCourse = false) : Test(InTest), bExtended(bLongCourse)
    {
    }
    // 每帧推进梯子全流程状态机（Phase 0 ~ Phase 15）
    bool Update() override
    {
        // 从当前游戏视口获取运行世界、第一个本地玩家控制器及玩家角色 Pawn
        UWorld *World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto *PC = World ? World->GetFirstPlayerController() : nullptr;
        auto *Pawn = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
        // 若场景中未生成可操作玩家角色，报错并终止测试
        if (!Pawn)
        {
            Test->AddError(TEXT("Expected the playable course pawn"));
            return true;
        }
        // 获取角色身上的梯子攀爬组件
        auto *Climb = Pawn->LadderTraversal.Get();
        // 获取当前游戏运行时间（秒）
        const float Now = World->GetTimeSeconds();
        // 辅助 Lambda：向玩家控制器注入模拟按键按下（Press=true）或抬起（Press=false）事件
        const auto Key = [PC](FKey K, bool Press) {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, Press ? IE_Pressed : IE_Released, Press ? 1 : 0));
        };
        // 辅助 Lambda：模拟轻按一次 E 交互键（按下后立刻抬起）
        const auto Use = [&]() {
            Key(EKeys::E, true);
            Key(EKeys::E, false);
        };
        // 若命令行带有 -LadderCapture 参数，则每帧保存一张连续编号截图（LadderFrame00000...）
        if (FParse::Param(FCommandLine::Get(), TEXT("LadderCapture")))
            FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("LadderFrame%05d"), Frame++), false, false);
        // 超时看门狗：进入阶段 1 及以后，若单阶段耗时超过 Deadline（每阶段重置为 12 秒），输出当前阶段/动作/坐标并失败退出
        if (Phase && Now > Deadline)
        {
            Test->AddError(FString::Printf(TEXT("Ladder phase %d timed out, action %s, location %s"), Phase,
                                           *Climb->Action.ToString(), *Pawn->GetActorLocation().ToCompactString()));
            return true;
        }
        // 监听梯子动作名称变化：每当切换动作时打印日志，并累计记录是否观测到左右手快爬和快速下滑
        if (Climb->Action != Last)
        {
            // 更新最近一次记录的动作名称
            Last = Climb->Action;
            // 输出当前动作名与所在横档步数，方便回溯轨迹
            UE_LOG(LogTemp, Display, TEXT("Ladder route %s step %d"), *Last.ToString(), Climb->Step);
            // 在阶段 2 正面跑动上梯的 Entering 瞬间，断言触发的是底部正面进入动作 EnterBottom
            if (Phase == 2 && Climb->State == ELadderState::Entering)
                Test->TestEqual(TEXT("Moving approach at front"), Last, FName(TEXT("EnterBottom")));
            // 按位或累计：记录整个流程中是否出现过左手快爬、右手快爬和快速下滑动作
            bSawLeft |= Last == TEXT("FastUpL");
            bSawRight |= Last == TEXT("FastUpR");
            bSawFastDown |= Last == TEXT("FastDown");
        }
        // 便捷状态布尔：Holding 表示角色正静止抓在梯子上，Walking 表示已脱离梯子且在地面正常行走
        const bool Holding = Climb->State == ELadderState::Holding;
        const bool Walking = Climb->State == ELadderState::Ground && Pawn->GetCharacterMovement()->IsMovingOnGround();
        // 按阶段编号执行全路线测试逻辑
        switch (Phase)
        {
        // 阶段 0：在场景中定位目标梯子（普通梯或加长梯），配置骨骼强制刷新，并朝梯子底点横移起步
        case 0:
        {
            // 遍历场景所有 ALadderActor，按 ExtendedTrainingLadder 标签匹配本次测试所需的梯子
            for (TActorIterator<ALadderActor> It(World); It; ++It)
            {
                if (It->ActorHasTag(TEXT("ExtendedTrainingLadder")) == bExtended)
                {
                    Ladder = *It;
                    break;
                }
            }
            // 断言必须找到目标梯子，找不到则中止测试
            if (!Test->TestNotNull(TEXT("Ladder in the plum pole map"), Ladder.Get()))
                return true;
            // 强制骨骼每帧刷新姿势与骨骼变换，确保后续检测手掌/指骨/脚掌 Socket 世界位置精确无延迟
            Pawn->GetMesh()->VisibilityBasedAnimTickOption =
                EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            // 计算角色当前位置指向梯子底部落脚点（Landing(false)）的水平偏航角
            const float ApproachYaw = (Ladder->Landing(false) - Pawn->GetActorLocation()).Rotation().Yaw;
            // 将控制器偏航角向左偏转 90 度（ApproachYaw - 90），这样按住右移键 D 就会沿 ApproachYaw 直线走向梯底
            PC->SetControlRotation(FRotator(-10, ApproachYaw - 90.f, 0));
            // 模拟按住 D 键，使角色从出生点一路小跑向梯子底部
            Key(EKeys::D, true);
            break;
        }
        // 阶段 1：跑向梯子底部期间确认未误触发梅花桩，抵达 32cm 内时在移动中按 E 上梯并松开 D
        case 1:
            // 若走向梯子途中意外触发了梅花桩（不再是 Grounded），说明路径或触发判定有冲突，立即报错退出
            if (Pawn->PlumPoleTraversal->State != EPlumPoleState::Grounded)
            {
                Test->AddError(TEXT("Route from spawn to ladder triggered a plum pole"));
                return true;
            }
            // 距离梯子底部落脚点水平距离仍大于 32cm 时继续奔跑等待
            if (FVector::Dist2D(Pawn->GetActorLocation(), Ladder->Landing(false)) > 32)
                return false;
            // 在移动状态下直接按 E 触发上梯交互
            Use();
            // 松开右移键 D
            Key(EKeys::D, false);
            break;
        // 阶段 2：等待进入底部抓握静止态（Holding），校验附着梯子与起始步数，然后按住 W 开始向上攀爬
        case 2:
            if (!Holding)
                return false;
            // 将镜头正对梯子朝向（俯角 -7 度），便于观察正面攀爬过程
            PC->SetControlRotation(FRotator(-7, Ladder->GetActorRotation().Yaw, 0));
            // 断言：梯子组件附着的正是刚才选定的目标梯子
            Test->TestEqual(TEXT("Attached to chosen ladder"), Climb->Ladder.Get(), Ladder.Get());
            // 断言：从底部上梯后初始所在阶数为第 0 档
            Test->TestEqual(TEXT("Bottom attachment"), Climb->Step, 0);
            // 若当前运行的是加长梯测试，额外断言该梯子至少有 40 档可攀爬间隔
            if (bExtended)
                Test->TestTrue(TEXT("Long route spans at least 40 climbable intervals"), Ladder->Steps >= 40);
            // 按住 W 键开始向上快速攀爬
            Key(EKeys::W, true);
            break;
        // 阶段 3：等待触发首次左手快爬（FastUpL）后立刻松开 W，测试松键后的完整跨档收势
        case 3:
            if (Climb->Action != TEXT("FastUpL"))
                return false;
            // 松开 W 键，让本次多档上跃自然执行完毕并停在目标横档上
            Key(EKeys::W, false);
            break;
        // 阶段 4：等待松键后重新回到 Holding 态，验证一次多档上跃至少前进到第 6 档以上，并等待 0.55 秒姿态稳定
        case 4:
            if (!Holding)
                return false;
            // 记录第一次停住时的横档步数，供后续下滑急停和折返测试作基准
            FirstCatch = Climb->Step;
            // 断言：松开 W 后完成了整段多档连跃，落点不少于第 6 档
            Test->TestTrue(TEXT("Released after a complete multi-rung bound"), FirstCatch >= 6);
            // 等待 0.55 秒让静止待机混合完全稳定后再测量手脚骨骼与横档的贴合误差
            Settled = Now + .55f;
            break;
        // 阶段 5：姿态稳定后，精确测量左右手掌/指握中心/前脚掌相对真实梯子横档的距离，并校验重定向待机动画，随后按住 S 触发下滑
        case 5:
            if (Now < Settled)
                return false;
            {
                // 将左右手腕 Socket 世界坐标转换到梯子局部坐标系中（局部 X=前后法向，局部 Z=沿梯高度）
                const FVector Left = Ladder->GetActorTransform().InverseTransformPosition(
                    Pawn->GetMesh()->GetSocketLocation(TEXT("hand_l")));
                const FVector Right = Ladder->GetActorTransform().InverseTransformPosition(
                    Pawn->GetMesh()->GetSocketLocation(TEXT("hand_r")));
                // 断言：FastUpL 结束后应切换为右手在上方横档的高手位（右手比左手高 30cm 以上）
                Test->TestTrue(TEXT("Right hand rests on the higher rung"), Right.Z - Left.Z > 30);
                // 断言：双手在梯面法向方向（局部 X）紧贴梯面，偏移均小于 16cm
                Test->TestTrue(TEXT("Hands meet the ladder face"), FMath::Abs(Left.X) < 16 && FMath::Abs(Right.X) < 16);
                // 获取第 0 档抓握基准点在梯子局部坐标中的 Z 高度
                const double Origin = Ladder->GetActorTransform().InverseTransformPosition(Ladder->Hold(0)).Z;
                // 局部 Lambda：计算任意局部高度 Height 距离最近一根真实横档的垂直误差（cm）
                const auto RungError = [&](double Height) {
                    // 计算相对第 0 档的垂直偏移量
                    const double Offset = Height - Origin;
                    // 四舍五入取最近的整数倍横档间距（RungSpacing），求绝对差值
                    return FMath::Abs(Offset - Ladder->RungSpacing * FMath::RoundToInt(Offset / Ladder->RungSpacing));
                };
                // 分别检查左侧（"l"）与右侧（"r"）的手指抓握点与前脚掌落脚点
                for (const FString &Side : {FString(TEXT("l")), FString(TEXT("r"))})
                {
                    // 辅助 Lambda：读取指定骨骼前缀 + 侧别后缀的 Socket，并转换到梯子局部坐标系
                    const auto LocalBone = [&](const FString &Bone) {
                        return Ladder->GetActorTransform().InverseTransformPosition(
                            Pawn->GetMesh()->GetSocketLocation(FName(*(Bone + TEXT("_") + Side))));
                    };
                    // 取中指第二节（middle_02）与拇指第三节（thumb_03）的中点，代表手指合拢抓握横档的中心
                    const FVector Grip = (LocalBone(TEXT("middle_02")) + LocalBone(TEXT("thumb_03"))) * .5;
                    // 取前脚掌（ball_l / ball_r）坐标，代表脚踩横档的受力点
                    const FVector Toe = LocalBone(TEXT("ball"));
                    // 计算手指抓握中心到最近一根真实横档圆柱轴线（X=0, Z=整数横档高）的 2D 欧氏距离
                    const double Gap = FMath::Sqrt(FMath::Square(Grip.X) + FMath::Square(RungError(Grip.Z)));
                    // 打印左右手与横档轴线的实测距离日志
                    UE_LOG(LogTemp, Display, TEXT("Ladder grip %s distance to rung axis %.2f cm"), *Side, Gap);
                    // 断言：手指抓握中心紧贴横档轴线，误差小于 7cm（视觉上稳稳握住横档不悬空/不穿模）
                    Test->TestTrue(TEXT("Finger grip surrounds a real rung"), Gap < 7.);
                    // 断言：前脚掌高度和前后深度均紧贴某根横档，误差均小于 10cm
                    Test->TestTrue(TEXT("Forefoot meets a rung"), RungError(Toe.Z) < 10. && FMath::Abs(Toe.X) < 10.);
                }
                // 获取当前正在播放的蒙太奇，断言其引用的正是重定向后的右手高位待机动画 Manny_A_Hun_Ladder_Idle_R
                const auto *Playing = Pawn->GetMesh()->GetAnimInstance()->GetCurrentActiveMontage();
                Test->TestTrue(TEXT("Manny plays retargeted right-high idle"),
                               Playing && Playing->GetFirstAnimReference() &&
                                   Playing->GetFirstAnimReference()->GetFName() == TEXT("Manny_A_Hun_Ladder_Idle_R"));
            }
            // 校验完成，按住 S 键测试快速下滑启动
            Key(EKeys::S, true);
            break;
        // 阶段 6：一旦进入 FastDown 快速下滑动作就立即松开 S 键，测试快速下滑的即时急停能力
        case 6:
            if (Climb->Action != TEXT("FastDown"))
                return false;
            Key(EKeys::S, false);
            break;
        // 阶段 7：等待下滑刹停回到 Holding 态，验证只下降了 1~2 档即稳稳停在下一横档，随后按住 W 再次向上攀爬
        case 7:
            if (!Holding)
                return false;
            // 断言：松开 S 后下滑在 1~2 档内刹停（Step 小于 FirstCatch 且不低于 FirstCatch - 2）
            Test->TestTrue(TEXT("Slide arrests at the next rung"), Climb->Step < FirstCatch && Climb->Step >= FirstCatch - 2);
            // 再次按住 W 键继续上爬，准备在下一阶段测试中途反向
            Key(EKeys::W, true);
            break;
        // 阶段 8：上爬中途无缝反向下滑 3 档以上，再切回向上一直爬出梯顶并落地到顶层平台
        case 8:
            // 当正在向上 Climbing 且步数超过 FirstCatch 时，执行一次中途反向：松开 W 并立刻按住 S
            if (!bReversed && Climb->State == ELadderState::Climbing && Climb->Step > FirstCatch)
            {
                Key(EKeys::W, false);
                Key(EKeys::S, true);
                bReversed = true;
            }
            // 反向后成功切入 FastDown 时，记录起始高度 SlideStartZ；下滑超过 3 倍横档间距后松开 S、重按 W 恢复上爬
            if (bReversed && !bResumed && Climb->Action == TEXT("FastDown"))
            {
                if (!SlideStartZ) SlideStartZ = Pawn->GetActorLocation().Z;
                if (SlideStartZ - Pawn->GetActorLocation().Z > 3 * Ladder->RungSpacing)
                {
                    Key(EKeys::S, false);
                    Key(EKeys::W, true);
                    bResumed = true;
                }
            }
            // 持续攀爬直到翻出梯顶并恢复地面行走（Walking）
            if (!Walking)
                return false;
            // 已登上顶层平台，松开 W 键
            Key(EKeys::W, false);
            // 断言：完整经历了“上爬中途反向 -> 快速下滑 -> 再次恢复上爬”的全过程
            Test->TestTrue(TEXT("Reversed during a bound, slid and resumed upward"), bResumed);
            // 断言：角色站稳在可走动的梯顶平台上，胶囊底部 Z 与 Ladder->Landing(true).Z 的偏差小于 5cm
            Test->TestTrue(TEXT("Walkable top deck"),
                           FMath::Abs(Pawn->GetActorLocation().Z -
                                      Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() -
                                      Ladder->Landing(true).Z) < 5);
            // 在梯顶边缘按住空格键测试普通跳跃，验证空格不会误吸附回梯子
            Key(EKeys::SpaceBar, true);
            break;
        // 阶段 9：确认按空格起跳时不会误吸到梯子上，等角色真正起跳离地后松开空格键
        case 9:
            // 若在梯口按空格导致梯子状态脱离 Ground，说明存在按键冲突误吸附 Bug，立刻松键并报错
            if (Climb->State != ELadderState::Ground)
            {
                Key(EKeys::SpaceBar, false);
                Test->AddError(TEXT("Space at the ladder lip attached the pawn"));
                return true;
            }
            // 等待角色进入下落状态且具有向上的垂直起跳速度（Velocity.Z > 0）
            if (!Pawn->GetCharacterMovement()->IsFalling() || Pawn->GetVelocity().Z <= 0)
                return false;
            // 确认正常起跳后松开空格键
            Key(EKeys::SpaceBar, false);
            break;
        // 阶段 10：等待跳跃落回顶层平台后，按 E 从梯子顶部重新进入下梯流程
        case 10:
            if (!Walking)
                return false;
            // 在顶部平台按 E 触发顶部进梯动作
            Use();
            break;
        // 阶段 11：等待从顶部进入并停在 Holding 态，断言步数等于最高阶 Ladder->Steps，随后按住 S 连续下滑到底
        case 11:
            if (!Holding)
                return false;
            // 断言：从梯顶重新抓梯后，当前步数正好位于最高档 Ladder->Steps
            Test->TestEqual(TEXT("Re-entered at ladder top"), Climb->Step, Ladder->Steps);
            // 按住 S 键开始高速下滑
            Key(EKeys::S, true);
            break;
        // 阶段 12：等待至少下降 2 档以上，确认确实已离开顶部并进入连续下行
        case 12:
            if (Climb->Step > Ladder->Steps - 2)
                return false;
            break;
        // 阶段 13：等待一路滑到底并恢复地面行走，校验落点靠近梯底且使用过快速下滑，然后再次按 E 上梯准备最后一趟全程攀爬
        case 13:
            if (!Walking)
                return false;
            // 到达梯底地面后松开 S 键
            Key(EKeys::S, false);
            // 断言：落点在梯子底部落脚点 18cm 水平范围内
            Test->TestTrue(TEXT("Returned to bottom"),
                           FVector::Dist2D(Pawn->GetActorLocation(), Ladder->Landing(false)) < 18);
            // 断言：下行过程中确实触发并使用了原版快速下滑动作 FastDown
            Test->TestTrue(TEXT("Used original fast descent"), bSawFastDown);
            // 再次按 E 从底部抓梯，进行最后一趟“顶出无输入自动恢复上台”验证
            Use();
            break;
        // 阶段 14：等待底部抓稳后按住 W 一口气向梯顶攀爬
        case 14:
            if (!Holding)
                return false;
            Key(EKeys::W, true);
            break;
        // 阶段 15：一旦进入 Exiting（翻出梯顶动作）就松开 W 键，验证不给任何方向输入也能稳步走上平台，同时汇总验证左右手交替上爬
        case 15:
            // 一旦触发翻顶退出态立即释放 W，确保后续落台推进完全依靠动画/恢复逻辑本身而非玩家推摇杆
            if (Climb->State == ELadderState::Exiting)
                Key(EKeys::W, false);
            // 等待退出动画播完并恢复地面行走
            if (!Walking)
                return false;
            // 保险释放 W 键
            Key(EKeys::W, false);
            // 断言：仅按 W（无需按住 Shift 等加速修饰键）就交替触发了左手快爬 FastUpL 与右手快爬 FastUpR
            Test->TestTrue(TEXT("W alternates both catches without a modifier"), bSawLeft && bSawRight);
            // 断言：在无方向输入下，登顶恢复动作仍将角色沿梯子前向推进到平台内侧 30cm 以上（不会卡在边缘掉下去）
            Test->TestTrue(TEXT("Without input the landing recovery continues onto the deck"),
                           (Pawn->GetActorLocation() - Ladder->Landing(true)).Dot(Ladder->GetActorForwardVector()) > 30.);
            // 整套梯子往返测试圆满结束，返回 true
            return true;
        }
        // 进入下一个阶段，并将单阶段超时截止时间刷新为当前时间后 12 秒
        ++Phase;
        Deadline = Now + 12.f;
        return false;
    }

  private:
    // 所属自动化测试实例指针
    FAutomationTestBase *Test;
    // 当前正在测试的梯子 Actor 弱引用
    TWeakObjectPtr<ALadderActor> Ladder;
    // Frame: 截图帧计数；Phase: 当前状态机阶段编号（0~15）
    int32 Frame = 0, Phase = 0;
    // Deadline: 当前阶段超时时间戳；Settled: 阶段 4->5 等待待机姿态稳定的目标时间戳
    float Deadline = 0, Settled = 0;
    // 是否为加长训练梯子模式（true 选带 ExtendedTrainingLadder 标签的高梯，false 选普通标准梯）
    bool bExtended;
    // 第一次松开 W 刹停时所处的横档步数，用于后续下滑急停与反向测试比对
    int32 FirstCatch = 0;
    // 中途反向触发 FastDown 时记录的起始世界 Z 高度，用于衡量下滑距离是否超过 3 档
    float SlideStartZ = 0;
    // bReversed: 是否已在半途切换为向下；bResumed: 是否在下滑足够距离后成功切回向上
    bool bReversed = false, bResumed = false;
    // 全程动作观测标志：是否出现过 FastUpL、FastUpR 与 FastDown
    bool bSawLeft = false, bSawRight = false, bSawFastDown = false;
    // 上一帧记录的动作名称，用于去重打印和检测动作跳变
    FName Last;
};
} // namespace
// 注册标准梯子往返自动化测试："PhantomZeroAction.Traversal.PlayLadder"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLadderCourseTest, "PhantomZeroAction.Traversal.PlayLadder",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
// 标准梯子测试入口：以默认 bLongCourse=false 启动 FPlayLadderCourse 潜伏命令
bool FLadderCourseTest::RunTest(const FString &Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FPlayLadderCourse(this));
    return true;
}
// 注册加长梯子往返自动化测试："PhantomZeroAction.Traversal.ExtendedLadder"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExtendedLadderCourseTest, "PhantomZeroAction.Traversal.ExtendedLadder",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
// 加长梯子测试入口：以 bLongCourse=true 启动 FPlayLadderCourse 潜伏命令
bool FExtendedLadderCourseTest::RunTest(const FString &Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FPlayLadderCourse(this, true));
    return true;
}

// 第二组匿名命名空间：封装“梯子背面绕侧上梯”的 4 种入梯变体自动化潜伏测试命令
namespace
{
// 梯子背面入梯变体测试命令：
// 依次测试 Variant = 0, 1, 2, 3 共四种从梯子后方接近并绕过侧边立柱转向正面抓梯的场景：
// - Variant 0：左后方站立入梯（Start_BottomBack_Left / Turn_L_IdleStart）
// - Variant 1：左后方奔跑入梯（Start_BottomBack_Left_Run / Turn_L_RunStart）
// - Variant 2：右后方站立入梯（Start_BottomBack_Right / Turn_R_IdleStart）
// - Variant 3：右后方奔跑入梯（Start_BottomBack_Right_Run / Turn_R_RunStart）
class FPlayLadderEntries : public IAutomationLatentCommand
{
  public:
    // 构造函数：保存自动化测试基类指针
    explicit FPlayLadderEntries(FAutomationTestBase *InTest) : Test(InTest)
    {
    }

    // 每帧驱动 4 组变体 × 6 个阶段（Phase 0 ~ Phase 5）的状态机
    bool Update() override
    {
        // 获取当前游戏世界、本地玩家控制器和玩家角色 Pawn
        UWorld *World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto *PC = World ? World->GetFirstPlayerController() : nullptr;
        auto *Pawn = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
        // 断言玩家角色有效
        if (!Test->TestNotNull(TEXT("Course pawn"), Pawn))
            return true;
        // 首次运行时查找普通训练梯子（不含 ExtendedTrainingLadder 标签）并缓存到弱指针 Ladder
        if (!Ladder.IsValid())
        {
            for (TActorIterator<ALadderActor> It(World); It; ++It)
            {
                if (!It->ActorHasTag(TEXT("ExtendedTrainingLadder")))
                {
                    Ladder = *It;
                    break;
                }
            }
            if (!Test->TestNotNull(TEXT("Training ladder"), Ladder.Get()))
                return true;
        }
        // 模拟按键辅助 Lambda：Held=true 发送按下事件，Held=false 发送抬起事件
        const auto Key = [PC](FKey K, bool Held) {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, Held ? IE_Pressed : IE_Released, Held ? 1 : 0));
        };
        // 根据变体编号（0~3）解码两个正交维度：
        // - Running：奇数（1, 3）为跑动进入，偶数（0, 2）为静止站立进入
        // - Left：0 和 1 从梯子后方左侧绕入，2 和 3 从梯子后方右侧绕入
        const bool Running = (Variant & 1) != 0;
        const bool Left = Variant < 2;
        // 获取当前世界时间（秒）与梯子组件指针
        const float Now = World->GetTimeSeconds();
        auto *Climb = Pawn->LadderTraversal.Get();
        // 获取梯子的世界变换，并将角色当前位置换算到梯子局部坐标系（Local.X > 0 表示位于梯子背面，Local.Y 表示左右偏移）
        const FTransform Transform = Ladder->GetActorTransform();
        const FVector Local = Transform.InverseTransformPosition(Pawn->GetActorLocation());
        // 单阶段超时检测（8 秒超时）：打印当前变体编号、阶段、局部坐标与动作名后报错结束
        if (Phase && Now > Deadline)
        {
            Test->AddError(FString::Printf(TEXT("Entry %d phase %d timed out at %s, action %s"), Variant, Phase,
                                           *Local.ToCompactString(), *Climb->Action.ToString()));
            return true;
        }
        // 检查是否启用背面入梯录制抓拍（-LadderEntryCapture）
        const bool Capture = FParse::Param(FCommandLine::Get(), TEXT("LadderEntryCapture"));
        // 在关键动作区间（Phase 2 触发 ~ Phase 4 稳定抓梯）逐帧请求截图（LadderEntry00000...）
        if (Phase >= 2 && Phase <= 4 && Capture)
            FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("LadderEntry%05d"), Frame++), false, false);
        // 按当前变体内的阶段编号执行状态机
        switch (Phase)
        {
        // 阶段 0：配置可选录像机位，并将角色传送到梯子背面的左/右起步位置面向梯子，等待落地稳定
        case 0: {
            // 若开启抓拍，生成并摆放一台侧前方俯视的固定相机，使绕过梯柱转向的全程清楚入画
            if (Capture)
            {
                if (!Camera.IsValid())
                    Camera = World->SpawnActor<ACameraActor>();
                if (!Test->TestNotNull(TEXT("Replay camera"), Camera.Get()))
                    return true;
                // 相机放在梯子正面偏左或偏右的外侧，与当前绕入侧同边，避免梯体遮挡角色绕栏路径
                const FVector Eye = Transform.TransformPosition(FVector(-500, Left ? 395 : -395, 225));
                // 焦点对准梯子中下部核心区域
                const FVector Focus = Transform.TransformPosition(FVector(15, 0, 180));
                Camera->SetActorLocationAndRotation(Eye, (Focus - Eye).Rotation());
                // 设置 66 度视野角并切换玩家视口到该相机
                Camera->GetCameraComponent()->SetFieldOfView(66);
                PC->SetViewTarget(Camera.Get());
            }
            // 强制骨骼网格体每帧更新骨骼变换，保证手部 Socket 位置测量准确
            Pawn->GetMesh()->VisibilityBasedAnimTickOption =
                EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            // 计算面向梯子背面的朝向（即梯子前向的反方向）
            FRotator Facing = (-Ladder->GetActorForwardVector()).Rotation();
            // 传送角色到梯子背面：跑动变体放在后方 165cm 处留出助跑距离，站立变体放在 100cm 处；左右偏离中心 62cm
            Pawn->SetActorLocationAndRotation(
                Transform.TransformPosition(FVector(Running ? 165 : 100, Left ? 62 : -62,
                                                    Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 3)),
                Facing, false, nullptr, ETeleportType::TeleportPhysics);
            // 清空残留移动速度，并将镜头朝向对齐角色正前方（微俯 -12 度）
            Pawn->GetCharacterMovement()->StopMovementImmediately();
            PC->SetControlRotation(FRotator(-12, Facing.Yaw, 0));
            // 等待 0.2 秒确保物理传送与落地完全稳定
            Time = Now + .2f;
            break;
        }
        // 阶段 1：等待落地稳定后，若为奔跑变体则按住 W 开始向梯子背面助跑
        case 1:
            if (Now < Time || !Pawn->GetCharacterMovement()->IsMovingOnGround())
                return false;
            if (Running)
                Key(EKeys::W, true);
            break;
        // 阶段 2：奔跑变体跑至距离梯子背面 <= 105cm 时（站立变体则立即），按一次 E 触发背面绕侧上梯
        case 2:
            if (Running && Local.X > 105)
                return false;
            Key(EKeys::E, true);
            Key(EKeys::E, false);
            break;
        // 阶段 3：等待进入 Entering 状态，立即校验选中的 GA 时间轴名与实际播放的重定向 Manny 动画序列名
        case 3: {
            if (Climb->State != ELadderState::Entering)
                return false;
            // 已经触发上梯后释放前进键 W
            Key(EKeys::W, false);
            // 拼接期望的动作名：Start_BottomBack_{Left|Right}[_Run]
            const FString Side = Left ? TEXT("Left") : TEXT("Right");
            const FName Expected(*(TEXT("Start_BottomBack_") + Side + (Running ? TEXT("_Run") : TEXT(""))));
            // 断言：按 E 后梯子组件准确选择了对应侧别与静/跑模式的入梯时间轴
            Test->TestEqual(TEXT("GA timeline selected via E"), Climb->Action, Expected);
            // 读取当前播放蒙太奇引用的首段动画资源，并与期望的 Manny 重定向动画序列名比对
            const auto *Montage = Pawn->GetMesh()->GetAnimInstance()->GetCurrentActiveMontage();
            const FString Sequence = FString(TEXT("Manny_A_Hun_Ladder_StartUp_Turn_")) +
                                     (Left ? TEXT("L_") : TEXT("R_")) +
                                     (Running ? TEXT("RunStart") : TEXT("IdleStart"));
            Test->TestTrue(TEXT("Playing expected Manny sequence"),
                           Montage && Montage->GetFirstAnimReference() &&
                               Montage->GetFirstAnimReference()->GetName() == Sequence);
            // 输出本变体触发的动作与动画序列日志
            UE_LOG(LogTemp, Display, TEXT("Ladder entry %s played %s"), *Expected.ToString(), *Sequence);
            // 重置绕栏穿越监测标志和稳定计时器，准备在阶段 4 观测绕行轨迹与最终落位
            bCrossed = false;
            Time = 0;
            break;
        }
        // 阶段 4：监测绕侧路径不穿模（必须从梯子立柱外侧 |Y| > 45cm 绕过），并在进入 Holding 稳定后校验最终手位、朝向与横档落点
        case 4:
            // 当角色正处于进入动画中且穿过梯子所在平面（|Local.X| < 12cm）时，记录绕过标志并断言位于立柱外侧（不穿梯身）
            if (Climb->State == ELadderState::Entering && FMath::Abs(Local.X) < 12)
            {
                bCrossed = true;
                Test->TestTrue(TEXT("Pass outside ladder rail"), FMath::Abs(Local.Y) > 45);
            }
            // 等待绕行上梯动画结束并切换到 Holding 状态
            if (Climb->State != ELadderState::Holding)
                return false;
            // 首次进入 Holding 时设置 0.35 秒稳定等待，让抓握待机姿态混合到位
            if (!Time)
                Time = Now + .35f;
            if (Now < Time)
                return false;
            // 断言：整个绕入过程确实穿过了梯子平面外侧
            Test->TestTrue(TEXT("Passed around the side"), bCrossed);
            // 断言：4 种背面绕入动作结束后都应衔接左手高位待机（IdleL）以匹配重定向终点姿态
            Test->TestEqual(TEXT("High hand matches retargeted final poses"), Climb->Action, FName(TEXT("IdleL")));
            // 断言：在左手高位待机下，左手手腕世界 Z 确实比右手高出 30cm 以上（约差一档）
            Test->TestTrue(TEXT("Left hand settles one rung above right"),
                           Pawn->GetMesh()->GetSocketLocation(TEXT("hand_l")).Z -
                                   Pawn->GetMesh()->GetSocketLocation(TEXT("hand_r")).Z >
                               30);
            // 断言：角色已完成 180 度转身，当前正朝向梯子正面（前向点积 > 0.99）
            Test->TestTrue(TEXT("Ended facing ladder"),
                           Pawn->GetActorForwardVector().Dot(Ladder->GetActorForwardVector()) > .99f);
            // 断言：角色已精确落定在有效中间横档上（0 < Step < Steps），且胶囊中心与 Hold(Step) + 胶囊半高 + 2cm 的三维误差小于 2cm
            Test->TestTrue(TEXT("Settled at rung"),
                           Climb->Step > 0 && Climb->Step < Ladder->Steps &&
                               (Pawn->GetActorLocation() - Ladder->Hold(Climb->Step) -
                                FVector::UpVector * (Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2))
                                       .Size() < 2);
            // 按住 S 键滑下梯子以复位，准备开始下一个变体
            Key(EKeys::S, true);
            break;
        // 阶段 5：等待安全下梯并恢复地面行走，然后推进到下一个 Variant；全部 4 组测完后清理相机并结束测试
        case 5:
            if (Climb->State != ELadderState::Ground || !Pawn->GetCharacterMovement()->IsMovingOnGround())
                return false;
            // 落地后松开 S 键
            Key(EKeys::S, false);
            // 推进到下一个入梯变体，并将阶段重置回 0
            ++Variant;
            Phase = 0;
            // 若 4 组变体全部完成且之前生成过录像相机，将视角归还角色并销毁临时相机
            if (Variant == 4 && Camera.IsValid())
            {
                PC->SetViewTarget(Pawn);
                Camera->Destroy();
            }
            // Variant == 4 时返回 true 结束测试，否则继续测下一个变体
            return Variant == 4;
        }
        // 推进到本变体的下一阶段，并将单阶段超时设为 8 秒
        ++Phase;
        Deadline = Now + 8.f;
        return false;
    }

  private:
    // 所属自动化测试实例指针
    FAutomationTestBase *Test;
    // 目标训练梯子弱指针
    TWeakObjectPtr<ALadderActor> Ladder;
    // 抓拍模式用的临时侧视相机弱指针
    TWeakObjectPtr<ACameraActor> Camera;
    // Phase: 当前阶段(0~5)；Variant: 当前变体索引(0~3)；Frame: 截图帧计数器
    int32 Phase = 0, Variant = 0, Frame = 0;
    // Time: 阶段等待时间戳；Deadline: 当前阶段超时截止时间
    float Time = 0, Deadline = 0;
    // 记录角色在进入动画期间是否观测到从梯柱外侧绕过梯子平面
    bool bCrossed = false;
};
} // namespace
// 注册梯子背面入梯 4 变体自动化测试："PhantomZeroAction.Traversal.LadderEntryVariants"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLadderEntryTest, "PhantomZeroAction.Traversal.LadderEntryVariants",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
// 测试入口：将 FPlayLadderEntries 潜伏命令排入队列
bool FLadderEntryTest::RunTest(const FString &Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FPlayLadderEntries(this));
    return true;
}
// 结束 WITH_DEV_AUTOMATION_TESTS 条件编译块
#endif
