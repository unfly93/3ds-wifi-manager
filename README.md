# 3DS Wi-Fi Manager (`3ds-wifi-manager`)

轻量级 Nintendo 3DS 自制软件（支持 `.3dsx` 与 `.cia`），旨在解决 3DS 系统设置的两个核心痛点：

1. **突破 3 个 Wi-Fi 槽位上限**：在 SD 卡上维护无限数量的 Wi-Fi 配置库（`sdmc:/3ds/wifi-manager/profiles.json`），选中任意配置即可热写入系统 **Wi-Fi 槽位 3（Config Savegame Block ID `0x00080002`）** 并通过 `ac:u` 立即重连，无需进入系统设置、无需重启。
2. **绕过纯 ASCII 限制，原生支持中文 SSID**：直接向 `0x00080002` 写入原始 **UTF-8 字节**，并内置标准 **PBKDF2-HMAC-SHA1（4096 次迭代）** 以原始 UTF-8 SSID 字节作为 salt 计算 32 字节 WPA/WPA2 PMK，配合 `multilingual-keyboard-3ds` 可直接在机内输入中文 Wi-Fi 名称。

---

## 目录结构

```text
3ds-wifi-manager/
├── Makefile                # 构建 .3dsx 与 .cia（自动打包 romfs 与 makerom / bannertool）
├── app.rsf                 # CIA 打包配置（声明 cfg:i / cfg:s / ac:u / ac:i / ptm:u / mcu::HWC / RomFs）
├── romfs/
│   └── font12.bin          # 12px 全中英文 UTF-8 点阵字库（原生渲染中文界面与中文 SSID）
├── README.md               # 使用与技术说明
└── source/
    ├── main.c              # 入口、服务初始化、双缓冲防闪屏主循环、触摸与按键分发
    ├── font12.h / .c       # 帧缓冲图形绘制原语、12px UTF-8 字体渲染、顶栏时钟电量
    ├── wifi_cfg.h / .c     # 0x00080002 结构体映射、cfg:i/cfg:s IPC、CRC-16、备份恢复与 AC 热重连
    ├── pbkdf2.h / .c       # 内置 FIPS 180-4 SHA-1 / RFC 2104 HMAC-SHA1 / RFC 2898 PBKDF2-HMAC-SHA1
    ├── profiles.h / .c     # SD 卡 JSON 配置库读写、校验与 IPv4/加密类型映射
    ├── cJSON.h / .c        # 内置单文件轻量 JSON 解析与 UTF-8 原样序列化库
    └── ui.h / .c           # 3DSDrop 风格深色卡片双屏 UI、触摸按钮与 swkbd UTF-8 配置编辑器
```

---

## 编译指南

### 前置依赖
- `devkitPro` / `devkitARM` + `libctru`
- `3dsxtool`、`smdhtool`（随 devkitPro 安装）
- 可选：`makerom`（用于打包 `.cia`）、`bannertool`（如需自定义 banner）

### 编译命令

```bash
# 同时构建 output/3ds-wifi-manager.3dsx 和 output/3ds-wifi-manager.cia（若已安装 makerom）
make

# 仅构建 .3dsx
make 3dsx

# 清理构建产物
make clean
```

> **提示**：由于需要访问 `cfg:i` 或 `cfg:s` 系统配置服务来写入 NAND 槽位 3，推荐安装 `.cia` 版本以获得 `app.rsf` 声明的完整服务权限；在 Luma3DS 环境下运行 `.3dsx` 时若 HBL 允许访问 `cfg:s`/`cfg:i` 同样可直接工作。

---

## SD 卡配置文件格式

首次运行若不存在 `sdmc:/3ds/wifi-manager/profiles.json`，程序会自动生成示例文件（UTF-8 编码）：

```json
{
  "version": 1,
  "profiles": [
    {
      "name": "客厅主路由",
      "ssid": "客厅WiFi",
      "security": "WPA2_PSK_AES",
      "password": "your_password",
      "dhcp": true,
      "auto_dns": true
    },
    {
      "name": "静态 IP 测试",
      "ssid": "LabHotspot",
      "security": "WPA2_PSK_AES",
      "password": "labpassword",
      "dhcp": false,
      "auto_dns": false,
      "ip": "192.168.1.50",
      "subnet": "255.255.255.0",
      "gateway": "192.168.1.1",
      "dns1": "1.1.1.1",
      "dns2": "8.8.8.8"
    }
  ]
}
```

