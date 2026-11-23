# TB375FC(联想小新 Pad Pro 12.7 2025) 6.18 厂商内核模块树

[English](README_en.md) · **中文** 

> 本仓库派生自我的 [TB375FC 内核模块仓库](https://github.com/kquieter-debug/android_kernel_modules_tb375fc)  
> 该项目的目的是将设备原内核的 KMI 基线由 android14-6.1 提升至 android17-6.18 
> 尚不确定是否会在移植完成后继续维护该仓库，请以最近的仓库状态为准
---

## 尚未完成适配 ，请勿在生产环境使用

## 仓库说明

本仓库是厂商 BSP 驱动树的一个迁移分支。目录 `kernel_device_modules-6.18/`
对应父仓库的 `kernel_device_modules-6.1/`，除目录改名外还包含大量面向 6.18 的 API 适配  
本仓库的构建依赖于由谷歌分发的完整内核构建平台(Kleaf)，但不包含内核源码本身

| 路径 | 说明 |
|---|---|
| `kernel_device_modules-6.18/` | 厂商驱动树主体（约 2600 个源文件、556 个模块） |
| `kernel_device_modules-6.18/Kbuild` | kbuild 入口；`MGK_P1_ONLY=1` 时改为包含 `Kbuild.p1` |
| `kernel_device_modules-6.18/Kbuild.p1` | P1（最小可用）模块子集清单 |
| `kernel_device_modules-6.18/p1build/` | P1 子集的 Kleaf 包装包（`Makefile` + `BUILD.bazel`） |
| `build.config.mgk.aarch64` | 外部模块构建必需的路径变量（`DEVICE_MODULES_PATH` 等） |
| `device/tb375fc/tb375fc_device.config` | 设备配置片段（含三条 6.18 移植决策） |
| `mgk_64_k61_618.config` | 修正厂商 defconfig 中签名密钥路径的补充片段 |
| `vendor_dlkm_modules.load` | `vendor_dlkm` 镜像的模块加载顺序清单 |
| `vendor/` | 以独立 Kleaf 目标构建的厂商模块（见 `MGK_64_K61_KLEAF_MODULES`） |

- **注意，以上路径包含的构建配置文件随时会发生变化/删除，请以仓库最新版本为准**   

- 设备配置里三条关键决策：关闭上游 `COMMON_CLK_MEDIATEK` / `PINCTRL_MTK_V2`
系列（否则与厂商 `clk-common` / `pinctrl-mtk-v2` 重复导出同一批符号）、关闭
`CONFIG_MTK_AEE_FEATURE`、关闭 `CONFIG_MTK_IOMMU_MISC_TEST`。

## 构建 (Kleaf)

所有命令在 以拉取完整谷歌分发的内核构建平台下的根目录中执行，根目录下应当可见 `/common` 和 `common-modules` 等目录，在这里我将根目录命名为 `/6.18` 首次构建前先确认已安装 `bazel` 所需的依赖

```bash
cd 6.18

# 1) 厂商内核镜像（Image / Image.lz4 / System.map / vmlinux / vmlinux.symvers）
tools/bazel build //common:kernel_aarch64_tb375fc_vendor --config=fast

# 2) P1 变体：额外编出 in-tree 模块并生成非空 Module.symvers
tools/bazel build //common:kernel_aarch64_tb375fc_p1 --config=fast

# 3) 构建全部厂商模块（556 个 .ko）
tools/bazel build //common-modules/mediatek:mgk_64_k61_modules --config=fast

# 4) 全部模块的安装布局（staging 目录 + modules.dep）
tools/bazel build //common-modules/mediatek:mgk_64_k61_modules_install --config=fast

# 5) P1 子集（共计274 个 .ko，用于最小启动验证）
tools/bazel build //common-modules/mediatek:mgk_p1_modules_install --config=fast

# 6) 完整内核模块构建（vendor_dlkm erofs + 分发目录）
tools/bazel build //common-modules/mediatek:mgk_64_k61_images --config=fast
tools/bazel build //common-modules/mediatek:mgk_64_k61_dist --config=fast
```

产物位置默认在 `bazel-bin/` 下，例如 `bazel-bin/common-modules/mediatek/mgk_p1_modules_install/`

> **WSL 提示**：若 `tools/bazel` 因 musl 版 `py3-cmd` 与宿主 `LD_PRELOAD`
> 冲突而失败，如果发生了这类情况可改用 glibc 版本：
>
> ```bash
> prebuilts/build-tools/linux-x86/bin/py3-cmd build/kernel/kleaf/bazel.py build <target> --config=fast
> ```

## 构建（kbuild + clang）

-  **我尚未尝试过使用 clang 直接构建模块，因此该部分构建说明仅供参考** 

Kleaf 每次只暴露少量编译错误（`make` 并行且非 keep-going），若需要一次性
拿到全量错误清单时，可绕过 bazel 直接跑 kbuild

**步骤 1：准备内核输出目录与符号表**

```bash
cd 6.18
tools/bazel build //common:kernel_aarch64_tb375fc_vendor_modules_prepare --config=fast
tools/bazel build //common:kernel_aarch64_tb375fc_vendor --config=fast

OUT=/abs/path/to/out618
mkdir -p "$OUT"
tar xf bazel-bin/common/kernel_aarch64_tb375fc_vendor_modules_prepare/modules_prepare_outdir.tar.gz -C "$OUT"

# kernel_build 输出的 Module.symvers 恒为 0 字节，真正的符号表是 vmlinux.symvers
cp -f bazel-bin/common/kernel_aarch64_tb375fc_vendor/vmlinux.symvers "$OUT/Module.symvers"
ln -sfn "$PWD/prebuilts" "$OUT/prebuilts"   # 让预置 fixdep 的 musl rpath 解析成功
```

**步骤 2：构造编译环境**

```bash
ROOT=/abs/path/to/6.18
CLANG=$ROOT/prebuilts/clang/host/linux-x86/clang-r596125/bin
DTC=$ROOT/bazel-out/k8-opt-exec-ST-d57f47055a04/bin/build/kernel/hermetic-tools/dtc
PAHOLE=$ROOT/prebuilts/kernel-build-tools/pahole

export PATH="$CLANG:/usr/local/bin:/usr/bin:/bin:$PATH"   # clang 必须优先于 /usr/sbin/clang
unset MAKEFLAGS MFLAGS                                    # 否则 make 会带一个空的 -j
```

**步骤 3：编译（`-k` 收集全部错误）**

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

只构建 P1 子集时追加 `MGK_P1_ONLY=1`；此时仍有 10 个符号由尚未纳入子集的
P2/P3 模块提供，需要再加 `KBUILD_MODPOST_WARN=1` 才能通过 modpost。

安装布局：

```bash
make ... modules_install INSTALL_MOD_PATH="$OUT/staging"
```

---

**常见问题**

1. 必须使用发行版的 `make`，不能用 `prebuilts/build-tools/make`（它会吞掉 `-j`）。
2. `MAKEFLAGS`/`MFLAGS` 若带空 `-j`，`make` 直接报错，务必 `unset`。
3. 预置 outdir 里的 `fixdep` 是 musl 二进制，靠 `$ORIGIN` 相对 rpath 找库；
   `$OUT/prebuilts` 符号链接不能少。
4. `Module.symvers` 为空会让 modpost 报上万条 `undefined!`，用 `vmlinux.symvers` 覆盖。
5. 单目录目标（如 `M=.../drivers/leds`）只会得到 "Nothing to be done"，必须整树 `modules`。

---
