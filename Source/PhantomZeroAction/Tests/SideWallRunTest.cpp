// 仅在启用开发自动化测试的构建中编译此测试文件
#if WITH_DEV_AUTOMATION_TESTS
// 引入梯子攀爬组件头文件（本测试先爬梯登上高台，再起跑衔接侧墙跑）
#include "Traversal/Ladder/LadderTraversalComponent.h"
// 引入项目玩家角色类头文件（包含 LadderTraversal 和 SideWallRun 组件）
#include "Core/PBZPlayerCharacter.h"
// 引入侧面跑墙（飞檐走壁）组件头文件（提供 ESideWallRunState、WallSide、FindPrompt 等成员）
#include "Traversal/SideWallRun/SideWallRunComponent.h"
// 引入相机 Actor 头文件，用于抓拍模式生成平滑跟随相机
#include "Camera/CameraActor.h"
// 引入相机组件头文件，用于设置视野角（FOV）
#include "Camera/CameraComponent.h"
// 引入骨骼网格体组件头文件，用于启用强制骨骼刷新并采样双脚前掌位置
#include "Components/SkeletalMeshComponent.h"
// 引入全局引擎对象头文件
#include "Engine/Engine.h"
// 引入游戏视口客户端头文件，用于获取 UWorld
#include "Engine/GameViewportClient.h"
// 引入角色移动组件头文件，用于监测着地状态与清空残留速度
#include "GameFramework/CharacterMovementComponent.h"
// 引入玩家控制器头文件，用于控制旋转、切换相机视图与注入模拟按键
#include "GameFramework/PlayerController.h"
// 引入模拟输入按键事件参数结构体头文件
#include "InputKeyEventArgs.h"
// 引入 Unreal 自动化测试框架核心头文件
#include "Misc/AutomationTest.h"
// 引入截图请求接口头文件（FScreenshotRequest）
#include "UnrealClient.h"

// 匿名命名空间：封装侧墙跑完整路线潜伏测试命令
namespace
{
// 侧面跑墙全流程潜伏自动化测试命令：
// 串联验证一条高空跑酷组合路线：
// 爬上侧面跑墙区梯子登顶高台（Z=762） -> 高台助跑触发左墙跑（WallSide=-1） ->
// 跑墙中途响应对侧提示按 E 凌空切换至右墙（SwitchLToR -> WallSide=+1） ->
// 跑完右墙自动触发 JumpOut 跳落到终点平台，同时检测左右墙脚掌贴墙精度与落点坐标
class FSideWallRunRoute : public IAutomationLatentCommand
{
  public:
    // 构造函数：保存自动化测试基类指针用于断言
    explicit FSideWallRunRoute(FAutomationTestBase *InTest) : Test(InTest)
    {
    }

    // 每帧推进 8 阶段状态机（Phase 0 ~ Phase 7）
    bool Update() override
    {
        // 从游戏视口获取运行世界、本地玩家控制器与玩家角色 Pawn
        UWorld *World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto *PC = World ? World->GetFirstPlayerController() : nullptr;
        auto *Pawn = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
        // 找不到角色则报错并中止测试
        if (!Pawn)
        {
            Test->AddError(TEXT("Expected training pawn"));
            return true;
        }

        // 获取角色移动组件、梯子组件和侧墙跑组件
        auto *Move = Pawn->GetCharacterMovement();
        auto *Ladder = Pawn->LadderTraversal.Get();
        auto *Side = Pawn->SideWallRun.Get();
        // 获取当前游戏运行时间（秒）
        const float Now = World->TimeSeconds;
        // 模拟按键 Lambda：Press=true 发送按下事件，Press=false 发送抬起事件
        const auto Key = [PC](FKey K, bool Press) {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, Press ? IE_Pressed : IE_Released, Press ? 1 : 0));
        };

        // 阶段超时看门狗：任一阶段超时则报告位置及梯子/侧墙状态，并确保释放按住的 W 和 LeftShift 键
        if (Phase > 0 && Now > Deadline)
        {
            Test->AddError(FString::Printf(TEXT("SideWallRun phase %d timeout at %s (Ladder=%d Side=%d Action=%s)"),
                                           Phase, *Pawn->GetActorLocation().ToCompactString(), int32(Ladder->State),
                                           int32(Side->State), *Side->Action.ToString()));
            Key(EKeys::W, false);
            Key(EKeys::LeftShift, false);
            return true;
        }

