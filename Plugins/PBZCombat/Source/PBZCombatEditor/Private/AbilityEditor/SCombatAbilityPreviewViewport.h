#pragma once

#include "CoreMinimal.h"
#include "AdvancedPreviewScene.h"
#include "EditorViewportClient.h"
#include "SEditorViewport.h"

class UCombatAbilityDefinition;
class UAnimSequence;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class UNiagaraComponent;
class SCombatAbilityPreviewViewport;

/** 3D 预览视口客户端：驱动实时播放步进、绘制近战判定胶囊、攻击吸附线与 250cm 木桩距离标尺。 */
class FCombatAbilityViewportClient : public FEditorViewportClient
{
public:
	FCombatAbilityViewportClient(
		FPreviewScene* InPreviewScene,
		const TSharedRef<SCombatAbilityPreviewViewport>& InViewport);

	virtual void Tick(float DeltaSeconds) override;
	virtual void Draw(const FSceneView* View, FPrimitiveDrawInterface* PDI) override;
	virtual void DrawCanvas(FViewport& InViewport, FSceneView& View, FCanvas& Canvas) override;

private:
	TWeakPtr<SCombatAbilityPreviewViewport> OwnerViewport;
};

/**
 * 技能时间轴编辑器的 3D 预览视口控件：
 * - 加载技能蒙太奇对应的角色骨骼网格（自动回退至 Manny）与黑魔伤武器网格（完整还原三锚点 Weapon_* 曲线）
 * - 实时同步时间轴 Scrub 与 Play/Pause 姿态、根运动位移预览、特效与音效触发
 * - 默认在前方 250cm 放置可调距离木桩，并实时绘制近战判定框与命中反馈
 */
class SCombatAbilityPreviewViewport : public SEditorViewport
{
public:
	SLATE_BEGIN_ARGS(SCombatAbilityPreviewViewport) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UCombatAbilityDefinition>, AbilityDefinition)
		SLATE_EVENT(FSimpleDelegate, OnPlaybackTimeChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SCombatAbilityPreviewViewport() override;

	void RefreshPreviewAssets();
	void SetPreviewTime(float InTimeSeconds, bool bTriggerAudioAndVFX = false);
	float GetPreviewTime() const { return CurrentTime; }

	void SetPlaying(bool bInPlaying);
	bool IsPlaying() const { return bIsPlaying; }
	void TogglePlay() { SetPlaying(!bIsPlaying); }
	void ResetPreview();
	void FocusCamera();

	void SetShowHitboxes(bool bInShow) { bShowHitboxes = bInShow; }
	bool GetShowHitboxes() const { return bShowHitboxes; }
	void SetShowDummy(bool bInShow);
	bool GetShowDummy() const { return bShowDummy; }
	void SetDummyDistance(float InDistanceCm);
	float GetDummyDistance() const { return DummyDistanceCm; }
	void SetPreviewRootMotion(bool bInEnable);
	bool GetPreviewRootMotion() const { return bPreviewRootMotion; }

	// 供 ViewportClient 与自动化测试查询状态
	UCombatAbilityDefinition* GetAbilityDefinition() const { return AbilityDef.Get(); }
	USkeletalMeshComponent* GetAttackerMeshComponent() const { return AttackerMeshComp; }
	USkeletalMeshComponent* GetDummyMeshComponent() const { return DummyMeshComp; }
	UStaticMeshComponent* GetWeaponMeshComponent() const { return WeaponMeshComp; }
	FVector GetAttackerWorldOrigin() const;
	void AdvancePlayback(float DeltaSeconds);

protected:
	virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override;

private:
	UAnimSequence* ResolvePrimaryAnimSequence(float& OutSectionStart, float& OutSectionEnd) const;
	void UpdatePoseAtTime(float TimeSeconds);
	void UpdateWeaponTransformFromCurves(const UAnimSequence* Seq, float AnimTime);
	void UpdatePreviewVFXAndAudio(float PrevTime, float NewTime, bool bAllowAudio);
	void ClearPreviewVFX();

	TWeakObjectPtr<UCombatAbilityDefinition> AbilityDef;
	FSimpleDelegate OnPlaybackTimeChanged;

	TUniquePtr<FAdvancedPreviewScene> PreviewScene;
	TSharedPtr<FCombatAbilityViewportClient> ViewportClient;

	TObjectPtr<USkeletalMeshComponent> AttackerMeshComp = nullptr;
	TObjectPtr<UStaticMeshComponent> WeaponMeshComp = nullptr;
	TObjectPtr<USkeletalMeshComponent> DummyMeshComp = nullptr;
	TMap<int32, TObjectPtr<UNiagaraComponent>> ActivePreviewVFX;

	float CurrentTime = 0.0f;
	float DummyDistanceCm = 250.0f;
	bool bIsPlaying = false;
	bool bShowHitboxes = true;
	bool bShowDummy = true;
	bool bPreviewRootMotion = true;
};
