#include "client/Menu.h"
#include "client/MenuLayout.h"
#include <cmath>
#include <limits>
#include "network/Identity.h"
#include <algorithm>

namespace cubeshot::client
{
std::u32string asciiText(std::string_view text)
{
    return {text.begin(), text.end()};
}

Screen Menu::screen() const
{
    return screen_;
}

bool Menu::playing() const
{
    return screen_ == Screen::Playing;
}

int Menu::selection() const
{
    return selection_;
}

std::u32string_view Menu::message() const
{
    return message_;
}

std::vector<MenuButton> Menu::buttons() const
{
    std::vector<MenuButton> result;
    switch (screen_)
    {
        case Screen::Roster:
            rosterLabels_.clear();
            for (unsigned i = 0; i < participants_; ++i)
            {
                bool offline = rosterReturn_ == Screen::BotSetup;
                auto kind = offline ? (i ? SlotKind::Bot : SlotKind::Human) : snapshot_.slots[i];
                auto difficulty = offline ? difficulties_[i] : snapshot_.botDifficulty[i];
                auto team = offline ? teams_[i] : snapshot_.teams[i];
                std::u32string name =
                    offline ? (i ? U"Бот" : U"Вы") : network::nicknameText(snapshot_.names[i]);
                if (!offline && i + 1 == own_)
                    name += U" / Вы";
                rosterLabels_.push_back(U"P" + asciiText(std::to_string(i + 1)) + U" · " +
                                        (kind == SlotKind::Empty ? U"Свободно" : name));
                rosterLabels_.push_back(kind == SlotKind::Human ? U"Человек"
                                        : kind == SlotKind::Bot
                                            ? U"Бот · " +
                                                  std::u32string(botDifficultyName(BotDifficulty(difficulty)))
                                            : U"Добавить бота");
                rosterLabels_.push_back(U"Команда " + asciiText(std::to_string(team)));
            }
            for (unsigned i = 0; i < participants_; ++i)
            {
                bool offline = rosterReturn_ == Screen::BotSetup;
                bool human = offline ? i == 0 : snapshot_.slots[i] == SlotKind::Human;
                result.push_back({rosterLabels_[i * 3], {}, true});
                result.push_back(
                    {rosterLabels_[i * 3 + 1], {}, human || (!offline && own_ != snapshot_.host)});
                result.push_back({rosterLabels_[i * 3 + 2],
                                  {},
                                  format_ != MatchFormat::Teams ||
                                      (!offline && own_ != i + 1 && (own_ != snapshot_.host || human))});
            }
            result.push_back({U"Назад", {}});
            break;
        case Screen::TestSetup:
            return testPanel_.buttons();
        case Screen::Main:
            result = {{U"Играть", {}}, {U"Настройки", {}}, {U"Выйти из игры", {}}};
            break;
        case Screen::Modes:
            result = {{U"Мультиплеер", {}},
                      {U"Локальная игра", {}},
                      {U"Игра с ботами", {}},
                      {U"Тест", {}},
                      {U"Назад", {}}};
            break;
        case Screen::Paused:
            result = {{U"Продолжить", {}},
                      {U"Настройки", {}},
                      {U"Выйти в главное меню", {}},
                      {U"Выйти из игры", {}}};
            break;
        case Screen::Lan:
            result = {{U"Создать комнату", {}}, {U"Найти комнаты", {}}, {U"Ввести IP", {}}, {U"Назад", {}}};
            break;
        case Screen::Browser:
            if (rooms_.empty())
                result.push_back({U"Поиск комнат...", {}, true});
            else
                for (std::size_t i = roomPage_ * 3; i < std::min(rooms_.size(), roomPage_ * 3 + 3); ++i)
                    result.push_back({labels_[i], {}, !rooms_[i].joinable});
            if (rooms_.size() > 3)
                result.push_back({U"Следующие комнаты", {}});
            result.push_back({U"Ввести IP", {}});
            result.push_back({U"Назад", {}});
            break;
        case Screen::Online:
            result = {{U"Быстрый матч", {}},
                      {U"Список серверов", {}},
                      {U"Назад", {}},
                      {formatLabel_, {}},
                      {modeLabel_, {}}};
            break;
        case Screen::OnlineBrowser:
            if (onlineRooms_.empty())
                result.push_back({U"Нет доступных серверов", {}, true});
            else
                for (std::size_t i = onlinePage_ * 3; i < std::min(onlineRooms_.size(), onlinePage_ * 3 + 3);
                     ++i)
                    result.push_back({onlineLabels_[i], {}, !onlineRooms_[i].joinable});
            if (onlineRooms_.size() > 3)
                result.push_back({U"Следующие серверы", {}});
            result.push_back({U"Обновить", {}});
            result.push_back({U"Назад", {}});
            break;
        case Screen::Address:
            result = {{U"Подключиться", {}}, {U"Назад", {}}};
            break;
        case Screen::Connecting:
            result = {{U"Отмена", {}}};
            break;
        case Screen::Maps:
            result = {{U"Предыдущая карта", {}}, {U"Следующая карта", {}},
                      {U"Начать тест", {}},      {U"Назад", {}},
                      {testWeaponLabel_, {}},    {U"Способности и мишени", {}}};
            break;
        case Screen::Armory:
        {
            const auto choice = own_ ? snapshot_.weaponChoice[own_ - 1] : WeaponChoice::Pending;
            result = {{U"Сменить оружие", {}, choice != WeaponChoice::Pending},
                      {U"Способность", {}, choice != WeaponChoice::Pending},
                      {choice == WeaponChoice::Ready ? U"Готов" : U"Продолжить",
                       {},
                       choice != WeaponChoice::Pending},
                      {U"Активная Q", {}, choice != WeaponChoice::Pending},
                      {U"Активная E", {}, choice != WeaponChoice::Pending}};
            if (snapshot_.rules.mode == GameMode::ArmsRace)
                result[0].placeholder = true;
            if (canSkipRoll())
                result.push_back({U"Пропустить · Пробел", {}});
            break;
        }
        case Screen::BotSetup:
            result = {{U"Предыдущая карта", {}},
                      {U"Следующая карта", {}},
                      {botDifficultyName(botDifficulty_), {}},
                      {U"Начать", {}},
                      {U"Назад", {}},
                      {winsLabel_, {}},
                      {modeLabel_, {}},
                      {formatLabel_, {}},
                      {fireLabel_, {}},
                      {U"Состав", {}}};
            if (format_ == MatchFormat::Teams && std::count(teams_.begin(), teams_.end(), 1u) != 2)
                result[3].placeholder = true;
            break;
        case Screen::BotResult:
            result = {{U"Реванш", {}}, {U"Карта и сложность", {}}, {U"Выйти в главное меню", {}}};
            break;
        case Screen::Lobby:
        case Screen::Result:
            result = {{own_ && snapshot_.ready[own_ - 1] ? U"Отменить готовность"
                       : screen_ == Screen::Result       ? U"Реванш"
                                                         : U"Готов",
                       {}},
                      {U"Сменить карту", {}, !snapshot_.voting && own_ != snapshot_.host},
                      {U"Выйти из комнаты", {}}};
            if (screen_ == Screen::Lobby)
            {
                result[1] = {U"Предыдущая карта", {}, !snapshot_.voting && own_ != snapshot_.host};
                result.insert(result.begin() + 2,
                              {U"Следующая карта", {}, !snapshot_.voting && own_ != snapshot_.host});
                result.insert(result.begin() + 3, {winsLabel_, {}, own_ != snapshot_.host});
                result.insert(result.begin() + 4, {modeLabel_, {}, own_ != snapshot_.host});
                result.push_back({formatLabel_, {}, own_ != snapshot_.host});
                result.push_back({fireLabel_, {}, own_ != snapshot_.host});
                result.push_back({U"Состав / команды", {}});
                if (snapshot_.voting && own_ && snapshot_.votes[own_ - 1] < 0)
                    result[0].label = U"Голосовать за карту";
                else if (snapshot_.voting && std::any_of(snapshot_.votes.begin(), snapshot_.votes.begin() + snapshot_.rules.participants, [](auto vote) { return vote < 0; }))
                    result[0].placeholder = true;
            }
            break;
        case Screen::Playing:
        case Screen::Settings:
            break;
    }
    if (screen_ == Screen::Paused && !bots_ && !lan_)
        result.push_back({U"Настроить тест", {}});
    const float top = screen_ == Screen::Armory                                          ? 398
                      : screen_ == Screen::Maps                                          ? 270
                      : screen_ == Screen::BotSetup                                      ? 248
                      : screen_ == Screen::BotResult                                     ? 300
                      : screen_ == Screen::Modes                                         ? 166
                      : (screen_ == Screen::Browser || screen_ == Screen::OnlineBrowser) ? 161
                      : screen_ == Screen::Paused                                        ? 214
                      : (screen_ == Screen::Address)                                     ? 276
                      : screen_ == Screen::Lobby                                         ? 248
                      : screen_ == Screen::Result || screen_ == Screen::Connecting || screen_ == Screen::Maps
                          ? 300
                          : 200;
    for (std::size_t i = 0; i < result.size(); ++i)
        result[i].bounds = {
            {264, top + static_cast<float>(i) *
                            (screen_ == Screen::BotSetup ? 34
                             : (screen_ == Screen::Maps) ? 38
                             : screen_ == Screen::Lobby
                                 ? 40
                                 : ((screen_ == Screen::Browser || screen_ == Screen::OnlineBrowser ||
                                     screen_ == Screen::Lobby || screen_ == Screen::Maps)
                                        ? 48
                                        : 66))},
            {432, screen_ == Screen::Lobby                                   ? 36.f
                  : (screen_ == Screen::BotSetup || screen_ == Screen::Maps) ? 32.f
                  : (screen_ == Screen::Browser || screen_ == Screen::OnlineBrowser ||
                     screen_ == Screen::Lobby || screen_ == Screen::Maps)
                      ? 42.f
                      : 52.f}};
    if (screen_ == Screen::Paused && result.size() == 5)
        for (unsigned i = 0; i < result.size(); ++i)
            result[i].bounds = {{264, 214.f + i * 56}, {432, 46}};
    if (screen_ == Screen::Armory)
        for (unsigned i = 0; i < result.size(); ++i)
            result[i].bounds = i < 3 ? Rect{{166.f + i * 214, 432}, {200, 30}}
                                     : Rect{{166.f + (i - 3) * 320, 472}, {308, 30}};
    if (screen_ == Screen::Armory && canSkipRoll())
    {
        for (unsigned i = 0; i < 5; ++i)
            result[i].bounds = {};
        result.back().bounds = {{310, 440}, {340, 48}};
    }
    if (screen_ == Screen::Main)
        for (unsigned i = 0; i < result.size(); ++i)
            result[i].bounds = {{40, 226.f + i * 70}, {302, 54}};
    if (screen_ == Screen::BotSetup || screen_ == Screen::Lobby)
    {
        const bool bots = screen_ == Screen::BotSetup;
        result[bots ? 0 : 1].bounds = layout::previousMap;
        result[bots ? 1 : 2].bounds = layout::nextMap;
        result[bots ? 6 : 4].bounds = layout::rule(0); // mode
        result[bots ? 7 : 6].bounds = layout::rule(1); // format
        result[bots ? 5 : 3].bounds = layout::rule(2); // victory condition
        result[bots ? 8 : 7].bounds = layout::rule(3); // friendly fire
        result[bots ? 9 : 8].bounds = layout::rosterEdit;
        result[bots ? 4 : 5].bounds = layout::back;
        result[bots ? 3 : 0].bounds = layout::primary;
        if (bots)
            result[2].bounds = layout::rule(4);
        if (format_ != MatchFormat::Teams)
            result[bots ? 8 : 7].placeholder = true;
    }
    if (screen_ == Screen::Online)
        for (unsigned i = 0; i < result.size(); ++i)
            result[i].bounds = {{264, 180.f + i * 56}, {432, 46}};
    if (screen_ == Screen::Roster)
    {
        for (unsigned i = 0; i < participants_; ++i)
            for (unsigned j = 0; j < 3; ++j)
                result[i * 3 + j].bounds = {{24.f + j * 310, 150.f + i * 72}, {300, 48}};
        result.back().bounds = {{264, 460}, {432, 36}};
    }
    return result;
}

void Menu::openTestPanel(bool live, Screen returnScreen)
{
    testPanel_.open(test_, live);
    testReturn_ = returnScreen;
    open(Screen::TestSetup);
}

void Menu::completeTestEdit(bool success)
{
    if (success)
    {
        test_ = testPanel_.draft();
        testWeapon_ = test_.weapons[0];
        testWeaponLabel_ = U"Оружие: " + std::u32string(weaponDefinition(testWeapon_).name);
    }
    else
    {
        testPanel_.restore(test_);
        testPanel_.status(U"Недостаточно места: освободите позицию или восстановите карту.");
    }
}

void Menu::open(Screen screen)
{
    screen_ = screen;
    selection_ = 0;
    pressed_.reset();
    message_.clear();
    if (screen == Screen::BotSetup)
        updateRuleLabels();
    if (screen == Screen::BotSetup || screen == Screen::Maps || screen == Screen::Main ||
        screen == Screen::Modes || screen == Screen::Lan || screen == Screen::Online)
        bots_ = false;
    if (screen == Screen::Main || screen == Screen::Modes || screen == Screen::Lan ||
        screen == Screen::BotSetup || screen == Screen::Maps)
    {
        lan_ = false;
        online_ = false;
    }
    if (screen == Screen::Online || screen == Screen::OnlineBrowser)
    {
        online_ = true;
        lan_ = false;
    }
    if (screen == Screen::Connecting || screen == Screen::Lobby)
        lan_ = true;
}

void Menu::moveSelection(int direction)
{
    const int count = static_cast<int>(buttons().size());
    if (count)
    {
        selection_ = (selection_ + direction % count + count) % count;
        pressed_.reset();
    }
}

void Menu::navigateSelection(int dx, int dy)
{
    const auto items = buttons();
    if (items.empty())
        return;
    const auto& current = items[selection_].bounds;
    const Vec2 origin{current.position.x + current.size.x / 2, current.position.y + current.size.y / 2};
    float best = std::numeric_limits<float>::max();
    int next = selection_;
    for (unsigned i = 0; i < items.size(); ++i)
    {
        if (int(i) == selection_ || items[i].placeholder)
            continue;
        const auto& b = items[i].bounds;
        const float x = b.position.x + b.size.x / 2 - origin.x;
        const float y = b.position.y + b.size.y / 2 - origin.y;
        const float along = x * dx + y * dy, across = std::abs(x * dy - y * dx);
        if (along <= .1f)
            continue;
        const float score = along + across * 3;
        if (score < best)
        {
            best = score;
            next = int(i);
        }
    }
    selection_ = next;
    pressed_.reset();
}

std::optional<int> Menu::buttonAt(Vec2 position) const
{
    const auto items = buttons();
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        const auto& r = items[i].bounds;
        if (position.x >= r.position.x && position.x < r.position.x + r.size.x &&
            position.y >= r.position.y && position.y < r.position.y + r.size.y)
            return static_cast<int>(i);
    }
    return {};
}

