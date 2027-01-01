//! Files on the disk. All of this waits for the disk, so it is called where that holds nobody up.

use std::fs::{File, OpenOptions};
use std::io::{self, ErrorKind, Read, Seek, SeekFrom, Write};
use std::path::Path;
use std::time::SystemTime;

use super::list::{List, PIECE, begin_of, length_of};

/// What went wrong, as one word for the host.
pub fn word(why: &io::Error) -> &'static str {
    /// Another program has the file open and lets nobody else in.
    const SHARING_VIOLATION: i32 = 32;
    match why.kind() {
        _ if cfg!(windows) && why.raw_os_error() == Some(SHARING_VIOLATION) => "in-use",
        ErrorKind::NotFound | ErrorKind::NotADirectory => "not-found",
        ErrorKind::PermissionDenied => "no-access",
        ErrorKind::StorageFull | ErrorKind::QuotaExceeded => "disk-full",
        ErrorKind::IsADirectory | ErrorKind::InvalidInput | ErrorKind::InvalidFilename => "no-file",
        ErrorKind::FileTooLarge => "too-large",
        _ => "disk",
    }
}

/// Reads until `bytes` is full or the file ends, and says how many came.
pub fn read_up_to(file: &mut impl Read, bytes: &mut [u8]) -> io::Result<usize> {
    let mut filled = 0;
    while filled < bytes.len() {
        match file.read(&mut bytes[filled..]) {
            Ok(0) => break,
            Ok(count) => filled += count,
            Err(why) if why.kind() == ErrorKind::Interrupted => {}
            Err(why) => return Err(why),
        }
    }
    Ok(filled)
}

/// Opens a file that others may read, write, rename and delete meanwhile.
pub fn open(path: &Path) -> io::Result<(File, u64)> {
    let file = File::open(path)?;
    let about = file.metadata()?;
    if !about.is_file() {
        return Err(ErrorKind::IsADirectory.into());
    }
    Ok((file, about.len()))
}

/// Another one after each change of the file.
pub fn changed(file: &File) -> io::Result<(u64, Option<SystemTime>)> {
    let about = file.metadata()?;
    Ok((about.len(), about.modified().ok()))
}

/// One piece, when the file still has it. The file is open only for this moment, so it is not held
/// for the person who works on it.
pub fn piece(path: &Path, list: &List, piece: u32) -> io::Result<Option<Vec<u8>>> {
    let (mut file, _) = open(path)?;
    let mut bytes = vec![0; length_of(list.size, piece)];
    file.seek(SeekFrom::Start(begin_of(piece)))?;
    let filled = read_up_to(&mut file, &mut bytes)?;
    Ok((filled == bytes.len() && list.is_right(piece, &bytes)).then_some(bytes))
}

/// A file that is not whole.
pub struct Part(File);

impl Part {
    /// The bytes that are there stay.
    pub fn open(path: &Path, size: u64) -> io::Result<Part> {
        let file = OpenOptions::new()
            .read(true)
            .write(true)
            .create(true)
            .truncate(false)
            .open(path)?;
        // Without it Windows writes zeros up to the first piece that comes, which is anywhere.
        // A disk that cannot do it is only slower.
        sparse(&file, true);
        file.set_len(size)?;
        Ok(Part(file))
    }

    /// A file of another version, which stays as it is.
    pub fn of_old(file: File) -> Part {
        Part(file)
    }

    pub fn read(&mut self, piece: u32, bytes: &mut [u8]) -> io::Result<usize> {
        self.0.seek(SeekFrom::Start(begin_of(piece)))?;
        read_up_to(&mut self.0, bytes)
    }

    pub fn write(&mut self, piece: u32, bytes: &[u8]) -> io::Result<()> {
        debug_assert!(bytes.len() <= PIECE);
        self.0.seek(SeekFrom::Start(begin_of(piece)))?;
        self.0.write_all(bytes)
    }

    /// All is there: it has to be on the disk before the host takes away the old file.
    pub fn finish(self) -> io::Result<()> {
        sparse(&self.0, false);
        self.0.sync_all()
    }
}

#[cfg(windows)]
fn sparse(file: &File, is_sparse: bool) {
    use std::ffi::c_void;
    use std::os::windows::io::AsRawHandle;

    #[link(name = "kernel32")]
    unsafe extern "system" {
        fn DeviceIoControl(
            device: *mut c_void,
            code: u32,
            input: *const c_void,
            input_size: u32,
            output: *mut c_void,
            output_size: u32,
            returned: *mut u32,
            overlapped: *mut c_void,
        ) -> i32;
    }
    const FSCTL_SET_SPARSE: u32 = 0x0009_00C4;

    let input = u8::from(is_sparse);
    let mut returned = 0;
    // SAFETY: the handle is open while `file` is borrowed, `input` is the one byte of
    // FILE_SET_SPARSE_BUFFER, and nothing is written but `returned`.
    unsafe {
        DeviceIoControl(
            file.as_raw_handle(),
            FSCTL_SET_SPARSE,
            (&raw const input).cast(),
            1,
            std::ptr::null_mut(),
            0,
            &mut returned,
            std::ptr::null_mut(),
        );
    }
}

