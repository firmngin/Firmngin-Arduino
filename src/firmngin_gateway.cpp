#include "firmngin.h"
#include <algorithm>
#include <stdio.h>
#include <time.h>
#if defined(ESP_PLATFORM)
#include <cJSON.h>
#include <esp_random.h>
#endif

bool Firmngin::_gatewayChildReady(const FngText &id) const
{
    const auto found = _gatewayOnline.find(id);
    return found != _gatewayOnline.end() && fng_gateway::fresh(found->second, fng_now_ms());
}

void Firmngin::noteNearbyChild(const char *id)
{
    if (!_radioPairing || !id || !*id || strlen(id) > 64 || _nearbyChildren.size() >= 8) return;
    const char *valid = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    if (!strchr(valid, *id)) return;
    for (const char *p = id; *p; ++p)
        if (!strchr(valid, *p) && !strchr("_.-", *p)) return;
    _nearbyChildren.insert(FngText(id));
}

const Firmngin::RadioCredential *Firmngin::_findRadioCredential(const FngText &id) const
{
    if (!_gatewaySynced || !_radioPairing || fng_now_ms() - _radioSnapshotMs > 45000UL)
        return nullptr;
    const auto it = _radioCredentials.find(id);
    return it == _radioCredentials.end() ? nullptr : &it->second;
}

bool Firmngin::radioCredential(const char *id, FngText &gateway, int64_t &revision, FngText &key) const
{
    if (!id) return false;
    const RadioCredential *credential = _findRadioCredential(FngText(id));
    if (credential == nullptr) return false;
    gateway = credential->gateway;
    revision = credential->version;
    key = credential->key;
    return true;
}

void Firmngin::enableGateway(bool enabled)
{
    _gatewayEnabled = enabled;
    if (!enabled) _radioBinding.close();
    _gatewayOptOut = !enabled;
    _gatewaySynced = false;
    _gatewaySession = "";
    _gatewayRouteRequest = "";
    _gatewayChildren.reset();
    _gatewayOnline.clear();
    _gatewayPending.clear();
#if defined(ESP_PLATFORM)
    if (enabled && _mqttIsConnected()) {
        char topic[FNG_TOPIC_MAX];
        if (fng_topic(topic, sizeof(topic), "d", _deviceId, "gw/routes"))
            esp_mqtt_client_subscribe(_mqtt, topic, fng_gateway::qos);
        if (fng_topic(topic, sizeof(topic), "d", _deviceId, "gw/command"))
            esp_mqtt_client_subscribe(_mqtt, topic, fng_gateway::qos);
        syncGatewayRoutes();
    }
#endif
}

// Child nodes need no enableGateway() call, unless the app switched it off itself.
void Firmngin::_gatewayAutoEnable()
{
    if (_gatewayEnabled || _gatewayOptOut) return;
    if (_mqttIsConnected()) enableGateway(true);
    else _gatewayEnabled = true;
}

ChildNode Firmngin::child(const FngText &localDeviceId) { return ChildNode(this, localDeviceId); }

ChildNode::ChildNode(Firmngin &gateway, const FngText &localDeviceId) : _gateway(&gateway), _id(localDeviceId)
{
    _gateway->_gatewayChildren.add(_id);
    _gateway->_gatewayAutoEnable();
}

bool ChildNode::pushEntity(const FngKey &key, const FngValue &value)
{
    if (key.isNull() || value.isNull()) {
        seen();
        return false;
    }
    return _gateway->_gatewayPush(_id, fng_gateway::encodeReading(key.c_str(), value.c_str()));
}
bool ChildNode::pushEntity(const FngKey &key, double value, int decimals) { return pushEntity(key, FngValue(value, decimals)); }
BatchState ChildNode::pushBatchEntities() { return BatchState(_gateway, _id); }
bool ChildNode::seen() { return _gateway->_gatewayChildren.seen(_id, fng_now_ms()); }
bool ChildNode::isBound() const { return _gateway->_gatewaySynced && _gateway->_gatewayChildren.isBound(_id); }
bool ChildNode::isOnline() const { return _gateway->_gatewaySynced && _gateway->_gatewayChildren.isOnline(_id); }

