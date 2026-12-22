// ============================================================================
// 文件说明：PBZPlayerCharacter.cpp
// 作用：实现核心玩家角色 APBZPlayerCharacter 的组件装配、按键绑定以及全套穿越系统的输入路由逻辑。
// ============================================================================

// 引入自身头文件（必须作为 .cpp 第一个 #include）
#include "Core/PBZPlayerCharacter.h"
#include "AbilitySystemComponent.h"
#include "Abilities/TraversalTags.h"
#include "CombatTags.h"
#include "Attributes/CombatAttributeSet.h"
#include "Input/CombatInputResolverComponent.h"
#include "Combo/CombatComboComponent.h"
#include "Combo/CombatWeaponDefinition.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Equipment/WeaponEquipmentComponent.h"
#include "Presentation/WeaponPresentationComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Presentation/TraversalEffectComponent.h"
#include "Traversal/Gap/GapTetherComponent.h"
// 引入穿越总协调组件头文件，用于查询当前激活的穿越动作及分派交互
#include "Core/TraversalCoordinatorComponent.h"
// 引入跨沟槽/钩索腾跃穿越组件
#include "Traversal/Gap/GapTraversalComponent.h"
// 引入梅花桩穿越组件（含 EPlumPoleState 状态枚举与各梅花桩接口）
#include "Traversal/PlumPole/PlumPoleTraversalComponent.h"
// 引入梯子攀爬组件
#include "Traversal/Ladder/LadderTraversalComponent.h"
// 引入翻墙/蹬墙攀爬组件
#include "Traversal/Wall/WallTraversalComponent.h"
// 引入侧跑墙组件
#include "Traversal/SideWallRun/SideWallRunComponent.h"
// 引入峭壁插刀滑降组件
#include "Traversal/DownSlide/DownSlideComponent.h"
// 引入斜坡/沙坡滑行组件
#include "Traversal/SlopeSlide/SlopeSlideComponent.h"
// 引入绳索摆荡组件
#include "Traversal/RopeSwing/RopeSwingComponent.h"
// 引入增强输入组件，用于绑定 MoveAction 的 Completed/Canceled 事件
#include "EnhancedInputComponent.h"
#include "InputAction.h"
// 引入按键键值定义（EKeys::E、EKeys::H、EKeys::LeftShift 等）
#include "InputCoreTypes.h"
// 引入弹簧臂组件完整定义，用于调整相机默认臂长
#include "GameFramework/SpringArmComponent.h"

// 战斗和穿越共用角色上的 ASC，由角色在组件初始化后设置 ActorInfo。
UAbilitySystemComponent* APBZPlayerCharacter::GetAbilitySystemComponent() const
{
    return AbilitySystem;
}

void APBZPlayerCharacter::PostInitializeComponents()
{
    Super::PostInitializeComponents();
    AbilitySystem->InitAbilityActorInfo(this, this);
}

void APBZPlayerCharacter::BeginPlay()
{
    Super::BeginPlay();
    WeaponEquipment->EquipInitialWeapon();
}

bool APBZPlayerCharacter::EquipWeaponByIndex(int32 Index)
{
    return WeaponEquipment->EquipByIndex(Index);
}

bool APBZPlayerCharacter::EquipWeaponByTag(FGameplayTag WeaponTag)
{
    return WeaponEquipment->EquipByTag(WeaponTag);
}

bool APBZPlayerCharacter::CycleNextWeapon()
{
    return WeaponEquipment->CycleNext();
}

bool APBZPlayerCharacter::EquipWeaponDefinition(UCombatWeaponDefinition* WeaponDef)
{
    return WeaponEquipment->EquipDefinition(WeaponDef);
}

void APBZPlayerCharacter::PossessedBy(AController* NewController)
{
    Super::PossessedBy(NewController);
    if (CombatInputResolver)
    {
        CombatInputResolver->ApplyDefaultMappingContext(Cast<APlayerController>(NewController));
    }
}

void APBZPlayerCharacter::OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode)
{
    Super::OnMovementModeChanged(PrevMovementMode, PreviousCustomMode);
    if (!AbilitySystem)
        return;
    const bool bFalling = GetCharacterMovement() && GetCharacterMovement()->IsFalling();
    if (bFalling && !bAirStateTagApplied)
    {
        bAirStateTagApplied = true;
        AbilitySystem->AddLooseGameplayTag(PBZCombatTags::State_InAir);
    }
    else if (!bFalling && bAirStateTagApplied)
    {
        bAirStateTagApplied = false;
        AbilitySystem->RemoveLooseGameplayTag(PBZCombatTags::State_InAir);
        // AirAttackUsed 由战斗技能的 ActivationOwnedTags 持有，落地只撤销自己的 InAir。
    }
}

