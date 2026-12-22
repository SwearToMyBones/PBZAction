#include "Presentation/WeaponPresentationComponent.h"
#include "Animation/AnimInstance.h"
#include "Abilities/TraversalTags.h"
#include "AbilitySystemComponent.h"
#include "CombatTags.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Combo/CombatWeaponDefinition.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

namespace
{
// 曲线命名约定与烘焙工具一致。每套名称只解析一次，避免逐帧拼字符串。
struct FAnchorCurves
{
    FName Weight, TX, TY, TZ, QX, QY, QZ, QW;

    FAnchorCurves(const FString& Prefix, const FString& Anchor)
        : Weight(*(Prefix + TEXT("_W") + Anchor)),
          TX(*(Prefix + Anchor + TEXT("_TX"))), TY(*(Prefix + Anchor + TEXT("_TY"))),
          TZ(*(Prefix + Anchor + TEXT("_TZ"))), QX(*(Prefix + Anchor + TEXT("_QX"))),
          QY(*(Prefix + Anchor + TEXT("_QY"))), QZ(*(Prefix + Anchor + TEXT("_QZ"))),
          QW(*(Prefix + Anchor + TEXT("_QW"))) {}

    bool Sample(const UAnimInstance& Anim, float W, FQuat& LastRotation, FTransform& Out) const
    {
        if (W <= 0.005f)
            return false;
        // 动画混合会缩放位移和四元数分量。位置除以权重，旋转归一化。
        const FVector Position(Anim.GetCurveValue(TX), Anim.GetCurveValue(TY), Anim.GetCurveValue(TZ));
        const FQuat Rotation(Anim.GetCurveValue(QX), Anim.GetCurveValue(QY),
                             Anim.GetCurveValue(QZ), Anim.GetCurveValue(QW));
        if (Rotation.SizeSquared() > 1e-6)
            LastRotation = Rotation.GetNormalized();
        Out = FTransform(LastRotation, Position / W);
        return true;
    }
};

struct FGripCurves
{
    FAnchorCurves Right, Left, Pelvis;
    explicit FGripCurves(const FString& Prefix)
        : Right(Prefix, TEXT("R")), Left(Prefix, TEXT("L")), Pelvis(Prefix, TEXT("P")) {}
};
}

UWeaponPresentationComponent::UWeaponPresentationComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    // 贴地翻滚时骨骼在物理后仍可能更新，挂点校正必须使用最终姿势。
    PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UWeaponPresentationComponent::InstallWeapon(UCombatWeaponDefinition& Definition, USkeletalMeshComponent& Body,
                                               UStaticMeshComponent& Right, UStaticMeshComponent& Left)
{
    if (EquippedWeapon.Get() == &Definition && BodyMesh.Get() == &Body &&
        MainGrip.Mesh.Get() == &Right && OffGrip.Mesh.Get() == &Left)
        return;
    if (BodyMesh.IsValid() && BodyMesh.Get() != &Body)
        RemoveTickPrerequisiteComponent(BodyMesh.Get());
    BodyMesh = &Body;
    AddTickPrerequisiteComponent(&Body);
    AbilitySystem = GetOwner()->FindComponentByClass<UAbilitySystemComponent>();
    EquippedWeapon = &Definition;
    bCarried = false;
    // 旧武器取消后的混出曲线仍会保留数帧，不能拿它驱动新武器。
    bAwaitingNewStrike = true;
    auto ApplyGrip = [&Body](FGrip& Grip, UStaticMeshComponent& Mesh, UStaticMesh* Model, FName Bone,
                             const FVector& Position, const FRotator& Rotation)
    {
        Grip = FGrip{};
        Grip.Mesh = &Mesh;
        Grip.DefaultBone = Bone;
        Grip.IdlePosition = Position;
        Grip.IdleRotation = Rotation.Quaternion().GetNormalized();
        (Bone == TEXT("hand_r") ? Grip.Right : Grip.Left) = Grip.IdleRotation;

        Mesh.SetStaticMesh(Model);
        Mesh.SetVisibility(Model != nullptr, true);
        Mesh.AttachToComponent(&Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Bone);
        Mesh.SetRelativeLocationAndRotation(Position, Grip.IdleRotation);
    };
    ApplyGrip(MainGrip, Right, Definition.RightHandMesh, TEXT("hand_r"),
              Definition.RightIdleGripLocation, Definition.RightIdleGripRotation);
    ApplyGrip(OffGrip, Left, Definition.LeftHandMesh, TEXT("hand_l"),
              Definition.LeftIdleGripLocation, Definition.LeftIdleGripRotation);
    SetComponentTickEnabled(true);
}

void UWeaponPresentationComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                                 FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    auto* ASC = AbilitySystem.Get();
    if (!ASC || !EquippedWeapon.IsValid() || !BodyMesh.IsValid())
        return;

    // 先读本帧最终的能力状态，避免激活失败或同帧取消时短暂改变挂点。
    const bool bTraversing = ASC->HasMatchingGameplayTag(TraversalTags::Active);
    const bool bInCombat = ASC->HasMatchingGameplayTag(PBZCombatTags::State_Active);
    // Enhanced Input may activate combat after the graph has sampled this frame.
    // Reconcile immediately before applying mesh transforms, without advancing the clock.
    if (bInCombat && (Transition || PendingWeapon || bCarried))
        SampleArmPose(0.f);
    const auto* Weapon = EquippedWeapon.Get();
    if (!bInCombat && !Transition && WantsCarry() != bCarried)
        BeginTransfer(WantsCarry());
    if (Transition)
    {
        UpdateTransferGrip(MainGrip, Weapon->RightCarryTransform, DeltaTime);
        UpdateTransferGrip(OffGrip, Weapon->LeftCarryTransform, DeltaTime);
        return;
    }
    if (bCarried)
    {
        ResolveClearance(MainGrip, Weapon->RightCarryTransform, DeltaTime);
        ResolveClearance(OffGrip, Weapon->LeftCarryTransform, DeltaTime);
        return;
    }

    if (bInCombat)
        bAwaitingNewStrike = false;
    UpdateGrip(MainGrip, bInCombat);
    UpdateGrip(OffGrip, bInCombat);
    // 桩上仍需手持武器。离开地形后由地面握姿或招式曲线接管。
    for (FGrip* Grip : {&MainGrip, &OffGrip})
    {
        if (bTraversing && !bInCombat && Grip->Mesh.IsValid())
            ResolveClearance(*Grip, Grip->Mesh->GetRelativeTransform(), DeltaTime);
        else
            Grip->ClearanceRotation = FQuat::Identity;
    }
}

void UWeaponPresentationComponent::SetCarried(bool bCarry)
{
    USkeletalMeshComponent* Body = BodyMesh.Get();
    const auto* Weapon = EquippedWeapon.Get();
    if (bCarry && !Body->DoesSocketExist(Weapon->CarrySocket))
        return;

    auto Attach = [&](FGrip& Grip, const FTransform& CarryTransform)
    {
        auto* Mesh = Grip.Mesh.Get();
        if (!Mesh || !Mesh->GetStaticMesh())
            return;
        Grip.ClearanceRotation = FQuat::Identity;
        Mesh->AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale,
                                bCarry ? Weapon->CarrySocket : Grip.DefaultBone);
        Mesh->SetRelativeTransform(bCarry ? CarryTransform : FTransform(Grip.IdleRotation, Grip.IdlePosition));
    };
    Attach(MainGrip, Weapon->RightCarryTransform);
    Attach(OffGrip, Weapon->LeftCarryTransform);
    bCarried = bCarry;
    bAwaitingNewStrike = true;
}

FQuat UWeaponPresentationComponent::GroundedIdleRotation(const FGrip& Grip, const UStaticMeshComponent& Weapon) const
{
    const auto* Character = GetOwner<ACharacter>();
    const auto* Move = Character ? Character->GetCharacterMovement() : nullptr;
    if (IdleFloorClearance <= 0 || !Move || !Move->IsMovingOnGround() || !Move->CurrentFloor.IsWalkableFloor())
        return Grip.IdleRotation;

    // 沿刀身局部 +Z 估计刀尖。使用 CharacterMovement 已有的地面结果，不额外做碰撞查询。
    const double Length = Weapon.GetStaticMesh()->GetBoundingBox().Max.Z * Weapon.GetComponentScale().Z;
    if (Length <= UE_SMALL_NUMBER)
        return Grip.IdleRotation;
    const FTransform Hand = BodyMesh->GetSocketTransform(Grip.DefaultBone);
    const auto& Floor = Move->CurrentFloor.HitResult;
    const FVector Normal = Floor.ImpactNormal;
    const FVector Pivot = Hand.TransformPosition(Grip.IdlePosition);
    const FVector Axis = Hand.TransformVectorNoScale(Grip.IdleRotation.GetAxisZ());
    const double Height = FVector::DotProduct(Pivot - Floor.ImpactPoint, Normal);
    const double MinDot = FMath::Clamp((IdleFloorClearance - Height) / Length, -1.0, 1.0);
    if (FVector::DotProduct(Axis, Normal) >= MinDot)
        return Grip.IdleRotation;

    // 保留刀柄位置和沿地面的指向，仅抬高刀尖所需的最小角度。
    FVector Tangent = FVector::VectorPlaneProject(Axis, Normal);
    if (!Tangent.Normalize())
        Tangent = FVector::VectorPlaneProject(Character->GetActorForwardVector(), Normal).GetSafeNormal();
    const FVector Desired = Normal * MinDot + Tangent * FMath::Sqrt(1.0 - MinDot * MinDot);
    const FQuat Correction = FQuat::FindBetweenNormals(Axis, Desired);
    return (Hand.GetRotation().Inverse() * Correction * Hand.GetRotation() * Grip.IdleRotation).GetNormalized();
}

