use std::collections::BTreeMap;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicUsize, Ordering};
use w10m_pack::cm;
use w10m_pack::index::{Codec, Pack};
use w10m_pack::pe::{self, Kind, Seg};
use w10m_pack::{appx, pack, unpack};

/// Numbers that look random and are the same in every run.
struct Numbers(u64);
impl Numbers {
    fn next(&mut self) -> u64 {
        self.0 = self.0.wrapping_mul(0x5851F42D4C957F2D).wrapping_add(0x14057B7EF767814F);
        self.0 >> 33
    }
    fn bytes(&mut self, n: usize) -> Vec<u8> {
        (0..n).map(|_| self.next() as u8).collect()
    }
    /// Words from a small set, and now and then something said before.
    fn text(&mut self, n: usize) -> Vec<u8> {
        let mut b: Vec<u8> = Vec::new();
        while b.len() < n {
            if self.next() % 40 == 0 && b.len() > 300 {
                let at = self.next() as usize % (b.len() - 200);
                let len = 20 + self.next() as usize % 180;
                b.extend_from_within(at..at + len);
            } else {
                b.extend_from_slice(format!("{:x}=\"{}\" ", self.next() % 700, self.next() % 30).as_bytes());
            }
        }
        b.truncate(n);
        b
    }
}

/// A program for ARM64 (`thumb`: ARM32) with code, a table of functions, relocations and data.
fn program(r: &mut Numbers, thumb: bool, size: usize) -> Vec<u8> {
    let machine: u16 = if thumb { 0x1c4 } else { 0xaa64 };
    let mut d = vec![0u8; 0x400];
    d[..2].copy_from_slice(b"MZ");
    d[0x3c] = 0x80;
    d[0x80..0x84].copy_from_slice(b"PE\0\0");
    let put16 = |d: &mut Vec<u8>, o: usize, v: u16| d[o..o + 2].copy_from_slice(&v.to_le_bytes());
    let put32 = |d: &mut Vec<u8>, o: usize, v: u32| d[o..o + 4].copy_from_slice(&v.to_le_bytes());
    let optional: usize = if thumb { 224 } else { 240 };
    put16(&mut d, 0x84, machine);
    put16(&mut d, 0x86, 4);
    put16(&mut d, 0x94, optional as u16);
    put16(&mut d, 0x98, if thumb { 0x10b } else { 0x20b });
    put32(&mut d, 0x98 + 60, 0x400);
    let directories = 0x98 + if thumb { 96 } else { 112 };
    put32(&mut d, directories - 4, 16);
    let size = size.next_multiple_of(0x200);
    let pdata = 0x1000usize;
    let reloc = 0x600usize;
    let sections = [(".text", size, 0x60000020u32), (".pdata", pdata, 0x40000040), (".reloc", reloc, 0x42000040), (".data", 0x800, 0xC0000040)];
    let (mut raw, mut rva) = (0x400usize, 0x1000usize);
    for (i, (name, n, flags)) in sections.iter().enumerate() {
        let h = 0x98 + optional + i * 40;
        d[h..h + name.len()].copy_from_slice(name.as_bytes());
        put32(&mut d, h + 8, *n as u32);
        put32(&mut d, h + 12, rva as u32);
        put32(&mut d, h + 16, *n as u32);
        put32(&mut d, h + 20, raw as u32);
        put32(&mut d, h + 36, *flags);
        if i == 1 || i == 2 {
            let k = directories + 8 * if i == 1 { 3 } else { 5 };
            put32(&mut d, k, rva as u32);
            put32(&mut d, k + 4, *n as u32);
        }
        raw += n;
        rva = (rva + n).next_multiple_of(0x1000);
    }
    // Code: calls, page addresses, and anything.
    for _ in 0..size / 4 {
        let w = match r.next() % 4 {
            0 if thumb => 0xD000F000u32 | (r.next() as u32 & 0x2FFF07FF),
            0 => 0x94000000 | (r.next() as u32 & 0x3FFFFFF),
            1 if !thumb => 0x90000000 | (r.next() as u32 & 0x60FFFFFF),
            2 => 0xA9BF7BFD,
            _ => r.next() as u32,
        };
        d.extend_from_slice(&w.to_le_bytes());
    }
    let mut at = 0x1000u32;
    for _ in 0..pdata / 8 {
        at += 4 * (1 + r.next() as u32 % 50);
        d.extend_from_slice(&at.to_le_bytes());
        d.extend_from_slice(&(r.next() as u32 | 1).to_le_bytes());
    }
    let mut left = reloc;
    let mut page = 0x1000u32;
    while left > 0 {
        let n = 0x100.min(left);
        d.extend_from_slice(&page.to_le_bytes());
        d.extend_from_slice(&(n as u32).to_le_bytes());
        (0..(n - 8) / 2).for_each(|i| d.extend_from_slice(&(0xA000 | (i * 8) as u16).to_le_bytes()));
        page += 0x1000;
        left -= n;
    }
    d.extend(r.text(0x800));
    d
}

