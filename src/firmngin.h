#if !defined(FIRMNGINKIT_H)
#define FIRMNGINKIT_H

#include "fng_compat.h"
#include "fng_value.h"
#include "fng_event.h"
#include "entity_read.h"
#include "entity_sync.h"
#include "firmngin_identity.h"
#include "firmngin_gateway.h"
#include "gateway_delivery.h"
#include "gateway_children.h"
#include "radio_binding.h"
#include "firmngin_cloudlog.h"
#include <atomic>
#if __has_include("firmngin_version.h")
#include "firmngin_version.h"
#endif

#if !defined(FIRMNGIN_VERSION)
#define FIRMNGIN_VERSION "0.0.0"
#endif
#include "json.h"
#include "ota_rollback.h"
#include "ota_progress.h"
#include "ota_status.h"
#include "firmngin_health.h"
#include "audio_stream_protocol.h"
#include "firmngin_i2s.h"
#include "md5.h"
#include "crypto.h"
#include <time.h>
#include <map>
#include <set>
#include <vector>
#include <functional>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

#if defined(ESP_PLATFORM)
#include <mbedtls/gcm.h>
#include <mbedtls/md.h>
#include <esp_http_client.h>
#include <esp_ota_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/stream_buffer.h>
#include <mqtt_client.h>
#if defined(ARDUINO)
#include <Preferences.h>
using FngPrefs = Preferences;
#else
#include "fng_nvs.h" // direct-NVS Preferences-compatible subset for pure IDF
#endif
#if defined(ARDUINO)
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
#include "esp_websocket_client_vendored.h" // vendored: core 3.x stopped bundling this IDF component
#else
#include <esp_websocket_client.h> // bundled with Arduino-ESP32 2.0.x
#endif
#else
#include <esp_websocket_client.h> // pure IDF: registry component (idf_component.yml)
#endif
#define PLATFORM_SUPPORTED true
#define PLATFORM_NAME "ESP32"
#define FIRMWARE_BUFFER_SIZE 8192
#else
#define PLATFORM_SUPPORTED false
#define PLATFORM_NAME "UNKNOWN"
#define FIRMWARE_BUFFER_SIZE 2048
#endif

// Persistent queue (LITTLEFS-backed circular buffer for offline message retry)
#define FNG_QUEUE_FILE_NAME "/firmngin_q.dat"
#define FNG_QUEUE_HEADER_SIZE 16
#define FNG_QUEUE_RECORD_SIZE 256
#define FNG_QUEUE_TOPIC_MAX 96
#define FNG_QUEUE_PAYLOAD_MAX 140
#define FNG_QUEUE_DEFAULT_CAPACITY 32
// Drain persists the head every N records: a reboot mid-drain replays at most N.
#define FNG_QUEUE_HEADER_PERSIST_EVERY 8
#define FNG_QUEUE_MIN_CAPACITY 4
#define FNG_QUEUE_MAX_CAPACITY 128
#define FNG_QUEUE_DRAIN_INTERVAL_MS 5000UL

// Second server connection, same bundled client as the platform one.
#if !defined(FIRMNGIN_MQTT_CLIENT_DEFAULT_BUFFER_SIZE)
#define FIRMNGIN_MQTT_CLIENT_DEFAULT_BUFFER_SIZE 1024
#endif

typedef std::function<void(const char *topic, const uint8_t *payload, unsigned int length)> MqttMessageHandler;

// Message Error Codes
#define FNG_ERR_NONE 0
#define FNG_ERR_QUEUE_FULL 1001
#define FNG_ERR_CONN_REFUSED 1002
#define FNG_ERR_CONN_TIMEOUT 1003
#define FNG_ERR_TLS_HANDSHAKE 1004
#define FNG_ERR_TLS_CERT_VERIFY 1005
#define FNG_ERR_TCP_CONNECT 1006
#define FNG_ERR_DNS_LOOKUP 1007
#define FNG_ERR_MESSAGE_TOO_LARGE 1008
#define FNG_ERR_BUFFER_OVERFLOW 1009
#define FNG_ERR_MUTEX_TIMEOUT 1010
#define FNG_ERR_UNKNOWN 1999

// Compatibility aliases for the old error-code names.
#define FMSG_ERR_NONE FNG_ERR_NONE
#define FMSG_ERR_QUEUE_FULL FNG_ERR_QUEUE_FULL
#define FMSG_ERR_CONN_REFUSED FNG_ERR_CONN_REFUSED
#define FMSG_ERR_CONN_TIMEOUT FNG_ERR_CONN_TIMEOUT
#define FMSG_ERR_TLS_HANDSHAKE FNG_ERR_TLS_HANDSHAKE
#define FMSG_ERR_TLS_CERT_VERIFY FNG_ERR_TLS_CERT_VERIFY
#define FMSG_ERR_TCP_CONNECT FNG_ERR_TCP_CONNECT
#define FMSG_ERR_DNS_LOOKUP FNG_ERR_DNS_LOOKUP
#define FMSG_ERR_MESSAGE_TOO_LARGE FNG_ERR_MESSAGE_TOO_LARGE
#define FMSG_ERR_BUFFER_OVERFLOW FNG_ERR_BUFFER_OVERFLOW
#define FMSG_ERR_MUTEX_TIMEOUT FNG_ERR_MUTEX_TIMEOUT
#define FMSG_ERR_UNKNOWN FNG_ERR_UNKNOWN

// Default broker: DEFAULT_MQTT_SERVER / DEFAULT_MQTT_PORT live in firmngin_identity.h.

// Check if keys.h exists for mTLS support
#if __has_include("keys.h")
#define KEYS_H_AVAILABLE 1
#if defined(ESP_PLATFORM) && !defined(ARDUINO) && !defined(PROGMEM)
// The dashboard uses Arduino-compatible declarations; IDF puts const data in flash.
#define PROGMEM
#endif
#include "keys.h"
#else
#define KEYS_H_AVAILABLE 0
#endif

#if !KEYS_H_AVAILABLE && !defined(DEVICE_ID) && !(defined(FIRMNGIN_FACTORY_SERIAL) && (FIRMNGIN_FACTORY_SERIAL != 0))
#warning "keys.h not found — download keys.h for this device from the Firmngin dashboard into your sketch folder"
#endif

#if !defined(DEVICE_ID)
#if !(defined(FIRMNGIN_FACTORY_SERIAL) && (FIRMNGIN_FACTORY_SERIAL != 0))
#warning "DEVICE_ID not defined in keys.h"
#endif
#define DEVICE_ID "YOUR_DEVICE_ID"
#endif

#if !defined(DEVICE_KEY)
#if !(defined(FIRMNGIN_FACTORY_SERIAL) && (FIRMNGIN_FACTORY_SERIAL != 0))
#warning "DEVICE_KEY not defined in keys.h"
#endif
#define DEVICE_KEY "YOUR_DEVICE_SECRET_KEY"
#endif

#if !defined(FIRMNGIN_SERVER_ADDR)
#define FIRMNGIN_SERVER_ADDR DEFAULT_MQTT_SERVER
#endif

#if !defined(FIRMNGIN_SERVER_PORT)
#define FIRMNGIN_SERVER_PORT DEFAULT_MQTT_PORT
#endif

#if !defined(FIRMNGIN_DEV_NO_TLS)
#define FIRMNGIN_DEV_NO_TLS 0
#endif

#if !defined(FIRMNGIN_NO_TLS)
#define FIRMNGIN_NO_TLS FIRMNGIN_DEV_NO_TLS
#endif

#if !defined(FIRMNGIN_FIRMWARE_VERSION)
#define FIRMNGIN_FIRMWARE_VERSION "0.0.0"
#endif

#if !defined(FIRMNGIN_FIRMWARE_TARGET_BOARD)
#define FIRMNGIN_FIRMWARE_TARGET_BOARD PLATFORM_NAME
#endif

#if !defined(FIRMNGIN_FIRMWARE_TARGET_MODEL)
#define FIRMNGIN_FIRMWARE_TARGET_MODEL ""
#endif

#if !defined(FIRMNGIN_API_BASE_URL)
#define FIRMNGIN_API_BASE_URL "https://ota.firmngin.dev/api/v1"
#endif

#if !defined(FIRMNGIN_OTA_BASE_URL)
#define FIRMNGIN_OTA_BASE_URL "https://ota.firmngin.dev/api/v1/ota"
#endif

// After keys.h so a provisioning bundle can override FIRMNGIN_OTA_KEY_ID.
#include "ota_manifest.h"

#if !defined(FIRMNGIN_AUDIO_STREAM_BASE_URL)
#define FIRMNGIN_AUDIO_STREAM_BASE_URL "https://astream.firmngin.dev"
#endif

// Topic suffixes under /c/{id}/ and /d/{id}/.
#define FNG_PATH_PAYMENT "pm"
#define FNG_PATH_DEVICE_STATUS "ds"
#define FNG_PATH_PENDING_PAYMENT "pp"
#define FNG_PATH_POSTPAID_READY "pr"
#define FNG_PATH_DISPENSE "dp"
#define FNG_PATH_METADATA_ON_PENDING "mop"
#define FNG_PATH_METADATA_POSTPAID_READY "mpp"
#define FNG_PATH_METADATA_ON_ACTIVE_SERVICE "moa"
#define FNG_PATH_METADATA_ON_EXPIRED "moe"
#define FNG_PATH_METADATA_ON_SUCCESS "mos"
#define FNG_PATH_PING "pi"
#define FNG_PATH_PONG "po"


