#pragma once

#include "CoreMinimal.h"
#include "Abilities/Tasks/AbilityTask.h"
#include "AbilityTask_CombatTimeline.generated.h"

class UCombatAbilityDefinition;
class UCombatGameplayAbility;
class UCombatComboComponent;
class UCombatInputResolverComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FCombatTimelineFinishedDelegate);

/**
 * 阶段 3 核心能力任务：驱动 UCombatAbilityDefinition 的多轨时间轴运行时执行器。
 * 统一调度：
 *  1. 蒙太奇播放（起始段 / 结束段 / 播放倍率 / 根运动缩放）
 *  2. 蓄力攻击循环与松手/满蓄自动释放
 *  3. 多轨状态窗口（Window）按帧精准开关，镜像至 ComboComponent 与 ASC
 *  4. 单帧事件点（Event）广播 GameplayEvent
 *  5. 多轨 UCombatTimelineTask 的 Begin / Tick / End 完整生命周期与取消兜底清理
 *  6. AttackTurn 窗口内平滑响应输入转向
 */
UCLASS()
class PBZCOMBATRUNTIME_API UAbilityTask_CombatTimeline : public UAbilityTask
{
	GENERATED_BODY()

public:
	UAbilityTask_CombatTimeline(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(BlueprintAssignable)
	FCombatTimelineFinishedDelegate OnCompleted;

	UPROPERTY(BlueprintAssignable)
	FCombatTimelineFinishedDelegate OnInterrupted;

	static UAbilityTask_CombatTimeline* CreateCombatTimelineTask(
		UCombatGameplayAbility* OwningAbility,
		const UCombatAbilityDefinition* InDefinition);

	float GetCurrentTime() const { return CurrentTime; }
	float GetEffectiveDuration() const { return EffectiveDuration; }
	bool IsCharging() const { return bIsCharging; }

	/** 允许测试或外部输入主动触发蓄力释放。 */
	void ReleaseCharge();

	virtual void Activate() override;
	virtual void TickTask(float DeltaTime) override;
	virtual void OnDestroy(bool bInOwnerFinished) override;

private:
	void StartMontagePlayback();
	void AdvanceTimeline(float DeltaTime);
	void UpdateAttackTurn(float DeltaTime);
	void EnforceMinTargetSpacing();
	void CleanupAllActiveTracks(bool bWasCancelled);

	UPROPERTY()
	TObjectPtr<const UCombatAbilityDefinition> Definition = nullptr;

	TWeakObjectPtr<UCombatGameplayAbility> CombatAbility;
	TWeakObjectPtr<UCombatComboComponent> ComboComponent;
	TWeakObjectPtr<UCombatInputResolverComponent> InputResolver;

	float CurrentTime = 0.0f;
	float EffectiveDuration = 0.1f;
	float OriginalRootMotionScale = 1.0f;
	bool bModifiedRootMotionScale = false;

	// 蓄力状态机
	bool bIsCharging = false;
	bool bChargeReleased = false;
	float ChargeElapsed = 0.0f;

	// 轨道运行状态位图
	TArray<bool> ActiveWindows;
	TArray<bool> FiredEvents;
	TArray<bool> StartedTasks;
	TArray<bool> FinishedTasks;
	/** 记录技能起手时相对各战斗目标的接近方向，防止超大距离突进根运动越过目标背面 */
	TMap<TWeakObjectPtr<AActor>, FVector> TargetApproachDirs;
	bool bCleanedUp = false;
};