ChildNode &ChildNode::onProbe(std::function<bool()> probe)
{
    _gateway->_gatewayChildren.setProbe(_id, std::move(probe));
    _gateway->_gatewayAutoEnable();
    return *this;
}
ChildNode &ChildNode::setOfflineAfter(uint32_t ms)
{
    _gateway->_gatewayChildren.setOfflineAfter(_id, ms);
    _gateway->_gatewayAutoEnable();
    return *this;
}
void ChildNode::_handle(const char *key, ChildCommandHandler handler)
{
    if (!key) return;
    _gateway->_gatewayChildren.add(_id);
    _gateway->_gatewayHandlers[_id][FngText(key)] = std::move(handler);
    _gateway->_gatewayAutoEnable();
}

bool ChildCommand::confirm() const { return _resolve(true, FngText()); }
bool ChildCommand::confirm(const FngValue &value) const
{
    return _resolve(true, value.isNull() ? FngText() : fng_gateway::encodeReading(key().c_str(), value.c_str()));
}
bool ChildCommand::fail() const { return _resolve(false, FngText()); }
bool ChildCommand::_resolve(bool confirmed, FngText reading) const
{
    if (!_gateway || _id.length() == 0) return false;
    fng_gateway::Outcome outcome;
    outcome.commandId = _id;
    outcome.reading = std::move(reading);
    outcome.confirmed = confirmed;
    return _gateway->_gatewayChildren.resolve(_child, std::move(outcome), fng_now_ms());
}

bool Firmngin::_gatewayPush(const FngText &id, FngText reading)
{
    return _gatewayChildren.push(id, std::move(reading), _gatewayEnabled && _gatewaySynced, fng_now_ms());
}

void Firmngin::onGatewayRoutes(GatewayRoutesCallback callback) { _gatewayRoutesCallback = callback; }
void Firmngin::onChildCommand(GatewayCommandCallback callback) { _gatewayCommandCallback = callback; }

bool Firmngin::syncGatewayRoutes()
{
    if (!_gatewayEnabled || !_mqttIsConnected()) return false;
    if (_radioPairing && _gatewayRouteRequest.length() &&
        fng_now_ms() - _gatewayLastRequestMs < 5000UL) return false;
    // Keep the current snapshot until the authoritative replacement arrives.
    // Initial connection/reconnect readiness is reset by _gatewayConnected().
    _gatewayLastRequestMs = fng_now_ms();
    return _gatewayPublish("routes/request", "{\"v\":1}");
}

void Firmngin::_gatewayConnected()
{
    if (!_gatewayEnabled) return;
    _gatewaySynced = false;
    _gatewaySession = "";
    _gatewayRouteRequest = "";
    _gatewayChildren.reset();
    _gatewayOnline.clear();
    _gatewayPending.clear();
    syncGatewayRoutes();
}

