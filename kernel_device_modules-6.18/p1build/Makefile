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
# Historical P1 targets permit warnings. The strict wrapper sets this empty;
# Kbuild treats any nonempty value (including 0) as warning mode.
P1_MODPOST_WARN ?= 1
# The strict wrapper opts into additional providers.
P1_STRICT ?=
P1_ENABLE_AEE_A1 ?=
P1_ENABLE_TMEM_GZ ?=
P1_CONTROLLED ?=

modules modules_install headers_install clean:
	$(MAKE) -C $(KERNEL_SRC) \
		M=$(abspath $(CURDIR)/..) \
		MGK_P1_ONLY=1 \
		MGK_P1_STRICT=$(P1_STRICT) \
		MGK_P1_AEE_A1=$(P1_ENABLE_AEE_A1) \
		MGK_P1_TMEM_GZ=$(P1_ENABLE_TMEM_GZ) \
		MGK_P1_CONTROLLED=$(P1_CONTROLLED) \
		KBUILD_MODPOST_WARN=$(P1_MODPOST_WARN) \
		$(@)
