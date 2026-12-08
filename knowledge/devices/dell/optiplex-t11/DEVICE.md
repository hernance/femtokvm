# Dell OptiPlex "T11"

candidate_score: unvalidated — no silicon test yet.

## What this device is

The wake target of the `t11-optiplex-wol` instance: a Dell OptiPlex on the same LAN as a
mains-powered Waveshare ESP32-S3-Zero running the WoL-only build (`capability.wol`, no
LAN-rescue, F1 injection disabled — the mandatory keystroke engine is compiled in but idle). The FemtoKVM node reaches it **only** over Ethernet, by
sending a bounded Wake-on-LAN magic-packet burst from `POST /v1/wake`.

**This is NOT an HID-injection target.** There is no USB link between the ESP32 and the
OptiPlex, `f1_enabled` is false in the instance config, and the node never enumerates as a
keyboard (`enum_timeout_ms: 0` disables the NO_ENUM timeout). Nothing in this record should be
read as a POST-bypass or keystroke capability.

Confirmation model: a `202` from `/v1/wake` proves the datagrams were transmitted, not that the
OptiPlex booted. Host state is verified out of band (SSH/Tailscale).

## TODO — to be filled from the physical unit

- [ ] **Exact OptiPlex model and generation** (e.g. 3070 / 5070 / 7010 micro/SFF/MT) and BIOS
      version. "T11" is the lab name, not a Dell model.
- [ ] **MAC address of the wired NIC** — the value that goes in `wol_target_mac`. WoL matches on
      the NIC that stays powered in S5, which may not be the MAC printed on a dock or USB adapter.
- [ ] **BIOS setting that enables Wake-on-LAN from S5** — exact menu path and value (Dell usually
      exposes `Power Management → Wake on LAN/WLAN`, options LAN Only / LAN with PXE Boot, plus
      `Deep Sleep Control` which must be **disabled** or S5 wake never arms). Record whether the
      OS-side driver setting ("Allow this device to wake the computer" / `ethtool -s <if> wol g`)
      also had to be set, since Linux can clear the NIC WoL flag on shutdown.
- [ ] **Broadcast behavior of the AP/switch on the path** — whether `255.255.255.255` is actually
      propagated to the OptiPlex segment, or whether the directed subnet broadcast (e.g.
      `192.0.2.255`) is required in `wol_broadcast_ip`. Relevant because the ESP32 sends via
      `WiFiUDP` without `begin()`, which does not set `SO_BROADCAST`.
- [ ] **Silicon validation of the WoL send** — date, firmware version, `packets_sent` reported by
      `/v1/wake`, whether the OptiPlex actually powered on, and from which power state (S5 after
      clean shutdown vs. after AC loss). Until this is recorded, the whole path is untested.
