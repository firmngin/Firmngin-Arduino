#include "firmngin.h"
#include "hmac.h"
#include "http_response.h"
#include "ota_manifest.h"
#include "ota_status.h"
#include "ota_transfer.h"
#include <new>
#if defined(ESP_PLATFORM)
#include <esp_chip_info.h>
#include <esp_idf_version.h>
#include <esp_ota_ops.h>
#if defined(__has_include)
#if __has_include(<esp_bootloader_desc.h>)
#include <esp_bootloader_desc.h>
#define FNG_OTA_HAS_BOOTLOADER_DESC 1
#endif
#endif
#endif
#ifndef FNG_OTA_HAS_BOOTLOADER_DESC
#define FNG_OTA_HAS_BOOTLOADER_DESC 0
#endif

namespace
{
#if defined(ESP_PLATFORM)
const char *otaChipModelName(esp_chip_model_t model)
{
    // Enum values are the ABI-stable esp_chip_model_t esptool ids.
    switch (static_cast<int>(model))
    {
    case 1: return "ESP32";
    case 2: return "ESP32-S2";
    case 5: return "ESP32-C3";
    case 6: return "ESP32-H2";
    case 9: return "ESP32-S3";
    case 12: return "ESP32-C2";
    case 13: return "ESP32-C6";
    case 16: return "ESP32-H2";
    case 18: return "ESP32-P4";
    case 20: return "ESP32-C61";
    case 23: return "ESP32-C5";
    case 25: return "ESP32-H21";
    case 28: return "ESP32-H4";
    case 999: return "POSIX";
    default: return "ESP32";
    }
}

void otaCollectInventory(char *slot, size_t slotCap, char *hardware, size_t hardwareCap,
                         char *bootloader, size_t bootloaderCap)
{
    slot[0] = hardware[0] = bootloader[0] = '\0';
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running != nullptr && running->label != nullptr)
        fng_ota_copy_bounded(slot, slotCap, running->label);
    esp_chip_info_t info;
    memset(&info, 0, sizeof(info));
    esp_chip_info(&info);
    snprintf(hardware, hardwareCap, "%s rev%u", otaChipModelName(info.model),
             static_cast<unsigned>(info.revision));
#if FNG_OTA_HAS_BOOTLOADER_DESC
    esp_bootloader_desc_t desc;
    memset(&desc, 0, sizeof(desc));
    if (esp_ota_get_bootloader_description(nullptr, &desc) == ESP_OK && desc.idf_ver[0] != '\0')
    {
        char idf[sizeof(desc.idf_ver) + 1];
        memcpy(idf, desc.idf_ver, sizeof(desc.idf_ver));
        idf[sizeof(desc.idf_ver)] = '\0';
        fng_ota_copy_bounded(bootloader, bootloaderCap, idf);
        return;
    }
#endif
    snprintf(bootloader, bootloaderCap, "IDF %d.%d.%d", ESP_IDF_VERSION_MAJOR,
             ESP_IDF_VERSION_MINOR, ESP_IDF_VERSION_PATCH);
}
#endif
}

void Firmngin::setOTABaseURL(const char *baseURL)
{
    _otaBaseUrl = baseURL != nullptr ? baseURL : "";
}

void Firmngin::setOTAFirmwarePublicKey(const char *publicKeyPem, const char *keyId)
{
    _otaFirmwareKeyId = keyId != nullptr ? keyId : "";
    // Fail closed: never trust the PEM under an id the caller did not name.
    const bool keyIdValid = _otaFirmwareKeyId.length() > 0 &&
                            _otaFirmwareKeyId.length() <= FNG_OTA_TRUSTED_KEY_ID_MAX;
    _otaFirmwarePublicKey = keyIdValid && publicKeyPem != nullptr ? publicKeyPem : "";
}

void Firmngin::setOtaTrustedKeys(const OtaTrustedKey *keys, size_t count)
{
    _otaTrustedKeyCount = 0;
    for (size_t i = 0; i < FNG_OTA_MAX_EXTRA_TRUSTED_KEYS; ++i)
    {
        _otaTrustedKeyIds[i] = "";
        _otaTrustedKeyPems[i] = "";
    }
    if (keys == nullptr || count == 0)
        return;
    for (size_t i = 0; i < count && _otaTrustedKeyCount < FNG_OTA_MAX_EXTRA_TRUSTED_KEYS; ++i)
    {
        if (keys[i].keyId == nullptr || keys[i].publicKeyPem == nullptr)
            continue;
        const FngText keyId(keys[i].keyId);
        const FngText pem(keys[i].publicKeyPem);
        if (keyId.length() == 0 || keyId.length() > FNG_OTA_TRUSTED_KEY_ID_MAX ||
            pem.length() == 0 || pem.length() > FNG_OTA_TRUSTED_KEY_PEM_MAX)
            continue;
        _otaTrustedKeyIds[_otaTrustedKeyCount] = keyId;
        _otaTrustedKeyPems[_otaTrustedKeyCount] = pem;
        ++_otaTrustedKeyCount;
    }
}

