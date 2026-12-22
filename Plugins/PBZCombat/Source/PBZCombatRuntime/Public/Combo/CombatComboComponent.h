#pragma once

#include "CoreMinimal.h"
#include "AlphaBlend.h"
#include "Components/ActorComponent.h"
#include "GameplayAbilitySpecHandle.h"
#include "GameplayTagContainer.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "CombatComboComponent.generated.h"

class UAbilitySystemComponent;
class UCombatComboConfig;
class UCombatAbilityDefinition;
class UCombatGameplayAbility;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCombatComboNodeChanged, FGameplayTag, PreviousNodeTag, FGameplayTag, NewNodeTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCombatWindowChanged, FGameplayTag, WindowTag, bool, bIsOpen);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnCombatTransitionFired, FGameplayTag, FromNodeTag, FGameplayTag, ToNodeTag, FGameplayTag, TriggerTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCombatComboConfigChanged, UCombatComboConfig*, NewComboConfig);

/**
 * 第 2 层：数据驱动的连招状态机组件（Combo Component）。
 * 职责：
 *  1. 启动时将 AbilityRegistry 中的技能统一授予宿主 ASC。
 *  2. 接收来自第 1 层 InputResolver 的 Intent 或来自 ASC 的战斗 Event（如破防/弹反/重受击）。
 *  3. 按优先级仲裁：全局/反应技能 -> 当前节点连招跳转表 -> 预输入缓存（0.3s）。
 *  4. 维护当前开放的时间轴窗口并镜像为 ASC Loose GameplayTag，支持移动取消与 PIE 实时调试追踪。
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class PBZCOMBATRUNTIME_API UCombatComboComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCombatComboComponent();

	/** 换武器时淡出旧技能。仅改变姿态混合，不延迟下一次输入或新能力授予。 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Animation")
	FAlphaBlendArgs WeaponSwitchBlendOut = FAlphaBlendArgs(0.26f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Combo")
	TObjectPtr<UCombatComboConfig> ComboConfig = nullptr;

	/** 连招状态节点变更通知（供 UI / PIE 连招树实时高亮）。 */
	UPROPERTY(BlueprintAssignable, Category = "Combat|Combo")
	FOnCombatComboNodeChanged OnComboNodeChanged;

	/** 窗口开关状态变更通知（供 PIE 调试器追踪）。 */
	UPROPERTY(BlueprintAssignable, Category = "Combat|Combo")
	FOnCombatWindowChanged OnWindowChanged;

	/** 成功触发一次连招跳转通知。 */
	UPROPERTY(BlueprintAssignable, Category = "Combat|Combo")
	FOnCombatTransitionFired OnTransitionFired;

	/** 运行时热切换武器连招配置（DA_Combo）时的通知。 */
	UPROPERTY(BlueprintAssignable, Category = "Combat|Combo")
	FOnCombatComboConfigChanged OnComboConfigChanged;

	/** 绑定目标 ASC、授予注册表全部技能并订阅反应类 GameplayEvent。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Combo")
	bool InitializeWithASC(UAbilitySystemComponent* InASC);

	/** 运行时热切换连招总配置（如切换武器）：温和中断旧技能、清理窗口/标签/事件绑定、重新授予新武器技能集并归位 Entry。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Combo")
	bool SwitchComboConfig(UCombatComboConfig* NewConfig);

	/** 接收玩家意图并尝试执行全局技能、连招派生或写入预输入缓存。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Combo")
	bool TryHandleIntent(FGameplayTag IntentTag, bool bAllowBuffering = true);

	/** 接收战斗事件（如 GuardBreak / GuardSuccess / HeavyHit）并尝试触发反应技能或事件派生。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Combo")
	bool TryHandleGameplayEvent(FGameplayTag EventTag);

	/** 收到玩家移动输入时调用：若 MovingCancel 窗口已开放，立刻取消当前技能收招回到 Entry。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Combo")
	bool NotifyMoveCancelInput();

	/** 收到玩家跳跃输入时调用：若 MovingCancel 或 DodgeCancel 窗口已开放，取消当前技能回到 Entry。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Combo")
	bool NotifyJumpCancelInput();

	/** 开放一个技能时间轴窗口（同时检查预输入缓存，若满足新窗口立刻消费并跳转！）。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Combo")
	void OpenWindow(FGameplayTag WindowTag);

	/** 关闭指定时间轴窗口。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Combo")
	void CloseWindow(FGameplayTag WindowTag);

	/** 关闭所有由本组件开启的时间轴窗口。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Combo")
	void CloseAllWindows();

	/** 查询当前是否开放了指定窗口。 */
	UFUNCTION(BlueprintPure, Category = "Combat|Combo")
	bool HasWindowTag(FGameplayTag WindowTag) const;

	/** 查询当前连招节点标签。 */
	UFUNCTION(BlueprintPure, Category = "Combat|Combo")
	FGameplayTag GetCurrentComboTag() const { return CurrentComboTag; }

	/** 查询当前正在执行的技能标签。 */
	UFUNCTION(BlueprintPure, Category = "Combat|Combo")
	FGameplayTag GetActiveAbilityTag() const { return ActiveAbilityTag; }

	/** 查询当前处于缓存中的预输入意图（已过期返回空 Tag）。 */
	UFUNCTION(BlueprintPure, Category = "Combat|Combo")
	FGameplayTag GetBufferedIntentTag() const;

	/** 查询当前开放的全部窗口标签集合。 */
	UFUNCTION(BlueprintPure, Category = "Combat|Combo")
	FGameplayTagContainer GetActiveWindowTags() const { return ActiveWindowTags; }

	/** 当前是否有战斗技能正在执行。 */
	UFUNCTION(BlueprintPure, Category = "Combat|Combo")
	bool IsExecutingCombatAbility() const { return ActiveAbility.IsValid(); }

	/** 当前是否正处于“旧招 -> 新招”连招派生切换中（用于时间轴跳过 Montage_Stop 实现无缝交叉融合）。 */
	bool IsTransitioning() const { return bIsTransitioning; }
	bool IsSwitchingConfig() const { return bSwitchingConfig; }

	/** 供阶段 5 连招树编辑器 PIE 追踪与 Combat Monitor 读取最近一次触发的连招边。 */
	UFUNCTION(BlueprintPure, Category = "Combat|Combo")
	FGameplayTag GetLastTransitionFromTag() const { return LastTransitionFromTag; }
	UFUNCTION(BlueprintPure, Category = "Combat|Combo")
	FGameplayTag GetLastTransitionToTag() const { return LastTransitionToTag; }
	UFUNCTION(BlueprintPure, Category = "Combat|Combo")
	FGameplayTag GetLastTransitionTriggerTag() const { return LastTransitionTriggerTag; }
	double GetLastTransitionTimeSeconds() const { return LastTransitionTimeSeconds; }

	/** 供 UCombatGameplayAbility 生命周期回调使用。 */
	void NotifyAbilityActivated(UCombatGameplayAbility* Ability, const UCombatAbilityDefinition* Definition);
	void NotifyAbilityEnded(UCombatGameplayAbility* Ability, bool bWasCancelled);

	/** 同步当前玩家期望的水平移动方向（供 AttackTurn 转向窗口与移动取消使用，避免常规行走推进干扰 RootMotion）。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Combo")
	void SetDesiredMoveDirection(const FVector& WorldDir) { DesiredMoveDirection = WorldDir.GetSafeNormal2D(); }

	UFUNCTION(BlueprintPure, Category = "Combat|Combo")
	FVector GetDesiredMoveDirection() const { return DesiredMoveDirection; }

	/** 供无 World 单元测试推进内部时钟。 */
	void AdvanceManualClock(double DeltaSeconds);

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UAbilitySystemComponent* ResolveASC();
	void GrantConfiguredAbilities();
	void BindReactionEvents();
	void UnbindReactionEvents();
	void HandleASCGameplayEvent(const FGameplayEventData* Payload);

	bool TryExecuteGlobalAbility(FGameplayTag IntentTag, FGameplayTag EventTag);
	bool TryExecuteNodeTransition(FGameplayTag IntentTag, FGameplayTag EventTag);
	bool ActivateRegisteredAbility(FGameplayTag AbilityTag, FGameplayTag NewComboNodeTag, FGameplayTag TriggerTag);
	void SetCurrentComboNode(FGameplayTag NewNodeTag);
	void ApplyNodeGrantedTags(FGameplayTag NewNodeTag);
	void ClearNodeGrantedTags();
	void TryConsumeBufferedIntent();
	void ClearBufferedIntent();
	bool DoesOwnerSatisfyTags(const FGameplayTagContainer& Required, const FGameplayTagContainer& Blocked) const;
	double GetCurrentTimeSeconds() const;

	TWeakObjectPtr<UAbilitySystemComponent> AbilitySystem;
	TMap<FGameplayTag, FGameplayAbilitySpecHandle> GrantedAbilityHandles;
	TMap<FGameplayTag, FDelegateHandle> BoundEventHandles;

	FGameplayTag CurrentComboTag;
	FGameplayTag ActiveAbilityTag;
	TWeakObjectPtr<UCombatGameplayAbility> ActiveAbility;

	/** 防止“旧招取消 -> 切入新招”过渡期间 EndAbility 误把连招状态重置回 Entry。 */
	bool bIsTransitioning = false;
	bool bSwitchingConfig = false;

	/** 当前开放的时间轴窗口及对应引用计数（用于精确配平 ASC Loose Tag）。 */
	FGameplayTagContainer ActiveWindowTags;
	TMap<FGameplayTag, int32> WindowTagRefCounts;
	FGameplayTagContainer ActiveNodeGrantedTags;

	/** 预输入缓存状态。 */
	FGameplayTag BufferedIntentTag;
	double BufferedIntentExpireTime = 0.0;
	double ManualClockSeconds = 0.0;
	FVector DesiredMoveDirection = FVector::ZeroVector;

	/** 最近一次成功触发的跳转记录（供 PIE 连招树连线高亮与 Monitor 监视器使用）。 */
	FGameplayTag LastTransitionFromTag;
	FGameplayTag LastTransitionToTag;
	FGameplayTag LastTransitionTriggerTag;
	double LastTransitionTimeSeconds = -100.0;
};
