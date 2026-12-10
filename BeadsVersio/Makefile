# Beads for Noise Engineering Versio (libDaisy only, DaisySP is not used)
TARGET = Beads

# Built for the Daisy bootloader: the program is stored in the Versio's QSPI flash and copied into the 512 KB
# internal SRAM at start-up. Beads plus libDaisy (about 250 KB) does not fit the 128 KB internal flash.
APP_TYPE = BOOT_SRAM

CPP_SOURCES = main.cpp \
	wrap/delay_clock.cpp \
	wrap/delay_controller.cpp \
	wrap/mu_law.cpp \
	wrap/processor.cpp \
	wrap/synth.cpp \
	wrap/trigger_generator.cpp \
	wrap/gain_control.cpp \
	wrap/resources.cpp \
	wrap/units.cpp \
	wrap/random.cpp

C_INCLUDES += -I.

# Point this at your libDaisy checkout (already built with `make` inside it).
LIBDAISY_DIR = ../libDaisy

OPT = -O2

SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile

# Beads' code is older C++ and warns a lot under libDaisy's flags; the warnings are harmless.
CPPFLAGS += -Wno-unused-local-typedefs -Wno-unused-parameter -Wno-register -Wno-deprecated-copy
