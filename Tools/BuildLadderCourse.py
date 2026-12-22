"""Build only the Ladder test lane from saved content."""

import unreal as u

lib = u.EditorAssetLibrary
bp = lib.load_asset("/Game/Ladder/BP_TrainingLadder")

levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
assert levels.load_level("/Game/Traversal/Maps/L_TraversalTest")
placed = next(
    (
        a
        for a in actors.get_all_level_actors()
        if isinstance(a, u.LadderActor) and a.get_actor_label() == "Training Ladder"
    ),
    None,
)
training_position = u.Vector(0, 1100, 0)
created = []
if not placed:
    placed = actors.spawn_actor_from_class(
        bp.generated_class(), training_position, u.Rotator(yaw=90)
    )
    placed.set_actor_label("Training Ladder")
    placed.set_editor_property("rung_spacing", 49.5)
    placed.set_editor_property("steps", 28)
    created.append(placed)
# A second instance shares the same gait, rail spacing and entry rules.
long_tag = u.Name("ExtendedTrainingLadder")
extended = next((actor for actor in actors.get_all_level_actors()
                 if isinstance(actor, u.LadderActor) and long_tag in actor.tags), None)
if not extended:
    extended = actors.spawn_actor_from_class(bp.generated_class(), u.Vector(-1000, 1100, 0), u.Rotator(yaw=90))
    created.append(extended)
    extended.set_actor_label("Extended Training Ladder")
    extended.set_editor_property("tags", [*extended.tags, long_tag])
    extended.set_editor_property("steps", 42)
    extended.set_editor_property("rung_spacing", placed.get_editor_property("rung_spacing"))

wood = lib.load_asset("/Game/Ladder/M_LadderWood")
deck_material = lib.load_asset("/Game/PlumPole/Materials/M_PlumPoleOchre")
for ladder in created:
    for prop, mat in (("rails", wood), ("rungs", wood), ("deck", deck_material)):
        component = ladder.get_editor_property(prop)
        if component.get_material(0) != mat:
            ladder.modify()
            component.modify()
            component.set_material(0, mat)
if u.EditorLoadingAndSavingUtils.get_dirty_map_packages():
    assert levels.save_current_level()
for ladder in (placed, extended):
    u.log(f"LADDER_READY {ladder.get_actor_label()} steps={ladder.get_editor_property('steps')} at {ladder.get_actor_location()}")
