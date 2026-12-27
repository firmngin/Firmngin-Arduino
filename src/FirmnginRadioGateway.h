#pragma once
#include <firmngin.h>
#include "firmngin_radio.h"

// Call from setup/loop. Each bound child has a separate authenticated session.
class FirmnginRadioGateway {
    friend class FirmnginDiscoveryCLI;
    struct Peer {
        struct Candidate { fng_radio::Session session; uint32_t issued; };
        fng_radio::Session active;
        std::vector<Candidate> candidates;
        FngText routeKey;
        uint32_t issued = 0, seen = 0;
        ChildCommand pending;
        uint32_t command = 0, sent = 0;
        int result = 0;
    };
    Firmngin &cloud;
    fng_radio::Sender out = nullptr;
    std::map<FngText, Peer> peers;
    uint32_t lastQuestion = 0;

    bool isBound(const FngText &id) const {
        return cloud._gatewaySynced && cloud._gatewayChildren.isBound(id);
    }

    bool valid(const FngText &id, const Peer &p) {
        const auto *credential = cloud._findRadioCredential(id);
        return credential != nullptr && p.routeKey == credential->key && isBound(id);
    }

public:
    explicit FirmnginRadioGateway(Firmngin &instance) : cloud(instance) {}
    bool openPairing(const char *child = nullptr) {
        if (!out) return false;
        const uint32_t now = fng_now_ms();
        cloud._radioBinding.open(now);
        if (child != nullptr && !cloud._radioBinding.pin(child, now)) {
            cloud._radioBinding.close();
            return false;
        }
        return true;
    }
    bool authenticated(const FngText &id) {
        auto it = peers.find(id);
        return it != peers.end() && it->second.active.key.length() == 64 &&
               fng_now_ms() - it->second.seen < 75000UL && valid(id, it->second);
    }
    void begin(fng_radio::Sender sendFrame) {
        out = sendFrame;
        cloud.enableRadioPairing();
        cloud.onChildCommand([this](ChildCommand &cmd) {
            auto it = peers.find(cmd.childId());
            if (it == peers.end() || !fng_radio::validField(cmd.key().c_str(), true) ||
                !fng_radio::validField(cmd.value().c_str(), false) || !valid(it->first, it->second)) {
                cmd.fail();
                return;
            }
            Peer &p = it->second;
            if (p.command || fng_now_ms() - p.seen >= 75000UL ||
                !p.active.transmit(out, it->first.c_str(),
                                   FngText("C ") + cmd.key().c_str() + " " + cmd.value().c_str())) {
                cmd.fail();
                return;
            }
            p.pending = cmd;
            p.sent = fng_now_ms();
            p.command = p.active.tx;
            p.result = 0;
        });
    }
    void loop() {
        uint32_t now = fng_now_ms();
        if (out && now - lastQuestion >= 500UL && cloud._radioBinding.pending(now)) {
            FngText question = cloud._radioBinding.question(now);
            if (question.length()) {
                lastQuestion = now;
                out(question.c_str());
            }
        }
        for (auto it = peers.begin(); it != peers.end();) {
            Peer &p = it->second;
            if (!valid(it->first, p)) {
                // Best effort. If the radio is down, the node's own lease also expires.
                p.active.transmit(out, it->first.c_str(), "U");
                if (p.command) p.pending.fail();
                it = peers.erase(it);
                continue;
            }
            if (p.command) {
                if (!p.result && fng_now_ms() - p.sent >= 4000) p.result = -1;
                if (p.result && ((p.result > 0 ? p.pending.confirm() : p.pending.fail()) ||
                                 fng_now_ms() - p.sent >= 15000)) {
                    Console.println(p.result > 0 ? "Child ACK received" : "Child failed or timed out");
                    p.command = 0;
                }
            }
            ++it;
        }
    }
    void receive(const char *line) {
        using namespace fng_radio;
        if (!out || !line || strlen(line) >= capacity) return;
        FngText frame(line), body;
        if (fng_startsWith(frame, "+D ")) {
            char name[65], token[65], proof[65], extra;
            if (sscanf(line, "+D %64[A-Za-z0-9_.-] %64[0-9a-f] %64[0-9a-f]%c",
                       name, token, proof, &extra) == 3)
                cloud._radioBinding.confirm(name, token, proof, fng_now_ms());
            return;
        }
        bool joining = fng_startsWith(frame, "+J ");
        if (joining || fng_startsWith(frame, "H ")) {
            char name[65], challenge[25], extra;
            if (sscanf(line + (joining ? 3 : 2), "%64[A-Za-z0-9_.-] %24[0-9a-f]%c", name, challenge, &extra) != 2 ||
                strlen(challenge) != 24) return;
            FngText gateway, key;
            int64_t revision;
            if (!cloud.radioCredential(name, gateway, revision, key)) {
                if (joining && !isBound(name)) {
                    cloud._radioBinding.invite(name, challenge, fng_now_ms());
                } else cloud.noteNearbyChild(name);
                return;
            }
            Peer &p = peers[FngText(name)];
            if (p.routeKey != key.c_str()) {
                if (p.command) p.pending.fail();
                p = Peer();
            }
            p.routeKey = key.c_str();
            const uint32_t now = fng_now_ms();
            if (p.issued && now - p.issued < 1000UL) return;
            for (auto c = p.candidates.begin(); c != p.candidates.end();)
                c = now - c->issued >= 10000UL ? p.candidates.erase(c) : c + 1;
            char version[24];
            snprintf(version, sizeof(version), "%lld", (long long)revision);
            FngText offer = FngText("P ") + name + " " + challenge + " " + gateway.c_str() +
                           " " + version + " " + nonce();
            if (!send(out, p.routeKey, offer)) return;
            p.issued = now;
            while (p.candidates.size() >= 4) p.candidates.erase(p.candidates.begin());
            Session candidate = Session();
            candidate.key = mac(p.routeKey, "session|" + offer);
            p.candidates.push_back({candidate, now});
            return;
        }
        int split = fng_indexOf(frame, ' ');
        if (split < 1 || split > 64) return;
        FngText id = fng_substring(frame, 0, split);
        auto it = peers.find(id);
        if (it == peers.end() || !valid(it->first, it->second)) return;
        Peer &p = it->second;
        for (auto c = p.candidates.begin(); c != p.candidates.end(); ++c) {
            if (fng_now_ms() - c->issued >= 10000UL) continue;
            if (!c->session.receive(frame, id, "R", body) || body != "R") continue;
            if (p.command) p.pending.fail();
            p.command = 0;
            p.active = c->session;
            p.candidates.clear();
            p.seen = fng_now_ms();
            p.active.transmit(out, id, "B");
            cloud.child(it->first).seen();
            return;
        }
        if (fng_now_ms() - p.seen >= 75000UL || !p.active.receive(frame, id, "TLAF", body)) return;
        if (fng_startsWith(body, "T ") || body == "L") {
            auto child = cloud.child(it->first);
            if (body == "L") child.seen();
            else {
                int split = fng_indexOf(body, ' ', 2);
                if (split <= 2) return;
                FngText pin = fng_substring(body, 2, split), value = fng_substring(body, split+1);
                if (!validField(pin.c_str(), true) || !validField(value.c_str(), false)) return;
                child.pushEntity(pin.c_str(), value.c_str());
            }
            p.seen = fng_now_ms();
            if (!p.command) p.active.transmit(out, id, "K");
        } else if (p.command && !p.result && fng_now_ms() - p.sent < 4000 &&
                   (body == "A " + FngText(p.command) || body == "F " + FngText(p.command))) {
            p.result = body[0] == 'A' ? 1 : -1;
        }
    }
};
