import argparse
import hashlib
import io
import json
from pathlib import Path
import struct
import zipfile


def verify_segment_alignment(content, error):
    offset = struct.unpack_from('<Q', content, 32)[0]
    size, segments = struct.unpack_from('<HH', content, 54)
    for segment in range(segments):
        start = offset + segment * size
        if struct.unpack_from('<I', content, start)[0] == 1 and struct.unpack_from('<Q', content, start + 48)[0] < 16384:
            raise ValueError(error)


def verify_interface(archive, entries):
    assets = ['assets/Fonts/SourceSerif4-Regular.otf']
    assets += [f'assets/Art/Load_{number:02d}.png' for number in range(1, 25)]
    assets += [f'assets/dungeon-controls/{name}.png' for name in ('health', 'mana', 'scroll')]
    for path in assets:
        if path not in entries or not archive.getinfo(path).file_size:
            raise ValueError('Missing Android interface asset: ' + path)
    if 'res/layout/launcher_artwork.xml' in entries:
        dex = (path for path in entries if path.startswith('classes') and path.endswith('.dex'))
        if not any(b'Lcom/termux/x11/LauncherArtwork;' in archive.read(path) for path in dex):
            raise ValueError('The Android launcher layout requires the native artwork view.')


def verify(apk, runtime_data=None):
    if apk.stat().st_size > 512 * 1024 * 1024:
        raise ValueError('The APK exceeds the update limit of existing launchers.')
    root = Path(__file__).resolve().parent.parent
    external = json.loads((root / 'runtime/android-controls/wow64.json').read_text())
    runtime_data = runtime_data or root / 'artifacts/android-runtime/distribution' / external['name']
    if runtime_data.stat().st_size != external['size'] or hashlib.file_digest(runtime_data.open('rb'), 'sha256').hexdigest() != external['sha256']:
        raise ValueError('The separate runtime download differs from its pinned identity.')
    with zipfile.ZipFile(apk) as archive:
        entries = set(archive.namelist())
        if len(entries) != len(archive.infolist()):
            raise ValueError('The installer contains duplicate entries.')
        verify_interface(archive, entries)
        count = 0
        for abi, folder, elf_class, machine in [('armeabi-v7a', '', 1, 40), ('arm64-v8a', 'arm64-v8a/', 2, 183), ('x86_64', 'x86_64/', 2, 62)]:
            manifest = json.loads(archive.read('assets/dungeon-runtime/' + folder + 'files.json'))
            expected_native = {'lib/' + abi + '/' + item['file'] for item in manifest}
            actual_native = {name for name in entries if name.startswith('lib/' + abi + '/libguest-')}
            if expected_native != actual_native:
                raise ValueError('Packaged runtime library inventory differs: ' + abi)
            paths = set()
            for item in manifest:
                path = item['path']
                if path in paths or path.startswith('/') or '..' in path.split('/') or '\\' in path or ':' in path:
                    raise ValueError('Invalid runtime library path: ' + path)
                paths.add(path)
                content = archive.read('lib/' + abi + '/' + item['file'])
                if len(content) != item['size'] or hashlib.sha256(content).hexdigest() != item['sha256']:
                    raise ValueError('Packaged runtime library differs: ' + path)
                if content[:4] != b'\x7fELF' or content[4] != elf_class or int.from_bytes(content[18:20], 'little') != machine:
                    raise ValueError('Wrong runtime library architecture: ' + path)
                if abi == 'arm64-v8a':
                    verify_segment_alignment(content, 'ARM64 runtime requires 16 KiB segment alignment: ' + path)
            for name in ('libproot.so', 'libproot-loader.so', 'libtalloc.so', 'libandroid-shmem.so', 'libXlorie.so', 'libaardvark-gpu.so', 'libEGL_angle.so', 'libGLESv2_angle.so'):
                if 'lib/' + abi + '/' + name not in entries:
                    raise ValueError('Missing packaged runtime component: ' + abi + '/' + name)
                if name in ('libaardvark-gpu.so', 'libEGL_angle.so', 'libGLESv2_angle.so'):
                    content = archive.read('lib/' + abi + '/' + name)
                    if content[:5] != b'\x7fELF' + bytes([elf_class]) or int.from_bytes(content[18:20], 'little') != machine:
                        raise ValueError('Wrong graphics component architecture: ' + abi + '/' + name)
                    if elf_class == 2:
                        verify_segment_alignment(content, 'Graphics runtime requires 16 KiB alignment: ' + name)
            count += len(manifest)
        fixture = archive.read('assets/dungeon-runtime/guest-memory')
        if fixture[:5] != b'\x7fELF\x01' or fixture[18:20] != b'\x03\x00':
            raise ValueError('The runtime compatibility check is missing.')
        for name in ('AardvarkInput.exe', 'AardvarkTouch.dll', 'AardvarkRuntimeCheck.exe', 'AardvarkGraphicsCheck.exe', 'AardvarkShaders.exe'):
            executable = archive.read('assets/dungeon-runtime/' + name)
            if executable[:2] != b'MZ':
                raise ValueError('The game input component is missing: ' + name)
            header = int.from_bytes(executable[60:64], 'little')
            if executable[header:header + 6] != b'PE\x00\x00\x4c\x01':
                raise ValueError('Expected a 32-bit game input component: ' + name)
        for folder in ('', 'wow64/', 'arm64-v8a/', 'x86_64/'):
            prefix = 'assets/dungeon-runtime/' + folder
            expected = json.loads(archive.read(prefix + 'data.json'))
            if folder == 'wow64/' and (prefix + 'data.zip' in entries or expected['sha256'] != external['sha256']):
                raise ValueError('Shared runtime data must use the verified separate download.')
            with (runtime_data.open('rb') if folder == 'wow64/' else archive.open(prefix + 'data.zip')) as stream:
                checksum = hashlib.file_digest(stream, 'sha256').hexdigest()
            if checksum != expected['sha256']:
                raise ValueError('Packaged runtime data differs: ' + folder)
            with zipfile.ZipFile(runtime_data if folder == 'wow64/' else io.BytesIO(archive.read(prefix + 'data.zip'))) as data:
                names = data.namelist()
                if len(names) != len(set(names)) or sum(item.file_size for item in data.infolist()) != expected['unpackedSize']:
                    raise ValueError('Runtime archive inventory differs: ' + folder)
                for name in names:
                    if name.startswith('/') or '..' in name.split('/') or '\\' in name or ':' in name:
                        raise ValueError('Invalid runtime data path: ' + name)
                    if name.startswith('opt/aardvark/directx/'):
                        raise ValueError('Microsoft requirements must be downloaded from their official source.')
        print(f'PASS: {count} runtime libraries across three profiles, runtime data and compatibility checks.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('apk', type=Path)
    parser.add_argument('--runtime-data', type=Path)
    args = parser.parse_args()
    verify(args.apk, args.runtime_data)
