"""One-time additive migration. Only GA class defaults are saved. Validate in a fresh process."""
import re
import unreal as u

# Identity is for GAS ability matching. State.Traversal.Action.* is the avatar's active state.
IDENTITY = {
    "PlumPole": "Ability.SpecialMove.Pole",
    "Ladder": "Ability.SpecialMove.ClimLadder",
    "Wall": "Ability.SpecialMove.Mantle",
    "SideWallRun": "Ability.Action.Hun.SpecialMove.SideRunning",
    "DownSlide": "Ability.SpecialMove.DownSliding",
    "SlopeSlide": "Ability.SpecialMove.SlopeSlide",
    "Gap": "Ability.Action.Hun.ShachiAbility.ShachiHook.HookMove",
    "RopeSwing": "Ability.SpecialMove.RopeSwing",
}

OWNED = {"CharacterState.Forbid.Combat", "CharacterState.Forbid.WeaponSwitch",
         "State.Traversal.Active", "CharacterState.Forbid.Move",
         "CharacterState.Forbid.Jump", "CharacterState.AbilityState.Dash.Forbid"}
BLOCKED = {"Combat.State.Active", "State.Traversal.Active", "CharacterState.Forbid.Traversal"}
POLE_BLOCKS = {
    "Ability.Action.Stance", "Ability.Action.Hun.ShachiAbility",
    "Ability.Action.Hun.Weapon.Switch", "Ability.Action.Hun.UseItem", "Ability.Action.Hun.AirDash",
}


def read_tags(obj, field):
    text = obj.get_editor_property(field).export_text()
    result = set(re.findall(r'TagName="([^"]+)"', text))
    if "TagName=" in text and not result:
        raise ValueError(f"Unknown container syntax in {field}: {text}")
    return result


def container(values):
    result = u.GameplayTagContainer()
    items = ",".join('(TagName="' + tag + '")' for tag in sorted(values))
    result.import_text("(GameplayTags=(" + items + "))")
    if set(re.findall(r'TagName="([^"]+)"', result.export_text())) != values:
        raise ValueError("Tag dictionary mismatch " + result.export_text())
    return result


def process(write=False, names=None):
    changed = 0
    for name, identity in IDENTITY.items():
        if names is not None and name not in names:
            continue
        bp = u.EditorAssetLibrary.load_asset(f"/Game/Traversal/{name}/GA_{name}")
        obj = u.get_default_object(bp.generated_class())
        state = "State.Traversal.Action." + name
        required = dict(ability_tags={identity}, activation_owned_tags=OWNED | {state},
                        activation_blocked_tags=BLOCKED)
        if name == "PlumPole":
            required["block_abilities_with_tag"] = POLE_BLOCKS
        updates = {}
        for field, tags in required.items():
            current = read_tags(obj, field)
            if field == "activation_owned_tags":
                other = {x for x in current if x.startswith("State.Traversal.Action.") and x != state}
                if other:
                    raise ValueError(f"{name}: conflicting identity {other}")
            if not tags <= current:
                if not write:
                    raise ValueError(f"{name}.{field}: missing {tags - current}")
                updates[field] = container(current | tags)
        if updates:
            obj.set_editor_properties(updates)
            u.BlueprintEditorLibrary.compile_blueprint(bp)
            obj = u.get_default_object(bp.generated_class())
            for field, tags in required.items():
                assert tags <= read_tags(obj, field), (name, field)
            assert u.EditorAssetLibrary.save_loaded_asset(bp, False)
            changed += 1
        u.log(f"TRAVERSAL_TAGS {name} {state}")
    u.log(f"TAG_POLICY_OK changed={changed}")


if __name__ == "__main__":
    process(write=True)