void UWeaponPresentationComponent::UpdateGrip(FGrip& Grip, bool bInCombat)
{
    auto* TargetMesh = Grip.Mesh.Get();
    auto* SkelMesh = BodyMesh.Get();
    if (!TargetMesh || !SkelMesh || !TargetMesh->GetStaticMesh())
        return;

    static const FGripCurves MainCurves(TEXT("Weapon"));
    static const FGripCurves OffCurves(TEXT("Weapon2"));
    const FName DefaultBone = Grip.DefaultBone;
    const auto& Curves = DefaultBone == TEXT("hand_l") ? OffCurves : MainCurves;
    const FVector& IdlePos = Grip.IdlePosition;
    const FQuat IdleQuat = bInCombat ? Grip.IdleRotation : GroundedIdleRotation(Grip, *TargetMesh);
    const auto* AnimInst = bAwaitingNewStrike ? nullptr : SkelMesh->GetAnimInstance();
    auto Weight = [AnimInst](const FAnchorCurves& Anchor)
    {
        return AnimInst ? FMath::Max(0.f, AnimInst->GetCurveValue(Anchor.Weight)) : 0.f;
    };
    const float WR = Weight(Curves.Right);
    const float WL = Weight(Curves.Left);
    const float WP = Weight(Curves.Pelvis);
    const float WSum = WR + WL + WP;

    auto EnsureAttachedTo = [&](FName BoneName)
    {
        if (TargetMesh->GetAttachSocketName() != BoneName)
        {
            TargetMesh->AttachToComponent(SkelMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, BoneName);
        }
    };

    if (!AnimInst || WSum <= 0.01f)
    {
        EnsureAttachedTo(DefaultBone);
        if (DefaultBone == TEXT("hand_l"))
        {
            Grip.Left = IdleQuat;
        }
        else
        {
            Grip.Right = IdleQuat;
        }
        TargetMesh->SetRelativeLocationAndRotation(IdlePos, IdleQuat);
        return;
    }

    FTransform LocalR, LocalL, LocalP;
    const bool bHasR = Curves.Right.Sample(*AnimInst, WR, Grip.Right, LocalR);
    const bool bHasL = Curves.Left.Sample(*AnimInst, WL, Grip.Left, LocalL);
    const bool bHasP = Curves.Pelvis.Sample(*AnimInst, WP, Grip.Pelvis, LocalP);

    const float WIdle = FMath::Max(0.0f, 1.0f - WSum);
    const float WDefR = WR + (DefaultBone == TEXT("hand_r") ? WIdle : 0.0f);
    const float WDefL = WL + (DefaultBone == TEXT("hand_l") ? WIdle : 0.0f);

    FName TargetBone = DefaultBone;
    if (bHasL && WDefL >= WDefR && WDefL >= WP)
    {
        TargetBone = TEXT("hand_l");
    }
    else if (bHasR && WDefR >= WDefL && WDefR >= WP)
    {
        TargetBone = TEXT("hand_r");
    }
    else if (bHasP && WP > WDefR && WP > WDefL)
    {
        TargetBone = TEXT("pelvis");
    }
    EnsureAttachedTo(TargetBone);

    // 快速路径：单一锚点主导
    if (TargetBone == TEXT("hand_r") && !bHasL && !bHasP && DefaultBone == TEXT("hand_r"))
    {
        const float Alpha = FMath::Clamp(WR / FMath::Max(WR + WIdle, 0.001f), 0.0f, 1.0f);
        TargetMesh->SetRelativeLocationAndRotation(
            FMath::Lerp(IdlePos, LocalR.GetLocation(), Alpha),
            FQuat::Slerp(IdleQuat, LocalR.GetRotation(), Alpha).GetNormalized());
        return;
    }
    if (TargetBone == TEXT("hand_l") && !bHasR && !bHasP)
    {
        if (DefaultBone == TEXT("hand_l"))
        {
            const float Alpha = FMath::Clamp(WL / FMath::Max(WL + WIdle, 0.001f), 0.0f, 1.0f);
            TargetMesh->SetRelativeLocationAndRotation(
                FMath::Lerp(IdlePos, LocalL.GetLocation(), Alpha),
                FQuat::Slerp(IdleQuat, LocalL.GetRotation(), Alpha).GetNormalized());
            return;
        }
        if (WIdle <= 0.005f)
        {
            TargetMesh->SetRelativeLocationAndRotation(LocalL.GetLocation(), LocalL.GetRotation());
            return;
        }
    }
    if (TargetBone == TEXT("pelvis") && !bHasR && !bHasL && WIdle <= 0.005f)
    {
        TargetMesh->SetRelativeLocationAndRotation(LocalP.GetLocation(), LocalP.GetRotation());
        return;
    }

    // 多锚点组件空间平滑混合
    const FTransform HRComp = SkelMesh->GetSocketTransform(TEXT("hand_r"), RTS_Component);
    const FTransform HLComp = SkelMesh->GetSocketTransform(TEXT("hand_l"), RTS_Component);
    const FTransform PelComp = SkelMesh->GetSocketTransform(TEXT("pelvis"), RTS_Component);

    // 防穿胸/防飞剑保护：当跨手打断切换（例如左手持刀招式被右手闪避打断）且双手间距超过阈值时，
    // 使用主导手的局部握姿，避免武器在两手之间插值穿过胸膛。
    const float HandSepCm = FVector::Dist(HRComp.GetLocation(), HLComp.GetLocation());
    if (!bHasP && HandSepCm > MaxHandBlendDistance && (TargetBone == TEXT("hand_r") || TargetBone == TEXT("hand_l")))
    {
        if (TargetBone == TEXT("hand_l") && bHasL)
        {
            TargetMesh->SetRelativeLocationAndRotation(LocalL.GetLocation(), LocalL.GetRotation());
            return;
        }
        if (TargetBone == TEXT("hand_r") && bHasR)
        {
            const float Alpha = (DefaultBone == TEXT("hand_r"))
                ? FMath::Clamp(WR / FMath::Max(WR + WIdle, 0.001f), 0.0f, 1.0f)
                : 1.0f;
            TargetMesh->SetRelativeLocationAndRotation(
                FMath::Lerp(IdlePos, LocalR.GetLocation(), Alpha),
                FQuat::Slerp(IdleQuat, LocalR.GetRotation(), Alpha).GetNormalized());
            return;
        }
    }

    FVector AccPos = FVector::ZeroVector;
    FQuat AccQuat(0.0, 0.0, 0.0, 0.0);
    FQuat RefQuat = FQuat::Identity;
    bool bHasRef = false;
    float TotalW = 0.0f;

    auto Accumulate = [&](const FTransform& BoneComp, const FTransform& LocalXf, float W)
    {
        if (W <= 0.001f)
        {
            return;
        }
        const FTransform CompXf = LocalXf * BoneComp;
        AccPos += CompXf.GetLocation() * W;
        FQuat Q = CompXf.GetRotation();
        if (!bHasRef)
        {
            RefQuat = Q;
            bHasRef = true;
        }
        else if ((Q | RefQuat) < 0.0)
        {
            Q = -Q;
        }
        AccQuat.X += Q.X * W;
        AccQuat.Y += Q.Y * W;
        AccQuat.Z += Q.Z * W;
        AccQuat.W += Q.W * W;
        TotalW += W;
    };

    if (WIdle > 0.001f) Accumulate(DefaultBone == TEXT("hand_l") ? HLComp : HRComp, FTransform(IdleQuat, IdlePos), WIdle);
    if (bHasR)          Accumulate(HRComp, LocalR, WR);
    if (bHasL)          Accumulate(HLComp, LocalL, WL);
    if (bHasP)          Accumulate(PelComp, LocalP, WP);

    if (TotalW > 0.001f)
    {
        const FVector BlendedCompPos = AccPos / TotalW;
        const FQuat BlendedCompQuat = AccQuat.SizeSquared() > 1e-6 ? AccQuat.GetNormalized() : RefQuat;
        const FTransform BlendedComp(BlendedCompQuat, BlendedCompPos, FVector::OneVector);
        const FTransform& ParentComp = (TargetBone == TEXT("hand_l")) ? HLComp : ((TargetBone == TEXT("pelvis")) ? PelComp : HRComp);
        const FTransform RelToParent = BlendedComp.GetRelativeTransform(ParentComp);
        TargetMesh->SetRelativeLocationAndRotation(RelToParent.GetLocation(), RelToParent.GetRotation());
    }
}
