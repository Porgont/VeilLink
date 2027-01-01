use std::collections::VecDeque;
use std::ffi::OsString;
use std::os::windows::ffi::OsStringExt;
use std::os::windows::process::CommandExt;
use std::path::Path;
use std::process::{Command, Stdio};
use std::slice;
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::{Duration, Instant};
use usbip_audio::uac2::{Uac2Config, Uac2Device, Uac2Streams};
use usbip_audio::{MonotonicClock, Server};

const BUS_ID: &str = "1-1";
const SAMPLE_RATE: u32 = 48_000;
const MAX_PACKET: usize = SAMPLE_RATE as usize / 10;
const CAPACITY: usize = 5_760;
const EXPIRY: Duration = Duration::from_millis(150);
const CREATE_NO_WINDOW: u32 = 0x0800_0000;

struct Queue {
    last_packet: Option<Instant>,
    frames: VecDeque<[i16; 2]>,
}

impl Queue {
    fn new() -> Self {
        Self { last_packet: None, frames: VecDeque::with_capacity(CAPACITY) }
    }

    fn fresh(&self, now: Instant) -> bool {
        self.last_packet.is_some_and(|last| now.saturating_duration_since(last) <= EXPIRY)
    }

    fn clear(&mut self) {
        self.frames.clear();
        self.last_packet = None;
    }

    fn push(&mut self, pcm: &[i16], now: Instant) {
        if !self.fresh(now) {
            self.clear();
        }
        let excess = (self.frames.len() + pcm.len() / 2).saturating_sub(CAPACITY);
        self.frames.drain(..excess);
        self.frames.extend(pcm.chunks_exact(2).map(|frame| [frame[0], frame[1]]));
        self.last_packet = Some(now);
    }

    fn read(&mut self, samples: &mut [i32], now: Instant) {
        samples.fill(0);
        if !self.fresh(now) {
            self.clear();
            return;
        }
        for frame in samples.chunks_exact_mut(2) {
            let Some([left, right]) = self.frames.pop_front() else { break };
            // USB Audio Class returns 24-bit PCM in a 32-bit subslot.
            frame[0] = i32::from(left) << 16;
            frame[1] = i32::from(right) << 16;
        }
    }
}

struct Input(Mutex<Queue>);

impl Uac2Streams for Input {
    fn playback(&self, _: u64, _: &[i32]) {}

    fn capture(&self, _: u64, samples: &mut [i32]) {
        if let Ok(mut queue) = self.0.lock() {
            queue.read(samples, Instant::now());
        } else {
            samples.fill(0);
        }
    }
}

pub struct Microphone {
    server: Server,
    input: Arc<Input>,
}

impl Microphone {
    fn create() -> Result<Self, String> {
        let input = Arc::new(Input(Mutex::new(Queue::new())));
        let device = Uac2Device::new(
            Uac2Config {
                // pid.codes reserves this VID/PID for prototypes. The serial
                // keeps Windows settings separate from other prototypes.
                vendor_id: 0x1209,
                product_id: 0x0001,
                bcd_device: 0x0100,
                manufacturer: "VeilLink".into(),
                product: "VeilLink".into(),
                serial: "VEILLINKMIC01".into(),
                sample_rate: SAMPLE_RATE,
                playback_channels: 0,
                capture_channels: 2,
                playback_name: None,
                capture_name: Some("VeilLink Microphone".into()),
                capture_connector: false,
                playback_volume: false,
            },
            input.clone(),
        )?;
        let server = Server::start(0, Arc::new(MonotonicClock::new())).map_err(|e| e.to_string())?;
        server.add(BUS_ID, Arc::new(device));
        Ok(Self { server, input })
    }

