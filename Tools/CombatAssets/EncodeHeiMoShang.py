"""Encode the Manny HeiMoShang GAS Combat showcase video with live combo/HP/Posture HUD overlay."""

from pathlib import Path
import os, re, shutil, subprocess as sp
from PIL import Image, ImageDraw, ImageFont

root = Path.cwd()
log_path = root / "Saved/Logs/HeiMoShangCombatVideo.log"
log = log_path.read_text(encoding="utf-8-sig")
assert "Result={Success}" in log, "PlayHeiMoShangArena did not succeed!"

# Parse per-frame telemetry emitted by FHeiMoShangArenaRoute
frame_meta = {}
for m in re.finditer(
    r"COMBAT_FRAME idx=(\d+) stage=(\d+) node=([^\s]+) active=([^\s]+) win=([^\s]+) dhp=(\d+) dp=(\d+) pp=(\d+)",
    log,
):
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
assert ids, "No COMBAT_FRAME telemetry found in log!"

STAGE_LABELS = {
    100: "开场对峙 · Manny 重定向 PBZ 黑魔伤全套 GAS 战斗系统",
    1:   "1. 轻击起手 AttackA · MotionWarp 吸附 + Preinput 预输入缓存",
    2:   "2. 预输入自动派生 AttackAA · 实时近战多帧判定命中木桩",
    3:   "3. 轻转重派生 AttackAAB → AttackAABB · 重击高架势削减 + HitStop",
    4:   "4. 重击收招终结 AttackAABB → DodgeCancel 窗口闪避取消",
    5:   "5. 闪避后撤 Dodge → MovingCancel 窗口无缝收招回 Entry",
    6:   "6. 木桩完美弹反（Deflect_success_RM）· 零伤反弹玩家 35 点架势",
    7:   "7. 轻+重组合键仲裁 → 必杀 UniqueSkill01（黑魔伤连斩）",
    75:  "8. 跃起滞空 State.InAir → 触发原版空中翻身下劈 AirAttackA",
    8:   "8. 滞空 State.InAir 分支 → 原版空中翻身下劈 AirAttackA（5x 重力砸地）",
}

ff = (
    os.environ.get("FFMPEG")
    or shutil.which("ffmpeg")
    or next((Path(os.environ["TEMP"]) / "pbz-video-deps").rglob("ffmpeg*.exe"))
)

shot_dir = root / "Saved/Screenshots/WindowsEditor"
sample_img = Image.open(shot_dir / f"CombatFrame{ids[0]:05d}.png")
W, H = sample_img.size

out = root / "Saved/Manny_HeiMoShang_Combat.mp4"
font_title = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 20)
font_hud = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 16)

cmd = [
    str(ff), "-v", "error", "-y",
    "-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", f"{W}x{H}", "-framerate", "30",
    "-i", "-", "-an", "-c:v", "libx264", "-crf", "17", "-pix_fmt", "yuv420p", "-movflags", "+faststart",
    str(out),
]

with sp.Popen(cmd, stdin=sp.PIPE) as proc:
    for i in ids:
        p = shot_dir / f"CombatFrame{i:05d}.png"
        if not p.exists():
            continue
        im = Image.open(p).convert("RGB")
        draw = ImageDraw.Draw(im)
        meta = frame_meta[i]
        label = STAGE_LABELS.get(meta["stage"], "黑魔伤 GAS 战斗演示")

        # Top stage banner
        tw = draw.textlength(label, font=font_title)
        draw.rounded_rectangle((16, 14, 42 + tw, 52), radius=6, fill=(18, 22, 30))
        draw.text((29, 19), label, font=font_title, fill=(255, 240, 190))

        # Bottom-left live GAS Combat telemetry card
        card_x, card_y = 16, H - 118
        draw.rounded_rectangle((card_x, card_y, card_x + 455, H - 14), radius=8, fill=(16, 20, 28))
        line1 = f"Node: {meta['node']}   |   Ability: {meta['active']}"
        line2 = f"Windows: {meta['win']}"
        line3 = f"木桩生命: {meta['dhp']}/250   木桩架势: {meta['dp']}/100   玩家架势: {meta['pp']}/100"
        draw.text((card_x + 12, card_y + 10), line1, font=font_hud, fill=(120, 220, 255))
        draw.text((card_x + 12, card_y + 34), line2, font=font_hud, fill=(130, 240, 170))
        draw.text((card_x + 12, card_y + 58), line3, font=font_hud, fill=(255, 210, 130))

        # Mini HP & Posture bars inside telemetry card
        bar_y = card_y + 84
        # Dummy HP bar (red)
        draw.rectangle((card_x + 12, bar_y, card_x + 212, bar_y + 10), fill=(55, 25, 28))
        hp_w = int(200 * max(0, min(250, meta["dhp"])) / 250)
        draw.rectangle((card_x + 12, bar_y, card_x + 12 + hp_w, bar_y + 10), fill=(235, 72, 72))
        # Dummy Posture bar (gold)
        draw.rectangle((card_x + 228, bar_y, card_x + 438, bar_y + 10), fill=(55, 48, 22))
        dp_w = int(210 * max(0, min(100, meta["dp"])) / 100)
        draw.rectangle((card_x + 228, bar_y, card_x + 228 + dp_w, bar_y + 10), fill=(245, 195, 65))

        proc.stdin.write(im.tobytes())
    proc.stdin.close()
    assert proc.wait() == 0

dest = root / "Reference" / out.name
out.replace(dest)
print(f"ENCODED {dest} ({len(ids)} frames, {len(ids)/30.0:.1f}s, {W}x{H})")
