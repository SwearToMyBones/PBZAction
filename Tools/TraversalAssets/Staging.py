"""Only derived animation channels are refreshed, never the live profile or the player."""
import unreal as u


def stage(name, source, **fields):
    lib = u.EditorAssetLibrary
    dest = "/Game/Traversal/Generated/" + name + "/DA_" + name + "_Preview"
    if lib.does_asset_exist(dest):
        preview = lib.load_asset(dest)
    else:
        preview = lib.duplicate_asset(source, dest)
    if not preview:
        raise RuntimeError("Cannot stage " + source)
    for key, value in fields.items():
        preview.set_editor_property(key, value)
    if not lib.save_loaded_asset(preview, False):
        raise RuntimeError("Failed to save " + dest)
    u.log("Review generated animation data at " + dest)