size_t Firmngin::_otaTrustedKeyList(OtaTrustedKey *out) const
{
    if (out == nullptr)
        return 0;
    size_t count = 0;
    out[count].keyId = _otaFirmwareKeyId.c_str();
    out[count].publicKeyPem = _otaFirmwarePublicKey.c_str();
    ++count;
    for (size_t i = 0; i < _otaTrustedKeyCount && count < FNG_OTA_MAX_TRUSTED_KEYS; ++i)
    {
        out[count].keyId = _otaTrustedKeyIds[i].c_str();
        out[count].publicKeyPem = _otaTrustedKeyPems[i].c_str();
        ++count;
    }
    return count;
}

void Firmngin::setEnableOTA(bool enabled) { _otaEnabled = enabled; }
void Firmngin::enableOTA(bool enabled) { setEnableOTA(enabled); }

void Firmngin::setOtaHealthCheck(OtaHealthCheck check, void *ctx)
{
    _otaHealthCheck = check;
    _otaHealthCtx = ctx;
}

bool Firmngin::otaHTTPGet(const char *path, const char *queryParams, FngText &responseBody)
{
    FngText fullPath = path;
    if (queryParams != nullptr && queryParams[0] != '\0')
        fullPath += FngText("?") + queryParams;
    const FngText url = _otaBaseUrl + fullPath;
    if (!fng_startsWith(url, "https://"))
    {
        publishOTAStatus("failed", "OTA requires HTTPS");
        return false;
    }
    const char *ca = _activeServiceCACert();
    const char *securityError = fng_http_security_error(_insecure, ca != nullptr,
                                                            fng_http_insecure_supported());
    if (securityError != nullptr)
    {
        publishOTAStatus("failed", securityError);
        return false;
    }
    auto config = fng_http_config(url.c_str(), ca, _clientCert, _privateKey, _insecure);
    config.disable_auto_redirect = true;
    auto client = esp_http_client_init(&config);
    if (!client)
    {
        publishOTAStatus("failed", "Manifest HTTP client initialization failed", nullptr, -1,
                         FNG_OTA_CODE_HTTP_ERROR);
        return false;
    }
    const unsigned long timestamp = time(nullptr);
    char ts[24];
    snprintf(ts, sizeof(ts), "%lu", timestamp);
    const FngText signature = fng_ota_signature(_deviceId, _deviceKey, fullPath.c_str(), timestamp);
    const bool opened =
        esp_http_client_set_header(client, "X-Device-ID", _deviceId) == ESP_OK &&
        esp_http_client_set_header(client, "X-Device-Timestamp", ts) == ESP_OK &&
        esp_http_client_set_header(client, "X-Device-Signature", signature.c_str()) == ESP_OK &&
        esp_http_client_set_header(client, "Accept", "application/json") == ESP_OK &&
        esp_http_client_open(client, 0) == ESP_OK &&
        esp_http_client_fetch_headers(client) >= 0 &&
        esp_http_client_get_status_code(client) == 200;
    bool ok = false;
    if (opened)
    {
        ok = fng_read_http_body(
            [client](char *data, size_t capacity) { return esp_http_client_read(client, data, capacity); },
            [client]() { return esp_http_client_is_complete_data_received(client); },
            responseBody, 2048) == FirmnginHttpBodyResult::Complete;
    }
    esp_http_client_cleanup(client);
    if (!ok)
        publishOTAStatus("failed", "Manifest request failed or response incomplete/too large", nullptr,
                         -1, FNG_OTA_CODE_HTTP_ERROR);
    return ok;
}

