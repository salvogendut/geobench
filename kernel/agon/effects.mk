AGON_FX_DIR := $(AGON_CARD)/GBENCH
AGON_FX := $(AGON_FX_DIR)/DESKFX.MOD
AGON_SAVERS := SQUARES:saver ANT:ant CATCLK:catclock DECO:deco FOREST:forest FRACTALI:fractalic HELIX:helix HENON:henon HORIZON:horizon LIGHTN:lightning MOUNTAIN:mountain MUNCH:munch PYRO:pyro QUILT:quilt RORSCH:rorschach STARFLD:starfield TRUCHET:truchet XMATRIX:xmatrix XROACH:xroach
fx_first = $(word 1,$(subst :, ,$(1)))
fx_last = $(word 2,$(subst :, ,$(1)))
FX_DEPS := tools/agon_effect.py kernel/agon/effects.h kernel/agon/fx_keys.h kernel/agon/prefs.h lib/gb/gb.h lib/gb/agon_display.h lib/gb/gbap.h
define agon_saver_rule
$(AGON_FX_DIR)/$(1).SAV: apps/$(2)/main.c $(wildcard apps/$(2)/*.h) apps/savdraw.h lib/gb/gbsaver.h kernel/agon/saver_guest.c kernel/agon/saver_entry.s $(FX_DEPS)
	python3 tools/agon_effect.py $$@ $(2)
endef
$(foreach pair,$(AGON_SAVERS),$(eval $(call agon_saver_rule,$(call fx_first,$(pair)),$(call fx_last,$(pair)))))
AGON_EFFECT_GUESTS := 9:$(AGON_FX) $(foreach pair,$(AGON_SAVERS),8:$(AGON_FX_DIR)/$(call fx_first,$(pair)).SAV)
build/agon/themes.h: tools/agon_themes.py $(wildcard assets/titlebars/*.TBR assets/gadgets/*.GDT assets/backdrops/*.BDP assets/pictures/*.PIC)
	mkdir -p $(@D)
	python3 $< $@
# System > About shows VERSION and the commit; Ram Usage, GEOBENCH.BIN's size.
$(AGON_FX): build/agon/themes.h kernel/agon/effects.c kernel/agon/geocfg.h kernel/agon/shortcuts.h kernel/agon/geometry.h kernel/agon/icon_drag.h kernel/agon/fx_entry.s lib/gb/agon_pic.h lib/gb/gbagon.h lib/gb/gblib.s VERSION $(AGON_CARD)/GEOBENCH.BIN $(FX_DEPS)
	python3 tools/agon_effect.py $@ desktop $(AGON_CARD)/GEOBENCH.BIN

# The packed theme formats are portable, unlike the saver executables.
AGON_ART := $(wildcard assets/titlebars/*.TBR assets/gadgets/*.GDT assets/backdrops/*.BDP assets/iconsets/*.IST) assets/pointer.SPR assets/thinner.SPR QA/CPC/CARD/GBENCH/DEFAULT.FNT QA/CPC/CARD/GBENCH/CLASSIC.FNT
define agon_art_rule
$(AGON_FX_DIR)/$(2): $(1)
	mkdir -p $$(@D)
	cp $$< $$@
agon: $(AGON_FX_DIR)/$(2)
endef
$(foreach file,$(AGON_ART),$(eval $(call agon_art_rule,$(file),$(shell printf '%s' '$(notdir $(file))' | tr a-z A-Z))))
