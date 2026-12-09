//! stub error module without thiserror for offline measurement.
use std::fmt;

pub type Result<T, E = ProtocolError> = std::result::Result<T, E>;

#[derive(Debug)]
pub enum ProtocolError {
    Io(std::io::Error),
    InvalidMessage { string: String, cause: MessageParseError },
}

impl fmt::Display for ProtocolError {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        match self {
            ProtocolError::Io(e) => write!(f, "an io error occurred: {}", e),
            ProtocolError::InvalidMessage { string, .. } => write!(f, "invalid message: {}", string),
        }
    }
}
impl std::error::Error for ProtocolError {}

impl From<std::io::Error> for ProtocolError {
    fn from(e: std::io::Error) -> ProtocolError { ProtocolError::Io(e) }
}

#[derive(Debug)]
pub enum MessageParseError {
    EmptyMessage,
    InvalidCommand,
    InvalidModeString { string: String, cause: ModeParseError },
    InvalidSubcommand { cmd: &'static str, sub: String },
}
impl fmt::Display for MessageParseError {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result { write!(f, "{:?}", self) }
}
impl std::error::Error for MessageParseError {}

#[derive(Debug)]
pub enum ModeParseError {
    InvalidModeModifier { modifier: char },
    MissingModeModifier,
}
impl fmt::Display for ModeParseError {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result { write!(f, "{:?}", self) }
}
impl std::error::Error for ModeParseError {}
