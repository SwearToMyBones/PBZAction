#include "AbilityEditor/SCombatAbilityPreviewViewport.h"
#include "Data/CombatAbilityDefinition.h"
#include "Tasks/CombatTimelineTasks.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "SceneManagement.h"
#include "Sound/SoundBase.h"

namespace
{
	constexpr const TCHAR* DefaultMannyMeshPath = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple");
	constexpr const TCHAR* DefaultSwordMeshPath = TEXT("/Game/Combat/Weapons/HeiMoShang/Hun_HeiMoShang_SM/StaticMeshes/SM_HeiMoShang.SM_HeiMoShang");

	float DistancePointToSegment(const FVector& P, const FVector& A, const FVector& B)
	{
		const FVector AB = B - A;
		const float LenSq = AB.SizeSquared();
		const float T = LenSq > KINDA_SMALL_NUMBER ? FMath::Clamp(FVector::DotProduct(P - A, AB) / LenSq, 0.0f, 1.0f) : 0.0f;
		return FVector::Dist(P, A + AB * T);
	}
}

// ============================================================================
// FCombatAbilityViewportClient
// ============================================================================
FCombatAbilityViewportClient::FCombatAbilityViewportClient(
	FPreviewScene* InPreviewScene,
	const TSharedRef<SCombatAbilityPreviewViewport>& InViewport)
	: FEditorViewportClient(nullptr, InPreviewScene, StaticCastSharedRef<SEditorViewport>(InViewport))
	, OwnerViewport(InViewport)
{
	SetRealtime(true);
	SetViewLocation(FVector(115.0f, 560.0f, 185.0f));
	SetViewRotation(FRotator(-12.0f, -90.0f, 0.0f));
	ViewFOV = 54.0f;
	EngineShowFlags.SetGrid(true);
	EngineShowFlags.SetLighting(true);
	bDrawAxes = true;
}

void FCombatAbilityViewportClient::Tick(float DeltaSeconds)
{
	FEditorViewportClient::Tick(DeltaSeconds);
	if (TSharedPtr<SCombatAbilityPreviewViewport> VP = OwnerViewport.Pin())
	{
		VP->AdvancePlayback(DeltaSeconds);
	}
	if (PreviewScene && PreviewScene->GetWorld())
	{
		PreviewScene->GetWorld()->Tick(LEVELTICK_All, DeltaSeconds);
	}
}

