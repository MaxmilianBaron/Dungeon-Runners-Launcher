#ifndef AARDVARK_INPUT_PROFILE_H
#define AARDVARK_INPUT_PROFILE_H
#include <windows.h>
#include <stdint.h>
#include <string.h>

#define TOUCH_MESSAGE L"Aardvark.Touch.1"
#define TOUCH_RESULT L"Aardvark.Touch.Result"
#define TOUCH_AIM L"Aardvark.Touch.Aim"
#define TOUCH_MAGIC 0x41524400
enum { AssistPoll = 4, AssistBegin = 12 };

enum TouchResult {
    TouchApplied = 1, TouchUnavailable, TouchBusy, TouchUnsupported, TouchEmpty,
    TouchLate, TouchFocus, TouchPanel, TouchSession
};

/* Use one high resolution time base for both ends of a request. The
   emulated tick count can jump between updates of the shared clock. */
static DWORD input_millis(void) {
    LARGE_INTEGER counter, frequency;
    if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0 ||
        !QueryPerformanceCounter(&counter)) return GetTickCount();
    uint64_t ticks = (uint64_t)counter.QuadPart, hz = (uint64_t)frequency.QuadPart;
    return (DWORD)((ticks / hz) * 1000 + (ticks % hz) * 1000 / hz);
}

static int timely_input(unsigned action, DWORD deadline, DWORD started, DWORD finished) {
    DWORD age = finished - (deadline - 750u);
    if (action < AssistPoll) return age < 750u;
    return age <= 650u && finished - started <= 350u;
}

typedef struct { uint32_t address, size, hash; } CodeRange;
static const CodeRange profile[] = {
    {0x380e0, 364, 0x2306746f}, {0x37d60, 849, 0x4bb91080},
    {0x37cb0, 167, 0x844e57ec}, {0x39130, 136, 0xc9a0e4a1},
    {0x38880, 1669, 0x2620d68d}, {0x38f10, 261, 0xf272a873},
    {0x39020, 262, 0xca29ed56}
};

/* The window thread owns the UI and world list during a synchronous
   sample. Under Wine even reading our own process through the server for
   each unit can stall that thread. Check local readable spans once per
   callback. No permissions, object data or pointers survive the sample. */
typedef struct { uintptr_t first, end; } SampleRegion;
static SampleRegion regions[64];
static unsigned regionCount;
static int sampling;

static void begin_sample(void) { regionCount = 0; sampling = 1; }
static void end_sample(void) { sampling = 0; regionCount = 0; }

