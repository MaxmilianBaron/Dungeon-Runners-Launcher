#ifndef AARDVARK_COMBAT_H
#define AARDVARK_COMBAT_H
#include "profile.h"
#include <string.h>

/* A single foreground session. Never send player identity or world state to Android. */
typedef struct {
    uintptr_t actor, zone, target;
    DWORD sampled, used[2];
} CombatSession;

typedef struct { float view[16], projection[16]; } Camera;

static void transform(const float *m, const float *v, float *out) {
    for (int i = 0; i < 4; ++i)
        out[i] = v[0]*m[i] + v[1]*m[i+4] + v[2]*m[i+8] + m[i+12];
}

static unsigned screen_point(const Camera *camera, float x, float y, float z) {
    const float world[] = { x, y, z };
    float view[4], clip[4];
    transform(camera->view, world, view);
    transform(camera->projection, view, clip);
    if (!(clip[3] > 0 && clip[2] >= 0 && clip[2] <= clip[3])) return 0;
    x = 400 * (1 + clip[0] / clip[3]);
    y = 300 * (1 - clip[1] / clip[3]);
    if (!(x >= 16 && x < 784 && y >= 42 && y < 524) || (y < 146 && (x < 180 || x > 650))) return 0;
    return (unsigned)x | ((unsigned)y << 10);
}

static int unit_team(uintptr_t unit, int32_t *team) {
    uintptr_t desc = pointer(unit + 0x5c);
    uint8_t flags;
    if (!desc || !read_value(desc + 0x13c, &flags, 1) || (flags & 32) ||
        !read_value(unit + 0x124, team, 4)) return 0;
    return *team != -1 || read_value(desc + 0xc4, team, 4);
}

/* Use only living hostile stock units. Players, pets on our side, neutral
   vendors and units lacking a current visual cannot be candidates. */
static unsigned find_aim(uintptr_t base, CombatSession *s, uintptr_t ui, uintptr_t handler) {
    uintptr_t world = pointer(s->actor + 0x88), cam = pointer(ui + 0x1cc);
    uintptr_t device = pointer(cam + 0x3c);
    int32_t team, here[2];
    Camera camera;
    if (!world || pointer(pointer(world) + 0xa4) != base + 0x1d9b30 ||
        pointer(cam) != base + 0x44fea8 || !device ||
        !read_value(device + 0x54, camera.view, 64) || !read_value(device + 0x14, camera.projection, 64) ||
        !read_value(s->actor + 0x90, here, sizeof here) || !unit_team(s->actor, &team) ||
        (team != 0 && team != 2) || (int32_t)pointer(s->actor + 0x148) > 0) return 0;
    uintptr_t first = pointer(world + 0xa3c), end = pointer(world + 0xa40);
    if (!first || end < first || end-first > 65536 || ((end-first) & 3)) return 0;
    unsigned best = 0;
    float distance = 36.f*36.f;
    uintptr_t selected = 0;
    for (uintptr_t pos = first; pos < end;) {
        uint32_t batch[128];
        unsigned size = end-pos < sizeof batch ? end-pos : sizeof batch;
        if (!read_value(pos, batch, size)) return 0;
        pos += size;
        for (unsigned i = 0; i < size / 4; ++i) {
            uintptr_t unit = batch[i];
            int32_t location[2], faction, hp, immune;
            if (!unit || pointer(unit) != base + 0x472940 || pointer(unit + 0x88) != world ||
                !read_value(unit + 0x90, location, sizeof location)) continue;
            float dx = ((float)location[0] - here[0])/256, dy = ((float)location[1] - here[1])/256;
            float d = dx*dx + dy*dy;
            if (unit == s->target) d *= .7f;
            if (d >= distance || !read_value(unit + 0x2f0, &hp, 4) || hp <= 0 ||
                !read_value(unit + 0x140, &immune, 4) || immune > 0 || !unit_team(unit, &faction) ||
                faction <= 0 || faction == 2 || faction == 100 || faction == 1000) continue;
            uintptr_t visual = pointer(unit + 0xb0);
            int32_t bounds[6];
            if (!visual || pointer(visual + 0xcc) != unit || !pointer(visual + 0xc0) ||
                !read_value(visual + 0x80, bounds, sizeof bounds)) continue;
            unsigned point = screen_point(&camera, ((float)bounds[0]+bounds[3])/512,
                ((float)bounds[1]+bounds[4])/512, ((float)bounds[2]+bounds[5])/512);
            if (point) { best = point; distance = d; selected = unit; }
        }
    }
    if (first != pointer(world + 0xa3c) || end != pointer(world + 0xa40)) return 0;
    /* A projected point only moves the cursor. Require the game's own
       attack cursor on a subsequent sample before permitting any click. */
    if (selected && selected == s->target) {
        uintptr_t cursor = pointer(handler + 0x24);
        unsigned count = pointer(cursor);
        char name[11];
        if ((count == 6 || count == 11) && read_value(cursor + 4, name, count) &&
            !memcmp(name, count == 6 ? "attack" : "attackClick", count)) best |= 1u << 20;
    }
    s->target = selected;
    return best;
}