void FCombatAbilityViewportClient::Draw(const FSceneView* View, FPrimitiveDrawInterface* PDI)
{
	FEditorViewportClient::Draw(View, PDI);

	TSharedPtr<SCombatAbilityPreviewViewport> VP = OwnerViewport.Pin();
	if (!VP.IsValid() || !PDI)
	{
		return;
	}

	const UCombatAbilityDefinition* Def = VP->GetAbilityDefinition();
	const FVector AttackerOrigin = VP->GetAttackerWorldOrigin();
	const float DummyDist = VP->GetDummyDistance();
	const FVector DummyOrigin(DummyDist, 0.0f, 0.0f);

	// 1. 绘制地面木桩距离标尺线（对应参考视频中的 250cm 标尺）
	if (VP->GetShowDummy())
	{
		const FVector LineA(AttackerOrigin.X, AttackerOrigin.Y, 3.0f);
		const FVector LineB(DummyOrigin.X, DummyOrigin.Y, 3.0f);
		PDI->DrawLine(LineA, LineB, FLinearColor(0.28f, 0.85f, 0.92f, 0.95f), SDPG_World, 2.0f);
		PDI->DrawLine(LineA + FVector(0, -18, 0), LineA + FVector(0, 18, 0), FLinearColor(0.28f, 0.85f, 0.92f, 1.0f), SDPG_World, 2.0f);
		PDI->DrawLine(LineB + FVector(0, -18, 0), LineB + FVector(0, 18, 0), FLinearColor(0.28f, 0.85f, 0.92f, 1.0f), SDPG_World, 2.0f);

		// 木桩安全间距防穿模参考圆
		if (Def && Def->MinTargetSpacing > 1.0f)
		{
			DrawCircle(PDI, DummyOrigin + FVector(0, 0, 2.5f), FVector::ForwardVector, FVector::RightVector,
				FColor(95, 195, 240), Def->MinTargetSpacing, 32, SDPG_World, 1.0f);
		}
	}

	if (!Def || !VP->GetShowHitboxes())
	{
		return;
	}

	const float CurTime = VP->GetPreviewTime();
	const FVector Forward = FVector::ForwardVector;
	const USkeletalMeshComponent* AttackerMesh = VP->GetAttackerMeshComponent();
	const FVector DummyCenter = DummyOrigin + FVector(0.0f, 0.0f, 92.0f);

	for (const TObjectPtr<UCombatTimelineTask>& TaskPtr : Def->Tasks)
	{
		const UCombatTimelineTask* Task = TaskPtr.Get();
		if (!Task || CurTime < Task->StartTime || CurTime > Task->EndTime)
		{
			continue;
		}

		// 2. 近战判定胶囊实时绘制
		if (const UCombatTask_MeleeHitbox* Hitbox = Cast<UCombatTask_MeleeHitbox>(Task))
		{
			FVector SegStart = AttackerOrigin + FVector(0.0f, 0.0f, 110.0f) + Forward * Hitbox->ForwardOffset;
			FVector SegEnd = SegStart + Forward * Hitbox->ReachLength;
			if (AttackerMesh && Hitbox->StartSocket != NAME_None && AttackerMesh->DoesSocketExist(Hitbox->StartSocket))
			{
				SegStart = AttackerMesh->GetSocketLocation(Hitbox->StartSocket);
				if (Hitbox->EndSocket != NAME_None && AttackerMesh->DoesSocketExist(Hitbox->EndSocket))
				{
					SegEnd = AttackerMesh->GetSocketLocation(Hitbox->EndSocket);
				}
				else
				{
					SegEnd = SegStart + Forward * Hitbox->ReachLength;
				}
			}

			const bool bHitsDummy = VP->GetShowDummy() &&
				(DistancePointToSegment(DummyCenter, SegStart, SegEnd) <= (Hitbox->HitRadius + 42.0f));
			const FColor WireCol = bHitsDummy ? FColor(255, 58, 58) : FColor(255, 178, 48);

			const FVector Center = (SegStart + SegEnd) * 0.5f;
			const FVector Dir = SegEnd - SegStart;
			const float HalfHeight = FMath::Max(Hitbox->HitRadius, Dir.Size() * 0.5f);
			const FVector ZAxis = Dir.IsNearlyZero() ? FVector::UpVector : Dir.GetSafeNormal();
			FVector XAxis, YAxis;
			ZAxis.FindBestAxisVectors(XAxis, YAxis);

			DrawWireCapsule(PDI, Center, XAxis, YAxis, ZAxis, WireCol, Hitbox->HitRadius, HalfHeight, 16, SDPG_World, 2.0f);
			PDI->DrawLine(SegStart, SegEnd, FLinearColor(WireCol), SDPG_World, 2.5f);
		}
		// 3. 攻击吸附（MotionWarp）目标落点参考线
		else if (const UCombatTask_MotionWarp* Warp = Cast<UCombatTask_MotionWarp>(Task))
		{
			const float TargetStopX = FMath::Max(0.0f, DummyDist - Warp->DesiredStopDistance);
			const FVector StopPt(TargetStopX, 0.0f, 6.0f);
			PDI->DrawLine(AttackerOrigin + FVector(0, 0, 6.0f), StopPt, FLinearColor(0.24f, 0.90f, 0.72f, 1.0f), SDPG_World, 2.5f);
			DrawCircle(PDI, StopPt, FVector::ForwardVector, FVector::RightVector, FColor(62, 230, 184), 26.0f, 20, SDPG_World, 1.8f);
		}
	}
}

