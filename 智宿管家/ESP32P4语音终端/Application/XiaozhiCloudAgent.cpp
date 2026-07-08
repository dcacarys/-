#include "XiaozhiCloudAgent.hpp"

#include "VoiceAction.hpp"
#include "VoiceFeedback.hpp"
#include "VoiceStatusBar.hpp"
#include "GlobalVoiceControl.hpp"

#include "bsp_board_extra.h"
#include "cJSON.h"
#include "esp_app_format.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_mac.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "http_utils.h"
#include "nvs.h"
#include "opus_decoder.h"
#include "opus_encoder.h"
#include "opus_resampler.h"
#include "tcp_transport.h"
#include "tls_transport.h"
#include "web_socket.h"
#include "wifi_manager.h"

#include <arpa/inet.h>
#include <netdb.h>
#include <string.h>
#include <math.h>
#include <vector>

static const char *TAG = "XiaozhiCloud";
static constexpr int OPUS_FRAME_MS = 60;
static constexpr int CLIENT_SAMPLE_RATE = 16000;
static constexpr int PCM_QUEUE_DEPTH = 1;
static constexpr int AUDIO_QUEUE_DEPTH = 40;
static constexpr UBaseType_t AUDIO_PREBUFFER_FRAMES = 3;
static constexpr uint32_t PCM_TASK_STACK = 32 * 1024;
static constexpr uint32_t AUDIO_TASK_STACK = 10 * 1024;
static constexpr UBaseType_t PCM_TASK_PRIORITY = 3;
static constexpr UBaseType_t AUDIO_TASK_PRIORITY = 5;
static constexpr const char *XIAOZHI_OTA_URL = "https://api.tenclass.net/xiaozhi/ota/";
static constexpr int JSON_LOG_PREVIEW_LEN = 384;
static constexpr int LOCAL_COMMAND_TTS_SUPPRESS_MS = 5000;

struct BinaryProtocol2 {
    uint16_t version;
    uint16_t type;
    uint32_t reserved;
    uint32_t timestamp;
    uint32_t payload_size;
    uint8_t payload[];
} __attribute__((packed));

struct BinaryProtocol3 {
    uint8_t type;
    uint8_t reserved;
    uint16_t payload_size;
    uint8_t payload[];
} __attribute__((packed));

static void log_json_preview(const char *prefix, const char *data, size_t len)
{
    if (!data || len == 0) {
        ESP_LOGI(TAG, "%s len=0", prefix);
        return;
    }

    int preview_len = len > JSON_LOG_PREVIEW_LEN ? JSON_LOG_PREVIEW_LEN : (int)len;
    ESP_LOGI(TAG, "%s len=%u preview=%.*s%s",
             prefix,
             (unsigned)len,
             preview_len,
             data,
             len > JSON_LOG_PREVIEW_LEN ? "..." : "");
}

static std::string json_to_string(const cJSON *item)
{
    if (!item) {
        return "{}";
    }

    char *json = cJSON_PrintUnformatted(item);
    std::string result = json ? json : "{}";
    if (json) {
        cJSON_free(json);
    }
    return result;
}

XiaozhiCloudAgent &XiaozhiCloudAgent::instance()
{
    static XiaozhiCloudAgent agent;
    return agent;
}

XiaozhiCloudAgent::XiaozhiCloudAgent()
    : _websocket(nullptr)
    , _version(1)
    , _server_sample_rate(24000)
    , _server_frame_ms(OPUS_FRAME_MS)
    , _connected(false)
    , _audio_output_ready(false)
    , _sending_audio(false)
    , _tts_active(false)
    , _audio_buffering(false)
    , _drop_tts_until(0)
    , _rx_audio_packets(0)
    , _tx_audio_packets(0)
    , _tx_audio_drops(0)
    , _pcm_queue(nullptr)
    , _audio_queue(nullptr)
    , _pcm_task(nullptr)
    , _audio_task(nullptr)
{
    _pcm_queue = xQueueCreate(PCM_QUEUE_DEPTH, sizeof(PcmFrame));
    _audio_queue = xQueueCreate(AUDIO_QUEUE_DEPTH, sizeof(AudioFrame *));
    startPcmTask();
    startAudioTask();
}

XiaozhiCloudAgent::~XiaozhiCloudAgent()
{
    stopSession();
}

