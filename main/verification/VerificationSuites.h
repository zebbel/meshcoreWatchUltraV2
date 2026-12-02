#pragma once
// Optional alternative Main entry point. Excluded from the ordinary build.
// This file is retained; live-sync injection hooks compile only in opt-in verification builds.
#include "core.h"
#include "hardware.h"
#include "MeshCoreApp.h"
#include "LiveSyncVerification.h"
#include "PacketPool.h"
#include "AdvertCache.h"
#include "MessageDelivery.h"
#include "MessageValidation.h"
#include "AdvancedFrames.h"
#include "ScopeSelection.h"
#include "ScopeTransportCode.h"
#include "BinaryRepository.h"
#include "CliPacket.h"
#include "TransientPeer.h"
#include "PacketDataQueue.h"
#include "CompanionDataFrames.h"
#include "MessageSyncIndex.h"
#include "MessageSyncFrame.h"
#include "MessageSyncSession.h"
#include "SigningSession.h"
#include "NativeCli.h"
#include "LifecyclePreparation.h"
#include "ResetJournal.h"
#include "ResetIdentity.h"
#include "BondLedger.h"
#include "AXP2101PowerOff.h"
#include "ProtocolInfo.h"
#include "TelemetryFrames.h"
#include "ReceiveDelay.h"
#include <helpers/BaseChatMesh.h>
#include <helpers/SimpleMeshTables.h>
#include "services.h"
#include "watch_ui.h"
#include "MeshIdentityStore.h"
#include "CryptoSupport.h"
#include "Scheduler.h"
#include "Bluetooth.h"
#include "AXP2101.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <cstring>
#include <cstdio>
#include <new>

namespace watch_verification {
    using namespace meshcore;
    struct AdvertResult {unsigned passed=0,failed=0;};
    AdvertResult verify_signed_adverts();
    AdvertResult verify_messages();
    AdvertResult verify_inbox();
    AdvertResult verify_sync();
    AdvertResult verify_advanced();
    AdvertResult verify_protocol();
    AdvertResult verify_scope();
    AdvertResult verify_data_helpers();
    AdvertResult verify_data_packets();
    AdvertResult verify_cli_helpers();
    AdvertResult verify_cli_packets();
    AdvertResult verify_local_services();
    AdvertResult verify_reset_services();
}
