#include "CombatTags.h"

namespace PBZCombatTags
{
	// 原始输入
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Source_Light, "CombatInput.Source.Light", "Raw light attack input source");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Source_Heavy, "CombatInput.Source.Heavy", "Raw heavy attack input source");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Source_Dodge, "CombatInput.Source.Dodge", "Raw dodge/dash input source");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Source_Guard, "CombatInput.Source.Guard", "Raw guard/parry input source");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Source_SkillE, "CombatInput.Source.SkillE", "Raw special skill E input source");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Source_Move, "CombatInput.Source.Move", "Raw movement input source");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Source_Jump, "CombatInput.Source.Jump", "Raw jump input source");

	// 仲裁意图
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Intent_Light, "CombatInput.Intent.Light", "Resolved light attack intent");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Intent_Heavy, "CombatInput.Intent.Heavy", "Resolved heavy attack intent");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Intent_Dodge, "CombatInput.Intent.Dodge", "Resolved dodge/dash intent");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Intent_Guard, "CombatInput.Intent.Guard", "Resolved guard/parry intent");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Intent_SkillE, "CombatInput.Intent.SkillE", "Resolved special skill E intent");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Intent_LightHeavy, "CombatInput.Intent.LightHeavy", "Resolved Light+Heavy chord intent");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Intent_Move, "CombatInput.Intent.Move", "Resolved move cancel intent");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input_Intent_Jump, "CombatInput.Intent.Jump", "Resolved jump cancel intent");

	// 连招根节点
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Combo_Node_Entry, "CombatCombo.Node.Entry", "Root idle entry node of combo state machine");

	// 技能时间轴窗口
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Combo_Window_Combo, "CombatCombo.Window.Combo", "Combo branch transition window");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Combo_Window_Preinput, "CombatCombo.Window.Preinput", "Preinput buffer collection window");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Combo_Window_AttackTurn, "CombatCombo.Window.AttackTurn", "Allowed character facing rotation window during attack");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Combo_Window_MovingCancel, "CombatCombo.Window.MovingCancel", "Recovery cancelable by movement input");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Combo_Window_DodgeCancel, "CombatCombo.Window.DodgeCancel", "Action cancelable by dodge input");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Combo_Window_HyperArmor, "CombatCombo.Window.HyperArmor", "Super armor / poise window");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Combo_Window_Parry, "CombatCombo.Window.Parry", "Perfect parry deflection window");

	// 战斗状态
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(BlockActivation, "CharacterState.Forbid.Combat", "Prevent new combat abilities while another system owns the actor.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Active, "Combat.State.Active", "Owned while a combat ability is executing");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_InAir, "Combat.State.InAir", "Character is currently airborne");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_AirAttackUsed, "Combat.State.AirAttackUsed", "Air attack already consumed during current jump");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Guarding, "Combat.State.Guarding", "Character is holding guard stance");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_GuardBroken, "Combat.State.GuardBroken", "Character posture depleted / guard broken");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_HitStun, "Combat.State.HitStun", "Character is in hit reaction stun");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_HyperArmor, "Combat.State.HyperArmor", "Character ignores light hit stagger");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Dead, "Combat.State.Dead", "Character health reached zero");

	// 战斗事件
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_GuardSuccess, "Combat.Event.GuardSuccess", "Triggered on successful perfect parry/deflect");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_GuardBreak, "Combat.Event.GuardBreak", "Triggered when posture reaches zero");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_HeavyHit, "Combat.Event.HeavyHit", "Triggered on heavy hit reaction");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_LightHit, "Combat.Event.LightHit", "Triggered on light hit reaction");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Death, "Combat.Event.Death", "Triggered when health reaches zero");

	// SetByCaller 伤害数据
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_HealthDamage, "Combat.Data.HealthDamage", "SetByCaller health damage magnitude");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_PostureDamage, "Combat.Data.PostureDamage", "SetByCaller posture/guard damage magnitude");
}