bool XiaozhiCloudAgent::startSession()
{
    std::lock_guard<std::recursive_mutex> guard(_lock);
    if (_connected && _websocket && _websocket->IsConnected()) {
        return true;
    }

    std::string url;
    std::string token;
    int version = 1;
    if (!loadConfig(url, token, version)) {
        VoiceStatusBar::instance().showError("请先配置小智服务");
        return false;
    }

    delete _websocket;
    _websocket = nullptr;
    _version = version > 0 ? version : 1;
    _connected = false;
    _tts_active = false;
    _sending_audio = false;
    _audio_buffering = false;

    if (url.find("wss://") == 0) {
        _websocket = new WebSocket(new TlsTransport());
    } else {
        _websocket = new WebSocket(new TcpTransport());
    }

    if (!token.empty()) {
        if (token.find(" ") == std::string::npos) {
            token = "Bearer " + token;
        }
        _websocket->SetHeader("Authorization", token.c_str());
    }

    std::string mac_str = getDeviceMac();
    std::string client_id = getOrCreateClientId();

    _websocket->SetHeader("Protocol-Version", std::to_string(_version).c_str());
    _websocket->SetHeader("Device-Id", mac_str.c_str());
    _websocket->SetHeader("Client-Id", client_id.c_str());
    _websocket->SetReceiveBufferSize(4096);

    _websocket->OnData([this](const char *data, size_t len, bool binary) {
        if (binary) {
            handleBinary(data, len);
        } else {
            handleText(data, len);
        }
    });
    _websocket->OnDisconnected([this]() {
        {
            std::lock_guard<std::recursive_mutex> guard(_lock);
        _connected = false;
        _tts_active = false;
        _sending_audio = false;
        _audio_buffering = false;
        }
        GlobalVoiceControl::instance().resumeLocalWakeAfterCloudSession();
        VoiceStatusBar::instance().showError("小智已断开");
    });

    VoiceStatusBar::instance().setExecuting("连接小智");
    ESP_LOGI(TAG, "connect websocket url=%s version=%d", url.c_str(), _version);
    if (!_websocket->Connect(url.c_str())) {
        VoiceStatusBar::instance().showError("小智连接失败");
        delete _websocket;
        _websocket = nullptr;
        return false;
    }

    ensureAudioCodecs();
    sendHello(_version);
    ESP_LOGI(TAG, "hello sent");
    _connected = true;
    sendToolDescriptors();
    ESP_LOGI(TAG, "tool descriptors sent");
    VoiceStatusBar::instance().showResult("小智已连接");
    return true;
}

void XiaozhiCloudAgent::stopSession()
{
    if (isConnected()) {
        sendStopListening();
    }

    std::lock_guard<std::recursive_mutex> guard(_lock);
    if (_websocket) {
        _websocket->Close();
        delete _websocket;
        _websocket = nullptr;
    }
    _connected = false;
    _tts_active = false;
    _sending_audio = false;
    _audio_buffering = false;
}

bool XiaozhiCloudAgent::isConnected() const
{
    std::lock_guard<std::recursive_mutex> guard(_lock);
    return _connected && _websocket && _websocket->IsConnected();
}

bool XiaozhiCloudAgent::sendWakeWord(const char *wake_word)
{
    if (!startSession()) {
        return false;
    }
    std::string text = wake_word && wake_word[0] ? wake_word : "你好小智";
    sendText("{\"session_id\":\"" + _session_id + "\",\"type\":\"listen\",\"state\":\"detect\",\"text\":\"" + text + "\"}");
    sendStartListening();
    return true;
}

void XiaozhiCloudAgent::sendPcm(const int16_t *pcm, size_t bytes)
{
    if (!isConnected() || !pcm || bytes == 0) {
        return;
    }
    if (_tts_active) {
        return;
    }
    if (!_pcm_queue) {
        return;
    }
    if (bytes > sizeof(PcmFrame::samples)) {
        bytes = sizeof(PcmFrame::samples);
    }

    PcmFrame frame = {};
    frame.bytes = bytes;
    memcpy(frame.samples, pcm, bytes);
    if (xQueueSend(_pcm_queue, &frame, 0) != pdTRUE) {
        PcmFrame dropped = {};
        xQueueReceive(_pcm_queue, &dropped, 0);
        xQueueSend(_pcm_queue, &frame, 0);
    }
}

void XiaozhiCloudAgent::processPcmFrame(const int16_t *pcm, size_t bytes)
{
    if (!isConnected() || !pcm || bytes == 0) {
        return;
    }
    ensureAudioCodecs();
    if (!_encoder) {
        return;
    }
    if (_sending_audio) {
        _tx_audio_drops++;
        if ((_tx_audio_drops <= 3) || ((_tx_audio_drops % 20) == 0)) {
            ESP_LOGW(TAG, "drop uplink audio while send busy drops=%lu",
                     (unsigned long)_tx_audio_drops);
        }
        return;
    }

    std::vector<int16_t> data(pcm, pcm + bytes / sizeof(int16_t));
    _encoder->Encode(std::move(data), [this](std::vector<uint8_t> &&opus) {
        std::lock_guard<std::recursive_mutex> guard(_lock);
        if (!_websocket || !_websocket->IsConnected() || opus.empty()) {
            return;
        }

        _sending_audio = true;
        int64_t send_start_us = esp_timer_get_time();
        bool sent = false;
        if (_version == 2) {
            std::string serialized;
            serialized.resize(sizeof(BinaryProtocol2) + opus.size());
            auto bp2 = reinterpret_cast<BinaryProtocol2 *>(serialized.data());
            bp2->version = htons(_version);
            bp2->type = 0;
            bp2->reserved = 0;
            bp2->timestamp = 0;
            bp2->payload_size = htonl(opus.size());
            memcpy(bp2->payload, opus.data(), opus.size());
            sent = _websocket->Send(serialized.data(), serialized.size(), true);
        } else if (_version == 3) {
            std::string serialized;
            serialized.resize(sizeof(BinaryProtocol3) + opus.size());
            auto bp3 = reinterpret_cast<BinaryProtocol3 *>(serialized.data());
            bp3->type = 0;
            bp3->reserved = 0;
            bp3->payload_size = htons(opus.size());
            memcpy(bp3->payload, opus.data(), opus.size());
            sent = _websocket->Send(serialized.data(), serialized.size(), true);
        } else {
            sent = _websocket->Send(opus.data(), opus.size(), true);
        }
        _sending_audio = false;
        _tx_audio_packets++;
        int send_ms = (int)((esp_timer_get_time() - send_start_us) / 1000);
        if ((_tx_audio_packets <= 3) || ((_tx_audio_packets % 200) == 0) || !sent || send_ms > 30) {
            ESP_LOGI(TAG, "uplink audio packet=%lu opus=%u send_ms=%d drops=%lu sent=%d",
                     (unsigned long)_tx_audio_packets,
                     (unsigned)opus.size(),
                     send_ms,
                     (unsigned long)_tx_audio_drops,
                     sent ? 1 : 0);
        }
    });
}

