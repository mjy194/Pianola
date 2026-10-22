// Streaming linear scan: the DBT workload. One Decoder kept as a cursor,
// advanced in place; on an invalid instruction resync to start+1, which is
// exactly the policy the pno linear bench uses.
use iced_x86::{Decoder, DecoderOptions, Instruction};
use std::fs;

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let buf = fs::read(&args[1]).expect("bin");
    let rounds: usize = args.get(2).and_then(|s| s.parse().ok()).unwrap_or(8);
    let mut ins = Instruction::default();
    let mut decoded: u64 = 0;
    let mut sink: u64 = 0;

    for _ in 0..rounds {
        decoded = 0;
        let mut d = Decoder::with_ip(64, &buf, 0, DecoderOptions::NONE);
        while d.can_decode() {
            let before = d.position();
            d.decode_out(&mut ins);
            if ins.is_invalid() {
                // Same resync policy as the pno bench: skip exactly one byte.
                d.set_position(before + 1);
                continue;
            }
            decoded += 1;
            sink = sink.wrapping_add(ins.len() as u64);
        }
    }
    println!("{} {}", decoded, sink);
}
