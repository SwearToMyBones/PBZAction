// 仅在启用开发自动化测试的构建中编译此测试文件
#if WITH_DEV_AUTOMATION_TESTS
// 引入插刃滑降（DownSlide）组件头文件（提供 EDownSlideState 状态枚举、FindPrompt 及表面有符号距离查询）
#include "Traversal/DownSlide/DownSlideComponent.h"
// 引入项目玩家角色类头文件（包含 DownSlide 组件）
#include "Core/PBZPlayerCharacter.h"
// 引入相机 Actor 头文件，用于抓拍模式下创建多阶段平滑跟拍机位
#include "Camera/CameraActor.h"
// 引入相机组件头文件，用于配置视场角（FOV）
#include "Camera/CameraComponent.h"
// 引入骨骼网格体组件头文件，用于强制每帧刷新骨骼并采样右手腕和双脚前掌位置
#include "Components/SkeletalMeshComponent.h"
// 引入全局引擎指针头文件
#include "Engine/Engine.h"
// 引入游戏视口客户端头文件，用于获取 UWorld
#include "Engine/GameViewportClient.h"
// 引入角色移动组件头文件，用于判断是否落地及清零初速度
#include "GameFramework/CharacterMovementComponent.h"
// 引入玩家控制器头文件，用于视角控制、设置 ViewTarget 与注入模拟按键
#include "GameFramework/PlayerController.h"
// 引入模拟按键事件参数结构体头文件
#include "InputKeyEventArgs.h"
// 引入 Unreal 自动化测试框架核心头文件
#include "Misc/AutomationTest.h"
// 引入截图请求接口头文件（FScreenshotRequest）
#include "UnrealClient.h"

// 匿名命名空间：封装两条插刃滑降路线（路线 1 陡崖顶滑降 + 路线 2 跨深渊反身插垂直绝壁滑降）的潜伏测试命令
namespace
{
// 路线 1 潜伏测试命令（崖顶边缘起跳 -> 78 度陡崖插刃滑降）：
// 验证角色在 18.51 米崖顶平台沿 +Y 走向崖口触发 [E] 提示后，依次完整经历
// Entering -> TwoHands（双手压刀） -> Switching（双手切单手） -> OneHand（单手蹬崖） -> Landing（180 度蹬离后空翻落地），
// 同时实时验证持刃手掌与单手阶段双脚前掌紧贴岩面，并安全落到训练场地面朝向 +Y（背对悬崖）
class FDownSlideRoute : public IAutomationLatentCommand
{
  public:
    // 构造函数：保存所属测试对象指针
    explicit FDownSlideRoute(FAutomationTestBase *InTest) : Test(InTest)
    {
    }

    // 每帧推进 4 阶段状态机（Phase 0: 放置崖顶 -> Phase 1: 走至崖口触发 E -> Phase 2: 监测五阶段与贴面精度并验收 -> Phase 3: 收尾清理）
    bool Update() override
    {
        // 获取当前游戏世界、本地玩家控制器与玩家角色 Pawn
        UWorld *World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto *PC = World ? World->GetFirstPlayerController() : nullptr;
        auto *Pawn = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
        // 角色不存在则报错结束
        if (!Pawn)
        {
            Test->AddError(TEXT("Expected PBZPlayerCharacter pawn"));
            return true;
        }

        // 获取移动组件与插刃滑降组件
        auto *Move = Pawn->GetCharacterMovement();
        auto *Slide = Pawn->DownSlide.Get();
        // 获取当前游戏运行时间（秒）
        const float Now = World->TimeSeconds;
        // 模拟按键输入 Lambda：Press=true 按下，false 抬起
        const auto Key = [PC](FKey K, bool Press) {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, Press ? IE_Pressed : IE_Released, Press ? 1 : 0));
        };