void XiaozhiCloudAgent::startPcmTask()
{
    if (_pcm_task || !_pcm_queue) {
        return;
    }

    BaseType_t ret = xTaskCreatePinnedToCoreWithCaps(
        pcmTask,
        "xiaozhi_pcm",
        PCM_TASK_STACK,
        this,
        PCM_TASK_PRIORITY,
        &_pcm_task,
        0,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
    );

    if (ret != pdPASS) {
        ESP_LOGW(TAG, "failed to create PSRAM PCM task, fallback internal stack");
        ret = xTaskCreatePinnedToCore(
            pcmTask,
            "xiaozhi_pcm",
            16 * 1024,
            this,
            PCM_TASK_PRIORITY,
            &_pcm_task,
            0
        );
    }

    if (ret != pdPASS) {
        _pcm_task = nullptr;
        ESP_LOGE(TAG, "failed to create PCM task");
    }
}

void XiaozhiCloudAgent::pcmTask(void *arg)
{
    auto *agent = static_cast<XiaozhiCloudAgent *>(arg);
    ESP_LOGI(TAG, "PCM task start");
    PcmFrame frame = {};
    while (agent) {
        if (xQueueReceive(agent->_pcm_queue, &frame, portMAX_DELAY) == pdTRUE) {
            agent->processPcmFrame(frame.samples, frame.bytes);
        }
    }
    vTaskDelete(nullptr);
}

void XiaozhiCloudAgent::startAudioTask()
{
    if (_audio_task || !_audio_queue) {
        return;
    }

    BaseType_t ret = xTaskCreatePinnedToCoreWithCaps(
        audioTask,
        "xiaozhi_audio",
        AUDIO_TASK_STACK,
        this,
        AUDIO_TASK_PRIORITY,
        &_audio_task,
        0,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
    );

    if (ret != pdPASS) {
        ESP_LOGW(TAG, "failed to create PSRAM audio task, fallback internal stack");
        ret = xTaskCreatePinnedToCore(
            audioTask,
            "xiaozhi_audio",
            8 * 1024,
            this,
            AUDIO_TASK_PRIORITY,
            &_audio_task,
            0
        );
    }

    if (ret != pdPASS) {
        _audio_task = nullptr;
        ESP_LOGE(TAG, "failed to create audio task");
    }
}

void XiaozhiCloudAgent::audioTask(void *arg)
{
    auto *agent = static_cast<XiaozhiCloudAgent *>(arg);
    ESP_LOGI(TAG, "audio task start");
    AudioFrame *frame = nullptr;
    while (agent) {
        if (xQueueReceive(agent->_audio_queue, &frame, portMAX_DELAY) == pdTRUE && frame) {
            while (agent->_audio_buffering &&
                   agent->_tts_active &&
                   uxQueueMessagesWaiting(agent->_audio_queue) < (AUDIO_PREBUFFER_FRAMES - 1)) {
                vTaskDelay(pdMS_TO_TICKS(10));
            }
            if (agent->_audio_buffering) {
                agent->_audio_buffering = false;
                ESP_LOGI(TAG, "audio prebuffer ready q=%u", (unsigned)uxQueueMessagesWaiting(agent->_audio_queue));
            }
            std::vector<uint8_t> opus(frame->opus, frame->opus + frame->bytes);
            std::vector<int16_t> pcm;
            if (agent->_decoder && agent->_decoder->Decode(std::move(opus), pcm) && !pcm.empty()) {
                agent->writePcmToCodec(pcm.data(), pcm.size(), frame->sample_rate);
            } else {
                ESP_LOGW(TAG, "audio decode failed or empty: payload=%u", (unsigned)frame->bytes);
            }
            heap_caps_free(frame);
            frame = nullptr;
        }
    }
    vTaskDelete(nullptr);
}

bool XiaozhiCloudAgent::loadConfig(std::string &url, std::string &token, int &version)
{
    if (!waitNetworkReady(8000)) {
        VoiceStatusBar::instance().showError("缃戠粶鏈氨缁?");
        return false;
    }

    if (fetchConfigFromOta(url, token, version)) {
        return true;
    }

    clearWebsocketConfig();
    return false;
}

