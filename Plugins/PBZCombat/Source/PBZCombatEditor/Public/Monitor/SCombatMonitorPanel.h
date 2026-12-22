#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class AActor;
class SVerticalBox;

/**
 * 独立调试监控面板：PBZ Combat Monitor（菜单 工具 -> PBZ Combat Monitor 打开）。
 * 运行 PIE 时自动发现场景内全部挂载战斗组件的角色（主角 / 木桩 / 敌人），实时展示：
 *  - 生命（Health）与架势（Posture）动态进度条
 *  - 第 1 层 InputResolver 最近仲裁意图
 *  - 第 2 层 ComboComponent 当前连招节点、激活技能、预输入缓冲、开放窗口徽标与跳转历史记录
 *  - 宿主 ASC 全部激活中的 GameplayTags
 */
class PBZCOMBATEDITOR_API SCombatMonitorPanel : public SCompoundWidget
{
public:
	static const FName TabId;

	SLATE_BEGIN_ARGS(SCombatMonitorPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	void RefreshMonitorSnapshot();
	void SelectActorByIndex(int32 Index);

private:
	void GatherCombatActors(TArray<TWeakObjectPtr<AActor>>& OutActors) const;

	TSharedPtr<SVerticalBox> ActorButtonsHost;
	TSharedPtr<SVerticalBox> SnapshotBodyHost;
	TArray<TWeakObjectPtr<AActor>> CachedActors;
	TWeakObjectPtr<AActor> SelectedActor;
	TArray<FString> TransitionLog;
	double LastLoggedTransitionTime = -100.0;
	float RefreshAccumulator = 0.0f;
};
