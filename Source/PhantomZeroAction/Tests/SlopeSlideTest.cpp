// 仅在启用开发自动化测试的构建中编译此测试文件
#if WITH_DEV_AUTOMATION_TESTS
// 引入项目玩家角色类头文件（包含 SlopeSlide 滑沙组件）
#include "Core/PBZPlayerCharacter.h"
// 引入斜坡滑沙（SlopeSlide）组件头文件（提供 ESlopeSlideState、CurrentSpeed、LateralOffset、SetSteerInput、CurrentGroundClearance 等成员）
#include "Traversal/SlopeSlide/SlopeSlideComponent.h"
// 引入相机 Actor 头文件，用于抓拍模式创建追踪机位
#include "Camera/CameraActor.h"
// 引入相机组件头文件，用于设置视场角（FOV）
#include "Camera/CameraComponent.h"
// 引入骨骼网格体组件头文件，用于强制刷新骨骼并采样左脚前掌贴地间隙
#include "Components/SkeletalMeshComponent.h"
// 引入全局引擎指针头文件
#include "Engine/Engine.h"
// 引入游戏视口客户端头文件，用于获取 UWorld
#include "Engine/GameViewportClient.h"
// 引入角色移动组件头文件，用于判断是否落地及清零初速度
#include "GameFramework/CharacterMovementComponent.h"
// 引入玩家控制器头文件，用于控制视角与注入模拟按键
#include "GameFramework/PlayerController.h"
// 引入模拟按键事件参数结构体头文件
#include "InputKeyEventArgs.h"
// 引入 Unreal 自动化测试框架核心头文件
#include "Misc/AutomationTest.h"
// 引入截图请求接口头文件（FScreenshotRequest）
#include "UnrealClient.h"

// 匿名命名空间：封装两条滑沙赛道测试命令（1. 平缓冲出型长沙道；2. 断崖飞跃型跳台沙道）
namespace
{
// 赛道 1 潜伏测试命令（沙漠 30 度长沙槽自动滑沙 + 左右切弯 + 底部起身冲刺收尾）：
// 验证角色在 18.51 米沙丘顶台沿 +Y 奔跑自动触发滑沙（无需按 E），高速下滑超过 1300cm/s，
// 滑行中响应左右转向输入完成 S 形切弯且双脚贴合 30 度沙面，最终沿底部平缓冲出区起身冲刺（GroundExiting）并端正落地
class FSlopeSlideRunOutRoute : public IAutomationLatentCommand
{
  public:
    // 构造函数：保存所属测试对象指针
    explicit FSlopeSlideRunOutRoute(FAutomationTestBase *InTest) : Test(InTest)
    {
    }

    // 每帧推进 4 阶段状态机（Phase 0: 放沙丘顶 -> Phase 1: 跑动自动入沙 -> Phase 2: 切弯采样并验收 -> Phase 3: 收尾清理）
    bool Update() override
    {
        // 获取当前游戏世界、本地玩家控制器与玩家角色 Pawn
        UWorld *World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto *PC = World ? World->GetFirstPlayerController() : nullptr;
        auto *Pawn = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
        if (!Pawn)
        {
            Test->AddError(TEXT("Expected PBZPlayerCharacter pawn"));
            return true;
        }

        // 获取移动组件与斜坡滑沙组件
        auto *Move = Pawn->GetCharacterMovement();
        auto *Slope = Pawn->SlopeSlide.Get();
        // 获取当前游戏时间（秒）
        const float Now = World->TimeSeconds;
        // 模拟按键输入 Lambda：Press=true 按下，false 抬起
        const auto Key = [PC](FKey K, bool Press) {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, Press ? IE_Pressed : IE_Released, Press ? 1 : 0));
        };

        // 阶段超时保护（16 秒）：超时输出阶段、坐标、状态、动作和当前速度，并释放 W/A/D 按键
        if (Phase > 0 && Now > Deadline)
        {
            Test->AddError(FString::Printf(TEXT("SlopeSlide phase %d timeout at %s (State=%d Action=%s Speed=%.0f)"),
                                           Phase, *Pawn->GetActorLocation().ToCompactString(), int32(Slope->State),
                                           *Slope->Action.ToString(), Slope->CurrentSpeed));
            Key(EKeys::W, false);
            Key(EKeys::A, false);
            Key(EKeys::D, false);
            return true;
        }