bool XiaozhiCloudAgent::fetchConfigFromOta(std::string &url, std::string &token, int &version)
{
    VoiceStatusBar::instance().setExecuting("获取小智配置");
    ESP_LOGI(TAG, "fetch OTA config, largest internal=%u psram=%u",
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));

    const esp_app_desc_t *app_desc = esp_app_get_description();
    std::string mac_str = getDeviceMac();
    std::string client_id = getOrCreateClientId();
    std::string user_agent = std::string("esp_brookesia_phone/") + (app_desc ? app_desc->version : "unknown");
    std::string device_id_header = "Device-Id: " + mac_str;
    std::string client_id_header = "Client-Id: " + client_id;
    std::string user_agent_header = "User-Agent: " + user_agent;
    std::string body = buildOtaRequestJson();
    ESP_LOGI(TAG, "OTA request device=%s client=%s body=%s",
             mac_str.c_str(), client_id.c_str(), body.c_str());
    std::vector<char> response_storage(8192);
    http_buf_t response = {};
    response.buf = response_storage.data();
    response.len = 0;
    response.cap = response_storage.size();

    const char *headers[] = {
        "Activation-Version: 1",
        device_id_header.c_str(),
        client_id_header.c_str(),
        user_agent_header.c_str(),
        "Accept-Language: zh-CN",
        "Content-Type: application/json",
        nullptr,
    };

    esp_err_t ret = http_post_json_buffered(XIAOZHI_OTA_URL, headers, body.c_str(), &response, 12000);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "fetch OTA config failed: %s, response_len=%d, body=%s",
                 esp_err_to_name(ret), response.len, response.buf ? response.buf : "");
        ESP_LOGW(TAG, "retry OTA config with insecure TLS fallback to print activation code");
        ret = http_post_json_buffered_insecure(XIAOZHI_OTA_URL, headers, body.c_str(), &response, 12000);
        if (ret == ESP_OK) {
            goto ota_response_ready;
        }
        ESP_LOGW(TAG, "fetch OTA config insecure fallback failed: %s, response_len=%d, body=%s",
                 esp_err_to_name(ret), response.len, response.buf ? response.buf : "");
        ESP_LOGW(TAG, "XIAOZHI_ACTIVATION_CODE unavailable: OTA request failed");
        VoiceStatusBar::instance().showError("小智配置失败");
        return false;
    }

ota_response_ready:
    cJSON *root = cJSON_Parse(response.buf);
    if (!root) {
        ESP_LOGW(TAG, "invalid OTA response");
        VoiceStatusBar::instance().showError("小智配置无效");
        return false;
    }

    cJSON *activation = cJSON_GetObjectItem(root, "activation");
    if (activation) {
        cJSON *code = cJSON_GetObjectItem(activation, "code");
        if (cJSON_IsString(code)) {
            char msg[80];
            snprintf(msg, sizeof(msg), "请先激活小智: %s", code->valuestring);
            VoiceStatusBar::instance().showError(msg);
            VoiceFeedback::instance().playError("activation");
            ESP_LOGW(TAG, "activation required, code=%s", code->valuestring);
            ESP_LOGW(TAG, "XIAOZHI_ACTIVATION_CODE=%s", code->valuestring);
            printf("\n"
                   "==================================================\n"
                   "XIAOZHI ACTIVATION CODE: %s\n"
                   "XIAOZHI_ACTIVATION_CODE=%s\n"
                   "==================================================\n\n",
                   code->valuestring, code->valuestring);
            clearWebsocketConfig();
            cJSON_Delete(root);
            return false;
        }
    }

    cJSON *websocket = cJSON_GetObjectItem(root, "websocket");
    if (!websocket || !saveWebsocketConfig(websocket)) {
        cJSON_Delete(root);
        return false;
    }

    cJSON *url_item = cJSON_GetObjectItem(websocket, "url");
    cJSON *token_item = cJSON_GetObjectItem(websocket, "token");
    cJSON *version_item = cJSON_GetObjectItem(websocket, "version");
    if (cJSON_IsString(url_item)) {
        url = url_item->valuestring;
    }
    if (cJSON_IsString(token_item)) {
        token = token_item->valuestring;
    }
    if (cJSON_IsNumber(version_item)) {
        version = version_item->valueint;
    }

    cJSON_Delete(root);
    return !url.empty();
}