static int readable_span(uintptr_t address, uintptr_t end) {
    for (unsigned i = regionCount; i; --i) {
        if (address >= regions[i-1].first && end <= regions[i-1].end) return 1;
    }
    MEMORY_BASIC_INFORMATION memory;
    if (VirtualQuery((void*)address, &memory, sizeof memory) != sizeof memory ||
        memory.State != MEM_COMMIT || (memory.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
        !(memory.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                             PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return 0;
    uintptr_t first = (uintptr_t)memory.BaseAddress;
    if (memory.RegionSize > UINTPTR_MAX - first || address < first || end > first + memory.RegionSize) return 0;
    if (regionCount < sizeof regions / sizeof *regions)
        regions[regionCount++] = (SampleRegion){first, first + memory.RegionSize};
    return 1;
}

static int read_value(uintptr_t address, void *value, SIZE_T size) {
    if (address < 0x10000 || !size || size > UINTPTR_MAX - address) return 0;
    if (!sampling) {
        SIZE_T read = 0;
        return ReadProcessMemory(GetCurrentProcess(), (const void*)address, value, size, &read) && read == size;
    }
    if (!readable_span(address, address + size)) return 0;
    memcpy(value, (const void*)address, size);
    return 1;
}

static uintptr_t pointer(uintptr_t address) {
    uint32_t value = 0;
    return read_value(address, &value, sizeof(value)) ? value : 0;
}

static int matches_code(uintptr_t base, const CodeRange *ranges, size_t count) {
    for (size_t i = 0; i < count; i++) {
        uint8_t bytes[2048];
        if (ranges[i].size > sizeof(bytes) || !read_value(base + ranges[i].address, bytes, ranges[i].size)) return 0;
        uint32_t hash = 2166136261u;
        for (unsigned j = 0; j < ranges[i].size; j++) hash = (hash ^ bytes[j]) * 16777619u;
        if (hash != ranges[i].hash) return 0;
    }
    return 1;
}

static int supported(uintptr_t base) {
    if (base != 0x400000 || (pointer(base) & 0xffff) != IMAGE_DOS_SIGNATURE) return 0;
    uintptr_t header = pointer(base + 0x3c);
    if (header > 4096 || pointer(base + header) != IMAGE_NT_SIGNATURE) return 0;
    WORD architecture;
    if (!read_value(base + header + 4, &architecture, 2) || architecture != IMAGE_FILE_MACHINE_I386) return 0;
    return matches_code(base, profile, sizeof(profile) / sizeof(profile[0]));
}

static uintptr_t find_icon(uintptr_t base, uintptr_t node, uintptr_t label, unsigned depth, unsigned *budget) {
    if (!node || !*budget) return 0;
    --*budget;
    if (depth > 24) return 0;
    if (pointer(node) == base + 0x44aeb0 && pointer(node + 0x174) == label) return node;
    for (uintptr_t child = pointer(node + 0x18); child && *budget; child = pointer(child + 0x20)) {
        if (pointer(child + 0x14) != node) return 0;
        uintptr_t found = find_icon(base, child, label, depth + 1, budget);
        if (found) return found;
    }
    return 0;
}

static enum TouchResult world_ready(uintptr_t base) {
    uintptr_t ui = pointer(base + 0x5314b0);
    if (!ui || !(pointer(ui + 0xb4) & 8)) return TouchUnavailable;
    uintptr_t zone = pointer(ui + 0x1b4), avatar = pointer(zone + 0xf8);
    if (pointer(zone) != base + 0x4ab1b8 || pointer(avatar) != base + 0x49b468 ||
        !pointer(zone + 0xf0) || !pointer(avatar + 0x80) || !pointer(avatar + 0x98)) return TouchUnavailable;
    if (pointer(ui + 0x180)) return TouchBusy;
    for (unsigned i = 0x1d8; i <= 0x1e0; i += 4) {
        uintptr_t panel = pointer(ui + i);
        if (panel && (pointer(panel + 0xb4) & 8)) return TouchBusy;
    }
    uintptr_t chat = pointer(ui + 0x21c), prompt = pointer(ui + 0x268);
    if ((chat && (pointer(chat + 0x20c) & 255)) || (prompt && (pointer(prompt + 0x179) & 255))) return TouchBusy;
    return TouchApplied;
}

static enum TouchResult select_icon(uintptr_t base, unsigned action, uintptr_t *result) {
    *result = 0;
    if (action < 1 || action > 3) return TouchUnavailable;
    enum TouchResult ready = world_ready(base);
    if (ready != TouchApplied) return ready;
    uintptr_t ui = pointer(base + 0x5314b0);
    uintptr_t list = pointer(ui + 0x234);
    if (pointer(list) != base + 0x44b150) return TouchUnavailable;
    uintptr_t label = pointer(list + 0x1ac + (action - 1) * 4);
    unsigned budget = 256;
    uintptr_t icon = label ? find_icon(base, list, label, 0, &budget) : 0;
    if (!icon || !pointer(icon + 0x16c)) return TouchUnavailable;
    uintptr_t first = pointer(icon + 0x17c), end = pointer(icon + 0x180);
    if (!first || end <= first || end - first > 256 || ((end - first) & 3)) return TouchEmpty;
    *result = icon;
    return TouchApplied;
}
#endif
