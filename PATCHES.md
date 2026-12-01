# Cydintosh 可用 ROM / DSK 与 Patch 记录

记录日期：2026-11-12  
设备：ESP32-2432S028（CYD2USB，ESP32-D0WD-V3 rev3.1）  
串口：`/dev/cu.usbserial-2130`（注意：烧录要用 `cu.*`，不要用 `tty.*`）

---

## 0. 当前可用组合

| 项目 | 文件 | 大小 | SHA256 |
|---|---|---:|---|
| ROM（Mac Plus v3，240×320 patch） | `artifacts/rom_patched.bin` | 131072 | `7e323fbd06e33421f2ea62cd2c912c80608515f0ff6a7cf3cddff97e756f9653` |
| ROM（Mac Plus v3，320×240 landscape patch） | `artifacts/rom_patched_landscape.bin` | 131072 | `45abc6e145f3f6f93b7993f987979b100ab6b28855dde1579574137eedf2ee43` |
| 可启动 800K HFS 盘（精简 System Folder） | `artifacts/cyd_boot_800k.dsk` | 819200 | `ddcf6721592b3462c130916b81e18cdd0b30a309a2f3a7c2f6831576eb069a39` |
| 可启动 800K HFS 盘（完整 System Folder，备用） | `artifacts/cyd_boot_800k_full.dsk` | 819200 | `62fe8414d007b3a30fd80abf52e6e72d8e339b6101e2e9b1a7de1549a4cec557` |
| System 3.2 源盘（400K MFS，HD20 Startup） | `artifacts/System3.2-HD20-400k.dsk` | 409600 | `cb6c94019c0c9fed96744e0e991d123b641facd84ac9bcdf829228f24b122f66` |

当前设备运行的是 **320×240 横屏** 版本（分支 `feat/landscape`）：

- ROM：`0x210000`，`artifacts/rom_patched_landscape.bin`
- App：`0x10000`，`pio run -e cyd2usb-landscape -t upload`
- 磁盘：`0x230000`，`artifacts/cyd_boot_800k.dsk`（raw 写入，不是 LittleFS）
- `data/disk.img` 与 `artifacts/cyd_boot_800k.dsk` 相同

回退到 240×320 竖屏：

- ROM：`0x210000`，`artifacts/rom_patched.bin`
- App：`0x10000`，`pio run -e cyd2usb -t upload`

> 仓库自带的 `cyd_800k.dsk`（SHA256 `03a5f431...`）**不是启动盘**：前两个字节是 `00 00`，没有 System Folder，也没有 boot blocks。直接 `cp cyd_800k.dsk data/disk.img` 会回到 `DISC: EJECT`。

---

## 1. ROM

ROM 本身没有改动，仍然是仓库 `tools/generate_patched_rom.py` 生成的 240×320 Mac Plus v3 补丁 ROM。

### 输入 ROM

```
1986-03 - 4D1F8172 - MacPlus v3.ROM
size   131072
sha256 dd908e2b65772a6b1f0c859c24e9a0d3dcde17b1c6a24f4abd8955846d7895e7
```

### 生成命令

```bash
python3 tools/generate_patched_rom.py \
  "1986-03 - 4D1F8172 - MacPlus v3.ROM" \
  -o rom_patched.bin
```

脚本内关键参数：

```python
DISP_WIDTH = 240
DISP_HEIGHT = 320
ROM_SIZE = 0x20000
ROM_PLUSv3_VERSION = 0x4D1F8172
ROM_PLUSv3_SONYDRV = 0x17D30
```

### 输出 ROM

```
rom_patched.bin
size   131072
sha256 7e323fbd06e33421f2ea62cd2c912c80608515f0ff6a7cf3cddff97e756f9653
```

设备上读回的 `0x210000` 128KB 与该文件完全一致，所以 ROM 不需要重写。

---

## 2. 可启动 DSK

### 2.1 源盘