bool XiaozhiCloudAgent::saveWebsocketConfig(const cJSON *websocket)
{
    if (!websocket) {
        return false;
    }

    nvs_handle_t handle = 0;
    if (nvs_open("websocket", NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }

    bool has_url = false;
    cJSON *item = nullptr;
    cJSON_ArrayForEach(item, websocket) {
        if (!item->string) {
            continue;
        }
        if (cJSON_IsString(item)) {
            nvs_set_str(handle, item->string, item->valuestring);
            if (strcmp(item->string, "url") == 0 && item->valuestring && item->valuestring[0]) {
                has_url = true;
            }
        } else if (cJSON_IsNumber(item)) {
            nvs_set_i32(handle, item->string, item->valueint);
        }
    }

    nvs_commit(handle);
    nvs_close(handle);
    return has_url;
}

void XiaozhiCloudAgent::clearWebsocketConfig() const
{
    nvs_handle_t handle = 0;
    if (nvs_open("websocket", NVS_READWRITE, &handle) == ESP_OK) {
        nvs_erase_all(handle);
        nvs_commit(handle);
        nvs_close(handle);
    }
}

bool XiaozhiCloudAgent::waitNetworkReady(int timeout_ms) const
{
    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
    int last_dns_err = 0;

    while ((int32_t)(deadline - xTaskGetTickCount()) > 0) {
        if (wifi_manager_get_state() == WIFI_MANAGER_CONNECTED) {
            addrinfo hints = {};
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_STREAM;

            addrinfo *res = nullptr;
            int err = getaddrinfo("api.tenclass.net", nullptr, &hints, &res);
            if (err == 0 && res) {
                freeaddrinfo(res);
                return true;
            }
            if (res) {
                freeaddrinfo(res);
            }
            last_dns_err = err;
            ESP_LOGW(TAG, "waiting for DNS ready, getaddrinfo=%d", err);
        } else {
            ESP_LOGW(TAG, "waiting for WiFi IP, state=%d", (int)wifi_manager_get_state());
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    ESP_LOGW(TAG, "network not ready, state=%d dns=%d", (int)wifi_manager_get_state(), last_dns_err);
    return false;
}

std::string XiaozhiCloudAgent::buildOtaRequestJson() const
{
    esp_chip_info_t chip_info = {};
    esp_chip_info(&chip_info);
    const esp_app_desc_t *app_desc = esp_app_get_description();
    const esp_partition_t *ota_partition = esp_ota_get_running_partition();
    uint32_t flash_size = 0;
    esp_flash_get_size(nullptr, &flash_size);

    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "version", 2);
    cJSON_AddStringToObject(root, "language", "zh-CN");
    cJSON_AddNumberToObject(root, "flash_size", flash_size);
    cJSON_AddStringToObject(root, "mac_address", getDeviceMac().c_str());
    cJSON_AddStringToObject(root, "uuid", getOrCreateClientId().c_str());
    cJSON_AddStringToObject(root, "chip_model_name", CONFIG_IDF_TARGET);
    cJSON_AddNumberToObject(root, "minimum_free_heap_size", esp_get_minimum_free_heap_size());

    cJSON *chip = cJSON_AddObjectToObject(root, "chip_info");
    cJSON_AddNumberToObject(chip, "model", chip_info.model);
    cJSON_AddNumberToObject(chip, "cores", chip_info.cores);
    cJSON_AddNumberToObject(chip, "revision", chip_info.revision);
    cJSON_AddNumberToObject(chip, "features", chip_info.features);

    cJSON *app = cJSON_AddObjectToObject(root, "application");
    cJSON_AddStringToObject(app, "name", app_desc->project_name);
    cJSON_AddStringToObject(app, "version", app_desc->version);
    cJSON_AddStringToObject(app, "idf_version", app_desc->idf_ver);
    std::string compile_time = std::string(app_desc->date) + "T" + app_desc->time + "Z";
    cJSON_AddStringToObject(app, "compile_time", compile_time.c_str());
    char sha256_str[65] = {};
    for (int i = 0; i < 32; i++) {
        snprintf(sha256_str + i * 2, sizeof(sha256_str) - i * 2, "%02x", app_desc->app_elf_sha256[i]);
    }
    cJSON_AddStringToObject(app, "elf_sha256", sha256_str);

    cJSON *partition_table = cJSON_AddArrayToObject(root, "partition_table");
    esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, nullptr);
    while (it) {
        const esp_partition_t *partition = esp_partition_get(it);
        if (partition) {
            cJSON *item = cJSON_CreateObject();
            cJSON_AddStringToObject(item, "label", partition->label);
            cJSON_AddNumberToObject(item, "type", partition->type);
            cJSON_AddNumberToObject(item, "subtype", partition->subtype);
            cJSON_AddNumberToObject(item, "address", partition->address);
            cJSON_AddNumberToObject(item, "size", partition->size);
            cJSON_AddItemToArray(partition_table, item);
        }
        it = esp_partition_next(it);
    }
    esp_partition_iterator_release(it);

    cJSON *ota = cJSON_AddObjectToObject(root, "ota");
    cJSON_AddStringToObject(ota, "label", ota_partition ? ota_partition->label : "factory");

    cJSON *board = cJSON_AddObjectToObject(root, "board");
    cJSON_AddStringToObject(board, "type", "esp_brookesia_phone");
    cJSON_AddStringToObject(board, "name", "ESP Brookesia Phone");

    char *json = cJSON_PrintUnformatted(root);
    std::string result = json ? json : "{}";
    if (json) {
        cJSON_free(json);
    }
    cJSON_Delete(root);
    return result;
}

std::string XiaozhiCloudAgent::getOrCreateClientId() const
{
    nvs_handle_t handle = 0;
    if (nvs_open("board", NVS_READWRITE, &handle) != ESP_OK) {
        return "";
    }

    std::string id;
    size_t len = 0;
    if (nvs_get_str(handle, "uuid", nullptr, &len) == ESP_OK && len > 0) {
        id.resize(len);
        if (nvs_get_str(handle, "uuid", id.data(), &len) == ESP_OK) {
            while (!id.empty() && id.back() == '\0') {
                id.pop_back();
            }
        }
    }

    if (id.empty()) {
        uint8_t uuid[16];
        esp_fill_random(uuid, sizeof(uuid));
        uuid[6] = (uuid[6] & 0x0F) | 0x40;
        uuid[8] = (uuid[8] & 0x3F) | 0x80;

        char uuid_str[37];
        snprintf(uuid_str, sizeof(uuid_str),
                 "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                 uuid[0], uuid[1], uuid[2], uuid[3],
                 uuid[4], uuid[5], uuid[6], uuid[7],
                 uuid[8], uuid[9], uuid[10], uuid[11],
                 uuid[12], uuid[13], uuid[14], uuid[15]);
        id = uuid_str;
        nvs_set_str(handle, "uuid", id.c_str());
        nvs_commit(handle);
    }

    nvs_close(handle);
    return id;
}

std::string XiaozhiCloudAgent::getDeviceMac() const
{
    uint8_t mac[6] = {};
    esp_err_t ret = esp_efuse_mac_get_default(mac);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "failed to read device mac: %s", esp_err_to_name(ret));
    }

    char mac_str[18];
    snprintf(mac_str, sizeof(mac_str), "%02x:%02x:%02x:%02x:%02x:%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return mac_str;
}

