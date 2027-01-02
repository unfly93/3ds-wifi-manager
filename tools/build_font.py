#!/usr/bin/env python3
"""
Build romfs/fonts/ui.bcfnt for 3DS Wi-Fi Manager using ctr-i18n --emit-charset + mkbcfnt.

Includes:
  1. ASCII 0x20..0x7E + all glyphs from locales/*.json (via ctr-i18n gen_i18n.py --emit-charset)
  2. ctr-i18n Layer 3 language probe glyphs (zh-CN / zh-TW / ja) & UI symbols
  3. High-frequency Chinese Wi-Fi SSID characters (home/office/campus/brands) while
     keeping the output compact (single 512 KiB GPU texture sheet at -s 16).
"""

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

DEFAULT_TTF_CANDIDATES = [
    os.environ.get("FONT_TTF", ""),
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/truetype/noto/NotoSansSC-Regular.ttf",
    "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
    "/mnt/c/Windows/Fonts/msyh.ttc",
    "/mnt/c/Windows/Fonts/simhei.ttf",
    "/mnt/c/Windows/Fonts/NotoSansSC-VF.ttf",
]

# ctr-i18n Layer 3 probes + common UI symbols + common Chinese SSID words
EXTRA_CHARS = (
    # ctr-i18n probes (zh-CN / zh-TW / ja)
    "设这们嗎們幫檔あのン"
    # Common UI punctuation & symbols
    "·•●…→←↑↓—–！？，。：；（）【】《》、“”‘’"
    # Common Chinese Wi-Fi SSID characters (places, devices, carriers, family)
    "家里客厅卧室书房阳台厨房餐厅卫生间楼上下前后左右东西南北中"
    "宿舍寝室教室图书馆办公室公司会议室前台大厅走廊门店店铺超市"
    "酒店宾馆民宿咖啡奶茶茶馆餐厅火锅烧烤网吧医院学校大学中学"
    "华为小米红米苹果魅族荣耀三星联想华硕网件极路由腾达水星迅捷"
    "中国电信移动联通广电宽带光纤无线网络路由热点手机平板电脑"
    "爸妈爷爷奶奶哥姐弟妹我的你他她好大小新旧快慢高低一二三四五六七八九十零百千"
    "杭州北京上海广州深圳成都武汉南京西安重庆天津苏州成都长沙"
)


def find_mkbcfnt() -> str:
    env_bin = os.environ.get("MKBCFNT", "")
    if env_bin and os.path.isfile(env_bin):
        return env_bin
    which_bin = shutil.which("mkbcfnt")
    if which_bin:
        return which_bin
    dkp = os.environ.get("DEVKITPRO", "/opt/devkitpro")
    candidate = os.path.join(dkp, "tools", "bin", "mkbcfnt")
    if os.path.isfile(candidate):
        return candidate
    return ""


def find_ttf(user_ttf: str) -> str:
    if user_ttf:
        if os.path.isfile(user_ttf):
            return user_ttf
        sys.exit(f"[build_font] ERROR: specified TTF not found: {user_ttf}")
    for cand in DEFAULT_TTF_CANDIDATES:
        if cand and os.path.isfile(cand):
            return cand
    return ""


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate compact romfs/fonts/ui.bcfnt via mkbcfnt")
    ap.add_argument("--locales-dir", default="locales", help="Locales directory")
    ap.add_argument("--gen-i18n", default="third_party/ctr-i18n/tools/gen_i18n.py", help="Path to gen_i18n.py")
    ap.add_argument("--build-dir", default="build", help="Intermediate build directory")
    ap.add_argument("--out", default="romfs/fonts/ui.bcfnt", help="Output .bcfnt path")
    ap.add_argument("--size", type=int, default=15, help="Point size passed to mkbcfnt (default: 15)")
    ap.add_argument("--ttf", default="", help="Source TTF/OTF/TTC font file")
    args = ap.parse_args()

    mkbcfnt = find_mkbcfnt()
    if not mkbcfnt:
        print("[build_font] ERROR: mkbcfnt not found (install devkitPro 3ds-tools)", file=sys.stderr)
        return 1

    ttf = find_ttf(args.ttf)
    if not ttf:
        print("[build_font] ERROR: no CJK TTF/OTF font found; pass --ttf or set FONT_TTF", file=sys.stderr)
        return 1

    build_dir = Path(args.build_dir)
    build_dir.mkdir(parents=True, exist_ok=True)
    charset_path = build_dir / "charset.txt"
    whitelist_path = build_dir / "font_whitelist.txt"
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)

    # Step 1: emit deduplicated charset from locales/*.json via ctr-i18n
    subprocess.run(
        [
            sys.executable,
            args.gen_i18n,
            "--locales-dir",
            args.locales_dir,
            "--check",
            "--emit-charset",
            str(charset_path),
        ],
        check=True,
    )

    # Step 2: merge extra probes/symbols/common SSID chars -> hex codepoint whitelist
    chars = set(charset_path.read_text(encoding="utf-8"))
    chars.update(EXTRA_CHARS)
    codepoints = sorted({ord(ch) for ch in chars if ord(ch) >= 0x20 and ord(ch) != 0x7F})

    whitelist_path.write_text(
        "\n".join(f"0x{cp:04X}" for cp in codepoints) + "\n",
        encoding="utf-8",
    )

    # Step 3: invoke mkbcfnt
    subprocess.run(
        [mkbcfnt, "-s", str(args.size), "-w", str(whitelist_path), "-o", str(out_path), ttf],
        check=True,
    )

    size_bytes = out_path.stat().st_size
    print(f"[build_font] OK: {out_path} ({len(codepoints)} glyphs, {size_bytes:,} bytes, src={os.path.basename(ttf)})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
