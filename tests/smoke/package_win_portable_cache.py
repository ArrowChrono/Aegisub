"""Exercise the Windows portable packager through its CLI."""

import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from zipfile import ZipFile, ZipInfo


class PackageCliTestCase(unittest.TestCase):
    cli = Path("build/package-win-portable.cs").resolve()

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.cache = self.root / "cache"

    def run_package(self, spec, *, refresh=False, static_aot=False, mode="package", cwd=None, error=None):
        manifest = self.root / "spec.json"
        manifest.write_text(json.dumps(spec), encoding="utf-8")
        output = self.root / "out"
        command = [
            "dotnet", str(self.cli), "--", "--mode", mode,
            "--build-dir", str(self.root), "--spec", str(manifest),
            "--cache-dir", str(self.cache), "--output-dir", str(output),
        ]
        if static_aot:
            command.append("--static-aot")
        if refresh:
            command.append("--refresh")
        run = subprocess.run(command, cwd=cwd, capture_output=True, text=True, timeout=120)
        if error:
            self.assertNotEqual(run.returncode, 0)
            self.assertIn(error, run.stdout + run.stderr)
            return
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        archive = output / "aegisub-portable.zip"
        if mode == "package":
            digest = hashlib.sha256(archive.read_bytes()).hexdigest()
            self.assertEqual(archive.with_suffix(".zip.sha256").read_text(), f"{digest}  {archive.name}\n")
        return archive


class ManifestTest(PackageCliTestCase):
    def test_incremental_build_omits_retired_xaudio_redist(self):
        for name in ("XAudio2_9Redist.dll", "lua51.dll", "boost_locale-vc145-mt-x64-1_90.dll",
                     "aegisub_core_c_api.dll", "aegisub_fontcollector.dll", "scenechange_wwxd.dll"):
            (self.root / name).write_bytes(b"fixture")
        rule = {"source": "*.dll", "target": "*.dll"}
        spec = {"package": [{"sourceType": "build", "path": [rule]}]}
        with ZipFile(self.run_package(spec)) as package:
            self.assertEqual(package.namelist(), ["lua51.dll"])

    def test_static_aot_uses_only_app_and_lua_from_incremental_build(self):
        manifest = json.loads(Path("build/package-win-portable.thirdparty.json").read_text(encoding="utf-8"))
        rules = [item for item in manifest["package"] if item["sourceType"] == "build"]
        for name in ("Aegisub.exe", "lua51.dll", "Aegisub.Runtime.dll", "icuuc78.dll",
                     "boost_locale.dll", "skia.dll", "aegisub_fontcollector.dll", "scenechange_wwxd.dll"):
            (self.root / name).write_bytes(b"fixture")
        (self.root / "notices/NativeAOT").mkdir(parents=True)
        (self.root / "notices/NativeAOT/LICENSE.TXT").write_bytes(b"old")
        (self.root / "portable-notices").mkdir()
        (self.root / "portable-notices/skia.txt").write_bytes(b"notice")
        with ZipFile(self.run_package({"package": rules}, static_aot=True)) as package:
            self.assertCountEqual(package.namelist(), ["Aegisub.exe", "lua51.dll", "licenses/skia.txt"])

    def test_portable_licenses_come_from_current_sources(self):
        manifest = json.loads(Path("build/package-win-portable.thirdparty.json").read_text(encoding="utf-8"))
        legacy = next(item for item in manifest["package"] if item.get("name") == "aegisub9212")
        self.assertFalse(any(rule["source"].startswith("licenses/") for rule in legacy["path"]))
        repo = [item for item in manifest["package"] if item["sourceType"] == "repo"]
        common = (Path("build") / manifest["common"]).resolve()
        with ZipFile(self.run_package({"package": repo, "common": str(common)})) as package:
            for name in ("Light.json", "Dark.json"):
                self.assertEqual(package.read(f"themes/{name}"), (Path("themes") / name).read_bytes())
                self.assertNotIn(f"defaults/themes/{name}", package.namelist())
            self.assertEqual(package.read("licenses/Aegisub.txt"), Path("LICENCE").read_bytes())
            index = package.read("licenses/README.txt").decode("utf-8")
            for component in ("Matroska", "EBML", "Highway", "StringZilla", "Boost.Regex"):
                self.assertIn(component, index)
            self.assertFalse(any(p.count("/") > 1 for p in package.namelist() if p.startswith("licenses/")))

    def test_omitted_dependency_defaults_to_empty(self):
        with ZipFile(self.run_package({"package": []})) as package:
            self.assertEqual(package.namelist(), [])

    def test_omitted_package_defaults_to_empty(self):
        with ZipFile(self.run_package({"dependency": []})) as package:
            self.assertEqual(package.namelist(), [])


