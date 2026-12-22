"""Install default input assets once. Preserve existing map keys and player overrides."""
import unreal as u

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
folder = "/Game/Traversal/Input"


def get_or_create(name, cls, factory):
    path = folder + "/" + name
    if lib.does_asset_exist(path):
        return lib.load_asset(path)
    asset = tools.create_asset(name, folder, cls, factory)
    assert asset and lib.save_loaded_asset(asset, False)
    return asset


mapping = {
    "Interact": ["E"],
    "ToggleLionHead": ["H"],
    "PoleAttack": ["LeftMouseButton", "RightMouseButton"],
    "PoleDash": ["LeftShift", "Gamepad_LeftShoulder"],
}
actions = {key: get_or_create("IA_" + key, u.InputAction, u.InputAction_Factory()) for key in mapping}
if not lib.does_asset_exist(folder + "/IMC_Traversal"):
    context = tools.create_asset("IMC_Traversal", folder, u.InputMappingContext, u.InputMappingContext_Factory())
    for key, keys in mapping.items():
        for value in keys:
            button = u.Key()
            button.import_text(value)
            assert button.export_text() == value, button.export_text()
            context.map_key(actions[key], button)
    assert lib.save_loaded_asset(context, False)
else:
    context = lib.load_asset(folder + "/IMC_Traversal")
controller = lib.load_asset("/Game/PlumPole/Blueprints/BP_PlumPolePlayerController")
defaults = u.get_default_object(controller.generated_class())
contexts = list(defaults.get_editor_property("default_mapping_contexts"))
if context not in contexts:
    defaults.set_editor_property("default_mapping_contexts", contexts + [context])
    assert lib.save_loaded_asset(controller, False)
u.log("INPUT_ASSETS_READY")

player = lib.load_asset("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter")
owner = u.get_default_object(player.generated_class())
changed = False
for name, field in zip(mapping, ["interact_action","toggle_lion_head_action","pole_attack_action","pole_dash_action"]):
    if not owner.get_editor_property(field):
        owner.set_editor_property(field, actions[name])
        changed = True
if changed:
    assert lib.save_loaded_asset(player, False)
u.log("INPUT_BOUND")
