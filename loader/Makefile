#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

#---------------------------------------------------------------------------------
# TARGET is the name of the output
# BUILD is the directory where object files & intermediate files will be placed
# SOURCES is a list of directories containing source code
# DATA is a list of directories containing data files
# INCLUDES is a list of directories containing header files
# ROMFS is the directory containing data to be added to RomFS, relative to the Makefile (Optional)
#
# NO_ICON: if set to anything, do not use icon.
# NO_NACP: if set to anything, no .nacp file is generated.
# APP_TITLE is the name of the app stored in the .nacp file (Optional)
# APP_AUTHOR is the author of the app stored in the .nacp file (Optional)
# APP_VERSION is the version of the app stored in the .nacp file (Optional)
# APP_TITLEID is the titleID of the app stored in the .nacp file (Optional)
# ICON is the filename of the icon (.jpg), relative to the project folder.
#   If not set, it attempts to use one of the following (in this order):
#     - <Project name>.jpg
#     - icon.jpg
#     - <libnx folder>/default_icon.jpg
#
# CONFIG_JSON is the filename of the NPDM config file (.json), relative to the project folder.
#   If not set, it attempts to use one of the following (in this order):
#     - <Project name>.json
#     - config.json
#   If a JSON file is provided or autodetected, an ExeFS PFS0 (.nsp) is built instead
#   of a homebrew executable (.nro). This is intended to be used for sysmodules.
#   NACP building is skipped as well.
#---------------------------------------------------------------------------------
TARGET		:=	$(notdir $(CURDIR))
BUILD		:=	build
SOURCES		:=	src src/plugins src/nro ../shared
DATA		:=	data
INCLUDES	:=	.. ../plugins/include
#ROMFS	:=	romfs

#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------
ARCH	:=	-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE

CFLAGS	:=	-g -Wall -O2 -ffunction-sections \
			$(ARCH) $(DEFINES)

CFLAGS	+=	$(INCLUDE) -D__SWITCH__

CXXFLAGS	:= $(CFLAGS) -fno-rtti -fno-exceptions

ASFLAGS	:=	-g $(ARCH)
comma := ,
NEKOMOD := $(TOPDIR)/../extern/SDL-dlink/extern/neko3d/neko3d-module
NEKO_UNDEFS := $(shell cat $(NEKOMOD)/neko3d.undef 2>/dev/null)
NEKO_DEFS := $(shell cat $(NEKOMOD)/neko3d.def 2>/dev/null)
MENU_UNDEFS := $(shell cat $(TOPDIR)/../menu/menu.undef 2>/dev/null)
# A third-party menu/plugin's imports, so the loader links in what it needs.
ifneq ($(strip $(QEXT_EXTRA_UNDEF)),)
MENU_UNDEFS += $(shell cat $(QEXT_EXTRA_UNDEF) 2>/dev/null)
endif
# FIXED loader ABI: every libc/libm leaf any menu build (past or future) may
# import, independent of menu.undef. The loader never needs a relink for menu
# changes; menus must stay within this surface (build.sh checks and fails
# the build otherwise). libnx is whole-archived (all of it, forever); qext and
# logging are loader sources (always exported).
FIXED_ABI_LIBM := sin cos tan asin acos atan atan2 sinh cosh tanh asinh acosh atanh exp exp2 expm1 log log2 log10 pow sqrt cbrt hypot erf erfc lgamma tgamma ceil floor trunc round fmod remainder fma fmax fmin fdim fabs copysign nan frexp ldexp modf sincos ilogb logb scalbn sinf cosf tanf asinf acosf atanf atan2f sinhf coshf tanhf asinhf acoshf atanhf expf exp2f expm1f logf log2f log10f powf sqrtf cbrtf hypotf erff erfcf lgammaf tgammaf ceilf floorf truncf roundf fmodf remainderf fmaf fmaxf fminf fdimf fabsf copysignf nanf frexpf ldexpf modff sincosf ilogbf logbf scalbnf
FIXED_ABI_LIBC := calloc free malloc memalign realloc memchr memcmp memcpy memmove memset strcat strchr strcmp strcpy strcspn strdup strlen strncat strncmp strncpy strpbrk strrchr strspn strstr strtok strtok_r strtol strtoll strtoul strtoull strtod strtof strcasecmp strncasecmp abort atoi atol atof rand srand qsort bsearch abs labs fclose feof ferror fgetc fgets fopen fprintf fread fwrite fseek ftell fputs getc getchar printf putc putchar puts remove rewind ungetc sprintf snprintf vsnprintf sscanf clock gettimeofday isatty mkstemp
HOST_NEEDS := $(sort $(filter-out $(NEKO_DEFS),$(NEKO_UNDEFS) $(MENU_UNDEFS) $(FIXED_ABI_LIBM) $(FIXED_ABI_LIBC)))
LDFLAGS	=	-specs=$(DEVKITPRO)/libnx/switch.specs
# Full libc/libnx surface for plugins, no per-plugin lists, no loader
# rebuilds when plugins change: whole-archive the runtime libs so every
# API they provide stays linked and exported via --export-dynamic.
# Every libnx API, forever, with no lists: libnx.a is self-contained so
# whole-archive links clean (libc/libm drag POSIX corners libnx cannot
# satisfy, so those stay curated in src/hostapi.cpp instead).
WA_LIBS := $(LIBNX)/lib/libnx.a
# libstdc++/libsupc++: not whole-archived (too large/slow to link). Linked
# normally below and forced via HOST_NEEDS/hostapi.cpp/QEXT_EXTRA_UNDEF; add
# unresolved menu symbols to menu.undef or QEXT_EXTRA_UNDEF to pull them in.
LDFLAGS += -Wl,--whole-archive $(WA_LIBS) -Wl,--no-whole-archive
LDFLAGS += -g $(ARCH) -Wl,-Map,$(notdir $*.map) -Wl,--export-dynamic $(foreach s,$(HOST_NEEDS),-Wl$(comma)-u$(s))
LDFLAGS += -Wl,--wrap=appletHolderStart

