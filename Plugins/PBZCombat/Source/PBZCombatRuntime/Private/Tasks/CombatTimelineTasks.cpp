#include "Tasks/CombatTimelineTasks.h"
#include "Abilities/CombatGameplayAbility.h"
#include "Attributes/CombatDamageGameplayEffect.h"
#include "CombatTags.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraShakeBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"

namespace
{
	UAbilitySystemComponent* FindActorASC(AActor* Actor)
	{
		if (!Actor)
		{
			return nullptr;
		}
		if (IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(Actor))
		{
			if (UAbilitySystemComponent* ASC = ASI->GetAbilitySystemComponent())
			{
				return ASC;
			}
		}
		return Actor->FindComponentByClass<UAbilitySystemComponent>();
	}
}

// ============================================================================
// 1. UCombatTask_MeleeHitbox
// ============================================================================
UCombatTask_MeleeHitbox::UCombatTask_MeleeHitbox()
{
	TaskName = TEXT("Attack task");
	TrackColor = FLinearColor(0.90f, 0.32f, 0.34f, 1.0f);
	HitEventTag = PBZCombatTags::Event_LightHit;
}

void UCombatTask_MeleeHitbox::ValidateTask(TArray<FString>& OutErrors) const
{
	Super::ValidateTask(OutErrors);
	if (HitRadius <= 0.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("MeleeHitbox [%s]: HitRadius must be > 0."), *TaskName.ToString()));
	}
}

void UCombatTask_MeleeHitbox::ComputeHitSegment(AActor* Avatar, FVector& OutStart, FVector& OutEnd) const
{
	const FVector Forward = Avatar->GetActorForwardVector().GetSafeNormal();
	OutStart = Avatar->GetActorLocation() + FVector::UpVector * 20.0f + Forward * ForwardOffset;
	OutEnd = OutStart + Forward * ReachLength;

	if (const ACharacter* Char = Cast<ACharacter>(Avatar))
	{
		if (const USkeletalMeshComponent* Mesh = Char->GetMesh())
		{
			if (StartSocket != NAME_None && Mesh->DoesSocketExist(StartSocket))
			{
				OutStart = Mesh->GetSocketLocation(StartSocket);
				if (EndSocket != NAME_None && Mesh->DoesSocketExist(EndSocket))
				{
					OutEnd = Mesh->GetSocketLocation(EndSocket);
				}
				else
				{
					OutEnd = OutStart + Forward * ReachLength;
				}
			}
		}
	}
}

void UCombatTask_MeleeHitbox::OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context)
{
	if (!Context.Ability)
	{
		return;
	}
	FHitboxRuntimeState& State = RuntimeStates.FindOrAdd(Context.Ability);
	State.HitActors.Reset();
	State.bHasPrev = false;

	if (Context.AvatarActor)
	{
		FVector SegStart, SegEnd;
		ComputeHitSegment(Context.AvatarActor, SegStart, SegEnd);
		State.PrevMidpoint = (SegStart + SegEnd) * 0.5f;
		State.bHasPrev = true;
	}
}

