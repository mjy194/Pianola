// Windows-native iced 1.21 decoder throughput snapshot.
// Byte-identical policy to .work/full-isolation-20261023/iced/src/main.rs
// (linear sweep, abort on first invalid, black_box the Instruction), with the
// process invocation shape of research/decoder/iced-check/src/bin/icedscan.rs.
use iced_x86::{Decoder, DecoderOptions, Instruction};
use std::{env, fs, hint::black_box, time::Instant};

#[inline(never)]
fn sweep(b: &[u8]) -> u64 {
    let mut d = Decoder::with_ip(64, b, 0, DecoderOptions::NONE);
    let mut ins = Instruction::default();
    let mut c = 0u64;
    while d.can_decode() {
        let off = d.position();
        d.decode_out(&mut ins);
        black_box(&ins);
        if ins.is_invalid() {
            eprintln!("invalid off={}", off);
            return 0;
        }
        c += 1;
    }
    c
}

fn main() {
    let a: Vec<String> = env::args().collect();
    let b = fs::read(&a[1]).unwrap();
    let reps: usize = a[2].parse().unwrap();
    let warm: usize = a.get(3).map(|x| x.parse().unwrap()).unwrap_or(3);
    let c = sweep(&b);
    if c == 0 {
        std::process::exit(3);
    }
    for _ in 0..warm {
        assert_eq!(sweep(&b), c);
    }
    let t = Instant::now();
    let mut total = 0;
    for _ in 0..reps {
        total += sweep(&b);
    }
    let ns = t.elapsed().as_nanos();
    println!(
        "{{\"count\":{},\"total\":{},\"reps\":{},\"warm\":{},\"ns\":{},\"ns_per_insn\":{:.6},\"ins_size\":{}}}",
        c, total, reps, warm, ns, ns as f64 / total as f64, std::mem::size_of::<Instruction>()
    );
}
