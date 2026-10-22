use iced_x86::{Decoder, DecoderOptions, Instruction};
use std::fs;
use std::time::Instant;

fn sweep_stream(buf: &[u8]) -> u64 {
    let mut d = Decoder::with_ip(64, buf, 0, DecoderOptions::NONE);
    let mut ins = Instruction::default();
    let mut count = 0u64;

    while d.can_decode() {
        let before = d.position();
        d.decode_out(&mut ins);
        if ins.is_invalid() {
            let _ = d.set_position(before + 1);
            continue;
        }
        count += 1;
    }
    count
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.len() < 2 {
        eprintln!("usage: {} <raw-text-blob> [iterations]", args[0]);
        std::process::exit(2);
    }
    let buf = fs::read(&args[1]).expect("read file");
    let iters: usize = args.get(2).and_then(|s| s.parse().ok()).unwrap_or(15);

    // Warmup
    let _ = sweep_stream(&buf);

    let mut count = sweep_stream(&buf);
    let mut best_ns = 1e18f64;

    for _ in 0..iters {
        let t0 = Instant::now();
        let c = sweep_stream(&buf);
        let elapsed = t0.elapsed();
        let ns = elapsed.as_secs_f64() * 1e9;

        if c != count {
            count = c;
        }
        if ns < best_ns {
            best_ns = ns;
        }
    }

    let minsn_per_sec = (count as f64) / (best_ns / 1e9) / 1e6;
    let ns_per_insn = best_ns / (count as f64);

    println!(
        "iced stream (cursor)      {:10} insn  {:8.1} Minsn/s  {:7.2} ns/insn",
        count, minsn_per_sec, ns_per_insn
    );
    println!(
        "buffer = {:.1} MB, best of {} iterations",
        buf.len() as f64 / 1048576.0,
        iters
    );
}
