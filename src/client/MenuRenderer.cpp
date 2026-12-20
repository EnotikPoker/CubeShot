#include "client/MenuRenderer.h"
#include "client/AbilityUI.h"
#include "client/Menu.h"
#include "client/MenuLayout.h"
#include "client/Workshop.h"
#include "client/UiText.h"
#include "client/VisualAssets.h"
#include "network/Identity.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace cubeshot::client
{
namespace
{

constexpr SDL_Color white{232, 240, 255, 255};
constexpr SDL_Color muted{137, 153, 175, 255};
constexpr SDL_Color blue{80, 175, 255, 255};

bool rectangle(SDL_Renderer* renderer, const Rect& bounds, SDL_Color color)
{
    const SDL_FRect rect{bounds.position.x, bounds.position.y, bounds.size.x, bounds.size.y};
    return SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a) &&
           SDL_RenderFillRect(renderer, &rect);
}

bool centeredText(SDL_Renderer* renderer, std::u32string_view text, float y, int scale, SDL_Color color)
{
    return drawText(renderer, text, {(960 - textWidth(renderer, text, scale)) / 2, y}, scale, color);
}

bool weaponCard(SDL_Renderer* renderer, WeaponKind kind, float x)
{
    constexpr SDL_Color ink{8, 17, 27, 255}, steel{182, 204, 215, 255}, dark{63, 85, 104, 255},
        wood{164, 102, 55, 255};
    bool ok = true;
    auto part = [&](float left, float top, float width, float height, SDL_Color color)
    {
        ok = ok && rectangle(renderer, {{x + left - 2, 260 + top - 2}, {width + 4, height + 4}}, ink) &&
             rectangle(renderer, {{x + left, 260 + top}, {width, height}}, color);
    };
    auto round = [&](float cx, float cy, float radius, SDL_Color color)
    {
        for (int layer = 0; layer < 2; ++layer)
        {
            const float r = radius + (layer ? 0 : 2);
            const auto tint = layer ? color : ink;
            const SDL_FColor f{tint.r / 255.f, tint.g / 255.f, tint.b / 255.f, 1};
            std::array<SDL_Vertex, 36> vertices{};
            for (int n = 0; n < 12; ++n)
            {
                const float a = n * 6.2831853f / 12, b = (n + 1) * 6.2831853f / 12;
                vertices[n * 3] = {{x + cx, 260 + cy}, f, {}};
                vertices[n * 3 + 1] = {{x + cx + std::cos(a) * r, 260 + cy + std::sin(a) * r}, f, {}};
                vertices[n * 3 + 2] = {{x + cx + std::cos(b) * r, 260 + cy + std::sin(b) * r}, f, {}};
            }
            ok = ok && SDL_RenderGeometry(renderer, nullptr, vertices.data(),
                                          static_cast<int>(vertices.size()), nullptr, 0);
        }
    };
    if (kind == WeaponKind::Crossbow)
    {
        part(-40, -4, 80, 8, wood);
        part(0, -35, 6, 70, steel);
        part(26, -2, 25, 4, steel);
        return ok;
    }
    if (kind == WeaponKind::GrenadeLauncher)
    {
        round(-8, 5, 21, dark);
        part(-27, -12, 65, 20, {100, 123, 79, 255});
        part(-20, 15, 8, 19, wood);
        return ok;
    }
    if (kind == WeaponKind::Beam)
    {
        part(-30, -12, 50, 24, {40, 90, 100, 255});
        part(20, -6, 24, 12, {100, 236, 209, 255});
        return ok;
    }
    if (kind == WeaponKind::Disc)
    {
        part(-30, -10, 50, 20, dark);
        round(25, 0, 16, steel);
        return ok;
    }
    if (kind == WeaponKind::Hammer)
    {
        part(-35, -4, 65, 8, wood);
        part(18, -24, 24, 48, steel);
        return ok;
    }
    if (kind == WeaponKind::StickyLauncher)
    {
        part(-30, -12, 65, 24, {123, 67, 139, 255});
        part(25, -6, 18, 12, steel);
        return ok;
    }
    if (kind == WeaponKind::Electric)
    {
        part(-35, -12, 49, 24, dark);
        part(10, -16, 7, 32, {80, 202, 255, 255});
        part(28, -16, 7, 32, {80, 202, 255, 255});
        part(11, -3, 33, 6, steel);
        return ok;
    }
    if (kind == WeaponKind::FireBoomerang)
    {
        part(-37, -9, 40, 9, {255, 119, 39, 255});
        part(-5, -25, 10, 24, {255, 187, 55, 255});
        part(-36, -8, 28, 3, {255, 227, 124, 255});
        return ok;
    }
    if (meleeWeapon(kind))
    {
        const bool bat = kind == WeaponKind::Bat, knife = kind == WeaponKind::Knife;
        part(-43, -4, 22, 10, wood);
        part(-19, -(bat ? 8 : 4), knife ? 35 : 66, bat ? 18 : 7, bat ? wood : steel);
        if (!bat)
            part(-23, -10, 4, 22, {218, 177, 80, 255});
        if (!bat)
            part(-13, -3, knife ? 28 : 55, 2, {244, 249, 245, 255});
        return ok;
    }
    const bool longGun =
        kind == WeaponKind::Rifle || kind == WeaponKind::Sniper || kind == WeaponKind::Shotgun;
    if (kind == WeaponKind::Minigun)
    {
        round(-14, 8, 15, dark);
        part(-35, -10, 27, 20, dark);
        for (int n = 0; n < 3; ++n)
            part(-5, -10 + n * 7, 48, 4, steel);
        part(24, -15, 7, 30, dark);
        part(-24, 13, 8, 16, wood);
        return ok;
    }
    if (kind == WeaponKind::Rpg)
    {
        part(-47, -8, 77, 17, {100, 126, 70, 255});
        part(-43, -11, 8, 23, dark);
        part(31, -13, 15, 27, {156, 170, 78, 255});
        part(47, -7, 8, 15, {201, 188, 90, 255});
        part(-10, 11, 8, 18, wood);
        part(6, -19, 7, 10, dark);
        return ok;
    }
    if (kind == WeaponKind::Flamethrower)
    {
        round(-27, 11, 12, {184, 81, 48, 255});
        part(-33, -15, 17, 27, {222, 144, 67, 255});
        part(-8, -7, 42, 13, dark);
        part(33, -10, 13, 18, steel);
        part(45, -4, 9, 6, {255, 177, 49, 255});
        part(-4, 8, 8, 18, wood);
        return ok;
    }
    part(-28, 1, 11, 26, wood);
    if (longGun || kind == WeaponKind::Automatic)
        part(-49, -4, 20, 14, wood);
    const float length = kind == WeaponKind::Pistol ? 36 : kind == WeaponKind::Smg ? 45 : longGun ? 76 : 58;
    part(-29, -11, length, 12, dark);
    part(-25, -10, length - 5, 4, steel);
    if (kind == WeaponKind::Shotgun)
    {
        part(-2, 2, 25, 7, wood);
        part(25, -4, 25, 4, steel);
    }
    if (kind == WeaponKind::Revolver)
    {
        round(-15, -1, 10, steel);
        round(-15, -1, 3, dark);
        part(6, -10, 23, 8, steel);
    }
    if (kind == WeaponKind::Automatic || kind == WeaponKind::Smg)
        part(-2, 3, 9, kind == WeaponKind::Smg ? 22 : 18, dark);
    if (kind == WeaponKind::Rifle || kind == WeaponKind::Sniper)
    {
        part(-4, -21, 29, 6, dark);
        round(25, -18, 6, steel);
    }
    part(-20, -13, 5, 2, {239, 225, 168, 255});
    return ok;
}

std::u32string abilityTotal(AbilityKind kind, const Abilities& a)
{
    const auto n = a.level(kind);
    auto number = [](int value) { return asciiText(std::to_string(value)); };
    auto bonus = [&](int percent) { return U"Всего: +" + number(percent) + U"%"; };
    switch (kind)
    {
        case AbilityKind::Health:
            return U"Всего: " + number(a.health()) + U" HP";
        case AbilityKind::Armor:
            return U"Всего: " + number(a.shields()) + U" щитов за раунд";
        case AbilityKind::Speed:
        case AbilityKind::Jump:
            return bonus(30 * n);
        case AbilityKind::FastReload:
        case AbilityKind::Magazine:
        case AbilityKind::ProjectileSpeed:
        case AbilityKind::Range:
            return bonus(25 * n);
        case AbilityKind::Power:
            return bonus(15 * n);
        case AbilityKind::FireRate:
            return bonus(12 * n);
        case AbilityKind::Demolition:
            return bonus(50 * n);
        case AbilityKind::BlastRadius:
            return bonus(20 * n);
        case AbilityKind::Accuracy:
            return U"Всего: разброс " + number(std::lround(a.accuracy() * 100)) + U"% от базового";
        case AbilityKind::Regeneration:
            return U"Всего: " + number(4 * n) + U" HP/с после 3 с без урона";
        case AbilityKind::ToughSkin:
            return U"Всего: −" + number(10 * n) + U"% входящего урона";
        case AbilityKind::WideSwing:
            return U"Угол взмаха: +" + number(30 * n) + U"° (до 180°)";
        case AbilityKind::Lunge:
            return U"Импульс выпада: " + number(120 * n);
        case AbilityKind::Bleeding:
            return U"4 HP/с в течение 3 секунд";
        case AbilityKind::Combo:
            return U"Серия попаданий: до +" + number(30) + U"% урона";
        case AbilityKind::ReturnStrike:
            return U"Урон на возврате: +" + number(25 * n) + U"%";
        case AbilityKind::SecondCircuit:
            return U"Один дополнительный вылет и возврат";
        default:
            return U"Способность активна";
    }
}

bool wheel(SDL_Renderer* renderer, const WorldSnapshot& state, PlayerId own)
{
    if (!own)
        return true;
    const auto slot = own - 1;
    const bool spinning = state.weaponChoice[slot] == WeaponChoice::Spinning;
    const bool ability = state.upgrade[slot] == UpgradeKind::Ability;
    const bool active =
        state.upgrade[slot] == UpgradeKind::ActiveQ || state.upgrade[slot] == UpgradeKind::ActiveE;
    const unsigned count = active ? activeCount : ability ? abilityCount : weaponCount;
    const unsigned result = active    ? unsigned(state.rolledActive[slot]) - 1
                            : ability ? unsigned(state.rolledAbility[slot])
                                      : unsigned(spinning ? state.rolled[slot] : state.loadout[slot]);
    const float elapsed = Match::wheelSeconds - state.spinRemaining[slot];
    const float progress = spinning ? std::clamp(elapsed / Match::wheelSeconds, 0.f, 1.f) : 1.f;
    const float destination = count * 4.f + result;
    const float position = destination - std::pow(1 - progress, 3.f) * count * 4;
    constexpr float width = 154;
    if (!rectangle(renderer, {{166, 197}, {628, 152}}, {12, 18, 29, 255}))
        return false;
    const SDL_Rect clip{174, 205, 612, 136};
    SDL_SetRenderClipRect(renderer, &clip);
    bool ok = true;
    const int middle = static_cast<int>(std::floor(position));
    for (int i = middle - 3; i <= middle + 3; ++i)
    {
        const unsigned index = static_cast<unsigned>((i % static_cast<int>(count) + count) % count);
        const auto kind = static_cast<WeaponKind>(index);
        const float x = 480 + (i - position) * width;
        const bool selected = std::abs(x - 480) < width / 2;
        const auto color = selected ? SDL_Color{94, 177, 255, 255} : SDL_Color{54, 72, 89, 255};
        ok =
            ok &&
            rectangle(renderer, {{x - 70, 211}, {140, 124}}, selected ? color : SDL_Color{40, 50, 66, 255}) &&
            rectangle(renderer, {{x - 67, 214}, {134, 118}}, {23, 31, 45, 255}) &&
            rectangle(renderer, {{x - 67, 323}, {134, 9}}, color);
        ok = ok && (active    ? drawActiveIcon(renderer, ActiveKind(index + 1), {{x - 27, 228}, {54, 54}})
                    : ability ? drawAbilityIcon(renderer, static_cast<AbilityKind>(index),
                                                {{x - 27, 228}, {54, 54}})
                              : weaponCard(renderer, kind, x));
        const auto name = active    ? activeDefinition(ActiveKind(index + 1)).name
                          : ability ? abilityDefinition(static_cast<AbilityKind>(index)).name
                                    : weaponDefinition(kind).name;
        if (textWidth(renderer, name, 1) > 128 && name.find(U' ') != std::u32string_view::npos)
        {
            auto space = name.find(U' ');
            auto first = name.substr(0, space), second = name.substr(space + 1);
            ok = ok && drawText(renderer, first, {x - textWidth(renderer, first, 1) / 2, 286}, 1, white) &&
                 drawText(renderer, second, {x - textWidth(renderer, second, 1) / 2, 304}, 1, white);
        }
        else
            ok = ok && drawText(renderer, name, {x - textWidth(renderer, name, 1) / 2, 299}, 1, white);
    }
    SDL_SetRenderClipRect(renderer, nullptr);
    const auto shown =
        spinning && progress < 1 ? static_cast<unsigned>(std::lround(position)) % count : result;
    const auto name = active    ? activeDefinition(ActiveKind(shown + 1)).name
                      : ability ? abilityDefinition(static_cast<AbilityKind>(shown)).name
                                : weaponDefinition(static_cast<WeaponKind>(shown)).name;
    if (state.rules.mode == GameMode::Chaos &&
        !centeredText(renderer, U"Следующий раунд: " + std::u32string(chaosName(state.mode.nextChaos)), 181,
                      1, muted))
        return false;
    if (ability || active)
    {
        const auto text = active ? activeDefinition(ActiveKind(shown + 1)).description
                                 : abilityDefinition(static_cast<AbilityKind>(shown)).description;
        if (!centeredText(renderer, text, 386, 1, muted))
            return false;
    }
    if (ability && !spinning)
    {
        auto level = state.abilities[slot].level(state.rolledAbility[slot]);
        auto info = U"Ур. " + asciiText(std::to_string(level)) + U" · " +
                    abilityTotal(state.rolledAbility[slot], state.abilities[slot]);
        if (state.weaponChoice[slot] == WeaponChoice::Revealing)
            info += U" · " +
                    asciiText(std::to_string(static_cast<int>(std::ceil(state.spinRemaining[slot])))) + U" с";
        if (!centeredText(renderer, info, 409, 1, blue))
            return false;
    }
    if (active && !spinning)
    {
        auto info = U"Перезарядка: " +
                    asciiText(std::to_string(int(activeDefinition(state.rolledActive[slot]).cooldown))) +
                    U" с";
        if (state.weaponChoice[slot] == WeaponChoice::Revealing)
            info += U" · Просмотр " + asciiText(std::to_string(int(std::ceil(state.spinRemaining[slot])))) +
                    U" с";
        if (!centeredText(renderer, info, 409, 1, blue))
            return false;
    }
    unsigned upgrades = 0;
    for (auto level : state.abilities[slot].levels)
        upgrades += level;
    if (!centeredText(renderer, U"Получено улучшений: " + asciiText(std::to_string(upgrades)), 161, 1, muted))
        return false;
    const int scale = textWidth(renderer, name, 2) > 620 ? 1 : 2;
    return ok && rectangle(renderer, {{477, 189}, {6, 17}}, {255, 209, 90, 255}) &&
           rectangle(renderer, {{466, 185}, {28, 8}}, {255, 226, 140, 255}) &&
           centeredText(renderer, name, 353, scale, progress >= 1 ? SDL_Color{255, 220, 125, 255} : white);
}

bool preview(SDL_Renderer* renderer, MapId id, Rect box, bool test = true)
{
    const auto arena = Arena::create(id, test);
    const float scale = std::min(box.size.x / arena.bounds.size.x, box.size.y / arena.bounds.size.y);
    const Vec2 origin{box.position.x + (box.size.x - arena.bounds.size.x * scale) / 2,
                       box.position.y + (box.size.y - arena.bounds.size.y * scale) / 2};
    if (!rectangle(renderer, box, {14, 21, 31, 255}))
        return false;
    for (const auto& platform : arena.platforms)
    {
        Rect r{{origin.x + (platform.position.x - arena.bounds.position.x) * scale, origin.y + (platform.position.y - arena.bounds.position.y) * scale},
               {platform.size.x * scale, platform.size.y * scale}};
        if (!rectangle(renderer, r, {115, 139, 154, 255}))
            return false;
    }
    for (const auto& spawn : arena.spawnPoints)
        if (!rectangle(renderer,
                       {{origin.x + (spawn.x - arena.bounds.position.x) * scale, origin.y + (spawn.y - arena.bounds.position.y) * scale},
                        {48 * scale, 48 * scale}},
                       {80, 175, 255, 255}))
            return false;
    return true;
}
bool setup(SDL_Renderer* r, const Menu& menu)
{
    const bool bots = menu.screen() == Screen::BotSetup;
    const auto& state = menu.networkSnapshot();
    const auto rules = bots ? menu.matchRules() : state.rules;
    const auto map = bots ? menu.botMap() : menu.selectedMap();
    if (!uiBackdrop(r) || !drawText(r, bots ? U"Игра с ботами" : U"Комната", {32, 24}, 4, white) ||
        !drawText(r, bots ? U"Карта, правила и соперники — всё перед началом матча"
                          : menu.online() ? U"Интернет · до четырёх участников" : U"Локальная сеть · до четырёх участников",
                  {34, 74}, 1, muted) ||
        !uiPanel(r, layout::mapPanel, {}, false) || !uiPanel(r, layout::rulesPanel, {}, false) ||
        !uiPanel(r, layout::rosterPanel, {}, false) ||
        !drawText(r, mapInfo(map).name, {48, 120}, 2, white) ||
        !preview(r, map, layout::mapPreview, false) ||
        !drawText(r, U"Правила матча", {444, 120}, 1, {214, 175, 111, 255}) ||
        !drawText(r, U"Участники", {48, 320}, 1, {214, 175, 111, 255}))
        return false;
    for (unsigned i = 0; i < rules.participants; ++i)
    {
        std::u32string label = U"P" + asciiText(std::to_string(i + 1)) + U"  ";
        if (bots)
            label += i ? U"Бот · " + std::u32string(botDifficultyName(BotDifficulty(menu.botDifficulties()[i])))
                       : network::nicknameText(menu.nickname()) + U" · Вы";
        else
        {
            label += state.slots[i] == SlotKind::Empty ? U"Свободно" : network::nicknameText(state.names[i]);
            if (state.slots[i] == SlotKind::Human)
                label += state.ready[i] ? U" · готов" : U" · ждёт";
            if (state.slots[i] == SlotKind::Bot)
                label += U" · бот";
        }
        if (rules.format == MatchFormat::Teams)
            label += U" · К" + asciiText(std::to_string(bots ? menu.botTeams()[i] : state.teams[i]));
        while (label.size() > 1 && textWidth(r, label, 1) > 332)
            label.pop_back();
        if (!drawText(r, label, {48, 346.f + i * 21}, 1, i + 1 == (bots ? 1 : menu.ownId()) ? blue : white))
            return false;
    }
    // Keep tips outside interactive rows; a small two-line caption fits even at 960×540.
    if (!drawText(r, bots ? U"Общая сложность ботов" : U"Готовность подтверждает каждый игрок", {444, bots ? 394.f : 352.f}, 1, muted))
        return false;
    if (!bots && !drawText(r, menu.ownId() == state.host ? U"Вы — хозяин комнаты" : U"Правила задаёт хозяин комнаты",
                           {444, 389}, 1, muted))
        return false;
    const bool unbalanced = bots && rules.format == MatchFormat::Teams &&
                            std::count(menu.botTeams().begin(), menu.botTeams().end(), 1u) != 2;
    if (unbalanced && !drawText(r, U"Для старта нужны две команды по два игрока", {232, 474}, 1, {239, 177, 110, 255}))
        return false;
    return true;
}

bool workshopMenu(SDL_Renderer* r, const Workshop* workshop)
{
    if (!uiBackdrop(r) || !rectangle(r, {{40, 42}, {40, 3}}, {219, 175, 101, 255}) ||
        !drawText(r, U"CubeShot", {36, 69}, 7, white) ||
        !drawText(r, U"АРКАДНЫЕ БОИ КУБИКОВ", {42, 143}, 1, {219, 175, 101, 255}) ||
        !drawText(r, U"Оружие. Способности. Разрушение.", {42, 173}, 1, muted) ||
        !drawText(r, asciiText(CUBESHOT_VERSION), {42, 471}, 1, muted) ||
        !uiPanel(r, layout::workshop, {}, false) ||
        !drawText(r, U"МАСТЕРСКАЯ", {412, 153}, 1, {219, 175, 101, 255}))
        return false;
    if (workshop && !renderWorkshop(r, *workshop))
        return false;
    const std::u32string_view labels[]{U"Пистолет", U"Дробовик", U"Катана"};
    for (unsigned i = 0; i < 3; ++i)
    {
        const Rect box{{412 + i * (500.f / 3), 432}, {500.f / 3 - 4, 28}};
        if (!uiPanel(r, box, {}, workshop && workshop->selection() == i) ||
            !drawText(r, labels[i], {box.position.x + (box.size.x - textWidth(r, labels[i], 1)) / 2, 437}, 1, white))
            return false;
    }
    return drawText(r, U"Прицельтесь курсором и нажмите на стенд", {414, 477}, 1, muted);
}
} // namespace

