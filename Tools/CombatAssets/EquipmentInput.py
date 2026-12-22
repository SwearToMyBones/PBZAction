"""UE editor migration. Create missing equipment actions, preserve existing user bindings."""
import sys
from pathlib import Path
import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "TraversalAssets"))
from TraversalTags import process as traversal_policy

LIB = u.EditorAssetLibrary
FOLDER = "/Game/Combat/Input"
PLAYER = "/Game/Traversal/Blueprints/BP_PBZPlayerCharacter"
CONTROLLER = "/Game/PlumPole/Blueprints/BP_PlumPolePlayerController"


def load(path):
    asset = LIB.load_asset(path)
    if not asset:
        raise RuntimeError(path)
    return asset


def defaults(bp):
    return u.get_default_object(bp.generated_class())


# These actions share keys with pole follow-ups in IMC_Traversal. The combat
# context has higher priority, but the active GAS ability decides who may act.
SHARED_ACTIONS = ("IA_Combat_Light", "IA_Combat_Heavy", "IA_Combat_Dodge")


def install():
    tools = u.AssetToolsHelpers.get_asset_tools()
    actions = []
    keys = ["One", "Two", "Three", "Four", "Five", "Six", "Tab"]
    for index, key in enumerate(keys, start=1):
        name = "IA_CycleWeapon" if key == "Tab" else f"IA_WeaponSlot_{index}"
        if not LIB.does_asset_exist(f"{FOLDER}/{name}"):
            action = tools.create_asset(name, FOLDER, u.InputAction, u.InputAction_Factory())
            assert action and LIB.save_loaded_asset(action, False)
        actions.append(load(f"{FOLDER}/{name}"))

    if not LIB.does_asset_exist(f"{FOLDER}/IMC_Equipment"):
        context = tools.create_asset("IMC_Equipment", FOLDER, u.InputMappingContext, u.InputMappingContext_Factory())
        for action, name in zip(actions, keys):
            key = u.Key()
            key.import_text(name)
            assert key.export_text() == name
            context.map_key(action, key)
        assert LIB.save_loaded_asset(context, False)
    else:
        context = load(f"{FOLDER}/IMC_Equipment")

    controller = load(CONTROLLER)
    contexts = list(defaults(controller).get_editor_property("default_mapping_contexts"))
    if context not in contexts:
        defaults(controller).set_editor_property("default_mapping_contexts", contexts + [context])
        assert LIB.save_loaded_asset(controller, False)

    player = load(PLAYER)
    owner = defaults(player)
    changes = {}
    if not owner.get_editor_property("weapon_slot_actions"):
        changes["weapon_slot_actions"] = actions[:-1]
    if not owner.get_editor_property("cycle_weapon_action"):
        changes["cycle_weapon_action"] = actions[-1]
    if changes:
        owner.set_editor_properties(changes)
        u.BlueprintEditorLibrary.compile_blueprint(player)
        assert LIB.save_loaded_asset(player, False)
    for name in SHARED_ACTIONS:
        action = load(f"{FOLDER}/{name}")
        if action.get_editor_property("consume_input"):
            action.set_editor_property("consume_input", False)
            assert LIB.save_loaded_asset(action, False)
            u.log("SHARED_ACTION " + name)
    traversal_policy(write=True)


def validate():
    context = load(f"{FOLDER}/IMC_Equipment")
    assert context in list(defaults(load(CONTROLLER)).get_editor_property("default_mapping_contexts"))
    owner = defaults(load(PLAYER))
    slots = list(owner.get_editor_property("weapon_slot_actions"))
    weapons = list(owner.get_editor_property("weapon_loadout"))
    cycle = owner.get_editor_property("cycle_weapon_action")
    assert slots and cycle and all(slots) and len(set(slots + [cycle])) == len(slots) + 1
    assert weapons and all(w and w.get_editor_property("combo_config") for w in weapons)
    for name in SHARED_ACTIONS:
        assert not load(f"{FOLDER}/{name}").get_editor_property("consume_input"), name
    traversal_policy(write=False)
    u.log(f"EQUIPMENT_VALIDATED weapons={len(weapons)} actions={len(slots)}")


if __name__ == "__main__":
    install()
    validate()