void FCombatAbilityViewportClient::DrawCanvas(FViewport& InViewport, FSceneView& View, FCanvas& Canvas)
{
	FEditorViewportClient::DrawCanvas(InViewport, View, Canvas);

	TSharedPtr<SCombatAbilityPreviewViewport> VP = OwnerViewport.Pin();
	if (!VP.IsValid())
	{
		return;
	}

	const UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	if (!Font)
	{
		return;
	}

	const UCombatAbilityDefinition* Def = VP->GetAbilityDefinition();
	const float CurTime = VP->GetPreviewTime();
	const float DummyDist = VP->GetDummyDistance();
	const float ActualDist = FMath::Max(0.0f, DummyDist - VP->GetAttackerWorldOrigin().X);

	// 1. 3D 投影木桩上方距离标注
	if (VP->GetShowDummy())
	{
		FVector2D ScreenPos;
		if (View.WorldToPixel(FVector(DummyDist, 0.0f, 205.0f), ScreenPos))
		{
			const FString Label = FString::Printf(TEXT("木桩: %.0fcm (实时 %.0fcm)"), DummyDist, ActualDist);
			FCanvasTextItem Item(ScreenPos + FVector2D(-52.0f, -12.0f), FText::FromString(Label), Font, FLinearColor(0.45f, 0.95f, 1.0f, 1.0f));
			Item.EnableShadow(FLinearColor::Black);
			Canvas.DrawItem(Item);
		}
	}

	// 2. 左上角实时激活状态叠加（当前激活窗口 & 激活 Task）
	if (Def)
	{
		FString ActiveWinStr, ActiveTaskStr;
		bool bHitActive = false;
		for (const FCombatTimelineWindow& W : Def->Windows)
		{
			if (CurTime >= W.StartTime && CurTime <= W.EndTime)
			{
				if (!ActiveWinStr.IsEmpty()) ActiveWinStr += TEXT(" | ");
				ActiveWinStr += !W.WindowName.IsNone() ? W.WindowName.ToString() : W.WindowTag.ToString();
			}
		}
		for (const TObjectPtr<UCombatTimelineTask>& TPtr : Def->Tasks)
		{
			if (const UCombatTimelineTask* T = TPtr.Get())
			{
				if (CurTime >= T->StartTime && CurTime <= T->EndTime)
				{
					if (!ActiveTaskStr.IsEmpty()) ActiveTaskStr += TEXT(" | ");
					ActiveTaskStr += T->TaskName.ToString();
					if (Cast<UCombatTask_MeleeHitbox>(T))
					{
						bHitActive = true;
					}
				}
			}
		}

		const FString Line1 = FString::Printf(TEXT("时间 %.3fs / %.3fs (%dF @ 30fps)   |   %s"),
			CurTime, Def->GetEffectiveDuration(), FMath::RoundToInt(CurTime * 30.0f),
			VP->IsPlaying() ? TEXT("PLAYING") : TEXT("PAUSED"));
		FCanvasTextItem T1(FVector2D(12.0f, 10.0f), FText::FromString(Line1), Font, FLinearColor(0.92f, 0.95f, 1.0f, 1.0f));
		T1.EnableShadow(FLinearColor::Black);
		Canvas.DrawItem(T1);

		if (!ActiveWinStr.IsEmpty())
		{
			FCanvasTextItem T2(FVector2D(12.0f, 28.0f), FText::FromString(TEXT("窗口: ") + ActiveWinStr), Font, FLinearColor(0.35f, 0.92f, 0.65f, 1.0f));
			T2.EnableShadow(FLinearColor::Black);
			Canvas.DrawItem(T2);
		}
		if (!ActiveTaskStr.IsEmpty())
		{
			FCanvasTextItem T3(FVector2D(12.0f, 46.0f), FText::FromString(TEXT("任务: ") + ActiveTaskStr), Font,
				bHitActive ? FLinearColor(1.0f, 0.42f, 0.42f, 1.0f) : FLinearColor(1.0f, 0.85f, 0.45f, 1.0f));
			T3.EnableShadow(FLinearColor::Black);
			Canvas.DrawItem(T3);
		}
	}
}

