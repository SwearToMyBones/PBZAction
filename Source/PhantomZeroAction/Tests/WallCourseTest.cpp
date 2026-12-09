// 仅在启用开发自动化测试的构建中编译此文件
#if WITH_DEV_AUTOMATION_TESTS
// 引入项目玩家角色类头文件（包含 WallTraversal 和 TraversalCoordinator 组件）
#include "Core/PBZPlayerCharacter.h"
// 引入翻墙/撑越/蹬墙组件头文件（用于读取当前动作名 Wall->Action 及 Active() 状态）
#include "Traversal/Wall/WallTraversalComponent.h"
// 引入梯子 Actor 头文件，用于在第一条测试路线中临时生成竞争梯子以验证交互优先级
#include "Traversal/Ladder/LadderActor.h"
// 引入翻越总协调器组件头文件（用于测试多系统共存时的提示优先级 QueryInteraction 与互斥锁 GetActiveAction）
#include "Core/TraversalCoordinatorComponent.h"
// 引入骨骼网格体组件头文件，用于启用强制骨骼刷新并读取手掌/前脚掌 Socket 世界位置
#include "Components/SkeletalMeshComponent.h"
// 引入相机 Actor 头文件，用于抓拍模式下生成追踪相机
#include "Camera/CameraActor.h"
// 引入相机组件头文件，用于设置视场角（FOV）
#include "Camera/CameraComponent.h"
// 引入全局引擎指针头文件
#include "Engine/Engine.h"
// 引入游戏视口客户端头文件，用于获取 UWorld
#include "Engine/GameViewportClient.h"
// 引入角色移动组件头文件，用于检查地面落地和清空移动速度
#include "GameFramework/CharacterMovementComponent.h"
// 引入玩家控制器头文件，用于控制镜头、切换视角和发送模拟按键输入
#include "GameFramework/PlayerController.h"
// 引入模拟输入按键事件参数结构体头文件
#include "InputKeyEventArgs.h"
// 引入 Unreal 自动化测试框架核心头文件
#include "Misc/AutomationTest.h"
// 引入截图请求接口头文件（FScreenshotRequest）
#include "UnrealClient.h"

