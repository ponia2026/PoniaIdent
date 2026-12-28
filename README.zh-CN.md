# PoniaIdent

[English](README.md) | 简体中文 | [繁體中文](README.zh-TW.md)

街机 ROM 收藏的识别与 romset 审核工具。

家用机的收藏目前只读取前端声明的核心（L0）；内容比对与核心排序（L1 到 L3）目前只覆盖街机 romset。

把它指向一个 ROM 文件夹，它会告诉你每一组到底是什么、该用哪个模拟器核心运行，以及哪些 ROM 缺失、或来自不同的 romset 版本。识别依据的是内容（压缩包内每个文件的 SHA1，或 CRC32 加大小），所以文件夹改名、文件名翻译成中文都不影响。

它位于依 dat 修复的工具上游，不是要取代它们：clrmamepro 和 RomVault 的起点是“你已经知道要用哪份 dat”，PoniaIdent 的起点是“一堆没人叫得出名字的压缩包”。

不附模拟器核心、不附 ROM、不附 dat 文件。它不属于 PoniaEmu 项目。

## 用哪个核心：四层判断，一个答案

一款游戏该用哪个核心，由四层来回答，后一层可以推翻前一层：

| 层 | 问题 | 来源 |
|---|---|---|
| **L0** 声明 | 前端自己指定了哪个核心？ | Pegasus `launch`、gamelist `<core>`、EmuELEC 文件夹布局、`metadata.ponia.txt` |
| **L1** 名称 | 这组的名字说明了什么？ | romset 名称对应的 MAME 驱动 → 平台、核心顺序、依赖的其他 romset |
| **L2** 内容 | 文件对不对？ | 逐个文件对照 dat；只做标示和同分时的取舍，不改核心顺序 |
| **L3** 实测 | 这个核心真的能运行这款游戏吗？ | 本项目自己的实测（`dat/l3/l3_results.tsv`），以及这款游戏自己的 `x-core-tested` 记录 |

`poniaident resolve`（库里是 `resolve_core`）给出唯一的答案。前端自己决定做到哪一层：要求启动快的播放器用 L0 + L1，桌面工具可以做到 L3。在 225 款可玩的街机游戏上，只用 L0 选对可用核心的有 185 款，L0 + L1 有 209 款。

```
$ poniaident resolve "MAME ACT" --target android-v8a
ARCHIVE                        CORE           SURE    BY  L0             L1             L2             L3
runark.zip                     mamearcade     high    L1  -              mamearcade     mamearcade     mamearcade
batmanfr.zip                   mame2003_plus  high    L1  -              mame2003_plus  mame2003_plus  mame2003_plus
wofa.zip                       mamearcade     high    L3  -              fbneo          fbneo          mamearcade
```

`BY` 是最后拍板的那一层：`wofa.zip` 是 CPS1 的游戏（按名称 fbneo 优先），但在这个平台上的实测是用完整 MAME 运行起来的。

## 预览：审核一个文件夹

扫描一个街机 zip 文件夹（`poniaident scan <folder> --pack arcade.pidb`）：

```
ARCHIVE                          SCORE  CONFIDENCE SYSTEM         CORE       SET (missing)
-------------------------------- ------ --------- --------       ---------- ----------------------------------------
1941.zip                         0.81   certain   cps1           fbneo      1941  (merged pack, +34 extra files)
1944j.zip                        1.00   certain   cps2           fbneo      1944j  [alt: mame2003_plus mame2010]  (diff pack 3/3)  needs 1944.zip:15
19xxjr2.zip                      0.94   probable  cps2           fbneo      19xxjr2  [alt: mame2003_plus mame2010]  (revision of 19xxjr2: 12 files differ)
2020bb.zip                       0.44   weak      neogeo         mame2010   2020bb  [alt: fbneo mame2003_plus]  (-24/33)  needs neogeo.zip:24 (bios)
bgaregga.zip                     0.79   certain   battleg        fbneo      bgaregga  (merged pack, +22 extra files)
ffightae.zip                     0.72   probable  cps1           fbneo      ffightae  [alt: mame2003_plus mame2010]  (-3/9)  needs ffight.zip:3

6 archives: 3 certain, 2 probable, 1 weak, 0 unknown
```

