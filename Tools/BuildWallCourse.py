"""Build only the Wall test lane from saved content."""

import unreal as u

lib = u.EditorAssetLibrary
bp = lib.load_asset("/Game/Vault/BP_TraversalWall")

levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
assert levels.load_level("/Game/Traversal/Maps/L_TraversalTest")
labels = {a.get_actor_label() for a in actors.get_all_level_actors()}
for label, x, depth, height in [
    ("Vault - low wall", 0, 45, 100),
    ("Mantle - low deck", 700, 640, 100),
    ("Mantle - high deck", 1400, 640, 200),
    ("Mantle - 2.5m deck", 2100, 640, 250),
    ("UpRunning - 6m high wall", 3900, 640, 600),
]:
    if label not in labels:
        wall = actors.spawn_actor_from_class(
            bp.generated_class(), u.Vector(x, -1150 - depth / 2, height / 2)
        )
        wall.set_actor_label(label)
        wall.set_actor_scale3d(u.Vector(4, depth / 100, height / 100))
if u.EditorLoadingAndSavingUtils.get_dirty_map_packages():
    assert levels.save_current_level()
u.log("WALL_READY")