bool Firmngin::checkOTA()
{
    // Explicit metadata checks are synchronous; performOTA never calls this from
    // the loop. Its worker fetches a manifest when no cached artifact is present.
    if (_otaTransfer != nullptr || !_otaEnabled)
        return false;
    if (!fng_ota_public_key_valid(_otaFirmwarePublicKey))
    {
        publishOTAStatus("failed", "OTA publisher verification key is missing or invalid", nullptr, -1,
                         FNG_OTA_CODE_KEY_UNTRUSTED);
        return false;
    }
    FngText path;
    if (!fng_ota_manifest_path(_firmwareTargetBoard, _firmwareTargetModel, _firmwareVersion,
                               _otaSecurityVersion, path))
    {
        publishOTAStatus("failed", "OTA manifest query is too long");
        return false;
    }
    publishOTAStatus("checking", "Requesting manifest");
    FngText body;
    if (!otaHTTPGet(path.c_str(), nullptr, body)) return false;
    FirmnginOtaManifest manifest;
    FirmnginOtaManifestV2 v2;
    const auto v2Result = fng_parse_ota_manifest_v2(body, v2);
    if (v2Result == FirmnginOtaManifestV2Parse::Invalid)
    {
        publishOTAStatus("failed", FNG_OTA_ERR_MANIFEST_INVALID, nullptr, -1,
                         FNG_OTA_CODE_HASH_MISMATCH);
        return false;
    }
    if (v2Result == FirmnginOtaManifestV2Parse::Parsed)
    {
        OtaTrustedKey trusted[FNG_OTA_MAX_TRUSTED_KEYS];
        const size_t trustedCount = _otaTrustedKeyList(trusted);
        const char *verification = fng_ota_verify_manifest_v2(
            v2, trusted, trustedCount, _firmwareTargetBoard, _firmwareTargetModel,
            _otaSecurityVersion, fng_ota_verify_manifest_signature, manifest);
        if (verification != nullptr)
        {
            const char *code = fng_ota_failure_code_for_verification(verification);
            publishOTAStatus("failed", verification, nullptr, -1, code[0] != '\0' ? code : nullptr);
            return false;
        }
    }
    else
    {
        const auto result = fng_parse_ota_manifest(body, manifest);
        if (result == FirmnginOtaManifestResult::Invalid)
        {
            // Leave the previously accepted firmware identity untouched.
            publishOTAStatus("failed", "Manifest fields are missing or invalid");
            return false;
        }
        if (result == FirmnginOtaManifestResult::UpToDate)
        {
            _otaFirmwareID = manifest.id;
            _otaFirmwareVersion = manifest.version;
            _otaFirmwareSHA256 = manifest.sha256;
            publishOTAStatus("uptodate", "No update available");
            return true;
        }
    }
    _otaFirmwareID = manifest.id;
    _otaFirmwareVersion = manifest.version;
    _otaFirmwareSHA256 = manifest.sha256;
    const FngText message = FngText("Update available: ") + manifest.version;
    publishOTAStatus("available", message.c_str());
    return true;
}

bool Firmngin::performOTA(const char *manifestUrl)
{
    (void)manifestUrl; // Never used: the server comes from setOTABaseURL().
    return performOTA();
}

