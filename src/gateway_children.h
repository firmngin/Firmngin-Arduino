#pragma once
#include <stdint.h>
#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <utility>
#include <vector>
#include "firmngin_gateway.h"

// Items waiting for the next Firmngin::loop(), across all children.
#if !defined(FNG_GATEWAY_INBOX_MAX)
#define FNG_GATEWAY_INBOX_MAX 32
#endif
// The platform accepts 10 child readings per second and 50 per 10 seconds for one
// gateway and discards the rest. A burst of 3, then one per interval, stays below it.
#if !defined(FNG_GATEWAY_READING_INTERVAL_MS)
#define FNG_GATEWAY_READING_INTERVAL_MS 215
#endif

namespace fng_gateway {

constexpr uint32_t offlineAfterDefaultMs = 180000U;
constexpr uint32_t renewMs = 60000U;  // the platform forgets an online report after 3 minutes
constexpr uint32_t retryMs = 1000U;
// Status and telemetry are handled concurrently by the platform, which rejects a
// reading that overtakes the online report it depends on.
constexpr uint32_t settleMs = 1500U;
constexpr size_t heldMax = 16;
constexpr size_t childrenMax = 512;
constexpr size_t strangersMax = 64; // ids heard on the radio but not bound to this gateway
constexpr unsigned statusesPerStep = 8;
constexpr uint32_t readingBurst = 3;

// Time since then. An event stamped just after now was read counts as age 0.
inline uint32_t age(uint32_t now, uint32_t then)
{
    const uint32_t elapsed = now - then;
    return elapsed > 0x7fffffffU ? 0U : elapsed;
}

struct Outcome {
    FngText commandId;
    FngText reading; // empty: report the commanded value
    bool confirmed = false;
};

// How Children reaches the outside. Called from drain()/step() with no lock held,
// so every one of them may push, block or read isOnline().
struct ChildLink {
    std::function<bool(const FngText &id, bool online)> status;
    std::function<bool(const FngText &id, const FngText &reading)> reading;
    std::function<void(const Outcome &outcome)> outcome;
    std::function<void(const FngText &id, bool registered)> unbound;
};

// Presence and delivery for the children of one gateway.
//
// push(), seen(), resolve(), isBound() and isOnline() may be called from any task.
// Everything else belongs to the task running Firmngin::loop(). Only that task
// changes the maps, so it reads them without the lock and takes it to change
// what those functions look at.
class Children
{
    struct Item {
        enum Kind : uint8_t { Contact, Reading, Result };
        Kind kind = Contact;
        uint32_t at = 0;
        uint32_t epoch = 0;
        FngText child;
        FngText text;
        Outcome outcome;
    };

    enum Report : uint8_t { None, Online, Offline };

    struct Child {
        bool registered = false;
        bool contacted = false;
        bool settling = false;
        bool tried = false;
        bool probed = false;
        bool unboundNoted = false;
        Report reported = None;
        uint32_t contactAt = 0;
        uint32_t reportedAt = 0;
        uint32_t onlineAt = 0;
        uint32_t triedAt = 0;
        uint32_t probedAt = 0;
        uint32_t offlineAfter = offlineAfterDefaultMs;
        std::vector<FngText> held; // not a deque: that takes 500 bytes even when empty
        std::function<bool()> probe;

        void forgetReport()
        {
            reported = None;
            settling = tried = probed = false;
            held.clear();
        }
    };

    typedef std::map<FngText, Child> ChildMap;
    typedef std::map<FngText, GatewayRoute> RouteMap;

    mutable std::mutex _mutex;
    std::vector<Item> _inbox;
    std::atomic<bool> _hasInput{false};
    uint32_t _epoch = 0;
    ChildMap _children;
    RouteMap _routes;
    FngText _statusCursor;
    FngText _readingCursor;
    FngText _probeCursor;
    uint32_t _tokens = readingBurst;
    uint32_t _tokenAt = 0;

    bool _bound(const FngText &id) const { return _routes.count(id) != 0; }

