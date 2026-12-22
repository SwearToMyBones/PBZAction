#if WITH_DEV_AUTOMATION_TESTS
#include "Abilities/TraversalTags.h"
#include "AbilitySystemComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "CombatTags.h"
#include "Combo/CombatWeaponDefinition.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/PBZPlayerCharacter.h"
#include "Core/TraversalCoordinatorComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "Tests/TraversalTestInput.h"
#include "Traversal/PlumPole/PlumPoleTraversalComponent.h"
#include "Traversal/SideWallRun/SideWallRunComponent.h"
#include "UnrealClient.h"
#include "Presentation/WeaponPresentationComponent.h"

namespace WeaponTerrain
{
using EAction = ETraversalAction;
struct FRoute
{
    EAction Action;
    const TCHAR* Name;
    FVector Start;
    double Yaw;
    FVector Eye;
};

// L_TraversalTest fixtures. Use the same approach lanes as the course tests.
const FRoute Routes[] = {
    {EAction::PlumPole, TEXT("Pole"), {0,0,100}, 0, {-120,415,70}},
    {EAction::SideWallRun, TEXT("Side"), {1500,1200,862}, 90, {0,-470,195}},
    {EAction::Gap, TEXT("Gap"), {-2190,0,520}, 180, {180,460,135}},
    {EAction::DownSlide, TEXT("Down"), {3400,1980,1949}, 90, {350,260,110}},
    {EAction::SlopeSlide, TEXT("Slope"), {-2600,1820,1949}, 90, {405,45,230}},
    {EAction::RopeSwing, TEXT("Rope"), {210,-3000,860}, 0, {-100,490,80}},
};
const FKey Slots[] = {EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six};

enum class EStep : uint8 { Setup, Ready, Approach, Enter, Travel, Exit, Attack, Cycle, Settle };

class FRouteCommand : public IAutomationLatentCommand
{
public:
    FRouteCommand(FAutomationTestBase* Owner, int32 Index)
        : Test(Owner), Route(Routes[Index / UE_ARRAY_COUNT(Slots)]), Slot(int32(Index % UE_ARRAY_COUNT(Slots)))
    {
        Id = FString::Printf(TEXT("%s%d"), Route.Name, Slot+1);
    }

