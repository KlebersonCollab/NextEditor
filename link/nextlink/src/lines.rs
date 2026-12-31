use std::io;

use tokio::io::{AsyncBufRead, AsyncBufReadExt};

pub enum Line {
    /// Without its end.
    Text(Vec<u8>),
    /// More than the limit came without an end. The rest of it is still to be read.
    TooLong,
    /// Also when the last line has no end, because half a line is no line.
    End,
}

pub async fn next<R: AsyncBufRead + Unpin>(reader: &mut R, limit: usize) -> io::Result<Line> {
    let mut line = Vec::new();
    loop {
        let part = reader.fill_buf().await?;
        if part.is_empty() {
            return Ok(Line::End);
        }
        let end = part.iter().position(|b| *b == b'\n');
        let part = &part[..end.unwrap_or(part.len())];
        if line.len() + part.len() > limit {
            return Ok(Line::TooLong);
        }
        line.extend_from_slice(part);
        let used = part.len() + usize::from(end.is_some());
        reader.consume(used);
        if end.is_some() {
            return Ok(Line::Text(line));
        }
    }
}

/// Goes to the start of the next line.
pub async fn skip<R: AsyncBufRead + Unpin>(reader: &mut R) -> io::Result<()> {
    loop {
        let part = reader.fill_buf().await?;
        let end = part.iter().position(|b| *b == b'\n');
        let used = end.map_or(part.len(), |end| end + 1);
        reader.consume(used);
        if end.is_some() || used == 0 {
            return Ok(());
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use tokio::io::BufReader;

    async fn all(text: &[u8], limit: usize, buffer: usize) -> Vec<String> {
        let mut reader = BufReader::with_capacity(buffer, text);
        let mut got = Vec::new();
        loop {
            match next(&mut reader, limit).await.unwrap() {
                Line::Text(line) => got.push(String::from_utf8(line).unwrap()),
                Line::TooLong => {
                    got.push("too long".into());
                    skip(&mut reader).await.unwrap();
                }
                Line::End => return got,
            }
        }
    }

    #[tokio::test]
    async fn lines_have_a_limit_and_an_end() {
        for buffer in [1, 3, 100] {
            let got = all(b"abcd\n\nabcde\nx\nhalf", 4, buffer).await;
            assert_eq!(got, ["abcd", "", "too long", "x"], "buffer {buffer}");
            assert_eq!(all(b"abcdefgh", 4, buffer).await, ["too long"]);
        }
    }
}
