"""Verify a continuous Ultra 4K harbour arrival in the macOS Shipping game."""

import argparse
import csv
import itertools
import json
import math
import shutil
import subprocess
import tempfile
from pathlib import Path


PHASES = ("approach", "harbour", "landing", "leap", "swim", "ladder", "pier", "street")


def stats(rows):
    wall = sorted(float(row["wall_ms"]) for row in rows)
    total = sum(wall)
    gpu = sorted(float(row["gpu_ms"]) for row in rows)
    return {
        "frames": len(wall),
        "seconds": round(total / 1000, 3),
        "fps": round(1000 * len(wall) / total, 2),
        "p95_ms": round(wall[math.ceil(.95 * len(wall)) - 1], 2),
        "p99_ms": round(wall[math.ceil(.99 * len(wall)) - 1], 2),
        "max_ms": round(wall[-1], 2),
        "over_20ms": sum(ms > 20 for ms in wall),
        "over_30ms": sum(ms > 30 for ms in wall),
        "gpu_p95_ms": round(gpu[math.ceil(.95 * len(gpu)) - 1], 2),
        "mean_shading_pct": round(sum(float(row["shading_pct"]) for row in rows) / len(wall), 2),
        "max_pending_districts": max(int(row["pending_districts"]) for row in rows),
    }


def make_clip(profile, output, rows):
    samples = [r for r in rows if int(r["image"]) >= 0]
    if not samples:
        raise RuntimeError("No 4K frames were recorded")
    with (profile / "route.ffconcat").open("w") as stream:
        stream.write("ffconcat version 1.0\n")
        for row, following in zip(samples, samples[1:] + [None]):
            frame = f'{int(row["image"]):05}.jpg'
            if not (profile / frame).is_file():
                raise RuntimeError(f"Missing captured image {frame}")
            time = float(row["elapsed_s"])
            next_time = float(following["elapsed_s"]) if following else time + .063
            stream.write(f"file '{frame}'\nduration {next_time - time:.6f}\n")
    subprocess.run([
        "ffmpeg", "-nostdin", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", profile / "route.ffconcat",
        "-vf", "fps=24", "-c:v", "h264_videotoolbox", "-b:v", "16M",
        "-pix_fmt", "yuv420p", "-movflags", "+faststart", output / "Route.mp4",
    ], check=True, timeout=600)
    for phase, group in itertools.groupby(samples, key=lambda row: row["phase"]):
        frames = list(group)
        row = frames[len(frames) // 2]
        shutil.copy2(profile / f'{int(row["image"]):05}.jpg', output / f"{phase}.jpg")


def measure(app, output, weather, run, capture, offscreen):
    info = json.loads(subprocess.check_output(["plutil", "-convert", "json", "-o", "-", app / "Contents/Info.plist"]))
    executable = app / "Contents/MacOS" / info["CFBundleExecutable"]
    scratch = Path.home() / "Library/Containers" / info["CFBundleIdentifier"] / "Data/tmp"
    scratch.mkdir(parents=True, exist_ok=True)
    output = output / f"{weather.lower()}-{run}"
    output.mkdir(parents=True, exist_ok=True)
    print(f"Starting {weather} run {run}: {output}", flush=True)
    with tempfile.TemporaryDirectory(dir=scratch, prefix="meridian-route-") as folder:
        profile = Path(folder)
        settings = profile / "Saved/Config/Mac/GameUserSettings.ini"
        settings.parent.mkdir(parents=True)
        settings.write_text(
            "[/Script/Engine.GameUserSettings]\nVersion=5\nFullscreenMode=1\nLastConfirmedFullscreenMode=1\n"
            "ResolutionSizeX=3840\nResolutionSizeY=2160\n\n"
            "[Sailing.World]\nRenderResolution=X=3840 Y=2160\nShadingMode=2\n"
        )
        with (output / "process.log").open("w") as log:
            result = subprocess.run([
                executable, "/Game/Maps/CoralPass", "-unattended", "-NoSplash", "-NoTrace", "-nocrashreports",
                *(["-RenderOffscreen", "-ForceRes", "-windowed"] if offscreen else ["-fullscreen"]),
                "-ResX=3840", "-ResY=2160", "-SailingMeridianVolatile", "-SailingGraphics=4",
                f"-SailingWeather={weather}", f"-UserDir={profile}", f"-SailingHarbourRoute={profile}",
                *(["-SailingHarbourRouteCapture"] if capture else []),
            ], timeout=260, stdout=log, stderr=subprocess.STDOUT)
        for name in ("frames.csv", "run.txt"):
            if (profile / name).is_file():
                shutil.copy2(profile / name, output / name)
        result.check_returncode()
        features = dict(line.split("=", 1) for line in (profile / "run.txt").read_text().splitlines())
        expected = {"Result": "complete", "LastPhase": "street", "Width": "3840", "Height": "2160", "Preset": "4",
                    "ShadingMode": "2", "RHI": "Metal", "Weather": weather}
        if not offscreen:
            expected["Fullscreen"] = "1"
        if any(features.get(key) != value for key, value in expected.items()):
            raise RuntimeError(f"Unexpected settings: {features}")
        rain = float(features["Rain"])
        if (weather == "Storm" and rain < .8) or (weather == "Clear" and rain > .01):
            raise RuntimeError(f"Incorrect rain intensity: {rain}")
        with (profile / "frames.csv").open() as stream:
            rows = list(csv.DictReader(stream))
        phases = {key: list(group) for key, group in itertools.groupby(rows, key=lambda row: row["phase"])}
        if tuple(phases) != PHASES or not any(
            -534 < float(row["y_m"]) < -505 and -290 < float(row["x_m"]) < -234 for row in rows
        ) or float(rows[-1]["y_m"]) < -284:
            raise RuntimeError("Missing channel crossing, water ladder or arrival on the city street")
        report = [{"phase": key, **stats(samples)} for key, samples in [("all", rows), *phases.items()]]
        with (output / "summary.csv").open("w", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=list(report[0]))
            writer.writeheader()
            writer.writerows(report)
        if capture:
            make_clip(profile, output, rows)
    print(weather, run, report[0], flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--weather", nargs="+", choices=["Clear", "Storm"], default=["Clear", "Storm"])
    parser.add_argument("--runs", type=int, default=1)
    parser.add_argument("--capture", action="store_true", help="record the route in a separate run with screenshots")
    parser.add_argument("--offscreen", action="store_true", help="render the same 4K viewport without presenting it to a monitor")
    args = parser.parse_args()
    for run in range(1, args.runs + 1):
        for weather in args.weather:
            measure(args.app.resolve(), args.output, weather, run, args.capture, args.offscreen)


if __name__ == "__main__":
    main()
