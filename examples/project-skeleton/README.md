# FemtoKVM operator project skeleton

This is a **starting point you copy out of the platform repo**, not a project to
edit in place. The platform repo (`femtokvm`) is a dependency; your project tree
is the product.

## Use it

```bash
cp -r examples/project-skeleton ~/my-femtokvm-project
cd ~/my-femtokvm-project
git init            # your project, your private git, your secrets
```

Then edit `femtokvm-project.json`:

- set `platform` to the relative or absolute path of your `femtokvm` checkout;
- set `platform_ref` to the platform commit you build against
  (`git:<commit>`, `version:<tag>`, or `sha256:<artifact-hash>`).

Create and build an instance from your project:

```bash
cd /path/to/femtokvm
make init-instance     PROJECT=~/my-femtokvm-project INSTANCE=my-s3 TEMPLATE=vostro-14-5480 MODE=release
make validate-config   PROJECT=~/my-femtokvm-project INSTANCE=my-s3
make build-instance    PROJECT=~/my-femtokvm-project INSTANCE=my-s3
```

## Increment-1 limitations

- Recipes resolve from the platform **official** catalog only. Community and
  private catalogs are not yet supported; a manifest that lists one is rejected.
- `recipes.lock` is written next to each `instance.json` (no separate
  `locks_path` yet).
- Keep secrets out of this tree and out of git — see `docs/INSTANCE_CONFIG.md`.
