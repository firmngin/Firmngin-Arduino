#pragma once
#include "firmngin_radio.h"
#include <firmngin.h>
#include <functional>

class FirmnginNode {
    FngText id, secret, challenge, gateway;
    fng_radio::Sender out = nullptr;
    fng_radio::Session session;
    fng_radio::PairWindow pairing;
    uint32_t lastHello = 0, seen = 0, period = 5000;
    bool paired = false;
    std::map<FngText, std::function<bool(EntityCommand &)>> handlers;
    uint32_t lastSent = 0;
    std::function<void()> joined, left, answered;
    bool answeredOnce = false;
    FngPrefs prefs;
    bool ready = false;
    uint64_t revision = 0;
    uint64_t boot = 0;
    uint32_t attempt = 0;

    void resetLink() {
        session = fng_radio::Session();
        challenge = "";
        answeredOnce = false;
        bool was = paired;
        paired = false;
        if (was && left) left();
    }

public:
    FirmnginNode(const char *deviceId, const char *deviceKey) : id(deviceId), secret(deviceKey) {}
    void onPaired(std::function<void()> fn) { joined = fn; }
    void onUnpaired(std::function<void()> fn) { left = fn; }
    void onPairingAnswer(std::function<void()> fn) { answered = fn; }
    void onEntity(const Entity &entity, std::function<bool(EntityCommand &)> fn) {
        handlers[entity.key()] = fn;
    }
    bool isPaired() const { return paired; }
    bool pairingActive() {
        if (paired) return false;
        return pairing.active(fng_now_ms());
    }
    bool openPairing() {
        if (!ready || paired) return false;
        pairing.open(fng_now_ms());
        answeredOnce = false;
        lastHello = fng_now_ms() - period;
        return true;
    }
    bool begin(fng_radio::Sender sendFrame, uint32_t interval = 5000) {
        if (!sendFrame || !secret.length() || !id.length() || id.length() > 64 ||
            !prefs.begin("fng-pair", false)) return false;
        // LoRa/UART boards may have WiFi and BLE off. Mix a persistent boot
        // counter into the challenge, even when the RF entropy source is idle.
        boot = prefs.getULong64("boot", 0) + 1;
        if (!boot || !prefs.putULong64("boot", boot)) return false;
        out = sendFrame;
        period = interval;
        lastHello = fng_now_ms() - period;
        ready = true;
        return true;
    }
    void loop() {
        if (!ready) return;
        if (paired && fng_now_ms() - seen >= 75000UL) resetLink();
        if (paired && fng_now_ms() - lastSent >= 35000UL) {
            lastSent = fng_now_ms();
            session.transmit(out, id, "L");
        }
        if (!paired && fng_now_ms() - lastHello >= period) {
            lastHello = fng_now_ms();
            char prefix[64];
            snprintf(prefix, sizeof(prefix), "hello|%llu|%lu|", (unsigned long long)boot, (unsigned long)++attempt);
            challenge = fng_substring(fng_radio::mac(secret, FngText(prefix) + fng_radio::nonce()), 0, 24);
            const char *kind = pairing.active(lastHello) ? "+J " : "H ";
            if (challenge.length() == 24) out((FngText(kind) + id + " " + challenge).c_str());
        }
    }
    bool pushEntity(const Entity &entity, const FngValue &value) {
        if (!paired || value.isNull() || value.overflowed() || !*value.c_str() ||
            !fng_radio::validField(entity.key().c_str(), true) ||
            !fng_radio::validField(value.c_str(), false)) return false;
        if (!session.transmit(out, id, FngText("T ") + entity.key().c_str() + " " + value.c_str())) return false;
        lastSent = fng_now_ms();
        return true;
    }
    void receive(const char *line) {
        using namespace fng_radio;
        if (!ready || !line || strlen(line) >= capacity) return;
        FngText frame(line), body;
        if (!paired && fng_startsWith(frame, "+Q ")) {
            FngText token = pairing.answer(frame, id, challenge, fng_now_ms());
            if (!token.length()) return;
            FngText proof = mac(secret, FngText("firmngin-bind-v1|") + id + "|" + token);
            if (proof.length() == 64 && out((FngText("+D ") + id + " " + token + " " + proof).c_str()) && !answeredOnce) {
                answeredOnce = true;
                if (answered) answered();
            }
            return;
        }
        if (!paired && challenge.length() == 24 &&
            fng_startsWith(frame, (FngText("P ") + id + " " + challenge + " ").c_str())) {
            char uuid[37], rev[17], randomPart[25], tag[33], extra;
            int start = 4 + id.length() + challenge.length();
            if (sscanf(frame.c_str()+start, "%36[0-9a-f-] %16[0-9] %24[0-9a-f] %32[0-9a-f]%c",
                       uuid, rev, randomPart, tag, &extra) != 4 || strlen(uuid) != 36 || strlen(randomPart) != 24) return;
            FngText context = FngText("firmngin-pair-v1|") + uuid + "|" + rev;
            FngText key = mac(secret, context);
            if (key.length() != 64 || !verify(key, frame, body)) return;
            uint64_t v = strtoull(rev, nullptr, 10);
            // Persist only an authenticated binding, never the session key or counters.
            if (!v) return;
            if (prefs.getString("id") == id) {
                uint64_t last = prefs.getULong64("rev", 0);
                FngText bound = prefs.getString("gateway");
                if (v < last || (v == last && bound.length() && bound != uuid)) return;
            }
            gateway = uuid;
            revision = v;
            session = Session();
            session.key = mac(key, "session|" + body);
            session.transmit(out, id, "R");
            return;
        }
        if (!session.receive(frame, id, "BKCU", body)) return;
        if (!paired) {
            if (body != "B") return;
            if (prefs.getString("id") != id) {
                if (!prefs.putULong64("rev", 0) || !prefs.putString("id", id.c_str())) return;
            }
            if (prefs.getString("gateway") != gateway && !prefs.putString("gateway", gateway.c_str())) return;
            if (prefs.getULong64("rev", 0) != revision && !prefs.putULong64("rev", revision)) return;
            pairing.close();
            paired = true;
            lastSent = fng_now_ms();
            seen = fng_now_ms();
            if (joined) joined();
        } else if (body == "U") {
            resetLink();
        } else if (body == "K") {
            seen = fng_now_ms();
        } else if (fng_startsWith(body, "C ")) {
            int split = fng_indexOf(body, ' ', 2);
            if (split <= 2) return;
            FngText pin = fng_substring(body, 2, split);
            EntityCommand command(pin, fng_substring(body, split+1));
            auto handler = handlers.find(pin);
            bool applied = handler != handlers.end() && handler->second && handler->second(command);
            session.transmit(out, id, FngText(applied ? "A " : "F ") + FngText(session.rx));
        }
    }
};
