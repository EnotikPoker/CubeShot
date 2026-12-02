#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include "network/Client.h"
#include "network/NetworkSimulation.h"
#include "network/Protocol.h"
#include "network/Server.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <steam/steamnetworkingsockets.h>
#include <thread>
using namespace cubeshot;
using namespace cubeshot::network;

namespace
{
using Clock = std::chrono::steady_clock;

void expect(bool value, const char* message)
{
    if (!value)
        throw std::runtime_error(message);
}

void portOwnership()
{
    // Keep Winsock initialized while the native socket is alive on Windows.
    Client runtime;
    const auto socket = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#ifdef _WIN32
    expect(socket != INVALID_SOCKET, "Create native IPv4 port occupant");
    const auto closeSocket = [&] { closesocket(socket); };
#else
    expect(socket >= 0, "Create native IPv4 port occupant");
    const auto closeSocket = [&] { close(socket); };
#endif
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(29721);
    const int bound = bind(socket, reinterpret_cast<sockaddr*>(&address), sizeof(address));
    if (bound != 0)
    {
        closeSocket();
        throw std::runtime_error("Bind native IPv4 port occupant");
    }
    bool rejected = false;
    try
    {
        Server second(29721);
    }
    catch (const std::runtime_error&)
    {
        rejected = true;
    }
    closeSocket();
    expect(rejected, "Server rejects port occupied by native IPv4 socket");

    Server first(29722);
    rejected = false;
    try
    {
        Server second(29722);
    }
    catch (const std::runtime_error&)
    {
        rejected = true;
    }
    expect(rejected, "Two servers cannot listen on the same game port");
}

struct Rig
{
    Server server{29720, "test-owner"};
    Client host, guest;
    PlayerInput hostInput{}, guestInput{};
    bool feedGuest = true;
    Clock::time_point previous = Clock::now();
    double accumulator = 0;

    std::string address() const
    {
        return "127.0.0.1:" + std::to_string(server.port());
    }

