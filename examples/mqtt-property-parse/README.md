# MQTT5 property iteration on an in-memory PUBLISH

This example parses a hand-built MQTT5 PUBLISH packet with
`mg_mqtt_parse()` and walks its properties with `mg_mqtt_prop_next()`.
No broker and no network are involved; everything runs on a byte array.

Build and run:

```sh
make            # builds with the repo-root mongoose.c
```

## Return values and errors

`int mg_mqtt_prop_next(const struct mg_mqtt_message *msg, struct
mg_mqtt_prop *prop, size_t *offset)` decodes the property located
`*offset` bytes into the properties area described by
`msg->props_start` / `msg->props_size`:

- `1` — one property decoded; `prop` and `offset` are updated. Fields
  that the property's type does not use are zeroed, so reusing the same
  `struct mg_mqtt_prop` never leaves stale views behind.
- `0` — `offset` sits exactly at the end of the properties area.
- `-1` — the described area is inconsistent with `msg->dgram`, `offset`
  is out of range, the property ID is unknown, or the property is
  truncated. A property never borrows bytes from the payload or from a
  following MQTT packet.

On `0` and `-1`, `prop` and `offset` keep their previous values: a
failed call never hands back half a string or half a user property.

`mg_mqtt_parse()` applies the same check to MQTT5 PUBLISH packets: a
complete packet whose topic, packet ID, property length, or property
entries are incomplete is `MQTT_MALFORMED`, while a packet whose fixed
header declares more bytes than have arrived is `MQTT_INCOMPLETE`.

The legacy `mg_mqtt_next_prop()` keeps its signature and returns the
next relative offset on success and `0` on end or error, leaving `prop`
untouched in both cases.

## Borrow lifetime

The `mg_str` views inside `struct mg_mqtt_prop` (`key`, `val`) borrow
the packet bytes: they point into `msg->dgram.buf` and stay valid only
while that datagram buffer is kept alive and unmodified. Copy the bytes
(e.g. with `mg_strdup()` or `memcpy()`) if they must outlive the
receive buffer.
