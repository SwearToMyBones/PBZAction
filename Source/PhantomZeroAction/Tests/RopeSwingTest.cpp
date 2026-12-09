// 仅在启用开发自动化测试的构建中编译此测试文件
#if WITH_DEV_AUTOMATION_TESTS
// 引入项目玩家角色类头文件（包含 RopeSwing 荡绳组件）
#include "Core/PBZPlayerCharacter.h"
// 引入场景吊绳 Actor 头文件（提供抓握状态 IsGrabbed、渲染手绳间距 GetLastVisualGrabGap 及摆角 GetSwingAngleDeg 查询）
#include "Traversal/RopeSwing/RopeSwingActor.h"
// 引入荡绳翻越组件头文件（提供 FindPrompt、Active、Action 及 GetActiveRope 等接口）
#include "Traversal/RopeSwing/RopeSwingComponent.h"
// 引入相机 Actor 头文件，用于抓拍模式下生成开阔侧视跟拍相机
#include "Camera/CameraActor.h"
// 引入相机组件头文件，用于设置视场角（FOV）
#include "Camera/CameraComponent.h"
// 引入骨骼网格体组件头文件，用于强制每帧刷新骨骼变换以保证手部与绳结锁定精度测量准确
#include "Components/SkeletalMeshComponent.h"
// 引入全局引擎指针头文件
#include "Engine/Engine.h"
// 引入游戏视口客户端头文件，用于获取 UWorld
#include "Engine/GameViewportClient.h"
// 引入角色移动组件头文件，用于判断是否落地及清空初速度
#include "GameFramework/CharacterMovementComponent.h"
// 引入玩家控制器头文件，用于控制镜头旋转、设置 ViewTarget 与注入模拟按键
#include "GameFramework/PlayerController.h"
// 引入模拟按键事件参数结构体头文件
#include "InputKeyEventArgs.h"
// 引入 Unreal 自动化测试框架核心头文件
#include "Misc/AutomationTest.h"
// 引入截图请求接口头文件（FScreenshotRequest）
#include "UnrealClient.h"

// 匿名命名空间：封装两段式连续荡绳课程的自动化潜伏测试命令
namespace
{
// 两段式荡绳全流程潜伏自动化测试命令：
// 依次验证连续跨越两处高空深渊并展示两种不同荡绳动作风格：
// 1) 从平台 A（Z=762）起跑按 E 抓 1 号吊绳，以 StyleA 荡过第一段深渊稳落平台 B（Z=762）
// 2) 在平台 B 向前小跑按 E 抓 2 号吊绳，以 StyleB 凌空翻转荡上高出 50cm 的平台 C（Z=812）
// 全程在 TG_PostPhysics 之后采样的实时指标下，验证手绳紧贴误差 < 2cm、抓握锁定帧数 >= 10 帧且真实摆动角度 > 20 度
class FRopeSwingRoute : public IAutomationLatentCommand
{
  public:
    // 构造函数：保存所属测试对象指针
    explicit FRopeSwingRoute(FAutomationTestBase *InTest) : Test(InTest)
    {
    }

    // 每帧推进两段荡绳状态机（Phase 0 -> 1 -> 2 -> 3 -> 4 -> 6）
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

