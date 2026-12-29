//! `skytools win-dlls <package-dir> [--from DIR]...`: every DLL a Windows package's programs import must be beside them.
//! Follows the imports of each .exe/.dll, by its PE import table; one that is missing is copied from the first --from
//! folder that has it for the same processor, and its own imports are followed too. Without --from it only checks.
//! Exit codes: 0 complete, 1 something is missing, 2 bad arguments. (`ldd` can't do this for a package of another
//! processor, and a missing folder must not go unnoticed: the ARM64 zips up to v0.9.2 shipped without SDL3.dll.)
use std::collections::{BTreeMap, BTreeSet, HashMap};
use std::path::{Path, PathBuf};

use object::read::pe::{ImageNtHeaders, PeFile64};
use object::LittleEndian as LE;

/// What Windows 10 / 11 itself has, plus the Vulkan loader, which every GPU driver installs.
const SYSTEM: &[&str] = &[
    "advapi32",
    "bcrypt",
    "bcryptprimitives",
    "cfgmgr32",
    "comctl32",
    "comdlg32",
    "crypt32",
    "cryptbase",
    "d3d11",
    "d3d12",
    "dbghelp",
    "dnsapi",
    "dwmapi",
    "dxgi",
    "gdi32",
    "hid",
    "imm32",
    "iphlpapi",
    "kernel32",
    "kernelbase",
    "msvcrt",
    "ncrypt",
    "ntdll",
    "ole32",
    "oleaut32",
    "powrprof",
    "propsys",
    "psapi",
    "rpcrt4",
    "secur32",
    "setupapi",
    "shcore",
    "shell32",
    "shlwapi",
    "synchronization",
    "ucrtbase",
    "user32",
    "userenv",
    "usp10",
    "uxtheme",
    "version",
    "vulkan-1",
    "wer",
    "winhttp",
    "winmm",
    "winspool.drv",
    "wintrust",
    "ws2_32",
    "xmllite",
];

fn is_system(name: &str) -> bool {
    name.starts_with("api-ms-win-") || name.starts_with("ext-ms-") || {
        SYSTEM.contains(&name.strip_suffix(".dll").unwrap_or(name))
    }
}

/// The processor a PE file is for and the DLLs it imports (lower case).
fn imports(path: &Path) -> Result<(u16, BTreeSet<String>), String> {
    let err = |e: &dyn std::fmt::Display| format!("{}: {e}", path.display());
    let data = std::fs::read(path).map_err(|e| err(&e))?;
    let pe = PeFile64::parse(&*data).map_err(|e| err(&e))?;
    let mut names = BTreeSet::new();
    if let Some(table) = pe.import_table().map_err(|e| err(&e))? {
        let mut it = table.descriptors().map_err(|e| err(&e))?;
        while let Some(d) = it.next().map_err(|e| err(&e))? {
            let name = table.name(d.name.get(LE)).map_err(|e| err(&e))?;
            names.insert(String::from_utf8_lossy(name).to_lowercase());
        }
    }
    Ok((pe.nt_headers().file_header().machine.get(LE).0, names))
}

/// A folder's files by lower-case name (Windows doesn't tell the cases apart, the import tables neither).
fn files(dir: &Path) -> HashMap<String, PathBuf> {
    let entries = std::fs::read_dir(dir).into_iter().flatten().flatten();
    entries.filter(|e| e.path().is_file()).map(|e| (e.file_name().to_string_lossy().to_lowercase(), e.path())).collect()
}

fn folders(dir: &Path, out: &mut Vec<PathBuf>) {
    out.push(dir.to_path_buf());
    let mut subs: Vec<_> = std::fs::read_dir(dir).into_iter().flatten().flatten().map(|e| e.path()).collect();
    subs.sort();
    for sub in subs.into_iter().filter(|p| p.is_dir() && !p.is_symlink()) {
        folders(&sub, out);
    }
}

