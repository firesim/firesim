# See LICENSE for license details.

####################################
# Golden Gate Invocation           #
####################################

# Simulation memory map emitted by the MIDAS compiler
header := $(GENERATED_DIR)/$(BASE_FILE_NAME).const.h
verilog_header := $(GENERATED_DIR)/$(BASE_FILE_NAME).const.vh
partition_header := $(GENERATED_DIR)/$(BASE_FILE_NAME).partition.const.h
peer2peer_map := $(GENERATED_DIR)/$(BASE_FILE_NAME).peer2peer.const.yaml

# The midas-generated simulator RTL which will be baked into the FPGA shell project
simulator_verilog := $(GENERATED_DIR)/$(BASE_FILE_NAME).sv
simulator_xdc := $(GENERATED_DIR)/$(BASE_FILE_NAME).synthesis.xdc

# Opaque C/C++ sources and include files accompany the published simulator RTL.
# Recheck the SDK build when any previously published resource changes.
simulator_resource_deps = $(wildcard $(GENERATED_DIR)/$(BASE_FILE_NAME).dpi-sources.f \
	$(GENERATED_DIR)/*.c $(GENERATED_DIR)/*.cc $(GENERATED_DIR)/*.cpp $(GENERATED_DIR)/*.cxx \
	$(GENERATED_DIR)/*.h $(GENERATED_DIR)/*.hh $(GENERATED_DIR)/*.hpp $(GENERATED_DIR)/*.hxx \
	$(GENERATED_DIR)/*.vh $(GENERATED_DIR)/*.svh)

# Pre-simulation-mapping annotations which includes all Bridge Annotations
# extracted used to generate new runtime configurations.
fame_annos := $(GENERATED_DIR)/post-bridge-extraction.json

# Set FIRESIM_USE_CIRCT to 0 or unset it to use SFC.
# Manager recipes pass the selection explicitly across shell boundaries.
ifeq ($(FIRESIM_USE_CIRCT),0)
GOLDENGATE_COMPILER ?= sfc
else
GOLDENGATE_COMPILER ?= $(if $(filter undefined,$(origin FIRESIM_USE_CIRCT)),sfc,circt)
endif

.PHONY: verilog compile
verilog: $(simulator_verilog)
compile: $(simulator_verilog)

ifeq ($(GOLDENGATE_COMPILER),circt)
GOLDENGATE_CIRCT_BUILD_TYPE ?= Release
GOLDENGATE_CIRCT_PREFIX ?= $(abspath $(dir $(shell which firtool))/..)
# Shared across production recipes in this checkout. Override the root for an
# isolated build; no generated RTL is shared between recipes.
GOLDENGATE_CIRCT_BUILD_ROOT ?= $(firesim_base_dir)/generated-src/goldengate-circt-build
GOLDENGATE_CIRCT_BUILD_JOBS ?= $(shell getconf _NPROCESSORS_ONLN)
GOLDENGATE_CIRCT_PYTHON ?= python3
GOLDENGATE_CIRCT_CXXFLAGS ?=
GOLDENGATE_CIRCT_LDFLAGS ?=
# Firechip can prepare the independent compiler while its frontend runs. Both
# modes use exactly the same native build configuration as design compilation.
goldengate_circt_build_args = \
	--source-dir "$(firesim_base_dir)/goldengate-circt" \
	--build-root "$(GOLDENGATE_CIRCT_BUILD_ROOT)" \
	--circt-prefix "$(GOLDENGATE_CIRCT_PREFIX)" \
	--build-type "$(GOLDENGATE_CIRCT_BUILD_TYPE)" --jobs "$(GOLDENGATE_CIRCT_BUILD_JOBS)" \
	--cxx-flags="$(GOLDENGATE_CIRCT_CXXFLAGS)" --linker-flags="$(GOLDENGATE_CIRCT_LDFLAGS)"
goldengate_circt_frontend_prefix = \
	$(GOLDENGATE_CIRCT_PYTHON) $(firesim_base_dir)/goldengate-circt/tools/firesim_compile_resources.py \
	$(goldengate_circt_build_args) --with-frontend --
# Enabled CSV and printf counters use the ordinary full-platform MMIO/driver path.
GOLDENGATE_CIRCT_AUTOCOUNTER ?= $(if $(filter WithAutoCounter,$(subst _, ,$(PLATFORM_CONFIG))),csv,disabled)
GOLDENGATE_CIRCT_MULTITHREADING ?= disabled
# Compile-time LoopbackNIC is distinct from the driver's +nic-loopbackN option.
GOLDENGATE_CIRCT_NIC_MODE ?= normal
# Translate the standard AutoILA compiler fragments; explicit variables also
# support native invocations without a Scala compiler configuration instance.
goldengate_circt_config_fragments := $(subst _, ,$(PLATFORM_CONFIG))
GOLDENGATE_CIRCT_SYNTH_ASSERTS ?= $(if $(filter WithSynthAsserts,$(goldengate_circt_config_fragments)),enabled,disabled)
GOLDENGATE_CIRCT_MULTICYCLE_RAM_MODELS ?= $(if $(filter WithMultiCycleRamModels MCRams,$(goldengate_circt_config_fragments)),enabled,disabled)
GOLDENGATE_CIRCT_AUTOILA ?= $(if $(filter WithAutoILA,$(goldengate_circt_config_fragments)),enabled,disabled)
GOLDENGATE_CIRCT_ILA_DEPTH ?= $(or $(patsubst ILADepth%,%,$(firstword $(filter ILADepth%,$(goldengate_circt_config_fragments)))),1024)
GOLDENGATE_CIRCT_ILA_PROBE_TRIGGERS ?= 2

ifeq ($(GOLDENGATE_CIRCT_AUTOILA),enabled)
goldengate_circt_ila_flags := --enable-autoila --ila-depth $(GOLDENGATE_CIRCT_ILA_DEPTH) --ila-probe-triggers $(GOLDENGATE_CIRCT_ILA_PROBE_TRIGGERS)
else ifneq ($(GOLDENGATE_CIRCT_AUTOILA),disabled)
$(error GOLDENGATE_CIRCT_AUTOILA must be enabled or disabled)
endif
ifeq ($(GOLDENGATE_CIRCT_SYNTH_ASSERTS),enabled)
goldengate_circt_feature_flags += --enable-synth-asserts
else ifneq ($(GOLDENGATE_CIRCT_SYNTH_ASSERTS),disabled)
$(error GOLDENGATE_CIRCT_SYNTH_ASSERTS must be enabled or disabled)
endif
ifeq ($(GOLDENGATE_CIRCT_MULTICYCLE_RAM_MODELS),enabled)
goldengate_circt_feature_flags += --enable-multicycle-ram-models
else ifneq ($(GOLDENGATE_CIRCT_MULTICYCLE_RAM_MODELS),disabled)
$(error GOLDENGATE_CIRCT_MULTICYCLE_RAM_MODELS must be enabled or disabled)
endif
ifeq ($(GOLDENGATE_CIRCT_AUTOCOUNTER),printf)
goldengate_circt_feature_flags += --enable-autocounter-printf
else ifeq ($(GOLDENGATE_CIRCT_AUTOCOUNTER),csv)
goldengate_circt_feature_flags += --enable-autocounter-csv
else ifneq ($(GOLDENGATE_CIRCT_AUTOCOUNTER),disabled)
$(error GOLDENGATE_CIRCT_AUTOCOUNTER must be disabled, csv or printf)
endif
ifeq ($(GOLDENGATE_CIRCT_MULTITHREADING),enabled)
goldengate_circt_feature_flags += --enable-multithreading
else ifneq ($(GOLDENGATE_CIRCT_MULTITHREADING),disabled)
$(error GOLDENGATE_CIRCT_MULTITHREADING must be enabled or disabled)
endif
ifeq ($(GOLDENGATE_CIRCT_NIC_MODE),loopback)
goldengate_circt_feature_flags += --nic-mode=loopback
else ifneq ($(GOLDENGATE_CIRCT_NIC_MODE),normal)
$(error GOLDENGATE_CIRCT_NIC_MODE must be normal or loopback)
endif
# Always validate content identities, but compile only when those identities or
# required outputs change. This also rejects unreceipted SFC artifacts. Grouped
# outputs let replace-rtl and driver share one invocation without rewriting a
# cached header and needlessly rebuilding the driver.
goldengate_circt_outputs := $(simulator_verilog) $(simulator_xdc) $(header) \
	$(verilog_header) $(partition_header) $(peer2peer_map) $(fame_annos) \
	$(GENERATED_DIR)/$(BASE_FILE_NAME).implementation.xdc \
	$(GENERATED_DIR)/$(BASE_FILE_NAME).defines.vh \
	$(GENERATED_DIR)/$(BASE_FILE_NAME).memory-origins.json \
	$(GENERATED_DIR)/$(BASE_FILE_NAME).dpi-sources.f \
	$(GENERATED_DIR)/$(BASE_FILE_NAME).resource-payload.json
ifeq ($(PLATFORM),f2)
goldengate_circt_outputs += $(GENERATED_DIR)/$(BASE_FILE_NAME).f2-cpu-stream-protocol.json
endif
.PHONY: goldengate-circt-check
goldengate-circt-check:
	rm -f $(GENERATED_DIR)/.goldengate-sfc

$(goldengate_circt_outputs) &: $(FIRRTL_FILE) $(ANNO_FILE) goldengate-circt-check
	$(GOLDENGATE_CIRCT_PYTHON) $(firesim_base_dir)/goldengate-circt/tools/firesim_compile_resources.py \
		$(goldengate_circt_build_args) \
		--input "$(FIRRTL_FILE)" --annotations "$(ANNO_FILE)" \
		--output-dir "$(GENERATED_DIR)" --base "$(BASE_FILE_NAME)" \
		--platform "$(PLATFORM)" --platform-config "$(PLATFORM_CONFIG)" \
		-- $(goldengate_circt_ila_flags) $(goldengate_circt_feature_flags)

else ifeq ($(GOLDENGATE_COMPILER),sfc)
# The manager shares one output directory across compilers. Require a
# successful SFC invocation after any native build, including interrupted ones.
sfc_stamp := $(GENERATED_DIR)/.goldengate-sfc
ifeq ($(wildcard $(sfc_stamp)),)
.PHONY: force-sfc
force-sfc:
sfc_prereq := force-sfc
endif
$(simulator_verilog) $(simulator_xdc) $(header) $(verilog_header) $(partition_header) $(peer2peer_map) $(fame_annos) &: $(FIRRTL_FILE) $(ANNO_FILE) $(FIRESIM_MAIN_CP) $(sfc_prereq)
	rm -f $(sfc_stamp) $(GENERATED_DIR)/.goldengate-circt-complete.json $(GENERATED_DIR)/$(BASE_FILE_NAME).dpi-sources.f
	$(call run_jar_scala_main,$(firesim_base_dir),$(FIRESIM_MAIN_CP),midas.stage.GoldenGateMain,\
		-i $(FIRRTL_FILE) \
		-td $(GENERATED_DIR) \
		-faf $(ANNO_FILE) \
		-ggcp $(PLATFORM_CONFIG_PACKAGE) \
		-ggcs $(PLATFORM_CONFIG) \
		--output-filename-base $(BASE_FILE_NAME) \
		--allow-unrecognized-annotations \
		--no-dedup)
	# Append blackboxes to FPGA wrapper, if any. The .f list order is not
	# deterministic, so emit files that declare a SystemVerilog package first:
	# Vivado requires a package to be compiled before any file that imports it.
	# Terminate each file with a newline: some blackbox sources end without one,
	# and e.g. "`endif" + "module" would fuse into an undefined macro.
	bb_files="$$(grep -sh ^ $(GENERATED_DIR)/firrtl_black_box_resource_files.f)"; \
	if [ -n "$$bb_files" ]; then \
		{ grep -l -E '^[[:space:]]*package[[:space:]]' $$bb_files; \
		  grep -L -E '^[[:space:]]*package[[:space:]]' $$bb_files; } | \
		while read -r f; do cat "$$f"; echo; done >> $(simulator_verilog); \
	fi
	touch $(sfc_stamp)
else
$(error Unknown GOLDENGATE_COMPILER '$(GOLDENGATE_COMPILER)')
endif

####################################
# Runtime-Configuration Generation #
####################################

# This reads in the annotations from a generated target, elaborates a
# FASEDTimingModel if a BridgeAnnoation for one exists, and asks for user input
# to generate a runtime configuration that is compatible with the generated
# hardware (BridgeModule). Useful for modelling a memory system that differs from the default.
.PHONY: conf
conf: $(fame_annos) $(FIRESIM_MAIN_CP)
	mkdir -p $(GENERATED_DIR)
	$(call run_jar_scala_main,$(firesim_base_dir),$(FIRESIM_MAIN_CP),midas.stage.RuntimeConfigGeneratorMain,\
		-td $(GENERATED_DIR) \
		-faf $(fame_annos) \
		-ggcp $(PLATFORM_CONFIG_PACKAGE) \
		-ggcs $(PLATFORM_CONFIG))
