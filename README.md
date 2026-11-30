# xr18-fm1-bridge

把 M-VAVE FM-1 当无线遥控面板用：`FM-1` → `ESP32-S3 (USB Host)` → `WiFi / OSC :10024` → `Behringer XR18`。

目标是让 FM-1 上的旋钮/按键/屏幕直接调 XR18 的推子、增益、EQ、门限、压缩、发送和 7 个开关，
完全不需要电脑和 X-Air Edit。

## 为什么是 ESP32-S3

| 芯片 | 能做 USB Host | 备注 |
|---|---|---|
| ESP32-S3 / S2 / P4 | 是 | 本次选用 S3 |
| ESP32-C3 / C6 / H2 | **否** | 只有 USB Serial/JTAG，做不了 Host，买板前务必确认 |

FM-1 是 USB **设备**，XR18 的 5DIN 也只会收 MIDI，所以链路上必须有一个 Host。

## 接线

```
FM-1 ──USB-C──> ESP32-S3 "USB" 口 (原生 OTG, GP19/GP20)   ← Host，需要 5V VBUS 输出
PC   ──USB────> ESP32-S3 "UART" 口 (CP2102)               ← 115200 控制台 / 刷机
```

- S3 的 USB-Serial/JTAG 和 USB-OTG 共用 GP19/GP20，不能同时用，所以控制台走 UART 口，
  `platformio.ini` 里设了 `ARDUINO_USB_CDC_ON_BOOT=0`。
- 很多 S3 开发板的 OTG 口 VBUS 需要短接 `USB-OTG` 焊盘才有 5V。插上 FM-1 后量 VBUS-GND
  应该 ≈5V，否则 FM-1 根本不上电。

## 和 X-Touch + 5DIN 那套能同时用吗

能，而且可以互相看到对方的结果：

- XR18 的 DIN MIDI（含 X-OSC SysEx）、网口 OSC、USB MIDI 是**三条独立入口**，各走各的解析，
  最终都落到同一份参数状态上。同一时刻写同一个参数时"后到者生效"——这是撤销栈行为，不是冲突。
- 网络 OSC 客户端只要发过 `/xremote`，就会收到参数变化推送；5DIN 那边改的值同样会推过来。
  所以两套面板会互相同步，不会各说各话。
- 唯一要留意的是 XR18 的 OSC 客户端数量有限（X-Air Edit + 几台手机就够用，别无限加），
  以及 DIN 那侧必须保持 `Setup → Audio/MIDI` 里 DIN Rx / DIN Tx / DIN X-OSC 勾选，网络这侧不受影响。

## 参数映射（与 X-Touch 那套完全一致）

轨道：`CH01..CH16`、`AUX`(`/rtn/aux`)、`FX SEND 1..4`(`/fxsend/1..4`)、
`AUX OUT 1..6`(`/bus/1..6`，调音台 Main LR 下方的辅助输出轨道)，共 27 个。

| 层 | 槽位 | 参数 | 地址 |
|---|---|---|---|
| A QUICK | 1 | FADER | `/ch/NN/mix/fader` |
| | 2 | GAIN | `/headamp/NN/gain`（步进 0.04） |
| | 3 | EQ HI | `/ch/NN/eq/4/g` |
| | 4 | EQ MID | `/ch/NN/eq/2/g` |
| | 5 | MID FREQ | `/ch/NN/eq/2/f` |
| | 6 | EQ LOW | `/ch/NN/eq/1/g` |
| | 7 | PAN | `/ch/NN/mix/pan` |
| B TRACK | 1 | GATE THR | `/ch/NN/gate/thr` |
| | 2 | COMP THR | `/ch/NN/dyn/thr` |
| | 3–6 | FX SEND 1–4 | `/ch/NN/mix/07..10/level` |
| | 7 | AUX SEND 1+2 | `/ch/NN/mix/01/level` **并** `/ch/NN/mix/02/level` |
| 按钮 | 1–7 | MUTE / SOLO / POLARITY / GATE / EQ / COMP / 48V | `/mix/on`、`/-stat/solosw/NN`、`/preamp/invert`、`/gate/on`、`/eq/on`、`/dyn/on`、`/headamp/NN/phantom` |

三条不能"顺手清理"的坑：FX1–4 在 X-Air 里是 mixbus 7–10；AUX/BUS 发送 1–6 是 mixbus 1–6；
solo 只能写 `/-stat/solosw/NN`，`/ch/NN/mix/solo` 无效。

FM-1 只有 4 个旋钮，所以 7 个参数分两个子页（0 = 槽 1–4，1 = 槽 5–7），旋钮按下对应两个子页
各自的 4 个开关（子页 0 = MUTE/SOLO/POLARITY/GATE，子页 1 = EQ/COMP/48V）。

### AUX 输出两两联动

选 `AUX OUT 1..6` 轨道时，相邻两条辅助输出成对联动：

| 选中的轨道 | 旋钮 1（PAIR FADER） | 旋钮 7（PAIR PAN） | 按钮 1（PAIR MUTE） |
|---|---|---|---|
| AUX OUT 1 / 2 | `/bus/1/mix/fader` + `/bus/2/mix/fader` | `/bus/1/mix/pan` + `/bus/2/mix/pan` | `/bus/1/mix/on` + `/bus/2/mix/on` |
| AUX OUT 3 / 4 | `/bus/3/mix/fader` + `/bus/4/mix/fader` | 同上成对 | 同上成对 |
| AUX OUT 5 / 6 | `/bus/5/mix/fader` + `/bus/6/mix/fader` | 同上成对 | 同上成对 |

