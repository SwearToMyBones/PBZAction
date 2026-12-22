"""Read-only authoring checks. Run in a new UE process after saving the Blueprint."""
import unreal as u
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from TraversalTags import process as validate_tags

def load(path):
    return u.EditorAssetLibrary.load_asset(path)


def defaults(path):
    return u.get_default_object(load(path).generated_class())


def get(obj, name):
    value = obj.get_editor_property(name)
    assert value is not None, (obj.get_name(), name)
    return value


def validate():
    owner = defaults("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter")
    seen = set()
    for field in ("wall_traversal", "side_wall_run", "down_slide", "rope_swing", "slope_slide",
                  "gap_traversal", "plum_pole_traversal", "ladder_traversal"):
        comp = get(owner, field)
        cls = get(comp, "ability_class")
        assert cls != u.TraversalGameplayAbility.static_class() and cls.get_name() not in seen, field
        seen.add(cls.get_name())
        profile = get(comp, "profile" if field in ("gap_traversal", "ladder_traversal") else "motion_profile")
        u.log("BINDING_OK %s %s %s" % (field, cls.get_name(), profile.get_name()))
        if field in ("gap_traversal", "plum_pole_traversal", "ladder_traversal"):
            continue
        motions = get(profile, "motions")
        assert len(motions), field
        for key, clip in motions.items():
            assert get(clip, "animation") and len(get(clip, "samples")) >= 2, (field, key)
        if field == "wall_traversal":
            keys = {str(k) for k in motions.keys()}
            rules = get(profile, "rules")
            assert len(rules)
            ranges = {True: [], False: []}
            for rule in rules:
                lo, hi = get(rule, "min_height"), get(rule, "max_height")
                bucket = ranges[get(rule, "platform")]
                assert lo < hi and all(hi <= a or lo >= b for a, b in bucket), (lo, hi)
                bucket.append((lo, hi))
                for kind in ("stand", "run"):
                    assert str(get(rule, kind + "_clip")) in keys and get(rule, kind + "_distance") > 0
            window = get(profile, "lift_window")
            assert window.y > window.x
    for field in ("interact_action", "toggle_lion_head_action", "pole_attack_action", "pole_dash_action"):
        get(owner, field)
    controller = defaults("/Game/PlumPole/Blueprints/BP_PlumPolePlayerController")
    assert load("/Game/Traversal/Input/IMC_Traversal") in list(get(controller, "default_mapping_contexts"))
    for field in ("surface_contact", "sand_trail"):
        get(get(owner, field), "asset")
    for obj, field in ((owner, "gap_tether"), (defaults("/Game/Gap/BP_GapTraversalPoint"), "marker")):
        mesh = get(get(obj, field), "static_mesh")
        assert mesh.get_name() != "Cube", field
    validate_tags(write=False)
    u.log("TRAVERSAL_VALIDATED")


validate()
