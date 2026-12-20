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
#include <GUI/dune/ChatManager.h>
#include <cmath>
#include <HDUI.h>

#include <FileClasses/FontManager.h>
#include <GUI/dune/DuneStyle.h>
#include <misc/draw_util.h>
#include <misc/string_util.h>
#include <globals.h>

#include <ctime>
#include <algorithm>

#define MAX_MESSAGESHOWTIME     11000
#define MAX_NUMBEROFMESSAGES    25
#define LEFT_BORDER_WIDTH       70

ChatManager::ChatManager() = default;

ChatManager::~ChatManager() = default;

void ChatManager::draw(Point position)
{
    // delete all old messages
    Uint32 currentTime = SDL_GetTicks();
    while(chatMessages.empty() == false && chatMessages.front().messageTime + MAX_MESSAGESHOWTIME < currentTime) {
        chatMessages.pop_front();
    }

    // determine maximum vertical size of username and time
    int maxUsernameSizeY = 0;
    int maxTimeSizeY = 0;
    for(const ChatMessage& chatMessage : chatMessages) {
        if(chatMessage.messageType == MSGTYPE_NORMAL) {
            maxUsernameSizeY = std::max(maxUsernameSizeY, getWidth(chatMessage.pUsernameOrPictureTexture.get()));
            maxTimeSizeY = std::max(maxTimeSizeY, getWidth(chatMessage.pTimeTexture.get()));
        }
    }

    if(HDUI::get() != nullptr) {
        drawHD(position);
        return;
    }

    SDL_Rect timeDest = { position.x, position.y, 0, 0};
    SDL_Rect usernameOrPictureDest = { position.x + LEFT_BORDER_WIDTH, position.y, 0, 0};
    SDL_Rect messageDest = { position.x + LEFT_BORDER_WIDTH + maxUsernameSizeY, position.y, 0, 0};
    for(const ChatMessage& chatMessage : chatMessages) {

        if(chatMessage.messageType == MSGTYPE_NORMAL) {
            timeDest.w = getWidth(chatMessage.pTimeTexture.get());
            timeDest.h = getHeight(chatMessage.pTimeTexture.get());
            SDL_Rect tmpDest1 = timeDest;
            sdl3::renderTexture(renderer, chatMessage.pTimeTexture.get(), nullptr, &tmpDest1);

            usernameOrPictureDest.w = getWidth(chatMessage.pUsernameOrPictureTexture.get());
            usernameOrPictureDest.h = getHeight(chatMessage.pUsernameOrPictureTexture.get());
            usernameOrPictureDest.x = position.x + LEFT_BORDER_WIDTH + maxUsernameSizeY - getWidth(chatMessage.pUsernameOrPictureTexture.get());
            SDL_Rect tmpDest2 = usernameOrPictureDest;
            sdl3::renderTexture(renderer, chatMessage.pUsernameOrPictureTexture.get(), nullptr, &tmpDest2);

            messageDest.w = getWidth(chatMessage.pMessageTexture.get());
            messageDest.h = getHeight(chatMessage.pMessageTexture.get());
            SDL_Rect tmpDest3 = messageDest;
            sdl3::renderTexture(renderer, chatMessage.pMessageTexture.get(), nullptr, &tmpDest3);


        } else if(chatMessage.messageType == MSGTYPE_INFO) {
            SDL_Rect infoDest = calcDrawingRect(chatMessage.pMessageTexture.get(), position.x + LEFT_BORDER_WIDTH - 20, messageDest.y);
            sdl3::renderTexture(renderer, chatMessage.pMessageTexture.get(), nullptr, &infoDest);

            messageDest.h = getHeight(chatMessage.pMessageTexture.get());
        } else {
            // MSGTYPE_PICTURE
            SDL_Rect pictureDest = calcDrawingRect(chatMessage.pUsernameOrPictureTexture.get(), position.x + LEFT_BORDER_WIDTH - 30, messageDest.y, HAlign::Right);
            SDL_Rect infoDest = calcDrawingRect(chatMessage.pMessageTexture.get(), position.x + LEFT_BORDER_WIDTH - 20, messageDest.y);
            int maxHeight = std::max(pictureDest.h, infoDest.h);

            pictureDest.y = pictureDest.y + (maxHeight - pictureDest.h)/2;
            infoDest.y = infoDest.y + (maxHeight - infoDest.h)/2;

            sdl3::renderTexture(renderer, chatMessage.pUsernameOrPictureTexture.get(), nullptr, &pictureDest);
            sdl3::renderTexture(renderer, chatMessage.pMessageTexture.get(), nullptr, &infoDest);

            messageDest.h = maxHeight + 10;
        }

        timeDest.y += messageDest.h;
        usernameOrPictureDest.y += messageDest.h;
        messageDest.y += messageDest.h;
    }
}