bool Firmngin::performOTA()
{
    if (_otaTransfer != nullptr || !fng_ota_can_start(_otaAsyncState))
        return false;
    if (!_securityReady)
    {
        publishOTAStatus("failed", "Call begin() successfully before starting OTA");
        return false;
    }
    if (!_otaEnabled)
    {
        publishOTAStatus("disabled", "OTA is not enabled");
        return false;
    }
    const char *failure = nullptr;
    const char *failureCode = nullptr;
    const char *ca = _activeServiceCACert();
    if (!fng_startsWith(_otaBaseUrl, "https://")) failure = "OTA requires HTTPS";
    else if (!fng_ota_public_key_valid(_otaFirmwarePublicKey))
    {
        failure = "OTA publisher verification key is missing or invalid";
        failureCode = FNG_OTA_CODE_KEY_UNTRUSTED;
    }
    else if (_otaRollbackPending) failure = "Previous OTA boot confirmation is still pending";
    else failure = fng_http_security_error(_insecure, ca != nullptr, fng_http_insecure_supported());
    if (failure != nullptr)
    {
        publishOTAStatus("failed", failure, nullptr, -1, failureCode);
        return false;
    }
    if (!_clearOtaBootReport())
    {
        publishOTAStatus("failed", "Previous OTA boot report could not be cleared", nullptr, -1,
                         FNG_OTA_CODE_FLASH_WRITE);
        return false;
    }
    FirmnginOtaRequest request;
    request.baseUrl = _otaBaseUrl;
    request.deviceId = _deviceId;
    request.deviceKey = _deviceKey;
    request.ca = ca != nullptr ? ca : "";
    request.clientCert = _clientCert != nullptr ? _clientCert : "";
    request.privateKey = _privateKey != nullptr ? _privateKey : "";
    request.publisherKey = _otaFirmwarePublicKey;
    request.publisherKeyId = _otaFirmwareKeyId;
    request.board = _firmwareTargetBoard;
    request.model = _firmwareTargetModel;
    request.currentVersion = _firmwareVersion;
    request.firmware.id = _otaFirmwareID;
    request.firmware.version = _otaFirmwareVersion;
    request.firmware.sha256 = _otaFirmwareSHA256;
    request.securityVersion = _otaSecurityVersion;
    request.trustedKeyCount = 0;
    for (size_t i = 0; i < _otaTrustedKeyCount && i < FNG_OTA_MAX_EXTRA_TRUSTED_KEYS; ++i)
    {
        request.trustedKeyIds[i] = _otaTrustedKeyIds[i];
        request.trustedKeyPems[i] = _otaTrustedKeyPems[i];
        ++request.trustedKeyCount;
    }
    request.insecure = _insecure;
    request.clientAuth = _clientCert != nullptr || _privateKey != nullptr;
    _otaTransfer = new (std::nothrow) FirmnginOtaTransfer(request);
    if (!_otaTransfer || !_otaTransfer->start())
    {
        _otaCleanup();
        publishOTAStatus("failed", "OTA worker allocation failed");
        return false;
    }
    _otaAsyncState = OTA_ASYNC_DOWNLOADING;
    return true; // Accepted: all network and flash I/O now belongs to the worker.
}

void Firmngin::_processOTA()
{
    if (!_otaTransfer) return;
    FirmnginOtaEvent event;
    for (int i = 0; i < 8 && _otaTransfer->poll(event); ++i)
    {
        if (event.kind == FirmnginOtaEvent::Status)
        {
            _otaAsyncState = event.state;
            _otaFirmwareID = event.firmwareId;
            publishOTAStatus(event.status, event.message, event.firmwareId, event.progress);
            continue;
        }
        // A terminal event is emitted only after all transfer I/O has unwound.
        delete _otaTransfer;
        _otaTransfer = nullptr;
        if (event.kind == FirmnginOtaEvent::Failed || event.kind == FirmnginOtaEvent::UpToDate)
        {
            _otaAsyncState = event.kind == FirmnginOtaEvent::Failed ? OTA_ASYNC_FAILED : OTA_ASYNC_IDLE;
            _otaFirmwareID = "";
            publishOTAStatus(event.status, event.message, event.firmwareId, -1,
                             event.failureCode[0] != '\0' ? event.failureCode : nullptr);
            return; // A callback may start a new transfer; do not touch it here.
        }
        _otaAsyncState = OTA_ASYNC_INSTALLING;
        _otaFirmwareID = event.firmwareId;
        const esp_partition_t *candidatePartition = event.partition;
        if (!candidatePartition)
        {
            _otaCleanup();
            publishOTAStatus("failed", "OTA target partition is unavailable", nullptr, -1,
                             FNG_OTA_CODE_NO_SPACE);
            _otaFirmwareID = "";
            return;
        }
        publishOTAStatus("installing", "Installing verified firmware");
        const bool previousRollbackPending = _otaRollbackPending;
        const int previousRollbackBootCount = _otaRollbackBootCount;
        const uint32_t previousPendingPartition = _otaPendingPartition;
        const FngText previousBootFirmwareID = _otaBootFirmwareID;
        const uint32_t previousSecurityVersion = _otaSecurityVersion;
        const uint32_t previousNextSecurityVersion = _otaNextSecurityVersion;
        const bool previousConfirmMarked = _otaConfirmMarked;
        _otaPendingPartition = candidatePartition->address;
        _otaBootFirmwareID = _otaFirmwareID;
        _otaRollbackPending = true;
        _otaRollbackBootCount = 0;
        // Stage the candidate security version with the rollback intent; the
        // durable sec_ver is raised only after mark_app_valid succeeds.
        _otaNextSecurityVersion = event.securityVersion;
        _otaConfirmMarked = false;
        // The worker never selects boot. Persist the rollback intent first.
        if (!_persistOtaRollbackState())
        {
            _otaRollbackPending = previousRollbackPending;
            _otaRollbackBootCount = previousRollbackBootCount;
            _otaPendingPartition = previousPendingPartition;
            _otaBootFirmwareID = previousBootFirmwareID;
            _otaSecurityVersion = previousSecurityVersion;
            _otaNextSecurityVersion = previousNextSecurityVersion;
            _otaConfirmMarked = previousConfirmMarked;
            _otaCleanup();
            publishOTAStatus("failed", "Rollback state could not be saved", nullptr, -1,
                             FNG_OTA_CODE_FLASH_WRITE);
            _otaFirmwareID = "";
            return;
        }
        if (esp_ota_set_boot_partition(candidatePartition) != ESP_OK)
        {
            _otaRollbackPending = previousRollbackPending;
            _otaRollbackBootCount = previousRollbackBootCount;
            _otaPendingPartition = previousPendingPartition;
            _otaBootFirmwareID = previousBootFirmwareID;
            _otaSecurityVersion = previousSecurityVersion;
            _otaNextSecurityVersion = previousNextSecurityVersion;
            _otaConfirmMarked = previousConfirmMarked;
            if (!_persistOtaRollbackState())
                _Debug("OTA rollback: failed to restore state after boot partition error");
            _otaCleanup();
            publishOTAStatus("failed", "OTA target partition is unavailable", nullptr, -1,
                             FNG_OTA_CODE_NO_SPACE);
            _otaFirmwareID = "";
            return;
        }
        publishOTAStatus("installed", "Firmware installed");
        publishOTAStatus("rebooting", "Rebooting device");
        _otaFirmwareID = "";
        fng_delay_ms(500);
        fng_restart();
        return;
    }
}