void XiaozhiCloudAgent::ensureAudioCodecs()
{
    if (!_encoder) {
        _encoder = std::make_unique<OpusEncoderWrapper>(CLIENT_SAMPLE_RATE, 1, OPUS_FRAME_MS);
        if (_encoder) {
            _encoder->SetComplexity(0);
        }
    }
    if (!_decoder) {
        _decoder = std::make_unique<OpusDecoderWrapper>(_server_sample_rate, 1, _server_frame_ms);
        if (_server_sample_rate != CODEC_DEFAULT_SAMPLE_RATE) {
            _output_resampler = std::make_unique<OpusResampler>();
            _output_resampler->Configure(_server_sample_rate, CODEC_DEFAULT_SAMPLE_RATE);
        }
    }
}

bool XiaozhiCloudAgent::sendText(const std::string &text)
{
    std::lock_guard<std::recursive_mutex> guard(_lock);
    return _websocket && _websocket->Send(text);
}

void XiaozhiCloudAgent::sendHello(int version)
{
    std::string message = "{";
    message += "\"type\":\"hello\",";
    message += "\"version\":" + std::to_string(version) + ",";
    message += "\"transport\":\"websocket\",";
    message += "\"audio_params\":{\"format\":\"opus\",\"sample_rate\":16000,\"channels\":1,\"frame_duration\":60}";
    message += "}";
    sendText(message);
}

void XiaozhiCloudAgent::sendAbortSpeaking()
{
    sendText("{\"session_id\":\"" + _session_id + "\",\"type\":\"abort\",\"reason\":\"local_command_handled\"}");
}

void XiaozhiCloudAgent::sendStartListening()
{
    sendText("{\"session_id\":\"" + _session_id + "\",\"type\":\"listen\",\"state\":\"start\",\"mode\":\"auto\"}");
}

void XiaozhiCloudAgent::sendStopListening()
{
    sendText("{\"session_id\":\"" + _session_id + "\",\"type\":\"listen\",\"state\":\"stop\"}");
}

void XiaozhiCloudAgent::sendToolDescriptors()
{
    std::string descriptors = toolDescriptorsJson();
    ESP_LOGI(TAG, "XIAOZHI_IOT_DESCRIPTORS_SENT bytes=%u", (unsigned)descriptors.size());
    sendText("{\"session_id\":\"" + _session_id + "\",\"type\":\"iot\",\"update\":true,\"descriptors\":" + descriptors + "}");
}

bool XiaozhiCloudAgent::isCloudTtsSuppressed() const
{
    return _drop_tts_until != 0 &&
           (int32_t)(_drop_tts_until - xTaskGetTickCount()) > 0;
}

void XiaozhiCloudAgent::handleText(const char *data, size_t len)
{
    log_json_preview("XIAOZHI_WS_RX_TEXT", data, len);

    cJSON *root = cJSON_ParseWithLength(data, len);
    if (!root) {
        ESP_LOGW(TAG, "XIAOZHI_WS_RX_TEXT_PARSE_FAILED");
        return;
    }

    cJSON *session = cJSON_GetObjectItem(root, "session_id");
    if (cJSON_IsString(session)) {
        _session_id = session->valuestring;
    }

    cJSON *type = cJSON_GetObjectItem(root, "type");
    if (cJSON_IsString(type)) {
        ESP_LOGI(TAG, "XIAOZHI_WS_RX_TYPE=%s", type->valuestring);
        if (strcmp(type->valuestring, "hello") == 0) {
            cJSON *audio = cJSON_GetObjectItem(root, "audio_params");
            if (audio) {
                cJSON *rate = cJSON_GetObjectItem(audio, "sample_rate");
                cJSON *frame = cJSON_GetObjectItem(audio, "frame_duration");
                if (cJSON_IsNumber(rate)) {
                    _server_sample_rate = rate->valueint;
                }
                if (cJSON_IsNumber(frame)) {
                    _server_frame_ms = frame->valueint;
                }
                ESP_LOGI(TAG, "server audio params: sample_rate=%d frame_ms=%d",
                         _server_sample_rate, _server_frame_ms);
                _decoder = std::make_unique<OpusDecoderWrapper>(_server_sample_rate, 1, _server_frame_ms);
                if (_server_sample_rate != CODEC_DEFAULT_SAMPLE_RATE) {
                    _output_resampler = std::make_unique<OpusResampler>();
                    _output_resampler->Configure(_server_sample_rate, CODEC_DEFAULT_SAMPLE_RATE);
                } else {
                    _output_resampler.reset();
                }
                _audio_output_ready = false;
            }
        } else if (strcmp(type->valuestring, "tts") == 0) {
            cJSON *state = cJSON_GetObjectItem(root, "state");
            cJSON *text = cJSON_GetObjectItem(root, "text");
            if (cJSON_IsString(state)) {
                if (isCloudTtsSuppressed()) {
                    ESP_LOGI(TAG, "suppress cloud tts state=%s after local command", state->valuestring);
                    cJSON_Delete(root);
                    return;
                }
                if (strcmp(state->valuestring, "start") == 0 && _audio_queue) {
                    _tts_active = true;
                    AudioFrame *old = nullptr;
                    while (xQueueReceive(_audio_queue, &old, 0) == pdTRUE) {
                        if (old) {
                            heap_caps_free(old);
                        }
                    }
                    if (_pcm_queue) {
                        PcmFrame dropped = {};
                        while (xQueueReceive(_pcm_queue, &dropped, 0) == pdTRUE) {
                        }
                    }
                    if (_encoder) {
                        _encoder->ResetState();
                    }
                    GlobalVoiceControl::instance().pauseCloudStreamForTts();
                    _audio_buffering = true;
                    _rx_audio_packets = 0;
                    ESP_LOGI(TAG, "pause uplink while TTS is active");
                } else if (strcmp(state->valuestring, "stop") == 0) {
                    _tts_active = false;
                    _audio_buffering = false;
                    if (_encoder) {
                        _encoder->ResetState();
                    }
                    GlobalVoiceControl::instance().resumeCloudStreamAfterTts();
                    sendStartListening();
                    ESP_LOGI(TAG, "return to cloud listening after TTS stop");
                }
                if (strcmp(state->valuestring, "sentence_start") == 0 && cJSON_IsString(text)) {
                    VoiceStatusBar::instance().showResult(text->valuestring);
                    ESP_LOGI(TAG, "tts sentence_start: %s", text->valuestring);
                } else {
                    ESP_LOGI(TAG, "tts state: %s", state->valuestring);
                }
            }
        } else if (strcmp(type->valuestring, "stt") == 0) {
            cJSON *text = cJSON_GetObjectItem(root, "text");
            if (cJSON_IsString(text)) {
                VoiceStatusBar::instance().setExecuting(text->valuestring);
                char status[96] = {};
                if (VoiceAction::instance().executeText(text->valuestring, status, sizeof(status))) {
                    ESP_LOGI(TAG, "XIAOZHI_STT_LOCAL_COMMAND text=%s status=%s",
                             text->valuestring,
                             status[0] ? status : "(empty)");
                    ESP_LOGI(TAG, "local command handled, keep cloud TTS response");
                }
            }
        } else if (strcmp(type->valuestring, "iot") == 0) {
            cJSON *commands = cJSON_GetObjectItem(root, "commands");
            if (cJSON_IsArray(commands)) {
                ESP_LOGI(TAG, "XIAOZHI_IOT_COMMANDS_RECEIVED count=%d", cJSON_GetArraySize(commands));
                handleIotCommands(commands);
            } else {
                ESP_LOGW(TAG, "XIAOZHI_IOT_WITHOUT_COMMANDS payload=%s", json_to_string(root).c_str());
            }
        } else {
            ESP_LOGI(TAG, "XIAOZHI_WS_RX_TYPE_UNHANDLED=%s", type->valuestring);
        }
    } else {
        ESP_LOGW(TAG, "XIAOZHI_WS_RX_WITHOUT_TYPE payload=%s", json_to_string(root).c_str());
    }

    cJSON_Delete(root);
}

