#include "Abilities/TraversalTags.h"

namespace TraversalTags
{
    UE_DEFINE_GAMEPLAY_TAG_COMMENT(Active, "State.Traversal.Active", "All active terrain abilities own this lock.");
    UE_DEFINE_GAMEPLAY_TAG_COMMENT(BlockWeaponSwitch, "CharacterState.Forbid.WeaponSwitch", "Block equipment changes from any source.");
    UE_DEFINE_GAMEPLAY_TAG_COMMENT(BlockTraversal, "CharacterState.Forbid.Traversal", "Block new traversal requests, including automatic entries.");
    UE_DEFINE_GAMEPLAY_TAG_COMMENT(BlockInteract, "CharacterState.Forbid.Interact", "Suppress manual interaction and its prompt, including wall switches.");
    UE_DEFINE_GAMEPLAY_TAG_COMMENT(BlockMove, "CharacterState.Forbid.Move", "Suppress ordinary locomotion only. Keep traversal steering.");
    UE_DEFINE_GAMEPLAY_TAG_COMMENT(BlockJump, "CharacterState.Forbid.Jump", "Suppress ordinary Jump. Local jump-outs are independent.");
    UE_DEFINE_GAMEPLAY_TAG_COMMENT(BlockDash, "CharacterState.AbilityState.Dash.Forbid", "Suppress ground dash requests. Keep pole follow-ups.");
    UE_DEFINE_GAMEPLAY_TAG_COMMENT(Pole, "State.Traversal.Action.PlumPole", "The pole ability owns local movement and follow-up commands.");
    UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ladder, "State.Traversal.Action.Ladder", "A ladder traversal is in progress.");
}
