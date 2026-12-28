"""Assemble the optional 32-bit Intel guest from pinned packages and the Win32 payload."""
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import tarfile
import zipfile


def members(data):
    """Stream regular files. Never unpack external paths or symbolic links into the build."""
    if data[:8] != b"!<arch>\n":
        raise ValueError("Invalid runtime package")
    offset = 8
    while offset + 60 <= len(data):
        header = data[offset:offset+60]
        size = int(header[48:58])
        offset += 60
        if size < 0 or offset + size > len(data):
            raise ValueError("Bad package length")
        if header.startswith(b"data.tar"):
            with tarfile.open(fileobj=io.BytesIO(data[offset:offset+size]), mode="r|*") as archive:
                for entry in archive:
                    if entry.isfile():
                        yield entry.name.removeprefix("./"), archive, entry
            return
        offset += size + (size & 1)
    raise ValueError("Runtime package has no data")


def build_x86(cache, runtime, download):
    recipe = json.loads((runtime / 'dependencies/x86.json').read_text('utf-8'))
    sources = json.loads((runtime / 'dependencies/sources-x86.json').read_text('utf-8'))
    native = cache / 'payload/native/x86'
    base = cache / 'payload/assets'
    assets = base / 'x86'
    native.mkdir(parents=True, exist_ok=True)
    assets.mkdir(parents=True, exist_ok=True)
    files = []
    destinations = set()
    notices = {}

    def put(path, data):
        loc = PurePosixPath(path)
        if loc.as_posix() != path or loc.is_absolute() or '..' in loc.parts or '\\' in path or ':' in path:
            raise ValueError('Invalid packaged path: ' + path)
        if path in destinations:
            raise ValueError('Duplicate 32-bit Intel path: ' + path)
        destinations.add(path)
        if len(data) < 52 or data[:6] != b'\x7fELF\x01\x01' or data[18:20] != b'\x03\x00':
            raise ValueError('Wrong architecture: ' + path)
        if len(loc.parts) == 1:
            if path not in ('libtalloc.so','libproot.so','libproot-loader.so','libandroid-shmem.so'):
                raise ValueError('Unknown Android support library: ' + path)
            name = path
        else:
            checksum = hashlib.sha256(data).hexdigest()
            name = 'libguest-' + checksum[:20] + '.so'
            files.append(dict(path=path, file=name, size=len(data), sha256=checksum))
        (native / name).write_bytes(data)

    # Reuse the PE files already installed on ARMv7. Native ELF components
    # belong in Android's native library directory on Intel.
    wine = base / 'data.zip'
    with wine.open('rb') as stream:
        if hashlib.file_digest(stream, 'sha256').hexdigest() != recipe['wine']['sha256']:
            raise ValueError('Wrong Win32 guest for 32-bit Intel')
    with zipfile.ZipFile(wine) as payload:
        for source, dest in recipe['wine']['paths'].items():
            put(dest, payload.read(source))

    for name, info in recipe['packages'].items():
        reference = info['source'] + '=' + info['sourceVersion']
        if not sources.get(reference):
            raise ValueError('Missing source index for ' + name)
        package = cache / 'x86' / (name + '.deb')
        download(info, package)
        data = package.read_bytes()
        if len(data) != info['size'] or hashlib.sha256(data).hexdigest() != info['sha256']:
            raise ValueError('Incorrect package: ' + name)
        selected = dict(info['paths'])
        for source, archive, entry in members(data):
            dest = selected.pop(source, None)
            if dest is not None:
                put(dest, archive.extractfile(entry).read())
            elif source.endswith('/copyright') and '/share/doc/' in source:
                notices[name] = archive.extractfile(entry).read().decode('utf-8', 'replace')
        if selected:
            raise ValueError('Missing files in ' + name + ': ' + str(selected))
    # Some copyright records in the Debian packages are symlinks. The
    # support libraries link to the same GCC 12 base notice.
    for name in ('libatomic1', 'libgcc-s1', 'libstdc++6'):
        if name not in notices:
            notices[name] = notices['gcc-12-base']
    # PRoot and talloc omit their notices in the i686 binary archives.
    # Read those from the corresponding pinned sources without extraction.
    proot = cache / 'x86/proot-source.zip'
    talloc = cache / 'x86/talloc-source.tar.gz'
    proot_version = recipe['packages']['t-proot']['sourceVersion']
    talloc_version = recipe['packages']['t-libtalloc']['sourceVersion']
    download(sources['proot=' + proot_version][0], proot)
    download(sources['libtalloc=' + talloc_version][0], talloc)
    with zipfile.ZipFile(proot) as src:
        notices['t-proot'] = src.read(f'proot-{proot_version}/COPYING').decode('utf-8')
    with tarfile.open(talloc, 'r:gz') as src:
        notice = src.extractfile(f'talloc-{talloc_version}/talloc.c').read(4096).split(b'*/')[0]
        if b'Copyright' not in notice or len(notice) >= 4096:
            raise ValueError('Unexpected talloc notice')
        notices['t-libtalloc'] = '\n\n'.join((
            notice.decode('utf-8').removeprefix('/*').strip(),
            src.extractfile(f'talloc-{talloc_version}/LICENSE').read().decode('utf-8'),
            (runtime / 'LICENSE').read_text('utf-8'),
        ))
    if set(recipe['packages']) != set(notices) or any(not v.strip() for v in notices.values()):
        raise ValueError('Incomplete runtime notices')
    (assets / 'sources.json').write_text(json.dumps(sources, sort_keys=True), 'utf-8')
    files.sort(key=lambda i: i['path'])
    (assets / 'files.json').write_text(json.dumps(files, separators=(',', ':')), 'utf-8')
    (assets / 'licenses.json').write_text(json.dumps(notices, sort_keys=True), 'utf-8')
    return len(files)
