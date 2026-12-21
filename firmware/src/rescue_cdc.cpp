#include "rescue_cdc.h"
#include "feature_config.h"

#if FEMTOK_CAP_LAN_RESCUE

#include "USB.h"
#include "USBCDC.h"
#include "cdc_arm_gate.h"

static USBCDC SerialCDC;

#if FEMTOK_RESCUE_DISK
#include "USBMSC.h"
#include "femtokvm_disk.h"

static USBMSC disk;

static void begin_disk() {
    constexpr uint32_t sector = 512;
    disk.vendorID("FemtoKVM");
    disk.productID("Linux Rescue");
    disk.productRevision("1.0");
    disk.onRead([](uint32_t lba, uint32_t offset, void* out, uint32_t size) -> int32_t {
        const uint64_t pos = uint64_t(lba) * sector + offset;
        if (pos + size > sizeof(rescue_image)) return -1;
        memcpy(out, rescue_image + pos, size);
        return size;
    });
    disk.onWrite([](uint32_t, uint32_t, uint8_t*, uint32_t) -> int32_t { return -1; });
    disk.isWritable(false);
    disk.mediaPresent(disk.begin(sizeof(rescue_image) / sector, sector));
}
#endif

static void onUsbEvent(void*, esp_event_base_t base, int32_t id, void* data) {
    if (base != ARDUINO_USB_CDC_EVENTS) return;
    if (id != ARDUINO_USB_CDC_LINE_STATE_EVENT) return;
    const auto* event = static_cast<arduino_usb_cdc_event_data_t*>(data);
    cdc_arm_gate::on_line_state(event->line_state.dtr);
}

void rescue_cdc::begin() {
#if FEMTOK_RESCUE_DISK
    begin_disk();
#endif
    SerialCDC.begin();
    SerialCDC.onEvent(onUsbEvent);
}

void rescue_cdc::tick() {
    cdc_arm_gate::tick(SerialCDC);
}

#endif
