#include "Abilities/AbilityTask_CombatTimeline.h"
#include "Abilities/CombatGameplayAbility.h"
#include "Combo/CombatComboComponent.h"
#include "Input/CombatInputResolverComponent.h"
#include "Data/CombatAbilityDefinition.h"
#include "CombatTags.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

UAbilityTask_CombatTimeline::UAbilityTask_CombatTimeline(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bTickingTask = true;
}

UAbilityTask_CombatTimeline* UAbilityTask_CombatTimeline::CreateCombatTimelineTask(
	UCombatGameplayAbility* OwningAbility, const UCombatAbilityDefinition* InDefinition)
{
	UAbilityTask_CombatTimeline* Task = NewAbilityTask<UAbilityTask_CombatTimeline>(OwningAbility);
	Task->CombatAbility = OwningAbility;
	Task->Definition = InDefinition;
	return Task;
}

void UAbilityTask_CombatTimeline::Activate()
{
	Super::Activate();

	if (!Definition || !CombatAbility.IsValid())
	{
		OnInterrupted.Broadcast();
		EndTask();
		return;
	}

	AActor* Avatar = GetAvatarActor();
	if (Avatar)
	{
		ComboComponent = Avatar->FindComponentByClass<UCombatComboComponent>();
		InputResolver = Avatar->FindComponentByClass<UCombatInputResolverComponent>();
	}

	EffectiveDuration = Definition->GetEffectiveDuration();
	CurrentTime = 0.0f;
	bCleanedUp = false;

	ActiveWindows.Init(false, Definition->Windows.Num());
	FiredEvents.Init(false, Definition->Events.Num());
	StartedTasks.Init(false, Definition->Tasks.Num());
	FinishedTasks.Init(false, Definition->Tasks.Num());
	TargetApproachDirs.Reset();

	// 起手记录相对前方战斗目标的接近法线，确保超长距离突进根运动停在目标身前而非穿透绕到背后
	if (Avatar && Definition->MinTargetSpacing > 1.0f)
	{
		if (UWorld* World = Avatar->GetWorld())
		{
			const FVector MyLoc = Avatar->GetActorLocation();
			const FVector MyFwd = Avatar->GetActorForwardVector().GetSafeNormal2D();
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				AActor* Cand = *It;
				if (!IsValid(Cand) || Cand == Avatar || !Cand->ActorHasTag(TEXT("CombatTarget")))
				{
					continue;
				}
				const FVector Delta = MyLoc - Cand->GetActorLocation();
				const double Dist2D = Delta.Size2D();
				if (Dist2D > 1.0 && Dist2D <= 650.0 && FMath::Abs(Delta.Z) <= 300.0)
				{
					const FVector DirFromTarget = FVector(Delta.X, Delta.Y, 0.0) / Dist2D;
					if (FVector::DotProduct(-DirFromTarget, MyFwd) > 0.25)
					{
						TargetApproachDirs.Add(Cand, DirFromTarget);
					}
				}
			}
		}
	}

	bIsCharging = Definition->bEnableCharge;
	bChargeReleased = !Definition->bEnableCharge;
	ChargeElapsed = 0.0f;

	StartMontagePlayback();

	// 立即结算 t=0 处触发的窗口/事件/任务，避免首帧延迟 1 帧
	AdvanceTimeline(0.0f);
}

void UAbilityTask_CombatTimeline::StartMontagePlayback()
{
	ACharacter* Character = Cast<ACharacter>(GetAvatarActor());
	if (!Character || !Definition)
	{
		return;
	}

	// 应用技能基础根运动缩放
	OriginalRootMotionScale = Character->GetAnimRootMotionTranslationScale();
	if (!FMath::IsNearlyEqual(Definition->RootMotionTranslationScale, 1.0f))
	{
		Character->SetAnimRootMotionTranslationScale(Definition->RootMotionTranslationScale);
		bModifiedRootMotionScale = true;
	}

	if (!Definition->Montage)
	{
		return;
	}

	USkeletalMeshComponent* Mesh = Character->GetMesh();
	UAnimInstance* AnimInst = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!AnimInst)
	{
		return;
	}

	const float SafePlayRate = FMath::Max(0.05f, Definition->PlayRate);
	const float PlayedLen = AnimInst->Montage_Play(Definition->Montage, SafePlayRate,
		EMontagePlayReturnType::MontageLength, 0.f, /*bStopAllMontages=*/false);
	if (PlayedLen > 0.0f)
	{
		if (Definition->bEnableCharge && Definition->ChargeLoopSection != NAME_None &&
			Definition->Montage->GetSectionIndex(Definition->ChargeLoopSection) != INDEX_NONE)
		{
			AnimInst->Montage_JumpToSection(Definition->ChargeLoopSection, Definition->Montage);
		}
		else if (Definition->StartSection != NAME_None &&
			Definition->Montage->GetSectionIndex(Definition->StartSection) != INDEX_NONE)
		{
			AnimInst->Montage_JumpToSection(Definition->StartSection, Definition->Montage);
		}

		// 若配置了 EndSection 且不跟随 section link，将默认逻辑时长与 section 对齐
		if (Definition->DurationOverride <= 0.0f)
		{
			EffectiveDuration = Definition->GetEffectiveDuration();
		}
	}
}

