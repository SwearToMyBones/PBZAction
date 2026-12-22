#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraph.h"
#include "Combo/CombatComboTypes.h"
#include "GameplayTagContainer.h"
#include "CombatComboGraph.generated.h"

class UCombatComboConfig;
class UCombatComboGraphNode_State;
class UCombatComboGraphNode_Reference;
class UCombatComboGraphNode_Transition;
class UCombatComboGraphNode_Base;

/**
 * 可视化连招树 UEdGraph：
 * 与 UCombatComboConfig::NodesTable (DT_ComboDefinitions) 双向同步：
 * - RebuildFromComboConfig(): 读取 DT 全部行，自动将回环边折叠为紫色 Reference 节点
 * - SyncToDataTable(): 将节点位置、属性、正式连线与 Reference 目标完整回写至 DT_ComboDefinitions
 * - AutoLayoutTree(): 分层无重叠自动树形排版（左到右展开）
 */
UCLASS()
class PBZCOMBATEDITOR_API UCombatComboGraph : public UEdGraph
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TObjectPtr<UCombatComboConfig> ComboConfig = nullptr;

	/** 从 ComboConfig->NodesTable 重建完整连招树图（含自动引用节点折叠）。 */
	void RebuildFromComboConfig(bool bForceAutoLayout = false);

	/** 将当前节点图反向同步写入 ComboConfig->NodesTable (DT_ComboDefinitions)。 */
	bool SyncToDataTable();

	/** 分层树形自动排版（Entry 在最左，轻击主干/重击分支/重击主干/特殊招式清晰分排，紫色引用紧跟父节点右侧）。 */
	void AutoLayoutTree();

	/** 创建新技能节点并可选同步回 DT。 */
	UCombatComboGraphNode_State* CreateSkillNode(
		FName RowName, FGameplayTag ComboTag, FGameplayTag AbilityTag, const FVector2D& Pos, bool bIsEntry = false);

	/** 创建紫色引用节点。 */
	UCombatComboGraphNode_Reference* CreateReferenceNode(FGameplayTag TargetComboTag, const FVector2D& Pos);

	/** 在 PrevState 与 NextNode 之间创建/复用跳转边节点并追加一条 Transition 规则。 */
	UCombatComboGraphNode_Transition* ConnectNodes(
		UCombatComboGraphNode_State* PrevState, UCombatComboGraphNode_Base* NextNode, const FCombatComboTransition& Transition);

	/** 查找指定 ComboTag 对应的正式状态节点。 */
	UCombatComboGraphNode_State* FindStateNodeByTag(FGameplayTag ComboTag) const;

	/** 刷新每个节点上的循环预设徽标与跳转边中点坐标。 */
	void RefreshVisualMetadata();

	/** 更新所有节点与跳转边的 PIE 实时高亮标记。 */
	void UpdatePIEHighlight(FGameplayTag ActiveNodeTag, FGameplayTag LastFromTag, FGameplayTag LastToTag, bool bRecentTransition);

private:
	int32 NextReferenceCounter = 1;
};
