"""Build the ARMv7 guest translator with the i386 clock ABI used by Wine."""
import hashlib
from functools import lru_cache
import json
import os
from pathlib import Path
import platform
import subprocess
import tempfile


TARGET = 'usr/local/bin/box86'
ARM_GNU = 'https://developer.arm.com/-/media/Files/downloads/gnu/13.3.rel1/binrel/'
TOOLCHAINS = {
    'Windows': ('mingw-w64-i686', '.zip', 254153504,
                '51e449edb677ae427a97371736d1cec62a76512b1418b9c81b68453e1bfa804a'),
    'Linux': ('x86_64', '.tar.xz', 125703068,
              '560267bdecf966b7a48467d0af6c81a85b906ef7b0a9b9dd91f506184b940281'),
}


@lru_cache(maxsize=1)
def runtime_checker():
    root = Path(__file__).resolve().parents[1] / 'core'
    build = subprocess.run(['cargo', 'build', '--offline', '--locked', '--release',
                            '--bin', 'runtime_check', '--message-format=json'],
                           cwd=root, stdout=subprocess.PIPE, text=True, check=True)
    for line in build.stdout.splitlines():
        event = json.loads(line)
        if event.get('executable') and event['target']['name'] == 'runtime_check':
            return event['executable']
    raise RuntimeError('Missing runtime checker')


def verify_binary(mode, binary, error):
    result = subprocess.run([runtime_checker(), mode], input=binary)
    if result.returncode == 2:
        raise ValueError(error)
    result.check_returncode()


def verify_clock(binary):
    verify_binary('arm-clock', binary, 'ARMv7 Wine requires the 32-bit clock_gettime ABI.')


def install(payload, binary):
    verify_clock(binary)
    index = payload / 'assets/files.json'
    rows = json.loads(index.read_bytes())
    entry, = (row for row in rows if row['path'] == TARGET)
    directory = payload / 'native/armeabi-v7a'
    previous = entry['file']
    if (previous != 'libguest-' + entry['sha256'][:20] + '.so'
            or Path(previous).name != previous
            or sum(r['file'] == previous for r in rows) != 1):
        raise ValueError('Ambiguous guest translator in runtime payload.')
    original = directory / previous
    if (original.is_symlink() or original.stat().st_size != entry['size']
            or hashlib.sha256(original.read_bytes()).hexdigest() != entry['sha256']):
        raise ValueError('The original guest translator differs from the verified runtime.')
    digest = hashlib.sha256(binary).hexdigest()
    if digest == entry['sha256']:
        return
    name = 'libguest-' + digest[:20] + '.so'
    destination = directory / name
    if destination.exists() or destination.is_symlink():
        raise ValueError('Unexpected guest translator in staging area.')
    entry.update(file=name, sha256=digest, size=len(binary))
    pending = index.with_suffix('.json.pending')
    try:
        with destination.open('xb') as f:
            f.write(binary)
        pending.write_text(json.dumps(rows, separators=(',', ':')), encoding='utf-8')
        pending.replace(index)
    finally:
        pending.unlink(missing_ok=True)
    # Only the verified staging copy is replaced. The source archive is immutable.
    original.unlink()


def configure_sources(source, runtime):
    subprocess.run(['git', 'apply', '--whitespace=nowarn', runtime / 'box86-guest-memory.patch',
                    runtime / 'box86-animation.patch'],
                   cwd=source, check=True, env=dict(os.environ, GIT_CEILING_DIRECTORIES=str(source.parent)))
    # Use the generated wrappers shipped with the pinned release. Rebuilding
    # those files requires host-specific tooling and no signature has changed.
    cmake = source / 'CMakeLists.txt'
    data = cmake.read_text(encoding='utf-8')
    for start, stop in (('# creates git_head.h', 'add_library(interpreter'),
                        ('add_custom_command(\n    OUTPUT "', 'add_custom_target(WRAPPERS')):
        begin = data.index(start, data.index('set(WRAPPER "') if 'command' in start else 0)
        data = data[:begin] + data[data.index(stop, begin):]
    # The guest calls the ARM kernels directly. Link the object into the
    # translator, without creating an additional runtime library.
    subprocess.run(['rustc', '--edition=2021', '--crate-type=lib', '--emit=obj',
                    '-Cpanic=abort', '-O', '--target', 'armv7-unknown-linux-gnueabihf',
                    runtime.parent / 'android-native/animation/weighted_matrix.rs',
                    '-o', source / 'animation.o'], check=True)
    data += '\ntarget_sources(box86 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/animation.o")\n'
    cmake.write_text(data, encoding='utf-8', newline='\n')
    (source / 'src/git_head.h').write_text('#define GITREV "0.3.8-mobile"\n', encoding='ascii', newline='\n')


def build_clock(cache, runtime, download):
    host = platform.system()
    if host not in TOOLCHAINS or platform.machine().lower() not in ('x86_64', 'amd64'):
        raise ValueError('The pinned ARMv7 cross-compiler requires a Linux or Windows x86-64 build host.')
    variant, extension, size, checksum = TOOLCHAINS[host]
    name = f'arm-gnu-toolchain-13.3.rel1-{variant}-arm-none-linux-gnueabihf'
    timing = cache / 'timing'
    timing.mkdir(parents=True, exist_ok=True)
    tools = timing / ('armhf' + extension)
    download(dict(size=size, sha256=checksum, url=ARM_GNU + name + extension), tools)
    package, = json.loads((runtime / 'dependencies/sources.json').read_bytes())['box86']
    archive = timing / 'box86.tar.gz'
    download(package, archive)
    with tempfile.TemporaryDirectory(dir=timing, prefix='src-') as tmp:
        base = Path(tmp)
        for file in (tools, archive):
            subprocess.run(['tar', '-xf', file], cwd=base, check=True)
        source = base / 'box86-0.3.8'
        configure_sources(source, runtime)
        build = base / 'out'
        compiler = base / name / 'bin' / ('arm-none-linux-gnueabihf-gcc' + ('.exe' if host == 'Windows' else ''))
        env = dict(os.environ, PATH=str(compiler.parent) + os.pathsep + os.environ['PATH'],
                   PYTHONUTF8='1', SOURCE_DATE_EPOCH=str(int((source / 'src/build_info.c').stat().st_mtime)))
        flags = '-marm -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard'
        # The default 64-bit time_t on recent build hosts moves tv_nsec in
        # struct timespec. Wine's i386 imports still expect two 32-bit words.
        cflags = flags + ' -D_TIME_BITS=32 "-ffile-prefix-map=' + source.as_posix() + '=box86-0.3.8"'
        subprocess.run(['cmake', '-S', source, '-B', build, '-G', 'Ninja', '-DCMAKE_SYSTEM_NAME=Linux',
                        '-DCMAKE_SYSTEM_PROCESSOR=arm', '-DARM_DYNAREC=ON', '-DNOGIT=ON',
                        '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_EXE_LINKER_FLAGS=-Wl,-z,noexecstack',
                        f'-DCMAKE_C_COMPILER={compiler}',
                        f'-DCMAKE_ASM_COMPILER={compiler}', '-DCMAKE_C_FLAGS=' + cflags,
                        '-DCMAKE_ASM_FLAGS=' + flags], check=True, env=env)
        subprocess.run(['cmake', '--build', build, '--target', 'box86', '--parallel',
                        str(min(os.cpu_count() or 2, 10))], check=True, env=env)
        binary = (build / 'box86').read_bytes()
        if source.as_posix().encode() in binary:
            raise ValueError('Guest translator still embeds its build directory.')
        install(cache / 'payload', binary)
        return hashlib.sha256(binary).hexdigest()
