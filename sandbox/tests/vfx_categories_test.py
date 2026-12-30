#!/usr/bin/env python3
"""Verify the browser's generated labels and categories stay aligned."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

class BrowserCategoriesTest(unittest.TestCase):
    def test_fixture_tabs(self):
        source = (ROOT / 'sandbox/vfx_test.c').read_text()
        def section(name):
            return re.search(r'// @gen:newfx_' + name + r' begin(.*?)// @gen:newfx_' + name + r' end', source, re.S).group(1)
        names = re.findall(r'"([^"]+)"', section('names'))
        values = [int(x) for x in re.findall(r'\b\d+\b', section('categories').split('{', 1)[1])]
        self.assertEqual(len(names), len(values))
        actual = dict(zip(names, values))
        expected = {
            0: ['FLAME JET', 'GUIDED FIRE', 'FIREBALL BURST', 'SURFACE BURN'],
            1: ['MIST VEIL', 'ICE CRYSTAL', 'WATER STREAM', 'GUIDED LIQUID', 'WATER DRAGON', 'TSUNAMI SWE', 'COLD AIRFLOW', 'WATER SPLASH', 'WATER DROPLETS'],
            2: ['WOOD FLOWER', 'WOOD LEAVES', 'WOOD PETALS', 'WOOD VINE'],
            3: ['DEBRIS SHARDS', 'METAL BLADES'],
            4: ['FISSURE STREAK', 'STONE PILLAR', 'GUIDED EARTH', 'SEISMIC WAVE'],
            5: ['BLACK HOLE', 'TALISMAN'],
            6: ['GAS SHOCKWAVE', 'GUIDED MOTION', 'SHOCKWAVE', 'DRAGON QI', 'GRANULAR FLOW'],
        }
        for category, labels in expected.items():
            for label in labels:
                with self.subTest(label=label):
                    self.assertEqual(actual.get(label), category)

if __name__ == '__main__':
    unittest.main()
