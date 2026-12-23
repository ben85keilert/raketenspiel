# Raketenspiel – Bauen und Testen
#
#   make          baut docs/sim.wasm.js (braucht clang++ und wasm-ld)
#   make test     übersetzt den Kern nativ, fährt die Physiktests und prüft das WebAssembly-Modul
#   make serve    startet einen lokalen Webserver auf Port 8000

CLANGXX ?= clang++
WASM_LD ?= wasm-ld
CXX     ?= g++
NODE    ?= node

WASM_CXXFLAGS = --target=wasm32 -std=c++17 -O2 -ffreestanding -fno-exceptions -fno-rtti \
                -fno-math-errno -fvisibility=hidden -Wall -Wextra
WASM_LDFLAGS  = --no-entry --strip-all -z stack-size=65536

.PHONY: all test test-native test-wasm serve clean

all: docs/sim.wasm.js

build:
	mkdir -p build

build/sim.o: src/sim.cpp src/sim.h | build
	$(CLANGXX) $(WASM_CXXFLAGS) -c $< -o $@

build/sim.wasm: build/sim.o
	$(WASM_LD) $(WASM_LDFLAGS) $< -o $@

# Das Modul wird als Base64 in eine Skriptdatei eingebettet. So läuft das Spiel
# auch, wenn docs/index.html direkt von der Platte geöffnet wird (file://).
docs/sim.wasm.js: build/sim.wasm
	printf '// Erzeugt von "make" aus src/sim.cpp – nicht von Hand ändern.\nconst SIM_WASM_BASE64 = "%s";\n' \
		"$$(base64 -w0 $<)" > $@

build/test_sim: tests/test_sim.cpp src/sim.cpp src/sim.h | build
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Isrc tests/test_sim.cpp src/sim.cpp -o $@ -lm

test-native: build/test_sim
	./build/test_sim

test-wasm: docs/sim.wasm.js
	$(NODE) tests/test_wasm.js

test: test-native test-wasm

serve:
	python3 -m http.server --directory docs 8000

clean:
	rm -rf build
