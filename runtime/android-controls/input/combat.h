#ifndef AARDVARK_COMBAT_H
#define AARDVARK_COMBAT_H
#include "profile.h"
#include <string.h>

/* A single foreground session. Never send player identity or world state to Android. */
typedef struct {
    uintptr_t actor, zone, target;
    DWORD sampled, used[2], lastAim;
    uintptr_t targetDesc, targetEntry;
} CombatSession;

enum { AimConfirmed = 1u << 20, SkillPicker = 1u << 21 };
/* Search beyond melee reach. The game still decides whether the attack
   can be used, whether to approach, and when the skill is ready. */
enum { SearchRadius = 96, AimGraceMs = 1800 };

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

static int cursor_is(uintptr_t handler, const char *name, unsigned length) {
    uintptr_t cursor = pointer(handler + 0x24);
    char text[16];
    return length <= sizeof text && cursor && pointer(cursor) == length &&
        read_value(cursor + 4, text, length) && !memcmp(text, name, length);
}

/* The extra input handler exists only while a targeted skill is armed.
   Never use a friend, corpse, inventory or dialog cursor as an attack. */
static int skill_picker(uintptr_t base, uintptr_t ui, uintptr_t actor, uintptr_t picker) {
    if (pointer(picker) != base + 0x463c50 || pointer(picker + 0x1c) != ui ||
        pointer(picker + 0x2c) != actor) return 0;
    uintptr_t skill = pointer(picker + 0x30), desc = pointer(skill + 0x5c);
    uint8_t kind;
    return skill && desc && read_value(desc + 0xec, &kind, 1) && (kind == 2 || kind == 5);
}

static int hostile(uintptr_t base, uintptr_t world, uintptr_t unit) {
    int32_t immune, faction;
    uint32_t state;
    /* A visible monster may not have a health update yet. Unit::setDead
       marks the unit itself. The attack cursor is still required to fire. */
    return unit && pointer(unit) == base + 0x472940 && pointer(unit + 0x88) == world &&
        read_value(unit + 0xa0, &state, 4) && !(state & 0x800u) &&
        read_value(unit + 0x140, &immune, 4) && immune <= 0 && unit_team(unit, &faction) &&
        faction > 0 && faction != 2 && faction != 100 && faction != 1000;
}

static int unit_position(uintptr_t unit, int32_t position[2]) {
    uintptr_t visual = pointer(unit + 0xb0);
    if (visual && pointer(visual + 0xcc) == unit)
        return read_value(visual + 0x68, position, 8);
    return read_value(unit + 0x90, position, 8);
}

static unsigned project_unit(const Camera *camera, uintptr_t unit) {
    uintptr_t visual = pointer(unit + 0xb0);
    int32_t bounds[6];
    if (!visual || pointer(visual + 0xcc) != unit || !pointer(visual + 0xc0) ||
        !read_value(visual + 0x80, bounds, sizeof bounds)) return 0;
    return screen_point(camera, ((float)bounds[0]+bounds[3])/512,
        ((float)bounds[1]+bounds[4])/512, ((float)bounds[2]+bounds[5])/512);
}

static unsigned confirm_aim(unsigned point, uintptr_t unit, uintptr_t ui, uintptr_t handler, uintptr_t picker) {
    if (!point) return 0;
    if (picker) {
        if (cursor_is(picker, "picktarget_valid", 16)) point |= AimConfirmed;
    } else if (pointer(ui + 0x2b0) == unit &&
               (cursor_is(handler, "attack", 6) || cursor_is(handler, "attackClick", 11))) {
        point |= AimConfirmed;
    }
    return point;
}

static int in_range(const int32_t *here, const int32_t *location, float *distance) {
    float dx = ((float)location[0] - here[0])/256, dy = ((float)location[1] - here[1])/256;
    *distance = dx*dx + dy*dy;
    return *distance < SearchRadius * SearchRadius;
}