#[cfg(not(windows))]
fn sparse(_: &File, _: bool) {}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::PathBuf;

    /// A folder in the one of the build, which is gone when the test ends.
    struct Folder(PathBuf);

    impl Folder {
        fn new(name: &str) -> Folder {
            let program = std::env::current_exe().unwrap();
            let name = format!("disk-{name}-{}", std::process::id());
            let folder = program.parent().unwrap().join(name);
            std::fs::create_dir_all(&folder).unwrap();
            Folder(folder)
        }
    }

    impl Drop for Folder {
        fn drop(&mut self) {
            let _ = std::fs::remove_dir_all(&self.0);
        }
    }

    fn list_of(data: &[u8]) -> List {
        List {
            size: data.len() as u64,
            hashes: data
                .chunks(PIECE)
                .map(|piece| *blake3::hash(piece).as_bytes())
                .collect(),
        }
    }

    #[test]
    fn a_part_is_written_in_any_order() {
        let folder = Folder::new("part");
        let path = folder.0.join("a.part");
        let data: Vec<u8> = (0..3 * PIECE + 9).map(|at| (at / 1000) as u8).collect();
        let list = list_of(&data);
        let size = data.len() as u64;
        let bytes_of = |piece: u32| {
            let begin = begin_of(piece) as usize;
            &data[begin..begin + length_of(size, piece)]
        };

        let mut part = Part::open(&path, size).unwrap();
        for at in [3, 1] {
            part.write(at, bytes_of(at)).unwrap();
        }
        // What is there can be given while the rest comes.
        assert_eq!(piece(&path, &list, 3).unwrap().unwrap(), bytes_of(3));
        assert_eq!(piece(&path, &list, 0).unwrap(), None);
        drop(part);

        let mut part = Part::open(&path, size).unwrap();
        let mut bytes = vec![0; PIECE];
        assert_eq!(part.read(1, &mut bytes).unwrap(), PIECE);
        assert!(list.is_right(1, &bytes));
        for at in [0, 2] {
            part.write(at, bytes_of(at)).unwrap();
        }
        part.finish().unwrap();
        assert!(std::fs::read(&path).unwrap() == data);
        #[cfg(windows)]
        {
            use std::os::windows::fs::MetadataExt;
            const SPARSE: u32 = 0x200;
            let about = std::fs::metadata(&path).unwrap();
            assert_eq!(about.file_attributes() & SPARSE, 0);
        }

        // One of another size gets the right one.
        drop(Part::open(&path, 5).unwrap());
        assert_eq!(std::fs::metadata(&path).unwrap().len(), 5);
        assert_eq!(piece(&path, &list, 0).unwrap(), None);
        assert_eq!(piece(&path, &list, 3).unwrap(), None);
    }

    #[test]
    fn a_file_can_be_moved_and_deleted_while_it_is_open() {
        let folder = Folder::new("open");
        let (one, other) = (folder.0.join("a"), folder.0.join("b"));
        std::fs::write(&one, b"abc").unwrap();
        let (mut file, size) = open(&one).unwrap();
        assert_eq!(size, 3);
        let before = changed(&file).unwrap();
        std::fs::rename(&one, &other).unwrap();
        std::fs::remove_file(&other).unwrap();
        let mut bytes = [0; 5];
        assert_eq!(read_up_to(&mut file, &mut bytes).unwrap(), 3);
        assert_eq!(&bytes, b"abc\0\0");
        assert_eq!(changed(&file).unwrap(), before);
    }

    #[test]
    fn the_words_for_what_goes_wrong() {
        let folder = Folder::new("words");
        let why = |path: &str| word(&open(&folder.0.join(path)).unwrap_err());
        assert_eq!(why("nothing"), "not-found");
        assert_eq!(why("no/folder"), "not-found");
        assert_eq!(why("a\0b"), "no-file");
        // Windows does not open a folder as a file.
        assert!(["no-file", "no-access"].contains(&why(".")));
        #[cfg(windows)]
        {
            use std::os::windows::fs::OpenOptionsExt;
            let path = folder.0.join("held");
            let held = OpenOptions::new()
                .write(true)
                .create(true)
                .truncate(true)
                .share_mode(0)
                .open(&path)
                .unwrap();
            assert_eq!(word(&open(&path).unwrap_err()), "in-use");
            drop(held);
            open(&path).unwrap();
        }
    }
}
