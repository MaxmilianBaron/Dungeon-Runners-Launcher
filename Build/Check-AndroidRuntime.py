"""Small runtime ABI fixtures for builders without game files or a device."""
import hashlib
import io
import json
from pathlib import Path
import runpy
import struct
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from urllib.error import HTTPError
import zipfile

from android_clock import TARGET, install, verify_clock
from android_sources import download


alignment = runpy.run_path(str(Path(__file__).with_name('Verify-AndroidRuntime.py')))['verify_segment_alignment']
select_family = runpy.run_path(str(Path(__file__).with_name('Select-AndroidRuntime.py')))['select']


def translator(symbol=b'clock_gettime', machine=40):
    # The real translator also exports my_clock_gettime. Both names can share
    # a suffix in the ELF string table and only the import identifies the ABI.
    header = bytearray(52)
    header[:6] = b'\x7fELF\x01\x01'
    struct.pack_into('<H', header, 18, machine)
    struct.pack_into('<I', header, 32, len(header))
    struct.pack_into('<HH', header, 46, 40, 3)
    start = len(header) + 3 * 40
    table = b'\0my_' + symbol + b'\0clock_gettime\0'
    strings = struct.pack('<10I', 0, 3, 0, 0, start, len(table), 0, 0, 1, 0)
    symbols = struct.pack('<10I', 0, 11, 0, 0, start + len(table), 32, 1, 0, 4, 16)
    return bytes(header) + bytes(40) + strings + symbols + table + bytes(16) + struct.pack('<IIIBBH', 4, 0, 0, 18, 0, 0)


def segment(page, offset=0, kind=1):
    header = bytearray(64)
    header[:6] = b'\x7fELF\x02\x01'
    struct.pack_into('<Q', header, 32, len(header))
    struct.pack_into('<HH', header, 54, 56, 1)
    return bytes(header) + struct.pack('<IIQQQQQQ', kind, 5, 0, offset, 0, 120, 120, page)


