"""Encode the Ladder -> Left Wall -> Mid-Run Right Wall Switch -> Destination Deck showcase video."""

from pathlib import Path
import os, re, shutil, subprocess as sp
from PIL import Image, ImageDraw, ImageFont

root = Path.cwd()
log = (root / "Saved/Logs/SideRunVideo.log").read_text(encoding="utf-8-sig")
assert "Result={Success}" in log

ids = [int(i) for i in re.findall(r'Tracing Screenshot "SideRunFrame(\d+)"', log)]
assert ids == list(range(len(ids))) and ids

# Locate phase cut frames directly from the automation log
events = {}
cur = 0
for line in log.splitlines():
    m = re.search(r'Tracing Screenshot "SideRunFrame(\d+)"', line)
    if m:
        cur = int(m.group(1))
    for key in ("SIDERUN_LADDER_TOP", "SIDERUN_ENTER_LEFT", "SIDERUN_SWITCH_L_TO_R", "SIDERUN_ON_RIGHT", "SIDERUN_LANDED"):
        if key in line and key not in events:
            events[key] = cur

f_top = events["SIDERUN_LADDER_TOP"]
f_left = events["SIDERUN_ENTER_LEFT"]
f_switch = events["SIDERUN_SWITCH_L_TO_R"]
f_right = events["SIDERUN_ON_RIGHT"]
f_land = events["SIDERUN_LANDED"]
f_jumpout = min(f_land - 15, f_right + 22)

def label_for(frame_idx):
    if frame_idx < f_top:
        return "1. 爬梯登上起点高台"
    if frame_idx < f_left:
        return "2. 起点高台冲刺 · 触发左侧跑墙 [E]"
    if frame_idx < f_switch:
        return "3. 左侧墙面横向跑墙 · 途中锁定右侧墙 [E]"
    if frame_idx < f_right:
        return "4. 空中蹬墙换边 · L_To_R 跨隙飞跃"
    if frame_idx < f_jumpout:
        return "5. 右侧墙面连续横向跑墙"
    if frame_idx < f_land:
        return "6. 离墙腾跃翻滚 · 落至终点高台"
    return "7. 稳落终点高台"

ff = (
    os.environ.get("FFMPEG")
    or shutil.which("ffmpeg")
    or next((Path(os.environ["TEMP"]) / "pbz-video-deps").rglob("ffmpeg*.exe"))
)
out = root / "Saved/Manny_SideWallRun.mp4"
font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 22)
cmd = [
    str(ff),
    "-v", "error",
    "-y",
    "-f", "rawvideo",
    "-pixel_format", "rgb24",
    "-video_size", "960x540",
    "-framerate", "30",
    "-i", "-",
    "-an",
    "-c:v", "libx264",
    "-crf", "17",
    "-pix_fmt", "yuv420p",
    "-movflags", "+faststart",
    str(out),
]
with sp.Popen(cmd, stdin=sp.PIPE) as proc:
    for i in ids:
        im = Image.open(root / f"Saved/Screenshots/WindowsEditor/SideRunFrame{i:05d}.png").convert("RGB")
        label = label_for(i)
        draw = ImageDraw.Draw(im)
        draw.rounded_rectangle(
            (18, 18, 44 + draw.textlength(label, font=font), 58),
            radius=6,
            fill=(20, 26, 34),
        )
        draw.text((31, 22), label, font=font, fill="white")
        proc.stdin.write(im.tobytes())
    proc.stdin.close()
    assert proc.wait() == 0

report = sp.run(
    [str(ff), "-v", "error", "-progress", "pipe:1", "-i", str(out), "-f", "null", "-"],
    check=True,
    capture_output=True,
    text=True,
).stdout
assert int(re.findall(r"^frame=(\d+)", report, re.M)[-1]) == len(ids)
dest = root / "Reference" / out.name
out.replace(dest)
print(f"ENCODED {dest} ({len(ids)} frames, {len(ids)/30.0:.1f}s)")