#if defined(ESP_PLATFORM)
namespace {
struct JsonOwner {
    cJSON *p;
    explicit JsonOwner(cJSON *value) : p(value) {}
    ~JsonOwner() { cJSON_Delete(p); }
    JsonOwner(const JsonOwner &) = delete;
    JsonOwner &operator=(const JsonOwner &) = delete;
};
FngText text(cJSON *object, const char *key)
{
    cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsString(item) && item->valuestring ? FngText(item->valuestring) : FngText("");
}
int64_t version(cJSON *object)
{
    cJSON *item = cJSON_GetObjectItemCaseSensitive(object, "route_version");
    if (!cJSON_IsNumber(item) || item->valuedouble < 1 || item->valuedouble > 9007199254740991.0) return 0;
    int64_t result = static_cast<int64_t>(item->valuedouble);
    return static_cast<double>(result) == item->valuedouble ? result : 0;
}
FngText encode(cJSON *object)
{
    char *raw = cJSON_PrintUnformatted(object);
    if (!raw) return "";
    FngText result(raw);
    cJSON_free(raw);
    return result;
}
// Commands carry JSON. Handlers get text, spelled like every other entity value.
FngText commandValue(const GatewayChildCommand &command)
{
    JsonOwner value(cJSON_Parse(command.valueJson.c_str()));
    if (cJSON_IsString(value.p)) return FngText(value.p->valuestring);
    if (cJSON_IsBool(value.p)) return cJSON_IsTrue(value.p) ? "1" : "0";
    return command.valueJson;
}
FngText utcNow()
{
    time_t now = time(nullptr);
    if (now < 1700000000) return "";
    struct tm value = {};
    gmtime_r(&now, &value);
    char buffer[32];
    strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &value);
    return FngText(buffer);
}
int64_t parseUTC(const FngText &input)
{
    // Commands use RFC3339 UTC. Fractional seconds are accepted, timezone offsets
    // are deliberately rejected rather than interpreted in the firmware timezone.
    int y, m, d, hour, minute, second, end = 0;
    if (sscanf(input.c_str(), "%d-%d-%dT%d:%d:%d%n", &y, &m, &d, &hour, &minute, &second, &end) != 6) return 0;
    const char *tail = input.c_str() + end;
    if (*tail == '.') { ++tail; if (*tail < '0' || *tail > '9') return 0; while (*tail >= '0' && *tail <= '9') ++tail; }
    if (tail[0] != 'Z' || tail[1] != 0 || y < 2020 || m < 1 || m > 12 || d < 1 || d > 31 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) return 0;
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned year = static_cast<unsigned>(y - era * 400);
    const unsigned day = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int64_t days = static_cast<int64_t>(era) * 146097 + year * 365 + year / 4 - year / 100 + day - 719468;
    return days * 86400 + hour * 3600 + minute * 60 + second;
}
}

FngText Firmngin::_gatewayEnvelope(const char *localDeviceId)
{
    auto route = _gatewayChildren.routes().find(FngText(localDeviceId ? localDeviceId : ""));
    if (!_gatewayEnabled || !_gatewaySynced || _gatewaySession.length() == 0 || !_mqttIsConnected() || route == _gatewayChildren.routes().end()) return "";
    FngText observed = utcNow();
    if (observed.length() == 0) return "";
    JsonOwner object(cJSON_CreateObject());
    if (!object.p) return "";
    char id[80];
    snprintf(id, sizeof(id), "%08lx-%08lx-%08lx", static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(++_gatewaySequence));
    cJSON_AddNumberToObject(object.p, "v", 1);
    cJSON_AddStringToObject(object.p, "message_id", id);
    cJSON_AddStringToObject(object.p, "local_device_id", route->second.localDeviceId.c_str());
    cJSON_AddNumberToObject(object.p, "route_version", static_cast<double>(route->second.routeVersion));
    cJSON_AddStringToObject(object.p, "gateway_session", _gatewaySession.c_str());
    cJSON_AddStringToObject(object.p, "observed_at", observed.c_str());
    return encode(object.p);
}

bool Firmngin::publishChild(const char *localDeviceId, const char *entitiesJson, const char *sensorAt)
{
    if (!entitiesJson) return false;
    FngText envelope = _gatewayEnvelope(localDeviceId);
    if (envelope.length() == 0 || !_gatewayChildReady(FngText(localDeviceId))) return false;
    JsonOwner object(cJSON_Parse(envelope.c_str()));
    JsonOwner entities(cJSON_Parse(entitiesJson));
    if (!object.p || !cJSON_IsObject(entities.p) || cJSON_GetArraySize(entities.p) == 0) return false;
    cJSON_AddItemToObject(object.p, "entities", entities.p);
    entities.p = nullptr;
    if (sensorAt && sensorAt[0]) cJSON_AddStringToObject(object.p, "sensor_at", sensorAt);
    return _gatewayPublish("telemetry", encode(object.p));
}

