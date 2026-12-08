/*
 * saxpos: stream an XML file through the push parser and print every
 * SAX event together with the parser position (line:col @byte offset).
 *
 * Usage: saxpos [-c SIZE | -r SEED] [-q] FILE
 *
 *   -c SIZE   feed the document in fixed chunks of SIZE bytes
 *   -r SEED   feed the document in pseudo-random chunks of 1..64 bytes
 *   -q        do not print events, only a summary line with a digest
 *
 * Without -c/-r the file is fed in 64 KiB chunks.  Adjacent character
 * data callbacks are merged into one TEXT record, so the output is meant
 * to be identical no matter how the input is split.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libxml/parser.h>
#include <libxml/parserInternals.h>
#include <libxml/xmlerror.h>

typedef struct {
    xmlParserCtxtPtr ctxt;
    int quiet;
    unsigned long long digest;
    unsigned long events;
    /* pending merged text */
    size_t textLen;
    unsigned long long textHash;
    int textPending;
} SaxState;

static SaxState state;

static void
mix(const char *s, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) {
        state.digest ^= (unsigned char) s[i];
        state.digest *= 1099511628211ULL;
    }
}

static void
emit(const char *line) {
    size_t len = strlen(line);
    mix(line, len);
    mix("\n", 1);
    state.events++;
    if (!state.quiet)
        fputs(line, stdout), fputc('\n', stdout);
}

static void
flushText(void) {
    char buf[96];
    if (!state.textPending)
        return;
    snprintf(buf, sizeof(buf), "TEXT len=%lu h=%016llx",
             (unsigned long) state.textLen, state.textHash);
    state.textPending = 0;
    state.textLen = 0;
    state.textHash = 1469598103934665603ULL;
    emit(buf);
}

static void
event(const char *kind, const xmlChar *name) {
    char buf[512];
    xmlParserCtxtPtr ctxt = state.ctxt;

    flushText();
    snprintf(buf, sizeof(buf), "%d:%d @%ld %s %s",
             xmlSAX2GetLineNumber(ctxt), xmlSAX2GetColumnNumber(ctxt),
             xmlByteConsumed(ctxt), kind,
             name ? (const char *) name : "-");
    emit(buf);
}

static void
onStart(void *ctx, const xmlChar *localname, const xmlChar *prefix,
        const xmlChar *URI, int nb_namespaces, const xmlChar **namespaces,
        int nb_attributes, int nb_defaulted, const xmlChar **attributes) {
    (void) ctx; (void) prefix; (void) URI; (void) nb_namespaces;
    (void) namespaces; (void) nb_attributes; (void) nb_defaulted;
    (void) attributes;
    event("START", localname);
}

static void
onEnd(void *ctx, const xmlChar *localname, const xmlChar *prefix,
      const xmlChar *URI) {
    (void) ctx; (void) prefix; (void) URI;
    event("END", localname);
}

static void
onChars(void *ctx, const xmlChar *ch, int len) {
    int i;
    (void) ctx;
    if (!state.textPending) {
        state.textPending = 1;
        state.textLen = 0;
        state.textHash = 1469598103934665603ULL;
    }
    for (i = 0; i < len; i++) {
        state.textHash ^= ch[i];
        state.textHash *= 1099511628211ULL;
    }
    state.textLen += len;
}

static void
onComment(void *ctx, const xmlChar *value) {
    (void) ctx; (void) value;
    event("COMMENT", NULL);
}

static void
onPI(void *ctx, const xmlChar *target, const xmlChar *data) {
    (void) ctx; (void) data;
    event("PI", target);
}

static void
onError(void *ctx, const xmlError *err) {
    char buf[128];
    (void) ctx;
    flushText();
    snprintf(buf, sizeof(buf), "%d:%d ERROR %d", err->line, err->int2,
             err->code);
    emit(buf);
}

static unsigned long rngState;

static size_t
nextChunk(void) {
    rngState = rngState * 6364136223846793005ULL + 1442695040888963407ULL;
    return 1 + (size_t) ((rngState >> 33) % 64);
}

int
main(int argc, char **argv) {
    xmlSAXHandler sax;
    FILE *fp;
    const char *path = NULL;
    size_t fixed = 65536;
    int randomMode = 0;
    char *buf;
    size_t bufSize = 65536;
    int i;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-c") && i + 1 < argc) {
            fixed = strtoul(argv[++i], NULL, 10);
            if (fixed == 0) fixed = 1;
        } else if (!strcmp(argv[i], "-r") && i + 1 < argc) {
            randomMode = 1;
            rngState = strtoul(argv[++i], NULL, 10) * 2654435761UL + 1;
        } else if (!strcmp(argv[i], "-q")) {
            state.quiet = 1;
        } else {
            path = argv[i];
        }
    }
    if (path == NULL) {
        fprintf(stderr, "usage: saxpos [-c SIZE | -r SEED] [-q] FILE\n");
        return 2;
    }
    fp = fopen(path, "rb");
    if (fp == NULL) {
        perror(path);
        return 2;
    }
    if (fixed > bufSize)
        bufSize = fixed;
    buf = malloc(bufSize);

    memset(&sax, 0, sizeof(sax));
    sax.initialized = XML_SAX2_MAGIC;
    sax.startElementNs = onStart;
    sax.endElementNs = onEnd;
    sax.characters = onChars;
    sax.cdataBlock = onChars;
    sax.comment = onComment;
    sax.processingInstruction = onPI;
    sax.serror = onError;

    state.digest = 1469598103934665603ULL;
    state.ctxt = xmlCreatePushParserCtxt(&sax, NULL, NULL, 0, path);
    if (state.ctxt == NULL) {
        fprintf(stderr, "cannot create parser\n");
        return 2;
    }
    xmlCtxtUseOptions(state.ctxt, XML_PARSE_HUGE | XML_PARSE_NONET);

    for (;;) {
        size_t want = randomMode ? nextChunk() : fixed;
        size_t got = fread(buf, 1, want, fp);
        if (got == 0)
            break;
        xmlParseChunk(state.ctxt, buf, (int) got, 0);
    }
    xmlParseChunk(state.ctxt, NULL, 0, 1);
    flushText();
    {
        char line[96];
        snprintf(line, sizeof(line), "EOF @%ld", xmlByteConsumed(state.ctxt));
        emit(line);
    }
    printf("events=%lu digest=%016llx\n", state.events, state.digest);

    xmlFreeParserCtxt(state.ctxt);
    fclose(fp);
    free(buf);
    return 0;
}
