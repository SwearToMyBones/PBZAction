"""Encode both PBZ SlopeSlide (Hun_HuaSha_*) showcase videos: curved sand-chute Run-Out & Cliff-Launch flip."""

from pathlib import Path
import os, re, shutil, subprocess as sp
from PIL import Image, ImageDraw, ImageFont

root = Path.cwd()
ff = (
    os.environ.get("FFMPEG")
    or shutil.which("ffmpeg")
    or next((Path(os.environ["TEMP"]) / "pbz-video-deps").rglob("ffmpeg*.exe"))
)
font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 22)


def encode_video(log_name, frame_prefix, state_tag, complete_tag, out_name, label_fn):
    log_path = root / "Saved/Logs" / log_name
    if not log_path.exists():
        return
    log = log_path.read_text(encoding="utf-8-sig")
    assert "Result={Success}" in log, f"{log_name} did not succeed!"
    ids = [int(i) for i in re.findall(rf'Tracing Screenshot "{frame_prefix}(\d+)"', log)]
    assert ids == list(range(len(ids))) and ids, f"Bad frames in {log_name}: {len(ids)}"

    states = {}
    for m in re.finditer(rf"{state_tag} State=(\d+) Action=(\S+) Frame=(\d+)", log):
        st, fr = int(m.group(1)), int(m.group(3))
        if st not in states:
            states[st] = fr
    cm = re.search(rf"{complete_tag} .* Frame=(\d+)", log)
    done_f = int(cm.group(1)) if cm else max(ids) - 10

    out = root / "Saved" / out_name
    cmd = [
        str(ff), "-v", "error", "-y",
        "-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", "960x540", "-framerate", "30",
        "-i", "-", "-an", "-c:v", "libx264", "-crf", "17", "-pix_fmt", "yuv420p", "-movflags", "+faststart",
        str(out),
    ]
    with sp.Popen(cmd, stdin=sp.PIPE) as proc:
        for i in ids:
            im = Image.open(root / f"Saved/Screenshots/WindowsEditor/{frame_prefix}{i:05d}.png").convert("RGB")
            label = label_fn(i, states, done_f)
            draw = ImageDraw.Draw(im)
            draw.rounded_rectangle((18, 18, 44 + draw.textlength(label, font=font), 58), radius=6, fill=(24, 22, 18))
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
    print(f"ENCODED {dest} ({len(ids)} frames, {len(ids)/30.0:.1f}s) | states={states} done={done_f}")


def runout_label(f, st, done_f):
    f_enter = st.get(1, 15)
    f_slide = st.get(2, f_enter + 18)
    f_exit = st.get(3, done_f - 35)
    if f < f_enter:
        return "1. 冲入 30° 沙坡入口 · 自动触发滑沙"
    if f < f_slide:
        return "2. 下蹲侧身切入沙面 · GroundEnter 贴地减速"
    if f < f_exit:
        return "3. 30° S 弯高速滑沙 · HuaSha_Loop 15m/s 压弯扬沙"
    if f < done_f:
        return "4. 坡底起身疾跑衔接 · GroundExiting 平顺冲出"
    return "5. 平稳切回奔跑"


def cliff_label(f, st, done_f):
    f_enter = st.get(1, 15)
    f_slide = st.get(2, f_enter + 18)
    f_launch = st.get(4, done_f - 40)
    if f < f_enter:
        return "1. 冲入 30° 断崖沙道 · 自动触发滑沙"
    if f < f_slide:
        return "2. 压低重心切入沙坡 · GroundEnter"
    if f < f_launch:
        return "3. 沙道加速直冲崖口 · HuaSha_Loop 扬沙蓄势"
    if f < done_f:
        return "4. 崖口腾跃空中翻转 · CliffLaunchExiting 飞跃落地"
    return "5. 稳落下方沙地"


encode_video(
    "SlopeSlideVideo.log", "SlopeSlideFrame", "SLOPESLIDE_STATE", "SLOPESLIDE_COMPLETE",
    "Manny_SlopeSlide.mp4", runout_label,
)
encode_video(
    "SlopeSlideCliffVideo.log", "SlopeCliffFrame", "SLOPESLIDE_CLIFF_STATE", "SLOPESLIDE_CLIFF_COMPLETE",
    "Manny_SlopeSlide_CliffLaunch.mp4", cliff_label,
)
