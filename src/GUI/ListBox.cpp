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

#include <misc/SDL3Compat.h>
#include <GUI/ListBox.h>
#include <HDUI.h>

ListBox::ListBox() {
    enableResizing(true,true);

    pBackground = nullptr;
    pForeground = nullptr;
    color = COLOR_DEFAULT;
    bAutohideScrollbar = true;
    bHighlightSelectedElement = true;
    firstVisibleElement = 0;
    selectedElement = -1;
    lastClickTime = 0;

    scrollbar.setOnChange(std::bind(&ListBox::onScrollbarChange, this));
    resize(ListBox::getMinimumSize().x, ListBox::getMinimumSize().y);
}

ListBox::~ListBox() {
    invalidateTextures();
}

void ListBox::handleMouseMovement(Sint32 x, Sint32 y, bool insideOverlay) {
    scrollbar.handleMouseMovement(x - getSize().x + scrollbar.getSize().x,y,insideOverlay);
}

bool ListBox::handleMouseLeft(Sint32 x, Sint32 y, bool pressed) {
    int scrollbarWidth = isScrollbarVisible() ? scrollbar.getSize().x : 0;

    if((x>=0) && (x < getSize().x - scrollbarWidth)
        && (y>=0) && (y < getSize().y)) {

        if(pressed == true) {
            int index = ((y - 1) / GUIStyle::getInstance().getListBoxEntryHeight()) + firstVisibleElement;
            if((index >= 0) && (index < getNumEntries())) {
                selectedElement = index;

                if(SDL_GetTicks() - lastClickTime < 200) {
                    if(pOnDoubleClick) {
                        pOnDoubleClick();
                    }
                } else {
                    lastClickTime = SDL_GetTicks();
                    updateList();
                    if(pOnSingleClick) {
                        pOnSingleClick();
                    }
                    if(pOnSelectionChange) {
                        pOnSelectionChange(true);
                    }
                    setActive();
                }
            }
        }

        scrollbar.handleMouseLeft(x - getSize().x + scrollbar.getSize().x,y,pressed);
        return true;
    } else {
        return scrollbar.handleMouseLeft(x - getSize().x + scrollbar.getSize().x,y,pressed);
    }
}

bool ListBox::handleMouseWheel(Sint32 x, Sint32 y, bool up)  {
    // forward mouse wheel event to scrollbar
    return scrollbar.handleMouseWheel(0,0,up);
}

bool ListBox::handleKeyPress(SDL_KeyboardEvent& key) {
    Widget::handleKeyPress(key);
    if(isActive()) {
        switch(key.key) {
            case SDLK_UP: {
                if(selectedElement > 0) {
                    setSelectedItem(selectedElement-1, true);
                }
            } break;

            case SDLK_DOWN: {
                if(selectedElement < getNumEntries()-1 ) {
                    setSelectedItem(selectedElement+1, true);
                }
            } break;

            default: {
            } break;
        }

        scrollbar.handleKeyPress(key);
    }
    scrollbar.handleKeyPress(key);
    return true;
}

void ListBox::draw(Point position) {
    if(isVisible() == false) {
        return;
    }

    if(HDUI* pUI = HDUI::get()) {
        // HD look: dark field, Exo 2 entries, the selected entry on a band in the house color
        const SDL_FRect rect = { static_cast<float>(position.x), static_cast<float>(position.y),
                                 static_cast<float>(getSize().x), static_cast<float>(getSize().y) };
        SDL_Color glow = pUI->getGlowColor();
        glow.a = isActive() ? 200 : 70;
        // opaque: drop down lists lie over other widgets
        const SDL_Color field = pUI->getColor("field");
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer, field.r, field.g, field.b, 255);
        const SDL_FRect inner = { rect.x + 1.0f, rect.y + 1.0f, rect.w - 2.0f, rect.h - 2.0f };
        SDL_RenderFillRect(renderer, &inner);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        pUI->drawPart(HDUI::Field, rect, glow);

        const float rowH = static_cast<float>(GUIStyle::getInstance().getListBoxEntryHeight());
        const float scrollW = isScrollbarVisible() ? static_cast<float>(scrollbar.getSize().x) : 0.0f;
        const float sizePx = std::clamp(rowH * 0.78f, 10.0f, 16.0f);
        const SDL_Rect clip = { position.x + 1, position.y + 1, getSize().x - 2 - static_cast<int>(scrollW), getSize().y - 2 };
        SDL_Rect oldClip;
        const bool bHadClip = SDL_RenderClipEnabled(renderer);
        SDL_GetRenderClipRect(renderer, &oldClip);
        SDL_Rect newClip = clip;
        if(bHadClip) {
            SDL_GetRectIntersection(&oldClip, &clip, &newClip);
        }
        SDL_SetRenderClipRect(renderer, &newClip);

        float y = rect.y + 1.0f;
        for(int i = firstVisibleElement; i < getNumEntries() && y < rect.y + rect.h; i++, y += rowH) {
            const SDL_FRect row = { rect.x + 2.0f, y, rect.w - 4.0f - scrollW, rowH };
            if(bHighlightSelectedElement && i == selectedElement) {
                SDL_Color band = pUI->getGlowColor();
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(renderer, band.r, band.g, band.b, 70);
                SDL_RenderFillRect(renderer, &row);
            }
            const SDL_FRect textRect = { row.x + 4.0f, row.y, row.w - 6.0f, row.h };
            pUI->drawText(getEntry(i), HDUI::Body, pUI->fitTextSize(getEntry(i), HDUI::Body, sizePx, textRect.w), pUI->getColor(i == selectedElement ? "text" : "text_dim"), textRect, HDUI::Align::Left);
        }

        SDL_SetRenderClipRect(renderer, bHadClip ? &oldClip : nullptr);

        if(isScrollbarVisible()) {
            scrollbar.draw(Point(position.x + getSize().x - scrollbar.getSize().x, position.y));
        }
        return;
    }

    updateTextures();

    if(pBackground != nullptr) {
        SDL_Rect dest = calcDrawingRect(pBackground.get(), position.x, position.y);
        sdl3::renderTexture(renderer, pBackground.get(), nullptr, &dest);
    }

    SDL_Rect dest = calcDrawingRect(pForeground.get(), position.x + 2, position.y + 1);
    sdl3::renderTexture(renderer, pForeground.get(), nullptr, &dest);

    Point ScrollBarPos = position;
    ScrollBarPos.x += getSize().x - scrollbar.getSize().x;

    if(isScrollbarVisible()) {
        scrollbar.draw(ScrollBarPos);
    }
}

