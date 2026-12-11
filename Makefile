grub_src ?= grub
platform ?= x86_64
grubdir := $(abspath $(grub_src))
contrib := $(CURDIR)/src
build := build/$(platform)-efi
core := $(build)/grub-core
moddir := $(DESTDIR)/usr/lib/grub/$(platform)-efi
listdir := $(DESTDIR)/usr/share/hackbgrt/$(platform)

.PHONY: all prepare compile clean install install-module install-lst install-grub \
        install-grub-hackbgrt-conf uninstall uninstall-module uninstall-lst \
        uninstall-grub-hackbgrt-conf uninstall-grub
all: compile

prepare:
	@case "$(platform)" in x86_64|i386) ;; *) echo 'platform must be x86_64 or i386' >&2; exit 1 ;; esac
	@cd "$(grubdir)" && export GRUB_CONTRIB="$(contrib)" && \
	if test ! -x ./configure; then \
	  ./bootstrap --skip-po --copy; \
	elif ! test contrib -ef "$$GRUB_CONTRIB" || ! test -s grub-core/Makefile.core.am || \
	     ! grep -q '^hackbgrt_module_SOURCES' grub-core/Makefile.core.am || \
	     test "$$GRUB_CONTRIB/hackbgrt/Makefile.core.def" -nt grub-core/Makefile.core.am || \
	     test grub-core/Makefile.core.def -nt grub-core/Makefile.core.am; then \
	  ./autogen.sh; \
	fi

$(build)/Makefile: $(grubdir)/configure.ac Makefile | prepare
	mkdir -p "$(build)"
	cd "$(build)" && "$(grubdir)/configure" --target=$(platform) --with-platform=efi \
	  --prefix=/usr --disable-grub-mkfont --disable-grub-mount --disable-grub-themes \
	  --disable-device-mapper --disable-libzfs --disable-werror

compile: $(build)/Makefile
	@if grep -q '^HAVE_FONT_SOURCE = 1$$' "$(build)/Makefile"; then \
	  $(MAKE) -C "$(build)" ascii.h widthspec.h; \
	fi
	$(MAKE) -C "$(core)" grub_script.tab.h grub_script.yy.h
	$(MAKE) -C "$(core)" hackbgrt.mod command.lst

clean:
	$(RM) -r build

install-module: $(core)/hackbgrt.mod
	install -Dm644 "$<" "$(moddir)/hackbgrt.mod"

install-lst: $(core)/moddep.lst $(core)/command.lst
	install -d "$(listdir)"
	grep '^hackbgrt:' "$(core)/moddep.lst" > "$(listdir)/moddep.lst"
	grep -E '^\*?hackbgrt:' "$(core)/command.lst" > "$(listdir)/command.lst"

install-grub-hackbgrt-conf:
	install -Dm755 src/01_hackbgrt "$(DESTDIR)/etc/grub.d/01_hackbgrt"

install-grub: install-lst install-module install-grub-hackbgrt-conf
	@set -e; for f in command.lst moddep.lst; do \
	  touch "$(moddir)/$$f"; \
	  sed -i -E '/^\*?hackbgrt:/d' "$(moddir)/$$f"; \
	  cat "$(listdir)/$$f" >> "$(moddir)/$$f"; \
	done
	@if test -z "$(DESTDIR)" && command -v update-grub >/dev/null; then update-grub; fi

install: install-grub

uninstall-module:
	$(RM) "$(moddir)/hackbgrt.mod"
uninstall-lst:
	@set -e; for f in command.lst moddep.lst; do \
	  if test -f "$(moddir)/$$f"; then sed -i -E '/^\*?hackbgrt:/d' "$(moddir)/$$f"; fi; \
	  $(RM) "$(listdir)/$$f"; \
	done
uninstall-grub-hackbgrt-conf:
	$(RM) "$(DESTDIR)/etc/grub.d/01_hackbgrt"
uninstall-grub: uninstall-module uninstall-lst uninstall-grub-hackbgrt-conf
	@if test -z "$(DESTDIR)" && command -v update-grub >/dev/null; then update-grub; fi
uninstall: uninstall-grub
