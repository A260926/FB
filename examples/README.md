# Examples of using multer-rs

These examples show of how to do common tasks using `multer-rs`.

Please visit: [Docs](https://docs.rs/multer) for the documentation.

Run an example:

```sh
 cargo run --example example_name
```

* [`simple_example`](simple_example.rs) - A basic example using `multer`.

* [`prevent_dos_attack`](prevent_dos_attack.rs) - Shows how to apply some rules to prevent potential DoS attacks while handling `multipart/form-data`.

* [`replay`](replay.rs) - Replays generated uploads through network-style and local-file-style chunk streams and reports differences from a single-chunk parse plus peak heap usage.
