#include "Presentation/AnimNode_WeaponTransition.h"
#include "Presentation/WeaponPresentationComponent.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"

void FAnimNode_WeaponTransition::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
    Source.Initialize(Context);
    Clip = nullptr;
    Alpha = 0.f;
    HandoverAge = HandoverBlendTime;
}

void FAnimNode_WeaponTransition::CacheBones_AnyThread(const FAnimationCacheBonesContext& Context)
{
    Source.CacheBones(Context);
    const FBoneContainer& Bones = Context.AnimInstanceProxy->GetRequiredBones();
    auto Collect = [&](FName Clavicle, TArray<FCompactPoseBoneIndex>& Indices)
    {
        Indices.Reset();
        FBoneReference Root(Clavicle);
        Root.Initialize(Bones);
        if (!Root.IsValidToEvaluate(Bones)) return;
        const auto Start = Root.GetCompactPoseIndex(Bones);
        for (int32 I = 0; I < Bones.GetCompactPoseNumBones(); ++I)
        {
            FCompactPoseBoneIndex Index(I);
            if (Index == Start || Bones.BoneIsChildOf(Index, Start))
                Indices.Add(Index);
        }
    };
    Right = {};
    Left = {};
    Collect(TEXT("clavicle_r"), Right.Bones);
    Collect(TEXT("clavicle_l"), Left.Bones);
}

void FAnimNode_WeaponTransition::PreUpdate(const UAnimInstance* Instance)
{
    AActor* Owner = Instance->GetOwningActor();
    auto* Component = Owner ? Owner->FindComponentByClass<UWeaponPresentationComponent>() : nullptr;
    const auto State = Component ? Component->SampleArmPose(Instance->GetDeltaSeconds()) : FWeaponArmPose{};
    // Freeze the actual outgoing arm pose only on interruption, including the
    // moment a different weapon takes over. Never freeze the body or root motion.
    if (Clip != State.Clip && (FAnimWeight::IsRelevant(Alpha) || HandoverAge < HandoverBlendTime))
    {
        Right.Outgoing = Right.Last;
        Left.Outgoing = Left.Last;
        HandoverAge = 0.f;
    }
    Clip = State.Clip;
    Alpha = State.Weight;
    Seconds = State.Seconds;
    bDual = State.bDual;
}

void FAnimNode_WeaponTransition::Update_AnyThread(const FAnimationUpdateContext& Context)
{
    Source.Update(Context);
    HandoverAge = FMath::Min(HandoverAge + Context.GetDeltaTime(), HandoverBlendTime);
}

void FAnimNode_WeaponTransition::FArmBlend::Apply(FCompactPose& Result, const FCompactPose* Layer,
                                                  float Weight, float Crossfade)
{
    Last.SetNumUninitialized(Bones.Num());
    const bool bBlendOut = Outgoing.Num() == Bones.Num() && Crossfade < 1.f;
    for (int32 I = 0; I < Bones.Num(); ++I)
    {
        const auto Index = Bones[I];
        FTransform& Transform = Result[Index];
        if (Layer) Transform.BlendWith((*Layer)[Index], Weight);
        if (bBlendOut) Transform.BlendWith(Outgoing[I], 1.f - Crossfade);
        Last[I] = Transform;
    }
}

void FAnimNode_WeaponTransition::Evaluate_AnyThread(FPoseContext& Output)
{
    Source.Evaluate(Output);
    const bool bSample = Clip && FAnimWeight::IsRelevant(Alpha);
    if (!bSample && HandoverAge >= HandoverBlendTime) return;
    const float Blend = HandoverBlendTime > 0.f ? FMath::SmoothStep(0.f, HandoverBlendTime, HandoverAge) : 1.f;
    FPoseContext Layer(Output);
    if (bSample)
    {
        FAnimationPoseData Data(Layer);
        Clip->GetAnimationPose(Data, FAnimExtractContext(double(Seconds)));
    }
    Right.Apply(Output.Pose, bSample ? &Layer.Pose : nullptr, Alpha, Blend);
    Left.Apply(Output.Pose, bSample && bDual ? &Layer.Pose : nullptr, Alpha, Blend);
}