    // Lock held. Coalesces: one radio burst is one contact.
    bool _contact(const FngText &id, uint32_t now)
    {
        for (Item &item : _inbox)
            if (item.kind != Item::Result && item.child == id) {
                item.at = now;
                return true;
            }
        if (_inbox.size() >= FNG_GATEWAY_INBOX_MAX) return false;
        Item item;
        item.at = now;
        item.child = id;
        _inbox.push_back(std::move(item));
        _hasInput = true;
        return true;
    }

    Child *_child(const FngText &id)
    {
        const auto found = _children.find(id);
        if (found != _children.end()) return &found->second;
        if (_children.size() >= childrenMax) return nullptr;
        if (!_bound(id)) {
            size_t strangers = 0;
            for (const auto &entry : _children)
                if (!entry.second.registered && !_bound(entry.first)) ++strangers;
            if (strangers >= strangersMax) return nullptr;
        }
        std::lock_guard<std::mutex> lock(_mutex);
        return &_children[id];
    }

    // Visits every child once, resuming after the one that spent the last budget.
    template <class Visit>
    void _rotate(FngText &cursor, Visit visit)
    {
        auto it = _children.upper_bound(cursor);
        for (size_t left = _children.size(); left > 0; --left, ++it) {
            if (it == _children.end()) it = _children.begin();
            if (!visit(it->first, it->second)) {
                cursor = it->first;
                return;
            }
        }
    }

    void _report(const FngText &id, Child &child, bool online, uint32_t now, const ChildLink &link)
    {
        child.tried = true;
        child.triedAt = now;
        const bool sent = link.status(id, online);
        std::lock_guard<std::mutex> lock(_mutex);
        if (!sent) {
            // The platform may no longer hold this child online: announce it again
            // and let the report settle before readings resume.
            if (online) child.reported = None;
            return;
        }
        child.tried = false;
        if (online && child.reported != Online) {
            child.settling = true;
            child.onlineAt = now;
        }
        child.reported = online ? Online : Offline;
        child.reportedAt = now;
    }

    void _refill(uint32_t now)
    {
        while (_tokens < readingBurst && age(now, _tokenAt) >= FNG_GATEWAY_READING_INTERVAL_MS) {
            ++_tokens;
            _tokenAt += FNG_GATEWAY_READING_INTERVAL_MS;
        }
        if (_tokens == readingBurst) _tokenAt = now;
    }

public:
    // --- Any task ---

    // False when the reading will not be sent. The contact counts either way.
    bool push(const FngText &id, FngText reading, bool synced, uint32_t now)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (!synced || reading.length() == 0 || _inbox.size() >= FNG_GATEWAY_INBOX_MAX) {
            _contact(id, now);
            return false;
        }
        Item item;
        item.kind = Item::Reading;
        item.at = now;
        item.epoch = _epoch;
        item.child = id;
        item.text = std::move(reading);
        _inbox.push_back(std::move(item));
        _hasInput = true;
        return true;
    }