#if !defined(FIRMNGIN_NO_LEGACY_NAMES)
// Names from before FngEvent, so existing sketches compile unchanged.
using DeviceStateType = FngEvent;
constexpr FngEvent PAYMENT = FngEvent::Payment;
constexpr FngEvent DEVICE_STATUS = FngEvent::DeviceStatus;
constexpr FngEvent PENDING_PAYMENT = FngEvent::PendingPayment;
constexpr FngEvent POSTPAID_READY = FngEvent::PostpaidReady;
constexpr FngEvent METADATA_ON_PENDING = FngEvent::MetadataOnPending;
constexpr FngEvent METADATA_POSTPAID_READY = FngEvent::MetadataPostpaidReady;
constexpr FngEvent METADATA_ON_ACTIVE_SERVICE = FngEvent::MetadataOnActiveService;
constexpr FngEvent METADATA_ON_EXPIRED = FngEvent::MetadataOnExpired;
constexpr FngEvent METADATA_ON_SUCCESS = FngEvent::MetadataOnSuccess;
constexpr FngEvent INIT = FngEvent::Init;
constexpr FngEvent DISPLAY_PIN = FngEvent::DisplayPin;
constexpr FngEvent VERIFICATION_RESULT = FngEvent::VerificationResult;
constexpr FngEvent USAGE_RESPONSE = FngEvent::UsageResponse;
constexpr FngEvent LIMIT_EXCEEDED = FngEvent::LimitExceeded;
constexpr FngEvent NEAR_LIMIT = FngEvent::NearLimit;
constexpr FngEvent VERIFICATIONS = FngEvent::Verifications;
constexpr FngEvent PAYMENTS = FngEvent::Payments;
constexpr FngEvent DISPENSES = FngEvent::Dispenses;
constexpr FngEvent USAGES = FngEvent::Usages;
constexpr FngEvent ENTITIES = FngEvent::Entities;
constexpr FngEvent ACTIVE_SESSION = FngEvent::ActiveSession;
constexpr FngEvent ON_ACTIVE_SESSION = FngEvent::ActiveSession;
#define PATH_PAYMENT FNG_PATH_PAYMENT
#define PATH_DEVICE_STATUS FNG_PATH_DEVICE_STATUS
#define PATH_PENDING_PAYMENT FNG_PATH_PENDING_PAYMENT
#define PATH_POSTPAID_READY FNG_PATH_POSTPAID_READY
#define PATH_DISPENSE FNG_PATH_DISPENSE
#define PATH_METADATA_ON_PENDING FNG_PATH_METADATA_ON_PENDING
#define PATH_METADATA_POSTPAID_READY FNG_PATH_METADATA_POSTPAID_READY
#define PATH_METADATA_ON_ACTIVE_SERVICE FNG_PATH_METADATA_ON_ACTIVE_SERVICE
#define PATH_METADATA_ON_EXPIRED FNG_PATH_METADATA_ON_EXPIRED
#define PATH_METADATA_ON_SUCCESS FNG_PATH_METADATA_ON_SUCCESS
#define PATH_PING FNG_PATH_PING
#define PATH_PONG FNG_PATH_PONG
#endif

// Minimal DeviceState class - returns raw payload only
class DeviceState
{
private:
    FngText _state;
    FngText _rawPayload;

public:
    DeviceState(const FngText &state, const FngText &rawPayload) : _state(state), _rawPayload(rawPayload) {}
    const FngText &getState() const { return _state; }
    const FngText &getPayload() const { return _rawPayload; }
};

// Typed payload for verification flow
class Verifications
{
private:
    FngText _pin;
    FngText _sessionId;
    int _ttl;
    bool _pinMet;
    bool _preconditionMet;
    bool _valid;
    FngText _rawPayload;

public:
    Verifications() : _pin(""), _sessionId(""), _ttl(0), _pinMet(false), _preconditionMet(false), _valid(false) {}
    Verifications(const FngText &jsonPayload);

    bool isValid() const { return _valid; }
    bool hasPinNumber() const { return _pin.length() > 0; }
    bool hasResult() const { return _valid && _pin.length() == 0; }
    const FngText &pin() const { return _pin; }
    const FngText &sessionId() const { return _sessionId; }
    int ttl() const { return _ttl; }
    bool pinMet() const { return _pinMet; }
    bool preconditionMet() const { return _preconditionMet; }
    const FngText &metadata() const { return _rawPayload; }
};

// Terminal QR wire abbreviations: st=status, amt=amount, od=order id (UUID),
// oc=order code, qr=raw QRIS content, exp=expiry; rid=request id (device
// request only).
// Raw QRIS content and payment lifecycle. Rendering belongs to the device UI.
class TerminalQR
{
public:
    FngText orderId;
    FngText orderCode;
    FngText status;
    FngText amount;
    FngText qrString;
    FngText expiresAt;

    explicit TerminalQR(const FngText &payload);
    bool isValid() const { return orderCode.length() > 0 || status.length() > 0; }
    bool isPending() const { return status == "pending"; }
    bool isPaid() const { return status == "paid"; }
    bool isIdle() const { return status == "idle"; }
    // A failure code arrives in status; there is no separate error field.
    bool hasError() const { return status.length() > 0 && status != "pending" && status != "paid" && status != "expired" && status != "canceled" && status != "idle"; }
    // A request rejection carries no od, so it stays a hasError() on the general
    // QR callback and never reports an ended transaction.
    bool isFailed() const { return orderCode.length() > 0 && (status == "expired" || status == "canceled" || hasError()); }
};

// Typed payload for payment flow
class Payments
{
private:
    FngText _itemTitle;
    FngText _price;
    FngText _orderId;
    int _quantity;
    bool _isPending;
    bool _isSuccess;
    bool _isPostPaid;
    bool _isPrePaid;
    bool _valid;
    FngText _rawPayload;

public:
    Payments() : _itemTitle(""), _price(""), _orderId(""), _quantity(1), _isPending(false), _isSuccess(false), _isPostPaid(false), _isPrePaid(false), _valid(false) {}
    Payments(const FngText &jsonPayload);

    bool isValid() const { return _valid; }
    bool isPending() const { return _isPending; }
    bool isSuccess() const { return _isSuccess; }
    bool isPostPaid() const { return _isPostPaid; }
    bool isPrePaid() const { return _isPrePaid; }
    const FngText &itemTitle() const { return _itemTitle; }
    const FngText &price() const { return _price; }
    const FngText &orderId() const { return _orderId; }
    int quantity() const { return _quantity; }
    const FngText &metadata() const { return _rawPayload; }

    void setPending(bool pending) { _isPending = pending; }
    void setSuccess(bool success) { _isSuccess = success; }
    void setPaymentType(bool postPaid) { _isPostPaid = postPaid; _isPrePaid = !postPaid; }
};

#if !defined(FIRMNGIN_DISPENSE_MAX_ITEMS)
#define FIRMNGIN_DISPENSE_MAX_ITEMS 20
#endif

// Typed payload for vending dispense: root JSON array of SKU strings
class Dispenses
{
private:
    FngText _skus[FIRMNGIN_DISPENSE_MAX_ITEMS];
    int _count;
    bool _valid;
    FngText _rawPayload;

public:
    Dispenses() : _count(0), _valid(false) {}
    Dispenses(const FngText &jsonPayload);

    bool isValid() const { return _valid; }
    int itemCount() const { return _count; }
    FngText skuAt(int index) const
    {
        if (index < 0 || index >= _count)
            return "";
        return _skus[index];
    }
    const FngText &metadata() const { return _rawPayload; }
};

// Typed payload for usage flow
class Usages
{
private:
    int _used;
    int _limit;
    int _remaining;
    int _percentage;
    FngText _resetAt;
    FngText _granularity;
    bool _isNearLimit;
    bool _isLimitExceeded;
    bool _valid;
    FngText _rawPayload;

public:
    Usages() : _used(0), _limit(0), _remaining(0), _percentage(0), _resetAt(""), _granularity(""), _isNearLimit(false), _isLimitExceeded(false), _valid(false) {}
    Usages(const FngText &jsonPayload);

    bool isValid() const { return _valid; }
    bool isNormal() const { return _valid && !_isNearLimit && !_isLimitExceeded; }
    bool isNearLimit() const { return _isNearLimit; }
    bool isLimitExceeded() const { return _isLimitExceeded; }
    int used() const { return _used; }
    int limit() const { return _limit; }
    int remaining() const { return _remaining; }
    int percentage() const { return _percentage; }
    const FngText &resetAt() const { return _resetAt; }
    const FngText &granularity() const { return _granularity; }
    const FngText &metadata() const { return _rawPayload; }

    void setNearLimit(bool near) { _isNearLimit = near; }
    void setLimitExceeded(bool exceeded) { _isLimitExceeded = exceeded; }
};

// Typed payload for device state
class DeviceStates
{
private:
    FngText _state;
    bool _valid;
    FngText _rawPayload;

public:
    DeviceStates() : _state(""), _valid(false) {}
    DeviceStates(const FngText &jsonPayload);

    bool isValid() const { return _valid; }
    const FngText &state() const { return _state; }
    const FngText &metadata() const { return _rawPayload; }

    bool isIdle() const { return _state == "idle"; }
    bool isPendingPayment() const { return _state == "pending_payment"; }
    bool isExpiredPayment() const { return _state == "expired_payment"; }
    bool isSuccessPayment() const { return _state == "success_payment"; }
    bool isMaintenance() const { return _state == "maintenance"; }
    bool isOnActiveService() const { return _state == "on_active_service"; }
};

// Typed payload for init response
class Inits
{
private:
    FngText _entitiesJson;
    FngText _merchantStatus;
    FngText _activeOrderId;
    // The audio_output entity's value: this device's stream endpoint, when the device
    // has one.
    FngText _audioStreamUrl;
    int _verificationFlag;
    int _modeFlag;
    int _kioskFlag;
    int _deviceLocalEndFlag;
    bool _valid;
    FngText _rawPayload;

public:
    Inits() : _entitiesJson(""), _merchantStatus(""), _activeOrderId(""), _verificationFlag(0), _modeFlag(1), _kioskFlag(0), _deviceLocalEndFlag(0), _valid(false) {}
    Inits(const FngText &jsonPayload);

    bool isValid() const { return _valid; }
    const FngText &entities() const { return _entitiesJson; }
    const FngText &merchantStatus() const { return _merchantStatus; }
    const FngText &activeOrderId() const { return _activeOrderId; }
    // wss:// endpoint from the t=6 (audio_output) entity, empty when the device has
    // none. The server owns the host and path prefix, so this beats the derived URL.
    const FngText &audioStreamUrl() const { return _audioStreamUrl; }
    int verificationFlag() const { return _verificationFlag; }
    const FngText &metadata() const { return _rawPayload; }

    bool isIdle() const { return _merchantStatus == "idle"; }
    bool isPendingPayment() const { return _merchantStatus == "pending_payment"; }
    bool isExpiredPayment() const { return _merchantStatus == "expired_payment"; }
    bool isSuccessPayment() const { return _merchantStatus == "success_payment"; }
    bool isMaintenance() const { return _merchantStatus == "maintenance"; }
    bool isOnActiveService() const { return _merchantStatus == "on_active_service"; }

    bool isPinEnabled() const { return _verificationFlag == 1 || _verificationFlag == 3; }
    bool isPreconditionEnabled() const { return _verificationFlag == 2 || _verificationFlag == 3; }
    bool isVerificationRequired() const { return _verificationFlag > 0; }
    bool isServiceMode() const { return _modeFlag == 1; }
    bool isVendingMode() const { return _modeFlag == 2; }
    bool isTerminalMode() const { return _modeFlag == 3; }
    bool isKiosk() const { return _kioskFlag == 1; }
    bool isDeviceLocalEndEnabled() const { return _kioskFlag == 1 && _deviceLocalEndFlag == 1; }
};

