# frank-dev — MicroPython, the port "frank", as a program on the card:
#   make -C lang/micropython        (or lang/micropython/build.sh)
# Compiled as tools/fkcc compiles (the board's ABI and C library headers),
# linked by fkcc into build-lang/micropython.elf.
# SPDX-License-Identifier: GPL-3.0-or-later

FD := $(abspath ../..)
TOP := $(FD)/third_party/micropython
BUILD := $(FD)/build-lang/micropython
OUT ?= $(FD)/build-lang/micropython.elf

include $(TOP)/py/mkenv.mk

QSTR_DEFS = qstrdefsport.h
MICROPY_ROM_TEXT_COMPRESSION ?= 0
MICROPY_USE_COMPILER_PLUGIN = none

# the extmod modules this port has (extmod.mk would bring them all)
SRC_EXTMOD_C = extmod/modbinascii.c extmod/modframebuf.c extmod/modheapq.c extmod/modjson.c \
	extmod/modplatform.c extmod/modrandom.c extmod/modre.c extmod/modtime.c extmod/moductypes.c

include $(TOP)/py/py.mk

CROSS_COMPILE = arm-none-eabi-
MICROPY_USE_COMPILER_PLUGIN = none

INC += -I. -I$(TOP) -I$(BUILD) -I$(FD)
CFLAGS += $(INC) -mcpu=cortex-m33 -mthumb -mfloat-abi=softfp -mfpu=fpv5-sp-d16 \
	-ffreestanding -nostdinc -isystem $(FD)/src/cc/include -fno-common -fno-pic -fno-short-enums \
	-fno-unwind-tables -fno-asynchronous-unwind-tables -fno-exceptions -D__FRANKDEV__ -D__RP2350__ \
	-std=gnu99 -O2 -DNDEBUG -Wall -Wno-unused-function -fdata-sections -ffunction-sections
CFLAGS += -Wdouble-promotion -Wfloat-conversion
CSUPEROPT = -O2
AS = arm-none-eabi-as -mcpu=cortex-m33 -mthumb

SRC_C = \
	main.c \
	mphal.c \
	file.c \
	modos.c \
	modfk.c \
	shared/readline/readline.c \
	shared/runtime/pyexec.c \
	shared/runtime/stdout_helpers.c \
	shared/runtime/sys_stdio_mphal.c \
	shared/runtime/gchelper_native.c \
	shared/runtime/interrupt_char.c \
	shared/timeutils/timeutils.c \

SRC_S = shared/runtime/gchelper_thumb2.s

SRC_QSTR += $(SRC_EXTMOD_C) main.c file.c modos.c modfk.c mphal.c shared/readline/readline.c shared/runtime/pyexec.c \
	shared/runtime/sys_stdio_mphal.c

OBJ += $(PY_O)
OBJ += $(addprefix $(BUILD)/, $(SRC_EXTMOD_C:.c=.o))
OBJ += $(addprefix $(BUILD)/, $(SRC_C:.c=.o))
OBJ += $(addprefix $(BUILD)/, $(SRC_S:.s=.o))

all: $(OUT)

# the fk module's plain part, from <fk.h> (lang/common/fkapi.py)
$(BUILD)/modfk_gen.h: $(FD)/src/cc/include/fk.h $(FD)/lang/common/fkapi.py
	$(Q)$(MKDIR) -p $(BUILD)
	$(Q)$(PYTHON) $(FD)/lang/common/fkapi.py micropython $@
QSTR_GLOBAL_DEPENDENCIES += $(BUILD)/modfk_gen.h
$(BUILD)/modfk.o: $(BUILD)/modfk_gen.h

$(OUT): $(OBJ)
	$(ECHO) "FKCC $@"
	$(Q)$(PYTHON) $(FD)/tools/fkcc -o $@ $^

include $(TOP)/py/mkrules.mk
