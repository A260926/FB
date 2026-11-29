# mqtt-props-walk

A self-contained, in-memory example of the bounds-checked MQTT5 property
iterator. It does **not** open a socket, start a broker, or connect to any
service: an MQTT5 PUBLISH packet is built in a local buffer, parsed with
`mg_mqtt_parse()`, and its property section is walked with
`mg_mqtt_prop_next()`.

## Build and run

```sh
make run
```

The example compiles the single canonical amalgamation at the repository root
(`../../mongoose.c`) and links nothing else.

## What it demonstrates

- Building a QoS 1 PUBLISH (topic, packet identifier, property length,
  property section, payload) from explicit wire bytes.
- Walking all seven property representations through one safe decode path.
- Distinguishing the three `mg_mqtt_prop_next()` results:
  - `1` – one property decoded, `*offset` advanced to the next entry;
  - `0` – the offset is exactly at the end of the section (clean finish);
  - `-1` – an unknown identifier, an incomplete property, or an offset past
    the section end. On `0` or `-1`, both `*prop` and `*offset` are left
    untouched, so a half-decoded string or user property is never observed.

## Error handling

A property section that is shorter than its entries declare is reported as
`-1`; the final part of the example shrinks `props_size` to a single
identifier byte and confirms that the call returns `-1` and leaves the offset
unchanged. At the packet level, `mg_mqtt_parse()` returns `MQTT_INCOMPLETE`
while the fixed-header packet has not fully arrived and `MQTT_MALFORMED` once
the packet is complete but its topic, packet identifier, property length or
property entries are invalid.

## Borrowed-view lifetime

`prop.val.buf` and `prop.key.buf` are **views into the datagram storage**
passed to `mg_mqtt_parse()`; the iterator does not copy the bytes. They are
valid only while that storage (and its contents) outlives their use. If the
receive buffer is advanced, reused or freed while you still need a string,
copy it first (for example with `mg_strdup()` or `memcpy()`).