void ListBox::resize(Uint32 width, Uint32 height) {
    Widget::resize(width,height);

    scrollbar.resize(scrollbar.getMinimumSize().x,height);

    updateList();
}

void ListBox::setActive() {
    Widget::setActive();

    if((selectedElement == -1) && (getNumEntries() > 0)) {
        selectedElement = 0;
        updateList();
        if(pOnSelectionChange) {
            pOnSelectionChange(false);
        }
    }
}

void ListBox::setSelectedItem(int index, bool bInteractive) {
    bool bChanged = (index != selectedElement);

    if(index <= -1) {
        selectedElement = -1;
        updateList();
    } else if((index >= 0) && (index < getNumEntries())) {
        selectedElement = index;

        int numVisibleElements = ((getSize().y - 2) / GUIStyle::getInstance().getListBoxEntryHeight()) + 1;

        if(selectedElement >= firstVisibleElement+numVisibleElements - 1) {
            firstVisibleElement = selectedElement-(numVisibleElements-1) + 1;
        } else if(selectedElement < firstVisibleElement) {
            firstVisibleElement = selectedElement;
        }

        if(firstVisibleElement > getNumEntries() - numVisibleElements) {
            firstVisibleElement = std::max(0,getNumEntries() - numVisibleElements + 1);
        }

        scrollbar.setCurrentValue(firstVisibleElement);

        updateList();
    }

    if(bChanged && pOnSelectionChange) {
        pOnSelectionChange(bInteractive);
    }
}

void ListBox::updateTextures() {
    Widget::updateTextures();

    if (!pBackground) {
        pBackground = convertSurfaceToTexture(GUIStyle::getInstance().createWidgetBackground(getSize().x, getSize().y));
    }

    if (!pForeground) {
        // create surfaces
        int surfaceHeight = getSize().y - 2;
        if (surfaceHeight < 0) {
            surfaceHeight = 0;
        }

        sdl2::surface_ptr pForegroundSurface = sdl2::surface_ptr{ GUIStyle::getInstance().createEmptySurface(getSize().x - 4, surfaceHeight, true) };

        int numVisibleElements = static_cast<int>(surfaceHeight / GUIStyle::getInstance().getListBoxEntryHeight());
        for (int i = firstVisibleElement; i < firstVisibleElement + numVisibleElements; ++i) {
            if (i >= getNumEntries())
                break;

            sdl2::surface_ptr pSurface = sdl2::surface_ptr{ GUIStyle::getInstance().createListBoxEntry( getSize().x - 4, getEntry(i),
                                                                                                        bHighlightSelectedElement && (i == selectedElement),
                                                                                                        color) };

            SDL_Rect dest = calcDrawingRect(pSurface.get(), 0, (i - firstVisibleElement) * static_cast<int>(GUIStyle::getInstance().getListBoxEntryHeight()));
            SDL_BlitSurface(pSurface.get(), nullptr, pForegroundSurface.get(), &dest);
        }
        pForeground = convertSurfaceToTexture(std::move(pForegroundSurface));
    }
}

void ListBox::updateList() {
    invalidateTextures();

    // create surfaces
    int surfaceHeight = getSize().y - 2;
    if(surfaceHeight < 0) {
        surfaceHeight = 0;
    }

    const int numVisibleElements = surfaceHeight / GUIStyle::getInstance().getListBoxEntryHeight();

    scrollbar.setRange(0,std::max(0,getNumEntries() - numVisibleElements));
    scrollbar.setBigStepSize(std::max(1, numVisibleElements-1));
}