void ChatManager::drawHD(Point position) {
    HDUI* pUI = HDUI::get();
    const Uint32 now = SDL_GetTicks();
    const float sizePx = 14.0f;
    const float lineHeight = 18.0f;
    const float maxWidth = std::min(440.0f, static_cast<float>(getSize().x) - 20.0f);   // logical pixels; stays left of the side bar at UI scale 2
    float y = static_cast<float>(position.y);

    for(const ChatMessage& message : chatMessages) {
        // fade out during the last second
        const Uint32 age = now - message.messageTime;
        const float fade = std::clamp((MAX_MESSAGESHOWTIME - static_cast<float>(age)) / 1000.0f, 0.0f, 1.0f);
        if(fade <= 0.0f) {
            continue;
        }

        std::string prefix;
        if(message.messageType == MSGTYPE_NORMAL) {
            prefix = message.hdUsername + ": ";
        }
        const float prefixWidth = prefix.empty() ? 0.0f : pUI->getTextWidth(prefix, HDUI::Title, sizePx);
        const float pictureWidth = (message.messageType == MSGTYPE_PICTURE && message.pUsernameOrPictureTexture) ? 40.0f : 0.0f;
        const float textWidth = maxWidth - prefixWidth - pictureWidth - 20.0f;
        std::vector<std::string> lines = greedyWordWrap(message.hdText, static_cast<int>(textWidth), [pUI, sizePx](const std::string& tmp) {
            return static_cast<int>(std::ceil(pUI->getTextWidth(tmp, HDUI::Body, sizePx)));
        });
        float widest = 0.0f;
        for(const std::string& line : lines) {
            widest = std::max(widest, pUI->getTextWidth(line, HDUI::Body, sizePx));
        }
        float height = std::max(lineHeight * lines.size(), pictureWidth > 0.0f ? 30.0f : 0.0f) + 8.0f;
        const SDL_FRect field = { static_cast<float>(position.x), y, widest + prefixWidth + pictureWidth + 20.0f, height };

        // dark translucent field with a thin glow line on the left (sand for info, house color for chat)
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 8, 8, 10, static_cast<Uint8>(170 * fade));
        SDL_RenderFillRect(renderer, &field);
        const SDL_Color accent = (message.messageType == MSGTYPE_NORMAL) ? pUI->getGlowColor() : pUI->getColor("sand_hi");
        SDL_SetRenderDrawColor(renderer, accent.r, accent.g, accent.b, static_cast<Uint8>(230 * fade));
        const SDL_FRect bar = { field.x, field.y, 3.0f, field.h };
        SDL_RenderFillRect(renderer, &bar);

        float x = field.x + 10.0f;
        if(pictureWidth > 0.0f) {
            float texW = 0.0f;
            float texH = 0.0f;
            SDL_GetTextureSize(message.pUsernameOrPictureTexture.get(), &texW, &texH);
            const float scale = std::min(32.0f / texW, 26.0f / texH);
            const SDL_FRect pic = { x, field.y + (field.h - texH * scale) / 2.0f, texW * scale, texH * scale };
            SDL_SetTextureAlphaModFloat(message.pUsernameOrPictureTexture.get(), fade);
            SDL_RenderTexture(renderer, message.pUsernameOrPictureTexture.get(), nullptr, &pic);
            SDL_SetTextureAlphaModFloat(message.pUsernameOrPictureTexture.get(), 1.0f);
            x += pictureWidth;
        }
        if(!prefix.empty()) {
            SDL_Color c = pUI->getGlowColor();
            c.a = static_cast<Uint8>(255 * fade);
            pUI->drawText(prefix, HDUI::Title, sizePx, c, SDL_FRect{ x, field.y + 4.0f, prefixWidth, lineHeight }, HDUI::Align::Left);
            x += prefixWidth;
        }
        SDL_Color textColor = (message.messageType == MSGTYPE_INFO) ? pUI->getColor("sand_hi") : pUI->getColor("text");
        textColor.a = static_cast<Uint8>(255 * fade);
        float lineY = field.y + 4.0f + ((pictureWidth > 0.0f) ? std::max(0.0f, (height - 8.0f - lineHeight * lines.size()) / 2.0f) : 0.0f);
        for(const std::string& line : lines) {
            pUI->drawText(line, HDUI::Body, sizePx, textColor, SDL_FRect{ x, lineY, widest + 2.0f, lineHeight }, HDUI::Align::Left);
            lineY += lineHeight;
        }

        y += height + 4.0f;
    }
}