static int keep_aim(CombatSession *s, unsigned point) {
    if (point & AimConfirmed) s->lastAim = s->sampled;
    return s->sampled - s->lastAim <= AimGraceMs;
}

/* Resolve a lock only from the current world's list. A camera turn may
   temporarily hide the unit without ending the lock. */
static unsigned find_aim(uintptr_t base, CombatSession *s, uintptr_t ui, uintptr_t handler, uintptr_t picker) {
    uintptr_t world = pointer(s->actor + 0x88), cam = pointer(ui + 0x1cc);
    uintptr_t device = pointer(cam + 0x3c);
    int32_t team, here[2];
    Camera camera;
    if (!world || pointer(pointer(world) + 0xa4) != base + 0x1d9b30 ||
        pointer(cam) != base + 0x44fea8 || !device ||
        !read_value(device + 0x54, camera.view, 64) || !read_value(device + 0x14, camera.projection, 64) ||
        !unit_position(s->actor, here) || !unit_team(s->actor, &team) ||
        (team != 0 && team != 2) || (int32_t)pointer(s->actor + 0x148) > 0) return 0;
    uintptr_t first = pointer(world + 0xa3c), end = pointer(world + 0xa40);
    if (!first || end < first || end-first > 65536 || ((end-first) & 3)) return 0;
    /* A stable list entry lets us refresh the camera and the one live
       target without re-reading every unit on each input frame. */
    if (s->target && s->targetEntry >= first && s->targetEntry < end &&
        pointer(s->targetEntry) == s->target && pointer(s->target + 0x5c) == s->targetDesc &&
        hostile(base, world, s->target)) {
        int32_t location[2]; float d;
        if (!unit_position(s->target, location)) return 0;
        if (in_range(here, location, &d)) {
            unsigned point = confirm_aim(project_unit(&camera, s->target), s->target, ui, handler, picker);
            if (keep_aim(s, point)) return point;
        }
    }
    unsigned best = 0;
    float distance = SearchRadius * SearchRadius;
    uintptr_t selected = 0, entry = 0;
    uintptr_t blockedEntry = 0;
    unsigned blockedPoint = 0;
    int locked = 0;
    for (uintptr_t pos = first; pos < end && !locked;) {
        uint32_t batch[128];
        unsigned size = end-pos < sizeof batch ? end-pos : sizeof batch;
        if (!read_value(pos, batch, size)) return 0;
        pos += size;
        for (unsigned i = 0; i < size / 4; ++i) {
            uintptr_t unit = batch[i];
            int32_t location[2];
            if (!unit || pointer(unit) != base + 0x472940 || !unit_position(unit, location)) continue;
            float d;
            if (!in_range(here, location, &d)) continue;
            int same = unit == s->target && pointer(unit + 0x5c) == s->targetDesc;
            if ((!same && d >= distance) || !hostile(base, world, unit)) continue;
            if (same) {
                unsigned point = confirm_aim(project_unit(&camera, unit), unit, ui, handler, picker);
                if (!keep_aim(s, point)) {
                    /* A tree, UI element or a long turn must not permanently
                       prevent acquisition of another visible enemy. */
                    blockedEntry = pos - size + i * 4;
                    blockedPoint = point;
                    continue;
                }
                locked = 1;
                selected = unit;
                entry = pos - size + i * 4;
                best = point;
                break;
            }
            unsigned point = project_unit(&camera, unit);
            if (point) { best = point; distance = d; selected = unit; entry = pos - size + i * 4; }
        }
    }
    uint32_t current[2];
    if (!read_value(world + 0xa3c, current, sizeof current) || first != current[0] || end != current[1]) return 0;
    if (blockedEntry && !selected) {
        s->targetEntry = blockedEntry;
        return blockedPoint;
    }
    if (!locked) s->lastAim = s->sampled;
    s->target = selected;
    s->targetEntry = entry;
    s->targetDesc = selected ? pointer(selected + 0x5c) : 0;
    return best;
}

