"""Run after migration in a new editor process. Read-only."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from EquipmentInput import defaults, load, PLAYER, validate
from WeaponCarry import POSES

validate()
weapons = defaults(load(PLAYER)).get_editor_property("weapon_loadout")
for weapon in weapons:
    if weapon.get_name().removeprefix("DA_Weapon_") in POSES:
        assert str(weapon.get_editor_property("carry_socket")) != "None", weapon.get_name()
        for side in ("right", "left"):
            if weapon.get_editor_property(f"{side}_hand_mesh"):
                offset = weapon.get_editor_property(f"{side}_carry_transform").get_editor_property("translation")
                assert offset.length() > 0, weapon.get_name()
print(f"CARRY_VALIDATED count={len(weapons)}")
