//
// Stream an XML document through the SAX loader and print the events.
//
// Usage: xmlstream [--chunk N | --random SEED[:MAX]] [--digest] file.xml
//
// The read callback hands the parser at most one "arrival" at a time, the
// same way a socket or pipe would: --chunk N delivers fixed N-byte arrivals,
// --random SEED[:MAX] delivers arrivals of 1..MAX bytes (default MAX 16).
// Without either option every read is satisfied in full.
//

#include "../mxml.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>


typedef struct
{
  FILE		*fp;			// Input file
  size_t	chunk;			// Fixed arrival size, 0 = unlimited
  unsigned	maxrand;		// Random arrival maximum, 0 = off
  uint64_t	rng;			// Random state
  size_t	left;			// Bytes left in the current arrival
} feed_t;

typedef struct
{
  int		print;			// Print every event?
  unsigned long	events;			// Number of events
  uint64_t	hash;			// FNV-1a over the event stream
} sink_t;


static uint64_t
next_rand(feed_t *f)
{
  f->rng ^= f->rng << 13;
  f->rng ^= f->rng >> 7;
  f->rng ^= f->rng << 17;
  return (f->rng);
}


static size_t
feed_cb(feed_t *f, void *buffer, size_t bytes)
{
  if (f->chunk == 0 && f->maxrand == 0)
    return (fread(buffer, 1, bytes, f->fp));

  if (f->left == 0)
    f->left = f->maxrand ? 1 + (size_t)(next_rand(f) % f->maxrand) : f->chunk;

  if (bytes > f->left)
    bytes = f->left;

  bytes = fread(buffer, 1, bytes, f->fp);
  f->left -= bytes;

  return (bytes);
}


static void
emit(sink_t *s, const char *kind, const char *a, const char *b)
{
  const char	*parts[3] = { kind, a ? a : "", b ? b : "" };
  int		i;

  for (i = 0; i < 3; i ++)
  {
    const unsigned char *p;

    for (p = (const unsigned char *)parts[i]; *p; p ++)
      s->hash = (s->hash ^ *p) * 1099511628211ULL;
    s->hash = (s->hash ^ 0xff) * 1099511628211ULL;
  }

  s->events ++;

  if (s->print)
    printf("%s %s%s%s\n", kind, a ? a : "", b ? " " : "", b ? b : "");
}


static bool
sax_cb(sink_t *s, mxml_node_t *node, mxml_sax_event_t event)
{
  switch (event)
  {
    case MXML_SAX_EVENT_ELEMENT_OPEN :
        {
          size_t	i, count = mxmlElementGetAttrCount(node);
          const char	*name, *value;

          emit(s, "open", mxmlGetElement(node), NULL);
          for (i = 0; i < count; i ++)
          {
            value = mxmlElementGetAttrByIndex(node, i, &name);
            emit(s, "attr", name, value);
          }
        }
        break;
    case MXML_SAX_EVENT_ELEMENT_CLOSE :
        emit(s, "close", mxmlGetElement(node), NULL);
        break;
    case MXML_SAX_EVENT_DATA :
        emit(s, "data", mxmlGetOpaque(node), NULL);
        break;
    case MXML_SAX_EVENT_CDATA :
        emit(s, "cdata", mxmlGetCDATA(node), NULL);
        break;
    case MXML_SAX_EVENT_COMMENT :
        emit(s, "comment", mxmlGetComment(node), NULL);
        break;
    case MXML_SAX_EVENT_DIRECTIVE :
        emit(s, "pi", mxmlGetDirective(node), NULL);
        break;
    case MXML_SAX_EVENT_DECLARATION :
        emit(s, "decl", mxmlGetDeclaration(node), NULL);
        break;
  }

  return (true);
}


static void
error_cb(void *data, const char *message)
{
  (void)data;
  fprintf(stderr, "xmlstream: %s\n", message);
}


int
main(int argc, char *argv[])
{
  feed_t	feed;
  sink_t	sink;
  const char	*filename = NULL;
  int		i;
  mxml_options_t *options;
  mxml_node_t	*top;


  memset(&feed, 0, sizeof(feed));
  memset(&sink, 0, sizeof(sink));
  sink.print = 1;
  sink.hash  = 1469598103934665603ULL;

  for (i = 1; i < argc; i ++)
  {
    if (!strcmp(argv[i], "--chunk") && i + 1 < argc)
    {
      feed.chunk = (size_t)strtoul(argv[++ i], NULL, 10);
    }
    else if (!strcmp(argv[i], "--random") && i + 1 < argc)
    {
      char *ptr;

      feed.rng     = strtoull(argv[++ i], &ptr, 10) * 2654435761ULL + 1;
      feed.maxrand = (*ptr == ':') ? (unsigned)strtoul(ptr + 1, NULL, 10) : 16;
      if (feed.maxrand == 0)
        feed.maxrand = 1;
    }
    else if (!strcmp(argv[i], "--digest"))
    {
      sink.print = 0;
    }
    else if (argv[i][0] != '-' && !filename)
    {
      filename = argv[i];
    }
    else
    {
      fputs("Usage: xmlstream [--chunk N | --random SEED[:MAX]] [--digest] file.xml\n", stderr);
      return (2);
    }
  }

  if (!filename || (feed.fp = fopen(filename, "rb")) == NULL)
  {
    perror(filename ? filename : "xmlstream");
    return (2);
  }

  options = mxmlOptionsNew();
  mxmlOptionsSetTypeValue(options, MXML_TYPE_OPAQUE);
  mxmlOptionsSetSAXCallback(options, (mxml_sax_cb_t)sax_cb, &sink);
  mxmlOptionsSetErrorCallback(options, error_cb, NULL);

  top = mxmlLoadIO(NULL, options, (mxml_io_cb_t)feed_cb, &feed);

  printf("events=%lu digest=%016llx status=%s\n", sink.events, (unsigned long long)sink.hash, top ? "ok" : "error");

  mxmlDelete(top);
  mxmlOptionsDelete(options);
  fclose(feed.fp);

  return (top ? 0 : 1);
}
