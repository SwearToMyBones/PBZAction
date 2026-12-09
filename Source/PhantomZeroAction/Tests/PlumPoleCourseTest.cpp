// 仅在启用开发自动化测试的构建中编译此测试文件
#if WITH_DEV_AUTOMATION_TESTS

// 引入 Unreal 自动化测试框架核心头文件
#include "Misc/AutomationTest.h"
// 引入项目玩家角色类头文件（包含梅花桩组件 PlumPoleTraversal 等成员）
#include "Core/PBZPlayerCharacter.h"
// 引入梅花桩翻越组件头文件（提供 EPlumPoleState 状态枚举、舞狮头切换、桩上攻击/受击接口等）
#include "Traversal/PlumPole/PlumPoleTraversalComponent.h"
// 引入梅花桩场景 Actor 头文件（提供 PoleId、Radius、GetStandPoint() 等梅花桩几何信息）
#include "Traversal/PlumPole/PlumPoleActor.h"
// 引入胶囊体组件头文件，用于根据胶囊半高反推角色脚底世界坐标
#include "Components/CapsuleComponent.h"
// 引入角色移动组件头文件，用于检查角色是否处于地面行走状态
#include "GameFramework/CharacterMovementComponent.h"
// 引入玩家控制器头文件，用于设置视角旋转并注入模拟按键输入
#include "GameFramework/PlayerController.h"
// 引入动画实例头文件，用于读取当前激活播放的蒙太奇
#include "Animation/AnimInstance.h"
// 引入动画蒙太奇头文件，用于提取蒙太奇内部引用的原始动画序列名
#include "Animation/AnimMontage.h"
// 引入全局引擎指针头文件
#include "Engine/Engine.h"
// 引入游戏视口客户端头文件，用于获取运行世界 UWorld
#include "Engine/GameViewportClient.h"
// 引入世界对象头文件，用于读取游戏时间 GetTimeSeconds()
#include "Engine/World.h"
// 引入模拟输入按键事件参数结构体（FInputKeyEventArgs）头文件
#include "InputKeyEventArgs.h"
// 引入截图请求接口（FScreenshotRequest）头文件，支持录制测试过程帧序列
#include "UnrealClient.h"

