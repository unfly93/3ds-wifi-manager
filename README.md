# 3DS Wi-Fi Manager (`3ds-wifi-manager`)

全功能、免重启的 Nintendo 3DS 系统级 Wi-Fi 管理自制软件（支持 **`.3dsx`**、**`.cia`** 与 **[`Pocklet`](https://github.com/unfly93/Pocklet) System Applet `.pocklet`**），彻底替代 3DS 原厂网络设置。

## v4.0 核心特性

1. **GPU 硬件加速渲染与双主题皮肤（`citro2d` + `citro3d`）**
   - 彻底移除旧版 CPU 点阵软绘（`font12`）与 1.3 MB `font12.bin`，全面迁入 `citro2d` 硬件抗锯齿字体与 60fps 同步渲染，零闪屏。
   - 内置 **深海暗色（Dark）** 与 **任天堂浅色（Nintendo Light）** 两套完整主题，支持下屏顶栏胶囊或设置页一键切换并持久化。
2. **多语言与智能字库引擎（[`ctr-i18n`](https://github.com/unfly93/ctr-i18n) Layer 3）**
   - 内置 **4 种语言**：`English (en)`、`简体中文 (zh-CN)`、`繁體中文 (zh-TW)`、`日本語 (ja)`，首次启动自动匹配主机语言，并支持 `sdmc:/3ds/wifi-manager/lang/*.json` 社区包热覆盖。
   - 接入 `ctr-i18n` Layer 3 三级字库回退链：**主机原生共享字库 → `sdmc:/3ds/wifi-manager/fonts/ui.bcfnt` → `romfs:/fonts/ui.bcfnt`（单贴图页 519 KB 增强子集）**，支持运行时安全热重载字库。
3. **紧凑统一列表、无损 WPS 搬运与直连 `ac:i` 实时刷新**
   - 前 3 项实时映射 NAND 槽位 1~3（`0x00080000`–`0x00080002`），第 4 项起自动存入 SD 卡 `profiles.json`（v4 格式，向后兼容 v3），无数量上限。
   - **WPS 槽位无损搬运**：自动提取并持久化 32 字节原始 WPA/WPA2 `pmk_hex`，无明文密码的 WPS 配置也可自由移入 SD 备选库、调整排序再无损写回 NAND。
   - 优先通过 `ac:i` 实时刷新系统内存缓存并校验原始 UTF-8 SSID 字节完整性（必要时自动回退 `cfg:i` 原始 `0xC00` 块写入），修改后 **Luma3DS Rosalina 与系统重连立即生效，无需重启**。
4. **真·网络诊断、快捷代理与防呆排错**
   - **当前已连高亮 & 断开切换**：列表行绿点 + 详情卡 `已连 / LIVE` 徽章实时标出当前连接的 Wi-Fi；对已连槽位按 `Y` 可优雅断开，未连槽位按 `Y` 直连；保存内置槽位后自动提示是否立即重连。
   - **外网 / 代理连通性探针**：连上热点后自动探测 `conntest.nintendowifi.net:80`（或已启用的代理端口），顶栏直接显示 RTT 延迟（ms），并能识别 DNS 失败、超时、拒连与 Captive Portal（网页认证）。
   - **3DS 错误码人话提示 & 5GHz 提醒**：自动翻译常见 `003-xxxx` 与 `ac`/`nwm` 错误码给出排错建议；对疑似 5GHz SSID 显示 `5G?` 提醒（3DS 仅支持 2.4GHz）。
   - **双页签 `[DNS/代理]` 工具页**：合并快捷 DNS 与快捷代理预设（`proxy_presets.json`），支持一键就地应用到单个槽位或全部有效槽位，保留 SSID/密码/IP 不变。
5. **双向 Wi-Fi 二维码 & 按需局域网批量 Web 配网**
   - **摄像头扫码导入（`cam:u` + `quirc`）**：下屏 `[扫码导入]` 直接扫手机热点或路由器分享的标准 `WIFI:T:...;S:...;P:...;;` 二维码，原生提取 UTF-8 中文 SSID 与密码（支持 `X` 切前后摄、兼容安卓镜像码），彻底告别 3DS 手打长密码。
   - **上屏二维码分享**：点击列表顶栏 `[QR]` 胶囊即可将选中 Wi-Fi 渲染成高对比二维码，手机一扫即连，两台 3DS 之间亦可面对面扫码互传。
   - **按需临时局域网批量 Web 配网**：收纳于 **设置页 → `局域网 Web 配网`**（默认关闭、零后台驻留）。打开后上屏生成可扫码直达的 URL 二维码，手机/PC 浏览器可实时增删 Wi-Fi / DNS / 代理并批量导入导出 JSON，退出即关闭端口。
6. **独立设置页 & `Pocklet` System Applet 双形态**
   - 独立设置页集中管理：**界面语言**、**主题配色**、**连接后测外网开关**、**字库命中源诊断与重载**、**局域网 Web 配网**、以及 **NAND 槽位 1~3 原始备份对比查看 / 一键恢复 / 更新备份**。
   - 支持通过 `make pocklet` 构建 `.pocklet` 安装包，在 `Pocklet` 生态下实现游戏挂起期间直接切热点、换 DNS/代理或扫码配网。

---

## 目录结构

```text
3ds-wifi-manager/
├── Makefile                # 构建 .3dsx / .cia / .pocklet、字库生成、i18n 校验与宿主机 C11 单测
├── app.rsf                 # CIA 权限配置（cfg:i/s/u、ac:i/u、cam:u、ptm:u、soc:U、mcu::HWC、RomFs）
├── pocklet/
│   └── manifest.json       # Pocklet System Applet SPEC v1 清单（权限与内存配置）
├── locales/                # 内置 4 语种 JSON（en / zh-CN / zh-TW / ja）
├── romfs/fonts/ui.bcfnt    # 单贴图页 519 KB 增强子集抗锯齿字体（由 tools/build_font.py 生成）
├── tools/build_font.py     # 基于 ctr-i18n --emit-charset + mkbcfnt 的自动造字脚本
├── tests/test_host.c       # 宿主机 C11 单元测试（结构体偏移、CRC、PBKDF2、WPS PMK、QR 编解码）
├── third_party/
│   ├── ctr-i18n/           # 多语言与 Layer 3 智能字库引擎子模块（unfly93/ctr-i18n）
│   └── quirc/              # 轻量级 QR 解码库（ISC License）
└── source/
    ├── main.c              # 主入口、统一列表管理、移动提交、QR/Web 回调与 Pocklet 入口适配
    ├── ui_c2d.h / .c       # citro2d/citro3d 渲染原语、双主题色板与 Layer 3 热重载字库封装
    ├── ui.h / .c           # 双屏卡片主界面、3 页签编辑器、DNS/代理双页签页与独立设置页
    ├── wifi_cfg.h / .c     # 0xC00 结构体映射、ac:i 实时缓存同步、cfg:i 回退、备份恢复与 AC 连接/断开
    ├── net_probe.h / .c    # 非阻塞外网/代理连通性探针（RTT 测速）与 3DS 错误码人话翻译
    ├── qr_wifi.h / .c      # 零依赖 ISO/IEC 18004 QR 编码器（V1–V10 UTF-8）与 ZXing WIFI: 解析器
    ├── qr_ui.h / .c        # 按需 cam:u 摄像头扫码取景（硬件平铺纹理）与上屏 QR 分享界面
    ├── web_cfg.h / .c      # 按需临时局域网批量配网 HTTP 服务与内置响应式 Web 控制台
    ├── profiles.h / .c     # SD 备选库 (v4/pmk_hex)、DNS 预设与代理预设原子持久化
    ├── pbkdf2.h / .c       # 内置 SHA-1 / HMAC-SHA1 / PBKDF2-HMAC-SHA1（4096 轮，UTF-8 salt）
    ├── app_i18n.h / .c     # ctr-i18n 适配与 settings.json（语言 / 主题 / 自动探测）持久化
    └── cJSON.h / .c        # 单文件轻量 JSON 解析与 UTF-8 序列化
```

---

## 按键与触控说明

| 操作 | 功能 |
| :--- | :--- |
| `上 / 下` 或触屏点行 | 移动光标（循环） |
| `L / R` | 列表翻页（每次 6 行）；编辑器 / 网络工具页内切换页签 |
| `A` | 编辑当前选中的 Wi-Fi（保存内置槽位后会提示是否立即重连） |
| `X` | 抓起当前 Wi-Fi 进入排序移动模式（`上/下` 移动、`A` 确认写入、`B` 取消还原） |
| `Y` | 未连接槽位：直连并测外网延迟；当前已连槽位：优雅断开连接 |
| `SELECT` | 删除当前项（二次确认，后续项自动补位） |
| `START` | 退出程序；编辑器内保存并返回 |
| 顶栏胶囊 `[复制]` / `[QR]` / `[暗色\|浅色]` | 复制当前 Wi-Fi / 上屏展示分享二维码 / 即时切换深浅主题 |
| 底栏 `[+ 新建]` / `[扫码导入]` | 手动新建 Wi-Fi / 打开摄像头扫描 Wi-Fi 二维码一键导入 |
| 底栏 `[DNS/代理]` / `[设置]` | 打开快捷 DNS & 代理双页签页 / 打开独立设置页（语言、字库诊断、Web 配网、槽位备份恢复） |

---

## SD 卡文件路径

- `sdmc:/3ds/wifi-manager/profiles.json`：SD 备选 Wi-Fi 库（UTF-8 JSON v4，含 `pmk_hex`、代理与 MTU）
- `sdmc:/3ds/wifi-manager/dns_presets.json`：快捷 DNS 预设库
- `sdmc:/3ds/wifi-manager/proxy_presets.json`：快捷代理预设库
- `sdmc:/3ds/wifi-manager/settings.json`：应用偏好设置（`language` / `theme` / `auto_probe`）
- `sdmc:/3ds/wifi-manager/fonts/ui.bcfnt`：可选外置全量 `.bcfnt` 字库（未安装中文字库补丁主机可用此文件显示生僻中文 SSID 与社区语言包；Pocklet 模式下亦支持）
- `sdmc:/3ds/wifi-manager/lang/<lang>.json`：可选 SD 卡社区语言包或热覆盖文件
- `sdmc:/3ds/wifi-manager/debug.log`：运行与 IPC 诊断日志（超过 128 KB 自动轮转）
- `sdmc:/3ds/wifi-manager/slot1_backup.bin` ~ `slot3_backup.bin`：原始 NAND 三槽位 3072 字节安全备份

---

## 编译与测试指南

```bash
git submodule update --init --recursive

make check-i18n   # 校验 4 语种 JSON 完整性与 printf 占位符
make test-host    # 编译并运行宿主机 C11 单元测试（结构体偏移、CRC、PBKDF2、WPS PMK、QR 编解码）
make font         # （可选）重新生成单贴图页 romfs/fonts/ui.bcfnt（需 mkbcfnt 与 CJK TTF/TTC）
make              # 构建 output/3ds-wifi-manager.3dsx 与 output/3ds-wifi-manager.cia
make pocklet      # 构建并校验 output/3ds-wifi-manager.pocklet（需设置 POCKLET_ROOT，默认 /home/Pocklet）
make clean        # 清理构建目录
```

---

## 开源协议与致谢

- 本项目以 **MIT License** 开源（详见 [LICENSE](LICENSE)）；内置 `third_party/quirc` 采用 ISC License。
- 技术规范参考：[3dbrew Config Savegame / CFG & AC Services](https://www.3dbrew.org/wiki/Config_Savegame) 与 [Luma3DS](https://github.com/LumaTeam/Luma3DS)。
- 灵感与生态致谢：[LiquidFenrir/WifiManager](https://github.com/LiquidFenrir/WifiManager)、[quatric/3DS-DNS-Switcher](https://github.com/quatric/3DS-DNS-Switcher)、[`ctr-i18n`](https://github.com/unfly93/ctr-i18n) 与 `Pocklet`。
