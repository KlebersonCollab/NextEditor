use std::io::Write;

use serde_json::Value;
use tokio::sync::{OwnedSemaphorePermit, mpsc, oneshot};

enum Said {
    Line(String, Option<OwnedSemaphorePermit>),
    End(oneshot::Sender<()>),
}

/// The lines for the host, written by a thread of their own so that a host that is busy holds
/// nobody up.
#[derive(Clone)]
pub struct Out(mpsc::UnboundedSender<Said>);

impl Out {
    pub fn start() -> Out {
        let (sender, mut said) = mpsc::unbounded_channel();
        std::thread::spawn(move || {
            let mut out = std::io::stdout().lock();
            while let Some(one) = said.blocking_recv() {
                match one {
                    Said::Line(mut line, _room) => {
                        line.push('\n');
                        if out
                            .write_all(line.as_bytes())
                            .and_then(|()| out.flush())
                            .is_err()
                        {
                            // The host is gone.
                            std::process::exit(1);
                        }
                    }
                    Said::End(done) => {
                        let _ = done.send(());
                    }
                }
            }
        });
        Out(sender)
    }

    pub fn say(&self, line: Value) {
        let _ = self.0.send(Said::Line(line.to_string(), None));
    }

    /// `room` is given back when the line was written.
    pub fn say_with(&self, line: Value, room: OwnedSemaphorePermit) {
        let _ = self.0.send(Said::Line(line.to_string(), Some(room)));
    }

    /// Waits until all that was said is written.
    pub async fn end(&self) {
        let (done, is_done) = oneshot::channel();
        if self.0.send(Said::End(done)).is_ok() {
            let _ = is_done.await;
        }
    }
}