void UAbilityTask_CombatTimeline::ReleaseCharge()
{
	if (!bIsCharging || bChargeReleased || !Definition)
	{
		return;
	}

	bIsCharging = false;
	bChargeReleased = true;

	if (ACharacter* Character = Cast<ACharacter>(GetAvatarActor()))
	{
		if (Definition->Montage)
		{
			if (UAnimInstance* AnimInst = Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr)
			{
				if (Definition->ReleaseAttackSection != NAME_None &&
					Definition->Montage->GetSectionIndex(Definition->ReleaseAttackSection) != INDEX_NONE)
				{
					AnimInst->Montage_JumpToSection(Definition->ReleaseAttackSection, Definition->Montage);
				}
			}
		}
	}
}

void UAbilityTask_CombatTimeline::TickTask(float DeltaTime)
{
	Super::TickTask(DeltaTime);

	if (!Definition || !CombatAbility.IsValid() || !CombatAbility->IsActive())
	{
		return;
	}

	// 1. 蓄力阶段：保持循环直到松手或达到最大蓄力时间
	if (bIsCharging && !bChargeReleased)
	{
		ChargeElapsed += DeltaTime;
		const bool bStillHeld = InputResolver.IsValid() && Definition->ChargeSourceInputTag.IsValid()
			&& InputResolver->IsSourceInputHeld(Definition->ChargeSourceInputTag);
		const bool bReachedMax = Definition->bAutoReleaseOnMaxCharge && ChargeElapsed >= Definition->MaxChargeSeconds;

		if (!bStillHeld || bReachedMax)
		{
			ReleaseCharge();
		}
		else
		{
			UpdateAttackTurn(DeltaTime);
			return;
		}
	}

	// 2. 推进多轨时间轴
	AdvanceTimeline(DeltaTime);

	// 3. 若在 AdvanceTimeline 内部触发预输入派生导致本能力被切换取消，立刻停止后续逻辑
	if (!CombatAbility.IsValid() || !CombatAbility->IsActive())
	{
		return;
	}

	// 4. 攻击转向窗口平滑跟随输入方向
	UpdateAttackTurn(DeltaTime);

	// 4.5 防穿模最小战斗间距软分离（阻止根运动把角色肢体硬挤入木桩/敌人模型内部）
	EnforceMinTargetSpacing();

	// 5. 到达总时长时正常结束
	if (CurrentTime >= EffectiveDuration)
	{
		CleanupAllActiveTracks(/*bWasCancelled=*/false);
		OnCompleted.Broadcast();
		EndTask();
	}
}

