# TB375FC (Lenovo Xiaoxin Pad Pro 12.7 2025) 6.18 Vendor Kernel Modules

**English** · [中文](README.md)

> This repository is derived from my [TB375FC kernel modules repository](https://github.com/kquieter-debug/android_kernel_modules_tb375fc)
> The goal of this project is to raise the KMI baseline of the device's original kernel from android14-6.1 to android17-6.18
> It is not yet certain whether this repository will be maintained after the port is complete; please refer to the latest state of the repository
---
## Not yet fully adapted — do not use in a production environment

## About this repository

This repository is a migration branch of the vendor BSP driver tree. The directory `kernel_device_modules-6.18/`
corresponds to `kernel_device_modules-6.1/` in the parent repository: besides the directory rename it also contains
a large number of API adaptations for 6.18.  
The build of this repository depends on the complete kernel build platform distributed by Google (Kleaf), but it does
not contain the kernel source itself.

| Path | Purpose |
|---|---|
| `kernel_device_modules-6.18/` | The vendor driver tree itself (~2600 source files, 556 modules) |
| `kernel_device_modules-6.18/Kbuild` | kbuild entry; includes `Kbuild.p1` when `MGK_P1_ONLY=1` |
| `kernel_device_modules-6.18/Kbuild.p1` | P1 (minimal usable) module subset list |
| `kernel_device_modules-6.18/p1build/` | Kleaf wrapper package for the P1 subset (`Makefile` + `BUILD.bazel`) |
| `build.config.mgk.aarch64` | Path variables required by the external-module build (`DEVICE_MODULES_PATH`, etc.) |
| `device/tb375fc/tb375fc_device.config` | Device config fragment (contains the three 6.18 porting decisions) |
| `mgk_64_k61_618.config` | Supplementary fragment that fixes the signing-key paths in the vendor defconfig |
| `vendor_dlkm_modules.load` | Module load order list for the `vendor_dlkm` image |
| `vendor/` | Vendor modules built as separate Kleaf targets (see `MGK_64_K61_KLEAF_MODULES`) |

- **Note: the build configuration files in the paths above may change or be removed at any time; please refer to the latest version of the repository**

- Three key decisions in the device config: disable the upstream `COMMON_CLK_MEDIATEK` / `PINCTRL_MTK_V2`
series (otherwise they export the same symbols as the vendor `clk-common` / `pinctrl-mtk-v2` modules), disable
`CONFIG_MTK_AEE_FEATURE`, and disable `CONFIG_MTK_IOMMU_MISC_TEST`.

## Building (Kleaf)

All commands are run in the root directory of the complete kernel build platform distributed by Google; `/common` and
`common-modules` and similar directories should be visible under that root. Here the root is named `/6.18`. Before the
first build, make sure the dependencies required by `bazel` are installed.

```bash
cd 6.18

# 1) Vendor kernel image (Image / Image.lz4 / System.map / vmlinux / vmlinux.symvers)
tools/bazel build //common:kernel_aarch64_tb375fc_vendor --config=fast

# 2) P1 variant: additionally builds the in-tree modules and a non-empty Module.symvers
tools/bazel build //common:kernel_aarch64_tb375fc_p1 --config=fast

# 3) Build all vendor modules (556 .ko)
tools/bazel build //common-modules/mediatek:mgk_64_k61_modules --config=fast

# 4) Install layout of all modules (staging directory + modules.dep)
tools/bazel build //common-modules/mediatek:mgk_64_k61_modules_install --config=fast

# 5) P1 subset (274 .ko in total, used for minimal-boot verification)
tools/bazel build //common-modules/mediatek:mgk_p1_modules_install --config=fast

# 6) Complete kernel module build (vendor_dlkm erofs + distribution directory)
tools/bazel build //common-modules/mediatek:mgk_64_k61_images --config=fast
tools/bazel build //common-modules/mediatek:mgk_64_k61_dist --config=fast
```

Outputs are located under `bazel-bin/` by default, for example `bazel-bin/common-modules/mediatek/mgk_p1_modules_install/`

> **WSL note**: if `tools/bazel` fails because the musl build of `py3-cmd` conflicts with the host `LD_PRELOAD`,
> the glibc variant can be used instead in such cases:
>
> ```bash
> prebuilts/build-tools/linux-x86/bin/py3-cmd build/kernel/kleaf/bazel.py build <target> --config=fast
> ```

## Building (kbuild + clang)

- **I have not yet tried building the modules directly with clang, so this build description is for reference only**

Kleaf only surfaces a few compile errors per run (`make` is parallel and not keep-going). If you need the full error
list in one pass, you can bypass bazel and run kbuild directly.

**Step 1: Prepare the kernel output directory and symbol table**

```bash
cd 6.18
tools/bazel build //common:kernel_aarch64_tb375fc_vendor_modules_prepare --config=fast
tools/bazel build //common:kernel_aarch64_tb375fc_vendor --config=fast

OUT=/abs/path/to/out618
mkdir -p "$OUT"
tar xf bazel-bin/common/kernel_aarch64_tb375fc_vendor_modules_prepare/modules_prepare_outdir.tar.gz -C "$OUT"

# The Module.symvers produced by kernel_build is always 0 bytes; the real symbol table is vmlinux.symvers
cp -f bazel-bin/common/kernel_aarch64_tb375fc_vendor/vmlinux.symvers "$OUT/Module.symvers"
ln -sfn "$PWD/prebuilts" "$OUT/prebuilts"   # lets the prebuilt fixdep resolve its musl rpath
```

**Step 2: Set up the build environment**

```bash
ROOT=/abs/path/to/6.18
CLANG=$ROOT/prebuilts/clang/host/linux-x86/clang-r596125/bin
DTC=$ROOT/bazel-out/k8-opt-exec-ST-d57f47055a04/bin/build/kernel/hermetic-tools/dtc
PAHOLE=$ROOT/prebuilts/kernel-build-tools/pahole

export PATH="$CLANG:/usr/local/bin:/usr/bin:/bin:$PATH"   # clang must take precedence over /usr/sbin/clang
unset MAKEFLAGS MFLAGS                                    # otherwise make is passed an empty -j
```

**Step 3: Build (`-k` collects all errors)**

```bash
make -C "$ROOT/common-modules/mediatek/kernel_device_modules-6.18" \
  LLVM=1 DEPMOD=depmod DTC="$DTC" PAHOLE="$PAHOLE" \
  -k -j"$(nproc)" \
  M="../common-modules/mediatek/kernel_device_modules-6.18" \
  O="$OUT" \
  MO="$OUT/../common-modules/mediatek/kernel_device_modules-6.18" \
  KERNEL_SRC="$ROOT/common" \
  modules
```

When building only the P1 subset, append `MGK_P1_ONLY=1`; in that case 10 symbols are still provided by P2/P3
modules that are not yet part of the subset, so `KBUILD_MODPOST_WARN=1` must also be added for modpost to pass.

Install layout:

```bash
make ... modules_install INSTALL_MOD_PATH="$OUT/staging"
```

---

**Common issues**

1. You must use the distribution `make`, not `prebuilts/build-tools/make` (the latter swallows `-j`).
2. If `MAKEFLAGS`/`MFLAGS` contain an empty `-j`, `make` fails immediately; be sure to `unset` them.
3. The `fixdep` in the prepared outdir is a musl binary that locates its libraries through an `$ORIGIN`-relative
   rpath; the `$OUT/prebuilts` symlink is required.
4. An empty `Module.symvers` makes modpost report tens of thousands of `undefined!` errors; overwrite it with
   `vmlinux.symvers`.
5. A per-directory goal (such as `M=.../drivers/leds`) only yields "Nothing to be done"; you must build the whole
   tree with `modules`.

---
