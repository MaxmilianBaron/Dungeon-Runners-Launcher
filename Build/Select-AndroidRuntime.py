"""Prepare a two-ABI update library from a verified universal Android build."""
import argparse
import copy
import os
from pathlib import Path, PurePosixPath
import shutil
import tempfile
import zipfile


FAMILIES = {'arm': {'armeabi-v7a', 'arm64-v8a'}, 'x86': {'x86', 'x86_64'}}
PREFIX = 'assets/dungeon-runtime/'


def include(name, family):
    components = name.split('/')
    if components[0] == 'jni' and len(components) > 2:
        return components[1] in FAMILIES[family]
    if not name.startswith(PREFIX):
        return True
    key = name[len(PREFIX):]
    if key == 'files.json':
        return family == 'arm'
    if key.startswith(('x86/', 'x86_64/')):
        return family == 'x86'
    if key.startswith('arm64-v8a/'):
        return family == 'arm'
    # Both families need the shared 32-bit Windows files, notices and controls.
    return True


def select(source, output, family):
    source, output = source.resolve(), output.resolve()
    name = 'lorie-release.aar'
    if family not in FAMILIES or source == output or output in source.parents or source in output.parents:
        raise ValueError('Use separate library directories and a supported family.')
    companions = [p for p in source.iterdir() if p != source / name and p.suffix in ('.jar', '.aar')]
    allowed = {p.name for p in companions} | {name}
    if output.exists() and any(p.name not in allowed or not p.is_file() or p.is_symlink() for p in output.iterdir()):
        raise ValueError('Use a dedicated family library directory.')
    output.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(source / name) as archive:
        keys = archive.namelist()
        if len(set(keys)) != len(keys):
            raise ValueError('Overlapping entries in the input library.')
        for abi in FAMILIES[family]:
            folder = '' if abi == 'armeabi-v7a' else abi + '/'
            if PREFIX + folder + 'files.json' not in keys or 'jni/' + abi + '/libworld3d.so' not in keys:
                raise ValueError('Build the requested Android runtime component first: ' + abi)
        with tempfile.TemporaryDirectory(dir=output) as temp:
            path = Path(temp) / name
            with zipfile.ZipFile(path, 'w') as package:
                for entry in archive.infolist():
                    key = entry.filename
                    if PurePosixPath(key).is_absolute() or '..' in PurePosixPath(key).parts or '\\' in key or ':' in key:
                        raise ValueError('Invalid input path.')
                    if entry.is_dir() or not include(key, family):
                        continue
                    with archive.open(entry) as before, package.open(copy.copy(entry), 'w') as after:
                        shutil.copyfileobj(before, after, 1024 * 1024)
            for p in companions:
                with zipfile.ZipFile(p) as dependency:
                    if any(k.startswith('jni/') and not k.endswith('/') for k in dependency.namelist()):
                        raise ValueError('Unclassified native component in ' + p.name)
                shutil.copyfile(p, Path(temp) / p.name)
            for p in companions:
                os.replace(Path(temp) / p.name, output / p.name)
            os.replace(path, output / name)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('library', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--family', required=True, choices=FAMILIES)
    args = parser.parse_args()
    select(args.library, args.output, args.family)
