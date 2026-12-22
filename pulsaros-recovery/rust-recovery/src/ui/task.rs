//! Background work without blocking the GTK main loop.
use std::sync::mpsc::{self, Receiver, Sender, TryRecvError};
use std::thread;
use std::time::Duration;

/// Runs `work` on a thread and hands its result to `done` on the main loop.
pub(crate) fn run<T, W, D>(work: W, done: D)
where
    T: Send + 'static,
    W: FnOnce() -> T + Send + 'static,
    D: FnOnce(T) + 'static,
{
    let (tx, rx) = mpsc::channel();
    thread::spawn(move || {
        let _ = tx.send(work());
    });
    let mut done = Some(done);
    glib::timeout_add_local(Duration::from_millis(50), move || match rx.try_recv() {
        Ok(v) => {
            if let Some(d) = done.take() {
                d(v);
            }
            glib::ControlFlow::Break
        }
        Err(TryRecvError::Empty) => glib::ControlFlow::Continue,
        Err(TryRecvError::Disconnected) => glib::ControlFlow::Break,
    });
}

/// Runs `work` on a thread that can send many messages; `on_msg` runs on the
/// main loop for each one and returns `true` when the stream is finished.
pub(crate) fn stream<M, W, H>(work: W, mut on_msg: H)
where
    M: Send + 'static,
    W: FnOnce(Sender<M>) + Send + 'static,
    H: FnMut(M) -> bool + 'static,
{
    let (tx, rx): (Sender<M>, Receiver<M>) = mpsc::channel();
    thread::spawn(move || work(tx));
    glib::timeout_add_local(Duration::from_millis(50), move || {
        loop {
            match rx.try_recv() {
                Ok(m) => {
                    if on_msg(m) {
                        return glib::ControlFlow::Break;
                    }
                }
                Err(TryRecvError::Empty) => return glib::ControlFlow::Continue,
                Err(TryRecvError::Disconnected) => return glib::ControlFlow::Break,
            }
        }
    });
}