void UCombatTask_MeleeHitbox::OnTaskTick_Implementation(const FCombatTimelineTaskContext& Context, float DeltaTime)
{
	AActor* Avatar = Context.AvatarActor;
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!Avatar || !World || !Context.Ability)
	{
		return;
	}

	FHitboxRuntimeState& State = RuntimeStates.FindOrAdd(Context.Ability);
	FVector SegStart, SegEnd;
	ComputeHitSegment(Avatar, SegStart, SegEnd);

	if (bDrawDebugHitbox)
	{
		const FVector Center = (SegStart + SegEnd) * 0.5f;
		const FVector Dir = (SegEnd - SegStart);
		const float HalfHeight = FMath::Max(HitRadius, Dir.Size() * 0.5f);
		const FQuat Rot = Dir.IsNearlyZero() ? FQuat::Identity : FRotationMatrix::MakeFromZ(Dir.GetSafeNormal()).ToQuat();
		DrawDebugCapsule(World, Center, HalfHeight, HitRadius, Rot, FColor::Red, false, 0.08f, 0, 1.5f);
	}

	FCollisionQueryParams Query(SCENE_QUERY_STAT(PBZCombatMeleeHitbox), false, Avatar);
	TArray<FHitResult> Hits;
	const FCollisionShape SphereShape = FCollisionShape::MakeSphere(HitRadius);

	// 沿当前刀身线段扫掠检测
	World->SweepMultiByChannel(Hits, SegStart, SegEnd, FQuat::Identity, ECC_Pawn, SphereShape, Query);

	// 同时补扫上一帧刀身中点到当前中点，防高速挥刀穿帧漏检
	const FVector CurMid = (SegStart + SegEnd) * 0.5f;
	if (State.bHasPrev && !State.PrevMidpoint.Equals(CurMid, 1.0f))
	{
		TArray<FHitResult> MidHits;
		World->SweepMultiByChannel(MidHits, State.PrevMidpoint, CurMid, FQuat::Identity, ECC_Pawn, SphereShape, Query);
		Hits.Append(MidHits);
	}
	State.PrevMidpoint = CurMid;
	State.bHasPrev = true;

	for (const FHitResult& Hit : Hits)
	{
		AActor* HitActor = Hit.GetActor();
		if (!HitActor || HitActor == Avatar || State.HitActors.Contains(HitActor))
		{
			continue;
		}
		ProcessTargetHit(Context, HitActor, State);
	}
}

void UCombatTask_MeleeHitbox::ProcessTargetHit(
	const FCombatTimelineTaskContext& Context, AActor* TargetActor, FHitboxRuntimeState& State)
{
	UAbilitySystemComponent* TargetASC = FindActorASC(TargetActor);
	if (!TargetASC)
	{
		return;
	}

	State.HitActors.Add(TargetActor);

	if (Context.Ability)
	{
		Context.Ability->NotifyHitConfirmed();
	}

	UAbilitySystemComponent* SourceASC = Context.AbilitySystem;
	AActor* Attacker = Context.AvatarActor;

	// 1) 完美弹反（目标正处于 CombatCombo.Window.Parry 窗口）：零伤 + 触发防御者弹反事件 + 反弹架势伤害给攻击方
	if (TargetASC->HasMatchingGameplayTag(PBZCombatTags::Combo_Window_Parry))
	{
		FGameplayEventData ParryData;
		ParryData.EventTag = PBZCombatTags::Event_GuardSuccess;
		ParryData.Instigator = Attacker;
		ParryData.Target = TargetActor;
		ParryData.EventMagnitude = PostureDamage;
		TargetASC->HandleGameplayEvent(PBZCombatTags::Event_GuardSuccess, &ParryData);

		if (SourceASC && ParryReflectPostureDamage > 0.0f)
		{
			UCombatDamageGameplayEffect::ApplyCombatDamage(TargetASC, SourceASC, 0.0f, ParryReflectPostureDamage, TargetActor);
		}
		return;
	}

	// 2) 普通格挡（目标持有 Combat.State.Guarding）：仅结算削血 + 完整架势伤害（架势归零由 AttributeSet 自动触发 GuardBreak）
	if (TargetASC->HasMatchingGameplayTag(PBZCombatTags::State_Guarding))
	{
		const float ChipHealth = HealthDamage * FMath::Clamp(GuardChipHealthRatio, 0.0f, 1.0f);
		UCombatDamageGameplayEffect::ApplyCombatDamage(SourceASC, TargetASC, ChipHealth, PostureDamage, Attacker);
		return;
	}

	// 3) 正常命中：结算生命 + 架势伤害；若目标未处于霸体且未死/未破防，则广播受击事件
	UCombatDamageGameplayEffect::ApplyCombatDamage(SourceASC, TargetASC, HealthDamage, PostureDamage, Attacker);

	const bool bTargetHasHyperArmor =
		TargetASC->HasMatchingGameplayTag(PBZCombatTags::State_HyperArmor) ||
		TargetASC->HasMatchingGameplayTag(PBZCombatTags::Combo_Window_HyperArmor);

	if (!bTargetHasHyperArmor && HitEventTag.IsValid())
	{
		FGameplayEventData HitData;
		HitData.EventTag = HitEventTag;
		HitData.Instigator = Attacker;
		HitData.Target = TargetActor;
		HitData.EventMagnitude = HealthDamage;
		TargetASC->HandleGameplayEvent(HitEventTag, &HitData);
	}
}

