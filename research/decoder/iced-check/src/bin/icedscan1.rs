// One-pass streaming scan, reporting valid/invalid counts so the cost of
// resync is visible and comparable with pno's bench.
use iced_x86::{Decoder, DecoderOptions, Instruction};
use std::fs;

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let buf = fs::read(&args[1]).expect("bin");
    let mut ins = Instruction::default();
    let mut valid: u64 = 0;
    let mut invalid: u64 = 0;
    let mut sink: u64 = 0;

    let mut d = Decoder::with_ip(64, &buf, 0, DecoderOptions::NONE);
    while d.can_decode() {
        let before = d.position();
        d.decode_out(&mut ins);
        if ins.is_invalid() {
            d.set_position(before + 1);
            invalid += 1;
            continue;
        }
        valid += 1;
        sink = sink.wrapping_add(ins.len() as u64);
    }
    println!("valid={} invalid={} sink={}", valid, invalid, sink);
}