bool Firmngin::reportChildStatus(const char *localDeviceId, bool online)
{
    if (!localDeviceId || !*localDeviceId) return false;
    _gatewayOnline.erase(FngText(localDeviceId));
    FngText envelope = _gatewayEnvelope(localDeviceId);
    if (envelope.length() == 0) return false;
    JsonOwner object(cJSON_Parse(envelope.c_str()));
    if (!object.p) return false;
    cJSON_AddStringToObject(object.p, "status", online ? "online" : "offline");
    bool sent = _gatewayPublish("status", encode(object.p));
    if (sent && online) _gatewayOnline[FngText(localDeviceId)] = fng_now_ms();
    return sent;
}

bool Firmngin::_gatewayAck(const GatewayChildCommand &command, const char *result)
{
    FngText envelope = _gatewayEnvelope(command.localDeviceId.c_str());
    if (envelope.length() == 0) return false;
    JsonOwner object(cJSON_Parse(envelope.c_str()));
    if (!object.p) return false;
    cJSON_AddStringToObject(object.p, "command_id", command.commandId.c_str());
    cJSON_AddStringToObject(object.p, "result", result);
    return _gatewayPublish("ack", encode(object.p));
}

bool Firmngin::reportChildCommandResult(const char *commandId, const char *result)
{
    if (!commandId || !result) return false;
    if (strcmp(result, "sensor_confirmed") && strcmp(result, "failed") && strcmp(result, "expired") && strcmp(result, "unconfirmed")) return false;
    auto found = _gatewayPending.find(FngText(commandId));
    if (found == _gatewayPending.end()) return false;
    const GatewayChildCommand command = found->second;
    // A late confirmation cannot revive an expired command.
    if (time(nullptr) >= command.expiresAt) result = "unconfirmed";
    bool sent = _gatewayAck(command, result);
    _gatewayPending.erase(found);
    return sent;
}

// A batch arrives as [{"k":..,"v":..}]; the platform takes one object per message.
bool Firmngin::_gatewaySendReading(const FngText &id, const FngText &reading)
{
    JsonOwner list(cJSON_Parse(reading.c_str()));
    JsonOwner entities(cJSON_CreateObject());
    if (!entities.p) return false;
    cJSON *item = nullptr;
    cJSON_ArrayForEach(item, list.p) {
        const cJSON *key = cJSON_GetObjectItemCaseSensitive(item, "k");
        cJSON *value = cJSON_DetachItemFromObjectCaseSensitive(item, "v");
        if (!cJSON_IsString(key) || !value) {
            cJSON_Delete(value);
            continue;
        }
        cJSON_DeleteItemFromObjectCaseSensitive(entities.p, key->valuestring);
        cJSON_AddItemToObject(entities.p, key->valuestring, value);
    }
    return publishChild(id.c_str(), encode(entities.p).c_str());
}

void Firmngin::_gatewayResolve(const fng_gateway::Outcome &outcome)
{
    const auto found = _gatewayPending.find(outcome.commandId);
    if (found == _gatewayPending.end()) return; // already answered, expired, or from before a reconnect
    const GatewayChildCommand command = found->second;
    const bool expired = time(nullptr) >= command.expiresAt;
    reportChildCommandResult(command.commandId.c_str(), outcome.confirmed ? "sensor_confirmed" : "failed");
    // The platform records the confirmation but leaves the entity value alone, so the
    // applied value follows as a reading. App messages ("app/cmd") are not entities.
    if (!outcome.confirmed || expired || fng_indexOf(command.key, '/') >= 0) return;
    _gatewayChildren.hold(command.localDeviceId, outcome.reading.length()
                                                     ? outcome.reading
                                                     : fng_gateway::encodeReading(command.key.c_str(), commandValue(command).c_str()));
}

// Most specific handler first. Empty when only the raw callback, or nothing, is left.
ChildCommandHandler Firmngin::_gatewayFindHandler(const GatewayChildCommand &command) const
{
    const auto child = _gatewayHandlers.find(command.localDeviceId);
    if (child != _gatewayHandlers.end()) {
        auto handler = child->second.find(command.key);
        if (handler == child->second.end()) handler = child->second.find(FngText()); // onCommand()
        if (handler != child->second.end() && handler->second) return handler->second;
    }
    return _gatewayAnyCommand;
}

