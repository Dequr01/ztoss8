/*
 * zroov-source-itunes: iTunes catalog search & stream source helper for zroovd.
 * See ../../ENGINE.md.
 *
 * Uses Apple's free public iTunes Search/Lookup API (no account required).
 * resolve/fetch obtain full-length audio via the sibling zroov-source-yt helper
 * and fall back to the iTunes 30 s preview URL if YouTube lookup fails.
 */
#define _GNU_SOURCE
#include <curl/curl.h>
#include <errno.h>
#include <json-c/json.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define USER_AGENT "ZTMusic/1.0"
#define FALLBACK_YT "/usr/local/lib/zroovmusic/sources/zroov-source-yt"

struct buf { char *p; size_t n; };

static size_t buf_write(char *d, size_t s, size_t m, void *u)
{
	struct buf *b = u;
	size_t add = s * m;
	char *np = realloc(b->p, b->n + add + 1);
	if (!np)
		return 0;
	b->p = np;
	memcpy(b->p + b->n, d, add);
	b->n += add;
	b->p[b->n] = 0;
	return add;
}

static void error_line(const char *msg)
{
	json_object *o = json_object_new_object();
	json_object_object_add(o, "type", json_object_new_string("error"));
	json_object_object_add(o, "reason", json_object_new_string(msg));
	puts(json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN));
	fflush(stdout);
	json_object_put(o);
}

static json_object *http_get_json(const char *url, const char **why)
{
	struct buf b = {0};
	json_object *r = NULL;
	long code = 0;
	CURL *c = curl_easy_init();
	if (!c) {
		*why = "curl init failed";
		return NULL;
	}
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_USERAGENT, USER_AGENT);
	curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(c, CURLOPT_TIMEOUT, 10L);
	curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, buf_write);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, &b);
	CURLcode rc = curl_easy_perform(c);
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
	if (rc != CURLE_OK)
		*why = rc == CURLE_OPERATION_TIMEDOUT ? "timed out" : "network error";
	else if (code != 200)
		*why = "HTTP error";
	else if (!(r = json_tokener_parse(b.p ? b.p : "")))
		*why = "unreadable reply";
	curl_easy_cleanup(c);
	free(b.p);
	return r;
}

static const char *jstr(json_object *o, const char *key)
{
	json_object *x = NULL;
	if (!o || !json_object_object_get_ex(o, key, &x) || !x)
		return NULL;
	return json_object_get_string(x);
}

static int valid_digits(const char *s)
{
	if (!s || !*s || strlen(s) > 32)
		return 0;
	for (; *s; s++)
		if (*s < '0' || *s > '9')
			return 0;
	return 1;
}

static void upscale_art(const char *in, char *out, size_t n)
{
	const char *p = strstr(in, "100x100bb");
	if (!p) {
		snprintf(out, n, "%s", in);
		return;
	}
	size_t prefix = (size_t)(p - in);
	if (prefix >= n)
		prefix = n - 1;
	snprintf(out, n, "%.*s600x600bb%s", (int)prefix, in, p + 9);
}

static void find_yt_helper(const char *argv0, char *out, size_t n)
{
	if (argv0 && strchr(argv0, '/')) {
		char tmp[1024];
		snprintf(tmp, sizeof(tmp), "%s", argv0);
		char *dir = dirname(tmp);
		snprintf(out, n, "%s/zroov-source-yt", dir);
		if (access(out, X_OK) == 0)
			return;
	}
	snprintf(out, n, "%s", FALLBACK_YT);
}

static FILE *spawn_helper(char *const argv[], pid_t *pid_out)
{
	int pfd[2];
	if (pipe(pfd) != 0)
		return NULL;
	pid_t pid = fork();
	if (pid < 0) {
		close(pfd[0]);
		close(pfd[1]);
		return NULL;
	}
	if (pid == 0) {
		close(pfd[0]);
		dup2(pfd[1], STDOUT_FILENO);
		close(pfd[1]);
		execv(argv[0], argv);
		_exit(127);
	}
	close(pfd[1]);
	*pid_out = pid;
	FILE *f = fdopen(pfd[0], "r");
	if (!f)
		close(pfd[0]);
	return f;
}

