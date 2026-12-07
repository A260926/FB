/* Contract tests for the optional XML_EntityBoundaryHandler API.
 *
 * The cases drive real parser events only; external entities are
 * served from an in-memory directory, never from the host file system
 * or the network.  Each successful document is fed whole and in 1, 7
 * and 31 byte pieces through both XML_Parse and the
 * XML_GetBuffer/XML_ParseBuffer pair; the boundary event stream must
 * be identical for every feed.
 */
#include <expat.h>
#include "task_support/check.h"
#include <stdio.h>
#include <string.h>

struct evt {
  char dir; /* '+' entering, '-' exiting */
  unsigned int depth;
  char name[48];
  char systemId[48];
};

struct sink {
  struct evt events[256];
  size_t event_count;
  struct evt alt_events[64];
  size_t alt_count;
  char text[1024];
  size_t text_used;
  int default_calls;
  int suspend_armed;
  int suspend_seen;
  int alt_in_subparser;
  int clear_handler_in_subparser;
  int loads;
  /* Boundary state observed at the moment the external loader runs. */
  size_t events_at_load;
  char load_last_name[48];
  char load_last_dir;
  XML_Parser parser;
  const char *stop_name;
};

struct mem_file {
  const char *systemId;
  const char *body;
};

/* The "memory directory" backing the external entity loader. */
static const struct mem_file memory_catalog[] = {
    {"one.xml", "<o>&leaf;</o>"},
    {"two.xml", "<t>TWO</t>"},
};

struct feed_config {
  int install_default_handler;
  int default_handler_expands;
  int arm_suspend;
  int alt_handler_in_subparser;
  int clear_handler_in_subparser;
  const char *stop_name;
};

static void
sink_init(struct sink *sink) {
  memset(sink, 0, sizeof(*sink));
}

static void
trace_render(const struct evt *events, size_t count, char *out, size_t cap) {
  size_t pos = 0;
  size_t i;
  for (i = 0; i < count; i++) {
    int written = snprintf(out + pos, cap - pos, "%c%s:%u;", events[i].dir,
                           events[i].name, events[i].depth);
    if (written < 0 || (size_t)written >= cap - pos)
      break;
    pos += (size_t)written;
  }
}

static void XMLCALL
boundary_handler(void *userData, const XML_Char *name, const XML_Char *systemId,
                 unsigned int depth, XML_Bool entering) {
  struct sink *sink = (struct sink *)userData;
  struct evt *event = &sink->events[sink->event_count++];
  event->dir = entering ? '+' : '-';
  event->depth = depth;
  snprintf(event->name, sizeof(event->name), "%s", name);
  if (systemId)
    snprintf(event->systemId, sizeof(event->systemId), "%s", systemId);
  if (sink->stop_name && entering && strcmp(name, sink->stop_name) == 0)
    XML_StopParser(sink->parser, XML_FALSE);
}

static void XMLCALL
alt_boundary_handler(void *userData, const XML_Char *name,
                     const XML_Char *systemId, unsigned int depth,
                     XML_Bool entering) {
  struct sink *sink = (struct sink *)userData;
  struct evt *event = &sink->alt_events[sink->alt_count++];
  event->dir = entering ? '+' : '-';
  event->depth = depth;
  snprintf(event->name, sizeof(event->name), "%s", name);
  if (systemId)
    snprintf(event->systemId, sizeof(event->systemId), "%s", systemId);
  (void)entering;
}

static void XMLCALL
character_handler(void *userData, const XML_Char *s, int len) {
  struct sink *sink = (struct sink *)userData;
  memcpy(sink->text + sink->text_used, s, (size_t)len);
  sink->text_used += (size_t)len;
  sink->text[sink->text_used] = '\0';
  /* Suspend on the first character delivered while at least one entity
     is still open, so resume must preserve that open expansion. */
  if (sink->suspend_armed && sink->event_count > 0) {
    sink->suspend_armed = 0;
    if (XML_StopParser(sink->parser, XML_TRUE) == XML_STATUS_OK)
      sink->suspend_seen = 1;
  }
}

static void XMLCALL
default_handler(void *userData, const XML_Char *s, int len) {
  struct sink *sink = (struct sink *)userData;
  sink->default_calls++;
  (void)s;
  (void)len;
}