void UAbilityTask_CombatTimeline::AdvanceTimeline(float DeltaTime)
{
	if (!Definition)
	{
		return;
	}

	CurrentTime += DeltaTime;

	UCombatComboComponent* Combo = ComboComponent.Get();
	UAbilitySystemComponent* ASC = AbilitySystemComponent.Get();
	AActor* Avatar = GetAvatarActor();

	// ---- A. 驱动事件点（Event Points） ----
	for (int32 i = 0; i < Definition->Events.Num(); ++i)
	{
		if (FiredEvents[i])
		{
			continue;
		}
		const FCombatTimelineEventPoint& Ev = Definition->Events[i];
		if (Ev.EventTag.IsValid() && CurrentTime >= Ev.TriggerTime)
		{
			FiredEvents[i] = true;
			if (ASC)
			{
				FGameplayEventData EventData;
				EventData.EventTag = Ev.EventTag;
				EventData.Instigator = Avatar;
				EventData.Target = Avatar;
				ASC->HandleGameplayEvent(Ev.EventTag, &EventData);
			}
			if (!CombatAbility.IsValid() || !CombatAbility->IsActive())
			{
				return;
			}
		}
	}

	// ---- B. 驱动多轨 Timeline Tasks ----
	FCombatTimelineTaskContext TaskCtx;
	TaskCtx.AvatarActor = Avatar;
	TaskCtx.AbilitySystem = ASC;
	TaskCtx.Ability = CombatAbility.Get();
	TaskCtx.CurrentTime = CurrentTime;

	for (int32 i = 0; i < Definition->Tasks.Num(); ++i)
	{
		UCombatTimelineTask* Task = Definition->Tasks[i].Get();
		if (!Task || FinishedTasks[i])
		{
			continue;
		}

		if (!StartedTasks[i] && CurrentTime >= Task->StartTime)
		{
			StartedTasks[i] = true;
			Task->OnTaskBegin(TaskCtx);
			if (!CombatAbility.IsValid() || !CombatAbility->IsActive())
			{
				return;
			}
		}

		if (StartedTasks[i] && !FinishedTasks[i])
		{
			if (DeltaTime > 0.0f)
			{
				Task->OnTaskTick(TaskCtx, DeltaTime);
				if (!CombatAbility.IsValid() || !CombatAbility->IsActive())
				{
					return;
				}
			}

			if (CurrentTime >= Task->EndTime)
			{
				FinishedTasks[i] = true;
				Task->OnTaskEnd(TaskCtx, /*bWasCancelled=*/false);
				if (!CombatAbility.IsValid() || !CombatAbility->IsActive())
				{
					return;
				}
			}
		}
	}

	// ---- C. 驱动状态窗口（Windows）：先关过期窗口，再开新窗口（开窗可能瞬间消费预输入缓存触发切招！） ----
	for (int32 i = 0; i < Definition->Windows.Num(); ++i)
	{
		const FCombatTimelineWindow& Win = Definition->Windows[i];
		if (ActiveWindows[i] && CurrentTime >= Win.EndTime)
		{
			ActiveWindows[i] = false;
			if (Combo && Win.WindowTag.IsValid())
			{
				Combo->CloseWindow(Win.WindowTag);
			}
		}
	}

	for (int32 i = 0; i < Definition->Windows.Num(); ++i)
	{
		const FCombatTimelineWindow& Win = Definition->Windows[i];
		if (!ActiveWindows[i] && CurrentTime >= Win.StartTime && CurrentTime < Win.EndTime)
		{
			ActiveWindows[i] = true;
			if (Combo && Win.WindowTag.IsValid())
			{
				Combo->OpenWindow(Win.WindowTag);
				// 如果开窗瞬间消费了预输入缓冲并切入下一招，本能力已被取消，立即安全退出
				if (!CombatAbility.IsValid() || !CombatAbility->IsActive())
				{
					return;
				}
			}
		}
	}
}

void UAbilityTask_CombatTimeline::UpdateAttackTurn(float DeltaTime)
{
	UCombatComboComponent* Combo = ComboComponent.Get();
	if (!Combo || !Combo->HasWindowTag(PBZCombatTags::Combo_Window_AttackTurn))
	{
		return;
	}

	ACharacter* Character = Cast<ACharacter>(GetAvatarActor());
	UCharacterMovementComponent* MoveComp = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Character || !MoveComp)
	{
		return;
	}

	FVector TurnDir = Combo->GetDesiredMoveDirection();
	if (TurnDir.IsNearlyZero())
	{
		TurnDir = MoveComp->GetCurrentAcceleration().GetSafeNormal2D();
	}
	if (!TurnDir.IsNearlyZero())
	{
		const FRotator CurrentRot = Character->GetActorRotation();
		const FRotator TargetRot(0.0f, TurnDir.Rotation().Yaw, 0.0f);
		const FRotator NewRot = FMath::RInterpTo(CurrentRot, TargetRot, DeltaTime, 14.0f);
		Character->SetActorRotation(NewRot);
	}
}