/// A zip file as MakeAppx writes them, or with streams of zlib's level 9.
fn package(files: &[(&str, Vec<u8>, Option<u8>)]) -> Vec<u8> {
    let (mut d, mut directory) = (Vec::new(), Vec::new());
    for (name, data, how) in files {
        let mut stream = Vec::new();
        match how {
            Some(h) => appx::deflate(data, *h, &mut stream).unwrap(),
            None => stream.extend_from_slice(data),
        }
        let mut head = vec![20, 0, 0, 0];
        head.extend_from_slice(&if how.is_some() { 8u16 } else { 0 }.to_le_bytes());
        head.extend_from_slice(&[0; 4]);
        head.extend_from_slice(&crc32fast::hash(data).to_le_bytes());
        head.extend_from_slice(&(stream.len() as u32).to_le_bytes());
        head.extend_from_slice(&(data.len() as u32).to_le_bytes());
        head.extend_from_slice(&(name.len() as u32).to_le_bytes());
        directory.extend_from_slice(b"PK\x01\x02\x14\x00");
        directory.extend_from_slice(&head);
        directory.extend_from_slice(&[0; 10]);
        directory.extend_from_slice(&(d.len() as u32).to_le_bytes());
        directory.extend_from_slice(name.as_bytes());
        d.extend_from_slice(b"PK\x03\x04");
        d.extend_from_slice(&head);
        d.extend_from_slice(name.as_bytes());
        d.extend_from_slice(&stream);
    }
    let at = d.len() as u32;
    d.extend_from_slice(&directory);
    d.extend_from_slice(b"PK\x05\x06\0\0\0\0");
    d.extend_from_slice(&(files.len() as u16).to_le_bytes());
    d.extend_from_slice(&(files.len() as u16).to_le_bytes());
    d.extend_from_slice(&(directory.len() as u32).to_le_bytes());
    d.extend_from_slice(&at.to_le_bytes());
    d.extend_from_slice(&[0; 2]);
    d
}

struct Temporary(PathBuf);
impl Temporary {
    fn new(name: &str) -> Temporary {
        let p = std::env::temp_dir().join(format!("w10m-pack-{}-{name}", std::process::id()));
        fs::create_dir_all(&p).unwrap();
        Temporary(p)
    }
}
impl Drop for Temporary {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}

fn whole(len: usize, kind: Kind) -> impl FnMut(&[u8]) -> Option<Seg> {
    move |before: &[u8]| (before.len() < len).then(|| Seg { len: len - before.len(), kind })
}

#[test]
fn strong_codec() {
    let mut r = Numbers(1);
    for kind in [Kind::Other, Kind::Arm64, Kind::Thumb, Kind::Pdata, Kind::Reloc, Kind::Data64, Kind::Data32, Kind::Text] {
        for data in [vec![], vec![7], r.bytes(5000), r.text(60000), vec![0; 70000], r.bytes(40).repeat(900)] {
            let packed = cm::compress(&data, 18, whole(data.len(), kind), |_, _| ());
            let mut out = vec![0; data.len()];
            cm::decompress(&packed, &mut out, 18, whole(data.len(), kind)).unwrap();
            assert!(out == data, "{kind:?}, {} bytes", data.len());
        }
    }
}