static int XMLCALL
external_loader(XML_Parser parser, const XML_Char *context,
                const XML_Char *base, const XML_Char *systemId,
                const XML_Char *publicId) {
  const char *body = NULL;
  size_t i;
  XML_Parser sub;
  int ok;
  struct sink *sink;
  (void)base;
  (void)publicId;
  sink = (struct sink *)XML_GetUserData(parser);
  sink->loads++;
  for (i = 0; i < sizeof(memory_catalog) / sizeof(memory_catalog[0]); i++) {
    if (strcmp(systemId, memory_catalog[i].systemId) == 0) {
      body = memory_catalog[i].body;
      break;
    }
  }
  if (! body)
    return 0;
  sub = XML_ExternalEntityParserCreate(parser, context, NULL);
  if (! sub)
    return 0;
  /* The entering notification must already have been delivered before
     the external loader runs for this entity. */
  sink->events_at_load = sink->event_count;
  if (sink->event_count > 0) {
    sink->load_last_dir = sink->events[sink->event_count - 1].dir;
    snprintf(sink->load_last_name, sizeof(sink->load_last_name), "%s",
             sink->events[sink->event_count - 1].name);
  }
  if (sink->alt_in_subparser)
    XML_SetEntityBoundaryHandler(sub, alt_boundary_handler);
  if (sink->clear_handler_in_subparser)
    XML_SetEntityBoundaryHandler(sub, NULL);
  ok = XML_Parse(sub, body, (int)strlen(body), 1) == XML_STATUS_OK;
  XML_ParserFree(sub);
  return ok;
}

static void
install_handlers(XML_Parser parser, struct sink *sink,
                 const struct feed_config *config) {
  sink->parser = parser;
  XML_SetUserData(parser, sink);
  XML_SetEntityBoundaryHandler(parser, boundary_handler);
  XML_SetCharacterDataHandler(parser, character_handler);
  XML_SetExternalEntityRefHandler(parser, external_loader);
  if (config->install_default_handler) {
    if (config->default_handler_expands)
      XML_SetDefaultHandlerExpand(parser, default_handler);
    else
      XML_SetDefaultHandler(parser, default_handler);
  }
  sink->alt_in_subparser = config->alt_handler_in_subparser;
  sink->clear_handler_in_subparser = config->clear_handler_in_subparser;
  sink->suspend_armed = config->arm_suspend;
  sink->stop_name = config->stop_name;
}

/* Feeds one document.  chunk_size 0 means the whole document at once.
 * use_buffer selects the XML_GetBuffer/XML_ParseBuffer path.  The
 * returned parser status code is stored in *error_code. */
static int
feed_document(struct sink *sink, const char *document, int use_buffer,
              size_t chunk_size, const struct feed_config *config,
              enum XML_Error *error_code) {
  XML_Parser parser = XML_ParserCreate(NULL);
  size_t len;
  size_t offset = 0;
  int failed = 0;
  if (! parser)
    return 1;
  install_handlers(parser, sink, config);
  len = strlen(document);
  while (offset < len) {
    size_t take = len - offset;
    enum XML_Status status;
    if (chunk_size != 0 && take > chunk_size)
      take = chunk_size;
    if (use_buffer) {
      void *buffer = XML_GetBuffer(parser, (int)take);
      if (! buffer) {
        failed = 1;
        break;
      }
      memcpy(buffer, document + offset, take);
      status = XML_ParseBuffer(parser, (int)take, offset + take == len);
    } else {
      status = XML_Parse(parser, document + offset, (int)take,
                         offset + take == len);
    }
    offset += take;
    while (status == XML_STATUS_SUSPENDED)
      status = XML_ResumeParser(parser);
    if (status == XML_STATUS_ERROR) {
      failed = 1;
      break;
    }
  }
  *error_code = XML_GetErrorCode(parser);
  XML_ParserFree(parser);
  sink->parser = NULL;
  return failed;
}

static const size_t chunk_sizes[] = {0, 1, 7, 31};

/* Runs every feed variant and compares the boundary trace and the
 * merged character data against the whole-document XML_Parse run. */