来源：<https://earlymacintosh.org/disk_images.html>  
条目：`System 3.2 Finder 5.3` → `3.2 HD 20 Startup [400K]`

下载 `3.2 HD 20 Startup.sit` 后，它是 ZIP 包着真正的 StuffIt 文件；用 `unar` 解出：

```
HD 20 Startup v1.1.image   419284 bytes
```

这是 Disk Copy 4.2 镜像：

- 84 字节 DC42 header
- 409600 字节原始 400K 数据（MFS）
- 9600 字节 tag data

去掉前 84 字节并只取 409600 字节，得到：

```
artifacts/System3.2-HD20-400k.dsk
sha256 cb6c94019c0c9fed96744e0e991d123b641facd84ac9bcdf829228f24b122f66
```

该盘前两个字节是 `4C 4B`（`'LK'`），是真正的 Mac 启动盘。

### 2.2 工具

使用 [`mac68k-disk`](https://github.com/bircher988/mac68k-disk) v1.2.2：

```bash
git clone https://github.com/bircher988/mac68k-disk.git
cd mac68k-disk
make
```

它可以同时处理 MFS/HFS，并支持 MacBinary（保留 resource fork）、`--system` 复制 System Folder、自动写 boot blocks 和 bless HFS 卷。

### 2.3 完整版（备用）

```bash
./mac68k-disk new cyd_boot_800k_full.dsk \
  --hfs --size 800k --name Cyd \
  --system System3.2-HD20-400k.dsk

# 这里的 cyd_800k.dsk 是仓库自带的“只含应用”的非启动盘
for app in CydCtl Weather WiFi; do
  ./mac68k-disk get cyd_800k.dsk "$app" -o "$app.bin"
done

./mac68k-disk add cyd_boot_800k_full.dsk \
  CydCtl.bin Weather.bin WiFi.bin
```

完整版 System Folder 包含 7 个文件：

- `Clipboard File`
- `Finder`
- `Hard Disk 20`
- `ImageWriter`
- `Note Pad File`
- `Scrapbook File`
- `System`

该版本在 Mini vMac 上验证可启动（Finder 能创建 `DeskTop`），但 Cydintosh 只有 128KB Mac RAM，完整 System Folder 偏重，因此设备上使用精简版。

### 2.4 精简版（实际烧录）

```bash
./mac68k-disk new cyd_boot_800k.dsk \
  --hfs --size 800k --name Cyd \
  --system System3.2-HD20-400k.dsk

# 只保留 System + Finder，降低 128KB RAM 压力
./mac68k-disk rm cyd_boot_800k.dsk "System Folder:Clipboard File"
./mac68k-disk rm cyd_boot_800k.dsk "System Folder:Hard Disk 20"
./mac68k-disk rm cyd_boot_800k.dsk "System Folder:ImageWriter"
./mac68k-disk rm cyd_boot_800k.dsk "System Folder:Note Pad File"
./mac68k-disk rm cyd_boot_800k.dsk "System Folder:Scrapbook File"

# 这里的 cyd_800k.dsk 是仓库自带的“只含应用”的非启动盘
for app in CydCtl Weather WiFi; do
  ./mac68k-disk get cyd_800k.dsk "$app" -o "$app.bin"
done

./mac68k-disk add cyd_boot_800k.dsk \
  CydCtl.bin Weather.bin WiFi.bin
```

精简版内容：

```
System Folder:
  Finder    FNDR/MACS   resource 56550
  System    ZSYS/MACS   resource 172298
CydCtl      APPL/CYDC   resource 61446
Weather     APPL/WTHR   resource 63700
WiFi        APPL/WIFI   resource 63243
```

验证：

```bash
./mac68k-disk info cyd_boot_800k.dsk
./mac68k-disk ls -lR cyd_boot_800k.dsk
```

期望输出包含：

```
startup   yes (System Folder "System Folder")
opens     Finder
```

前 2 字节：

```
4c 4b 60 00 00 86 00 12 ...
```

### 2.5 输出 DSK

```
artifacts/cyd_boot_800k.dsk
size   819200
sha256 ddcf6721592b3462c130916b81e18cdd0b30a309a2f3a7c2f6831576eb069a39
```

---

## 3. 代码 Patch

### 3.1 问题：LittleFS 不适合可写软盘镜像

原实现把 `disk.img` 放在 LittleFS 分区里。LittleFS 使用 CTZ skip-list，随机修改文件靠前的块时，会把后面整条链重写一遍。

实测日志（只写了 5 个 512 字节扇区）：

```
W 0 off=1024  used=831488  free=1069056
W 1 off=8192  used=1654784 free=245760
W 2 off=8704  used=1667072 free=233472
W 3 off=9728  used=1900544 free=0
E ... No more free space 0x17
```

Mac 启动时会写 HFS 卷头（偏移 1024）和目录区（偏移 8192 附近），于是 LittleFS 在几次写入后就把 1.9MB 分区写满。Finder 写 `DeskTop` 失败，屏幕提示：

```
Please unlock the disk ... The desktop file couldn't be created
```

### 3.2 新实现：raw 分区 + 4K 写回缓存

文件：`src/disc_lfs.c`（保留旧文件名，内部已改为 raw 后端）

- 镜像直接存放在 `disk` 分区偏移 0（flash 地址 `0x230000`）
- 通过 `esp_partition_read()` / `esp_partition_write()` / `esp_partition_erase_range()` 访问
- 4 个 4KB 块的写回缓存（16KB）
- 512 字节写入只修改对应的 4KB 块；缓存满时按轮转淘汰并 flush
- 每 60 帧由 `disc_lfs_flush()` 统一落盘（与 `umac_1hz_event` 同步，实际约 1–3 秒，取决于帧率）

关键参数：

```c
#define DISK_IMAGE_SIZE 819200
#define BLOCK_SIZE      4096
#define CACHE_BLOCKS    4
```

### 3.3 其他代码改动

- `src/main.c`
  - `disc_lfs_open(..., 0)`：读写挂载
  - 每 60 帧调用 `disc_lfs_flush()`（实际约 1–3 秒，取决于帧率）
- `include/disc_lfs.h`
  - 新增 `void disc_lfs_flush(void);`
- `README.md`
  - 磁盘改为 raw 烧录，不再使用 `pio run -t uploadfs`

### 3.4 注意

- `src/CMakeLists.txt` 仍保留 `joltwallet__littlefs` 依赖，但磁盘后端已经不再调用 LittleFS；后续可以清理。
- raw 分区没有 LittleFS 的磨损均衡；日常使用没问题，但不要做高频写盘压测。
- 写盘每 60 帧落盘一次（实际约 1–3 秒）；关机/断电前建议等几秒。

---

## 4. 烧录步骤

### 4.1 ROM

```bash
~/.platformio/penv/bin/python -m esptool \
  --chip esp32 \
  -p /dev/cu.usbserial-2130 \
  -b 460800 \
  --before default-reset \
  --after hard-reset \
  write-flash --no-progress 0x210000 artifacts/rom_patched.bin
```

### 4.2 App

```bash
pio run -e cyd2usb -t upload --upload-port /dev/cu.usbserial-2130
```

### 4.3 磁盘（raw）

```bash
~/.platformio/penv/bin/python -m esptool \
  --chip esp32 \
  -p /dev/cu.usbserial-2130 \
  -b 460800 \
  --before default-reset \
  --after hard-reset \
  write-flash --no-progress 0x230000 artifacts/cyd_boot_800k.dsk
```

**不要使用：**

```bash
pio run -e cyd2usb -t uploadfs
```

`uploadfs` 会写入 LittleFS 格式，和现在的 raw 后端不兼容。

### 4.4 更新 Mac 应用后

```bash
./tools/update-disk.sh data/disk.img
~/.platformio/penv/bin/python -m esptool \
  --chip esp32 -p /dev/cu.usbserial-2130 -b 460800 \
  --before default-reset --after hard-reset \
  write-flash --no-progress 0x230000 data/disk.img
```

---

## 5. 复现清单

1. 准备 Mac Plus v3 ROM（`4D1F8172`，128KB）
2. 运行 `tools/generate_patched_rom.py` 生成 `rom_patched.bin`
3. 下载 `3.2 HD 20 Startup [400K]`，解出 `.image`，去掉 84 字节 DC42 header 和 tag 数据
4. 用 `mac68k-disk` 创建 800K HFS 启动盘，复制 System Folder
5. 从 `cyd_800k.dsk` 提取 `CydCtl` / `Weather` / `WiFi`（MacBinary）
6. 添加到新盘，确认 `info` 显示 `startup yes`
7. 烧录 ROM、App、raw 磁盘
8. 串口确认 `disc_raw: Opened raw disk image, size=819200, ro=0`

---

## 6. 文件清单

```
artifacts/rom_patched.bin             131072  ROM
artifacts/cyd_boot_800k.dsk           819200  实际烧录的精简版启动盘
artifacts/cyd_boot_800k_full.dsk      819200  完整 System Folder 备用版
artifacts/System3.2-HD20-400k.dsk     409600  System 3.2 源盘
artifacts/SHA256SUMS                          校验和
```

`artifacts/` 目前被 `.gitignore` 忽略，仅用于本地保存。

**版权提醒**：Mac Plus ROM 和 System 3.2 是 Apple 的版权文件。仓库里已有的 `cyd_800k.dsk` 只包含 Cydintosh 自己的应用；如果把 `artifacts/` 或 System 3.2 提交到公开仓库，请先确认你有相应权利。`PATCHES.md` 本身不包含版权文件，可以安全提交。

---

## 7. 横屏 320×240（feat/landscape）

- 新环境：

  ```bash
  pio run -e cyd2usb-landscape -t upload --upload-port /dev/cu.usbserial-2130
  ```

- 横屏 ROM 生成：

  ```bash
  python3 tools/generate_patched_rom.py \
    "1986-03 - 4D1F8172 - MacPlus v3.ROM" \
    --width 320 --height 240 \
    -o artifacts/rom_patched_landscape.bin
  ```

  SHA256：

  ```
  45abc6e145f3f6f93b7993f987979b100ab6b28855dde1579574137eedf2ee43
  ```

  烧录地址仍是 `0x210000`。

- 显示实现：LCD 面板保持原生 **240×320 竖屏**，`src/display.c` 在软件中把
  320×240 framebuffer **顺时针旋转 90°**，再按原生竖屏窗口传输。这样不依赖
  MADCTL 的 `swap_xy`/mirror，避免不同批次面板方向不一致的问题。
- 触摸实现：XPT2046 原生坐标在 `src/touch_cyd.c` 中做 **逆时针 90°** 映射：

  ```c
  current_event.x = raw_y;
  current_event.y = (PANEL_WIDTH - 1) - raw_x;
  ```

  已在实际设备上验证：手指方向与光标方向一致。
- 磁盘镜像不用改，仍是 800K HFS；横竖屏只影响 ROM、显示和触摸。
- 回退竖屏：烧 `artifacts/rom_patched.bin`，并运行
  `pio run -e cyd2usb -t upload`。

---

## 8. 已知限制

- 模拟的是 Sony 软驱，镜像最大 **800K**（400K/800K）。TF 卡可以放很多镜像，但不能直接当一个大容量 Mac 硬盘用；要更大卷需要增加 SCSI/HD20 硬盘模拟。
- 横屏 320×240 已在 `feat/landscape` 分支实现（见第 7 节），但显示是软件旋转，帧率约 22 FPS。
- 磁盘当前是单盘，运行中不能换镜像；换盘需要重新烧录或后续实现镜像选择。
