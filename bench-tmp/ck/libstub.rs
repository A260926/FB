//! Offline harness: bundles the real crate sources with stub dependencies (see `bytes_lib.rs`,
//! `tokio_util.rs`, `encoding_rs.rs`) so they can be type-checked and exercised without network
//! access to crates.io.

#[path = "../chan.rs"]
pub mod chan;
#[path = "../command.rs"]
pub mod command;
#[path = "errstub.rs"]
pub mod error;
#[path = "../message.rs"]
pub mod message;
#[path = "../mode.rs"]
pub mod mode;
#[path = "../prefix.rs"]
pub mod prefix;
#[path = "../response.rs"]
pub mod response;

#[path = "../line.rs"]
pub mod line;
#[path = "../irc.rs"]
pub mod irc;