static int
expect_same_events_every_feed(const char *document,
                              const struct feed_config *config,
                              const char *expected_trace,
                              const char *expected_text) {
  char reference_trace[512];
  char candidate_trace[512];
  struct sink reference;
  size_t i;
  enum XML_Error error_code;
  sink_init(&reference);
  TASK_CHECK(feed_document(&reference, document, 0, 0, config, &error_code)
             == 0);
  TASK_CHECK(error_code == XML_ERROR_NONE);
  trace_render(reference.events, reference.event_count, reference_trace,
               sizeof(reference_trace));
  TASK_CHECK(strcmp(reference_trace, expected_trace) == 0);
  TASK_CHECK(strcmp(reference.text, expected_text) == 0);
  for (i = 0; i < sizeof(chunk_sizes) / sizeof(chunk_sizes[0]); i++) {
    size_t variant;
    for (variant = 0; variant < 2; variant++) {
      struct sink candidate;
      sink_init(&candidate);
      TASK_CHECK(feed_document(&candidate, document, (int)variant,
                               chunk_sizes[i], config, &error_code)
                 == 0);
      TASK_CHECK(error_code == XML_ERROR_NONE);
      trace_render(candidate.events, candidate.event_count, candidate_trace,
                   sizeof(candidate_trace));
      TASK_CHECK(strcmp(candidate_trace, reference_trace) == 0);
      TASK_CHECK(strcmp(candidate.text, reference.text) == 0);
    }
  }
  return 0;
}

/* ---------- internal group ---------- */

static int
internal_expansion_and_repeat(void) {
  /* b references a twice; a is then referenced again from root depth,
     so repeated same-name references reopen at the correct depth. */
  const char *document = "<!DOCTYPE r [<!ENTITY a 'AA'>"
                         "<!ENTITY b '&a;&a;'>]><r>&b;&a;</r>";
  const char *trace = "+b:1;+a:2;-a:2;+a:2;-a:2;-b:1;+a:1;-a:1;";
  /* A NULL parser must be a no-op. */
  XML_SetEntityBoundaryHandler(NULL, boundary_handler);
  return expect_same_events_every_feed(document,
                                       &(const struct feed_config){0}, trace,
                                       "AAAAAA");
}

static int
internal_excluded_references(void) {
  /* Predefined entities, character references, attribute value
     expansion and never-expanded declarations produce no boundary
     events; only the content reference to "used" is reported. */
  const char *document =
      "<!DOCTYPE r [<!ENTITY used 'U'><!ENTITY unused 'X'>"
      "<!ENTITY attr 'V'>]><r a=\"&attr;\">C&amp;D&#69;&used;</r>";
  const char *trace = "+used:1;-used:1;";
  return expect_same_events_every_feed(document,
                                       &(const struct feed_config){0}, trace,
                                       "C&DEU");
}

static int
internal_default_skip(void) {
  const char *document = "<!DOCTYPE r [<!ENTITY e 'SKIP'>]><r>&e;x</r>";
  struct sink skipped;
  struct sink expanded;
  char trace[128];
  enum XML_Error error_code;
  /* A plain default handler consumes the reference instead of
     expanding it, so no boundary notification is emitted. */
  sink_init(&skipped);
  TASK_CHECK(feed_document(&skipped, document, 0, 0,
                           &(const struct feed_config){
                               .install_default_handler = 1},
                           &error_code)
             == 0);
  TASK_CHECK(error_code == XML_ERROR_NONE);
  TASK_CHECK(skipped.event_count == 0);
  TASK_CHECK(skipped.default_calls > 0);
  /* XML_SetDefaultHandlerExpand keeps real expansion, so the boundary
     events must appear. */
  sink_init(&expanded);
  TASK_CHECK(feed_document(&expanded, document, 0, 0,
                           &(const struct feed_config){
                               .install_default_handler = 1,
                               .default_handler_expands = 1},
                           &error_code)
             == 0);
  TASK_CHECK(error_code == XML_ERROR_NONE);
  trace_render(expanded.events, expanded.event_count, trace, sizeof(trace));
  TASK_CHECK(strcmp(trace, "+e:1;-e:1;") == 0);
  TASK_CHECK(strcmp(expanded.text, "SKIPx") == 0);
  return 0;
}