pub fn main(args: &[String]) -> Result<i32, String> {
    let (mut package, mut from) = (None, Vec::new());
    let mut it = args.iter();
    while let Some(a) = it.next() {
        match a.as_str() {
            "--from" => match it.next() {
                Some(d) => from.push(PathBuf::from(d)),
                None => {
                    eprintln!("skytools win-dlls: --from needs a folder");
                    return Ok(2);
                }
            },
            s if !s.starts_with('-') && package.is_none() => package = Some(PathBuf::from(s)),
            s => {
                eprintln!("skytools win-dlls: unrecognized argument: {s}");
                return Ok(2);
            }
        }
    }
    let Some(package) = package.filter(|p| p.is_dir()) else {
        eprintln!("skytools win-dlls: usage: win-dlls <package-dir> [--from DIR]...");
        return Ok(2);
    };
    let sources: Vec<_> = from.iter().map(|d| files(d)).collect();
    let mut dirs = Vec::new();
    folders(&package, &mut dirs);
    let (mut programs, mut copied) = (0, 0);
    let mut missing: BTreeMap<String, String> = BTreeMap::new(); // the DLL -> a file that needs it
    for dir in dirs {
        // (Windows looks beside the program, so each folder has to be complete by itself)
        let mut have = files(&dir);
        let mut todo: Vec<String> =
            have.keys().filter(|n| n.ends_with(".exe") || n.ends_with(".dll")).cloned().collect();
        todo.sort();
        while let Some(name) = todo.pop() {
            let (machine, needs) = imports(&have[&name])?;
            programs += 1;
            for dll in needs.into_iter().filter(|d| !is_system(d)) {
                if have.contains_key(&dll) {
                    continue;
                }
                let found =
                    sources.iter().filter_map(|s| s.get(&dll)).find(|p| imports(p).is_ok_and(|(m, _)| m == machine));
                let Some(src) = found else {
                    missing.entry(dll).or_insert(name.clone());
                    continue;
                };
                let dst = dir.join(src.file_name().unwrap_or_default());
                std::fs::copy(src, &dst).map_err(|e| format!("{}: {e}", dst.display()))?;
                println!("win-dlls: {} (for {name})", src.display());
                copied += 1;
                have.insert(dll.clone(), dst);
                todo.push(dll);
            }
        }
    }
    for (dll, name) in &missing {
        println!("win-dlls: MISSING {dll}, which {name} needs");
    }
    if programs == 0 {
        return Err(format!("{}: no .exe or .dll in it", package.display()));
    }
    println!("win-dlls: {programs} files, {copied} copied, {} missing", missing.len());
    Ok(i32::from(!missing.is_empty()))
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A small PE32+ file for `machine` that imports `dlls`: headers and one section holding the import table.
    fn pe(machine: u16, dlls: &[&str]) -> Vec<u8> {
        const RVA: u32 = 0x1000;
        let mut sect = vec![0u8; 20 * (dlls.len() + 1)];
        for (i, d) in dlls.iter().enumerate() {
            let at = RVA + sect.len() as u32;
            sect[20 * i + 12..20 * i + 16].copy_from_slice(&at.to_le_bytes());
            sect.extend_from_slice(d.as_bytes());
            sect.push(0);
        }
        sect.resize(0x400, 0);
        let mut b = vec![0u8; 0x200];
        b[..2].copy_from_slice(b"MZ");
        b[0x3c..0x40].copy_from_slice(&0x80u32.to_le_bytes());
        let mut put = |at: usize, v: &[u8]| b[at..at + v.len()].copy_from_slice(v);
        put(0x80, b"PE\0\0");
        put(0x84, &machine.to_le_bytes());
        put(0x86, &1u16.to_le_bytes()); // one section
        put(0x94, &240u16.to_le_bytes()); // the optional header's size
        put(0x98, &0x20bu16.to_le_bytes()); // PE32+
        put(0x98 + 32, &0x1000u32.to_le_bytes());
        put(0x98 + 36, &0x200u32.to_le_bytes());
        put(0x98 + 108, &16u32.to_le_bytes()); // data directories, [1]: imports
        put(0x98 + 120, &RVA.to_le_bytes());
        put(0x98 + 124, &(20 * (dlls.len() as u32 + 1)).to_le_bytes());
        put(0x188, b".idata\0\0");
        put(0x188 + 8, &0x400u32.to_le_bytes());
        put(0x188 + 12, &RVA.to_le_bytes());
        put(0x188 + 16, &0x400u32.to_le_bytes());
        put(0x188 + 20, &0x200u32.to_le_bytes());
        b.extend_from_slice(&sect);
        b
    }

    #[test]
    fn follows_imports_and_reports_what_is_missing() {
        const ARM64: u16 = 0xaa64;
        const X64: u16 = 0x8664;
        let t = std::env::temp_dir().join(format!("skytools-win-dlls-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&t);
        let (pkg, other, msys) = (t.join("pkg"), t.join("x64"), t.join("msys"));
        for d in [&pkg, &other, &msys] {
            std::fs::create_dir_all(d).unwrap();
        }
        let app = pe(ARM64, &["KERNEL32.dll", "api-ms-win-crt-heap-l1-1-0.dll", "vulkan-1.dll", "SDL3.dll"]);
        std::fs::write(pkg.join("app.exe"), app).unwrap();
        std::fs::write(other.join("SDL3.dll"), pe(X64, &[])).unwrap();
        std::fs::write(msys.join("sdl3.dll"), pe(ARM64, &["libz-1.dll"])).unwrap();
        std::fs::write(msys.join("libz-1.dll"), pe(ARM64, &["ucrtbase.dll"])).unwrap();
        std::fs::write(msys.join("unrelated.dll"), pe(ARM64, &[])).unwrap();
        let run = |from: &[&Path]| {
            let mut args = vec![pkg.to_str().unwrap().to_string()];
            for d in from {
                args.extend(["--from".to_string(), d.to_str().unwrap().to_string()]);
            }
            main(&args)
        };
        assert_eq!(run(&[]), Ok(1)); // SDL3.dll isn't there
        assert_eq!(run(&[&t.join("no-such-folder")]), Ok(1)); // the bug: a folder that isn't there copied nothing, silently
        assert_eq!(run(&[&other]), Ok(1)); // another processor's is no use
        assert_eq!(run(&[&other, &msys]), Ok(0)); // it and what it needs itself, nothing else
        assert!(files(&pkg).contains_key("sdl3.dll") && files(&pkg).contains_key("libz-1.dll"));
        assert!(!files(&pkg).contains_key("unrelated.dll"));
        assert_eq!(run(&[]), Ok(0));
        let _ = std::fs::remove_dir_all(&t);
    }
}