void UCombatTask_MeleeHitbox::OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled)
{
	if (Context.Ability)
	{
		RuntimeStates.Remove(Context.Ability);
	}
}

// ============================================================================
// 2. UCombatTask_NiagaraVFX
// ============================================================================
UCombatTask_NiagaraVFX::UCombatTask_NiagaraVFX()
{
	TaskName = TEXT("武器拖尾 (Weapon Trail)");
	TrackColor = FLinearColor(0.92f, 0.42f, 0.48f, 1.0f);
}

void UCombatTask_NiagaraVFX::ValidateTask(TArray<FString>& OutErrors) const
{
	Super::ValidateTask(OutErrors);
	if (!NiagaraSystem)
	{
		OutErrors.Add(FString::Printf(TEXT("NiagaraVFX [%s]: NiagaraSystem asset is null."), *TaskName.ToString()));
	}
}

void UCombatTask_NiagaraVFX::OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context)
{
	if (!NiagaraSystem || !Context.AvatarActor || !Context.Ability)
	{
		return;
	}

	UNiagaraComponent* Comp = nullptr;
	if (bAttachToMesh)
	{
		USceneComponent* AttachParent = Context.AvatarActor->GetRootComponent();
		if (const ACharacter* Char = Cast<ACharacter>(Context.AvatarActor))
		{
			if (Char->GetMesh())
			{
				AttachParent = Char->GetMesh();
			}
		}
		if (AttachParent)
		{
			Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(
				NiagaraSystem, AttachParent, AttachSocket,
				LocationOffset, RotationOffset, Scale,
				EAttachLocation::KeepRelativeOffset, true, ENCPoolMethod::None);
		}
	}
	else
	{
		const FTransform AvatarXf = Context.AvatarActor->GetActorTransform();
		Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			Context.AvatarActor->GetWorld(), NiagaraSystem,
			AvatarXf.TransformPosition(LocationOffset),
			(AvatarXf.GetRotation() * RotationOffset.Quaternion()).Rotator(),
			Scale, true);
	}

	if (Comp)
	{
		SpawnedSystems.Add(Context.Ability, Comp);
	}
}

void UCombatTask_NiagaraVFX::OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled)
{
	if (!Context.Ability)
	{
		return;
	}
	if (TWeakObjectPtr<UNiagaraComponent>* Found = SpawnedSystems.Find(Context.Ability))
	{
		if (UNiagaraComponent* Comp = Found->Get())
		{
			if (bDeactivateOnEnd || bWasCancelled)
			{
				Comp->Deactivate();
			}
		}
		SpawnedSystems.Remove(Context.Ability);
	}
}

// ============================================================================
// 3. UCombatTask_PlaySound
// ============================================================================
UCombatTask_PlaySound::UCombatTask_PlaySound()
{
	TaskName = TEXT("音效 (Sound)");
	TrackColor = FLinearColor(0.38f, 0.72f, 0.94f, 1.0f);
}

void UCombatTask_PlaySound::ValidateTask(TArray<FString>& OutErrors) const
{
	Super::ValidateTask(OutErrors);
	if (!Sound)
	{
		OutErrors.Add(FString::Printf(TEXT("PlaySound [%s]: Sound asset is null."), *TaskName.ToString()));
	}
}

void UCombatTask_PlaySound::OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context)
{
	if (!Sound || !Context.AvatarActor)
	{
		return;
	}
	UGameplayStatics::PlaySoundAtLocation(
		Context.AvatarActor->GetWorld(), Sound,
		Context.AvatarActor->GetActorLocation(),
		VolumeMultiplier, PitchMultiplier);
}

// ============================================================================
// 4. UCombatTask_HitStop
// ============================================================================
UCombatTask_HitStop::UCombatTask_HitStop()
{
	TaskName = TEXT("顿帧 (HitStop)");
	TrackColor = FLinearColor(0.95f, 0.68f, 0.25f, 1.0f);
}