class EntityCommand
{
private:
    FngText _key;
    FngText _value;
    bool _valid;
    FngText _rawPayload;

public:
    EntityCommand() : _key(""), _value(""), _valid(false) {}
    EntityCommand(const FngText &key, const FngText &value)
        : _key(key), _value(value), _valid(true), _rawPayload(value) {}

    bool isValid() const { return _valid; }
    const FngText &key() const { return _key; }
    const FngText &value() const { return _value; }
    const FngText &metadata() const { return _rawPayload; }
    float toFloat() const { return fng_toFloat(_value); }
    int toInt() const { return fng_toInt(_value); }
    bool isOn() const { return _value == "1" || _value == "true" || _value == "on"; }
};

struct FirmnginOtaTransfer;
class Firmngin;
class ActiveSession;

typedef std::function<void(DeviceState)> StateCallbackFunction;
typedef std::function<void(Verifications &)> VerificationCallbackFunction;
typedef std::function<void(Payments &)> PaymentCallbackFunction;
typedef std::function<void(Dispenses &)> DispenseCallbackFunction;
typedef std::function<void(TerminalQR &)> TerminalQRCallbackFunction;
typedef std::function<void(Usages &)> UsageCallbackFunction;
typedef std::function<void(DeviceStates &)> DeviceStateCallbackFunction;
typedef std::function<void(Inits &)> InitCallbackFunction;
typedef std::function<void(EntityCommand &)> EntityCommandCallbackFunction;
typedef std::function<void(ActiveSession &)> ActiveSessionCallbackFunction;
typedef std::function<void(const char *status, const char *message)> OTACallbackFunction;
// Device health: the library owns the wire format and the topic, so an app only
// supplies what the firmware cannot know (a volume at a custom mount point).
// See docs/device-health.md.
typedef std::function<uint8_t(FirmnginHealthStorage *out, uint8_t capacity)> FirmnginHealthStorageSource;

// Audio playback model (ESP32):
//   WebSocket task → reassembles 640 B mono frames → ring buffer (non-blocking
//                    enqueue: if the ring is full one frame is dropped so this
//                    task can keep reading — otherwise audio.flush on stop never
//                    arrives and the gateway tears down the socket)
//   loop()         → drains the ring into I2S. Call loop() often.
//   Clean audio.end → drain queued samples and fade the final frame to silence.
//   flush / disconnect → bump generation, reset ring, fade the short I2S DMA tail.
#define FNG_AUDIO_BUFFER_FRAMES 48
#define FNG_AUDIO_FRAMES_PER_LOOP 8
#define FNG_AUDIO_TAIL_SILENCE_FRAMES 2
#define FNG_AUDIO_EVENT_QUEUE_LEN 8
#define FNG_AUDIO_WS_BUFFER_BYTES 1024
#define FNG_AUDIO_WS_TASK_STACK 4096
#define FNG_AUDIO_INPUT_TASK_STACK 6144
#define FNG_AUDIO_INPUT_MAX_MS AUDIO_INPUT_GATEWAY_MAX_MS
// How long openAudioStream waits for the first NTP sync (started by begin()) before
// signing the stream connection fails with a clear error.
#define FNG_NTP_SYNC_TIMEOUT_MS 15000
// Longest stream URL an init entity may carry in its value.
#define FNG_AUDIO_STREAM_URL_MAX 160

struct FirmnginAudioConfig
{
    // nullptr / empty URL derives this device's endpoint from provisioning. A nullptr
    // token uses the provisioned token; an empty token explicitly sends no bearer.
    const char *url = nullptr;
    const char *token = nullptr;

    // Ring capacity in 20 ms mono frames (~960 ms at 48).
    uint8_t bufferFrames = FNG_AUDIO_BUFFER_FRAMES;
    // Max frames drained per loop() pass. Raise if loop() is called infrequently.
    uint8_t framesPerLoop = FNG_AUDIO_FRAMES_PER_LOOP;
    uint16_t websocketBufferBytes = FNG_AUDIO_WS_BUFFER_BYTES;
    uint16_t websocketTaskStack = FNG_AUDIO_WS_TASK_STACK;

    // Deprecated no-op kept so existing sketches compile.
    uint16_t backpressureMs = 0;
};

// Receives one I2S-ready 16 kHz signed-16 stereo frame (L/R interleaved, 20 ms,
// AUDIO_PLAYBACK_FRAME_BYTES). The wire stays mono; Firmngin duplicates each
// sample internally to avoid ESP32's 16-bit mono TX sample reordering.
typedef std::function<bool(const uint8_t *data, size_t len)> AudioChunkCallbackFunction;
typedef std::function<void(FirmnginAudioEvent event, const char *detail)> AudioStreamEventCallbackFunction;

// One ON_AUDIO registration: server entity key -> stream event handler.
typedef std::pair<FngText, AudioStreamEventCallbackFunction> AudioEntityRegEntry;

typedef std::pair<FngText, StateCallbackFunction> StateRegEntry;
typedef std::pair<FngText, EntityCommandCallbackFunction> EntityRegEntry;

class EntityValue
{
private:
    FngText _value;

public:
    EntityValue() : _value("") {}
    EntityValue(const FngText &value) : _value(value) {}

    FngText toString() const { return _value; }
    float toFloat() const { return fng_toFloat(_value); }
    int toInt() const { return fng_toInt(_value); }
    bool isOn() const { return _value == "1" || _value == "true" || _value == "on"; }
};

// Entity: Simple key wrapper for entity references
class Entity
{
private:
    FngText _key;

public:
    Entity(const char *key)
        : _key(key) {}
    Entity(const FngText &key)
        : _key(key) {}
    Entity(int key)
        : _key(FngText(key)) {}

    // Getters
    const FngText &key() const { return _key; }
};

class ActiveSession
{
private:
    Firmngin *_instance;
    FngText _orderId;
    bool _active;
    bool _canRun;

public:
    ActiveSession(Firmngin *instance, const FngText &orderId, bool active, bool canRun)
        : _instance(instance), _orderId(orderId), _active(active), _canRun(canRun) {}

    bool isActive() const { return _active; }
    bool canRun() const { return _canRun; }
    const FngText &orderId() const { return _orderId; }
    EntityValue entity(const char *key) const;
    EntityValue entity(const Entity &entity) const;
    bool endSession();
};

// Forward declaration for deferred registration
inline std::vector<StateRegEntry> &deferredStateRegistrations()
{
    static std::vector<StateRegEntry> registrations;
    return registrations;
}

inline std::vector<EntityRegEntry> &deferredEntityRegistrations()
{
    static std::vector<EntityRegEntry> registrations;
    return registrations;
}

inline std::vector<AudioEntityRegEntry> &deferredAudioEntityRegistrations()
{
    static std::vector<AudioEntityRegEntry> registrations;
    return registrations;
}

inline std::vector<EntityCommandCallbackFunction> &deferredEntitiesRegistrations()
{
    static std::vector<EntityCommandCallbackFunction> registrations;
    return registrations;
}

inline std::vector<VerificationCallbackFunction> &deferredVerificationRegistrations()
{
    static std::vector<VerificationCallbackFunction> registrations;
    return registrations;
}

inline std::vector<PaymentCallbackFunction> &deferredPaymentRegistrations()
{
    static std::vector<PaymentCallbackFunction> registrations;
    return registrations;
}

inline std::vector<DispenseCallbackFunction> &deferredDispenseRegistrations()
{
    static std::vector<DispenseCallbackFunction> registrations;
    return registrations;
}

inline std::vector<UsageCallbackFunction> &deferredUsageRegistrations()
{
    static std::vector<UsageCallbackFunction> registrations;
    return registrations;
}

inline std::vector<DeviceStateCallbackFunction> &deferredDeviceStatusRegistrations()
{
    static std::vector<DeviceStateCallbackFunction> registrations;
    return registrations;
}

inline std::vector<InitCallbackFunction> &deferredInitRegistrations()
{
    static std::vector<InitCallbackFunction> registrations;
    return registrations;
}

inline std::vector<ActiveSessionCallbackFunction> &deferredActiveSessionRegistrations()
{
    static std::vector<ActiveSessionCallbackFunction> registrations;
    return registrations;
}

inline std::vector<OTACallbackFunction> &deferredOTAStatusRegistrations()
{
    static std::vector<OTACallbackFunction> registrations;
    return registrations;
}

// Macro for global Entity registration: two forms:
// 1. ON_ENTITY(entityObject, callback)    : register callback for entity object
// 2. ON_ENTITY_S("key", callback)         : register callback for string key
#define FNGIN_CONCAT_IMPL(a, b) a##b
#define FNGIN_CONCAT(a, b) FNGIN_CONCAT_IMPL(a, b)

#define FNGIN_ON_STATE(event, statePath, stateVar) \
    static void FNGIN_CONCAT(_fngin_state_handler_, __LINE__)(DeviceState stateVar); \
    static const bool FNGIN_CONCAT(_fngin_state_reg_, __LINE__) = ([]() { \
        deferredStateRegistrations().emplace_back(statePath, FNGIN_CONCAT(_fngin_state_handler_, __LINE__)); \
        return true; })(); \
    static void FNGIN_CONCAT(_fngin_state_handler_, __LINE__)(DeviceState stateVar)

#define ON_PAYMENT(stateVar) FNGIN_ON_STATE(FngEvent::Payment, "pm", stateVar)
#define ON_PENDING_PAYMENT(stateVar) FNGIN_ON_STATE(FngEvent::PendingPayment, "pp", stateVar)
#define ON_METADATA_ON_PENDING(stateVar) FNGIN_ON_STATE(FngEvent::MetadataOnPending, "mop", stateVar)
#define ON_METADATA_POSTPAID_READY(stateVar) FNGIN_ON_STATE(FngEvent::MetadataPostpaidReady, "mpp", stateVar)
#define ON_METADATA_ON_ACTIVE_SERVICE(stateVar) FNGIN_ON_STATE(FngEvent::MetadataOnActiveService, "moa", stateVar)
#define ON_METADATA_ON_EXPIRED(stateVar) FNGIN_ON_STATE(FngEvent::MetadataOnExpired, "moe", stateVar)
#define ON_METADATA_ON_SUCCESS(stateVar) FNGIN_ON_STATE(FngEvent::MetadataOnSuccess, "mos", stateVar)
#define ON_DISPLAY_PIN(stateVar) FNGIN_ON_STATE(FngEvent::DisplayPin, "dpin", stateVar)
#define ON_VERIFICATION_RESULT(stateVar) FNGIN_ON_STATE(FngEvent::VerificationResult, "vr", stateVar)
#define ON_USAGE_RESPONSE(stateVar) FNGIN_ON_STATE(FngEvent::UsageResponse, "ur", stateVar)
#define ON_LIMIT_EXCEEDED(stateVar) FNGIN_ON_STATE(FngEvent::LimitExceeded, "le", stateVar)
#define ON_NEAR_LIMIT(stateVar) FNGIN_ON_STATE(FngEvent::NearLimit, "nl", stateVar)
#define ON_DEVICE_STATUS_RAW(stateVar) FNGIN_ON_STATE(FngEvent::DeviceStatus, "ds", stateVar)
#define ON_INIT_RAW(stateVar) FNGIN_ON_STATE(FngEvent::Init, "init", stateVar)
#define ON_ENTITY(entity, handler) \
    static const bool FNGIN_CONCAT(_fngin_entity_reg_, __LINE__) = ([]() {  \
        deferredEntityRegistrations().emplace_back(entity.key(), handler);   \
        return true; })();

