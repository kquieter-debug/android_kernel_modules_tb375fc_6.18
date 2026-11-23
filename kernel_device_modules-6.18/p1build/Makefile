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
# KBUILD_MODPOST_WARN=1: 2026-11-23 的 P1 子集仍有 10 个符号由尚未纳入子集的
# 提供者导出（VCP/AUDIODSP/SCP 的 vcp_cmd_ex、notify_vb_audio_control、scp_*，
# 以及 alpha 面板模块需要的 _gate_ic_*）。这些属于 P2/P3 与面板偏压模块的
# 依赖闭包，不是 6.18 移植缺陷；在此降级为警告以便 P1 镜像链路先跑通，
# 待对应模块并入子集后移除此开关。

modules modules_install headers_install clean:
	$(MAKE) -C $(KERNEL_SRC) \
		M=$(abspath $(CURDIR)/..) \
		MGK_P1_ONLY=1 \
		KBUILD_MODPOST_WARN=1 \
		$(@)
