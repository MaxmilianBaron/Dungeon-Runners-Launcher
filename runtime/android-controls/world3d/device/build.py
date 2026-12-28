"""Build the 32-bit D3D9 drawing adapter used only by the Android client."""
from pathlib import Path
import re, shutil, subprocess, sys, os
here=Path(__file__).resolve().parent
if len(sys.argv)<2 or set(sys.argv[2:])-{'--profile-calls','--native-world'}:
    raise SystemExit('usage: build.py OUTPUT [--profile-calls] [--native-world]')
profile=['-DWORLD3D_PROFILE_CALLS'] if '--profile-calls' in sys.argv[2:] else []
if '--native-world' in sys.argv:
    profile.append('-DWORLD3D_NATIVE_WORLD')
hit_test=os.environ.get('WORLD3D_HIT_TEST')=='1'
if os.environ.get('WORLD3D_METHOD_COUNTS')=='1':
    profile.append('-DWORLD3D_METHOD_COUNTS')
if hit_test:
    profile.append('-DWORLD3D_HIT_TEST')
work=Path(sys.argv[1]).resolve()
work.mkdir(parents=True,exist_ok=True)
compiler=shutil.which('i686-w64-mingw32-g++')
if not compiler:
    raise RuntimeError('Install the i686 MinGW-w64 C++ compiler to build the Android renderer.')
cc=Path(compiler)
includes=(cc.parents[1]/'i686-w64-mingw32/include',cc.parents[1]/'include',Path('/usr/share/mingw-w64/include'))
header_file=next((d/'d3d9.h' for d in includes if (d/'d3d9.h').is_file()),None)
if header_file is None:
    raise RuntimeError('The MinGW-w64 D3D9 headers are required.')
header=header_file.read_text(encoding='utf-8')
def generate(iface,handlers):
    chunk=header.split('DECLARE_INTERFACE_IID_('+iface+',',1)[1].split('};',1)[0]
    methods=re.findall(r'STDMETHOD(_?)\(([^)]+)\)\(THIS_?(.*?)\)\s+PURE;',chunk,re.S)
    assert len(methods)==(119 if iface.endswith('Device9') else 17),len(methods)
    lines=[]
    for _,spec,args in methods:
        rt,method=map(str.strip,spec.split(',')) if ',' in spec else ('HRESULT',spec.strip())
        names=[];params=[]
        for i,arg in enumerate(args.strip().split(',')):
            if not arg: continue
            arg=' '.join(arg.split())
            if re.fullmatch(r'[\w]+',arg) or arg.endswith('*'):arg+=' arg'+str(i)
            names.append(re.search(r'\w+$',arg).group())
            params.append(arg)
        joined=','.join(names)
        expr='return real->'+method+'('+joined+');'
        if method=='QueryInterface':
            iid,out=names
            expr=(f'if(!{out})return E_POINTER; if({iid}==IID_IUnknown || {iid}==IID_{iface})'
                  f'{{*{out}=this; AddRef();return S_OK;}} '+expr)
        if method=='Release':expr='ULONG n=real->Release(); if(!n)delete this; return n;'
        if method in handlers:expr='return draw'+method+'('+joined+');'
        if method in barriers:expr=barriers[method]+' '+expr
        if iface=='IDirect3DDevice9' and os.environ.get('WORLD3D_METHOD_COUNTS')=='1':
            expr=f'++methodCounts[uiStart!=0][{len(lines)}]; '+expr
        lines.append(f'{rt} STDMETHODCALLTYPE {method}({",".join(params)}) override {{ {expr} }}')
    (work/(iface+'.inc')).write_text('\n'.join(lines))
barriers={}
generate('IDirect3D9',{'CreateDevice'})
barriers={
    'Release':'screen.releaseStaging();batch.flush(real);',
    'SetViewport':'screen.viewportKnown=false;',
    'UpdateTexture':'screen.change();',

}
for method in ['GetIndices','GetStreamSource','GetVertexDeclaration','GetLight','GetLightEnable','MultiplyTransform','CreateStateBlock',
               'GetPixelShaderConstantF','GetVertexShaderConstantF',
               'ValidateDevice','ProcessVertices','BeginScene','EndScene','SetRenderTarget','SetDepthStencilSurface',
               'DrawRectPatch','DrawTriPatch','GetRenderTargetData','StretchRect','UpdateSurface']:
    barriers[method]='batch.flush(real);'
barriers['CreateStateBlock']+='batch.allowStateBlocks();'
for method in ['GetRenderTargetData','GetFrontBufferData','CreateQuery','UpdateTexture','DrawRectPatch','DrawTriPatch']:
    barriers[method]='resolve.reject(13);'+barriers.get(method,'')
generate('IDirect3DDevice9',{'BeginStateBlock','EndStateBlock','Present','DrawIndexedPrimitive','DrawPrimitive','Reset',
    'GetRenderState','GetSamplerState','GetTextureStageState','GetTexture','GetTransform','GetMaterial','GetFVF',
    'UpdateSurface','StretchRect','ColorFill','SetRenderTarget','CreateIndexBuffer','CreateVertexBuffer','GetIndices','GetStreamSource','ProcessVertices',
    'SetStreamSource','SetTransform','SetLight','LightEnable','SetMaterial','SetTexture','SetFVF','SetIndices','SetVertexDeclaration',
    'SetRenderState','SetTextureStageState','SetSamplerState','Clear','DrawPrimitiveUP','DrawIndexedPrimitiveUP'})
subprocess.run([cc,*profile,'-std=c++17','-O2','-Wall','-Wextra','-Werror','-Wno-unused-parameter',
    '-fno-exceptions','-fno-rtti','-static','-shared','-I',work,here/'Device.cpp',here/'World3D.def',
    '-o',work/'world3d.bin','-s','-Wl,--kill-at','-Wl,--no-insert-timestamp','-luuid','-ldxguid',
    *(['-lcomctl32'] if hit_test else [])],check=True)
