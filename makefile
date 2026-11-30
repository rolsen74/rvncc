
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
REVISION	:= 2
TARGET		:= rVNCc

# Default
SYS			?= AOS4
GUI			?= RA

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
else
  $(error Unknown Target SYS type: $(SYS). Please set SYS to 'AOS4')
endif

###########################################################################
# Set Program GUI

ifeq ($(GUI),RA)
  $(info Using ReAction GUI)

  TARGET	:= $(TARGET)_ra
  OBJDIR	:= $(OBJDIR)_ra

  SRCDIRS	+= gui_ra
  SRCDIRS	+= gui_ra/win_Main
  SRCDIRS	+= gui_ra/win_Viewer
else
  $(error Unknown GUI type: $(GUI). Please set GUI to 'RA')
endif

###########################################################################
# rVNCc source files

SRCS		:= src/rVNCc.c
SRCS		+= src/Client.c
SRCS		+= src/Client_Read.c
SRCS		+= src/Config.c
SRCS		+= src/Config_Args.c
SRCS		+= src/Config_File.c
SRCS		+= src/Log.c
SRCS		+= src/Misc.c
SRCS		+= src/RFB_Clipboard.c
SRCS		+= src/RFB_Decode.c
SRCS		+= src/d3des.c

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
  OBJDIR := $(OBJDIR)_png
  CFLAGS += -DHAVE_PNG $(PNG_CFLAGS)
  PNG_LIBS ?= -lpng -lz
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

OBJS		:= $(SRCS:%.c=$(OBJDIR)/%.o)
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
	@$(CC) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS) -Wl,--cref,-M,-Map=$@.map
	@$(STRIP) $@

clean:
	$(RMDIR) $(OBJDIR) $(TARGET) $(TARGET).map

revision:
	bumprev -v $(VERSION) -r $(REVISION) -n rVNCc -b rVNCc

strip: $(TARGET)
	@$(LS) $(TARGET)
	@$(STRIP) $(TARGET)
	@$(LS) $(TARGET)

$(OBJDIR)/%.o: %.c makefile
	@echo "Compiling '$@'"
	@$(MKDIR) $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@

###########################################################################
