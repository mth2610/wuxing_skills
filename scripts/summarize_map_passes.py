"""Report the last complete serialized pass window, apart from delivered FPS."""
import re
import sys
from pathlib import Path

TIME = re.compile(r"VKPASS\s+(\S+)\s+([\d.]+) ms\s+([\d.]+)%")
GEOM = re.compile(r"VKGEOM (\S+) hits=(\d+) draws=(\d+) indirect=(\d+) vertices=(\d+) triangles=(\d+)")
SNAPSHOT = re.compile(r"MAP_INDIRECT snapshot buffer=(\d+) tufts=(\d+) band=(\d+) instances=(\d+) indices=(\d+)")


def summarize(path):
    text = path.read_text(errors="replace")
    windows = text.split("VKPASS drained ")[1:]
    for window in reversed(windows):
        geometry = {key: tuple(map(int, values)) for key, *values in GEOM.findall(window)}
        times = TIME.findall(window)
        if "frame_end" in geometry and all(key in geometry for key, *_ in times):
            break
    else:
        raise ValueError(f"{path} missing a complete VKPASS/VKGEOM window")
    print(f"{path}  serialized timings, direct geometry per hit (vertices count index references)")
    print("pass                     ms  share   hits    draws  indirect    vertices   triangles")
    for name, ms, share in times:
        hits, draws, indirect, vertices, triangles = geometry[name]
        if not hits:
            continue
        print(f"{name:20} {float(ms):6.2f} {share:>5}% {hits:5} {draws/hits:8.1f} "
              f"{indirect/hits:9.1f} {vertices/hits:11.0f} {triangles/hits:11.0f}")
    samples = {}
    for row in SNAPSHOT.findall(text):
        buffer, tufts, band, count, indices = map(int, row)
        if count:
            samples.setdefault((buffer, tufts), []).append((band, count, count * indices // 3))
    if samples:
        print("Indirect meadow snapshots at first dispatch per buffer, separate from averages")
        for (buffer, tufts), bands in samples.items():
            print(f"buffer={buffer} tufts={tufts} instances={sum(n for _,n,_ in bands)} "
                  f"triangles={sum(t for _,_,t in bands)} by_band=" +
                  ",".join(f"{band}={n}" for band,n,_ in bands))


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("Usage: python3 scripts/summarize_map_passes.py LOG [LOG ...]")
    try:
        for arg in sys.argv[1:]:
            summarize(Path(arg))
    except (ValueError, OSError) as error:
        sys.exit(str(error))
