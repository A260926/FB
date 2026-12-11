//! Replays a Fetch response capture through `FetchResponseStream` using different read sizes
//! and compares what comes out with decoding the whole capture at once.
//!
//! Usage:
//!   fetch-replay                      # replays a generated sample capture (Fetch v13)
//!   fetch-replay <capture> <version>  # replays a capture of length-prefixed response frames
use bytes::{Bytes, BytesMut};
use indexmap::IndexMap;
use kafka_protocol::messages::fetch_response::{
    FetchResponse, FetchableTopicResponse, PartitionData,
};
use kafka_protocol::messages::ResponseHeader;
use kafka_protocol::protocol::{Decodable, Encodable, StrBytes};
use kafka_protocol::records::{
    Compression, Record, RecordBatchDecoder, RecordBatchEncoder, RecordEncodeOptions,
    TimestampType,
};
use kafka_protocol::stream::{FetchEvent, FetchResponseStream};

fn sample() -> Vec<u8> {
    let mut resp = FetchResponse::default();
    resp.session_id = 77;
    let mut topic = FetchableTopicResponse::default();
    topic.topic_id = uuid::Uuid::from_u128(0x6b61666b61);
    for partition in 0..3 {
        let mut records = BytesMut::new();
        for batch in 0..4i64 {
            let recs: Vec<Record> = (0..200i64)
                .map(|i| {
                    let offset = batch * 200 + i;
                    let mut headers = IndexMap::new();
                    if i % 3 == 0 {
                        headers.insert(StrBytes::from_static_str("trace"), Some(Bytes::from(vec![b't'; 16])));
                    }
                    Record {
                        transactional: false,
                        control: false,
                        delete_horizon: false,
                        partition_leader_epoch: 5,
                        producer_id: -1,
                        producer_epoch: -1,
                        timestamp_type: TimestampType::Creation,
                        offset,
                        sequence: -1 + offset as i32 - batch as i32 * 200,
                        timestamp: 1_700_000_000_000 + offset * 3,
                        key: Some(Bytes::from(format!("key-{partition}-{offset}"))),
                        value: Some(Bytes::from(vec![b'v'; 40 + (offset as usize * 37) % 900])),
                        headers,
                    }
                })
                .collect();
            RecordBatchEncoder::encode(
                &mut records,
                recs.iter(),
                &RecordEncodeOptions { version: 2, compression: Compression::None },
            )
            .unwrap();
        }
        let mut p = PartitionData::default();
        p.partition_index = partition;
        p.high_watermark = 800;
        p.last_stable_offset = 800;
        p.log_start_offset = 0;
        p.records = Some(records.freeze());
        topic.partitions.push(p);
    }
    resp.responses.push(topic);
    let mut body = BytesMut::new();
    let mut header = ResponseHeader::default();
    header.correlation_id = 1;
    header.encode(&mut body, 1).unwrap();
    resp.encode(&mut body, 13).unwrap();
    let mut out = (body.len() as i32).to_be_bytes().to_vec();
    out.extend_from_slice(&body);
    out
}

fn whole_record_count(data: &[u8], version: i16) -> usize {
    let mut pos = 0;
    let mut count = 0;
    while pos + 4 <= data.len() {
        let size = i32::from_be_bytes(data[pos..pos + 4].try_into().unwrap()) as usize;
        let mut body = Bytes::copy_from_slice(&data[pos + 4..pos + 4 + size]);
        pos += 4 + size;
        ResponseHeader::decode(&mut body, 1).unwrap();
        let resp = FetchResponse::decode(&mut body, version).unwrap();
        for t in resp.responses {
            for p in t.partitions {
                if let Some(mut r) = p.records {
                    for set in RecordBatchDecoder::decode_all(&mut r).unwrap() {
                        count += set.records.len();
                    }
                }
            }
        }
    }
    count
}

fn replay(data: &[u8], version: i16, read_size: usize) {
    let mut stream = FetchResponseStream::new(version).unwrap();
    let (mut records, mut frames, mut max_buffered) = (0, 0, 0);
    for chunk in data.chunks(read_size) {
        stream.push(chunk);
        max_buffered = max_buffered.max(stream.buffered());
        loop {
            match stream.next_event() {
                Ok(Some(FetchEvent::Record(_))) => records += 1,
                Ok(Some(FetchEvent::End { .. })) => frames += 1,
                Ok(Some(_)) => {}
                Ok(None) => break,
                Err(e) => {
                    println!("  read size {read_size:>6}: error: {e}");
                    return;
                }
            }
        }
    }
    println!(
        "  read size {read_size:>6}: {records} records, {frames} frames, most bytes held at once {max_buffered}, left over {}",
        stream.buffered()
    );
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let (data, version) = if args.len() >= 3 {
        (std::fs::read(&args[1]).expect("read capture"), args[2].parse().expect("version"))
    } else {
        (sample(), 13)
    };
    println!("capture: {} bytes, Fetch v{version}", data.len());
    println!("  decoded in one piece: {} records", whole_record_count(&data, version));
    for read_size in [data.len(), 65536, 8192, 7, 1] {
        replay(&data, version, read_size);
    }
}
