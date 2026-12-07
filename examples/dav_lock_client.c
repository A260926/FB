/* Example: a minimal WebDAV client interaction with CivetWeb exclusive
 * write locks.
 *
 * This is not a full client library; it demonstrates the exact request/response
 * exchange an editor client uses:
 *
 *   1. GET the file (readable even while locked).
 *   2. LOCK the file at Depth 0 and receive a Lock-Token.
 *   3. PUT the new content, echoing the token in an If header.
 *   4. UNLOCK the file with the Lock-Token.
 *
 * Every request is authenticated with HTTP digest (the same credentials as
 * task_support/baseline.c uses).  Build and run:
 *
 *   cc -std=c11 -D_DEFAULT_SOURCE -pthread -Iinclude examples/dav_lock_client.c \
 *      src/civetweb.c -lm -o dav_lock_client
 *   ./dav_lock_client http://127.0.0.1:8080 alice secret /notes.txt "new text"
 *
 * The client uses the public CivetWeb client API (mg_download), so the
 * server side may be a separate process.
 */

#include "civetweb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct reply {
	int status;
	char body[16384];
	size_t body_len;
	char lock_token[256];
	char nonce[128];
};

static void die(const char *what)
{
	fprintf(stderr, "error: %s\n", what);
	exit(1);
}

static int send_request(const char *host,
                        int port,
                        const char *method,
                        const char *uri,
                        const char *headers,
                        const char *body,
                        const char *authorization,
                        struct reply *r)
{
	char err[256];
	struct mg_connection *conn;
	const struct mg_response_info *info;
	const char *h;
	int n;
	size_t used = 0;

	memset(r, 0, sizeof(*r));

	conn = mg_download(host,
	                   port,
	                   0,
	                   err,
	                   sizeof(err),
	                   "%s %s HTTP/1.1\r\n"
	                   "Host: %s:%d\r\n"
	                   "Connection: close\r\n"
	                   "Content-Length: %lu\r\n"
	                   "%s%s\r\n%s",
	                   method,
	                   uri,
	                   host,
	                   port,
	                   (unsigned long)strlen(body ? body : ""),
	                   headers ? headers : "",
	                   authorization ? authorization : "",
	                   body ? body : "");
	if (conn == NULL) {
		fprintf(stderr, "connect failed: %s\n", err);
		return 0;
	}
	info = mg_get_response_info(conn);
	if (info == NULL) {
		mg_close_connection(conn);
		return 0;
	}
	r->status = info->status_code;

	h = mg_get_header(conn, "Lock-Token");
	if (h != NULL) {
		snprintf(r->lock_token, sizeof(r->lock_token), "%s", h);
	}
	h = mg_get_header(conn, "WWW-Authenticate");
	if (h != NULL) {
		const char *p = strstr(h, "nonce=\"");
		if (p != NULL) {
			const char *e;
			p += 7;
			e = strchr(p, '"');
			if (e != NULL) {
				size_t len = (size_t)(e - p);
				if (len >= sizeof(r->nonce)) {
					len = sizeof(r->nonce) - 1;
				}
				memcpy(r->nonce, p, len);
				r->nonce[len] = 0;
			}
		}
	}

	while ((n = mg_read(conn, r->body + used, sizeof(r->body) - 1 - used)) > 0) {
		used += (size_t)n;
		if (used >= sizeof(r->body) - 1) {
			break;
		}
	}
	r->body[used] = 0;
	r->body_len = used;
	mg_close_connection(conn);
	return 1;
}

static void digest_authorization(char *out,
                                 size_t outlen,
                                 const char *method,
                                 const char *uri,
                                 const char *realm,
                                 const char *user,
                                 const char *password,
                                 const char *nonce,
                                 const char *cnonce)
{
	char a1[33], a2[33], response[33];

	mg_md5(a1, user, ":", realm, ":", password, NULL);
	mg_md5(a2, method, ":", uri, NULL);
	mg_md5(response, a1, ":", nonce, ":00000001:", cnonce, ":auth:", a2, NULL);
	snprintf(out,
	         outlen,
	         "Authorization: Digest username=\"%s\", realm=\"%s\", "
	         "nonce=\"%s\", uri=\"%s\", qop=auth, nc=00000001, "
	         "cnonce=\"%s\", response=\"%s\"\r\n",
	         user,
	         realm,
	         nonce,
	         uri,
	         cnonce,
	         response);
}

/* One authenticated request; handles the 401 digest challenge if needed. */
static int transaction(const char *host,
                       int port,
                       const char *method,
                       const char *uri,
                       const char *headers,
                       const char *body,
                       const char *realm,
                       const char *user,
                       const char *password,
                       struct reply *r)
{
	char authorization[1024];

