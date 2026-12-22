#include "Presentation/WeaponPresentationComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

void UWeaponPresentationComponent::ResolveClearance(FGrip& Grip, const FTransform& Pose, float DeltaTime)
{
    auto* Mesh = Grip.Mesh.Get();
    if (!Mesh || !Mesh->GetStaticMesh() || TraversalClearance <= 0.f)
        return;

    // 背负时绕背带与刀身的交点旋转，手持时固定握把。轴向约定与待机握姿一致。
    const FTransform Socket = BodyMesh->GetSocketTransform(Mesh->GetAttachSocketName());
    const FTransform Rest = Pose * Socket;
    const FVector Axis = Rest.GetRotation().GetAxisZ();
    const FBox Bounds = Mesh->GetStaticMesh()->GetBoundingBox();
    const double Min = Bounds.Min.Z * Rest.GetScale3D().Z;
    const double Max = Bounds.Max.Z * Rest.GetScale3D().Z;
    const double Anchor = bCarried ? FMath::Clamp(
        FVector::DotProduct(Socket.GetLocation()-Rest.GetLocation(), Axis), Min, Max) : 0.;
    const FVector RestPivot = Rest.GetLocation() + Axis * Anchor;
    FVector Pivot = RestPivot;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(WeaponTraversal), false, GetOwner());
    const auto Shape = FCollisionShape::MakeSphere(TraversalClearance);
    auto Sweep = [&](FHitResult& Hit, FVector From, FVector To)
    {
        return GetWorld()->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_WorldStatic, Shape, Query);
    };

    FHitResult Hit;
    constexpr double Separation = .5;
    if (bCarried && Sweep(Hit, GetOwner()->GetActorLocation(), Pivot))
        Pivot = Hit.Location + Hit.Normal * (Hit.PenetrationDepth + Separation);

    // 只平滑解除约束的过程。向墙内运动时当帧限位，避免插值期间仍然穿过表面。
    const double Release = ClearanceReleaseTime > 0 ? 1. - FMath::Exp(-DeltaTime / ClearanceReleaseTime) : 1.;
    const FQuat Offset = FQuat::Slerp(Grip.ClearanceRotation, FQuat::Identity, Release);
    const FQuat Base = Socket.GetRotation();
    FVector Direction = Base.RotateVector(Offset.RotateVector(Base.UnrotateVector(Axis)));
    for (int Pass = 0; Pass < 5; ++Pass)
    {
        bool bChanged = false;
        for (const double End : {Max - Anchor, Min - Anchor})
        {
            if (FMath::IsNearlyZero(End) || !Sweep(Hit, Pivot, Pivot + Direction * End))
                continue;
            // 在坡脚、平台边缘，球心到棱边的法向可能与三角形法向不同。
            // 用球心的切平面限制刀身。若起点处球体已相交，改查轴线以免遮住远端碰撞。
            double Margin = Separation;
            if (Hit.bStartPenetrating)
            {
                if (!GetWorld()->LineTraceSingleByChannel(Hit, Pivot, Pivot + Direction * End, ECC_WorldStatic, Query))
                    continue;
                Margin += TraversalClearance;
            }
            const FVector Normal = Hit.Normal;
            const double Limit = FMath::Clamp((Margin -
                FVector::DotProduct(Pivot - Hit.Location, Normal)) / End, -1., 1.);
            const double Dot = FVector::DotProduct(Direction, Normal);
            if ((Dot - Limit) * End >= 0.) continue;

            FVector Along = FVector::VectorPlaneProject(Direction, Normal);
            if (!Along.Normalize())
            {
                FVector Other;
                Normal.FindBestAxisVectors(Along, Other);
            }
            Direction = Normal * Limit + Along * FMath::Sqrt(1. - Limit * Limit);
            bChanged = true;
        }
        if (!bChanged) break;
    }
    // 坡脚两端同时受限时，单靠旋转无法离开两个平面。背带可以小幅平移，手握点不可移动。
    if (bCarried)
    {
        for (int Pass = 0; Pass < 3; ++Pass)
        {
            const FVector A = Pivot + Direction * (Min - Anchor);
            const FVector B = Pivot + Direction * (Max - Anchor);
            if (!GetWorld()->LineTraceSingleByChannel(Hit, A, B, ECC_WorldStatic, Query))
                break;
            if (Hit.bStartPenetrating &&
                !GetWorld()->LineTraceSingleByChannel(Hit, B, A, ECC_WorldStatic, Query))
                break;
            const double Dist = FMath::Min((A - Hit.Location) | Hit.Normal, (B - Hit.Location) | Hit.Normal);
            Pivot = RestPivot + (Pivot - RestPivot + Hit.Normal * (TraversalClearance - Dist))
                .GetClampedToMaxSize(FVector::Distance(RestPivot, Socket.GetLocation()));
        }
    }
    const FQuat Correction = FQuat::FindBetweenNormals(Axis, Direction);
    Grip.ClearanceRotation = (Base.Inverse() * Correction * Base).GetNormalized();
    Mesh->SetRelativeLocationAndRotation(Socket.InverseTransformPosition(Pivot - Direction * Anchor),
        (Grip.ClearanceRotation * Pose.GetRotation()).GetNormalized());
}