void Menu::hover(Vec2 p)
{
    if (auto i = buttonAt(p))
        selection_ = *i;
}

void Menu::press(Vec2 p)
{
    pressed_ = buttonAt(p);
    hover(p);
}

MenuAction Menu::release(Vec2 p)
{
    const auto pressed = pressed_;
    pressed_.reset();
    if (pressed && buttonAt(p) == pressed)
    {
        selection_ = *pressed;
        return activate();
    }
    return MenuAction::None;
}

MenuAction Menu::activate()
{
    const auto items = buttons();
    if (items.empty())
        return MenuAction::None;
    if (items[selection_].placeholder)
    {
        message_ = screen_ == Screen::Armory ? U"Ожидаем завершения выбора"
                   : screen_ == Screen::OnlineBrowser ? U"Сервер занят или матч уже начался"
                   : screen_ == Screen::Browser ? U"Комната недоступна. Можно ввести IP"
                   : screen_ == Screen::Modes ? U"Этот режим пока недоступен"
                                              : U"Настройки пока недоступны";
    }
    else if (screen_ == Screen::Roster)
    {
        if (selection_ == int(participants_ * 3))
        {
            open(rosterReturn_);
            return MenuAction::None;
        }
        unsigned slot = unsigned(selection_) / 3, column = unsigned(selection_) % 3;
        bool offline = rosterReturn_ == Screen::BotSetup;
        editedSlot_ = slot + 1;
        editedKind_ = offline ? SlotKind::Bot : snapshot_.slots[slot];
        editedDifficulty_ = offline ? difficulties_[slot] : snapshot_.botDifficulty[slot];
        editedTeam_ = offline ? teams_[slot] : snapshot_.teams[slot];
        if (column == 1)
        {
            if (editedKind_ == SlotKind::Empty)
            {
                editedKind_ = SlotKind::Bot;
                editedDifficulty_ = 1;
            }
            else if (editedDifficulty_ < 2)
                ++editedDifficulty_;
            else
            {
                editedDifficulty_ = 0;
                if (!offline)
                    editedKind_ = SlotKind::Empty;
            }
        }
        if (column == 2)
            editedTeam_ = 3 - editedTeam_;
        if (offline)
        {
            difficulties_[slot] = editedDifficulty_;
            teams_[slot] = editedTeam_;
        }
        else
            return slot + 1 == own_ ? MenuAction::SelectTeam : MenuAction::ConfigureSlot;
    }
    else if (screen_ == Screen::Main)
    {
        if (selection_ == 1)
            return MenuAction::OpenSettings;
        if (selection_ == 2)
            return MenuAction::Quit;
        open(Screen::Modes);
    }
    else if (screen_ == Screen::Modes)
    {
        if (selection_ == 0)
            open(Screen::Online);
        else if (selection_ == 1)
            open(Screen::Lan);
        else if (selection_ == 2)
            open(Screen::BotSetup);
        else if (selection_ == 3)
        {
            open(Screen::Maps);
        }
        else
            open(Screen::Main);
    }
    else if (screen_ == Screen::TestSetup)
    {
        const auto intent = testPanel_.activate(selection_);
        if (intent == TestPanel::Intent::Edit)
            return MenuAction::EditTest;
        if (intent == TestPanel::Intent::Apply || intent == TestPanel::Intent::Restart)
        {
            completeTestEdit(true);
            open(Screen::Playing);
            return MenuAction::ApplyTest;
        }
        if (intent == TestPanel::Intent::Close)
            open(testReturn_);
        selection_ = std::min(selection_, static_cast<int>(buttons().size()) - 1);
    }
    else if (screen_ == Screen::Paused)
    {
        if (selection_ == 4)
        {
            openTestPanel(true, Screen::Playing);
            return MenuAction::None;
        }
        if (selection_ == 1)
            return MenuAction::OpenSettings;
        if (selection_ == 3)
            return MenuAction::Quit;
        const bool leave = lan_ && selection_ == 2;
        open(selection_ == 0 ? Screen::Playing : Screen::Main);
        if (leave)
            return MenuAction::LeaveRoom;
    }
    else if (screen_ == Screen::Online)
    {
        if (selection_ == 3)
        {
            cycleFormat();
            return MenuAction::None;
        }
        if (selection_ == 4)
        {
            gameMode_ = GameMode((unsigned(gameMode_) + 1) % 4);
            updateRuleLabels();
            return MenuAction::None;
        }
        if (selection_ == 0)
            return MenuAction::QuickMatch;
        if (selection_ == 1)
        {
            open(Screen::OnlineBrowser);
            return MenuAction::FetchOnline;
        }
        open(Screen::Modes);
    }
    else if (screen_ == Screen::OnlineBrowser)
    {
        const int count = static_cast<int>(
            std::max<std::size_t>(1, std::min<std::size_t>(3, onlineRooms_.size() - onlinePage_ * 3)));
        if (selection_ < count && !onlineRooms_.empty())
        {
            selectedServer_ = onlineRooms_[onlinePage_ * 3 + selection_].id;
            return MenuAction::JoinOnline;
        }
        if (onlineRooms_.size() > 3 && selection_ == count)
        {
            onlinePage_ = (onlinePage_ + 1) % ((onlineRooms_.size() + 2) / 3);
            selection_ = 0;
            cancelClick();
        }
        else if (selection_ == count + (onlineRooms_.size() > 3 ? 1 : 0))
            return MenuAction::FetchOnline;
        else
            open(Screen::Online);
    }
    else if (screen_ == Screen::Lan)
    {
        if (selection_ == 0)
        {
            open(Screen::Connecting);
            return MenuAction::CreateRoom;
        }
        if (selection_ == 1)
        {
            open(Screen::Browser);
            return MenuAction::FindRooms;
        }
        open(selection_ == 2 ? Screen::Address : Screen::Modes);
    }
    else if (screen_ == Screen::Browser)
    {
        const int count = static_cast<int>(
            std::max<std::size_t>(1, std::min<std::size_t>(3, rooms_.size() - roomPage_ * 3)));
        if (selection_ < count && !rooms_.empty())
        {
            selectedAddress_ = rooms_[roomPage_ * 3 + selection_].address;
            open(Screen::Connecting);
            return MenuAction::JoinRoom;
        }
        if (rooms_.size() > 3 && selection_ == count)
        {
            roomPage_ = (roomPage_ + 1) % ((rooms_.size() + 2) / 3);
            selection_ = 0;
            cancelClick();
        }
        else
            open(selection_ == count + (rooms_.size() > 3 ? 1 : 0) ? Screen::Address : Screen::Lan);
    }
    else if (screen_ == Screen::Address)
    {
        if (selection_ == 0)
            return MenuAction::JoinAddress;
        open(Screen::Lan);
    }
    else if (screen_ == Screen::Connecting)
        return MenuAction::CancelConnection;
    else if (screen_ == Screen::Maps)
    {
        if (selection_ == 0 || selection_ == 1)
        {
            auto maps = playableMaps(true);
            auto it = std::find(maps.begin(), maps.end(), selectedMap_);
            int index = static_cast<int>(it - maps.begin());
            selectedMap_ = maps[(index + (selection_ == 0 ? maps.size() - 1 : 1)) % maps.size()];
        }
        else if (selection_ == 2)
        {
            open(Screen::Playing);
            return MenuAction::StartTest;
        }
        else if (selection_ == 5)
        {
            openTestPanel(false, Screen::Maps);
        }
        else if (selection_ == 4)
        {
            testWeapon_ = static_cast<WeaponKind>((static_cast<unsigned>(testWeapon_) + 1) % weaponCount);
            test_.weapons[0] = testWeapon_;
            testWeaponLabel_ = U"Оружие: " + std::u32string(weaponDefinition(testWeapon_).name);
        }
        else
            open(Screen::Modes);
    }
    else if (screen_ == Screen::Armory)
        return selection_ == 5 ? MenuAction::KeepWeapon : selection_ == 0   ? MenuAction::RollWeapon
               : selection_ == 1 ? MenuAction::RollAbility
               : selection_ == 3 ? MenuAction::RollActiveQ
               : selection_ == 4 ? MenuAction::RollActiveE
                                 : MenuAction::KeepWeapon;
    else if (screen_ == Screen::BotSetup)
    {
        if (selection_ <= 1)
        {
            auto maps = playableMaps();
            int index = std::find(maps.begin(), maps.end(), botMap_) - maps.begin();
            botMap_ = maps[(index + (selection_ == 0 ? maps.size() - 1 : 1)) % maps.size()];
        }
        else if (selection_ == 2)
        {
            botDifficulty_ = static_cast<BotDifficulty>((static_cast<int>(botDifficulty_) + 1) % 3);
            difficulties_.fill(unsigned(botDifficulty_));
        }
        else if (selection_ == 3)
        {
            bots_ = true;
            open(Screen::Playing);
            return MenuAction::StartBots;
        }
        else if (selection_ == 5)
        {
            cycleTarget();
        }
        else if (selection_ == 7)
            cycleFormat();
        else if (selection_ == 8)
        {
            friendlyFire_ = !friendlyFire_;
            updateRuleLabels();
        }
        else if (selection_ == 9)
        {
            rosterReturn_ = Screen::BotSetup;
            open(Screen::Roster);
        }
        else if (selection_ == 6)
        {
            gameMode_ = GameMode((unsigned(gameMode_) + 1) % 4);
            updateRuleLabels();
        }
        else
            open(Screen::Modes);
    }
    else if (screen_ == Screen::BotResult)
    {
        if (selection_ == 0)
        {
            open(Screen::Playing);
            return MenuAction::BotRematch;
        }
        open(selection_ == 1 ? Screen::BotSetup : Screen::Main);
    }
    else if (screen_ == Screen::Lobby || screen_ == Screen::Result)
    {
        if (selection_ == 0)
        {
            if (screen_ == Screen::Lobby && snapshot_.voting && own_ && snapshot_.votes[own_ - 1] < 0)
                return MenuAction::SelectMap;
            return MenuAction::ToggleReady;
        }
        if (screen_ == Screen::Result)
            return selection_ == 1 ? MenuAction::ChangeMap : MenuAction::LeaveRoom;
        if (selection_ == 1 || selection_ == 2)
        {
            int current = snapshot_.voting && own_ && snapshot_.votes[own_ - 1] >= 0
                              ? snapshot_.votes[own_ - 1]
                              : static_cast<int>(snapshot_.map);
            auto maps = playableMaps();
            int index = std::find(maps.begin(), maps.end(), static_cast<MapId>(current)) - maps.begin();
            selectedMap_ = maps[(index + (selection_ == 1 ? maps.size() - 1 : 1)) % maps.size()];
            return MenuAction::SelectMap;
        }
        if (screen_ == Screen::Lobby && selection_ == 3)
        {
            gameMode_ = snapshot_.rules.mode;
            stages_ = snapshot_.rules.stages;
            controlGoal_ = snapshot_.rules.controlGoal;
            wins_ = snapshot_.rules.wins;
            cycleTarget();
            return MenuAction::SelectRules;
        }
        if (screen_ == Screen::Lobby && selection_ == 4)
        {
            gameMode_ = GameMode((unsigned(snapshot_.rules.mode) + 1) % 4);
            updateRuleLabels();
            return MenuAction::SelectRules;
        }
        if (selection_ == 6)
        {
            cycleFormat();
            return MenuAction::SelectRules;
        }
        if (selection_ == 7)
        {
            friendlyFire_ = !friendlyFire_;
            updateRuleLabels();
            return MenuAction::SelectRules;
        }
        if (selection_ == 8)
        {
            rosterReturn_ = Screen::Lobby;
            open(Screen::Roster);
            return MenuAction::None;
        }
        return MenuAction::LeaveRoom;
    }
    return MenuAction::None;
}

