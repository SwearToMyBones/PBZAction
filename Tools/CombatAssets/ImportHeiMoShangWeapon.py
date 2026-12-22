"""UE 5.8 Editor script: Import real PBZ HeiMoShang StaticMesh GLB + PBR textures into
/Game/Combat/Weapons/HeiMoShang, build M_HeiMoShang material, inspect mesh local bounds
(to locate hilt, tip, and cutting edge axis), and measure SKM_Manny_Simple hand_r / weapon_r
bone axes in both ref pose and Hun_HeiMoShang_A mid-slash."""

from pathlib import Path
import json
import unreal as u

project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
glb_path = project / "Reference/PBZ_Models/_StaticMesh备用/黑魔伤_HeiMoShang/Hun_HeiMoShang_SM.glb"
tex_dir = project / "Reference/PBZ_Models/黑魔伤_HeiMoShang/Textures"
dst_dir = "/Game/Combat/Weapons/HeiMoShang"

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
lib.make_directory(dst_dir)

# 1. Import GLB StaticMesh if not already present
sm_assets = [a for p in lib.list_assets(dst_dir) if isinstance(a := lib.load_asset(p), u.StaticMesh)]
if not sm_assets:
    task = u.AssetImportTask()
    task.filename = str(glb_path)
    task.destination_path = dst_dir
    task.destination_name = "SM_HeiMoShang"
    task.automated = True
    task.replace_existing = True
    task.save = True
    tools.import_asset_tasks([task])
    sm_assets = [a for p in lib.list_assets(dst_dir) if isinstance(a := lib.load_asset(p), u.StaticMesh)]

assert sm_assets, f"No StaticMesh imported from {glb_path}"
sword_sm = sm_assets[0]
u.log(f"WEAPON_MESH={sword_sm.get_path_name()} count={len(sm_assets)}")

# 2. Import PBR textures if needed and ensure material looks crisp
def import_tex(png_name, asset_name):
    ap = f"{dst_dir}/{asset_name}"
    if lib.does_asset_exist(ap):
        return lib.load_asset(ap)
    src_png = tex_dir / png_name
    if not src_png.exists():
        return None
    t = u.AssetImportTask()
    t.filename = str(src_png)
    t.destination_path = dst_dir
    t.destination_name = asset_name
    t.automated = True
    t.replace_existing = True
    t.save = True
    tools.import_asset_tasks([t])
    return lib.load_asset(ap)

tex_bc = import_tex("T_NPC_MoTian_Sword_BC.png", "T_HeiMoShang_BC")
tex_n = import_tex("T_NPC_MoTian_Sword_N.png", "T_HeiMoShang_N")
tex_arm = import_tex("T_NPC_MoTian_Sword_ARM.png", "T_HeiMoShang_ARM")

mat_path = f"{dst_dir}/M_HeiMoShang"
if lib.does_asset_exist(mat_path):
    sword_mat = lib.load_asset(mat_path)
else:
    sword_mat = tools.create_asset("M_HeiMoShang", dst_dir, u.Material, u.MaterialFactoryNew())
    mel = u.MaterialEditingLibrary
    if tex_bc:
        s_bc = mel.create_material_expression(sword_mat, u.MaterialExpressionTextureSample, -380, -180)
        s_bc.texture = tex_bc
        mel.connect_material_property(s_bc, "RGB", u.MaterialProperty.MP_BASE_COLOR)
    if tex_arm:
        tex_arm.set_editor_property("srgb", False)
        lib.save_loaded_asset(tex_arm, False)
        s_arm = mel.create_material_expression(sword_mat, u.MaterialExpressionTextureSample, -380, 60)
        s_arm.texture = tex_arm
        s_arm.sampler_type = u.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
        mel.connect_material_property(s_arm, "R", u.MaterialProperty.MP_AMBIENT_OCCLUSION)
        mel.connect_material_property(s_arm, "G", u.MaterialProperty.MP_ROUGHNESS)
        mel.connect_material_property(s_arm, "B", u.MaterialProperty.MP_METALLIC)
    if tex_n:
        tex_n.set_editor_property("compression_settings", u.TextureCompressionSettings.TC_NORMALMAP)
        tex_n.set_editor_property("srgb", False)
        lib.save_loaded_asset(tex_n, False)
        s_n = mel.create_material_expression(sword_mat, u.MaterialExpressionTextureSample, -380, 320)
        s_n.texture = tex_n
        s_n.sampler_type = u.MaterialSamplerType.SAMPLERTYPE_NORMAL
        mel.connect_material_property(s_n, "RGB", u.MaterialProperty.MP_NORMAL)
    mel.recompile_material(sword_mat)
    lib.save_loaded_asset(sword_mat, False)