怎么看：`1944j.zip` 是 `1944j` 这一组，而且是只装了跟父组不同部分的包，所以它也会说还需要哪个 zip（`1944.zip`）。`19xxjr2.zip` 文件名和这组一样，但有十二个文件被改过（汉化或修改版），所以只算“可能”符合，核心可能不接受。`2020bb.zip` 在这里不完整，只是因为文件夹里没有 Neo Geo 的 bios zip。这里的 `CORE` 列只是 dat 单方面的说法；实际要用哪个核心，请看 `resolution`（见下）。

同一次扫描输出成 JSON（`--json`，或用 `--ndjson` 每行一个对象），每个压缩包会带上候选组与完整度、缺了什么、缺的东西在哪里，以及 dat 里这组的标题。程序旁边有 L1 索引时，还会带上 `resolution`（＝`resolve` 的答案）和 `dependencies`（这组需要的每个 romset、附近有没有同名 zip、是不是很可能需要）。所有说明都是消息代码加参数，旁边附英文，方便前端翻译。

## 下载

每个版本有三个包，每个包都含程序、`romset_to_sourcefile.pidx`（L1 索引）、`emuelec_systems.tsv`、`l3_results.tsv`、`METADATA.md` 和许可证文件：

| 包 | 适用 |
|---|---|
| `poniaident-<version>-windows-x64.zip` | Windows 10 1903 及以上，x64 |
| `poniaident-<version>-linux-x86_64.tar.gz` | 任何 x86_64 Linux（完全静态链接） |
| `poniaident-<version>-linux-arm64.tar.gz` | 任何 64 位 ARM Linux（完全静态链接） |

不附答案包（`poniaident.pidb`）：要用 L2，请用你自己的 dat 建一份（见下）。

## 现状

1.0.0，第一个正式版（每版改了什么见 `CHANGELOG.md`）。引擎和命令行工具对 zip 压缩包的功能已经齐全。设计笔记放在作者电脑上的 `docs/`，刻意不放进这个仓库。

## 编译与使用

```
cmake -S prototype -B prototype/build && cmake --build prototype/build
prototype/build/poniaident resolve <folder|archive> [--pegasus-root <root>] [--max-layer 0-3] [--target <build>] [--json]
prototype/build/poniaident pack <out.pidb> --dat <dat.xml> [--dat <another.xml> ...]
prototype/build/poniaident scan <folder> [--pack <file.pidb> | --dat <dat.xml> ...] [-r] [--json | --ndjson] [--all]
prototype/build/poniaident identify <archive.zip> [--pack <file.pidb> | --dat <dat.xml> ...] [--json]
prototype/build/poniaident declare <root> [--json]       (L0 only)
prototype/build/poniaident platform <folder> [--json]    (L1 only)
```

`--target` 指定答案是给哪个平台的（`windows-x64`、`linux-x86_64`、`linux-arm64`、`linux-armhf`、`android-v8a`、`android-v7a`）：L3 实测只有在当初测试的平台上才完全算数。平台没有附带完整 MAME 核心时加 `--no-full-mame`。`resolve`、`scan`、`identify` 会读取每个压缩包旁边的 `metadata.ponia.txt`（不需要的话加 `--no-metadata`）。

L2 对照的对象，可以是**答案包**（`--pack`），也可以直接是 dat（`--dat`）。答案包是一份或多份 dat 的精简离线版：每组的父组、评级、标题和 rom 清单（名称、大小、crc32），其他都不放。用 `poniaident pack` 从 dat 建一次就好；之后不需要 dat、不用解析、不用联网。三份常用街机 dat 做成的答案包，加载只要四分之一秒、约 80 MB 内存，直接读 dat 要两倍。没给 `--pack` 也没给 `--dat` 时，会用程序旁边的 `poniaident.pidb`。

