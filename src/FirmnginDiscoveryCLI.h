#pragma once
#include "FirmnginRadioGateway.h"

// Optional line-oriented console. Receive bytes and ESP-NOW frames on the loop
// task only. The menu never prints credentials or changes cloud assignments.
class FirmnginDiscoveryCLI {
    enum : uint8_t { UNVERIFIED, AWAITING, AUTHENTICATED };
    struct Sighting {
        FngText id;
        uint32_t seen;
        uint8_t state;
    };
    Firmngin &cloud;
    FirmnginRadioGateway &radio;
    std::vector<Sighting> nearby;
    std::vector<FngText> routes;
    bool scanning = true, overflow = false;
    char line[40] = {};
    size_t used = 0;
    uint32_t lastSync = 0;

    uint8_t stateOf(const FngText &id) {
        if (radio.authenticated(id)) return AUTHENTICATED;
        return cloud.child(id).isBound() ? AWAITING : UNVERIFIED;
    }
    const char *stateText(uint8_t state) {
        if (state == AUTHENTICATED) return "authenticated";
        return state == AWAITING ? "assigned, awaiting handshake" : "unverified sighting";
    }
    void prune() {
        for (auto it = nearby.begin(); it != nearby.end();)
            it = fng_now_ms() - it->seen >= 90000UL ? nearby.erase(it) : it + 1;
    }
    void show(size_t index) {
        const Sighting &s = nearby[index];
        Console.printf("[%u] %s  %s\n", static_cast<unsigned>(index + 1), s.id.c_str(), stateText(s.state));
    }
    void printEntry(size_t index) {
        nearby[index].state = stateOf(nearby[index].id);
        show(index);
    }
    void dumpList() {
        prune();
        Console.println("Radio sightings in the last 90 seconds");
        if (nearby.empty()) {
            Console.println("(none)");
            return;
        }
        for (size_t i = 0; i < nearby.size(); ++i) printEntry(i);
    }
    int indexOf(const FngText &id) {
        for (size_t i = 0; i < nearby.size(); ++i)
            if (nearby[i].id == id) return static_cast<int>(i);
        return -1;
    }
    void refresh(const FngText &id) {
        const int index = indexOf(id);
        if (index < 0) return;
        Sighting &s = nearby[static_cast<size_t>(index)];
        const uint8_t state = stateOf(id);
        if (state == s.state) return;
        s.state = state;
        show(static_cast<size_t>(index));
    }
    void inspect(size_t index) {
        const Sighting &s = nearby[index];
        const uint8_t state = stateOf(s.id);
        nearby[index].state = state;
        Console.printf("[%u] %s\n", static_cast<unsigned>(index + 1), s.id.c_str());
        Console.printf("  status: %s\n", stateText(state));
        Console.printf("  seen: %lu s ago\n", static_cast<unsigned long>((fng_now_ms() - s.seen) / 1000UL));
        if (state == AUTHENTICATED)
            Console.println("  Link authenticated. Dashboard commands reach this child.");
        else if (state == AWAITING)
            Console.println("  Bound on the server. Waiting for the child handshake; keep the child powered and nearby.");
        else
            Console.println("  Hold BOOT 1 s on the child if it is not pairing yet.");
    }
    void execute() {
        FngText cmd = fng_trim(line);
        if (!cmd.length()) return;
        bool numeric = true;
        for (size_t i = 0; i < cmd.length(); ++i)
            if (cmd[i] < '0' || cmd[i] > '9') numeric = false;
        if (numeric) {
            prune();
            const long n = fng_toInt(cmd);
            if (n < 1 || static_cast<size_t>(n) > nearby.size()) {
                Console.printf("No device [%ld]. Type list.\n", n);
                return;
            }
            const size_t index = static_cast<size_t>(n - 1);
            const uint8_t state = stateOf(nearby[index].id);
            nearby[index].state = state;
            if (state != UNVERIFIED) {
                inspect(index);
                return;
            }
            show(index);
            if (radio.openPairing(nearby[index].id.c_str()))
                Console.println("  Pairing for 60 seconds. Hold BOOT 1 s on the child if it is not pairing yet.");
            else
                Console.println("  Pairing could not start. Try again.");
            return;
        }
        if (cmd == "scan" || cmd == "start") {
            scanning = true;
            Console.println("Discovery started. Type list to see nearby IDs or a number to pair one.");
            dumpList();
        } else if (cmd == "list") {
            dumpList();
        } else if (cmd == "bound") {
            unsigned count = 0;
            for (const auto &id : routes) {
                if (!cloud.child(id).isBound()) continue;
                Console.printf("%s  %s\n", id.c_str(), stateText(stateOf(id)));
                ++count;
            }
            if (!count) Console.println("No synchronized assignments. Check gateway connectivity.");
        } else if (cmd == "sync") {
            if (lastSync && fng_now_ms() - lastSync < 5000UL) Console.println("Try again in a few seconds.");
            else {
                lastSync = fng_now_ms();
                Console.println(cloud.syncGatewayRoutes() ? "Route refresh requested." : "Refresh unavailable.");
            }
        } else if (cmd == "stop" || cmd == "pause") {
            scanning = false;
            Console.println("Discovery stopped. Assigned children still work.");
        } else if (cmd == "clear") {
            nearby.clear();
            Console.println("Local sightings cleared. Assignments unchanged.");
        } else menu();
    }
    void notice(const char *frame, bool joining) {
        char id[65], challenge[25], extra;
        if (sscanf(frame + (joining ? 3 : 2), "%64[A-Za-z0-9_.-] %24[0-9a-f]%c", id, challenge, &extra) != 2 ||
            strlen(challenge) != 24) return;
        if (!scanning) return;
        prune();
        FngText key(id);
        const int index = indexOf(key);
        if (index >= 0) {
            Sighting &s = nearby[static_cast<size_t>(index)];
            s.seen = fng_now_ms();
            const uint8_t state = stateOf(key);
            if (state != s.state) {
                s.state = state;
                show(static_cast<size_t>(index));
            }
        } else if (nearby.size() < 64) {
            nearby.push_back({key, fng_now_ms(), stateOf(key)});
            show(nearby.size() - 1);
        }
    }

public:
    FirmnginDiscoveryCLI(Firmngin &device, FirmnginRadioGateway &link) : cloud(device), radio(link) {}
    void menu() {
        Console.println("ESP-NOW discovery commands:");
        Console.println("  scan, start        start discovery and list nearby IDs");
        Console.println("  stop, pause        stop discovery; assigned children still work");
        Console.println("  list               show nearby IDs [1], [2], ...");
        Console.println("  <number>           pair that device; hold BOOT 1 s on the child within 60 s");
        Console.println("  bound              show assigned children and link state");
        Console.println("  sync               refresh assignments from the gateway");
        Console.println("  clear              clear local sightings");
        Console.println("  help               show this manual");
    }
    void begin() {
        cloud.onGatewayRoutes([this](const std::vector<GatewayRoute> &snapshot) {
            routes.clear();
            for (const auto &route : snapshot) routes.push_back(route.localDeviceId);
        });
        menu();
    }
    void input(int c) {
        if (c == '\r' || c == '\n') {
            line[used] = 0;
            if (overflow) Console.println("Command too long.");
            else execute();
            used = 0;
            overflow = false;
        } else if (c == 8 || c == 127) {
            if (used) --used;
        } else if (c >= 32 && c <= 126) {
            if (used < sizeof(line) - 1) line[used++] = (char)c;
            else overflow = true;
        }
    }
    void receive(const char *frame) {
        if (!frame) return;
        const bool joining = strncmp(frame, "+J ", 3) == 0;
        if (joining || strncmp(frame, "H ", 2) == 0) notice(frame, joining);
        radio.receive(frame);
        if (!joining && strncmp(frame, "H ", 2) != 0) {
            const char *space = strchr(frame, ' ');
            if (space != nullptr && space - frame <= 64)
                refresh(FngText(frame, static_cast<size_t>(space - frame)));
        }
    }
};