void XiaozhiCloudAgent::handleBinary(const char *data, size_t len)
{
    if (isCloudTtsSuppressed()) {
        return;
    }

    const uint8_t *payload = reinterpret_cast<const uint8_t *>(data);
    size_t payload_size = len;

    if (_version == 2 && len >= sizeof(BinaryProtocol2)) {
        auto bp2 = reinterpret_cast<const BinaryProtocol2 *>(data);
        payload = bp2->payload;
        payload_size = ntohl(bp2->payload_size);
    } else if (_version == 3 && len >= sizeof(BinaryProtocol3)) {
        auto bp3 = reinterpret_cast<const BinaryProtocol3 *>(data);
        payload = bp3->payload;
        payload_size = ntohs(bp3->payload_size);
    }

    if (!payload || payload_size == 0) {
        return;
    }

    enqueueAudioFrame(payload, payload_size, _server_sample_rate);
}

void XiaozhiCloudAgent::prepareAudioOutput()
{
    if (_audio_output_ready) {
        return;
    }

    int volume = bsp_extra_codec_volume_get();
    if (volume < 60) {
        int volume_set = 0;
        bsp_extra_codec_volume_set(70, &volume_set);
    }
    bsp_extra_codec_mute_set(false);
    _audio_output_ready = true;
    ESP_LOGI(TAG, "audio output ready: codec_rate=%d out_ch=%d server_rate=%d",
             CODEC_DEFAULT_SAMPLE_RATE, CODEC_DEFAULT_CHANNEL, _server_sample_rate);
}

void XiaozhiCloudAgent::enqueueAudioFrame(const uint8_t *opus, size_t bytes, int sample_rate)
{
    if (!_audio_queue || !opus || bytes == 0) {
        return;
    }

    AudioFrame *frame = (AudioFrame *)heap_caps_malloc(sizeof(AudioFrame), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!frame) {
        ESP_LOGW(TAG, "drop audio frame: no PSRAM");
        return;
    }
    frame->sample_rate = sample_rate;
    frame->bytes = bytes;
    if (frame->bytes > sizeof(frame->opus)) {
        ESP_LOGW(TAG, "drop oversized audio frame: payload=%u max=%u",
                 (unsigned)bytes, (unsigned)sizeof(frame->opus));
        heap_caps_free(frame);
        return;
    }
    memcpy(frame->opus, opus, frame->bytes);

    if (xQueueSend(_audio_queue, &frame, 0) != pdTRUE) {
        AudioFrame *dropped = nullptr;
        if (xQueueReceive(_audio_queue, &dropped, 0) == pdTRUE && dropped) {
            heap_caps_free(dropped);
        }
        if (xQueueSend(_audio_queue, &frame, 0) != pdTRUE) {
            heap_caps_free(frame);
            ESP_LOGW(TAG, "drop audio frame: queue full");
        }
    }
}