void UCombatTask_HitStop::OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context)
{
	if (!Context.AvatarActor || !Context.Ability)
	{
		return;
	}
	if (bOnlyWhenHitConfirmed && Context.Ability->GetConfirmedHitCount() <= 0)
	{
		return;
	}
	SavedDilations.Add(Context.Ability, Context.AvatarActor->CustomTimeDilation);
	Context.AvatarActor->CustomTimeDilation = FMath::Clamp(TimeDilation, 0.01f, 2.0f);
}

void UCombatTask_HitStop::OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled)
{
	if (!Context.AvatarActor || !Context.Ability)
	{
		return;
	}
	if (float* Saved = SavedDilations.Find(Context.Ability))
	{
		Context.AvatarActor->CustomTimeDilation = *Saved;
		SavedDilations.Remove(Context.Ability);
	}
}

// ============================================================================
// 5. UCombatTask_MotionWarp (攻击吸附)
// ============================================================================
UCombatTask_MotionWarp::UCombatTask_MotionWarp()
{
	TaskName = TEXT("攻击吸附 (Motion Warp)");
	TrackColor = FLinearColor(0.24f, 0.80f, 0.68f, 1.0f);
}

AActor* UCombatTask_MotionWarp::FindBestTarget(AActor* Avatar) const
{
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!World)
	{
		return nullptr;
	}

	const FVector MyLoc = Avatar->GetActorLocation();
	const FVector MyFwd = Avatar->GetActorForwardVector().GetSafeNormal2D();
	const double MinCos = FMath::Cos(FMath::DegreesToRadians(MaxSearchHalfAngleDeg));

	AActor* Best = nullptr;
	double BestScore = TNumericLimits<double>::Max();

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Cand = *It;
		if (!IsValid(Cand) || Cand == Avatar)
		{
			continue;
		}
		UAbilitySystemComponent* CandASC = FindActorASC(Cand);
		if (!CandASC || CandASC->HasMatchingGameplayTag(PBZCombatTags::State_Dead))
		{
			continue;
		}
		// 仅吸附带有 CombatTarget 标签或非玩家敌对角色
		if (!Cand->ActorHasTag(TEXT("CombatTarget")))
		{
			continue;
		}

		const FVector Delta = Cand->GetActorLocation() - MyLoc;
		const double Dist2D = Delta.Size2D();
		if (Dist2D < 1.0 || Dist2D > static_cast<double>(SearchRadius) || FMath::Abs(Delta.Z) > 220.0)
		{
			continue;
		}

		const double Dot = FVector::DotProduct(MyFwd, Delta.GetSafeNormal2D());
		if (Dot < MinCos)
		{
			continue;
		}

		const double Score = Dist2D + (1.0 - Dot) * 180.0;
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Cand;
		}
	}

	return Best;
}

void UCombatTask_MotionWarp::OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context)
{
	if (!Context.AvatarActor || !Context.Ability)
	{
		return;
	}

	FWarpRuntimeState& State = RuntimeStates.FindOrAdd(Context.Ability);
	State = FWarpRuntimeState();

	AActor* Target = FindBestTarget(Context.AvatarActor);
	if (!Target)
	{
		return;
	}

	const FVector MyLoc = Context.AvatarActor->GetActorLocation();
	const FVector TargetLoc = Target->GetActorLocation();
	const FVector Delta2D = FVector(TargetLoc.X - MyLoc.X, TargetLoc.Y - MyLoc.Y, 0.0);
	const double Dist2D = Delta2D.Size();
	const FVector Dir = Dist2D > 1.0 ? Delta2D / Dist2D : Context.AvatarActor->GetActorForwardVector().GetSafeNormal2D();

	const double NeededMove = FMath::Clamp(Dist2D - static_cast<double>(DesiredStopDistance), 0.0, static_cast<double>(MaxWarpTranslation));

	State.TargetActor = Target;
	State.StartLocation = MyLoc;
	State.TotalOffset = Dir * NeededMove;
	State.StartYaw = Context.AvatarActor->GetActorRotation().Yaw;
	State.TargetYaw = Dir.Rotation().Yaw;
	State.PrevAlpha = 0.0f;
	State.bValidTarget = true;
}