void Menu::escape()
{
    if (screen_ == Screen::Roster)
    {
        open(rosterReturn_);
        return;
    }
    if (screen_ == Screen::TestSetup)
    {
        open(testReturn_);
        return;
    }
    if (screen_ == Screen::Playing || screen_ == Screen::Armory)
        open(Screen::Paused);
    else if (screen_ == Screen::Paused)
        open(Screen::Playing);
    else if (screen_ == Screen::Modes)
        open(Screen::Main);
    else if (screen_ == Screen::Maps || screen_ == Screen::BotSetup)
        open(Screen::Modes);
    else if (screen_ == Screen::BotResult)
        open(Screen::Main);
    else if (screen_ == Screen::Lan || screen_ == Screen::Online)
        open(Screen::Modes);
    else if (screen_ == Screen::OnlineBrowser)
        open(Screen::Online);
    else if (screen_ == Screen::Browser || screen_ == Screen::Address)
        open(Screen::Lan);
    // Connection/lobby/result require explicit Cancel/Leave action in Application.
}

void Menu::loseFocus()
{
    cancelClick();
    if (bots_ && (playing() || screen_ == Screen::Armory))
        open(Screen::Paused);
}

void Menu::cancelClick()
{
    pressed_.reset();
}

void Menu::setRooms(std::vector<ListedRoom> rooms)
{
    bool changed = rooms.size() != rooms_.size();
    for (std::size_t i = 0; !changed && i < rooms.size(); ++i)
        changed = rooms[i].address != rooms_[i].address || rooms[i].players != rooms_[i].players ||
                  rooms[i].joinable != rooms_[i].joinable;
    if (!changed)
        return;
    rooms_ = std::move(rooms);
    labels_.clear();
    if (roomPage_ * 3 >= rooms_.size())
        roomPage_ = 0;
    for (const auto& room : rooms_)
        labels_.push_back(asciiText(room.address + "  " + std::to_string(room.players) + "/" +
                                    std::to_string(room.capacity) + " [bots " + std::to_string(room.bots) +
                                    "]") +
                          (room.joinable ? U"" : U" Занята"));
    selection_ = std::min(selection_, static_cast<int>(buttons().size()) - 1);
    cancelClick();
}

