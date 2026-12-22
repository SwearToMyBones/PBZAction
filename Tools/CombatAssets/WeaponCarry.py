"""Add Manny carry poses to existing weapon definitions once. Keep artist edits."""
import unreal as u

# spine_03 local space, cm. Position the guard, not the mesh centre.
# Each tuple is (up, forward, right, roll). Crossed swords use separate layers.
POSES = {
    "HeiMoShang": ((33, -19, 23, 126),),
    "ChiRen": ((37, -21, 47, 142),),
    "BaiYing": ((34, -21, 46, 142),),
    "ZhanMaBlade": ((30, -25, 38, 142),),
    "JueYing": ((25, -19, 20, 130), (25, -24, -20, 50)),
    "BaiShanFengLeiJian": ((27, -19, 24, 130), (27, -25, -24, 50)),
}


def pose(x, y, z, roll):
    result = u.Transform()
    result.set_editor_property("translation", u.Vector(x, y, z))
    result.set_editor_property("rotation", u.Rotator(roll=roll, pitch=0, yaw=90).quaternion())
    return result


def apply_defaults(weapon, key):
    if key not in POSES or str(weapon.get_editor_property("carry_socket")) != "None":
        return False
    grips = POSES[key]
    assert bool(weapon.get_editor_property("left_hand_mesh")) == (len(grips) == 2), key
    weapon.set_editor_property("carry_socket", "spine_03")
    weapon.set_editor_property("right_carry_transform", pose(*grips[0]))
    if len(grips) == 2:
        weapon.set_editor_property("left_carry_transform", pose(*grips[1]))
    return True


if __name__ == "__main__":
    lib = u.EditorAssetLibrary
    for name in POSES:
        path = f"/Game/Combat/Data/Weapons/DA_Weapon_{name}"
        if lib.does_asset_exist(path):
            obj = lib.load_asset(path)
            if apply_defaults(obj, name):
                assert lib.save_loaded_asset(obj, False)
                u.log(f"CARRY_SAVED {name}")
