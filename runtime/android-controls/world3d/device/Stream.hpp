#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cmath>

namespace world3d {
using U = uint32_t;
using Byte = uint8_t;
constexpr U MiB = 1024u * 1024u;
constexpr U signature = 0x31505344; // DSP1, little endian
constexpr U version = 2;
constexpr U slots = 3;
constexpr U capacity = 9 * MiB;
constexpr U materialBytes = 56 * MiB;
constexpr U maxCalls = 4096;
constexpr U maxImages = 4096;
constexpr U maxPixels = 4096;
constexpr U maxVerts = 65535;
constexpr U maxTris = 131072;
constexpr U align4(U x) {return (x + 3u) & ~3u;}
enum State : U { available, writing, ready, reading };
enum Feature : U {
    EngineHud=1, GeometryWorld=2, CompositeHud=4, UIOnly=8, NativePanelTransform=16,
    NativeWorld=32, NativeMaterials=64
};
enum Flags : U {
    Blend=1, Add=2, Alpha=4, NoDepth=8, NoWrite=16, Unlit=32,
    ClampX=64, ClampY=128, Mod2=256, Mod4=512, UseTint=1024,
    BackCull=2048, FrontCull=4096, Multiply=8192, ColorAdd=16384,
    Shadow=32768, Screen=65536, ClampAlpha=131072, ScreenBlend=262144
};
// A control page and three fixed slots. The producer owns 'writing', the
// consumer owns 'reading'. A slow reader can miss frames but cannot stall Play.
// All offsets and sizes are 32-bit on both sides. No pointers cross the ABI.
struct Slot { U state, frame, epoch, reserved; };
struct Control {
    U magic, abi, bytes, seed;
    U epoch, heartbeat, accept, options;
    U frame, skipped, blocking, reset;
    U seen, lost, images, imageBytes;
    Slot slot[slots];
    U world, overlay, captured, fallback, hud, unsupported, materials, budget;
    U actorParts, terrain, effect, prop, cpuTime, fpsSpan, busyTime, status;
    // Timings separate original client work from the GL thread and display refresh.
    U gameBeforeDraw, worldCommands, uiCommands, guestSwap;
    U nativeSubmitUs, nativeFrames, actors, attachments;
    U visible, offscreen, merged, held, userShape, uiFormat, uiMissed, uiAccepted;
    U worldWorkUs, prepareUs, playUs, uploadUs, batches, scalarSets, scalarCalls, swapped;
    U profileStamp,profileCount,uiDrawUs,worldStateUs,otherUs,uiPrimitives,uiFromStream,profileHud,clientUs;
    U profiles[36*9];
    U bufferHits,bufferMisses,bufferSpace,bufferSaved;
    U hudBytes,hudDynamic,hudCost,hudFormat,hudPanels,hudImages;
    U mapCopies,mapReuse,mapUs,mapChanges,hudStageUs,auxiliaryDraws,auxiliaryUs,auxiliaryClears;
    U pressure,textureBytes,retiredKiB,workerUs;
    U articulated,observations,skyTint;
    U isolated,ambiguities,carryCount,flowCount;
    U mapKey,landConfirmed,landFringe,landVbo,landTextures;
    U bankBytes,bankHits,bankSaved,bankUpload;
    U phase,stage;
    U supported,boundsReused,contacts,corrected,largestShift,fencePolls;
    U contactChecks,contactCuts,focusChecks,priorDrift,joinedDrift,focusDrift;
    U groundCalls;
    U hudPayload,hudCopied,hudReused;
    U soleChecks,focusSoles,soleBefore,soleAfter;
    U trackMatches,trackResumed,trackRedirected;
    U drawnMeshes,boundTextures,changedUniforms;
    U instanced,joinedBytes,rampProbes,focusMiss;
    U motionSteps,motionHolds;
    U generatedIndices,rebasedIndices,sparePanelBytes,opaqueCount;
    U lostTarget[4],guestEvictions;
    // Keep counters at stable byte offsets for saved GPU measurements.
    U lightFrame,lightDelayed,lightMerged;
    U reservedGeometry[8];
    U resolvePasses,resolveSaved,resolveRejected,resolveMisses,resolveResumed,resolveCause;
    U worldArea,partialWorld,worldReused,scenerySaved,sceneryRestored,reliefFrames,glowFrames,glowTime;
    U reservedAnimation[15];
    U travelViews,travelDepth,travelTight,travelTightDepth;
    U reservedViews[4];
    U presentTravel,presentDepth,composerStamp,glowViews;
    U retainedImages,savedImagesKiB,reloadedKiB,uploadedKiB;
    U heldViews,heldDepth,orbitViews,orbitDraws;
    U terrainPairs,terrainMixed;
};
static_assert(offsetof(Control,composerStamp)==2128,"WorldEngine composer stamp");
struct Matrix {float a[16];};
struct Frame {
    U epoch, number, length, count;
    U vertexBytes, imageBytes, materials, generation;
    U missing, dropped, duplicate, triangles;
    U time, hud, viewWidth, viewHeight;
    U actors, props, terrain, effects;
    U hudCalls, uiCount, mode, horizon;
    Matrix view, projection;
};
struct Image { U start, bytes, width, height, pitch, format, key, generation; };
struct Mesh {
    U start, vertices, triangles, fvf;
    U material, flags, tint, ref;
    U identity, source, blend, extra;
    Matrix model;
};
static_assert(offsetof(Control,terrainPairs)==2168&&sizeof(Control)==2176);
static_assert(offsetof(Control,retainedImages)==2136&&offsetof(Control,orbitDraws)==2164);
static_assert(offsetof(Control,travelViews)==2088&&offsetof(Control,glowViews)==2132);
static_assert(offsetof(Control,fencePolls)==1784&&offsetof(Control,resolvePasses)==1972);
static_assert(offsetof(Control,lightFrame)==1928&&offsetof(Control,lightMerged)==1936);
static_assert(offsetof(Control,reliefFrames)==2016&&offsetof(Control,glowTime)==2024);
static_assert(sizeof(Slot)==16 && sizeof(Control)<=4096 && sizeof(Frame)==224);
static_assert(sizeof(Mesh)==112 && sizeof(Image)==32 && sizeof(Matrix)==64);
constexpr U payload=sizeof(Frame)+maxCalls*sizeof(Mesh);
constexpr U imageTable=4096+slots*capacity;
constexpr U imageStart=imageTable+maxImages*sizeof(Image);
constexpr U bankStart=imageStart+materialBytes;
constexpr U bankCapacity=6*MiB;
constexpr U total=bankStart+bankCapacity;
inline Byte* at(Byte* ptr,U i){return ptr+4096+i*capacity;}
inline U stride(U fvf) {
    switch(fvf) {
    case 0x112: return 32; // XYZ, normal, UV
    case 0x152: return 36; // XYZ, normal, color, UV
    case 0x242: return 32;
    case 0x142: return 24; // XYZ, color, UV
    case 0x144: return 28; // XYZRHW, color, UV
    case 0x102: return 20;
    case 0x104: return 24;
    case 0x42: return 16;
    case 0x44: return 20;
    case 0x1c4: return 32;
    case 0x1c2: return 28;
    case 0x252: return 44;
    case 0x212: return 40;
    default: return 0;
    }
}
constexpr U bc1=0x31545844u, bc2=0x33545844u, bc3=0x35545844u;
inline bool block(U fmt){return fmt==bc1||fmt==bc2||fmt==bc3;}
inline U pitch(U fmt,U w){
    if(block(fmt))return ((w+3)/4)*(fmt==bc1?8:16);
    switch(fmt){
    case 20:return w*3;
    case 21:case 22:case 32:case 33:return w*4;
    case 23:case 24:case 25:case 26:case 30:case 51:return w*2;
    case 28:case 50:return w;
    default:return 0;
    }
}
inline U lines(U fmt, U h){return block(fmt)?(h+3)/4:h;}
inline bool valid(const Image& m,U bound,U generation) {
    if(!m.width||!m.height||m.width>maxPixels||m.height>maxPixels||
       m.generation!=generation||m.start>=bound||m.bytes>bound-m.start||
       m.pitch!=pitch(m.format,m.width)||!m.pitch||!m.key)return false;
    return m.bytes==m.pitch*lines(m.format,m.height);
}
// The low byte contains mode flags. Upper bits count bytes reserved at the
// opposite end of the slot for dynamic panel images. Only positions and
// indices in the contiguous prefix are submitted to the vertex buffer.
static_assert(capacity<0x01000000u && (capacity&3u)==0);
inline U tailSize(const Frame& f) {return f.mode>>8;}
inline U frameSpace(const Frame& f) {
    U n=tailSize(f);
    return n<=capacity && f.length<=capacity-n?capacity-n-f.length:0;
}
inline U reservePixels(Frame& f,U n) {
    if(!n||n>capacity||align4(n)>frameSpace(f))return 0;
    f.mode+=align4(n)<<8;
    return capacity-tailSize(f);
}
inline bool valid(const Frame& f,U epoch){
    return epoch!=0 && f.epoch==epoch && f.count<=maxCalls &&
        f.uiCount<=maxCalls-f.count && (!f.uiCount || (f.mode&CompositeHud)) && f.length>=payload && f.length<=capacity &&
        !(tailSize(f)&3u) && tailSize(f)<=capacity-f.length && !(f.length&3u) &&
        f.vertexBytes==f.length-payload && f.imageBytes<=materialBytes &&
        f.materials<maxImages && f.generation && f.viewWidth && f.viewHeight &&
        f.viewWidth<=16384 && f.viewHeight<=16384;
}
// Secondary material is optional. Its high byte is a fixed function colour op.
inline U secondary(const Mesh& m){return m.extra&0xfffu;}
inline U layerOp(const Mesh& m){return m.extra>>24;}
// Starts in [payload,capacity) point to the current slot, higher offsets
// refer to immutable ranges. Never expose the next generation to a reader.
struct MeshPool {
    const Byte* data=nullptr;
    U bytes=0;
    const Byte* at(const Byte* src,const Mesh& m) const{
        return m.start<capacity?src+m.start:data+(m.start-capacity);
    }
};
inline U gpuOffset(const Mesh& m,U bankBase){
    return m.start<capacity?m.start-payload:bankBase+(m.start-capacity);
}
inline bool valid(const Mesh& m,const Frame& f,MeshPool pool={}){
    U step=stride(m.fvf);
    if(!step||m.vertices<3||m.vertices>maxVerts||m.triangles<1||m.triangles>maxTris||
       (m.start&3)||m.start<payload||m.material>f.materials||secondary(m)>f.materials)return false;
    const U len=m.vertices*step+m.triangles*6;
    if(m.start<capacity)return f.length<=capacity&&m.start<f.length&&len<=f.length-m.start;
    const U offset=m.start-capacity;
    return pool.data&&pool.bytes<=bankCapacity&&offset<pool.bytes&&len<=pool.bytes-offset;
}
inline bool sameGeometry(const Byte* src,const Frame& f,U previous,const Byte* incoming,U bytes) {
    return previous>=payload && previous<f.length && f.length<=capacity &&
        bytes<=f.length-previous && !std::memcmp(src+previous,incoming,bytes);
}
inline U mix(U h,U n){return (h^n)*16777619u;}
inline bool finite(const Matrix& m){
    for(float a:m.a)if(!std::isfinite(a)||std::abs(a)>1e8f)return false;
    return true;
}
inline bool same(const Matrix& a,const Matrix& b){return std::memcmp(&a,&b,sizeof(Matrix))==0;}
} // namespace world3d