void Menu::setOnlineRooms(std::vector<network::DirectoryRoom> rooms)
{
    bool changed = rooms.size() != onlineRooms_.size();
    for (std::size_t i = 0; !changed && i < rooms.size(); ++i)
    {
        const auto& a = rooms[i];
        const auto& b = onlineRooms_[i];
        changed = a.id != b.id || a.name != b.name || a.players != b.players || a.reserved != b.reserved ||
                  a.joinable != b.joinable || a.phase != b.phase || a.capacity != b.capacity ||
                  a.bots != b.bots || a.format != b.format || a.mode != b.mode;
    }
    if (!changed)
        return;
    onlineRooms_ = std::move(rooms);
    onlineLabels_.clear();
    if (onlinePage_ * 3 >= onlineRooms_.size())
        onlinePage_ = 0;
    for (const auto& room : onlineRooms_)
        onlineLabels_.push_back(asciiText(room.name + "  " + std::to_string(room.players) + "/" +
                                          std::to_string(room.capacity) + " [bots " +
                                          std::to_string(room.bots) + "]") +
                                (room.reserved ? U" Бронь" : U"") + (room.joinable ? U"" : U" Занят"));
    selection_ = std::min(selection_, static_cast<int>(buttons().size()) - 1);
    cancelClick();
}

