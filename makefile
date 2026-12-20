
###########################################################################

.PHONY: all clean revision strip makedirs

###########################################################################
#
# Compile: make SYS=AOS4 GUI=RA
#
#  SYS - 'AOS4'   -- AmigaOS 4
#  GUI - 'RA'     -- ReAction GUI
#

VERSION		:= 1
REVISION	:= 3
TARGET		:= rVNCc

# Default
SYS			?= AOS4
GUI			?= $(if $(filter AOS3,$(SYS)),INTUITION,RA)

# Output directories
OBJDIR		:= obj
BINDIR		:= bin

# Compiler and linker flags
CFLAGS		:= -O2 -g
CFLAGS		+= -Iinc
LDFLAGS		:=

# Host system
ifeq ($(OS),Windows_NT)
  HOSTOS	:= Windows
else
  HOSTOS	:= $(shell uname)
endif

RMDIR		:= rm -rf
MKDIR		:= mkdir -p

ifeq ($(HOSTOS),AmigaOS)
  LS		:= list
  CC		:= gcc
  STRIP		:= strip
else ifeq ($(HOSTOS),Linux)
  LS		:= ls -lort
  CC		:= ppc-amigaos-gcc
  STRIP		:= ppc-amigaos-strip
else ifeq ($(HOSTOS),Windows)
  LS		:= ls -lort
  CC		:= gcc
  STRIP		:= strip
else
  $(error Unknown Host SYS type: $(HOSTOS))
endif

###########################################################################
# Set Target System

ifeq ($(SYS),AOS4)
  $(info Compiling for AmigaOS4)

  CFLAGS	+= -Isys_aos4 -mcrt=newlib
  CFLAGS	+= -W -Wall -MMD -MP
  LDFLAGS	+= -mcrt=newlib

  TARGET	:= $(TARGET)_aos4
  OBJDIR	:= $(OBJDIR)/aos4
  SRCDIRS	+= sys_aos4
else ifeq ($(SYS),AOS3)
  $(info Compiling for AmigaOS3)
  ifneq ($(GUI),INTUITION)
    $(error AmigaOS 3 requires GUI=INTUITION)
  endif
  ifneq ($(filter 1,$(JPEG) $(TLS)),)
    $(error JPEG and TLS require SYS=AOS4)
  endif
  ifeq ($(wildcard $(ZLIB_SRC)/zlib.h),)
    $(error AmigaOS 3 requires ZLIB_SRC pointing to an unpacked zlib source directory)
  endif
  CC := vc -quiet
  CFLAGS := -O2 -Iinc -I$(ZLIB_SRC)
  LDFLAGS := -s
  LDLIBS += -lamiga
  TARGET := $(TARGET)_aos3
  OBJDIR := $(OBJDIR)/aos3
  SRCDIRS += sys_aos3
  ZLIB_OBJECTS = $(addprefix $(OBJDIR)/zlib/,$(addsuffix .o,adler32 compress crc32 deflate inflate inffast inftrees trees zutil))
else
  $(error Unknown Target SYS type: $(SYS). Please set SYS to 'AOS3' or 'AOS4')
endif

###########################################################################
# Shared RFB implementation and AmigaOS 4 ReAction application

SRCS := src/Client.c src/Client_Read.c src/Misc.c src/RFB_Clipboard.c
SRCS += src/RFB_Decode.c src/RFB_Keys.c src/d3des.c

ifeq ($(SYS),AOS4)
  ifneq ($(GUI),RA)
    $(error AmigaOS 4 requires GUI=RA)
  endif
  TARGET := $(TARGET)_ra
  OBJDIR := $(OBJDIR)_ra
  SRCDIRS += gui_ra gui_ra/win_Main gui_ra/win_Viewer
  SRCS += src/rVNCc.c src/Config.c src/Config_Args.c src/Config_File.c src/Log.c
endif

# Optional Tight/JPEG decoder
JPEG ?= 0
ifeq ($(JPEG),1)
  TARGET := $(TARGET)_jpeg
  OBJDIR := $(OBJDIR)_jpeg
  CFLAGS += -DHAVE_JPEG $(JPEG_CFLAGS)
  JPEG_LIBS ?= -ljpeg
  LDLIBS += $(JPEG_LIBS)
  SRCS += src/RFB_JPEG.c
endif

PNG ?= 0
ifeq ($(PNG),1)
  TARGET := $(TARGET)_png
  OBJDIR := $(OBJDIR)_png
  CFLAGS += -DHAVE_PNG $(PNG_CFLAGS)
  PNG_LIBS ?= $(if $(filter AOS3,$(SYS)),-lpng,-lpng -lz)
  LDLIBS += $(PNG_LIBS)
  SRCS += src/RFB_PNG.c
endif

TLS ?= 0
ifeq ($(TLS),1)
  TARGET := $(TARGET)_tls
  OBJDIR := $(OBJDIR)_tls
  CFLAGS += -DHAVE_AMISSL $(AMISSL_CFLAGS)
endif

SRCS		+= $(wildcard $(addsuffix /*.c,$(SRCDIRS)))
ifneq ($(TLS),1)
  SRCS := $(filter-out sys_aos4/RFB_TLS.c,$(SRCS))
endif
SRCS		:= $(sort $(SRCS))

OBJS		:= $(SRCS:%.c=$(OBJDIR)/%.o) $(ZLIB_OBJECTS)
DEPS		:= $(OBJS:.o=.d)
TARGET		:= $(BINDIR)/$(TARGET).exe

###########################################################################

all: $(TARGET)

.DELETE_ON_ERROR:

-include $(DEPS)

makedirs: | $(BINDIR)
	@$(MKDIR) $(sort $(dir $(OBJS)))

$(BINDIR):
	@$(MKDIR) $@

$(TARGET): $(OBJS) | $(BINDIR)
	@echo "Linking '$@'"
ifeq ($(SYS),AOS4)
	@$(CC) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS) -Wl,--cref,-M,-Map=$@.map
	@$(STRIP) $@
else
	@$(CC) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)
endif

clean:
	$(RMDIR) $(OBJDIR) $(TARGET) $(TARGET).map

revision:
	bumprev -v $(VERSION) -r $(REVISION) -n rVNCc -b rVNCc

strip: $(TARGET)
ifeq ($(SYS),AOS4)
	@$(LS) $(TARGET)
	@$(STRIP) $(TARGET)
	@$(LS) $(TARGET)
endif

ifeq ($(SYS),AOS3)
# Match VBCC stdio.h so zlib does not supply POSIX seek constants.
$(OBJDIR)/zlib/%.o: $(ZLIB_SRC)/%.c $(wildcard $(ZLIB_SRC)/*.h) makefile
	@echo "Compiling '$@'"
	@$(MKDIR) $(dir $@)
	@$(CC) -O2 -DAMIGA '-DSEEK_SET=\(-1\)' -DSEEK_CUR=0 -DSEEK_END=1 -c $< -o $@

$(OBJS): inc/rVNCc.h inc/RFB_Decode.h
endif

$(OBJDIR)/%.o: %.c makefile
	@echo "Compiling '$@'"
	@$(MKDIR) $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@

###########################################################################
