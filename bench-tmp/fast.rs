//! Prototype of an allocation-exact parser equivalent to Message::from_str.
use crate::command::Command;
use crate::error::{MessageParseError, ProtocolError};
use crate::message::{Message, Tag};
use crate::prefix::Prefix;

#[derive(Copy, Clone, Eq, PartialEq)]
enum Active {
    Name,
    User,
    Host,
}

fn prefix_exact(s: &str) -> Prefix {
    let mut name = 0usize;
    let mut user = 0usize;
    let mut host = 0usize;
    let mut active = Active::Name;
    let mut is_server = false;
    for c in s.chars() {
        if c == '.' && active == Active::Name {
            is_server = true;
        }
        match c {
            '!' if active == Active::Name => {
                is_server = false;
                active = Active::User;
            }
            '@' if active != Active::Host => {
                is_server = false;
                active = Active::Host;
            }
            _ => {
                let n = c.len_utf8();
                match active {
                    Active::Name => name += n,
                    Active::User => user += n,
                    Active::Host => host += n,
                }
            }
        }
    }
    if is_server {
        Prefix::ServerName(String::from(s))
    } else {
        let mut n = String::with_capacity(name);
        let mut u = String::with_capacity(user);
        let mut h = String::with_capacity(host);
        let mut active = Active::Name;
        for c in s.chars() {
            match c {
                '!' if active == Active::Name => active = Active::User,
                '@' if active != Active::Host => active = Active::Host,
                _ => match active {
                    Active::Name => n.push(c),
                    Active::User => u.push(c),
                    Active::Host => h.push(c),
                },
            }
        }
        Prefix::Nickname(n, u, h)
    }
}

fn unescape_exact(value: &str) -> String {
    let mut len = 0usize;
    let mut iter = value.chars();
    while let Some(c) = iter.next() {
        if c == '\\' {
            match iter.next() {
                Some(':') | Some('s') | Some('\\') | Some('r') | Some('n') => len += 1,
                Some(c) => len += c.len_utf8(),
                None => break,
            }
        } else {
            len += c.len_utf8();
        }
    }
    let mut out = String::with_capacity(len);
    let mut iter = value.chars();
    while let Some(c) = iter.next() {
        let r = if c == '\\' {
            match iter.next() {
                Some(':') => ';',
                Some('s') => ' ',
                Some('\\') => '\\',
                Some('r') => '\r',
                Some('n') => '\n',
                Some(c) => c,
                None => break,
            }
        } else {
            c
        };
        out.push(r);
    }
    out
}

fn parse_tags(ts: &str) -> Vec<Tag> {
    let mut count = 0;
    for seg in ts.split(';') {
        if !seg.is_empty() {
            count += 1;
        }
    }
    let mut tags = Vec::with_capacity(count);
    for seg in ts.split(';').filter(|s| !s.is_empty()) {
        let mut iter = seg.splitn(2, '=');
        let fst = iter.next();
        let snd = iter.next();
        tags.push(Tag(
            fst.unwrap_or("").to_owned(),
            snd.map(unescape_exact),
        ));
    }
    tags
}

pub fn parse_fast(s: &str) -> Result<Message, ProtocolError> {
    if s.is_empty() {
        return Err(ProtocolError::InvalidMessage {
            string: s.to_owned(),
            cause: MessageParseError::EmptyMessage,
        });
    }

    let mut state = s;
    let tags = if state.starts_with('@') {
        let tags = state.find(' ').map(|i| parse_tags(&state[1..i]));
        state = state.find(' ').map_or("", |i| &state[i + 1..]);
        tags
    } else {
        None
    };

    parse_untagged_fast(s, state, tags)
}

fn parse_untagged_fast(
    s: &str,
    mut state: &str,
    tags: Option<Vec<Tag>>,
) -> Result<Message, ProtocolError> {
    let prefix = if state.starts_with(':') {
        let prefix = state.find(' ').map(|i| &state[1..i]);
        state = state.find(' ').map_or("", |i| &state[i + 1..]);
        prefix
    } else {
        None
    };

    let line_ending_len = if state.ends_with("\r\n") {
        2
    } else if state.ends_with('\r') || state.ends_with('\n') {
        1
    } else {
        0
    };

    let suffix = if state.contains(" :") {
        let suffix = state
            .find(" :")
            .map(|i| &state[i + 2..state.len() - line_ending_len]);
        state = state.find(" :").map_or("", |i| &state[..i + 1]);
        suffix
    } else {
        state = &state[..state.len() - line_ending_len];
        None
    };

    let command = match state.find(' ').map(|i| &state[..i]) {
        Some(cmd) => {
            state = state.find(' ').map_or("", |i| &state[i + 1..]);
            cmd
        }
        None if state.starts_with(':') => {
            return Err(ProtocolError::InvalidMessage {
                string: s.to_owned(),
                cause: MessageParseError::InvalidCommand,
            })
        }
        None => {
            let cmd = state;
            state = "";
            cmd
        }
    };

    let mut count = 0usize;
    for piece in state.splitn(14, ' ') {
        if !piece.is_empty() {
            count += 1;
        }
    }
    if suffix.is_some() {
        count += 1;
    }
    let mut args: Vec<&str> = Vec::with_capacity(count);
    for piece in state.splitn(14, ' ') {
        if !piece.is_empty() {
            args.push(piece);
        }
    }
    if let Some(suffix) = suffix {
        args.push(suffix);
    }

    let command = Command::new(command, args).map_err(|e| ProtocolError::InvalidMessage {
        string: s.to_owned(),
        cause: e,
    })?;

    Ok(Message {
        tags,
        prefix: prefix.map(prefix_exact),
        command,
    })
}