bool Firmngin::_gatewayHandle(const FngText &topic, const FngText &payload)
{
    char prefix[FNG_TOPIC_MAX];
    if (!fng_topic(prefix, sizeof(prefix), "d", _deviceId, "gw/") || !fng_startsWith(topic, prefix)) return false;
    const char *kind = topic.c_str() + strlen(prefix);
    if (!_gatewayEnabled || _mqttHelloPending || !_mqttIsConnected()) return true;
    if ((!_e2eeEnabled || _e2eeKeyLen == 0) && (_runtimeDecryptor.length() || _mqttNoTls || _insecure)) return true;
    JsonOwner root(cJSON_Parse(payload.c_str()));
    cJSON *v = root.p ? cJSON_GetObjectItemCaseSensitive(root.p, "v") : nullptr;
    if (!cJSON_IsNumber(v) || v->valuedouble != 1) return true;
    if (strcmp(kind, "routes") == 0) {
        FngText session = text(root.p, "gateway_session");
        if (session.length() == 0 || session.length() > 100) return true;
        const FngText reply = text(root.p, "request_id");
        if (!fng_gateway::acceptRoutes(_gatewaySession.c_str(), _gatewayRouteRequest.c_str(), session.c_str(), reply.c_str())) return true;
        const bool sameSession = session == _gatewaySession;
        cJSON *routes = cJSON_GetObjectItemCaseSensitive(root.p, "routes");
        if (!cJSON_IsArray(routes) || cJSON_GetArraySize(routes) > 512) return true;
        std::map<FngText, GatewayRoute> next;
        std::map<FngText, RadioCredential> credentials;
        cJSON *item = nullptr;
        cJSON_ArrayForEach(item, routes) {
            GatewayRoute route;
            route.localDeviceId = text(item, "local_device_id");
            route.deviceId = text(item, "device_id");
            route.routeVersion = version(item);
            if (route.localDeviceId.length() == 0 || route.deviceId.length() == 0 || route.routeVersion == 0 || next.count(route.localDeviceId)) return true;
            next[route.localDeviceId] = route;
            if (_radioPairing && reply.length()) {
                FngText gateway = text(item, "gateway_id"), key = text(item, "pairing_key");
                if (gateway.length() == 36 && key.length() == 64)
                    credentials[route.localDeviceId] = {gateway, key, route.routeVersion};
            }
        }
        const std::map<FngText, GatewayRoute> &current = _gatewayChildren.routes();
        // Preserve in-flight commands only while their exact device route is
        // still assigned. A periodic refresh must not discard valid sensor ACKs.
        for (auto pending = _gatewayPending.begin(); pending != _gatewayPending.end();) {
            auto route = next.find(pending->second.localDeviceId);
            auto previous = current.find(pending->second.localDeviceId);
            if (!sameSession || route == next.end() || previous == current.end() || route->second.routeVersion != pending->second.routeVersion || route->second.deviceId != previous->second.deviceId)
                pending = _gatewayPending.erase(pending);
            else ++pending;
        }
        std::map<FngText, uint32_t> online;
        for (const auto &entry : next) {
            auto previous = current.find(entry.first);
            if (sameSession && previous != current.end() && previous->second.deviceId == entry.second.deviceId && previous->second.routeVersion == entry.second.routeVersion &&
                _gatewayChildReady(entry.first))
                online[entry.first] = _gatewayOnline.at(entry.first);
        }
        _gatewayChildren.setRoutes(std::move(next), sameSession);
        if (_radioPairing) {
            if (reply.length()) {
                _radioCredentials.swap(credentials);
                if (_radioBinding.pending(fng_now_ms())) {
                    if (_radioCredentials.count(_radioBinding.child())) _radioBinding.close();
                    else if (sameSession)
                        _radioBinding.offer(text(root.p, "pair_id"), text(root.p, "pair_challenge"), fng_now_ms());
                }
                _radioSnapshotMs = fng_now_ms();
            } else {
                // A push contains no credentials. Immediately drop revoked routes
                // without disconnecting unrelated children during the refresh.
                const auto &routesNow = _gatewayChildren.routes();
                for (auto it = _radioCredentials.begin(); it != _radioCredentials.end();) {
                    auto route = routesNow.find(it->first);
                    if (!sameSession || route == routesNow.end() || route->second.routeVersion != it->second.version)
                        it = _radioCredentials.erase(it);
                    else ++it;
                }
            }
        }
        _gatewayRouteRequest = "";
        _gatewaySession = session;
        _gatewayOnline = std::move(online);
        _gatewaySynced = true;
        _gatewayLastRequestMs = fng_now_ms();
        if (_radioPairing && !reply.length()) syncGatewayRoutes();
        if (_gatewayRoutesCallback) {
            std::vector<GatewayRoute> copy;
            for (const auto &route : _gatewayChildren.routes()) copy.push_back(route.second);
            _gatewayRoutesCallback(copy); // App probes its local transport and reports each child status.
        }
        return true;
    }
    if (strcmp(kind, "command") != 0 || !_gatewaySynced) return true;
    GatewayChildCommand command;
    command.commandId = text(root.p, "command_id");
    command.localDeviceId = text(root.p, "local_device_id");
    command.routeVersion = version(root.p);
    command.expiresAt = parseUTC(text(root.p, "expires_at"));
    cJSON *body = cJSON_GetObjectItemCaseSensitive(root.p, "payload");
    command.key = text(body, "k");
    cJSON *pin = cJSON_GetObjectItemCaseSensitive(body, "k");
    if (cJSON_IsNumber(pin) && pin->valuedouble >= 0 && pin->valuedouble <= 2147483647 && static_cast<double>(pin->valueint) == pin->valuedouble) {
        char buffer[16];
        snprintf(buffer, sizeof(buffer), "%d", pin->valueint);
        command.key = buffer;
    }
    cJSON *value = cJSON_GetObjectItemCaseSensitive(body, "v");
    auto route = _gatewayChildren.routes().find(command.localDeviceId);
    if (command.commandId.length() == 0 || command.commandId.length() > 128 || command.key.length() == 0 || !value || route == _gatewayChildren.routes().end() || route->second.routeVersion != command.routeVersion || !_gatewayChildReady(command.localDeviceId)) return true;
    if (!fng_gateway::acceptCommand(_gatewaySession.c_str(), text(root.p, "gateway_session").c_str(), _gatewaySeen.count(command.commandId) != 0)) return true;
    time_t now = time(nullptr);
    if (now < 1700000000 || command.expiresAt == 0) return true;
    if (now >= command.expiresAt) { _gatewayAck(command, "expired"); return true; }
    if (_gatewayPending.size() >= 64 || _gatewaySeen.size() >= 256) { _gatewayAck(command, "failed"); return true; }
    command.valueJson = encode(value);
    if (command.valueJson.length() == 0) return true;
    _gatewaySeen[command.commandId] = command.expiresAt;
    const ChildCommandHandler handler = _gatewayFindHandler(command); // a copy: it may register others
    if (!handler && !_gatewayCommandCallback) {
        Console.printf("[FNG] Child \"%s\" got a command for \"%s\" but the sketch has no onEntity(%s, ...) for it\n",
                       command.localDeviceId.c_str(), command.key.c_str(), command.key.c_str());
        _gatewayAck(command, "failed");
        return true;
    }
    if (!_gatewayAck(command, "gateway_received")) return true;
    _gatewayPending[command.commandId] = command;
    if (!handler) {
        _gatewayCommandCallback(command); // Separate from gateway's own entity callbacks.
        return true;
    }
    ChildCommand typed(this, command, commandValue(command));
    const ChildCommandResult result = handler(typed);
    if (result == ChildCommandResult::Later) return true;
    // Queued behind anything the handler confirmed itself, so an explicit value wins.
    const bool confirmed = result == ChildCommandResult::Confirmed;
    if (!(confirmed ? typed.confirm() : typed.fail())) {
        fng_gateway::Outcome outcome;
        outcome.commandId = command.commandId;
        outcome.confirmed = confirmed;
        if (confirmed) _gatewayChildren.touch(command.localDeviceId, fng_now_ms());
        _gatewayResolve(outcome);
    }
    return true;
}

