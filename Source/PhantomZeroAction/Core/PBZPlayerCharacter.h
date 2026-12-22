// ============================================================================
// 文件说明：PBZPlayerCharacter.h
// 作用：声明项目核心玩家角色类 APBZPlayerCharacter。
//      在基础第三人称角色 APhantomZeroActionCharacter 之上，挂载全部 8 套动作穿越组件
//      及 1 套穿越总协调组件，并接管移动、跳跃、冲刺、交互、梅花桩攻击与舞狮头切换输入。
// ============================================================================

// 防止头文件在同一编译单元中被重复包含
#pragma once
// 引入父类第三人称基础角色头文件（提供弹簧臂、跟随相机、基础移动与增强输入动作资产）
#include "Core/PhantomZeroActionCharacter.h"
#include "AbilitySystemInterface.h"
// 引入 UHT 自动生成的反射代码头文件（必须位于所有 #include 的最后）
#include "PBZPlayerCharacter.generated.h"

// 前向声明各穿越子系统与协调器组件类，减少头文件依赖，提升编译速度
class UGapTraversalComponent;
class UTraversalCoordinatorComponent;
class UPlumPoleTraversalComponent;
class ULadderTraversalComponent;
class UWallTraversalComponent;
class USideWallRunComponent;
class UDownSlideComponent;
class USlopeSlideComponent;
class URopeSwingComponent;
class UCombatAttributeSet;
class UCombatInputResolverComponent;
class UCombatComboComponent;
class UCombatWeaponDefinition;

// 注册为 UE 反射类；PHANTOMZEROACTION_API 宏用于跨模块导出该类符号
UCLASS()
class PHANTOMZEROACTION_API APBZPlayerCharacter : public APhantomZeroActionCharacter, public IAbilitySystemInterface
{
    // UE 反射与序列化代码生成宏
    GENERATED_BODY()
  public:
    // 构造函数：实例化全部穿越组件与协调组件，并调整默认相机臂长
    APBZPlayerCharacter();

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Input|Traversal")
    TObjectPtr<class UInputAction> InteractAction;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Input|Traversal")
    TObjectPtr<class UInputAction> ToggleLionHeadAction;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Input|Traversal")
    TObjectPtr<class UInputAction> PoleAttackAction;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Input|Traversal")
    TObjectPtr<class UInputAction> PoleDashAction;