        // 获取移动组件与荡绳翻越组件
        auto *Move = Pawn->GetCharacterMovement();
        auto *Rope = Pawn->RopeSwing.Get();
        // 获取当前游戏世界时间（秒）
        const float Now = World->TimeSeconds;
        // 模拟按键输入 Lambda：Press=true 发送按下事件，false 发送抬起事件
        const auto Key = [PC](FKey K, bool Press) {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, Press ? IE_Pressed : IE_Released, Press ? 1 : 0));
        };

        // 整体超时保护（18 秒）：超时报告当前阶段、位置、荡绳状态与动作名并释放 W 键
        if (Phase > 0 && Now > Deadline)
        {
            Test->AddError(FString::Printf(TEXT("RopeSwing phase %d timeout at %s (State=%d Action=%s)"), Phase,
                                           *Pawn->GetActorLocation().ToCompactString(), int32(Rope->State),
                                           *Rope->Action.ToString()));
            Key(EKeys::W, false);
            return true;
        }

        // 检查命令行是否开启荡绳录制抓拍（-RopeSwingCapture）
        const bool Capture = FParse::Param(FCommandLine::Get(), TEXT("RopeSwingCapture"));
        if (Capture)
        {
            // 首次抓拍时生成一台 66 度视野的侧视全景相机并切换视口
            if (!Camera.IsValid())
            {
                Camera = World->SpawnActor<ACameraActor>();
                if (!Test->TestNotNull(TEXT("Capture camera"), Camera.Get()))
                    return true;
                Camera->GetCameraComponent()->SetFieldOfView(66.f);
                PC->SetViewTarget(Camera.Get());
            }
            const FVector P = Pawn->GetActorLocation();
            // 从开阔的 +Y 一侧拉出广角 3/4 侧视机位（Y+960, Z+330），将头顶横梁吊环、垂挂麻绳、深渊摆荡弧线、
            // 空中翻转与两岸起落平台完整无裁切地收入画面
            const FVector TargetEye = P + FVector(-200.f, 960.f, 330.f);
            const FVector TargetFocus = P + FVector(165.f, 0.f, 190.f);
            // 第 0 帧直接对齐目标机位与焦点，后续按 30fps 固定步长平滑插值跟随
            if (Frame == 0)
            {
                SmoothEye = TargetEye;
                SmoothFocus = TargetFocus;
            }
            else
            {
                constexpr float Dt = 1.f / 30.f;
                SmoothEye = FMath::VInterpTo(SmoothEye, TargetEye, Dt, 5.5f);
                SmoothFocus = FMath::VInterpTo(SmoothFocus, TargetFocus, Dt, 7.0f);
            }
            Camera->SetActorLocationAndRotation(SmoothEye, (SmoothFocus - SmoothEye).Rotation());
            // 从阶段 1 开始直至阶段 6 收尾停留到期前，逐帧输出序列截图（RopeSwingFrame00000...）
            if (Phase >= 1 && !(Phase == 6 && Now >= Ready))
                FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("RopeSwingFrame%05d"), Frame++), false,
                                                      false);
        }

        // 实时追踪物理与骨骼更新后（TG_PostPhysics）的渲染态手绳锁定精度与真实摆角
        if (auto *Act = Rope->GetActiveRope(); IsValid(Act))
        {
            if (Act->IsGrabbed())
            {
                // 标记已观察到有效抓绳并累计抓绳锁定帧数
                bObservedGrab = true;
                ++GrabFrames;
                // 记录抓握全程中出现过的最大渲染手绳间隙（cm），用于断言全程不脱手（< 2cm）
                MaxGrabGap = FMath::Max(MaxGrabGap, Act->GetLastVisualGrabGap());
                // 记录单摆物理驱动达到的最大绝对摆动角度（度），用于断言确实发生了明显弧线摆荡（> 20 度）
                MaxSwingAngle = FMath::Max(MaxSwingAngle, FMath::Abs(Act->GetSwingAngleDeg()));
            }
        }

        // 按阶段编号推进两段荡绳测试流程
        switch (Phase)
        {
        // 阶段 0：将角色放置于起点平台 A（X=210, Y=-3000, Z=762+98），面朝 +X 望向 1 号吊绳
        case 0:
            // 开启骨骼每帧强制刷新，确保抓绳手部位置与绳端同步检测准确
            Pawn->GetMesh()->VisibilityBasedAnimTickOption =
                EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            Move->StopMovementImmediately();
            // 传送到平台 A 起跑点，Yaw=0 朝向 +X
            Pawn->SetActorLocationAndRotation(FVector(210.f, -3000.f, 762.f + 98.f), FRotator(0.f, 0.f, 0.f), false,
                                              nullptr, ETeleportType::TeleportPhysics);
            PC->SetControlRotation(FRotator(-8.f, 0.f, 0.f));
            Ready = Now + 0.30f;
            Deadline = Now + 18.f;
            Phase = 1;
            return false;

        // 阶段 1：平台 A 落地稳定后按 W 向 +X 小跑，抵达 X >= 360 且 1 号吊绳 [E] 提示亮起时松开 W 并按 E 起荡
        case 1:
        {
            if (Now < Ready)
                return false;
            if (!bWalk1)
            {
                if (!Move->IsMovingOnGround())
                    return false;
                bWalk1 = true;
                Key(EKeys::W, true);
                return false;
            }
            FVector Prompt;
            if (Pawn->GetActorLocation().X < 360.f || !Rope->FindPrompt(Prompt))
                return false;
            // 记录第 1 次触发荡绳的坐标、提示锚点与截图帧号
            UE_LOG(LogTemp, Display, TEXT("ROPESWING_TRIGGER_1 at %s prompt %s Frame=%d"),
                   *Pawn->GetActorLocation().ToCompactString(), *Prompt.ToCompactString(), Frame);
            // 松开 W 并轻按一次 E 跳抓 1 号吊绳
            Key(EKeys::W, false);
            Key(EKeys::E, true);
            Key(EKeys::E, false);
            Phase = 2;
            return false;
        }

        // 阶段 2：验证 1 号吊绳播放动作风格 StyleA，并等待安全降落到中继平台 B 上校验 X 与 Z 坐标
        case 2:
            if (Rope->Active())
            {
                // 首次观测到激活时断言 1 号吊绳选用的是 StyleA 动作风格
                if (!bSwung1)
                {
                    bSwung1 = true;
                    Test->TestEqual(TEXT("Rope 1 uses StyleA"), Rope->Action, FName(TEXT("StyleA")));
                }
                return false;
            }
            // 等待荡绳结束且角色稳踏平台 B 地面
            if (!bSwung1 || !Move->IsMovingOnGround())
                return false;
            UE_LOG(LogTemp, Display, TEXT("ROPESWING_LAND_1 at %s Frame=%d"),
                   *Pawn->GetActorLocation().ToCompactString(), Frame);
            // 断言：稳稳落在中继平台 B 的有效 X 区间 (1240, 1840) 内
            Test->TestTrue(TEXT("Landed on Platform B X in [1240..1840]"),
                           Pawn->GetActorLocation().X > 1240.f && Pawn->GetActorLocation().X < 1840.f);
            // 断言：落地高度符合平台 B 表面（762cm）+ 胶囊半高（98cm）= 860cm（容差 12cm）
            Test->TestTrue(TEXT("Landed at Platform B Z ~ 860"),
                           FMath::Abs(Pawn->GetActorLocation().Z - 762.f - 98.f) < 12.f);
            // 短暂停顿 0.20 秒后再向 2 号吊绳跑去
            Ready = Now + 0.20f;
            Phase = 3;
            return false;

        // 阶段 3：在平台 B 上继续向 +X 奔跑，接近 2 号吊绳（X >= 1680 且 [E] 提示激活）时松开 W 并按 E 触发第二段高空荡绳
        case 3:
        {
            // 穿过平台 B 跑向 2 号吊绳，准备触发 StyleB 空翻摆荡跃上更高的平台 C
            if (Now < Ready)
                return false;
            if (!bWalk2)
            {
                bWalk2 = true;
                Key(EKeys::W, true);
                return false;
            }
            FVector Prompt;
            if (Pawn->GetActorLocation().X < 1680.f || !Rope->FindPrompt(Prompt))
                return false;
            UE_LOG(LogTemp, Display, TEXT("ROPESWING_TRIGGER_2 at %s prompt %s Frame=%d"),
                   *Pawn->GetActorLocation().ToCompactString(), *Prompt.ToCompactString(), Frame);
            Key(EKeys::W, false);
            Key(EKeys::E, true);
            Key(EKeys::E, false);
            Phase = 4;
            return false;
        }

        // 阶段 4：验证 2 号吊绳播放动作风格 StyleB，待跃上更高的终点平台 C 着陆后汇总校验手绳锁定、摆角与平台 C 坐标
        case 4:
            if (Rope->Active())
            {
                // 首次观测到激活时断言 2 号吊绳选用的是 StyleB 空翻摆荡风格
                if (!bSwung2)
                {
                    bSwung2 = true;
                    Test->TestEqual(TEXT("Rope 2 uses StyleB"), Rope->Action, FName(TEXT("StyleB")));
                }
                return false;
            }
            if (!bSwung2 || !Move->IsMovingOnGround())
                return false;
            // 输出两段荡绳完整汇总日志（抓绳标记、锁定帧数、最大手绳间隙、最大摆角、帧号）
            UE_LOG(LogTemp, Display,
                   TEXT("ROPESWING_COMPLETE at %s | Grabbed=%d GrabFrames=%d MaxGrabGap=%.2f cm MaxSwingAngle=%.1f deg Frame=%d"),
                   *Pawn->GetActorLocation().ToCompactString(), int32(bObservedGrab), GrabFrames, MaxGrabGap,
                   MaxSwingAngle, Frame);
            // 断言：全程至少持续观察到 10 帧有效抓绳锁定
            Test->TestTrue(TEXT("Observed rope grab lock (>= 10 frames)"), bObservedGrab && GrabFrames >= 10);
            // 断言：渲染出的绳结抓握端在整个抓绳期间紧紧吸附在角色双手上，最大误差 < 2.0cm
            Test->TestTrue(TEXT("Rendered rope tip locked tightly to hands (< 2 cm)"), MaxGrabGap < 2.0);
            // 断言：吊绳经历了真实的物理单摆弧线摆动，最大摆角 > 20 度
            Test->TestTrue(TEXT("Rope swung through real arc > 20 deg"), MaxSwingAngle > 20.0);
            // 断言：最终稳稳落在终点平台 C 的有效 X 区间 (2520, 3160) 内
            Test->TestTrue(TEXT("Landed on Platform C X in [2520..3160]"),
                           Pawn->GetActorLocation().X > 2520.f && Pawn->GetActorLocation().X < 3160.f);
            // 断言：成功跃上了高出 50cm 的终点平台 C（平台顶面 812cm + 胶囊半高 98cm = 910cm，容差 12cm）
            Test->TestTrue(TEXT("Landed on +50cm higher Platform C Z ~ 910"),
                           FMath::Abs(Pawn->GetActorLocation().Z - 812.f - 98.f) < 12.f);
            // 停留 0.50 秒后直接跳转至阶段 6 执行收尾清理
            Ready = Now + 0.50f;
            Phase = 6;
            return false;

        // 阶段 6：等待收尾停留结束后，恢复玩家默认相机视角、销毁临时抓拍相机并结束测试
        case 6:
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
    // 抓拍模式下的全景侧视相机弱引用
    TWeakObjectPtr<ACameraActor> Camera;
    // 所属自动化测试实例指针
    FAutomationTestBase *Test;
    // Phase: 当前状态机阶段(0,1,2,3,4,6)；Frame: 连续抓拍帧号；GrabFrames: 观测到抓绳锁定的总帧数
    int32 Phase = 0, Frame = 0, GrabFrames = 0;
    // Ready: 等待稳定/收尾时间戳；Deadline: 全程超时截止时间
    float Ready = 0.f, Deadline = 0.f;
    // 平滑插值后的机位坐标与注视焦点坐标
    FVector SmoothEye = FVector::ZeroVector, SmoothFocus = FVector::ZeroVector;
    // 过程里程碑标志：第 1 段起跑、第 1 段起荡、第 2 段起跑、第 2 段起荡、观测到抓绳锁定
    bool bWalk1 = false, bSwung1 = false, bWalk2 = false, bSwung2 = false, bObservedGrab = false;
    // 抓绳全程记录到的最大手绳视觉间隙（cm，越小越精准）
    double MaxGrabGap = 0.0;
    // 抓绳全程记录到的最大单摆摆角绝对值（度）
    double MaxSwingAngle = 0.0;
};
} // namespace

// 注册两段式荡绳自动化测试："PhantomZeroAction.Traversal.PlayRopeSwing"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRopeSwingTest, "PhantomZeroAction.Traversal.PlayRopeSwing",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
// 测试入口：将 FRopeSwingRoute 潜伏命令排入自动化测试队列
bool FRopeSwingTest::RunTest(const FString &Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FRopeSwingRoute(this));
    return true;
}
// 结束 WITH_DEV_AUTOMATION_TESTS 条件编译块
#endif
