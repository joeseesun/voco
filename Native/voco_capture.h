// [INPUT]: 录音引擎提供输入格式和每批音频。系统听写请求可为空。
// [OUTPUT]: 录音中按需复制最近六秒供本地字幕使用。复用本句的转换缓冲，返回电平和单声道 16 kHz PCM。
// [POS]: 每次录音单独持有。关闭时隔离晚到的音频，后续录音不共享转换器。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import <AVFoundation/AVFoundation.h>
#import <Speech/Speech.h>

@interface VocoCaptureBuffer : NSObject {
    NSLock *_lock;
    NSMutableData *_pcm;
    AVAudioConverter *_converter;
    AVAudioPCMBuffer *_scratch;
    SFSpeechAudioBufferRecognitionRequest *_speech;
}
- (instancetype)initWithInput:(AVAudioFormat *)input speech:(SFSpeechAudioBufferRecognitionRequest *)speech;
- (double)consume:(AVAudioPCMBuffer *)buffer;
- (NSData *)previewPCM;
- (NSData *)close;
@end

@implementation VocoCaptureBuffer
- (instancetype)initWithInput:(AVAudioFormat *)input speech:(SFSpeechAudioBufferRecognitionRequest *)speech {
    if (!(self = [super init])) return nil;
    if (!input.channelCount || input.sampleRate <= 0) return nil;
    AVAudioFormat *out = [[AVAudioFormat alloc] initWithCommonFormat:AVAudioPCMFormatInt16 sampleRate:16000 channels:1 interleaved:NO];
    _converter = [[AVAudioConverter alloc] initFromFormat:input toFormat:out];
    if (!_converter) return nil;
    _converter.primeMethod = AVAudioConverterPrimeMethod_None;
    _lock = [NSLock new];
    _pcm = [NSMutableData data];
    _speech = speech;
    return self;
}
- (double)consume:(AVAudioPCMBuffer *)buffer {
    [_lock lock];
    @try {
        if (!_pcm || !buffer.frameLength || ![buffer.format isEqual:_converter.inputFormat]) return -1;
        [_speech appendAudioPCMBuffer:buffer];
        AVAudioFrameCount cap = (AVAudioFrameCount)ceil(buffer.frameLength * (16000.0 / buffer.format.sampleRate)) + 64;
        if (_scratch.frameCapacity < cap)
            _scratch = [[AVAudioPCMBuffer alloc] initWithPCMFormat:_converter.outputFormat frameCapacity:cap];
        if (!_scratch) return -1;
        _scratch.frameLength = 0;
        __block BOOL given = NO;
        AVAudioConverterOutputStatus status = [_converter convertToBuffer:_scratch error:nil
            withInputFromBlock:^AVAudioBuffer *(AVAudioPacketCount n, AVAudioConverterInputStatus *state) {
                if (given) { *state = AVAudioConverterInputStatus_NoDataNow; return nil; }
                given = YES;
                *state = AVAudioConverterInputStatus_HaveData;
                return buffer;
            }];
        if (status == AVAudioConverterOutputStatus_Error || !_scratch.frameLength || !_scratch.int16ChannelData) return -1;
        const int16_t *samples = _scratch.int16ChannelData[0];
        AVAudioFrameCount count = _scratch.frameLength;
        [_pcm appendBytes:samples length:count*sizeof(*samples)];
        double sum = 0;
        for (AVAudioFrameCount i=0; i<count; i++) {
            double v = samples[i]/32768.0;
            sum += v*v;
        }
        return sqrt(sum/count);
    } @finally { [_lock unlock]; }
}
- (NSData *)previewPCM {
    if (![_lock tryLock]) return nil;
    @try {
        NSUInteger length = MIN(_pcm.length, 6 * 16000 * sizeof(int16_t));
        if (length < 16000 * sizeof(int16_t)) return nil;
        return [_pcm subdataWithRange:NSMakeRange(_pcm.length-length,length)];
    } @finally { [_lock unlock]; }
}
- (NSData *)close {
    [_lock lock];
    NSData *pcm = _pcm;
    _pcm = nil;
    SFSpeechAudioBufferRecognitionRequest *speech = _speech;
    _speech = nil;
    [_lock unlock];
    [speech endAudio];
    return pcm;
}
@end

// ==== macOS 27 通过返回值报告安装失败。旧系统在设备切换期间可能抛出异常 ====
static BOOL voco_start_engine(AVAudioEngine *engine, AVAudioInputNode *input, AVAudioFormat *format, AVAudioNodeTapBlock tap) {
    BOOL attached = NO;
    @try {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 270000
        if (@available(macOS 27.0, *)) {
            if (![input installTapOnBus:0 bufferSize:512 format:format error:nil block:tap]) return NO;
        }
#endif
#if __MAC_OS_X_VERSION_MIN_REQUIRED < 270000
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 270000
        else
#endif
        {
            [input installTapOnBus:0 bufferSize:512 format:format block:tap];
        }
#endif
        attached = YES;
        [engine prepare];
        if ([engine startAndReturnError:nil]) return YES;
    } @catch (NSException *exception) {
        if (![exception.name isEqual:NSInvalidArgumentException] &&
            ![exception.name isEqual:NSInternalInconsistencyException] &&
            ![exception.name isEqual:@"com.apple.coreaudio.avfaudio"]) @throw;
    }
    if (attached) [input removeTapOnBus:0];
    return NO;
}
