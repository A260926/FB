/* WebDAV exclusive write lock tests.
 *
 * The tests run a real CivetWeb server on a loopback port and talk to it
 * with a small raw HTTP client.  Every check uses the Check() macro from
 * task_support/check.h so that failures are reported with file/line.
 *
 * Lease expiry is arranged with very short Timeout values plus explicit
 * waits ("wait_for_lease"), and concurrent clients are released together
 * with a barrier, so the tests do not depend on thread scheduling.
 */

#include "../task_support/check.h"
#include "civetweb.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define RESP_MAX 65536
#define HDR_MAX 8192
#define PATH_MAX_TEST 1024

/* ------------------------------------------------------------------ */
/* Small server fixture                                                */
/* ------------------------------------------------------------------ */

struct srv {
	struct mg_context *ctx;
	int port;
	char root[PATH_MAX_TEST];
	char pass[PATH_MAX_TEST];
	char errtext[256];
};

static void t_strlcpy(char *dst, const char *src, size_t n);
static int t_snprintf(char *dst, size_t n, const char *fmt, ...);

static int
mkpath(const char *path)
{
	char buf[PATH_MAX_TEST];
	unsigned int i;
	size_t len;

	t_strlcpy(buf, path, sizeof(buf));
	len = strlen(buf);
	for (i = 1; i < len; i++) {
		if (buf[i] == '/') {
			buf[i] = 0;
			if (mkdir(buf, 0755) != 0 && errno != EEXIST) {
				return 0;
			}
			buf[i] = '/';
		}
	}
	if (mkdir(buf, 0755) != 0 && errno != EEXIST) {
		return 0;
	}
	return 1;
}

static void
t_strlcpy(char *dst, const char *src, size_t n)
{
	size_t len;
	if ((dst == NULL) || (n == 0)) {
		return;
	}
	len = (src != NULL) ? strlen(src) : 0;
	if (len >= n) {
		len = n - 1;
	}
	if (len > 0) {
		memcpy(dst, src, len);
	}
	dst[len] = 0;
}

static int
t_snprintf(char *dst, size_t n, const char *fmt, ...)
{
	va_list ap;
	int r;
	if ((dst == NULL) || (n == 0)) {
		return 0;
	}
	va_start(ap, fmt);
	r = vsnprintf(dst, n, fmt, ap);
	va_end(ap);
	return r;
}

static int
mkpath_fixture(struct srv *s, const char *rel)
{
	char path[PATH_MAX_TEST];
	t_snprintf(path, sizeof(path), "%s%s", s->root, rel);
	return mkpath(path);
}

static int
write_fixture(struct srv *s, const char *rel, const char *content)
{
	char path[PATH_MAX_TEST];
	char dir[PATH_MAX_TEST];
	const char *slash;
	FILE *f;

	t_snprintf(path, sizeof(path), "%s%s", s->root, rel);
	t_strlcpy(dir, path, sizeof(dir));
	slash = strrchr(dir, '/');
	if (slash != NULL) {
		dir[slash - dir] = 0;
		if (!mkpath(dir)) {
			return 0;
		}
	}
	f = fopen(path, "wb");
	if (f == NULL) {
		return 0;
	}
	if (content != NULL) {
		fwrite(content, 1, strlen(content), f);
	}
	fclose(f);
	return 1;
}

static int
remove_tree(const char *path)
{
	DIR *d = opendir(path);
	if (d != NULL) {
		struct dirent *dp;
		while ((dp = readdir(d)) != NULL) {
			char child[PATH_MAX_TEST];
			if (!strcmp(dp->d_name, ".") || !strcmp(dp->d_name, "..")) {
				continue;
			}
			t_snprintf(child, sizeof(child), "%s/%s", path, dp->d_name);
			remove_tree(child);
		}
		closedir(d);
		rmdir(path);
	} else {
		unlink(path);
	}
	return 0;
}

static void
srv_start(struct srv *s, const char *tag)
{
	char templ[PATH_MAX_TEST];
	const char *tmp = getenv("TMPDIR");
	const char *options[24];
	int i = 0;
	int n;
	int k;
	struct mg_init_data init;
	struct mg_error_data err;

	memset(s, 0, sizeof(*s));
	memset(&init, 0, sizeof(init));
	memset(&err, 0, sizeof(err));
	err.text = s->errtext;
	err.text_buffer_size = sizeof(s->errtext);

	if (mg_init_library(0) != 0) {
		fprintf(stderr, "mg_init_library failed\n");
		exit(1);
	}
	if (tmp == NULL) {
		tmp = "/tmp";
	}
	t_snprintf(templ, sizeof(templ), "%s/dav-locks-%s.XXXXXX", tmp, tag);
	if (mkdtemp(templ) == NULL) {
		fprintf(stderr, "mkdtemp failed\n");
		exit(1);
	}
	t_strlcpy(s->root, templ, sizeof(s->root));
	t_snprintf(s->pass, sizeof(s->pass), "%s/auth.txt", s->root);
	if (mg_modify_passwords_file(s->pass, "test.local", "alice", "secret") != 1) {
		fprintf(stderr, "password file failed\n");
		exit(1);
	}

	options[i++] = "listening_ports";
	options[i++] = "127.0.0.1:0";
	options[i++] = "document_root";
	options[i++] = s->root;
	options[i++] = "authentication_domain";
	options[i++] = "test.local";
	options[i++] = "global_auth_file";
	options[i++] = s->pass;
	options[i++] = "put_delete_auth_file";
	options[i++] = s->pass;
	options[i++] = "enable_webdav";
	options[i++] = "yes";
	options[i++] = "enable_directory_listing";
	options[i++] = "yes";
	options[i++] = "num_threads";
	options[i++] = "4";
	options[i] = NULL;

	init.configuration_options = options;
	s->ctx = mg_start2(&init, &err);
	if (s->ctx == NULL) {
		fprintf(stderr, "mg_start failed: %s\n", err.text);
		for (k = 0; options[k] != NULL; k++) {
			fprintf(stderr, "opt %d: [%s]\n", k, options[k]);
		}
		exit(1);
	}
	{
		struct mg_server_port ports[4];
		n = mg_get_server_ports(s->ctx, 4, ports);
		if (n != 1) {
			fprintf(stderr, "port discovery failed\n");
			exit(1);
		}
		s->port = ports[0].port;
	}
}

static void
srv_stop(struct srv *s)
{
	if (s->ctx != NULL) {
		mg_stop(s->ctx);
		s->ctx = NULL;
	}
	remove_tree(s->root);
	(void)mg_exit_library();
}