// 匿名命名空间：定义 14 条翻墙测试用例数据表与潜伏状态机命令
namespace
{
// 单条翻墙测试用例配置结构
struct FWallCase
{
    // 期望触发的翻墙动作/片段名称（如 VaultStand、LowRun、HighStand、UpMidRun、UpHighRun 等）
    const TCHAR *Clip;
    // 该墙体所在测试泳道的 X 坐标（cm）
    float Lane;
    // 墙体顶部或跨越后期望的落脚平面高度 Z（cm）；0 表示跨过矮墙后落回地面，> 250 表示需要蹬墙翻上的高墙
    float Landing;
    // true 表示奔跑助跑触发（按住 W 接近），false 表示原地站立触发
    bool Run;
    // true 表示起翻后在半途松开 W 键，用于测试翻越结束后的急停（RunStop）与稳停在墙顶不掉下
    bool Release = false;
    // 墙体迎面向（靠近角色一侧）的 Y 坐标，默认位于 -1150cm（UpMid 墙略靠前在 -1140cm）
    float FrontY = -1150.f;
};
// 覆盖全套 14 种墙体高度与静/跑/松键组合的翻墙测试矩阵：
// - 泳道 0（矮墙撑越 Vault，落回地面 Z=0）：站立、奔跑、奔跑中途松键急停
// - 泳道 700（低墙 Z=100）：站立、奔跑、奔跑中途松键稳停墙顶
// - 泳道 1400（中高墙 Z=200）：站立、奔跑
// - 泳道 2100（2.5 米高墙 Z=250）：站立、奔跑
// - 泳道 3030（中级蹬墙 UpMid，Z=297.5，FrontY=-1140）：站立、奔跑
// - 泳道 3900（高墙蹬墙 UpHigh，Z=600）：站立、奔跑
const FWallCase Routes[] = {{TEXT("VaultStand"), 0, 0, false},
                            {TEXT("VaultRun"), 0, 0, true},
                            {TEXT("LowStand"), 700, 100, false},
                            {TEXT("LowRun"), 700, 100, true},
                            {TEXT("HighStand"), 1400, 200, false},
                            {TEXT("HighRun"), 1400, 200, true},
                            {TEXT("VaultRun"), 0, 0, true, true},
                            {TEXT("LowRun"), 700, 100, true, true},
                            {TEXT("HighStand"), 2100, 250, false},
                            {TEXT("HighRun"), 2100, 250, true},
                            {TEXT("UpMidStand"), 3030, 297.5f, false, false, -1140.f},
                            {TEXT("UpMidRun"), 3030, 297.5f, true, false, -1140.f},
                            {TEXT("UpHighStand"), 3900, 600.f, false},
                            {TEXT("UpHighRun"), 3900, 600.f, true}};

// 翻墙全套路线自动化潜伏测试命令：
// 逐条遍历 Routes[0..13]，依次验证交互协调器优先级、动作变体选择、手/脚贴墙精度、越顶高度、落点高度及松键急停表现
class FWallRoute : public IAutomationLatentCommand
{
  public:
    // 构造函数：保存所属测试对象指针
    explicit FWallRoute(FAutomationTestBase *InTest) : Test(InTest)
    {
    }
    // 每帧推进当前测试用例（Index）的 6 阶段状态机（Phase 0 ~ Phase 5）
    bool Update() override
    {
        // 获取当前游戏世界、本地玩家控制器及玩家角色 Pawn
        UWorld *World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto *PC = World ? World->GetFirstPlayerController() : nullptr;
        auto *Pawn = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
        // 找不到角色则报错结束
        if (!Pawn)
        {
            Test->AddError(TEXT("Expected training pawn"));
            return true;
        }
        // 获取当前正在测试的墙体用例配置引用
        const auto &Route = Routes[Index];
        // 获取移动组件与翻墙组件指针
        auto *Move = Pawn->GetCharacterMovement();
        auto *Wall = Pawn->WallTraversal.Get();
        // 模拟按键输入 Lambda：Press=true 按下，false 抬起
        const auto Key = [PC](FKey K, bool Press) {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, Press ? IE_Pressed : IE_Released, Press ? 1 : 0));
        };
        // 获取当前游戏世界时间（秒）
        const float Now = World->TimeSeconds;
        // 单阶段超时检测（7 秒）：超时则报告当前用例名、阶段、角色位置与墙体动作名
        if (Phase && Now > Deadline)
        {
            Test->AddError(FString::Printf(TEXT("%s phase %d timeout at %s, action %s"), Route.Clip, Phase,
                                           *Pawn->GetActorLocation().ToCompactString(), *Wall->Action.ToString()));
            return true;
        }
        // 检查命令行是否开启翻墙过程录制抓拍（-WallCapture）
        const bool Capture = FParse::Param(FCommandLine::Get(), TEXT("WallCapture"));
        if (Capture)
        {
            // 若尚未创建抓拍相机，生成一个 FOV=68 度的侧斜视角相机并切换视口
            if (!Camera.IsValid())
            {
                Camera = World->SpawnActor<ACameraActor>();
                if (!Test->TestNotNull(TEXT("Capture camera"), Camera.Get()))
                    return true;
                Camera->GetCameraComponent()->SetFieldOfView(68);
                PC->SetViewTarget(Camera.Get());
            }
            // 每帧将焦点对准角色略偏前上方（沿 -Y 前进方向偏 30cm、上方 25cm）
            const FVector Focus = Pawn->GetActorLocation() + FVector(0, -30, 25);
            // 机位放在角色右后斜上方（+X=380, +Y=220, +Z=140），清晰呈现起跳、手撑/脚蹬和越顶侧面轮廓
            const FVector Eye = Focus + FVector(380, 220, 140);
            Camera->SetActorLocationAndRotation(Eye, (Focus - Eye).Rotation());
        }
        // 从阶段 2（触发交互前夕）起每帧请求一张连续编号截图（WallFrame00000...）
        if (Phase >= 2 && Capture)
            FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("WallFrame%05d"), Frame++), false, false);
        // 根据当前子阶段执行翻墙测试步骤
        switch (Phase)
        {
        // 阶段 0：将角色传送到当前泳道墙前的起跑/站立点，面向 -Y 墙面并等待落地稳定
        case 0:
            // 开启强制每帧骨骼姿势与变换刷新，保证阶段 4 采样手脚 Socket 与墙面距离准确
            Pawn->GetMesh()->VisibilityBasedAnimTickOption =
                EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            // 清除上一条路线残留的移动速度
            Move->StopMovementImmediately();
            // 计算起跑位置：
            // - X 为当前测试泳道 Route.Lane
            // - Y 在墙面 FrontY 前方：站立用例距墙 110cm；奔跑用例在普通墙距墙 460cm、在蹬墙高墙（Landing > 250）距墙 520cm 留足加速距离
            // - Z = 100cm（贴近地板），朝向 Yaw = -90 度（正对 -Y 方向的墙面）
            Pawn->SetActorLocationAndRotation(
                FVector(Route.Lane, Route.FrontY + (Route.Run ? (Route.Landing > 250 ? 520.f : 460.f) : 110.f), 100),
                FRotator(0, -90, 0), false, nullptr, ETeleportType::TeleportPhysics);
            // 控制器镜头对齐 -Y 墙面方向并微俯 -13 度
            PC->SetControlRotation(FRotator(-13, -90, 0));
            // 等待 0.35 秒让物理传送落地稳定
            Ready = Now + .35f;
            break;
        // 阶段 1：等待落地稳定后，若为奔跑用例则按住 W 键开始向墙面助跑
        case 1:
            if (Now < Ready || !Move->IsMovingOnGround())
                return false;
            if (Route.Run)
                Key(EKeys::W, true);
            break;
        // 阶段 2：奔跑用例跑到触发距离后（首条用例还会穿插执行协调器优先级仲裁测试），按 E 发起翻墙
        case 2:
            // 奔跑用例持续靠近，直到距离墙面 FrontY 不超过 320cm（高墙蹬墙）或 220cm（常规撑越/攀爬）
            if (Route.Run && Pawn->GetActorLocation().Y > Route.FrontY + (Route.Landing > 250 ? 320.f : 220.f))
                return false;
            // 仅在第 0 条用例（VaultStand）中顺带测试 TraversalCoordinator 的多交互优先级仲裁机制
            if (Index == 0)
            {
                // 在角色身旁临时生成一个梯子，制造“墙体与梯子同时可交互”的重叠场景
                auto *Coordinator = Pawn->TraversalCoordinator.Get();
                FVector Anchor;
                // 断言：生成梯子前，协调器查询到的交互提示应为墙体（ETraversalAction::Wall）
                Test->TestEqual(TEXT("Wall prompt before overlap"), Coordinator->QueryInteraction(Anchor),
                                ETraversalAction::Wall);
                // 在角色右侧 +112cm 处生成一个临时竞争梯子
                auto *Ladder = World->SpawnActor<ALadderActor>(
                    FVector(Pawn->GetActorLocation().X + 112., Pawn->GetActorLocation().Y, 0.), FRotator::ZeroRotator);
                if (!Test->TestNotNull(TEXT("Temporary competing ladder"), Ladder))
                    return true;
                // 断言：两者同时可用时，梯子（Ladder）的提示优先级高于翻墙（Wall）
                Test->TestEqual(TEXT("Ladder has prompt priority"), Coordinator->QueryInteraction(Anchor),
                                ETraversalAction::Ladder);
                // 断言：仅调用 QueryInteraction 查询提示不得启动任何翻越动作（当前活动动作仍为 None）
                Test->TestEqual(TEXT("Query does not start an action"), Coordinator->GetActiveAction(),
                                ETraversalAction::None);
                // 销毁临时梯子：验证当原先优先级更高的目标消失后，随后按 E 必须重新评估并正确触发翻墙
                Ladder->Destroy();
            }
            // 模拟轻按一次 E 键触发翻墙
            Key(EKeys::E, true);
            Key(EKeys::E, false);
            break;
        // 阶段 3：等待翻墙组件激活，校验所有权互斥锁与选中的动作变体名称，并按需在起翻瞬间松开 W
        case 3:
            if (!Wall->Active())
                return false;
            // 断言：翻越协调器已将移动控制权分配给 Wall 系统
            Test->TestEqual(TEXT("Wall owns movement"), Pawn->TraversalCoordinator->GetActiveAction(),
                            ETraversalAction::Wall);
            // 断言：翻墙进行期间再次尝试触发交互（TryInteract）必须被互斥锁拒绝
            Test->TestFalse(TEXT("Reject another interaction during mantle"), Pawn->TraversalCoordinator->TryInteract());
            // 断言：翻墙组件选择的动作变体名称与当前用例配置 Route.Clip 完全一致
            Test->TestEqual(TEXT("Wall variant"), Wall->Action, FName(Route.Clip));
            // 若当前用例设置了 Release=true，则刚进入翻墙就松开 W，测试后半段无方向输入时的急停或站稳表现
            if (Route.Release)
                Key(EKeys::W, false);
            // 初始化本条路线的最大越顶高度 Peak 与最小接触间隙 ContactGap，供阶段 4 逐帧采样
            Peak = 0;
            ContactGap = TNumericLimits<double>::Max();
            break;
        // 阶段 4：在翻墙全程实时采集最高点与手/脚贴墙精度，待翻越结束落地后执行全套物理与姿态断言
        case 4:
            // 记录翻墙过程中角色到达的最高世界 Z 坐标
            Peak = FMath::Max(Peak, float(Pawn->GetActorLocation().Z));
            // 针对高于 250cm 的蹬墙高墙（UpMid / UpHigh）：测量双脚前掌（ball_l / ball_r）在蹬墙高度段内到墙面 FrontY 的最小垂直距离
            if (Route.Landing > 250)
            {
                for (FName Bone : {FName(TEXT("ball_l")), FName(TEXT("ball_r"))})
                {
                    const FVector Foot = Pawn->GetMesh()->GetSocketLocation(Bone);
                    // 仅在脚部离地 80cm 以上且低于墙顶 Landing 的蹬墙窗口内采样
                    if (Foot.Z > 80. && Foot.Z < Route.Landing)
                        ContactGap = FMath::Min(ContactGap, FMath::Abs(Foot.Y - Route.FrontY));
                }
            }
            // 针对常规撑越/中低墙（Landing <= 250）：测量双手中指根部（middle_01_l / middle_01_r）到墙顶前缘平面的最小 2D 距离
            else
            {
                for (FName Bone : {FName(TEXT("middle_01_l")), FName(TEXT("middle_01_r"))})
                {
                    const FVector Hand = Pawn->GetMesh()->GetSocketLocation(Bone);
                    // 计算手部进入墙体深度（沿 -Y 方向越过 FrontY 的距离）
                    const double Depth = -Hand.Y + Route.FrontY;
                    // 将深度钳制到墙顶撑手有效区间（矮墙撑越宽 45cm，平台低/高墙顶宽 95cm）并求超出量
                    const double Along = Depth - FMath::Clamp(Depth, 0., Route.Landing == 0 ? 45. : 95.);
                    // 计算手部相对墙顶面高度（矮墙墙高 100cm，其余取 Route.Landing）的垂直偏差
                    const double Vertical = Hand.Z - FMath::Max(100.f, Route.Landing);
                    // 更新手部到墙顶有效撑手表面的最小欧氏距离
                    ContactGap = FMath::Min(ContactGap, FMath::Sqrt(Along * Along + Vertical * Vertical));
                }
            }
            // 累计记录是否观测到奔跑撑越松键后的急停过渡动作 RunStop
            bStopped |= Wall->Action == TEXT("RunStop");
            // 翻墙尚未结束或角色尚未脚踏实地时，继续等待下一帧
            if (Wall->Active() || !Move->IsMovingOnGround())
                return false;
            // 翻墙结束并落地后确保释放 W 键
            Key(EKeys::W, false);
            // 断言：落地后协调器已释放翻墙控制权，活动动作恢复为 None
            Test->TestEqual(TEXT("Movement released after landing"), Pawn->TraversalCoordinator->GetActiveAction(),
                            ETraversalAction::None);
            // 打印本条翻墙用例的最高点、落点坐标与手/脚贴墙最小间隙日志
            UE_LOG(LogTemp, Display, TEXT("WALL_ROUTE %s peak %.1f landed %s"), Route.Clip, Peak,
                   *Pawn->GetActorLocation().ToCompactString());
            UE_LOG(LogTemp, Display, TEXT("WALL_CONTACT %s %.2f cm"), Route.Clip, ContactGap);
            // 断言接触精度：蹬墙脚掌贴墙面误差 < 12cm；撑越/爬墙手掌贴墙顶面误差 < 7cm
            Test->TestTrue(Route.Landing > 250 ? TEXT("Wall-kick foot reaches wall face")
                                               : TEXT("Hand reaches the top surface"),
                           ContactGap < (Route.Landing > 250 ? 12. : 7.));
            // 断言：角色已充分越过墙体前缘（进入 FrontY 后方超过 40cm）
            Test->TestTrue(TEXT("Crossed front edge"), Pawn->GetActorLocation().Y < Route.FrontY - 40.f);
            // 断言：翻墙轨迹峰值高度确实越过了墙体（至少大于 175cm 或 墙顶 + 80cm）
            Test->TestTrue(TEXT("Cleared wall"), Peak > FMath::Max(175.f, Route.Landing + 80.f));
            // 断言：角色落地后的胶囊中心高度精确位于“期望平面高度 + 98cm（胶囊半高）”的 8cm 容差内
            Test->TestTrue(TEXT("Landed on expected surface"),
                           FMath::Abs(Pawn->GetActorLocation().Z - Route.Landing - 98) < 8);
            // 停留 0.25 秒观察落地后是否站稳不滑落
            Ready = Now + .25f;
            break;
        // 阶段 5：落地观察期满后，检查松键用例是否稳停在墙顶，随后切换到下一条路线或收尾结束
        case 5:
            if (Now < Ready)
                return false;
            // 对于“半途松键且落点在高台上（Landing > 0）”的用例（如 LowRun Release），断言 0.25 秒后仍稳稳站在高台上没有滑落
            if (Route.Release && Route.Landing > 0)
                Test->TestTrue(TEXT("Released mantle stays on deck"), Move->IsMovingOnGround() &&
                               FMath::Abs(Pawn->GetActorLocation().Z - Route.Landing - 98) < 6);
            // 推进路线下标；若全部 14 条路线均已完成，执行清理与全局断言并结束测试
            if (++Index == UE_ARRAY_COUNT(Routes))
            {
                // 若创建过抓拍相机，将视口归还给玩家角色并销毁相机
                if (Camera.IsValid())
                {
                    PC->SetViewTarget(Pawn);
                    Camera->Destroy();
                }
                // 断言：在奔跑撑越半途松键的用例中，确实播放了 RunStop 急停动画
                Test->TestTrue(TEXT("Released running vault plays stop"), bStopped);
                return true;
            }
            // 未测完所有路线时，将阶段重置为 0 开始下一条用例
            Phase = 0;
            return false;
        }
        // 推进到本路线的下一阶段，并将单阶段超时重置为 7 秒
        ++Phase;
        Deadline = Now + 7;
        return false;
    }

  private:
    // 抓拍模式下的侧斜追踪相机弱指针
    TWeakObjectPtr<ACameraActor> Camera;
    // 所属自动化测试实例指针
    FAutomationTestBase *Test;
    // Index: 当前正在执行的 Routes 数组下标(0..13)；Phase: 阶段号(0..5)；Frame: 截图帧计数
    int32 Index = 0, Phase = 0, Frame = 0;
    // Ready: 稳定等待时间戳；Deadline: 当前阶段超时时间戳；Peak: 当前用例最高 Z 值
    float Ready = 0, Deadline = 0, Peak = 0;
    // 当前用例中记录到的最小手/脚到墙面接触间隙（cm）
    double ContactGap = 0;
    // 全程是否观测到奔跑松键急停动作 RunStop
    bool bStopped = false;
};
} // namespace
// 注册翻墙全路线自动化测试："PhantomZeroAction.Traversal.PlayWalls"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWallTraversalTest, "PhantomZeroAction.Traversal.PlayWalls",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
// 测试入口：将 FWallRoute 潜伏命令排入自动化测试队列
bool FWallTraversalTest::RunTest(const FString &Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FWallRoute(this));
    return true;
}
// 结束 WITH_DEV_AUTOMATION_TESTS 条件编译块
#endif