    virtual void PostInitializeComponents() override;
    virtual void BeginPlay() override;
    virtual void PossessedBy(AController* NewController) override;
    virtual void OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode = 0) override;
    virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Abilities")
    TObjectPtr<UAbilitySystemComponent> AbilitySystem;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Combat")
    TObjectPtr<UCombatAttributeSet> CombatAttributes;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Combat")
    TObjectPtr<UCombatInputResolverComponent> CombatInputResolver;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Combat")
    TObjectPtr<UCombatComboComponent> CombatCombo;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Combat|Weapon")
    TObjectPtr<class UStaticMeshComponent> WeaponMesh;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Combat|Weapon")
    TObjectPtr<class UStaticMeshComponent> LeftWeaponMesh;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Combat|Weapon")
    TObjectPtr<class UWeaponEquipmentComponent> WeaponEquipment;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Presentation")
    TObjectPtr<class UWeaponPresentationComponent> WeaponPresentation;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Input|Equipment")
    TArray<TObjectPtr<UInputAction>> WeaponSlotActions;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Input|Equipment")
    TObjectPtr<UInputAction> CycleWeaponAction;

    /** 角色可切换武器槽位列表（支持数字键 1-6 / Tab 运行时热切换连招表与武器网格）。 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Combat|Weapon")
    TArray<TObjectPtr<UCombatWeaponDefinition>> WeaponLoadout;

    UPROPERTY(BlueprintReadOnly, Category="Combat|Weapon")
    int32 CurrentWeaponIndex = 0;

    UPROPERTY(BlueprintReadOnly, Category="Combat|Weapon")
    TObjectPtr<UCombatWeaponDefinition> ActiveWeaponDef = nullptr;

    /** 按槽位下标热切换武器（切换实体武器网格 + 待机握姿 + 整套 GAS 连招树）。 */
    UFUNCTION(BlueprintCallable, Category="Combat|Weapon")
    bool EquipWeaponByIndex(int32 Index);

    /** 按武器 GameplayTag（如 Combat.Weapon.ChiRen）热切换武器。 */
    UFUNCTION(BlueprintCallable, Category="Combat|Weapon")
    bool EquipWeaponByTag(FGameplayTag WeaponTag);

    /** 直接装备指定武器定义资产（无需预先在 WeaponLoadout 中）。 */
    UFUNCTION(BlueprintCallable, Category="Combat|Weapon")
    bool EquipWeaponDefinition(UCombatWeaponDefinition* WeaponDef);

    /** 顺序轮换下一把已装配武器（Tab 快捷键）。 */
    UFUNCTION(BlueprintCallable, Category="Combat|Weapon")
    bool CycleNextWeapon();

    UFUNCTION(BlueprintPure, Category="Combat|Weapon")
    UCombatWeaponDefinition* GetActiveWeaponDefinition() const { return ActiveWeaponDef; }

    UPROPERTY(VisibleAnywhere, Category="Presentation")
    TObjectPtr<class USandTrailComponent> SandTrail;
    UPROPERTY(VisibleAnywhere, Category="Presentation")
    TObjectPtr<class USurfaceContactComponent> SurfaceContact;
    UPROPERTY(VisibleAnywhere, Category="Presentation")
    TObjectPtr<class UGapTetherComponent> GapTether;
    // 重写输入组件绑定：在父类绑定基础上追加松开移动键回调以及交互/冲刺/攻击/舞狮头按键绑定
    virtual void SetupPlayerInputComponent(UInputComponent *Input) override;
    // 重写移动入口：向梯子/滑坡/协调器/梅花桩分发输入，并按当前激活的穿越状态决定是否允许普通地面行走
    virtual void DoMove(float Right, float Forward) override;
    // 重写跳跃入口：根据当前激活的穿越动作分发为跳离跑墙/滑壁/滑坡、梅花桩远跳/下桩或普通地面跳跃
    virtual void Jump() override;
	
    // 跨沟槽/钩索腾跃穿越组件（VisibleAnywhere + BlueprintReadOnly 允许蓝图与编辑器读取但不可替换指针）
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Gap") 
	TObjectPtr<UGapTraversalComponent> GapTraversal;
	
    // 穿越动作总协调组件：实时查询当前占用移动权的动作、检测可交互锚点并分派 E 键交互
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Traversal")
    TObjectPtr<UTraversalCoordinatorComponent> TraversalCoordinator;
	
    // 翻墙/蹬墙攀爬穿越组件
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Wall") 
	TObjectPtr<UWallTraversalComponent> WallTraversal;
	
    // 侧跑墙（蹬壁横跑与双墙互换）穿越组件
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Wall") 
	TObjectPtr<USideWallRunComponent> SideWallRun;
	
    // 陡崖/峭壁插刀滑降组件
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Wall") 
	TObjectPtr<UDownSlideComponent> DownSlide;
	
    // 斜坡/沙坡滑行组件（支持自动进入与左右微调转向）
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Slope") 
	TObjectPtr<USlopeSlideComponent> SlopeSlide;
	
    // 绳索摆荡组件
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rope") 
	TObjectPtr<URopeSwingComponent> RopeSwing;
	
    // 梯子攀爬组件
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Ladder") 
	TObjectPtr<ULadderTraversalComponent> LadderTraversal;
	
    // 梅花桩穿越组件（含近跳、远翻、桩上攻击、跳出攻击及舞狮头状态）
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pole") 
	TObjectPtr<UPlumPoleTraversalComponent> PlumPoleTraversal;

  private:
    // E 键交互回调：委托 TraversalCoordinator 尝试触发当前优先级最高的可交互穿越动作
    void Interact();
    // 移动输入松开/取消回调：重置梯子攀爬、斜坡转向、移动按住状态及缓存的世界朝向
    void ReleaseMove();
    // 冲刺/远跳按键回调（LeftShift / 手柄 LB）：触发梅花桩远距离翻跃
    void Dash();
    // 计算当前期望的世界空间水平意图方向：有移动输入时返回 Heading，否则回退为相机水平前方或角色朝向
    FVector InputHeading() const;
    // 鼠标左右键回调：在梅花桩状态下触发原地桩上攻击（舞狮头模式）或跳出攻击（普通模式）
    void PoleAttack();
    // H 键回调：切换梅花桩舞狮头（LionHead）外观与动作模式开关
    void ToggleLionHead();
    FVector Heading = FVector::ZeroVector;
    bool bAirStateTagApplied = false;
};
