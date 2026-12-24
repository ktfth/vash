.PHONY: score
ifeq ($(OS),Windows_NT)
export MSYS2_ARG_CONV_EXCL := *
-include build/local.mk
WSL ?= wsl
score:
	$(WSL) --cd "$(CURDIR)" -- $(VASH_ENV) python3 -m tools.score
else
score:
	python3 -m tools.score
endif