bool renderMenu(SDL_Renderer* renderer, const Menu& menu, const Workshop* workshop)
{
    if (menu.playing())
        return true;
    if (menu.screen() == Screen::TestSetup)
        return menu.testPanel().render(renderer, menu.selection());
    if (menu.screen() == Screen::Main)
    {
        if (!workshopMenu(renderer, workshop))
            return false;
    }
    else if (menu.screen() == Screen::BotSetup || menu.screen() == Screen::Lobby)
    {
        if (!setup(renderer, menu))
            return false;
    }
    else if (menu.screen() == Screen::Paused)
    {
        if (!SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND) ||
            !rectangle(renderer, {{0, 0}, {960, 540}}, {8, 12, 20, 210}) ||
            !SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE) ||
            !centeredText(renderer, U"Пауза", 105, 5, white) ||
            !centeredText(renderer, (menu.lan() ? U"Матч продолжается. Вы уязвимы" : U"Игра приостановлена"),
                          165, 2, muted))
            return false;
    }
    else
    {
        if (menu.screen() == Screen::Result || menu.screen() == Screen::BotResult ||
            menu.screen() == Screen::Armory)
        {
            if (!SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND) ||
                !rectangle(renderer, {{0, 0}, {960, 540}}, {8, 12, 20, 210}) ||
                !SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE))
                return false;
        }
        else if (!uiBackdrop(renderer))
            return false;
        if (menu.screen() == Screen::Main)
        {
            if (!centeredText(renderer, U"CubeShot", 54, 8, {237, 242, 248, 255}) ||
                !centeredText(renderer, asciiText(CUBESHOT_VERSION), 139, 1, muted))
                return false;
        }
        else
        {
            std::u32string title = U"Выбор режима", hint = U"Тест — карты с неподвижными мишенями";
            switch (menu.screen())
            {
                case Screen::Online:
                    title = U"Мультиплеер";
                    hint = U"Ник: " + network::nicknameText(menu.nickname());
                    break;
                case Screen::OnlineBrowser:
                    title = U"Серверы интернета";
                    hint = U"Выберите сервер или вернитесь к быстрому матчу";
                    break;
                case Screen::Lan:
                    title = U"Локальная сеть";
                    hint = U"Комнаты на 2–4 участников в одной сети";
                    break;
                case Screen::Browser:
                    title = U"Комнаты LAN";
                    hint = U"Поиск обновляется каждые 2 секунды";
                    break;
                case Screen::Address:
                    title = U"Подключение по IP";
                    hint = U"IPv4:порт. Порт по умолчанию 27015";
                    break;
                case Screen::Connecting:
                    title = U"Подключение...";
                    hint = menu.online() ? U"Бронирование и подключение к серверу"
                                         : U"Ожидание сервера, до 5 секунд";
                    break;
                case Screen::Maps:
                    title = U"Выбор карты";
                    hint = U"Тест: три мишени без ИИ";
                    break;
                case Screen::Armory:
                    title.clear();
                    hint.clear();
                    break;
                case Screen::Roster:
                    title = U"Состав и команды";
                    hint = U"Бот: сложность / убрать · Команда: сменить";
                    break;
                case Screen::TestSetup:
                    title = U"Способности и мишени";
                    hint.clear();
                    break;
                case Screen::BotSetup:
                    title = U"Игра с ботами";
                    hint = U"Выберите карту, режим и сложность";
                    break;
                case Screen::BotResult:
                    title = U"Матч завершён";
                    hint = U"Итог матча";
                    break;
                case Screen::Lobby:
                    title = menu.online() ? U"Лобби интернета" : U"Лобби LAN";
                    hint = menu.networkSnapshot().voting
                               ? U"Выберите карту, затем подтвердите готовность"
                               : U"Настройте состав. Все люди подтверждают готовность";
                    break;
                case Screen::Result:
                    title = U"Матч завершён";
                    hint = U"Итог матча";
                    break;
                default:
                    break;
            }
            if (menu.screen() != Screen::TestSetup && (!centeredText(renderer, title, 65, 4, white) ||
                                                       !centeredText(renderer, hint, 117, 2, muted)))
                return false;
            if (menu.screen() == Screen::Armory)
            {
                if (!wheel(renderer, menu.networkSnapshot(), menu.ownId()))
                    return false;
                const auto& state = menu.networkSnapshot();
                std::u32string ready = U"Готовность: ";
                for (unsigned i = 0; i < state.rules.participants; ++i)
                    ready += U"P" + asciiText(std::to_string(i + 1)) +
                             (state.weaponChoice[i] == WeaponChoice::Ready ? U" готов  " : U" …  ");
                if (state.phase == MatchPhase::Armory)
                    ready +=
                        U" · " + asciiText(std::to_string(int(std::ceil(state.decisionRemaining)))) + U" с";
                if (state.rules.mode == GameMode::Control && state.phase == MatchPhase::Round && menu.ownId())
                {
                    const float remaining = state.mode.respawn[menu.ownId() - 1].remaining;
                    ready = remaining > 0 ? U"Бой продолжается · Возрождение через " +
                        asciiText(std::to_string(int(std::ceil(remaining)))) + U" с"
                        : U"Бой продолжается · Возрождение после выбора";
                }
                if (!centeredText(renderer, ready, 140, 1, muted))
                    return false;
            }
            if (menu.screen() == Screen::BotSetup)
            {
                if (!centeredText(renderer, mapInfo(menu.botMap()).name, 140, 2, blue) ||
                    !preview(renderer, menu.botMap(), {{392, 160}, {176, 99}}, false))
                    return false;
            }
            if (menu.screen() == Screen::BotResult)
            {
                const auto& s = menu.networkSnapshot();
                std::u32string result =
                    s.winnerTeam ? U"Победила команда " + asciiText(std::to_string(s.winnerTeam))
                    : s.winner ? U"Победитель: " + network::nicknameText(s.names[s.winner - 1])
                               : U"Ничья";
                if (!centeredText(renderer, result, 170, 2, blue))
                    return false;
                for (unsigned i = 0; i < s.rules.participants; ++i)
                    if (!centeredText(renderer,
                                      network::nicknameText(s.names[i]) + U" · " +
                                          asciiText(std::to_string(s.rules.format == MatchFormat::Teams
                                                                       ? s.teamScore[s.teams[i] - 1]
                                                                       : s.score[i])),
                                      205 + i * 20, 1, white))
                        return false;
            }
            if (menu.screen() == Screen::Maps)
            {
                if (!centeredText(renderer, mapInfo(menu.selectedMap()).name, 145, 2, blue) ||
                    !preview(renderer, menu.selectedMap(), {{392, 160}, {176, 99}}))
                    return false;
            }
            if (menu.screen() == Screen::Address)
            {
                if (!rectangle(renderer, {{240, 165}, {480, 64}}, {34, 56, 78, 255}) ||
                    !centeredText(renderer, asciiText(menu.address()) + U"_", 188, 3, white) ||
                    !centeredText(renderer, U"Введите адрес. Ctrl-V — вставить", 247, 2, muted))
                    return false;
            }
            if (menu.screen() == Screen::Lobby || menu.screen() == Screen::Result)
            {
                const auto& s = menu.networkSnapshot();
                for (unsigned i = 0; i < s.rules.participants; ++i)
                {
                    auto label =
                        U"P" + asciiText(std::to_string(i + 1)) + U" " + network::nicknameText(s.names[i]);
                    if (label.size() > 24)
                        label = label.substr(0, 23) + U"…";
                    if (i + 1 == menu.ownId())
                        label += U" · Вы";
                    label += s.slots[i] == SlotKind::Empty ? U" · свободно"
                             : s.slots[i] == SlotKind::Bot ? U" · бот"
                             : s.ready[i]                  ? U" · готов"
                                                           : U" · ждёт";
                    if (s.rules.format == MatchFormat::Teams)
                        label += U" · К" + asciiText(std::to_string(s.teams[i]));
                    if (menu.screen() == Screen::Result)
                        label += U" · " + asciiText(std::to_string(s.rules.format == MatchFormat::Teams
                                                                       ? s.teamScore[s.teams[i] - 1]
                                                                       : s.score[i]));
                    if (!centeredText(renderer, label, 146 + i * 17, 1, white))
                        return false;
                }
                if (!centeredText(renderer, mapInfo(s.map).name, 222, 1, blue))
                    return false;
                if (menu.screen() == Screen::Result)
                {
                    auto result = s.winnerTeam
                                      ? U"Победила команда " + asciiText(std::to_string(s.winnerTeam))
                                  : s.winner ? U"Победитель: " + network::nicknameText(s.names[s.winner - 1])
                                             : U"Ничья";
                    if (!centeredText(renderer, result, 258, 2, blue))
                        return false;
                }
            }
        }
    }
    const auto buttons = menu.buttons();
    for (std::size_t i = 0; i < buttons.size(); ++i)
    {
        const auto& button = buttons[i];
        if (button.bounds.size.x <= 0 || button.bounds.size.y <= 0)
            continue;
        const bool selected = static_cast<int>(i) == menu.selection() ||
                              (menu.screen() == Screen::TestSetup && i == menu.testTarget());
        const Rect& bounds = button.bounds;
        int scale = menu.screen() == Screen::TestSetup ? 1
                          : (menu.screen() == Screen::Main || menu.screen() == Screen::Modes ||
                             menu.screen() == Screen::Paused)
                              ? 3
                              : 2;
        if (bounds.size.y < 32 || textWidth(renderer, button.label, scale) > bounds.size.x - 20)
            scale = 1;
        const bool primary = (menu.screen() == Screen::Main && i == 0) ||
                             (menu.screen() == Screen::BotSetup && i == 3) ||
                             (menu.screen() == Screen::Lobby && i == 0);
        const bool home = menu.screen() == Screen::Main;
        const SDL_Color face = home && primary ? SDL_Color{173, 131, 74, 255}
                              : selected ? SDL_Color{43, 78, 94, 255} : SDL_Color{25, 37, 48, 255};
        if (!uiPanel(renderer, bounds, face, selected, button.placeholder) ||
            !drawText(renderer, button.label,
                      {home ? bounds.position.x + 54 : bounds.position.x + (bounds.size.x - textWidth(renderer, button.label, scale)) / 2,
                       bounds.position.y + (bounds.size.y - textHeight(renderer, scale)) / 2 - 1},
                      scale, button.placeholder ? muted : home && primary ? SDL_Color{18, 26, 33, 255} : white))
            return false;
        if (home && !drawText(renderer, U"0" + asciiText(std::to_string(i + 1)),
                              {bounds.position.x + 15, bounds.position.y + 19}, 1,
                              primary ? SDL_Color{41, 47, 47, 255} : SDL_Color{185, 149, 97, 255}))
            return false;
        if (primary && !button.placeholder &&
            !rectangle(renderer, {{bounds.position.x, bounds.position.y}, {3, bounds.size.y}}, {219, 175, 101, 255}))
            return false;
        if (button.placeholder && menu.screen() != Screen::Armory && menu.screen() != Screen::Lobby &&
            menu.screen() != Screen::Result && menu.screen() != Screen::Browser &&
            menu.screen() != Screen::OnlineBrowser && menu.screen() != Screen::TestSetup &&
            menu.screen() != Screen::Roster && menu.screen() != Screen::BotSetup &&
            !drawText(renderer, U"Скоро", {bounds.position.x + bounds.size.x - 44, bounds.position.y + 40}, 1,
                      muted))
            return false;
    }
    const auto footer =
        menu.message().empty()
            ? (menu.canSkipRoll() ? U"Пробел — получить результат сразу"
               : menu.screen() == Screen::Main ? U"Мышь / стрелки / Enter"
               : menu.screen() == Screen::Lobby || menu.screen() == Screen::Result ? U"Esc — выйти из комнаты"
               : menu.screen() == Screen::Connecting ? U"Esc — отмена"
               : menu.screen() == Screen::Paused     ? U"Esc — продолжить"
                                                     : U"Esc — назад")
            : menu.message();
    return menu.screen() == Screen::TestSetup || centeredText(renderer, footer, 518, 1, muted);
}

