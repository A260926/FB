/*
 * In-memory MQTT5 PUBLISH property walk.
 *
 * This example never opens a socket and needs no broker: it builds an MQTT5
 * PUBLISH packet in a local byte buffer, parses it with mg_mqtt_parse(), and
 * walks the property section with the bounds-checked mg_mqtt_prop_next()
 * iterator. It also shows how to tell a clean end of the section apart from a
 * malformed packet, and documents how long the returned string views live.
 */
#include "mongoose.h"

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* Append a network-order 16-bit length prefix and the bytes that follow. */
static void put_blob(uint8_t **p, const void *data, size_t len) {
  *(*p)++ = (uint8_t) (len >> 8);
  *(*p)++ = (uint8_t) len;
  if (len) memcpy(*p, data, len);
  *p += len;
}

/* MQTT variable byte integer; returns the number of bytes written (1..4). */
static size_t put_varint(uint8_t *p, uint32_t value) {
  size_t n = 0;
  do {
    uint8_t b = (uint8_t) (value % 128);
    value /= 128;
    if (value) b |= 0x80;
    p[n++] = b;
  } while (value && n < 4);
  return n;
}

static const char *type_name(uint8_t id) {
  switch (id) {
    case MQTT_PROP_PAYLOAD_FORMAT_INDICATOR: return "byte";
    case MQTT_PROP_CONTENT_TYPE: return "string";
    case MQTT_PROP_USER_PROPERTY: return "string pair";
    default: return "other";
  }
}

int main(void) {
  /* Property section, assembled from explicit MQTT5 wire bytes. */
  uint8_t section[64];
  uint8_t *sp = section;
  *sp++ = MQTT_PROP_PAYLOAD_FORMAT_INDICATOR;
  *sp++ = 1;                                        /* byte value          */
  *sp++ = MQTT_PROP_CONTENT_TYPE;
  put_blob(&sp, "json", 4);                         /* UTF-8 string        */
  *sp++ = MQTT_PROP_USER_PROPERTY;
  put_blob(&sp, "k", 1);                            /* user property key   */
  put_blob(&sp, "v", 1);                            /* user property value */
  size_t section_len = (size_t) (sp - section);

  /* Full PUBLISH, QoS 1: fixed header, topic, packet id, properties, data. */
  uint8_t packet[160];
  uint8_t *q = packet;
  *q++ = 0x32;                                      /* PUBLISH, QoS 1      */
  {
    uint8_t body[128];
    uint8_t *bp = body;
    put_blob(&bp, "t", 1);                          /* topic name          */
    *bp++ = 0x12;
    *bp++ = 0x34;                                   /* packet identifier   */
    bp += put_varint(bp, (uint32_t) section_len);  /* property length     */
    memcpy(bp, section, section_len);              /* property section    */
    bp += section_len;
    memcpy(bp, "hi", 2);                           /* payload             */
    bp += 2;
    size_t body_len = (size_t) (bp - body);
    q += put_varint(q, (uint32_t) body_len);       /* remaining length    */
    memcpy(q, body, body_len);
    q += body_len;
  }
  size_t packet_len = (size_t) (q - packet);

  struct mg_mqtt_message msg;
  int rc = mg_mqtt_parse(packet, packet_len, 5, &msg);
  if (rc != MQTT_OK) {
    printf("parse failed: %s\n",
           rc == MQTT_INCOMPLETE ? "incomplete" : "malformed");
    return 1;
  }
  printf("parsed PUBLISH topic=%.*s payload=%.*s packet_len=%zu\n",
         (int) msg.topic.len, msg.topic.buf, (int) msg.data.len,
         msg.data.buf, msg.dgram.len);

  /* Walk the validated property section.
   *
   * Return contract of mg_mqtt_prop_next():
   *   1  -> one property decoded, *offset advanced to the next entry;
   *   0  -> offset is exactly at the end of the section (clean finish);
   *  -1   -> malformed identifier/value or an out-of-range offset.
   * On 0 or -1 both *prop and *offset are left unchanged, so a failed call
   * never hands back a half-decoded string or string pair.
   *
   * Borrow lifetime: prop.val.buf / prop.key.buf point INTO the packet
   * buffer passed to mg_mqtt_parse(); they are not copies. They stay valid
   * only while that storage (here, packet[]) and its contents outlive their
   * use. Copy the bytes with mg_strdup()/memcpy() if you need them after the
   * packet buffer is reused or freed. */
  struct mg_mqtt_prop prop;
  size_t offset = 0;
  for (;;) {
    int prc = mg_mqtt_prop_next(&msg, &prop, &offset);
    if (prc == 0) break;                       /* Clean end of section   */
    if (prc < 0) {                             /* Malformed: stop safely */
      printf("property error at offset %zu\n", offset);
      return 1;
    }
    printf("prop id=0x%02x (%s)", prop.id, type_name(prop.id));
    if (prop.id == MQTT_PROP_USER_PROPERTY)
      printf(" key=%.*s val=%.*s", (int) prop.key.len, prop.key.buf,
             (int) prop.val.len, prop.val.buf);
    else if (prop.val.len)
      printf(" val=%.*s", (int) prop.val.len, prop.val.buf);
    else
      printf(" iv=%u", prop.iv);
    printf(" next_offset=%zu\n", offset);
  }
  printf("reached end of property section at offset %zu (props_size=%zu)\n",
         offset, msg.props_size);

  /* A truncated section is reported as an error, not as a clean end. */
  struct mg_mqtt_message cut = msg;
  cut.props_size = 1;                          /* Only the identifier byte */
  offset = 0;
  int bad = mg_mqtt_prop_next(&cut, &prop, &offset);
  printf("truncated section -> rc=%d (expected -1), offset unchanged=%zu\n",
         bad, offset);
  return bad == -1 ? 0 : 1;
}
