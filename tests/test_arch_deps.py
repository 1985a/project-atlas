"""La línea de pacman del README y `make deps-arch` instalan lo mismo."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


class ArchDeps(unittest.TestCase):
    def test_same_list(self):
        make = (ROOT / "Makefile").read_text(encoding="utf-8").replace("\\\n", " ")
        listed = re.search(r"^ARCH_DEPS = (.+)$", make, re.M).group(1).split()
        readme = re.search(r"^sudo pacman -S --needed (.+)$", (ROOT / "README.md").read_text(encoding="utf-8"), re.M)
        self.assertEqual(listed, readme.group(1).split())
        self.assertEqual(len(listed), len(set(listed)))


if __name__ == "__main__":
    unittest.main()
