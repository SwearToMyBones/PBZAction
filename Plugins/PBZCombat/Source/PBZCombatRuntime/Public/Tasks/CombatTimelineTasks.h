#pragma once

#include "CoreMinimal.h"
#include "Data/CombatAbilityDefinition.h"
#include "ActiveGameplayEffectHandle.h"
#include "GameplayTagContainer.h"
#include "CombatTimelineTasks.generated.h"

class UNiagaraSystem;
class UNiagaraComponent;
class USoundBase;
class UCameraShakeBase;
class UGameplayEffect;

// ============================================================================
// 1. 近战多帧扫掠判定任务（含生命/架势 GE 结算、格挡、完美弹反反弹架势、霸体判别）
// ============================================================================
UCLASS(DisplayName = "近战判定 (Melee Hitbox)")
class PBZCOMBATRUNTIME_API UCombatTask_MeleeHitbox : public UCombatTimelineTask
{
	GENERATED_BODY()

public:
	UCombatTask_MeleeHitbox();

	/** 武器起点插槽（不存在时回退至角色胸部前方）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hitbox")
	FName StartSocket = TEXT("hand_r");

	/** 武器刀尖插槽（留空或找不到时沿角色前方延伸 ReachLength）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hitbox")
	FName EndSocket = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hitbox", meta = (ClampMin = "5.0"))
	float HitRadius = 42.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hitbox", meta = (ClampMin = "0.0"))
	float ForwardOffset = 65.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hitbox", meta = (ClampMin = "20.0"))
	float ReachLength = 145.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage", meta = (ClampMin = "0.0"))
	float HealthDamage = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage", meta = (ClampMin = "0.0"))
	float PostureDamage = 18.0f;

	/** 目标处于普通格挡（Combat.State.Guarding）时的生命削血比例。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float GuardChipHealthRatio = 0.0f;

	/** 目标处于完美弹反窗口（CombatCombo.Window.Parry）时反弹给攻击方的架势伤害。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage", meta = (ClampMin = "0.0"))
	float ParryReflectPostureDamage = 35.0f;

	/** 命中无霸体目标时向目标 ASC 发送的受击事件标签（默认 Combat.Event.LightHit）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage", meta = (Categories = "Combat.Event"))
	FGameplayTag HitEventTag;

	/** 命中后触发的短时顿帧倍率（<= 0 或 >= 1 不触发顿帧）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feel", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float OnHitTimeDilation = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
	bool bDrawDebugHitbox = false;

	virtual void OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context) override;
	virtual void OnTaskTick_Implementation(const FCombatTimelineTaskContext& Context, float DeltaTime) override;
	virtual void OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled) override;
	virtual void ValidateTask(TArray<FString>& OutErrors) const override;

private:
	struct FHitboxRuntimeState
	{
		TSet<TWeakObjectPtr<AActor>> HitActors;
		FVector PrevMidpoint = FVector::ZeroVector;
		bool bHasPrev = false;
	};

	void ComputeHitSegment(AActor* Avatar, FVector& OutStart, FVector& OutEnd) const;
	void ProcessTargetHit(const FCombatTimelineTaskContext& Context, AActor* TargetActor, FHitboxRuntimeState& State);

	TMap<TWeakObjectPtr<UCombatGameplayAbility>, FHitboxRuntimeState> RuntimeStates;
};

// ============================================================================
// 2. Niagara 特效 / 武器刀光拖尾任务
// ============================================================================
UCLASS(DisplayName = "特效/武器拖尾 (Niagara VFX)")
class PBZCOMBATRUNTIME_API UCombatTask_NiagaraVFX : public UCombatTimelineTask
{
	GENERATED_BODY()

public:
	UCombatTask_NiagaraVFX();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX")
	TObjectPtr<UNiagaraSystem> NiagaraSystem = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX")
	FName AttachSocket = TEXT("hand_r");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX")
	FVector LocationOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX")
	FRotator RotationOffset = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX")
	FVector Scale = FVector::OneVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX")
	bool bAttachToMesh = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX")
	bool bDeactivateOnEnd = true;

	virtual void OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context) override;
	virtual void OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled) override;
	virtual void ValidateTask(TArray<FString>& OutErrors) const override;

private:
	TMap<TWeakObjectPtr<UCombatGameplayAbility>, TWeakObjectPtr<UNiagaraComponent>> SpawnedSystems;
};

// ============================================================================
// 3. 音效播放任务
// ============================================================================
UCLASS(DisplayName = "音效 (Play Sound)")
class PBZCOMBATRUNTIME_API UCombatTask_PlaySound : public UCombatTimelineTask
{
	GENERATED_BODY()

public:
	UCombatTask_PlaySound();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	TObjectPtr<USoundBase> Sound = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	FName AttachSocket = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float VolumeMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio", meta = (ClampMin = "0.25", ClampMax = "4.0"))
	float PitchMultiplier = 1.0f;

	virtual void OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context) override;
	virtual void ValidateTask(TArray<FString>& OutErrors) const override;
};

// ============================================================================
// 4. 顿帧 / 时缓打击感任务
// ============================================================================
UCLASS(DisplayName = "顿帧/时缓 (HitStop)")
class PBZCOMBATRUNTIME_API UCombatTask_HitStop : public UCombatTimelineTask
{
	GENERATED_BODY()

public:
	UCombatTask_HitStop();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HitStop", meta = (ClampMin = "0.01", ClampMax = "2.0"))
	float TimeDilation = 0.12f;

	/** 勾选后仅在本次技能已确认命中敌人时生效。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HitStop")
	bool bOnlyWhenHitConfirmed = true;

	virtual void OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context) override;
	virtual void OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled) override;

private:
	TMap<TWeakObjectPtr<UCombatGameplayAbility>, float> SavedDilations;
};

// ============================================================================
// 5. 攻击吸附（Motion Warping）任务：自动锁敌转向并贴近至理想打击距离
// ============================================================================
UCLASS(DisplayName = "攻击吸附 (Motion Warp)")
class PBZCOMBATRUNTIME_API UCombatTask_MotionWarp : public UCombatTimelineTask
{
	GENERATED_BODY()

public:
	UCombatTask_MotionWarp();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MotionWarp", meta = (ClampMin = "50.0"))
	float SearchRadius = 480.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MotionWarp", meta = (ClampMin = "10.0", ClampMax = "180.0"))
	float MaxSearchHalfAngleDeg = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MotionWarp", meta = (ClampMin = "40.0"))
	float DesiredStopDistance = 135.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MotionWarp", meta = (ClampMin = "0.0"))
	float MaxWarpTranslation = 260.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MotionWarp")
	bool bWarpRotation = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MotionWarp")
	bool bWarpTranslation = true;

	virtual void OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context) override;
	virtual void OnTaskTick_Implementation(const FCombatTimelineTaskContext& Context, float DeltaTime) override;
	virtual void OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled) override;

private:
	struct FWarpRuntimeState
	{
		TWeakObjectPtr<AActor> TargetActor;
		FVector StartLocation = FVector::ZeroVector;
		FVector TotalOffset = FVector::ZeroVector;
		float StartYaw = 0.0f;
		float TargetYaw = 0.0f;
		float PrevAlpha = 0.0f;
		bool bValidTarget = false;
	};

	AActor* FindBestTarget(AActor* Avatar) const;

	TMap<TWeakObjectPtr<UCombatGameplayAbility>, FWarpRuntimeState> RuntimeStates;
};

// ============================================================================
// 6. 镜头表现任务（Camera Shake + FOV 动态推拉）
// ============================================================================
UCLASS(DisplayName = "镜头表现 (Camera Feedback)")
class PBZCOMBATRUNTIME_API UCombatTask_CameraFeedback : public UCombatTimelineTask
{
	GENERATED_BODY()

public:
	UCombatTask_CameraFeedback();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	TSubclassOf<UCameraShakeBase> CameraShakeClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera", meta = (ClampMin = "0.0"))
	float ShakeScale = 1.0f;

	/** 窗口期间附加的 FOV 偏移（负值拉近、正值拉远）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera", meta = (ClampMin = "-30.0", ClampMax = "30.0"))
	float FOVOffset = 0.0f;

	virtual void OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context) override;
	virtual void OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled) override;

private:
	TMap<TWeakObjectPtr<UCombatGameplayAbility>, float> SavedFOVs;
};

// ============================================================================
// 7. 根运动缩放任务（区间内精细调每招前冲/后撤距离）
// ============================================================================
UCLASS(DisplayName = "根运动缩放 (Root Motion Scale)")
class PBZCOMBATRUNTIME_API UCombatTask_RootMotionScale : public UCombatTimelineTask
{
	GENERATED_BODY()

public:
	UCombatTask_RootMotionScale();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RootMotion", meta = (ClampMin = "0.0", ClampMax = "5.0"))
	float TranslationScale = 1.25f;

	virtual void OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context) override;
	virtual void OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled) override;

private:
	TMap<TWeakObjectPtr<UCombatGameplayAbility>, float> SavedScales;
};

// ============================================================================
// 8. GameplayEffect / GameplayCue 施加任务
// ============================================================================
UCLASS(DisplayName = "GE / GC 效果 (GameplayEffect)")
class PBZCOMBATRUNTIME_API UCombatTask_GameplayEffect : public UCombatTimelineTask
{
	GENERATED_BODY()

public:
	UCombatTask_GameplayEffect();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS")
	TSubclassOf<UGameplayEffect> GameplayEffectClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS")
	FGameplayTag GameplayCueTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS")
	bool bRemoveEffectOnEnd = true;

	virtual void OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context) override;
	virtual void OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled) override;
	virtual void ValidateTask(TArray<FString>& OutErrors) const override;

private:
	TMap<TWeakObjectPtr<UCombatGameplayAbility>, FActiveGameplayEffectHandle> ActiveHandles;
};

// ============================================================================
// 9. 重力缩放任务（对应 PBZ GAA_GravityModify：空中滞空悬停 / 5x 急速下劈落地）
// ============================================================================
UCLASS(DisplayName = "重力缩放 (Gravity Scale)")
class PBZCOMBATRUNTIME_API UCombatTask_GravityScale : public UCombatTimelineTask
{
	GENERATED_BODY()

public:
	UCombatTask_GravityScale();

	/** 窗口期间应用的重力倍率（例如 0.2 实现空中滞空悬停，5.0 实现急速下劈砸地）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gravity", meta = (ClampMin = "0.0", ClampMax = "20.0"))
	float GravityScale = 5.0f;

	/** 进入窗口瞬间是否清零残余向上起跳速度，避免一边起飞一边播放下劈动作。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gravity")
	bool bClearUpwardVelocityOnBegin = true;

	/** 可选进入窗口瞬间的竖直附加初速度（负值加速下砸）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gravity", meta = (ClampMin = "-2000.0", ClampMax = "2000.0"))
	float VerticalVelocityOffset = 0.0f;

	virtual void OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context) override;
	virtual void OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled) override;

private:
	TMap<TWeakObjectPtr<UCombatGameplayAbility>, float> SavedGravityScales;
};