/* ------------------------------------------------------------------ */
/* Raw HTTP client                                                     */
/* ------------------------------------------------------------------ */

struct resp {
	int status;
	char headers[HDR_MAX];
	char body[RESP_MAX];
	size_t body_len;
};

static const char *
resp_header(const struct resp *r, const char *name, char *out, size_t outlen)
{
	const char *line = r->headers;
	size_t nl = strlen(name);
	char prefix[128];

	t_snprintf(prefix, sizeof(prefix), "%s:", name);
	out[0] = 0;
	while (*line) {
		const char *eol = strstr(line, "\r\n");
		size_t len = eol ? (size_t)(eol - line) : strlen(line);
		if ((len > nl) && (strncasecmp(line, name, nl) == 0)
		    && (line[nl] == ':')) {
			const char *v = line + nl + 1;
			size_t vlen;
			while (*v == ' ' || *v == '\t') {
				v++;
			}
			vlen = len - (size_t)(v - line);
			if (vlen >= outlen) {
				vlen = outlen - 1;
			}
			memcpy(out, v, vlen);
			out[vlen] = 0;
			return out;
		}
		(void)prefix;
		if (!eol) {
			break;
		}
		line = eol + 2;
	}
	return NULL;
}

static void
sleep_ms(int ms)
{
	struct timespec ts;
	ts.tv_sec = ms / 1000;
	ts.tv_nsec = (long)(ms % 1000) * 1000000L;
	while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
	}
}

/* Wait past a Second-1 lease plus a small safety margin. */
static void
wait_for_lease(void)
{
	sleep_ms(1500);
}

static int
send_all(int fd, const char *buf, size_t len)
{
	size_t done = 0;
	while (done < len) {
		ssize_t n = send(fd, buf + done, len - done, 0);
		if (n <= 0) {
			return 0;
		}
		done += (size_t)n;
	}
	return 1;
}

/* One HTTP request/response.  The request asks for Connection: close, so the
 * server closes the socket when the response is complete; the body is
 * whatever was received before EOF. */
static int
http_raw(int port,
         const char *method,
         const char *uri,
         const char *extra,
         const char *body,
         const char *auth,
         struct resp *r)
{
	int fd;
	struct sockaddr_in sa;
	char req[4096];
	size_t reqlen;
	char recvbuf[4096];
	char *hdr_end;
	size_t total = 0;
	ssize_t n;
	int hlen;

	memset(r, 0, sizeof(*r));

	fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0) {
		return 0;
	}
	{
		struct timeval tv;
		tv.tv_sec = 5;
		tv.tv_usec = 0;
		setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	}
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons((unsigned short)port);
	sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
		close(fd);
		return 0;
	}

	reqlen = (size_t)snprintf(req,
	                          sizeof(req),
	                          "%s %s HTTP/1.1\r\n"
	                          "Host: 127.0.0.1:%d\r\n"
	                          "Connection: close\r\n"
	                          "Content-Length: %lu\r\n"
	                          "%s%s\r\n%s",
	                          method,
	                          uri,
	                          port,
	                          (unsigned long)strlen(body),
	                          extra ? extra : "",
	                          auth ? auth : "",
	                          body ? body : "");
	if (reqlen >= sizeof(req) || !send_all(fd, req, reqlen)) {
		close(fd);
		return 0;
	}

	/* Collect the complete response (server closes it). */
	while (total < RESP_MAX - 1) {
		size_t room = (RESP_MAX - 1) - total;
		n = recv(fd, recvbuf, sizeof(recvbuf), 0);
		if (n <= 0) {
			break;
		}
		if ((size_t)n > room) {
			n = (ssize_t)room;
		}
		memcpy(r->body + total, recvbuf, (size_t)n);
		total += (size_t)n;
		if ((size_t)n < sizeof(recvbuf)) {
			/* Short read: the server is done sending. */
		}
	}
	close(fd);
	if (total == 0) {
		return 0;
	}
	r->body[total] = 0;

	hdr_end = strstr(r->body, "\r\n\r\n");
	if (hdr_end == NULL) {
		r->body_len = 0;
		return 0;
	}
	hlen = (int)(hdr_end - r->body);
	if ((size_t)hlen >= HDR_MAX) {
		hlen = HDR_MAX - 1;
	}
	memcpy(r->headers, r->body, (size_t)hlen);
	r->headers[hlen] = 0;
	sscanf(r->body, "HTTP/%*d.%*d %d", &r->status);
	r->body_len = total - (size_t)hlen - 4;
	if (r->body_len > sizeof(r->body) - 1) {
		r->body_len = sizeof(r->body) - 1;
	}
	{
		char *b = hdr_end + 4;
		size_t blen = total - (size_t)(b - r->body);
		if (blen > sizeof(r->body) - 1) {
			blen = sizeof(r->body) - 1;
		}
		memmove(r->body, b, blen);
		r->body[blen] = 0;
		r->body_len = blen;
	}
	return 1;
}

/* Digest challenge/response.  A cached nonce avoids one extra round trip
 * per request; it is still a genuine digest handshake. */
struct client {
	int port;
	char nonce[128];
	int have_nonce;
};

static int
fetch_nonce(struct client *c, const char *method, const char *uri)
{
	struct resp r;
	char www[512];
	const char *p;
	const char *e;
	http_raw(c->port, method, uri, NULL, "", NULL, &r);
	if (r.status != 401) {
		return 0;
	}
	if (resp_header(&r, "WWW-Authenticate", www, sizeof(www)) == NULL) {
		return 0;
	}
	p = strstr(www, "nonce=\"");
	if (p == NULL) {
		return 0;
	}
	p += 7;
	e = strchr(p, '"');
	if ((e == NULL) || ((size_t)(e - p) >= sizeof(c->nonce))) {
		return 0;
	}
	memcpy(c->nonce, p, (size_t)(e - p));
	c->nonce[e - p] = 0;
	c->have_nonce = 1;
	return 1;
}

static void
digest_header(char *out,
              size_t outlen,
              const char *method,
              const char *uri,
              const char *nonce)
{
	char a1[33], a2[33], response[33];
	mg_md5(a1, "alice:test.local:secret", NULL);
	mg_md5(a2, method, ":", uri, NULL);
	mg_md5(response,
	       a1,
	       ":",
	       nonce,
	       ":00000001:dav-test:auth:",
	       a2,
	       NULL);
	t_snprintf(out,
	            outlen,
	            "Authorization: Digest username=\"alice\", realm=\"test.local\", "
	            "nonce=\"%s\", uri=\"%s\", qop=auth, nc=00000001, "
	            "cnonce=\"dav-test\", response=\"%s\"\r\n",
	            nonce,
	            uri,
	            response);
}

