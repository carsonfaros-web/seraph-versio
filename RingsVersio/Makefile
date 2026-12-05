# Rings for Noise Engineering Versio (libDaisy only, DaisySP is not used)
TARGET = Rings

CPP_SOURCES = main.cpp \
	wrap/part.cpp \
	wrap/string_synth_part.cpp \
	wrap/string.cpp \
	wrap/resonator.cpp \
	wrap/fm_voice.cpp \
	wrap/resources.cpp \
	wrap/units.cpp \
	wrap/random.cpp

C_INCLUDES += -I.

# Point this at your libDaisy checkout (already built with `make` inside it).
LIBDAISY_DIR = ../libDaisy

# -Os: at -O2 the program is about 8.5 KB too big for the 128 KB internal flash. The Daisy has about three
# times the speed Rings was written for, so the smaller code costs nothing audible.
OPT = -Os

SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile

# Rings' code is older C++ and warns a lot under libDaisy's flags; the warnings are harmless.
CPPFLAGS += -Wno-unused-local-typedefs -Wno-unused-parameter -Wno-register -Wno-deprecated-copy