#define ON_ENTITY_S(key, handler) \
    static const bool FNGIN_CONCAT(_fngin_entity_reg_, __LINE__) = ([]() {  \
        deferredEntityRegistrations().emplace_back(key, handler);            \
        return true; })();

// Register an entity as this device's audio output. The handler gets the stream event
// and the entity_key the clip targets. Binding arms the stream (connect + standby) like
// a registered setAudioInterface(entity, chip).
#define ON_AUDIO(entity, handler) \
    static const bool FNGIN_CONCAT(_fngin_audio_reg_, __LINE__) = ([]() {  \
        deferredAudioEntityRegistrations().emplace_back(entity.key(), handler); \
        return true; })();

#define ON_ENTITIES(entityCommandVar) \
    static void FNGIN_CONCAT(_fngin_entities_handler_, __LINE__)(EntityCommand &entityCommandVar); \
    static const bool FNGIN_CONCAT(_fngin_entities_reg_, __LINE__) = ([]() { \
        deferredEntitiesRegistrations().push_back(FNGIN_CONCAT(_fngin_entities_handler_, __LINE__)); \
        return true; })(); \
    static void FNGIN_CONCAT(_fngin_entities_handler_, __LINE__)(EntityCommand &entityCommandVar)

#define ON_VERIFICATIONS(verificationVar) \
    static void FNGIN_CONCAT(_fngin_verification_handler_, __LINE__)(Verifications &verificationVar); \
    static const bool FNGIN_CONCAT(_fngin_verification_reg_, __LINE__) = ([]() { \
        deferredVerificationRegistrations().push_back(FNGIN_CONCAT(_fngin_verification_handler_, __LINE__)); \
        return true; })(); \
    static void FNGIN_CONCAT(_fngin_verification_handler_, __LINE__)(Verifications &verificationVar)

#define ON_PAYMENTS(paymentVar) \
    static void FNGIN_CONCAT(_fngin_payment_handler_, __LINE__)(Payments &paymentVar); \
    static const bool FNGIN_CONCAT(_fngin_payment_reg_, __LINE__) = ([]() { \
        deferredPaymentRegistrations().push_back(FNGIN_CONCAT(_fngin_payment_handler_, __LINE__)); \
        return true; })(); \
    static void FNGIN_CONCAT(_fngin_payment_handler_, __LINE__)(Payments &paymentVar)

#define ON_DISPENSES(dispenseVar) \
    static void FNGIN_CONCAT(_fngin_dispense_handler_, __LINE__)(Dispenses &dispenseVar); \
    static const bool FNGIN_CONCAT(_fngin_dispense_reg_, __LINE__) = ([]() { \
        deferredDispenseRegistrations().push_back(FNGIN_CONCAT(_fngin_dispense_handler_, __LINE__)); \
        return true; })(); \
    static void FNGIN_CONCAT(_fngin_dispense_handler_, __LINE__)(Dispenses &dispenseVar)

#define ON_USAGES(usageVar) \
    static void FNGIN_CONCAT(_fngin_usage_handler_, __LINE__)(Usages &usageVar); \
    static const bool FNGIN_CONCAT(_fngin_usage_reg_, __LINE__) = ([]() { \
        deferredUsageRegistrations().push_back(FNGIN_CONCAT(_fngin_usage_handler_, __LINE__)); \
        return true; })(); \
    static void FNGIN_CONCAT(_fngin_usage_handler_, __LINE__)(Usages &usageVar)

#define ON_DEVICE_STATUS(deviceStatusVar) \
    static void FNGIN_CONCAT(_fngin_device_status_handler_, __LINE__)(DeviceStates &deviceStatusVar); \
    static const bool FNGIN_CONCAT(_fngin_device_status_reg_, __LINE__) = ([]() { \
        deferredDeviceStatusRegistrations().push_back(FNGIN_CONCAT(_fngin_device_status_handler_, __LINE__)); \
        return true; })(); \
    static void FNGIN_CONCAT(_fngin_device_status_handler_, __LINE__)(DeviceStates &deviceStatusVar)

#define ON_INIT(initVar) \
    static void FNGIN_CONCAT(_fngin_init_handler_, __LINE__)(Inits &initVar); \
    static const bool FNGIN_CONCAT(_fngin_init_reg_, __LINE__) = ([]() { \
        deferredInitRegistrations().push_back(FNGIN_CONCAT(_fngin_init_handler_, __LINE__)); \
        return true; })(); \
    static void FNGIN_CONCAT(_fngin_init_handler_, __LINE__)(Inits &initVar)

#define ON_ACTIVE_SESSION(sessionVar) \
    static void FNGIN_CONCAT(_fngin_active_session_handler_, __LINE__)(ActiveSession &sessionVar); \
    static const bool FNGIN_CONCAT(_fngin_active_session_reg_, __LINE__) = ([]() { \
        deferredActiveSessionRegistrations().push_back(FNGIN_CONCAT(_fngin_active_session_handler_, __LINE__)); \
        return true; })(); \
    static void FNGIN_CONCAT(_fngin_active_session_handler_, __LINE__)(ActiveSession &sessionVar)

#define ON_OTA_STATUS(statusVar, messageVar) \
    static void FNGIN_CONCAT(_fngin_ota_status_handler_, __LINE__)(const char *statusVar, const char *messageVar); \
    static const bool FNGIN_CONCAT(_fngin_ota_status_reg_, __LINE__) = ([]() { \
        deferredOTAStatusRegistrations().push_back(FNGIN_CONCAT(_fngin_ota_status_handler_, __LINE__)); \
        return true; })(); \
    static void FNGIN_CONCAT(_fngin_ota_status_handler_, __LINE__)(const char *statusVar, const char *messageVar)

// BatchState: Builder pattern for batch entity updates
#define FNG_BATCH_BUFFER_SIZE 1024
#define FNG_E2EE_BUFFER_SIZE (FNG_BATCH_BUFFER_SIZE + 64)
// Inbound payload ceilings: ordinary topics, and the gateway routes snapshot.
#define FNG_MQTT_PAYLOAD_MAX 4096
#define FNG_GATEWAY_ROUTES_PAYLOAD_MAX 65536

#define FNG_ENTITY_KEY_LAT "lat"
#define FNG_ENTITY_KEY_LON "lon"
#define FNG_ENTITY_KEY_ACCURACY "accuracy"
#define FNG_ENTITY_KEY_ALT "alt"
#define FNG_ENTITY_KEY_SPEED "speed"

class LocationUpdate
{
private:
    Firmngin *_instance;
    char _buffer[FNG_BATCH_BUFFER_SIZE];
    fng_json::ArrayBuilder _builder;
    double _lat;
    double _lon;
    float _accuracy;
    float _alt;
    float _speed;
    bool _hasLat;
    bool _hasLon;
    bool _hasAccuracy;
    bool _hasAlt;
    bool _hasSpeed;
    bool _sent;

    bool _dispatch();

public:
    explicit LocationUpdate(Firmngin *instance);
    ~LocationUpdate();

    LocationUpdate(const LocationUpdate &) = delete;
    LocationUpdate &operator=(const LocationUpdate &) = delete;
    LocationUpdate(LocationUpdate &&other) noexcept;
    LocationUpdate &operator=(LocationUpdate &&other) noexcept;

    LocationUpdate &lat(double value);
    LocationUpdate &lon(double value);
    LocationUpdate &accuracy(float value);
    LocationUpdate &alt(float value);
    LocationUpdate &speed(float value);
};

class BatchState;

// A command for a device behind this gateway. Copy it to answer later, for example
// when the radio ACK arrives; confirm() and fail() may be called from any task and
// only the first answer counts.
class ChildCommand : public EntityCommand
{
private:
    Firmngin *_gateway = nullptr;
    FngText _child;
    FngText _id;

    bool _resolve(bool confirmed, FngText reading) const;

public:
    ChildCommand() {}
    ChildCommand(Firmngin *gateway, const GatewayChildCommand &command, const FngText &value)
        : EntityCommand(command.key, value), _gateway(gateway), _child(command.localDeviceId), _id(command.commandId) {}

    const FngText &childId() const { return _child; }
    const FngText &id() const { return _id; }

    // The child did it. The value (its own, when it reports one) becomes the entity's.
    // False when it could not be queued; call again.
    bool confirm() const;
    bool confirm(const FngValue &value) const;
    bool fail() const;
};

enum class ChildCommandResult : uint8_t { Later, Confirmed, Failed };
typedef std::function<ChildCommandResult(ChildCommand &)> ChildCommandHandler;

namespace fng_gateway
{
    template <class Callback>
    using CommandResult = decltype(std::declval<Callback &>()(std::declval<ChildCommand &>()));

    template <class Callback, class Result>
    struct HandlerFor
    {
        // An esp_err_t would read as its opposite: ESP_OK is 0.
        static_assert(std::is_same<Result, bool>::value,
                      "A child command callback returns bool (true = the child did it, false = it failed), "
                      "or nothing and calls cmd.confirm() / cmd.fail() later");
        Callback callback;
        ChildCommandResult operator()(ChildCommand &command)
        {
            return callback(command) ? ChildCommandResult::Confirmed : ChildCommandResult::Failed;
        }
    };
    template <class Callback>
    struct HandlerFor<Callback, void>
    {
        Callback callback;
        ChildCommandResult operator()(ChildCommand &command)
        {
            callback(command);
            return ChildCommandResult::Later;
        }
    };
    template <class Callback>
    ChildCommandHandler commandHandler(Callback callback)
    {
        return HandlerFor<Callback, CommandResult<Callback>>{std::move(callback)};
    }

    template <class Callback>
    struct TakesChildCommand
    {
    private:
        template <class C>
        static auto test(int) -> decltype(std::declval<C &>()(std::declval<ChildCommand &>()), std::true_type());
        template <class>
        static std::false_type test(...);

