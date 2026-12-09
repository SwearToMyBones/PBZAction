"""Encode the Route 2 showcase video: Opposite High Deck -> 3.5m Chasm 360-deg Leap -> 90-deg Sheer Vertical Cliff."""

from pathlib import Path
import os, re, shutil, subprocess as sp
from PIL import Image, ImageDraw, ImageFont

root = Path.cwd()
log = (root / "Saved/Logs/DownSlideR2Video.log").read_text(encoding="utf-8-sig")
assert "Result={Success}" in log, "PlayDownSlideOpposite automation test did not succeed!"

ids = [int(i) for i in re.findall(r'Tracing Screenshot "DownSlideR2Frame(\d+)"', log)]
assert ids == list(range(len(ids))) and ids, f"Missing/non-contiguous screenshots: {len(ids)}"

state_frames = {}
for m in re.finditer(r"DOWNSLIDE_R2_STATE State=(\d+) Action=(\S+) Frame=(\d+)", log):
    st, act, fr = int(m.group(1)), m.group(2), int(m.group(3))
    if st not in state_frames:
        state_frames[st] = fr

complete_m = re.search(r"DOWNSLIDE_R2_COMPLETE .* Frame=(\d+)", log)
f_enter = state_frames.get(1, 15)
f_two = state_frames.get(2, f_enter + 28)
f_switch = state_frames.get(3, f_two + 20)
f_one = state_frames.get(4, f_switch + 18)
f_land = state_frames.get(5, f_one + 18)
f_done = int(complete_m.group(1)) if complete_m else max(ids) - 10


def label_for(frame_idx):
    if frame_idx < f_enter:
        return "1. 对面高台逼近断崖 · 锁定峭壁插刃 [E]"
    if frame_idx < f_two:
        return "2. 跨隙 360° 旋跃插壁 · Start_Far_Run 原版飞跃"
    if frame_idx < f_switch:
        return "3. 90° 绝壁双手插刃速降 · LoopTwoHands 擦岩起火"
    if frame_idx < f_one:
        return "4. 距底 5m 空中换手蹬壁 · TwoHandsToOneHand"
    if frame_idx < f_land:
        return "5. 单手控刃双足贴壁 · LoopOneHand 稳速控降"
    if frame_idx < f_done:
        return "6. 蹬壁 180° 后空翻落地 · End_03 收势站稳"
    return "7. 稳落崖底庭院"


ff = (
    os.environ.get("FFMPEG")
    or shutil.which("ffmpeg")
    or next((Path(os.environ["TEMP"]) / "pbz-video-deps").rglob("ffmpeg*.exe"))
)
out = root / "Saved/Manny_DownSlide_OppositeWall.mp4"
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
        im = Image.open(root / f"Saved/Screenshots/WindowsEditor/DownSlideR2Frame{i:05d}.png").convert("RGB")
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
print(f"ENCODED {dest} ({len(ids)} frames, {len(ids)/30.0:.1f}s) | cuts={state_frames} done={f_done}")
