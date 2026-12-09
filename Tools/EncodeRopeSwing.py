"""Encode the 2-Rope Consecutive Platform-to-Platform Swing showcase video (StyleA + StyleB)."""

from pathlib import Path
import os, re, shutil, subprocess as sp
from PIL import Image, ImageDraw, ImageFont

root = Path.cwd()
log = (root / "Saved/Logs/RopeSwingVideo.log").read_text(encoding="utf-8-sig")
assert "Result={Success}" in log, "PlayRopeSwing did not succeed!"

ids = [int(i) for i in re.findall(r'LogCore: Display: Tracing Screenshot "RopeSwingFrame(\d+)"', log)]
assert ids == list(range(len(ids))) and ids, f"Bad RopeSwing frames: {len(ids)}"

def find_frame(tag, default_val):
    m = re.search(rf"{tag} .* Frame=(\d+)", log)
    return int(m.group(1)) if m else default_val

f_t1 = find_frame("ROPESWING_TRIGGER_1", 20)
f_l1 = find_frame("ROPESWING_LAND_1", 95)
f_t2 = find_frame("ROPESWING_TRIGGER_2", 125)
f_done = find_frame("ROPESWING_COMPLETE", max(ids) - 12)


def label_for(f):
    if f < f_t1:
        return "1. 平台 A 起跑 · 锁定断崖垂绳 [E]"
    if f < f_l1:
        return "2. 绳索 1 跃抓摆荡 · StyleA (Hun_Rope_Swing_1) 跨隙着陆"
    if f < f_t2:
        return "3. 平台 B 衔接助跑 · 锁定第二根垂绳 [E]"
    if f < f_done:
        return "4. 绳索 2 空中翻滚荡跃 · StyleB (Hun_Rope_Swing_2) 跃上高台 C"
    return "5. 稳落终点高台 C（支持双向回荡）"


ff = (
    os.environ.get("FFMPEG")
    or shutil.which("ffmpeg")
    or next((Path(os.environ["TEMP"]) / "pbz-video-deps").rglob("ffmpeg*.exe"))
)
out = root / "Saved/Manny_RopeSwing.mp4"
font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 22)
cmd = [
    str(ff), "-v", "error", "-y",
    "-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", "960x540", "-framerate", "30",
    "-i", "-", "-an", "-c:v", "libx264", "-crf", "17", "-pix_fmt", "yuv420p", "-movflags", "+faststart",
    str(out),
]
with sp.Popen(cmd, stdin=sp.PIPE) as proc:
    for i in ids:
        im = Image.open(root / f"Saved/Screenshots/WindowsEditor/RopeSwingFrame{i:05d}.png").convert("RGB")
        label = label_for(i)
        draw = ImageDraw.Draw(im)
        draw.rounded_rectangle((18, 18, 44 + draw.textlength(label, font=font), 58), radius=6, fill=(20, 24, 30))
        draw.text((31, 22), label, font=font, fill="white")
        proc.stdin.write(im.tobytes())
    proc.stdin.close()
    assert proc.wait() == 0

report = sp.run(
    [str(ff), "-v", "error", "-progress", "pipe:1", "-i", str(out), "-f", "null", "-"],
    check=True, capture_output=True, text=True,
).stdout
assert int(re.findall(r"^frame=(\d+)", report, re.M)[-1]) == len(ids)
dest = root / "Reference" / out.name
out.replace(dest)
print(f"ENCODED {dest} ({len(ids)} frames, {len(ids)/30.0:.1f}s) | cuts=({f_t1}, {f_l1}, {f_t2}, {f_done})")
