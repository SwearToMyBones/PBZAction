// 仅在启用开发自动化测试的构建中编译此测试文件
#if WITH_DEV_AUTOMATION_TESTS
// 引入项目玩家角色类头文件（包含 GapTraversal、TraversalCoordinator 等组件）
#include "Core/PBZPlayerCharacter.h"
// 引入飞索跨沟（Gap）翻越组件头文件（提供 EGapPhase 阶段枚举、FindInteraction 等接口）
#include "Traversal/Gap/GapTraversalComponent.h"
// 引入场景跨沟点位 Actor 头文件（提供可临时调整测试的落地区域盒 LandArea）
#include "Traversal/Gap/GapTraversalPoint.h"
// 引入飞索绳索视觉组件头文件（实例化静态网格组件，用 GetInstanceCount() 验证绳索显隐与销毁）
#include "Traversal/Gap/GapTetherComponent.h"
// 引入翻越总协调器组件头文件，用于验证交互提示查询、互斥锁定与释放
#include "Core/TraversalCoordinatorComponent.h"
// 引入动画实例头文件，用于在路线 2 飞行途中强制打断蒙太奇测试异常恢复
#include "Animation/AnimInstance.h"
// 引入相机 Actor 头文件，用于抓拍模式下生成追踪相机
#include "Camera/CameraActor.h"
// 引入相机组件头文件，用于配置视场角（FOV）
#include "Camera/CameraComponent.h"
// 引入盒体碰撞组件头文件，用于在路线 3 飞行途中动态生成实体障碍墙测试碰撞扫描中止
#include "Components/BoxComponent.h"
// 引入骨骼网格体组件头文件，用于获取角色 AnimInstance
#include "Components/SkeletalMeshComponent.h"
// 引入引擎全局对象指针头文件
#include "Engine/Engine.h"
// 引入游戏视口客户端头文件，用于获取 UWorld
#include "Engine/GameViewportClient.h"
// 引入 Actor 迭代器工具头文件
#include "EngineUtils.h"
// 引入角色移动组件头文件，用于检测着地状态、MovementMode 与清零速度
#include "GameFramework/CharacterMovementComponent.h"
// 引入玩家控制器头文件，用于视角控制与注入模拟按键
#include "GameFramework/PlayerController.h"
// 引入模拟按键事件参数结构体头文件
#include "InputKeyEventArgs.h"
// 引入 Unreal 自动化测试框架核心头文件
#include "Misc/AutomationTest.h"
// 引入截图请求接口头文件（FScreenshotRequest）
#include "UnrealClient.h"