    bool seen(const FngText &id, uint32_t now)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return _contact(id, now);
    }

    bool resolve(const FngText &id, Outcome outcome, uint32_t now)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_inbox.size() >= FNG_GATEWAY_INBOX_MAX) return false;
        Item item;
        item.kind = Item::Result;
        item.at = now;
        item.child = id;
        item.outcome = std::move(outcome);
        _inbox.push_back(std::move(item));
        _hasInput = true;
        return true;
    }

    bool isBound(const FngText &id) const
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return _bound(id);
    }

    bool isOnline(const FngText &id) const
    {
        std::lock_guard<std::mutex> lock(_mutex);
        const auto found = _children.find(id);
        return found != _children.end() && _bound(id) && found->second.reported == Online;
    }

    bool hasInput() const { return _hasInput; }

    // --- Setup. Lock-free, so a global ChildNode is safe before the scheduler runs ---

    void add(const FngText &id) { _children[id].registered = true; }
    void setProbe(const FngText &id, std::function<bool()> probe)
    {
        Child &child = _children[id];
        child.registered = true;
        child.probe = std::move(probe);
    }
    void setOfflineAfter(const FngText &id, uint32_t ms)
    {
        Child &child = _children[id];
        child.registered = true;
        child.offlineAfter = ms < 1000U ? 1000U : ms > 0x7fffffffU ? 0x7fffffffU : ms;
    }

    // --- Loop task ---

    const RouteMap &routes() const { return _routes; }

    // A new connection: nothing reported or read before it may be used again.
    void reset()
    {
        std::lock_guard<std::mutex> lock(_mutex);
        ++_epoch;
        _routes.clear();
        for (auto &entry : _children) entry.second.forgetReport();
    }

    void setRoutes(RouteMap next, bool sameSession)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        for (auto &entry : _children) {
            const auto now = next.find(entry.first);
            const auto before = _routes.find(entry.first);
            if (!sameSession || now == next.end() || before == _routes.end() ||
                now->second.routeVersion != before->second.routeVersion || now->second.deviceId != before->second.deviceId)
                entry.second.forgetReport();
        }
        _routes = std::move(next);
    }

    // Queues a reading until its child is online. Beyond the limit the oldest goes.
    void hold(const FngText &id, const FngText &reading)
    {
        if (!_bound(id)) return;
        Child *child = _child(id);
        if (!child) return;
        if (child->held.size() >= heldMax) child->held.erase(child->held.begin());
        child->held.push_back(reading);
    }

    void touch(const FngText &id, uint32_t at)
    {
        Child *child = _child(id);
        if (!child) return;
        child->contacted = true;
        child->contactAt = at;
    }

    // Applies everything other tasks handed over since the last pass.
    void drain(const ChildLink &link)
    {
        if (!_hasInput) return;
        std::vector<Item> items;
        uint32_t epoch;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            items.swap(_inbox);
            _hasInput = false;
            epoch = _epoch;
        }
        for (Item &item : items) {
            if (item.kind != Item::Result || item.outcome.confirmed) touch(item.child, item.at);
            if (item.kind == Item::Result) link.outcome(item.outcome);
            else if (item.kind == Item::Reading && item.epoch == epoch) hold(item.child, item.text);
        }
    }

    // Presence, renewals, probes and readings. synced: routes of this connection are
    // known and the link is up.
    void step(uint32_t now, bool synced, const ChildLink &link)
    {
        for (auto it = _children.begin(); it != _children.end();) {
            Child &child = it->second;
            // Cleared, not just compared, so a wrapped clock cannot revive it.
            if (child.contacted && age(now, child.contactAt) >= child.offlineAfter) child.contacted = false;
            const bool bound = _bound(it->first);
            if (bound) child.unboundNoted = false;
            else if (synced && !child.unboundNoted) {
                child.unboundNoted = true;
                link.unbound(it->first, child.registered);
            }
            if (!child.registered && !child.contacted && !bound) {
                std::lock_guard<std::mutex> lock(_mutex);
                it = _children.erase(it);
            } else ++it;
        }
        if (!synced) return;

        unsigned statuses = 0;
        _rotate(_statusCursor, [&](const FngText &id, Child &child) {
            if (!_bound(id) || (child.tried && age(now, child.triedAt) < retryMs)) return true;
            const bool due = child.contacted
                                 ? child.reported != Online || age(now, child.reportedAt) >= renewMs
                                 : child.reported == Online;
            if (!due) return true;
            _report(id, child, child.contacted, now, link);
            return ++statuses < statusesPerStep;
        });

        _refill(now);
        // One reading per child and turn, so a chatty child cannot starve the others.
        for (bool sent = true; sent && _tokens > 0;) {
            sent = false;
            _rotate(_readingCursor, [&](const FngText &id, Child &child) {
                if (child.settling && age(now, child.onlineAt) >= settleMs) child.settling = false;
                if (child.held.empty() || child.reported != Online || child.settling) return true;
                const FngText reading = std::move(child.held.front());
                child.held.erase(child.held.begin());
                --_tokens;
                sent = true;
                link.reading(id, reading); // realtime only: a failed send is not repeated
                return _tokens > 0;
            });
        }

        _rotate(_probeCursor, [&](const FngText &id, Child &child) {
            if (!child.probe || !_bound(id) || (child.probed && age(now, child.probedAt) < renewMs)) return true;
            child.probed = true;
            child.probedAt = now;
            const std::function<bool()> probe = child.probe;
            child.contacted = probe();
            child.contactAt = now;
            return false;
        });
    }
};

}
