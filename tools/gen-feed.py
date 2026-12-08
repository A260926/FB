#!/usr/bin/env python3
"""Write a synthetic order feed: gen-feed.py RECORDS [SEED [ESCAPE_RATE]] > feed.xml"""
import random
import sys

WORDS = ["订单", "库存", "上海仓", "北京", "東京", "서울", "café", "naïve", "Straße",
         "😀", "🚚", "€", "£", "¥", "ok", "batch", "item", "Ωmega", "ñandú", "ж",
         "冷链配送延迟", "退货入库待质检", "华东区域补货计划", "促销价格已同步"]
REFS = ["&amp;", "&lt;", "&gt;", "&quot;", "&apos;", "&#x20AC;", "&#8364;",
        "&#x1F600;", "&#169;", "&#x4E2D;", "&#x10348;", "&#38;"]


RATE = 0.25


def text(r, n):
    out = []
    for _ in range(n):
        out.append(r.choice(REFS) if r.random() < RATE else r.choice(WORDS))
    return " ".join(out)


def main():
    global RATE
    if len(sys.argv) > 3:
        RATE = float(sys.argv[3])
    count = int(sys.argv[1]) if len(sys.argv) > 1 else 1000
    r = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else 1)
    w = sys.stdout.write
    w('<?xml version="1.0" encoding="UTF-8"?>\n<feed source="同步">\n')
    for i in range(count):
        w(f'  <order id="{i}" city="{r.choice(WORDS)}" note="{text(r, 3)}">\n')
        w(f'    <title>{text(r, r.randint(2, 9))}</title>\n')
        if i % 7 == 0:
            w(f'    <!-- 备注 {r.choice(WORDS)} -->\n')
        if i % 11 == 0:
            w(f'    <raw><![CDATA[{r.choice(WORDS)} <b>{r.choice(REFS) if RATE else "x"}</b>]]></raw>\n')
        w(f'    <price currency="{r.choice(["€", "¥", "£"])}">{r.randint(1, 99999) / 100}</price>\n')
        w('  </order>\n')
    w('</feed>\n')


if __name__ == "__main__":
    main()
