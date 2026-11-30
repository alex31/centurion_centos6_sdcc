ifneq ($(filter default undefined,$(origin CXX)),)
CXX := $(if $(shell command -v g++-15),g++-15,g++)
endif
CPPFLAGS ?=
CXXFLAGS ?= -O3 -flto -Wall -Wextra -Wpedantic
ARCHFLAGS ?= -march=native
ROOT := $(abspath ..)
OUT ?= $(ROOT)/build/out/emulator-cpp
FIRMWARE_JSON ?= $(ROOT)/build/out/emulator/firmware.json
PGO ?= auto
PGO_IMAGE ?= $(ROOT)/build/out/image/centos-apps.img
PGO_SPEC ?= $(ROOT)/swext/centurion-js/src/firmware-spec.json
PGO_DATA ?= $(abspath $(OUT))/pgo/data
PGO_INPUTS := $(shell if test -f "$(FIRMWARE_JSON)" && test -f "$(PGO_IMAGE)" && test -f "$(PGO_SPEC)" && test -f "$(ROOT)/tests/cpp-hawk-boot.cpp"; then echo available; fi)
ifeq ($(PGO),auto)
PGO_MODE := $(if $(PGO_INPUTS),use,off)
else ifeq ($(PGO),1)
ifeq ($(PGO_INPUTS),)
$(error PGO=1 requires FIRMWARE_JSON, PGO_IMAGE, PGO_SPEC and the parent training probe)
endif
PGO_MODE := use
else ifeq ($(PGO),0)
PGO_MODE := off
else ifeq ($(PGO),train)
PGO_MODE := train
else
$(error Expected PGO=auto, 1 or 0)
endif

ifeq ($(PGO_MODE),train)
CORE_PROFILE := -DCPU6_PGO -fno-optimize-sibling-calls -fprofile-update=atomic -fprofile-generate=%q{CPU6_PROFILE_DIR}
else ifeq ($(PGO_MODE),use)
CORE_PROFILE := -DCPU6_PGO -fprofile-use="$(PGO_DATA)" -Werror=missing-profile -Werror=coverage-mismatch
PROFILE_READY := $(PGO_DATA)/ready
endif
ifneq ($(PGO_MODE),off)
# Stable gcda names for the same object in separate training and release directories.
PROFILE_NAME = -fprofile-prefix-path="$(CURDIR)" -dumpdir '' -dumpbase "$(@F:.o=)"
# The network frontends and probes are outside the trained core.
FRONTEND_FLAGS := -fno-lto
endif
CONFIG := $(OUT)/config
# Probe the selected compiler's preprocessor in C++26 mode.
CONTROL_STORE := $(shell if $(CXX) -std=c++26 -dM -E -x c++ /dev/null 2>/dev/null | grep -q ' __cpp_pp_embed '; then echo embed; else echo include; fi)
CXX_STANDARD := $(if $(filter embed,$(CONTROL_STORE)),c++26,c++23)
COMPILE_FLAGS := -pthread $(CPPFLAGS) $(CXXFLAGS) $(ARCHFLAGS) -std=$(CXX_STANDARD) -fPIC
COMPILE := $(CXX) $(COMPILE_FLAGS) -MMD -MP -I$(CONFIG)
COMPILE_CORE = $(COMPILE) $(CORE_PROFILE) $(PROFILE_NAME)
LINK = $(CXX) -pthread $(CXXFLAGS) $(ARCHFLAGS) $(CORE_PROFILE) $(LDFLAGS)
CONTROL_STORE_FLAGS := $(if $(filter embed,$(CONTROL_STORE)),-DCPU6_USE_EMBED --embed-dir="$(CONFIG)")
GENERATED_DECODER_INPUTS := $(addprefix $(CONFIG)/,cpu6-control-store.rom cpu6-control-store.inc addresses.inc)
SOURCES := cpu6-compiled.cpp cpu6.cpp cpu6-step.cpp backplane.cpp cmd.cpp crt.cpp finch.cpp finch-worker.cpp firmware.cpp hawk.cpp machine.cpp mux.cpp peripherals.cpp terminal.cpp
OBJECTS := $(addprefix $(OUT)/,$(SOURCES:.cpp=.o))
BLOCKS := $(addprefix $(OUT)/cpu6-block-,0.o 1.o 2.o 3.o 4.o 5.o 6.o 7.o)
OBJECTS += $(BLOCKS)
PROBE := $(OUT)/cpu6-probe
BOOT_PROBE := $(OUT)/cpp-hawk-boot
FINCH_PROBE := $(OUT)/cpp-finch-probe
SYNC_PROBE := $(OUT)/cpp-finch-sync
PERIPHERAL_PROBE := $(OUT)/cpp-peripherals-probe
HEADLESS := $(OUT)/centurion-headless.node
NODE_CPPFLAGS ?= -I/usr/include/node
SERVER := $(OUT)/centurion-emulator
SERVER_SOURCES := images.cpp remote_panel.cpp runtime.cpp telnet_codec.cpp telnet_server.cpp web_server.cpp server.cpp
SERVER_OBJECTS := $(addprefix $(OUT)/,$(SERVER_SOURCES:.cpp=.o))

