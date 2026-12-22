"""Generic PBZ Weapon Showcase Video Encoder + Dense Visual QA Contact-Sheet Generator.
Usage:
  python Tools/CombatAssets/EncodeWeaponShowcase.py <WeaponKey> <DisplayName> <ScreenshotPrefix> <LogPath>
Outputs:
  - Reference/Manny_<WeaponKey>_Combat.mp4
  - Reference/qa_<weapon_lower>_grid1.jpg (Opening + Primary Combo Chain)
  - Reference/qa_<weapon_lower>_grid2.jpg (Dodge + Parry + Skill01 + UniqueSkill01)
  - Reference/qa_<weapon_lower>_air.jpg   (Dense Air Attack sequence)"""

import os
import re
import shutil
import subprocess as sp
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

root = Path(r"e:\dsh\PhantomZeroAction")
weapon_key = sys.argv[1]
display_name = sys.argv[2]
shot_prefix = sys.argv[3]
log_path = Path(sys.argv[4])

log = log_path.read_text(encoding="utf-8-sig")
assert "Result={Success}" in log, f"Test for {weapon_key} did not succeed in {log_path}!"

frame_meta = {}
pat = re.compile(
    rf"COMBAT_FRAME weapon={re.escape(weapon_key)} idx=(\d+) stage=(\d+) node=([^\s]+) active=([^\s]+) win=([^\s]+) dhp=(\d+) dp=(\d+) pp=(\d+)"
)
for m in pat.finditer(log):
    idx = int(m.group(1))
    frame_meta[idx] = {
        "stage": int(m.group(2)),
        "node": m.group(3),
        "active": m.group(4),
        "win": m.group(5),
        "dhp": int(m.group(6)),
        "dp": int(m.group(7)),
        "pp": int(m.group(8)),
    }

ids = sorted(frame_meta.keys())
assert ids, f"No COMBAT_FRAME telemetry found for {weapon_key} in {log_path}!"

STAGE_LABELS = {
    100: f"开场对峙 · Manny 重定向 PBZ【{display_name}】全套 GAS 连招实战",
    1:   f"1. 【{display_name}】主干派生连招 · Preinput 预输入 + MotionWarp 吸附",
    5:   f"2. DodgeCancel 闪避取消 → MovingCancel 流畅收招回 Entry",
    6:   f"3. 木桩完美弹反（Deflect_success_RM）· 零伤反弹玩家 35 点架势",
    65:  f"4. 【{display_name}】专属武技 Skill01（R 键）· 多段判定与重击顿帧",
    7:   f"5. 【{display_name}】轻+重组合必杀 UniqueSkill01（L+R 仲裁）",
    75:  f"6. 跃起滞空 State.InAir → 触发原版空中连招 AirAttackA",
    8:   f"6. 【{display_name}】空中翻身下劈 AirAttackA · 5x 重力砸地收尾",
}

ff = (
    os.environ.get("FFMPEG")
    or shutil.which("ffmpeg")
    or next((Path(os.environ["TEMP"]) / "pbz-video-deps").rglob("ffmpeg*.exe"))
)

shot_dir = root / "Saved/Screenshots/WindowsEditor"
sample_img = Image.open(shot_dir / f"{shot_prefix}{ids[0]:05d}.png")
W, H = sample_img.size

out = root / f"Saved/Manny_{weapon_key}_Combat.mp4"
font_title = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 20)
font_hud = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 16)
font_qa = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 14)

cmd = [
    str(ff), "-v", "error", "-y",
    "-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", f"{W}x{H}", "-framerate", "30",
    "-i", "-", "-an", "-c:v", "libx264", "-crf", "17", "-pix_fmt", "yuv420p", "-movflags", "+faststart",
    str(out),
]