void Menu::text(std::string_view value)
{
    for (char c : value)
        if (address_.size() < 21 && ((c >= '0' && c <= '9') || c == '.' || c == ':'))
            address_ += c;
}

void Menu::backspace()
{
    auto& text = address_;
    if (text.empty())
        return;
    auto i = text.size() - 1;
    while (i > 0 && (static_cast<unsigned char>(text[i]) & 0xc0) == 0x80)
        --i;
    text.resize(i);
}

void Menu::botState(const WorldSnapshot& snapshot)
{
    snapshot_ = snapshot;
    format_ = snapshot.rules.format;
    participants_ = snapshot.rules.participants;
    friendlyFire_ = snapshot.rules.friendlyFire;
    gameMode_ = snapshot.rules.mode;
    wins_ = snapshot.rules.wins;
    stages_ = snapshot.rules.stages;
    controlGoal_ = snapshot.rules.controlGoal;
    updateRuleLabels();
    own_ = 1;
    if ((snapshot.phase == MatchPhase::Armory || snapshot.mode.respawn[0].choosing) &&
        screen_ != Screen::Armory && screen_ != Screen::Paused && screen_ != Screen::Settings)
        open(Screen::Armory);
    else if (snapshot.phase != MatchPhase::Armory && !snapshot.mode.respawn[0].choosing &&
             screen_ == Screen::Armory)
        open(Screen::Playing);
    if (snapshot.phase == MatchPhase::Finished && screen_ == Screen::Playing)
        open(Screen::BotResult);
}

