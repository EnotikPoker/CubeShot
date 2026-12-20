#include "client/AbilityUI.h"
#include "client/BuildInspector.h"
#include "client/Input.h"
#include "client/Menu.h"
#include "client/MenuRenderer.h"
#include "client/MenuLayout.h"
#include "client/Workshop.h"
#include "client/UiText.h"

#include "client/VisualAssets.h"
#include <SDL3/SDL.h>

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace
{

using namespace cubeshot;
using namespace cubeshot::client;

void expect(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void startTest(Menu& menu)
{
    expect(menu.activate() == MenuAction::None && menu.screen() == Screen::Modes,
           "Play opens mode selection");
    menu.moveSelection(3);
    expect(menu.activate() == MenuAction::None && menu.screen() == Screen::Maps, "Test opens map selection");
    menu.moveSelection(2);
    expect(menu.activate() == MenuAction::StartTest && menu.playing(), "Selected map starts test");
}

void testNavigation()
{
    Menu menu;
    expect(menu.screen() == Screen::Main && !menu.playing() && menu.buttons().size() == 3,
           "Client starts at main menu");
    menu.escape();
    expect(menu.screen() == Screen::Main, "Escape at main menu does not quit");
    menu.moveSelection(1);
    expect(menu.activate() == MenuAction::OpenSettings, "Main settings requests settings controller");
    menu.openSettings();
    expect(menu.screen() == Screen::Settings, "Main settings opens settings screen");
    menu.closeSettings();
    menu.moveSelection(1);
    menu.moveSelection(-1);
    menu.activate();
    expect(menu.screen() == Screen::Modes && menu.buttons().size() == 5,
           "Mode screen includes LAN, future modes, Test and Back");
    expect(menu.activate() == MenuAction::None && menu.screen() == Screen::Online,
           "Internet opens online menu");
    menu.escape();
    menu.moveSelection(1);
    menu.activate();
    expect(menu.screen() == Screen::Lan, "Local mode opens LAN menu");
    menu.escape();
    menu.moveSelection(2);
    expect(menu.activate() == MenuAction::None && menu.screen() == Screen::BotSetup,
           "Bots open offline preparation");
    menu.escape();
    menu.moveSelection(2);
    menu.moveSelection(1);
    menu.moveSelection(1);
    menu.activate();
    expect(menu.screen() == Screen::Main && menu.message().empty(), "Back returns to main menu");
    menu.activate();
    menu.escape();
    expect(menu.screen() == Screen::Main, "Escape backs out of mode selection");
    startTest(menu);
    menu.escape();
    expect(menu.screen() == Screen::Paused && !menu.playing() && menu.buttons().size() == 5,
           "Escape opens pause and stops gameplay");
    menu.moveSelection(1);
    expect(menu.activate() == MenuAction::OpenSettings, "Pause requests settings");
    menu.openSettings();
    expect(!menu.playing(), "Settings keep local world paused");
    menu.closeSettings();
    expect(menu.screen() == Screen::Paused, "Settings return to pause");
    menu.moveSelection(1);
    menu.moveSelection(-1);
    expect(menu.activate() == MenuAction::None && menu.playing(),
           "Continue resumes existing scene without requesting reset");
    menu.escape();
    menu.escape();
    expect(menu.playing(), "Escape also resumes paused scene");
    menu.escape();
    menu.moveSelection(2);
    menu.activate();
    expect(menu.screen() == Screen::Main, "Pause menu can return to main menu");
    startTest(menu);
    menu.escape();
    menu.moveSelection(3);
    expect(menu.activate() == MenuAction::Quit, "Pause menu can quit application");
    Menu main;
    main.moveSelection(-1);
    expect(main.selection() == 2 && main.activate() == MenuAction::Quit,
           "Selection wraps and main menu can quit");
}

Vec2 center(const MenuButton& button)
{
    return {button.bounds.position.x + button.bounds.size.x / 2,
            button.bounds.position.y + button.bounds.size.y / 2};
}

void testMouseClicks()
{
    Menu menu;
    const Vec2 play = center(menu.buttons()[0]);
    const Vec2 quit = center(menu.buttons()[2]);
    expect(menu.release(play) == MenuAction::None && menu.screen() == Screen::Main,
           "Mouse release without button press cannot activate menu");
    menu.press(play);
    menu.release(quit);
    expect(menu.screen() == Screen::Main, "Dragging between buttons cancels click");
    menu.press(play);
    menu.release({0, 0});
    expect(menu.screen() == Screen::Main, "Release outside button cancels click");
    menu.press(play);
    menu.cancelClick();
    menu.release(play);
    expect(menu.screen() == Screen::Main, "Losing focus cancels armed click");
    menu.press(play);
    menu.release(play);
    expect(menu.screen() == Screen::Modes, "Click opens mode selection");
    expect(menu.release(play) == MenuAction::None && menu.screen() == Screen::Modes,
           "Same mouse release does not activate the next screen");
    const Vec2 test = center(menu.buttons()[3]);
    menu.hover(test);
    expect(menu.selection() == 3, "Pointer highlights hovered button");
    menu.press(test);
    expect(menu.release(test) == MenuAction::None && menu.screen() == Screen::Maps,
           "Test scene starts on complete click");
}

void testLanNavigation()
{
    Menu menu;
    menu.open(Screen::Lan);
    expect(menu.activate() == MenuAction::CreateRoom && menu.screen() == Screen::Connecting,
           "Create starts independent server connection");
    menu.open(Screen::Lan);
    menu.moveSelection(1);
    expect(menu.activate() == MenuAction::FindRooms && menu.screen() == Screen::Browser,
           "Find opens room list");
    menu.setRooms({{"192.168.1.2:27015", 1, true}, {"192.168.1.3:27015", 2, false}});
    expect(menu.activate() == MenuAction::JoinRoom && menu.selectedAddress() == "192.168.1.2:27015",
           "Join selected discovered room");
    menu.open(Screen::Browser);
    menu.setRooms({{"1.1.1.1", 1, true}, {"2.2.2.2", 1, true}, {"3.3.3.3", 1, true}, {"4.4.4.4", 1, true}});
    menu.moveSelection(3);
    menu.activate();
    expect(menu.activate() == MenuAction::JoinRoom && menu.selectedAddress() == "4.4.4.4",
           "Pagination includes rooms after third");
    menu.open(Screen::Address);
    menu.text("192.168.1.10:27015abc");
    expect(menu.address() == "192.168.1.10:27015", "Address filters non-address characters");
    menu.backspace();
    menu.text("5");
    expect(menu.activate() == MenuAction::JoinAddress, "Connect requests address validation");
    Match m;
    m.connect(1);
    m.connect(2);
    menu.networkState(m.snapshot(), 2);
    expect(menu.screen() == Screen::Lobby && menu.lan() && menu.ownId() == 2 &&
               menu.activate() == MenuAction::ToggleReady,
           "Lobby readiness belongs to own slot");
    m.setReady(1, true);
    m.setReady(2, true);
    menu.networkState(m.snapshot(), 2);
    expect(menu.playing(), "Countdown shows arena");
    menu.escape();
    expect(menu.screen() == Screen::Paused && menu.lan(), "Network overlay remembers LAN mode");
    menu.networkState(m.snapshot(), 2);
    expect(menu.screen() == Screen::Paused, "Snapshots do not close personal overlay");
    m.disconnect(1);
    menu.networkState(m.snapshot(), 2);
    expect(menu.screen() == Screen::Paused && m.snapshot().slots[0] == SlotKind::Bot,
           "Disconnect preserves the personal overlay and hands the prepared opponent to a bot");
}

void testFullRoomFormatSwitch()
{
    Match match;
    match.connect(1);
    MatchRules rules;
    rules.format = MatchFormat::Teams;
    rules.participants = 4;
    expect(match.selectRules(1, rules, match.snapshot().selectionRevision), "Prepare full team lobby");
    for (unsigned id = 2; id <= 4; ++id)
        match.connect(id);
    Menu menu;
    menu.networkState(match.snapshot(), 1);
    menu.moveSelection(6);
    expect(menu.activate() == MenuAction::SelectRules, "Full-room format button sends a rule choice");
    expect(menu.matchRules().format == MatchFormat::FreeForAll && menu.matchRules().participants == 4,
           "Full team room skips formats that would discard human players");
    expect(match.selectRules(1, menu.matchRules(), match.snapshot().selectionRevision),
           "Full room can switch to FFA without kicking participants");
}

void testOnlineNavigation()
{
    Menu menu;
    menu.open(Screen::Online);
    expect(menu.online() && menu.activate() == MenuAction::QuickMatch,
           "Online quick match is distinct from LAN hosting");
    menu.moveSelection(1);
    expect(menu.activate() == MenuAction::FetchOnline && menu.screen() == Screen::OnlineBrowser,
           "List requests remote catalog");
    menu.setOnlineRooms({{"duel-1", "CubeShot 1", 1, 0, 0, true}, {"duel-2", "CubeShot 2", 2, 0, 2, false}});
    expect(menu.activate() == MenuAction::JoinOnline && menu.selectedServer() == "duel-1",
           "Join uses stable server ID rather than a local address");
    menu.moveSelection(1);
    expect(menu.activate() == MenuAction::None && !menu.message().empty(), "Occupied server is disabled");
    menu.escape();
    expect(menu.buttons().size() == 5, "Online menu includes format and mode filters");
    Match m;
    m.connect(1);
    m.connect(2);
    menu.networkState(m.snapshot(), 1);
    expect(menu.online() && menu.lan(), "Online lobby keeps network overlay and internet navigation");
    menu.open(Screen::Main);
    menu.open(Screen::Lan);
    expect(!menu.online(), "Returning to LAN clears internet navigation");
}

void testHeldInput()
{
    GameplayInputGate gate;
    PlayerInput held;
    held.moveDirection = 1;
    held.jump = held.shoot = true;
    held.aimDirection = {-1, 0};
    gate.reset(held);
    auto filtered = gate.filter(held);
    expect(!filtered.jump && !filtered.shoot && filtered.moveDirection == 1 && filtered.aimDirection.x == -1,
           "Resume blocks held actions without blocking movement or aim");
    held.shoot = false;
    gate.filter(held);
    held.shoot = true;
    filtered = gate.filter(held);
    expect(filtered.shoot && !filtered.jump, "Fresh shot works while old jump remains held");
    held.jump = false;
    gate.filter(held);
    held.jump = true;
    expect(gate.filter(held).jump, "Jump works after release and new press");
    gate.reset({});
    expect(gate.filter(held).shoot && gate.filter(held).jump,
           "Entering scene with released buttons allows fresh actions");
}

void testMenuRendering()
{
    const auto destroySurface = &SDL_DestroySurface;
    const auto destroyRenderer = &SDL_DestroyRenderer;
    std::unique_ptr<SDL_Surface, decltype(destroySurface)> surface(
        SDL_CreateSurface(960, 540, SDL_PIXELFORMAT_RGBA32), destroySurface);
    expect(surface != nullptr, "Create menu test surface");
    std::unique_ptr<SDL_Renderer, decltype(destroyRenderer)> renderer(
        SDL_CreateSoftwareRenderer(surface.get()), destroyRenderer);
    expect(renderer != nullptr, "Create menu test renderer");
    VisualAssets art(renderer.get());
    Menu menu;
    for (int screen = 0; screen < 3; ++screen)
    {
        expect(renderMenu(renderer.get(), menu) && SDL_RenderPresent(renderer.get()),
               "Russian menus render without window or font dependencies");
        Uint8 r, g, b, a;
        const Rect button = menu.buttons()[0].bounds;
        expect(SDL_ReadSurfacePixel(surface.get(), static_cast<int>(button.position.x + button.size.x - 1),
                                    static_cast<int>(button.position.y + button.size.y / 2), &r, &g, &b, &a) &&
                   r == 94 && g == 177 && b == 255,
               "Selected button has a clear blue outline");
        if (screen == 0)
            menu.activate();
        else if (screen == 1)
        {
            menu.moveSelection(3);
            menu.activate();
            menu.escape();
        }
    }
    Match match;
    match.connect(1);
    match.connect(2);
    menu.networkState(match.snapshot(), 1);
    const auto capture = SDL_getenv("CUBESHOT_CAPTURE_DIR");
    for (auto screen : {Screen::Online, Screen::OnlineBrowser, Screen::Lan, Screen::Browser, Screen::Address,
                        Screen::Connecting, Screen::Lobby, Screen::Result, Screen::Paused, Screen::BotSetup,
                        Screen::BotResult, Screen::TestSetup})
    {
        menu.open(screen);
        if (screen == Screen::OnlineBrowser)
            menu.setOnlineRooms(
                {{"duel-1", "CubeShot 1", 1, 0, 0, true}, {"duel-2", "CubeShot 2", 2, 0, 2, false}});
        if (screen == Screen::Browser)
            menu.setRooms({{"255.255.255.255:65535", 1, true}, {"192.168.0.111:27015", 2, false}});
        if (screen == Screen::Address)
            menu.text("192.168.100.100:27015");
        expect(renderMenu(renderer.get(), menu) && SDL_RenderPresent(renderer.get()),
               "LAN screens render with room and slot state");
        if (capture)
        {
            std::filesystem::create_directories(capture);
            const auto path =
                std::filesystem::path(capture) / (std::to_string(static_cast<int>(screen)) + ".bmp");
            expect(SDL_SaveBMP(surface.get(), path.string().c_str()), "Save interface preview");
        }
    }
    expect(textWidth(renderer.get(), U"Играть", 3) > 80 && textWidth(renderer.get(), U"Играть", 3) < 150,
           "Cyrillic text measures letters, not UTF-8 bytes");
}

void testArsenalSelection()
{
    Menu menu;
    menu.open(Screen::Maps);
    menu.moveSelection(4);
    for (unsigned i = 0; i < weaponCount; ++i)
    {
        expect(static_cast<unsigned>(menu.testWeapon()) == i, "Test picker visits every weapon");
        menu.activate();
    }
    expect(menu.testWeapon() == WeaponKind::Pistol, "Test picker wraps after fourteen weapons");
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
        SDL_CreateSurface(960, 540, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
        SDL_CreateSoftwareRenderer(surface.get()), SDL_DestroyRenderer);
    VisualAssets art(renderer.get());
    Match match;
    auto state = match.snapshot();
    state.phase = MatchPhase::Armory;
    for (unsigned i = 0; i < weaponCount; ++i)
    {
        state.rolled[0] = static_cast<WeaponKind>(i);
        state.weaponChoice[0] = WeaponChoice::Spinning;
        state.spinRemaining[0] = .7f;
        menu.networkState(state, 1);
        expect(menu.screen() == Screen::Armory && renderMenu(renderer.get(), menu) &&
                   SDL_RenderPresent(renderer.get()),
               "Every roulette result fits the clipped card strip");
    }
    state.upgrade[0] = UpgradeKind::ActiveQ;
    for (unsigned i = 1; i <= activeCount; ++i)
    {
        state.rolledActive[0] = ActiveKind(i);
        state.weaponChoice[0] = WeaponChoice::Revealing;
        state.spinRemaining[0] = 5;
        menu.networkState(state, 1);
        expect(renderMenu(renderer.get(), menu) && SDL_RenderPresent(renderer.get()),
               "Every active result and description renders");
    }
    state.weaponChoice[0] = WeaponChoice::Pending;
    menu.networkState(state, 1);
    expect(menu.buttons().size() == 5, "Intermission offers weapon, passive, Q, E or continue");
    menu.moveSelection(1);
    expect(menu.activate() == MenuAction::RollAbility, "Ability button sends the distinct upgrade choice");
    state.upgrade[0] = UpgradeKind::Ability;
    state.weaponChoice[0] = WeaponChoice::Spinning;
    for (unsigned i = 0; i < abilityCount; ++i)
    {
        state.rolledAbility[0] = static_cast<AbilityKind>(i);
        menu.networkState(state, 1);
        expect(renderMenu(renderer.get(), menu) && SDL_RenderPresent(renderer.get()),
               "Every ability card and description render");
        state.weaponChoice[0] = WeaponChoice::Revealing;
        state.spinRemaining[0] = Match::abilityReviewSeconds;
        for (unsigned n = 0; n < abilityCount; ++n)
            state.abilities[0].levels[n] = abilityDefinition(static_cast<AbilityKind>(n)).maximum;
        menu.networkState(state, 1);
        const auto reviewButtons = menu.buttons();
        expect(renderMenu(renderer.get(), menu) && SDL_RenderPresent(renderer.get()) &&
                   std::all_of(reviewButtons.begin(), reviewButtons.end(),
                               [](const auto& b) { return b.placeholder; }),
               "All results remain readable and cannot reroll during the review interval");
        if (const auto capture = SDL_getenv("CUBESHOT_CAPTURE_DIR"))
        {
            auto path = std::filesystem::path(capture) / ("ability-result-" + std::to_string(i) + ".bmp");
            expect(SDL_SaveBMP(surface.get(), path.string().c_str()), "Save ability result preview");
        }
        state.weaponChoice[0] = WeaponChoice::Spinning;
        state.spinRemaining[0] = .7f;
    }
}

void testAbilityLaboratory()
{
    Menu menu;
    menu.open(Screen::Maps);
    menu.moveSelection(5);
    menu.activate();
    expect(menu.screen() == Screen::TestSetup, "Map picker opens the shared test panel");
    auto click = [&](int index)
    {
        menu.moveSelection(index - menu.selection());
        return menu.activate();
    };
    auto label = [&](std::u32string_view name)
    {
        auto list = menu.buttons();
        for (unsigned i = 0; i < list.size(); ++i)
            if (list[i].label == name)
                return click(i);
        throw std::runtime_error("Missing test control");
    };
    label(U"Активные");
    label(U"Рывок");
    expect(menu.testDraft().actives[0][0] == ActiveKind::Dash, "Test editor equips Q");
    label(U"E · Пусто");
    label(U"Лечение");
    expect(menu.testDraft().actives[0][1] == ActiveKind::Heal, "Test editor equips independent E");
    for (auto button : menu.buttons())
        if (button.label == U"Рывок")
            expect(button.placeholder, "Other active slot cannot duplicate Q");
    label(U"Способности");
    click(10);
    expect(menu.testDraft().abilities[0].level(AbilityKind::SmallBody) == 1 &&
               menu.testConfiguration().abilities[0].level(AbilityKind::SmallBody) == 0,
           "Pre-match panel edits a transactional draft");
    click(1);
    click(10);
    click(6);
    label(U"HP −10%");
    expect(menu.testDraft().abilities[1].level(AbilityKind::SmallBody) == 1 &&
               menu.testDraft().healthPercent[1] == 90,
           "Every target has separate HP and traits");
    click(5);
    label(U"Арбалет");
    expect(menu.testDraft().weapons[1] == WeaponKind::Crossbow,
           "Weapons are directly selectable for targets");
    click(4);
    for (unsigned i = 0; i < 5; ++i)
        label(U"Следующая");
    click(10);
    expect(menu.testDraft().abilities[1].level(AbilityKind::SecondChance) == 1, "Last passive is editable");
    expect(label(U"Применить и начать") == MenuAction::ApplyTest && menu.playing(),
           "Apply starts committed setup");
    expect(menu.testConfiguration().weapons[1] == WeaponKind::Crossbow, "Weapon setup persists for F5");
    menu.openTestPanel(true, Screen::Playing);
    expect(menu.liveTestPanel(), "In-match Tab panel pauses over the scene");
    label(U"Сбросить всех");
    menu.completeTestEdit(false);
    expect(menu.testDraft().weapons[1] == WeaponKind::Crossbow,
           "Rejected unsafe edits restore the applied draft");
    expect(label(U"Сбросить всех") == MenuAction::EditTest, "Live edit requests world validation");
    menu.completeTestEdit(true);
    menu.escape();
    expect(menu.playing() && menu.testConfiguration().abilities[1] == Abilities{},
           "Closing live editor resumes committed state");
    menu.openTestPanel(false, Screen::Maps);
    click(9);
    menu.escape();
    expect(menu.screen() == Screen::Maps && menu.testConfiguration().abilities[1] == Abilities{},
           "Pre-match cancel discards draft");
}

void workshopAndLayout()
{
    Menu menu;
    menu.open(Screen::BotSetup);
    auto buttons = menu.buttons();
    expect(buttons[3].bounds.position.x == layout::primary.position.x &&
               buttons[4].bounds.position.y == layout::back.position.y, "Start and Back have stable footer positions");
    for (unsigned i = 0; i < buttons.size(); ++i)
        for (unsigned j = i + 1; j < buttons.size(); ++j)
        {
            const auto& a = buttons[i].bounds; const auto& b = buttons[j].bounds;
            const bool overlap = a.position.x < b.position.x + b.size.x && a.position.x + a.size.x > b.position.x &&
                                 a.position.y < b.position.y + b.size.y && a.position.y + a.size.y > b.position.y;
            expect(!overlap, "Setup controls never overlap");
        }
    Workshop workshop;
    expect(!workshop.press({80, 250}) && !workshop.release({80, 250}), "Menu button clicks never fire a demo shot");
    expect(workshop.press({500, 300}) && workshop.release({500, 300}), "Workshop consumes its own click");
    bool fired = false;
    Vec2 firedDirection{};
    for (int tick = 0; tick < 24; ++tick)
        for (const auto& event : workshop.update(1.f / 120))
        {
            fired = fired || event.kind == EventKind::Shot;
            if (event.kind == EventKind::Shot) firedDirection = event.direction;
        }
    expect(fired, "Workshop click uses real firing mechanics");
    expect(firedDirection.y < -.1f, "Aiming upward in the workshop fires upward rather than horizontally");
    Match control;
    auto personal = control.snapshot();
    personal.phase = MatchPhase::Round;
    personal.rules.mode = GameMode::Control;
    personal.mode.respawn[0].choosing = true;
    personal.weaponChoice[0] = WeaponChoice::Spinning;
    menu.networkState(personal, 1);
    expect(menu.canSkipRoll() && menu.buttons().size() == 6, "Personal roulette exposes a skip control");
    const auto button = menu.buttons().back().bounds;
    const Vec2 point{button.position.x + 20, button.position.y + 20};
    menu.press(point);
    expect(menu.release(point) == MenuAction::KeepWeapon, "Skip button sends existing authenticated Continue action");
    personal.phase = MatchPhase::Armory;
    menu.networkState(personal, 1);
    expect(!menu.canSkipRoll(), "Shared round breaks retain their review timer");
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
        SDL_CreateSurface(960, 540, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
        SDL_CreateSoftwareRenderer(surface.get()), SDL_DestroyRenderer);
    VisualAssets art(renderer.get());
    menu.open(Screen::Main);
    expect(renderMenu(renderer.get(), menu, &workshop), "Interactive workshop renders native character and weapons");
    if (const char* folder = std::getenv("CUBESHOT_PREVIEWS"))
    {
        SDL_RenderPresent(renderer.get());
        SDL_SavePNG(surface.get(), (std::string(folder) + "/main.png").c_str());
        menu.open(Screen::BotSetup);
        renderMenu(renderer.get(), menu, &workshop);
        SDL_RenderPresent(renderer.get());
        SDL_SavePNG(surface.get(), (std::string(folder) + "/setup.png").c_str());
    }
}

void compactHud()
{
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
        SDL_CreateSurface(960, 540, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
        SDL_CreateSoftwareRenderer(surface.get()), SDL_DestroyRenderer);
    VisualAssets art(renderer.get());
    Player p;
    p.id = 1;
    Abilities maximum;
    for (unsigned i = 0; i < abilityCount; ++i)
        maximum.levels[i] = abilityDefinition(AbilityKind(i)).maximum;
    p.setAbilities(maximum);
    p.setActives({ActiveKind::IceGrenade, ActiveKind::Screen});
    p.actives[0].cooldown = 8;
    SDL_SetRenderDrawColor(renderer.get(), 31, 47, 65, 255);
    SDL_RenderClear(renderer.get());
    expect(drawWeaponHud(renderer.get(), p) && drawActiveHud(renderer.get(), p, {U"Mouse 5", U"Left Shift"}),
           "Full build and long bindings fit compact HUD");
    SDL_RenderPresent(renderer.get());
    for (int y = 0; y < 476; ++y)
        for (int x = 0; x < 960; x += 11)
        {
            SDL_Color c;
            SDL_ReadSurfacePixel(surface.get(), x, y, &c.r, &c.g, &c.b, &c.a);
            expect(c.r == 31 && c.g == 47 && c.b == 65,
                   "HUD never paints over scene, even with all passives at max level");
        }
    std::vector<Player> players{p, p};
    players[1].id = 2;
    expect(drawBuildInspector(renderer.get(), players, {U"ОченьДлинныйНик", U"AnotherLongName"}, {37, 0},
                              {100, 100}),
           "Both build columns render independently at different scroll offsets");
}

} // namespace

int main()
{
    if (!SDL_Init(0))
        return 1;
    int result = 0;
    try
    {
        testNavigation();
        testLanNavigation();
        testOnlineNavigation();
        testFullRoomFormatSwitch();
        testMouseClicks();
        testHeldInput();
        testMenuRendering();
        testArsenalSelection();
        testAbilityLaboratory();
        workshopAndLayout();
        compactHud();
        std::cout << "Menu tests passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    SDL_Quit();
    return result;
}