void Firmngin::_otaCleanup()
{
    delete _otaTransfer;
    _otaTransfer = nullptr;
    _otaAsyncState = OTA_ASYNC_FAILED;
}

void Firmngin::onOTAStatus(OTACallbackFunction callback) { _otaCallback = callback; }
int Firmngin::normalizeOTAProgress(const char *status, const char *message)
{
    return fng_normalize_ota_progress(status, message);
}

bool Firmngin::publishOTAStatus(const char *status, const char *message,
                                const char *artifactId, int progressOverride,
                                const char *failureCode)
{
    // Snapshot before calling application code: callbacks may start another OTA.
    const FngText firmwareId = artifactId != nullptr ? artifactId : _otaFirmwareID;
    const char *statusText = status != nullptr ? status : "";
    const char *messageText = message != nullptr ? message : "";
    if (_debug) _Debug(FngText("OTA status: ") + statusText + " - " + messageText);
    if (_otaCallback) _otaCallback(status, message);
    for (const auto &callback : _otaCallbacks)
        if (callback) callback(status, message);
    char buffer[1024], progress[8], detail[128], code[24];
    char slot[FNG_OTA_SLOT_MAX + 1] = "", hardware[FNG_OTA_HW_REVISION_MAX + 1] = "";
    char bootloader[FNG_OTA_BOOTLOADER_MAX + 1] = "";
    char confirmed[FNG_OTA_CONFIRMED_VERSION_MAX + 1] = "";
#if defined(ESP_PLATFORM)
    otaCollectInventory(slot, sizeof(slot), hardware, sizeof(hardware), bootloader, sizeof(bootloader));
    fng_ota_copy_bounded(confirmed, sizeof(confirmed),
                         fng_ota_confirmed_version(_otaLastOkVersion.c_str(), _firmwareVersion.c_str(),
                                                   _otaRollbackPending));
#endif
    fng_json::ArrayBuilder builder(buffer, sizeof(buffer));
    builder.reset();
    builder.add("ots", statusText);
    const int percent = progressOverride >= 0 ? progressOverride :
        (strcmp(statusText, "downloading") == 0 ? 0 : normalizeOTAProgress(statusText, messageText));
    snprintf(progress, sizeof(progress), "%d", percent);
    builder.add("otp", progress);
    if (firmwareId.length()) builder.add("ofd", firmwareId.c_str());
    if (failureCode != nullptr && failureCode[0] != '\0')
    {
        fng_ota_copy_bounded(code, sizeof(code), failureCode);
        builder.add("otc", code);
    }
    if (slot[0] != '\0') builder.add("oslot", slot);
    if (hardware[0] != '\0') builder.add("ohw", hardware);
    if (bootloader[0] != '\0') builder.add("obl", bootloader);
    if (confirmed[0] != '\0') builder.add("oconf", confirmed);
    snprintf(detail, sizeof(detail), "%s", messageText);
    builder.add("ota_message", detail);
    return updateEntities(builder.build());
}