static int
internal_parameter_entities_and_disable(void) {
  /* The parameter entity has to be expanded for "g" to exist, yet only
     the content reference to the general entity is reported. */
  const char *document =
      "<!DOCTYPE r [<!ENTITY % pe \"<!ENTITY g 'G'>\"> %pe;]><r>&g;</r>";
  XML_Parser parser = XML_ParserCreate(NULL);
  struct sink sink;
  char trace[128];
  TASK_CHECK(parser != NULL);
  TASK_CHECK(XML_SetParamEntityParsing(parser,
                                       XML_PARAM_ENTITY_PARSING_ALWAYS)
             == 1);
  sink_init(&sink);
  install_handlers(parser, &sink, &(const struct feed_config){0});
  TASK_CHECK(XML_Parse(parser, document, (int)strlen(document), 1)
             == XML_STATUS_OK);
  trace_render(sink.events, sink.event_count, trace, sizeof(trace));
  TASK_CHECK(strcmp(trace, "+g:1;-g:1;") == 0);
  TASK_CHECK(strcmp(sink.text, "G") == 0);
  XML_ParserFree(parser);
  /* A NULL handler disables the notifications altogether, while the
     expanded content is still delivered unchanged.  A fresh parser has
     to opt into parameter entity parsing again. */
  parser = XML_ParserCreate(NULL);
  TASK_CHECK(parser != NULL);
  TASK_CHECK(XML_SetParamEntityParsing(parser,
                                       XML_PARAM_ENTITY_PARSING_ALWAYS)
             == 1);
  sink_init(&sink);
  install_handlers(parser, &sink, &(const struct feed_config){0});
  XML_SetEntityBoundaryHandler(parser, NULL);
  TASK_CHECK(XML_Parse(parser, document, (int)strlen(document), 1)
             == XML_STATUS_OK);
  TASK_CHECK(sink.event_count == 0);
  TASK_CHECK(strcmp(sink.text, "G") == 0);
  XML_ParserFree(parser);
  return 0;
}

/* ---------- external group ---------- */

static int
external_chain_and_siblings(void) {
  /* Internal wrap -> external one.xml -> internal leaf, followed by a
     second, sibling external entity at root depth.  Internal entities
     report a NULL system id, external ones the declared one. */
  const char *chain =
      "<!DOCTYPE r [<!ENTITY leaf 'L'>"
      "<!ENTITY ext SYSTEM 'one.xml'>"
      "<!ENTITY wrap 'W&ext;Z'>]><r>&wrap;</r>";
  const char *chain_trace =
      "+wrap:1;+ext:2;+leaf:3;-leaf:3;-ext:2;-wrap:1;";
  const char *siblings =
      "<!DOCTYPE r [<!ENTITY leaf 'L'>"
      "<!ENTITY e1 SYSTEM 'one.xml'>"
      "<!ENTITY e2 SYSTEM 'two.xml'>]><r>&e1;&e2;</r>";
  const char *sibling_trace = "+e1:1;+leaf:2;-leaf:2;-e1:1;+e2:1;-e2:1;";
  struct sink sink;
  char trace[256];
  enum XML_Error error_code;
  TASK_CHECK(expect_same_events_every_feed(chain,
                                           &(const struct feed_config){0},
                                           chain_trace, "WLZ")
             == 0);
  TASK_CHECK(expect_same_events_every_feed(siblings,
                                           &(const struct feed_config){0},
                                           sibling_trace, "LTWO")
             == 0);
  /* Spot-check the system id payloads on the chain events. */
  sink_init(&sink);
  TASK_CHECK(feed_document(&sink, chain, 0, 0, &(const struct feed_config){0},
                           &error_code)
             == 0);
  TASK_CHECK(sink.event_count == 6);
  TASK_CHECK(strcmp(sink.events[0].name, "wrap") == 0);
  TASK_CHECK(sink.events[0].systemId[0] == '\0');
  TASK_CHECK(strcmp(sink.events[1].name, "ext") == 0);
  TASK_CHECK(strcmp(sink.events[1].systemId, "one.xml") == 0);
  TASK_CHECK(strcmp(sink.events[2].name, "leaf") == 0);
  TASK_CHECK(sink.events[2].systemId[0] == '\0');
  /* At the moment the loader for "ext" ran, its entering notification
     had to be the most recent event, ahead of any load or content. */
  TASK_CHECK(sink.events_at_load == 2);
  TASK_CHECK(sink.load_last_dir == '+');
  TASK_CHECK(strcmp(sink.load_last_name, "ext") == 0);
  trace_render(sink.events, sink.event_count, trace, sizeof(trace));
  TASK_CHECK(strcmp(trace, chain_trace) == 0);
  return 0;
}