APBZPlayerCharacter::APBZPlayerCharacter()
{
    SandTrail = CreateDefaultSubobject<USandTrailComponent>(TEXT("SandTrail"));
    SandTrail->SetupAttachment(GetMesh(), TEXT("ball_l"));
    SurfaceContact = CreateDefaultSubobject<USurfaceContactComponent>(TEXT("SurfaceContact"));
    SurfaceContact->SetupAttachment(GetMesh(), TEXT("hand_r"));
    GapTether = CreateDefaultSubobject<UGapTetherComponent>(TEXT("GapTether"));
    GapTether->SetupAttachment(GetRootComponent());
    GapTether->SetAbsolute(true, true, true);
    AbilitySystem = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystem"));
    CombatAttributes = CreateDefaultSubobject<UCombatAttributeSet>(TEXT("CombatAttributes"));
    CombatInputResolver = CreateDefaultSubobject<UCombatInputResolverComponent>(TEXT("CombatInputResolver"));
    CombatCombo = CreateDefaultSubobject<UCombatComboComponent>(TEXT("CombatCombo"));
    WeaponEquipment = CreateDefaultSubobject<UWeaponEquipmentComponent>(TEXT("WeaponEquipment"));
    WeaponPresentation = CreateDefaultSubobject<UWeaponPresentationComponent>(TEXT("WeaponPresentation"));
    WeaponMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WeaponMesh"));
    // 保留已序列化的组件名。握姿和动画挂点由 WeaponPresentation 管理。
    WeaponMesh->SetupAttachment(GetMesh(), TEXT("hand_r"));
    WeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    WeaponMesh->SetGenerateOverlapEvents(false);
    LeftWeaponMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LeftWeaponMesh"));
    LeftWeaponMesh->SetupAttachment(GetMesh(), TEXT("hand_l"));
    LeftWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    LeftWeaponMesh->SetGenerateOverlapEvents(false);
    LeftWeaponMesh->SetVisibility(false);
    // 依次创建 8 个穿越子组件与 1 个总协调组件作为角色的默认子对象（DefaultSubobject），自动随角色序列化和生命周期管理
    GapTraversal = CreateDefaultSubobject<UGapTraversalComponent>(TEXT("GapTraversal"));
    WallTraversal = CreateDefaultSubobject<UWallTraversalComponent>(TEXT("WallTraversal"));
    SideWallRun = CreateDefaultSubobject<USideWallRunComponent>(TEXT("SideWallRun"));
    DownSlide = CreateDefaultSubobject<UDownSlideComponent>(TEXT("DownSlide"));
    SlopeSlide = CreateDefaultSubobject<USlopeSlideComponent>(TEXT("SlopeSlide"));
    RopeSwing = CreateDefaultSubobject<URopeSwingComponent>(TEXT("RopeSwing"));
    LadderTraversal = CreateDefaultSubobject<ULadderTraversalComponent>(TEXT("LadderTraversal"));
    TraversalCoordinator = CreateDefaultSubobject<UTraversalCoordinatorComponent>(TEXT("TraversalCoordinator"));
    // 注意：保留子对象序列化名称 "Traversal"（而非改为 "PlumPoleTraversal"），
    // 以兼容已有角色蓝图资产中针对该子对象保存的运动配置（MotionProfile）覆写数据，避免蓝图属性丢失
    PlumPoleTraversal = CreateDefaultSubobject<UPlumPoleTraversalComponent>(TEXT("Traversal"));
    // 将第三人称相机弹簧臂长度从父类默认的 400 cm 调远至 560 cm，便于观察周围梅花桩、墙体与落点
    GetCameraBoom()->TargetArmLength = 560.f;
}