# Apply M_HeiMoShang to all static mesh material slots if needed
num_mats = len(sword_sm.get_editor_property("static_materials"))
for slot_i in range(num_mats):
    sword_sm.set_material(slot_i, sword_mat)
lib.save_loaded_asset(sword_sm, False)

# 3. Measure exact bounding box of SM_HeiMoShang!
b = sword_sm.get_bounding_box()
u.log(f"SWORD_BOUNDS min=({b.min.x:.2f},{b.min.y:.2f},{b.min.z:.2f}) max=({b.max.x:.2f},{b.max.y:.2f},{b.max.z:.2f}) size=({b.max.x-b.min.x:.2f},{b.max.y-b.min.y:.2f},{b.max.z-b.min.z:.2f})")

# 4. Inspect Manny's hand_r, weapon_r, index_01_r, pinky_01_r, thumb_01_r in AnimPose of Hun_HeiMoShang_A at t=0.45s (mid-slash) and t=0.0s!
anim_a = lib.load_asset("/Game/Combat/Animations/Manny_A_Hun_HeiMoShang_A")
anim_idle = lib.load_asset("/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle")
manny_sm = lib.load_asset("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple")

# Check existing sockets on Manny skeleton
skel = manny_sm.skeleton
u.log(f"MANNY_SKELETON={skel.get_path_name()}")

opts = u.AnimPoseEvaluationOptions()
for label, seq, t in [("IDLE_0", anim_idle, 0.0), ("ATTACKA_0", anim_a, 0.0), ("ATTACKA_SLASH", anim_a, 0.45)]:
    if not seq:
        continue
    pose = seq.get_anim_pose_at_time(t, opts)
    def wp(bn):
        try:
            xf = pose.get_bone_pose(bn, u.AnimPoseSpaces.WORLD)
            return xf
        except Exception:
            return None
    hr = wp("hand_r")
    wr = wp("weapon_r")
    la = wp("lowerarm_r")
    idx1 = wp("index_01_r")
    pnk1 = wp("pinky_01_r")
    mid1 = wp("middle_01_r")
    mid3 = wp("middle_03_r")
    if hr:
        inv_hr = hr.inverse()
        def loc(xf):
            if not xf: return "None"
            v = inv_hr.transform_location(xf.translation)
            return f"({v.x:.1f},{v.y:.1f},{v.z:.1f})"
        u.log(
            f"POSE[{label}] hand_r_in_world=({hr.translation.x:.1f},{hr.translation.y:.1f},{hr.translation.z:.1f}) | "
            f"local_in_hand_r: lowerarm={loc(la)} idx1={loc(idx1)} mid1={loc(mid1)} mid3={loc(mid3)} pinky1={loc(pnk1)} weapon_r={loc(wr)}"
        )
        if wr:
            rel_wr = wr.relative_to(hr)
            r = rel_wr.rotation.rotator()
            u.log(f"POSE[{label}] weapon_r_rel_hand_r loc=({rel_wr.translation.x:.1f},{rel_wr.translation.y:.1f},{rel_wr.translation.z:.1f}) rot=(P={r.pitch:.1f},Y={r.yaw:.1f},R={r.roll:.1f})")
            # Also check weapon_r axes in world space!
            u.log(f"POSE[{label}] weapon_r_world_axes X={wr.get_unit_axis(u.Axis.X)} Y={wr.get_unit_axis(u.Axis.Y)} Z={wr.get_unit_axis(u.Axis.Z)}")
        u.log(f"POSE[{label}] hand_r_world_axes X={hr.get_unit_axis(u.Axis.X)} Y={hr.get_unit_axis(u.Axis.Y)} Z={hr.get_unit_axis(u.Axis.Z)}")