        // 监听滑沙状态变化：每次切换状态时打印帧号、位置、速度与横向偏移量日志
        if (Slope->State != LastState)
        {
            LastState = Slope->State;
            UE_LOG(LogTemp, Display, TEXT("SLOPESLIDE_STATE State=%d Action=%s Frame=%d Pos=%s Speed=%.0f Lat=%.1f"),
                   int32(Slope->State), *Slope->Action.ToString(), Frame,
                   *Pawn->GetActorLocation().ToCompactString(), Slope->CurrentSpeed, Slope->LateralOffset);
        }

        // 检查命令行是否开启平缓沙道抓拍（-SlopeSlideCapture）
        const bool Capture = FParse::Param(FCommandLine::Get(), TEXT("SlopeSlideCapture"));
        if (Capture)
        {
            // 首次抓拍时生成 72 度广角追踪相机并切换视口
            if (!Camera.IsValid())
            {
                Camera = World->SpawnActor<ACameraActor>();
                if (!Test->TestNotNull(TEXT("Capture camera"), Camera.Get()))
                    return true;
                Camera->GetCameraComponent()->SetFieldOfView(72.f);
                PC->SetViewTarget(Camera.Get());
            }
            const FVector P = Pawn->GetActorLocation();
            FVector TargetEye, TargetFocus;
            if (Phase <= 1)
            {
                // 沙丘顶助跑入槽视角：从后上方俯瞰角色迈入 30 度长沙槽
                TargetEye = P + FVector(120.f, -310.f, 195.f);
                TargetFocus = P + FVector(0.f, 200.f, -35.f);
            }
            else if (Slope->State == ESlopeSlideState::GroundExiting || Phase >= 3)
            {
                // 底部平地冲出收尾视角：略向右侧拉出以清晰呈现站立起身冲刺姿态
                TargetEye = P + FVector(210.f, -260.f, 130.f);
                TargetFocus = P + FVector(0.f, 120.f, 30.f);
            }
            else
            {
                // 沙槽内部紧贴 3/4 后追视角：X 偏移仅 +125cm，确保始终位于 540cm 宽沙槽内部不被两侧沙壁遮挡
                TargetEye = P + FVector(125.f, -280.f, 195.f);
                TargetFocus = P + FVector(0.f, 180.f, -45.f);
            }
            // 第 0 帧直接就位，之后按 30fps 分轴插值（Y/Z 高速紧跟滑行下落，X 稍柔缓以凸显左右切弯动感）
            if (Frame == 0)
            {
                SmoothEye = TargetEye;
                SmoothFocus = TargetFocus;
            }
            else
            {
                constexpr float Dt = 1.f / 30.f;
                SmoothEye.X = FMath::FInterpTo(SmoothEye.X, TargetEye.X, Dt, 7.f);
                SmoothEye.Y = FMath::FInterpTo(SmoothEye.Y, TargetEye.Y, Dt, 18.f);
                SmoothEye.Z = FMath::FInterpTo(SmoothEye.Z, TargetEye.Z, Dt, 18.f);
                SmoothFocus.X = FMath::FInterpTo(SmoothFocus.X, TargetFocus.X, Dt, 9.f);
                SmoothFocus.Y = FMath::FInterpTo(SmoothFocus.Y, TargetFocus.Y, Dt, 20.f);
                SmoothFocus.Z = FMath::FInterpTo(SmoothFocus.Z, TargetFocus.Z, Dt, 20.f);
            }
            Camera->SetActorLocationAndRotation(SmoothEye, (SmoothFocus - SmoothEye).Rotation());
            // 输出连续序列帧截图（SlopeSlideFrame00000...）
            if (Phase >= 1 && !(Phase == 3 && Now >= Ready))
                FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("SlopeSlideFrame%05d"), Frame++), false,
                                                      false);
        }

        // 在核心滑沙循环（Sliding）期间，持续采集峰值速度、左右切弯范围以及左前脚掌相对沙面的最小离地间隙
        if (Slope->State == ESlopeSlideState::Sliding)
        {
            MaxSpeed = FMath::Max(MaxSpeed, Slope->CurrentSpeed);
            MinLat = FMath::Min(MinLat, Slope->LateralOffset);
            MaxLat = FMath::Max(MaxLat, Slope->LateralOffset);
            const FVector BallL = Pawn->GetMesh()->GetSocketLocation(TEXT("ball_l"));
            MinFootClearance = FMath::Min(MinFootClearance, FMath::Abs(Slope->CurrentGroundClearance(BallL)));
        }

        // 按阶段推进赛道 1 状态机
        switch (Phase)
        {
        // 阶段 0：将角色放置于 18.51 米沙漠沙丘顶平缓起步区，面向 +Y 方向的 30 度滑沙槽
        case 0:
            // 开启强制骨骼刷新，确保 ball_l 脚掌位置实时准确
            Pawn->GetMesh()->VisibilityBasedAnimTickOption =
                EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            Move->StopMovementImmediately();
            // 传送到沙丘顶平台 (-2600, 1820, 1851+98)，朝向 +Y（Yaw=90）
            Pawn->SetActorLocationAndRotation(FVector(-2600.f, 1820.f, 1851.f + 98.f), FRotator(0.f, 90.f, 0.f), false,
                                              nullptr, ETeleportType::TeleportPhysics);
            PC->SetControlRotation(FRotator(-16.f, 90.f, 0.f));
            Ready = Now + 0.25f;
            Deadline = Now + 16.f;
            Phase = 1;
            return false;

        // 阶段 1：落地后按住 W 向前奔跑，等待角色踩上斜坡自动触发 SlopeSlide（脱离 Idle）后立刻松开 W
        case 1:
            if (Now < Ready)
                return false;
            if (!bStartedRun)
            {
                if (!Move->IsMovingOnGround())
                    return false;
                bStartedRun = true;
                Key(EKeys::W, true);
                return false;
            }
            // 等待组件自动检测沙坡并离开 Idle 状态
            if (Slope->State == ESlopeSlideState::Idle)
                return false;
            bEntered = true;
            // 立即松开 W 键，确保后续底部起身冲刺（GroundExiting）完整播放而不被持续输入提前打断
            Key(EKeys::W, false);
            Phase = 2;
            return false;

        // 阶段 2：滑行中按距离段注入左/右转向测试 S 形切弯，待完成冲出落地后执行全套性能与落点断言
        case 2:
            if (Slope->State == ESlopeSlideState::Sliding)
            {
                bSlid = true;
                // 按赛道 Y 坐标分段施加转向输入，演示流畅的 A/D 横向切弯：
                // Y 在 (2800, 3500) 向左切弯（-0.75），Y 在 [3500, 4300) 向右切弯（+0.75），其余段回中（0）
                const float Y = Pawn->GetActorLocation().Y;
                if (Y > 2800.f && Y < 3500.f)
                    Slope->SetSteerInput(-0.75f);
                else if (Y >= 3500.f && Y < 4300.f)
                    Slope->SetSteerInput(0.75f);
                else
                    Slope->SetSteerInput(0.f);
            }
            else if (Slope->State == ESlopeSlideState::GroundExiting)
            {
                // 进入平地起身退出态后归零转向输入并标记命中 GroundExiting
                Slope->SetSteerInput(0.f);
                bExitedRun = true;
            }

            // 滑沙尚未结束或尚未回到地面行走时继续等待
            if (Slope->Active() || !Move->IsMovingOnGround())
                return false;

            // 输出完成汇总日志（落点、旋转、峰值速度、左右切弯范围、脚掌最小离地间隙与三阶段命中标志）
            UE_LOG(LogTemp, Display,
                   TEXT("SLOPESLIDE_COMPLETE at %s rot=%s | MaxSpeed=%.0f Lat=[%.1f..%.1f] FootGap=%.2f cm | "
                        "Phases=(Enter=%d Slide=%d ExitRun=%d) Frame=%d"),
                   *Pawn->GetActorLocation().ToCompactString(), *Pawn->GetActorRotation().ToCompactString(), MaxSpeed,
                   MinLat, MaxLat, MinFootClearance, int32(bEntered), int32(bSlid), int32(bExitedRun), Frame);

            // 断言：自动触发进入滑沙、经历 HuaSha_Loop 滑行循环、完成底部 GroundExiting 起身冲刺
            Test->TestTrue(TEXT("Auto-entered SlopeSlide"), bEntered);
            Test->TestTrue(TEXT("Slid in HuaSha_Loop"), bSlid);
            Test->TestTrue(TEXT("Completed GroundExiting stand-up sprint"), bExitedRun);
            // 断言：加速达到高速沙漠滑沙速度（峰值速度 > 1300 cm/s）
            Test->TestTrue(TEXT("Reached high desert slide speed > 1300 cm/s"), MaxSpeed > 1300.f);
            // 断言：左右转向切弯产生了超过 100cm 的有效横向位移摆幅（MaxLat - MinLat > 100）
            Test->TestTrue(TEXT("Carved laterally with steering"), (MaxLat - MinLat) > 100.f);
            // 断言：滑行中脚掌紧贴 30 度沙坡表面（最小离地间隙 < 10cm）
            Test->TestTrue(TEXT("Feet stayed conformed to 30-deg sand slope"), MinFootClearance < 10.0);
            // 断言：冲出至底部平缓终点区（Y > 5300cm）
            Test->TestTrue(TEXT("Reached bottom flat run-out apron Y > 5300"), Pawn->GetActorLocation().Y > 5300.f);
            // 断言：稳稳落在训练场主地面（Z ~ 98 ± 12cm）且俯仰角完全回正（|Pitch| < 2 度）
            Test->TestTrue(TEXT("Grounded cleanly on floor Z ~ 98"),
                           FMath::Abs(Pawn->GetActorLocation().Z - 98.f) < 12.f);
            Test->TestTrue(TEXT("Finished upright Pitch ~ 0"), FMath::Abs(Pawn->GetActorRotation().Pitch) < 2.f);

            // 停留 0.45 秒供收尾展示
            Ready = Now + 0.45f;
            Phase = 3;
            return false;

        // 阶段 3：等待收尾期满，归还玩家视角并销毁抓拍相机
        case 3:
            if (Now < Ready)
                return false;
            if (Camera.IsValid())
            {
                PC->SetViewTarget(Pawn);
                Camera->Destroy();
            }
            return true;
        }
        return true;
    }

  private:
    // 赛道 1 抓拍相机弱引用
    TWeakObjectPtr<ACameraActor> Camera;
    // 所属自动化测试实例指针
    FAutomationTestBase *Test;
    // Phase: 当前状态机阶段(0~3)；Frame: 连续截图帧号
    int32 Phase = 0, Frame = 0;
    // Ready: 等待稳定/收尾时间戳；Deadline: 当前阶段超时时间
    float Ready = 0.f, Deadline = 0.f;
    // 平滑插值后的机位与焦点坐标
    FVector SmoothEye = FVector::ZeroVector, SmoothFocus = FVector::ZeroVector;
    // 上一帧日志记录的滑沙状态
    ESlopeSlideState LastState = ESlopeSlideState::Idle;
    // 过程里程碑标志：已开跑、已自动入沙、已进入滑行循环、已完成起身冲出
    bool bStartedRun = false, bEntered = false, bSlid = false, bExitedRun = false;
    // 实测指标：最高滑行速度（cm/s）、横向偏移最小值与最大值（cm）
    float MaxSpeed = 0.f, MinLat = 0.f, MaxLat = 0.f;
    // 实测指标：滑沙期间左前脚掌与斜坡地面的最小绝对间隙（cm）
    double MinFootClearance = TNumericLimits<double>::Max();
};