/// Damaged data must give an error or wrong bytes, which the hash of the block shows, but nothing worse.
#[test]
fn strong_codec_with_damaged_data() {
    let mut r = Numbers(2);
    let data = r.text(20000);
    let packed = cm::compress(&data, 16, whole(data.len(), Kind::Text), |_, _| ());
    for i in 0..60 {
        let mut p = packed.clone();
        if i % 3 == 0 {
            p.truncate(r.next() as usize % p.len());
        } else {
            let at = r.next() as usize % p.len();
            p[at] ^= 1 << (i % 8);
        }
        let mut out = vec![0; data.len()];
        let _ = cm::decompress(&p, &mut out, 16, whole(data.len(), Kind::Arm64));
    }
}

#[test]
fn rewriting_programs() {
    let mut r = Numbers(3);
    for thumb in [false, true] {
        let d = program(&mut r, thumb, 50000);
        let kinds: Vec<Kind> = pe::parts(&d, d.len()).iter().map(|p| p.kind).collect();
        for k in [if thumb { Kind::Thumb } else { Kind::Arm64 }, Kind::Pdata, Kind::Reloc] {
            assert!(kinds.contains(&k), "{thumb}: {kinds:?}");
        }
        // With any damage in the headers too: it must stay reversible.
        for i in 0..400 {
            let mut x = d.clone();
            for _ in 0..i % 5 {
                let at = r.next() as usize % 0x400;
                x[at] = r.next() as u8;
            }
            if i % 7 == 0 {
                x.truncate(r.next() as usize % x.len());
            }
            let before = x.clone();
            pe::rewrite(&mut x, false);
            assert!(i > 0 || x != before);
            pe::rewrite(&mut x, true);
            assert!(x == before, "round {i}, thumb {thumb}");
        }
    }
    for w in [0, u32::MAX, 0xF9400000, 0x91000000].into_iter().chain((0..100000).map(|_| r.next() as u32)) {
        assert_eq!(pe::arm64_fields_back(pe::arm64_fields(w)), w);
    }
}

fn make_tree(root: &Path) {
    let mut r = Numbers(4);
    let put = |path: &str, d: &[u8]| {
        let p = root.join(path);
        fs::create_dir_all(p.parent().unwrap()).unwrap();
        fs::write(p, d).unwrap();
    };
    let dll = program(&mut r, false, 300000);
    let mut newer = dll.clone();
    newer[0x5000..0x5100].fill(3);
    put("c/Windows/System32/ntdll.dll", &dll);
    put("c/Windows/System32/copy.dll", &dll);
    put("c/Windows/System32/ntdll2.dll", &newer);
    put("c/Windows/SysArm32/ntdll.dll", &program(&mut r, true, 200000));
    put("c/Windows/empty.txt", b"");
    put("c/Windows/one byte", b"1");
    put("c/Windows/\u{4E2D}\u{6587} [a].xml", &r.text(100000));
    put("c/Windows/noise.png", &[b"\x89PNG".to_vec(), r.bytes(50000)].concat());
    fs::create_dir_all(root.join("c/Data/nothing in here")).unwrap();
    let inner = package(&[("a.xml", r.text(200000), Some(appx::FLUSHED)), ("ntdll.dll", dll.clone(), Some(appx::FLUSHED)), ("AppxSignature.p7x", r.bytes(3000), Some(9)), ("s", r.bytes(100), None)]);
    let bundle = package(&[("app_arm.appx", inner.clone(), None), ("b.xml", r.text(500), Some(6))]);
    put("c/Programs/app.appx", &inner);
    put("c/Programs/app.appxbundle", &bundle);
    // One that breaks off, and a stream that zlib cannot have made.
    put("c/Programs/broken.appx", &bundle[..bundle.len() / 2]);
    let mut strange = package(&[("x", vec![5; 9], Some(9))]);
    let at = strange.windows(4).position(|w| w == b"PK\x01\x02").unwrap();
    strange[at - 1] ^= 0x40;
    put("c/Programs/strange.zip", &strange);
    put("security.tsv", &r.text(3000));
    put("report.json", b"{}");
}