annotated_frames = {}
with sp.Popen(cmd, stdin=sp.PIPE) as proc:
    for i in ids:
        p = shot_dir / f"{shot_prefix}{i:05d}.png"
        if not p.exists():
            continue
        im = Image.open(p).convert("RGB")
        draw = ImageDraw.Draw(im)
        meta = frame_meta[i]
        label = STAGE_LABELS.get(meta["stage"], f"{display_name} GAS 战斗演示")

        # Top-left stage banner
        tw = draw.textlength(label, font=font_title)
        draw.rounded_rectangle((16, 14, 42 + tw, 52), radius=6, fill=(18, 22, 30))
        draw.text((29, 19), label, font=font_title, fill=(255, 240, 190))

        # Bottom-left live GAS Combat telemetry card
        card_x, card_y = 16, H - 118
        draw.rounded_rectangle((card_x, card_y, card_x + 485, H - 14), radius=8, fill=(16, 20, 28))
        line1 = f"[{display_name}] Node: {meta['node']}  |  Ability: {meta['active']}"
        line2 = f"Windows: {meta['win']}"
        line3 = f"木桩生命: {meta['dhp']}/250   木桩架势: {meta['dp']}/100   玩家架势: {meta['pp']}/100"
        draw.text((card_x + 12, card_y + 10), line1, font=font_hud, fill=(120, 220, 255))
        draw.text((card_x + 12, card_y + 34), line2, font=font_hud, fill=(130, 240, 170))
        draw.text((card_x + 12, card_y + 58), line3, font=font_hud, fill=(255, 210, 130))

        bar_y = card_y + 84
        draw.rectangle((card_x + 12, bar_y, card_x + 222, bar_y + 10), fill=(55, 25, 28))
        hp_w = int(210 * max(0, min(250, meta["dhp"])) / 250)
        draw.rectangle((card_x + 12, bar_y, card_x + 12 + hp_w, bar_y + 10), fill=(235, 72, 72))
        draw.rectangle((card_x + 242, bar_y, card_x + 462, bar_y + 10), fill=(55, 48, 22))
        dp_w = int(220 * max(0, min(100, meta["dp"])) / 100)
        draw.rectangle((card_x + 242, bar_y, card_x + 242 + dp_w, bar_y + 10), fill=(245, 195, 65))

        proc.stdin.write(im.tobytes())
        annotated_frames[i] = im
    proc.stdin.close()
    assert proc.wait() == 0

dest = root / "Reference" / out.name
out.replace(dest)
print(f"ENCODED {dest} ({len(ids)} frames, {len(ids)/30.0:.1f}s, {W}x{H})")


def save_qa_grid(frame_ids, out_path: Path, cols: int = 4, cell_w: int = 480, cell_h: int = 270):
    if not frame_ids:
        return
    rows = (len(frame_ids) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * cell_w, rows * cell_h), (12, 14, 18))
    for k, fid in enumerate(frame_ids):
        im = annotated_frames.get(fid)
        if im is None:
            continue
        thumb = im.resize((cell_w, cell_h), Image.Resampling.LANCZOS)
        d = ImageDraw.Draw(thumb)
        meta = frame_meta[fid]
        badge = f"F{fid:03d} S{meta['stage']} {meta['node']}"
        d.rectangle((4, 4, 215, 26), fill=(0, 0, 0))
        d.text((8, 6), badge, font=font_qa, fill=(255, 235, 120))
        r, c = divmod(k, cols)
        sheet.paste(thumb, (c * cell_w, r * cell_h))
    sheet.save(out_path, quality=92)
    print(f"SAVED_QA_GRID {out_path} ({len(frame_ids)} frames)")


def sample_n(lst, n):
    if len(lst) <= n:
        return lst
    return [lst[round(i * (len(lst) - 1) / (n - 1))] for i in range(n)]


low = weapon_key.lower()
chain_ids = [i for i in ids if frame_meta[i]["stage"] in (100, 1)]
mid_ids = [i for i in ids if frame_meta[i]["stage"] in (5, 6, 65, 7)]
air_ids = [i for i in ids if frame_meta[i]["stage"] in (75, 8)]

save_qa_grid(sample_n(chain_ids, 16), root / f"Reference/qa_{low}_grid1.jpg", cols=4)
save_qa_grid(sample_n(mid_ids, 16), root / f"Reference/qa_{low}_grid2.jpg", cols=4)
save_qa_grid(sample_n(air_ids, 16), root / f"Reference/qa_{low}_air.jpg", cols=4)
