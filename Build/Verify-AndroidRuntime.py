import argparse
import hashlib
import io
import json
from pathlib import Path
import zipfile

from android_clock import TARGET, verify_binary, verify_clock


def verify_segment_alignment(content, error):
    verify_binary('large-pages', content, error)


def verify_native(archive, entries, abi, elf_class, machine):
    prefix = 'lib/' + abi + '/'
    for name in entries:
        if not name.startswith(prefix) or not name.endswith('.so') or name.startswith(prefix + 'libguest-'):
            continue
        content = archive.read(name)
        if content[:6] != b'\x7fELF' + bytes([elf_class, 1]) or int.from_bytes(content[18:20], 'little') != machine:
            raise ValueError('Wrong Android component architecture: ' + name)
        if name == prefix + 'libworld3d.so':
            for symbol in (b'Java_com_termux_x11_GameMovement_sample', b'Java_com_termux_x11_GameMovement_directions',
                           b'Java_com_termux_x11_GameControls_loginField', b'Java_com_termux_x11_GameControls_loginButton',
                           b'Java_com_termux_x11_LoginKeyboard_keyAt',
                           b'Java_com_termux_x11_LoginKeyboard_editRange',
                           b'Java_com_termux_x11_LoginKeyboard_panelBounds',
                           b'mobile_prepare', b'mobile_scene', b'mobile_residency', b'mobile_step'):
                if symbol + b'\0' not in content:
                    raise ValueError(f'Missing native entry {symbol!r} in {name}')
        if elf_class == 2:
            verify_segment_alignment(content, 'Android runtime requires 16 KiB segment alignment: ' + name)


def verify_interface(archive, entries):
    assets = ['assets/Fonts/SourceSerif4-Regular.otf']
    assets += [f'assets/Art/Load_{number:02d}.png' for number in range(1, 25)]
    assets += [f'assets/dungeon-controls/{name}.png' for name in ('health', 'mana', 'scroll')]
    assets += [f'assets/world3d/{part}.{stage}' for part in ('surface', 'compose', 'waypoint', 'panels', 'panels-compose', 'sun')
               for stage in ('vert', 'frag')]
    allowed = set(assets) | {'assets/world3d/world3d.bin'}
    for name in entries:
        if name.startswith('assets/world3d/') and not name.endswith('/') and name not in allowed:
            raise ValueError('Unexpected packaged renderer data: ' + name)
    adapter = archive.read('assets/world3d/world3d.bin')
    pe = int.from_bytes(adapter[60:64], 'little')
    if adapter[:2] != b'MZ' or pe < 64 or adapter[pe:pe+6] != b'PE\x00\x00\x4c\x01':
        raise ValueError('Expected the 32-bit mobile drawing adapter.')
    for path in assets:
        if path not in entries or not archive.getinfo(path).file_size:
            raise ValueError('Missing Android interface asset: ' + path)
    if 'res/layout/launcher_artwork.xml' in entries:
        dex = (path for path in entries if path.startswith('classes') and path.endswith('.dex'))
        if not any(b'Lcom/termux/x11/LauncherArtwork;' in archive.read(path) for path in dex):
            raise ValueError('The Android launcher layout requires the native artwork view.')


