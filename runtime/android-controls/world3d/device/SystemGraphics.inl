// Forward shader validation and debug diagnostics to the same runtime as the device.
#include <cstring>

static HMODULE graphicsBackend(){
    static auto dll=LoadLibraryW(L"C:\\windows\\system32\\d3d9.dll");
    return dll;
}
// Win32 returns a generic function pointer. Use the export's own signature
// and calling convention, and reject a lookup that resolves back to this DLL.
template<class Function>
static Function graphicsExport(const char* name,Function self) noexcept {
    const HMODULE module=graphicsBackend();
    const FARPROC address=module?GetProcAddress(module,name):nullptr;
    if(!address)return nullptr;
    Function target;
    static_assert(sizeof(target)==sizeof(address));
    std::memcpy(&target,&address,sizeof(target));
    return target==self?nullptr:target;
}
extern "C" void* WINAPI Direct3DShaderValidatorCreate9(){
    static const auto call=graphicsExport("Direct3DShaderValidatorCreate9",&Direct3DShaderValidatorCreate9);
    return call?call():nullptr;
}
extern "C" void WINAPI DebugSetMute(){
    static const auto call=graphicsExport("DebugSetMute",&DebugSetMute);
    if(call)call();
}
