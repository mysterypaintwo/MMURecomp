# Shortcuts for tools/build.py; see README.md.
#   make            build for this computer        make run       build and play
#   make macos | linux | windows | switch | switch2 | ps4 | ps5 | all
#   make dist       every platform, as archives in dist/
#   make clean      delete build/ (dist/ and game/ stay)
GAME   ?= game
PYTHON ?= python3
BUILD  := $(PYTHON) tools/build.py --game "$(GAME)"

.PHONY: native macos linux windows switch switch2 ps4 ps5 all run dist clean
native macos linux windows switch switch2 ps4 ps5 all:
	$(BUILD) $@
.DEFAULT_GOAL := native

run: native
	./build/native/mmu_recomp "$(GAME)"
dist:
	$(BUILD) all --package
clean:
	rm -rf build
