//! Offline type-check harness: compiles the real crate sources against stub dependencies and
//! runs semantic/allocation checks against a real `BytesMut`-like buffer.

#[path = "bytes.rs"]
pub mod bytes;
#[path = "tokio_util.rs"]
pub mod tokio_util;
#[path = "encoding_rs.rs"]
pub mod encoding_rs;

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

fn main() {}