	if (!send_request(host, port, method, uri, headers, body, "", r)) {
		return 0;
	}
	if (r->status == 401) {
		if (r->nonce[0] == 0) {
			fprintf(stderr, "server did not send a digest nonce\n");
			return 0;
		}
		digest_authorization(authorization,
		                     sizeof(authorization),
		                     method,
		                     uri,
		                     realm,
		                     user,
		                     password,
		                     r->nonce,
		                     "dav-example");
		if (!send_request(host,
		                  port,
		                  method,
		                  uri,
		                  headers,
		                  body,
		                  authorization,
		                  r)) {
			return 0;
		}
	}
	return 1;
}

/* Parse "http://host:port" into host name and port. */
static void parse_server(const char *url, char *host, size_t hostlen, int *port)
{
	const char *p = strstr(url, "://");
	const char *end;
	const char *colon;

	if (p == NULL) {
		die("URL must start with http://");
	}
	p += 3;
	end = strchr(p, '/');
	if (end == NULL) {
		end = p + strlen(p);
	}
	colon = strchr(p, ':');
	if ((colon != NULL) && (colon < end)) {
		size_t len = (size_t)(colon - p);
		if (len >= hostlen) {
			die("host name too long");
		}
		memcpy(host, p, len);
		host[len] = 0;
		*port = atoi(colon + 1);
	} else {
		size_t len = (size_t)(end - p);
		if (len >= hostlen) {
			die("host name too long");
		}
		memcpy(host, p, len);
		host[len] = 0;
		*port = 80;
	}
}

int main(int argc, char **argv)
{
	const char *url;
	const char *realm = "test.local";
	const char *user;
	const char *password;
	const char *uri;
	const char *content;
	char host[256];
	int port;
	char method_path[1024];
	struct reply r;
	char if_header[512];
	static const char lockinfo[] =
	    "<d:lockinfo xmlns:d=\"DAV:\">"
	    "<d:lockscope><d:exclusive/></d:lockscope>"
	    "<d:locktype><d:write/></d:locktype>"
	    "<d:owner><d:href>editor-client</d:href></d:owner>"
	    "</d:lockinfo>";

	if (argc < 6) {
		fprintf(stderr,
		        "usage: %s http://host:port user password uri [content]\n",
		        argv[0]);
		return 2;
	}
	url = argv[1];
	user = argv[2];
	password = argv[3];
	uri = argv[4];
	content = (argc > 5) ? argv[5] : "updated by the WebDAV client\n";

	parse_server(url, host, sizeof(host), &port);
	snprintf(method_path, sizeof(method_path), "%s", uri);

	if (mg_init_library(0) != 0) {
		die("mg_init_library failed");
	}

	/* 1. Read the file.  GET is never blocked by a write lock. */
	if (!transaction(host, port, "GET", uri, "", "", realm, user, password, &r)) {
		die("GET failed");
	}
	printf("GET %s -> %d (%lu bytes)\n", uri, r.status, (unsigned long)r.body_len);

	/* 2. Take an exclusive write lock.  Omitting Depth means infinity; most
	 * editors use Depth: 0 for a file. */
	if (!transaction(host,
	                 port,
	                 "LOCK",
	                 uri,
	                 "Depth: 0\r\n"
	                 "Timeout: Second-30\r\n"
	                 "Content-Type: application/xml; charset=utf-8\r\n",
	                 lockinfo,
	                 realm,
	                 user,
	                 password,
	                 &r)
	    || (r.status != 200) || (r.lock_token[0] == 0)) {
		die("LOCK failed (already locked by another client?)");
	}
	printf("LOCK %s -> %d token=%s\n", uri, r.status, r.lock_token);

	/* 3. Write the new content, proving ownership of the lock with the
	 * token in an untagged If list for this resource. */
	snprintf(if_header,
	         sizeof(if_header),
	         "If: (%s)\r\n",
	         r.lock_token);
	if (!transaction(host,
	                 port,
	                 "PUT",
	                 uri,
	                 if_header,
	                 content,
	                 realm,
	                 user,
	                 password,
	                 &r)
	    || (r.status != 200 && r.status != 201 && r.status != 204)) {
		die("PUT failed");
	}
	printf("PUT %s -> %d\n", uri, r.status);

	/* 4. Release the lock with the same Lock-Token at the lock root. */
	{
		char unlock_headers[512];
		snprintf(unlock_headers,
		         sizeof(unlock_headers),
		         "Lock-Token: %s\r\n",
		         r.lock_token);
		if (!transaction(host,
		                 port,
		                 "UNLOCK",
		                 uri,
		                 unlock_headers,
		                 "",
		                 realm,
		                 user,
		                 password,
		                 &r)
		    || (r.status != 204)) {
			die("UNLOCK failed");
		}
	}
	printf("UNLOCK %s -> %d\n", uri, r.status);

	(void)mg_exit_library();
	return 0;
}
