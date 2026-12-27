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

    def test_runtime_list_is_included(self):
        """Lo que pide `audio-profile deps` también lo instala `make deps-arch`."""
        source = (ROOT / "src/atlas_deps.c").read_text(encoding="utf-8")
        table = source[source.index("static const AtlasDep deps[]"):source.index("};")]
        packages = re.findall(r'^    \{ "([^"]+)"', table, re.M)
        self.assertIn("easyeffects", packages)
        make = (ROOT / "Makefile").read_text(encoding="utf-8").replace("\\\n", " ")
        listed = re.search(r"^ARCH_DEPS = (.+)$", make, re.M).group(1).split()
        self.assertEqual([p for p in packages if p not in listed], [])


if __name__ == "__main__":
    unittest.main()
