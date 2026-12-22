"""Create editable presentation assets once. Never replace existing artwork."""
import unreal as u

lib = u.EditorAssetLibrary
folder = "/Game/Traversal/Presentation"


def ring():
    path = folder + "/Meshes/SM_Ring"
    if not lib.does_asset_exist(path):
        mesh = u.DynamicMesh()
        u.GeometryScript_Primitives.append_torus(mesh, u.GeometryScriptPrimitiveOptions(),
            u.Transform(), u.GeometryScriptRevolveOptions(), 30.0, 3.5, 32, 8,
            u.GeometryScriptPrimitiveOriginMode.CENTER)
        u.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(
            mesh, path, u.GeometryScriptCreateNewStaticMeshAssetOptions())
        assert lib.save_asset(path, False)
    result = lib.load_asset(path)
    assert result
    return result


def system(template, name):
    target = folder + "/FX/" + name
    if not lib.does_asset_exist(target):
        source = u.load_asset("/Niagara/DefaultAssets/Templates/Systems/" + template)
        assert source, template
        asset = lib.duplicate_loaded_asset(source, target)
        assert asset and lib.save_loaded_asset(asset, False)
    return lib.load_asset(target)


mesh = ring()
dust = system("FountainLightweight", "NS_SandTrail")
sparks = system("DirectionalBurstLightweight", "NS_SurfaceContact")
u.log("PRESENTATION_READY")


player = lib.load_asset("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter")
point = lib.load_asset("/Game/Gap/BP_GapTraversalPoint")
defaults = u.get_default_object(player.generated_class())
changed = set()
for field, system_asset in (("sand_trail", dust), ("surface_contact", sparks)):
    component = defaults.get_editor_property(field)
    if not component.get_editor_property("asset"):
        component.set_editor_property("asset", system_asset)
        changed.add(player)
for obj, field in ((defaults, "gap_tether"), (u.get_default_object(point.generated_class()), "marker")):
    component = obj.get_editor_property(field)
    old = component.get_editor_property("static_mesh")
    if not old or old.get_path_name() == "/Engine/BasicShapes/Cube.Cube":
        component.set_editor_property("static_mesh", mesh)
        changed.add(player if field == "gap_tether" else point)
for bp in changed:
    assert lib.save_loaded_asset(bp, False)
u.log("PRESENTATION_BOUND")
