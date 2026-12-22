#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "CombatGameplayAbility.generated.h"

class UCombatAbilityDefinition;
class UCombatComboComponent;
class UAbilityTask_CombatTimeline;

/**
 * 第 3 层：数据驱动的统一战斗 GAS 能力基类。
 * 每个被授予 ASC 的 Spec 通过 SourceObject 绑定其专属 UCombatAbilityDefinition (DA_Ability_*)。
 * - 激活时自动启动 UAbilityTask_CombatTimeline 驱动蒙太奇、蓄力、多轨窗口、事件与 Timeline Tasks。
 * - 自动应用 Combat.State.Active 与 Definition->ActivationOwnedTags，并在 EndAbility 彻底回收。
 */
UCLASS()
class PBZCOMBATRUNTIME_API UCombatGameplayAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UCombatGameplayAbility();

	/** 获取绑定到当前 AbilitySpec 的技能定义资产。 */
	UFUNCTION(BlueprintPure, Category = "Combat|Ability")
	const UCombatAbilityDefinition* GetAbilityDefinition() const;

	/** 供外部或时间轴完成时主动正常结束技能。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Ability")
	void FinishCombatAbility(bool bWasCancelled = false);

	/** 记录本次技能是否至少命中了 1 次目标（供 HitStop 条件顿帧与统计查询）。 */
	void NotifyHitConfirmed() { ++ConfirmedHitCount; }

	UFUNCTION(BlueprintPure, Category = "Combat|Ability")
	int32 GetConfirmedHitCount() const { return ConfirmedHitCount; }

	/** 查询当前技能时间轴播放进度（秒，供 PIE 监视器读取）。 */
	UFUNCTION(BlueprintPure, Category = "Combat|Ability")
	float GetCurrentTimelineTime() const;

	/** 获取当前运行中的时间轴任务指针。 */
	UAbilityTask_CombatTimeline* GetTimelineTask() const { return TimelineTask.Get(); }

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

protected:
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

private:
	UFUNCTION()
	void HandleTimelineCompleted();

	UFUNCTION()
	void HandleTimelineInterrupted();

	TWeakObjectPtr<UCombatComboComponent> CachedComboComponent;
	TWeakObjectPtr<UAbilityTask_CombatTimeline> TimelineTask;
	FGameplayTagContainer AppliedDefinitionOwnedTags;
	int32 ConfirmedHitCount = 0;
};