static int
client_request(struct client *c,
               const char *method,
               const char *uri,
               const char *extra,
               const char *body,
               struct resp *r)
{
	char auth[1024];
	if (!c->have_nonce && !fetch_nonce(c, method, uri)) {
		return 0;
	}
	digest_header(auth, sizeof(auth), method, uri, c->nonce);
	if (!http_raw(c->port, method, uri, extra, body, auth, r)) {
		return 0;
	}
	if (r->status == 401) {
		/* Stale nonce: obtain a new one and retry once. */
		c->have_nonce = 0;
		if (!fetch_nonce(c, method, uri)) {
			return 0;
		}
		digest_header(auth, sizeof(auth), method, uri, c->nonce);
		if (!http_raw(c->port, method, uri, extra, body, auth, r)) {
			return 0;
		}
	}
	return 1;
}

/* ------------------------------------------------------------------ */
/* Helpers around common WebDAV sequences                              */
/* ------------------------------------------------------------------ */

static const char LOCKINFO_EX[] =
    "<d:lockinfo xmlns:d=\"DAV:\">"
    "<d:lockscope><d:exclusive/></d:lockscope>"
    "<d:locktype><d:write/></d:locktype>"
    "</d:lockinfo>";

/* Issue a LOCK.  depth_extra is e.g. "Depth: 0\r\n" or "" to omit it. */
static int
do_lock(struct client *c,
        const char *uri,
        const char *depth_extra,
        const char *timeout_extra,
        const char *if_extra,
        const char *body,
        struct resp *r)
{
	char extra[1024];
	t_snprintf(extra,
	            sizeof(extra),
	            "%s%s%s",
	            depth_extra ? depth_extra : "",
	            timeout_extra ? timeout_extra : "",
	            if_extra ? if_extra : "");
	return client_request(c, "LOCK", uri, extra, body, r);
}

/* Issue a LOCK whose If header carries an arbitrary condition expression. */
static int
do_lock_cond(struct client *c,
             const char *uri,
             const char *depth_extra,
             const char *if_expr,
             const char *body,
             struct resp *r)
{
	char extra[1024];
	t_snprintf(extra, sizeof(extra), "%sIf: %s\r\n", depth_extra ? depth_extra : "", if_expr);
	return client_request(c, "LOCK", uri, extra, body, r);
}

static int
do_unlock(struct client *c, const char *uri, const char *token, struct resp *r)
{
	char extra[512];
	t_snprintf(extra,
	            sizeof(extra),
	            "Lock-Token: %s\r\n",
	            token);
	return client_request(c, "UNLOCK", uri, extra, "", r);
}

static int
do_put(struct client *c,
       const char *uri,
       const char *if_extra,
       const char *body,
       struct resp *r)
{
	char extra[1024];
	t_snprintf(extra,
	            sizeof(extra),
	            "%s",
	            if_extra ? if_extra : "");
	return client_request(c, "PUT", uri, extra, body, r);
}

static void
token_of(const struct resp *r, char *out, size_t outlen)
{
	char line[256];
	if (resp_header(r, "Lock-Token", line, sizeof(line)) == NULL) {
		out[0] = 0;
		return;
	}
	t_strlcpy(out, line, outlen);
}

static int
body_has(const struct resp *r, const char *needle)
{
	return strstr(r->body, needle) != NULL;
}

static int
propfind(struct client *c, const char *uri, const char *depth, struct resp *r)
{
	char extra[64];
	t_snprintf(extra, sizeof(extra), "Depth: %s\r\n", depth);
	return client_request(c, "PROPFIND", uri, extra, "", r);
}

static int
get_file(struct client *c, const char *uri, struct resp *r)
{
	return client_request(c, "GET", uri, NULL, "", r);
}

static int
head_file(struct client *c, const char *uri, struct resp *r)
{
	return client_request(c, "HEAD", uri, NULL, "", r);
}

static void
if_token(char *out, size_t outlen, const char *token)
{
	t_snprintf(out, outlen, "If: (%s)\r\n", token);
}

static void
if_tagged(char *out, size_t outlen, const char *url, const char *token)
{
	t_snprintf(out, outlen, "If: <%s> (%s)\r\n", url, token);
}

static int
file_equals(struct client *c, const char *uri, const char *expect)
{
	struct resp r;
	if (!get_file(c, uri, &r)) {
		return 0;
	}
	return (r.status == 200) && (r.body_len == strlen(expect))
	       && !memcmp(r.body, expect, r.body_len);
}

/* ------------------------------------------------------------------ */
/* test_scope: Depth handling, coverage boundaries, discovery, basic
 * methods, canonical paths.                                           */
/* ------------------------------------------------------------------ */