void UAbilityTask_CombatTimeline::EnforceMinTargetSpacing()
{
	if (!Definition || Definition->MinTargetSpacing <= 1.0f)
	{
		return;
	}

	AActor* Avatar = GetAvatarActor();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!Avatar || !World)
	{
		return;
	}

	const double MinDist = static_cast<double>(Definition->MinTargetSpacing);
	const FVector MyLoc = Avatar->GetActorLocation();
	FVector TotalPush = FVector::ZeroVector;

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Cand = *It;
		if (!IsValid(Cand) || Cand == Avatar || !Cand->ActorHasTag(TEXT("CombatTarget")))
		{
			continue;
		}

		UAbilitySystemComponent* CandASC = nullptr;
		if (IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(Cand))
		{
			CandASC = ASI->GetAbilitySystemComponent();
		}
		if (!CandASC)
		{
			CandASC = Cand->FindComponentByClass<UAbilitySystemComponent>();
		}
		if (CandASC && CandASC->HasMatchingGameplayTag(PBZCombatTags::State_Dead))
		{
			continue;
		}

		const FVector Delta = MyLoc - Cand->GetActorLocation();
		if (FMath::Abs(Delta.Z) > 280.0)
		{
			continue;
		}

		const FVector Delta2D(Delta.X, Delta.Y, 0.0);
		const double Dist2D = Delta2D.Size();

		// 若该目标在起手时位于攻击者正前方，使用接近半平面钳制，阻止高位移根运动或腾空下劈越过目标中心冲到背后/头顶穿模
		if (const FVector* SavedDir = TargetApproachDirs.Find(Cand))
		{
			const double Axial = FVector::DotProduct(Delta2D, *SavedDir);
			const double Lateral = (Delta2D - (*SavedDir) * Axial).Size();
			if (Lateral < MinDist * 1.75 && Axial < MinDist)
			{
				TotalPush += (*SavedDir) * (MinDist - Axial);
				continue;
			}
		}

		if (Dist2D < MinDist)
		{
			FVector AwayDir = Delta2D.GetSafeNormal();
			if (AwayDir.IsNearlyZero())
			{
				AwayDir = -Avatar->GetActorForwardVector().GetSafeNormal2D();
			}
			TotalPush += AwayDir * (MinDist - Dist2D);
		}
	}

	if (!TotalPush.IsNearlyZero())
	{
		FHitResult SweepHit;
		Avatar->AddActorWorldOffset(TotalPush, true, &SweepHit);
	}
}

void UAbilityTask_CombatTimeline::CleanupAllActiveTracks(bool bWasCancelled)
{
	if (bCleanedUp)
	{
		return;
	}
	bCleanedUp = true;

	// 1. 结束仍在运行的 Timeline Tasks
	if (Definition)
	{
		FCombatTimelineTaskContext TaskCtx;
		TaskCtx.AvatarActor = GetAvatarActor();
		TaskCtx.AbilitySystem = AbilitySystemComponent.Get();
		TaskCtx.Ability = CombatAbility.Get();
		TaskCtx.CurrentTime = CurrentTime;

		for (int32 i = 0; i < Definition->Tasks.Num(); ++i)
		{
			if (StartedTasks.IsValidIndex(i) && StartedTasks[i] &&
				FinishedTasks.IsValidIndex(i) && !FinishedTasks[i])
			{
				FinishedTasks[i] = true;
				if (UCombatTimelineTask* Task = Definition->Tasks[i].Get())
				{
					Task->OnTaskEnd(TaskCtx, bWasCancelled);
				}
			}
		}

		// 2. 关闭所有本任务打开的窗口
		if (UCombatComboComponent* Combo = ComboComponent.Get())
		{
			for (int32 i = 0; i < Definition->Windows.Num(); ++i)
			{
				if (ActiveWindows.IsValidIndex(i) && ActiveWindows[i])
				{
					ActiveWindows[i] = false;
					Combo->CloseWindow(Definition->Windows[i].WindowTag);
				}
			}
		}
	}

	// 3. 恢复根运动缩放并温和停止仍在播放的蒙太奇
	if (ACharacter* Character = Cast<ACharacter>(GetAvatarActor()))
	{
		if (bModifiedRootMotionScale)
		{
			Character->SetAnimRootMotionTranslationScale(OriginalRootMotionScale);
			bModifiedRootMotionScale = false;
		}
		// 若正处于连招派生切入下一招（bIsTransitioning），不要硬停旧蒙太奇，让下一招 Montage_Play 通过 BlendIn 直接交叉融合；
		// 仅在真正取消回空闲（如 MoveCancel / 外部中断）时以柔和淡出停止蒙太奇。
		const UCombatComboComponent* Combo = ComboComponent.Get();
		const bool bComboCrossFade = Combo && Combo->IsTransitioning() && !Combo->IsSwitchingConfig();
		if (bWasCancelled && !bComboCrossFade && Definition && Definition->Montage)
		{
			if (UAnimInstance* AnimInst = Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr)
			{
				if (AnimInst->Montage_IsPlaying(Definition->Montage))
				{
					if (Combo && Combo->IsSwitchingConfig())
					{
						// 只保留换装瞬间的姿势参与混出。继续采样旧招会让旋转斩跨过 180°，
						// 骨骼向待机姿势插值时可能在相邻两帧选择相反的最短旋转方向。
						AnimInst->Montage_SetPlayRate(Definition->Montage, 0.f);
						AnimInst->Montage_StopWithBlendOut(Combo->WeaponSwitchBlendOut, Definition->Montage);
					}
					else
					{
						AnimInst->Montage_Stop(0.18f, Definition->Montage);
					}
				}
			}
		}
	}
}

void UAbilityTask_CombatTimeline::OnDestroy(bool bInOwnerFinished)
{
	CleanupAllActiveTracks(/*bWasCancelled=*/true);
	Super::OnDestroy(bInOwnerFinished);
}