    fn attach(&self, client: &Path) -> bool {
        let mut child = match Command::new(client)
            .args([
                "--tcp-port", &self.server.port().to_string(), "attach", "--remote", "127.0.0.1",
                "--bus-id", BUS_ID, "--once", "--terse", "--receive-mode", "low-latency",
            ])
            .creation_flags(CREATE_NO_WINDOW)
            .stdin(Stdio::null())
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .spawn()
        {
            Ok(child) => child,
            Err(_) => return false,
        };
        let deadline = Instant::now() + Duration::from_secs(8);
        loop {
            match child.try_wait() {
                Ok(Some(status)) => return status.success(),
                Ok(None) if Instant::now() < deadline => thread::sleep(Duration::from_millis(20)),
                _ => {
                    let _ = child.kill();
                    let _ = child.wait();
                    return false;
                }
            }
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn veil_usb_mic_start(path: *const u16, length: usize) -> *mut Microphone {
    if path.is_null() || length == 0 || length > 32767 {
        return std::ptr::null_mut();
    }
    let path = OsString::from_wide(unsafe { slice::from_raw_parts(path, length) });
    let Ok(mic) = Microphone::create() else { return std::ptr::null_mut() };
    if !mic.attach(Path::new(&path)) {
        return std::ptr::null_mut();
    }
    Box::into_raw(Box::new(mic))
}

#[no_mangle]
pub unsafe extern "C" fn veil_usb_mic_write(mic: *mut Microphone, data: *const i16, frames: usize) -> bool {
    let Some(mic) = (unsafe { mic.as_ref() }) else { return false };
    if data.is_null() || frames == 0 || frames > MAX_PACKET {
        return false;
    }
    let Ok(mut queue) = mic.input.0.lock() else { return false };
    queue.push(unsafe { slice::from_raw_parts(data, frames * 2) }, Instant::now());
    true
}

#[no_mangle]
pub unsafe extern "C" fn veil_usb_mic_clear(mic: *mut Microphone) {
    if let Some(mic) = unsafe { mic.as_ref() } {
        if let Ok(mut queue) = mic.input.0.lock() {
            queue.clear();
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn veil_usb_mic_stop(mic: *mut Microphone) {
    if !mic.is_null() {
        // Closing the owned server disconnects only this USB device.
        drop(unsafe { Box::from_raw(mic) });
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{Read, Write};
    use std::net::TcpStream;

    fn read<const N: usize>(socket: &mut TcpStream) -> [u8; N] {
        let mut bytes = [0; N];
        socket.read_exact(&mut bytes).unwrap();
        bytes
    }

    fn reply_field(header: &[u8; 48], field: usize) -> u32 {
        u32::from_be_bytes(header[field * 4..field * 4 + 4].try_into().unwrap())
    }

    fn begin_usb_request(socket: &mut TcpStream, fields: [u32; 10], setup: [u8; 8]) {
        for field in fields {
            socket.write_all(&field.to_be_bytes()).unwrap();
        }
        socket.write_all(&setup).unwrap();
    }

    fn configure(socket: &mut TcpStream) {
        let mut request = [0; 40];
        // USB/IP v1.1.1 OP_REQ_IMPORT, followed by the device's bus ID.
        request[..4].copy_from_slice(&[0x01, 0x11, 0x80, 0x03]);
        request[8..8+BUS_ID.len()].copy_from_slice(BUS_ID.as_bytes());
        socket.write_all(&request).unwrap();
        let import = read::<320>(socket);
        assert_eq!(&import[..8], &[1, 0x11, 0, 3, 0, 0, 0, 0]);
        for (seq, setup) in [
            (1, [0, 9, 1, 0, 0, 0, 0, 0]),
            (2, [1, 11, 1, 0, 1, 0, 0, 0]),
        ] {
            begin_usb_request(socket,[1, seq, 0x0001_0001, 0, 0, 0, 0, 0, u32::MAX, 0],setup);
            assert_eq!(reply_field(&read::<48>(socket),5), 0);
        }
    }

    fn capture_microframe(socket: &mut TcpStream, seq: u32) -> [u8; 48] {
        // One high-speed microframe carries six stereo PCM frames at 48 kHz.
        begin_usb_request(socket, [1, seq, 0x0001_0001, 1, 2, 0, 48, 0, 1, 0], [0; 8]);
        let mut packet = [0; 16];
        packet[4..8].copy_from_slice(&48u32.to_be_bytes());
        socket.write_all(&packet).unwrap();
        let reply=read::<48>(socket);
        assert_eq!((reply_field(&reply,1),reply_field(&reply,5),reply_field(&reply,6)),(seq,0,48));
        let bytes=read::<48>(socket);
        read::<16>(socket);
        bytes
    }

    fn push(mic: &Microphone, pcm: &[i16]) {
        assert!(unsafe { veil_usb_mic_write(std::ptr::from_ref(mic).cast_mut(),pcm.as_ptr(),pcm.len()/2) });
    }

    #[test]
    fn usb_capture_keeps_stereo_and_is_silent_after_reset_and_expiry() {
        let mic = Microphone::create().unwrap();
        let mut client = TcpStream::connect(("127.0.0.1",mic.server.port())).unwrap();
        client.set_nodelay(true).unwrap();
        client.set_read_timeout(Some(Duration::from_secs(3))).unwrap();
        configure(&mut client);

        assert_eq!(capture_microframe(&mut client,3),[0;48]);
        let pcm: Vec<_>=(0..480).flat_map(|_| [1200,-2300]).collect();
        push(&mic,&pcm);
        let stereo=capture_microframe(&mut client,4);
        for frame in stereo.chunks_exact(8) {
            assert_eq!(i32::from_le_bytes(frame[..4].try_into().unwrap()),1200<<16);
            assert_eq!(i32::from_le_bytes(frame[4..].try_into().unwrap()),-2300<<16);
        }

        unsafe { veil_usb_mic_clear(std::ptr::from_ref(&mic).cast_mut()) };
        assert_eq!(capture_microframe(&mut client,5),[0;48]);

        push(&mic,&pcm);
        thread::sleep(EXPIRY + Duration::from_millis(30));
        assert_eq!(capture_microframe(&mut client,6),[0;48]);

        let next: Vec<_>=(0..480).flat_map(|_| [-3200,1300]).collect();
        push(&mic,&next);
        let resumed=capture_microframe(&mut client,7);
        assert_eq!(i32::from_le_bytes(resumed[..4].try_into().unwrap()),-3200<<16);
        assert_eq!(i32::from_le_bytes(resumed[4..8].try_into().unwrap()),1300<<16);
    }
}