// ============================================================================
// SCombatAbilityPreviewViewport
// ============================================================================
void SCombatAbilityPreviewViewport::Construct(const FArguments& InArgs)
{
	AbilityDef = InArgs._AbilityDefinition;
	OnPlaybackTimeChanged = InArgs._OnPlaybackTimeChanged;

	FPreviewScene::ConstructionValues CVS;
	CVS.bDefaultLighting = true;
	CVS.bCreatePhysicsScene = false;
	CVS.LightBrightness = 3.5f;
	CVS.SkyBrightness = 1.4f;
	PreviewScene = MakeUnique<FAdvancedPreviewScene>(CVS);
	PreviewScene->SetFloorVisibility(true);
	PreviewScene->SetFloorOffset(0.0f);

	SEditorViewport::Construct(SEditorViewport::FArguments());

	RefreshPreviewAssets();
	FocusCamera();
}

SCombatAbilityPreviewViewport::~SCombatAbilityPreviewViewport()
{
	ClearPreviewVFX();
	if (ViewportClient.IsValid())
	{
		ViewportClient->Viewport = nullptr;
	}
}

TSharedRef<FEditorViewportClient> SCombatAbilityPreviewViewport::MakeEditorViewportClient()
{
	ViewportClient = MakeShared<FCombatAbilityViewportClient>(PreviewScene.Get(), SharedThis(this));
	return ViewportClient.ToSharedRef();
}