static int
external_independent_subhandler(void) {
  /* The subparser inherits the handler at creation, then gets an
     independent one: leaf events go to the alternate handler while
     still carrying the cross-parser depth of 2. */
  const char *document =
      "<!DOCTYPE r [<!ENTITY leaf 'L'>"
      "<!ENTITY ext SYSTEM 'one.xml'>]><r>&ext;</r>";
  struct sink sink;
  char root_trace[128];
  enum XML_Error error_code;
  sink_init(&sink);
  TASK_CHECK(feed_document(&sink, document, 0, 0,
                           &(const struct feed_config){
                               .alt_handler_in_subparser = 1},
                           &error_code)
             == 0);
  TASK_CHECK(error_code == XML_ERROR_NONE);
  trace_render(sink.events, sink.event_count, root_trace,
               sizeof(root_trace));
  TASK_CHECK(strcmp(root_trace, "+ext:1;-ext:1;") == 0);
  TASK_CHECK(sink.alt_count == 2);
  TASK_CHECK(strcmp(sink.alt_events[0].name, "leaf") == 0);
  TASK_CHECK(sink.alt_events[0].dir == '+');
  TASK_CHECK(sink.alt_events[0].depth == 2);
  TASK_CHECK(sink.alt_events[1].dir == '-');
  TASK_CHECK(sink.alt_events[1].depth == 2);
  return 0;
}

static int
external_subhandler_cleared(void) {
  /* The subparser inherits the handler at creation, then clears it.
     The outer external entity must still get its balanced pair at
     depth 1, while the nested internal entity produces no event and the
     shared stack must not be corrupted. */
  const char *document =
      "<!DOCTYPE r [<!ENTITY leaf 'L'>"
      "<!ENTITY ext SYSTEM 'one.xml'>]><r>&ext;</r>";
  struct sink sink;
  char trace[128];
  enum XML_Error error_code;
  sink_init(&sink);
  TASK_CHECK(feed_document(&sink, document, 0, 7,
                           &(const struct feed_config){
                               .clear_handler_in_subparser = 1},
                           &error_code)
             == 0);
  TASK_CHECK(error_code == XML_ERROR_NONE);
  trace_render(sink.events, sink.event_count, trace, sizeof(trace));
  TASK_CHECK(strcmp(trace, "+ext:1;-ext:1;") == 0);
  TASK_CHECK(strcmp(sink.text, "L") == 0);
  return 0;
}

static int
external_load_failure(void) {
  /* A missing memory-directory entry fails the load: the entering
     notification stands, but no success exit is fabricated and the
     surrounding internal entity stays open. */
  const char *document =
      "<!DOCTYPE r [<!ENTITY bad SYSTEM 'missing.xml'>"
      "<!ENTITY w 'A&bad;B'>]><r>&w;</r>";
  struct sink sink;
  enum XML_Error error_code;
  sink_init(&sink);
  TASK_CHECK(feed_document(&sink, document, 0, 1,
                           &(const struct feed_config){0}, &error_code)
             != 0);
  TASK_CHECK(error_code == XML_ERROR_EXTERNAL_ENTITY_HANDLING);
  TASK_CHECK(sink.event_count == 2);
  TASK_CHECK(strcmp(sink.events[0].name, "w") == 0);
  TASK_CHECK(sink.events[0].dir == '+');
  TASK_CHECK(strcmp(sink.events[1].name, "bad") == 0);
  TASK_CHECK(sink.events[1].dir == '+');
  TASK_CHECK(strcmp(sink.text, "A") == 0);
  return 0;
}

/* ---------- resume group ---------- */

