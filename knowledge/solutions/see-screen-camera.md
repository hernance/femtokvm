---
id: see-screen-camera
problem: Blind replay cannot tell which screen the target is showing
tier: ~
capabilities: []
recipe: ~
device_models: []
validated: false
evidence: ~
status: idea — prototype outside this repo, to be published in the coming days
---

# see-screen-camera

FemtoKVM is blind by design: it replays known keys at known times. "See" is the next step:
read what the target's screen shows, so an operator or an agent can pick the next keystroke
instead of replaying a fixed script.

## What exists today (outside this repo)

A sibling prototype ran on a **Waveshare ESP32-S3-ETH-CAM-KIT** (ESP32-S3R8 with 8 MB octal
PSRAM, OV2640 camera, wired Ethernet). The board sits in front of the monitor and plugs into
the target's USB:

- an HTTP endpoint returns an on-demand JPEG snapshot of the screen;
- another endpoint takes keystrokes and key combos, sent to the target as USB HID;
- Ethernet gives a channel that does not depend on the target's network.

It completed one end-to-end recovery on real hardware (2026-09-05): an agent read the frame
and chose the keys.

## Why it is not in this repo yet

The prototype has no authentication and accepts free-text typing. That conflicts with this
repo's defaults (key injection off unless enabled per device, no free text). It needs an
ARM/session model like LAN rescue's before it comes in.

Open questions: OV2640 text legibility at BIOS resolutions, exposure banding against 60 Hz
panels, and whether a vision model classifies screen state reliably from its JPEGs.

## A lighter path: ParetoVGA (early idea)

Instead of pixels, read the VGA signal itself: H-sync and V-sync timing, later one RGB
channel through a comparator, summarized into a small signature. The goal is to recognize a
handful of known boot screens (setup, boot menu, POST prompt, login console) with no camera
and no video capture, and to answer UNKNOWN when two signatures are too close. A sync bench
for the ESP32-S3 DevKitC is written; it has not been measured on a real signal yet.

## Want it?

We plan to publish the camera prototype in the coming days. If you want it sooner, or want
to try ParetoVGA on your hardware, open an issue at
https://github.com/hernance/femtokvm/issues and say what machine you would use it on.