void ChatManager::addChatMessage(const std::string& username, const std::string& message)
{
    char timestring[80];
    time_t unixtime = time(nullptr);
    struct tm* timeinfo;

    timeinfo = localtime( &unixtime );
    strftime(timestring, 80, "(%H:%M:%S)", timeinfo);

    sdl2::texture_ptr pTimeTexture = pFontManager->createTextureWithText( timestring, COLOR_WHITE, 12);
    sdl2::texture_ptr pUsernameTexture = pFontManager->createTextureWithText( username + ": ", COLOR_WHITE, 12);
    sdl2::texture_ptr pMessageTexture = pFontManager->createTextureWithText( message, COLOR_WHITE, 12);

    chatMessages.emplace_back(std::move(pTimeTexture), std::move(pUsernameTexture), std::move(pMessageTexture), SDL_GetTicks(), MSGTYPE_NORMAL );
    chatMessages.back().hdTime = timestring;
    chatMessages.back().hdUsername = username;
    chatMessages.back().hdText = message;

    // delete old messages if there are too many messages on the screen
    while(chatMessages.size() > MAX_NUMBEROFMESSAGES) {
        chatMessages.pop_front();
    }
}

void ChatManager::addInfoMessage(const std::string& message)
{
    sdl2::texture_ptr pMessageTexture = pFontManager->createTextureWithText( "*  " + message, COLOR_GREEN, 12);

    chatMessages.emplace_back(std::move(pMessageTexture), SDL_GetTicks(), MSGTYPE_INFO );
    chatMessages.back().hdText = message;

    // delete old messages if there are too many messages on the screen
    while(chatMessages.size() > MAX_NUMBEROFMESSAGES) {
        chatMessages.pop_front();
    }
}

void ChatManager::addHintMessage(const std::string& message, SDL_Texture* pTexture)
{
    int width = settings.video.width - SIDEBARWIDTH - LEFT_BORDER_WIDTH - 20;

    std::vector<std::string> lines = greedyWordWrap(message,
                                                    width,
                                                    [](const std::string& tmp) {
                                                        return DuneStyle::getInstance().getTextWidth(tmp, 12);
                                                    });

    int height = lines.size() * DuneStyle::getInstance().getTextHeight(12) + 4;


    sdl2::texture_ptr pMessageTexture = convertSurfaceToTexture(DuneStyle::getInstance().createLabelSurface( width, height, lines, 12, Alignment_Left, COLOR_WHITE, COLOR_TRANSPARENT));

    chatMessages.emplace_back(std::move(pMessageTexture), pTexture, SDL_GetTicks(), MSGTYPE_PICTURE );
    chatMessages.back().hdText = message;

    // delete old messages if there are too many messages on the screen
    while(chatMessages.size() > MAX_NUMBEROFMESSAGES) {
        chatMessages.pop_front();
    }
}
