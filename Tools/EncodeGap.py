"""Encode the PlayGap capture and an approximate, real-time reference comparison."""

import os
import re
import shutil
import subprocess as sp
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

root = Path(__file__).resolve().parents[1]
log = (root / "Saved/Logs/GapVideo.log").read_text(encoding="utf-8-sig")
assert "Result={Success}" in log
starts = dict(
    (int(i), int(f)) for i, f in re.findall(r"GAP_START (\d+) frame (\d+)", log)
)
ends = dict(
    (int(i), int(f))
    for i, f in re.findall(r"GAP_ROUTE (\d+) duration .*? frames (\d+)", log)
)
frames = [int(i) for i in re.findall(r'Tracing Screenshot "GapFrame(\d+)"', log)]
assert frames == list(range(len(frames))) and len(frames) == ends[2]
ff = (
    os.environ.get("FFMPEG")
    or shutil.which("ffmpeg")
    or next((Path(os.environ["TEMP"]) / "pbz-video-deps").rglob("ffmpeg*.exe"))
)
font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 22)
out = root / "Reference"
photos = root / "Saved/Screenshots/WindowsEditor"


def label(im, text, x=18):
    draw = ImageDraw.Draw(im)
    draw.rounded_rectangle(
        (x, 16, x + 28 + draw.textlength(text, font=font), 58), 6, fill="#15262e"
    )
    draw.text((x + 14, 22), text, font=font, fill="white")


def encode(name, width, images):
    dst = root / "Saved" / name
    args = [
        str(ff),
        "-v",
        "error",
        "-y",
        "-f",
        "rawvideo",
        "-pixel_format",
        "rgb24",
        "-video_size",
        f"{width}x540",
        "-framerate",
        "30",
        "-i",
        "-",
        "-an",
        "-c:v",
        "libx264",
        "-crf",
        "17",
        "-pix_fmt",
        "yuv420p",
        "-movflags",
        "+faststart",
        str(dst),
    ]
    count = 0
    with sp.Popen(args, stdin=sp.PIPE) as proc:
        for im in images:
            proc.stdin.write(im.tobytes())
            count += 1
        proc.stdin.close()
        assert proc.wait() == 0
    report = sp.check_output(
        [
            str(ff),
            "-v",
            "error",
            "-progress",
            "pipe:1",
            "-i",
            str(dst),
            "-f",
            "null",
            "-",
        ],
        text=True,
    )
    assert count and int(re.findall(r"^frame=(\d+)", report, re.M)[-1]) == count
    dst.replace(out / name)
    print(name, count)


def frame(i):
    return Image.open(photos / f"GapFrame{i:05}.png").convert("RGB")


def demo():
    for a, b, text in [
        (starts[0] - 40, starts[1] - 7, "固定缺口  ·  落地收势"),
        (starts[1] - 6, ends[2], "持续前进  ·  落地接跑"),
    ]:
        for i in range(a, b):
            im = frame(i)
            label(im, text)
            yield im


def comparison():
    # Align the start of the visible gesture. Do not stretch either recording.
    start = starts[1] - 5
    n = ends[2] - start
    with sp.Popen(
        [
            str(ff),
            "-v",
            "error",
            "-ss",
            "34.50",
            "-i",
            str(root / "影之刃零追命锁镰.mp4"),
            "-vf",
            "fps=30,scale=960:540",
            "-frames:v",
            str(n),
            "-f",
            "rawvideo",
            "-pix_fmt",
            "rgb24",
            "pipe:1",
        ],
        stdout=sp.PIPE,
    ) as proc:
        for i in range(n):
            ref = Image.frombytes("RGB", (960, 540), proc.stdout.read(960 * 540 * 3))
            im = Image.new("RGB", (1920, 540))
            im.paste(ref, (0, 0))
            im.paste(frame(start + i), (960, 0))
            label(im, "原作参考  ·  约 34.5 秒起")
            label(im, "UE 5.8  ·  Manny", 978)
            yield im
        assert proc.wait() == 0


encode("Manny_GapTraversal.mp4", 960, demo())
encode("Manny_GapComparison.mp4", 1920, comparison())
