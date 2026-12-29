"""Check the Windows wxWidgets overlay against the manifest's vcpkg baseline."""

from io import BytesIO
import json
from pathlib import Path
import subprocess
import sys
from zipfile import ZipFile


PATCHES = (
    "msw-propgrid-skip-preview-font.patch",
    "msw-stc-skip-calltip-animation.patch",
    "msw-accessible-during-destruction.patch",
    "msw-ime-alt-shortcuts.patch",
)


def main(vcpkg):
    baseline = json.loads(Path("vcpkg.json").read_text(encoding="utf-8"))["builtin-baseline"]
    archive = subprocess.check_output([
        "git", "-C", vcpkg, "-c", "core.autocrlf=false", "archive", "--format=zip",
        f"{baseline}:ports/wxwidgets",
    ])
    with ZipFile(BytesIO(archive)) as source:
        expected = {f.filename: source.read(f) for f in source.infolist() if not f.is_dir()}

    # Apply the main wxWidgets patches separately from the Lexilla submodule patch.
    first, end, rest = expected["portfile.cmake"].partition(b"\n)\n")
    if not end or b"\n    PATCHES\n" not in first:
        sys.exit("Upstream wxWidgets patch list changed. Review cmake/vcpkg-ports/README.md.")
    additions = b"".join(f"\n        {name}".encode() for name in PATCHES)
    expected["portfile.cmake"] = first + additions + end + rest

    expected["portfile.cmake"] = expected["portfile.cmake"].replace(
        b"    OUT_SOURCE_PATH lexilla_SOURCE_PATH\n",
        b"    OUT_SOURCE_PATH lexilla_SOURCE_PATH\n    PATCHES lexilla-stdlib.patch\n"
    ).replace(
        b"        -DwxUSE_GLCANVAS=ON\n", b""
    ).replace(b"        media   wxUSE_MEDIACTRL", b"        glcanvas wxUSE_OPENGL\n        media   wxUSE_MEDIACTRL")
    glcanvas = b'''    "glcanvas": {
      "description": "Build wxGLCanvas support",
      "dependencies": [
        "opengl"
      ]
    },
'''
    expected["vcpkg.json"] = (expected["vcpkg.json"]
        .replace(b'    "opengl",\n', b'')
        .replace(b'    "sound"\n', b'    "glcanvas",\n    "sound"\n')
        .replace(b'    "media": {', glcanvas + b'    "media": {'))

    root = Path("cmake/vcpkg-ports/wxwidgets")
    files = {p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file()}
    drift = files.symmetric_difference(set(expected).union(PATCHES, {"lexilla-stdlib.patch"}))
    drift.update(name for name in files.intersection(expected) if (root / name).read_bytes() != expected[name])
    if drift:
        sys.exit(f"wxWidgets overlay differs from vcpkg {baseline} in {', '.join(sorted(drift))}. "
                 "See cmake/vcpkg-ports/README.md before updating the baseline.")


if __name__ == "__main__":
    main(sys.argv[1])
