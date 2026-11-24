# SPDX-License-Identifier: GPL-2.0
#
# P1 (minimal boot) module subset wrapper.
#
# kleaf's kernel_module rule uses the package that owns the `makefile` label as
# the external module directory (ext_mod).  Building here keeps the P1 subset
# out of the main tree's Makefile: we simply re-enter kbuild with M pointing at
# the parent package and MGK_P1_ONLY=1, which makes the root Kbuild include
# Kbuild.p1 instead of the full obj-y list.
# Keep `modules` as the first target: kleaf runs the default goal of this file.
#
# KBUILD_MODPOST_WARN=1 is temporary while the P1 dependency set is incomplete.
# modpost only prints the first ten unresolved references individually; use
# the suppressed count and depmod diagnostics when measuring progress.
# An install with warnings is not a strict modpost pass.

modules modules_install headers_install clean:
	$(MAKE) -C $(KERNEL_SRC) \
		M=$(abspath $(CURDIR)/..) \
		MGK_P1_ONLY=1 \
		KBUILD_MODPOST_WARN=1 \
		$(@)