void SCombatAbilityPreviewViewport::RefreshPreviewAssets()
{
	if (!PreviewScene.IsValid())
	{
		return;
	}

	USkeletalMesh* MeshAsset = nullptr;
	if (const UCombatAbilityDefinition* Def = AbilityDef.Get())
	{
		if (Def->Montage)
		{
			MeshAsset = Def->Montage->GetPreviewMesh();
			if (!MeshAsset && Def->Montage->GetSkeleton())
			{
				MeshAsset = Def->Montage->GetSkeleton()->GetPreviewMesh();
			}
		}
	}
	if (!MeshAsset)
	{
		MeshAsset = LoadObject<USkeletalMesh>(nullptr, DefaultMannyMeshPath);
	}

	if (!AttackerMeshComp)
	{
		AttackerMeshComp = NewObject<USkeletalMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
		AttackerMeshComp->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		AttackerMeshComp->SetUpdateAnimationInEditor(true);
		PreviewScene->AddComponent(AttackerMeshComp, FTransform(FRotator(0.0f, -90.0f, 0.0f), FVector::ZeroVector));
	}
	if (MeshAsset && AttackerMeshComp->GetSkeletalMeshAsset() != MeshAsset)
	{
		AttackerMeshComp->SetSkeletalMeshAsset(MeshAsset);
	}

	// 按当前编辑技能的武器标签/资产名自动匹配对应武器模型（回退黑魔伤；不存在则安全跳过，保持插件零硬依赖）
	if (AttackerMeshComp)
	{
		FString WeaponMeshPath = DefaultSwordMeshPath;
		if (const UCombatAbilityDefinition* Def = AbilityDef.Get())
		{
			const FString TagAndName = Def->AbilityTag.ToString() + TEXT(" ") + Def->GetName();
			static const TPair<const TCHAR*, const TCHAR*> WeaponMeshTable[] = {
				{ TEXT("ChiRen"),            TEXT("/Game/Combat/Weapons/ChiRen/SM_ChiRen.SM_ChiRen") },
				{ TEXT("BaiYing"),           TEXT("/Game/Combat/Weapons/BaiYing/SM_BaiYing.SM_BaiYing") },
				{ TEXT("BaiShanFengLeiJian"),TEXT("/Game/Combat/Weapons/BaiShanFengLeiJian/SM_BaiShanFengLeiJian_R.SM_BaiShanFengLeiJian_R") },
				{ TEXT("JueYing"),           TEXT("/Game/Combat/Weapons/JueYing/SM_JueYing_R.SM_JueYing_R") },
				{ TEXT("ChiZheCanJian"),     TEXT("/Game/Combat/Weapons/ChiZheCanJian/SM_ChiZheCanJian.SM_ChiZheCanJian") },
				{ TEXT("ZhanMaBlade"),       TEXT("/Game/Combat/Weapons/ZhanMaBlade/SM_ZhanMaBlade.SM_ZhanMaBlade") },
			};
			for (const auto& Entry : WeaponMeshTable)
			{
				if (TagAndName.Contains(Entry.Key))
				{
					WeaponMeshPath = Entry.Value;
					break;
				}
			}
		}

		UStaticMesh* SwordSM = LoadObject<UStaticMesh>(nullptr, *WeaponMeshPath);
		if (!SwordSM && WeaponMeshPath != DefaultSwordMeshPath)
		{
			SwordSM = LoadObject<UStaticMesh>(nullptr, DefaultSwordMeshPath);
		}
		if (SwordSM)
		{
			if (!WeaponMeshComp)
			{
				WeaponMeshComp = NewObject<UStaticMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
				WeaponMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				PreviewScene->AddComponent(WeaponMeshComp, FTransform::Identity);
				WeaponMeshComp->AttachToComponent(AttackerMeshComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale, TEXT("hand_r"));
			}
			if (WeaponMeshComp->GetStaticMesh() != SwordSM)
			{
				WeaponMeshComp->SetStaticMesh(SwordSM);
			}
		}
	}

	// 前方 250cm 参照木桩
	if (!DummyMeshComp)
	{
		DummyMeshComp = NewObject<USkeletalMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
		if (USkeletalMesh* DummyMesh = MeshAsset ? MeshAsset : LoadObject<USkeletalMesh>(nullptr, DefaultMannyMeshPath))
		{
			DummyMeshComp->SetSkeletalMeshAsset(DummyMesh);
		}
		PreviewScene->AddComponent(DummyMeshComp, FTransform(FRotator(0.0f, 90.0f, 0.0f), FVector(DummyDistanceCm, 0.0f, 0.0f)));
	}
	DummyMeshComp->SetVisibility(bShowDummy, true);
	DummyMeshComp->SetWorldLocation(FVector(DummyDistanceCm, 0.0f, 0.0f));

	UpdatePoseAtTime(CurrentTime);
}

UAnimSequence* SCombatAbilityPreviewViewport::ResolvePrimaryAnimSequence(float& OutSectionStart, float& OutSectionEnd) const
{
	OutSectionStart = 0.0f;
	OutSectionEnd = 0.0f;

	const UCombatAbilityDefinition* Def = AbilityDef.Get();
	if (!Def || !Def->Montage)
	{
		return nullptr;
	}

	UAnimMontage* Montage = Def->Montage;
	if (Def->StartSection != NAME_None)
	{
		const int32 Idx = Montage->GetSectionIndex(Def->StartSection);
		if (Idx != INDEX_NONE)
		{
			Montage->GetSectionStartAndEndTime(Idx, OutSectionStart, OutSectionEnd);
		}
	}

	for (const FSlotAnimationTrack& SlotTrack : Montage->SlotAnimTracks)
	{
		for (const FAnimSegment& Seg : SlotTrack.AnimTrack.AnimSegments)
		{
			if (UAnimSequence* Seq = Cast<UAnimSequence>(Seg.GetAnimReference()))
			{
				if (OutSectionEnd <= OutSectionStart)
				{
					OutSectionEnd = Seq->GetPlayLength();
				}
				return Seq;
			}
		}
	}
	return nullptr;
}

