from pathlib import Path
import shutil, os, re, subprocess as sp
from PIL import Image, ImageDraw, ImageFont

root = Path.cwd()
log = (root / "Saved/Logs/WallVideo.log").read_text(encoding="utf-8-sig")
assert "Result={Success}" in log
ids = [int(i) for i in re.findall(r'Tracing Screenshot "WallFrame(\d+)"', log)]
assert ids == list(range(len(ids))) and ids
ff = (
    os.environ.get("FFMPEG")
    or shutil.which("ffmpeg")
    or next((Path(os.environ["TEMP"]) / "pbz-video-deps").rglob("ffmpeg*.exe"))
)
out = root / "Saved/Manny_WallTraversal.mp4"
frames = [
    int(i)
    for i in re.findall(
        r'\]\[\s*(\d+)\]LogCore: Display: Tracing Screenshot "WallFrame', log
    )
]
cuts = [0] + [
    i for i in range(1, len(frames)) if (frames[i] - frames[i - 1]) % 1000 > 3
]
labels = [
    "1 米窄墙 · 原地撑越",
    "1 米窄墙 · 跑动撑越",
    "1 米平台 · 原地攀上",
    "1 米平台 · 跑动攀上",
    "2 米高墙 · 原地起步",
    "2 米高墙 · 助跑蹬墙",
    "1 米窄墙 · 翻越后收步",
    "1 米平台 · 登台后松键",
    "2.5 米测试墙 · 原地起步",
    "2.5 米测试墙 · 助跑蹬墙",
    "3 米高墙 · 原地两步蹬墙",
    "3 米高墙 · 助跑两步蹬墙",
    "6 米高墙 · 原地蹬墙翻腾",
    "6 米高墙 · 助跑多步蹬墙",
]
assert len(cuts) == len(labels), cuts
font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 22)
cmd = [
    str(ff),
    "-v",
    "error",
    "-y",
    "-f",
    "rawvideo",
    "-pixel_format",
    "rgb24",
    "-video_size",
    "960x540",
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
    "faststart",
    str(out),
]
with sp.Popen(cmd, stdin=sp.PIPE) as proc:
    for i in ids:
        im = Image.open(
            root / f"Saved/Screenshots/WindowsEditor/WallFrame{i:05}.png"
        ).convert("RGB")
        label = labels[sum(i >= k for k in cuts) - 1]
        draw = ImageDraw.Draw(im)
        draw.rounded_rectangle(
            (18, 18, 44 + draw.textlength(label, font=font), 58),
            radius=6,
            fill=(25, 30, 35),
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
out.replace(root / "Reference" / out.name)
print(len(ids), "frames")

# Keep short, frame-accurate previews for the 2.5m wall and the new 3m/6m UpRunning walls.
sp.run(
    [
        str(ff),
        "-v",
        "error",
        "-y",
        "-i",
        str(root / "Reference" / out.name),
        "-vf",
        f"trim=start_frame={cuts[8]}:end_frame={cuts[10]},setpts=PTS-STARTPTS",
        "-c:v",
        "libx264",
        "-crf",
        "17",
        "-movflags",
        "+faststart",
        str(root / "Reference/Manny_Wall_250cm.mp4"),
    ],
    check=True,
)
sp.run(
    [
        str(ff),
        "-v",
        "error",
        "-y",
        "-i",
        str(root / "Reference" / out.name),
        "-vf",
        f"trim=start_frame={cuts[10]},setpts=PTS-STARTPTS",
        "-c:v",
        "libx264",
        "-crf",
        "17",
        "-movflags",
        "+faststart",
        str(root / "Reference/Manny_Wall_UpRunning.mp4"),
    ],
    check=True,
)
