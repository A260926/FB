A reader for Microsoft's [OLE Property Set Format](http://msdn.microsoft.com/en-au/library/dd942421.aspx).

Example usage:

    file, _ := os.Open("test/test.doc")
    defer file.Close()
    doc, err := mscfb.NewReader(file)
    if err != nil {
      log.Fatal(err)
    }
    props := msoleps.New()
    for entry, err := doc.Next(); err == nil; entry, err = doc.Next() {
      if msoleps.IsMSOLEPS(entry.Initial) {
        if oerr := props.Reset(doc); oerr != nil {
          log.Fatal(oerr)
        }
        for _, prop := range props.Property {
          fmt.Printf("Name: %s; Type: %s; Value: %v", prop.Name, prop.Type(), prop)
        }
      }
    }

Install with `go get github.com/richardlehane/msoleps`

*Status: currently works for simple property sets like SummaryInformation. Not all types implemented yet (e.g. Array). Property set bags not implemented yet*

[![Build Status](https://travis-ci.org/richardlehane/msoleps.png?branch=master)](https://travis-ci.org/richardlehane/msoleps)

## Forensic record API

Beside the `NewFrom`/`Reader` value API, `msoleps.Inspect` adds a read-only,
provenance-backed record entry point for forensic review of one or more labeled
property streams (for example the two OLE streams `\x05SummaryInformation` and
`\x05DocumentSummaryInformation`):

    rep := msoleps.Inspect(
        msoleps.Input{Label: "SummaryInformation", Data: summaryStreamBytes},
        msoleps.Input{Label: "DocumentSummaryInformation", Data: docSumStreamBytes},
    )
    for _, rec := range rep.Records {
        fmt.Printf("%s %s id=%#x name=%q entry=[%d,%d) data=[%d,%d) cp=%d type=%s value=%v\n",
            rec.Label, rec.SetFMTID, rec.PropertyID, rec.Name,
            rec.EntryRange.Start, rec.EntryRange.End,
            rec.ValueRange.Start, rec.ValueRange.End,
            rec.CodePage.ID, rec.TypeName, rec.Value)
        if rec.Time != nil {
            fmt.Printf("  FILETIME %s: %s\n  basis: %s\n", rec.Time.State, rec.Time.Display(), rec.Time.Basis)
        }
        if rec.Err != nil {
            fmt.Printf("  field error: %v\n", rec.Err)
        }
    }

Every `Record` carries the caller-supplied input label, the property-set
identity (FMTID GUID and stream slot A/B), the property ID, the absolute
8-byte property-table entry range and the reliable encoded data interval
(offsets into the original input bytes; slice them back with
`Report.Bytes(rec)` or `ByteRange.Bytes(data)`), the code page actually used for
string decoding, the resolved display name together with its resolution basis
(built-in FMTID table, stream dictionary, reserved default name, or unresolved),
and the same `types.Type`/decoded value the ordinary `Reader` produces. Records
are identified by `(label, slot, FMTID, property id)` — never by display name —
so fields that share a name across the main and custom property sets (for
example two "Title" fields) never overwrite each other. An existing
`*Reader` can also obtain the records for its last read with
`reader.ForensicRecords()`.

FILETIME fields receive explicit evidence via `msoleps.DecodeFileTime` and
`Record.Time`:

* the all-zero raw value is `TimeUndefined` — it is not rendered as a time;
* a non-zero value is decoded as a count of 100 ns intervals since
  1601-01-01 UTC, preserving 100 ns precision; values inside 1601..9999 are
  returned as UTC (`TimeUTC`), including legal times before the Unix epoch
  (they are not clamped to 1970);
* a value at or beyond the year-10000 boundary is `TimeOutOfRange`: the raw
  integer is retained and `FileTimeEvidence.Err`/`Record.Err` wrap
  `msoleps.ErrFileTimeRange`.

For damaged input, an individual field is recorded (with its table location and
error) and the following fields in the same property set are still read as long
as the property table is complete, the declared set size is valid and the
field's own boundary can be delimited from its type/length fields inside the
trusted set extent. If the stream header, the property table or the whole
property-set boundary is untrusted, that set is rejected wholesale
(`Report.Rejected`) and the parser never guesses the start of the next field.

A runnable library-call example is in `examples/forensic`
(`go run ./examples/forensic`); the executable `ExampleInspect` in
`forensic_example_test.go` is verified by `go test` and demonstrates reading
the shipped streams plus a hand-built custom property set, byte-interval
round-tripping, repeat reads and swapped input order.