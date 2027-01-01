"""Report real-time FPS per camera from -SailingFirstPerson -SailingBenchmark traces."""

import argparse
import csv
import math
import statistics
from pathlib import Path


def summarize(path, native_4k=False, *, offscreen=False, single_leg=None):
    if offscreen and not native_4k:
        raise ValueError("The offscreen check requires the native 4K profile")
    features = dict(line.split("=", 1) for line in Path(str(path) + ".features.txt").read_text().splitlines())
    if features.get("SingleLeg") != single_leg:
        raise ValueError(f"{path}: standalone camera and continuous routes cannot be mixed")
    required = {"ShadingMode": "1", "DynamicResolution": "0", "AA": "4", "FrameLimit": "0", "VSync": "0",
                "VirtualShadowMaps": "1", "WaterDownsample": "1", "ReflectionDownsample": "1"}
    if native_4k:
        if features.get("ProfilePasses", "0") != "0":
            raise ValueError(f"{path}: use a separate run without GPU profiling to measure native FPS")
        required.update(RHI="Metal", RayTracing="1", LumenHardwareRayTracing="1",
                        Presentation="Offscreen" if offscreen else "Window",
                        TSRHistoryPercent="150", FogGridPixelSize="6", FogGridZ="128", FogAB="0")
        passes = dict(AllowLumenGI="1", AllowLumenReflections="1", WaterReflectionMode="1")
        if offscreen or passes.keys() & features.keys():
            required.update(passes, ProfilePasses="0")
        # Older traces predate the post-process and light counters. Keep these
        # readable, but require the complete set from instrumented builds.
        lighting = dict(LumenGI="1", LumenReflections="1", HitLighting="1", ReflectionBounces="2",
                        ReflectionQuality="2.00", GatherQuality="1.50", FrontLayer="1",
                        ReflectionFilterSamples="12", ReflectionResolveSamples="12", ProbeSpacing="16",
                        ShadowRays="6", ShadowSamples="6", ShadowPages="4096")
        if offscreen or lighting.keys() & features.keys():
            required.update(lighting)
    if not required.items() <= features.items() or features["LumenHardwareRayTracing"] != features["RayTracing"]:
        raise ValueError(f"{path}: unexpected graphics profile {features}")
    with path.open(newline="") as stream:
        samples = list(csv.DictReader(stream))
    legs = (single_leg,) if single_leg else ("helm", "beach", "ski")
    if not samples or len(samples) % len(legs):
        raise ValueError(f"{path}: missing camera or incomplete trace")
    if (offscreen or single_leg) and "utc_interval_ms" not in samples[0]:
        raise ValueError(f"{path}: missing wall clock cross-check")
    leg_frames = len(samples) // len(legs)
    width, height, scale = (samples[0][k] for k in ("width", "height", "sea_scale"))
    if native_4k:
        if (width, height) != ("3840", "2160") or leg_frames < 120:
            raise ValueError(f"{path}: expected at least 120 frames per camera at native 4K")
        expected_scale = {"day": 1.0, "storm": 3.9}.get(path.stem.lower())
        if expected_scale is not None and float(scale) != expected_scale:
            raise ValueError(f"{path}: wrong weather, sea scale is {scale}")
    for s in samples:
        # Mac absolute time can stop during system sleep. Keep runtime stalls
        # in the trace and reject measurements spanning a clock discontinuity.
        if "utc_interval_ms" in s:
            drift = abs(float(s["utc_interval_ms"]) - float(s["wall_ms"]))
            if not math.isfinite(drift) or drift > 1000:
                raise ValueError(f"{path}: clocks diverged on {s['leg']} frame {s['frame']}")
        if ((s["width"], s["height"], s["sea_scale"]) != (width, height, scale)
                or float(s["shading_percent"]) != 100 or float(s["reconstruction_percent"]) != 100):
            raise ValueError(f"{path}: resolution or sea state changed at {s}")
    compare = features.get("FogAB") == "1"
    for index, leg in enumerate(legs):
        trace = samples[index * leg_frames:(index + 1) * leg_frames]
        if any(s["leg"] != leg or int(s["frame"]) != i+1 for i, s in enumerate(trace)):
            raise ValueError(f"{path}: missing frame on {leg}")
        if not compare and "engine_frame" in trace[0]:
            start = int(trace[0]["engine_frame"])
            if any(int(s["engine_frame"]) != start+i for i, s in enumerate(trace)):
                raise ValueError(f"{path}: discontinuous engine frames on {leg}")
        if float(trace[-1]["travel_m"]) < 2 or float(trace[-1]["sea_s"]) <= float(trace[0]["sea_s"]):
            raise ValueError(f"{path}: no player or sea movement on {leg}")
        for emission in (("0", "1") if compare else (features.get("FogEmission", "1"),)):
            section = [s for s in trace if s.get("emission", "1") == emission]
            count = len(section)
            if count * (2 if compare else 1) != len(trace):
                raise ValueError(f"{path}: inconsistent number of frames for {leg} emission={emission}")
            times = sorted(float(s["wall_ms"]) for s in section)
            if not all(math.isfinite(t) and t > 0 for t in times):
                raise ValueError(f"{path}: invalid frame interval")
            gpu = [float(s["gpu_ms"]) for s in section]
            late = sum(t > 1000 / 30 for t in times)
            slowest = times[-math.ceil(count / 100):]
            yield dict(run=path.stem, camera=leg, scale=scale, fog_emission=emission, frames=count,
                       seconds=round(sum(times)/1000, 3), fps=round(1000*count/sum(times), 3),
                       median_ms=round(statistics.median(times), 2),
                       p95_ms=round(times[math.ceil(.95*count)-1], 2),
                       p99_ms=round(times[math.ceil(.99*count)-1], 2),
                       peak_ms=round(times[-1], 2), median_gpu_ms=round(statistics.median(gpu), 2),
                       over_30fps_budget=late, on_time_percent=round(100*(count-late)/count, 2),
                       over_100_ms=sum(t > 100 for t in times),
                       pending_pso_frames=sum(int(s["psos"]) > 0 for s in section),
                       width=width, height=height, hardware_rt=features["LumenHardwareRayTracing"],
                       presentation=features["Presentation"],
                       low_1pct_fps=round(1000/statistics.mean(slowest), 3),
                       over_16_6_ms=sum(t > 16.6 for t in times))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", type=Path, nargs="+")
    parser.add_argument("--out", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--native-4k", action="store_true", help="verify the full-resolution Metal profile and window output")
    mode.add_argument("--native-4k-offscreen", action="store_true",
                      help="verify native 4K Metal rendering without display presentation")
    parser.add_argument("--leg", choices=("helm", "beach", "ski"),
                        help="check only an explicit standalone -SailingBenchmarkLeg recording")
    budget = parser.add_mutually_exclusive_group()
    budget.add_argument("--require-30", action="store_true", help="fail if any measured interval exceeds 1/30 s")
    budget.add_argument("--require-60", action="store_true", help="fail if any measured interval exceeds 16.6 ms")
    args = parser.parse_args()
    rows = [row for path in args.files for row in
            summarize(path, args.native_4k or args.native_4k_offscreen,
                      offscreen=args.native_4k_offscreen, single_leg=args.leg)]
    for row in rows:
        print(("{run} {camera} {width}x{height} RT={hardware_rt} {presentation} emission={fog_emission} "
               "{frames} frames in {seconds}s, {fps} FPS, p95={p95_ms} ms, median GPU={median_gpu_ms} ms, "
               "1% low {low_1pct_fps} FPS, p99={p99_ms} ms, {over_16_6_ms}/{frames} over 16.6 ms, "
               "{over_30fps_budget}/{frames} over 33.33 ms").format(**row))
    if args.out:
        with args.out.open("w", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=rows[0])
            writer.writeheader()
            writer.writerows(rows)
    if args.require_30 and any(row["over_30fps_budget"] for row in rows):
        raise SystemExit("One or more measured frames exceeded the 30 FPS budget")
    if args.require_60 and any(row["over_16_6_ms"] for row in rows):
        raise SystemExit("One or more measured frames exceeded 16.6 ms")


if __name__ == "__main__":
    main()