// 绑定玩家输入：先完成父类基础动作绑定，再追加释放移动监听与专用快捷键绑定
void APBZPlayerCharacter::SetupPlayerInputComponent(UInputComponent *Input)
{
    // 调用父类绑定 JumpAction、MoveAction(Triggered)、LookAction、MouseLookAction
    Super::SetupPlayerInputComponent(Input);
    // 使用 CastChecked 强校验 Input 必为 UEnhancedInputComponent（若类型不符会在调试期直接触发断言崩溃）
    UEnhancedInputComponent *Enhanced = CastChecked<UEnhancedInputComponent>(Input);
    // 监听移动动作正常松开（Completed）事件，用于清空方向与攀爬/转向输入
    Enhanced->BindAction(MoveAction, ETriggerEvent::Completed, this, &APBZPlayerCharacter::ReleaseMove);
    // 监听移动动作被取消（Canceled）事件，同样清理残留移动输入状态
    Enhanced->BindAction(MoveAction, ETriggerEvent::Canceled, this, &APBZPlayerCharacter::ReleaseMove);
    if (InteractAction)
        Enhanced->BindAction(InteractAction, ETriggerEvent::Started, this, &APBZPlayerCharacter::Interact);
    if (ToggleLionHeadAction)
        Enhanced->BindAction(ToggleLionHeadAction, ETriggerEvent::Started, this, &APBZPlayerCharacter::ToggleLionHead);
    if (PoleAttackAction)
        Enhanced->BindAction(PoleAttackAction, ETriggerEvent::Started, this, &APBZPlayerCharacter::PoleAttack);
    if (PoleDashAction)
        Enhanced->BindAction(PoleDashAction, ETriggerEvent::Started, this, &APBZPlayerCharacter::Dash);
    if (CombatInputResolver)
    {
        CombatInputResolver->BindEnhancedInput(Enhanced);
        CombatInputResolver->ApplyDefaultMappingContext(Cast<APlayerController>(GetController()));
    }
    WeaponEquipment->BindInput(*Enhanced);
}

// 处理每帧移动输入：先同步给持续性穿越组件，再根据当前动作所有权决定路由到梅花桩还是普通行走
void APBZPlayerCharacter::DoMove(float Right, float Forward)
{
    // 将前后/左右轴输入实时喂给梯子组件（用于上下攀爬判断与移动键按住检测）
    LadderTraversal->SetClimbInput(Forward, Right);
    // 将左右轴输入实时喂给斜坡滑行组件（用于滑沙/滑坡时的左右微调转向）
    SlopeSlide->SetSteerInput(Right);
    // 若当前角色没有关联控制器，无法获取相机朝向，直接返回
    if (!Controller)
        return;
    // 提取控制器的水平偏航角（Pitch/Roll 置 0），构建水平旋转基准
    const FRotator Yaw(0, Controller->GetControlRotation().Yaw, 0);
    // 将局部输入向量 (Forward, Right, 0) 旋转到世界坐标系，并用 GetSafeNormal() 安全归一化为单位方向向量
    // （当输入接近零向量时 GetSafeNormal() 返回 ZeroVector，避免除以零产生 NaN）
    Heading = Yaw.RotateVector(FVector(Forward, Right, 0)).GetSafeNormal();
    // 告知总协调器当前是否按住了有效移动方向，供各组件（如提前取消收招动作）查询
    TraversalCoordinator->SetMoveInput(!Heading.IsNearlyZero());
    if (CombatCombo)
    {
        CombatCombo->SetDesiredMoveDirection(Heading);
        if (!Heading.IsNearlyZero() && CombatCombo->IsExecutingCombatAbility())
        {
            CombatCombo->NotifyMoveCancelInput();
        }
    }
    // Local input remains available while the GA owns ordinary locomotion.
    const bool bOnPole = AbilitySystem->HasMatchingGameplayTag(TraversalTags::Pole);
    if (!Heading.IsNearlyZero() && (bOnPole || (!AbilitySystem->HasMatchingGameplayTag(TraversalTags::Active) && !AbilitySystem->HasMatchingGameplayTag(PBZCombatTags::State_Active))))
        PlumPoleTraversal->TryTraverse(Heading, false);
    // Entry may have activated a new GA during this input sample.
    if (!AbilitySystem->HasMatchingGameplayTag(TraversalTags::BlockMove) && !AbilitySystem->HasMatchingGameplayTag(PBZCombatTags::State_Active))
        Super::DoMove(Right, Forward);
}

