#include "ztmetro_internal.h"
#include "zt_haptics.h"

/* ---- haptics -------------------------------------------------------------- */

/* What a touch feels like: four pulses, from a tick too short to be more than
 * felt to the thud of a long press, and what they are for. Each kind of use
 * can be switched off on its own (Settings > haptics), and all of them made
 * weaker or stronger together. */

/* The motor is a resonant one at 160 Hz: a cycle is 6 ms and it takes two or
 * three to be felt at all, so nothing is shorter than that. */
/* Levels lowered by 30 % (2026-10-18): everything felt a little too strong
 * at the user's own settings. */
static const struct { int ms; double level; } HAPS[HAP_KINDS] = {
	{ 14, 0.385 }, { 18, 0.525 }, { 24, 0.63 }, { 38, 0.7 },
	/* a key of the keyboard: the shortest thing the motor can be felt to
	 * do, and light, so that typing fast is a row of precise ticks */
	{ 7, 0.28 },
};

/* wlroots knows nothing about vibration: find a force-feedback input device
 * ourselves, upload the pulses once, and play them by number. Looked for
 * again now and then while there is none: its driver may load after us. */
void haptics_init(struct zt_server *server) {
	const size_t word = 8 * sizeof(unsigned long);
	if (server->haptic_fd > 0) {
		close(server->haptic_fd);
	}
	server->haptic_fd = -1;
	server->haptic_scan_ms = now_ms();
	if (g_nested) {
		return;
	}
	DIR *dir = opendir("/dev/input");
	struct dirent *entry;
	while (dir && (entry = readdir(dir))) {
		if (strncmp(entry->d_name, "event", 5) != 0) {
			continue;
		}
		char path[300];
		snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);
		int fd = open(path, O_RDWR | O_CLOEXEC);
		if (fd < 0) {
			continue;
		}
		unsigned long bits[FF_MAX / (8 * sizeof(unsigned long)) + 1] = {0};
		if (ioctl(fd, EVIOCGBIT(EV_FF, sizeof(bits)), bits) >= 0 &&
				(bits[FF_RUMBLE / word] & (1UL << (FF_RUMBLE % word)))) {
			bool ok = true;
			for (int i = 0; i < HAP_KINDS; i++) {
				double level = HAPS[i].level * server->haptic_strength / 100.0;
				unsigned magnitude = (unsigned)(0xffff * (level > 1 ? 1 : level));
				struct ff_effect effect = {
					.type = FF_RUMBLE,
					.id = -1,
					.u.rumble = { .strong_magnitude = magnitude, .weak_magnitude = magnitude },
					.replay = { .length = HAPS[i].ms },
				};
				ok = ok && ioctl(fd, EVIOCSFF, &effect) >= 0;
				server->haptic_effect[i] = effect.id;
				server->haptic_mag[i] = (int)magnitude;
			}
			if (ok) {
				server->haptic_fd = fd;
				wlr_log(WLR_INFO, "haptics: %s, strength %d%%", path, server->haptic_strength);
				break;
			}
		}
		close(fd);
	}
	if (dir) {
		closedir(dir);
	}
	if (server->haptic_fd < 0) {
		wlr_log(WLR_DEBUG, "haptics: no rumble device yet");
	}
}

void hap(struct zt_server *server, enum hap_kind kind, enum hap_group group) {
	if (!server->haptics_enabled || server->haptic_level[group] <= 0) {
		return;
	}
	if (server->haptic_fd < 0) {
		if (now_ms() - server->haptic_scan_ms < 3000) {
			return;
		}
		haptics_init(server);
		if (server->haptic_fd < 0) {
			return;
		}
	}
	/* each kind of touch has a strength of its own: the pulse is kept in the
	 * driver, and changed there when it is wanted at another strength */
	double level = HAPS[kind].level * server->haptic_strength / 100.0 * server->haptic_level[group] / 100.0;
	int magnitude = (int)(0xffff * (level > 1 ? 1 : level));
	if (magnitude != server->haptic_mag[kind]) {
		struct ff_effect effect = {
			.type = FF_RUMBLE,
			.id = (short)server->haptic_effect[kind],
			.u.rumble = { .strong_magnitude = (unsigned short)magnitude, .weak_magnitude = (unsigned short)magnitude },
			.replay = { .length = HAPS[kind].ms },
		};
		if (ioctl(server->haptic_fd, EVIOCSFF, &effect) >= 0) {
			server->haptic_mag[kind] = magnitude;
		}
	}
	struct input_event play = {
		.type = EV_FF,
		.code = server->haptic_effect[kind],
		.value = 1,
	};
	if (write(server->haptic_fd, &play, sizeof(play)) < 0) {
		wlr_log(WLR_ERROR, "haptics: write failed, looking for the device again");
		close(server->haptic_fd);
		server->haptic_fd = -1;
		server->haptic_scan_ms = now_ms();
	}
}

