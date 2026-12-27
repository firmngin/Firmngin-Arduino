#ifndef FNG_EVENT_H
#define FNG_EVENT_H

#include <functional>
#include <utility>
#include <vector>

// What on() can listen to. The order indexes STATE_NAMES in firmngin.cpp.
enum class FngEvent
{
    Payment,
    DeviceStatus,
    PendingPayment,
    PostpaidReady,
    MetadataOnPending,
    MetadataPostpaidReady,
    MetadataOnActiveService,
    MetadataOnExpired,
    MetadataOnSuccess,
    Init,
    DisplayPin,
    VerificationResult,
    UsageResponse,
    LimitExceeded,
    NearLimit,
    Verifications,
    Payments,
    Dispenses,
    Usages,
    Entities,
    ActiveSession
};

class Verifications;
class Payments;
class Dispenses;
class Usages;
class DeviceStates;
class Inits;
class EntityCommand;
class ActiveSession;

namespace fng_event
{
    inline FngEvent eventFor(Verifications *) { return FngEvent::Verifications; }
    inline FngEvent eventFor(Payments *) { return FngEvent::Payments; }
    inline FngEvent eventFor(Dispenses *) { return FngEvent::Dispenses; }
    inline FngEvent eventFor(Usages *) { return FngEvent::Usages; }
    inline FngEvent eventFor(DeviceStates *) { return FngEvent::DeviceStatus; }
    inline FngEvent eventFor(Inits *) { return FngEvent::Init; }
    inline FngEvent eventFor(EntityCommand *) { return FngEvent::Entities; }
    inline FngEvent eventFor(ActiveSession *) { return FngEvent::ActiveSession; }

    template <typename T, typename Callback>
    void bind(FngEvent event, std::function<void(T &)> &slot, Callback callback)
    {
        if (event == eventFor(static_cast<T *>(nullptr)))
            slot = std::move(callback);
    }

    template <typename T, typename Callback>
    void bind(FngEvent event, std::vector<std::function<void(T &)>> &handlers, Callback callback)
    {
        if (event == eventFor(static_cast<T *>(nullptr)))
            handlers.emplace_back(std::move(callback));
    }
}

#endif // FNG_EVENT_H