void UCombatTask_MotionWarp::OnTaskTick_Implementation(const FCombatTimelineTaskContext& Context, float DeltaTime)
{
	if (!Context.AvatarActor || !Context.Ability)
	{
		return;
	}

	FWarpRuntimeState* State = RuntimeStates.Find(Context.Ability);
	if (!State || !State->bValidTarget)
	{
		return;
	}

	const float WindowDur = FMath::Max(0.01f, EndTime - StartTime);
	const float RawU = FMath::Clamp((Context.CurrentTime - StartTime) / WindowDur, 0.0f, 1.0f);
	const float SmoothAlpha = FMath::SmoothStep(0.0f, 1.0f, RawU);
	const float DeltaAlpha = FMath::Max(0.0f, SmoothAlpha - State->PrevAlpha);
	State->PrevAlpha = SmoothAlpha;

	if (bWarpRotation)
	{
		const float NewYaw = State->StartYaw + FMath::FindDeltaAngleDegrees(State->StartYaw, State->TargetYaw) * SmoothAlpha;
		FRotator Rot = Context.AvatarActor->GetActorRotation();
		Rot.Yaw = NewYaw;
		Context.AvatarActor->SetActorRotation(Rot);
	}

	if (bWarpTranslation && DeltaAlpha > 0.0f && !State->TotalOffset.IsNearlyZero())
	{
		FHitResult SweepHit;
		Context.AvatarActor->AddActorWorldOffset(State->TotalOffset * DeltaAlpha, true, &SweepHit);
	}
}

void UCombatTask_MotionWarp::OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled)
{
	if (Context.Ability)
	{
		RuntimeStates.Remove(Context.Ability);
	}
}

// ============================================================================
// 6. UCombatTask_CameraFeedback
// ============================================================================
UCombatTask_CameraFeedback::UCombatTask_CameraFeedback()
{
	TaskName = TEXT("镜头表现 (Camera)");
	TrackColor = FLinearColor(0.58f, 0.48f, 0.92f, 1.0f);
}

void UCombatTask_CameraFeedback::OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context)
{
	if (!Context.AvatarActor || !Context.Ability)
	{
		return;
	}

	if (CameraShakeClass)
	{
		if (const APawn* Pawn = Cast<APawn>(Context.AvatarActor))
		{
			if (APlayerController* PC = Cast<APlayerController>(Pawn->GetController()))
			{
				PC->ClientStartCameraShake(CameraShakeClass, ShakeScale);
			}
		}
	}

	if (!FMath::IsNearlyZero(FOVOffset))
	{
		if (UCameraComponent* Cam = Context.AvatarActor->FindComponentByClass<UCameraComponent>())
		{
			SavedFOVs.Add(Context.Ability, Cam->FieldOfView);
			Cam->SetFieldOfView(FMath::Clamp(Cam->FieldOfView + FOVOffset, 50.0f, 120.0f));
		}
	}
}

void UCombatTask_CameraFeedback::OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled)
{
	if (!Context.AvatarActor || !Context.Ability)
	{
		return;
	}
	if (float* SavedFOV = SavedFOVs.Find(Context.Ability))
	{
		if (UCameraComponent* Cam = Context.AvatarActor->FindComponentByClass<UCameraComponent>())
		{
			Cam->SetFieldOfView(*SavedFOV);
		}
		SavedFOVs.Remove(Context.Ability);
	}
}

// ============================================================================
// 7. UCombatTask_RootMotionScale
// ============================================================================
UCombatTask_RootMotionScale::UCombatTask_RootMotionScale()
{
	TaskName = TEXT("根运动缩放 (RM Scale)");
	TrackColor = FLinearColor(0.50f, 0.78f, 0.35f, 1.0f);
}

void UCombatTask_RootMotionScale::OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context)
{
	if (ACharacter* Char = Cast<ACharacter>(Context.AvatarActor))
	{
		if (Context.Ability)
		{
			SavedScales.Add(Context.Ability, Char->GetAnimRootMotionTranslationScale());
			Char->SetAnimRootMotionTranslationScale(TranslationScale);
		}
	}
}

void UCombatTask_RootMotionScale::OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled)
{
	if (ACharacter* Char = Cast<ACharacter>(Context.AvatarActor))
	{
		if (Context.Ability)
		{
			if (float* Saved = SavedScales.Find(Context.Ability))
			{
				Char->SetAnimRootMotionTranslationScale(*Saved);
				SavedScales.Remove(Context.Ability);
			}
		}
	}
}

