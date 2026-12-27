# Skia PathOps

[Google Skia 146](https://github.com/google/skia/tree/50841da4a7b7064b3cea8a851e60ef921c87a103), revision `50841da4a7b7064b3cea8a851e60ef921c87a103`. See [LICENSE](LICENSE) for the BSD terms. No upstream patches. The [manifest](manifest.txt) lists the 204 Windows geometry files, the license and three additional port files for Unix and Apple platforms. CMake compiles the listed implementation files directly.

To update, check out the new upstream revision in a separate directory. Copy only the manifest entries into a clean staging tree, preserving paths and bytes. Review removed and new dependencies and licenses. Replace the include and src directories and LICENSE together, update the revision and manifest and compare the result against staging. Keep project build files separate. Rebuild from clean directories, run geometry and SVG tests, link a static SDK consumer and verify the binary notices. Review internal Skia APIs in drawing_ops.cpp on every update.
