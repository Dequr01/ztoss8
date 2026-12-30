#!/usr/bin/env python3
"""cities.py: writes cities.hpp, the cities of the world clock with the rule of their time (the POSIX line at the end of a tz
file: "CET-1CEST,M3.5.0,M10.5.0/3"). Windows' own time zones in the image are of 2018 and wrong for many places since. Takes
the tz files of the computer it runs on; a city whose rule does not say all until 2037 is left out with a message."""
import os, struct, sys
LIST = '''Beijing|北京|China|中国|Asia/Shanghai
Shanghai|上海|China|中国|Asia/Shanghai
Guangzhou|广州|China|中国|Asia/Shanghai
Shenzhen|深圳|China|中国|Asia/Shanghai
Chengdu|成都|China|中国|Asia/Shanghai
Hong Kong|香港|China|中国|Asia/Hong_Kong
Macau|澳门|China|中国|Asia/Macau
Taipei|台北|Taiwan|台湾|Asia/Taipei
Tokyo|东京|Japan|日本|Asia/Tokyo
Osaka|大阪|Japan|日本|Asia/Tokyo
Seoul|首尔|South Korea|韩国|Asia/Seoul
Ulaanbaatar|乌兰巴托|Mongolia|蒙古|Asia/Ulaanbaatar
Singapore|新加坡|Singapore|新加坡|Asia/Singapore
Kuala Lumpur|吉隆坡|Malaysia|马来西亚|Asia/Kuala_Lumpur
Manila|马尼拉|Philippines|菲律宾|Asia/Manila
Bangkok|曼谷|Thailand|泰国|Asia/Bangkok
Hanoi|河内|Vietnam|越南|Asia/Bangkok
Ho Chi Minh City|胡志明市|Vietnam|越南|Asia/Ho_Chi_Minh
Jakarta|雅加达|Indonesia|印度尼西亚|Asia/Jakarta
Bali|巴厘岛|Indonesia|印度尼西亚|Asia/Makassar
Yangon|仰光|Myanmar|缅甸|Asia/Yangon
Dhaka|达卡|Bangladesh|孟加拉国|Asia/Dhaka
Kathmandu|加德满都|Nepal|尼泊尔|Asia/Kathmandu
Delhi|德里|India|印度|Asia/Kolkata
Mumbai|孟买|India|印度|Asia/Kolkata
Colombo|科伦坡|Sri Lanka|斯里兰卡|Asia/Colombo
Karachi|卡拉奇|Pakistan|巴基斯坦|Asia/Karachi
Tashkent|塔什干|Uzbekistan|乌兹别克斯坦|Asia/Tashkent
Almaty|阿拉木图|Kazakhstan|哈萨克斯坦|Asia/Almaty
Kabul|喀布尔|Afghanistan|阿富汗|Asia/Kabul
Dubai|迪拜|United Arab Emirates|阿联酋|Asia/Dubai
Tehran|德黑兰|Iran|伊朗|Asia/Tehran
Riyadh|利雅得|Saudi Arabia|沙特阿拉伯|Asia/Riyadh
Doha|多哈|Qatar|卡塔尔|Asia/Qatar
Baghdad|巴格达|Iraq|伊拉克|Asia/Baghdad
Jerusalem|耶路撒冷|Israel|以色列|Asia/Jerusalem
Istanbul|伊斯坦布尔|Turkey|土耳其|Europe/Istanbul
Moscow|莫斯科|Russia|俄罗斯|Europe/Moscow
Saint Petersburg|圣彼得堡|Russia|俄罗斯|Europe/Moscow
Novosibirsk|新西伯利亚|Russia|俄罗斯|Asia/Novosibirsk
Vladivostok|符拉迪沃斯托克|Russia|俄罗斯|Asia/Vladivostok
Kyiv|基辅|Ukraine|乌克兰|Europe/Kiev
Helsinki|赫尔辛基|Finland|芬兰|Europe/Helsinki
Stockholm|斯德哥尔摩|Sweden|瑞典|Europe/Stockholm
Oslo|奥斯陆|Norway|挪威|Europe/Oslo
Copenhagen|哥本哈根|Denmark|丹麦|Europe/Copenhagen
Warsaw|华沙|Poland|波兰|Europe/Warsaw
Berlin|柏林|Germany|德国|Europe/Berlin
Frankfurt|法兰克福|Germany|德国|Europe/Berlin
Munich|慕尼黑|Germany|德国|Europe/Berlin
Prague|布拉格|Czech Republic|捷克|Europe/Prague
Vienna|维也纳|Austria|奥地利|Europe/Vienna
Zurich|苏黎世|Switzerland|瑞士|Europe/Zurich
Budapest|布达佩斯|Hungary|匈牙利|Europe/Budapest
Bucharest|布加勒斯特|Romania|罗马尼亚|Europe/Bucharest
Athens|雅典|Greece|希腊|Europe/Athens
Rome|罗马|Italy|意大利|Europe/Rome
Milan|米兰|Italy|意大利|Europe/Rome
Paris|巴黎|France|法国|Europe/Paris
Brussels|布鲁塞尔|Belgium|比利时|Europe/Brussels
Amsterdam|阿姆斯特丹|Netherlands|荷兰|Europe/Amsterdam
Madrid|马德里|Spain|西班牙|Europe/Madrid
Barcelona|巴塞罗那|Spain|西班牙|Europe/Madrid
Lisbon|里斯本|Portugal|葡萄牙|Europe/Lisbon
London|伦敦|United Kingdom|英国|Europe/London
Dublin|都柏林|Ireland|爱尔兰|Europe/Dublin
Reykjavik|雷克雅未克|Iceland|冰岛|Atlantic/Reykjavik
Cairo|开罗|Egypt|埃及|Africa/Cairo
Nairobi|内罗毕|Kenya|肯尼亚|Africa/Nairobi
Addis Ababa|亚的斯亚贝巴|Ethiopia|埃塞俄比亚|Africa/Addis_Ababa
Johannesburg|约翰内斯堡|South Africa|南非|Africa/Johannesburg
Cape Town|开普敦|South Africa|南非|Africa/Johannesburg
Lagos|拉各斯|Nigeria|尼日利亚|Africa/Lagos
Accra|阿克拉|Ghana|加纳|Africa/Accra
Casablanca|卡萨布兰卡|Morocco|摩洛哥|Africa/Casablanca
New York|纽约|United States|美国|America/New_York
Washington|华盛顿|United States|美国|America/New_York
Boston|波士顿|United States|美国|America/New_York
Miami|迈阿密|United States|美国|America/New_York
Chicago|芝加哥|United States|美国|America/Chicago
Houston|休斯敦|United States|美国|America/Chicago
Denver|丹佛|United States|美国|America/Denver
Phoenix|菲尼克斯|United States|美国|America/Phoenix
Los Angeles|洛杉矶|United States|美国|America/Los_Angeles
San Francisco|旧金山|United States|美国|America/Los_Angeles
Seattle|西雅图|United States|美国|America/Los_Angeles
Anchorage|安克雷奇|United States|美国|America/Anchorage
Honolulu|檀香山|United States|美国|Pacific/Honolulu
Toronto|多伦多|Canada|加拿大|America/Toronto
Montreal|蒙特利尔|Canada|加拿大|America/Toronto
Vancouver|温哥华|Canada|加拿大|America/Vancouver
Mexico City|墨西哥城|Mexico|墨西哥|America/Mexico_City
Havana|哈瓦那|Cuba|古巴|America/Havana
Panama City|巴拿马城|Panama|巴拿马|America/Panama
Bogotá|波哥大|Colombia|哥伦比亚|America/Bogota
Lima|利马|Peru|秘鲁|America/Lima
Caracas|加拉加斯|Venezuela|委内瑞拉|America/Caracas
Santiago|圣地亚哥|Chile|智利|America/Santiago
Buenos Aires|布宜诺斯艾利斯|Argentina|阿根廷|America/Argentina/Buenos_Aires
São Paulo|圣保罗|Brazil|巴西|America/Sao_Paulo
Rio de Janeiro|里约热内卢|Brazil|巴西|America/Sao_Paulo
Sydney|悉尼|Australia|澳大利亚|Australia/Sydney
Melbourne|墨尔本|Australia|澳大利亚|Australia/Melbourne
Brisbane|布里斯班|Australia|澳大利亚|Australia/Brisbane
Adelaide|阿德莱德|Australia|澳大利亚|Australia/Adelaide
Perth|珀斯|Australia|澳大利亚|Australia/Perth
Auckland|奥克兰|New Zealand|新西兰|Pacific/Auckland'''
FROM, TO = 1798300000, 2114380800  # end of 2026, end of 2036


