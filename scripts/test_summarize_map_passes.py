"""Check that sparse marks, snapshots and incomplete windows stay distinct."""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from tempfile import TemporaryDirectory

from summarize_map_passes import summarize


def test_map_passes():
    with TemporaryDirectory() as directory:
        path = Path(directory) / "sample.log"
        path.write_text("""INFO: MAP_INDIRECT snapshot buffer=42 tufts=123 band=1 instances=4 indices=27
INFO: MAP_INDIRECT snapshot buffer=42 tufts=123 band=2 instances=5 indices=6
WARNING: VKPASS drained total=40.0ms
WARNING: VKPASS map_meadow 3.500 ms 8.8%
WARNING: VKGEOM map_meadow hits=40 draws=200 indirect=80 vertices=1200 triangles=400
WARNING: VKPASS frame_end 0.300 ms 0.8%
WARNING: VKGEOM frame_end hits=120 draws=0 indirect=0 vertices=0 triangles=0
WARNING: VKPASS drained total=50.0ms
WARNING: VKPASS map_meadow 4.000 ms 8.0%
""")
        output = StringIO()
        with redirect_stdout(output):
            summarize(path)
        rows = [line.split() for line in output.getvalue().splitlines()]
        assert [row for row in rows if row[0] == "map_meadow"] == [
            ["map_meadow", "3.50", "8.8%", "40", "5.0", "2.0", "30", "10"]]
        assert "buffer=42 tufts=123 instances=9 triangles=46" in output.getvalue()
        path.write_text("INFO: FRAME_PROFILE: frame=1 delivered=16.0\n")
        try:
            summarize(path)
        except ValueError:
            pass
        else:
            raise AssertionError("accepted a log without a pass window")


if __name__ == "__main__":
    test_map_passes()
    print("PASS: per-hit geometry, indirect snapshots and truncated pass windows")