    public:
        static const bool value = decltype(test<Callback>(0))::value &&
                                  !std::is_convertible<Callback, GatewayCommandCallback>::value;
    };

    // One reading in the form a batch has. Sized to fit, on the heap: callers may be
    // radio callbacks with little stack.
    inline FngText encodeReading(const char *key, const char *value)
    {
        const size_t capacity = 24 + 6 * (strlen(key) + strlen(value)); // \u00XX at worst
        std::unique_ptr<char[]> buffer(new (std::nothrow) char[capacity]);
        if (!buffer) return FngText();
        fng_json::ArrayBuilder builder(buffer.get(), capacity);
        builder.reset();
        if (!builder.add(key, value)) return FngText();
        return FngText(builder.build());
    }
}

// A device behind this gateway, used like Firmngin itself. The id is the child's
// DEVICE_ID for a hardware pairing or the existing local ID for a legacy route.
// Declaring one turns gateway mode on.
//
//   ChildNode greenhouse(fngin, "greenhouse-1");
//   greenhouse.pushEntity(1, 27.5);
//
// Register callbacks in setup(). They run in Firmngin::loop(). Everything that
// sends or asks (pushEntity, pushBatchEntities, seen, isBound, isOnline) may be
// called from any task, such as an ESP-NOW receive callback, but not from an ISR.
class ChildNode
{
private:
    friend class Firmngin;
    Firmngin *_gateway;
    FngText _id;

    ChildNode(Firmngin *gateway, const FngText &localDeviceId) : _gateway(gateway), _id(localDeviceId) {}
    void _handle(const char *key, ChildCommandHandler handler);

public:
    ChildNode(Firmngin &gateway, const FngText &localDeviceId);

    const FngText &id() const { return _id; }

    // Queued for the next loop(). False when it will not be sent: the gateway is not
    // connected yet or the queue is full. Readings are never stored and sent later.
    bool pushEntity(const FngKey &key, const FngValue &value);
    bool pushEntity(const FngKey &key, double value, int decimals);
    BatchState pushBatchEntities();

    // The child was heard, without a reading. Any push or confirm counts as well.
    bool seen();
    // Heard longer ago than this: offline. Default 3 minutes.
    ChildNode &setOfflineAfter(uint32_t ms);
    // For children that never speak first: called when the child is bound and then
    // every minute. Return whether it answered.
    ChildNode &onProbe(std::function<bool()> probe);

    // Return true when the child did it, false when it failed. Or return nothing and
    // call confirm() / fail() on (a copy of) the command later.
    template <class Callback>
    ChildNode &onEntity(const FngKey &key, Callback callback)
    {
        if (key.c_str()[0] != '\0') _handle(key.c_str(), fng_gateway::commandHandler(std::move(callback)));
        return *this;
    }
    // Every key without its own onEntity().
    template <class Callback>
    ChildNode &onCommand(Callback callback)
    {
        _handle("", fng_gateway::commandHandler(std::move(callback)));
        return *this;
    }

    // The dashboard assigned this child to this gateway. Needs a connection.
    bool isBound() const;
    bool isOnline() const;
};

// Collects entities and publishes them as one message. send() publishes now and
// reports the result; without it the destructor publishes, so a chained expression
// is enough when the result does not matter.
class BatchState
{
private:
    Firmngin *_instance;
    char _buffer[FNG_BATCH_BUFFER_SIZE];
    fng_json::ArrayBuilder _builder;
    bool _complete = true;
    FngText _child; // empty: this device itself

public:
    BatchState(Firmngin *instance, const FngText &child = FngText())
        : _instance(instance), _builder(_buffer, sizeof(_buffer)), _child(child)
    {
        _builder.reset();
    }

    ~BatchState();

    BatchState(const BatchState &) = delete;
    BatchState &operator=(const BatchState &) = delete;
    BatchState &operator=(BatchState &&) = delete;
    // The builder writes into this object's own buffer, so a move copies the bytes
    // and points it at the new one. The source must not publish as well.
    BatchState(BatchState &&other) noexcept
        : _instance(other._instance), _builder(other._builder, _buffer), _complete(other._complete), _child(std::move(other._child))
    {
        memcpy(_buffer, other._buffer, sizeof(_buffer));
        other._instance = nullptr;
    }

    BatchState &add(const FngKey &key, const FngValue &value)
    {
        if (key.overflowed() || value.overflowed() || !_builder.add(key.c_str(), value.c_str()))
            _complete = false;
        return *this;
    }

    // Publishes once. False when the message was not accepted, or when an entity did
    // not fit the batch: the ones that fit are still published.
    bool send();

    int count() { return _builder.count(); }
    void clear()
    {
        _builder.clear();
        _complete = true;
    }
};

class Firmngin
{
public:
    // The broker defaults are expanded where the object is constructed (the
    // sketch), not inside the library, so FIRMNGIN_SERVER_ADDR/PORT from the
    // sketch's keys.h are honoured even by toolchains that do not put the
    // sketch folder on the library include path (e.g. PlatformIO). Include
    // keys.h before firmngin.h in that case.
#if defined(ESP_PLATFORM)
    Firmngin(const char *deviceId, const char *deviceKey,
             const char *brokerAddr = FIRMNGIN_SERVER_ADDR, int brokerPort = FIRMNGIN_SERVER_PORT);
    Firmngin(const char *deviceId, const char *deviceKey, const char *caCert, const char *clientCert, const char *privateKey,
             const char *brokerAddr = FIRMNGIN_SERVER_ADDR, int brokerPort = FIRMNGIN_SERVER_PORT);
    [[deprecated("MQTT fingerprint pinning is unsupported. Pass a CA certificate instead.")]]
    Firmngin(const char *deviceId, const char *deviceKey, const uint8_t *fingerprint, const char *clientCert, const char *privateKey,
             const char *brokerAddr = FIRMNGIN_SERVER_ADDR, int brokerPort = FIRMNGIN_SERVER_PORT);
#else
    Firmngin(const char *deviceId, const char *deviceKey,
             const char *brokerAddr = FIRMNGIN_SERVER_ADDR, int brokerPort = FIRMNGIN_SERVER_PORT);
#endif
    ~Firmngin();

    // Devices behind this one: see ChildNode. child() is a handle for ids known only
    // at runtime, such as a sender in a radio packet; it registers nothing.
    ChildNode child(const FngText &localDeviceId);
    // Commands for any child without a matching onEntity() or onCommand().
    template <class Callback, typename std::enable_if<fng_gateway::TakesChildCommand<Callback>::value, int>::type = 0>
    void onChildCommand(Callback callback)
    {
        _gatewayAnyCommand = fng_gateway::commandHandler(std::move(callback));
        _gatewayAutoEnable();
    }

    // The gateway protocol itself, for apps that track children on their own.
    // Call before begin(). Gateway sends are realtime-only and never enter an outbox.
    // Call these APIs from setup/loop or callbacks delivered by loop().
    void enableGateway(bool enabled = true);
    bool syncGatewayRoutes();
    // Opt in before begin(). Sightings are hints only, never authorization.
    void enableRadioPairing() { _radioPairing = true; _gatewayAutoEnable(); }
    void noteNearbyChild(const char *id);
    bool radioCredential(const char *id, FngText &gateway, int64_t &version, FngText &key) const;
    void onGatewayRoutes(GatewayRoutesCallback callback);
    void onChildCommand(GatewayCommandCallback callback);
    bool publishChild(const char *localDeviceId, const char *entitiesJson, const char *sensorAt = nullptr);
    bool reportChildStatus(const char *localDeviceId, bool online);
    bool reportChildCommandResult(const char *commandId, const char *result);

    bool setIdentity(const FirmnginIdentityRecord &identity);
    void linkUp(bool up = true);   // net seam: overrides WiFi/Ethernet detection (IDF apps wire esp_netif here)
    void begin();
    void loop();

    // Cloud debug log: every print/println/printf after begin() is echoed to
    // Serial right away (local debugging unchanged) and buffered, then drained
    // through the platform MQTT connection to /d/{deviceId}/lg from loop().
    // Before begin() the calls are no-ops — early setup messages belong to
    // Serial, the user prints there directly. Never blocks: a full buffer is
    // dropped and counted.
    //   fngin.println("hello from device");
    //   fngin.printf("temp=%d\n", t);
    CloudLog cloudlog;
    void print(const char *v) { cloudlog.print(v); }
    void print(const FngText &v) { cloudlog.print(v); }
    void print(int v) { cloudlog.print(v); }
    void print(unsigned int v) { cloudlog.print(v); }
    void print(long v) { cloudlog.print(v); }
    void print(unsigned long v) { cloudlog.print(v); }
    void print(float v) { cloudlog.print(v); }
    void print(double v) { cloudlog.print(v); }
    void print(char v) { cloudlog.print(v); }
    void println(const char *v) { cloudlog.println(v); }
    void println(const FngText &v) { cloudlog.println(v); }
    void println(int v) { cloudlog.println(v); }
    void println(unsigned int v) { cloudlog.println(v); }
    void println(long v) { cloudlog.println(v); }
    void println(unsigned long v) { cloudlog.println(v); }
    void println(float v) { cloudlog.println(v); }
    void println(double v) { cloudlog.println(v); }
    void println(char v) { cloudlog.println(v); }
    void println() { cloudlog.println(); }
    void printf(const char *fmt, ...);
    size_t cloudLogSent() const { return _cloudLogSent; }
    size_t cloudLogDropped() const { return cloudlog.dropped(); }
    void cloudLogResetDropped() { cloudlog.resetDropped(); }

    static bool isProvisioned();
    void setDebug(bool debug);
    void setTimezone(int timezone);
    void setDaylightOffsetSec(int daylightOffsetSec);
    void setNtpServer(const char *ntpServer);
    void setBrokerServer(const char *server, int port, bool noTls = (FIRMNGIN_NO_TLS != 0));
    void setInsecure(bool insecure = true);
    bool isPlatformSupported();

    // Second server connection on the bundled client. Auto-reconnect, QoS 1 send,
    // persistent session. Listening is set up before or after begin, and restored
    // on every reconnect. Messages are delivered from loop().
    // TLS verifies caCert. Without a CA, call mqttClientSetInsecure(true) first.
    void mqttClientSetBufferSize(uint16_t size);
    void mqttClientSetInsecure(bool insecure = true);
    bool mqttClientBegin(const char *host, uint16_t port,
                         const char *clientId, const char *user, const char *pass,
                         const char *willTopic, const char *willMessage,
                         MqttMessageHandler onMessage, bool tls = true,
                         const char *caCert = nullptr);
    bool mqttClientSubscribe(const char *topic, int qos = 1);
    bool mqttClientPublish(const char *topic, const char *payload, bool retained = false);
    bool mqttClientConnected() const;
    void mqttClientLoop();
    void mqttClientDisconnect();