### 字段说明
- `name`：显示备注名（UTF-8，最长 64 字节）
- `ssid`：Wi-Fi 名称（原始 UTF-8 字符串，**严格校验 1~32 字节**，中文约 3 字节/字）
- `security`：加密方式，支持：
  - `OPEN`
  - `WEP`（自动按长度识别 WEP-64/128/152，也可显式写 `WEP64` / `WEP128` / `WEP152`）
  - `WPA_PSK_TKIP`
  - `WPA2_PSK_TKIP`
  - `WPA_PSK_AES`
  - `WPA2_PSK_AES`
- `password`：明文密码（最长 64 字节；若为 64 位十六进制字符串则按 IEEE 802.11i 规范直接作为原始 32 字节 PSK 解析）
- `dhcp` / `auto_dns` / `ip` / `subnet` / `gateway` / `dns1` / `dns2` / `mtu`：可选网络参数（默认 DHCP + 自动 DNS，MTU 默认 1400）

---

## 按键说明

| 按键 | 功能 |
| :--- | :--- |
| `Up / Down` | 切换选中的 Wi-Fi 配置 |
| `A` | 自动备份（若尚未备份）→ 写入槽位 3（`0x00080002`）→ 刷入 NAND → 调用 `ac:u` 立即重连测试 |
| `X` | 新建 Wi-Fi 配置（调用 `swkbd`，完整保留 UTF-8 字节，兼容中文输入法补丁） |
| `B` | 编辑当前选中的配置（名称、SSID、加密方式、密码、DHCP/静态 IP/DNS） |
| `Y` | 从当前 NAND 槽位 3 读取并导入到 SD 卡配置列表 |
| `SELECT` | 删除当前选中的配置（带二次确认） |
| `L` | 手动备份当前 NAND 槽位 3 到 `sdmc:/3ds/wifi-manager/slot3_backup.bin` |
| `R` | 一键恢复 `slot3_backup.bin` 到 NAND 槽位 3（带二次确认） |
| `START` | 安全释放服务并退出 |

---

## 底层结构与安全机制（3dbrew `0x00080002`）

- **模板保留策略**：写入前先读取当前 NAND 槽位 3 完整的 `0xC00`（3072 字节）块作为模板，仅覆写网络配置、IP/DNS、会话缓存（清除旧 AP MAC 与信道以防错误绑定）与 CRC-16，完整保留未知保留区与尾部数据。
- **自动备份保护**：首次启动或写入前若 `sdmc:/3ds/wifi-manager/slot3_backup.bin` 不存在，自动转储原始 3072 字节，随时可按 `R` 恢复。
- **关键偏移参考**（完整定义与 `_Static_assert` 校验见 [`source/wifi_cfg.h`](source/wifi_cfg.h)）：
  - `0x0002`（2B）：CRC-16 校验和，覆盖紧随其后的 `0x0410` 字节（`0x0004..0x0413`）
  - `0x0004`（0x88B）：主网络结构体（启用标志 `+0x00/+0x01`、32B 原始 UTF-8 SSID `+0x04`、长度 `+0x24`、加密枚举 `+0x25`、64B 明文密码 `+0x28`、32B PBKDF2 PMK `+0x68`）
  - `0x00AC`（0x88B）：副网络结构体（WPS 区域，写入普通配置时清零禁用以确保 `ac` 使用主配置）
  - `0x0340`：DHCP/Auto-DNS 标志、静态 IP / 网关 / 子网掩码 / DNS1 / DNS2
  - `0x0358..0x0367`：最近连接缓存（写入新配置时清零以触发干净扫描）
  - `0x0412`：MTU（默认 1400）
- **持久化**：调用 `SetConfigInfoBlk4`（`cfg:i` `0x08020082` / `cfg:s` `0x04020082`）后立即调用 `UpdateConfigNANDSavegame`（`0x08030000` / `0x04030000`）确保刷入 NAND。
