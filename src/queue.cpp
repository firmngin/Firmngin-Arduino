#include "firmngin.h"
#include "queue_format.h"
#include "fng_fs.h"

void Firmngin::setQueueEnabled(bool enabled)
{
    _queueEnabled = enabled;
    if (enabled && !_queueFileReady)
    {
        if (!_initQueue())
        {
            _Debug("queue: init failed, persistent queue disabled", true);
        }
    }
}

void Firmngin::setMaxQueueEntries(uint16_t maxEntries)
{
    if (_queueFileReady)
    {
        _Debug("queue: cannot resize after init; call before setQueueEnabled()", true);
        return;
    }
    if (maxEntries < FNG_QUEUE_MIN_CAPACITY)
        maxEntries = FNG_QUEUE_MIN_CAPACITY;
    if (maxEntries > FNG_QUEUE_MAX_CAPACITY)
        maxEntries = FNG_QUEUE_MAX_CAPACITY;
    _queueCapacity = maxEntries;
}

uint16_t Firmngin::getQueueSize() const
{
    return _queueCount;
}

void Firmngin::clearQueue()
{
    if (!_queueFileReady)
        return;
    _queueHead = 0;
    _queueTail = 0;
    _queueCount = 0;
    _writeQueueHeader(0, 0, 0);
    _Debug("queue: cleared", true);
}

bool Firmngin::_initQueue()
{
#if defined(ESP_PLATFORM)
    if (_queueFileReady)
        return true;

    if (!fng_fs_mount())
    {
        _Debug("queue: LITTLEFS mount failed", true);
        return false;
    }

    if (!fng_fs_file_exists(fng_fs_path(FNG_QUEUE_FILE_NAME).c_str()))
    {
        _resetQueueFile();
        _queueFileReady = true;
        if (_debug)
        {
            _Debug(FngText("queue: created file, capacity=") + FngText(_queueCapacity), true);
        }
        return true;
    }

    uint16_t head, tail, count;
    if (!_readQueueHeader(head, tail, count))
    {
        _Debug("queue: file corrupt, recreating", true);
        remove(fng_fs_path(FNG_QUEUE_FILE_NAME).c_str());
        _resetQueueFile();
        _queueFileReady = true;
        return true;
    }

    _queueHead = head;
    _queueTail = tail;
    _queueCount = count;
    _queueFileReady = true;

    if (_debug)
    {
        _Debug(FngText("queue: loaded, count=") + FngText(_queueCount) + "/" + FngText(_queueCapacity), true);
    }
    return true;
#else
    return false;
#endif
}

void Firmngin::_shutdownQueue()
{
    _queueFileReady = false;
#if defined(ESP_PLATFORM)
    fng_fs_unmount();
#endif
}

void Firmngin::_resetQueueFile()
{
    _queueHead = 0;
    _queueTail = 0;
    _queueCount = 0;

#if defined(ESP_PLATFORM)
    FILE *f = fopen(fng_fs_path(FNG_QUEUE_FILE_NAME).c_str(), "w");
    if (f == nullptr)
        return;

    size_t fileSize = FNG_QUEUE_HEADER_SIZE + (size_t)_queueCapacity * FNG_QUEUE_RECORD_SIZE;
    uint8_t zero[64] = {0};
    size_t remaining = fileSize;
    while (remaining > 0)
    {
        size_t chunk = remaining > sizeof(zero) ? sizeof(zero) : remaining;
        if (fwrite(zero, 1, chunk, f) != chunk)
            break;
        remaining -= chunk;
    }
    fclose(f);

    _writeQueueHeader(0, 0, 0);
#endif
}

bool Firmngin::_readQueueHeader(uint16_t &head, uint16_t &tail, uint16_t &count)
{
#if defined(ESP_PLATFORM)
    FILE *f = fopen(fng_fs_path(FNG_QUEUE_FILE_NAME).c_str(), "r");
    if (f == nullptr)
        return false;
    bool ok = true;
    uint8_t hdr[FNG_QUEUE_HEADER_SIZE];
    if (fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr))
        ok = false;
    fclose(f);
    if (!ok)
        return false;

    return fng_queue_decode_header(hdr, FNG_QUEUE_HEADER_SIZE, _queueCapacity, &head, &tail, &count);
#else
    return false;
#endif
}

bool Firmngin::_writeQueueHeader(uint16_t head, uint16_t tail, uint16_t count)
{
#if defined(ESP_PLATFORM)
    FILE *f = fopen(fng_fs_path(FNG_QUEUE_FILE_NAME).c_str(), "r+");
    if (f == nullptr)
        return false;
    uint8_t hdr[FNG_QUEUE_HEADER_SIZE];
    if (!fng_queue_encode_header(hdr, sizeof(hdr), head, tail, count))
    {
        fclose(f);
        return false;
    }

    const size_t wrote = fwrite(hdr, 1, FNG_QUEUE_HEADER_SIZE, f);
    fclose(f);
    return wrote == FNG_QUEUE_HEADER_SIZE;
#else
    return false;
#endif
}

