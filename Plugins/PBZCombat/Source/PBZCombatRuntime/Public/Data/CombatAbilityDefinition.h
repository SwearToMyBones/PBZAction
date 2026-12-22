#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "CombatAbilityDefinition.generated.h"

class UAnimMontage;
class UCombatGameplayAbility;
class UAbilitySystemComponent;

/** 技能时间轴上的状态窗口条目（对应编辑器中的 Window 轨道，如 Combo/Preinput/DodgeCancel/MovingCancel/HyperArmor）。 */
USTRUCT(BlueprintType)
struct PBZCOMBATRUNTIME_API FCombatTimelineWindow
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timeline")
	FName WindowName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timeline", meta = (Categories = "CombatCombo.Window"))
	FGameplayTag WindowTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timeline", meta = (ClampMin = "0.0"))
	float StartTime = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timeline", meta = (ClampMin = "0.0"))
	float EndTime = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timeline")
	FLinearColor TrackColor = FLinearColor(0.25f, 0.78f, 0.52f, 1.0f);
};

/** 技能时间轴上的单帧事件点（Notify / GameplayEvent 触发点）。 */
USTRUCT(BlueprintType)
struct PBZCOMBATRUNTIME_API FCombatTimelineEventPoint
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timeline")
	FName EventName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timeline")
	FGameplayTag EventTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timeline", meta = (ClampMin = "0.0"))
	float TriggerTime = 0.0f;
};

/** 时间轴任务执行上下文，传递给 UCombatTimelineTask。 */
USTRUCT(BlueprintType)
struct PBZCOMBATRUNTIME_API FCombatTimelineTaskContext
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Timeline")
	TObjectPtr<AActor> AvatarActor = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Timeline")
	TObjectPtr<UAbilitySystemComponent> AbilitySystem = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Timeline")
	TObjectPtr<UCombatGameplayAbility> Ability = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Timeline")
	float CurrentTime = 0.0f;
};

/**
 * 技能时间轴行为任务基类（支持 C++ 与蓝图扩展：近战判定、特效、音效、镜头、顿帧、攻击吸附、GE/GC 等）。
 * 阶段 3 将基于此基类落地全套内置 Task，阶段 4 编辑器直接通过反射编辑每个 Task 实例。
 */
UCLASS(Abstract, Blueprintable, EditInlineNew, DefaultToInstanced)
class PBZCOMBATRUNTIME_API UCombatTimelineTask : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timeline")
	FName TaskName = TEXT("Task");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timeline", meta = (ClampMin = "0.0"))
	float StartTime = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timeline", meta = (ClampMin = "0.0"))
	float EndTime = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timeline")
	FLinearColor TrackColor = FLinearColor(0.88f, 0.35f, 0.35f, 1.0f);

	UFUNCTION(BlueprintNativeEvent, Category = "Timeline")
	void OnTaskBegin(const FCombatTimelineTaskContext& Context);
	virtual void OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context) {}

	UFUNCTION(BlueprintNativeEvent, Category = "Timeline")
	void OnTaskTick(const FCombatTimelineTaskContext& Context, float DeltaTime);
	virtual void OnTaskTick_Implementation(const FCombatTimelineTaskContext& Context, float DeltaTime) {}

	UFUNCTION(BlueprintNativeEvent, Category = "Timeline")
	void OnTaskEnd(const FCombatTimelineTaskContext& Context, bool bWasCancelled);
	virtual void OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled) {}

	/** 供技能编辑器右侧校验面板调用，返回本任务配置存在的错误列表。 */
	virtual void ValidateTask(TArray<FString>& OutErrors) const;
};

/**
 * 单个战斗技能的数据定义资产（对应视频中的 DA_Ability_*）。
 * 聚合蒙太奇区间、蓄力参数、GAS 标签规则、状态窗口轨、事件点与多轨 Timeline Task。
 */
UCLASS(BlueprintType)
class PBZCOMBATRUNTIME_API UCombatAbilityDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	// ---- 能力标识 ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ability")
	FGameplayTag AbilityTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ability")
	TSubclassOf<UCombatGameplayAbility> AbilityClass;

	// ---- 动画与播放区间 ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	TObjectPtr<UAnimMontage> Montage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	FName StartSection = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	bool bFollowSectionLinks = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	FName EndSection = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation", meta = (ClampMin = "0.05", ClampMax = "5.0"))
	float PlayRate = 1.0f;

	/** 大于 0 时覆盖有效时长（亦用于无蒙太奇时的确定性时长与单元测试）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation", meta = (ClampMin = "0.0"))
	float DurationOverride = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation", meta = (ClampMin = "0.0", ClampMax = "5.0"))
	float RootMotionTranslationScale = 1.0f;

	/** 近战防穿模最小安全间距（cm）：攻击动作根运动推进时与目标保持该水平半径，避免手脚穿入受击体；<= 0 表示关闭。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation", meta = (ClampMin = "0.0", ClampMax = "400.0"))
	float MinTargetSpacing = 128.0f;

	// ---- 蓄力攻击配置 ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Charge")
	bool bEnableCharge = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Charge", meta = (EditCondition = "bEnableCharge"))
	FName ChargeLoopSection = TEXT("Charge");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Charge", meta = (EditCondition = "bEnableCharge"))
	FName ReleaseAttackSection = TEXT("Attack");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Charge", meta = (EditCondition = "bEnableCharge", Categories = "CombatInput.Source"))
	FGameplayTag ChargeSourceInputTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Charge", meta = (EditCondition = "bEnableCharge", ClampMin = "0.05"))
	float MaxChargeSeconds = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Charge", meta = (EditCondition = "bEnableCharge"))
	bool bAutoReleaseOnMaxCharge = true;

	// ---- GAS 交互标签 ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tags")
	FGameplayTagContainer ActivationOwnedTags;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tags")
	FGameplayTagContainer RequiredOwnerTags;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tags")
	FGameplayTagContainer BlockedOwnerTags;

	// ---- 时间轴轨道 ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timeline")
	TArray<FCombatTimelineWindow> Windows;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timeline")
	TArray<FCombatTimelineEventPoint> Events;

	UPROPERTY(EditAnywhere, Instanced, BlueprintReadOnly, Category = "Timeline")
	TArray<TObjectPtr<UCombatTimelineTask>> Tasks;

	/** 计算本技能的有效播放总时长（秒）。 */
	UFUNCTION(BlueprintPure, Category = "Combat|Ability")
	float GetEffectiveDuration() const;

	/** 校验资产配置完整性（缺失 Tag、非法 Section 名、倒挂时间窗口、Task 参数错误等）。 */
	UFUNCTION(BlueprintCallable, Category = "Combat|Validation")
	bool ValidateDefinition(TArray<FString>& OutErrors) const;
};
