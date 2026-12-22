#pragma once

#include "Components/ActorComponent.h"
#include "WeaponPresentationComponent.generated.h"

class UCombatWeaponDefinition;
class UStaticMeshComponent;
class USkeletalMeshComponent;
class UAnimSequence;

struct FWeaponArmPose
{
    UAnimSequence* Clip = nullptr;
    float Seconds = 0;
    float Weight = 0;
    bool bDual = false;
};

/** 武器左右手挂点、待机握姿和动画曲线。只消费已经装备的武器。 */
UCLASS()
class PHANTOMZEROACTION_API UWeaponPresentationComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UWeaponPresentationComponent();
    FWeaponArmPose SampleArmPose(float DeltaSeconds);
    bool IsTransferring() const { return Transition != nullptr; }
    bool IsOnBack() const { return bCarried; }
    void ApplyWeapon(UCombatWeaponDefinition& Definition, USkeletalMeshComponent& Body,
                     UStaticMeshComponent& Right, UStaticMeshComponent& Left);

private:
    virtual void TickComponent(float DeltaTime, ELevelTick TickType,
                               FActorComponentTickFunction* ThisTickFunction) override;
    TWeakObjectPtr<USkeletalMeshComponent> BodyMesh;
    TWeakObjectPtr<class UAbilitySystemComponent> AbilitySystem;
    TWeakObjectPtr<UCombatWeaponDefinition> EquippedWeapon;
    UPROPERTY(Transient)
    TObjectPtr<UAnimSequence> Transition;

    UPROPERTY(Transient)
    TObjectPtr<UCombatWeaponDefinition> PendingWeapon;

    float TransitionTime = 0.f;
    float RegripContact = 0.f;
    bool bStowing = false;
    bool bCarried = false;
    bool WantsCarry() const;
    void InstallWeapon(UCombatWeaponDefinition& Definition, USkeletalMeshComponent& Body,
                       UStaticMeshComponent& Right, UStaticMeshComponent& Left);
    void BeginTransfer(bool bToBack);
    void CommitSwap();
    struct FGrip;
    void UpdateTransferGrip(FGrip& Grip, const FTransform& CarryPose, float DeltaSeconds);
    float SampleCurve(FName Curve) const;
    bool bAwaitingNewStrike = true;
    void SetCarried(bool bCarry);

    // 两只手分别缓存最近一次有效的锚点旋转。换武器时整组重置。
    struct FGrip
    {
        TWeakObjectPtr<UStaticMeshComponent> Mesh;
        FName DefaultBone;
        FVector IdlePosition = FVector::ZeroVector;
        FQuat IdleRotation = FQuat::Identity;
        FQuat Right = FQuat::Identity;
        FQuat Left = FQuat::Identity;
        FQuat ClearanceRotation = FQuat::Identity;
        FQuat Pelvis = FQuat::Identity;
    };

    UPROPERTY(EditDefaultsOnly, Category="Weapon|Grip", meta=(ClampMin="0", Units="cm"))
    float MaxHandBlendDistance = 30.f;

    /** 仅在地面非攻击状态下修正刀尖高度。以厘米为单位，0 表示不限制。 */
    UPROPERTY(EditDefaultsOnly, Category="Weapon|Grip", meta=(ClampMin="0", Units="cm"))
    float IdleFloorClearance = 5.f;

    /** 地形动作期间刀身轴线与场景的安全距离。设为零关闭。 */
    UPROPERTY(EditDefaultsOnly, Category="Weapon|Traversal", meta=(ClampMin="0", Units="cm"))
    float TraversalClearance = 5.f;

    UPROPERTY(EditDefaultsOnly, Category="Weapon|Traversal", meta=(ClampMin="0", Units="s"))
    float ClearanceReleaseTime = .10f;

    void ResolveClearance(FGrip& Grip, const FTransform& Pose, float DeltaTime);
    FGrip MainGrip;
    FGrip OffGrip;
    void UpdateGrip(FGrip& Grip, bool bInCombat);
    FQuat GroundedIdleRotation(const FGrip& Grip, const UStaticMeshComponent& Weapon) const;
};