// 匿名命名空间：封装梅花桩测试路线数据结构与潜伏执行命令，避免污染全局符号
namespace
{
// 描述梅花桩测试流程中的单一步骤（从当前位置/木桩执行一次跳跃、翻越或落地退出）
struct FCourseStep
{
    // 本步骤需要模拟按下的按键（如 W 前进跳桩、SpaceBar 下桩、LeftShift 远距离空翻）
    FKey Key;
    // 按键前设置的控制器偏航角（Yaw，单位度），决定角色朝哪个方向选桩或下桩
    float Yaw;
    // 期望触发并进入的梅花桩飞行/过渡状态（如 Entry、NearJump、FarFlip、Dismount、PlatformExit）
    EPlumPoleState Flight;
    // 期望到达的目标木桩 ID（如 "P01"）；若为 NAME_None 表示本次动作应落回地面/平台而非停在桩上
    FName Destination;
    // 可选的期望 2D 坐标（X, Y）：当多根木桩共享同一个 PoleId（如 P05）时，用于精确区分具体落在哪一根桩上
    TOptional<FVector2D> Position = {};
};

// 梅花桩完整路线自动化潜伏测试命令：
// 逐帧驱动角色在 L_TraversalTest 关卡中依次完成 11 步梅花桩动作（含上桩、下桩、重上、近跳、远翻、平台脱离），
// 并支持通过命令行开关扩展验证：舞狮头形态（-PlumPoleLionHead）、桩上实时切换舞狮头（-PlumPoleToggle）、
// 跳桩攻击退出（-PlumPoleAttackExit）、长按移动连跳（-PlumPoleHeldMove）以及逐帧截图（-PlumPoleCapture）
class FPlayPoleCourse : public IAutomationLatentCommand
{
  public:
    // 构造函数：保存测试对象指针用于断言和报错
    explicit FPlayPoleCourse(FAutomationTestBase *InTest) : Test(InTest)
    {
    }
    // 每帧回调：执行当前步骤（Index）对应的阶段（Phase 0: 准备/发键 -> Phase 1: 释放/校验起跳 -> Phase 2: 校验落桩/落地）
    virtual bool Update() override
    {
        // 从游戏视口获取当前运行的世界
        UWorld *World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        // 获取第一个本地玩家控制器
        APlayerController *PC = World ? World->GetFirstPlayerController() : nullptr;
        // 获取当前玩家控制的角色并转为 APBZPlayerCharacter
        APBZPlayerCharacter *Pawn = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
        // 若未找到玩家角色，说明未在正确测试地图/视口运行，直接报错并结束测试
        if (!Pawn)
        {
            Test->AddError(TEXT("Run in L_TraversalTest with a local game viewport and BP_PBZPlayerCharacter"));
            return true;
        }
        // 获取角色身上的梅花桩翻越组件
        UPlumPoleTraversalComponent *Pole = Pawn->PlumPoleTraversal;
        // 仅在整场测试最开始的第一帧（步骤 0 且阶段 0）执行一次性初始化检查与配置
        if (Index == 0 && Phase == 0)
        {
            // 断言：游戏初始默认必须处于普通形态（未开启舞狮头标记，且未挂载舞狮头骨骼网格体组件）
            if (!Test->TestTrue(TEXT("Game begins in normal form"), !Pole->bHasLionHead && !Pole->LionHead))
                return true;
            // 若命令行传入 -PlumPoleLionHead，则启用舞狮头形态以测试舞狮专属动作与桩上战斗流程
            if (FParse::Param(FCommandLine::Get(), TEXT("PlumPoleLionHead")))
                Pole->SetLionHeadEnabled(true);
            // 强制骨骼网格体每帧始终更新姿势与刷新骨骼变换，确保即使在无头/离屏渲染模式下脚踝/脚掌 Socket 坐标也实时准确
            Pawn->GetMesh()->VisibilityBasedAnimTickOption =
                EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
        }
        // 拷贝当前步骤配置，允许根据命令行模式对其进行局部覆盖而不改动常量表 Steps
        FCourseStep Step = Steps[Index];
        // 若命令行传入 -PlumPoleAttackExit 且当前处于步骤 1（默认是按空格下桩），则改测鼠标左键触发“跳桩攻击退出（JumpOutAttack）”
        if (Index == 1 && FParse::Param(FCommandLine::Get(), TEXT("PlumPoleAttackExit")))
        {
            // 将输入按键改为鼠标左键
            Step.Key = EKeys::LeftMouseButton;
            // 将期望飞行状态改为跳桩攻击退出
            Step.Flight = EPlumPoleState::JumpOutAttack;
        }
        // 步骤 6 是远距离空翻（FarFlip）：舞狮头形态下改用空格键（SpaceBar）触发，普通形态按配置使用 LeftShift
        const FKey Input = Index == 6 && Pole->bHasLionHead ? EKeys::SpaceBar : Step.Key;
        // 读取当前游戏世界时间（秒）
        const float Now = World->GetTimeSeconds();
        // 若命令行传入 -PlumPoleCapture，则每帧请求一张不带 UI 的连续编号截图用于离线合成视频
        if (FParse::Param(FCommandLine::Get(), TEXT("PlumPoleCapture")))
        {
            const FString File = FString::Printf(TEXT("PoleFrame%05d"), CaptureFrame++);
            FScreenshotRequest::RequestScreenshot(File, false, false);
        }
        // 按当前步骤的子阶段（Phase 0 / 1 / 2）驱动状态机
        switch (Phase)
        {
        // 阶段 0：等待节拍间隔、运行可选的桩上切换/战斗测试、校验站桩姿态与脚部贴合度，然后调整镜头朝向并按下本步输入键
        case 0:
            // 若尚未到达设定的等待时间 NextTime，本帧不做操作，下一帧继续等待
            if (Now < NextTime)
                return false;
            // 分支测试（-PlumPoleToggle）：在刚站上 P01 后（Index == 1），测试原地连续按 H 键切换舞狮头（关 -> 开 -> 关）
            if (Index == 1 && TogglePhase < 3 && FParse::Param(FCommandLine::Get(), TEXT("PlumPoleToggle")))
            {
                // TogglePhase 0 期望关闭，1 期望开启，2 期望再次关闭
                const bool bExpectedHead = TogglePhase == 1;
                // 获取当前正在播放的蒙太奇及其首段动画序列引用
                auto *Active = Pawn->GetMesh()->GetAnimInstance()->GetCurrentActiveMontage();
                const auto *Clip = Active ? Active->GetFirstAnimReference() : nullptr;
                // 断言：组件布尔状态 bHasLionHead 与当前切换轮次期望一致
                Test->TestEqual(TEXT("Default normal, then H on and H off"), Pole->bHasLionHead, bExpectedHead);
                // 断言：舞狮头饰品组件的存在性（IsValid）同步跟随手动切换
                Test->TestEqual(TEXT("Accessory follows manual toggle"), IsValid(Pole->LionHead.Get()), bExpectedHead);
                // 断言：原地切换形态不得破坏当前站桩状态、左脚支撑侧以及目标木桩 P01
                Test->TestTrue(TEXT("Toggle preserves support and target"),
                               Pole->State == EPlumPoleState::Perched && Pole->bLeftSupport && Pole->TargetPole &&
                                   Pole->TargetPole->PoleId == TEXT("P01"));
                // 断言：待机动画片段已原地热切换为对应的舞狮版本（_B_Battle_Idle_L）或普通版本（Battle_Idle_L）
                Test->TestTrue(TEXT("Idle variant switches in place"),
                               Clip && Clip->GetName().Contains(bExpectedHead ? TEXT("LionHead_B_Battle_Idle_L")
                                                                              : TEXT("LionHead_Battle_Idle_L")));
                // 完成第 3 次检查（普通 -> 舞狮 -> 恢复普通）后，该专项测试目标达成，直接返回 true 结束测试
                if (TogglePhase == 2)
                    return true;
                // 模拟一次完整的 H 键按下与抬起，触发形态切换
                PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::H, IE_Pressed, 1));
                PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::H, IE_Released, 0));
                // 等待 0.8 秒让切换过渡动画稳定后再验证下一轮 TogglePhase
                NextTime = Now + 0.8f;
                // 推进切换轮次计数
                ++TogglePhase;
                return false;
            }
            // 分支测试（舞狮头桩上战斗动作）：开启舞狮头且处于 P01（Index == 1）时，依次测试 4 次桩上站立动作（左支撑攻击、左支撑受击、右支撑攻击、右支撑受击）
            if (Index == 1 && Pole->bHasLionHead && CombatStep < 4)
            {
                // 若前一个攻击/受击动作尚未结束返回到站桩态（Perched），则继续等待（最多等 5 秒）
                if (Pole->State != EPlumPoleState::Perched)
                {
                    if (Now > NextTime + 5.f)
                    {
                        Test->AddError(TEXT("Standing action did not finish"));
                        return true;
                    }
                    return false;
                }
                // 偶数步（0, 2）测攻击，奇数步（1, 3）测受击
                const bool bAttack = CombatStep % 2 == 0;
                // 前两步（0, 1）应为左脚支撑，后两步（2, 3）在动作换脚后应为右脚支撑
                const bool bLeft = CombatStep < 2;
                // 断言：当前支撑脚一侧与预期一致
                if (!Test->TestEqual(TEXT("Standing action support side"), Pole->bLeftSupport, bLeft))
                    return true;
                // 调用对应的桩上攻击或桩上受击接口，并断言成功触发
                if (!Test->TestTrue(TEXT("Play standing action"), bAttack ? Pole->TryPoleAttack() : Pole->TryPoleHit()))
                    return true;
                // 根据动作类型和支撑脚计算期望播放的时间轴名称（Attack_L / Attack_R / Hit_L / Hit_R）
                const FName Expected =
                    bAttack ? (bLeft ? TEXT("Attack_L") : TEXT("Attack_R")) : (bLeft ? TEXT("Hit_L") : TEXT("Hit_R"));
                // 断言：组件当前激活的 Timeline 名称与预期完全匹配
                if (!Test->TestEqual(TEXT("Standing action timeline"), Pole->Timeline, Expected))
                    return true;
                // 步进到下一个桩上战斗动作，并记录当前时间用于超时监控
                ++CombatStep;
                NextTime = Now;
                return false;
            }
            // 等待第 4 个战斗动作（最终受击 Hit_R）完全播放结束并恢复为 Perched 待机态，超时 5 秒则报错
            if (Index == 1 && Pole->bHasLionHead && Pole->State != EPlumPoleState::Perched)
            {
                if (Now > NextTime + 5.f)
                {
                    Test->AddError(TEXT("Final hit did not return to idle"));
                    return true;
                }
                return false;
            }
            // 在第 0 步起步前，断言角色初始状态正稳稳站在地面上行走
            if (Index == 0 &&
                !Test->TestTrue(TEXT("Initial walking on floor"), Pawn->GetCharacterMovement()->IsMovingOnGround()))
                return true;
            // 若角色当前处于木桩单脚站立状态（Perched），检测支撑脚与抬起脚的真实骨骼空间贴合度
            if (Pole->State == EPlumPoleState::Perched)
            {
                auto *Mesh = Pawn->GetMesh();
                // 获取当前支撑脚（左脚 foot_l 或右脚 foot_r）的世界坐标
                const FVector Support = Mesh->GetSocketLocation(Pole->bLeftSupport ? TEXT("foot_l") : TEXT("foot_r"));
                // 获取当前悬空/抬起脚的世界坐标
                const FVector Free = Mesh->GetSocketLocation(Pole->bLeftSupport ? TEXT("foot_r") : TEXT("foot_l"));
                // 获取当前所站木桩顶面的标准站立参考点坐标
                const FVector Surface = Pole->TargetPole->GetStandPoint();
                // 输出桩上支撑诊断数据：时间轴名、支撑踝相对桩面高度、抬起脚高于支撑脚高度、水平偏心距
                UE_LOG(LogTemp, Display, TEXT("Pole support %s ankleHeight=%.2f freeAboveSupport=%.2f offsetXY=%.2f"),
                       *Pole->Timeline.ToString(), Support.Z - Surface.Z, Free.Z - Support.Z,
                       FVector::Dist2D(Support, Surface));
                // 断言：金鸡独立抬起的那只脚必须高于支撑脚 45cm 以上，避免双脚穿插木桩
                Test->TestTrue(TEXT("Raised foot stays clear of pole"), Free.Z - Support.Z > 45.f);
                // 断言：支撑脚踝高度位于桩顶面上方约 9cm（误差 < 12cm），且水平投影落在木桩半径范围内
                Test->TestTrue(TEXT("Support ankle rests over pole surface"),
                               FMath::Abs(Support.Z - Surface.Z - 9.f) < 12.f &&
                                   FVector::Dist2D(Support, Surface) < Pole->TargetPole->Radius);
            }
            // 若刚完成 4 步舞狮桩上战斗（CombatStep == 4），在步骤 1 下桩前暂时关闭舞狮头测试普通下桩
            if (Index == 1 && CombatStep == 4)
                Pole->SetLionHeadEnabled(false);
            // 在步骤 2 重新上桩前再重新开启舞狮头，以舞狮头形态跑完后续全部跳桩与空翻路线
            if (Index == 2 && CombatStep == 4)
                Pole->SetLionHeadEnabled(true);
            // 将控制器镜头俯仰角设为 -24 度、偏航角设为本步骤目标方向 Step.Yaw，用于引导按键对应的世界移动方向
            PC->SetControlRotation(FRotator(-24, Step.Yaw, 0));
            // 模拟按下本步骤的触发按键（W / SpaceBar / LeftShift / 鼠标左键）
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Input, IE_Pressed, 1));
            // 保持按键 0.15 秒后再进入阶段 1 进行释放与起跳检查
            NextTime = Now + 0.15f;
            Phase = 1;
            break;
        // 阶段 1：等待最短按键持续时间，处理长按连跳或助跑重上桩，然后松开按键并断言角色已进入预期的飞行状态与蒙太奇
        case 1:
            // 按键保持时长未满 0.15 秒时继续等待
            if (Now < NextTime)
                return false;
            // 分支测试（-PlumPoleHeldMove）：在步骤 0 持续按住 W 不放，验证角色上桩 P01 后会自动衔接下一次近跳（NearJump）前往 P02
            if (Index == 0 && FParse::Param(FCommandLine::Get(), TEXT("PlumPoleHeldMove")))
            {
                // 若尚未衔接进入 NearJump 且持续按住时间未满 2 秒，则继续按住 W 等待
                if (Pole->State != EPlumPoleState::NearJump && Now - NextTime < 2.f)
                    return false;
                // 松开 W 键
                PC->InputKey(FInputKeyEventArgs::CreateSimulated(Input, IE_Released, 0));
                // 断言：长按方向键成功自动连跳进入 NearJump 状态
                Test->TestEqual(TEXT("Held movement leads into next hop"), Pole->State, EPlumPoleState::NearJump);
                // 断言：长按 W 连跳的目标木桩确实是 P02
                Test->TestTrue(TEXT("Held W reaches P02"), Pole->TargetPole && Pole->TargetPole->PoleId == TEXT("P02"));
                // 该专项测试验证完毕，直接结束
                return true;
            }
            // 步骤 2 是下桩落地后重新走回木桩上桩：角色可能需要按住 W 跑一段距离才进入上桩范围，最多等待 3 秒直到离开 Grounded 状态
            if (Index == 2 && Pole->State == EPlumPoleState::Grounded && Now - NextTime < 3.f)
                return false;
            // 模拟松开本步骤的输入按键
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Input, IE_Released, 0));
            // 断言：梅花桩组件已进入本步骤期望的飞行/动作状态（Step.Flight）
            if (!Test->TestEqual(*FString::Printf(TEXT("Flight %d"), Index), Pole->State, Step.Flight))
                return true;
            // 断言：角色动画实例当前必须正在播放重定向后的对应动画蒙太奇
            if (!Test->TestNotNull(TEXT("Retargeted montage"),
                                   Pawn->GetMesh()->GetAnimInstance()->GetCurrentActiveMontage()))
                return true;
            // 等待 0.15 秒后再在阶段 2 监测动作是否结束，避免刚起跳瞬间误判
            NextTime = Now + 0.15f;
            Phase = 2;
            break;
        // 阶段 2：等待飞行/翻越时间轴结束，并根据目标类型（地面 vs 木桩）执行落点精度、状态及动画断言
        case 2:
            // 尚未到达检查延迟时间时继续等待
            if (Now < NextTime)
                return false;
            // 若角色仍处于本步的飞行状态中，检查是否超时（超过 4 秒视为卡死失败），否则继续等待
            if (Pole->State == Step.Flight)
            {
                if (Now - NextTime > 4.f)
                {
                    Test->AddError(TEXT("Traversal timeline did not finish"));
                    return true;
                }
                return false;
            }
            // 若本步是退出到地面/平台（Destination 为空），允许最多等待 4 秒直到角色真正脚踏地面
            if (Step.Destination.IsNone() && !Pawn->GetCharacterMovement()->IsMovingOnGround() && Now - NextTime < 4.f)
                return false;
            // 情况 A：本步预期落回地面/平台（如 Dismount、JumpOutAttack 或最后一步 PlatformExit）
            if (Step.Destination.IsNone())
            {
                // 断言：角色移动组件已恢复地面行走
                Test->TestTrue(TEXT("Returned to walking"), Pawn->GetCharacterMovement()->IsMovingOnGround());
                // 断言：梅花桩状态机已释放并重置回 Grounded
                Test->TestEqual(TEXT("Traversal released"), Pole->State, EPlumPoleState::Grounded);
                // 断言：骨骼网格体动画模式已恢复为常规动画蓝图（AnimationBlueprint）驱动
                Test->TestEqual(TEXT("Locomotion animation restored"), Pawn->GetMesh()->GetAnimationMode(),
                                EAnimationMode::AnimationBlueprint);
                // 断言：常规动画实例仍然有效非空
                Test->TestNotNull(TEXT("Locomotion anim instance"), Pawn->GetMesh()->GetAnimInstance());
            }
            // 情况 B：本步预期落到指定目标木桩上（Step.Destination 非空）
            else
            {
                // 断言：当前记录的目标木桩指针必须有效
                if (!Test->TestNotNull(TEXT("Target pole"), Pole->TargetPole.Get()))
                    return true;
                // 若该步骤配置了显式 2D 坐标（用于区分共享相同 PoleId "P05" 的不同木桩），断言木桩 XY 位置误差在 1cm 内
                if (Step.Position.IsSet())
                    Test->TestTrue(TEXT("Reached the expected pole with a shared PoleId"),
                        FVector2D(Pole->TargetPole->GetActorLocation()).Equals(Step.Position.GetValue(), 1.0));
                // 断言：实际到达的木桩 PoleId 与本步预期一致
                Test->TestEqual(TEXT("Reached intended pole"), Pole->TargetPole->PoleId, Step.Destination);
                // 断言：飞行结束后角色已稳定切换到桩上单脚支撑态（Perched）
                Test->TestEqual(TEXT("Stable support"), Pole->State, EPlumPoleState::Perched);
                // 计算角色胶囊体底部对应的脚底世界坐标（Actor 位置向下偏移胶囊半高 + 2cm 贴地余量）
                const FVector Foot =
                    Pawn->GetActorLocation() -
                    FVector::UpVector * (2.f + Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
                // 断言：角色脚底精确落在目标木桩站立点（GetStandPoint()）1cm 容差以内
                Test->TestTrue(TEXT("Capsule landed at stand point"),
                               Foot.Equals(Pole->TargetPole->GetStandPoint(), 1.0));
                // 获取落桩后正在循环播放的支撑待机蒙太奇及其首段原始动画资产
                auto *Playing = Pawn->GetMesh()->GetAnimInstance()->GetCurrentActiveMontage();
                const auto *Clip = Playing ? Playing->GetFirstAnimReference() : nullptr;
                // 根据当前是否为舞狮头形态选择对应的原版 PBZ 动画命名前缀
                const FString Prefix =
                    Pole->bHasLionHead ? TEXT("Manny_A_Hun_LionHead_B_") : TEXT("Manny_A_Hun_LionHead_");
                // 断言：当前播放的待机序列名称与形态（普通/舞狮头）及支撑脚（左 _L / 右 _R）严格一致
                Test->TestTrue(TEXT("Original PBZ support clip"),
                               Clip && Clip->GetName() == Prefix + (Pole->bLeftSupport ? TEXT("Battle_Idle_L")
                                                                                       : TEXT("Battle_Idle_R")));
            }
            // 若处于 -PlumPoleToggle 模式且刚完成第 0 步上桩，将视角旋至 (-12, 145, 0) 正斜前方以便清晰查看舞狮头切换效果
            if (Index == 0 && FParse::Param(FCommandLine::Get(), TEXT("PlumPoleToggle")))
                PC->SetControlRotation(FRotator(-12, 145, 0));
            // 推进到路线中的下一步骤
            ++Index;
            // 重置步骤内子阶段为 0
            Phase = 0;
            // 停顿 0.65 秒展示当前站桩/落地姿态后再执行下一步
            NextTime = Now + 0.65f;
            break;
        }
        // 当所有 11 个步骤全部执行完毕（Index 等于数组长度）时返回 true 结束测试，否则返回 false 继续下一帧
        return Index == UE_ARRAY_COUNT(Steps);
    }

  private:
    // 所属自动化测试对象指针
    FAutomationTestBase *Test;
    // Phase: 当前步骤子阶段(0/1/2)；Index: 当前步骤下标(0..10)；CombatStep: 舞狮桩上战斗子步(0..4)；
    // TogglePhase: H键切换形态轮次(0..2)；CaptureFrame: 连续截图帧号计数器
    int32 Phase = 0, Index = 0, CombatStep = 0, TogglePhase = 0, CaptureFrame = 0;
    // 用于各阶段节拍等待或超时判断的时间戳（秒）
    float NextTime = 0;
    // 预设的 11 步完整梅花桩测试路线：
    // [0] 朝 Yaw=0 按 W 从地面上桩 P01（Entry）
    // [1] 朝 Yaw=180 按 SpaceBar 下桩回地面（Dismount；-PlumPoleAttackExit 时改为左键 JumpOutAttack）
    // [2] 朝 Yaw=0 按 W 走回并重新上桩 P01（Entry）
    // [3] 朝 Yaw=-17 按 W 近跳至 P02（NearJump）
    // [4] 朝 Yaw=163 按 W 近跳回 P01（NearJump）
    // [5] 朝 Yaw=-17 按 W 再次近跳至 P02（NearJump）
    // [6] 朝 Yaw=0 按 LeftShift（舞狮头用 SpaceBar）远距离空翻至 P04（FarFlip）
    // [7] 朝 Yaw=23 按 W 近跳至第一根 P05（NearJump）
    // [8] 朝 Yaw=26 按 W 近跳至位于 (1465, 130) 的共享 ID 木桩 P05（NearJump）
    // [9] 朝 Yaw=-32 按 W 近跳至位于 (1705, -20) 的共享 ID 木桩 P05（NearJump）
    // [10] 朝 Yaw=-4 按 W 脱离梅花桩落到终点平台（PlatformExit）
    const FCourseStep Steps[11] = {{EKeys::W, 0, EPlumPoleState::Entry, TEXT("P01")},
                                  {EKeys::SpaceBar, 180, EPlumPoleState::Dismount, NAME_None},
                                  {EKeys::W, 0, EPlumPoleState::Entry, TEXT("P01")},
                                  {EKeys::W, -17, EPlumPoleState::NearJump, TEXT("P02")},
                                  {EKeys::W, 163, EPlumPoleState::NearJump, TEXT("P01")},
                                  {EKeys::W, -17, EPlumPoleState::NearJump, TEXT("P02")},
                                  {EKeys::LeftShift, 0, EPlumPoleState::FarFlip, TEXT("P04")},
                                  {EKeys::W, 23, EPlumPoleState::NearJump, TEXT("P05")},
                                  {EKeys::W, 26, EPlumPoleState::NearJump, TEXT("P05"), FVector2D(1465,130)},
                                  {EKeys::W, -32, EPlumPoleState::NearJump, TEXT("P05"), FVector2D(1705,-20)},
                                  {EKeys::W, -4, EPlumPoleState::PlatformExit, NAME_None}};
};
} // namespace

// 注册梅花桩全流程自动化测试："PhantomZeroAction.Traversal.PlayCourse"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlumPoleCourseTest, "PhantomZeroAction.Traversal.PlayCourse",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
// 测试入口：向自动化引擎排入 FPlayPoleCourse 潜伏命令
bool FPlumPoleCourseTest::RunTest(const FString &Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FPlayPoleCourse(this));
    return true;
}

// 结束 WITH_DEV_AUTOMATION_TESTS 条件编译块
#endif
