// Throughput baseline: decode every boundary from the iced dump, repeated,
// over the same libc bytes. Single-threaded, no I/O in the loop.
use iced_x86::{Decoder, DecoderOptions, Instruction};
use std::fs;

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let (bin, dump) = (&args[1], &args[2]);
    let buf = fs::read(bin).expect("bin");
    let text = fs::read_to_string(dump).expect("dump");
    let mut starts: Vec<(usize, usize)> = Vec::new();
    for line in text.lines() {
        let mut it = line.split_whitespace();
        if let (Some(a), Some(b)) = (it.next(), it.next()) {
            if let (Ok(a), Ok(b)) = (a.parse::<usize>(), b.parse::<usize>()) {
                starts.push((a, b));
            }
        }
    }
    let mut ins = Instruction::default();
    let mut sink = 0u64;
    for _round in 0..8 {
        for &(off, len) in &starts {
            let end = (off + len).min(buf.len());
            let mut d = Decoder::with_ip(64, &buf[off..end], off as u64, DecoderOptions::NONE);
            d.decode_out(&mut ins);
            sink = sink.wrapping_add(ins.len() as u64);
        }
    }
    println!("{} {}", starts.len(), sink);
}
