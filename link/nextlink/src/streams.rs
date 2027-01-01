//! What a stream is for. Its first line says it: `{"stream": "<kind>", ...}`.
//!
//! The stream `team` comes first on each connection, and `net.rs` has it. A new kind gets a line in
//! `answer` and a file of its own.

use std::io;
use std::sync::Arc;
use std::time::Duration;

use iroh::endpoint::{Connection, RecvStream, SendStream, VarInt};
use serde_json::{Map, Value, json};
use tokio::io::{AsyncBufRead, BufReader};
use tokio::time::timeout;

use crate::lines::{self, Line};
use crate::net::Net;
use crate::pieces;
use crate::why::NOT_KNOWN;

/// The most bytes of a line between two PCs.
pub const LINE_LIMIT: usize = 1 << 20;

/// How long the first line of a stream may take.
pub const FIRST_LINE: Duration = Duration::from_secs(10);

pub type Reader = BufReader<RecvStream>;

/// One stream that another member opened. The connection is on while this runs, or it ended.
pub async fn answer(net: Arc<Net>, conn: Connection, send: SendStream, recv: RecvStream) {
    let mut reader = BufReader::new(recv);
    let Ok(Ok(Some(first))) = timeout(FIRST_LINE, read(&mut reader)).await else {
        return;
    };
    match first.get("stream").and_then(Value::as_str) {
        Some("here") => is_here(send).await,
        // An error only ends this stream, and the other PC sees that.
        Some("pieces") => drop(pieces::give(net, conn, &first, send, reader).await),
        _ => refuse(send, reader),
    }
}

fn refuse(mut send: SendStream, reader: Reader) {
    let code = VarInt::from_u32(NOT_KNOWN);
    let _ = send.reset(code);
    let _ = reader.into_inner().stop(code);
}

/// The answer to the question of `ask_here`.
async fn is_here(mut send: SendStream) {
    if write(&mut send, &json!({"say": "here"})).await.is_ok() {
        let _ = send.finish();
    }
}

/// Asks the program on the other side if it is there. It has a stream of its own, so that a long
/// line on another one is not before it.
pub async fn ask_here(conn: &Connection) -> io::Result<bool> {
    let (mut send, recv) = conn.open_bi().await?;
    let _ = send.set_priority(1);
    write(&mut send, &json!({"stream": "here"})).await?;
    let _ = send.finish();
    Ok(read(&mut BufReader::new(recv)).await?.is_some())
}

pub async fn write(send: &mut SendStream, line: &Value) -> io::Result<()> {
    let mut line = line.to_string();
    line.push('\n');
    Ok(send.write_all(line.as_bytes()).await?)
}

/// The next line, or nothing when the stream ended. A line that is too long or that is no object is
/// an error.
pub async fn read<R>(reader: &mut R) -> io::Result<Option<Map<String, Value>>>
where
    R: AsyncBufRead + Unpin,
{
    match lines::next(reader, LINE_LIMIT).await? {
        Line::Text(line) => Ok(Some(serde_json::from_slice(&line)?)),
        Line::TooLong => Err(io::ErrorKind::InvalidData.into()),
        Line::End => Ok(None),
    }
}