.PHONY: all probes headless FORCE
all: $(SERVER)
probes: $(PROBE) $(BOOT_PROBE) $(FINCH_PROBE) $(PERIPHERAL_PROBE) $(SYNC_PROBE)
headless: $(HEADLESS)

$(PROBE): $(OBJECTS) $(OUT)/cpp-emulator-probe.o
	$(LINK) $^ $(LDLIBS) -o $@

$(BOOT_PROBE): $(OBJECTS) $(OUT)/cpp-hawk-boot.o
	$(LINK) $^ $(LDLIBS) -o $@

$(FINCH_PROBE): $(OBJECTS) $(OUT)/cpp-finch-probe.o
	$(LINK) $^ $(LDLIBS) -o $@

$(PERIPHERAL_PROBE): $(OBJECTS) $(OUT)/cpp-peripherals-probe.o
	$(LINK) $^ $(LDLIBS) -o $@

$(SYNC_PROBE): $(OBJECTS) $(OUT)/cpp-finch-sync.o
	$(LINK) $^ $(LDLIBS) -o $@

$(SERVER): $(OBJECTS) $(SERVER_OBJECTS)
	$(LINK) $^ $(LDLIBS) -pthread -o $@

$(HEADLESS): $(OBJECTS) $(OUT)/images.o $(OUT)/headless.o
	$(LINK) -shared $^ $(LDLIBS) -o $@

$(OUT)/headless.o: headless.cpp $(CONFIG)/build-flags | $(OUT)
	$(COMPILE) $(FRONTEND_FLAGS) $(NODE_CPPFLAGS) -c $< -o $@

$(CONFIG)/build-flags $(GENERATED_DECODER_INPUTS) $(CONFIG)/finch-poll.inc &: FORCE prepare-aot.py | $(OUT)
	python3 prepare-aot.py "$(CONFIG)" "$(FIRMWARE_JSON)" "$(CXX) $(shell $(CXX) -dumpfullversion -dumpversion) $(COMPILE_FLAGS) $(NODE_CPPFLAGS) $(CONTROL_STORE) $(PGO_MODE) $(PGO_DATA) $(if $(filter train,$(PGO_MODE)),$(FIRMWARE_JSON) $(PGO_SPEC) $(PGO_IMAGE))" "$(CONTROL_STORE)"

$(BLOCKS): $(OUT)/cpu6-block-%.o: cpu6-block.cpp $(CONFIG)/build-flags $(GENERATED_DECODER_INPUTS)
	$(COMPILE_CORE) $(CONTROL_STORE_FLAGS) -fno-lto -DCPU6_BUILD_BLOCK=$* -c $< -o $@

$(OUT)/cpu6-compiled.o: cpu6-compiled.cpp $(CONFIG)/build-flags $(GENERATED_DECODER_INPUTS)
	$(COMPILE_CORE) $(CONTROL_STORE_FLAGS) -c $< -o $@

$(OUT)/finch.o: finch.cpp $(CONFIG)/finch-poll.inc $(CONFIG)/build-flags | $(OUT)
	$(COMPILE_CORE) -c $< -o $@

$(SERVER_OBJECTS): $(OUT)/%.o: %.cpp $(CONFIG)/build-flags | $(OUT)
	$(COMPILE) $(FRONTEND_FLAGS) -c $< -o $@

$(OUT)/%.o: %.cpp $(CONFIG)/build-flags | $(OUT)
	$(COMPILE_CORE) -c $< -o $@

$(OUT)/cpp-%.o: $(ROOT)/tests/cpp-%.cpp $(CONFIG)/build-flags | $(OUT)
	$(COMPILE) $(FRONTEND_FLAGS) -I. -c $< -o $@

ifeq ($(PGO_MODE),use)
$(OBJECTS): $(PROFILE_READY)
# Let the training build check its own sources and compiler flags on incremental builds.
$(PROFILE_READY): FORCE
	+$(MAKE) OUT="$(abspath $(OUT))/pgo/train" PGO=train PGO_DATA="$(PGO_DATA)" train-profile
endif

ifeq ($(PGO_MODE),train)
.PHONY: train-profile
train-profile: $(PGO_DATA)/ready
empty :=
space := $(empty) $(empty)
input_dep = $(subst $(space),\ ,$(1))
$(PGO_DATA)/ready: $(BOOT_PROBE) train-pgo.py $(call input_dep,$(FIRMWARE_JSON)) $(call input_dep,$(PGO_SPEC)) $(call input_dep,$(PGO_IMAGE))
	python3 train-pgo.py "$(PGO_DATA)" "$(BOOT_PROBE)" "$(FIRMWARE_JSON)" "$(PGO_SPEC)" "$(PGO_IMAGE)"
endif

$(OUT):
	mkdir -p $@

-include $(OBJECTS:.o=.d) $(SERVER_OBJECTS:.o=.d)
-include $(OUT)/headless.d
-include $(OUT)/cpp-emulator-probe.d $(OUT)/cpp-hawk-boot.d $(OUT)/cpp-finch-probe.d
-include $(OUT)/cpp-finch-sync.d $(OUT)/cpp-peripherals-probe.d
