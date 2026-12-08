"""PlatformIO pre-script: apply the selected host-side instance configuration."""

Import("env")

import os
import sys
from pathlib import Path


ROOT = Path(env["PROJECT_DIR"]).resolve().parent
sys.path.insert(0, str(ROOT / "tools"))

from femtokvm_config import (
    ConfigError,
    apply_project,
    build_id,
    cpp_defines,
    load_instance,
    materialize,
)


project = os.environ.get("FEMTOK_PROJECT")
pio_env = env["PIOENV"]
default_instances = {
    "esp32-s3-zero": "vostro-14-5480-bench-01",
    "esp32-s3-devkitc-1": "vostro-14-5480-bench-01-s3-dev",
    "native": "vostro-14-5480-bench-01",
}
instance = os.environ.get("FEMTOK_INSTANCE", default_instances.get(pio_env, ""))
try:
    if not instance:
        raise ConfigError(
            f"FEMTOK_INSTANCE is required for PlatformIO environment {pio_env!r}"
        )
    apply_project(Path(project) if project else None)
    data_dir = materialize(instance)
    _, instance_config = load_instance(instance)
    if pio_env != "native" and instance_config["board"] != pio_env:
        raise ConfigError(
            f"instance {instance!r} targets board {instance_config['board']!r}, "
            f"not PlatformIO environment {pio_env!r}"
        )
    env.Replace(PROJECT_DATA_DIR=str(data_dir))
    defines = []
    for item in cpp_defines(instance):
        key, value = item.split("=", 1)
        defines.append((key, int(value)))
    env.Append(CPPDEFINES=defines)
    env.Append(CPPDEFINES=[("FEMTOK_BUILD_ID", env.StringifyMacro(build_id()))])
except ConfigError as exc:
    print(f"femtokvm instance configuration failed: {exc}")
    env.Exit(1)
