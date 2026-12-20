/*
 *  This file is part of Dune Legacy.
 *
 *  Dune Legacy is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  Dune Legacy is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with Dune Legacy.  If not, see <http://www.gnu.org/licenses/>.
 */


#include <HDIcons.h>
#include <HDUI.h>
#include <misc/SDL3Compat.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

/*
    All shapes are signed distance functions in a 32 x 32 design box (negative inside). The renderer turns them into
    pixels with an analytic soft edge, so one shape gives clean results from 16 to 128 pixels.
*/
namespace {

struct V2 { float x, y; };

inline float length(float x, float y) { return std::sqrt(x * x + y * y); }

/// distance to a segment minus the radius (a capsule)
float capsule(V2 p, V2 a, V2 b, float r) {
    const float px = p.x - a.x;
    const float py = p.y - a.y;
    const float bx = b.x - a.x;
    const float by = b.y - a.y;
    const float h = std::clamp((px * bx + py * by) / std::max(bx * bx + by * by, 1e-6f), 0.0f, 1.0f);
    return length(px - bx * h, py - by * h) - r;
}

float ring(V2 p, V2 c, float radius, float width) {
    return std::abs(length(p.x - c.x, p.y - c.y) - radius) - width / 2.0f;
}

float disc(V2 p, V2 c, float radius) {
    return length(p.x - c.x, p.y - c.y) - radius;
}

/// axis aligned box around center c with half size h
float box(V2 p, V2 c, V2 h) {
    const float dx = std::abs(p.x - c.x) - h.x;
    const float dy = std::abs(p.y - c.y) - h.y;
    return length(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f);
}

/// signed distance to a closed polygon
float polygon(V2 p, const std::vector<V2>& v) {
    float d = 1e9f;
    bool inside = false;
    for(size_t i = 0, j = v.size() - 1; i < v.size(); j = i++) {
        d = std::min(d, capsule(p, v[j], v[i], 0.0f));
        if(((v[i].y > p.y) != (v[j].y > p.y)) && (p.x < (v[j].x - v[i].x) * (p.y - v[i].y) / (v[j].y - v[i].y) + v[i].x)) {
            inside = !inside;
        }
    }
    return inside ? -d : d;
}

float arrowShape(V2 p) {
    static const std::vector<V2> arrow = { { 3.0f, 2.5f }, { 3.0f, 24.0f }, { 8.5f, 19.0f }, { 12.5f, 27.5f },
                                           { 16.5f, 25.8f }, { 12.6f, 17.6f }, { 19.8f, 17.6f } };
    return polygon(p, arrow) - 0.4f;
}

/// four chevrons pointing at the center
float moveShape(V2 p) {
    const V2 c = { 16.0f, 16.0f };
    float d = disc(p, c, 2.2f);
    for(int i = 0; i < 4; i++) {
        const float a = i * 1.5707963f;
        const float ca = std::cos(a);
        const float sa = std::sin(a);
        const auto at = [&](float along, float across) { return V2{ c.x + ca * along - sa * across, c.y + sa * along + ca * across }; };
        d = std::min(d, capsule(p, at(7.0f, 0.0f), at(12.0f, 5.0f), 1.5f));
        d = std::min(d, capsule(p, at(7.0f, 0.0f), at(12.0f, -5.0f), 1.5f));
    }
    return d;
}

/// ring with four ticks and a dot
float attackShape(V2 p) {
    const V2 c = { 16.0f, 16.0f };
    float d = std::min(ring(p, c, 8.5f, 2.6f), disc(p, c, 1.8f));
    d = std::min(d, capsule(p, V2{ 16.0f, 2.5f }, V2{ 16.0f, 9.5f }, 1.3f));
    d = std::min(d, capsule(p, V2{ 16.0f, 22.5f }, V2{ 16.0f, 29.5f }, 1.3f));
    d = std::min(d, capsule(p, V2{ 2.5f, 16.0f }, V2{ 9.5f, 16.0f }, 1.3f));
    d = std::min(d, capsule(p, V2{ 22.5f, 16.0f }, V2{ 29.5f, 16.0f }, 1.3f));
    return d;
}

/// corner brackets around a dot
float captureShape(V2 p) {
    float d = disc(p, V2{ 16.0f, 16.0f }, 2.6f);
    for(const auto& [sx, sy] : { std::pair{ -1.0f, -1.0f }, { 1.0f, -1.0f }, { -1.0f, 1.0f }, { 1.0f, 1.0f } }) {
        const V2 corner = { 16.0f + sx * 11.0f, 16.0f + sy * 11.0f };
        d = std::min(d, capsule(p, corner, V2{ corner.x - sx * 6.0f, corner.y }, 1.4f));
        d = std::min(d, capsule(p, corner, V2{ corner.x, corner.y - sy * 6.0f }, 1.4f));
    }
    return d;
}

/// arrow down into a ring
float dropShape(V2 p) {
    float d = ring(p, V2{ 16.0f, 20.0f }, 8.0f, 2.2f);
    d = std::min(d, capsule(p, V2{ 16.0f, 3.0f }, V2{ 16.0f, 19.0f }, 1.5f));
    d = std::min(d, capsule(p, V2{ 16.0f, 20.5f }, V2{ 11.0f, 15.0f }, 1.5f));
    d = std::min(d, capsule(p, V2{ 16.0f, 20.5f }, V2{ 21.0f, 15.0f }, 1.5f));
    return d;
}

/// U-turn arrow: up on the right, over the top, down on the left with the head
float returnShape(V2 p) {
    const V2 c = { 16.0f, 14.0f };
    const float r = 7.5f;
    float arc = (p.y <= c.y) ? ring(p, c, r, 3.0f) : std::min(disc(p, V2{ c.x - r, c.y }, 1.5f), disc(p, V2{ c.x + r, c.y }, 1.5f));
    float d = std::min(arc, capsule(p, V2{ c.x + r, c.y }, V2{ c.x + r, 27.0f }, 1.5f));
    d = std::min(d, capsule(p, V2{ c.x - r, c.y }, V2{ c.x - r, 24.5f }, 1.5f));
    d = std::min(d, capsule(p, V2{ c.x - r, 25.0f }, V2{ c.x - r - 5.0f, 19.5f }, 1.5f));
    d = std::min(d, capsule(p, V2{ c.x - r, 25.0f }, V2{ c.x - r + 5.0f, 19.5f }, 1.5f));
    return d;
}

/// building with a gate
float deployShape(V2 p) {
    static const std::vector<V2> house = { { 4.5f, 15.0f }, { 16.0f, 5.0f }, { 27.5f, 15.0f }, { 27.5f, 27.5f }, { 4.5f, 27.5f } };
    const float d = polygon(p, house) - 0.6f;
    const float gate = box(p, V2{ 16.0f, 23.5f }, V2{ 3.6f, 4.6f });
    const float window = box(p, V2{ 16.0f, 14.8f }, V2{ 2.0f, 2.0f });
    return std::max(d, -std::min(gate, window));
}

/// eight-pointed burst
float destructShape(V2 p) {
    std::vector<V2> star;
    for(int i = 0; i < 16; i++) {
        const float a = i * 3.14159265f / 8.0f - 3.14159265f / 2.0f;
        const float r = (i % 2 == 0) ? 13.5f : 6.0f;
        star.push_back(V2{ 16.0f + std::cos(a) * r, 16.5f + std::sin(a) * r });
    }
    return std::max(polygon(p, star) - 0.5f, -disc(p, V2{ 16.0f, 16.5f }, 2.6f));
}

/// wrench: diagonal handle, open jaw at the top right
float repairShape(V2 p) {
    float d = capsule(p, V2{ 7.0f, 25.0f }, V2{ 19.0f, 13.0f }, 2.6f);
    const float head = std::max(disc(p, V2{ 21.5f, 10.5f }, 7.0f), -disc(p, V2{ 25.5f, 6.5f }, 3.8f));
    d = std::min(d, head);
    return std::max(d, -disc(p, V2{ 7.0f, 25.0f }, 1.1f));
}

/// tick of a checkbox
float checkShape(V2 p) {
    return std::min(capsule(p, V2{ 6.0f, 17.0f }, V2{ 13.0f, 24.0f }, 2.6f), capsule(p, V2{ 13.0f, 24.0f }, V2{ 26.0f, 8.0f }, 2.6f));
}

/// arrow head down
float chevronShape(V2 p) {
    return std::min(capsule(p, V2{ 8.0f, 12.0f }, V2{ 16.0f, 20.5f }, 2.8f), capsule(p, V2{ 16.0f, 20.5f }, V2{ 24.0f, 12.0f }, 2.8f));
}


/// arrow to the left out of an open door frame
float exitShape(V2 p) {
    float d = capsule(p, V2{ 14.0f, 5.0f }, V2{ 27.0f, 5.0f }, 1.5f);
    d = std::min(d, capsule(p, V2{ 27.0f, 5.0f }, V2{ 27.0f, 27.0f }, 1.5f));
    d = std::min(d, capsule(p, V2{ 27.0f, 27.0f }, V2{ 14.0f, 27.0f }, 1.5f));
    d = std::min(d, capsule(p, V2{ 21.0f, 16.0f }, V2{ 5.0f, 16.0f }, 1.7f));
    d = std::min(d, capsule(p, V2{ 5.0f, 16.0f }, V2{ 11.0f, 10.0f }, 1.7f));
    d = std::min(d, capsule(p, V2{ 5.0f, 16.0f }, V2{ 11.0f, 22.0f }, 1.7f));
    return d;
}

/// sheet of paper with a folded corner
float newMapShape(V2 p) {
    static const std::vector<V2> page = { { 7.0f, 3.5f }, { 19.0f, 3.5f }, { 25.5f, 10.0f }, { 25.5f, 28.5f }, { 7.0f, 28.5f } };
    static const std::vector<V2> fold = { { 18.0f, 4.0f }, { 18.0f, 11.0f }, { 25.0f, 11.0f } };
    const float d = polygon(p, page) - 0.4f;
    return std::max(d, -(polygon(p, fold) + 0.9f));
}

/// folder
float loadShape(V2 p) {
    static const std::vector<V2> back = { { 3.5f, 7.5f }, { 12.0f, 7.5f }, { 14.5f, 10.5f }, { 28.5f, 10.5f }, { 28.5f, 26.5f }, { 3.5f, 26.5f } };
    static const std::vector<V2> front = { { 3.5f, 26.5f }, { 7.0f, 14.5f }, { 30.0f, 14.5f }, { 26.5f, 26.5f } };
    const float d = polygon(p, back) - 0.4f;
    // the front flap is cut out by a thin gap so both parts read
    const float f = polygon(p, front) - 0.4f;
    return std::min(std::max(d, -(f + 1.2f)), f);
}

/// disk with a label and a shutter
float saveShape(V2 p) {
    static const std::vector<V2> disk = { { 4.0f, 4.0f }, { 23.5f, 4.0f }, { 28.0f, 8.5f }, { 28.0f, 28.0f }, { 4.0f, 28.0f } };
    const float d = polygon(p, disk) - 0.4f;
    const float shutter = box(p, V2{ 15.0f, 8.5f }, V2{ 6.0f, 3.2f });
    const float label = box(p, V2{ 16.0f, 21.0f }, V2{ 8.0f, 4.5f });
    return std::max(d, -std::min(shutter, label));
}

/// curved arrow: an upper half circle ending in an arrow head (mirrored for redo)
float undoShape(V2 p) {
    const V2 c = { 17.0f, 19.0f };
    const float r = 8.5f;
    const float arc = (p.y <= c.y) ? ring(p, c, r, 3.2f) : disc(p, V2{ c.x + r, c.y }, 1.6f);
    float d = std::min(arc, capsule(p, V2{ c.x + r, c.y }, V2{ c.x + r - 1.0f, 26.0f }, 1.6f));
    // head on the left end, pointing down
    static const std::vector<V2> head = { { c.x - r - 6.5f, c.y - 1.0f }, { c.x - r + 6.5f, c.y - 1.0f }, { c.x - r, c.y + 7.0f } };
    d = std::min(d, polygon(p, head) - 0.4f);
    return d;
}

/// two persons
float playersShape(V2 p) {
    float d = std::min(disc(p, V2{ 11.5f, 10.0f }, 4.2f), disc(p, V2{ 21.5f, 11.5f }, 3.8f));
    const float body1 = std::max(disc(p, V2{ 11.5f, 26.0f }, 9.0f), p.y - 27.5f);
    const float body2 = std::max(disc(p, V2{ 22.0f, 26.5f }, 8.0f), p.y - 27.5f);
    d = std::min(d, std::min(body1, body2 + 0.0f));
    return d;
}

/// gear wheel
float settingsShape(V2 p) {
    const V2 c = { 16.0f, 16.0f };
    float d = disc(p, c, 9.0f);
    for(int i = 0; i < 8; i++) {
        const float a = i * 3.14159265f / 4.0f;
        const V2 dir = { std::cos(a), std::sin(a) };
        d = std::min(d, capsule(p, V2{ c.x + dir.x * 8.0f, c.y + dir.y * 8.0f }, V2{ c.x + dir.x * 12.0f, c.y + dir.y * 12.0f }, 2.2f));
    }
    return std::max(d, -disc(p, c, 3.6f));
}

/// crate with cross braces
float choamShape(V2 p) {
    const float outer = box(p, V2{ 16.0f, 17.0f }, V2{ 11.5f, 10.5f }) - 0.5f;
    float braces = box(p, V2{ 16.0f, 17.0f }, V2{ 8.5f, 7.5f });
    braces = std::max(braces, -std::min(capsule(p, V2{ 7.5f, 9.5f }, V2{ 24.5f, 24.5f }, 1.4f), capsule(p, V2{ 24.5f, 9.5f }, V2{ 7.5f, 24.5f }, 1.4f)));
    return std::max(outer, -braces);
}

/// flag on a pole
float teamsShape(V2 p) {
    static const std::vector<V2> flag = { { 9.5f, 4.5f }, { 27.0f, 8.0f }, { 22.0f, 12.0f }, { 27.0f, 16.5f }, { 9.5f, 18.0f } };
    return std::min(capsule(p, V2{ 8.0f, 4.0f }, V2{ 8.0f, 28.5f }, 1.6f), polygon(p, flag) - 0.4f);
}

/// shield (guard)
float shieldShape(V2 p, V2 c, float scale) {
    const auto at = [&](float x, float y) { return V2{ c.x + (x - 16.0f) * scale, c.y + (y - 16.0f) * scale }; };
    const std::vector<V2> shield = { at(16.0f, 3.5f), at(26.5f, 7.0f), at(25.5f, 17.0f), at(16.0f, 28.5f), at(6.5f, 17.0f), at(5.5f, 7.0f) };
    const float outer = polygon(p, shield) - 0.3f * scale;
    // engraved: a hollow line inside the shield
    return std::max(outer, -(std::abs(outer + 3.2f * scale) - 0.9f * scale));
}

float guardShape(V2 p) {
    return shieldShape(p, V2{ 16.0f, 16.0f }, 1.0f);
}

/// small shield in a ring (area guard)
float areaGuardShape(V2 p) {
    return std::min(shieldShape(p, V2{ 16.0f, 16.0f }, 0.55f), ring(p, V2{ 16.0f, 16.0f }, 12.5f, 2.0f));
}

/// octagon with a bar cut out (stop)
float stopShape(V2 p) {
    std::vector<V2> octagon;
    for(int i = 0; i < 8; i++) {
        const float a = (i + 0.5f) * 3.14159265f / 4.0f;
        octagon.push_back(V2{ 16.0f + 12.5f * std::cos(a), 16.0f + 12.5f * std::sin(a) });
    }
    return std::max(polygon(p, octagon), -capsule(p, V2{ 10.0f, 16.0f }, V2{ 22.0f, 16.0f }, 1.9f));
}

/// half closed eye (ambush)
float ambushShape(V2 p) {
    const float lens = std::max(disc(p, V2{ 16.0f, 30.0f }, 19.0f), disc(p, V2{ 16.0f, 2.0f }, 19.0f));
    const float outline = std::abs(lens) - 1.3f;
    const float lid = capsule(p, V2{ 4.5f, 16.0f }, V2{ 27.5f, 16.0f }, 1.3f);
    const float pupil = std::max(disc(p, V2{ 16.0f, 17.0f }, 4.2f), -(p.y - 16.0f));
    float d = std::min(std::min(outline, lid), pupil);
    // lashes of the lowered lid
    for(const float x : { 9.0f, 16.0f, 23.0f }) {
        d = std::min(d, capsule(p, V2{ x, 16.0f }, V2{ x + (x - 16.0f) * 0.15f, 21.0f }, 1.0f));
    }
    return d;
}

/// three chevrons forward (hunt)
float huntShape(V2 p) {
    float d = 1e9f;
    for(const float x : { 6.0f, 13.5f, 21.0f }) {
        d = std::min(d, capsule(p, V2{ x, 7.0f }, V2{ x + 6.0f, 16.0f }, 1.7f));
        d = std::min(d, capsule(p, V2{ x + 6.0f, 16.0f }, V2{ x, 25.0f }, 1.7f));
    }
    return d;
}

/// arrow back to a base line (retreat)
float retreatShape(V2 p) {
    float d = capsule(p, V2{ 5.0f, 6.0f }, V2{ 5.0f, 26.0f }, 1.6f);
    d = std::min(d, capsule(p, V2{ 10.0f, 16.0f }, V2{ 27.0f, 16.0f }, 1.8f));
    d = std::min(d, capsule(p, V2{ 10.0f, 16.0f }, V2{ 16.5f, 9.5f }, 1.8f));
    d = std::min(d, capsule(p, V2{ 10.0f, 16.0f }, V2{ 16.5f, 22.5f }, 1.8f));
    return d;
}

/// mirror modes: a frame with the mirror line(s)
float mirrorShape(V2 p, int mode) {
    float d = std::abs(box(p, V2{ 16.0f, 16.0f }, V2{ 11.0f, 11.0f })) - 1.3f;
    if(mode == 1 || mode == 3) {
        d = std::min(d, capsule(p, V2{ 16.0f, 4.0f }, V2{ 16.0f, 28.0f }, 1.3f));
    }
    if(mode == 2 || mode == 3) {
        d = std::min(d, capsule(p, V2{ 4.0f, 16.0f }, V2{ 28.0f, 16.0f }, 1.3f));
    }
    if(mode == 4) {
        d = std::min(d, capsule(p, V2{ 5.0f, 27.0f }, V2{ 27.0f, 5.0f }, 1.1f));
        d = std::min(d, disc(p, V2{ 16.0f, 16.0f }, 3.0f));
    }
    return d;
}

struct Style {
    std::function<float(V2)> shape;
    SDL_Color color;        ///< middle tone of the fill; lighter at the top, darker at the bottom
    float outline;          ///< dark outline width in design units
};

SDL_Color uiColor(const char* name, SDL_Color fallback) {
    HDUI* pUI = HDUI::get();
    return (pUI != nullptr) ? pUI->getColor(name) : fallback;
}

Style getStyle(HDIcon icon) {
    switch(icon) {
        case HDIcon::Arrow:         return { arrowShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.4f };
        case HDIcon::Move:          return { moveShape, uiColor("ok", SDL_Color{ 79, 195, 106, 255 }), 1.3f };
        case HDIcon::Attack:        return { attackShape, uiColor("bad", SDL_Color{ 229, 72, 58, 255 }), 1.3f };
        case HDIcon::Capture:       return { captureShape, uiColor("warn", SDL_Color{ 240, 185, 58, 255 }), 1.3f };
        case HDIcon::CarryallDrop:  return { dropShape, SDL_Color{ 120, 200, 255, 255 }, 1.3f };
        case HDIcon::Return:        return { returnShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Deploy:        return { deployShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Destruct:      return { destructShape, uiColor("bad", SDL_Color{ 229, 72, 58, 255 }), 1.3f };
        case HDIcon::Repair:        return { repairShape, uiColor("ok", SDL_Color{ 79, 195, 106, 255 }), 1.3f };
        case HDIcon::Chevron:       return { chevronShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::ChevronUp:     return { [](V2 p) { return chevronShape(V2{ p.x, 32.0f - p.y }); }, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Check:         return { checkShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Exit:          return { exitShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::NewMap:        return { newMapShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Load:          return { loadShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Save:          return { saveShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Undo:          return { undoShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Redo:          return { [](V2 p) { return undoShape(V2{ 32.0f - p.x, p.y }); }, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Players:       return { playersShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Settings:      return { settingsShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Choam:         return { choamShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Teams:         return { teamsShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::MirrorNone:        return { [](V2 p) { return mirrorShape(p, 0); }, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.2f };
        case HDIcon::MirrorHorizontal:  return { [](V2 p) { return mirrorShape(p, 1); }, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.2f };
        case HDIcon::MirrorVertical:    return { [](V2 p) { return mirrorShape(p, 2); }, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.2f };
        case HDIcon::MirrorBoth:        return { [](V2 p) { return mirrorShape(p, 3); }, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.2f };
        case HDIcon::MirrorPoint:       return { [](V2 p) { return mirrorShape(p, 4); }, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.2f };
        case HDIcon::Guard:         return { guardShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::AreaGuard:     return { areaGuardShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Stop:          return { stopShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Ambush:        return { ambushShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Hunt:          return { huntShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        case HDIcon::Retreat:       return { retreatShape, uiColor("sand_hi", SDL_Color{ 217, 189, 140, 255 }), 1.3f };
        default:                    return { arrowShape, SDL_Color{ 255, 255, 255, 255 }, 1.3f };
    }
}

inline float channel(Uint8 c, float f) {
    return std::clamp(c * f, 0.0f, 255.0f);
}

} // namespace

sdl2::surface_ptr renderHDIcon(HDIcon icon, int size, bool withShadow) {
    const Style style = getStyle(icon);
    sdl2::surface_ptr surface{ sdl3::createRGBSurfaceWithFormat(0, size, size, 32, SDL_PIXELFORMAT_ARGB8888) };
    if(!surface || !SDL_LockSurface(surface.get())) {
        return nullptr;
    }
    const float unit = 32.0f / size;        // design units per pixel
    const float aa = std::max(unit, 0.35f);  // edge softness; at least a third of a design unit for big icons
    for(int y = 0; y < size; y++) {
        Uint32* pRow = reinterpret_cast<Uint32*>(static_cast<Uint8*>(surface->pixels) + y * surface->pitch);
        for(int x = 0; x < size; x++) {
            const V2 p = { (x + 0.5f) * unit, (y + 0.5f) * unit };
            const float d = style.shape(p);
            const float fill = std::clamp(0.5f - d / aa, 0.0f, 1.0f);
            const float line = std::clamp(0.5f - (d - style.outline) / aa, 0.0f, 1.0f);
            float shadow = 0.0f;
            if(withShadow) {
                const float dShadow = style.shape(V2{ p.x - 0.8f, p.y - 1.2f }) - style.outline;
                shadow = 0.45f * std::clamp(1.0f - dShadow / 2.2f, 0.0f, 1.0f);
            }

            // vertical gradient over the box (1.15 at the top to 0.8 at the bottom), light on the upper edges
            const float t = std::clamp(p.y / 32.0f, 0.0f, 1.0f);
            const float f = 1.15f - 0.35f * t;
            float r = channel(style.color.r, f);
            float g = channel(style.color.g, f);
            float b = channel(style.color.b, f);
            const float rim = (style.shape(V2{ p.x, p.y - 1.0f }) > d) ? 0.0f : 0.25f * std::clamp(1.0f + (d + 1.0f) * 0.8f, 0.0f, 1.0f);
            r += (255.0f - r) * rim;
            g += (255.0f - g) * rim;
            b += (255.0f - b) * rim;

            // shadow, outline over it, fill over that (premultiplied)
            float outA = shadow;
            float outR = 0.0f, outG = 0.0f, outB = 0.0f;
            const auto over = [&](float cr, float cg, float cb, float a) {
                outR = cr * a + outR * (1.0f - a);
                outG = cg * a + outG * (1.0f - a);
                outB = cb * a + outB * (1.0f - a);
                outA = a + outA * (1.0f - a);
            };
            over(8.0f, 9.0f, 11.0f, line);
            over(r, g, b, fill);

            const float inv = (outA > 0.0f) ? 1.0f / outA : 0.0f;
            pRow[x] = sdl3::mapRGBA(surface.get(), static_cast<Uint8>(std::clamp(outR * inv, 0.0f, 255.0f)),
                                    static_cast<Uint8>(std::clamp(outG * inv, 0.0f, 255.0f)),
                                    static_cast<Uint8>(std::clamp(outB * inv, 0.0f, 255.0f)),
                                    static_cast<Uint8>(std::clamp(outA * 255.0f, 0.0f, 255.0f)));
        }
    }
    SDL_UnlockSurface(surface.get());
    return surface;
}

SDL_FPoint getHDIconHotspot(HDIcon icon) {
    switch(icon) {
        case HDIcon::Arrow:         return SDL_FPoint{ 3.0f / 32.0f, 2.5f / 32.0f };
        case HDIcon::CarryallDrop:  return SDL_FPoint{ 0.5f, 20.0f / 32.0f };
        default:                    return SDL_FPoint{ 0.5f, 0.5f };
    }
}