每个 `--dat` 都是 MAME listxml 或 Logiqx 格式的 xml。可能描述你收藏的 dat 都给它：两份 dat 都描述的组，会分别对照，答案会说明是哪份 dat 对得上。dat 的版本要跟 ROM 相符：为 MAME 0.139 整理的收藏，要用 0.139 那一代的 dat，不是今天的。

`poniaident scan` 只读 zip 的目录（不解压），一千个压缩包的文件夹几秒就扫完。`-r` 连下层文件夹一起扫，一次一个文件夹（拆开的 romset 要跟旁边的 zip 放在一起才完整）。`--ndjson` 边扫边输出，每行一个 JSON 对象：先 `header`，每个文件夹是一串 `archive` 加一行 `folder`，最后 `summary`，前端可以拿来显示进度。

## 获取 dat

PoniaIdent 从不附带 dat，要在你自己的电脑上从上游项目下载：

- **FBNeo**（可选，仅限用户自己的电脑；它的许可证禁止商用，所以不放进任何发布的答案包）：`libretro/FBNeo` 的 `dats/` 文件夹，`FinalBurn Neo (ClrMame Pro XML, Arcade only).dat`。下载脚本会锁定某个 commit，而不是跟着 `master` 跑：向 GitHub API 查询当前 `master` 的 SHA（或用 `-Ref <sha>` 指定），从 `raw.githubusercontent.com/<sha>/dats/` 下载每个文件，大小和 API 返回的比对，计算 SHA-256，复制到目标位置后再算一次；文件头、中段或文件尾任一个 4 KB 区块全是零的文件（损坏的副本）会被拒绝；最后写出 `MANIFEST.json`，记下 commit、日期、组数、每个文件的大小和哈希。`-All` 会下载该文件夹里所有 `*.dat`。
- **MAME**（`mame.xml`）：用你要对照的那个 MAME 版本自己生成，`mame -listxml > mame.xml`（约 12 秒；0.289 版约 320 MB、约 50,000 台机器）。`MANIFEST.json` 会记下来源的 MAME 版本。
- **较旧的 MAME 世代**（mame2003-plus、mame2010 等）：用该版本对应的 `-listxml`，或 libretro 核心附带的 xml。记得确认文件完整；被截断的 xml 不会报错，只是描述的组会变少。

`dat/` 除了仓库刻意跟踪的几份表（清单见 `dat/README.md`：L1 索引的来源、EmuELEC 系统表、L3 实测结果和 `MANIFEST.json`）之外，都不进版本控制。

## 给前端

- `INTEGRATION.md`：四层判断，以及前端该用哪几层（PoniaEmu 用 L0 + L1、不用答案包）；怎么链接库或调用命令行、`resolve_core`、依赖文件、目前还没覆盖的部分。
- `METADATA.md`：Ponia metadata 文件的核心字段（`x-core`、`x-core-default`、`x-core-tested`、生成者标记行）、谁可以重写一份文件，以及怎样算 `ok` 或 `fails` 的一次实测。这份定义由 PoniaIdent 负责，读写这些字段的程序都照它走。
- `Migration.md`：你要附带的数据文件，以及怎么标示来源。

## 许可

双许可：开源用途采用 **AGPL-3.0-or-later**；闭源产品与付费发行采用**商业许可**。L3 实测结果和本项目自己整理的其他数据表，许可与代码相同。

- `LICENSING.md`：适用哪一种、哪些不在范围内、每个源文件必须带的文件头、贡献规则
- `LICENSE`：AGPL-3.0-or-later 全文
- `LICENSE-COMMERCIAL.md`：商业许可条款与获取方式
- `NOTICE.md`：第三方组件，以及绝对不会附带的东西
- `PACK-LICENSE.md`、`ATTRIBUTION.md`：答案包的条款与来源标示（答案包是发布附件，不在 git 里）

如果推出付费版，它是另一个独立的专有程序：不在这个仓库里，以独立进程调用免费的命令行工具，不链接这里的代码。

以上中文为说明用的翻译，条款以英文版 `README.md` 与各许可证文件为准。

SPDX-License-Identifier: `AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial`

Copyright (c) 2026 Ponia.
