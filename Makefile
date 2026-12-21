PYTHON ?= python3
PIO ?= pio
INSTANCE ?= vostro-14-5480-bench-01
TEMPLATE ?= blank
MODE ?= release
PORT ?=
PROJECT ?=
HOST ?=
# Resolve PROJECT to an absolute path once, from the repo-root cwd. The pio
# pre-script runs after `cd firmware`, so a relative PROJECT would otherwise
# resolve differently there than in the CLI/BOARD shellout below.
PROJECT_ABS := $(abspath $(PROJECT))
PROJECT_ARG := $(if $(PROJECT_ABS),--project $(PROJECT_ABS),)
INSTANCE_DIR := $(if $(PROJECT_ABS),$(PROJECT_ABS)/instances/$(INSTANCE),instances/$(INSTANCE))
BOARD := $(shell $(PYTHON) -c 'import json; print(json.load(open("$(INSTANCE_DIR)/instance.json"))["board"])' 2>/dev/null)
UPLOAD_PORT_ARG := $(if $(PORT),--upload-port $(PORT),)

# Canonical CI gate (fast, ~30s warm): python tools tests (discovery),
# every instance validation, native unity tests. Agents must run this
# before every push (see AGENTS.md); tools/hooks/pre-push enforces it.
CI_INSTANCES := $(notdir $(patsubst %/,%,$(wildcard instances/*/)))

.PHONY: init-instance menuconfig validate-config lock-recipes materialize-instance
.PHONY: build-instance flash-instance test-config install-target bootstrap-target
.PHONY: ci require-pio validate-instances native-tests verify-builds install-hooks
.PHONY: shell-lint

require-pio:
	@if ! command -v "$(PIO)" >/dev/null 2>&1; then \
		if [ -x "$$HOME/.platformio/penv/bin/pio" ]; then \
			echo "NOTE: PIO not on PATH, using $$HOME/.platformio/penv/bin/pio"; \
		else \
			echo "ERROR: PlatformIO not found (PIO=$(PIO), ~/.platformio/penv/bin/pio). Install it: pip install platformio"; \
			exit 127; \
		fi; \
	fi

# Resolve pio: PATH first, then the standard PlatformIO venv location.
PIO_RESOLVED := $(shell command -v $(PIO) 2>/dev/null || echo $$HOME/.platformio/penv/bin/pio)

test-config:
	PYTHONPATH=. $(PYTHON) -m unittest discover -s tools -t . -p 'test_*.py'

validate-instances:
	@for instance in $(CI_INSTANCES); do \
		echo "==> validate instance: $$instance"; \
		$(MAKE) --no-print-directory validate-config INSTANCE="$$instance" || exit $$?; \
	done

native-tests: require-pio
	cd firmware && FEMTOK_INSTANCE=vostro-14-5480-bench-01 $(PIO_RESOLVED) test -e native

ci: test-config validate-instances native-tests shell-lint

# Syntax-check every shell tool + hook so a typo can't ship. Skip non-shell
# extensionless tools (femtokvm-syslog, femtokvm-wol are Python) via shebang.
shell-lint:
	@for f in tools/femtokvm-* tools/*.sh tools/hooks/pre-push; do \
		[ -f "$$f" ] || continue; \
		head -1 "$$f" | grep -qE '^#!.*(bash|/sh|zsh|dash|ksh)' || continue; \
		bash -n "$$f" || { echo "shell syntax error in $$f"; exit 1; }; \
	done
	@echo "shell syntax OK"

# Release gate: build every instance (they cover materially distinct
# package/recipe combinations, not just boards). No hardware required.
verify-builds: require-pio
	@for instance in $(CI_INSTANCES); do \
		echo "==> build instance: $$instance"; \
		$(MAKE) --no-print-directory build-instance INSTANCE="$$instance" PIO="$(PIO_RESOLVED)" || exit $$?; \
	done

# Activate the repo-versioned pre-push hook (runs `make ci` before push).
install-hooks:
	git config core.hooksPath tools/hooks
	@echo "hooks installed: pre-push now runs 'make ci' (requires make + pio; see AGENTS.md 'Agent CI gates')"

init-instance:
	$(PYTHON) tools/femtokvm_config.py init $(PROJECT_ARG) --instance $(INSTANCE) --template $(TEMPLATE) --build-mode $(MODE)

menuconfig:
	$(PYTHON) tools/femtokvm_config.py menuconfig $(PROJECT_ARG) --instance $(INSTANCE)

validate-config:
	$(PYTHON) tools/femtokvm_config.py validate $(PROJECT_ARG) --instance $(INSTANCE)

lock-recipes:
	$(PYTHON) tools/femtokvm_config.py lock $(PROJECT_ARG) --instance $(INSTANCE)

materialize-instance: validate-config
	$(PYTHON) tools/femtokvm_config.py materialize $(PROJECT_ARG) --instance $(INSTANCE)

build-instance: materialize-instance
	cd firmware && FEMTOK_INSTANCE=$(INSTANCE) FEMTOK_PROJECT=$(PROJECT_ABS) $(PIO) run -e $(BOARD)
	$(PYTHON) tools/femtokvm_config.py validate $(PROJECT_ARG) --instance $(INSTANCE) --check-artifact

flash-instance: materialize-instance
	cd firmware && FEMTOK_INSTANCE=$(INSTANCE) FEMTOK_PROJECT=$(PROJECT_ABS) $(PIO) run -e $(BOARD) $(UPLOAD_PORT_ARG) -t uploadfs
	cd firmware && FEMTOK_INSTANCE=$(INSTANCE) FEMTOK_PROJECT=$(PROJECT_ABS) $(PIO) run -e $(BOARD) $(UPLOAD_PORT_ARG) -t upload

install-target:
	sudo tools/femtokvm-target-install --operator "$${SUDO_USER:-$${USER}}"

bootstrap-target:
	@[[ -n "$(HOST)" ]] || { echo "usage: make bootstrap-target HOST=<ssh-host>"; exit 1; }
	$(eval BDIR := /tmp/femtokvm-bootstrap-$(shell date +%s))
	ssh "$(HOST)" "mkdir -p $(BDIR)"
	scp tools/femtokvm-target-install tools/femtokvm-console-arm tools/femtokvm-deploy \
	    "$(HOST):$(BDIR)/"
	ssh -tt "$(HOST)" "sudo $(BDIR)/femtokvm-target-install --operator $${USER} && rm -rf $(BDIR)"
	@echo "bootstrap complete — verify with: ssh $(HOST) sudo femtokvm-console-arm status"

.PHONY: test-restore
test-restore: require-pio
	tools/test-restore.sh
