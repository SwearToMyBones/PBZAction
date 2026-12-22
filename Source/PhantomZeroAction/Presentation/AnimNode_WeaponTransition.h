#pragma once

#include "Animation/AnimNodeBase.h"
#include "AnimNode_WeaponTransition.generated.h"

/** Only overlays baked arm tracks. Locomotion, traversal, root motion and curves remain on Source. */
USTRUCT(BlueprintInternalUseOnly)
struct PHANTOMZEROACTION_API FAnimNode_WeaponTransition : public FAnimNode_Base
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Links)
    FPoseLink Source;

    /** Overlap between two different arm poses, including combat interruptions. */
    UPROPERTY(EditAnywhere, Category=Blend, meta=(ClampMin="0", Units="s"))
    float HandoverBlendTime = .14f;

    virtual bool HasPreUpdate() const override { return true; }
    virtual void PreUpdate(const UAnimInstance* Instance) override;
    virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override;
    virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override;
    virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override;
    virtual void Evaluate_AnyThread(FPoseContext& Output) override;

private:
    UPROPERTY(Transient)
    TObjectPtr<class UAnimSequence> Clip;
    float Seconds = 0, Alpha = 0;
    bool bDual = false;
    struct FArmBlend
    {
        TArray<FCompactPoseBoneIndex> Bones;
        TArray<FTransform> Last, Outgoing;
        void Apply(FCompactPose& Result, const FCompactPose* Layer, float Weight, float Crossfade);
    };
    FArmBlend Right, Left;
    float HandoverAge = 0.f;
};
