#include "WeaponAnimationTools.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Combo/CombatWeaponDefinition.h"
#include "Curves/RichCurve.h"
#include "TwoBoneIK.h"

namespace
{
constexpr int Rate = 60;

struct FArmChain
{
    int32 Shoulder, Elbow, Wrist;
    double Sign;
    FTransform Target;
};

double Ease(double X)
{
    X = FMath::Clamp(X, 0., 1.);
    return X * X * (3. - 2. * X);
}

// Two Bone IK is solved in the authoring pass only. Preserve Manny's limb lengths
// and work in the carry socket frame, so turning the torso also turns the reach.
void BakeArm(const FArmChain& Arm, const FReferenceSkeleton& Ref, const TArray<FTransform>& Component,
             const FTransform& Spine, double Reach, TArray<FTransform>& Pose)
{
    FTransform Upper = Component[Arm.Shoulder];
    FTransform Lower = Component[Arm.Elbow];
    FTransform Hand = Component[Arm.Wrist];
    const FTransform Destination = Arm.Target * Spine;
    const FVector Outside = Spine.GetUnitAxis(EAxis::Z) * Arm.Sign;
    const FVector Front = Spine.GetUnitAxis(EAxis::Y);
    const FVector Up = Spine.GetUnitAxis(EAxis::X);
    const double Swing = 4. * Reach * (1. - Reach);
    const FVector Grip = FMath::Lerp(Hand.GetLocation(), Destination.GetLocation(), Reach)
        + (Outside * 18. + Front * 19. + Up * 4.) * Swing;
    const FVector Pole = FMath::Lerp(Lower.GetLocation(), Upper.GetLocation() +
        Outside * 45. + Front * 25. + Up * 34., Ease(Reach * 1.6));
    AnimationCore::SolveTwoBoneIK(Upper, Lower, Hand, Pole, Grip, false, 1., 1.);
    Hand.SetRotation(FQuat::Slerp(Component[Arm.Wrist].GetRotation(),
        Destination.GetRotation(), Reach).GetNormalized());
    Pose[Arm.Shoulder] = Upper.GetRelativeTransform(Component[Ref.GetParentIndex(Arm.Shoulder)]);
    Pose[Arm.Elbow] = Lower.GetRelativeTransform(Upper);
    Pose[Arm.Wrist] = Hand.GetRelativeTransform(Lower);
}

void SetCurve(IAnimationDataController& Controller, FName Name, const TArray<FRichCurveKey>& Keys)
{
    const FAnimationCurveIdentifier Id(Name, ERawCurveTrackTypes::RCT_Float);
    Controller.AddCurve(Id, AACF_Editable, false);
    Controller.SetCurveKeys(Id, Keys, false);
}
}

bool UWeaponAnimationTools::BakeTransfer(UAnimSequence* Source, UAnimSequence* Target,
                                        UCombatWeaponDefinition* Weapon, bool bStow)
{
    if (!Source || !Target || Source == Target || !Weapon || !Source->GetSkeleton() ||
        Source->GetSkeleton() != Target->GetSkeleton() || !Source->GetDataModel()) return false;

    const auto& Ref = Source->GetSkeleton()->GetReferenceSkeleton();
    const auto* Model = Source->GetDataModel();
    const int32 Socket = Ref.FindBoneIndex(Weapon->CarrySocket);
    if (Socket == INDEX_NONE || Model->GetNumberOfKeys() < 2) return false;

    TArray<FArmChain> Arms;
    auto AddArm = [&](bool bLeft, const FTransform& Idle, const FTransform& Carry)
    {
        const int32 U = Ref.FindBoneIndex(bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r"));
        const int32 L = Ref.FindBoneIndex(bLeft ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
        const int32 H = Ref.FindBoneIndex(bLeft ? TEXT("hand_l") : TEXT("hand_r"));
        if (U < 0 || L < 0 || H < 0 || Ref.GetParentIndex(H) != L || Ref.GetParentIndex(L) != U) return false;
        Arms.Add({U, L, H, bLeft ? -1. : 1., Idle.Inverse() * Carry});
        return true;
    };
    if (!AddArm(false, FTransform(Weapon->RightIdleGripRotation, Weapon->RightIdleGripLocation),
                Weapon->RightCarryTransform)) return false;
    if (Weapon->LeftHandMesh && !AddArm(true, FTransform(Weapon->LeftIdleGripRotation, Weapon->LeftIdleGripLocation),
                Weapon->LeftCarryTransform)) return false;

    // Retargeted recovery pose supplies shoulder, wrist and finger orientations.
    TArray<FTransform> Base = Ref.GetRawRefBonePose(), Component;
    for (int32 I = 0; I < Base.Num(); ++I)
    {
        const FName Name = Ref.GetBoneName(I);
        if (I && Model->IsValidBoneTrackName(Name))
            Base[I] = Model->GetBoneTrackTransform(Name, FFrameNumber(Model->GetNumberOfKeys()-1));
        Component.Add(I ? Base[I] * Component[Ref.GetParentIndex(I)] : Base[I]);
    }

    const int32 Last = bStow ? 27 : 30;
    const int32 Contact = bStow ? 14 : 6;
    TArray<TArray<FTransform>> Samples;
    TArray<FRichCurveKey> ArmWeight, CarryWeight, OnBack;
    for (int32 Frame = 0; Frame <= Last; ++Frame)
    {
        TArray<FTransform>& Pose = Samples.Add_GetRef(Base);
        const float Time = float(Frame) / Rate;
        const double Rise = double(Frame) / Contact;
        const double Fall = double(Frame - Contact) / (Last - Contact);
        const double Reach = Frame <= Contact ? Ease(Rise) : 1. - Ease(Fall);
        for (const auto& Arm : Arms)
            BakeArm(Arm, Ref, Component, Component[Socket], Reach, Pose);
        const double Weight = Ease(double(Frame) / (bStow ? 9 : 6)) * Ease(double(Last-Frame) / (bStow ? 13 : 11));
        ArmWeight.Emplace(Time, float(Weight));
        CarryWeight.Emplace(Time, float(bStow ? Ease(Rise) : 1. - Ease(Fall * 1.6)));
        OnBack.Emplace(Time, float(bStow ? Frame >= Contact : Frame < Contact));
    }

    auto& Controller = Target->GetController();
    Controller.OpenBracket(NSLOCTEXT("WeaponLayer","Bake","Bake Manny arm transfer"), false);
    Controller.ResetModel(false);
    Controller.SetFrameRate(FFrameRate(Rate, 1), false);
    Controller.SetNumberOfFrames(FFrameNumber(Last), false);
    bool bOK = true;
    for (int32 I = 0; I < Base.Num(); ++I)
    {
        const FName Name = Ref.GetBoneName(I);
        TArray<FVector3f> Positions, Scales;
        TArray<FQuat4f> Rotations;
        for (const auto& Frame : Samples)
        {
            Positions.Emplace(Frame[I].GetTranslation());
            Rotations.Emplace(Frame[I].GetRotation().GetNormalized());
            Scales.Emplace(Frame[I].GetScale3D());
        }
        Controller.AddBoneCurve(Name, false);
        bOK &= Controller.SetBoneTrackKeys(Name, Positions, Rotations, Scales, false);
    }
    SetCurve(Controller, TEXT("WeaponArmWeight"), ArmWeight);
    SetCurve(Controller, TEXT("WeaponCarryWeight"), CarryWeight);
    SetCurve(Controller, TEXT("WeaponOnBack"), OnBack);
    Controller.NotifyPopulated();
    Controller.CloseBracket(false);
    Target->MarkPackageDirty();
    return bOK;
}
