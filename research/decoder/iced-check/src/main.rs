use iced_x86::{Decoder, DecoderOptions, Instruction};
use std::fs::File;
use std::io::{Read, Seek, SeekFrom};

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    if args.len() == 4 && args[0] == "dump" {
        // dump <offset> <len> <file>: linear decode, print "offset len mnemonic"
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
            println!("{} {} {:?}", off, ins.len(), ins.mnemonic());
            off += ins.len() as usize;
        }
        return;
    }
    eprintln!("argc={}", args.len());
    if args.len() == 3 {
        // bench mode: <offset> <len> <file> -> count decodable instructions
        let offs: u64 = args[0].trim_start_matches("0x").parse::<u64>().map(|v| if args[0].starts_with("0x") { u64::from_str_radix(&args[0][2..], 16).unwrap() } else { v }).unwrap();
        let _ = offs;
        let offs = if args[0].starts_with("0x") { u64::from_str_radix(&args[0][2..], 16).unwrap() } else { args[0].parse().unwrap() };
        let len: usize = if args[1].starts_with("0x") { usize::from_str_radix(&args[1][2..], 16).unwrap() } else { args[1].parse().unwrap() };
        let mut f = File::open(&args[2]).unwrap();
        f.seek(SeekFrom::Start(offs)).unwrap();
        let mut code = vec![0u8; len];
        f.read_exact(&mut code).unwrap();
        let mut d = Decoder::new(64, &code, DecoderOptions::NONE);
        let mut ins = Instruction::default();
        let mut n = 0u64;
        let mut bad = 0u64;
        while d.can_decode() {
            d.decode_out(&mut ins);
            if ins.is_invalid() { bad += 1; } else { n += 1; }
        }
        println!("valid={} invalid={} avg_len={:.2}", n, bad, len as f64 / (n + bad) as f64);
        return;
    }
    println!("sizeof(iced Instruction) = {} bytes", std::mem::size_of::<Instruction>());
    println!("sizeof(iced Decoder)     = {} bytes", std::mem::size_of::<iced_x86::Decoder>());
    let code = [0x48u8, 0x8b, 0x4c, 0x04, 0x10, 0x48, 0x83, 0xc0, 0x05, 0xc3];
    let mut d = Decoder::new(64, &code, DecoderOptions::NONE);
    let mut ins = Instruction::default();
    while d.can_decode() {
        d.decode_out(&mut ins);
        println!("{:?} len={} ops={}", ins.mnemonic(), ins.len(), ins.op_count());
    }
}