    bool Update() override
    {
        UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto* PC = World ? World->GetFirstPlayerController() : nullptr;
        auto* Pawn = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
        if (!Test->TestNotNull(TEXT("Local combat character"), Pawn))
            return true;
        auto* Move = Pawn->GetCharacterMovement();
        auto* ASC = Pawn->GetAbilitySystemComponent();
        auto* Coord = Pawn->TraversalCoordinator.Get();
        const FVector Pos = Pawn->GetActorLocation();
        const double Now = World->GetTimeSeconds();
        const double Age = Now - Since;
        const bool Combat = ASC->HasMatchingGameplayTag(PBZCombatTags::State_Active);
        const bool Traversal = ASC->HasMatchingGameplayTag(TraversalTags::Active);
        const bool OnPole = Route.Action == EAction::PlumPole;
        auto Next = [&](EStep Dest) { Step = Dest; Since = Now; };
        auto Tap = [PC](FKey Key) { TraversalTests::Tap(PC, Key); };
        auto Walk = [PC](bool bPressed)
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W,
                bPressed ? IE_Pressed : IE_Released, bPressed ? 1.f : 0.f));
        };
        auto Finish = [&](const TCHAR* Failure)
        {
            Walk(false);
            if (PreviousTickOption.IsSet())
                Pawn->GetMesh()->VisibilityBasedAnimTickOption = PreviousTickOption.GetValue();
            if (Camera.IsValid())
            {
                PC->SetViewTarget(Pawn);
                Camera->Destroy();
            }
            if (Failure)
            {
                Test->AddError(FString::Printf(TEXT("%s %s step=%d location=%s combat=%d traversal=%d"),
                    *Id, Failure, int32(Step), *Pos.ToCompactString(), Combat, Traversal));
                ASC->CancelAllAbilities();
            }
            return true;
        };

        if (Step != EStep::Setup && Age > 9.0)
            return Finish(TEXT("timeout"));
        if (Step != EStep::Setup && Traversal && Combat)
            return Finish(TEXT("combat overlaps terrain"));
        if (Step >= EStep::Approach && Step <= EStep::Cycle && Pawn->CurrentWeaponIndex != Slot)
            return Finish(TEXT("unrequested swap"));
        if (Step >= EStep::Ready && Step <= EStep::Exit && Combat)
            return Finish(TEXT("unrequested attack"));

        if (Step != EStep::Setup)
        {
            auto* Presentation = Pawn->WeaponPresentation.Get();
            if (Traversal && !OnPole)
            {
                bSawSheathe |= Presentation->IsTransferring() && !Presentation->IsOnBack();
                bReachedBack |= Presentation->IsOnBack();
            }
            if (!Traversal && Step >= EStep::Travel && Step <= EStep::Exit)
                bSawDraw |= Presentation->IsTransferring();
            if (Traversal)
            {
                if (Coord->GetActiveAction() != Route.Action)
                    return Finish(TEXT("wrong traversal"));
                InspectWeapon(*Pawn, *Pawn->WeaponMesh, false);
                InspectWeapon(*Pawn, *Pawn->LeftWeaponMesh, true);
                ++TravelFrames;
            }
            if (Camera.IsValid())
                Capture(*Pawn, Age, Traversal, Combat);
            if ((Step == EStep::Cycle || Step == EStep::Settle) && !Combat)
            {
                const double Speed = FVector::Distance(LastHand, Pawn->GetMesh()->GetSocketLocation(TEXT("hand_r")))
                    / FMath::Max(World->GetDeltaSeconds(), UE_SMALL_NUMBER);
                if (Speed > MaxRecoverySpeed)
                {
                    MaxRecoverySpeed = Speed;
                    PeakAt = Age;
                }
            }
            LastHand = Pawn->GetMesh()->GetSocketLocation(TEXT("hand_r"));
        }

        FVector Prompt;
        switch (Step)
        {
        case EStep::Setup:
        {
            if (Pawn->WeaponLoadout.Num() != int32(UE_ARRAY_COUNT(Slots)))
                return Finish(TEXT("unexpected training loadout"));
            PreviousTickOption = Pawn->GetMesh()->VisibilityBasedAnimTickOption;
            Pawn->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            Move->StopMovementImmediately();
            Pawn->SetActorLocationAndRotation(Route.Start, FRotator(0,Route.Yaw,0), false, nullptr, ETeleportType::TeleportPhysics);
            Move->SetMovementMode(MOVE_Falling);
            PC->SetControlRotation(FRotator(-10,Route.Yaw,0));
            if (FParse::Param(FCommandLine::Get(), TEXT("TerrainFrames")))
            {
                Camera = World->SpawnActor<ACameraActor>();
                Camera->GetCameraComponent()->SetFieldOfView(60.f);
                PC->SetViewTarget(Camera.Get());
                FString Label;
                FParse::Value(FCommandLine::Get(), TEXT("TerrainRun="), Label);
                if (Label.IsEmpty() || !Label.Equals(FPaths::MakeValidFileName(Label)) || Label.Contains(TEXT(".")))
                    Label = FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"));
                Folder = FPaths::ProjectSavedDir() / TEXT("TerrainQA") / Label / Id;
                IFileManager::Get().MakeDirectory(*Folder,true);
            }
            Tap(Slots[Slot]);
            Next(EStep::Ready);
            break;
        }
        case EStep::Ready:
            if (Age < .85 || !Move->IsMovingOnGround()) break;
            if (Pawn->CurrentWeaponIndex != Slot || !Pawn->ActiveWeaponDef)
                return Finish(TEXT("slot not equipped"));
            if (Route.Action != EAction::Gap) Walk(true);
            Next(EStep::Approach);
            break;
        case EStep::Approach:
            if (OnPole || Route.Action == EAction::SlopeSlide)
            {
                if (!Traversal) break;
                Walk(false);
            }
            else
            {
                if ((Route.Action == EAction::SideWallRun && Pos.Y < 1460) ||
                    (Route.Action == EAction::RopeSwing && Pos.X < 360) ||
                    (Route.Action == EAction::DownSlide && Pos.Y < 2110)) break;
                if (Coord->QueryInteraction(Prompt) != Route.Action) break;
                if (Route.Action != EAction::SideWallRun) Walk(false);
                Tap(EKeys::E);
            }
            Next(EStep::Enter);
            break;
        case EStep::Enter:
            if (!Traversal) break;
            Tap(EKeys::Tab);
            Tap(OnPole ? EKeys::R : EKeys::LeftMouseButton);
            Next(EStep::Travel);
            break;
        case EStep::Travel:
            if (OnPole && !bPoleExit && Pawn->PlumPoleTraversal->State == EPlumPoleState::Perched)
            {
                PC->SetControlRotation(FRotator(-15,180,0));
                Tap(EKeys::LeftMouseButton);
                bPoleExit = true;
            }
            if (OnPole && Pawn->PlumPoleTraversal->State == EPlumPoleState::JumpOutAttack)
                bPoleAttack = true;
            if (Route.Action == EAction::SideWallRun)
            {
                const auto State = Pawn->SideWallRun->State;
                if (!bSwitch && Pos.Y >= 2280 && State == ESideWallRunState::Running &&
                    Coord->QueryInteraction(Prompt) == Route.Action)
                {
                    Tap(EKeys::E);
                    bSwitch = true;
                }
                if (State == ESideWallRunState::Switching) bCrossed = true;
                if (bCrossed && State == ESideWallRunState::Running) Walk(false);
            }
            if (Traversal || !Move->IsMovingOnGround()) break;
            if (!ReachedGoal(Pos)) return Finish(TEXT("wrong landing or missed stage"));
            Next(EStep::Exit);
            break;
        case EStep::Exit:
            if (Traversal) return Finish(TEXT("terrain restarted"));
            if (Age < (bObserve ? .68 : .12)) break;
            if (!OnPole && (!bReachedBack || !bSawSheathe || !bSawDraw))
                return Finish(TEXT("incomplete arm animation or missing handover"));
            if (bObserve && Pawn->WeaponPresentation->IsTransferring())
                return Finish(TEXT("draw did not finish"));
            if (Pawn->WeaponMesh->GetAttachSocketName() != TEXT("hand_r") ||
                (Pawn->LeftWeaponMesh->GetStaticMesh() && Pawn->LeftWeaponMesh->GetAttachSocketName() != TEXT("hand_l")))
                return Finish(TEXT("hand not restored"));
            Tap(EKeys::LeftMouseButton);
            Next(EStep::Attack);
            break;
        case EStep::Attack:
            if (Combat) Next(EStep::Cycle);
            else if (Age > .55) return Finish(TEXT("missed post-landing attack"));
            break;
        case EStep::Cycle:
            if (Age < .19) break;
            Tap(EKeys::Tab);
            Next(EStep::Settle);
            break;
        case EStep::Settle:
            if (Age < .85) break;
            if (Pawn->WeaponPresentation->IsTransferring() || Pawn->WeaponPresentation->IsOnBack() ||
                Pawn->WeaponMesh->GetStaticMesh() != Pawn->ActiveWeaponDef->RightHandMesh ||
                Pawn->LeftWeaponMesh->GetStaticMesh() != Pawn->ActiveWeaponDef->LeftHandMesh)
                return Finish(TEXT("swap did not settle on the equipped models"));
            UE_LOG(LogTemp, Display, TEXT("MATRIX %s frames=%d hits=%d wrongGrip=%d peak=%.1f peakTime=%.3f end=%s"),
                *Id, TravelFrames, Hits, WrongGrip, MaxRecoverySpeed, PeakAt, *Pos.ToCompactString());
            if (Combat || Traversal || Pawn->CurrentWeaponIndex != (Slot+1)%int32(UE_ARRAY_COUNT(Slots)))
                return Finish(TEXT("failed to cycle after attack"));
            if (Hits || WrongGrip || MaxRecoverySpeed > 1200.)
                return Finish(TEXT("check weapon clearance or abrupt recovery"));
            return Finish(nullptr);
        }
        return false;
    }