void Firmngin::_gatewayTick()
{
    if (!_gatewayEnabled && _gatewayChildren.hasInput()) _gatewayAutoEnable();
    if (!_gatewayEnabled) return;
    const bool linked = _mqttIsConnected() && !_mqttHelloPending;
    if (linked) _gatewayMaintain();

    fng_gateway::ChildLink link;
    link.status = [this](const FngText &id, bool online) {
        const bool sent = reportChildStatus(id.c_str(), online);
        if (_debug) Console.printf("[FNG_DEBUG] Child \"%s\" %s%s\n", id.c_str(), online ? "online" : "offline", sent ? "" : " (not sent, retrying)");
        return sent;
    };
    link.reading = [this](const FngText &id, const FngText &reading) {
        const bool sent = _gatewaySendReading(id, reading);
        if (!sent && _debug) Console.printf("[FNG_DEBUG] Child \"%s\" reading not sent\n", id.c_str());
        return sent;
    };
    link.outcome = [this](const fng_gateway::Outcome &outcome) { _gatewayResolve(outcome); };
    link.unbound = [this](const FngText &id, bool registered) {
        if (registered)
            Console.printf("[FNG] Child \"%s\" is not bound to this gateway. Pair both boards or check the existing route ID.\n", id.c_str());
        else if (_debug)
            Console.printf("[FNG_DEBUG] Heard \"%s\", which is not bound to this gateway\n", id.c_str());
    };
    _gatewayChildren.drain(link);
    _gatewayChildren.step(fng_now_ms(), linked && _gatewaySynced, link);
}

