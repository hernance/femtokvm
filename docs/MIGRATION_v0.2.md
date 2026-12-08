# Migrating an in-repo instance to an operator project (v0.1 → v0.2 increment 1)

In v0.1 your concrete instances lived inside the platform repo under
`instances/`. v0.2 moves them into a project tree you own and version yourself.
This guide covers increment 1: external instances resolved from the platform
**official** recipe catalog.

## 1. Create your project from the skeleton

```bash
cp -r /path/to/femtokvm/examples/project-skeleton ~/my-femtokvm-project
cd ~/my-femtokvm-project
git init
```

Edit `femtokvm-project.json`: set `platform` to your `femtokvm` checkout path
and `platform_ref` to the commit you build against.

## 2. Move your instance directories

For each instance you keep (example: `vostro-14-5480-bench-01`):

```bash
cp -r /path/to/femtokvm/instances/vostro-14-5480-bench-01 \
      ~/my-femtokvm-project/instances/
```

The instance files are unchanged: `instance.json`, `packages.config`,
`recipes.lock`, `secrets.example.json`. The instance id and board are unchanged.

## 3. Re-lock against the platform official catalog

`recipes.lock` records a platform-relative recipe path. After the catalog
relocation (`packages/recipes/official/...`) re-lock so hashes and paths match
your platform checkout:

```bash
cd /path/to/femtokvm
make lock-recipes     PROJECT=~/my-femtokvm-project INSTANCE=vostro-14-5480-bench-01
make validate-config  PROJECT=~/my-femtokvm-project INSTANCE=vostro-14-5480-bench-01
```

`validate-config` must exit 0. A hash mismatch means the lock still points at the
old `packages/recipes/dell/...` path — re-running `lock-recipes` fixes it.

## 4. Build from your project

```bash
make build-instance PROJECT=~/my-femtokvm-project INSTANCE=vostro-14-5480-bench-01
```

## 5. Remove the in-repo copy (optional)

Once the project build is validated, you may delete the in-repo `instances/<id>`
copy. Keep the platform repo's own example instances if you use them as
references.

## What is not covered yet (increment 2)

- private/community recipe catalogs inside your project;
- a separate `locks/` directory (`locks_path`);
- materialized-release / target-workspace separation and the matching
  `femtokvm-deploy` rework. Until then, `femtokvm-deploy` continues to operate on
  an in-repo checkout with in-repo instances.
