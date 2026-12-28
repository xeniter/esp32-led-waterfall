"""Run the LED waterfall logic on synthetic IQ data."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class Waterfall(unittest.TestCase):
    @unittest.skipUnless(shutil.which('cc'), 'Host C compiler unavailable')
    def test_host_programs(self):
        for name in ('waterfall_test', 'ring_test'):
            with self.subTest(name), tempfile.TemporaryDirectory() as directory:
                program = Path(directory) / name
                subprocess.run(['cc', '-std=gnu11', '-O1', '-Wall', '-I', ROOT / 'main/common',
                                '-I', ROOT / 'main/waterfall', ROOT / f'tests/{name}.c',
                                '-lm', '-o', program], check=True)
                subprocess.run([program], check=True, stdout=subprocess.DEVNULL)


if __name__ == '__main__':
    unittest.main()