bool renderMatchHud(SDL_Renderer* renderer, const WorldSnapshot& s, PlayerId own)
{
    auto score = (s.rules.format == MatchFormat::Teams        ? std::u32string(U"2×2 · ")
                  : s.rules.format == MatchFormat::FreeForAll ? std::u32string(U"FFA · ")
                                                              : std::u32string{}) +
                 std::u32string(modeName(s.rules.mode)) + U" · ";
    unsigned count = s.rules.format == MatchFormat::Teams ? 2 : s.rules.participants;
    for (unsigned i = 0; i < count; ++i)
    {
        if (i)
            score += U" : ";
        score +=
            (s.rules.format == MatchFormat::Teams ? std::u32string(U"К") : std::u32string(U"P")) +
            asciiText(std::to_string(i + 1)) + U" " +
            asciiText(std::to_string(s.rules.format == MatchFormat::Teams ? s.teamScore[i] : s.score[i]));
    }
    if (s.rules.mode == GameMode::ArmsRace)
        score += U" / " + asciiText(std::to_string(s.rules.stages));
    else if (s.rules.mode == GameMode::Control)
        score += U" / " + asciiText(std::to_string(s.rules.controlGoal)) + U" · " +
                 asciiText(std::to_string(std::max(0, 480 - int(s.mode.elapsed)))) + U" с";
    else
        score += U" / " + asciiText(std::to_string(s.rules.wins));
    const auto player =
        std::find_if(s.players.begin(), s.players.end(), [own](const auto& p) { return p.id == own; });
    if (player != s.players.end())
    {
        if (!drawWeaponHud(renderer, *player))
            return false;
    }
    if (!centeredText(renderer, score, 12, 1, white))
        return false;
    std::u32string status;
    if (s.rules.mode == GameMode::Chaos)
        status = std::u32string(chaosName(s.mode.chaos));
    if (s.rules.mode == GameMode::Control && own && !s.players[own - 1].alive())
        status =
            U"Возрождение: " + asciiText(std::to_string(int(std::ceil(s.mode.respawn[own - 1].remaining))));
    if (own && own <= s.players.size() && !s.players[own - 1].alive() && s.rules.mode != GameMode::Control)
    {
        unsigned alive = 0;
        for (auto& p : s.players)
            alive += p.alive();
        status = U"Наблюдение · Живых: " + asciiText(std::to_string(alive));
    }
    if (s.phase == MatchPhase::Countdown)
        status = U"Начало через " + asciiText(std::to_string(static_cast<int>(std::ceil(s.remaining))));
    if (s.phase == MatchPhase::RoundEnd)
        status = ((s.winner == 0 && s.winnerTeam == 0) ? std::u32string(U"Ничья")
                  : (s.winner == own || (s.winnerTeam && own && s.winnerTeam == s.teams[own - 1]))
                      ? std::u32string(U"Раунд выигран")
                      : std::u32string(U"Раунд проигран")) +
                 U" — " + asciiText(std::to_string(static_cast<int>(std::ceil(s.remaining))));
    return status.empty() || centeredText(renderer, status, 450, 1, blue);
}

} // namespace cubeshot::client