void SCombatAbilityPreviewViewport::UpdatePoseAtTime(float TimeSeconds)
{
	if (!AttackerMeshComp)
	{
		return;
	}

	const UCombatAbilityDefinition* Def = AbilityDef.Get();
	float SecStart = 0.0f, SecEnd = 0.0f;
	UAnimSequence* Seq = ResolvePrimaryAnimSequence(SecStart, SecEnd);
	const float PlayRate = Def ? FMath::Max(0.05f, Def->PlayRate) : 1.0f;
	const float SeqLen = Seq ? FMath::Max(0.01f, Seq->GetPlayLength()) : 1.0f;
	const float AnimTime = FMath::Clamp(SecStart + TimeSeconds * PlayRate, 0.0f, SeqLen);

	if (Seq)
	{
		if (AttackerMeshComp->AnimationData.AnimToPlay != Seq)
		{
			AttackerMeshComp->SetAnimation(Seq);
		}
		AttackerMeshComp->SetPosition(AnimTime, false);
		AttackerMeshComp->TickAnimation(0.0f, false);
		AttackerMeshComp->RefreshBoneTransforms();
	}

	// 可选根运动位移预览（叠加 RootMotionTranslationScale 并限制不穿进前方木桩）
	FVector RootOffset = FVector::ZeroVector;
	if (bPreviewRootMotion && Seq && Def)
	{
		const FTransform Extracted = Seq->ExtractRootMotionFromRange(SecStart, AnimTime, FAnimExtractContext());
		// 角色网格绕 Z 转了 -90°，动画局部 +Y 为前向 -> 世界 +X
		const FVector LocalDelta = Extracted.GetLocation() * Def->RootMotionTranslationScale;
		RootOffset = FRotator(0.0f, -90.0f, 0.0f).RotateVector(LocalDelta);
		if (bShowDummy && Def->MinTargetSpacing > 1.0f)
		{
			const float MaxX = FMath::Max(0.0f, DummyDistanceCm - Def->MinTargetSpacing);
			RootOffset.X = FMath::Min(RootOffset.X, MaxX);
		}
	}
	AttackerMeshComp->SetWorldLocationAndRotation(RootOffset, FRotator(0.0f, -90.0f, 0.0f));

	UpdateWeaponTransformFromCurves(Seq, AnimTime);
}