        // 阶段超时保护（12 秒）：超时报告当前阶段、位置、状态及动作名，并释放 W 键防止残留输入
        if (Phase > 0 && Now > Deadline)
        {
            Test->AddError(FString::Printf(TEXT("DownSlide phase %d timeout at %s (State=%d Action=%s)"), Phase,
                                           *Pawn->GetActorLocation().ToCompactString(), int32(Slide->State),
                                           *Slide->Action.ToString()));
            Key(EKeys::W, false);
            return true;
        }

        // 每次滑降状态发生变化时，打印带精确截图帧号的状态迁移日志，方便后续视频字幕对齐与问题定位
        if (Slide->State != LastLoggedState)
        {
            LastLoggedState = Slide->State;
            UE_LOG(LogTemp, Display, TEXT("DOWNSLIDE_STATE State=%d Action=%s Frame=%d Pos=%s Rot=%s"),
                   int32(Slide->State), *Slide->Action.ToString(), Frame,
                   *Pawn->GetActorLocation().ToCompactString(), *Pawn->GetActorRotation().ToCompactString());
        }

        // 检查命令行是否开启路线 1 录制抓拍（-DownSlideCapture）
        const bool Capture = FParse::Param(FCommandLine::Get(), TEXT("DownSlideCapture"));
        bool bAllowCapture = false;
        if (Capture)
        {
            // 首次抓拍时生成一台 66 度视野的电影跟拍相机并切换视口
            if (!Camera.IsValid())
            {
                Camera = World->SpawnActor<ACameraActor>();
                if (!Test->TestNotNull(TEXT("Capture camera"), Camera.Get()))
                    return true;
                Camera->GetCameraComponent()->SetFieldOfView(66.f);
                PC->SetViewTarget(Camera.Get());
            }
            const FVector P = Pawn->GetActorLocation();
            FVector TargetEye, TargetFocus;
            // 默认各轴插值速率：高速垂直滑降时给予较高 Z 轴追踪速度（18 / 22），防止角色掉出画面下沿
            float EyeSpeedXY = 5.5f, EyeSpeedZ = 18.f, FocusSpeedZ = 22.f;
            if (Phase <= 1)
            {
                // 崖顶接近构图：同时收纳角色、崖口边缘以及前方 18.5 米深陡峭落差
                TargetEye = P + FVector(360.f, 250.f, 165.f);
                TargetFocus = P + FVector(0.f, 110.f, -20.f);
                EyeSpeedZ = 6.f;
                FocusSpeedZ = 8.f;
            }
            else if (Slide->State == EDownSlideState::Landing || Phase >= 3)
            {
                // 地面落地构图：清晰展示 180 度蹬崖后空翻及落地战斗收势姿态
                TargetEye = P + FVector(380.f, 360.f, 125.f);
                TargetFocus = P + FVector(0.f, 20.f, 25.f);
                EyeSpeedZ = 10.f;
                FocusSpeedZ = 14.f;
            }
            else
            {
                // 陡坡滑降 3/4 侧视构图：紧跟垂直下落，使头顶匕首/火花到斜坡双脚的全身画面始终居中
                TargetEye = P + FVector(450.f, 400.f, 30.f);
                TargetFocus = P + FVector(0.f, -20.f, 45.f);
            }

            // 首帧立即定位，后续帧按 30fps 步长分轴平滑插值
            if (Frame == 0)
            {
                SmoothEye = TargetEye;
                SmoothFocus = TargetFocus;
            }
            else
            {
                constexpr float Dt = 1.f / 30.f;
                SmoothEye.X = FMath::FInterpTo(SmoothEye.X, TargetEye.X, Dt, EyeSpeedXY);
                SmoothEye.Y = FMath::FInterpTo(SmoothEye.Y, TargetEye.Y, Dt, EyeSpeedXY);
                SmoothEye.Z = FMath::FInterpTo(SmoothEye.Z, TargetEye.Z, Dt, EyeSpeedZ);
                SmoothFocus.X = FMath::FInterpTo(SmoothFocus.X, TargetFocus.X, Dt, 8.f);
                SmoothFocus.Y = FMath::FInterpTo(SmoothFocus.Y, TargetFocus.Y, Dt, 8.f);
                SmoothFocus.Z = FMath::FInterpTo(SmoothFocus.Z, TargetFocus.Z, Dt, FocusSpeedZ);
            }
            Camera->SetActorLocationAndRotation(SmoothEye, (SmoothFocus - SmoothEye).Rotation());
            // 从阶段 1 开始直至阶段 3 收尾计时到期前，每帧输出连续截图（DownSlideFrame00000...）
            bAllowCapture = (Phase >= 1 && !(Phase == 3 && Now >= Ready));
            if (bAllowCapture)
                FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("DownSlideFrame%05d"), Frame++), false,
                                                      false);
        }

        // 在双手与单手插刃滑降阶段，持续测量右手腕（持匕首手）到当前激活岩面的最小法向绝对距离
        if (Slide->State == EDownSlideState::TwoHands || Slide->State == EDownSlideState::OneHand)
        {
            const FVector HandR = Pawn->GetMesh()->GetSocketLocation(TEXT("hand_r"));
            const double HandDist = FMath::Abs(Slide->SignedDistanceToActiveSurface(HandR));
            MinHandDist = FMath::Min(MinHandDist, HandDist);
        }
        // 在单手滑降阶段（双脚踩抵陡坡制动），持续测量双脚前掌（ball_l / ball_r）到岩面的最小法向绝对距离
        if (Slide->State == EDownSlideState::OneHand)
        {
            for (FName Bone : {FName(TEXT("ball_l")), FName(TEXT("ball_r"))})
            {
                const FVector Foot = Pawn->GetMesh()->GetSocketLocation(Bone);
                const double FootGap = FMath::Abs(Slide->SignedDistanceToActiveSurface(Foot));
                MinOneHandFootGap = FMath::Min(MinOneHandFootGap, FootGap);
            }
        }

        // 推进路线 1 四阶段状态机
        switch (Phase)
        {
        // 阶段 0：将角色放置于 18.51 米崖顶平台，面朝 +Y 方向的 78 度陡崖口（Y=2250）
        case 0:
            // 开启骨骼每帧强制刷新，保证手脚 Socket 到岩面距离测量准确
            Pawn->GetMesh()->VisibilityBasedAnimTickOption =
                EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            Move->StopMovementImmediately();
            // 传送到崖顶平台 (3400, 1980, 1851+98)，Yaw = +90 面向 +Y
            Pawn->SetActorLocationAndRotation(FVector(3400.f, 1980.f, 1851.f + 98.f), FRotator(0.f, 90.f, 0.f), false,
                                              nullptr, ETeleportType::TeleportPhysics);
            // 控制器俯视 -14 度正对崖口方向
            PC->SetControlRotation(FRotator(-14.f, 90.f, 0.f));
            Ready = Now + 0.30f;
            Deadline = Now + 12.f;
            Phase = 1;
            return false;

        // 阶段 1：落地稳定后按住 W 走向崖口，待 Y >= 2110 且插刃滑降 [E] 提示亮起时松开 W 并按 E 起跳插墙
        case 1:
        {
            if (Now < Ready || !Move->IsMovingOnGround())
                return false;
            // 首次进入可走状态时按下 W 向前走向悬崖边
            if (!bStartedWalk)
            {
                bStartedWalk = true;
                Key(EKeys::W, true);
            }
            // 等待到达崖口触发距离且 Slide->FindPrompt 检测到有效滑降岩面
            FVector Prompt;
            if (Pawn->GetActorLocation().Y < 2110.f || !Slide->FindPrompt(Prompt))
                return false;
            // 记录触发瞬间的角色位置、提示锚点和帧号
            UE_LOG(LogTemp, Display, TEXT("DOWNSLIDE_TRIGGER at %s prompt %s Frame=%d"),
                   *Pawn->GetActorLocation().ToCompactString(), *Prompt.ToCompactString(), Frame);
            // 松开 W 并轻按一次 E 触发崖顶起跳插刃滑降
            Key(EKeys::W, false);
            Key(EKeys::E, true);
            Key(EKeys::E, false);
            Deadline = Now + 12.f;
            Phase = 2;
            return false;
        }

        // 阶段 2：监测五阶段状态机完整流转，待脱离滑降并平稳落地后执行全部精度与姿态断言
        case 2:
            // 记录本次滑降是否依次经过了 5 个核心状态
            if (Slide->State == EDownSlideState::Entering)
                bEntered = true;
            else if (Slide->State == EDownSlideState::TwoHands)
                bTwoHands = true;
            else if (Slide->State == EDownSlideState::Switching)
                bSwitched = true;
            else if (Slide->State == EDownSlideState::OneHand)
                bOneHand = true;
            else if (Slide->State == EDownSlideState::Landing)
                bLanded = true;

            // 尚未进入、仍在滑降过程中或尚未回到地面行走时继续等待
            if (!bEntered || Slide->Active() || !Move->IsMovingOnGround())
                return false;

            // 输出完成汇总日志（落点、旋转、手脚贴面最小距离、五阶段命中标志、帧号）
            UE_LOG(LogTemp, Display,
                   TEXT("DOWNSLIDE_COMPLETE at %s rot=%s | HandDist=%.2f cm OneHandFootGap=%.2f cm | "
                        "Phases=(Enter=%d Two=%d Switch=%d One=%d Land=%d) Frame=%d"),
                   *Pawn->GetActorLocation().ToCompactString(), *Pawn->GetActorRotation().ToCompactString(),
                   MinHandDist, MinOneHandFootGap, int32(bEntered), int32(bTwoHands), int32(bSwitched),
                   int32(bOneHand), int32(bLanded), Frame);

            // 断言：完整经历了 Entering -> TwoHands -> Switching -> OneHand -> Landing 全部五个阶段
            Test->TestTrue(TEXT("Entered DownSlide"), bEntered);
            Test->TestTrue(TEXT("Entered TwoHands loop"), bTwoHands);
            Test->TestTrue(TEXT("Executed TwoHands->OneHand Switch"), bSwitched);
            Test->TestTrue(TEXT("Entered OneHand loop"), bOneHand);
            Test->TestTrue(TEXT("Executed 180-deg Land kick-off"), bLanded);
            // 断言：持刀右手腕与陡崖表面的最小距离 < 22cm（刀刃紧插岩面不悬浮）
            Test->TestTrue(TEXT("Dagger hand close to cliff face"), MinHandDist < 22.0);
            // 断言：单手滑降阶段前脚掌紧踩陡坡表面，最小间隙 < 8cm
            Test->TestTrue(TEXT("OneHand feet pressed flush to slope"), MinOneHandFootGap < 8.0);
            // 断言：落地位置已越过斜坡底脚（Y > 2750cm）
            Test->TestTrue(TEXT("Landed past cliff slope base Y > 2750"), Pawn->GetActorLocation().Y > 2750.f);
            // 断言：稳定降落在训练场地面（胶囊中心 Z 约 98cm，容差 12cm）
            Test->TestTrue(TEXT("Landed on Training Floor Z ~ 98"),
                           FMath::Abs(Pawn->GetActorLocation().Z - 98.f) < 12.f);
            // 断言：落地后角色俯仰角完全回正（|Pitch| < 2 度，未残留斜坡倾角）
            Test->TestTrue(TEXT("Landed upright Pitch ~ 0"), FMath::Abs(Pawn->GetActorRotation().Pitch) < 2.f);
            // 断言：经 180 度蹬墙后空翻落地后，角色面朝背离悬崖的 +Y 方向（水平前向与 +Y 点积 > 0.80）
            Test->TestTrue(TEXT("Landed facing away from cliff (+Y)"),
                           FVector::DotProduct(Pawn->GetActorForwardVector().GetSafeNormal2D(), FVector(0.f, 1.f, 0.f)) >
                               0.80);

            // 停留 0.45 秒展示落地收势后进入收尾阶段 3
            Ready = Now + 0.45f;
            Phase = 3;
            return false;

        // 阶段 3：等待收尾停留结束后，还原玩家视角、销毁抓拍相机并返回 true 结束测试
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
    // 抓拍模式下的电影跟拍相机弱引用
    TWeakObjectPtr<ACameraActor> Camera;
    // 所属自动化测试实例指针
    FAutomationTestBase *Test;
    // Phase: 当前状态机阶段(0~3)；Frame: 连续抓拍帧号
    int32 Phase = 0, Frame = 0;
    // Ready: 等待稳定/收尾时间戳；Deadline: 当前阶段超时时间
    float Ready = 0.f, Deadline = 0.f;
    // 平滑插值后的机位与注视点
    FVector SmoothEye = FVector::ZeroVector, SmoothFocus = FVector::ZeroVector;
    // 上一帧记录的滑降状态，用于去重打印状态变更日志
    EDownSlideState LastLoggedState = EDownSlideState::Idle;
    // 是否已经按下 W 开始走向崖口
    bool bStartedWalk = false;
    // 五大滑降阶段命中标记
    bool bEntered = false, bTwoHands = false, bSwitched = false, bOneHand = false, bLanded = false;
    // 滑降过程中采到的右手腕与岩面最小距离（cm）、单手阶段双脚前掌与岩面最小距离（cm）
    double MinHandDist = TNumericLimits<double>::Max();
    double MinOneHandFootGap = TNumericLimits<double>::Max();
};
// 路线 2 潜伏测试命令（对岸高台起跳跨越 3.5 米深渊 -> 360 度旋风跃插 90 度垂直绝壁滑降）：
// 验证 OppositeWall 入墙模式：角色站在 16.53 米起跳台沿 +Y 朝对面 Y=2410 的 20.6 米垂直绝壁走去并按 E，
// 跨过 3.5 米深渊插入绝壁并完整经历五阶段滑降，最终蹬墙反身 180 度落入下方开阔庭院（面朝 -Y 背离绝壁）
class FDownSlideOppositeRoute : public IAutomationLatentCommand
{
  public:
    // 构造函数：保存所属自动化测试基类指针
    explicit FDownSlideOppositeRoute(FAutomationTestBase *InTest) : Test(InTest)
    {
    }

