"""Run the LED waterfall logic on synthetic IQ data."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class Waterfall(unittest.TestCase):
    @unittest.skipUnless(shutil.which('cc'), 'Host C compiler unavailable')
    def test_columns_floor_and_led_encoding(self):
        with tempfile.TemporaryDirectory() as directory:
            program = Path(directory) / 'waterfall_test'
            subprocess.run(['cc', '-std=gnu11', '-O1', '-Wall', '-I', ROOT / 'main/common',
                            '-I', ROOT / 'main/waterfall', ROOT / 'tests/waterfall_test.c',
                            '-lm', '-o', program], check=True)
            subprocess.run([program], check=True, stdout=subprocess.DEVNULL)


if __name__ == '__main__':
    unittest.main()