LIBS	:= -ldlink -lnx -lstdc++ -lsupc++ -lm -lz

#---------------------------------------------------------------------------------
# list of directories containing libraries, this must be the top level containing
# include and lib
#---------------------------------------------------------------------------------
LIBDIRS	:= $(PORTLIBS) $(LIBNX) $(TOPDIR)/../extern/libnx-dlink


#---------------------------------------------------------------------------------
# no real need to edit anything past this point unless you need to add additional
# rules for different file extensions
#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)

export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
			$(foreach dir,$(DATA),$(CURDIR)/$(dir))

export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

#---------------------------------------------------------------------------------
# use CXX for linking C++ projects, CC for standard C
#---------------------------------------------------------------------------------
ifeq ($(strip $(CPPFILES)),)
#---------------------------------------------------------------------------------
	export LD	:=	$(CC)
#---------------------------------------------------------------------------------
else
#---------------------------------------------------------------------------------
	export LD	:=	$(CXX)
#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------

export OFILES_BIN	:=	$(addsuffix .o,$(BINFILES))
export OFILES_SRC	:=	$(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)
export OFILES 	:=	$(OFILES_BIN) $(OFILES_SRC)
export HFILES_BIN	:=	$(addsuffix .h,$(subst .,_,$(BINFILES)))

export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(CURDIR)/$(BUILD)

export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

ifeq ($(strip $(CONFIG_JSON)),)
	jsons := $(wildcard *.json)
	ifneq (,$(findstring $(TARGET).json,$(jsons)))
		export APP_JSON := $(TOPDIR)/$(TARGET).json
	else
		ifneq (,$(findstring config.json,$(jsons)))
			export APP_JSON := $(TOPDIR)/config.json
		endif
	endif
else
	export APP_JSON := $(TOPDIR)/$(CONFIG_JSON)
endif

ifeq ($(strip $(ICON)),)
	icons := $(wildcard *.jpg)
	ifneq (,$(findstring $(TARGET).jpg,$(icons)))
		export APP_ICON := $(TOPDIR)/$(TARGET).jpg
	else
		ifneq (,$(findstring icon.jpg,$(icons)))
			export APP_ICON := $(TOPDIR)/icon.jpg
		endif
	endif
else
	export APP_ICON := $(TOPDIR)/$(ICON)
endif

ifeq ($(strip $(NO_ICON)),)
	export NROFLAGS += --icon=$(APP_ICON)
endif

ifeq ($(strip $(NO_NACP)),)
	export NROFLAGS += --nacp=$(CURDIR)/$(TARGET).nacp
endif

ifneq ($(APP_TITLEID),)
	export NACPFLAGS += --titleid=$(APP_TITLEID)
endif

ifneq ($(ROMFS),)
	export NROFLAGS += --romfsdir=$(CURDIR)/$(ROMFS)
endif

.PHONY: $(BUILD) clean all

#---------------------------------------------------------------------------------
all: $(BUILD)

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

#---------------------------------------------------------------------------------
clean:
	@echo clean ...
ifeq ($(strip $(APP_JSON)),)
	@rm -fr $(BUILD) $(TARGET).nro $(TARGET).nacp $(TARGET).elf
else
	@rm -fr $(BUILD) $(TARGET).nsp $(TARGET).nso $(TARGET).npdm $(TARGET).elf
endif


#---------------------------------------------------------------------------------
else
.PHONY:	all

DEPENDS	:=	$(OFILES:.o=.d)

#---------------------------------------------------------------------------------
# main targets
#---------------------------------------------------------------------------------
ifeq ($(strip $(APP_JSON)),)

all	:	$(OUTPUT).nro

ifeq ($(strip $(NO_NACP)),)
$(OUTPUT).nro	:	$(OUTPUT).elf $(OUTPUT).nacp
else
$(OUTPUT).nro	:	$(OUTPUT).elf
endif

else

all	:	$(OUTPUT).nsp

$(OUTPUT).nsp	:	$(OUTPUT).nso $(OUTPUT).npdm

$(OUTPUT).nso	:	$(OUTPUT).elf

endif

# File target (not phony): rebuilds libdlink.a only when its sources are
# newer, so the loader doesn't relink on every no-op build. Pin changes bump
# mtimes, which the wildcard sources below catch.
DLINK_LIB := $(TOPDIR)/../extern/libnx-dlink/lib/libdlink.a
DLINK_SRC := $(wildcard $(TOPDIR)/../extern/libnx-dlink/lib/dlink/*) \
	$(wildcard $(TOPDIR)/../extern/libnx-dlink/include/dlink/*) \
	$(TOPDIR)/../extern/libnx-dlink/Makefile
$(DLINK_LIB): $(DLINK_SRC)
	@$(MAKE) -C $(TOPDIR)/../extern/libnx-dlink

# menu.undef feeds HOST_NEEDS (-u); relink the loader whenever the menu adds imports.
$(OUTPUT).elf	:	$(OFILES) $(DLINK_LIB) $(TOPDIR)/../menu/menu.undef

$(OFILES_SRC)	: $(HFILES_BIN)

#---------------------------------------------------------------------------------
# you need a rule like this for each extension you use as binary data
#---------------------------------------------------------------------------------
%.bin.o	%_bin.h :	%.bin
#---------------------------------------------------------------------------------
	@echo $(notdir $<)
	@$(bin2o)

-include $(DEPENDS)

#---------------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------------