static int
resume_suspend_in_character_handler(void) {
  /* A resumable stop from a character data callback keeps the opened
     entities open; resuming must not re-enter them or exit early, and
     every feed variant must end with the same balanced event stream. */
  const char *document =
      "<!DOCTYPE r [<!ENTITY a 'AA'>"
      "<!ENTITY b 'B&a;C'>]><r>X&b;Y</r>";
  const char *trace = "+b:1;+a:2;-a:2;-b:1;";
  size_t i;
  for (i = 0; i < sizeof(chunk_sizes) / sizeof(chunk_sizes[0]); i++) {
    size_t variant;
    for (variant = 0; variant < 2; variant++) {
      struct sink sink;
      char candidate_trace[256];
      enum XML_Error error_code;
      sink_init(&sink);
      TASK_CHECK(feed_document(&sink, document, (int)variant, chunk_sizes[i],
                               &(const struct feed_config){
                                   .arm_suspend = 1},
                               &error_code)
                 == 0);
      TASK_CHECK(error_code == XML_ERROR_NONE);
      TASK_CHECK(sink.suspend_seen == 1);
      trace_render(sink.events, sink.event_count, candidate_trace,
                   sizeof(candidate_trace));
      TASK_CHECK(strcmp(candidate_trace, trace) == 0);
      TASK_CHECK(strcmp(sink.text, "XBAACY") == 0);
    }
  }
  return 0;
}

static int
resume_nonresumable_stop_then_reset(void) {
  /* A non-resumable stop inside an entering boundary notification must
     prevent the entity's content and its external load from running;
     reset then clears handler and expansion state for a new document. */
  const char *document =
      "<!DOCTYPE r [<!ENTITY halt 'HALT'>"
      "<!ENTITY w 'A&halt;B'>]><r>&w;</r>";
  const char *fresh_document =
      "<!DOCTYPE r [<!ENTITY e 'OK'>]><r>&e;</r>";
  XML_Parser parser = XML_ParserCreate(NULL);
  struct sink sink;
  enum XML_Status status;
  TASK_CHECK(parser != NULL);
  sink_init(&sink);
  install_handlers(parser, &sink,
                   &(const struct feed_config){.stop_name = "halt"});
  status = XML_Parse(parser, document, (int)strlen(document), 1);
  TASK_CHECK(status == XML_STATUS_ERROR);
  TASK_CHECK(XML_GetErrorCode(parser) == XML_ERROR_ABORTED);
  TASK_CHECK(sink.event_count == 2);
  TASK_CHECK(sink.events[0].dir == '+' && strcmp(sink.events[0].name, "w")
                                          == 0);
  TASK_CHECK(sink.events[1].dir == '+' && strcmp(sink.events[1].name, "halt")
                                          == 0);
  /* Nothing after the entering notification of "halt" leaked out. */
  TASK_CHECK(strcmp(sink.text, "A") == 0);
  /* Reset must succeed and leave no residual expansion state behind. */
  TASK_CHECK(XML_ParserReset(parser, NULL) == XML_TRUE);
  sink_init(&sink);
  /* Reset clears the handler too: without re-registering, the new
     document must produce no boundary events at all. */
  XML_SetUserData(parser, &sink);
  XML_SetCharacterDataHandler(parser, character_handler);
  status = XML_Parse(parser, fresh_document, (int)strlen(fresh_document), 1);
  TASK_CHECK(status == XML_STATUS_OK);
  TASK_CHECK(sink.event_count == 0);
  TASK_CHECK(strcmp(sink.text, "OK") == 0);
  /* A second reset then re-registering the handler restores
     notifications from depth 1 on the next document. */
  TASK_CHECK(XML_ParserReset(parser, NULL) == XML_TRUE);
  sink_init(&sink);
  install_handlers(parser, &sink, &(const struct feed_config){0});
  status = XML_Parse(parser, fresh_document, (int)strlen(fresh_document), 1);
  TASK_CHECK(status == XML_STATUS_OK);
  TASK_CHECK(sink.event_count == 2);
  TASK_CHECK(sink.events[0].depth == 1 && sink.events[0].dir == '+');
  TASK_CHECK(sink.events[1].depth == 1 && sink.events[1].dir == '-');
  XML_ParserFree(parser);
  return 0;
}

