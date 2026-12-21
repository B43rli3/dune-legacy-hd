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

#ifndef HDHOTKEYHELP_H
#define HDHOTKEYHELP_H

#include <HDUI.h>
#include <globals.h>
#include <FileClasses/TextManager.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <string>
#include <vector>

/**
    HD overview of all keyboard shortcuts (F9 in a game, HD look only). Keys that work by key position
    (the build grid) are labelled with the letter of the player's keyboard layout; the others by their letter.
*/
class HDHotkeyHelp {
public:
    /// draws the overview centered in area (the map area of the game screen)
    static void draw(const SDL_FRect& area) {
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr) {
            return;
        }

        struct Entry { std::string keys; std::string text; };
        struct Section { std::string title; std::vector<Entry> entries; };

        const auto pos = [](SDL_Scancode scancode) {
            const char* name = SDL_GetKeyName(SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false));
            return std::string((name != nullptr) ? name : "?");
        };
        const std::string buildKeys = pos(SDL_SCANCODE_Q) + " " + pos(SDL_SCANCODE_W) + " " + pos(SDL_SCANCODE_E) + " / "
                                    + pos(SDL_SCANCODE_A) + " " + pos(SDL_SCANCODE_S) + " " + pos(SDL_SCANCODE_D) + " / "
                                    + pos(SDL_SCANCODE_Z) + " " + pos(SDL_SCANCODE_X) + " " + pos(SDL_SCANCODE_C);

        std::vector<Section> left = {
            { _("Units"), {
                { "M", _("Move") }, { "A", _("Attack") }, { "C", _("Capture") }, { "H", _("Return harvester") },
                { "R", _("Repair") }, { "D", _("Carryall drop") }, { "Q", _("Deploy MCV") }, { "Ctrl+K", _("Destruct devastator") },
                { "W", _("Guard") }, { "E", _("Area Guard") }, { "S", _("Stop") }, { "B", _("Ambush") },
                { "J", _("Hunt") }, { "V", _("Retreat") },
            } },
            { _("Groups"), {
                { "Ctrl+1..9", _("Make group") }, { "1..9", _("Select group") }, { "0", _("Deselect all") }, { "Ctrl+0", _("Remove from groups") },
            } },
        };
        // the mouse: rally points are original, the rest comes with the modern controls (options)
        std::vector<Entry> mouse = { { _("Right click"), _("Rally point (factory selected)") } };
        if(settings.general.modernControls) {
            mouse.push_back({ _("Shift+Right click"), _("Queue orders") });
            mouse.push_back({ _("Double click"), _("All units of this kind on screen") });
        }
        left.push_back({ _("Mouse"), mouse });
        const std::vector<Section> right = {
            { _("Buildings"), {
                { buildKeys, _("Build grid slot") }, { "P", _("Place structure") }, { "U", _("Upgrade") },
                { "G", _("Next construction yard") }, { "F", _("Next factory") }, { "O", _("All ornithopters") },
            } },
            { _("Game"), {
                { "F8", _("Classic / HD look") }, { "F1 F2 F3", _("Zoom level") }, { "Space", _("Pause") }, { "- / +", _("Game speed") },
                { "Enter", _("Chat") }, { "Alt+Enter", _("Fullscreen") }, { "F10 / F11", _("Sound / music") }, { "T / F12", _("Time / FPS") },
                { "Ctrl+P", _("Screenshot") }, { "Esc", _("Menu") }, { "F9", _("This overview") },
            } },
        };

        constexpr float LINE = 11.0f;
        constexpr float TITLE = 15.0f;
        constexpr float GAP = 5.0f;
        const auto columnHeight = [&](const std::vector<Section>& column) {
            float h = 0.0f;
            for(const Section& section : column) h += TITLE + LINE * static_cast<float>(section.entries.size()) + GAP;
            return h;
        };
        const float panelW = std::min(area.w - 16.0f, 440.0f);
        const float panelH = std::min(area.h - 16.0f, 34.0f + std::max(columnHeight(left), columnHeight(right)) + 10.0f);
        const SDL_FRect panel = { area.x + (area.w - panelW) / 2.0f, area.y + (area.h - panelH) / 2.0f, panelW, panelH };
        pUI->drawPart(HDUI::Panel, panel);
        pUI->drawText(_("Hotkeys"), HDUI::Title, 15.0f, pUI->getColor("text"), SDL_FRect{ panel.x, panel.y + 8.0f, panel.w, 18.0f }, HDUI::Align::Center);

        const float colW = (panel.w - 40.0f) / 2.0f;
        const auto drawColumn = [&](const std::vector<Section>& column, float x) {
            float y = panel.y + 32.0f;
            for(const Section& section : column) {
                pUI->drawText(section.title, HDUI::Title, 10.0f, pUI->getColor("sand_hi"), SDL_FRect{ x, y, colW, TITLE - 3.0f }, HDUI::Align::Left);
                y += TITLE;
                for(const Entry& entry : section.entries) {
                    // the key(s) on a small plate, the meaning beside it
                    const float keySize = 7.5f;
                    const float keyW = std::clamp(pUI->getTextWidth(entry.keys, HDUI::Title, keySize) + 6.0f, 14.0f, colW * 0.55f);
                    const SDL_FRect plate = { x, y + 1.0f, keyW, LINE - 2.0f };
                    pUI->drawPart(HDUI::PlateSand, plate);
                    pUI->drawText(entry.keys, HDUI::Title, pUI->fitTextSize(entry.keys, HDUI::Title, keySize, keyW - 4.0f, 5.0f), pUI->getColor("text_sand"), plate, HDUI::Align::Center);
                    const SDL_FRect textRect = { x + keyW + 5.0f, y, colW - keyW - 5.0f, LINE };
                    pUI->drawText(entry.text, HDUI::Body, pUI->fitTextSize(entry.text, HDUI::Body, 8.5f, textRect.w, 6.0f), pUI->getColor("text"), textRect, HDUI::Align::Left);
                    y += LINE;
                }
                y += GAP;
            }
        };
        drawColumn(left, panel.x + 16.0f);
        drawColumn(right, panel.x + 24.0f + colW);
    }
};

#endif // HDHOTKEYHELP_H