AUX OUT 轨道没有输入增益、门限/压缩和 48V，这些槽位留空，不会往调音台发无效地址。

## 控制台命令（UART 115200）

| 命令 | 作用 |
|---|---|
| `ch 5` / `ch aux` / `ch fx2` / `ch auxo3` | 选轨道（最后一项是 AUX OUT 3+4） |
| `layer a` / `layer b` | 切层 |
| `sub 0` / `sub 1` | 切旋钮子页 |
| `m` | 打开原始 MIDI 监视（用来摸清 FM-1 到底发什么） |
| `set /ch/01/mix/fader 0.8` | 直接写一条参数，验证链路 |
| `q /ch/01/mix/fader` | 查一条参数 |
| `sync` | 重新查询当前轨道全部地址 |
| `st` | 状态：WiFi、收包数、电平、缓存值 |

## 不接板子的回归测试

OSC 编解码、参数地址表、MIDI 映射都能在 PC 上测（用 Zig 当临时 C++ 编译器，不需要 ESP32 工具链）：

```bash
cd D:/GIT/xr18_fm1_bridge
zig c++ -std=c++17 -Isrc -Iinclude tests/host_smoke.cpp src/osc_wire.cpp src/xair_model.cpp src/fm1_map.cpp -o host_smoke.exe
./host_smoke.exe
```

## 构建 / 烧录

```bash
py -3 -m platformio run -d D:/GIT/xr18_fm1_bridge
py -3 -m platformio run -d D:/GIT/xr18_fm1_bridge -t upload
py -3 -m platformio device monitor -d D:/GIT/xr18_fm1_bridge -b 115200
```

WiFi / XR18 IP 不要写进 `include/xr18_config.h`：复制一份 `include/xr18_config_local.h`
（已在 `.gitignore` 里）覆盖 `XR18_WIFI_SSID` / `XR18_WIFI_PASS` / `XR18_HOST` 即可。

## 目录

```
src/osc_wire.*    OSC 1.0 编解码（只支持 i/f/s/b）
src/xair_link.*   UDP 客户端：/xremote 保活、/meters/1 订阅与解码、参数缓存
src/xair_model.*  轨道表与参数地址生成（和 5DIN 那套共用同一份语义）
src/fm1_map.*     MIDI → 动作映射表（等实测 FM-1 的 CC/note 后填这里）
src/fm1_midi.*    USB Host MIDI 收（设备端 SysEx 也走这里）
src/main.cpp      状态机、控制台命令行、显示帧
```

## FM-1 侧的面板契约

FM-1 用自家固件（`D:/GIT/fm1_open`）时，USB-MIDI 发什么由我们自己定义，所以 `src/fm1_map.cpp`
里那张表就是**两边要共同实现的契约**，不是对原厂固件的猜测：

| 事件 | 用途 |
|---|---|
| Note 48 / 49，ch1 | 上一个 / 下一个轨道 |
| Note 50 / 51 | 切层 / 切旋钮子页 |
| Note 52–58 | MUTE / SOLO / POLARITY / GATE / EQ / COMP / 48V |
| Note 59 | 重新查询当前轨道 |
| Note 32–35（旋钮按下） | 当前子页的 4 个开关 |
| CC 20–23（相对，64 居中） | K1–K4 旋钮 |
| CC 7，ch16（绝对 0–127） | 主音量电位器 → XR18 `Main LR` 推子 |

主音量那一行已在 `D:/GIT/fm1_open` 里实现：`groove_master_update()` 读到电位器变化后调用
`groove_midi_master()`，发 `0xBF 07 <0..127>`（ch16 是 groove 固件未占用的通道），USB/BLE
输出端口都走。固件已用 JieLi 2.5.3 工具链编译通过。

如果暂时跑原厂固件，先开 `m` 监视模式把真实 CC/note 读出来，再改这张表即可——映射和
OSC 逻辑不用动。

## 现状

- [x] OSC 编解码、XR18 客户端、参数模型、控制台、映射表
- [x] `fm1_midi.cpp`：USB Host MIDI 收（`ESP32_Host_MIDI` 库），设备端 SysEx 也走这里
- [x] 主机侧回归测试：49 项全部通过；6 个固件源文件用 API 桩做了完整语法/类型检查
- [ ] **真机编译/烧录未做**：本机 PlatformIO 下载 `toolchain-riscv32-esp`（约 685 MB 压缩包、
      2.5 GB 解压）时反复从 0% 重来，`dl.registry.platformio.org` 不允许手动断点续传。
      在自己的电脑上跑一遍 `pio run` 即可确认 ESP32 端 API 匹配。
- [x] FM-1 固件侧主音量 CC7 已实现并编译通过（`fm1_open`）
- [ ] FM-1 固件侧其余按键/编码器按上表发送（`fm1_open` 里加 XR18 页面）
- [ ] FM-1 端显示固件（`XR18_DISPLAY_SYSEX`，帧格式见 `main.cpp`）
- [ ] 硬件：ESP32-S3 双 Type-C 开发板 + 3D 打印外壳
