/* Based on node-formidable by Felix Geisendörfer
 * Igor Afonov - afonov@gmail.com - 2012
 * MIT License - http://www.opensource.org/licenses/mit-license.php
 */

#include "multipart_parser.h"

#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static void multipart_log(const char * format, ...)
{
#ifdef DEBUG_MULTIPART
    va_list args;
    va_start(args, format);

    fprintf(stderr, "[HTTP_MULTIPART_PARSER] %s:%d: ", __FILE__, __LINE__);
    vfprintf(stderr, format, args);
    fprintf(stderr, "\n");
    va_end(args);
#else
    (void)format;
#endif
}

#define NOTIFY_CB(FOR)                                                 \
do {                                                                   \
  if (p->settings->on_##FOR) {                                         \
    if (p->settings->on_##FOR(p) != 0) {                               \
      return i;                                                        \
    }                                                                  \
  }                                                                    \
} while (0)

#define EMIT_DATA_CB(FOR, ptr, len)                                    \
do {                                                                   \
  if (p->settings->on_##FOR) {                                         \
    if (p->settings->on_##FOR(p, ptr, len) != 0) {                     \
      return i;                                                        \
    }                                                                  \
  }                                                                    \
} while (0)


#define LF 10
#define CR 13

struct multipart_parser {
  void * data;

  size_t index;
  size_t boundary_length;

  unsigned char state;

  const multipart_parser_settings* settings;

  /*
   * The full in-body delimiter: CR LF followed by the caller-supplied
   * boundary (which already carries its leading "--"). Length delim_length.
   */
  char* delim;
  size_t delim_length;

  /* KMP failure function for delim, and the live prefix match length. */
  size_t* fail;
  size_t match;

  /*
   * Bytes carried between execute() calls while streaming part data.
   * Holds exactly the trailing delimiter prefix (at most delim_length - 1
   * bytes) that may still grow into a full delimiter once more data
   * arrives, plus the next caller chunk spliced onto it. A carried byte is
   * never emitted as data until it falls out of the live prefix, so every
   * input byte is scanned a constant number of times.
   */
  char* buf;
  size_t buf_len;
  size_t buf_cap;

  char multipart_boundary[1];
};

enum state {
  s_uninitialized = 1,
  s_start,
  s_start_boundary,
  s_header_field_start,
  s_header_field,
  s_headers_almost_done,
  s_header_value_start,
  s_header_value,
  s_header_value_almost_done,
  s_part_data_start,
  s_part_data,
  s_part_data_almost_end,
  s_part_data_end,
  s_part_data_final_hyphen,
  s_end
};

multipart_parser* multipart_parser_init
    (const char *boundary, const multipart_parser_settings* settings) {
  size_t bl = strlen(boundary);
  size_t m = bl + 2; /* CR LF plus the boundary (boundary already has "--") */
  size_t k, j;
  multipart_parser* p = malloc(sizeof(multipart_parser) + bl + 1);
  if (p == NULL) {
    return NULL;
  }

  strcpy(p->multipart_boundary, boundary);
  p->boundary_length = bl;

  p->delim = malloc(m + 1);
  p->fail = malloc(m * sizeof(size_t));
  if (p->delim == NULL || p->fail == NULL) {
    free(p->delim);
    free(p->fail);
    free(p);
    return NULL;
  }
  p->delim[0] = CR;
  p->delim[1] = LF;
  memcpy(p->delim + 2, boundary, bl + 1);
  p->delim_length = m;

  /* Build the KMP prefix (failure) function for the delimiter. */
  p->fail[0] = 0;
  j = 0;
  for (k = 1; k < m; k++) {
    while (j > 0 && p->delim[k] != p->delim[j]) {
      j = p->fail[j - 1];
    }
    if (p->delim[k] == p->delim[j]) {
      j++;
    }
    p->fail[k] = j;
  }

  p->match = 0;
  p->buf = NULL;
  p->buf_len = 0;
  p->buf_cap = 0;

  p->index = 0;
  p->state = s_start;
  p->settings = settings;
  p->data = NULL;

  return p;
}

