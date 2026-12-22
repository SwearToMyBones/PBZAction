"""Bake editable Manny arm clips from the project's retargeted recovery poses.
Run in the UE Editor commandlet. Existing edited assets require an explicit rebuild.
"""
import os
import unreal as u

sources = {
    "HeiMoShang": "HeiMoShang_A",
    "ChiRen": "ChiRen_Attack_A",
    "BaiYing": "BaiYing_A",
    "BaiShanFengLeiJian": "BaiShanDual_Attack_A",
    "JueYing": "DoubleBlade_Light_A01",
    "ZhanMaBlade": "WangMingZhanMaDao_Attack_A",
}
folder = "/Game/Combat/Animations/Transfers"
lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
editor = u.WeaponAnimationTools
manny = lib.load_asset("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple")
blueprint = lib.load_asset("/Game/PlumPole/Animations/ABP_PlumPoleManny")
assert blueprint and manny
lib.make_directory(folder)
rebuild = os.getenv("REBAKE_WEAPON_TRANSFERS") == "1"
pending = []
for name, suffix in sources.items():
    src = lib.load_asset(f"/Game/Combat/Animations/Manny_A_Hun_{suffix}")
    weapon = lib.load_asset(f"/Game/Combat/Data/Weapons/DA_Weapon_{name}")
    assert src and weapon and src.get_editor_property("skeleton") == manny.skeleton, name
    for stow, action, field in [(True, "Sheathe", "sheathe_animation"), (False, "Draw", "draw_animation")]:
        key = f"AS_Manny_{name}_{action}"
        path = f"{folder}/{key}"
        exists = lib.does_asset_exist(path)
        if exists:
            clip = lib.load_asset(path)
        else:
            factory = u.AnimSequenceFactory()
            factory.target_skeleton = manny.skeleton
            factory.preview_skeletal_mesh = manny
            clip = tools.create_asset(key, folder, u.AnimSequence, factory)
        assert clip and clip.get_editor_property("skeleton") == manny.skeleton, path
        if not exists or rebuild:
            assert editor.bake_transfer(src, clip, weapon, stow), path
            pending.append(clip)
        current = weapon.get_editor_property(field)
        if not current or current == clip:
            weapon.set_editor_property(field, clip)
        u.log(f"TRANSFER {name} {action}")
    pending.append(weapon)
assert editor.install_transition_layer(blueprint), "Cannot find a direct DefaultSlot -> Output Pose connection"
for obj in pending + [blueprint]:
    assert lib.save_loaded_asset(obj, False), obj.get_name()
u.log("TRANSFER_BAKE_OK")
