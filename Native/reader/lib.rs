// [INPUT]: 接收已校验的 Mini Web 目录、语种、句子与采样缓冲区。
// [OUTPUT]: 输出单声道 24 kHz PCM。失败时返回零，禁止播放截断音频。
// [POS]: 隔离 Pokka 与 TinyASR 的 Rust 依赖。串行合成队列负责卸载。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
use pokka_core::{GenParams, PokkaFrontend, PokkaModel};
use std::{
    ffi::{c_char, CStr},
    path::Path,
    sync::Mutex,
};

static ENGINE: Mutex<Option<(PokkaFrontend, PokkaModel)>> = Mutex::new(None);

#[no_mangle]
pub extern "C" fn voco_pokka_release() {
    *ENGINE.lock().unwrap_or_else(|e| e.into_inner()) = None;
}

// ==== C 调用端保证字符串以零结尾，缓冲区至少容纳 capacity 个样本 ====
#[no_mangle]
pub unsafe extern "C" fn voco_pokka_pcm(
    root: *const c_char,
    input: *const c_char,
    english: bool,
    male: bool,
    out: *mut i16,
    capacity: usize,
) -> usize {
    std::panic::catch_unwind(|| {
        let text = CStr::from_ptr(input).to_str().ok()?;
        let dir = Path::new(CStr::from_ptr(root).to_str().ok()?);
        let mut saved = ENGINE.lock().unwrap_or_else(|e| e.into_inner());
        if saved.is_none() {
            *saved = Some((
                PokkaFrontend::from_bundle_dir(dir).ok()?,
                PokkaModel::from_dir(dir, true).ok()?,
            ));
        }
        let (frontend, model) = saved.as_ref()?;
        let voice = if !english {
            "zh"
        } else if male {
            "en-us-m"
        } else {
            "en-us-f"
        };
        let (frames, latents) = model.resolve_voice(voice, None).ok()?;
        let lang = if english { "en" } else { "zh" };
        let dialect = english.then_some("en-US");
        let defaults = &model.config.defaults;
        let mut written = 0;
        for (part, _) in frontend.split_text_for_tts(
            text,
            lang,
            dialect,
            pokka_core::chunking::default_max_tokens(lang),
        ) {
            let ids = frontend.encode(lang, &part, dialect);
            if ids.len() <= 1 + usize::from(english) {
                continue;
            }
            let params = GenParams {
                max_steps: pokka_core::default_chunk_max_steps(ids.len()).max(64),
                temp: defaults.temp,
                eos_threshold: defaults.eos_threshold,
                steps_after_eos: defaults.steps_after_eos,
                min_steps_before_eos: defaults.min_steps_before_eos,
                ..Default::default()
            };
            let (pcm, stats) = model.synthesize_tokens(&ids, latents, frames, &params, None);
            if stats.steps >= params.max_steps {
                return None;
            }
            let mut sound = pokka_core::trim_chunk_silence(&pcm);
            if sound.is_empty() || written + sound.len() > capacity {
                return None;
            }
            pokka_core::apply_edge_fade(&mut sound, 120);
            for sample in sound {
                if !sample.is_finite() {
                    return None;
                }
                out.add(written)
                    .write((sample.clamp(-1., 1.) * 32767.) as i16);
                written += 1;
            }
        }
        Some(written)
    })
    .ok()
    .flatten()
    .unwrap_or(0)
}