void multipart_parser_free(multipart_parser* p) {
  free(p->buf);
  free(p->fail);
  free(p->delim);
  free(p);
}

static int buf_ensure(multipart_parser* p, size_t need) {
  if (need > p->buf_cap) {
    size_t cap = p->buf_cap ? p->buf_cap : 16;
    char *nw;
    while (cap < need) {
      cap *= 2;
    }
    nw = realloc(p->buf, cap);
    if (nw == NULL) {
      return -1;
    }
    p->buf = nw;
    p->buf_cap = cap;
  }
  return 0;
}

void multipart_parser_set_data(multipart_parser *p, void *data) {
    p->data = data;
}

void *multipart_parser_get_data(multipart_parser *p) {
    return p->data;
}

/*
 * Runs the state machine over one contiguous buffer. On return all bytes
 * are consumed except a possible part-data lookbehind tail, which this
 * function parks in p->buf itself. A return value smaller than len only
 * happens when a callback aborts processing.
 */
static size_t multipart_parser_run(multipart_parser* p,
                                   const char *buf, size_t len) {
  size_t i = 0;
  size_t mark = 0;
  char c, cl;
  int is_last = 0;

  while(i < len) {
    c = buf[i];
    is_last = (i == (len - 1));
    switch (p->state) {
      case s_start:
        multipart_log("s_start");
        p->index = 0;
        p->state = s_start_boundary;

      /* fallthrough */
      case s_start_boundary:
        multipart_log("s_start_boundary");
        if (p->index == p->boundary_length) {
          if (c != CR) {
            return i;
          }
          p->index++;
          break;
        } else if (p->index == (p->boundary_length + 1)) {
          if (c != LF) {
            return i;
          }
          p->index = 0;
          NOTIFY_CB(part_data_begin);
          p->state = s_header_field_start;
          break;
        }
        if (c != p->multipart_boundary[p->index]) {
          return i;
        }
        p->index++;
        break;

      case s_header_field_start:
        multipart_log("s_header_field_start");
        mark = i;
        p->state = s_header_field;

      /* fallthrough */
      case s_header_field:
        multipart_log("s_header_field");
        if (c == CR) {
          p->state = s_headers_almost_done;
          break;
        }

        if (c == ':') {
          EMIT_DATA_CB(header_field, buf + mark, i - mark);
          p->state = s_header_value_start;
          break;
        }

        cl = tolower((unsigned char)c);
        if ((c != '-') && (cl < 'a' || cl > 'z')) {
          multipart_log("invalid character in header name");
          return i;
        }
        if (is_last)
            EMIT_DATA_CB(header_field, buf + mark, (i - mark) + 1);
        break;

      case s_headers_almost_done:
        multipart_log("s_headers_almost_done");
        if (c != LF) {
          return i;
        }

        p->state = s_part_data_start;
        break;

      case s_header_value_start:
        multipart_log("s_header_value_start");
        if (c == ' ') {
          break;
        }

        mark = i;
        p->state = s_header_value;

      /* fallthrough */
      case s_header_value:
        multipart_log("s_header_value");
        if (c == CR) {
          EMIT_DATA_CB(header_value, buf + mark, i - mark);
          p->state = s_header_value_almost_done;
          break;
        }
        if (is_last)
            EMIT_DATA_CB(header_value, buf + mark, (i - mark) + 1);
        break;

      case s_header_value_almost_done:
        multipart_log("s_header_value_almost_done");
        if (c != LF) {
          return i;
        }
        p->state = s_header_field_start;
        break;

      case s_part_data_start:
        multipart_log("s_part_data_start");
        NOTIFY_CB(headers_complete);
        p->state = s_part_data;

      /* fallthrough */
      case s_part_data: {
        /*
         * Streaming KMP match for the delimiter. p->match is the length of
         * the delimiter prefix that the bytes seen so far end with. Only
         * those prefix bytes are withheld; the moment a byte leaves the
         * live prefix it is confirmed part data. This stays correct for any
         * chunking because a prefix split across reads is simply re-scanned
         * after the read is spliced back together in execute().
         */
        const size_t m = p->delim_length;
        const size_t region = i;
        size_t q = p->match;
        size_t k;

        for (k = i; k < len; k++) {
          char ch = buf[k];
          while (q > 0 && ch != p->delim[q]) {
            q = p->fail[q - 1];
          }
          if (ch == p->delim[q]) {
            q++;
            if (q == m) {
              size_t dpos = k + 1 - m; /* start index of delimiter in buf */
              if (dpos > region) {
                EMIT_DATA_CB(part_data, buf + region, dpos - region);
              }
              p->match = 0;
              p->buf_len = 0;
              NOTIFY_CB(part_data_end);
              p->state = s_part_data_almost_end;
              i = k + 1; /* first byte after the delimiter */
              goto next_iteration;
            }
          }
        }

        /*
         * No complete delimiter. The final q bytes form the live prefix and
         * are parked for the next call; the bytes before them are data.
         */
        {
          size_t data_end = len - q;
          if (data_end > region) {
            EMIT_DATA_CB(part_data, buf + region, data_end - region);
          }
          if (q > 0) {
            if (buf_ensure(p, q) != 0) {
              return i;
            }
            /* memmove: on the spliced slow path buf may alias p->buf */
            memmove(p->buf, buf + data_end, q);
          }
          p->buf_len = q;
          p->match = q;
          return len;
        }
      }

      case s_part_data_almost_end:
        multipart_log("s_part_data_almost_end");
        if (c == '-') {
            p->state = s_part_data_final_hyphen;
            break;
        }
        if (c == CR) {
            p->state = s_part_data_end;
            break;
        }
        return i;

      case s_part_data_final_hyphen:
        multipart_log("s_part_data_final_hyphen");
        if (c == '-') {
            NOTIFY_CB(body_end);
            p->state = s_end;
            break;
        }
        return i;

      case s_part_data_end:
        multipart_log("s_part_data_end");
        if (c == LF) {
            p->state = s_header_field_start;
            NOTIFY_CB(part_data_begin);
            break;
        }
        return i;

      case s_end:
        multipart_log("s_end: %02X", (int) c);
        break;

      default:
        multipart_log("Multipart parser unrecoverable error");
        return 0;
    }
    ++ i;
next_iteration:
    ;
  }

  return len;
}

