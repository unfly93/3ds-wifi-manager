# 3DS Wi-Fi Manager (`3ds-wifi-manager`)

全功能、免重启的 Nintendo 3DS Wi-Fi 管理自制软件（支持 `.3dsx` 与 `.cia`），彻底替代 3DS 系统网络设置：

1. **紧凑统一 Wi-Fi 列表（前 3 项 = 内置槽位 1~3，第 4 项起 = SD 无限备选）**：
   - 以 Wi-Fi 的原始 UTF-8 `SSID` 为唯一名称（无备注名），密码全程明文直显，列表中永远没有空行：光标只会停在真实存在的 Wi-Fi 上。
   - 第 1~3 项实时映射 3DS NAND 的 3 个槽位（`0x00080000` / `0x00080001` / `0x00080002`），第 4 项起保存于 SD 卡 `profiles.json`，无数量上限、无虚假示例模板。
   - **删除自动补位**：删掉任意一项后，后面的项自动前移补位（备选会递补进槽位），仅写入真正发生变化的槽位；删空的末尾槽位自动清空。
   - **启动零侵入**：启动时不改动 NAND；若主机原本是“槽 1 有、槽 2 空、槽 3 有”，列表只显示真实存在的项，直到你第一次移动 / 删除 / 新建 / 复制时才按紧凑规则落位。
   - **`X` 抓起 → `上/下` 循环移动 → `A` 确认写入 / `B` 取消还原**：移动全程仅为内存预览（上屏槽位卡片实时预览并标注 `[变更]`），确认后才把发生变化的槽位写入 NAND + 系统缓存并保存 SD。
2. **直连 `ac:i` 实时刷新系统内存缓存（免重启同步 Luma3DS）**：
   - 写入配置、修改 DNS、清空或恢复槽位时，优先通过 `ac:i`（`Load/InitializeNetworkSetting` → 字段设置 → `UpdateNetworkSetting` → `FlushNetworkSetting`）同步刷新 `ac` 系统模块内存缓存与 NAND，随后自动校验原始 UTF-8 SSID 字节完整性（必要时回退 `cfg:i` 原始 `0xC00` 块直写），实现修改后 **Luma3DS Rosalina 菜单与系统重连立即显示最新 Wi-Fi 名称，无需重启**。
   - 修正 `ACU_SetAllowApType` 槽位掩码（`1 << slot`，与 Luma3DS `sysconfig.c` 一致），确保按 `A` / `Y` 精准直连任意指定槽位。
3. **原生 UTF-8 中文 SSID 与内置 PBKDF2**：
   - 直接向配置块写入原始 **UTF-8 字节**，内置标准 **PBKDF2-HMAC-SHA1（4096 次迭代，原始 UTF-8 SSID 为 salt）** 计算 32 字节 WPA/WPA2 PMK（同时支持 64 位十六进制原始 PSK）。
   - 内嵌 12px 全中英文 UTF-8 点阵字库（`romfs:/font12.bin`），上下屏原生清晰显示中文界面与中文 Wi-Fi 名称，并完整兼容 `multilingual-keyboard-3ds` 软件键盘中文输入。
4. **独立快捷 DNS 切换器与全参数三页签编辑器**：
   - 点击下屏 `[修改 DNS]` 进入独立 DNS 页面，`左/右` 切换作用范围（槽位 1 / 2 / 3 / 全部已配置槽位），就地修改 DNS，完好保留 SSID、密码、静态 IP、代理与 MTU。
   - 按 `A` 直接编辑当前选中项（内置槽位写回 NAND + 缓存，备选写回 SD），三页签覆盖 **1.基础**（SSID / 8 种加密 / 明文密码）、**2.IP/DNS**（DHCP/静态 IP/自定义及预设 DNS）、**3.代理/MTU**（HTTP 代理/认证/自定义 MTU）。
5. **双缓冲防闪屏与三槽位独立备份恢复**：
   - 上下屏全程双缓冲成对重绘（`dirty = 2` 双帧同步 + `swkbd` 返回后自动恢复双缓冲），零闪屏。
   - 首次运行自动为 3 个原始槽位静默生成 `slot1_backup.bin` ~ `slot3_backup.bin` 作为兜底（位于 SD 卡 `/3ds/wifi-manager/`）。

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
    ├── main.c              # 主入口、紧凑统一列表、移动排序提交、删除补位与主循环
    ├── font12.h / .c       # 帧缓冲图形绘制原语、12px UTF-8 字体渲染、顶栏时钟电量
    ├── wifi_cfg.h / .c     # 三槽位 0xC00 结构体映射、ac:i 实时缓存同步、cfg:i 回退、CRC-16 与 AC 重连
    ├── pbkdf2.h / .c       # 内置 FIPS 180-4 SHA-1 / RFC 2104 HMAC-SHA1 / RFC 2898 PBKDF2-HMAC-SHA1
    ├── profiles.h / .c     # SD 卡备选库与 DNS 预设库 JSON 持久化（含 SDMC 写入回退保护）
    ├── cJSON.h / .c        # 内置单文件轻量 JSON 解析与 UTF-8 原样序列化库
    └── ui.h / .c           # 3DSDrop 风格双屏卡片 UI、紧凑统一列表、移动模式、独立 DNS 界面与三页签编辑器