fn options(codec: Codec) -> pack::Options {
    let attributes = BTreeMap::from([("c/windows/empty.txt".to_string(), 6)]);
    pack::Options { codec, block: 700_000, table: 18, threads: 3, time: 1_500_000_000, attributes, sample: 1, mix_machines: false, skip: vec!["report.json".into()], dump: None }
}

fn tree(root: &Path) -> BTreeMap<String, Option<Vec<u8>>> {
    fn go(root: &Path, at: &Path, out: &mut BTreeMap<String, Option<Vec<u8>>>) {
        for e in fs::read_dir(at).unwrap() {
            let p = e.unwrap().path();
            let name = p.strip_prefix(root).unwrap().to_str().unwrap().to_string();
            out.insert(name, p.is_file().then(|| fs::read(&p).unwrap()));
            if p.is_dir() {
                go(root, &p, out);
            }
        }
    }
    let mut out = BTreeMap::new();
    go(root, root, &mut out);
    out
}

fn how(update: bool, repair: bool) -> unpack::Options {
    unpack::Options { threads: 2, memory: None, update, repair }
}

fn quiet(_: unpack::Status) -> bool {
    true
}

#[test]
fn whole_image() {
    let t = Temporary::new("image");
    let (from, mut to) = (t.0.join("from"), PathBuf::new());
    make_tree(&from);
    let mut expected = tree(&from);
    expected.remove("report.json");
    for codec in [Codec::Cm, Codec::Lzma] {
        to = t.0.join(format!("to {codec:?}"));
        // Inside of another file, as in an APK.
        let file = t.0.join(format!("{codec:?}.w10p"));
        let r = pack::pack(&from, &file, &options(codec)).unwrap();
        assert!(r.blocks > 1 && r.packed < r.bytes / 2);
        let again = t.0.join("again");
        pack::pack(&from, &again, &pack::Options { threads: 1, ..options(codec) }).unwrap();
        assert!(fs::read(&file).unwrap() == fs::read(&again).unwrap(), "the same files give the same pack");
        let apk = t.0.join("apk");
        fs::write(&apk, [&[9u8; 777][..], &fs::read(&file).unwrap(), b"the end"].concat()).unwrap();
        let p = Pack::open(fs::File::open(&apk).unwrap(), 777, Some(r.packed)).unwrap();
        assert!(Pack::open(fs::File::open(&apk).unwrap(), 776, Some(r.packed)).is_err());

        // Interrupted again and again, at another place each time.
        let mut rounds = 0;
        loop {
            let heard = AtomicUsize::new(0);
            match unpack::unpack(&p, &to, &how(true, false), &|_| heard.fetch_add(1, Ordering::Relaxed) < rounds) {
                Ok(_) => break,
                Err(e) => assert_eq!(e, "stopped"),
            }
            rounds += 1;
            assert!(rounds < 100);
        }
        let mut found = tree(&to);
        assert_eq!(found.remove(unpack::MARK), Some(Some(format!("{}\n", p.id).into_bytes())));
        assert_eq!(found.remove(unpack::INDEX), Some(Some(p.raw.clone())));
        assert!(found.keys().eq(expected.keys()), "{:?}", found.keys());
        assert!(found == expected);
        assert_eq!(unpack::verify(&p, &to, 2).unwrap(), 13);
        // Nothing to do the second time; and another image needs permission to replace it.
        fs::write(to.join("c/new"), b"").unwrap();
        unpack::unpack(&p, &to, &how(true, false), &quiet).unwrap();
        assert!(to.join("c/new").exists());
    }
    let p = Pack::open(fs::File::open(t.0.join("Cm.w10p")).unwrap(), 0, None).unwrap();
    assert!(unpack::unpack(&p, &to, &how(false, false), &quiet).is_err());
    fs::remove_file(to.join("c/Windows/one byte")).unwrap();
    assert!(unpack::verify(&p, &to, 2).unwrap_err().contains("one byte"));
    assert!(!t.0.join("to Lzma.part").exists());
}