static int find_yt_id(const char *yt_bin, const char *query, char *ytid, size_t n)
{
	char *argv[] = {(char *)yt_bin, "search", (char *)query, "1", NULL};
	pid_t pid;
	FILE *f = spawn_helper(argv, &pid);
	if (!f)
		return -1;
	char line[8192];
	int found = 0;
	while (fgets(line, sizeof(line), f)) {
		if (found)
			continue;
		json_object *e = json_tokener_parse(line);
		if (!e)
			continue;
		const char *type = jstr(e, "type");
		const char *uri = jstr(e, "uri");
		if (type && !strcmp(type, "result") && uri && !strncmp(uri, "yt:", 3) && uri[3]) {
			snprintf(ytid, n, "%s", uri + 3);
			found = 1;
		}
		json_object_put(e);
	}
	fclose(f);
	waitpid(pid, NULL, 0);
	return found ? 0 : -1;
}

static int cmd_search(const char *q, const char *limit_arg)
{
	int lim = atoi(limit_arg);
	if (lim <= 0)
		lim = 15;
	if (lim > 50)
		lim = 50;
	CURL *c = curl_easy_init();
	if (!c) {
		error_line("curl init failed");
		return 0;
	}
	char *enc = curl_easy_escape(c, q, 0);
	curl_easy_cleanup(c);
	if (!enc) {
		error_line("encode failed");
		return 0;
	}
	char url[2048];
	snprintf(url, sizeof(url), "https://itunes.apple.com/search?term=%s&media=music&entity=song&limit=%d", enc, lim);
	curl_free(enc);

	const char *why = "failed";
	json_object *r = http_get_json(url, &why);
	if (!r) {
		error_line(why);
		return 0;
	}
	json_object *results = NULL;
	if (json_object_object_get_ex(r, "results", &results) && json_object_is_type(results, json_type_array)) {
		size_t count = json_object_array_length(results);
		for (size_t i = 0; i < count; i++) {
			json_object *item = json_object_array_get_idx(results, i);
			json_object *id_obj = NULL, *ms_obj = NULL;
			if (!item || !json_object_object_get_ex(item, "trackId", &id_obj))
				continue;
			long long id = json_object_get_int64(id_obj);
			if (id <= 0)
				continue;
			char uri[96];
			snprintf(uri, sizeof(uri), "itunes:%lld", id);
			json_object *o = json_object_new_object();
			json_object_object_add(o, "type", json_object_new_string("result"));
			json_object_object_add(o, "uri", json_object_new_string(uri));
			const char *title = jstr(item, "trackName");
			if (title && *title)
				json_object_object_add(o, "title", json_object_new_string(title));
			const char *artist = jstr(item, "artistName");
			if (artist && *artist)
				json_object_object_add(o, "artist", json_object_new_string(artist));
			const char *album = jstr(item, "collectionName");
			if (album && *album)
				json_object_object_add(o, "album", json_object_new_string(album));
			const char *art = jstr(item, "artworkUrl100");
			if (art && *art) {
				char big[1024];
				upscale_art(art, big, sizeof(big));
				json_object_object_add(o, "art", json_object_new_string(big));
			}
			if (json_object_object_get_ex(item, "trackTimeMillis", &ms_obj) && ms_obj) {
				double dur = json_object_get_double(ms_obj) / 1000.0;
				json_object_object_add(o, "duration", json_object_new_double(dur));
			}
			puts(json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN));
			fflush(stdout);
			json_object_put(o);
		}
	}
	json_object_put(r);
	puts("{\"type\":\"done\"}");
	fflush(stdout);
	return 0;
}

static int fetch_track_meta(const char *id, char *query, size_t qn, char *sc_query, size_t sn, char *preview, size_t pn)
{
	char url[256];
	snprintf(url, sizeof(url), "https://itunes.apple.com/lookup?id=%s", id);
	const char *why = "failed";
	json_object *r = http_get_json(url, &why);
	if (!r)
		return -1;
	json_object *results = NULL;
	if (!json_object_object_get_ex(r, "results", &results)
	    || !json_object_is_type(results, json_type_array)
	    || json_object_array_length(results) == 0) {
		json_object_put(r);
		return -1;
	}
	json_object *item = json_object_array_get_idx(results, 0);
	const char *title = jstr(item, "trackName");
	const char *artist = jstr(item, "artistName");
	const char *prev = jstr(item, "previewUrl");
	if (prev && *prev)
		snprintf(preview, pn, "%s", prev);
	else
		preview[0] = 0;
	if (title && *title && artist && *artist) {
		snprintf(query, qn, "%s %s official audio", artist, title);
		snprintf(sc_query, sn, "%s %s", artist, title);
	} else if (title && *title) {
		snprintf(query, qn, "%s official audio", title);
		snprintf(sc_query, sn, "%s", title);
	} else {
		query[0] = 0;
		sc_query[0] = 0;
	}
	json_object_put(r);
	return 0;
}