// 匿名命名空间：封装飞索跨沟 5 路线全维度测试潜伏命令
namespace
{
// 飞索跨沟潜伏自动化测试命令：
// 连续执行 5 条路线（Route 0 ~ Route 4），全面验证正常跨沟、按住前进提前打断收势、异常容错与双向折返：
// - Route 0：从远处助跑到沟边停下，静止按 E 跨沟，验证远处无误提示、完整落地收势时长（约 3.457s）及对岸落点
// - Route 1：按住 W 持续前进并触发 E 跨沟，验证长按方向键会提前切出落地收势（约 1.744s）且落地后无缝继续奔跑
// - Route 2：先抬高落地区域验证无落脚面时拒绝起飞，再正常起飞后中途强制打断蒙太奇，验证安全中止并清理绳索与控制权
// - Route 3：飞行途中在航线上动态生成实心障碍盒（BlockAll），验证移动 Sweep 扫到障碍物立即停下不穿模
// - Route 4：从远端高台反向面向原平台（+X）按 E 双向跨沟返回原始绿石高台
class FGapRoute : public IAutomationLatentCommand
{
  public:
    // 构造函数：保存所属自动化测试基类指针
    explicit FGapRoute(FAutomationTestBase *InTest) : Test(InTest) {}
    // 每帧推进当前路线（Route 0~4）的子步骤（Step 0~6）
    bool Update() override
    {
        // 获取当前游戏世界、本地玩家控制器与玩家角色 Pawn
        UWorld *World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto *PC = World ? World->GetFirstPlayerController() : nullptr;
        auto *Pawn = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
        // 断言玩家角色有效
        if (!Test->TestNotNull(TEXT("Training pawn"), Pawn))
            return true;
        // 获取跨沟组件、翻越总协调器、角色移动组件及绳索视觉表现组件
        auto *Gap = Pawn->GapTraversal.Get();
        auto *Coordinator = Pawn->TraversalCoordinator.Get();
        auto *Move = Pawn->GetCharacterMovement();
        auto *Line = Pawn->FindComponentByClass<UGapTetherComponent>();
        // 断言绳索视觉表现组件必须存在
        if (!Test->TestNotNull(TEXT("Tether presentation"), Line))
            return true;
        // 获取当前世界时间（秒）与角色当前位置
        const float Now = World->TimeSeconds;
        const FVector Pos = Pawn->GetActorLocation();
        // 解析两种可选截图录制开关：正向路线 0~1（-GapCapture）与反向折返路线 4（-GapReturnCapture）
        const bool Capture = FParse::Param(FCommandLine::Get(), TEXT("GapCapture"));
        const bool ReturnCapture = FParse::Param(FCommandLine::Get(), TEXT("GapReturnCapture"));
        // 模拟按键 Lambda：Down=true 按下，Down=false 抬起
        const auto Key = [PC](FKey K, bool Down) {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, Down ? IE_Pressed : IE_Released, Down ? 1 : 0));
        };
        // 单步超时保护（12 秒）：超时报告当前路线编号、步骤与位置并失败结束
        if (Step && Now > Deadline)
        {
            Test->AddError(FString::Printf(TEXT("Gap route %d step %d timeout at %s"), Route, Step, *Pos.ToString()));
            return true;
        }
        // 正向录制（Route 0 和 Route 1，从 Step 2 起）：跟踪角色向 -X 跨沟的侧面视角并保存帧图 GapFrame00000...
        if (Capture && Route < 2 && Step >= 2 && Camera.IsValid())
        {
            const FVector Focus = Pos + FVector(-145, 0, 5);
            const FVector Eye = Focus + (Route == 0 ? FVector(420, 655, 245) : FVector(600, 235, 235));
            Camera->SetActorLocationAndRotation(Eye, (Focus - Eye).Rotation());
            FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("GapFrame%05d"), Frame++), false, false);
        }
        // 反向折返录制（Route 4，从 Step 2 起）：跟踪角色向 +X 返回绿石高台的侧面视角并保存帧图 GapReturnFrame00000...
        if (ReturnCapture && Route == 4 && Step >= 2 && Camera.IsValid())
        {
            const FVector Focus = Pos + FVector(220, 40, 45);
            const FVector Eye = Focus + FVector(-460, 680, 250);
            Camera->SetActorLocationAndRotation(Eye, (Focus - Eye).Rotation());
            FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("GapReturnFrame%05d"), Frame++), false, false);
        }
        // 用于接收协调器 QueryInteraction 返回的交互提示世界锚点
        FVector Anchor;
        // 按当前步骤执行跨沟状态机逻辑
        switch (Step)
        {
        // 步骤 0：初始化可选抓拍相机，按路线编号传送角色到对应起点，并重置本趟的观测标记
        case 0:
            // 若开启了任意抓拍开关且相机尚未创建，生成一个 FOV=72 度的追踪相机并切换视口
            if ((Capture || ReturnCapture) && !Camera.IsValid())
            {
                Camera = World->SpawnActor<ACameraActor>();
                Camera->GetCameraComponent()->SetFieldOfView(72);
                PC->SetViewTarget(Camera.Get());
            }
            // 清零上一条路线遗留的移动速度
            Move->StopMovementImmediately();
            // 路线 4（双向折返）：传送至远端对岸高台 (-3520, 0, 440)，面朝 +X（Yaw=0）看回原始绿石平台
            if (Route == 4)
            {
                Pawn->SetActorLocationAndRotation(FVector(-3520, 0, 440), FRotator(0, 0, 0), false, nullptr,
                                                  ETeleportType::TeleportPhysics);
                PC->SetControlRotation(FRotator(-8, 0, 0));
            }
            // 路线 0~3（正向跨沟）：路线 0 从较远位置 (-330, 0, 100) 起跑测远程无提示；路线 1~3 直接放到沟边绿石台 (-2190, 0, 520)，均面朝 -X（Yaw=180）
            else
            {
                Pawn->SetActorLocationAndRotation(FVector(Route == 0 ? -330 : -2190, 0, Route == 0 ? 100 : 520),
                                                  FRotator(0, 180, 0), false, nullptr, ETeleportType::TeleportPhysics);
                PC->SetControlRotation(FRotator(-12, 180, 0));
            }
            // 先置为坠落态让角色在重力下稳稳贴合脚下地面
            Move->SetMovementMode(MOVE_Falling);
            // 等待 0.3 秒落地稳定，并重置本趟绳索可见、飞行、着陆、打断四个观察布尔标志
            Ready = Now + .3f;
            SawLine = SawFlight = SawLanding = Interrupted = false;
            break;
        // 步骤 1：等待落地稳定；路线 0 额外验证远离沟口时无跨沟提示，然后按住 W 跑向沟口
        case 1:
            if (Now < Ready || !Move->IsMovingOnGround())
                return false;
            if (Route == 0)
            {
                // 断言：身处远离跨沟点的位置时，交互查询必须返回 None（不得隔空弹出远程提示）
                Test->TestEqual(TEXT("No remote prompt"), Coordinator->QueryInteraction(Anchor), ETraversalAction::None);
                // 按住 W 沿 -X 方向跑向绿石高台沟边
                Key(EKeys::W, true);
            }
            break;
        // 步骤 2：控制角色到达起跳区并决定按键策略（路线 0 停下静止起跳，路线 1 开始按住 W 跑动起跳）
        case 2:
            // 路线 0 持续向 -X 跑，直到进入沟口区域（X <= -2240）
            if (Route == 0 && Pos.X > -2240)
                return false;
            // 路线 0 到达沟口后松开 W，验证静止触发的完整落地恢复
            if (Route == 0)
                Key(EKeys::W, false);
            // 路线 1 按住 W 保持前进输入不松手，验证跑动触发与落地提前打断收势
            if (Route == 1)
                Key(EKeys::W, true);
            // 稍作停顿（路线 1 等待 0.18s 进入跑动，其余等待 0.24s 站稳）再进入步骤 3 按 E
            Ready = Now + (Route == 1 ? .18f : .24f);
            break;
        // 步骤 3：验证沟口 [E] 提示有效（含路线 4 锚点方向校验、路线 2 无地面拒绝起飞校验），随后按 E 启动跨沟
        case 3:
        {
            if (Now < Ready)
                return false;
            // 断言：在标记的跨沟点边缘，总协调器必须查询到 ETraversalAction::Gap 交互提示
            if (!Test->TestTrue(TEXT("E available at marked gap"),
                                Coordinator->QueryInteraction(Anchor) == ETraversalAction::Gap))
                return true;
            // 路线 4（反向返回）：断言提示锚点 X > -2600，确实指向原侧的绿石高台而非原地
            if (Route == 4)
                Test->TestTrue(TEXT("Return prompt points to original green deck anchor"), Anchor.X > -2600);
            // 路线 2 专项负向校验：将落地区域组件 LandArea 临时抬高 400cm 使其悬空无地面，验证系统会安全拒绝起飞，测完再还原
            if (Route == 2)
            {
                FVector Center;
                auto *Point = Gap->FindInteraction(Center);
                if (!Test->TestNotNull(TEXT("Gap point"), Point))
                    return true;
                // 保存原始相对坐标
                const auto Saved = Point->LandArea->GetRelativeLocation();
                // 临时把目标落地区抬高到半空，模拟缺少可站立落脚面的异常关卡配置
                Point->LandArea->SetRelativeLocation(Saved + FVector(0,0,400));
                // 断言：找不到有效落脚面时，TryInteract() 必须返回 false 拒绝跨沟
                Test->TestFalse(TEXT("No crossing without a landing surface"), Coordinator->TryInteract());
                // 立刻还原 LandArea 的原始相对位置，继续后续正常起飞与中途打断测试
                Point->LandArea->SetRelativeLocation(Saved);
            }
            // 模拟轻按一次 E 键发起飞索跨沟，并记录起始时间戳 Started 用于精确校验总耗时
            Key(EKeys::E, true);
            Key(EKeys::E, false);
            Started = Now;
            UE_LOG(LogTemp, Display, TEXT("GAP_START %d frame %d"), Route, Frame);
            break;
        }
        // 步骤 4：等待跨沟组件激活，断言处于地面起步阶段（Start）、禁止重复按 E 且总协调器已独占控制权
        case 4:
            if (!Gap->Active())
                return false;
            // 断言：初始必须先进入 EGapPhase::Start 阶段（起射绳索/蓄力起跳）
            Test->TestEqual(TEXT("Ground start"), Gap->Phase, EGapPhase::Start);
            // 断言：跨沟过程中重复调用 TryInteract() 必须被拒绝
            Test->TestFalse(TEXT("No duplicate E"), Coordinator->TryInteract());
            // 断言：翻越总协调器已把活动控制权授予 ETraversalAction::Gap
            Test->TestEqual(TEXT("Gap owns movement"), Coordinator->GetActiveAction(), ETraversalAction::Gap);
            break;
        // 步骤 5：全程监测绳索实例化显隐与阶段流转，并在路线 2/3 注入打断与障碍物，结束后执行各路线专属验收断言
        case 5:
            // 累计观察：绳索网格实例数是否曾 > 0，是否经历过 Flight 飞行期与 Landing 落地期
            SawLine |= Line->GetInstanceCount() > 0;
            SawFlight |= Gap->Phase == EGapPhase::Flight;
            SawLanding |= Gap->Phase == EGapPhase::Landing;
            // 路线 2（中途动画打断测试）：当飞到深渊中段（X < -2550）时，用 0 秒混出强制停播蒙太奇模拟受击打断
            if (Route == 2 && Gap->Phase == EGapPhase::Flight && Pos.X < -2550 && !Interrupted)
            {
                Pawn->GetMesh()->GetAnimInstance()->Montage_Stop(0.f);
                Interrupted = true;
            }
            // 路线 3（动态障碍物碰撞测试）：刚进入飞行期后，立刻在前方航线 X=-2910 处生成一堵 BlockAll 实心碰撞盒，考验移动 Sweep 检测
            if (Route == 3 && Gap->Phase == EGapPhase::Flight && !Blocker.IsValid())
            {
                // 在交互开始后动态引入新的实心障碍物，检验跨沟飞行中的 Sweep 扫掠碰撞保护
                Blocker = World->SpawnActor<AActor>();
                auto *Box = NewObject<UBoxComponent>(Blocker.Get());
                Blocker->SetRootComponent(Box);
                // 设置盒体半尺寸（厚 50cm、宽 440cm、高 700cm）足以封堵整个飞行截面
                Box->SetBoxExtent(FVector(25, 220, 350));
                // 设为全通道阻挡碰撞预设（BlockAll）
                Box->SetCollisionProfileName(TEXT("BlockAll"));
                // 摆放在飞行路径中段 (-2910, 0, 500) 并注册碰撞组件生效
                Box->SetWorldLocation(FVector(-2910, 0, 500));
                Box->RegisterComponent();
            }
            // 跨沟组件仍处于活动状态时继续等待下一帧
            if (Gap->Active())
                return false;
            // 公共结束断言：无论正常完成还是异常中止，都必须满足以下四条不变量
            // 1) 过程中确实渲染了飞索且进入了飞行阶段
            Test->TestTrue(TEXT("Line and flight were visible"), SawLine && SawFlight);
            // 2) 结束后绳索网格实例已全部清空归零（无残留悬空绳索）
            Test->TestEqual(TEXT("Line removed"), Line->GetInstanceCount(), 0);
            // 3) 翻越协调器已释放控制权（回归 None）
            Test->TestEqual(TEXT("Control released"), Coordinator->GetActiveAction(), ETraversalAction::None);
            // 4) 角色移动模式已恢复（不再处于 MOVE_None 卡死状态）
            Test->TestTrue(TEXT("Movement restored"), Move->MovementMode != MOVE_None);
            // 输出本路线耗时、最终坐标与截图帧号日志
            UE_LOG(LogTemp, Display, TEXT("GAP_ROUTE %d duration %.3f end %s frames %d"), Route, Now-Started,
                   *Pos.ToCompactString(), Frame);
            // 路线 2 专属断言：必须在进入落地阶段前成功被外部打断，随后直接切入路线 3
            if (Route == 2)
            {
                Test->TestTrue(TEXT("Interrupted before landing"), Interrupted && !SawLanding);
                ++Route;
                Step = 0;
                return false;
            }
            // 路线 3 专属断言：飞行 Sweep 必须在碰到障碍盒（X=-2910，厚度 25cm + 胶囊半径）前停下（X 位于 -2885 ~ -2750 间且未进入落地期）
            if (Route == 3)
            {
                Test->TestTrue(TEXT("Sweep stops before new obstacle"), Blocker.IsValid() && !SawLanding &&
                               Pos.X > -2885 && Pos.X < -2750);
                // 清理临时生成的动态障碍物，避免阻挡后续路线 4 返回
                if (Blocker.IsValid())
                    Blocker->Destroy();
                ++Route;
                Step = 0;
                return false;
            }
            // 路线 4 专属断言：双向折返完整经历落地阶段，并稳稳回到原始绿石高台（X in (-2350, -1650), Z ~ 518 ± 8）
            if (Route == 4)
            {
                Test->TestTrue(TEXT("Returned cleanly onto original green stone deck"),
                               SawLanding && Pos.X > -2350 && Pos.X < -1650 && FMath::Abs(Pos.Z - 518) < 8);
                Ready = Now + .38f;
                EndX = Pos.X;
                break;
            }
            // 路线 0 与路线 1 专属断言：完整落到对岸远端高台（X < -3450, Z ~ 438 ± 8）
            Test->TestTrue(TEXT("Landed on far deck"), SawLanding && Pos.X < -3450 && FMath::Abs(Pos.Z-438) < 8);
            // 断言时长差异：静止跨沟（路线 0）播完完整落地收势耗时约 3.457 秒，长按 W（路线 1）提前打断收势仅约 1.744 秒（各允许 0.1 秒容差）
            Test->TestTrue(TEXT("Held input resumes earlier than full recovery"),
                           Route == 0 ? FMath::Abs(Now-Started-3.457f) < .1f : FMath::Abs(Now-Started-1.744f) < .1f);
            // 设置 0.38 秒落地后观察窗并记录结束瞬间的 X 坐标 EndX（用于验证路线 1 落地后持续向前奔跑）
            Ready = Now + .38f;
            EndX = Pos.X;
            break;
        // 步骤 6：等待落地后 0.38 秒，验证角色稳踏可行走地面；路线 1 验证持续奔跑位移；路线 4 结束清理相机并退出测试
        case 6:
            if (Now < Ready)
                return false;
            // 断言：落地 0.38 秒后角色仍处于正常地面行走状态
            Test->TestTrue(TEXT("Walkable landing"), Move->IsMovingOnGround());
            // 路线 1 一直按着 W：此时松开 W 并断言角色在落地后 0.38 秒内沿 -X 方向又跑出了超过 40cm
            if (Route == 1)
            {
                Key(EKeys::W, false);
                Test->TestTrue(TEXT("Run continues after landing"), Pos.X < EndX - 40);
            }
            // 路线 4 是最后一条路线：归还视口并销毁抓拍相机，返回 true 完成全部测试
            if (Route == 4)
            {
                if (Camera.IsValid())
                {
                    PC->SetViewTarget(Pawn);
                    Camera->Destroy();
                }
                return true;
            }
            // 推进到下一条路线并将步骤归零
            ++Route;
            Step = 0;
            return false;
        }
        // 进入本路线的下一步，并将单步超时截止时间设为 12 秒
        ++Step;
        Deadline = Now + 12;
        return false;
    }

  private:
    // 所属自动化测试实例指针
    FAutomationTestBase *Test;
    // 抓拍模式用的追踪相机弱引用
    TWeakObjectPtr<ACameraActor> Camera;
    // 路线 3 动态生成的航线阻挡障碍物弱引用
    TWeakObjectPtr<AActor> Blocker;
    // Route: 当前路线编号(0~4)；Step: 当前步骤编号(0~6)；Frame: 连续抓拍帧号
    int32 Route = 0, Step = 0, Frame = 0;
    // Deadline: 超时截止时间；Ready: 等待稳定时间戳；Started: 按 E 发起跨沟的时间戳；EndX: 落地瞬间 X 坐标
    float Deadline = 0, Ready = 0, Started = 0, EndX = 0;
    // 过程观测标志：是否见过飞索网格实例、是否经历飞行期、是否经历落地期、是否已触发路线 2 中途打断
    bool SawLine = false, SawFlight = false, SawLanding = false, Interrupted = false;
};
}

// 注册飞索跨沟自动化测试："PhantomZeroAction.Traversal.PlayGap"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGapCourseTest, "PhantomZeroAction.Traversal.PlayGap",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
// 测试入口：将 FGapRoute 潜伏命令排入自动化队列
bool FGapCourseTest::RunTest(const FString &Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FGapRoute(this));
    return true;
}
// 结束 WITH_DEV_AUTOMATION_TESTS 条件编译块
#endif
