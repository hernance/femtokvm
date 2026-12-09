# Solutions catalog

Each file is one solution: a named problem FemtoKVM solves, the firmware capabilities
it requires, and the operator playbook to execute it.

Search starts here. Filter by field:

```bash
grep -l "tier: 0" knowledge/solutions/       # all Tier-0 solutions
grep -l "validated: true" knowledge/solutions/
grep -rn "dell/vostro" knowledge/solutions/  # solutions tested on a specific device
```

## Solutions

| ID | Problem | Tier | Validated |
|---|---|---|---|
| [f1-boot-error-bypass](f1-boot-error-bypass.md) | POST error blocks unattended boot | 0 | yes |
| [lan-rescue-network-down](lan-rescue-network-down.md) | OS up, network unreachable | 1 | yes |
| [see-screen-camera](see-screen-camera.md) | Blind replay cannot tell which screen is showing | — | no (idea; prototype outside this repo) |