    // Message queue monitoring
    uint32_t getDroppedMessageCount() const;
    uint32_t getReconnectCount() const;
    void resetMessageStats();

    // Persistent queue for messages sent while offline (LITTLEFS-backed)
    void setQueueEnabled(bool enabled = true);
    void setMaxQueueEntries(uint16_t maxEntries);
    uint16_t getQueueSize() const;
    void clearQueue();

    // Health telemetry: per-core CPU, internal/PSRAM heap, mounted storage and flash
    // / NVS / reset diagnostics, sent as one report on /d/{id}/dh. Off by default:
    // nothing on the server configures or acknowledges it, so a device that never
    // calls this reports nothing. Once on, the first report goes out as soon as the
    // link is up, then one per interval; a reconnect reports at once again.
    // Nothing is backfilled or queued.
    // setHealthTelemetry(false) turns reporting off whatever the interval (the
    // cadence is kept for the next enable). Enabling returns false when intervalMs
    // is outside [FNG_HEALTH_MIN_INTERVAL_MS, FNG_HEALTH_MAX_INTERVAL_MS] (1 s ..
    // 24 h) — the setting is then left unchanged.
    bool setHealthTelemetry(bool enabled, uint32_t intervalMs = FNG_HEALTH_DEFAULT_INTERVAL_MS);
    FirmnginHealthConfig getHealthConfig() const { return _health.config(); }
    // A volume at a mount point the firmware cannot guess. Standard mounts
    // (LittleFS, /sd, /sdcard, /ffat) are measured without help; nothing here
    // mounts or formats anything.
    void setHealthStorageSource(FirmnginHealthStorageSource source);

    void on(const char *state, StateCallbackFunction callback);
    void on(FngEvent event, StateCallbackFunction callback);
    void on(FngEvent event, VerificationCallbackFunction callback);
    void on(FngEvent event, PaymentCallbackFunction callback);
    void on(FngEvent event, DispenseCallbackFunction callback);
    void on(FngEvent event, UsageCallbackFunction callback);
    void on(FngEvent event, DeviceStateCallbackFunction callback);
    void on(FngEvent event, InitCallbackFunction callback);
    void on(FngEvent event, EntityCommandCallbackFunction callback);
    void on(FngEvent event, ActiveSessionCallbackFunction callback);
    void onEntity(const char *key, EntityCommandCallbackFunction callback);

    // Opt in before begin() to apply the server's INIT to registered outputs.
    // Off by default. Readers report the resulting state in either mode.
    void setSyncOnConnect(bool enabled) { _connectSync.setSyncOnConnect(enabled); }

    // Register before begin(). Read the applied state after init and commands.
    template<class Callback>
    void onEntityRead(const char *key, Callback callback)
    {
        _entityReaders.onEntityRead(key, callback);
    }
    template<class Callback>
    void onEntityRead(const Entity &entity, Callback callback)
    {
        onEntityRead(entity.key().c_str(), callback);
    }

    // Audio reaches a device over one persistent WebSocket, not a URL per clip: the
    // backend streams PCM down it and a newer clip cancels the one still playing.
    // openAudioStream() takes the endpoint and bearer token from the device's
    // provisioning bundle. Frames are drained from loop() into I2S (so the callback
    // may block on the hardware clock); control events also surface there. The
    // callback receives an I2S-ready interleaved stereo frame, not the mono wire frame.
    // onChunk / onEvent are optional: if a speaker was registered via
    // setAudioInterface(entity, chip), PCM is written there automatically when
    // onChunk is omitted.
    bool openAudioStream(AudioChunkCallbackFunction onChunk = nullptr,
                         AudioStreamEventCallbackFunction onEvent = nullptr);
    bool openAudioStream(const FirmnginAudioConfig &config,
                         AudioChunkCallbackFunction onChunk = nullptr,
                         AudioStreamEventCallbackFunction onEvent = nullptr);
    bool openAudioStream(const char *url, const char *token,
                         AudioChunkCallbackFunction onChunk = nullptr,
                         AudioStreamEventCallbackFunction onEvent = nullptr);
    void closeAudioStream();
    bool isAudioStreamConnected() const;

    // With a speaker registered via setAudioInterface(entity, chip), the stream is
    // automatic: begin() arms it and loop() connects once the clock is synced, so the
    // device just connects and stands by. enableAudioStream() re-arms after
    // closeAudioStream(), and the optional onEvent replaces the Serial error report.
    void enableAudioStream(AudioStreamEventCallbackFunction onEvent = nullptr);

    // Bind a server entity key to the audio stream: a clip whose control frame carries
    // that entity_key reaches `handler`, and playback state is reported back on the
    // key. ON_AUDIO() is the declarative form of this.
    Firmngin &bindAudioEntity(const char *key, AudioStreamEventCallbackFunction handler);

    // Register a named audio output bound to a server entity: clips whose control
    // frame carries that entity_key play here. Returns the I2S handle for fluent
    // config (pins/sampleRate/dma/mclk). Hardware survives closeAudioStream().
    // This is the only way to configure audio output — every speaker must be bound
    // to an entity, there is no unnamed default or unknown-key fallback.
    //   Entity speaker1("speaker1");
    //   fngin.setAudioInterface(speaker1, MAX98357A).pins(BCLK, LRC, DOUT);
    FirmnginI2s &setAudioInterface(const Entity &entity, FirmnginI2sChip chip);
    FirmnginI2s &setAudioInterface(const char *key, FirmnginI2sChip chip);

    // Bind an audio_input entity to an I2S microphone. Capture is explicit:
    // startAudioInput() streams one recording over the device's existing WSS,
    // and stopAudioInput() finalizes and saves it. Only one microphone may
    // record at a time. INMP441 defaults to its left slot; call .channel() when
    // the module's L/R pin is tied HIGH.
    FirmnginI2s &setAudioInput(const Entity &entity, FirmnginI2sChip chip = INMP441);
    FirmnginI2s &setAudioInput(const char *key, FirmnginI2sChip chip = INMP441);
    bool startAudioInput(const Entity &entity);
    bool startAudioInput(const char *key);
    void stopAudioInput();
    bool isAudioInputRecording() const;


    // Command reporting uses the registered reader, otherwise the request.
    // An explicit pushEntity for the same key takes precedence. Disabling
    // command reporting does not disable readback on connection.
    void setReportEntityCommands(bool enabled = true);

    // key: text, pin number or Entity. value: text, bool ("1"/"0") or any number.
    bool pushEntity(const FngKey &key, const FngValue &value);
    // decimals is clamped to 0..6.
    bool pushEntity(const FngKey &key, double value, int decimals);
    bool updateEntities(const char *jsonPayload);
    // Publish every value this device knows about (the init announce plus anything
    // pushed since) in one batch. Call it after applying init at boot so the server
    // and the apps stop showing the pre-crash value. False when the batch could not
    // be sent (no topic yet, nothing known, or the payload would be truncated).
    bool reportAllEntities();
    EntityValue entity(const char *key);
    EntityValue entity(const Entity &entity);
    bool endSession();
    bool requestInit();
    // Ask for a QR for an amount: sets the amount to charge and sends the
    // request in one call. Digits only; the amount range belongs to the server,
    // so a range rejection arrives later as a failure code in onTerminalQR.
    // Returns nullptr once the
    // request is sent, otherwise a short literal reason to show the
    // operator ("amount is empty", "digits only", "amount too long",
    // "Failed to sent message").
    const char *setAmountTerminalQR(const FngText &amount);
    // Cancel the QR this device has open. It targets this device's own
    // transaction, so no request id is needed. The result arrives through the
    // existing onTerminalQR/onTerminalPaymentFailed callbacks on /c/{id}/qr
    // as st=canceled then st=idle (or a failure code).
    bool cancelTerminalQR();
    void onTerminalQR(TerminalQRCallbackFunction callback);
    void onTerminalPaymentFailed(TerminalQRCallbackFunction callback);
    LocationUpdate pushLocation();
    BatchState pushBatchEntities();
    void setFirmwareInfo(const char *version, const char *targetBoard, const char *targetModel);
    void setFirmwareInfo(const char *version);
    const char *getFirmwareVersion();
    const char *getFirmwareTargetBoard();
    const char *getFirmwareTargetModel();
    bool syncFirmwareInfo();
    void setOTABaseURL(const char *baseURL);
    // Required for OTA; use the public key paired with the backend signer.
    // keyId must match the backend's active signing key id. Its default expands
    // in the caller's translation unit, so FIRMNGIN_OTA_KEY_ID from the app's
    // keys.h is honoured when keys.h is included before firmngin.h ("default"
    // otherwise). A null, empty or over-long keyId clears the key: OTA is refused.
    void setOTAFirmwarePublicKey(const char *publicKeyPem, const char *keyId = FIRMNGIN_OTA_KEY_ID);
    // Register extra trusted OTA publisher keys by key_id for key rotation.
    // Copies up to FNG_OTA_MAX_TRUSTED_KEYS - 1 (3) extra keys; the default
    // setOTAFirmwarePublicKey() key always occupies one of the
    // FNG_OTA_MAX_TRUSTED_KEYS (4) total slots. Unknown key ids fail closed.
    void setOtaTrustedKeys(const OtaTrustedKey *keys, size_t count);
    void setEnableOTA(bool enabled = true);
    void enableOTA(bool enabled = true);
    bool checkOTA();
    bool performOTA();
    // The URL argument was never read; the server is set with setOTABaseURL().
    [[deprecated("performOTA() takes no URL: set the server with setOTABaseURL()")]]
    bool performOTA(const char *manifestUrl);
    void onOTAStatus(OTACallbackFunction callback);

    // Optional OTA health confirmation. Called on the confirmation path after the
    // grace period; return true only when the new firmware is actually healthy
    // (required init/sensors/connectivity done). False keeps the image pending so
    // the bootloader can revert. Never set: confirmation after 60s uptime as before.
    typedef bool (*OtaHealthCheck)(void *ctx);
    void setOtaHealthCheck(OtaHealthCheck check, void *ctx = nullptr);