void Menu::networkState(const WorldSnapshot& snapshot, PlayerId own)
{
    if (screen_ != Screen::Maps)
        selectedMap_ =
            snapshot.phase == MatchPhase::Lobby && snapshot.voting && own && snapshot.votes[own - 1] >= 0
                ? static_cast<MapId>(snapshot.votes[own - 1])
                : snapshot.map;
    snapshot_ = snapshot;
    format_ = snapshot.rules.format;
    participants_ = snapshot.rules.participants;
    friendlyFire_ = snapshot.rules.friendlyFire;
    gameMode_ = snapshot.rules.mode;
    wins_ = snapshot.rules.wins;
    stages_ = snapshot.rules.stages;
    controlGoal_ = snapshot.rules.controlGoal;
    updateRuleLabels();
    own_ = own;
    lan_ = true;
    bots_ = false;
    if (screen_ == Screen::Settings)
        return;
    const auto phase = snapshot.phase;
    if (phase == MatchPhase::Lobby)
    {
        if (screen_ == Screen::Roster)
            return;
        if (screen_ != Screen::Lobby)
            open(Screen::Lobby);
        if (snapshot.aborted != AbortReason::None)
            message_ = U"Игрок отключился. Матч отменён, счёт сброшен";
    }
    else if (phase == MatchPhase::Armory || (own && snapshot.mode.respawn[own - 1].choosing))
    {
        if (screen_ != Screen::Paused && screen_ != Screen::Armory)
            open(Screen::Armory);
    }
    else if (phase == MatchPhase::Finished)
    {
        if (screen_ != Screen::Result)
            open(Screen::Result);
    }
    else if (screen_ != Screen::Playing && screen_ != Screen::Paused)
        open(Screen::Playing);
}
} // namespace cubeshot::client