// 赛道 2 潜伏测试命令（断崖跳台滑沙 -> 5 米高崖口腾空翻转飞跃 -> 降落远端地面）：
// 验证角色在 16.53 米高的断崖沙道顶台自动入沙下滑后，抵达末端悬空崖口自动触发 CliffLaunching 腾空后空翻飞跃，
// 飞行最高点高于 630cm（越过 5 米高的坡口），并安全落至坡道前方的训练场地面（Y > 4250, Z ~ 98）
class FSlopeSlideCliffLaunchRoute : public IAutomationLatentCommand
{
  public:
    // 构造函数：保存所属测试对象指针
    explicit FSlopeSlideCliffLaunchRoute(FAutomationTestBase *InTest) : Test(InTest)
    {
    }

    // 每帧推进赛道 2 的 4 阶段状态机（Phase 0 ~ Phase 3）
    bool Update() override
    {
        // 获取当前游戏世界、本地玩家控制器与玩家角色 Pawn
        UWorld *World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto *PC = World ? World->GetFirstPlayerController() : nullptr;
        auto *Pawn = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
        if (!Pawn)
        {
            Test->AddError(TEXT("Expected PBZPlayerCharacter pawn"));
            return true;
        }

        // 获取移动组件与斜坡滑沙组件
        auto *Move = Pawn->GetCharacterMovement();
        auto *Slope = Pawn->SlopeSlide.Get();
        const float Now = World->TimeSeconds;
        // 模拟按键输入 Lambda
        const auto Key = [PC](FKey K, bool Press) {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, Press ? IE_Pressed : IE_Released, Press ? 1 : 0));
        };

        // 超时保护（14 秒）：超时报错并释放 W 键
        if (Phase > 0 && Now > Deadline)
        {
            Test->AddError(FString::Printf(TEXT("SlopeSlideCliff phase %d timeout at %s (State=%d)"), Phase,
                                           *Pawn->GetActorLocation().ToCompactString(), int32(Slope->State)));
            Key(EKeys::W, false);
            return true;
        }

        // 每次滑沙状态变化时打印断崖赛道状态迁移日志
        if (Slope->State != LastState)
        {
            LastState = Slope->State;
            UE_LOG(LogTemp, Display, TEXT("SLOPESLIDE_CLIFF_STATE State=%d Action=%s Frame=%d Pos=%s Speed=%.0f"),
                   int32(Slope->State), *Slope->Action.ToString(), Frame,
                   *Pawn->GetActorLocation().ToCompactString(), Slope->CurrentSpeed);
        }

        // 检查命令行是否开启断崖飞跃抓拍（-SlopeSlideCliffCapture）
        const bool Capture = FParse::Param(FCommandLine::Get(), TEXT("SlopeSlideCliffCapture"));
        if (Capture)
        {
            // 首次抓拍时生成 70 度视野相机并切换视口
            if (!Camera.IsValid())
            {
                Camera = World->SpawnActor<ACameraActor>();
                if (!Test->TestNotNull(TEXT("Capture camera"), Camera.Get()))
                    return true;
                Camera->GetCameraComponent()->SetFieldOfView(70.f);
                PC->SetViewTarget(Camera.Get());
            }
            const FVector P = Pawn->GetActorLocation();
            // 滑道阶段在沙槽内紧贴跟拍；一旦进入断崖腾空（CliffLaunching）或落地收尾，向右侧拉出广侧视角展示腾空翻滚弧线
            const bool bAirLaunch = (Slope->State == ESlopeSlideState::CliffLaunching || bLaunched || Phase >= 3);
            const FVector TargetEye = bAirLaunch ? (P + FVector(340.f, -210.f, 160.f))
                                                 : (P + FVector(120.f, -290.f, 195.f));
            const FVector TargetFocus = bAirLaunch ? (P + FVector(0.f, 90.f, -15.f))
                                                   : (P + FVector(0.f, 180.f, -45.f));
            // 第 0 帧直接对齐，之后按 30fps 平滑插值跟随
            if (Frame == 0)
            {
                SmoothEye = TargetEye;
                SmoothFocus = TargetFocus;
            }
            else
            {
                constexpr float Dt = 1.f / 30.f;
                SmoothEye = FMath::VInterpTo(SmoothEye, TargetEye, Dt, 12.f);
                SmoothFocus = FMath::VInterpTo(SmoothFocus, TargetFocus, Dt, 14.f);
            }
            Camera->SetActorLocationAndRotation(SmoothEye, (SmoothFocus - SmoothEye).Rotation());
            // 输出断崖赛道序列帧截图（SlopeCliffFrame00000...）
            if (Phase >= 1 && !(Phase == 3 && Now >= Ready))
                FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("SlopeCliffFrame%05d"), Frame++), false,
                                                      false);
        }

        // 推进赛道 2 状态机
        switch (Phase)
        {
        // 阶段 0：将角色放置于 16.53 米高的断崖滑沙跳台顶端 (-4200, 1820, 1653+98)，面朝 +Y
        case 0:
            Pawn->GetMesh()->VisibilityBasedAnimTickOption =
                EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            Move->StopMovementImmediately();
            Pawn->SetActorLocationAndRotation(FVector(-4200.f, 1820.f, 1653.f + 98.f), FRotator(0.f, 90.f, 0.f), false,
                                              nullptr, ETeleportType::TeleportPhysics);
            PC->SetControlRotation(FRotator(-16.f, 90.f, 0.f));
            Ready = Now + 0.25f;
            Deadline = Now + 14.f;
            Phase = 1;
            return false;

        // 阶段 1：落地稳定后按 W 向前助跑，触发自动滑沙入槽后释放 W
        case 1:
            if (Now < Ready)
                return false;
            if (!bStartedRun)
            {
                if (!Move->IsMovingOnGround())
                    return false;
                bStartedRun = true;
                Key(EKeys::W, true);
                return false;
            }
            if (Slope->State == ESlopeSlideState::Idle)
                return false;
            bEntered = true;
            Key(EKeys::W, false);
            Phase = 2;
            return false;

        // 阶段 2：监测滑行与 CliffLaunching 断崖腾空翻转及其最高高度 PeakLaunchZ，等待安全着陆后执行全部断言
        case 2:
            if (Slope->State == ESlopeSlideState::Sliding)
                bSlid = true;
            else if (Slope->State == ESlopeSlideState::CliffLaunching)
            {
                bLaunched = true;
                // 持续更新腾空飞跃阶段达到的最大世界 Z 高度
                PeakLaunchZ = FMath::Max(PeakLaunchZ, Pawn->GetActorLocation().Z);
            }
            // 尚未触发腾空、滑沙组件仍未释放或尚未落回地面行走时继续等待
            if (!bLaunched || Slope->Active() || !Move->IsMovingOnGround())
                return false;

            // 输出断崖滑沙完成总结日志
            UE_LOG(LogTemp, Display,
                   TEXT("SLOPESLIDE_CLIFF_COMPLETE at %s | PeakLaunchZ=%.1f | Phases=(Enter=%d Slide=%d Launch=%d) Frame=%d"),
                   *Pawn->GetActorLocation().ToCompactString(), PeakLaunchZ, int32(bEntered), int32(bSlid),
                   int32(bLaunched), Frame);

            // 断言：完整经历自动入沙、坡道下滑与崖口腾空翻转起飞
            Test->TestTrue(TEXT("CliffLaunch auto-entered"), bEntered);
            Test->TestTrue(TEXT("CliffLaunch slid down ramp"), bSlid);
            Test->TestTrue(TEXT("CliffLaunch triggered aerial launch flip"), bLaunched);
            // 断言：腾空弧线最高点高于 630cm（清晰高出 5 米高的坡口边缘）
            Test->TestTrue(TEXT("Launched cleanly above 5m lip Z > 630"), PeakLaunchZ > 630.f);
            // 断言：飞跃后远落在断崖沙坡前方空地（Y > 4250cm），且稳稳站回主地板（Z ~ 98 ± 12cm）
            Test->TestTrue(TEXT("Landed past cliff launch ramp Y > 4250"), Pawn->GetActorLocation().Y > 4250.f);
            Test->TestTrue(TEXT("Landed on floor Z ~ 98"), FMath::Abs(Pawn->GetActorLocation().Z - 98.f) < 12.f);

            // 停留 0.45 秒供收尾展示
            Ready = Now + 0.45f;
            Phase = 3;
            return false;

        // 阶段 3：等待收尾停留结束，恢复默认视角并销毁临时相机
        case 3:
            if (Now < Ready)
                return false;
            if (Camera.IsValid())
            {
                PC->SetViewTarget(Pawn);
                Camera->Destroy();
            }
            return true;
        }
        return true;
    }

  private:
    // 赛道 2 抓拍相机弱引用
    TWeakObjectPtr<ACameraActor> Camera;
    // 所属自动化测试实例指针
    FAutomationTestBase *Test;
    // Phase: 当前状态机阶段(0~3)；Frame: 连续截图帧号
    int32 Phase = 0, Frame = 0;
    // Ready: 稳定/收尾等待时间戳；Deadline: 当前阶段超时时间戳
    float Ready = 0.f, Deadline = 0.f;
    // 平滑插值后的机位与注视焦点
    FVector SmoothEye = FVector::ZeroVector, SmoothFocus = FVector::ZeroVector;
    // 上一帧日志记录的状态
    ESlopeSlideState LastState = ESlopeSlideState::Idle;
    // 里程碑布尔标记：已开跑、已自动入沙、已下滑、已触发断崖腾空飞跃
    bool bStartedRun = false, bEntered = false, bSlid = false, bLaunched = false;
    // 断崖腾空阶段记录到的最高世界 Z 坐标（cm）
    float PeakLaunchZ = 0.f;
};
} // namespace

// 注册赛道 1（长沙道平缓冲出）自动化测试："PhantomZeroAction.Traversal.PlaySlopeSlideRunOut"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlopeSlideTest, "PhantomZeroAction.Traversal.PlaySlopeSlideRunOut",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
// 赛道 1 测试入口
bool FSlopeSlideTest::RunTest(const FString &Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FSlopeSlideRunOutRoute(this));
    return true;
}

// 注册赛道 2（断崖跳台腾空飞跃）自动化测试："PhantomZeroAction.Traversal.PlaySlopeSlideCliffLaunch"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlopeSlideCliffLaunchTest, "PhantomZeroAction.Traversal.PlaySlopeSlideCliffLaunch",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
// 赛道 2 测试入口
bool FSlopeSlideCliffLaunchTest::RunTest(const FString &Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FSlopeSlideCliffLaunchRoute(this));
    return true;
}
// 结束 WITH_DEV_AUTOMATION_TESTS 条件编译块
#endif
