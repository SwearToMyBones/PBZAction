#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "CombatComboTypes.generated.h"

class UCombatAbilityDefinition;

/** 连招状态跳转边：定义从当前连招节点跳转至目标节点的触发条件与优先级。 */
USTRUCT(BlueprintType)
struct PBZCOMBATRUNTIME_API FCombatComboTransition
{
	GENERATED_BODY()

	/** 触发本次跳转的玩家意图标签（与 TriggerEventTag 二选一或配合使用）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition", meta = (Categories = "CombatInput.Intent"))
	FGameplayTag TriggerInputIntentTag;

	/** 触发本次跳转的战斗事件标签（可选，用于事件派生）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition", meta = (Categories = "Combat.Event"))
	FGameplayTag TriggerEventTag;

	/** 跳转目标连招节点标签（CombatCombo.Node.*）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition", meta = (Categories = "CombatCombo.Node"))
	FGameplayTag TargetComboTag;

	/** 必须处于开放状态的时间轴窗口标签（例如 CombatCombo.Window.Combo）。空表示不限窗口（如 Entry 起手）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition", meta = (Categories = "CombatCombo.Window"))
	FGameplayTagContainer RequiredWindowTags;

	/** 角色 ASC 必须持有的状态标签（例如 Combat.State.InAir 用于空中攻击分支）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	FGameplayTagContainer RequiredSourceTags;

	/** 角色 ASC 不可持有的状态标签（例如 Combat.State.AirAttackUsed 限制单次跳跃只能空击一次）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	FGameplayTagContainer BlockedSourceTags;

	/** 多条跳转规则同时满足时的仲裁优先级，数值越高越优先。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	int32 TransitionPriority = 100;
};

/** DT_ComboDefinitions 连招状态表的单行定义（每个连招节点一行，与可视化连招树双向绑定）。 */
USTRUCT(BlueprintType)
struct PBZCOMBATRUNTIME_API FCombatComboNodeRow : public FTableRowBase
{
	GENERATED_BODY()

	/** 本节点唯一连招标识（如 CombatCombo.Node.Entry / CombatCombo.Node.AttackA）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ComboNode", meta = (Categories = "CombatCombo.Node"))
	FGameplayTag ComboTag;

	/** 进入本节点时激活的技能标识（在 UCombatAbilityRegistry 中映射到具体 DA_Ability_*；Entry 节点留空）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ComboNode")
	FGameplayTag AbilityTag;

	/** 停留在当前连招节点期间额外授予 ASC 的临时标签（退出该节点自动回收）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ComboNode")
	FGameplayTagContainer GrantedTags;

	/** 从本节点出发的所有派生跳转规则列表。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ComboNode")
	TArray<FCombatComboTransition> Transitions;

	/** 供阶段 5 可视化连招树编辑器保存/恢复节点位置。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Editor")
	FVector2D EditorPosition = FVector2D::ZeroVector;
};

/** 技能注册表单条记录：AbilityTag -> UCombatAbilityDefinition 资产映射。 */
USTRUCT(BlueprintType)
struct PBZCOMBATRUNTIME_API FCombatAbilityRegistryEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Registry")
	FGameplayTag AbilityTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Registry")
	TObjectPtr<UCombatAbilityDefinition> AbilityDefinition = nullptr;
};

/** 独立于连招树的全局/反应技能分类（对应视频顶部全局技能栏）。 */
UENUM(BlueprintType)
enum class ECombatGlobalAbilityKind : uint8
{
	Active UMETA(DisplayName = "主动 (Active)"),
	State UMETA(DisplayName = "状态 (State)"),
	Reaction UMETA(DisplayName = "反应 (Reaction)")
};

/**
 * 全局/反应技能条目（如：[主动]闪避 Dodge、[状态]格挡 Guard、[反应]完美弹反 GuardSuccess / 破防 GuardBreak / 重受击 HeavyHit）。
 * 独立于普通连招树维护，可在任意节点按窗口或事件规则触发/打断。
 */
USTRUCT(BlueprintType)
struct PBZCOMBATRUNTIME_API FCombatGlobalAbilityEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GlobalAbility")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GlobalAbility")
	ECombatGlobalAbilityKind Kind = ECombatGlobalAbilityKind::Active;

	/** 映射到 UCombatAbilityRegistry 中的技能标签。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GlobalAbility")
	FGameplayTag AbilityTag;

	/** 由输入意图触发（如 Intent.Dodge / Intent.Guard）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GlobalAbility", meta = (Categories = "CombatInput.Intent"))
	FGameplayTag TriggerIntentTag;

	/** 由战斗事件触发（如 Event.GuardSuccess / Event.GuardBreak / Event.HeavyHit）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GlobalAbility", meta = (Categories = "Combat.Event"))
	FGameplayTag TriggerEventTag;

	/** 是否允许打断当前正在执行的连招技能。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GlobalAbility")
	bool bCanInterruptCombo = true;

	/**
	 * 打断正在进行的连招时所需开放的窗口标签（例如闪避需要 DodgeCancel 窗口；
	 * 留空表示任意帧均可打断，如破防/重受击反应）。处于 Entry 空闲态时无需此窗口。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GlobalAbility", meta = (Categories = "CombatCombo.Window"))
	FGameplayTagContainer InterruptRequiredWindowTags;

	/** 宿主 ASC 必须持有的状态标签。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GlobalAbility")
	FGameplayTagContainer RequiredOwnerTags;

	/** 宿主 ASC 不可持有的状态标签（例如重受击被 Combat.State.HyperArmor 阻挡）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GlobalAbility")
	FGameplayTagContainer BlockedOwnerTags;

	/** 多个全局技能同时匹配时的优先级（反应技能通常 > 主动技能 > 连招派生）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GlobalAbility")
	int32 Priority = 200;
};
