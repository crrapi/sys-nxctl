.PHONY: all clean dist

TID := 4200000000004E58

all:
	@$(MAKE) -C sysmodule/

dist: all
	@rm -rf out && mkdir -p out/sd/atmosphere/contents/$(TID)/flags
	@cp sysmodule/sys-nxctl.nsp out/sd/atmosphere/contents/$(TID)/exefs.nsp
	@cp toolbox.json out/sd/atmosphere/contents/$(TID)/
	@touch out/sd/atmosphere/contents/$(TID)/flags/boot2.flag
	@cd out/sd && zip -qrX ../sys-nxctl.zip atmosphere
	@echo "built out/sys-nxctl.zip"

clean:
	@$(MAKE) clean -C sysmodule/
	@rm -rf out