#[test]
fn damage_is_noticed() {
    let t = Temporary::new("damage");
    let from = t.0.join("from");
    make_tree(&from);
    let file = t.0.join("pack");
    pack::pack(&from, &file, &options(Codec::Lzma)).unwrap();
    let good = fs::read(&file).unwrap();
    let mut r = Numbers(5);
    for i in 0..40 {
        let mut d = good.clone();
        let at = if i < 10 { good.len() - 1 - i } else { r.next() as usize % good.len() };
        d[at] ^= 0x10;
        fs::write(&file, &d).unwrap();
        let to = t.0.join(format!("to{i}"));
        let all = Pack::open(fs::File::open(&file).unwrap(), 0, None)
            .and_then(|p| unpack::unpack(&p, &to, &how(false, false), &quiet));
        assert!(all.is_err(), "byte {at}");
        assert!(!to.exists());
    }
}

/// Runs until it is complete, and is stopped at another place each time.
fn stubborn(p: &Pack, to: &Path, o: &unpack::Options) {
    for round in 0..400 {
        let heard = AtomicUsize::new(0);
        match unpack::unpack(p, to, o, &|_| heard.fetch_add(1, Ordering::Relaxed) < round) {
            Ok(_) => return assert!(round > 0),
            Err(e) => assert_eq!(e, "stopped"),
        }
    }
    panic!("it never ends");
}

/// Without the unpacker's own files.
fn drive(root: &Path) -> BTreeMap<String, Option<Vec<u8>>> {
    let mut t = tree(root);
    t.remove(unpack::MARK).unwrap();
    t.remove(unpack::INDEX).unwrap();
    t
}

#[test]
fn back_to_the_pack() {
    let t = Temporary::new("repair");
    let (from, to, file) = (t.0.join("from"), t.0.join("to"), t.0.join("pack"));
    make_tree(&from);
    pack::pack(&from, &file, &options(Codec::Lzma)).unwrap();
    let p = Pack::open(fs::File::open(&file).unwrap(), 0, None).unwrap();
    unpack::unpack(&p, &to, &how(false, false), &quiet).unwrap();
    let good = drive(&to);
    let r = unpack::unpack(&p, &to, &how(true, true), &quiet).unwrap();
    assert_eq!((r.work, r.files, r.removed, r.blocks), (unpack::Work::Repair, 0, 0, 0));

    // What has a copy elsewhere comes from there, without the pack's blocks.
    fs::remove_file(to.join("c/Windows/System32/copy.dll")).unwrap();
    fs::create_dir_all(to.join("c/Data/new/more")).unwrap();
    fs::write(to.join("c/Data/new/more/file"), b"x").unwrap();
    fs::create_dir_all(to.join("c.images")).unwrap();
    let r = unpack::unpack(&p, &to, &how(true, true), &quiet).unwrap();
    assert_eq!((r.files, r.removed, r.blocks), (1, 1, 0));
    fs::remove_dir(to.join("c.images")).unwrap(); // beside the drive, not on it
    assert!(drive(&to) == good);

    // Everything else that can happen to files. A change that keeps size and time is found.
    let damage = || {
        let noise = to.join("c/Windows/noise.png");
        let time = fs::metadata(&noise).unwrap().modified().unwrap();
        let mut d = fs::read(&noise).unwrap();
        d[777] ^= 1;
        fs::write(&noise, d).unwrap();
        fs::File::open(&noise).unwrap().set_modified(time).unwrap();
        fs::remove_file(to.join("c/Programs/app.appx")).unwrap();
        fs::write(to.join("c/Programs/app.appxbundle"), b"short").unwrap();
        fs::remove_file(to.join("c/Windows/one byte")).unwrap();
        fs::create_dir_all(to.join("c/Windows/one byte/in it")).unwrap();
        fs::remove_dir(to.join("c/Data/nothing in here")).unwrap();
        fs::write(to.join("c/Data/nothing in here"), b"a file").unwrap();
        fs::write(to.join("c/Windows/System32/new.log"), b"new").unwrap();
        std::os::unix::fs::symlink("/", to.join("c/Windows/link")).unwrap();
    };
    damage();
    stubborn(&p, &to, &how(true, true));
    assert!(drive(&to) == good);
    for path in ["c/Windows", "c/Windows/one byte", "c/Data", "c/Windows/noise.png"] {
        assert_eq!(fs::metadata(to.join(path)).unwrap().modified().unwrap(), std::time::UNIX_EPOCH + std::time::Duration::from_secs(1_500_000_000), "{path}");
    }
    // Without an index it is not known what Windows has changed: another image replaces all of it.
    damage();
    fs::write(from.join("c/Windows/one byte"), b"2").unwrap();
    pack::pack(&from, &file, &options(Codec::Lzma)).unwrap();
    let p = Pack::open(fs::File::open(&file).unwrap(), 0, None).unwrap();
    fs::remove_file(to.join(unpack::INDEX)).unwrap();
    stubborn(&p, &to, &how(true, false));
    unpack::verify(&p, &to, 2).unwrap();
    assert!(!to.join("c/Windows/System32/new.log").exists() && !t.0.join("to.part").exists());
}