    // 每帧推进路线 2 的 4 阶段状态机（Phase 0 ~ Phase 3）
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

        // 获取移动组件与插刃滑降组件
        auto *Move = Pawn->GetCharacterMovement();
        auto *Slide = Pawn->DownSlide.Get();
        // 获取当前游戏时间（秒）
        const float Now = World->TimeSeconds;
        // 模拟按键输入 Lambda
        const auto Key = [PC](FKey K, bool Press) {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, Press ? IE_Pressed : IE_Released, Press ? 1 : 0));
        };

        // 超时看门狗：超时报错并释放 W 键
        if (Phase > 0 && Now > Deadline)
        {
            Test->AddError(FString::Printf(TEXT("DownSlideOpposite phase %d timeout at %s (State=%d Action=%s)"),
                                           Phase, *Pawn->GetActorLocation().ToCompactString(), int32(Slide->State),
                                           *Slide->Action.ToString()));
            Key(EKeys::W, false);
            return true;
        }

        // 记录路线 2 每次状态切换时的帧号、位置与旋转日志
        if (Slide->State != LastLoggedState)
        {
            LastLoggedState = Slide->State;
            UE_LOG(LogTemp, Display, TEXT("DOWNSLIDE_R2_STATE State=%d Action=%s Frame=%d Pos=%s Rot=%s"),
                   int32(Slide->State), *Slide->Action.ToString(), Frame,
                   *Pawn->GetActorLocation().ToCompactString(), *Pawn->GetActorRotation().ToCompactString());
        }

        // 检查命令行是否开启路线 2 录制抓拍（-DownSlideOppositeCapture）
        const bool Capture = FParse::Param(FCommandLine::Get(), TEXT("DownSlideOppositeCapture"));
        if (Capture)
        {
            // 首次抓拍时生成一台 68 度视野的跟拍相机并切换视口
            if (!Camera.IsValid())
            {
                Camera = World->SpawnActor<ACameraActor>();
                if (!Test->TestNotNull(TEXT("Capture camera"), Camera.Get()))
                    return true;
                Camera->GetCameraComponent()->SetFieldOfView(68.f);
                PC->SetViewTarget(Camera.Get());
            }
            const FVector P = Pawn->GetActorLocation();
            FVector TargetEye, TargetFocus;
            // 默认分轴追踪速率：垂直绝壁下落时保持较快 Z 轴跟随速度
            float EyeSpeedXY = 5.5f, EyeSpeedZ = 18.f, FocusSpeedZ = 22.f;
            if (Phase <= 1 || Slide->State == EDownSlideState::Entering)
            {
                // 深渊侧前方机位（+X, -Y）：将左侧起跳台、中间 3.5 米深渊、右侧 20.6 米垂直绝壁及 360 度凌空跃入全貌收入镜中
                TargetEye = P + FVector(520.f, -260.f, 120.f);
                TargetFocus = P + FVector(0.f, 110.f, 45.f);
                EyeSpeedZ = 9.f;
                FocusSpeedZ = 12.f;
            }
            else if (Slide->State == EDownSlideState::Landing || Phase >= 3)
            {
                // 庭院开阔落地视角：机位前移避开 Y=1800 处的 2 号桥墩，保证着陆视线 100% 无遮挡
                TargetEye = P + FVector(430.f, -110.f, 130.f);
                TargetFocus = P + FVector(0.f, 0.f, 25.f);
                EyeSpeedZ = 10.f;
                FocusSpeedZ = 14.f;
            }
            else
            {
                // 90 度垂直绝壁 3/4 紧跟侧视角：让火花、双手持刃与双脚蹬墙全部稳居画面中央
                TargetEye = P + FVector(460.f, -260.f, 30.f);
                TargetFocus = P + FVector(0.f, 20.f, 45.f);
            }

            // 第 0 帧直接就位，之后按 30fps 分轴平滑插值
            if (Frame == 0)
            {
                SmoothEye = TargetEye;
                SmoothFocus = TargetFocus;
            }
            else
            {
                constexpr float Dt = 1.f / 30.f;
                SmoothEye.X = FMath::FInterpTo(SmoothEye.X, TargetEye.X, Dt, EyeSpeedXY);
                SmoothEye.Y = FMath::FInterpTo(SmoothEye.Y, TargetEye.Y, Dt, EyeSpeedXY);
                SmoothEye.Z = FMath::FInterpTo(SmoothEye.Z, TargetEye.Z, Dt, EyeSpeedZ);
                SmoothFocus.X = FMath::FInterpTo(SmoothFocus.X, TargetFocus.X, Dt, 8.f);
                SmoothFocus.Y = FMath::FInterpTo(SmoothFocus.Y, TargetFocus.Y, Dt, 8.f);
                SmoothFocus.Z = FMath::FInterpTo(SmoothFocus.Z, TargetFocus.Z, Dt, FocusSpeedZ);
            }
            Camera->SetActorLocationAndRotation(SmoothEye, (SmoothFocus - SmoothEye).Rotation());
            // 输出路线 2 序列帧截图（DownSlideR2Frame00000...）
            if (Phase >= 1 && !(Phase == 3 && Now >= Ready))
                FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("DownSlideR2Frame%05d"), Frame++), false,
                                                      false);
        }

        // 双手与单手垂直绝壁滑降期间，实时记录右手腕与绝壁表面的最小距离
        if (Slide->State == EDownSlideState::TwoHands || Slide->State == EDownSlideState::OneHand)
        {
            const FVector HandR = Pawn->GetMesh()->GetSocketLocation(TEXT("hand_r"));
            MinHandDist = FMath::Min(MinHandDist, FMath::Abs(Slide->SignedDistanceToActiveSurface(HandR)));
        }
        // 单手滑降期间，实时记录双脚前掌与 90 度绝壁表面的最小贴合间隙
        if (Slide->State == EDownSlideState::OneHand)
        {
            for (FName Bone : {FName(TEXT("ball_l")), FName(TEXT("ball_r"))})
            {
                const FVector Foot = Pawn->GetMesh()->GetSocketLocation(Bone);
                MinOneHandFootGap = FMath::Min(MinOneHandFootGap, FMath::Abs(Slide->SignedDistanceToActiveSurface(Foot)));
            }
        }

        // 推进路线 2 状态机
        switch (Phase)
        {
        // 阶段 0：将角色放置于 16.53 米高对岸起跳平台，面向 +Y 跨深渊望向 Y=2410 的垂直绝壁
        case 0:
            Pawn->GetMesh()->VisibilityBasedAnimTickOption =
                EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            Move->StopMovementImmediately();
            // 传送到路线 2 起跳台 (4800, 1860, 1653+98)，朝向 +Y（Yaw = 90）
            Pawn->SetActorLocationAndRotation(FVector(4800.f, 1860.f, 1653.f + 98.f), FRotator(0.f, 90.f, 0.f), false,
                                              nullptr, ETeleportType::TeleportPhysics);
            PC->SetControlRotation(FRotator(-8.f, 90.f, 0.f));
            Ready = Now + 0.30f;
            Deadline = Now + 12.f;
            Phase = 1;
            return false;

        // 阶段 1：落地后走向起跳台边缘（Y >= 1995），当对岸绝壁 [E] 提示激活时松开 W 并按 E 凌空跨涧插壁
        case 1:
        {
            if (Now < Ready || !Move->IsMovingOnGround())
                return false;
            if (!bStartedWalk)
            {
                bStartedWalk = true;
                Key(EKeys::W, true);
            }
            FVector Prompt;
            if (Pawn->GetActorLocation().Y < 1995.f || !Slide->FindPrompt(Prompt))
                return false;
            UE_LOG(LogTemp, Display, TEXT("DOWNSLIDE_R2_TRIGGER at %s prompt %s Frame=%d"),
                   *Pawn->GetActorLocation().ToCompactString(), *Prompt.ToCompactString(), Frame);
            Key(EKeys::W, false);
            Key(EKeys::E, true);
            Key(EKeys::E, false);
            Deadline = Now + 12.f;
            Phase = 2;
            return false;
        }

        // 阶段 2：记录五阶段流转，待在庭院地面安全着陆后执行全部验收断言
        case 2:
            if (Slide->State == EDownSlideState::Entering)
                bEntered = true;
            else if (Slide->State == EDownSlideState::TwoHands)
                bTwoHands = true;
            else if (Slide->State == EDownSlideState::Switching)
                bSwitched = true;
            else if (Slide->State == EDownSlideState::OneHand)
                bOneHand = true;
            else if (Slide->State == EDownSlideState::Landing)
                bLanded = true;

            if (!bEntered || Slide->Active() || !Move->IsMovingOnGround())
                return false;

            // 打印路线 2 完成总结日志
            UE_LOG(LogTemp, Display,
                   TEXT("DOWNSLIDE_R2_COMPLETE at %s rot=%s | HandDist=%.2f cm OneHandFootGap=%.2f cm | "
                        "Phases=(Enter=%d Two=%d Switch=%d One=%d Land=%d) Frame=%d"),
                   *Pawn->GetActorLocation().ToCompactString(), *Pawn->GetActorRotation().ToCompactString(),
                   MinHandDist, MinOneHandFootGap, int32(bEntered), int32(bTwoHands), int32(bSwitched),
                   int32(bOneHand), int32(bLanded), Frame);

            // 断言：完整经历跨深渊入壁到 180 度蹬墙落地全五阶段
            Test->TestTrue(TEXT("R2 Entered DownSlide across chasm"), bEntered);
            Test->TestTrue(TEXT("R2 Entered TwoHands loop"), bTwoHands);
            Test->TestTrue(TEXT("R2 Executed TwoHands->OneHand Switch"), bSwitched);
            Test->TestTrue(TEXT("R2 Entered OneHand loop"), bOneHand);
            Test->TestTrue(TEXT("R2 Executed 180-deg Land kick-off"), bLanded);
            // 断言：持刀手紧贴垂直绝壁（< 22cm）且单手阶段双脚前掌紧踩 90 度绝壁（< 8cm）
            Test->TestTrue(TEXT("R2 Dagger hand close to sheer cliff"), MinHandDist < 22.0);
            Test->TestTrue(TEXT("R2 OneHand feet pressed flush to 90-deg cliff"), MinOneHandFootGap < 8.0);
            // 断言：落地位置落在垂直绝壁前方的开阔庭院区间 Y in (1900, 2260)
            Test->TestTrue(TEXT("R2 Landed in open courtyard Y in [1900..2260]"),
                           Pawn->GetActorLocation().Y > 1900.f && Pawn->GetActorLocation().Y < 2260.f);
            // 断言：高度落回训练场主地板（Z ~ 98 ± 12cm）且俯仰角回正（|Pitch| < 2 度）
            Test->TestTrue(TEXT("R2 Landed on Training Floor Z ~ 98"),
                           FMath::Abs(Pawn->GetActorLocation().Z - 98.f) < 12.f);
            Test->TestTrue(TEXT("R2 Landed upright Pitch ~ 0"), FMath::Abs(Pawn->GetActorRotation().Pitch) < 2.f);
            // 断言：因绝壁位于 +Y 侧、法线指向 -Y，蹬离后空翻落地时角色应面朝背离绝壁的 -Y 方向（点积 > 0.80）
            Test->TestTrue(TEXT("R2 Landed facing away from sheer wall (-Y)"),
                           FVector::DotProduct(Pawn->GetActorForwardVector().GetSafeNormal2D(), FVector(0.f, -1.f, 0.f)) >
                               0.80);

            // 停留 0.45 秒后收尾
            Ready = Now + 0.45f;
            Phase = 3;
            return false;

        // 阶段 3：等待收尾停留结束，归还视角并销毁抓拍相机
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
    // 路线 2 抓拍相机弱引用
    TWeakObjectPtr<ACameraActor> Camera;
    // 所属自动化测试实例指针
    FAutomationTestBase *Test;
    // Phase: 阶段编号(0~3)；Frame: 连续截图帧号
    int32 Phase = 0, Frame = 0;
    // Ready: 稳定/收尾等待时间戳；Deadline: 当前阶段超时时间戳
    float Ready = 0.f, Deadline = 0.f;
    // 平滑插值后的机位与注视焦点
    FVector SmoothEye = FVector::ZeroVector, SmoothFocus = FVector::ZeroVector;
    // 上一帧日志记录的状态
    EDownSlideState LastLoggedState = EDownSlideState::Idle;
    // 是否已开始走向起跳台边缘
    bool bStartedWalk = false;
    // 五大滑降阶段命中标记
    bool bEntered = false, bTwoHands = false, bSwitched = false, bOneHand = false, bLanded = false;
    // 垂直绝壁实测最小持刃手距离与单手阶段脚掌距离（cm）
    double MinHandDist = TNumericLimits<double>::Max();
    double MinOneHandFootGap = TNumericLimits<double>::Max();
};
} // namespace

// 注册路线 1（陡崖顶边缘插刃滑降）自动化测试："PhantomZeroAction.Traversal.PlayDownSlide"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDownSlideTest, "PhantomZeroAction.Traversal.PlayDownSlide",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
// 路线 1 测试入口
bool FDownSlideTest::RunTest(const FString &Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FDownSlideRoute(this));
    return true;
}

// 注册路线 2（跨深渊反身插垂直绝壁滑降）自动化测试："PhantomZeroAction.Traversal.PlayDownSlideOpposite"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDownSlideOppositeTest, "PhantomZeroAction.Traversal.PlayDownSlideOpposite",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
// 路线 2 测试入口
bool FDownSlideOppositeTest::RunTest(const FString &Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FDownSlideOppositeRoute(this));
    return true;
}
// 结束 WITH_DEV_AUTOMATION_TESTS 条件编译块
#endif
