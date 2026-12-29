"""Print the Linux builder reference or build it from a dependency-only context."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


IMAGE = 'ghcr.io/arrowchrono/aegisub-linux-builder'


def inputs():
    paths = [
        'build/Dockerfile.linux-vcpkg', 'build/build-linux-vcpkg-container.sh',
        'build/prepare-linux-xclang.sh', 'build/install-linux-builder.sh',
        'cmake/linux-xclang-toolchain.cmake', 'cmake/x64-linux-xclang.cmake',
        'managed/global.json', 'managed/Aegisub.Runtime/Aegisub.Runtime.csproj',
        'vcpkg.json',
    ]
    if Path('vcpkg-configuration.json').exists():
        paths.append('vcpkg-configuration.json')
    for name in paths:
        yield name, Path(name).read_bytes().replace(b'\r\n', b'\n')

    # Upstream port patches can intentionally contain CRLF (-text in .gitattributes).
    ports = subprocess.check_output(['git', 'ls-files', '-z', 'cmake/vcpkg-ports/'])
    for name in ports.decode().split('\0'):
        if name and Path(name).parent != Path('cmake/vcpkg-ports'):
            yield name, Path(name).read_bytes()

    # Restore the file-based app's packages without shipping the packager itself.
    directives = [line for line in Path('build/package-portable.cs').read_bytes().splitlines()
                  if line.startswith(b'#:')]
    yield 'build/packages.cs', b'\n'.join(directives) + b'\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', choices=['docker', 'wslc'])
    args = parser.parse_args()
    files = dict(inputs())
    digest = hashlib.sha256()
    for name, content in sorted(files.items()):
        digest.update(name.encode() + b'\0' + hashlib.sha256(content).digest())
    image = f'{IMAGE}:sha256-{digest.hexdigest()}'
    print(image, flush=True)
    if args.build:
        with tempfile.TemporaryDirectory() as directory:
            for name, content in files.items():
                if name == 'build/build-linux-vcpkg-container.sh':
                    name = Path(name).name
                path = Path(directory, name)
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(content)
            ref = json.loads(files['vcpkg.json'])['builtin-baseline']
            subprocess.run([args.build, 'build', '--target', 'builder', '--build-arg', f'VCPKG_REF={ref}',
                            '--build-arg', f'BUILDER_IMAGE={image}', '-t', image,
                            '-f', 'build/Dockerfile.linux-vcpkg', '.'], cwd=directory, check=True)


if __name__ == '__main__':
    main()