size_t multipart_parser_execute(multipart_parser* p, const char *buf, size_t len) {
  /*
   * Fast path: nothing carried over, parse the caller's buffer in place.
   * The run function parks a part-data lookbehind tail in p->buf itself.
   */
  if (p->buf_len == 0) {
    return multipart_parser_run(p, buf, len);
  }

  /*
   * Slow path: splice the carried delimiter prefix and the new chunk into
   * one contiguous buffer so a delimiter split across reads is found. The
   * KMP scan restarts from match 0 over the spliced bytes; carried bytes are
   * few (at most delim_length - 1) and were never emitted, so re-scanning
   * them neither duplicates nor loses data.
   */
  {
    size_t old = p->buf_len;
    size_t total = old + len;
    size_t r;

    if (buf_ensure(p, total) != 0) {
      return 0;
    }
    memcpy(p->buf + old, buf, len);

    p->buf_len = 0; /* run() re-parks a tail when it stops in part data */
    p->match = 0;
    r = multipart_parser_run(p, p->buf, total);

    if (r == total) {
      /* all caller bytes accounted; buf_len holds a new tail, if any */
      return len;
    }

    /* callback aborted: keep the unconsumed staged bytes for the caller */
    if (total > r) {
      memmove(p->buf, p->buf + r, total - r);
    }
    p->buf_len = total - r;
    return r >= old ? r - old : 0;
  }
}
