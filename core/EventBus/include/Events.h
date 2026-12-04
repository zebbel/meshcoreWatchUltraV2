#pragma once

#include <variant>
#include "events/HardwareEvents.h"
#include "events/MeshCoreEvents.h"
#include "events/ServiceEvents.h"
#include "events/UIEvents.h"
#include "events/SystemEvents.h"

namespace events {
    // Register new event types here; definitions never include layer implementation headers.
    using Event = std::variant<
        ButtonPressed, ButtonReleased,
        TouchPressed, TouchMoved, TouchReleased,
        WristTilt,
        ChargerConnected, ChargerDisconnected,
        PowerKeyShortPressed,
        MessageReceived, MessageInboxChanged,
        GpsFixAcquired, GpsFixLost,
        SystemReady, MeshCoreReady,
        MeshCoreStateChanged, MeshCoreDataChanged, MeshCoreCommandCompleted, GpsStatusChanged,
        ButtonLongPressed, MotionStatusChanged, BluetoothLinkChanged, ButtonShortPressed, BootLongPressed
    >;
}
