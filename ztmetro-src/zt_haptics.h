#ifndef ZT_HAPTICS_H
#define ZT_HAPTICS_H

enum hap_kind { HAP_TICK, HAP_TAP, HAP_CLICK, HAP_HEAVY, HAP_KEY, HAP_KINDS };
enum hap_group { HG_SYSTEM, HG_NAV, HG_TILES, HG_SLIDE, HG_APPS, HG_KEYS, HG_GROUPS };

void haptics_init(struct zt_server *server);
void hap(struct zt_server *server, enum hap_kind kind, enum hap_group group);

#endif /* ZT_HAPTICS_H */