void
test_scope(void)
{
	struct srv s;
	struct client c;
	struct resp r;
	char token[256], token2[256], ifh[1024];

	srv_start(&s, "scope");
	memset(&c, 0, sizeof(c));
	c.port = s.port;

	/* Fixtures: /docs collection with a child, /docs-old (prefix trap),
	 * a plain file. */
	Check(write_fixture(&s, "/docs/child.txt", "child"));
	Check(write_fixture(&s, "/docs-old/old.txt", "old"));
	Check(write_fixture(&s, "/file.txt", "file"));

	/* Depth: 0 lock on an existing file. */
	Check(do_lock(&c,
	              "/file.txt",
	              "Depth: 0\r\n",
	              NULL,
	              NULL,
	              LOCKINFO_EX,
	              &r)
	      && (r.status == 200));
	token_of(&r, token, sizeof(token));
	Check(token[0] == '<');
	Check(body_has(&r, "<d:lockdiscovery>"));
	Check(body_has(&r, "lockroot"));
	Check(body_has(&r, "<d:depth>0</d:depth>"));
	Check(body_has(&r, "<d:timeout>Second-"));

	/* GET and HEAD are not blocked by an exclusive write lock. */
	Check(get_file(&c, "/file.txt", &r) && r.status == 200);
	Check(head_file(&c, "/file.txt", &r) && r.status == 200);

	/* A new overlapping lock is refused even for the same user. */
	Check(do_lock(&c,
	              "/file.txt",
	              "Depth: 0\r\n",
	              NULL,
	              NULL,
	              LOCKINFO_EX,
	              &r)
	      && (r.status == 423));

	/* Same token unlocks and the lock disappears immediately. */
	Check(do_unlock(&c, "/file.txt", token, &r) && r.status == 204);
	Check(do_lock(&c,
	              "/file.txt",
	              "Depth: 0\r\n",
	              NULL,
	              NULL,
	              LOCKINFO_EX,
	              &r)
	      && r.status == 200);
	token_of(&r, token, sizeof(token));
	(void)token2;

	/* Invalid Depth values are rejected with 400. */
	Check(do_lock(&c, "/file.txt", "Depth: 1\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 400);

	/* A collection infinity lock covers descendants but not a sibling
	 * whose name shares the prefix. */
	Check(do_lock(&c,
	              "/docs",
	              "Depth: infinity\r\n",
	              NULL,
	              NULL,
	              LOCKINFO_EX,
	              &r)
	      && r.status == 200);
	token_of(&r, token, sizeof(token));
	Check(body_has(&r, "<d:depth>infinity</d:depth>"));

	Check(do_put(&c, "/docs/child.txt", NULL, "blocked", &r)
	      && r.status == 423);
	Check(do_unlock(&c, "/docs", token, &r) && r.status == 204);

	/* A lock on /docs-old (a sibling sharing the "/docs" prefix) must not
	 * stand in for an /docs lock, and /docs must not cover /docs-old. */
	Check(do_lock(&c, "/docs-old", "Depth: infinity\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token2, sizeof(token2));
	/* A descendant of an infinity-locked collection cannot be locked. */
	Check(do_lock(&c, "/docs-old/old.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 423);
	/* A new lock on /docs does not overlap /docs-old. */
	Check(do_lock(&c, "/docs", "Depth: infinity\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token, sizeof(token));
	/* /docs-old's lock blocks a write there. */
	Check(do_put(&c, "/docs-old/old.txt", NULL, "x", &r) && r.status == 423);
	Check(do_put(&c, "/docs/child.txt", NULL, "y", &r) && r.status == 423);

	/* Clean up both locks. */
	{
		struct resp ru;
		Check(do_unlock(&c, "/docs-old", token2, &r) && r.status == 204);
		Check(do_unlock(&c, "/docs", token, &r) && r.status == 204);
		Check(propfind(&c, "/docs-old", "0", &r) && r.status == 207);
		Check(!body_has(&r, "<d:activelock>"));
		(void)ru;
	}

	Check(do_lock(&c, "/docs", "", NULL, NULL, LOCKINFO_EX, &r) && r.status == 200);
	token_of(&r, token, sizeof(token));
	Check(body_has(&r, "<d:depth>infinity</d:depth>"));
	Check(do_put(&c, "/docs/child.txt", NULL, "blocked", &r) && r.status == 423);

	/* An untagged If list for the request resource supplies the covering
	 * lock token. */
	if_token(ifh, sizeof(ifh), token);
	Check(do_put(&c, "/docs/child.txt", ifh, "unlocked", &r) && r.status == 200);
	Check(file_equals(&c, "/docs/child.txt", "unlocked"));

	/* Canonical paths: query strings, percent encoding and a trailing
	 * slash address the same locked collection. */
	Check(do_put(&c, "/docs/child.txt?foo=bar", ifh, "query", &r) && r.status == 200);
	Check(file_equals(&c, "/docs/child.txt", "query"));
	Check(do_put(&c, "/%64o%63s/child.txt", ifh, "encoded", &r) && r.status == 200);
	Check(file_equals(&c, "/docs/child.txt", "encoded"));
	/* Request the collection with a trailing slash at Depth 0; the
	 * canonical path must still match the lock rooted at /docs. */
	Check(propfind(&c, "/docs/", "0", &r) && r.status == 207);
	Check(body_has(&r, "activelock"));
	Check(body_has(&r, "<d:depth>infinity</d:depth>"));
	Check(body_has(&r, "<d:lockroot>"));

	/* A shared lock request is not supported. */
	Check(do_lock(&c,
	              "/file.txt",
	              "Depth: 0\r\n",
	              NULL,
	              NULL,
	              "<d:lockinfo xmlns:d=\"DAV:\"><d:lockscope><d:shared/>"
	              "</d:lockscope><d:locktype><d:write/></d:locktype>"
	              "</d:lockinfo>",
	              &r)
	      && r.status == 400);

	/* Only existing resources can be locked (no lock-null resources). */
	Check(do_lock(&c, "/does-not-exist.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 404);

	/* UNLOCK with a matching token but the wrong root must not remove the
	 * lock. */
	Check(do_unlock(&c, "/docs/child.txt", token, &r) && r.status != 204);
	Check(do_put(&c, "/docs/child.txt", NULL, "still", &r) && r.status == 423);
	Check(file_equals(&c, "/docs/child.txt", "encoded"));
	Check(do_unlock(&c, "/docs", token, &r) && r.status == 204);
	Check(do_put(&c, "/docs/child.txt", NULL, "free", &r) && r.status == 200);

	srv_stop(&s);
}

/* ------------------------------------------------------------------ */
/* test_mutations: PUT, DELETE, MOVE lock coverage                     */
/* ------------------------------------------------------------------ */

void
test_mutations(void)
{
	struct srv s;
	struct client c;
	struct resp r;
	char token[256], token2[256], ifh[1024], url[512];

	srv_start(&s, "mutations");
	memset(&c, 0, sizeof(c));
	c.port = s.port;

	Check(write_fixture(&s, "/a.txt", "aaa"));
	Check(write_fixture(&s, "/b.txt", "bbb"));
	Check(write_fixture(&s, "/src.txt", "src"));
	Check(write_fixture(&s, "/dest.txt", "dest"));
	Check(mkpath_fixture(&s, "/docs"));
	Check(write_fixture(&s, "/docs/f.txt", "f"));
	Check(mkpath_fixture(&s, "/dst-dir"));
	Check(mkpath_fixture(&s, "/tree/sub"));
	Check(write_fixture(&s, "/tree/f1.txt", "one"));
	Check(write_fixture(&s, "/tree/sub/f2.txt", "two"));
	Check(mkpath_fixture(&s, "/movedir"));
	Check(write_fixture(&s, "/movedir/m.txt", "m"));

	/* PUT: a locked file is protected; missing token -> 423, a submitted
	 * but false condition -> 412, and the file stays unchanged. */
	Check(do_lock(&c, "/a.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token, sizeof(token));
	Check(do_put(&c, "/a.txt", NULL, "hacked", &r) && r.status == 423);
	Check(file_equals(&c, "/a.txt", "aaa"));
	if_token(ifh, sizeof(ifh), "<opaquelocktoken:bogus>");
	Check(do_put(&c, "/a.txt", ifh, "hacked", &r) && r.status == 412);
	Check(file_equals(&c, "/a.txt", "aaa"));

	/* Alternative lists: one false, one true -> the If is satisfied. */
	t_snprintf(ifh,
	            sizeof(ifh),
	            "If: (<opaquelocktoken:bogus>) (%s)\r\n",
	            token);
	Check(do_put(&c, "/a.txt", ifh, "good", &r) && r.status == 200);
	Check(file_equals(&c, "/a.txt", "good"));

	/* Conditions inside one list are ANDed. */
	t_snprintf(ifh,
	            sizeof(ifh),
	            "If: (<opaquelocktoken:bogus> %s)\r\n",
	            token);
	Check(do_put(&c, "/a.txt", ifh, "bad", &r) && r.status == 412);
	Check(file_equals(&c, "/a.txt", "good"));

	/* A negated foreign token plus the real token is a satisfying list. */
	t_snprintf(ifh,
	            sizeof(ifh),
	            "If: (%s Not <opaquelocktoken:other>)\r\n",
	            token);
	Check(do_put(&c, "/a.txt", ifh, "not", &r) && r.status == 200);

	/* "Not <token>" is false when that token roots the resource, so a
	 * refresh with such a condition list is 412. */
	{
		char expr[1024];
		t_snprintf(expr, sizeof(expr), "(Not %s)", token);
		Check(do_lock_cond(&c, "/a.txt", "Depth: 0\r\n", expr, "", &r)
		      && r.status == 412);
	}

	/* A token tagged for /b cannot authorize a write to /a. */
	Check(do_lock(&c, "/b.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token2, sizeof(token2));
	t_snprintf(url,
	            sizeof(url),
	            "http://test.local:%d/b.txt",
	            s.port);
	if_tagged(ifh, sizeof(ifh), url, token2);
	Check(do_put(&c, "/a.txt", ifh, "cross", &r) && r.status == 423);
	/* A tagged list for /a with /b's token is false -> 412. */
	t_snprintf(url,
	            sizeof(url),
	            "http://test.local:%d/a.txt",
	            s.port);
	if_tagged(ifh, sizeof(ifh), url, token2);
	Check(do_put(&c, "/a.txt", ifh, "cross", &r) && r.status == 412);

	/* Untagged token for /a still works (tagged /b list is irrelevant for
	 * a required lock, but the /a list below is the one that applies). */
	if_token(ifh, sizeof(ifh), token);
	Check(do_put(&c, "/a.txt", ifh, "fixed", &r) && r.status == 200);

	/* Malformed If and entity tags are rejected with 400. */
	Check(do_put(&c, "/a.txt", "If: garbage\r\n", "bad", &r) && r.status == 400);
	Check(do_put(&c, "/a.txt", "If: ([\"etag\"])\r\n", "bad", &r) && r.status == 400);

	/* A Depth 0 collection lock covers the collection only; a descendant
	 * write does not need a token. */
	Check(do_unlock(&c, "/a.txt", token, &r) && r.status == 204);
	Check(do_unlock(&c, "/b.txt", token2, &r) && r.status == 204);
	Check(do_lock(&c, "/docs", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token, sizeof(token));
	Check(do_put(&c, "/docs/f.txt", NULL, "depth0", &r) && r.status == 200);
	Check(do_unlock(&c, "/docs", token, &r) && r.status == 204);

	/* An infinity collection lock covers descendants: a bare write is 423,
	 * and the covering token in the untagged list authorizes it. */
	Check(do_lock(&c, "/docs", "Depth: infinity\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token, sizeof(token));
	if_token(ifh, sizeof(ifh), token);
	Check(do_put(&c, "/docs/f.txt", NULL, "blocked", &r) && r.status == 423);
	Check(do_put(&c, "/docs/f.txt", ifh, "allowed", &r) && r.status == 200);
	Check(do_unlock(&c, "/docs", token, &r) && r.status == 204);

	/* DELETE of a collection requires the tokens of every lock inside
	 * the tree, not just the root. */
	Check(do_lock(&c, "/tree", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token, sizeof(token));
	Check(do_lock(&c, "/tree/f1.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token2, sizeof(token2));
	Check(do_lock(&c, "/tree/sub/f2.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	{
		char token3[256];
		token_of(&r, token3, sizeof(token3));

		Check(client_request(&c, "DELETE", "/tree", NULL, "", &r)
		      && r.status == 423);
		Check(file_equals(&c, "/tree/f1.txt", "one"));
		/* Only the collection's own token: still 423. */
		if_token(ifh, sizeof(ifh), token);
		Check(client_request(&c, "DELETE", "/tree", ifh, "", &r)
		      && r.status == 423);
		/* A tagged list for another server is unsupported. */
		Check(client_request(&c,
		                     "DELETE",
		                     "/tree",
		                     "If: <http://other.example:%d/tree> ("
		                     "<opaquelocktoken:x>)\r\n",
		                     "",
		                     &r)
		      && r.status == 400);
		/* The two descendant tokens tagged at their own roots are
		 * required even though the collection is not locked.  The
		 * collection's own lock is removed here first, so the DELETE only
		 * depends on the descendant locks. */
		Check(do_unlock(&c, "/tree", token, &r) && r.status == 204);
		{
			char ifh2[1024];
			t_snprintf(ifh2,
			            sizeof(ifh2),
			            "If: <http://test.local:%d/tree/f1.txt> (%s) "
			            "<http://test.local:%d/tree/sub/f2.txt> (%s)\r\n",
			            s.port,
			            token2,
			            s.port,
			            token3);
			Check(client_request(&c, "DELETE", "/tree", ifh2, "", &r)
			      && r.status == 204);
		}
	}

	/* The deleted resources and their locks are gone: a recreated file can
	 * be written without any If header. */
	Check(do_put(&c, "/tree/f1.txt", NULL, "recreated", &r) && r.status == 201);
	Check(file_equals(&c, "/tree/f1.txt", "recreated"));
	Check(do_put(&c, "/tree/f1.txt", NULL, "again", &r) && r.status == 200);

	/* MOVE: a lock on the source travels with the resource. */
	Check(do_lock(&c, "/src.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token, sizeof(token));
	{
		char extra[512];
		t_snprintf(extra,
		            sizeof(extra),
		            "Destination: http://test.local:%d/dst-dir/src.txt\r\n",
		            s.port);
		Check(client_request(&c, "MOVE", "/src.txt", extra, "", &r)
		      && r.status == 423);
		Check(file_equals(&c, "/src.txt", "src"));
		t_snprintf(extra,
		            sizeof(extra),
		            "Destination: http://test.local:%d/dst-dir/src.txt\r\n"
		            "If: (%s)\r\n",
		            s.port,
		            token);
		Check(client_request(&c, "MOVE", "/src.txt", extra, "", &r)
		      && r.status == 204);
	}
	Check(file_equals(&c, "/dst-dir/src.txt", "src"));
	Check(propfind(&c, "/dst-dir/src.txt", "0", &r) && r.status == 207);
	Check(body_has(&r, "<d:locktoken>"));
	Check(body_has(&r, "src.txt"));
	Check(do_unlock(&c, "/dst-dir/src.txt", token, &r) && r.status == 204);
	Check(do_unlock(&c, "/src.txt", token, &r) && r.status != 204);

	/* MOVE over an existing destination requires that destination's
	 * lock; the replaced destination's lock is then removed. */
	Check(do_lock(&c, "/dest.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token2, sizeof(token2));
	Check(write_fixture(&s, "/src2.txt", "two-src"));
	{
		char extra[512];
		t_snprintf(extra,
		            sizeof(extra),
		            "Destination: /dest.txt\r\n");
		Check(client_request(&c, "MOVE", "/src2.txt", extra, "", &r)
		      && r.status == 423);
		Check(file_equals(&c, "/dest.txt", "dest"));
		t_snprintf(extra,
		            sizeof(extra),
		            "Destination: /dest.txt\r\n"
		            "If: <http://test.local:%d/dest.txt> (%s)\r\n",
		            s.port,
		            token2);
		Check(client_request(&c, "MOVE", "/src2.txt", extra, "", &r)
		      && r.status == 204);
	}
	Check(file_equals(&c, "/dest.txt", "two-src"));
	Check(propfind(&c, "/dest.txt", "0", &r) && r.status == 207);
	Check(!body_has(&r, "<d:activelock>"));
	Check(do_unlock(&c, "/dest.txt", token2, &r) && r.status != 204);

	/* MOVE into a collection protected by an infinity lock requires the
	 * destination parent's token (tagged at the parent root). */
	Check(do_lock(&c, "/dst-dir", "Depth: infinity\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token, sizeof(token));
	Check(write_fixture(&s, "/outside.txt", "outside"));
	{
		char extra[512];
		t_snprintf(extra,
		            sizeof(extra),
		            "Destination: /dst-dir/new.txt\r\n");
		Check(client_request(&c, "MOVE", "/outside.txt", extra, "", &r)
		      && r.status == 423);
		Check(file_equals(&c, "/outside.txt", "outside"));
		t_snprintf(extra,
		            sizeof(extra),
		            "Destination: /dst-dir/new.txt\r\n"
		            "If: <http://test.local:%d/dst-dir> (%s)\r\n",
		            s.port,
		            token);
		Check(client_request(&c, "MOVE", "/outside.txt", extra, "", &r)
		      && r.status == 204);
	}
	Check(file_equals(&c, "/dst-dir/new.txt", "outside"));
	Check(do_unlock(&c, "/dst-dir", token, &r) && r.status == 204);

	/* A lock rooted inside the moved source tree follows the move; an
	 * infinity lock rooted outside (an ancestor) stays where it is. */
	Check(do_lock(&c, "/movedir/m.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token, sizeof(token));
	Check(mkpath_fixture(&s, "/parent"));
	Check(write_fixture(&s, "/parent/child.txt", "child"));
	Check(do_lock(&c, "/parent", "Depth: infinity\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	{
		char token3[256];
		char extra[512];
		token_of(&r, token3, sizeof(token3));
		t_snprintf(ifh,
		            sizeof(ifh),
		            "If: (%s)\r\n",
		            token3);
		t_snprintf(extra,
		            sizeof(extra),
		            "Destination: /outside-child.txt\r\n%s",
		            ifh);
		Check(client_request(&c, "MOVE", "/parent/child.txt", extra, "", &r)
		      && r.status == 204);
		/* The ancestor lock is still rooted at /parent. */
		Check(propfind(&c, "/parent", "0", &r) && r.status == 207);
		Check(body_has(&r, "<d:lockroot>"));
		Check(body_has(&r, "<d:href>"));
		Check(do_unlock(&c, "/parent", token3, &r) && r.status == 204);
	}
	Check(file_equals(&c, "/outside-child.txt", "child"));

	/* Moving a collection requires the token of a lock rooted in its
	 * subtree (the collection itself is unlocked, so only the descendant
	 * lock is required). */
	{
		char extra[512];
		t_snprintf(extra,
		            sizeof(extra),
		            "Destination: /moved-dir\r\n");
		Check(client_request(&c, "MOVE", "/movedir", extra, "", &r)
		      && r.status == 423);
		Check(file_equals(&c, "/movedir/m.txt", "m"));
	}
	t_snprintf(ifh,
	            sizeof(ifh),
	            "If: <http://test.local:%d/movedir/m.txt> (%s)\r\n",
	            s.port,
	            token);
	{
		char extra[512];
		t_snprintf(extra,
		            sizeof(extra),
		            "Destination: /moved-dir\r\n%s",
		            ifh);
		Check(client_request(&c, "MOVE", "/movedir", extra, "", &r)
		      && r.status == 204);
	}
	Check(file_equals(&c, "/moved-dir/m.txt", "m"));
	/* The descendant lock followed the resource and is rooted at the new
	 * path; the old root no longer has a lock. */
	Check(propfind(&c, "/moved-dir/m.txt", "0", &r) && r.status == 207);
	Check(body_has(&r, "<d:locktoken>"));
	Check(body_has(&r, "moved-dir"));
	Check(do_unlock(&c, "/moved-dir/m.txt", token, &r) && r.status == 204);
	Check(do_put(&c, "/movedir/m.txt", NULL, "gone", &r) && r.status == 201);
	{
		char extra[512];
		t_snprintf(extra,
		            sizeof(extra),
		            "Destination: /cleanup-movedir.txt\r\n");
		Check(client_request(&c, "MOVE", "/movedir/m.txt", extra, "", &r)
		      && r.status == 204);
	}

	/* MOVE with Overwrite: T onto an existing destination directory uses
	 * the existing behavior (no recursive replacement) and keeps the source
	 * and destination unchanged on failure. */
	Check(mkpath_fixture(&s, "/full-dst"));
	Check(write_fixture(&s, "/full-dst/inner.txt", "inner"));
	Check(write_fixture(&s, "/plain.txt", "plain"));
	{
		char extra[512];
		t_snprintf(extra,
		            sizeof(extra),
		            "Destination: /full-dst\r\nOverwrite: T\r\n");
		Check(client_request(&c, "MOVE", "/plain.txt", extra, "", &r)
		      && r.status != 204);
	}
	Check(file_equals(&c, "/plain.txt", "plain"));

	srv_stop(&s);
}

/* ------------------------------------------------------------------ */
/* test_lifecycle: refresh, expiry, capacity, concurrency             */
/* ------------------------------------------------------------------ */

struct race_arg {
	int port;
	pthread_mutex_t m;
	pthread_cond_t cv;
	int arrived;
	int released;
	const char *uri;
	int status[2];
	char token[2][256];
};

/* Wait at the barrier and return a unique slot (0 or 1) for this thread. */
static int
barrier_arrive(struct race_arg *a)
{
	int slot;
	pthread_mutex_lock(&a->m);
	slot = a->arrived++;
	if (a->arrived >= 2) {
		a->released = 1;
		pthread_cond_broadcast(&a->cv);
	}
	while (!a->released) {
		pthread_cond_wait(&a->cv, &a->m);
	}
	pthread_mutex_unlock(&a->m);
	return slot;
}

static void *
race_thread(void *arg)
{
	struct race_arg *a = (struct race_arg *)arg;
	struct client c;
	struct resp r;
	int slot;

	memset(&c, 0, sizeof(c));
	c.port = a->port;
	/* Obtain the digest challenge before meeting at the barrier, so the
	 * two LOCK requests really are in flight at the same time. */
	if (!fetch_nonce(&c, "LOCK", a->uri)) {
		a->status[0] = -1;
		a->status[1] = -1;
		return NULL;
	}
	slot = barrier_arrive(a);
	{
		char auth[1024];
		digest_header(auth, sizeof(auth), "LOCK", a->uri, c.nonce);
		http_raw(a->port, "LOCK", a->uri, "Depth: 0\r\n", LOCKINFO_EX, auth, &r);
		a->status[slot & 1] = r.status;
		token_of(&r, a->token[slot & 1], sizeof(a->token[slot & 1]));
	}
	return NULL;
}

void
test_lifecycle(void)
{
	struct srv s;
	struct client c;
	struct resp r;
	char token[256], token2[256], ifh[1024];
	int i;

	srv_start(&s, "lifecycle");
	memset(&c, 0, sizeof(c));
	c.port = s.port;

	for (i = 0; i < 16; i++) {
		char rel[64];
		t_snprintf(rel, sizeof(rel), "/cap%d.txt", i);
		Check(write_fixture(&s, rel, "x"));
	}

	/* Default lease, Infinite and overly large values clamp to the
	 * default maximum (60 seconds). */
	Check(do_lock(&c, "/cap0.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	Check(body_has(&r, "<d:timeout>Second-60</d:timeout>"));
	token_of(&r, token, sizeof(token));
	Check(do_unlock(&c, "/cap0.txt", token, &r) && r.status == 204);
	Check(do_lock(&c,
	              "/cap0.txt",
	              "Depth: 0\r\n",
	              "Timeout: Infinite\r\n",
	              NULL,
	              LOCKINFO_EX,
	              &r)
	      && r.status == 200);
	Check(body_has(&r, "<d:timeout>Second-60</d:timeout>"));
	token_of(&r, token, sizeof(token));
	Check(do_unlock(&c, "/cap0.txt", token, &r) && r.status == 204);
	Check(do_lock(&c,
	              "/cap0.txt",
	              "Depth: 0\r\n",
	              "Timeout: Second-9999\r\n",
	              NULL,
	              LOCKINFO_EX,
	              &r)
	      && r.status == 200);
	Check(body_has(&r, "<d:timeout>Second-60</d:timeout>"));
	token_of(&r, token, sizeof(token));
	Check(do_unlock(&c, "/cap0.txt", token, &r) && r.status == 204);

	/* A malformed Timeout value is rejected. */
	Check(do_lock(&c,
	              "/cap0.txt",
	              "Depth: 0\r\n",
	              "Timeout: Second-abc\r\n",
	              NULL,
	              LOCKINFO_EX,
	              &r)
	      && r.status == 400);

	/* Empty-body LOCK is a refresh: it must carry the token in If, must
	 * keep the token, and without If it fails with 412. */
	Check(do_lock(&c,
	              "/cap0.txt",
	              "Depth: 0\r\n",
	              "Timeout: Second-1\r\n",
	              NULL,
	              LOCKINFO_EX,
	              &r)
	      && r.status == 200);
	token_of(&r, token, sizeof(token));
	Check(do_lock(&c, "/cap0.txt", "Depth: 0\r\n", NULL, NULL, "", &r)
	      && r.status == 412);
	if_token(ifh, sizeof(ifh), token);
	Check(do_lock(&c,
	              "/cap0.txt",
	              "Depth: 0\r\n",
	              "Timeout: Second-4\r\n",
	              ifh,
	              "",
	              &r)
	      && r.status == 200);
	token_of(&r, token2, sizeof(token2));
	Check(token2[0] == '<');
	Check(!strcmp(token, token2));
	/* The renewed lease survives past the original one-second lease but
	 * not past the new four-second lease. */
	sleep_ms(1600);
	Check(propfind(&c, "/cap0.txt", "0", &r) && r.status == 207);
	Check(body_has(&r, "<d:activelock>"));
	sleep_ms(3000);
	Check(propfind(&c, "/cap0.txt", "0", &r) && r.status == 207);
	Check(!body_has(&r, "<d:activelock>"));
	/* A refresh with a token for a different resource fails. */
	Check(do_lock(&c, "/cap1.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token2, sizeof(token2));
	{
		char other_if[1024];
		if_token(other_if, sizeof(other_if), token2);
		Check(do_lock(&c, "/cap0.txt", "Depth: 0\r\n", NULL, other_if, "", &r)
		      && r.status == 412);
		Check(do_lock(&c, "/cap1.txt", "Depth: 0\r\n", NULL, other_if, "", &r)
		      && r.status == 200);
		Check(do_unlock(&c, "/cap1.txt", token2, &r) && r.status == 204);
	}

	/* Expired records stop blocking writes and disappear from PROPFIND. */
	Check(do_lock(&c,
	              "/cap2.txt",
	              "Depth: 0\r\n",
	              "Timeout: Second-1\r\n",
	              NULL,
	              LOCKINFO_EX,
	              &r)
	      && r.status == 200);
	token_of(&r, token, sizeof(token));
	Check(do_put(&c, "/cap2.txt", NULL, "during", &r) && r.status == 423);
	wait_for_lease();
	Check(do_put(&c, "/cap2.txt", NULL, "after", &r) && r.status == 200);
	Check(file_equals(&c, "/cap2.txt", "after"));
	Check(propfind(&c, "/cap2.txt", "0", &r) && r.status == 207);
	Check(!body_has(&r, "<d:activelock>"));
	/* The expired token is no longer usable and UNLOCK fails. */
	Check(do_unlock(&c, "/cap2.txt", token, &r) && r.status != 204);

	/* Capacity: 10 live locks fill the table; the 11th gets 503 and no
	 * live lock is evicted. */
	{
		char toks[10][256];
		for (i = 0; i < 10; i++) {
			char uri[64];
			t_snprintf(uri, sizeof(uri), "/cap%d.txt", i + 3);
			Check(do_lock(
			          &c, uri, "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
			      && r.status == 200);
			token_of(&r, toks[i], sizeof(toks[i]));
		}
		Check(do_lock(&c, "/cap0.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
		      && r.status == 503);
		/* Every live lock still works: unlock one, a new lock fits. */
		Check(do_unlock(&c, "/cap3.txt", toks[0], &r) && r.status == 204);
		Check(do_lock(&c, "/cap0.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
		      && r.status == 200);
		token_of(&r, token, sizeof(token));
		Check(do_unlock(&c, "/cap0.txt", token, &r) && r.status == 204);
		/* A live lock (e.g. /cap4.txt) was not evicted by the failed
		 * 11th lock request: its token still unlocks it. */
		Check(do_unlock(&c, "/cap4.txt", toks[1], &r) && r.status == 204);
		for (i = 2; i < 10; i++) {
			char uri[64];
			t_snprintf(uri, sizeof(uri), "/cap%d.txt", i + 3);
			Check(do_unlock(&c, uri, toks[i], &r) && r.status == 204);
		}
	}

	/* Full table of expired entries is cleaned up first, so a new lock
	 * succeeds instead of returning 503. */
	for (i = 0; i < 10; i++) {
		char uri[64];
		t_snprintf(uri, sizeof(uri), "/cap%d.txt", i);
		Check(do_lock(&c,
		              uri,
		              "Depth: 0\r\n",
		              "Timeout: Second-1\r\n",
		              NULL,
		              LOCKINFO_EX,
		              &r)
		      && r.status == 200);
	}
	wait_for_lease();
	Check(do_lock(&c, "/cap10.txt", "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
	      && r.status == 200);
	token_of(&r, token, sizeof(token));
	Check(do_unlock(&c, "/cap10.txt", token, &r) && r.status == 204);

	/* A DELETE whose tree holds all 10 lock slots: the request must be able
	 * to verify all 10 tokens (the required-lock buffer is sized for the
	 * full table). */
	Check(mkpath_fixture(&s, "/ten"));
	{
		char toks[10][256];
		char ifall[4096];
		size_t off = 0;
		for (i = 0; i < 10; i++) {
			char uri[64];
			if (i == 0) {
				t_snprintf(uri, sizeof(uri), "/ten");
			} else {
				char rel[64];
				t_snprintf(rel, sizeof(rel), "/ten/f%d.txt", i);
				Check(write_fixture(&s, rel, "z"));
				t_snprintf(uri, sizeof(uri), "%s", rel);
			}
			Check(do_lock(&c, uri, "Depth: 0\r\n", NULL, NULL, LOCKINFO_EX, &r)
			      && r.status == 200);
			token_of(&r, toks[i], sizeof(toks[i]));
		}
		Check(client_request(&c, "DELETE", "/ten", NULL, "", &r) && r.status == 423);
		off += (size_t)t_snprintf(ifall + off,
		                          sizeof(ifall) - off,
		                          "If:");
		for (i = 0; i < 10; i++) {
			char uri[64];
			if (i == 0) {
				t_snprintf(uri, sizeof(uri), "/ten");
			} else {
				t_snprintf(uri, sizeof(uri), "/ten/f%d.txt", i);
			}
			off += (size_t)t_snprintf(ifall + off,
			                          sizeof(ifall) - off,
			                          " <http://test.local:%d%s> (%s)",
			                          s.port,
			                          uri,
			                          toks[i]);
		}
		t_snprintf(ifall + off, sizeof(ifall) - off, "\r\n");
		Check(client_request(&c, "DELETE", "/ten", ifall, "", &r)
		      && r.status == 204);
		Check(!file_equals(&c, "/ten/f1.txt", "z"));
	}


	/* Two clients (same authenticated user) race for the same resource.
	 * Exactly one lock is created; the other request is 423 and gets no
	 * token. */
	{
		struct race_arg a;
		pthread_t t1, t2;
		memset(&a, 0, sizeof(a));
		a.port = s.port;
		a.uri = "/cap11.txt";
		pthread_mutex_init(&a.m, NULL);
		pthread_cond_init(&a.cv, NULL);
		Check(pthread_create(&t1, NULL, race_thread, &a) == 0);
		Check(pthread_create(&t2, NULL, race_thread, &a) == 0);
		pthread_join(t1, NULL);
		pthread_join(t2, NULL);
		/* Exactly one lock is created and the other request conflicts. */
		Check(((a.status[0] == 200 && a.status[1] == 423)
		       || (a.status[0] == 423 && a.status[1] == 200)));
		pthread_mutex_destroy(&a.m);
		pthread_cond_destroy(&a.cv);
	}
	/* Verify from a fresh client that exactly one token exists: discover
	 * it and unlock it; then rewrite without an If must succeed and a
	 * second unlock must fail. */
	Check(propfind(&c, "/cap11.txt", "0", &r) && r.status == 207);
	{
		/* Count the activelock elements and pick the single token. */
		const char *tokp = strstr(r.body, "<d:locktoken><d:href>");
		const char *e;
		int activelocks = 0;
		const char *q = r.body;
		while ((q = strstr(q, "<d:activelock>")) != NULL) {
			activelocks++;
			q++;
		}
		Check(activelocks == 1);
		Check(tokp != NULL);
		if (tokp != NULL) {
			tokp += strlen("<d:locktoken><d:href>");
			e = strstr(tokp, "</d:href>");
			Check(e != NULL);
			if (e != NULL) {
				t_snprintf(token,
				           sizeof(token),
				           "<%.*s>",
				           (int)(e - tokp),
				           tokp);
				Check(do_unlock(&c, "/cap11.txt", token, &r)
				      && r.status == 204);
				Check(do_put(&c, "/cap11.txt", NULL, "free", &r)
				      && r.status == 200);
				/* The old token no longer matches anything. */
				Check(do_unlock(&c, "/cap11.txt", token, &r)
				      && r.status != 204);
			}
		}
	}

	srv_stop(&s);
}
