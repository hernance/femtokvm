# Devices Catalog

This directory is the stable hardware catalog for the project.

## Layout

```text
knowledge/devices/
├── README.md
└── <brand>/
    └── <model>/
        ├── DEVICE.md
        ├── bios/
        ├── profiles/
        ├── run-reports/
        └── serial.json
```

## Rules

- Keep this tree clean and versioned.
- Put model-specific facts, calibration notes, and profiles here.
- Keep secrets, host-local state, and per-user overrides out of Git.
- Put per-user overlays in local, untracked files, not in the catalog.

## First archived device

- Dell Vostro 14-5480
