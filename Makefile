.SUFFIXES:
ifeq ($(strip $(PSL1GHT)),)
$(error "Set PSL1GHT first: export PSL1GHT=/usr/local/ps3dev/psl1ght")
endif

include $(PSL1GHT)/ppu_rules

TARGET    := $(notdir $(CURDIR))
BUILD     := build
SOURCE    := source/src
INCLUDE   := include
DATA      := data
LIBS      := -lrsx -lgcm_sys -lio -lsysutil -lrt -llv2 -lm

TITLE     := Ahmed & Louay Adventure
APPID     := ALOU00001
CONTENTID := EP9000-$(APPID)_00-AHMEDLOUAY000001
ICON0     := $(CURDIR)/source/assets/ICON0.PNG
PIC1      := $(CURDIR)/source/assets/PIC1.PNG

CFLAGS    = -O2 -Wall -mcpu=cell $(MACHDEP) $(INCLUDES)
CXXFLAGS  = $(CFLAGS)
LDFLAGS   = $(MACHDEP) -Wl,-Map,$(notdir $@).map

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT   := $(CURDIR)/$(TARGET)
export VPATH    := $(foreach dir,$(SOURCE),$(CURDIR)/$(dir))
export BUILDDIR := $(CURDIR)/$(BUILD)
export DEPSDIR  := $(BUILDDIR)
export LD       := $(CC)

CFILES   := $(foreach dir,$(SOURCE),$(notdir $(wildcard $(dir)/*.c)))
export OFILES := $(CFILES:.c=.o)
export INCLUDES := $(foreach dir,$(INCLUDE),-I$(CURDIR)/$(dir)) -I$(CURDIR)/$(BUILD) $(LIBPSL1GHT_INC)
export LIBPATHS := $(LIBPSL1GHT_LIB)

.PHONY: $(BUILD) clean pkg

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@echo clean ...
	@rm -rf $(BUILD) $(OUTPUT).elf $(OUTPUT).self $(OUTPUT).a $(OUTPUT)*.pkg pkg

pkg: $(BUILD) $(OUTPUT).pkg

else

DEPENDS := $(OFILES:.o=.d)

$(OUTPUT).self: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES)

-include $(DEPENDS)

endif
