/*
 * zroov-source-audius: Audius free streaming source helper for zroovd.
 * See ../../ENGINE.md.
 *
 * Uses Audius's free public discovery API (no account required).
 * Tracks stream and download directly at full length.
 */
#define _GNU_SOURCE
#include <curl/curl.h>
#include <json-c/json.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define USER_AGENT "ZTMusic/1.0"
#define API_BASE "https://discoveryprovider.audius.co/v1"
#define APP_NAME "ztmusic"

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

static int valid_id(const char *s)
{
	if (!s || !*s || strlen(s) > 64)
		return 0;
	for (; *s; s++) {
		char c = *s;
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
		      || (c >= '0' && c <= '9') || c == '-' || c == '_'))
			return 0;
	}
	return 1;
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
	snprintf(url, sizeof(url), API_BASE "/tracks/search?query=%s&app_name=" APP_NAME, enc);
	curl_free(enc);

	const char *why = "failed";
	json_object *r = http_get_json(url, &why);
	if (!r) {
		error_line(why);
		return 0;
	}
	json_object *data = NULL;
	if (json_object_object_get_ex(r, "data", &data) && json_object_is_type(data, json_type_array)) {
		size_t count = json_object_array_length(data);
		if (count > (size_t)lim)
			count = (size_t)lim;
		for (size_t i = 0; i < count; i++) {
			json_object *item = json_object_array_get_idx(data, i);
			json_object *user_obj = NULL, *art_obj = NULL, *dur_obj = NULL;
			const char *id = jstr(item, "id");
			if (!id || !*id)
				continue;
			char uri[128];
			snprintf(uri, sizeof(uri), "audius:%s", id);
			json_object *o = json_object_new_object();
			json_object_object_add(o, "type", json_object_new_string("result"));
			json_object_object_add(o, "uri", json_object_new_string(uri));
			const char *title = jstr(item, "title");
			if (title && *title)
				json_object_object_add(o, "title", json_object_new_string(title));
			if (json_object_object_get_ex(item, "user", &user_obj) && user_obj) {
				const char *uname = jstr(user_obj, "name");
				if (uname && *uname)
					json_object_object_add(o, "artist", json_object_new_string(uname));
			}
			if (json_object_object_get_ex(item, "artwork", &art_obj) && art_obj) {
				const char *art = jstr(art_obj, "480x480");
				if (!art || !*art)
					art = jstr(art_obj, "150x150");
				if (art && *art)
					json_object_object_add(o, "art", json_object_new_string(art));
			}
			if (json_object_object_get_ex(item, "duration", &dur_obj) && dur_obj)
				json_object_object_add(o, "duration", json_object_get(dur_obj));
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

static int cmd_resolve(const char *id)
{
	char url[512];
	snprintf(url, sizeof(url), API_BASE "/tracks/%s/stream?app_name=" APP_NAME, id);
	json_object *o = json_object_new_object();
	json_object_object_add(o, "type", json_object_new_string("stream"));
	json_object_object_add(o, "url", json_object_new_string(url));
	json_object_object_add(o, "via", json_object_new_string("audius"));
	json_object_object_add(o, "hold", json_object_new_boolean(0));
	puts(json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN));
	fflush(stdout);
	json_object_put(o);
	return 0;
}

static int fetch_progress(void *u, curl_off_t total, curl_off_t now, curl_off_t ut, curl_off_t un)
{
	int *last = u;
	(void)ut;
	(void)un;
	int pct = total > 0 ? (int)(now * 100 / total) : 0;
	if (pct != *last) {
		*last = pct;
		printf("{\"type\":\"progress\",\"percent\":%d}\n", pct);
		fflush(stdout);
	}
	return 0;
}

static int cmd_fetch(const char *id, const char *dest)
{
	char url[512], path[1024], part[1040];
	snprintf(url, sizeof(url), API_BASE "/tracks/%s/stream?app_name=" APP_NAME, id);
	snprintf(path, sizeof(path), "%s/%s.mp3", dest, id);
	snprintf(part, sizeof(part), "%s.part", path);
	FILE *f = fopen(part, "wb");
	if (!f) {
		error_line("cannot open output file");
		return 0;
	}
	int last = -1;
	long code = 0;
	CURL *c = curl_easy_init();
	if (!c) {
		fclose(f);
		unlink(part);
		error_line("curl init failed");
		return 0;
	}
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_USERAGENT, USER_AGENT);
	curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(c, CURLOPT_TIMEOUT, 120L);
	curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
	curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, fetch_progress);
	curl_easy_setopt(c, CURLOPT_XFERINFODATA, &last);
	CURLcode rc = curl_easy_perform(c);
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
	curl_easy_cleanup(c);
	fclose(f);
	if (rc != CURLE_OK || code != 200 || rename(part, path) != 0) {
		unlink(part);
		error_line("download failed");
		return 0;
	}
	json_object *o = json_object_new_object();
	json_object_object_add(o, "type", json_object_new_string("saved"));
	json_object_object_add(o, "path", json_object_new_string(path));
	puts(json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN));
	fflush(stdout);
	json_object_put(o);
	return 0;
}

int main(int argc, char **argv)
{
	curl_global_init(CURL_GLOBAL_DEFAULT);
	if (argc >= 3 && !strcmp(argv[1], "search"))
		return cmd_search(argv[2], argc > 3 ? argv[3] : "15");
	if (argc >= 3 && !valid_id(argv[2])) {
		error_line("bad id");
		return 0;
	}
	if (argc >= 3 && !strcmp(argv[1], "resolve"))
		return cmd_resolve(argv[2]);
	if (argc >= 4 && !strcmp(argv[1], "fetch"))
		return cmd_fetch(argv[2], argv[3]);
	fprintf(stderr, "usage: zroov-source-audius resolve ID | search QUERY [LIMIT] | fetch ID DIR\n");
	return 2;
}
