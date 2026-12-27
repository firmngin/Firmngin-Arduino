#pragma once
#include "fng_compat.h"

namespace fng_radio {
inline bool hexDigest(const FngText &s) {
    return s.length() == 64 && strspn(s.c_str(), "0123456789abcdef") == 64;
}

// Poll on the application loop. Ignore a button held at startup and require
// a fresh one-second press each time, even after the pairing window expires.
class PairButton {
    uint32_t downAt = 0;
    bool armed = false, down = false;
public:
    bool pressed(bool held, uint32_t now) {
        if (!held) { armed = true; down = false; return false; }
        if (!armed) return false;
        if (!down) { down = true; downAt = now; }
        if (now - downAt < 1000UL) return false;
        armed = false;
        return true;
    }
};

// Opening a window never replaces a route. Only a server-confirmed snapshot can do that.
class PairWindow {
    uint32_t started = 0;
    bool enabled = false;
public:
    void open(uint32_t now) { started = now; enabled = true; }
    void close() { enabled = false; }
    bool active(uint32_t now) {
        if (now - started >= 60000UL) close();
        return enabled;
    }
    FngText answer(const FngText &frame, const FngText &id, const FngText &hello, uint32_t now) {
        if (!active(now) || hello.length() != 24) return "";
        FngText prefix = FngText("+Q ") + id + " " + hello + " ";
        if (prefix.length() != id.length() + 29 || !fng_startsWith(frame, prefix.c_str())) return "";
        FngText token = fng_substring(frame, (int)prefix.length());
        return hexDigest(token) ? token : FngText();
    }
};

class GatewayBinding {
    PairWindow window;
    FngText id, hello, token, proof, target;
    uint32_t selected = 0, sent = 0;
    bool requested = false, committedCandidate = false;
    uint32_t proofAt = 0;
public:
    void close() {
        window.close();
        id = hello = token = proof = target = "";
        requested = committedCandidate = false;
    }
    void open(uint32_t now) { close(); window.open(now); }
    bool active(uint32_t now) { return window.active(now); }
    bool pin(const FngText &name, uint32_t now) {
        if (!window.active(now) || proof.length() || !name.length() || name.length() > 64 ||
            strchr("_.-", name[0]) ||
            strspn(name.c_str(), "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-") != name.length() ||
            (id.length() && name != id)) return false;
        target = name;
        return true;
    }
    bool pending(uint32_t now) {
        if (!window.active(now)) {
            if (id.length()) close();
            return false;
        }
        // Never switch to another child after submitting a proof. A lost
        // acknowledgement can still mean the first route was committed.
        if (proof.length() && now - proofAt >= 10000UL) {
            token = proof = "";
            requested = false;
            selected = now;
        }
        if (id.length() && !proof.length() && now - selected >= 25000UL) {
            if (!committedCandidate) id = hello = "";
            token = "";
            selected = now;
            requested = false;
        }
        return id.length() != 0;
    }
    const FngText &child() const { return id; }
    bool invite(const FngText &name, const FngText &nonce, uint32_t now) {
        pending(now);
        if (!window.active(now) || proof.length() || !name.length() || name.length() > 64 ||
            strchr("_.-", name[0]) ||
            strspn(name.c_str(), "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-") != name.length() ||
            nonce.length() != 24 || (target.length() && name != target) ||
            (id.length() && name != id)) return false;
        if (!id.length()) { selected = now; id = name; }
        hello = nonce;
        return true;
    }
    bool offer(const FngText &name, const FngText &value, uint32_t now) {
        if (!pending(now) || name != id || !hexDigest(value) || proof.length()) return false;
        token = value;
        return true;
    }
    FngText question(uint32_t now) {
        if (!pending(now) || !token.length() || proof.length()) return "";
        return FngText("+Q ") + id + " " + hello + " " + token;
    }
    bool confirm(const FngText &name, const FngText &value, const FngText &signature, uint32_t now) {
        if (!pending(now) || name != id || !hexDigest(value) || token != value ||
            !hexDigest(signature) || proof.length()) return false;
        proof = signature;
        committedCandidate = true;
        proofAt = now;
        requested = false;
        return true;
    }
    bool due(uint32_t now) {
        return pending(now) && (!token.length() || proof.length()) &&
               (!requested || now - sent >= 5000UL);
    }
    void append(FngText &wire, const FngText &session, uint32_t now) {
        if (!due(now) || !session.length() ||
            strspn(session.c_str(), "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.:-") != session.length()) return;
        wire += ",\"gateway_session\":\"";
        wire += session;
        wire += "\",\"pair_id\":\"";
        wire += id;
        wire += "\"";
        if (proof.length()) {
            wire += ",\"pair_challenge\":\"";
            wire += token;
            wire += "\",\"pair_proof\":\"";
            wire += proof;
            wire += "\"";
        }
        sent = now;
        requested = true;
    }
};
}