private:
    bool ReachedGoal(FVector P) const
    {
        switch (Route.Action)
        {
        case EAction::PlumPole: return bPoleAttack;
        case EAction::SideWallRun: return bCrossed && P.Y > 3780;
        case EAction::RopeSwing: return P.X > 1240 && P.X < 1840;
        case EAction::Gap: return P.X < -3450;
        case EAction::DownSlide: return P.Y > 2750;
        case EAction::SlopeSlide: return P.Y > 5300;
        default: return false;
        }
    }

    void InspectWeapon(const APBZPlayerCharacter& Pawn, const UStaticMeshComponent& Mesh, bool bLeft)
    {
        const auto* Weapon = Pawn.ActiveWeaponDef.Get();
        if (!Mesh.GetStaticMesh())
        {
            if (!bLeft || Weapon->LeftHandMesh) ++WrongGrip;
            return;
        }
        // The hand must retain the mesh until the authored release marker.
        const bool bInHand = Route.Action == EAction::PlumPole ||
            (!bReachedBack && Pawn.WeaponPresentation->IsTransferring() &&
             TravelFrames * Pawn.GetWorld()->GetDeltaSeconds() <= .28f);
        const FName ExpectedSocket = bInHand
            ? FName(bLeft ? TEXT("hand_l") : TEXT("hand_r")) : Weapon->CarrySocket;
        if (!Mesh.IsVisible() || Mesh.GetAttachSocketName() != ExpectedSocket)
            ++WrongGrip;
        const auto& T = Mesh.GetComponentTransform();
        const auto Box = Mesh.GetStaticMesh()->GetBoundingBox();
        FHitResult Hit;
        if (Pawn.GetWorld()->LineTraceSingleByChannel(Hit,
                T.TransformPosition(FVector(0,0,Box.Min.Z)), T.TransformPosition(FVector(0,0,Box.Max.Z)),
                ECC_WorldStatic, FCollisionQueryParams(NAME_None, false, &Pawn)))
        {
            if (++Hits <= 3)
                UE_LOG(LogTemp, Display, TEXT("CONTACT %s frame=%d bone=%s obstacle=%s at=%s start=%s end=%s actor=%s"),
                    *Id, TravelFrames, *Mesh.GetAttachSocketName().ToString(),
                    *GetNameSafe(Hit.GetActor()), *Hit.Location.ToCompactString(),
                    *Hit.TraceStart.ToCompactString(), *Hit.TraceEnd.ToCompactString(), *Pawn.GetActorLocation().ToCompactString());
        }
    }

    void Capture(const APBZPlayerCharacter& Pawn, double Age, bool bTraversal, bool bCombat)
    {
        const FVector Focus = Pawn.GetMesh()->GetSocketLocation(TEXT("spine_03"));
        const FVector Eye = Focus + Route.Eye;
        Camera->SetActorLocationAndRotation(Eye, (Focus-Eye).Rotation());
        const bool bSample = (Pawn.WeaponPresentation->IsTransferring() && Frame % 2 == 0) ||
            Step != LastStep || (bTraversal && TravelFrames % 8 == 3) ||
            (Step == EStep::Settle && Age > .32 && !bLastShot);
        if (bSample || FParse::Param(FCommandLine::Get(), TEXT("TerrainFull")))
        {
            if (Step == EStep::Settle && Age > .32) bLastShot = true;
            const auto Name = FString::Printf(TEXT("%04d_%d_%d%d.png"), Frame, int32(Step), bTraversal, bCombat);
            FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(Folder/Name),false,false);
        }
        LastStep = Step;
        ++Frame;
    }

    FAutomationTestBase* Test;
    const FRoute& Route;
    int32 Slot;
    FString Id, Folder;
    EStep Step = EStep::Setup, LastStep = EStep::Setup;
    double Since = 0, MaxRecoverySpeed = 0, PeakAt = 0;
    FVector LastHand = FVector::ZeroVector;
    int32 Frame = 0, TravelFrames = 0, Hits = 0, WrongGrip = 0;
    const bool bObserve = FParse::Param(FCommandLine::Get(), TEXT("ObserveTransfer"));
    bool bReachedBack = false, bSawSheathe = false, bSawDraw = false;
    bool bSwitch = false, bCrossed = false, bPoleExit = false, bPoleAttack = false, bLastShot = false;
    TOptional<EVisibilityBasedAnimTickOption> PreviousTickOption;
    TWeakObjectPtr<ACameraActor> Camera;
};
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FWeaponTerrainTest, "PhantomZeroAction.WeaponTerrain",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
void FWeaponTerrainTest::GetTests(TArray<FString>& Names, TArray<FString>& Inputs) const
{
    using namespace WeaponTerrain;
    for (int32 Index = 0; Index < int32(UE_ARRAY_COUNT(Routes)*UE_ARRAY_COUNT(Slots)); ++Index)
    {
        Names.Add(FString::Printf(TEXT("%s.Slot%d"), Routes[Index/UE_ARRAY_COUNT(Slots)].Name,
            int32(Index%UE_ARRAY_COUNT(Slots))+1));
        Inputs.Add(FString::FromInt(Index));
    }
}
bool FWeaponTerrainTest::RunTest(const FString& Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(WeaponTerrain::FRouteCommand(this, FCString::Atoi(*Parameters)));
    return true;
}
#endif
