# ESP32-C5 串口工具（Windows）

`tools/serial_console.py` 是 Linux 专用（依赖 `termios`/`fcntl`）。本目录是它的
Windows 移植版，只依赖 **pyserial + 标准库**，用于 Seeed XIAO ESP32-C5 的
USB-Serial-JTAG CDC 控制台（COM4，115200 8N1）。

| 文件 | 用途 |
| --- | --- |
| `serial_console_win.py` | 交互式控制台（也可 `--send` 一次性发送） |
| `serial_probe.py` | 非交互自动化探测，打印带时间戳的 `[TX]`/`[RX]` 时间线 |
| `test_tool_selftest.py` | 纯 mock 单元测试，不碰真实串口 |
| `README-windows.md` | 本文档 |

## 环境

- Windows 11，Python 3.10+（本机 3.14）
- `python -m pip install pyserial`（本机 3.5）
- 固件 CLI 协议：纯文本行，命令以 `\n` 结尾；没有提示符；启动会打印
  `main: serial up`、`main: ble init done`、`main: wifi up`（见 `main/main.c`）。

## 最重要：DTR/RTS 必须保持 LOW

XIAO ESP32-C5 的 USB-Serial-JTAG 控制器对 CDC modem 控制线很敏感。
**pyserial 打开串口时默认 DTR=True**，可能把芯片拉进下载模式，之后只能靠
物理 EN 引脚恢复。

因此两个脚本都会在 `Serial(...)` 返回后的第一条语句立即执行：

```python
ser.dtr = False
ser.rts = False
```

并且**从不**用 DTR/RTS 做复位。正常退出时也是先 `dtr=False`，再关闭串口。

注意：

- 不要加 `--no-dtr-low`（除非你明确知道自己在做什么）。
- 不要用 `esptool.py --port COM4`、自动复位烧录器、会翻转 DTR/RTS 的串口监视器
  去碰这个端口。本仓库按 `README.md` 走 JTAG 烧录。
- 运行前关闭 VS Code / idf.py 的串口监视器、其他串口助手等占用 COM4 的程序。

## 交互控制台

```powershell
python esp32-c5\tools\serial_console_win.py --port COM4
```

- 打开后立即把 DTR/RTS 拉低；8N1、无流控、0.05 s 轮询超时。
- 后台线程把设备原始字节写到 stdout 并 flush；你在终端输入一行，回车后脚本补
  `\n` 发给设备（管道输入同样可用）。
- `Ctrl-C` 或 stdin EOF 优雅退出（退出前 `dtr=False` 再关闭）。
- 默认端口 `COM4`，默认 115200。`--baud` 可改。

一次性发送（不进交互模式）：

```powershell
python esp32-c5\tools\serial_console_win.py --port COM4 --send "help;status" --send-wait 2
```

`--send` 按 `;` 拆分命令，逐条发送；`--send-wait` 是发完后继续读多少秒
（`scan` 这类慢命令请调大）。发送的 `[TX]` 提示走 stderr，设备输出保持原始
stdout，便于重定向。

## 自动化探测

```powershell
python esp32-c5\tools\serial_probe.py --port COM4 --cmd "help" --cmd "status" --wait 2
```

行为：

1. 打开串口（同样立即 DTR/RTS 拉低）；
2. 先排空 `--drain`（默认 0.5 s）的旧数据；
3. 按顺序发送每个 `--cmd`，每条之后收集 `--wait`（默认 1.5 s）的输出；
4. 打印时间线，例如：

```
=== serial_probe: COM4 @ 115200 8N1 | DTR/RTS LOW | 2 cmd(s) ===
[drain] 0.50s, 0 byte(s) discarded
[   +0.001s] [TX] help
[   +0.021s] [RX] commands:
[   +0.021s] [RX]   scan                            dual-band wifi scan
[   +1.502s] [TX] status
[   +1.521s] [RX] status: idle  mode=broadcast
=== summary: sent=2/2 cmds, rx=214 bytes, elapsed=3.02s, result=OK ===
```

其他参数：

- `--timeout SEC`：**总预算**（默认 60）。必须覆盖
  `--drain + 命令数 × --wait`，否则可能在发出后面几条命令之前以退出码 4 中止。
- `--drain SEC`：首轮排空时间，默认 0.5。
- `--hexdump`：RX 改为 hex dump，便于排查线路/编码问题。
- `--dtr-low / --no-dtr-low`：默认 low，保持默认。

退出码：

| 码 | 含义 |
| --- | --- |
| 0 | 成功打开且收到任意设备输出（含排空阶段的数据） |
| 1 | 打不开端口（被占用 / 名字错） |
| 2 | 串口写失败 |
| 3 | 打开了但没收到任何设备输出 |
| 4 | `--timeout` 预算不够或已超时 |
| 5 | 其他串口读写错误 |
| 130 | Ctrl-C 中断 |

