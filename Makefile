.PHONY: score
ifeq ($(OS),Windows_NT)
WSL ?= wsl
score:
	$(WSL) --cd "$(CURDIR)" -- python3 -m tools.score
else
score:
	python3 -m tools.score
endif
