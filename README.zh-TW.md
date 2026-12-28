# PoniaIdent

[English](README.md) | [简体中文](README.zh-CN.md) | 繁體中文

街機 ROM 收藏的辨識與 romset 稽核工具。

家用機的收藏目前只讀前端宣告的核心（L0）；內容比對與核心排序（L1 到 L3）目前只涵蓋街機 romset。

把它指向一個 ROM 資料夾，它會告訴你每一組到底是什麼、該用哪顆模擬器核心執行，以及哪些 ROM 缺少、或來自不同的 romset 版本。辨識依據的是內容（壓縮檔內每個檔案的 SHA1，或 CRC32 加大小），所以資料夾改名、檔名翻譯成中文都不影響。

它在依 dat 修復的工具上游，不是要取代它們：clrmamepro 和 RomVault 的起點是「你已經知道要用哪份 dat」，PoniaIdent 的起點是「一堆沒人叫得出名字的壓縮檔」。

不附模擬器核心、不附 ROM、不附 dat 檔。它不屬於 PoniaEmu 專案。

## 用哪顆核心：四層判斷，一個答案

一款遊戲該用哪顆核心，由四層來回答，後一層可以推翻前一層：

| 層 | 問題 | 來源 |
|---|---|---|
| **L0** 宣告 | 前端自己指定了哪顆核心？ | Pegasus `launch`、gamelist `<core>`、EmuELEC 資料夾配置、`metadata.ponia.txt` |
| **L1** 名稱 | 這組的名字說明了什麼？ | romset 名稱對應的 MAME 驅動 → 平台、核心順序、依賴的其他 romset |
| **L2** 內容 | 檔案對不對？ | 逐檔對照 dat；只做標示和同分時的取捨，不改核心順序 |
| **L3** 實測 | 這顆核心真的跑得起這款遊戲嗎？ | 本專案自己的實測（`dat/l3/l3_results.tsv`），以及這款遊戲自己的 `x-core-tested` 紀錄 |

`poniaident resolve`（函式庫裡是 `resolve_core`）給出唯一的答案。前端自己決定做到哪一層：要求開得快的播放器用 L0 + L1，桌面工具可以做到 L3。在 225 款可玩的街機遊戲上，只用 L0 選對可用核心的有 185 款，L0 + L1 有 209 款。

```
$ poniaident resolve "MAME ACT" --target android-v8a
ARCHIVE                        CORE           SURE    BY  L0             L1             L2             L3
runark.zip                     mamearcade     high    L1  -              mamearcade     mamearcade     mamearcade
batmanfr.zip                   mame2003_plus  high    L1  -              mame2003_plus  mame2003_plus  mame2003_plus
wofa.zip                       mamearcade     high    L3  -              fbneo          fbneo          mamearcade
```

`BY` 是最後拍板的那一層：`wofa.zip` 是 CPS1 的遊戲（依名稱 fbneo 優先），但在這個平台上的實測是用完整 MAME 跑起來的。

## 預覽：稽核一個資料夾

掃描一個街機 zip 資料夾（`poniaident scan <folder> --pack arcade.pidb`）：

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

怎麼看：`1944j.zip` 是 `1944j` 這一組，而且是只裝了跟父組不同部分的包，所以它也會說還需要哪個 zip（`1944.zip`）。`19xxjr2.zip` 檔名和這組一樣，但有十二個檔案被改過（翻譯或修改版），所以只算「可能」符合，核心可能不接受。`2020bb.zip` 在這裡不完整，只是因為資料夾裡沒有 Neo Geo 的 bios zip。這裡的 `CORE` 欄只是 dat 單方面的說法；實際要用哪顆核心，請看 `resolution`（見下）。

同一次掃描輸出成 JSON（`--json`，或用 `--ndjson` 每行一個物件），每個壓縮檔會帶上候選組與完整度、缺了什麼、缺的東西在哪裡，以及 dat 裡這組的標題。程式旁邊有 L1 索引時，還會帶上 `resolution`（＝`resolve` 的答案）和 `dependencies`（這組需要的每個 romset、附近有沒有同名 zip、是不是很可能需要）。所有說明都是訊息代碼加參數，旁邊附英文，方便前端翻譯。

## 下載

每個版本有三個包，每包都含程式、`romset_to_sourcefile.pidx`（L1 索引）、`emuelec_systems.tsv`、`l3_results.tsv`、`METADATA.md` 和授權檔：

| 包 | 適用 |
|---|---|
| `poniaident-<version>-windows-x64.zip` | Windows 10 1903 以上，x64 |
| `poniaident-<version>-linux-x86_64.tar.gz` | 任何 x86_64 Linux（完全靜態連結） |
| `poniaident-<version>-linux-arm64.tar.gz` | 任何 64 位元 ARM Linux（完全靜態連結） |

不附答案包（`poniaident.pidb`）：要用 L2，請用你自己的 dat 建一份（見下）。

## 現況

1.0.0，第一個正式版（每版改了什麼見 `CHANGELOG.md`）。引擎和命令列工具對 zip 壓縮檔的功能已經齊全。設計筆記放在作者電腦上的 `docs/`，刻意不放進這個倉庫。

## 編譯與使用

```
cmake -S prototype -B prototype/build && cmake --build prototype/build
prototype/build/poniaident resolve <folder|archive> [--pegasus-root <root>] [--max-layer 0-3] [--target <build>] [--json]
prototype/build/poniaident pack <out.pidb> --dat <dat.xml> [--dat <another.xml> ...]
prototype/build/poniaident scan <folder> [--pack <file.pidb> | --dat <dat.xml> ...] [-r] [--json | --ndjson] [--all]
prototype/build/poniaident identify <archive.zip> [--pack <file.pidb> | --dat <dat.xml> ...] [--json]
prototype/build/poniaident declare <root> [--json]       (L0 only)
prototype/build/poniaident platform <folder> [--json]    (L1 only)
```

