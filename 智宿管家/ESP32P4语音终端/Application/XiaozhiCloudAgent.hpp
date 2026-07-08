#pragma once

#include <stdint.h>
#include <stddef.h>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/task.h"

class WebSocket;
class OpusEncoderWrapper;
class OpusDecoderWrapper;
class OpusResampler;
struct cJSON;

class XiaozhiCloudAgent {
public:
    static XiaozhiCloudAgent &instance();

    bool startSession();
    void stopSession();
    bool isConnected() const;
    bool sendWakeWord(const char *wake_word);
    void sendPcm(const int16_t *pcm, size_t bytes);

private:
    XiaozhiCloudAgent();
    ~XiaozhiCloudAgent();

    bool loadConfig(std::string &url, std::string &token, int &version);
    bool fetchConfigFromOta(std::string &url, std::string &token, int &version);
    bool saveWebsocketConfig(const cJSON *websocket);
    void clearWebsocketConfig() const;
    bool waitNetworkReady(int timeout_ms) const;
    std::string buildOtaRequestJson() const;
    std::string getOrCreateClientId() const;
    std::string getDeviceMac() const;
    void ensureAudioCodecs();
    bool sendText(const std::string &text);
    void sendHello(int version);
    void sendAbortSpeaking();
    void sendStartListening();
    void sendStopListening();
    void sendToolDescriptors();
    bool isCloudTtsSuppressed() const;
    void handleText(const char *data, size_t len);
    void handleBinary(const char *data, size_t len);
    void prepareAudioOutput();
    void enqueueAudioFrame(const uint8_t *opus, size_t bytes, int sample_rate);
    void writePcmToCodec(const int16_t *pcm, size_t samples, int sample_rate);
    void handleIotCommands(const cJSON *commands);
    std::string toolDescriptorsJson() const;
    void startPcmTask();
    void startAudioTask();
    void processPcmFrame(const int16_t *pcm, size_t bytes);
    static void pcmTask(void *arg);
    static void audioTask(void *arg);

    struct PcmFrame {
        size_t bytes;
        int16_t samples[1024];
    };

    struct AudioFrame {
        int sample_rate;
        size_t bytes;
        uint8_t opus[1024];
    };

    mutable std::recursive_mutex _lock;
    WebSocket *_websocket;
    std::unique_ptr<OpusEncoderWrapper> _encoder;
    std::unique_ptr<OpusDecoderWrapper> _decoder;
    std::unique_ptr<OpusResampler> _output_resampler;
    std::string _session_id;
    int _version;
    int _server_sample_rate;
    int _server_frame_ms;
    bool _connected;
    bool _audio_output_ready;
    bool _sending_audio;
    bool _tts_active;
    bool _audio_buffering;
    TickType_t _drop_tts_until;
    uint32_t _rx_audio_packets;
    uint32_t _tx_audio_packets;
    uint32_t _tx_audio_drops;
    QueueHandle_t _pcm_queue;
    QueueHandle_t _audio_queue;
    TaskHandle_t _pcm_task;
    TaskHandle_t _audio_task;
};
