#ifndef ZT_PERF_H
#define ZT_PERF_H

#include <stdbool.h>
#include <stdint.h>

struct zt_server;

/* Opt-in, allocation-free compositor telemetry (OFF by default).
 * Enable via env ZTMETRO_PERF=1, config `perf_log = on`, or ctl `perf on`.
 * Dump via ctl `perf dump` to /run/ztmetro/{frames,input,launch}.csv
 * (falls back to $XDG_RUNTIME_DIR/ztmetro-*.csv if /run/ztmetro is unwritable). */

void zt_perf_init(struct zt_server *server);
void zt_perf_set(struct zt_server *server, bool on);
void zt_perf_reset(void);
void zt_perf_dump(struct zt_server *server);

void zt_perf_input(struct zt_server *server, bool is_down);
void zt_perf_frame_begin(struct zt_server *server, int refresh_mhz);
void zt_perf_frame_end(struct zt_server *server);
void zt_perf_present(struct zt_server *server, double present_ms);

void zt_perf_launch_start(struct zt_server *server, const char *command);
void zt_perf_launch_first_frame(struct zt_server *server, const char *app_id);
void zt_perf_launch_ready(struct zt_server *server, const char *app_id);

#endif /* ZT_PERF_H */