void SCombatAbilityPreviewViewport::UpdateWeaponTransformFromCurves(const UAnimSequence* Seq, float AnimTime)
{
	if (!WeaponMeshComp || !AttackerMeshComp)
	{
		return;
	}

	static const FVector IdlePos(-8.6591f, 3.4260f, 1.4383f);
	static const FQuat IdleQuat = FQuat(-0.258855, -0.352326, 0.578309, 0.688781).GetNormalized();

	if (!Seq)
	{
		WeaponMeshComp->AttachToComponent(AttackerMeshComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale, TEXT("hand_r"));
		WeaponMeshComp->SetRelativeLocationAndRotation(IdlePos, IdleQuat);
		return;
	}

	auto EvalCurve = [&](FName Name) -> float
	{
		return static_cast<float>(Seq->EvaluateCurveData(Name, static_cast<double>(AnimTime)));
	};

	const float WR = FMath::Max(0.0f, EvalCurve(TEXT("Weapon_WR")));
	const float WL = FMath::Max(0.0f, EvalCurve(TEXT("Weapon_WL")));
	const float WP = FMath::Max(0.0f, EvalCurve(TEXT("Weapon_WP")));
	const float WSum = WR + WL + WP;

	if (WSum <= 0.01f)
	{
		WeaponMeshComp->AttachToComponent(AttackerMeshComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale, TEXT("hand_r"));
		WeaponMeshComp->SetRelativeLocationAndRotation(IdlePos, IdleQuat);
		return;
	}

	FName BoneName = TEXT("hand_r");
	const TCHAR* Prefix = TEXT("WeaponR");
	float ActiveW = WR;
	if (WL >= WR && WL >= WP)
	{
		BoneName = TEXT("hand_l");
		Prefix = TEXT("WeaponL");
		ActiveW = WL;
	}
	else if (WP > WR && WP > WL)
	{
		BoneName = TEXT("pelvis");
		Prefix = TEXT("WeaponP");
		ActiveW = WP;
	}

	const float InvW = 1.0f / FMath::Max(0.005f, ActiveW);
	const FVector Pos(
		EvalCurve(FName(*FString::Printf(TEXT("%s_TX"), Prefix))) * InvW,
		EvalCurve(FName(*FString::Printf(TEXT("%s_TY"), Prefix))) * InvW,
		EvalCurve(FName(*FString::Printf(TEXT("%s_TZ"), Prefix))) * InvW);
	FQuat Q(
		EvalCurve(FName(*FString::Printf(TEXT("%s_QX"), Prefix))),
		EvalCurve(FName(*FString::Printf(TEXT("%s_QY"), Prefix))),
		EvalCurve(FName(*FString::Printf(TEXT("%s_QZ"), Prefix))),
		EvalCurve(FName(*FString::Printf(TEXT("%s_QW"), Prefix))));
	if (Q.SizeSquared() > 1e-6)
	{
		Q.Normalize();
	}
	else
	{
		Q = IdleQuat;
	}

	WeaponMeshComp->AttachToComponent(AttackerMeshComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale, BoneName);
	WeaponMeshComp->SetRelativeLocationAndRotation(Pos, Q);
}

void SCombatAbilityPreviewViewport::UpdatePreviewVFXAndAudio(float PrevTime, float NewTime, bool bAllowAudio)
{
	const UCombatAbilityDefinition* Def = AbilityDef.Get();
	if (!Def || !PreviewScene.IsValid() || !AttackerMeshComp)
	{
		return;
	}

	for (int32 i = 0; i < Def->Tasks.Num(); ++i)
	{
		const UCombatTimelineTask* Task = Def->Tasks[i].Get();
		if (!Task)
		{
			continue;
		}

		// 预览播放音效
		if (bAllowAudio && NewTime >= PrevTime)
		{
			if (const UCombatTask_PlaySound* SoundTask = Cast<UCombatTask_PlaySound>(Task))
			{
				if (SoundTask->Sound && PrevTime < SoundTask->StartTime && NewTime >= SoundTask->StartTime && GEditor)
				{
					GEditor->PlayPreviewSound(SoundTask->Sound);
				}
			}
		}

		// 预览挂接 Niagara 特效
		if (const UCombatTask_NiagaraVFX* VfxTask = Cast<UCombatTask_NiagaraVFX>(Task))
		{
			const bool bShouldBeActive = (VfxTask->NiagaraSystem != nullptr) && (NewTime >= VfxTask->StartTime && NewTime <= VfxTask->EndTime);
			TObjectPtr<UNiagaraComponent>* Existing = ActivePreviewVFX.Find(i);
			if (bShouldBeActive && (!Existing || !IsValid(*Existing)))
			{
				if (UWorld* PreviewWorld = PreviewScene->GetWorld())
				{
					UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(
						VfxTask->NiagaraSystem, AttackerMeshComp, VfxTask->AttachSocket,
						VfxTask->LocationOffset, VfxTask->RotationOffset, VfxTask->Scale,
						EAttachLocation::KeepRelativeOffset, false, ENCPoolMethod::None);
					if (Comp)
					{
						ActivePreviewVFX.Add(i, Comp);
					}
				}
			}
			else if (!bShouldBeActive && Existing)
			{
				if (UNiagaraComponent* Comp = Existing->Get())
				{
					Comp->DeactivateImmediate();
					Comp->DestroyComponent();
				}
				ActivePreviewVFX.Remove(i);
			}
		}
	}
}