/* The client stores current life and mana with eight fractional bits.
   Maxima are whole points. Preserve the fractional part at the threshold. */
static int needs_refill(int32_t current_q8, int32_t max_points, unsigned percent) {
    return current_q8 >= 0 && max_points > 0 && percent <= 100 &&
           (int64_t)current_q8 * 100 <= (int64_t)max_points * 256 * percent;
}

static enum TouchResult combat_sample(uintptr_t base, CombatSession *s, unsigned action, DWORD now,
                                      uintptr_t *icon, unsigned *aim) {
    static const CodeRange checks[] = {
        {0x65710,196,0xadf851dd}, {0x108e70,480,0xc25c34f5},
        {0x85210,1314,0x8c268dbb}, {0x27700,22,0x3acee5e1},
        {0x7bbd0,174,0xdf176d48}, {0x83620,74,0x9e961d4f},
        {0xa0b40,543,0xaab03be1}, {0xa0d70,686,0x8c6f15e7},
        {0x10cb70,60,0x21e70cea}
    };
    static const unsigned panels[] = {0x228,0x230,0x23c,0x254,0x260,0x270};
    if (world_ready(base) != TouchApplied) return TouchBusy;
    uintptr_t ui = pointer(base + 0x5314b0), zone = pointer(ui + 0x1b4);
    uintptr_t player = pointer(zone + 0xf8), actor = pointer(player + 0xb0);
    uintptr_t handler = pointer(ui + 0x1c4);
    uintptr_t focus = pointer(pointer(base + 0x533e20) + 0x1b4);
    if (!focus || (pointer(focus + 0x10) && pointer(focus + 0x10) != pointer(focus + 0x14))) return TouchFocus;
    if (pointer(actor) != base + 0x46de00 || pointer(actor + 0x14) != player ||
        pointer(handler) != base + 0x44a2e0 || pointer(handler + 0x1c) != ui) return TouchSession;
    uintptr_t picker = pointer(ui + 0x1c8);
    if (picker && (action == AssistBegin || action < AssistPoll + 4 ||
                   !skill_picker(base, ui, actor, picker))) return TouchPanel;
    for (size_t i = 0; i < sizeof panels / sizeof *panels; ++i) {
        uintptr_t panel = pointer(ui + panels[i]);
        if (panel && (pointer(panel + 0xb4) & 8)) return TouchPanel;
    }
    int32_t current[2], maximum[2];
    if (!read_value(actor+0x2f0, current, sizeof current) || !read_value(actor+0x14c, maximum, sizeof maximum) ||
        current[0] <= 0 || maximum[0] <= 0 || current[1] < 0 || maximum[1] < 0) return TouchSession;
    if (action == AssistBegin) {
        if (!matches_code(base, checks, sizeof checks / sizeof *checks)) return TouchUnavailable;
        *s = (CombatSession){.actor = actor, .zone = zone, .sampled = now, .used = {now-1000, now-1000}};
        return TouchApplied;
    }
    if (s->actor != actor || s->zone != zone || now - s->sampled > 1800) return TouchSession;
    s->sampled = now;
    unsigned options = action - AssistPoll;
    /* A large pack can make a world scan expensive. Resolve the player's
       supplies first and never click an attack on the same sample. */
    for (unsigned i = 0; i < 2; ++i) {
        if (!(options & (1u << i)) || now - s->used[i] < 750 ||
            !needs_refill(current[i], maximum[i], i ? 40 : 55)) continue;
        s->used[i] = now;
        if (select_icon(base, 1+i, icon) == TouchApplied) {
            *aim = picker ? SkillPicker : 0;
            return TouchApplied;
        }
        *icon = 0;
    }
    if (options & 4) {
        *aim = find_aim(base, s, ui, handler, picker);
        if (picker) *aim |= SkillPicker;
    }
    return TouchApplied;
}
#endif