```

---

## 按键与触控说明

| 操作 | 功能 |
| :--- | :--- |
| `上 / 下` 或触屏点行 | 移动光标（循环） |
| `L / R` | 列表快速翻页（一次 7 行）；编辑器内切换 3 个页签 |
| `A` | 编辑当前选中的 Wi-Fi（内置槽位直接写回 NAND + 缓存；备选保存到 SD） |
| `X` | 抓起当前 Wi-Fi 进入移动模式（至少 2 个 Wi-Fi） |
| `Y` | 连接当前槽位：仅光标在槽位 1~3 的项上有效；备选项会在日志栏提示“请先按 X 将其移入槽位 1~3 后再连接” |
| `SELECT` | 删除当前项（二次确认，后续项自动补位） |
| `START` | 退出程序；编辑器内保存并返回 |
| 触屏 `[+ 新建 Wi-Fi]` | 新建 Wi-Fi，加入列表末尾（不足 3 项时自动落入下一个空槽位） |
| 触屏 `[复制副本]` | 克隆当前选中项到列表末尾（方便做同 SSID 的不同代理 / DNS 分支） |
| 触屏 `[修改 DNS]` | 打开独立快捷 DNS 页面 |

**移动模式（按 `X` 后）**：`上 / 下` 循环移动 · `A` 确认并写入 · `B` 取消并还原原位置（取消时零写入）。

--- | :--- |
| `Up / Down` 或触屏点行 | 在统一列表（`[槽1~3]` + `[备4+]`）中选择 Wi-Fi |
| `Left / Right` | 切换上屏高亮的目标 NAND 槽位（槽位 1 / 2 / **3 默认**） |
| `L / R` | 将当前选中的 Wi-Fi 在统一列表中 **上移 / 下移排序**（跨槽位自动同步 NAND 与缓存）；编辑器内用于切换 3 个页签 |
| `A` | 选中 `[槽1~3]`：直接连接该槽位；选中 `[备4+]`：换入目标槽位并立即连接（原槽自动归档至备选末尾；槽位 3 免确认，非空槽位 1/2 弹窗确认） |
| `X` | 打开三页签编辑器编辑当前选中项（内置槽位直接写回 NAND + 缓存，空槽位可直接新建；备选直接保存到 SD 卡） |
| `Y` | 立即连接当前上屏高亮的 **目标槽位**（无需移动列表光标） |
| `SELECT` | 删除当前选中项并弹窗确认（`[槽1~3]` 为清空槽位并保留 SD 备份；`[备4+]` 为从 SD 卡删除；DNS 页面为删除预设） |
| 点击 `[+ 新建 Wi-Fi]` | 新建一条 Wi-Fi 配置并加入备选列表 |
| 点击 `[修改 DNS]` | 打开独立快捷 DNS 切换页（支持单槽或全部槽位就地改 DNS） |
| 点击 `[备份 / 恢复]` | 打开槽位备份 / 恢复弹窗（均带二次确认） |
| `B` | 返回 / 取消（连接中按 B 取消连接） |
| `START` | 主界面安全退出；编辑器内保存并返回 |

---

## SD 卡文件路径

- `sdmc:/3ds/wifi-manager/profiles.json`：SD 备选 Wi-Fi 库（UTF-8 JSON，含代理与 MTU 字段）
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
- 技术规范参考：[3dbrew Config Savegame / CFG & AC Services](https://www.3dbrew.org/wiki/Config_Savegame) 与 [Luma3DS](https://github.com/LumaTeam/Luma3DS)。
- 交互与功能设计灵感致谢：3DS 社区开源项目 [LiquidFenrir/WifiManager](https://github.com/LiquidFenrir/WifiManager)（MIT）、[quatric/3DS-DNS-Switcher](https://github.com/quatric/3DS-DNS-Switcher) 以及 `3DSDrop` 双缓冲防闪屏卡片界面风格。