// ============================================================================
// 8. UCombatTask_GameplayEffect
// ============================================================================
UCombatTask_GameplayEffect::UCombatTask_GameplayEffect()
{
	TaskName = TEXT("GE / GC 效果");
	TrackColor = FLinearColor(0.84f, 0.56f, 0.90f, 1.0f);
}

void UCombatTask_GameplayEffect::ValidateTask(TArray<FString>& OutErrors) const
{
	Super::ValidateTask(OutErrors);
	if (!GameplayEffectClass && !GameplayCueTag.IsValid())
	{
		OutErrors.Add(FString::Printf(TEXT("GameplayEffect [%s]: Both GameplayEffectClass and GameplayCueTag are empty."), *TaskName.ToString()));
	}
}

void UCombatTask_GameplayEffect::OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context)
{
	if (!Context.AbilitySystem || !Context.Ability)
	{
		return;
	}

	if (GameplayEffectClass)
	{
		FGameplayEffectContextHandle EffectCtx = Context.AbilitySystem->MakeEffectContext();
		EffectCtx.AddSourceObject(this);
		FGameplayEffectSpecHandle Spec = Context.AbilitySystem->MakeOutgoingSpec(GameplayEffectClass, 1.0f, EffectCtx);
		if (Spec.IsValid())
		{
			FActiveGameplayEffectHandle Handle = Context.AbilitySystem->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
			if (bRemoveEffectOnEnd && Handle.IsValid())
			{
				ActiveHandles.Add(Context.Ability, Handle);
			}
		}
	}

	if (GameplayCueTag.IsValid())
	{
		FGameplayCueParameters CueParams;
		CueParams.Instigator = Context.AvatarActor;
		CueParams.Location = Context.AvatarActor ? Context.AvatarActor->GetActorLocation() : FVector::ZeroVector;
		Context.AbilitySystem->ExecuteGameplayCue(GameplayCueTag, CueParams);
	}
}

void UCombatTask_GameplayEffect::OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled)
{
	if (!Context.AbilitySystem || !Context.Ability)
	{
		return;
	}
	if (FActiveGameplayEffectHandle* Handle = ActiveHandles.Find(Context.Ability))
	{
		if (Handle->IsValid())
		{
			Context.AbilitySystem->RemoveActiveGameplayEffect(*Handle);
		}
		ActiveHandles.Remove(Context.Ability);
	}
}

// ============================================================================
// 9. UCombatTask_GravityScale
// ============================================================================
UCombatTask_GravityScale::UCombatTask_GravityScale()
{
	TaskName = TEXT("重力缩放 (Gravity)");
	TrackColor = FLinearColor(0.32f, 0.70f, 0.96f, 1.0f);
}

void UCombatTask_GravityScale::OnTaskBegin_Implementation(const FCombatTimelineTaskContext& Context)
{
	ACharacter* Char = Cast<ACharacter>(Context.AvatarActor);
	UCharacterMovementComponent* Move = Char ? Char->GetCharacterMovement() : nullptr;
	if (!Move || !Context.Ability)
	{
		return;
	}

	SavedGravityScales.Add(Context.Ability, Move->GravityScale);
	Move->GravityScale = FMath::Max(0.0f, GravityScale);

	if (bClearUpwardVelocityOnBegin && Move->Velocity.Z > 0.0f)
	{
		Move->Velocity.Z = 0.0f;
	}
	if (!FMath::IsNearlyZero(VerticalVelocityOffset))
	{
		Move->Velocity.Z += VerticalVelocityOffset;
	}
}

void UCombatTask_GravityScale::OnTaskEnd_Implementation(const FCombatTimelineTaskContext& Context, bool bWasCancelled)
{
	ACharacter* Char = Cast<ACharacter>(Context.AvatarActor);
	UCharacterMovementComponent* Move = Char ? Char->GetCharacterMovement() : nullptr;
	if (!Move || !Context.Ability)
	{
		return;
	}

	if (float* Saved = SavedGravityScales.Find(Context.Ability))
	{
		Move->GravityScale = *Saved;
		SavedGravityScales.Remove(Context.Ability);
	}
}