    void tick()
    {
        server.poll();
        host.poll();
        guest.poll();
        host.control(hostInput);
        if (feedGuest)
            guest.control(guestInput);
        const auto now = Clock::now();
        accumulator += std::chrono::duration<double>(now - previous).count();
        previous = now;
        while (accumulator >= 1.0 / 120)
        {
            server.step();
            accumulator -= 1.0 / 120;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    template <class F> void until(F condition, double timeout, const char* message)
    {
        const auto deadline = Clock::now() + std::chrono::duration<double>(timeout);
        while (!condition() && Clock::now() < deadline)
            tick();
        expect(condition(), message);
    }

    void run(double seconds)
    {
        const auto deadline = Clock::now() + std::chrono::duration<double>(seconds);
        while (Clock::now() < deadline)
            tick();
    }
};

void connectionAndTimeout()
{
    Rig r;
    r.guest.connect(r.address());
    r.until([&] { return !r.guest.connecting(); }, 3, "Reserved owner slot rejects guest before owner joins");
    expect(!r.guest.connected(), "Guest cannot become host");
    r.host.connect(r.address(), "test-owner");
    r.until([&] { return r.host.connected() && r.host.snapshot(); }, 3, "Owner connects");
    r.guest.connect(r.address());
    r.until([&] { return r.guest.connected() && r.guest.snapshot(); }, 3, "Guest connects");
    expect(r.host.playerId() == 1 && r.guest.playerId() == 2, "Server assigns trusted slots");
    Client third;
    third.connect(r.address());
    const auto thirdDeadline = Clock::now() + std::chrono::seconds(3);
    while (third.connecting() && Clock::now() < thirdDeadline)
    {
        r.tick();
        third.poll();
    }
    expect(!third.connected() && !third.connecting(), "Reject third player");
    // A real connection with incompatible Protobuf handshake.
    SteamNetworkingIPAddr ip;
    ip.Clear();
    ip.SetIPv4(0x7f000001, r.server.port());
    SteamNetworkingConfigValue_t config;
    config.SetInt32(k_ESteamNetworkingConfig_IP_AllowWithoutAuth, 1);
    const auto raw = SteamNetworkingSockets()->ConnectByIPAddress(ip, 1, &config);
    expect(raw != 0, "Raw protocol test connection");
    bool sent = false, rejected = false;
    const auto rawDeadline = Clock::now() + std::chrono::seconds(3);
    while (!rejected && Clock::now() < rawDeadline)
    {
        r.tick();
        SteamNetConnectionInfo_t info{};
        SteamNetworkingSockets()->GetConnectionInfo(raw, &info);
        if (info.m_eState == k_ESteamNetworkingConnectionState_Connected && !sent)
        {
            auto e = envelope();
            e.set_protocol(999);
            e.mutable_hello();
            const auto bytes = e.SerializeAsString();
            SteamNetworkingSockets()->SendMessageToConnection(
                raw, bytes.data(), bytes.size(), k_nSteamNetworkingSend_ReliableNoNagle, nullptr);
            sent = true;
        }
        rejected = info.m_eState == k_ESteamNetworkingConnectionState_ClosedByPeer;
    }
    SteamNetworkingSockets()->CloseConnection(raw, 0, nullptr, false);
    expect(sent && rejected, "Incompatible protocol rejected by server");
    r.host.ready(true);
    r.guest.ready(true);
    r.until([&] { return r.server.match().phase() == MatchPhase::Round; }, 4,
            "Lobby countdown reaches round");
    r.guestInput.moveDirection = -1;
    r.run(.15);
    expect(r.server.match().world().players()[1].velocity.x < 0, "Remote movement applied");
    r.feedGuest = false;
    r.run(.4);
    expect(r.server.match().world().players()[1].velocity.x == 0, "Lost continuous input stops after 250ms");
    r.until([&] { return r.server.match().snapshot().slots[1] == SlotKind::Bot; }, 5.5,
            "Silent client times out");
    const auto stopped = r.server.match().snapshot();
    expect(stopped.phase == MatchPhase::Round && stopped.slots[1] == SlotKind::Bot,
           "Timed out participant transfers to bot without resetting match");
    r.guest.disconnect();
    r.feedGuest = true;
    r.guestInput = {};
    r.guest.connect(r.address());
    r.until([&] { return !r.guest.connecting(); }, 3, "Active match replacement attempt resolves");
    expect(!r.guest.connected(), "People cannot join an already started match");
    r.host.disconnect();
    r.until([&] { return r.server.hostLeft(); }, 3, "Owner leave marks server for shutdown");
}

void impairedCombat()
{
    Rig r;
    simulateNetwork(5, 75, 30);
    r.host.connect(r.address(), "test-owner");
    r.until([&] { return r.host.connected() && r.host.snapshot(); }, 5, "Owner connects under loss");
    r.guest.connect(r.address());
    r.until([&] { return r.guest.connected() && r.guest.snapshot(); }, 5, "Guest connects under loss");
    r.guest.selectRules(5);
    r.until([&] { return r.host.snapshot()->connected[1]; }, 3,
            "Host observes the current lobby revision before selecting rules");
    expect(r.server.match().snapshot().rules.wins == 15, "Guest cannot override the host's match goal");
    r.host.selectRules(20);
    r.until([&] { return r.host.snapshot()->rules.wins == 20 && r.guest.snapshot()->rules.wins == 20; }, 3,
            "Match goal reaches both clients under loss");
    r.host.ready(true);
    r.guest.ready(true);
    r.until(
        [&] {
            return r.host.snapshot()->phase == MatchPhase::Round &&
                   r.guest.snapshot()->phase == MatchPhase::Round;
        },
        5, "Reliable ready starts impaired match");
    auto pristine = r.server.match().snapshot().terrain.health;
    for (int i = 0; i < 8; ++i)
    {
        r.host.action(false, true, {1, -.5f});
        r.run(.28);
    }
    r.until(
        [&]
        {
            const auto actual = r.server.match().snapshot().terrain.health;
            return actual != pristine && r.host.snapshot()->terrain.health == actual &&
                   r.guest.snapshot()->terrain.health == actual;
        },
        3, "Actual shots destroy material and both clients converge despite packet loss");
    expect(r.server.match().world().players()[1].health == 100,
           "Terrain shots do not accidentally damage the distant opponent");
    r.hostInput.moveDirection = 1;
    r.guestInput.moveDirection = -1;
    r.run(1);
    r.hostInput = {};
    r.guestInput = {};
    r.run(.35);
    for (int i = 0; i < 5; ++i)
    {
        const auto from = r.server.match().world().players()[0].weaponOrigin();
        const auto to = r.server.match().world().players()[1].weaponOrigin();
        r.host.action(false, true, {to.x - from.x, to.y - from.y});
        r.until(
            [&]
            {
                const auto target = 100 - (i + 1) * 20;
                return r.host.snapshot()->players[1].health == target &&
                       r.guest.snapshot()->players[1].health == target;
            },
            3, "Reliable shot reaches both clients under packet loss");
        if (i == 0)
        {
            r.host.action(false, false, {1, 0}, true);
            r.until(
                [&] {
                    return r.host.snapshot()->players[0].weapon.reloading &&
                           r.guest.snapshot()->players[0].weapon.reloading;
                },
                2, "Reliable reload reaches both clients under packet loss");
            const auto remaining = r.server.match().world().players()[0].weapon.reloadRemaining;
            r.host.action(false, false, {1, 0}, true);
            r.run(.3);
            expect(r.server.match().world().players()[0].weapon.reloadRemaining < remaining,
                   "Repeated reload does not reset its timer over the network");
            r.until(
                [&]
                {
                    return !r.host.snapshot()->players[0].weapon.reloading &&
                           !r.guest.snapshot()->players[0].weapon.reloading &&
                           r.host.snapshot()->players[0].weapon.ammo == 12 &&
                           r.guest.snapshot()->players[0].weapon.ammo == 12;
                },
                2, "Both remote clients see a refilled authoritative magazine");
        }
        r.run(.3); // Следующий клик после подтверждённого попадания и кулдауна.
    }
    r.until([&] { return r.host.snapshot()->score[0] == 1 && r.guest.snapshot()->score[0] == 1; }, 2,
            "Both clients agree on authoritative score under 5% loss and 100ms lag");
    expect(r.host.snapshot()->score[1] == 0 && r.guest.snapshot()->score[1] == 0, "Exactly one round point");
    expect(r.server.match().world().players()[1].health == 0,
           "Exactly five reliable shots kill remote player");
    expect(!r.server.match().world().debris().corpses().empty(), "Server owns the physical corpse");
    {
        const auto from = r.server.match().world().players()[0].weaponOrigin();
        const auto body = r.server.match().world().debris().corpses()[0].body;
        const float flight = std::hypot(body.position.x - from.x, body.position.y - from.y) / 800;
        const Vec2 to{body.position.x + body.velocity.x * flight * .5f,
                      body.position.y - Bullet::gravity * flight * flight / 2};
        r.host.action(false, true, {to.x - from.x, to.y - from.y});
    }
    r.until(
        [&]
        {
            return !r.host.snapshot()->corpses.empty() && !r.guest.snapshot()->corpses.empty() &&
                   r.host.snapshot()->corpses[0].integrity < 100 &&
                   r.guest.snapshot()->corpses[0].integrity < 100;
        },
        2, "Winner can shoot corpse and both remote clients receive damage and fragments");
    expect(!r.host.snapshot()->pieces.empty() && r.host.snapshot()->pieces[0].owner == 2,
           "Shot-off fragment is authoritative and transmitted");
    r.until(
        [&] {
            return r.host.snapshot()->phase == MatchPhase::Armory &&
                   r.guest.snapshot()->phase == MatchPhase::Armory;
        },
        6, "Both impaired clients enter weapon selection after four-second aftermath");
    expect(!r.host.snapshot()->corpses.empty() && r.host.snapshot()->corpses[0].body.owner == 2,
           "Physical corpse snapshot reaches remote clients");
    r.host.chooseUpgrade(UpgradeKind::ActiveQ);
    r.guest.chooseUpgrade(UpgradeKind::Ability);
    r.until(
        [&]
        {
            return r.host.snapshot()->weaponChoice[0] == WeaponChoice::Spinning &&
                   r.guest.snapshot()->weaponChoice[1] == WeaponChoice::Spinning;
        },
        2, "Independent weapon and ability roulettes are reliable under loss");
    const auto rolled = r.host.snapshot()->rolledActive[0];
    const auto ability = r.guest.snapshot()->rolledAbility[1];
    expect(validAbility(ability), "Ability result comes from the server");
    r.guest.chooseWeapon(true); // A second category cannot be chosen during the same intermission.
    r.host.chooseWeapon(true);  // A duplicate cannot buy a second draw or alter outcome.
    r.until(
        [&]
        {
            return r.host.snapshot()->phase == MatchPhase::Countdown &&
                   r.guest.snapshot()->phase == MatchPhase::Countdown;
        },
        10, "Both completed choices start the next countdown after the ability review");
    expect(r.host.snapshot()->players[0].actives[0].kind == rolled &&
               r.guest.snapshot()->players[0].actives[0].kind == rolled &&
               r.host.snapshot()->corpses.empty() && r.guest.snapshot()->pieces.empty(),
           "Both clients agree on the active outcome and round cleanup");
    expect(r.host.snapshot()->players[1].abilities.level(ability) == 1 &&
               r.guest.snapshot()->players[1].abilities.level(ability) == 1 &&
               r.host.snapshot()->players[1].weapon.kind == WeaponKind::Pistol,
           "Both clients agree on the accumulated ability without a second weapon draw");
    expect(r.host.snapshot()->terrain.health == pristine && r.guest.snapshot()->terrain.health == pristine,
           "New round restores all geometry identically on both clients");
    expect(r.host.snapshot()->rules.wins == 20 && r.guest.snapshot()->rules.wins == 20,
           "Selected match length survives the next round");
    r.until(
        [&] {
            return r.host.snapshot()->phase == MatchPhase::Round &&
                   r.guest.snapshot()->phase == MatchPhase::Round;
        },
        5, "Active test round starts");
    // The roulette result was checked above. Use an unconditional cast here:
    // screen/mine placement and a full-health heal may legitimately be refused.
    auto& world = const_cast<World&>(r.server.match().world());
    world.setActives(1, {ActiveKind::Barrier, ActiveKind::None});
    const auto serial = world.players()[0].activeSerial;
    const auto ack = r.host.snapshot()->actionAck[0];
    r.hostInput.moveDirection = -.25f;
    r.host.action(false, false, {-1, 0}, false, 1);
    r.host.action(false, false, {-1, 0}, false, 1);
    r.until(
        [&]
        { return r.host.snapshot()->actionAck[0] >= ack + 2 && r.guest.snapshot()->actionAck[0] >= ack + 2; },
        3, "Active requests are acknowledged under packet loss");
    auto current = r.server.match().world().players()[0];
    expect(current.activeSerial == serial + 1, "Repeated active command never casts twice during cooldown");
    expect(r.host.snapshot()->players[0].actives[0].kind == ActiveKind::Barrier &&
               r.guest.snapshot()->players[0].actives[0].kind == ActiveKind::Barrier,
           "Both clients retain the authoritative active state");
    r.guest.disconnect();
    r.until([&] { return r.host.snapshot()->slots[1] == SlotKind::Bot; }, 3,
            "Leaving game transfers the participant to a bot");
    simulateNetwork(0, 0);
}
} // namespace

int main()
{
    try
    {
        portOwnership();
        connectionAndTimeout();
        impairedCombat();
        std::cout << "Real UDP transport and impaired combat passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