static FILE *spawn_vp(char *const argv[], pid_t *pid_out)
{
	int pfd[2];
	if (pipe(pfd) != 0)
		return NULL;
	pid_t pid = fork();
	if (pid < 0) {
		close(pfd[0]);
		close(pfd[1]);
		return NULL;
	}
	if (pid == 0) {
		close(pfd[0]);
		dup2(pfd[1], STDOUT_FILENO);
		close(pfd[1]);
		execvp(argv[0], argv);
		_exit(127);
	}
	close(pfd[1]);
	*pid_out = pid;
	FILE *f = fdopen(pfd[0], "r");
	if (!f)
		close(pfd[0]);
	return f;
}

static int sc_resolve(const char *artist_title, char *url_out, size_t n)
{
	char term[640];
	snprintf(term, sizeof(term), "scsearch1:%s", artist_title);
	char *argv[] = {"yt-dlp", "-q", "--no-warnings", "--no-playlist",
		"-f", "bestaudio/best", "-O", "%(url)s", "--", term, NULL};
	pid_t pid;
	FILE *f = spawn_vp(argv, &pid);
	if (!f)
		return -1;
	char line[4096];
	int ok = -1;
	if (fgets(line, sizeof(line), f) && !strncmp(line, "http", 4)) {
		line[strcspn(line, "\r\n")] = 0;
		snprintf(url_out, n, "%s", line);
		ok = 0;
	}
	fclose(f);
	waitpid(pid, NULL, 0);
	return ok;
}

static int sc_fetch(const char *artist_title, const char *id, const char *dest, char *saved_out, size_t n)
{
	char term[640], out_tpl[1024];
	snprintf(term, sizeof(term), "scsearch1:%s", artist_title);
	snprintf(out_tpl, sizeof(out_tpl), "%s/%s.%%(ext)s", dest, id);
	char *argv[] = {"yt-dlp", "-q", "--no-warnings", "--no-playlist",
		"-f", "bestaudio/best", "-O", "after_move:F %(filepath)s",
		"--no-simulate", "-o", out_tpl, "--", term, NULL};
	pid_t pid;
	FILE *f = spawn_vp(argv, &pid);
	if (!f)
		return -1;
	char line[2048];
	saved_out[0] = 0;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (line[0] == 'F' && line[1] == ' ')
			snprintf(saved_out, n, "%s", line + 2);
	}
	fclose(f);
	int st = 0;
	waitpid(pid, &st, 0);
	return (*saved_out && WIFEXITED(st) && !WEXITSTATUS(st)) ? 0 : -1;
}

static int cmd_resolve(const char *argv0, const char *id)
{
	char query[512] = "", sc_query[512] = "", preview[1024] = "", yt_bin[1024], ytid[64] = "";
	if (fetch_track_meta(id, query, sizeof(query), sc_query, sizeof(sc_query), preview, sizeof(preview)) != 0) {
		error_line("track lookup failed");
		return 0;
	}
	find_yt_helper(argv0, yt_bin, sizeof(yt_bin));
	if (query[0] && find_yt_id(yt_bin, query, ytid, sizeof(ytid)) == 0) {
		char *argv[] = {yt_bin, "resolve", ytid, NULL};
		pid_t pid;
		FILE *f = spawn_helper(argv, &pid);
		if (f) {
			char line[16384];
			int got_stream = 0;
			while (fgets(line, sizeof(line), f)) {
				json_object *e = json_tokener_parse(line);
				if (!e)
					continue;
				const char *type = jstr(e, "type");
				if (type && !strcmp(type, "stream")) {
					line[strcspn(line, "\n")] = 0;
					puts(line);
					fflush(stdout);
					got_stream = 1;
				}
				json_object_put(e);
			}
			fclose(f);
			waitpid(pid, NULL, 0);
			if (got_stream)
				return 0;
		}
	}
	if (sc_query[0]) {
		char sc_url[4096];
		if (sc_resolve(sc_query, sc_url, sizeof(sc_url)) == 0) {
			json_object *o = json_object_new_object();
			json_object_object_add(o, "type", json_object_new_string("stream"));
			json_object_object_add(o, "url", json_object_new_string(sc_url));
			json_object_object_add(o, "via", json_object_new_string("soundcloud"));
			json_object_object_add(o, "hold", json_object_new_boolean(0));
			puts(json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN));
			fflush(stdout);
			json_object_put(o);
			return 0;
		}
	}
	if (preview[0]) {
		json_object *o = json_object_new_object();
		json_object_object_add(o, "type", json_object_new_string("stream"));
		json_object_object_add(o, "url", json_object_new_string(preview));
		json_object_object_add(o, "via", json_object_new_string("itunes-preview"));
		json_object_object_add(o, "hold", json_object_new_boolean(0));
		puts(json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN));
		fflush(stdout);
		json_object_put(o);
		return 0;
	}
	error_line("track unavailable");
	return 0;
}