        // 检查命令行是否开启侧墙跑录制抓拍（-SideRunCapture）
        const bool Capture = FParse::Param(FCommandLine::Get(), TEXT("SideRunCapture"));
        if (Capture)
        {
            // 首次抓拍时生成一台 72 度广角追踪相机并接管玩家视口
            if (!Camera.IsValid())
            {
                Camera = World->SpawnActor<ACameraActor>();
                if (!Test->TestNotNull(TEXT("Capture camera"), Camera.Get()))
                    return true;
                Camera->GetCameraComponent()->SetFieldOfView(72.f);
                PC->SetViewTarget(Camera.Get());
            }
            const FVector P = Pawn->GetActorLocation();
            // 沿 +Y 前进方向采用高位后斜 3/4 机位，保证梯子、左墙、深渊、右墙及终点高台始终完整无遮挡
            // 焦点略微超前角色 140cm、抬高 45cm，提前展示前方墙面与落点
            const FVector TargetFocus = P + FVector(0.f, 140.f, 45.f);
            // 爬梯阶段（Phase <= 2）相机偏左侧斜后方看清攀梯，进入高台跑墙后居中拉远至后上方（Y-520, Z+260）完整收录左右对墙切换
            const FVector TargetEye =
                (Phase <= 2) ? (P + FVector(-340.f, -380.f, 210.f)) : (P + FVector(0.f, -520.f, 260.f));
            // 第 0 帧直接对齐目标机位与焦点，避免开场大跨度拉镜
            if (Frame == 0)
            {
                SmoothEye = TargetEye;
                SmoothFocus = TargetFocus;
            }
            else
            {
                // 按 30fps 固定步长对机位与焦点做平滑插值，抑制画面抖动
                SmoothEye = FMath::VInterpTo(SmoothEye, TargetEye, 1.f / 30.f, 4.5f);
                SmoothFocus = FMath::VInterpTo(SmoothFocus, TargetFocus, 1.f / 30.f, 6.f);
            }
            Camera->SetActorLocationAndRotation(SmoothEye, (SmoothFocus - SmoothEye).Rotation());
            // 从阶段 1（开始爬梯）起每帧输出序列帧截图（SideRunFrame00000...）
            if (Phase >= 1)
                FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("SideRunFrame%05d"), Frame++), false, false);
        }

        // 在左右墙奔跑（Running）期间，持续追踪双脚前掌（ball_l / ball_r）与墙体表面的最小法向贴合间隙
        if (Side->State == ESideWallRunState::Running)
        {
            for (FName Bone : {FName(TEXT("ball_l")), FName(TEXT("ball_r"))})
            {
                const FVector Foot = Pawn->GetMesh()->GetSocketLocation(Bone);
                // 左墙（WallSide < 0）内侧跑面位于 X = 1650，有效墙段 Y 在 1750~2800、高台上方 Z > 820
                if (Side->WallSide < 0 && Foot.Y > 1750. && Foot.Y < 2800. && Foot.Z > 820.)
                    LeftFootGap = FMath::Min(LeftFootGap, FMath::Abs(1650. - Foot.X));
                // 右墙（WallSide > 0）内侧跑面位于 X = 1290，有效墙段 Y 在 2500~3600、高台上方 Z > 820
                if (Side->WallSide > 0 && Foot.Y > 2500. && Foot.Y < 3600. && Foot.Z > 820.)
                    RightFootGap = FMath::Min(RightFootGap, FMath::Abs(Foot.X - 1290.));
            }
        }

        // 按阶段编号驱动侧墙跑全流程状态机
        switch (Phase)
        {
        // 阶段 0：传送角色到侧墙跑起始梯子前的地面上，面朝 +Y（Yaw=+90）准备爬梯
        case 0:
            // 开启强制每帧骨骼姿势与变换刷新，确保前掌 Socket 坐标实时准确
            Pawn->GetMesh()->VisibilityBasedAnimTickOption =
                EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            // 清除已有移动速度
            Move->StopMovementImmediately();
            // 放置在侧墙跑专属梯子（位于 (1500, 1100, 0)）正前方的地面 (1500, 988, 100)，朝向 +Y（Yaw = +90）
            Pawn->SetActorLocationAndRotation(FVector(1500.f, 988.f, 100.f), FRotator(0.f, 90.f, 0.f), false, nullptr,
                                              ETeleportType::TeleportPhysics);
            // 镜头正对 +Y 方向并略俯 -12 度
            PC->SetControlRotation(FRotator(-12.f, 90.f, 0.f));
            // 等待 0.35 秒确保落地稳定，设置阶段 1 超时 12 秒
            Ready = Now + 0.35f;
            Deadline = Now + 12.f;
            Phase = 1;
            return false;

        // 阶段 1：落地稳定后按 E 抓梯，并同时按住 W + LeftShift 向上疾爬
        case 1:
            if (Now < Ready || !Move->IsMovingOnGround())
                return false;
            // 轻按一次 E 触发上梯
            Key(EKeys::E, true);
            Key(EKeys::E, false);
            // 按住 W 向上攀爬（并一直保持到左墙跑与切换右墙阶段），同时按住 LeftShift 保持冲刺态
            Key(EKeys::W, true);
            Key(EKeys::LeftShift, true);
            // 留出 14 秒攀爬到高台顶部
            Deadline = Now + 14.f;
            Phase = 2;
            return false;

        // 阶段 2：等待爬完梯子并踏上高台起始平台（高度 Z = 762，角色中心 Z > 840）
        case 2:
            // 确认确实进入过梯子状态，防止角色还没上梯就误判已经 Ground
            if (Ladder->State != ELadderState::Ground)
                bClimbedLadder = true;
            // 未曾上梯、仍在梯子上或尚未脚踏高台地面时继续等待
            if (!bClimbedLadder || Ladder->State != ELadderState::Ground || !Move->IsMovingOnGround())
                return false;
            // 登上高台后释放 LeftShift（继续按住 W 沿高台向前奔跑）
            Key(EKeys::LeftShift, false);
            // 打印梯顶登台日志
            UE_LOG(LogTemp, Display, TEXT("SIDERUN_LADDER_TOP at %s"), *Pawn->GetActorLocation().ToCompactString());
            // 断言：角色已成功登顶到高处起始台（胶囊中心 Z > 840cm）
            Test->TestTrue(TEXT("Climbed ladder onto high start deck"), Pawn->GetActorLocation().Z > 840.f);
            // 进入阶段 3，超时 8 秒
            Deadline = Now + 8.f;
            Phase = 3;
            return false;

        // 阶段 3：保持按住 W 沿高台向前奔跑，待抵达左墙触发区（Y >= 1460）且左墙 [E] 提示亮起时按 E 上左墙
        case 3:
        {
            FVector Prompt;
            // 尚未跑到触发位置或侧墙跑组件尚未检测到可用入墙提示时继续奔跑
            if (Pawn->GetActorLocation().Y < 1460.f || !Side->FindPrompt(Prompt))
                return false;
            // 记录上左墙瞬间的角色位置与提示锚点位置
            UE_LOG(LogTemp, Display, TEXT("SIDERUN_ENTER_LEFT at %s prompt %s"),
                   *Pawn->GetActorLocation().ToCompactString(), *Prompt.ToCompactString());
            // 轻按一次 E 跳上左侧墙面
            Key(EKeys::E, true);
            Key(EKeys::E, false);
            Deadline = Now + 6.f;
            Phase = 4;
            return false;
        }

        // 阶段 4：确认已在左墙上奔跑（WallSide == -1），跑到中后段（Y >= 2280）且对侧右墙切换提示激活时按 E 触发空中换墙
        case 4:
        {
            // 等待进入 Running 侧墙跑状态
            if (Side->State != ESideWallRunState::Running)
                return false;
            // 首次进入 Running 时校验当前跑的是左侧墙面（WallSide == -1）
            if (!bRanLeft)
            {
                bRanLeft = true;
                Test->TestEqual(TEXT("Started on Left wall"), Side->WallSide, -1);
            }
            // 继续在左墙上向前奔跑，直到 Y >= 2280 且 FindPrompt 检测到前方对侧右墙的切换 [E] 提示
            FVector SwitchPrompt;
            if (Pawn->GetActorLocation().Y < 2280.f || !Side->FindPrompt(SwitchPrompt))
                return false;
            // 记录从左墙切向右墙瞬间的坐标与提示点
            UE_LOG(LogTemp, Display, TEXT("SIDERUN_SWITCH_L_TO_R at %s prompt %s"),
                   *Pawn->GetActorLocation().ToCompactString(), *SwitchPrompt.ToCompactString());
            // 轻按一次 E 触发左墙到右墙的凌空换墙动作
            Key(EKeys::E, true);
            Key(EKeys::E, false);
            Deadline = Now + 6.f;
            Phase = 5;
            return false;
        }

        // 阶段 5：验证触发了 SwitchLToR 换墙动作并成功吸附到右墙（WallSide == 1）继续奔跑，然后松开 W 等待收尾跳出
        case 5:
            // 当处于 Switching 凌空换墙状态时，记录切换标记并断言动作名为 SwitchLToR
            if (Side->State == ESideWallRunState::Switching)
            {
                bSwitched = true;
                Test->TestEqual(TEXT("Switch action is L_To_R"), Side->Action, FName(TEXT("SwitchLToR")));
                return false;
            }
            // 等待切换完成并重新进入 Running 状态
            if (!bSwitched || Side->State != ESideWallRunState::Running)
                return false;
            // 断言：角色已准确吸附在右侧墙面（WallSide == 1）上跑墙
            Test->TestEqual(TEXT("Latched onto Right wall"), Side->WallSide, 1);
            UE_LOG(LogTemp, Display, TEXT("SIDERUN_ON_RIGHT at %s"), *Pawn->GetActorLocation().ToCompactString());
            // 吸附右墙后松开 W 键，让末端 JumpOut 跳出落台动作自然收尾而不会在着陆后继续向前跑出平台
            Key(EKeys::W, false);
            Deadline = Now + 8.f;
            Phase = 6;
            return false;

        // 阶段 6：监测右墙末端自动 JumpOut 并安全降落到终点高台，随后校验左右脚贴墙精度与终点平台三维范围
        case 6:
            // 记录是否观测到 JumpOut 跳墙脱离状态
            if (Side->State == ESideWallRunState::JumpOut)
                bJumpedOut = true;
            // 侧墙跑仍处于激活状态或角色尚未落回地面行走时继续等待
            if (Side->Active() || !Move->IsMovingOnGround())
                return false;
            // 打印落地坐标与左右墙最小脚掌贴墙间隙日志
            UE_LOG(LogTemp, Display, TEXT("SIDERUN_LANDED at %s | LeftFootGap=%.2f cm RightFootGap=%.2f cm"),
                   *Pawn->GetActorLocation().ToCompactString(), LeftFootGap, RightFootGap);
            // 断言：右墙末端确实触发了 JumpOut 跳离动作
            Test->TestTrue(TEXT("Triggered JumpOut from Right wall"), bJumpedOut);
            // 断言：左墙跑期间脚掌贴墙最小误差小于 12cm
            Test->TestTrue(TEXT("Left wall foot contact"), LeftFootGap < 12.0);
            // 断言：右墙跑期间脚掌贴墙最小误差小于 12cm
            Test->TestTrue(TEXT("Right wall foot contact"), RightFootGap < 12.0);
            // 断言：落地位置位于终点高台的 Y 范围 (3780, 4580) 内
            Test->TestTrue(TEXT("Landed on destination deck Y"),
                           Pawn->GetActorLocation().Y > 3780.f && Pawn->GetActorLocation().Y < 4580.f);
            // 断言：落地位置位于终点高台的 X 范围 (1100, 1900) 内
            Test->TestTrue(TEXT("Landed on destination deck X"),
                           Pawn->GetActorLocation().X > 1100.f && Pawn->GetActorLocation().X < 1900.f);
            // 断言：落地高度位于终点高台顶面（762cm）+ 胶囊半高（98cm）的 10cm 容差以内
            Test->TestTrue(TEXT("Landed at destination deck height"),
                           FMath::Abs(Pawn->GetActorLocation().Z - 762.f - 98.f) < 10.f);
            // 停留 0.4 秒供录像收尾后再清理相机
            Ready = Now + 0.4f;
            Phase = 7;
            return false;

        // 阶段 7：收尾停留结束后恢复玩家默认相机、销毁临时抓拍相机并结束测试
        case 7:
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
    // 抓拍模式下的平滑跟随相机弱引用
    TWeakObjectPtr<ACameraActor> Camera;
    // 所属自动化测试实例指针
    FAutomationTestBase *Test;
    // Phase: 当前状态机阶段(0~7)；Frame: 连续抓拍帧号计数
    int32 Phase = 0, Frame = 0;
    // Ready: 等待稳定/收尾时间戳；Deadline: 当前阶段超时截止时间
    float Ready = 0.f, Deadline = 0.f;
    // 平滑插值后的相机眼睛位置与注视焦点位置
    FVector SmoothEye = FVector::ZeroVector, SmoothFocus = FVector::ZeroVector;
    // 里程碑布尔标记：是否爬过梯子、是否跑过左墙、是否执行过换墙、是否触发过末端跳出
    bool bClimbedLadder = false, bRanLeft = false, bSwitched = false, bJumpedOut = false;
    // 跑左墙与跑右墙期间实测到的最小前掌到墙面垂直距离（cm）
    double LeftFootGap = TNumericLimits<double>::Max();
    double RightFootGap = TNumericLimits<double>::Max();
};
} // namespace

// 注册侧面跑墙自动化测试："PhantomZeroAction.Traversal.PlaySideWallRun"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSideWallRunTest, "PhantomZeroAction.Traversal.PlaySideWallRun",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
// 测试入口：将 FSideWallRunRoute 潜伏命令排入队列
bool FSideWallRunTest::RunTest(const FString &Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FSideWallRunRoute(this));
    return true;
}
// 结束 WITH_DEV_AUTOMATION_TESTS 条件编译块
#endif