def verify(apk, runtime_data=None, *, require_x86=False, family=None):
    if apk.stat().st_size > 512 * 1024 * 1024:
        raise ValueError('The APK exceeds the update limit of existing launchers.')
    root = Path(__file__).resolve().parent.parent
    external = json.loads((root / 'runtime/android-controls/wow64.json').read_text())
    runtime_data = runtime_data or root / 'artifacts/android-runtime/distribution' / external['name']
    with runtime_data.open('rb') as data:
        if runtime_data.stat().st_size != external['size'] or hashlib.file_digest(data, 'sha256').hexdigest() != external['sha256']:
            raise ValueError('The separate runtime download differs from its pinned identity.')
    with zipfile.ZipFile(apk) as archive:
        entries = set(archive.namelist())
        if len(entries) != len(archive.infolist()):
            raise ValueError('The installer contains duplicate entries.')
        verify_interface(archive, entries)
        count = 0
        profiles = [('armeabi-v7a', '', 1, 40), ('arm64-v8a', 'arm64-v8a/', 2, 183), ('x86_64', 'x86_64/', 2, 62)]
        intel32 = 'assets/dungeon-runtime/x86/files.json' in entries
        if require_x86 and not intel32:
            raise ValueError('Requested Intel 32 profile missing.')
        if intel32:
            profiles.append(('x86', 'x86/', 1, 3))
            directory = Path(__file__).resolve().parents[1] / 'runtime/android-controls/dependencies'
            dependencies = json.loads((directory / 'x86.json').read_bytes())['packages']
            if json.loads(archive.read('assets/dungeon-runtime/x86/sources.json')) != json.loads((directory / 'sources-x86.json').read_bytes()):
                raise ValueError('The Intel source index differs from the selected packages.')
            notices = json.loads(archive.read('assets/dungeon-runtime/x86/licenses.json'))
            if set(dependencies) != set(notices) or any(not v.strip() for v in notices.values()):
                raise ValueError('Missing Intel runtime notices.')
        elif any(k.startswith('lib/x86/libguest-') for k in entries):
            raise ValueError('Unindexed Intel runtime libraries.')
        if family:
            allowed = {'arm': {'armeabi-v7a', 'arm64-v8a'}, 'x86': {'x86', 'x86_64'}}[family]
            profiles = [p for p in profiles if p[0] in allowed]
            packaged = {n.split('/')[1] for n in entries if n.startswith('lib/') and n.endswith('.so')}
            if len(profiles) != 2 or packaged != allowed:
                raise ValueError('The installer must include both sizes of the selected family.')
            expected = {'assets/dungeon-runtime/' + p[1] + 'files.json' for p in profiles}
            actual = {name for name in entries if name.startswith('assets/dungeon-runtime/') and name.endswith('/files.json')}
            if expected != actual:
                raise ValueError('Unexpected runtime inventory in family package.')
        for abi, folder, elf_class, machine in profiles:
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
                if abi == 'armeabi-v7a' and path == TARGET:
                    verify_clock(content)
                if abi == 'arm64-v8a':
                    verify_segment_alignment(content, 'ARM64 runtime requires 16 KiB segment alignment: ' + path)
            if abi == 'x86':
                intel = json.loads((root / 'runtime/android-controls/dependencies/x86.json').read_text())
                expected = set(intel['wine']['paths'].values())
                for info in intel['packages'].values():
                    expected.update(dest for dest in info['paths'].values() if '/' in dest)
                if paths != expected or TARGET in paths:
                    raise ValueError('Incomplete native Intel guest.')
                win32 = json.loads(archive.read('assets/dungeon-runtime/data.json'))
                if win32['sha256'] != intel['wine']['sha256']:
                    raise ValueError('Incompatible Win32 files.')
            if abi == 'armeabi-v7a' and TARGET not in paths:
                raise ValueError('Missing ARMv7 guest translator.')
            for name in ('libproot.so', 'libproot-loader.so', 'libtalloc.so', 'libandroid-shmem.so', 'libXlorie.so', 'libaardvark-gpu.so', 'libEGL_angle.so', 'libGLESv2_angle.so', 'libworld3d.so'):
                if 'lib/' + abi + '/' + name not in entries:
                    raise ValueError('Missing packaged runtime component: ' + abi + '/' + name)
            verify_native(archive, entries, abi, elf_class, machine)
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
        for folder in ['', 'wow64/'] + [p[1] for p in profiles if p[2] == 2]:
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
        print(f'PASS: {count} runtime libraries across {len(profiles)} profiles, runtime data and compatibility checks.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('apk', type=Path)
    parser.add_argument('--runtime-data', type=Path)
    parser.add_argument('--require-x86', action='store_true')
    parser.add_argument('--family', choices=('arm', 'x86'))
    args = parser.parse_args()
    verify(args.apk, args.runtime_data, require_x86=args.require_x86, family=args.family)