namespace cubeshot::client
{
void Menu::openSettings()
{
    settingsReturn_ = screen_;
    open(Screen::Settings);
}

void Menu::closeSettings()
{
    if (screen_ != Screen::Settings)
        return;
    if (settingsReturn_ == Screen::Main)
    {
        open(Screen::Main);
        return;
    }
    if (!lan_)
    {
        open(Screen::Paused);
        return;
    }
    if (snapshot_.phase == MatchPhase::Lobby)
        open(Screen::Lobby);
    else if (snapshot_.phase == MatchPhase::Finished)
        open(Screen::Result);
    else
        open(Screen::Paused);
}
} // namespace cubeshot::client

namespace cubeshot::client
{
void Menu::updateRuleLabels()
{
    formatLabel_ = format_ == MatchFormat::Duel ? U"Формат: Дуэль"
                   : format_ == MatchFormat::Teams
                       ? U"Формат: 2×2"
                       : U"Каждый за себя · " + asciiText(std::to_string(participants_));
    fireLabel_ = friendlyFire_ ? U"Урон союзникам: вкл" : U"Урон союзникам: выкл";
    modeLabel_ = U"Режим: " + std::u32string(modeName(gameMode_));
    winsLabel_ = gameMode_ == GameMode::ArmsRace ? U"Цепочка: " + asciiText(std::to_string(stages_))
                 : gameMode_ == GameMode::Control
                     ? U"Цель: " + asciiText(std::to_string(controlGoal_)) + U" · 8 мин"
                     : U"До " + asciiText(std::to_string(wins_)) + U" побед";
}

void Menu::cycleFormat()
{
    unsigned minimum = 2;
    if (screen_ == Screen::Lobby)
        for (unsigned i = 0; i < maxPlayers; ++i)
            if (snapshot_.slots[i] == SlotKind::Human)
                minimum = std::max(minimum, i + 1);
    for (unsigned attempt = 0; attempt < 4; ++attempt)
    {
        if (format_ == MatchFormat::Duel)
        {
            format_ = MatchFormat::FreeForAll;
            participants_ = 3;
        }
        else if (format_ == MatchFormat::FreeForAll && participants_ == 3)
            participants_ = 4;
        else if (format_ == MatchFormat::FreeForAll)
        {
            format_ = MatchFormat::Teams;
            participants_ = 4;
        }
        else
        {
            format_ = MatchFormat::Duel;
            participants_ = 2;
        }
        if (participants_ >= minimum)
            break;
    }
    updateRuleLabels();
}

void Menu::cycleTarget()
{
    if (gameMode_ == GameMode::ArmsRace)
        stages_ = stages_ == 21 ? 7 : stages_ + 7;
    else if (gameMode_ == GameMode::Control)
        controlGoal_ = controlGoal_ == 240 ? 120 : controlGoal_ + 60;
    else
        wins_ = wins_ == 20 ? 5 : wins_ + 5;
    updateRuleLabels();
}
} // namespace cubeshot::client