static int
resume_stop_blocks_external_load(void) {
  /* A non-resumable stop in the entering notification of an external
     entity must keep the external loader (and hence its content) from
     running at all, and must not fabricate an exiting event. */
  const char *document =
      "<!DOCTYPE r [<!ENTITY blocked SYSTEM 'one.xml'>]><r>&blocked;</r>";
  XML_Parser parser = XML_ParserCreate(NULL);
  struct sink sink;
  enum XML_Status status;
  TASK_CHECK(parser != NULL);
  sink_init(&sink);
  install_handlers(parser, &sink,
                   &(const struct feed_config){.stop_name = "blocked"});
  status = XML_Parse(parser, document, (int)strlen(document), 1);
  TASK_CHECK(status == XML_STATUS_ERROR);
  TASK_CHECK(XML_GetErrorCode(parser) == XML_ERROR_ABORTED);
  TASK_CHECK(sink.loads == 0);
  TASK_CHECK(sink.event_count == 1);
  TASK_CHECK(sink.events[0].dir == '+');
  TASK_CHECK(strcmp(sink.events[0].name, "blocked") == 0);
  TASK_CHECK(strcmp(sink.events[0].systemId, "one.xml") == 0);
  TASK_CHECK(sink.events[0].depth == 1);
  TASK_CHECK(sink.text_used == 0);
  XML_ParserFree(parser);
  return 0;
}

static int
resume_error_then_reset(void) {
  /* A parse error with an entity still open reports no fake exit;
     after reset a new document starts from a clean expansion stack. */
  const char *broken_document =
      "<!DOCTYPE r [<!ENTITY e 'X&undefined;'>]><r>&e;</r>";
  const char *fresh_document =
      "<!DOCTYPE r [<!ENTITY e 'OK'>]><r>&e;</r>";
  XML_Parser parser = XML_ParserCreate(NULL);
  struct sink sink;
  enum XML_Status status;
  TASK_CHECK(parser != NULL);
  sink_init(&sink);
  install_handlers(parser, &sink, &(const struct feed_config){0});
  status = XML_Parse(parser, broken_document, (int)strlen(broken_document),
                     1);
  TASK_CHECK(status == XML_STATUS_ERROR);
  TASK_CHECK(XML_GetErrorCode(parser) == XML_ERROR_UNDEFINED_ENTITY);
  TASK_CHECK(sink.event_count == 1);
  TASK_CHECK(sink.events[0].dir == '+');
  TASK_CHECK(strcmp(sink.events[0].name, "e") == 0);
  TASK_CHECK(XML_ParserReset(parser, NULL) == XML_TRUE);
  sink_init(&sink);
  install_handlers(parser, &sink, &(const struct feed_config){0});
  status = XML_Parse(parser, fresh_document, (int)strlen(fresh_document), 1);
  TASK_CHECK(status == XML_STATUS_OK);
  TASK_CHECK(sink.event_count == 2);
  TASK_CHECK(sink.events[0].dir == '+' && sink.events[0].depth == 1);
  TASK_CHECK(sink.events[1].dir == '-' && sink.events[1].depth == 1);
  TASK_CHECK(strcmp(sink.text, "OK") == 0);
  XML_ParserFree(parser);
  return 0;
}

const struct task_case task_cases[] = {
    {"internal", "expansion_and_repeat", internal_expansion_and_repeat},
    {"internal", "excluded_references", internal_excluded_references},
    {"internal", "default_skip", internal_default_skip},
    {"internal", "parameter_entities_and_disable",
     internal_parameter_entities_and_disable},
    {"external", "chain_and_siblings", external_chain_and_siblings},
    {"external", "independent_subhandler", external_independent_subhandler},
    {"external", "subhandler_cleared", external_subhandler_cleared},
    {"external", "load_failure", external_load_failure},
    {"resume", "suspend_in_character_handler",
     resume_suspend_in_character_handler},
    {"resume", "nonresumable_stop_then_reset",
     resume_nonresumable_stop_then_reset},
    {"resume", "stop_blocks_external_load",
     resume_stop_blocks_external_load},
    {"resume", "error_then_reset", resume_error_then_reset},
};

const size_t task_case_count
    = sizeof(task_cases) / sizeof(task_cases[0]);