class PackageChecks(unittest.TestCase):
    @patch('android_sources.time.sleep')
    @patch('android_sources.urlopen')
    def test_dependency_retries(self, fetch, pause):
        record = dict(url='https://example.invalid/fixture', size=3, sha256=hashlib.sha256(b'new').hexdigest())
        with TemporaryDirectory() as work:
            path = Path(work) / 'test.bin'
            path.write_bytes(b'old')
            retry = HTTPError(record['url'], 503, 'busy', {'Retry-After':'4'}, None)
            fetch.side_effect = [retry, TimeoutError(), io.BytesIO(b'new')]
            download(record, path)
            download(record, path)
            self.assertEqual(fetch.call_count, 3)
            self.assertEqual([x.args[0] for x in pause.call_args_list], [4, 2])
            self.assertEqual(path.read_bytes(), b'new')
            self.assertEqual(list(path.parent.iterdir()), [path])

    @patch('android_sources.time.sleep')
    @patch('android_sources.urlopen')
    def test_dependency_integrity(self, fetch, pause):
        record = dict(url='https://example.invalid/fixture', sha256=hashlib.sha256(b'new').hexdigest())
        with TemporaryDirectory() as work:
            path = Path(work) / 'test.bin'
            path.write_bytes(b'old')
            for invalid in (b'bad', b'new!', b''):
                fetch.return_value = io.BytesIO(invalid)
                with self.assertRaises(ValueError):
                    download(record, path, limit=3)
                self.assertEqual(path.read_bytes(), b'old')
                self.assertEqual(list(path.parent.iterdir()), [path])
            fetch.side_effect = HTTPError(record['url'], 404, 'missing', {}, None)
            with self.assertRaises(HTTPError):
                download(record, path, limit=3)
            pause.assert_not_called()
            self.assertEqual(fetch.call_count, 4)

    def test_guest_clock(self):
        verify_clock(translator())
        for data in (b'', translator()[:120], translator()[:-1], translator(b'__clock_gettime64'),
                     translator(b'other'), translator(machine=3)):
            with self.assertRaises(ValueError):
                verify_clock(data)

    def test_replace_one_staged_translator(self):
        with TemporaryDirectory() as work:
            folder = Path(work)
            native = folder / 'native/armeabi-v7a'
            native.mkdir(parents=True)
            index = folder / 'assets/files.json'
            index.parent.mkdir()
            old = translator(b'__clock_gettime64')
            digest = hashlib.sha256(old).hexdigest()
            name = 'libguest-' + digest[:20] + '.so'
            row = dict(path=TARGET, file=name, size=len(old), sha256=digest)
            other = dict(path='usr/bin/other', file='libguest-other.so')
            index.write_text(json.dumps([row,other]), encoding='utf-8')
            (native / name).write_bytes(old)
            with self.assertRaises(ValueError):
                install(folder, old)
            self.assertEqual((native / name).read_bytes(), old)
            for _ in range(2):
                install(folder, translator())
            final, unchanged = json.loads(index.read_bytes())
            self.assertEqual(unchanged, other)
            self.assertEqual(final['path'], TARGET)
            self.assertEqual(final['sha256'], hashlib.sha256(translator()).hexdigest())
            self.assertEqual((native / final['file']).read_bytes(), translator())
            self.assertEqual(set(native.iterdir()), {native / final['file']})

    def test_family_packaging(self):
        abis = ('armeabi-v7a', 'arm64-v8a', 'x86', 'x86_64')
        with TemporaryDirectory() as work:
            folder = Path(work)
            source = folder / 'universal'
            source.mkdir()
            main = 'lorie-release.aar'
            controls = 'ui.jar'
            shared = ('assets/dungeon-runtime/data.zip', 'assets/world3d/surface.frag')
            specific = {}
            with zipfile.ZipFile(source / main, 'w') as archive:
                for key in shared:
                    archive.writestr(key, key.encode())
                for abi in abis:
                    prefix = '' if abi == 'armeabi-v7a' else abi + '/'
                    keys = ('jni/' + abi + '/libworld3d.so', 'assets/dungeon-runtime/' + prefix + 'files.json')
                    specific[abi] = set(keys)
                    for key in keys:
                        archive.writestr(key, key.encode())
            with zipfile.ZipFile(source / controls, 'w') as archive:
                archive.writestr('classes.dex', b'test')
            for family, pair in [('arm', abis[:2]), ('x86', abis[2:])]:
                result = folder / family
                for _ in range(2):
                    select_family(source, result, family)
                    with zipfile.ZipFile(result / main) as package:
                        expected = set(shared).union(*(specific[a] for a in pair))
                        self.assertEqual(set(package.namelist()), expected)
                        for key in expected:
                            self.assertEqual(package.read(key), key.encode())
                    self.assertEqual((source / controls).read_bytes(), (result / controls).read_bytes())
            with self.assertRaises(ValueError):
                select_family(folder / 'arm', folder / 'other', 'x86')
            with self.assertRaises(ValueError):
                select_family(source, source / 'arm', 'arm')
            previous = (folder / 'arm' / main).read_bytes()
            with zipfile.ZipFile(source / controls, 'w') as archive:
                archive.writestr('jni/x86/unknown.so', b'unexpected')
            with self.assertRaises(ValueError):
                select_family(source, folder / 'arm', 'arm')
            self.assertEqual((folder / 'arm' / main).read_bytes(), previous)

    def test_android_segment_alignment(self):
        alignment(segment(16384), '16 KiB')
        alignment(segment(65536, 65536), '64 KiB')
        for data in (b'', segment(4096), segment(16384, 4096), segment(24576),
                     segment(16384, kind=4), segment(16384)[:-2]):
            with self.assertRaises(ValueError):
                alignment(data, 'invalid segment')


if __name__ == '__main__':
    unittest.main()