void XiaozhiCloudAgent::writePcmToCodec(const int16_t *pcm, size_t samples, int sample_rate)
{
    if (!pcm || samples == 0) {
        return;
    }

    prepareAudioOutput();

    const int target_rate = CODEC_DEFAULT_SAMPLE_RATE;
    std::vector<int16_t> mono16;
    const int16_t *mono = pcm;
    size_t mono_samples = samples;
    if (sample_rate > 0 && sample_rate != target_rate) {
        if (!_output_resampler ||
            _output_resampler->input_sample_rate() != sample_rate ||
            _output_resampler->output_sample_rate() != target_rate) {
            _output_resampler = std::make_unique<OpusResampler>();
            _output_resampler->Configure(sample_rate, target_rate);
        }
        int out_samples = _output_resampler->GetOutputSamples((int)samples);
        out_samples = out_samples > 0 ? out_samples : 1;
        mono16.resize(out_samples);
        _output_resampler->Process(pcm, (int)samples, mono16.data());
        mono = mono16.data();
        mono_samples = mono16.size();
    }

    std::vector<int16_t> output;
    const int output_channels = CODEC_DEFAULT_CHANNEL;
    const int16_t *write_data = mono;
    size_t write_samples = mono_samples;
    if (output_channels > 1) {
        output.resize(mono_samples * output_channels);
        for (size_t i = 0; i < mono_samples; ++i) {
            for (int ch = 0; ch < output_channels; ++ch) {
                output[i * output_channels + ch] = mono[i];
            }
        }
        write_data = output.data();
        write_samples = output.size();
    }

    size_t written = 0;
    int64_t write_start_us = esp_timer_get_time();
    esp_err_t ret = bsp_extra_i2s_write((void *)write_data, write_samples * sizeof(int16_t), &written, 1000);
    int write_ms = (int)((esp_timer_get_time() - write_start_us) / 1000);
    _rx_audio_packets++;
    if ((_rx_audio_packets <= 3) || ((_rx_audio_packets % 50) == 0) || ret != ESP_OK) {
        ESP_LOGI(TAG, "audio packet=%lu pcm=%u mono_samples=%u out_ch=%d out_bytes=%u written=%u write_ms=%d q=%u ret=%s",
                 (unsigned long)_rx_audio_packets,
                 (unsigned)samples,
                 (unsigned)mono_samples,
                 output_channels,
                 (unsigned)(write_samples * sizeof(int16_t)),
                 (unsigned)written,
                 write_ms,
                 (unsigned)uxQueueMessagesWaiting(_audio_queue),
                 esp_err_to_name(ret));
    }
}

void XiaozhiCloudAgent::handleIotCommands(const cJSON *commands)
{
    cJSON *command = nullptr;
    cJSON_ArrayForEach(command, commands) {
        cJSON *name = cJSON_GetObjectItem(command, "name");
        cJSON *parameters = cJSON_GetObjectItem(command, "parameters");
        if (!cJSON_IsString(name)) {
            ESP_LOGW(TAG, "XIAOZHI_IOT_COMMAND_SKIP_NO_NAME payload=%s", json_to_string(command).c_str());
            continue;
        }

        char status[96];
        status[0] = '\0';
        bool handled = false;
        ESP_LOGI(TAG, "XIAOZHI_IOT_COMMAND_RECEIVED name=%s parameters=%s",
                 name->valuestring,
                 parameters ? json_to_string(parameters).c_str() : "{}");
        if (strcmp(name->valuestring, "self.phone.open_app") == 0) {
            cJSON *app = parameters ? cJSON_GetObjectItem(parameters, "name") : nullptr;
            if (cJSON_IsString(app)) {
                handled = VoiceAction::instance().openApp(app->valuestring, status, sizeof(status));
            } else {
                snprintf(status, sizeof(status), "open_app 缺少 name 参数");
                VoiceStatusBar::instance().showError(status);
            }
        } else if (strcmp(name->valuestring, "self.phone.close_app") == 0) {
            handled = VoiceAction::instance().closeCurrentApp(status, sizeof(status));
        } else if (strcmp(name->valuestring, "self.phone.back_home") == 0) {
            handled = VoiceAction::instance().goHome(status, sizeof(status));
        } else if (strcmp(name->valuestring, "self.status.show") == 0) {
            cJSON *text = parameters ? cJSON_GetObjectItem(parameters, "text") : nullptr;
            if (cJSON_IsString(text)) {
                VoiceStatusBar::instance().showResult(text->valuestring);
                snprintf(status, sizeof(status), "%s", text->valuestring);
                handled = true;
            } else {
                snprintf(status, sizeof(status), "status.show 缺少 text 参数");
                VoiceStatusBar::instance().showError(status);
            }
        } else {
            snprintf(status, sizeof(status), "未知小智工具: %s", name->valuestring);
            VoiceStatusBar::instance().showError(status);
        }

        ESP_LOGI(TAG, "XIAOZHI_IOT_COMMAND_RESULT name=%s handled=%d status=%s",
                 name->valuestring,
                 handled ? 1 : 0,
                 status[0] ? status : "(empty)");
    }
}

std::string XiaozhiCloudAgent::toolDescriptorsJson() const
{
    return R"([
{"name":"self.phone","description":"Brookesia phone application controller","methods":{
"open_app":{"description":"Open an app by name. Supported names: memory, tf, gpio, data, setting, voice, e27.","parameters":{"name":{"description":"App name","type":"string"}}},
"close_app":{"description":"Close current app and return home","parameters":{}},
"back_home":{"description":"Return to home screen","parameters":{}}
}},
{"name":"self.status","description":"Top voice status bar","methods":{
"show":{"description":"Show short status text","parameters":{"text":{"description":"Text to display","type":"string"}}}
}}
])";
}
