use iced_x86::{Decoder, DecoderOptions, Instruction, OpKind, Register};
use std::io::{self, BufRead};

fn parse_hex(s: &str) -> Vec<u8> {
    let t: String = s.chars().filter(|c| c.is_ascii_hexdigit()).collect();
    (0..t.len() / 2)
        .map(|i| u8::from_str_radix(&t[i * 2..i * 2 + 2], 16).unwrap())
        .collect()
}

fn reg_name(r: Register) -> String {
    format!("{:?}", r).to_lowercase()
}

/// Canonical one-line description used for differential comparison.
fn describe(bitness: u32, bytes: &[u8], ip: u64) -> String {
    let mut d = Decoder::with_ip(bitness, bytes, ip, DecoderOptions::NONE);
    let mut ins = Instruction::default();
    d.decode_out(&mut ins);
    if ins.is_invalid() {
        return "INVALID".to_string();
    }
    let mut out = format!("len={} code={:?}", ins.len(), ins.code());
    for i in 0..ins.op_count() {
        let k = ins.op_kind(i);
        out.push_str(&format!(" op{}={}", i, op_kind_str(k)));
        match k {
            OpKind::Register => out.push_str(&format!(";{}", reg_name(ins.op_register(i)))),
            OpKind::Memory => {
                let base = reg_name(ins.memory_base());
                let index = reg_name(ins.memory_index());
                let scale = ins.memory_index_scale();
                let disp = ins.memory_displacement64();
                out.push_str(&format!(
                    ";base={} idx={} scale={} disp=0x{:x} sz={}",
                    base, index, scale, disp, ins.memory_displ_size()
                ));
            }
            OpKind::Immediate8
            | OpKind::Immediate8_2nd
            | OpKind::Immediate8to16
            | OpKind::Immediate8to32
            | OpKind::Immediate8to64
            | OpKind::Immediate16
            | OpKind::Immediate32
            | OpKind::Immediate32to64
            | OpKind::Immediate64 => {
                out.push_str(&format!(";0x{:x}", ins.immediate(i)));
            }
            OpKind::NearBranch16 | OpKind::NearBranch32 | OpKind::NearBranch64 => {
                out.push_str(&format!(";0x{:x}", ins.near_branch_target()));
            }
            _ => {}
        }
    }
    out
}

fn op_kind_str(k: OpKind) -> &'static str {
    match k {
        OpKind::Register => "reg",
        OpKind::Memory => "mem",
        OpKind::Immediate8 => "imm8",
        OpKind::Immediate8_2nd => "imm8_2nd",
        OpKind::Immediate8to16 => "imm8to16",
        OpKind::Immediate8to32 => "imm8to32",
        OpKind::Immediate8to64 => "imm8to64",
        OpKind::Immediate16 => "imm16",
        OpKind::Immediate32 => "imm32",
        OpKind::Immediate32to64 => "imm32to64",
        OpKind::Immediate64 => "imm64",
        OpKind::NearBranch16 => "rel16",
        OpKind::NearBranch32 => "rel32",
        OpKind::NearBranch64 => "rel64",
        _ => "other",
    }
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();

    // probe mode: read "<bitness> <hexbytes> [ip]" lines from stdin, print canonical decode
    if !args.is_empty() && args[0] == "probe" {
        let stdin = io::stdin();
        for line in stdin.lock().lines() {
            let line = line.unwrap();
            let line = line.trim();
            if line.is_empty() || line.starts_with('#') {
                continue;
            }
            let mut it = line.split_whitespace();
            let bitness: u32 = it.next().unwrap().parse().unwrap();
            let hex = it.next().unwrap_or("");
            let ip: u64 = it
                .next()
                .map(|v| {
                    if let Some(h) = v.strip_prefix("0x") {
                        u64::from_str_radix(h, 16).unwrap()
                    } else {
                        v.parse().unwrap()
                    }
                })
                .unwrap_or(0);
            let bytes = parse_hex(hex);
            println!("{}", describe(bitness, &bytes, ip));
        }
        return;
    }

    if args.len() == 4 && (args[0] == "dump" || args[0] == "dump_full") {
        use std::fs::File;
        use std::io::{Read, Seek, SeekFrom};
        let full = args[0] == "dump_full";
        let offs: u64 = if args[1].starts_with("0x") { u64::from_str_radix(&args[1][2..], 16).unwrap() } else { args[1].parse().unwrap() };
        let len: usize = if args[2].starts_with("0x") { usize::from_str_radix(&args[2][2..], 16).unwrap() } else { args[2].parse().unwrap() };
        let mut f = File::open(&args[3]).unwrap();
        f.seek(SeekFrom::Start(offs)).unwrap();
        let mut code = vec![0u8; len];
        f.read_exact(&mut code).unwrap();
        let mut d = Decoder::new(64, &code, DecoderOptions::NONE);
        let mut ins = Instruction::default();
        let mut off: usize = 0;
        while d.can_decode() {
            d.decode_out(&mut ins);
            if full {
                println!("{} {} {}", off, ins.len(), describe(64, &code[off..], offs + off as u64));
            } else {
                println!("{} {} {:?}", off, ins.len(), ins.mnemonic());
            }
            off += ins.len() as usize;
        }
        return;
    }

    println!("sizeof(iced Instruction) = {} bytes", std::mem::size_of::<Instruction>());
    println!("sizeof(iced Decoder)     = {} bytes", std::mem::size_of::<iced_x86::Decoder>());
}