void Firmngin::_gatewayMaintain()
{
    time_t now = time(nullptr);
    for (auto it = _gatewaySeen.begin(); it != _gatewaySeen.end();) {
        if (now >= it->second) it = _gatewaySeen.erase(it);
        else ++it;
    }
    // A request lost during connect or before NTP sync is retried. A periodic
    // snapshot discovers new bindings and revokes local readiness for old routes.
    const unsigned long interval = _gatewaySynced ? (_radioPairing ? 15000UL : 60000UL) : 5000UL;
    if (fng_now_ms() - _gatewayLastRequestMs >= interval ||
        (_radioPairing && _gatewaySynced && _radioBinding.due(fng_now_ms()) &&
         (!_gatewayRouteRequest.length() || fng_now_ms() - _gatewayLastRequestMs >= 5000UL))) {
        for (auto it = _gatewayOnline.begin(); it != _gatewayOnline.end();) {
            if (!fng_gateway::fresh(it->second, fng_now_ms())) it = _gatewayOnline.erase(it);
            else ++it;
        }
        syncGatewayRoutes();
        return;
    }
    if (!_gatewaySynced) return;
    for (auto it = _gatewayPending.begin(); it != _gatewayPending.end();) {
        if (now >= it->second.expiresAt) {
            _gatewayAck(it->second, "unconfirmed");
            it = _gatewayPending.erase(it);
        } else ++it;
    }
}
#else
FngText Firmngin::_gatewayEnvelope(const char *) { return ""; }
bool Firmngin::publishChild(const char *, const char *, const char *) { return false; }
bool Firmngin::reportChildStatus(const char *, bool) { return false; }
bool Firmngin::reportChildCommandResult(const char *, const char *) { return false; }
bool Firmngin::_gatewayAck(const GatewayChildCommand &, const char *) { return false; }
bool Firmngin::_gatewayHandle(const FngText &, const FngText &) { return false; }
void Firmngin::_gatewayTick() {}
void Firmngin::_gatewayMaintain() {}
bool Firmngin::_gatewaySendReading(const FngText &, const FngText &) { return false; }
void Firmngin::_gatewayResolve(const fng_gateway::Outcome &) {}
ChildCommandHandler Firmngin::_gatewayFindHandler(const GatewayChildCommand &) const { return ChildCommandHandler(); }
#endif
