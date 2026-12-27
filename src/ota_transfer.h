#ifndef FNG_OTA_TRANSFER_H
#define FNG_OTA_TRANSFER_H

#include "ota_manifest.h"
#include "ota_progress.h"
#include <esp_ota_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <atomic>

struct FirmnginOtaRequest
{
    FngText baseUrl, deviceId, deviceKey;
    FngText ca, clientCert, privateKey, publisherKey;
    FngText publisherKeyId;
    FngText board, model, currentVersion;
    FirmnginOtaManifest firmware;
    // Extra trusted keys (beyond the default publisherKey above); copied so
    // the worker owns its snapshot. Total keys incl. default <= 4.
    FngText trustedKeyIds[FNG_OTA_MAX_EXTRA_TRUSTED_KEYS];
    FngText trustedKeyPems[FNG_OTA_MAX_EXTRA_TRUSTED_KEYS];
    size_t trustedKeyCount = 0;
    uint32_t securityVersion = 0;
    bool insecure = false;
    bool clientAuth = false;
};

struct FirmnginOtaEvent
{
    enum Kind { Status, Ready, Failed, UpToDate } kind = Status;
    OTAAsyncState state = OTA_ASYNC_DOWNLOADING;
    char status[16] = {};
    char message[160] = {};
    char failureCode[24] = {};
    char firmwareId[37] = {};
    uint32_t securityVersion = 0;
    int progress = -1;
    const esp_partition_t *partition = nullptr;
};

bool fng_ota_public_key_valid(const FngText &pem);

// Verifies a v2 manifest signature: RSA PKCS#1 v1.5 SHA-256 over the exact
// manifest_canonical bytes, signature decoded from standard padded Base64.
bool fng_ota_verify_manifest_signature(const char *publicKeyPem, const FngText &canonical,
                                       const FngText &signatureBase64);

// Device signature of an OTA GET: HMAC-SHA256 over deviceId.timestamp.GET.path,
// the canonical string firmnginbe verifies.
FngText fng_ota_signature(const char *deviceId, const char *deviceKey, const char *path,
                              unsigned long timestamp);

// One task owns all transfer resources. Only fixed-size event copies cross back
// to Firmngin::loop(); the worker never calls application code or selects boot.
struct FirmnginOtaTransfer
{
    explicit FirmnginOtaTransfer(const FirmnginOtaRequest &request);
    ~FirmnginOtaTransfer();
    FirmnginOtaTransfer(const FirmnginOtaTransfer &) = delete;
    FirmnginOtaTransfer &operator=(const FirmnginOtaTransfer &) = delete;
    bool start();
    bool poll(FirmnginOtaEvent &event);

private:
    FirmnginOtaRequest request_;
    QueueHandle_t events_ = nullptr;
    SemaphoreHandle_t done_ = nullptr;
    std::atomic<bool> cancelled_{false};
    bool started_ = false;
    TaskHandle_t owner_ = nullptr;
    FngText error_;
    const char *errorCode_ = nullptr;
    bool noUpdate_ = false;
    uint32_t acceptedSecurityVersion_ = 0;
    const esp_partition_t *partition_ = nullptr;
    static void task(void *context);
    bool execute();
    bool send(FirmnginOtaEvent::Kind kind, const char *status, const char *message,
              OTAAsyncState state = OTA_ASYNC_DOWNLOADING, int progress = -1,
              const char *failureCode = nullptr);
};

#endif
