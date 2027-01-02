// [INPUT]: 用户选定的单声道 WAV，或 PulseAudio 默认设备的 16 kHz 采样。
// [OUTPUT]: 离线转写，长录音在低能量段分块。Blood 处理词对与语气词。
// [POS]: GTK 以单个异步任务调用识别器。模型驻留进程，音频仅在内存中。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#include "../c-api.h"
#include "voco.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <future>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace voice {
using std::string;
using Audio=std::vector<float>;
constexpr size_t rate=16000, limit=rate*300;
struct Result { string text,error; };
inline string base() {
    return std::filesystem::canonical("/proc/self/exe").parent_path().string();
}
inline Result finish(const string &raw,const string &terms,bool clean) {
    std::vector<uint8_t> output(256*1024);
    int n=voco_linux_finish(reinterpret_cast<const uint8_t*>(raw.data()),raw.size(),
        reinterpret_cast<const uint8_t*>(terms.data()),terms.size(),clean,output.data(),output.size());
    if (blood_last_trap_code() || n==-1) return {"","无法整理文字，请检查词典和文本长度。"};
    if (n<0) return {"","请检查第 "+std::to_string(-n-1)+" 行。每行一组词对，最多 256 组，不能重复或连续替换。"};
    return {string(reinterpret_cast<char*>(output.data()),n),""};
}
struct Model {
    string model=base()+"/model.int8.onnx", tokens=base()+"/tokens.txt";
    const SherpaOnnxOfflineRecognizer *engine=nullptr;
    Model() {
        if (!std::filesystem::is_regular_file(model) || !std::filesystem::is_regular_file(tokens)) return;
        SherpaOnnxOfflineRecognizerConfig c{};
        c.feat_config.sample_rate=rate;
        c.feat_config.feature_dim=80;
        c.model_config.sense_voice.model=model.c_str();
        c.model_config.sense_voice.language="auto";
        c.model_config.sense_voice.use_itn=1;
        c.model_config.tokens=tokens.c_str();
        c.model_config.provider="cpu";
        c.model_config.num_threads=3;
        c.decoding_method="greedy_search";
        engine=SherpaOnnxCreateOfflineRecognizer(&c);
    }
    ~Model() { if (engine) SherpaOnnxDestroyOfflineRecognizer(engine); }
};
inline size_t boundary(const Audio &pcm,size_t start) {
    if (pcm.size()-start<=rate*27) return pcm.size();
    double best=1e30;
    size_t cut=start+rate*22;
    for (size_t i=start+rate*18;i<start+rate*24;i+=320) {
        double energy=0;
        for (size_t j=i;j<i+1600;++j) energy+=pcm[j]*pcm[j];
        if (energy<best) { best=energy; cut=i+800; }
    }
    return cut;
}
inline Result decode(const Audio &audio) {
    if (audio.size()<rate/5) return {"","录音太短，请重新说一遍。"};
    static Model model;
    if (!model.engine) return {"","找不到本机模型，请重新安装完整包。"};
    string text;
    for (size_t begin=0;begin<audio.size();) {
        size_t end=boundary(audio,begin);
        Audio chunk(audio.begin()+begin,audio.begin()+end);
        begin=end;
        if (std::none_of(chunk.begin(),chunk.end(),[](float v){return std::abs(v)>0.004f;})) continue;
        chunk.resize(chunk.size()+2400);
        auto *stream=SherpaOnnxCreateOfflineStream(model.engine);
        if (!stream) return {"","无法创建识别任务。"};
        SherpaOnnxAcceptWaveformOffline(stream,rate,chunk.data(),chunk.size());
        SherpaOnnxDecodeOfflineStream(model.engine,stream);
        auto *r=SherpaOnnxGetOfflineStreamResult(stream);
        if (r && r->text && *r->text) {
            if (!text.empty()) text+='\n';
            text+=r->text;
        }
        if (r) SherpaOnnxDestroyOfflineRecognizerResult(r);
        SherpaOnnxDestroyOfflineStream(stream);
        if (!r) return {"","识别出错，请重试。"};
    }
    return text.empty()?Result{"","没有识别到语音，请检查系统麦克风。"}:Result{text,""};
}
inline Result file(const string &path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path,ec) || std::filesystem::file_size(path,ec)>limit*2+65536)
        return {"","请指定 5 分钟内的 16 kHz 单声道 WAV。"};
    auto *wav=SherpaOnnxReadWave(path.c_str());
    if (!wav) return {"","无法读取 WAV。"};
    Audio audio;
    if (wav->samples && wav->sample_rate==int(rate) && wav->num_samples>0 && size_t(wav->num_samples)<=limit)
        audio.assign(wav->samples,wav->samples+wav->num_samples);
    SherpaOnnxFreeWave(wav);
    if (audio.empty()) return {"","需要 16 kHz 单声道 16 位 PCM WAV。"};
    return decode(audio);
}
} // namespace voice
