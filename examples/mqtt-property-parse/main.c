// Example: iterate the MQTT5 properties of an in-memory PUBLISH packet.
// No broker and no network are involved: the packet is a byte array.
//
// Error model of mg_mqtt_prop_next():
//    1  one property decoded, prop and offset updated
//    0  offset sits exactly at the end of the properties area
//   -1  boundary or format error (bad area, unknown ID, truncated data)
// On 0 and -1, prop and offset keep their previous values, so a failed
// call never hands back half a string or half a user property.
//
// Borrow lifetime: the mg_str views in struct mg_mqtt_prop point into
// mg_mqtt_message.dgram. They stay valid only while that datagram buffer
// is kept alive and unmodified; copy them if you need them longer.
#include <stdio.h>
#include <string.h>

#include "mongoose.h"

int main(void) {
  // PUBLISH, QoS 0, topic "a/b", three properties, payload "hello"
  static const unsigned char pkt[] = {
      0x30, 0x24,                    // PUBLISH, remaining length 36
      0x00, 0x03, 'a',  '/',  'b',   // topic
      0x19,                          // property length: 25 bytes follow
      0x03, 0x00, 0x0a, 't', 'e', 'x', 't', '/', 'p', 'l', 'a', 'i', 'n',
      0x02, 0x00, 0x00, 0x00, 0x3c,  // message expiry interval: 60
      0x26, 0x00, 0x01, 'k', 0x00, 0x01, 'v',  // user property k=v
      'h',  'e',  'l',  'l',  'o'};
  struct mg_mqtt_message mm;
  struct mg_mqtt_prop prop;
  unsigned char bad[sizeof(pkt)];
  size_t off;
  int rc;

  rc = mg_mqtt_parse(pkt, sizeof(pkt), 5, &mm);
  if (rc != MQTT_OK) {
    printf("parse failed: %d\n", rc);
    return 1;
  }
  printf("topic=[%.*s] payload=[%.*s] props=%lu bytes\n",
         (int) mm.topic.len, mm.topic.buf, (int) mm.data.len, mm.data.buf,
         (unsigned long) mm.props_size);

  off = 0;
  for (;;) {
    rc = mg_mqtt_prop_next(&mm, &prop, &off);
    if (rc == 0) break;  // End of the properties area
    if (rc < 0) {        // Cannot happen: mg_mqtt_parse validated the area
      printf("property at offset %lu is malformed\n", (unsigned long) off);
      return 1;
    }
    switch (prop.id) {
      case MQTT_PROP_CONTENT_TYPE:
        printf("content type: [%.*s]\n", (int) prop.val.len, prop.val.buf);
        break;
      case MQTT_PROP_MESSAGE_EXPIRY_INTERVAL:
        printf("message expiry: %lu\n", (unsigned long) prop.iv);
        break;
      case MQTT_PROP_USER_PROPERTY:
        printf("user property: [%.*s]=[%.*s]\n", (int) prop.key.len,
               prop.key.buf, (int) prop.val.len, prop.val.buf);
        break;
      default:
        printf("property 0x%02x\n", prop.id);
        break;
    }
  }

  // Corrupt the property length (25 -> 24) so it cuts the last property
  // in half: the packet is complete, but its property area is not
  memcpy(bad, pkt, sizeof(bad));
  bad[7] = 0x18;
  rc = mg_mqtt_parse(bad, sizeof(bad), 5, &mm);
  printf("broken property area: mg_mqtt_parse -> %d (%s)\n", rc,
         rc == MQTT_MALFORMED ? "malformed, as expected" : "unexpected");
  return rc == MQTT_MALFORMED ? 0 : 1;
}
