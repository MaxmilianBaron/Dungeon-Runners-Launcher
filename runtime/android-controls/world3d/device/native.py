"""NDK build of the Android draw consumer. One output per running process ABI."""
from pathlib import Path
import os, subprocess, sys
HERE = Path(__file__).resolve().parent
TARGET = {'armeabi-v7a':'armv7a-linux-androideabi', 'arm64-v8a':'aarch64-linux-android',
          'x86_64':'x86_64-linux-android', 'x86':'i686-linux-android'}
def build(out, abi, source=HERE/'Android.cpp',*,extra=()):
    sdk = os.environ.get('ANDROID_HOME') or os.environ.get('ANDROID_SDK_ROOT')
    ndk = Path(sdk)/'ndk/28.2.13676358' if sdk else None
    if not ndk or not ndk.is_dir():
        override = os.environ.get('ANDROID_NDK_HOME')
        if not override:
            raise RuntimeError('Install the Android NDK or set ANDROID_NDK_HOME.')
        ndk = Path(override)
    host = 'windows-x86_64' if os.name=='nt' else ('darwin-x86_64' if sys.platform=='darwin' else 'linux-x86_64')
    clang = ndk/'toolchains/llvm/prebuilt'/host/'bin'/('clang++.exe' if os.name=='nt' else 'clang++')
    output = Path(out)/abi/'libworld3d.so'
    output.parent.mkdir(exist_ok=True, parents=True)
    subprocess.run([clang,'--target='+TARGET[abi]+'26','-O3','-DNDEBUG','-std=c++17',
        '-fvisibility=hidden','-fPIC','-fno-exceptions','-fno-rtti','-ffunction-sections',
        '-fdata-sections','-Wall','-Wextra','-Werror','-Wno-unused-parameter',
        '-Wl,-z,max-page-size=16384','-Wl,-z,now','-Wl,-z,relro','-Wl,-z,defs',
        '-Wl,--gc-sections','-Wl,-soname,libworld3d.so','-static-libstdc++',
        '-shared','-s','-I',HERE,source,*extra,'-lGLESv3','-lEGL','-llog','-lz','-ljnigraphics','-landroid','-o',output],check=True)
    return output
if __name__=='__main__':
    for abi in (sys.argv[2:] or TARGET.keys()):print(build(sys.argv[1],abi))
