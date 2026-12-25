"""Exercise incremental gettext builds with CMake, Ninja and GNU gettext on PATH."""

import gettext
from pathlib import Path
import subprocess
import tempfile
import unittest


MODULES = Path(__file__).resolve().parents[2] / "cmake"


def write_po(path, messages):
    header = 'msgid ""\nmsgstr "Content-Type: text/plain; charset=UTF-8\\n"\n'
    entries = [f'msgid "{key}"\nmsgstr "{value}"\n' for key, value in messages.items()]
    path.write_text("\n".join([header, *entries]), encoding="utf-8")


class IncrementalCatalogTest(unittest.TestCase):
    def cmake(self, *args):
        result = subprocess.run(["cmake", *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, errors="replace", timeout=60)
        self.assertEqual(result.returncode, 0, result.stdout)
        return result.stdout

    def build(self):
        def source_snapshot():
            return {p.name: (p.stat().st_mtime_ns, p.read_bytes()) for p in self.po.iterdir()}

        before = source_snapshot()
        output = self.cmake("--build", self.binary_dir, "--target", "translations")
        self.assertEqual(source_snapshot(), before)
        return output

    def catalog(self, lang):
        with (self.binary_dir / f"{lang}.gmo").open("rb") as file:
            return gettext.GNUTranslations(file)

    def test_po_and_template_edits(self):
        with tempfile.TemporaryDirectory(prefix="gettext catalogs ") as temp:
            source = Path(temp) / "src"
            self.po = po = source / "po"
            po.mkdir(parents=True)
            self.binary_dir = Path(temp) / "build"
            (source / "CMakeLists.txt").write_text(
                "cmake_minimum_required(VERSION 3.16)\nproject(catalogs NONE)\n"
                "include(AegisubTranslations)\n", encoding="utf-8")
            (po / "LINGUAS").write_text("zh_CN fr_FR\n", encoding="utf-8")
            template = po / "aegisub.pot"
            chinese = po / "zh_CN.po"
            write_po(template, {"Actor": "", "Effect": ""})
            write_po(chinese, {"Actor": "演员", "Effect": "特效"})
            write_po(po / "fr_FR.po", {"Actor": "Acteur", "Effect": "Effet"})
            self.cmake("-S", source, "-B", self.binary_dir, "-G", "Ninja",
                       f"-DCMAKE_MODULE_PATH={MODULES.as_posix()}", "-DWITH_TRANSLATION=ON")

            self.build()
            self.assertEqual(self.catalog("zh_CN").gettext("Actor"), "演员")
            self.assertEqual(self.catalog("zh_CN").gettext("Effect"), "特效")
            self.assertEqual(self.catalog("fr_FR").gettext("Effect"), "Effet")
            self.assertIn("ninja: no work to do.", self.build())

            write_po(chinese, {"Actor": "说话人", "Effect": "特效"})
            output = self.build()
            with self.subTest(edit="zh_CN.po"):
                self.assertEqual(self.catalog("zh_CN").gettext("Actor"), "说话人")
                self.assertNotIn("fr_FR.gmo", output)
            self.assertIn("ninja: no work to do.", self.build())

            write_po(template, {"Actor": ""})
            self.build()
            for lang in ("zh_CN", "fr_FR"):
                with self.subTest(edit="aegisub.pot", lang=lang):
                    self.assertEqual(self.catalog(lang).gettext("Effect"), "Effect")
            self.assertIn("ninja: no work to do.", self.build())

            write_po(po / "de.po", {"Actor": "Darsteller"})
            for step, languages in (("add", ["zh_CN", "fr_FR", "de"]), ("remove", ["zh_CN", "de"])):
                with self.subTest(edit="LINGUAS", step=step):
                    (po / "LINGUAS").write_text(" ".join(languages) + "\n", encoding="utf-8")
                    self.build()
                    prefix = Path(temp) / step
                    self.cmake("--install", self.binary_dir, "--prefix", prefix)
                    locale = prefix / "share" / "locale"
                    self.assertEqual(set(locale.rglob("*.mo")),
                                     {locale / lang / "LC_MESSAGES" / "aegisub.mo" for lang in languages})
                    self.assertEqual(gettext.translation("aegisub", locale, ["de"]).gettext("Actor"), "Darsteller")
                    self.assertIn("ninja: no work to do.", self.build())


if __name__ == "__main__":
    unittest.main()
