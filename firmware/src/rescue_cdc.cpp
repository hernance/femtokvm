#include "rescue_cdc.h"
#include "feature_config.h"

#if FEMTOK_CAP_LAN_RESCUE

#include "USB.h"
#include "USBCDC.h"
#include "cdc_arm_gate.h"

static USBCDC SerialCDC;

static void onUsbEvent(void*, esp_event_base_t base, int32_t id, void* data) {
    if (base != ARDUINO_USB_CDC_EVENTS) return;
    if (id != ARDUINO_USB_CDC_LINE_STATE_EVENT) return;
    const auto* event = static_cast<arduino_usb_cdc_event_data_t*>(data);
    cdc_arm_gate::on_line_state(event->line_state.dtr);
}

void rescue_cdc::begin() {
    SerialCDC.begin();
    SerialCDC.onEvent(onUsbEvent);
}

void rescue_cdc::tick() {
    cdc_arm_gate::tick(SerialCDC);
}

#endif
