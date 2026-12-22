#include "Presentation/WeaponPresentationComponent.h"
#include "Abilities/TraversalTags.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimSequence.h"
#include "CombatTags.h"
#include "Combo/CombatWeaponDefinition.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"

bool UWeaponPresentationComponent::WantsCarry() const
{
    return AbilitySystem.IsValid() && EquippedWeapon.IsValid() && !EquippedWeapon->CarrySocket.IsNone()
        && AbilitySystem->HasMatchingGameplayTag(TraversalTags::Active)
        && !AbilitySystem->HasMatchingGameplayTag(TraversalTags::Pole);
}

void UWeaponPresentationComponent::ApplyWeapon(UCombatWeaponDefinition& Definition, USkeletalMeshComponent& Body,
                                               UStaticMeshComponent& Right, UStaticMeshComponent& Left)
{
    // 槽位、技能和输入立即生效。只有显示模型等到旧武器交给背带时才换。
    if (EquippedWeapon.IsValid() && BodyMesh.Get() == &Body && EquippedWeapon->SheatheAnimation &&
        Definition.DrawAnimation && EquippedWeapon.Get() != &Definition)
    {
        PendingWeapon = &Definition;
        if (bCarried) CommitSwap();
        else if (!Transition || !bStowing) BeginTransfer(true);
        return;
    }
    PendingWeapon = nullptr;
    Transition = nullptr;
    InstallWeapon(Definition, Body, Right, Left);
}

void UWeaponPresentationComponent::CommitSwap()
{
    if (!PendingWeapon || !BodyMesh.IsValid() || !MainGrip.Mesh.IsValid() || !OffGrip.Mesh.IsValid()) return;
    InstallWeapon(*PendingWeapon, *BodyMesh, *MainGrip.Mesh, *OffGrip.Mesh);
    PendingWeapon = nullptr;
    Transition = nullptr;
    SetCarried(true);
    if (!WantsCarry())
    {
        BeginTransfer(false);
        if (Transition)
        {
            // 旧刀已交至背部。按新刀的交接曲线找到握柄帧，提前对齐手臂，
            // 保持正常的挂点时序，避免两段动画之间先放手再抬手。
            const double Rate = Transition->GetSamplingFrameRate().AsDecimal();
            if (Rate > 0.)
            {
                for (int32 I = 0; I < Transition->GetNumberOfSampledKeys(); ++I)
                {
                    const double At = double(I) / Rate;
                    if (Transition->EvaluateCurveData(TEXT("WeaponOnBack"), FAnimExtractContext(At)) <= .5f)
                    {
                        RegripContact = float(At);
                        break;
                    }
                }
            }
        }
    }
}

float UWeaponPresentationComponent::SampleCurve(FName Curve) const
{
    return Transition ? FMath::Clamp(Transition->EvaluateCurveData(Curve,
        FAnimExtractContext(double(TransitionTime))), 0.f, 1.f) : 0.f;
}

void UWeaponPresentationComponent::BeginTransfer(bool bToBack)
{
    bStowing = bToBack;
    Transition = bToBack ? EquippedWeapon->SheatheAnimation : EquippedWeapon->DrawAnimation;
    TransitionTime = 0;
    RegripContact = 0;
    bAwaitingNewStrike = true;
    if (!Transition) SetCarried(bToBack);
}

FWeaponArmPose UWeaponPresentationComponent::SampleArmPose(float DeltaSeconds)
{
    if (!EquippedWeapon.IsValid() || !AbilitySystem.IsValid()) return {};
    const bool bPole = AbilitySystem->HasMatchingGameplayTag(TraversalTags::Pole);
    if (AbilitySystem->HasMatchingGameplayTag(PBZCombatTags::State_Active) || bPole)
    {
        if (PendingWeapon) CommitSwap();
        Transition = nullptr;
        if (bCarried) SetCarried(false);
        return {};
    }

    const bool bTarget = PendingWeapon || WantsCarry();
    if (Transition && bStowing != bTarget)
        Transition = nullptr;
    if (!Transition && bCarried != bTarget)
        BeginTransfer(bTarget);
    if (!Transition) return {};

    TransitionTime = FMath::Min(TransitionTime + DeltaSeconds, Transition->GetPlayLength());
    const bool bBack = SampleCurve(TEXT("WeaponOnBack")) > .5f;
    if (bBack != bCarried) SetCarried(bBack);
    if (PendingWeapon && bCarried)
        CommitSwap();
    if (!Transition) return {};
    if (TransitionTime >= Transition->GetPlayLength())
    {
        Transition = nullptr;
        if (bCarried != bTarget) SetCarried(bTarget);
        return {};
    }
    const float ArmTime = FMath::Max(TransitionTime, RegripContact);
    const float Weight = Transition->EvaluateCurveData(TEXT("WeaponArmWeight"), FAnimExtractContext(double(ArmTime)));
    return {Transition.Get(), ArmTime, FMath::Clamp(Weight, 0.f, 1.f), EquippedWeapon->LeftHandMesh != nullptr};
}

void UWeaponPresentationComponent::UpdateTransferGrip(FGrip& Grip, const FTransform& CarryPose, float DeltaSeconds)
{
    UStaticMeshComponent* Mesh = Grip.Mesh.Get();
    if (!Mesh || !Mesh->GetStaticMesh()) return;
    if (bCarried)
    {
        ResolveClearance(Grip, CarryPose, DeltaSeconds);
        return;
    }
    if (Mesh->GetAttachSocketName() != Grip.DefaultBone)
        Mesh->AttachToComponent(BodyMesh.Get(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, Grip.DefaultBone);

    const FTransform Hand = BodyMesh->GetSocketTransform(Grip.DefaultBone);
    const FTransform Back = CarryPose * BodyMesh->GetSocketTransform(EquippedWeapon->CarrySocket);
    const FTransform Rest(GroundedIdleRotation(Grip, *Mesh), Grip.IdlePosition);
    FTransform Pose;
    Pose.Blend(Rest, Back.GetRelativeTransform(Hand), SampleCurve(TEXT("WeaponCarryWeight")));
    Mesh->SetRelativeTransform(Pose);
    ResolveClearance(Grip, Pose, DeltaSeconds);
}
