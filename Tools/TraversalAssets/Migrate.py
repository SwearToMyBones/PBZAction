"""One-way migration from the saved BP. Re-running verifies existing bindings without rewriting profiles."""
import unreal as u
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from TraversalTags import process as configure_tags

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
bp = lib.load_asset("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter")
owner = u.get_default_object(bp.generated_class())
actions = dict(Wall="wall_traversal", SideWallRun="side_wall_run", DownSlide="down_slide",
               SlopeSlide="slope_slide", RopeSwing="rope_swing", Ladder="ladder_traversal",
               Gap="gap_traversal", PlumPole="plum_pole_traversal")
dirty = False


def profile_for(name, component):
    current = component.get_editor_property("motion_profile")
    folder = "/Game/Traversal/" + name
    asset = "DA_" + name + "Motion"
    path = folder + "/" + asset
    if current:
        return current
    old = component.get_editor_property("motions")
    assert len(old), name
    if lib.does_asset_exist(path):
        profile = lib.load_asset(path)
    else:
        cls = getattr(u, name + "MotionProfile")
        factory = u.DataAssetFactory()
        factory.set_editor_property("data_asset_class", cls)
        profile = tools.create_asset(asset, folder, cls, factory)
        profile.set_editor_property("motions", old)
        if name == "Wall":
            rules = []
            for lo, hi, platform, stand, run, prefix in [
                (80, 150, False, 145, 310, "Vault"), (80, 150, True, 145, 310, "Low"),
                (150, 265, True, 145, 310, "High"), (265, 480, True, 170, 460, "UpMid"),
                (480, 780, True, 170, 460, "UpHigh")
            ]:
                rule = u.WallTraversalRule()
                rule.set_editor_properties(dict(min_height=lo, max_height=hi, platform=platform,
                    stand_distance=stand, run_distance=run, stand_clip=prefix+"Stand", run_clip=prefix+"Run"))
                rules.append(rule)
            profile.set_editor_property("rules", rules)
        assert lib.save_loaded_asset(profile, False)
    saved = profile.get_editor_property("motions")
    assert len(old) == len(saved)
    for key, clip in old.items():
        assert saved[key].export_text() == clip.export_text(), (name, key)
    return profile


for name, field in actions.items():
    component = owner.get_editor_property(field)
    if name not in ("Ladder", "PlumPole", "Gap"):
        profile = profile_for(name, component)
        clips = profile.get_editor_property("motions")
        assert len(clips)
        for key, clip in clips.items():
            assert clip.get_editor_property("animation") and len(clip.get_editor_property("samples")) >= 2, key
        if not component.get_editor_property("motion_profile"):
            component.set_editor_property("motion_profile", profile)
            component.set_editor_property("motions", {})
            dirty = True
        u.log("PROFILE_OK %s keys=%d" % (name, len(clips)))
    folder = "/Game/Traversal/" + name
    asset = "GA_" + name
    path = folder + "/" + asset
    if lib.does_asset_exist(path):
        ability = lib.load_asset(path)
    else:
        factory = u.BlueprintFactory()
        factory.set_editor_property("parent_class", u.TraversalGameplayAbility)
        ability = tools.create_asset(asset, folder, u.Blueprint, factory)
        u.BlueprintEditorLibrary.compile_blueprint(ability)
        assert lib.save_loaded_asset(ability, False)
        configure_tags(write=True, names={name})
    current = component.get_editor_property("ability_class")
    if current == u.TraversalGameplayAbility.static_class():
        component.set_editor_property("ability_class", ability.generated_class())
        dirty = True
    u.log("GAS_BIND %s %s" % (name, component.get_editor_property("ability_class").get_name()))
if dirty:
    assert lib.save_loaded_asset(bp, False)
u.log("TRAVERSAL_MIGRATION_OK dirty=%s" % dirty)
