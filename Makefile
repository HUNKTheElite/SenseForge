# SenseForge build. `make` builds Linux test/sim binaries; `make win` cross-compiles the Windows app + plugin.
CORE = src/core/dualsense.cpp src/core/trigger_effects.cpp src/core/haptic_synth.cpp src/core/waveforms.cpp \
       src/core/game_state.cpp src/core/feedback_engine.cpp src/core/profile.cpp src/core/settings_menus.cpp \
       src/core/scenarios.cpp src/core/audio_haptics.cpp src/core/user_settings.cpp src/core/update_info.cpp \
       src/core/controller_probe.cpp
UI = src/ui/app_ui.cpp src/ui/assets.cpp third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp \
     third_party/imgui/imgui_tables.cpp third_party/imgui/imgui_widgets.cpp
UIFLAGS = -Ithird_party/imgui -Ithird_party -DIMGUI_DISABLE_OBSOLETE_FUNCTIONS
IMWIN = third_party/imgui/imgui_impl_win32.cpp third_party/imgui/imgui_impl_dx11.cpp
ADAPT = src/adapters/telemetry_adapters.cpp src/adapters/audio_analyzer.cpp
CXXFLAGS = -std=c++17 -O2 -Wall -Wextra -Wno-missing-field-initializers
WINCXX = x86_64-w64-mingw32-g++-posix
WINFLAGS = $(CXXFLAGS) -static -s -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00
WINLIBS = -lsetupapi -lcfgmgr32 -lhid -lole32 -loleaut32 -luuid -lavrt -lws2_32 -lcomctl32 -lgdi32 -luser32 -lshell32 -lwinmm

all: build/linux/tests build/linux/senseforge-sim

build/linux/tests: $(CORE) $(ADAPT) tests/tests.cpp
	@mkdir -p build/linux
	g++ $(CXXFLAGS) -o $@ $(CORE) $(ADAPT) tests/tests.cpp -lpthread

build/linux/senseforge-sim: $(CORE) src/tools/simulate.cpp
	@mkdir -p build/linux
	g++ $(CXXFLAGS) -o $@ $(CORE) src/tools/simulate.cpp -lpthread

build/linux/ui_preview: $(CORE) $(UI) src/tools/ui_preview.cpp src/ui/*.h
	@mkdir -p build/linux
	g++ $(CXXFLAGS) $(UIFLAGS) -w -o $@ $(CORE) $(UI) src/tools/ui_preview.cpp -lpthread

test: build/linux/tests
	./build/linux/tests

win: build/win/SenseForge.exe build/win/senseforge-sim.exe build/win/tests.exe

build/win/SenseForge.exe: $(CORE) $(ADAPT) src/platform/win/win_platform.cpp src/app/*.cpp src/app/*.h src/ui/*.h $(UI) $(IMWIN) build/win/app.res.o
	@mkdir -p build/win
	$(WINCXX) $(WINFLAGS) -mwindows -municode -o $@ $(CORE) $(ADAPT) src/platform/win/win_platform.cpp src/app/*.cpp $(UI) $(IMWIN) $(UIFLAGS) -DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD build/win/app.res.o $(WINLIBS) -ld3d11 -ldxgi -ld3dcompiler_47 -ldwmapi -lwinhttp $(EXTRA)

build/win/app.res.o: src/app/app.rc src/app/app.manifest src/app/app.ico
	@mkdir -p build/win
	x86_64-w64-mingw32-windres -I src/app src/app/app.rc -O coff -o $@

build/win/senseforge-sim.exe: $(CORE) src/tools/simulate.cpp
	@mkdir -p build/win
	$(WINCXX) $(WINFLAGS) -o $@ $(CORE) src/tools/simulate.cpp

# Runs the real controller code against a stand-in device (Windows or Wine).
build/win/hid_test.exe: tests/win_hid_test.cpp src/platform/win/win_platform.* $(CORE)
	@mkdir -p build/win
	$(WINCXX) $(WINFLAGS) -Wno-cast-function-type -o $@ $(CORE) tests/win_hid_test.cpp $(WINLIBS)

build/win/tests.exe: $(CORE) $(ADAPT) tests/tests.cpp
	@mkdir -p build/win
	$(WINCXX) $(WINFLAGS) -o $@ $(CORE) $(ADAPT) tests/tests.cpp -lws2_32

VERSION = $(shell sed -n 's/.*SF_VERSION "\(.*\)"/\1/p' src/core/version.h)
# The zip people download and the updater installs.
package: win test
	rm -rf dist && mkdir -p dist/SenseForge/licenses
	cp build/win/SenseForge.exe README.md THIRD_PARTY.md dist/SenseForge/
	cp -r profiles docs dist/SenseForge/
	cd dist/SenseForge/profiles && sha256sum *.ini | sed 's/ [ *]/ /' > shipped.txt
	cp third_party/imgui/LICENSE.txt dist/SenseForge/licenses/imgui.txt
	cp assets/fonts/RedHat-OFL.txt dist/SenseForge/licenses/
	cp assets/fonts/Lucide-LICENSE.txt dist/SenseForge/licenses/Lucide.txt
	cd dist && zip -qr SenseForge-$(VERSION)-win64.zip SenseForge

clean:
	rm -rf build