void SCombatAbilityPreviewViewport::ClearPreviewVFX()
{
	for (auto& Pair : ActivePreviewVFX)
	{
		if (UNiagaraComponent* Comp = Pair.Value.Get())
		{
			Comp->DeactivateImmediate();
			Comp->DestroyComponent();
		}
	}
	ActivePreviewVFX.Empty();
}

void SCombatAbilityPreviewViewport::SetPreviewTime(float InTimeSeconds, bool bTriggerAudioAndVFX)
{
	const UCombatAbilityDefinition* Def = AbilityDef.Get();
	const float MaxDur = Def ? FMath::Max(0.1f, Def->GetEffectiveDuration()) : 1.0f;
	const float PrevTime = CurrentTime;
	CurrentTime = FMath::Clamp(InTimeSeconds, 0.0f, MaxDur);
	UpdatePoseAtTime(CurrentTime);
	if (bTriggerAudioAndVFX)
	{
		UpdatePreviewVFXAndAudio(PrevTime, CurrentTime, bIsPlaying);
	}
	else if (CurrentTime < PrevTime)
	{
		ClearPreviewVFX();
	}
}

void SCombatAbilityPreviewViewport::SetPlaying(bool bInPlaying)
{
	bIsPlaying = bInPlaying;
	if (!bIsPlaying)
	{
		ClearPreviewVFX();
	}
}

void SCombatAbilityPreviewViewport::ResetPreview()
{
	bIsPlaying = false;
	ClearPreviewVFX();
	SetPreviewTime(0.0f, false);
	OnPlaybackTimeChanged.ExecuteIfBound();
}

void SCombatAbilityPreviewViewport::FocusCamera()
{
	if (ViewportClient.IsValid())
	{
		const float MidX = bShowDummy ? (DummyDistanceCm * 0.48f) : 0.0f;
		ViewportClient->SetViewLocation(FVector(MidX, 560.0f, 185.0f));
		ViewportClient->SetViewRotation(FRotator(-12.0f, -90.0f, 0.0f));
	}
}

void SCombatAbilityPreviewViewport::SetShowDummy(bool bInShow)
{
	bShowDummy = bInShow;
	if (DummyMeshComp)
	{
		DummyMeshComp->SetVisibility(bShowDummy, true);
	}
	UpdatePoseAtTime(CurrentTime);
}

void SCombatAbilityPreviewViewport::SetDummyDistance(float InDistanceCm)
{
	DummyDistanceCm = FMath::Clamp(InDistanceCm, 80.0f, 600.0f);
	if (DummyMeshComp)
	{
		DummyMeshComp->SetWorldLocation(FVector(DummyDistanceCm, 0.0f, 0.0f));
	}
	UpdatePoseAtTime(CurrentTime);
}

void SCombatAbilityPreviewViewport::SetPreviewRootMotion(bool bInEnable)
{
	bPreviewRootMotion = bInEnable;
	UpdatePoseAtTime(CurrentTime);
}

FVector SCombatAbilityPreviewViewport::GetAttackerWorldOrigin() const
{
	return AttackerMeshComp ? AttackerMeshComp->GetComponentLocation() : FVector::ZeroVector;
}

void SCombatAbilityPreviewViewport::AdvancePlayback(float DeltaSeconds)
{
	if (!bIsPlaying)
	{
		return;
	}
	const UCombatAbilityDefinition* Def = AbilityDef.Get();
	const float MaxDur = Def ? FMath::Max(0.1f, Def->GetEffectiveDuration()) : 1.0f;
	float NextTime = CurrentTime + FMath::Clamp(DeltaSeconds, 0.0f, 0.05f);
	if (NextTime >= MaxDur)
	{
		ClearPreviewVFX();
		NextTime = 0.0f;
	}
	SetPreviewTime(NextTime, true);
	OnPlaybackTimeChanged.ExecuteIfBound();
}