static int needs_refill(int32_t value, int32_t maximum, unsigned percent) {
    return value >= 0 && maximum > 0 && (int64_t)value * 100 <= (int64_t)maximum * percent;
}

static enum TouchResult combat_sample(uintptr_t base, CombatSession *s, unsigned action, DWORD now,
                                      uintptr_t *icon, unsigned *aim) {
    static const CodeRange checks[] = {
        {0x65710,196,0xadf851dd}, {0x108e70,480,0xc25c34f5},
        {0x85210,1314,0x8c268dbb}, {0x27700,22,0x3acee5e1}
    };
    static const unsigned panels[] = {0x228,0x230,0x23c,0x254,0x260,0x270};
    if (world_ready(base) != TouchApplied) return TouchBusy;
    uintptr_t ui = pointer(base + 0x5314b0), zone = pointer(ui + 0x1b4);
    uintptr_t player = pointer(zone + 0xf8), actor = pointer(player + 0xb0);
    uintptr_t handler = pointer(ui + 0x1c4);
    uintptr_t focus = pointer(pointer(base + 0x533e20) + 0x1b4);
    if (!focus || (pointer(focus + 0x10) && pointer(focus + 0x10) != pointer(focus + 0x14)) ||
        pointer(actor) != base + 0x46de00 || pointer(actor + 0x14) != player ||
        pointer(handler) != base + 0x44a2e0 || pointer(handler + 0x1c) != ui) return TouchBusy;
    for (size_t i = 0; i < sizeof panels / sizeof *panels; ++i) {
        uintptr_t panel = pointer(ui + panels[i]);
        if (panel && (pointer(panel + 0xb4) & 8)) return TouchBusy;
    }
    int32_t current[2], maximum[2];
    if (!read_value(actor+0x2f0, current, sizeof current) || !read_value(actor+0x14c, maximum, sizeof maximum) ||
        current[0] <= 0 || maximum[0] <= 0 || current[1] < 0 || maximum[1] < 0) return TouchBusy;
    if (action == AssistBegin) {
        if (!matches_code(base, checks, sizeof checks / sizeof *checks)) return TouchUnavailable;
        *s = (CombatSession){actor, zone, 0, now, {now-1000, now-1000}};
        return TouchApplied;
    }
    if (s->actor != actor || s->zone != zone || now - s->sampled > 1800) return TouchBusy;
    s->sampled = now;
    unsigned options = action - AssistPoll;
    if (options & 4) *aim = find_aim(base, s, ui, handler);
    for (unsigned i = 0; i < 2; ++i) {
        if (!(options & (1u << i)) || now - s->used[i] < 750 ||
            !needs_refill(current[i], maximum[i], i ? 40 : 55)) continue;
        s->used[i] = now;
        if (select_icon(base, 1+i, icon) == TouchApplied) break;
        *icon = 0;
    }
    return TouchApplied;
}
#endif