def tz(name, base='/usr/share/zoneinfo'):
    """The last line of a tz file, and what it says beyond FROM: [(time, offset)], the first for FROM itself."""
    b = open(os.path.join(base, name), 'rb').read(); at = 0
    def block(at, size):
        n = struct.unpack('>6I', b[at+20:at+44]); isut, isstd, leap, times, types, chars = n
        return n, at+44, at+44+times*size+times+types*6+chars+leap*(size+4)+isstd+isut
    _, _, end = block(0, 4); (_, _, _, times, types, _), p, last = block(end, 8)
    when = struct.unpack('>%dq' % times, b[p:p+8*times]); which = b[p+8*times:p+9*times]; kinds = [struct.unpack('>iBB', b[p+9*times+6*i:p+9*times+6*i+6]) for i in range(types)]
    known = [(t, kinds[k][0]) for t, k in zip(when, which)]; before = [o for t, o in known if t <= FROM]
    return b[last:].strip(b'\n').decode(), [(FROM, before[-1] if before else kinds[0][0])]+[(t, o) for t, o in known if FROM < t < TO]


if __name__ == '__main__':
    import subprocess, tempfile
    here = os.path.dirname(os.path.abspath(__file__)); version = '?'
    try: version = open('/usr/share/zoneinfo/+VERSION').read().strip()
    except OSError: pass
    good = [l.split('|')[:4]+list(tz(l.split('|')[4])) for l in LIST.split('\n')]
    # The rule against every change that the file lists, with the app's own reading of the rule (test/rule).
    exe = os.path.join(tempfile.mkdtemp(), 'rule'); subprocess.run(['clang++', '-isysroot', '/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk', '-std=c++20', '-O1', '-Wall', '-Wextra', os.path.join(here, 'test/rule.cpp'), '-o', exe], check=True)
    ask = ''.join('%s %d %d\n' % (c[4], t+d, o if d == 0 else (c[5][i-1][1] if i else o)) for c in good for i, (t, o) in enumerate(c[5]) for d in ((0, -1) if i else (0,)))
    bad = set(subprocess.run([exe], input=ask, capture_output=True, text=True, check=True).stdout.split('\n'))-{''}
    out = [c for c in good if c[4] not in bad]
    for c in good:
        if c[4] in bad: print('left out:', c[0], c[4])
    lines = ['// Made by cities.py from the time zone data %s. Do not edit.' % version, '#pragma once', 'struct City { const char16_t *en, *zh, *land_en, *land_zh; const char* rule; };', 'inline constexpr City kCities[] = {']
    lines += ['    {u"%s", u"%s", u"%s", u"%s", "%s"},' % tuple(c[:5]) for c in out]+['};']
    open(os.path.join(here, 'cities.hpp'), 'w', encoding='utf-8').write('\n'.join(lines)+'\n'); print(len(out), 'cities, time zone data', version, '-', ask.count('\n'), 'times checked')
