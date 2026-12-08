use std::convert::TryFrom;

use http::header::{self, HeaderMap, HeaderName, HeaderValue};
use httparse::Header;

pub(crate) fn convert_raw_headers_to_header_map(raw_headers: &[Header<'_>]) -> crate::Result<HeaderMap> {
    let mut headers = HeaderMap::with_capacity(raw_headers.len());

    for raw_header in raw_headers {
        let name = HeaderName::try_from(raw_header.name).map_err(|err| crate::Error::DecodeHeaderName {
            name: raw_header.name.to_owned(),
            cause: err.into(),
        })?;

        let value = HeaderValue::try_from(raw_header.value).map_err(|err| crate::Error::DecodeHeaderValue {
            value: raw_header.value.to_owned(),
            cause: err.into(),
        })?;

        headers.insert(name, value);
    }

    Ok(headers)
}

pub(crate) fn parse_content_type(headers: &HeaderMap) -> Option<mime::Mime> {
    headers
        .get(header::CONTENT_TYPE)
        .and_then(|val| val.to_str().ok())
        .and_then(|val| val.parse::<mime::Mime>().ok())
}

/// Returns the offset of the trailing bytes of `tail` that could be the
/// beginning of `delimiter`, i.e. the part that has to be kept until more
/// data arrives.
pub(crate) fn partial_delimiter_start(tail: &[u8], delimiter: &[u8]) -> Option<usize> {
    let mut matched = 0;

    for b in tail {
        if matched < delimiter.len() && *b == delimiter[matched] {
            matched += 1;
        } else {
            matched = 0;
        }
    }

    match matched {
        0 => None,
        n => Some(tail.len() - n),
    }
}