static int cmd_fetch(const char *argv0, const char *id, const char *dest)
{
	char query[512] = "", sc_query[512] = "", preview[1024] = "", yt_bin[1024], ytid[64] = "";
	if (fetch_track_meta(id, query, sizeof(query), sc_query, sizeof(sc_query), preview, sizeof(preview)) != 0 || !query[0]) {
		error_line("track lookup failed");
		return 0;
	}
	find_yt_helper(argv0, yt_bin, sizeof(yt_bin));
	int saved = 0;
	if (find_yt_id(yt_bin, query, ytid, sizeof(ytid)) == 0) {
		char *argv[] = {yt_bin, "fetch", ytid, (char *)dest, NULL};
		pid_t pid;
		FILE *f = spawn_helper(argv, &pid);
		if (f) {
			char line[4096];
			while (fgets(line, sizeof(line), f)) {
				json_object *e = json_tokener_parse(line);
				if (!e)
					continue;
				const char *type = jstr(e, "type");
				if (type && !strcmp(type, "progress")) {
					line[strcspn(line, "\n")] = 0;
					puts(line);
					fflush(stdout);
				} else if (type && !strcmp(type, "saved")) {
					const char *p = jstr(e, "path");
					if (p && *p) {
						const char *dot = strrchr(p, '.');
						const char *ext = (dot && !strchr(dot, '/')) ? dot : ".m4a";
						char target[1024];
						snprintf(target, sizeof(target), "%s/%s%s", dest, id, ext);
						if (strcmp(p, target) == 0 || rename(p, target) == 0) {
							json_object *o = json_object_new_object();
							json_object_object_add(o, "type", json_object_new_string("saved"));
							json_object_object_add(o, "path", json_object_new_string(target));
							puts(json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN));
							fflush(stdout);
							json_object_put(o);
							saved = 1;
						}
					}
				}
				json_object_put(e);
			}
			fclose(f);
			waitpid(pid, NULL, 0);
		}
	}
	if (!saved && sc_query[0]) {
		char sc_saved[2048];
		if (sc_fetch(sc_query, id, dest, sc_saved, sizeof(sc_saved)) == 0) {
			json_object *o = json_object_new_object();
			json_object_object_add(o, "type", json_object_new_string("saved"));
			json_object_object_add(o, "path", json_object_new_string(sc_saved));
			puts(json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN));
			fflush(stdout);
			json_object_put(o);
			saved = 1;
		}
	}
	if (!saved)
		error_line("download failed");
	return 0;
}

int main(int argc, char **argv)
{
	curl_global_init(CURL_GLOBAL_DEFAULT);
	if (argc >= 3 && !strcmp(argv[1], "search"))
		return cmd_search(argv[2], argc > 3 ? argv[3] : "15");
	if (argc >= 3 && !valid_digits(argv[2])) {
		error_line("bad id");
		return 0;
	}
	if (argc >= 3 && !strcmp(argv[1], "resolve"))
		return cmd_resolve(argv[0], argv[2]);
	if (argc >= 4 && !strcmp(argv[1], "fetch"))
		return cmd_fetch(argv[0], argv[2], argv[3]);
	fprintf(stderr, "usage: zroov-source-itunes resolve ID | search QUERY [LIMIT] | fetch ID DIR\n");
	return 2;
}