bool Firmngin::_enqueueToQueue(const char *topic, const uint8_t *payload, size_t payloadLen, bool retained)
{
#if defined(ESP_PLATFORM)
    if (!_queueFileReady || topic == nullptr || payload == nullptr)
        return false;

    // Pack before evicting: a message that cannot be stored (topic or payload
    // over the record limit) must not push out an older queued message.
    uint8_t record[FNG_QUEUE_RECORD_SIZE];
    if (!fng_queue_pack_record(record, sizeof(record), topic, payload, payloadLen, retained))
    {
        _Debug("queue: message exceeds record limits, not queued", true);
        return false;
    }

    // Full queue: head == tail, so the new record overwrites the oldest slot.
    uint16_t head = _queueHead;
    uint16_t count = _queueCount;
    const bool evicts = count >= _queueCapacity;
    if (evicts)
    {
        head = (head + 1) % _queueCapacity;
        count--;
    }
    const uint16_t newTail = (_queueTail + 1) % _queueCapacity;
    const uint16_t newCount = count + 1;

    uint8_t hdr[FNG_QUEUE_HEADER_SIZE];
    if (!fng_queue_encode_header(hdr, sizeof(hdr), head, newTail, newCount))
        return false;

    // One open for both writes. Record first, header second: the header is the
    // commit point, so until it lands the old state stays authoritative.
    const size_t recordOffset = fng_queue_record_file_offset(_queueTail, FNG_QUEUE_HEADER_SIZE, FNG_QUEUE_RECORD_SIZE);
    FILE *f = fopen(fng_fs_path(FNG_QUEUE_FILE_NAME).c_str(), "r+");
    if (f == nullptr)
        return false;
    const bool ok = fseek(f, static_cast<long>(recordOffset), SEEK_SET) == 0 &&
                    fwrite(record, 1, FNG_QUEUE_RECORD_SIZE, f) == FNG_QUEUE_RECORD_SIZE &&
                    fseek(f, 0, SEEK_SET) == 0 &&
                    fwrite(hdr, 1, FNG_QUEUE_HEADER_SIZE, f) == FNG_QUEUE_HEADER_SIZE;
    fclose(f);
    if (!ok)
        return false;

    if (evicts)
        _Debug("queue: full, dropped oldest", true);
    _queueHead = head;
    _queueTail = newTail;
    _queueCount = newCount;
    return true;
#else
    return false;
#endif
}

bool Firmngin::_peekQueueHead(FngText &topic, FngText &payload, bool &retained, bool &corrupt)
{
    corrupt = false;
#if defined(ESP_PLATFORM)
    if (!_queueFileReady || _queueCount == 0)
        return false;

    size_t recordOffset = fng_queue_record_file_offset(_queueHead, FNG_QUEUE_HEADER_SIZE, FNG_QUEUE_RECORD_SIZE);
    FILE *f = fopen(fng_fs_path(FNG_QUEUE_FILE_NAME).c_str(), "r");
    if (f == nullptr)
        return false;
    if (fseek(f, static_cast<long>(recordOffset), SEEK_SET) != 0)
    {
        fclose(f);
        return false;
    }

    uint8_t record[FNG_QUEUE_RECORD_SIZE];
    if (fread(record, 1, sizeof(record), f) != sizeof(record))
    {
        fclose(f);
        return false;
    }
    fclose(f);

    char topicBuf[FNG_QUEUE_TOPIC_MAX + 1];
    char payloadBuf[FNG_QUEUE_PAYLOAD_MAX + 1];
    uint16_t payloadLen = 0;
    if (!fng_queue_unpack_record(record, sizeof(record), topicBuf, sizeof(topicBuf), payloadBuf, sizeof(payloadBuf), &payloadLen, &retained))
    {
        corrupt = true;
        return false;
    }

    topic = FngText(topicBuf);
    payload = FngText(payloadBuf);
    return true;
#else
    return false;
#endif
}

// In memory only: the caller persists the header at its own cadence.
void Firmngin::_advanceQueueHead()
{
    if (_queueCount == 0)
        return;
    _queueHead = (_queueHead + 1) % _queueCapacity;
    _queueCount--;
}

void Firmngin::_drainQueue()
{
    if (!_queueEnabled || !_queueFileReady)
        return;
    if (!_mqttIsConnected())
        return;
    if (_queueCount == 0)
    {
        _lastQueueDrainMs = fng_now_ms();
        return;
    }

    unsigned long now = fng_now_ms();
    if (_lastQueueDrainMs != 0 && (now - _lastQueueDrainMs) < FNG_QUEUE_DRAIN_INTERVAL_MS)
        return;
    _lastQueueDrainMs = now;

    uint16_t toDrain = _queueCount;
    uint16_t drained = 0;
    uint16_t failed = 0;
    uint16_t unpersisted = 0;

    while (drained + failed < toDrain)
    {
        FngText topic, payload;
        bool retained = false;
        bool corrupt = false;
        if (!_peekQueueHead(topic, payload, retained, corrupt))
        {
            // A read error keeps the record for the next pass; only a record that
            // cannot be decoded is discarded.
            if (!corrupt)
                break;
            _advanceQueueHead();
            failed++;
        }
        else
        {
            bool ok = _mqttPublish(topic.c_str(), reinterpret_cast<const uint8_t *>(payload.c_str()), payload.length(), retained);
            if (!ok)
                break;
            _advanceQueueHead();
            drained++;
        }

        if (++unpersisted >= FNG_QUEUE_HEADER_PERSIST_EVERY)
        {
            _writeQueueHeader(_queueHead, _queueTail, _queueCount);
            unpersisted = 0;
        }
    }

    if (unpersisted > 0)
        _writeQueueHeader(_queueHead, _queueTail, _queueCount);

    if (_debug && (drained > 0 || failed > 0))
    {
        _Debug(FngText("queue: drained=") + FngText(drained) + ", dropped_corrupt=" + FngText(failed), true);
    }
}