// 玩家松开移动键或移动动作被取消时执行，清零所有缓存的移动与转向输入
void APBZPlayerCharacter::ReleaseMove()
{
    // 通知梯子组件停止攀爬输入
    LadderTraversal->SetClimbInput(0, 0);
    // 通知斜坡滑行组件转向回正（输入归零）
    SlopeSlide->SetSteerInput(0);
    // 告知总协调器当前已不再按住移动键
    TraversalCoordinator->SetMoveInput(false);
    if (CombatCombo)
        CombatCombo->SetDesiredMoveDirection(FVector::ZeroVector);
    // 重置缓存的世界空间移动方向向量为零向量
    Heading = FVector::ZeroVector;
}

// 获取当前动作意图方向：优先采用玩家按键方向，未按方向键时回退到相机正前方或角色自身正前方
FVector APBZPlayerCharacter::InputHeading() const
{
    // 若玩家当前正按着方向键（Heading 非零），直接返回该归一化意图方向
    if (!Heading.IsNearlyZero())
        return Heading;
    // 若未按方向键：有控制器时取相机水平偏航角对应的单位前向向量，否则取角色当前的 Actor 前向向量
    return Controller ? FRotator(0, Controller->GetControlRotation().Yaw, 0).Vector() : GetActorForwardVector();
}

// 触发冲刺/远跳（LeftShift / 手柄 LB）
void APBZPlayerCharacter::Dash()
{
    if (AbilitySystem->HasMatchingGameplayTag(TraversalTags::Pole) ||
        (!AbilitySystem->HasMatchingGameplayTag(TraversalTags::BlockDash) &&
         !AbilitySystem->HasMatchingGameplayTag(PBZCombatTags::State_Active)))
        PlumPoleTraversal->TryTraverse(InputHeading(), true);
}

// 重写跳跃逻辑：按当前激活的穿越动作分派不同的跳出/起跳行为
void APBZPlayerCharacter::Jump()
{
    // 获取当前独占移动权的穿越动作
    const auto Active = TraversalCoordinator->GetActiveAction();
    // 若正在侧跑墙，按跳跃触发蹬墙跳出并结束函数
    if (Active == ETraversalAction::SideWallRun)
    {
        SideWallRun->TryJumpOut();
        return;
    }
    // 若正在峭壁插刀滑降，按跳跃触发提前蹬壁跳离并结束函数
    if (Active == ETraversalAction::DownSlide)
    {
        DownSlide->TryJumpOut();
        return;
    }
    // 若正在斜坡滑行，按跳跃触发斜坡起跳脱离并结束函数
    if (Active == ETraversalAction::SlopeSlide)
    {
        SlopeSlide->TryJumpOut();
        return;
    }
    // 桩上跳转由当前能力处理。普通跳跃单独检查角色持有的限制标签。
    if (AbilitySystem->HasMatchingGameplayTag(TraversalTags::Pole))
    {
        if (PlumPoleTraversal->bHasLionHead)
            PlumPoleTraversal->TryTraverse(InputHeading(), true);
        else
            PlumPoleTraversal->TryDismount(InputHeading());
        return;
    }
    if (CombatCombo && CombatCombo->IsExecutingCombatAbility())
    {
        if (!CombatCombo->NotifyJumpCancelInput())
            return;
    }
    if (!AbilitySystem->HasMatchingGameplayTag(TraversalTags::BlockJump))
        Super::Jump();
}

// 触发梅花桩攻击（鼠标左键/右键）
void APBZPlayerCharacter::PoleAttack()
{
    // 仅当角色当前正处于梅花桩动作中时才允许执行桩上攻击
    if (!AbilitySystem->HasMatchingGameplayTag(TraversalTags::Pole))
        return;
    // 舞狮头模式下在桩顶原地出招攻击
    if (PlumPoleTraversal->bHasLionHead)
        PlumPoleTraversal->TryPoleAttack();
    // 普通模式下沿输入方向跃离梅花桩并发动跳出攻击
    else
        PlumPoleTraversal->TryJumpOutAttack(InputHeading());
}

// 切换梅花桩舞狮头（LionHead）开关状态（H 键）
void APBZPlayerCharacter::ToggleLionHead()
{
    // 对当前 bHasLionHead 布尔状态取反并通知梅花桩组件更新舞狮头模型挂载与动作轨道
    PlumPoleTraversal->SetLionHeadEnabled(!PlumPoleTraversal->bHasLionHead);
}

// 执行上下文交互（E 键）
void APBZPlayerCharacter::Interact()
{
    // 交由总协调组件按统一优先级判定并触发对应穿越组件的交互入口
    TraversalCoordinator->TryInteract();
}