class PrepareDependencyTest(PackageCliTestCase):
    def test_older_archive_only_invalidates_changed_headers(self):
        path = self.root / "sdk.zip"
        rule = {"source": "include/*", "target": "include/*", "required": True}
        spec = {"dependency": [{"sourceType": "archive", "name": "sdk", "url": path.as_uri(), "path": [rule]}]}
        header = self.root / "include/libplacebo/config.h"
        header.parent.mkdir(parents=True)
        header.write_bytes(b"#define PL_API_VER 360\n")
        obj = self.root / "consumer.obj"
        obj.touch()

        with ZipFile(path, "w") as archive:
            entry = ZipInfo("include/libplacebo/config.h", (2001, 1, 1, 0, 0, 0))
            archive.writestr(entry, b"#define PL_API_VER 387\n")
        self.run_package(spec, mode="prepare-dependency", cwd=self.root)
        self.assertEqual(header.read_bytes(), b"#define PL_API_VER 387\n")
        updated = header.stat().st_mtime_ns
        self.assertGreater(updated, obj.stat().st_mtime_ns)

        self.run_package(spec, mode="prepare-dependency", cwd=self.root)
        self.assertEqual(header.stat().st_mtime_ns, updated)


class ArchiveCacheTest(PackageCliTestCase):
    cli = Path(__file__).with_name("package_win_portable_fixture.cs").resolve()

    def archive(self, release, payload):
        directory = self.root / release
        directory.mkdir(exist_ok=True)
        with ZipFile(directory / "runtime.zip", "w") as archive:
            archive.writestr("runtime.dll", payload)
        return f"https://archives.test/{release}/runtime.zip"

    def package(self, url, *, dependency=False, refresh=False):
        rule = {"source": "runtime.dll", "target": "runtimes/runtime.dll", "required": True}
        item = {"sourceType": "archive", "name": "runtime", "path": [rule]}
        spec = {"package": [item]}
        if dependency:
            spec["dependency"] = [{"sourceType": "archive", "name": "runtime", "url": url}]
        else:
            item["url"] = url
        with ZipFile(self.run_package(spec, refresh=refresh, cwd=self.root)) as package:
            return package.read("runtimes/runtime.dll")

    def test_pinned_digest_checked_even_after_cache_hit(self):
        url = self.archive("pinned", b"original")
        digest = hashlib.sha256((self.root / "pinned/runtime.zip").read_bytes()).hexdigest()
        item = {"sourceType": "archive", "name": "runtime", "url": url, "sha256": digest}
        spec = {"dependency": [item]}
        self.run_package(spec, mode="prepare-dependency", cwd=self.root)
        cached = next(self.cache.rglob("runtime.zip"))
        cached.write_bytes(b"damaged archive")
        self.run_package(spec, mode="prepare-dependency", cwd=self.root, error="SHA-256 mismatch")

    def test_legacy_extraction_without_download(self):
        old = self.cache / "sources" / "runtime"
        old.mkdir(parents=True)
        (old / "runtime.dll").write_bytes(b"legacy")
        url = self.archive("current", b"current release")
        self.assertEqual(self.package(url), b"current release")

    def test_change_url_with_same_name_and_filename(self):
        first = self.archive("v1", b"first release")
        second = self.archive("v2", b"second release")
        self.assertEqual(self.package(first, dependency=True), b"first release")
        self.assertEqual(self.package(second, dependency=True), b"second release")

        self.archive("v2", b"updated in place")
        self.assertEqual(self.package(second, dependency=True), b"second release")
        self.assertEqual(self.package(second, dependency=True, refresh=True), b"updated in place")


if __name__ == "__main__":
    unittest.main()