    // Camera image upload
    typedef void (*UploadCallbackFunction)(const char *response);
    typedef void (*UploadErrorCallbackFunction)(int code, const char *message);
    bool uploadImage(const char *entityKey, uint8_t *data, size_t len, const char *contentType,
                     UploadCallbackFunction onSuccess = nullptr,
                     UploadErrorCallbackFunction onError = nullptr);

private:
    friend class BatchState;
    friend class ChildNode;
    friend class ChildCommand;
    std::atomic<bool> _gatewayEnabled{false};
    bool _gatewayOptOut = false;
    std::atomic<bool> _gatewaySynced{false};
    FngText _gatewaySession;
    FngText _gatewayRouteRequest;
    friend class FirmnginRadioGateway;
    fng_radio::GatewayBinding _radioBinding;
    bool _radioPairing = false;
    struct RadioCredential { FngText gateway, key; int64_t version; };
    const RadioCredential *_findRadioCredential(const FngText &id) const;
    std::map<FngText, RadioCredential> _radioCredentials;
    std::set<FngText> _nearbyChildren;
    uint32_t _radioSnapshotMs = 0;
    unsigned long _gatewayLastRequestMs = 0;
    uint32_t _gatewaySequence = 0;
    fng_gateway::Children _gatewayChildren; // also owns the current routes
    std::map<FngText, std::map<FngText, ChildCommandHandler>> _gatewayHandlers; // "" = onCommand()
    ChildCommandHandler _gatewayAnyCommand;
    void _gatewayAutoEnable();
    bool _gatewayPush(const FngText &id, FngText reading);
    bool _gatewaySendReading(const FngText &id, const FngText &reading);
    void _gatewayResolve(const fng_gateway::Outcome &outcome);
    ChildCommandHandler _gatewayFindHandler(const GatewayChildCommand &command) const;
    void _gatewayMaintain();
    std::map<FngText, uint32_t> _gatewayOnline;
    bool _gatewayChildReady(const FngText &id) const;
    std::map<FngText, GatewayChildCommand> _gatewayPending;
    std::map<FngText, int64_t> _gatewaySeen;
    GatewayRoutesCallback _gatewayRoutesCallback;
    GatewayCommandCallback _gatewayCommandCallback;
    bool _gatewayPublish(const char *suffix, const FngText &payload);
    FngText _gatewayEnvelope(const char *localDeviceId);
    bool _gatewayAck(const GatewayChildCommand &command, const char *result);
    bool _gatewayHandle(const FngText &topic, const FngText &payload);
    void _gatewayConnected();
    void _gatewayTick();
    const char *_deviceId;
    const char *_deviceKey;
    bool _identityLoaded = false;
    bool _runtimeIdentityConfigured = false;
    FngText _runtimeDeviceId;
    FngText _runtimeDeviceKey;
    FngText _runtimeClientCert;
    FngText _runtimePrivateKey;
    FngText _runtimeCaCert;
    FngText _runtimeServiceCaCert;
    FngText _runtimeDecryptor;
    FngText _apiBaseUrl = FIRMNGIN_API_BASE_URL;
    // Audio gateway base. A provisioning record may replace the whole stream URL
    // through _runtimeAudioStreamUrl; this is what the device falls back to.
    FngText _audioStreamBaseUrl = FIRMNGIN_AUDIO_STREAM_BASE_URL;
    FngText _runtimeAudioStreamUrl = "";
    FngText _runtimeAudioStreamToken = "";
    // Named audio outputs (multi-speaker). One WebSocket still carries every clip and
    // clips play sequentially, so the active sink switches at audio.start(entity_key)
    // and one playback FIFO serves them all.
    struct SpeakerSink
    {
        FngText key;
        FirmnginI2s i2s;
    };
    std::vector<SpeakerSink> _speakers;
    struct MicrophoneSource
    {
        FngText key;
        FirmnginI2s i2s;
    };
    std::vector<MicrophoneSource> _microphones;
    FngText _activeSinkKey;
    FirmnginI2s *_activeSink();
    bool _writeActiveSink(const uint8_t *data, size_t len);
    bool _anySinkReady() const;
    bool _hasAudioInterfaceConfigured() const;
    bool _debug;
    unsigned long _lastMQTTAttempt;

#if defined(ESP_PLATFORM)
    esp_mqtt_client_handle_t _mqtt = nullptr;
    bool _rxRetained[2] = {};
    std::atomic<bool> _mqttUp{false};
    std::atomic<bool> _mqttHelloPending{false};
    // Boot-scoped latch: platform MQTT session reached the server at least once.
    std::atomic<bool> _mqttServerReached{false};
    FngText _mqttWillTopic;
    QueueHandle_t _mqttInbox = nullptr;
    SemaphoreHandle_t _mqttLock = nullptr;
    char *_rxTopic[2] = {};
    uint8_t *_rxData[2] = {};
    int _rxFilled[2] = {};
    int _rxTotal[2] = {};

    esp_mqtt_client_handle_t _userMqtt = nullptr;
    volatile bool _userMqttUp = false;
    bool _userMqttTls = true;
    FngText _userMqttHost;
    FngText _userMqttClientId;
    FngText _userMqttUser;
    FngText _userMqttPass;
    FngText _userMqttWillTopic;
    FngText _userMqttWillMsg;
    FngText _userMqttCa;
    uint16_t _userMqttPort = 0;
    MqttMessageHandler _userMqttCallback;
    struct UserMqttSub
    {
        FngText topic;
        int qos;
    };
    std::vector<UserMqttSub> _userMqttSubs;
#endif
    uint16_t _userMqttBufferSize = FIRMNGIN_MQTT_CLIENT_DEFAULT_BUFFER_SIZE;
    bool _userMqttInsecure = false;

    // Message stats & monitoring
    volatile uint32_t _msgDroppedCount = 0;
    volatile uint32_t _msgPlatformReconnects = 0;
    volatile uint32_t _msgUserReconnects = 0;
    unsigned long _msgLastReconnectMs = 0;
    unsigned long _msgReconnectBackoff = 5000;
    const unsigned long _msgReconnectBackoffMin = 5000;
    const unsigned long _msgReconnectBackoffMax = 60000;

    FngText _mqttServer;
    int _mqttPort;
    bool _mqttNoTls = (FIRMNGIN_NO_TLS != 0);
    bool _insecure = false;
    bool _securityReady = false;
    bool _reportEntityCommands = true;
    bool _e2eeEnabled = false;
    uint8_t _e2eeKeyBytes[32] = {0};
    uint8_t _e2eeKeyLen = 0;
    FngText _firmwareVersion = FIRMNGIN_FIRMWARE_VERSION;
    FngText _firmwareTargetBoard = FIRMNGIN_FIRMWARE_TARGET_BOARD;
    FngText _firmwareTargetModel = FIRMNGIN_FIRMWARE_TARGET_MODEL;
    FngText _lastSyncedFirmwareVersion;
    FngText _topicUpdateEntity;
    FngText _topicUpdateEntities;
    unsigned long _ntpSyncStartMs = 0;
    bool _ntpSynced = false;

    // Persistent offline queue state (LITTLEFS circular buffer)
    bool _queueEnabled = false;
    uint16_t _queueCapacity = FNG_QUEUE_DEFAULT_CAPACITY;
    // loop() reconnect pacing: per instance, so two Firmngin objects never share it.
    unsigned long _reconnectAttemptMs = 0;
    unsigned long _reconnectBackoffMs = 2000UL;
    uint16_t _queueHead = 0;
    uint16_t _queueTail = 0;
    uint16_t _queueCount = 0;
    bool _queueFileReady = false;
    unsigned long _lastQueueDrainMs = 0;
    bool _otaEnabled = true;
    FngText _otaBaseUrl = FIRMNGIN_OTA_BASE_URL;
    FngText _otaFirmwareID;
    FngText _otaFirmwareSHA256;
#if defined(FIRMNGIN_HAS_OTA_FIRMWARE_PUBLIC_KEY)
    FngText _otaFirmwarePublicKey = OTA_FIRMWARE_PUBLIC_KEY;
#else
    FngText _otaFirmwarePublicKey;
#endif
    FngText _otaFirmwareKeyId = FIRMNGIN_OTA_KEY_ID;
    FngText _otaTrustedKeyIds[FNG_OTA_MAX_EXTRA_TRUSTED_KEYS];
    FngText _otaTrustedKeyPems[FNG_OTA_MAX_EXTRA_TRUSTED_KEYS];
    size_t _otaTrustedKeyCount = 0;
    FngText _otaFirmwareVersion;

    // OTA boot rollback tracking (NVS via Preferences)
    bool _otaRollbackReady = false;
    bool _otaRollbackPending = false;
    int _otaRollbackBootCount = 0;
    FngText _otaLastOkVersion;
    uint32_t _otaPendingPartition = 0;
    uint32_t _otaSecurityVersion = 0;      // NVS "sec_ver": durable, raised only after confirmation
    uint32_t _otaNextSecurityVersion = 0;  // NVS "sec_next": candidate value while pending
    bool _otaConfirmMarked = false;        // NVS "sec_ok": mark_app_valid attempted for candidate
    bool _otaImagePendingVerify = false;   // running partition state == ESP_OTA_IMG_PENDING_VERIFY
    bool _otaImageConfirmed = false;       // running partition state == ESP_OTA_IMG_VALID
    bool _otaDeadlineReported = false;
    FngText _otaBootFirmwareID;
    unsigned long _otaBootReportRetryMs = 0;
    bool _otaRollbackMarkAttemptedThisBoot = false;
    bool _otaRollbackReportPublished = false;
    unsigned long _otaBootStartMs = 0;
    FngText _otaBootReportStatus;
    FngText _otaBootReportMessage;
    FngText _otaBootReportCode;
    bool _otaBootPendingReported = false;
    OtaHealthCheck _otaHealthCheck = nullptr;
    void *_otaHealthCtx = nullptr;
    unsigned long _otaHealthCheckMs = 0;
#if defined(ESP_PLATFORM)
    FngPrefs _otaPrefs;
#endif

