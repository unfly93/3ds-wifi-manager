# 3DS Wi-Fi Manager (`3ds-wifi-manager`)

全功能、免重启的 Nintendo 3DS Wi-Fi 管理自制软件（支持 `.3dsx` 与 `.cia`），彻底替代 3DS 系统网络设置：

1. **三槽位全景可视化与自由热覆写（默认槽位 3）**：
   - 上屏实时并排显示主机 NAND 中的全部 **3 个 Wi-Fi 槽位（`0x00080000` / `0x00080001` / `0x00080002`）** 当前 SSID、加密方式、DHCP/静态 IP、DNS 与代理状态。
   - 启动默认锁定 **槽位 3**，`上/下` 选配置 → `A` 一步免确认热覆写并立即重连；按 `左/右`、`L/R` 或直接点击下屏槽位按钮可随时切到 **槽位 1 / 2 / 3**，覆写非空槽位 1/2 时自动弹出二次确认防误触。
2. **原生 UTF-8 中文 SSID 与内置 PBKDF2**：
   - 直接向配置块写入原始 **UTF-8 字节**，内置标准 **PBKDF2-HMAC-SHA1（4096 次迭代，原始 UTF-8 SSID 为 salt）** 计算 32 字节 WPA/WPA2 PMK（同时支持 64 位十六进制原始 PSK）。
   - 内嵌 12px 全中英文 UTF-8 点阵字库（`romfs:/font12.bin`），上下屏原生清晰显示中文界面与中文 Wi-Fi 名称，并完整兼容 `multilingual-keyboard-3ds` 软件键盘中文输入。
3. **内置快捷 DNS 切换器（不改动 Wi-Fi 密码与 SSID）**：
   - 按 `Y` 打开 **快捷 DNS 切换**，内置 Auto / Cloudflare / Google / 阿里 / 腾讯 DNSPod / Quad9 预设并支持自定义（`sdmc:/3ds/wifi-manager/dns_presets.json`）。
   - 支持一键就地修改 **单个指定槽位** 或 **全部已配置槽位（1+2+3）** 的 DNS，完好保留原 SSID、密码、DHCP、静态 IP、代理与 MTU。
4. **全参数 Wi-Fi 详细编辑器（彻底不用进系统设置）**：
   - 三页签触控编辑器完整覆盖 3DS Wi-Fi 所有配置项：
     - **1. 基础**：备注名称、中文 UTF-8 SSID、8 种加密方式（OPEN / WEP64 / WEP128 / WEP152 / WPA-TKIP / WPA2-TKIP / WPA-AES / WPA2-AES）、明文/64-hex 密码（`SELECT` 一键显隐）。
     - **2. IP/DNS**：DHCP / 静态 IP / 子网掩码 / 默认网关、自动 / 手动 DNS、一键套用 DNS 预设。
     - **3. 代理/MTU**：代理开关、服务器地址、端口（1~65535）、基础身份验证（用户名/密码）、MTU（576~1500，支持常用档位快速切换与自定义）。
5. **双缓冲防闪屏与三槽位自动备份**：
   - 上下屏全程双缓冲成对重绘（`dirty = 2` 双帧同步 + `swkbd` 返回后自动恢复双缓冲），零闪屏。
   - 首次运行自动为 3 个原始槽位生成 `slot1_backup.bin` / `slot2_backup.bin` / `slot3_backup.bin`，随时可一键恢复或清空。

---

## 目录结构

```text
3ds-wifi-manager/
├── Makefile                # 构建 .3dsx 与 .cia（自动打包 romfs 与 makerom / bannertool）
├── app.rsf                 # CIA 打包配置（声明 cfg:i / cfg:s / ac:u / ac:i / ptm:u / mcu::HWC / RomFs）
├── LICENSE                 # MIT License
├── icon.png / banner.png   # 48×48 应用图标与 256×128 HOME 菜单横幅
├── romfs/
│   └── font12.bin          # 12px 全中英文 UTF-8 点阵字库
└── source/
    ├── main.c              # 主入口、三槽位生命周期、防误触逻辑与主循环
    ├── font12.h / .c       # 帧缓冲图形绘制原语、12px UTF-8 字体渲染、顶栏时钟电量
    ├── wifi_cfg.h / .c     # 三槽位 0xC00 结构体映射、cfg:i/cfg:s IPC、就地 DNS 修改、CRC-16 与 AC 重连
    ├── pbkdf2.h / .c       # 内置 FIPS 180-4 SHA-1 / RFC 2104 HMAC-SHA1 / RFC 2898 PBKDF2-HMAC-SHA1
    ├── profiles.h / .c     # SD 卡无限配置库与 DNS 预设库 JSON 持久化及校验
    ├── cJSON.h / .c        # 内置单文件轻量 JSON 解析与 UTF-8 原样序列化库
    └── ui.h / .c           # 3DSDrop 风格双屏卡片 UI、触控交互、快捷 DNS 中心与三页签编辑器
```

---

## 按键与触控说明

| 操作 | 功能 |
| :--- | :--- |
| `Up / Down` 或触屏点行 | 选择 SD 卡配置库中的 Wi-Fi 配置（首次运行自动复制主机内置三槽位） |
| `Left / Right` 或 `L / R` | 切换上屏高亮的目标 NAND 槽位（槽位 1 / 2 / **3 默认**） |
| `A` | 写入目标槽位并免重启重连（槽位 3 免确认；非空槽位 1/2 弹窗确认） |
| `X` | 打开三页签编辑器详细编辑当前选中的配置（密码全程明文直显） |
| `Y` 或点击 `[快捷 DNS / 槽位管理]` | 打开双页签中心：快捷修改 DNS / **直接编辑主机自带槽位并写回 NAND** / 测连 / 导入 / 备份 / 恢复 / 清空 |
| `SELECT` | 删除当前选中的配置或 DNS 预设（弹出是否删除确认框） |
| 点击 `[+ 新建 Wi-Fi 配置]` | 打开三页签编辑器新建配置（支持中文 UTF-8 `swkbd`） |
| `B` | 返回 / 取消（连接中按 B 取消连接） |
| `START` | 主界面安全退出；编辑器内保存并返回 |

---

## SD 卡文件路径

- `sdmc:/3ds/wifi-manager/profiles.json`：无限 Wi-Fi 配置库（UTF-8 JSON，含代理与 MTU 字段）
- `sdmc:/3ds/wifi-manager/dns_presets.json`：快捷 DNS 预设库
- `sdmc:/3ds/wifi-manager/slot1_backup.bin` ~ `slot3_backup.bin`：原始 NAND 三槽位 3072 字节安全备份

---

## 编译指南

```bash
make        # 编译 output/3ds-wifi-manager.3dsx 与 output/3ds-wifi-manager.cia（需 makerom）
make 3dsx   # 仅编译 .3dsx
make clean  # 清理构建目录
```

---

## 开源协议与致谢

- 本项目以 **MIT License** 开源（详见 [LICENSE](LICENSE)），所有核心 C 源码均为独立原创实现。
- 技术规范参考：[3dbrew Config Savegame / CFG & AC Services](https://www.3dbrew.org/wiki/Config_Savegame)。
- 交互与功能设计灵感致谢：3DS 社区开源项目 [LiquidFenrir/WifiManager](https://github.com/LiquidFenrir/WifiManager)（MIT，多槽位管理与密码显隐交互思路）、[quatric/3DS-DNS-Switcher](https://github.com/quatric/3DS-DNS-Switcher)（快捷按槽位切换 DNS 思路）以及 `3DSDrop` 双缓冲防闪屏卡片界面风格。