`--target` 指定答案是給哪個平台的（`windows-x64`、`linux-x86_64`、`linux-arm64`、`linux-armhf`、`android-v8a`、`android-v7a`）：L3 實測只有在當初測試的平台上才完全算數。平台沒附完整 MAME 核心時加 `--no-full-mame`。`resolve`、`scan`、`identify` 會讀每個壓縮檔旁邊的 `metadata.ponia.txt`（不要的話加 `--no-metadata`）。

L2 對照的對象，可以是**答案包**（`--pack`），也可以直接是 dat（`--dat`）。答案包是一份或多份 dat 的精簡離線版：每組的父組、評等、標題和 rom 清單（名稱、大小、crc32），其他都不放。用 `poniaident pack` 從 dat 建一次就好；之後不需要 dat、不用解析、不用連網。三份常用街機 dat 做成的答案包，載入只要四分之一秒、約 80 MB 記憶體，直接讀 dat 要兩倍。沒給 `--pack` 也沒給 `--dat` 時，會用程式旁邊的 `poniaident.pidb`。

每個 `--dat` 都是 MAME listxml 或 Logiqx 格式的 xml。可能描述你收藏的 dat 都給它：兩份 dat 都描述的組，會分別對照，答案會說明是哪份 dat 對得上。dat 的版本要跟 ROM 相符：為 MAME 0.139 整理的收藏，要用 0.139 那一代的 dat，不是今天的。

`poniaident scan` 只讀 zip 的目錄（不解壓），一千個壓縮檔的資料夾幾秒就掃完。`-r` 連下層資料夾一起掃，一次一個資料夾（拆開的 romset 要跟旁邊的 zip 放在一起才完整）。`--ndjson` 邊掃邊輸出，每行一個 JSON 物件：先 `header`，每個資料夾是一串 `archive` 加一行 `folder`，最後 `summary`，前端可以拿來顯示進度。

## 取得 dat

PoniaIdent 從不附 dat，要在你自己的電腦上從上游專案下載：

- **FBNeo**（選用，只限使用者自己的電腦；它的授權禁止商用，所以不放進任何發佈的答案包）：`libretro/FBNeo` 的 `dats/` 資料夾，`FinalBurn Neo (ClrMame Pro XML, Arcade only).dat`。下載腳本會鎖定某個 commit，而不是跟著 `master` 跑：向 GitHub API 查目前 `master` 的 SHA（或用 `-Ref <sha>` 指定），從 `raw.githubusercontent.com/<sha>/dats/` 下載每個檔，大小和 API 回報的比對，算 SHA-256，複製到目的地後再算一次；檔頭、中段或檔尾任一個 4 KB 區塊全是零的檔（損壞的複本）會被拒絕；最後寫出 `MANIFEST.json`，記下 commit、日期、組數、每個檔的大小和雜湊。`-All` 會下載該資料夾裡所有 `*.dat`。
- **MAME**（`mame.xml`）：用你要對照的那個 MAME 版本自己產生，`mame -listxml > mame.xml`（約 12 秒；0.289 版約 320 MB、約 50,000 台機器）。`MANIFEST.json` 會記下來源的 MAME 版本。
- **較舊的 MAME 世代**（mame2003-plus、mame2010 等）：用該版本對應的 `-listxml`，或 libretro 核心附的 xml。記得確認檔案完整；被截斷的 xml 不會報錯，只是描述的組會變少。

`dat/` 除了倉庫刻意追蹤的幾份表（清單見 `dat/README.md`：L1 索引的來源、EmuELEC 系統表、L3 實測結果和 `MANIFEST.json`）之外，都不進版控。

## 給前端

- `INTEGRATION.md`：四層判斷，以及前端該用哪幾層（PoniaEmu 用 L0 + L1、不用答案包）；怎麼連結函式庫或呼叫命令列、`resolve_core`、依賴檔、目前還沒涵蓋的部分。
- `METADATA.md`：Ponia metadata 檔的核心欄位（`x-core`、`x-core-default`、`x-core-tested`、產生者標記行）、誰可以重寫一份檔，以及怎樣算 `ok` 或 `fails` 的一次實測。這份定義由 PoniaIdent 負責，讀寫這些欄位的程式都照它走。
- `Migration.md`：你要附帶的資料檔，以及怎麼標示來源。

## 授權

雙授權：開源用途採 **AGPL-3.0-or-later**；封閉產品與付費發行採**商業授權**。L3 實測結果和本專案自己整理的其他資料表，授權與程式碼相同。

- `LICENSING.md`：適用哪一種、哪些不在範圍內、每個原始碼檔必須帶的檔頭、貢獻規則
- `LICENSE`：AGPL-3.0-or-later 全文
- `LICENSE-COMMERCIAL.md`：商業授權條款與取得方式
- `NOTICE.md`：第三方元件，以及絕對不會附帶的東西
- `PACK-LICENSE.md`、`ATTRIBUTION.md`：答案包的條款與來源標示（答案包是發佈附件，不在 git 裡）

如果推出付費版，它是另一個獨立的專有程式：不在這個倉庫裡，以獨立行程呼叫免費的命令列工具，不連結這裡的程式碼。

以上中文為說明用的翻譯，條款以英文版 `README.md` 與各授權檔為準。

SPDX-License-Identifier: `AGPL-3.0-or-later OR LicenseRef-Ponia-Commercial`

Copyright (c) 2026 Ponia.