    AudioChunkCallbackFunction _audioChunkCallback;
    AudioStreamEventCallbackFunction _audioEventCallback;
    bool _audioUsesBuiltinSink = false;
    // entity_key -> ON_AUDIO handler, so one device stream can serve several
    // audio_output entities.
    std::map<FngText, AudioStreamEventCallbackFunction> _audioEntityCallbacks;
    // I2S configured + not yet connected: loop() opens the stream once the clock is
    // synced. Cleared on connect and by closeAudioStream().
    bool _audioAutoConnect = false;
    unsigned long _audioAutoConnectAtMs = 0;
    // Set once an init frame has been parsed: without a provisioned URL the stream
    // waits for it instead of guessing the derived path.
    bool _deviceInitReceived = false;
#if defined(ESP_PLATFORM)
    esp_websocket_client_handle_t _audioWs = nullptr;
    // Mono wire frames land here from the WebSocket task and leave from loop().
    // Enqueue is non-blocking: a full ring drops one frame so the WS task can still
    // read audio.flush on stop (blocking here deadlocks the socket).
    StreamBufferHandle_t _audioRx = nullptr;
    QueueHandle_t _audioEvents = nullptr;
    // WEBSOCKET_EVENT_DATA fires per transport read, so one 640-byte wire frame can
    // arrive as several chunks (payload_offset resets per read). These reassemble it
    // before the frame-aligned FIFO.
    uint8_t _audioPcmAccum[AUDIO_FRAME_BYTES * 2];
    uint16_t _audioPcmAccumLen = 0;
    // Bumped on flush/disconnect so a blocked enqueue aborts cleanly.
    volatile uint32_t _audioFlushGen = 0;
    // Binary frames are enqueued only while a clip is running (between audio.start
    // and audio.end). Cleared by flush/stop/disconnect so in-flight frames left in
    // TCP buffers after a stop are dropped instead of replaying the stopped clip.
    volatile bool _audioStreaming = false;
    // True after audio.end until loop() finishes draining the ring at full level.
    bool _audioEndPending = false;
    // The client keeps the config strings by pointer, so they must outlive init().
    FngText _audioUrl;
    FngText _audioHeaders;
    FngText _audioToken;
    uint8_t _audioBufferFrames = FNG_AUDIO_BUFFER_FRAMES;
    uint8_t _audioFramesPerLoop = FNG_AUDIO_FRAMES_PER_LOOP;
    uint16_t _audioWsBufferBytes = FNG_AUDIO_WS_BUFFER_BYTES;
    uint16_t _audioWsTaskStack = FNG_AUDIO_WS_TASK_STACK;
    bool _audioReconnectPending = false;
    bool _audioKeepAlive = false;
    unsigned long _audioReconnectAtMs = 0;
    char _audioEndDetail[AUDIO_DETAIL_MAX] = {};
    TaskHandle_t _audioInputTaskHandle = nullptr;
    volatile bool _audioInputRecording = false;
    // Written by the WebSocket task, read by the microphone task. The server flag is
    // set before the cancel flag, so a cancel caused by the server is never mistaken
    // for a local interruption. It stays set until the next capture starts.
    std::atomic<bool> _audioInputStopRequested{false};
    std::atomic<bool> _audioInputCancelRequested{false};
    std::atomic<bool> _audioInputServerError{false};
    MicrophoneSource *_activeMicrophone = nullptr;
    FngText _audioInputCaptureId;
#endif
    void _processAudio();
    void _tryAutoConnectAudio();
    void _applyAudioStreamUrl(const FngText &url);
    void _dispatchAudioEntity(const FirmnginAudioEventMessage &message);
    void _notifyAudioEvent(FirmnginAudioEvent event, const char *detail, const char *entityKey = nullptr);
    FngText _resolveAudioStreamUrl() const;
#if defined(ESP_PLATFORM)
    void _releaseAudioQueues();
    void _stopAudioWs();
    void _abortAudioClip();
    bool _enqueueAudioFrame(const uint8_t *frame, uint32_t flushGen);
    bool _buildAudioWsHeaders();
    bool _startAudioWsClient();
    bool _waitForAudioClock();
    bool _sendAudioInputControl(const char *type, const char *entityKey, const char *captureId);
    void _finishAudioInput(bool cancelled, bool serverEnded = false);
    void _runAudioInput();
    static void _audioInputTask(void *context);
    static void _audioWsEventHandler(void *handlerArgs, esp_event_base_t base, int32_t eventId, void *eventData);
#endif

    OTAAsyncState _otaAsyncState = OTA_ASYNC_IDLE;
    FirmnginOtaTransfer *_otaTransfer = nullptr;

    bool otaHTTPGet(const char *path, const char *queryParams, FngText &responseBody);

#if defined(ESP_PLATFORM)
    const char *_caCert = nullptr;
    const char *_clientCert = nullptr;
    const char *_privateKey = nullptr;
    bool _unsupportedFingerprint = false;
#endif

    std::map<FngText, StateCallbackFunction> _callbacks;
    VerificationCallbackFunction _verificationCallback;
    PaymentCallbackFunction _paymentsCallback;
    DispenseCallbackFunction _dispenseCallback;
    std::vector<TerminalQRCallbackFunction> _terminalQRCallbacks;
    std::vector<TerminalQRCallbackFunction> _terminalPaymentFailedCallbacks;
    uint32_t _terminalRequestSeq = 0;
    UsageCallbackFunction _usagesCallback;
    DeviceStateCallbackFunction _deviceStateCallback;
    InitCallbackFunction _initCallback;
    std::vector<VerificationCallbackFunction> _verificationCallbacks;
    std::vector<PaymentCallbackFunction> _paymentCallbacks;
    std::vector<DispenseCallbackFunction> _dispenseCallbacks;
    std::vector<UsageCallbackFunction> _usageCallbacks;
    std::vector<DeviceStateCallbackFunction> _deviceStateCallbacks;
    std::vector<InitCallbackFunction> _initCallbacks;
    std::map<FngText, EntityCommandCallbackFunction> _entityCallbacks;
    std::vector<EntityCommandCallbackFunction> _entityGlobalCallbacks;
    OTACallbackFunction _otaCallback;
    std::vector<OTACallbackFunction> _otaCallbacks;
    std::vector<ActiveSessionCallbackFunction> _activeSessionCallbacks;
    std::atomic<uint32_t> _mqttSession{0};
    FngEntityReaders _entityReaders;
    FngConnectSync _connectSync;
    FngText _applyingEntityKey;
    bool _sendEntityValue(const char *key, const char *value, bool queueable);
    std::map<FngText, FngText> _localEntityValues;
    // Keys the device changed locally this boot (rs command or pushEntity).
    // init snapshots and /rs/{pin} are different MQTT topics, so after a
    // reconnect an init generated BEFORE the command can be processed AFTER
    // it; a locally changed key must never regress to the init baseline, or
    // entity()/reportAllEntities() republish a pre-command value that
    // overwrites the newer server state.
    std::set<FngText> _locallyDirtyEntities;
    FngText _currentOrderId;
    FngText _merchantStatus;
    bool _sessionEndRequested = false;
    unsigned long _lastSessionEndAtMs = 0;
    bool _deferredCallbacksLoaded = false;
    std::vector<StateRegEntry> _stateCallbacks;

    void markLocalEntityValue(const FngText &key, const FngText &value);
    void _applyIdentity(const FirmnginIdentityRecord &identity);
    void _Debug(const char *message, bool newLine = true);
    void _Debug(const FngText &message, bool newLine = true);
    bool _networkReady() const;
    // CloudLog sink + per-loop counters. _cloudLogTopic lives as long as the
    // device does (built once in begin()); _cloudLogSent counts lines handed
    // to MQTT this loop() pass for cheap loop-level observability.
    bool _cloudLogSink(const char *line, unsigned long tsMs, void *user);
    void _cloudLogDrain();
    FngText _cloudLogTopic;
    size_t _cloudLogSent = 0;
    unsigned long _cloudLogLastAttemptMs = 0;
    // Health schedule, its storage source and the one report buffer. The wire
    // format lives in firmngin_health.cpp; the setting is the firmware's own, so
    // nothing here is persisted or restored.
    FngHealthScheduler _health;
    FirmnginHealthStorageSource _healthStorage;
    char _healthBuf[FNG_HEALTH_REPORT_MAX] = {};
    void _processHealth();
    bool _healthPublish(size_t length);
    bool _linkForced = false;       // linkUp() override active
    bool _linkForcedState = false;  // last linkUp() value
    bool _mqttIsConnected() const;
    bool _mqttIsStarted() const;
    bool _mqttPublish(const char *topic, const uint8_t *data, size_t len, bool retained);
    void _ensureMqttInbox();
    void _drainMqttInbox();
    void _mqttAfterConnect();
    void _mqttShutdown();
#if defined(ESP_PLATFORM)
    friend void firmnginMqttEvent(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);
    void _onMqttEvent(esp_mqtt_event_handle_t event);
    void _subscribePlatform();
    void _userMqttResubscribe();
    void _mqttPost(uint8_t which, const char *topic, const uint8_t *data, unsigned len);
    void _mqttRxReset(uint8_t which);
#endif
    bool connectServer();
    void _applyConnectOutputs(const FngText &payload, uint32_t receivedSession);
    void mqttCallback(char *path, uint8_t *payload, unsigned int length, uint32_t receivedSession);
    void syncTime();
    void setupLWT();
    uint64_t getTimestampMillis(); // Returns Unix epoch milliseconds, or 0 until system time is valid
    bool publishPayload(const char *path, const char *payload, bool retained = false);
    // queueable=false is for a sample that describes a moment: replaying it after
    // a reconnect would report history as the present (device health).
    bool _publishPayload(const char *path, const char *payload, bool retained, bool queueable);
    bool publishOTAStatus(const char *status, const char *message,
                          const char *artifactId = nullptr, int progressOverride = -1,
                          const char *failureCode = nullptr);
    const char *_activeServiceCACert() const;
    int normalizeOTAProgress(const char *status, const char *message);

    // Persistent queue helpers
    bool _initQueue();
    void _shutdownQueue();
    bool _enqueueToQueue(const char *topic, const uint8_t *payload, size_t payloadLen, bool retained);
    // corrupt=true only when the record itself is undecodable; a read error
    // leaves it false so the caller keeps the record for a later pass.
    bool _peekQueueHead(FngText &topic, FngText &payload, bool &retained, bool &corrupt);
    void _advanceQueueHead();
    void _drainQueue();
    bool _readQueueHeader(uint16_t &head, uint16_t &tail, uint16_t &count);
    bool _writeQueueHeader(uint16_t head, uint16_t tail, uint16_t count);
    void _resetQueueFile();
    void _processOTA();
    void _otaCleanup();
    void _otaRollbackSetup();
    void _otaRollbackLoop();
    bool _persistOtaRollbackState();
    bool _persistOtaBootReport();
    bool _clearOtaBootReport();
    int _otaRunningCandidatePartition() const;
    size_t _otaTrustedKeyList(OtaTrustedKey *out) const;
    void runActiveSessionHandlers();
    void setMerchantStatus(const FngText &status);
    void setCurrentOrder(const FngText &orderId);
    void clearCurrentSession();
};

inline bool BatchState::send()
{
    if (_instance == nullptr)
        return false;
    Firmngin *instance = _instance;
    _instance = nullptr;
    if (_child.length() > 0)
        return instance->_gatewayPush(_child, count() > 0 ? FngText(_builder.build()) : FngText()) && _complete;
    return instance->updateEntities(_builder.build()) && _complete;
}

inline BatchState::~BatchState()
{
    send();
}

#endif // FIRMNGINKIT_H