#[test]
fn another_image_and_what_windows_has_made() {
    let t = Temporary::new("update");
    let (from, to) = (t.0.join("from"), t.0.join("to"));
    make_tree(&from);
    let mut r = Numbers(6);
    let put = |root: &Path, path: &str, d: &[u8]| {
        fs::create_dir_all(root.join(path).parent().unwrap()).unwrap();
        fs::write(root.join(path), d).unwrap();
    };
    let config = "c/Windows/System32/config";
    for (path, d) in [("Windows/a.dll", "a1"), ("Windows/b.ini", "b1"), ("Windows/gone.dll", "g"), ("Windows/gone.ini", "g"), ("Windows/dir/x", "x"), ("Windows/used/x", "x"),
        ("Programs/Own/App.One/AppxManifest.xml", "m1"), ("Programs/Own/App.One/Assets/a.png", "a"), ("Programs/Own/App.Two/AppxManifest.xml", "m2"),
        ("Data/licence", "l1"), ("Data/eaten", "e"), ("Data/user.ini", "u1"), ("Data/new licence", "n1"), ("Data/Users/DefApps/NTUSER.DAT", "h1"), ("Windows/System32/config/SAM", "s1")] {
        put(&from, &format!("c/{path}"), d.as_bytes());
    }
    let pack = |name: &str| {
        pack::pack(&from, &t.0.join(name), &options(Codec::Lzma)).unwrap();
        Pack::open(fs::File::open(t.0.join(name)).unwrap(), 0, None).unwrap()
    };
    let one = pack("one");

    // The new image.
    for path in ["Windows/gone.dll", "Windows/gone.ini", "Windows/dir/x", "Windows/used/x"] {
        fs::remove_file(from.join("c").join(path)).unwrap();
    }
    fs::remove_dir(from.join("c/Windows/dir")).unwrap();
    fs::remove_dir(from.join("c/Windows/used")).unwrap();
    fs::remove_dir_all(from.join("c/Programs/Own/App.One")).unwrap();
    for (path, d) in [("Windows/a.dll", "a2"), ("Windows/b.ini", "b2"), ("Windows/dir", "now a file"), ("Windows/fresh/y", "y"), ("Windows/both.log", "image"), ("Data/user.ini", "u2"), ("Data/new licence", "n2"),
        ("Data/both", "image"), ("Data/Users/DefApps/NTUSER.DAT", "h2"), ("Windows/System32/config/SAM", "s2"), ("Programs/large", std::str::from_utf8(&r.text(100_000)).unwrap())] {
        put(&from, &format!("c/{path}"), d.as_bytes());
    }
    let two = pack("two");

    unpack::unpack(&one, &to, &how(false, false), &quiet).unwrap();
    // Windows has run.
    for (path, d) in [("Windows/b.ini", "windows"), ("Windows/gone.ini", "windows"), ("Windows/used/own", "o"), ("Windows/BOTH.log", "windows"), ("Data/user.ini", "windows"), ("Data/both", "windows"),
        ("Programs/Own/App.One/AppxManifest.xml", "windows"), ("Programs/Own/App.One/metadata/x", "x"), ("Programs/Own/App.One/Assets/more/y", "y"), ("Programs/Own/App.Two/metadata/x", "x"),
        ("Data/Photos/1.jpg", "p"), ("Windows/own.log", "w"), ("Windows/one byte", "mine")] {
        put(&to, &format!("c/{path}"), d.as_bytes());
    }
    for path in ["Data/licence", "Data/eaten", "Data/new licence"] {
        fs::remove_file(to.join("c").join(path)).unwrap();
    }
    let mut journal = Vec::new();
    for field in [&7u32.to_le_bytes()[..], &[0; 4], &[0; 4]] {
        journal.extend_from_slice(field);
    }
    let file: Vec<u8> = "\\??\\c:\\data\\users\\defapps\\ntuser.dat".encode_utf16().flat_map(u16::to_le_bytes).collect();
    journal.extend_from_slice(&(file.len() as u32).to_le_bytes());
    journal.extend_from_slice(&file);
    journal.extend_from_slice(&[0; 4]);
    put(&to, &format!("{config}/POCKETNT.JOURNAL"), &journal);

    let copy = t.0.join("copy");
    for (path, d) in tree(&to) {
        d.map_or_else(|| fs::create_dir_all(copy.join(&path)).unwrap(), |d| put(&copy, &path, &d));
    }
    stubborn(&two, &copy, &how(true, false));
    let report = unpack::unpack(&two, &to, &how(true, false), &quiet).unwrap();
    assert!(tree(&copy) == tree(&to));
    assert_eq!(report.work, unpack::Work::Update);
    assert_eq!(fs::read_to_string(to.join(unpack::MARK)).unwrap().trim(), two.id);
    let found = drive(&to);
    let read = |path: &str| found.iter().find(|(k, _)| k.eq_ignore_ascii_case(&format!("c/{path}"))).and_then(|(_, d)| d.clone()).map(|d| String::from_utf8_lossy(&d[..d.len().min(20)]).into_owned());
    for (path, d) in [
        ("Windows/a.dll", Some("a2")),               // the image's
        ("Windows/b.ini", Some("b2")),               // changed by both: outside of the users' directories, the image's
        ("Windows/both.log", Some("image")),
        ("Windows/gone.dll", None),
        ("Windows/gone.ini", Some("windows")),
        ("Windows/dir", Some("now a file")),
        ("Windows/used/x", None),
        ("Windows/used/own", Some("o")),
        ("Windows/fresh/y", Some("y")),
        ("Programs/Own/App.Two/metadata/x", Some("x")),
        ("Windows/own.log", Some("w")),
        ("Windows/one byte", Some("mine")),          // the image has not changed it
        ("Data/user.ini", Some("windows")),
        ("Data/both", Some("windows")),
        ("Data/Photos/1.jpg", Some("p")),
        ("Data/licence", None),                      // Windows has used it up
        ("Data/eaten", None),
        ("Data/new licence", Some("n2")),            // this one is another
        ("Data/Users/DefApps/NTUSER.DAT", Some("h1")), // loaded: the journal belongs to it
        ("Windows/System32/config/SAM", Some("s1")),
    ] {
        assert_eq!(read(path).as_deref(), d, "{path}");
    }
    assert_eq!(found[&format!("{config}/POCKETNT.JOURNAL")].as_ref().unwrap(), &journal);
    assert_eq!(found.keys().filter(|k| k.eq_ignore_ascii_case("c/Windows/both.log")).count(), 1);
    // An app that is gone goes with what Windows has added to it, also where the manifest was changed.
    assert!(!found.keys().any(|k| k.contains("App.One")) && found.contains_key("c/Programs/Own/App.Two/AppxManifest.xml"));
    assert!(!t.0.join("to.part").exists());
    assert_eq!(report.notes.len(), 5, "{:?}", report.notes);
    assert_eq!(unpack::unpack(&two, &to, &how(true, false), &quiet).unwrap().work, unpack::Work::Nothing);

    // Only what differs is read from the pack, and back again.
    let r = unpack::unpack(&one, &to, &how(true, false), &quiet).unwrap();
    assert!(r.blocks < one.index.blocks.len(), "{}", r.blocks);
    assert!(unpack::unpack(&two, &to, &how(false, false), &quiet).is_err());
}
