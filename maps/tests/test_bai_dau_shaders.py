"""Link each village receiver as desktop GLSL and GLSL ES, including its real includes."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
VILLAGE = ROOT / "maps/toolkit/shaders/bai_dau_village"
VARIANTS = ("", "BATCH", "TERRAIN", "REGION", "APPROACH", "WATER")


def expand(path):
    return re.sub(r'^\s*#include\s+"([^"]+)"', lambda m: expand(ROOT / m[1]),
                  path.read_text(), flags=re.MULTILINE)


def test_village_links():
    sources = {stage: expand(VILLAGE.with_suffix(ext))
               for stage, ext in (("vert", ".vs"), ("frag", ".fs"))}
    with tempfile.TemporaryDirectory(prefix="bai-dau-link-") as scratch:
        for es in (False, True):
            for variant in VARIANTS:
                header = ("#version 300 es\nprecision highp float;\nprecision highp int;\n"
                          "precision highp sampler2D;\n" if es else "#version 330\n")
                if variant:
                    header += f"#define BAI_DAU_{variant} 1\n"
                pair = []
                for stage, source in sources.items():
                    path = Path(scratch) / f"{variant or 'mesh'}.{stage}"
                    assert source.startswith("#version 330\n")
                    path.write_text(header + source.split("\n", 1)[1])
                    pair.append(str(path))
                link = subprocess.run(["glslangValidator", "-l", *pair],
                                      capture_output=True, text=True)
                assert link.returncode == 0, header + link.stdout + link.stderr


if __name__ == "__main__":
    test_village_links()
    print("Bãi Dâu village shaders passed all 12 links")