## 单元测试（不碰真实串口）

```powershell
python esp32-c5\tools\test_tool_selftest.py
```

用 `unittest.mock` 替换 `pyserial.Serial`，覆盖：开关串口时的 DTR/RTS/8N1/无流控、
stdin 行补 `\n` 写出、读线程把字节写 stdout、`--send` 端到端、probe 顺序发送/
收集/无输出/超时/写失败/hexdump。预期最后输出：

```
Ran 16 tests in 0.1xxs

OK
```

（测试进度输出在 stderr，因此终端里可能显示为 stderr 流。）

## 典型命令序列（交互或 probe）

协议来自 `main/cli.c`：

```
help
status                     # status: idle  mode=broadcast
scan                       # scan: start (dual-band) → scan: N APs
ls                         # AP 列表（表头：idx  ch  band   rssi  bssid ...）
sel 0                      # 把 0 号 AP 加入攻击选择（sel 是切换，sel ls 查看）
mode mixed                 # mode: mixed
start 5                    # attack: start mode=mixed duration=5s  aps=1
status                     # status: running  ...
stop                       # attack: stop requested / attack: not running
```

注意：`start` 使用的是 `sel` 列表；只执行 `scan` 而没有 `sel <idx>` 时，
`start 5` 会打印 `attack: no APs selected`。`t24/t5/sta` 是单目标槽位，
不会自动加入 `sel` 列表。`start 5` 到 5 秒会自动停止，之后 `stop` 报
`attack: not running` 属于正常现象。

> 仅限你拥有或已获得书面授权的网络。`start`/`nuke` 会发送 deauth 帧。

## 烧录后验证（可直接照抄）

前提：串口不被占用；不按 BOOT/RESET；不用 esptool。下面的命令都只会以
DTR/RTS LOW 打开端口，不会复位芯片。

1. **连通性 + CLI 存活**：

   ```powershell
   python esp32-c5\tools\serial_probe.py --port COM4 --cmd "help" --wait 2
   ```

   预期关键字：`[TX] help`、`[RX] commands:`、`[RX]   scan`、`status`；
   末尾 `result=OK`。

2. **状态 / 选择列表**：

   ```powershell
   python esp32-c5\tools\serial_probe.py --port COM4 --cmd "status" --cmd "sel ls" --wait 2
   ```

   预期关键字：`status: idle  mode=broadcast`、`sel: (empty)`（若之前选过则可能
   是 `sel: 0`）。

3. **扫描 + 列 AP**（scan 较慢，给 10 秒）：

   ```powershell
   python esp32-c5\tools\serial_probe.py --port COM4 --cmd "scan" --wait 10
   python esp32-c5\tools\serial_probe.py --port COM4 --cmd "ls" --wait 2
   ```

   预期关键字：`scan: start (dual-band)`、`scan: N APs`（或
   `scan: no APs found`）；`ls` 输出表头
   `idx  ch  band   rssi  bssid              ssid`，或
   ``(no APs — run `scan` first)``。

4. **目标选择 + 模式 + 5 秒攻击**（需授权网络）：

   ```powershell
   python esp32-c5\tools\serial_probe.py --port COM4 --cmd "sel 0" --wait 1
   python esp32-c5\tools\serial_probe.py --port COM4 --cmd "mode mixed" --wait 1
   python esp32-c5\tools\serial_probe.py --port COM4 --cmd "start 5" --wait 8
   ```

   预期关键字：`sel: 0 on`（或 `sel: 0 off`，取决于原状态）、`mode: mixed`、
   `attack: start mode=mixed duration=5s  aps=1`，随后
   `attack: stopped after 5s  total=...  avg_pps=...`。
   若显示 `attack: no APs selected`，先 `scan` 再 `sel 0`。

5. **停止 / 复查**：

   ```powershell
   python esp32-c5\tools\serial_probe.py --port COM4 --cmd "stop" --cmd "status" --wait 2
   ```

   预期：`attack: not running`（已自动停）或 `attack: stop requested`；
   最后 `status: idle  mode=mixed`。

6. **异常排查**：

   - `cannot open COM4: ... PermissionError` → 其他程序占用，先关掉（不要抢开）。
   - 退出码 3（没有输出）→ 确认固件在跑、端口是 CDC 的 COM4、波特率 115200、
     芯片没有停在下载模式；可用 `--hexdump` 看是否收到字节。
   - 设备一直没输出且端口正常 → 换一条 `dev scan 13` / `--wait 15` 试试，或
     检查是否误用了会翻转 DTR/RTS 的串口工具。
