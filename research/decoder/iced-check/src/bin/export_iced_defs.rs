use iced_x86::{Code, EncodingKind, MandatoryPrefix, OpCodeTableKind};
use std::io::{self, BufWriter, Write};

fn json_escape(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    for ch in s.chars() {
        match ch {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c => out.push(c),
        }
    }
    out
}

fn main() {
    let stdout = io::stdout();
    let mut w = BufWriter::new(stdout.lock());
    writeln!(w, "[").unwrap();
    let mut first = true;

    for code in Code::values() {
        let info = code.op_code();
        if !info.is_instruction() {
            continue;
        }
        let enc = info.encoding();
        match enc {
            EncodingKind::Legacy | EncodingKind::VEX | EncodingKind::EVEX => {}
            _ => continue,
        }
        let table = info.table();
        match table {
            OpCodeTableKind::Normal
            | OpCodeTableKind::T0F
            | OpCodeTableKind::T0F38
            | OpCodeTableKind::T0F3A => {}
            _ => continue,
        }

        if !first {
            writeln!(w, ",").unwrap();
        }
        first = false;

        let pp = match info.mandatory_prefix() {
            MandatoryPrefix::None => "NONE",
            MandatoryPrefix::PNP => "NP",
            MandatoryPrefix::P66 => "66",
            MandatoryPrefix::PF3 => "F3",
            MandatoryPrefix::PF2 => "F2",
        };
        let tbl = match table {
            OpCodeTableKind::Normal => "one",
            OpCodeTableKind::T0F => "0F",
            OpCodeTableKind::T0F38 => "0F38",
            OpCodeTableKind::T0F3A => "0F3A",
            _ => unreachable!(),
        };
        let enc_s = match enc {
            EncodingKind::Legacy => "legacy",
            EncodingKind::VEX => "VEX",
            EncodingKind::EVEX => "EVEX",
            _ => unreachable!(),
        };

        let ops: Vec<String> = info
            .op_kinds()
            .iter()
            .map(|k| format!("\"{:?}\"", k))
            .collect();
        let cpuid: Vec<String> = code
            .cpuid_features()
            .iter()
            .map(|f| format!("\"{:?}\"", f))
            .collect();

        write!(
            w,
            concat!(
                "{{\"code\":\"{:?}\",\"mnemonic\":\"{:?}\",\"encoding\":\"{}\",\"table\":\"{}\",",
                "\"pp\":\"{}\",\"op_code\":{},\"op_code_len\":{},",
                "\"is_group\":{},\"group_index\":{},\"is_rm_group\":{},\"rm_group_index\":{},",
                "\"w\":{},\"is_wig\":{},\"is_wig32\":{},\"l\":{},\"is_lig\":{},",
                "\"mode16\":{},\"mode32\":{},\"mode64\":{},",
                "\"can_broadcast\":{},\"can_er\":{},\"can_sae\":{},",
                "\"can_mask\":{},\"can_zero\":{},\"req_mask\":{},\"can_lock\":{},",
                "\"tuple_type\":\"{:?}\",\"mem_size\":\"{:?}\",\"bcast_mem_size\":\"{:?}\",",
                "\"op_kinds\":[{}],\"cpuid\":[{}],\"op_code_str\":\"{}\",\"insn_str\":\"{}\"}}"
            ),
            code,
            info.mnemonic(),
            enc_s,
            tbl,
            pp,
            info.op_code(),
            info.op_code_len(),
            info.is_group(),
            info.group_index(),
            info.is_rm_group(),
            info.rm_group_index(),
            info.w(),
            info.is_wig(),
            info.is_wig32(),
            info.l(),
            info.is_lig(),
            info.mode16(),
            info.mode32(),
            info.mode64(),
            info.can_broadcast(),
            info.can_use_rounding_control(),
            info.can_suppress_all_exceptions(),
            info.can_use_op_mask_register(),
            info.can_use_zeroing_masking(),
            info.require_op_mask_register(),
            info.can_use_lock_prefix(),
            info.tuple_type(),
            info.memory_size(),
            info.broadcast_memory_size(),
            ops.join(","),
            cpuid.join(","),
            json_escape(info.op_code_string()),
            json_escape(info.instruction_string()),
        )
        .unwrap();
    }
    writeln!(w, "\n]").unwrap();
    w.flush().unwrap();
}
