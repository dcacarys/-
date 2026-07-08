/*
 * SpeechRecognition — ESP-SR wrapper
 * AFE created once (init), start/stop only manage tasks.
 * AFE is destroyed only in deinit (app close).
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "SpeechRecognition.hpp"

#include "model_path.h"
#include "esp_afe_config.h"
#include "esp_afe_sr_models.h"
#include "esp_afe_sr_iface.h"
#include "esp_mn_iface.h"
#include "esp_mn_models.h"
#include "esp_mn_speech_commands.h"
#include "esp_process_sdkconfig.h"
#include "esp_wn_iface.h"

#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "bsp_board_extra.h"

static const char *TAG = "SpeechRec";

#define SR_DEBUG_BUILD_ID "SR_AFE_PORT_20260619_01"

#define SR_SAMPLE_RATE    16000
#define SR_MIC_CHANNELS   2         /* codec gives stereo */
#define SR_AFE_INPUT_FORMAT "M"     /* current BSP provides mic RX, not skainet playback ref */
#define SR_ENABLE_MULTINET 0        /* cloud Xiaozhi handles commands; keep local SR for wake word only */
#define SR_FORCE_NIHAOXIAOZHI_ONLY 1 /* debug WakeNet: load only "你好小智" */
#define SR_FEED_TIMEOUT_MS 60
#define SR_MN_WARN_INTERNAL_HEAP (48 * 1024)
#define SR_WAKE_THRESHOLD 0.64f
#define SR_MN_COMMAND_THRESHOLD 0.65f
#define SR_LOCAL_DETECT_STACK (8 * 1024)
#define SR_CLOUD_DETECT_STACK (8 * 1024)
#define SR_FEED_STACK (4 * 1024)

static char *select_wakenet_model(srmodel_list_t *models)
{
    char *wn_name = esp_srmodel_filter(models, ESP_WN_PREFIX, "nihaoxiaozhi");
    if (wn_name) {
        return wn_name;
    }

    return esp_srmodel_filter(models, ESP_WN_PREFIX, NULL);
}

static BaseType_t create_sr_task(TaskFunction_t task,
                                 const char *name,
                                 uint32_t stack_depth,
                                 void *arg,
                                 UBaseType_t priority,
                                 TaskHandle_t *handle,
                                 BaseType_t core_id)
{
    BaseType_t ret = xTaskCreatePinnedToCoreWithCaps(
        task,
        name,
        stack_depth,
        arg,
        priority,
        handle,
        core_id,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
    );
    if (ret == pdPASS) {
        return ret;
    }

    ESP_LOGW(TAG, "%s: PSRAM stack create failed, fallback internal stack", name);
    return xTaskCreatePinnedToCore(task, name, stack_depth, arg, priority, handle, core_id);
}

typedef struct {
    uint16_t audio_format;
    uint16_t channels;
    uint32_t sample_rate;
    uint16_t bits_per_sample;
    uint32_t data_size;
    long data_offset;
} sr_wav_info_t;

static void log_model_list(srmodel_list_t *models)
{
    if (!models) {
        ESP_LOGE(TAG, "SR model list is NULL");
        return;
    }

    ESP_LOGI(TAG, "SR model list: count=%d", models->num);
#ifdef ESP_PLATFORM
    if (models->partition) {
        ESP_LOGI(TAG, "SR model partition: label=%s type=%d subtype=%d address=0x%08lx size=%lu KB",
                 models->partition->label,
                 models->partition->type,
                 models->partition->subtype,
                 (unsigned long)models->partition->address,
                 (unsigned long)(models->partition->size / 1024));
    }
#endif
    for (int i = 0; i < models->num; i++) {
        ESP_LOGI(TAG, "SR model[%d]: name=%s info=%s",
                 i,
                 models->model_name && models->model_name[i] ? models->model_name[i] : "(null)",
                 models->model_info && models->model_info[i] ? models->model_info[i] : "(null)");
    }
}

static bool read_u32(FILE *fp, uint32_t *out)
{
    return fread(out, sizeof(*out), 1, fp) == 1;
}

static bool parse_wav_info(FILE *fp, sr_wav_info_t *info)
{
    char id[4];
    uint32_t size = 0;
    memset(info, 0, sizeof(*info));

    if (fread(id, 1, 4, fp) != 4 || memcmp(id, "RIFF", 4) != 0 ||
        !read_u32(fp, &size) ||
        fread(id, 1, 4, fp) != 4 || memcmp(id, "WAVE", 4) != 0) {
        return false;
    }

    bool got_fmt = false;
    bool got_data = false;
    while (!got_data && fread(id, 1, 4, fp) == 4 && read_u32(fp, &size)) {
        long payload = ftell(fp);
        if (memcmp(id, "fmt ", 4) == 0 && size >= 16) {
            uint16_t block_align = 0;
            uint32_t byte_rate = 0;
            fread(&info->audio_format, sizeof(info->audio_format), 1, fp);
            fread(&info->channels, sizeof(info->channels), 1, fp);
            fread(&info->sample_rate, sizeof(info->sample_rate), 1, fp);
            fread(&byte_rate, sizeof(byte_rate), 1, fp);
            fread(&block_align, sizeof(block_align), 1, fp);
            fread(&info->bits_per_sample, sizeof(info->bits_per_sample), 1, fp);
            got_fmt = true;
        } else if (memcmp(id, "data", 4) == 0) {
            info->data_offset = payload;
            info->data_size = size;
            got_data = true;
        }

        long next = payload + (long)size + (long)(size & 1);
        if (fseek(fp, next, SEEK_SET) != 0) {
            break;
        }
    }

    return got_fmt && got_data;
}

static bool update_mn_commands_for_file(const esp_mn_iface_t *mn,
                                        model_iface_data_t *mn_data,
                                        const std::vector<std::string>& commands)
{
    esp_err_t alloc_ret = esp_mn_commands_alloc(mn, mn_data);
    if (alloc_ret != ESP_OK) {
        ESP_LOGE(TAG, "file commands: alloc failed ret=%s", esp_err_to_name(alloc_ret));
        return false;
    }

    for (int i = 0; i < (int)commands.size(); i++) {
        int cid = i + 1;
        esp_err_t add_ret = esp_mn_commands_add(cid, commands[i].c_str());
        ESP_LOGI(TAG, "file commands: add id=%d text=%s ret=%s",
                 cid, commands[i].c_str(), esp_err_to_name(add_ret));
    }
    esp_mn_error_t *err = esp_mn_commands_update();
    if (err && err->num > 0) {
        ESP_LOGE(TAG, "file commands: update rejected %d phrases", err->num);
        for (int i = 0; i < err->num; i++) {
            ESP_LOGE(TAG, "file commands: rejected id=%d text=%s",
                     err->phrases[i] ? err->phrases[i]->command_id : -1,
                     err->phrases[i] && err->phrases[i]->string ? err->phrases[i]->string : "(null)");
        }
        return false;
    }
    esp_mn_commands_print();
    if (mn && mn->print_active_speech_commands) {
        mn->print_active_speech_commands(mn_data);
    }
    return true;
}

static bool update_mn_command_phrases(const esp_mn_iface_t *mn,
                                      model_iface_data_t *mn_data,
                                      const std::vector<SrCommandPhrase>& commands)
{
    esp_err_t alloc_ret = esp_mn_commands_alloc(mn, mn_data);
    if (alloc_ret != ESP_OK) {
        ESP_LOGE(TAG, "commands: alloc failed ret=%s", esp_err_to_name(alloc_ret));
        return false;
    }

    esp_mn_commands_clear();
    for (const auto& cmd : commands) {
        if (cmd.command_id <= 0 || cmd.phrase.empty()) {
            ESP_LOGW(TAG, "commands: skip invalid command id=%d phrase=%s",
                     cmd.command_id, cmd.phrase.c_str());
            continue;
        }
        esp_err_t add_ret = esp_mn_commands_add(cmd.command_id, cmd.phrase.c_str());
        ESP_LOGI(TAG, "commands: add id=%d phrase=%s label=%s ret=%s",
                 cmd.command_id, cmd.phrase.c_str(), cmd.label.c_str(), esp_err_to_name(add_ret));
    }

    esp_mn_error_t *err = esp_mn_commands_update();
    if (err && err->num > 0) {
        ESP_LOGE(TAG, "commands: update rejected %d phrases", err->num);
        return false;
    }
    esp_mn_commands_print();
    if (mn && mn->print_active_speech_commands) {
        mn->print_active_speech_commands(mn_data);
    }
    return true;
}

/* ── constructor / destructor ── */

SpeechRecognition::SpeechRecognition()
    : _initialized(false), _running(false), _cloud_stream_mode(false), _vad_level(0.0f)
    , _last_command_id(-1)
    , _feed_task(nullptr), _detect_task(nullptr), _event_group(nullptr)
    , _afe_data(nullptr), _afe_iface(nullptr)
    , _multinet(nullptr), _mn_commands_allocated(false), _model_list(nullptr), _callback(nullptr)
    , _audio_callback(nullptr)
{ }

SpeechRecognition::~SpeechRecognition() { if (_initialized) deinit(); }

/* ── init (one-time AFE creation) ── */

esp_err_t SpeechRecognition::init(sr_callback_t callback)
{
    if (_initialized) return ESP_ERR_INVALID_STATE;
    _callback = callback;
    ESP_LOGW(TAG, "init: begin [%s]", SR_DEBUG_BUILD_ID);
    esp_log_level_set("AFE", ESP_LOG_ERROR);
    esp_log_level_set("AFE_SR", ESP_LOG_ERROR);
    heap_caps_malloc_extmem_enable(16 * 1024);
    ESP_LOGI(TAG, "init: external malloc enabled for allocations >= 16 KB");

    _event_group = xEventGroupCreate();
    if (!_event_group) {
        ESP_LOGE(TAG, "init: xEventGroupCreate failed");
        return ESP_ERR_NO_MEM;
    }

    _model_list = esp_srmodel_init("model");
    if (!_model_list) {
        ESP_LOGE(TAG, "Model partition 'model' not found");
        vEventGroupDelete(_event_group); _event_group = nullptr;
        return ESP_ERR_NOT_FOUND;
    }

    srmodel_list_t *models = (srmodel_list_t *)_model_list;
    log_model_list(models);
    char *wn_name = select_wakenet_model(models);
    char *mn_name = esp_srmodel_filter(models, ESP_MN_PREFIX, NULL);
    ESP_LOGI(TAG, "WakeNet: %s  MultiNet: %s", wn_name?wn_name:"(none)", mn_name?mn_name:"(none)");

#if !SR_ENABLE_MULTINET
    ESP_LOGW(TAG, "MultiNet init skipped for AFE/WakeNet validation");
#endif

    /* Build AFE — SR mode, mono mic, low cost */
    afe_config_t *cfg = afe_config_init(SR_AFE_INPUT_FORMAT, models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
    if (!cfg) { ESP_LOGE(TAG, "afe_config_init"); return ESP_FAIL; }
#if SR_FORCE_NIHAOXIAOZHI_ONLY
    if (wn_name) {
        cfg->wakenet_model_name = wn_name;
        cfg->wakenet_model_name_2 = nullptr;
        ESP_LOGW(TAG, "WakeNet debug: force single wake word model=%s", cfg->wakenet_model_name);
    } else {
        ESP_LOGE(TAG, "WakeNet model not found in SR model partition");
    }
#endif
    ESP_LOGI(TAG, "AFE input format: %s", SR_AFE_INPUT_FORMAT);
    if (cfg->wakenet_model_name) {
        ESP_LOGI(TAG, "wakeword model in AFE config: %s", cfg->wakenet_model_name);
    }
    if (cfg->wakenet_model_name_2) {
        ESP_LOGI(TAG, "wakeword model in AFE config: %s", cfg->wakenet_model_name_2);
    }
    cfg->aec_init = false;
    cfg->ns_init = true;
    cfg->vad_init = true;
    cfg->vad_mode = VAD_MODE_3;
    cfg->vad_min_speech_ms = 160;
    cfg->vad_min_noise_ms = 800;
    cfg->agc_init = true;
    cfg->agc_compression_gain_db = 6;
    cfg->afe_linear_gain = 0.8f;
    cfg->afe_perferred_core = 0;
    cfg->afe_perferred_priority = 5;
    cfg->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;
    afe_config_check(cfg);
    ESP_LOGI(TAG, "AFE config: aec=%d se=%d ns=%d vad=%d wake=%d agc=%d mode=%d gain=%.2f",
             cfg->aec_init, cfg->se_init, cfg->ns_init, cfg->vad_init,
             cfg->wakenet_init, cfg->agc_init, cfg->afe_mode, cfg->afe_linear_gain);

    _afe_iface = (void *)esp_afe_handle_from_config(cfg);
    if (!_afe_iface) { free(cfg); ESP_LOGE(TAG, "handle_from_config"); return ESP_FAIL; }

    esp_afe_sr_iface_t *iface = (esp_afe_sr_iface_t *)_afe_iface;
    _afe_data = iface->create_from_config(cfg);
    free(cfg);
    if (!_afe_data) { ESP_LOGE(TAG, "create_from_config"); return ESP_FAIL; }

    ESP_LOGI(TAG, "AFE: feed=%d fetch=%d",
             iface->get_feed_chunksize((esp_afe_sr_data_t *)_afe_data),
             iface->get_fetch_chunksize((esp_afe_sr_data_t *)_afe_data));
    ESP_LOGI(TAG, "AFE channels: feed=%d fetch=%d sample_rate=%d",
             iface->get_feed_channel_num((esp_afe_sr_data_t *)_afe_data),
             iface->get_fetch_channel_num((esp_afe_sr_data_t *)_afe_data),
             iface->get_samp_rate((esp_afe_sr_data_t *)_afe_data));
    if (iface->print_pipeline) {
        iface->print_pipeline((esp_afe_sr_data_t *)_afe_data);
    }
    if (iface->set_wakenet_threshold) {
        int ret1 = iface->set_wakenet_threshold((esp_afe_sr_data_t *)_afe_data, 1, SR_WAKE_THRESHOLD);
#if SR_FORCE_NIHAOXIAOZHI_ONLY
        ESP_LOGI(TAG, "WakeNet threshold set: nihaoxiaozhi model1=%.2f ret=%d", SR_WAKE_THRESHOLD, ret1);
#else
        int ret2 = iface->set_wakenet_threshold((esp_afe_sr_data_t *)_afe_data, 2, SR_WAKE_THRESHOLD);
        ESP_LOGI(TAG, "WakeNet threshold set: model1=%.2f ret=%d model2=%.2f ret=%d",
                 SR_WAKE_THRESHOLD, ret1, SR_WAKE_THRESHOLD, ret2);
#endif
    }
    _initialized = true;
    ESP_LOGI(TAG, "init: done initialized=%d", _initialized);
    return ESP_OK;
}

void SpeechRecognition::setAudioCallback(sr_audio_callback_t callback)
{
    _audio_callback = callback;
}

/* ── start / stop (task mgmt only — AFE stays alive) ── */

esp_err_t SpeechRecognition::start()
{
    if (!_initialized) return ESP_ERR_INVALID_STATE;
    if (_running)      return ESP_OK;
    if (_feed_task || _detect_task) {
        ESP_LOGW(TAG, "start: previous SR tasks are still exiting");
        return ESP_ERR_INVALID_STATE;
    }
    ESP_LOGI(TAG, "start: requested");
    _running = true;
    _cloud_stream_mode = false;
    xEventGroupClearBits(_event_group, SR_EVENT_DETECT_READY);

    BaseType_t r = create_sr_task(detectTask, "sr_detect", SR_LOCAL_DETECT_STACK, this, 6, &_detect_task, 1);
    if (r != pdPASS) {
        _running = false;
        ESP_LOGE(TAG, "start: create detect failed internal=%lu largest_internal=%lu psram=%lu",
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        return ESP_ERR_NO_MEM;
    }

    EventBits_t bits = xEventGroupWaitBits(
        _event_group,
        SR_EVENT_DETECT_READY,
        pdFALSE,
        pdFALSE,
        pdMS_TO_TICKS(3500)
    );
    if (!(bits & SR_EVENT_DETECT_READY)) {
        ESP_LOGW(TAG, "start: detect task not ready yet, starting feed anyway");
    }

    r = create_sr_task(feedTask, "sr_feed", SR_FEED_STACK, this, 6, &_feed_task, 0);
    if (r != pdPASS) {
        _running = false;
        ESP_LOGE(TAG, "start: create feed failed internal=%lu largest_internal=%lu psram=%lu",
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        for (int i = 0; i < 40 && _detect_task; i++) {
            vTaskDelay(pdMS_TO_TICKS(25));
        }
        return ESP_ERR_NO_MEM;
    }

    xEventGroupSetBits(_event_group, SR_EVENT_RUNNING);
    ESP_LOGI(TAG, "started");
    return ESP_OK;
}

esp_err_t SpeechRecognition::startCloudStream()
{
    if (!_initialized) return ESP_ERR_INVALID_STATE;
    if (_running)      return ESP_OK;
    if (_feed_task || _detect_task) {
        ESP_LOGW(TAG, "startCloudStream: previous SR tasks are still exiting");
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "startCloudStream: requested");
    ESP_LOGI(TAG, "startCloudStream: heap internal=%lu largest_internal=%lu psram=%lu",
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    _running = true;
    _cloud_stream_mode = true;
    xEventGroupClearBits(_event_group, SR_EVENT_DETECT_READY);

    BaseType_t r = create_sr_task(detectTask, "sr_cloud", SR_CLOUD_DETECT_STACK, this, 6, &_detect_task, 1);
    if (r != pdPASS) {
        _running = false;
        _cloud_stream_mode = false;
        ESP_LOGE(TAG, "startCloudStream: create detect failed internal=%lu largest_internal=%lu psram=%lu",
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        return ESP_ERR_NO_MEM;
    }

    EventBits_t bits = xEventGroupWaitBits(
        _event_group,
        SR_EVENT_DETECT_READY,
        pdFALSE,
        pdFALSE,
        pdMS_TO_TICKS(1500)
    );
    if (!(bits & SR_EVENT_DETECT_READY)) {
        ESP_LOGW(TAG, "startCloudStream: detect task not ready yet, starting feed anyway");
    }

    r = create_sr_task(feedTask, "sr_feed", SR_FEED_STACK, this, 6, &_feed_task, 0);
    if (r != pdPASS) {
        _running = false;
        _cloud_stream_mode = false;
        ESP_LOGE(TAG, "startCloudStream: create feed failed internal=%lu largest_internal=%lu psram=%lu",
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        for (int i = 0; i < 40 && _detect_task; i++) {
            vTaskDelay(pdMS_TO_TICKS(25));
        }
        return ESP_ERR_NO_MEM;
    }

    xEventGroupSetBits(_event_group, SR_EVENT_RUNNING);
    ESP_LOGI(TAG, "cloud stream started");
    return ESP_OK;
}

esp_err_t SpeechRecognition::stop()
{
    if (!_running) return ESP_OK;
    ESP_LOGI(TAG, "stop: requested");
    _running = false;
    _cloud_stream_mode = false;
    xEventGroupClearBits(_event_group, SR_EVENT_RUNNING);
    xEventGroupClearBits(_event_group, SR_EVENT_DETECT_READY);

    for (int i = 0; i < 80 && (_feed_task || _detect_task); i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (_feed_task || _detect_task) {
        ESP_LOGE(TAG, "stop: SR tasks did not exit in time feed=%p detect=%p", _feed_task, _detect_task);
        return ESP_ERR_TIMEOUT;
    }
    ESP_LOGI(TAG, "stopped");
    return ESP_OK;
}

esp_err_t SpeechRecognition::deinit()
{
    if (_running) stop();
    if (_multinet) {
        if (_mn_commands_allocated) esp_mn_commands_free();
        char *mn_name = esp_srmodel_filter((srmodel_list_t *)_model_list, ESP_MN_PREFIX, NULL);
        if (mn_name) {
            esp_mn_iface_t *mn = esp_mn_handle_from_name(mn_name);
            if (mn) mn->destroy((model_iface_data_t *)_multinet);
        }
        _multinet = nullptr;
        _mn_commands_allocated = false;
    }
    destroyAFE();
    if (_event_group) { vEventGroupDelete(_event_group); _event_group = nullptr; }
    _initialized = false;
    return ESP_OK;
}

/* ── commands ── */

esp_err_t SpeechRecognition::initModels()
{
#if !SR_ENABLE_MULTINET
    ESP_LOGW(TAG, "initModels: MultiNet disabled in this build");
    return ESP_ERR_NOT_SUPPORTED;
#endif

    srmodel_list_t *models = (srmodel_list_t *)_model_list;
    if (!models) return ESP_ERR_INVALID_STATE;
    if (_multinet) return ESP_OK;

    char *mn_name = esp_srmodel_filter(models, ESP_MN_PREFIX, ESP_MN_CHINESE);
    if (!mn_name) mn_name = esp_srmodel_filter(models, ESP_MN_PREFIX, NULL);
    if (!mn_name) {
        ESP_LOGE(TAG, "initModels: MultiNet model not found");
        return ESP_ERR_NOT_FOUND;
    }

    esp_mn_iface_t *mn = esp_mn_handle_from_name(mn_name);
    if (!mn) {
        ESP_LOGE(TAG, "initModels: MultiNet handle not found: %s", mn_name);
        return ESP_ERR_NOT_FOUND;
    }

    ESP_LOGI(TAG, "initModels: creating persistent MultiNet model=%s", mn_name);
    ESP_LOGI(TAG, "initModels: heap before create internal=%lu largest_internal=%lu psram=%lu",
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    size_t largest_internal = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    if (largest_internal < SR_MN_WARN_INTERNAL_HEAP) {
        ESP_LOGE(TAG, "initModels: skip MultiNet create, internal heap too low largest_internal=%lu min=%u",
                 (unsigned long)largest_internal, (unsigned)SR_MN_WARN_INTERNAL_HEAP);
        return ESP_ERR_NO_MEM;
    }

    model_iface_data_t *mn_data = mn->create(mn_name, 6000);
    if (!mn_data) {
        ESP_LOGE(TAG, "initModels: MultiNet create failed: %s", mn_name);
        return ESP_ERR_NO_MEM;
    }

    _multinet = mn_data;
    if (!_command_phrases.empty()) {
        if (!update_mn_command_phrases(mn, mn_data, _command_phrases)) {
            ESP_LOGE(TAG, "initModels: command phrase update failed");
            mn->destroy(mn_data);
            _multinet = nullptr;
            return ESP_FAIL;
        }
        _mn_commands_allocated = true;
    } else {
        esp_mn_error_t *err = esp_mn_commands_update_from_sdkconfig(mn, mn_data);
        if (err && err->num > 0) {
            ESP_LOGW(TAG, "initModels: sdkconfig commands rejected %d phrases", err->num);
        }
        _mn_commands_allocated = true;
        if (mn->print_active_speech_commands) {
            mn->print_active_speech_commands(mn_data);
        }
    }
    if (mn->clean) {
        mn->clean(mn_data);
    }

    int mn_chunk = mn->get_samp_chunksize(mn_data);
    int mn_chunk_num = mn->get_samp_chunknum(mn_data);
    int mn_rate = mn->get_samp_rate(mn_data);
    ESP_LOGI(TAG, "initModels: persistent MN chunk=%d chunk_num=%d rate=%d heap internal=%lu largest_internal=%lu psram=%lu",
             mn_chunk, mn_chunk_num, mn_rate,
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

    esp_afe_sr_iface_t *afe_iface = (esp_afe_sr_iface_t *)_afe_iface;
    esp_afe_sr_data_t *afe = (esp_afe_sr_data_t *)_afe_data;
    if (afe_iface && afe) {
        int afe_chunk = afe_iface->get_fetch_chunksize(afe);
        ESP_LOGI(TAG, "initModels: AFE fetch chunk=%d, MN chunk=%d", afe_chunk, mn_chunk);
    }

    return ESP_OK;
}

esp_err_t SpeechRecognition::initAFE()
{
    if (_afe_data) return ESP_OK;
    srmodel_list_t *models = (srmodel_list_t *)_model_list;
    if (!models) return ESP_ERR_INVALID_STATE;

    afe_config_t *cfg = afe_config_init(SR_AFE_INPUT_FORMAT, models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
    if (!cfg) { ESP_LOGE(TAG, "afe_config_init"); return ESP_FAIL; }
#if SR_FORCE_NIHAOXIAOZHI_ONLY
    char *wn_name = select_wakenet_model(models);
    if (wn_name) {
        cfg->wakenet_model_name = wn_name;
        cfg->wakenet_model_name_2 = nullptr;
        ESP_LOGW(TAG, "WakeNet debug: force single wake word model=%s", cfg->wakenet_model_name);
    } else {
        ESP_LOGE(TAG, "WakeNet model not found in SR model partition");
    }
#endif
    ESP_LOGI(TAG, "AFE input format: %s", SR_AFE_INPUT_FORMAT);
    if (cfg->wakenet_model_name) {
        ESP_LOGI(TAG, "wakeword model in AFE config: %s", cfg->wakenet_model_name);
    }
    if (cfg->wakenet_model_name_2) {
        ESP_LOGI(TAG, "wakeword model in AFE config: %s", cfg->wakenet_model_name_2);
    }
    cfg->aec_init = false;
    cfg->afe_perferred_core = 0;
    cfg->afe_perferred_priority = 5;
    cfg->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;
    afe_config_check(cfg);
    ESP_LOGI(TAG, "AFE config: aec=%d se=%d vad=%d wake=%d mode=%d",
             cfg->aec_init, cfg->se_init, cfg->vad_init, cfg->wakenet_init, cfg->afe_mode);

    _afe_iface = (void *)esp_afe_handle_from_config(cfg);
    if (!_afe_iface) { free(cfg); ESP_LOGE(TAG, "handle_from_config"); return ESP_FAIL; }

    esp_afe_sr_iface_t *iface = (esp_afe_sr_iface_t *)_afe_iface;
    _afe_data = iface->create_from_config(cfg);
    free(cfg);
    if (!_afe_data) { ESP_LOGE(TAG, "create_from_config"); return ESP_FAIL; }

    ESP_LOGI(TAG, "AFE: feed=%d fetch=%d",
             iface->get_feed_chunksize((esp_afe_sr_data_t *)_afe_data),
             iface->get_fetch_chunksize((esp_afe_sr_data_t *)_afe_data));
    ESP_LOGI(TAG, "AFE channels: feed=%d fetch=%d sample_rate=%d",
             iface->get_feed_channel_num((esp_afe_sr_data_t *)_afe_data),
             iface->get_fetch_channel_num((esp_afe_sr_data_t *)_afe_data),
             iface->get_samp_rate((esp_afe_sr_data_t *)_afe_data));
    if (iface->print_pipeline) {
        iface->print_pipeline((esp_afe_sr_data_t *)_afe_data);
    }
    return ESP_OK;
}

void SpeechRecognition::destroyAFE()
{
    if (_afe_data) {
        esp_afe_sr_iface_t *iface = (esp_afe_sr_iface_t *)_afe_iface;
        if (iface) iface->destroy((esp_afe_sr_data_t *)_afe_data);
        _afe_data = nullptr;
    }
    _afe_iface = nullptr;
}

esp_err_t SpeechRecognition::setCommands(const std::vector<std::string>& cmds)
{
    _commands = cmds;
    _command_phrases.clear();
    ESP_LOGI(TAG, "setCommands: count=%d", (int)cmds.size());
    for (int i = 0; i < (int)cmds.size(); i++) {
        ESP_LOGI(TAG, "setCommands: cmd[%d]=%s", i, cmds[i].c_str());
    }
    return ESP_OK;
}

esp_err_t SpeechRecognition::setCommandPhrases(const std::vector<SrCommandPhrase>& cmds)
{
    _command_phrases = cmds;
    _commands.clear();
    ESP_LOGI(TAG, "setCommandPhrases: count=%d", (int)cmds.size());
    for (int i = 0; i < (int)cmds.size(); i++) {
        ESP_LOGI(TAG, "setCommandPhrases: [%d] id=%d phrase=%s label=%s",
                 i, cmds[i].command_id, cmds[i].phrase.c_str(), cmds[i].label.c_str());
    }

    if (_multinet) {
        char *mn_name = esp_srmodel_filter((srmodel_list_t *)_model_list, ESP_MN_PREFIX, NULL);
        esp_mn_iface_t *mn = mn_name ? esp_mn_handle_from_name(mn_name) : nullptr;
        if (mn && update_mn_command_phrases(mn, (model_iface_data_t *)_multinet, _command_phrases)) {
            _mn_commands_allocated = true;
            return ESP_OK;
        }
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t SpeechRecognition::addCommand(const std::string& command)
{
    _commands.push_back(command);
    return setCommands(_commands);
}

esp_err_t SpeechRecognition::clearCommands()
{
    _commands.clear();
    _command_phrases.clear();
    if (_multinet) {
        esp_mn_commands_clear();
        esp_mn_commands_update();
    }
    return ESP_OK;
}

esp_err_t SpeechRecognition::recognizeWavFile(const char *path, std::string *out_text, int *out_command_id)
{
    if (!path || !out_text) return ESP_ERR_INVALID_ARG;
    ESP_LOGI(TAG, "recognizeWavFile: begin path=%s initialized=%d running=%d multinet=%p",
             path, _initialized, _running, _multinet);
#if !SR_ENABLE_MULTINET
    out_text->clear();
    *out_text = "MultiNet7 is disabled; AFE/WakeNet only";
    if (out_command_id) *out_command_id = -1;
    ESP_LOGW(TAG, "recognizeWavFile: MultiNet disabled to avoid MN7 model_create crash");
    return ESP_ERR_NOT_SUPPORTED;
#endif
    if (!_initialized) {
        ESP_LOGE(TAG, "recognizeWavFile: SR is not initialized");
        return ESP_ERR_INVALID_STATE;
    }
    if (_running) {
        ESP_LOGE(TAG, "recognizeWavFile: SR live recognition is running");
        return ESP_ERR_INVALID_STATE;
    }

    out_text->clear();
    if (out_command_id) *out_command_id = -1;

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        ESP_LOGE(TAG, "open failed: %s", path);
        return ESP_ERR_NOT_FOUND;
    }
    ESP_LOGI(TAG, "recognizeWavFile: file opened");

    sr_wav_info_t wav = {};
    if (!parse_wav_info(fp, &wav) ||
        wav.audio_format != 1 ||
        wav.sample_rate != SR_SAMPLE_RATE ||
        wav.bits_per_sample != 16 ||
        wav.channels < 1) {
        fclose(fp);
        ESP_LOGE(TAG, "unsupported WAV: %s (fmt=%u ch=%u rate=%lu bits=%u data=%lu)",
                 path, wav.audio_format, wav.channels, (unsigned long)wav.sample_rate,
                 wav.bits_per_sample, (unsigned long)wav.data_size);
        char msg[128];
        snprintf(msg, sizeof(msg), "Unsupported WAV: fmt=%u ch=%u rate=%lu bits=%u",
                 wav.audio_format, wav.channels, (unsigned long)wav.sample_rate,
                 wav.bits_per_sample);
        *out_text = msg;
        return ESP_ERR_NOT_SUPPORTED;
    }

    esp_mn_iface_t *mn = nullptr;
    char *n = esp_srmodel_filter((srmodel_list_t *)_model_list, ESP_MN_PREFIX, NULL);
    if (n) mn = esp_mn_handle_from_name(n);
    if (!mn) {
        *out_text = "MultiNet handle not found";
        ESP_LOGE(TAG, "recognizeWavFile: MultiNet handle not found, model=%s", n ? n : "(none)");
        fclose(fp);
        return ESP_ERR_NOT_SUPPORTED;
    }

    if (!_multinet) {
        esp_err_t model_ret = initModels();
        if (model_ret != ESP_OK) {
            *out_text = "MultiNet init failed";
            fclose(fp);
            return model_ret;
        }
    }

    model_iface_data_t *mn_data = (model_iface_data_t *)_multinet;
    ESP_LOGI(TAG, "recognizeWavFile: using persistent MultiNet model=%s data=%p", n, mn_data);
    if (mn->print_active_speech_commands) {
        mn->print_active_speech_commands(mn_data);
    }
    ESP_LOGI(TAG, "recognizeWavFile: heap before file AFE internal=%lu largest_internal=%lu psram=%lu",
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    int mn_chunk = mn->get_samp_chunksize(mn_data);
    int mn_chunk_num = mn->get_samp_chunknum(mn_data);
    int mn_rate = mn->get_samp_rate(mn_data);
    if (mn_chunk_num <= 0 && mn->clean) {
        ESP_LOGW(TAG, "recognizeWavFile: persistent MN chunk_num is 0, cleaning and rechecking");
        mn->clean(mn_data);
        mn_chunk = mn->get_samp_chunksize(mn_data);
        mn_chunk_num = mn->get_samp_chunknum(mn_data);
        mn_rate = mn->get_samp_rate(mn_data);
    }
    ESP_LOGI(TAG, "recognizeWavFile: %s fmt=%u ch=%u rate=%lu bits=%u data=%lu mn_chunk=%d",
             path, wav.audio_format, wav.channels, (unsigned long)wav.sample_rate,
             wav.bits_per_sample, (unsigned long)wav.data_size,
             mn_chunk);
    ESP_LOGI(TAG, "recognizeWavFile: mn_chunk_num=%d mn_rate=%d duration_ms=%lu",
             mn_chunk_num, mn_rate, (unsigned long)(wav.data_size / (wav.channels * 2) * 1000 / wav.sample_rate));
    if (mn_chunk <= 0 || mn_rate != SR_SAMPLE_RATE) {
        *out_text = "MultiNet7 file recognition is not ready";
        ESP_LOGE(TAG, "recognizeWavFile: invalid MultiNet config chunk=%d chunk_num=%d rate=%d",
                 mn_chunk, mn_chunk_num, mn_rate);
        fclose(fp);
        return ESP_ERR_NOT_SUPPORTED;
    }

    srmodel_list_t *models = (srmodel_list_t *)_model_list;
    afe_config_t *afe_cfg = afe_config_init("M", models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
    if (!afe_cfg) {
        *out_text = "Offline AFE config failed";
        fclose(fp);
        return ESP_FAIL;
    }
    afe_cfg->aec_init = false;
    afe_cfg->wakenet_init = false;
    afe_cfg->vad_init = false;
    afe_cfg->afe_perferred_core = 0;
    afe_cfg->afe_perferred_priority = 5;
    afe_cfg->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;
    afe_config_check(afe_cfg);

    esp_afe_sr_iface_t *offline_iface = (esp_afe_sr_iface_t *)esp_afe_handle_from_config(afe_cfg);
    esp_afe_sr_data_t *offline_afe = offline_iface ? offline_iface->create_from_config(afe_cfg) : nullptr;
    free(afe_cfg);
    if (!offline_iface || !offline_afe) {
        *out_text = "Offline AFE create failed";
        ESP_LOGE(TAG, "recognizeWavFile: offline AFE create failed");
        fclose(fp);
        return ESP_FAIL;
    }

    int afe_feed_chunk = offline_iface->get_feed_chunksize(offline_afe);
    int afe_fetch_chunk = offline_iface->get_fetch_chunksize(offline_afe);
    int afe_feed_ch = offline_iface->get_feed_channel_num(offline_afe);
    int afe_fetch_ch = offline_iface->get_fetch_channel_num(offline_afe);
    int afe_rate = offline_iface->get_samp_rate(offline_afe);
    ESP_LOGI(TAG, "recognizeWavFile: offline AFE feed=%d fetch=%d feed_ch=%d fetch_ch=%d rate=%d",
             afe_feed_chunk, afe_fetch_chunk, afe_feed_ch, afe_fetch_ch, afe_rate);
    if (afe_feed_chunk <= 0 || afe_fetch_chunk <= 0 || afe_feed_ch <= 0 || afe_rate != SR_SAMPLE_RATE) {
        *out_text = "Offline AFE sample config mismatch";
        ESP_LOGE(TAG, "recognizeWavFile: invalid offline AFE config feed=%d fetch=%d feed_ch=%d rate=%d",
                 afe_feed_chunk, afe_fetch_chunk, afe_feed_ch, afe_rate);
        offline_iface->destroy(offline_afe);
        fclose(fp);
        return ESP_ERR_NOT_SUPPORTED;
    }

    int16_t *file_buf = (int16_t *)heap_caps_calloc(afe_feed_chunk * wav.channels, sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int16_t *afe_in = (int16_t *)heap_caps_calloc(afe_feed_chunk * afe_feed_ch, sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!file_buf || !afe_in) {
        ESP_LOGE(TAG, "recognizeWavFile: alloc PCM buffers failed internal=%lu psram=%lu",
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        if (file_buf) heap_caps_free(file_buf);
        if (afe_in) heap_caps_free(afe_in);
        offline_iface->destroy(offline_afe);
        fclose(fp);
        return ESP_ERR_NO_MEM;
    }

    if (fseek(fp, wav.data_offset, SEEK_SET) != 0) {
        heap_caps_free(file_buf);
        heap_caps_free(afe_in);
        offline_iface->destroy(offline_afe);
        fclose(fp);
        return ESP_FAIL;
    }
    int remaining_samples = (int)(wav.data_size / sizeof(int16_t));
    int silence_chunks = 20;
    int chunk_index = 0;
    esp_err_t ret = ESP_ERR_NOT_FOUND;

    while (remaining_samples > 0 || silence_chunks-- > 0) {
        memset(file_buf, 0, afe_feed_chunk * wav.channels * sizeof(int16_t));
        memset(afe_in, 0, afe_feed_chunk * afe_feed_ch * sizeof(int16_t));

        int frames = 0;
        if (remaining_samples > 0) {
            int samples_per_frame = wav.channels;
            int available_frames = remaining_samples / samples_per_frame;
            frames = available_frames > afe_feed_chunk ? afe_feed_chunk : available_frames;
            if (frames > 0) {
                size_t rd = fread(file_buf, sizeof(int16_t), (size_t)frames * samples_per_frame, fp);
                frames = (int)(rd / samples_per_frame);
                remaining_samples -= (int)rd;
            }
        }

        if (frames <= 0 && remaining_samples <= 0 && silence_chunks >= 0) {
            frames = afe_feed_chunk;
        }

        for (int i = 0; i < frames && i < afe_feed_chunk; i++) {
            int16_t sample = (wav.channels == 1) ? file_buf[i] : file_buf[i * wav.channels];
            afe_in[i * afe_feed_ch] = sample;
        }

        offline_iface->feed(offline_afe, afe_in);
        afe_fetch_result_t *res = offline_iface->fetch_with_delay ?
                                  offline_iface->fetch_with_delay(offline_afe, pdMS_TO_TICKS(100)) :
                                  offline_iface->fetch(offline_afe);
        if (!res || res->ret_value != 0 || !res->data || res->data_size <= 0) {
            if ((chunk_index % 20) == 0) {
                ESP_LOGI(TAG, "recognizeWavFile: afe chunk=%d frames=%d remaining_samples=%d ret=%d data_size=%d",
                         chunk_index, frames, remaining_samples,
                         res ? res->ret_value : -999, res ? res->data_size : 0);
            }
            chunk_index++;
            continue;
        }

        esp_mn_state_t s = mn->detect(mn_data, res->data);
        if ((chunk_index % 20) == 0 || s != ESP_MN_STATE_DETECTING) {
            ESP_LOGI(TAG, "recognizeWavFile: afe chunk=%d frames=%d remaining_samples=%d silence_left=%d data_size=%d state=%d vad=%d",
                     chunk_index, frames, remaining_samples, silence_chunks, res->data_size, s, res->vad_state);
        }
        chunk_index++;
        if (s == ESP_MN_STATE_DETECTED) {
            esp_mn_results_t *r = mn->get_results(mn_data);
            if (r && r->num > 0) {
                int cid = r->command_id[0];
                ESP_LOGI(TAG, "detect: cid=%d string=%s raw=%s prob=%.3f",
                         cid, r->string, r->raw_string, r->prob[0]);
                int local_cid = cid - 1;
                if (local_cid >= 0 && local_cid < (int)_commands.size()) {
                    _last_command_id = local_cid;
                    _last_command = _commands[local_cid];
                    *out_text = _last_command;
                    if (out_command_id) *out_command_id = local_cid;
                    ret = ESP_OK;
                } else if (r->string[0]) {
                    _last_command_id = cid;
                    _last_command = r->string;
                    *out_text = _last_command;
                    if (out_command_id) *out_command_id = cid;
                    ret = ESP_OK;
                    ESP_LOGW(TAG, "detect: cid %d is outside local command table, using result string", cid);
                } else {
                    ESP_LOGW(TAG, "detect: cid %d is outside local command table and string is empty", cid);
                }
                break;
            }
            ESP_LOGW(TAG, "recognizeWavFile: detected state but empty result");
        } else if (s == ESP_MN_STATE_TIMEOUT && remaining_samples <= 0) {
            break;
        }
    }

    heap_caps_free(file_buf);
    heap_caps_free(afe_in);
    offline_iface->destroy(offline_afe);
    fclose(fp);
    if (ret == ESP_ERR_NOT_FOUND) {
        ESP_LOGW(TAG, "recognizeWavFile: no command recognized in %s chunks=%d", path, chunk_index);
    } else {
        ESP_LOGI(TAG, "recognizeWavFile: done ret=%s text=%s command_id=%d chunks=%d",
                 esp_err_to_name(ret), out_text->c_str(), out_command_id ? *out_command_id : -1, chunk_index);
    }
    return ret;
}

/* ── feed task ── */

void SpeechRecognition::feedTask(void *arg)
{
    SpeechRecognition *sr = (SpeechRecognition *)arg;
    auto *iface = (esp_afe_sr_iface_t *)sr->_afe_iface;
    auto *afe   = (esp_afe_sr_data_t   *)sr->_afe_data;
    if (!iface || !afe) {
        ESP_LOGE(TAG, "feedTask: AFE is not ready iface=%p afe=%p", iface, afe);
        sr->_feed_task = nullptr;
        vTaskDelete(NULL);
        return;
    }
    int chunk   = iface->get_feed_chunksize(afe);
    int feed_ch = iface->get_feed_channel_num(afe);
    if (feed_ch <= 0) {
        ESP_LOGE(TAG, "feedTask: invalid AFE feed channels=%d", feed_ch);
        sr->_feed_task = nullptr;
        vTaskDelete(NULL);
        return;
    }

    size_t stereo_bytes = chunk * sizeof(int16_t) * SR_MIC_CHANNELS;
    size_t afe_bytes    = chunk * sizeof(int16_t) * feed_ch;
    int16_t *stereo = (int16_t *)heap_caps_malloc(stereo_bytes, MALLOC_CAP_SPIRAM);
    int16_t *afe_in = (int16_t *)heap_caps_malloc(afe_bytes, MALLOC_CAP_SPIRAM);
    if (!stereo || !afe_in) {
        if(stereo)heap_caps_free(stereo);
        if(afe_in)heap_caps_free(afe_in);
        sr->_feed_task = nullptr;
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "feedTask: chunk=%d codec_ch=%d afe_feed_ch=%d stack_hwm=%u",
             chunk, SR_MIC_CHANNELS, feed_ch, (unsigned)uxTaskGetStackHighWaterMark(NULL));

    uint32_t feed_full_count = 0;
    TickType_t last_feed_summary = xTaskGetTickCount();

    while (sr->_running) {
        size_t rd = 0;
        if (bsp_extra_i2s_read(stereo, stereo_bytes, &rd, pdMS_TO_TICKS(SR_FEED_TIMEOUT_MS)) != ESP_OK || rd < stereo_bytes) {
            if (rd == 0) memset(stereo, 0, stereo_bytes);
        }
        memset(afe_in, 0, afe_bytes);
        for (int i = 0; i < chunk; i++) {
            afe_in[i * feed_ch] = stereo[i * SR_MIC_CHANNELS];
            if (feed_ch > 1) {
                afe_in[i * feed_ch + 1] = 0;
            }
        }
        int feed_ret = iface->feed(afe, afe_in);
        if (feed_ret < 0) {
            feed_full_count++;
        }
        TickType_t now = xTaskGetTickCount();
        if (feed_full_count > 0 && (now - last_feed_summary) >= pdMS_TO_TICKS(2000)) {
            ESP_LOGW(TAG, "AFE feed busy/full count=%lu", (unsigned long)feed_full_count);
            feed_full_count = 0;
            last_feed_summary = now;
        }

        float sum = 0;
        for (int i = 0; i < chunk; i++) { float s = afe_in[i * feed_ch]/32768.0f; sum += s*s; }
        sr->_vad_level = sqrtf(sum/chunk) * 8.0f;
        if (sr->_vad_level > 1.0f) sr->_vad_level = 1.0f;
    }
    heap_caps_free(stereo); heap_caps_free(afe_in);
    sr->_feed_task = nullptr;
    vTaskDelete(NULL);
}

/* ── detect task ── */

void SpeechRecognition::detectTask(void *arg)
{
    SpeechRecognition *sr = (SpeechRecognition *)arg;
    auto *iface = (esp_afe_sr_iface_t *)sr->_afe_iface;
    auto *afe   = (esp_afe_sr_data_t   *)sr->_afe_data;
    if (!iface || !afe) {
        ESP_LOGE(TAG, "detectTask: AFE is not ready iface=%p afe=%p", iface, afe);
        xEventGroupSetBits(sr->_event_group, SR_EVENT_DETECT_READY);
        sr->_detect_task = nullptr;
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "detectTask: start stack_hwm=%u", (unsigned)uxTaskGetStackHighWaterMark(NULL));
    bool cloud_stream_mode = sr->_cloud_stream_mode;

    esp_mn_iface_t *mn = nullptr;
    model_iface_data_t *mn_data = nullptr;
    bool mn_commands_allocated = false;
    bool mn_ready = false;

#if SR_ENABLE_MULTINET
    char *n = nullptr;
    if (!cloud_stream_mode) {
        n = esp_srmodel_filter((srmodel_list_t *)sr->_model_list, ESP_MN_PREFIX, ESP_MN_CHINESE);
        if (!n) n = esp_srmodel_filter((srmodel_list_t *)sr->_model_list, ESP_MN_PREFIX, NULL);
        if (n) {
            mn = esp_mn_handle_from_name(n);
        }
    }
    if (cloud_stream_mode) {
        ESP_LOGI(TAG, "detectTask: cloud stream mode, skip MultiNet");
        mn_ready = false;
    } else if (mn) {
        ESP_LOGI(TAG, "detectTask: creating local MultiNet model=%s", n);
        ESP_LOGI(TAG, "detectTask: heap before MN create internal=%lu largest_internal=%lu psram=%lu",
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        mn_data = mn->create(n, 6000);
        if (mn_data) {
            bool commands_ok = false;
            if (!sr->_command_phrases.empty()) {
                commands_ok = update_mn_command_phrases(mn, mn_data, sr->_command_phrases);
            } else {
                esp_mn_error_t *err = esp_mn_commands_update_from_sdkconfig(mn, mn_data);
                commands_ok = !(err && err->num > 0);
                if (err && err->num > 0) {
                    ESP_LOGW(TAG, "detectTask: sdkconfig commands rejected %d phrases", err->num);
                }
                if (commands_ok && mn->print_active_speech_commands) {
                    mn->print_active_speech_commands(mn_data);
                }
            }
            mn_commands_allocated = commands_ok;
            if (commands_ok && mn->clean) {
                mn->clean(mn_data);
            }

            int mn_chunk = mn->get_samp_chunksize(mn_data);
            int mn_chunk_num = mn->get_samp_chunknum(mn_data);
            int mn_rate = mn->get_samp_rate(mn_data);
            mn_ready = (commands_ok && mn_chunk > 0 && mn_rate == SR_SAMPLE_RATE);
            ESP_LOGI(TAG, "detectTask: MN model=%s chunk=%d chunk_num=%d rate=%d commands=%d ready=%d",
                     n, mn_chunk, mn_chunk_num, mn_rate, commands_ok, mn_ready);
            if (mn_ready && mn->set_det_threshold) {
                int threshold_ret = mn->set_det_threshold(mn_data, SR_MN_COMMAND_THRESHOLD);
                ESP_LOGI(TAG, "detectTask: MN command threshold=%.2f ret=%d",
                         SR_MN_COMMAND_THRESHOLD, threshold_ret);
            }
            int afe_chunk = iface->get_fetch_chunksize(afe);
            if (afe_chunk != mn_chunk) {
                ESP_LOGW(TAG, "detectTask: AFE fetch chunk=%d differs from MN chunk=%d",
                         afe_chunk, mn_chunk);
            }
        } else {
            ESP_LOGE(TAG, "detectTask: MultiNet create failed: %s", n);
        }
    } else {
        ESP_LOGE(TAG, "detectTask: MultiNet handle not found: %s", n ? n : "(none)");
    }
#else
    ESP_LOGW(TAG, "detectTask: MultiNet disabled; WakeNet-only mode");
#endif
    xEventGroupSetBits(sr->_event_group, SR_EVENT_DETECT_READY);

    bool listening = cloud_stream_mode;
    TickType_t timeout = pdMS_TO_TICKS(CONFIG_SR_WAKE_WORD_TIMEOUT_MS), wt = 0;
    TickType_t last_detect_log = 0;
    ESP_LOGI(TAG, "detectTask: continuous command idle timeout=%d ms", CONFIG_SR_WAKE_WORD_TIMEOUT_MS);

    while (sr->_running) {
        afe_fetch_result_t *res = iface->fetch(afe);
        if (!res || res->ret_value != 0) { vTaskDelay(pdMS_TO_TICKS(2)); continue; }

        if (cloud_stream_mode) {
            if (res->data && res->data_size > 0 && sr->_audio_callback) {
                sr->_audio_callback(res->data, (size_t)res->data_size);
            }
            vTaskDelay(pdMS_TO_TICKS(1));
            continue;
        }

        /* wake word */
        if (res->wakeup_state == WAKENET_DETECTED) {
            ESP_LOGI(TAG, "wakeword detected");
            ESP_LOGI(TAG, "model index:%d, word index:%d",
                     res->wakenet_model_index, res->wake_word_index);
            ESP_LOGI(TAG, "-----------LISTENING-----------");
            if (!mn_ready) {
                ESP_LOGI(TAG, "local command recognition disabled; wake word will start cloud session");
            } else if (mn && mn->clean) {
                mn->clean(mn_data);
            }
            sr->processWakeup(res->wakeup_state, res->wakenet_model_index, res->wake_word_index);
            if (res->raw_data_channels == 1) {
                listening = true;
            } else {
                ESP_LOGI(TAG, "detectTask: waiting channel verification raw_ch=%d",
                         res->raw_data_channels);
            }
            wt = xTaskGetTickCount();
            last_detect_log = wt;
        } else if (res->raw_data_channels > 1 && res->wakeup_state == WAKENET_CHANNEL_VERIFIED) {
            ESP_LOGI(TAG, "AFE_FETCH_CHANNEL_VERIFIED, channel index:%d", res->trigger_channel_id);
            listening = true;
            wt = xTaskGetTickCount();
            last_detect_log = wt;
        }

        /* command */
        if (listening && mn_ready && mn && mn_data && res->data && res->data_size > 0) {
            if (sr->_audio_callback) {
                sr->_audio_callback(res->data, (size_t)res->data_size);
            }
            esp_mn_state_t s = mn->detect(mn_data, res->data);
            if (s == ESP_MN_STATE_DETECTING) {
                TickType_t now = xTaskGetTickCount();
                if ((now - last_detect_log) >= pdMS_TO_TICKS(1000)) {
                    ESP_LOGI(TAG, "detectTask: MN detecting elapsed=%lu ms",
                             (unsigned long)((now - wt) * portTICK_PERIOD_MS));
                    last_detect_log = now;
                }
            } else if (s == ESP_MN_STATE_DETECTED) {
                esp_mn_results_t *r = mn->get_results(mn_data);
                if (r && r->num > 0) {
                    ESP_LOGI(TAG, "TOP 1, command_id:%d phrase_id:%d string:%s prob:%f",
                             r->command_id[0], r->phrase_id[0], r->string, r->prob[0]);
                    sr->processDetect(r->command_id[0]);
                    if (mn->clean) {
                        mn->clean(mn_data);
                    }
                    listening = true;
                    wt = xTaskGetTickCount();
                    last_detect_log = wt;
                    ESP_LOGI(TAG, "-----------CONTINUE LISTENING-----------");
                }
            } else if (s == ESP_MN_STATE_TIMEOUT) {
                esp_mn_results_t *r = mn->get_results(mn_data);
                ESP_LOGI(TAG, "detectTask: MN timeout string:%s, keep listening until software timeout",
                         (r && r->string) ? r->string : "");
                if (mn->clean) {
                    mn->clean(mn_data);
                }
                last_detect_log = xTaskGetTickCount();
            }
        }

        /* timeout */
        if (listening && (xTaskGetTickCount() - wt) >= timeout) {
            ESP_LOGI(TAG, "detectTask: software command timeout elapsed=%lu ms",
                     (unsigned long)((xTaskGetTickCount() - wt) * portTICK_PERIOD_MS));
            listening = false;
            if (mn && mn_data && mn->clean) {
                mn->clean(mn_data);
            }
            if (iface->enable_wakenet) {
                iface->enable_wakenet(afe);
            }
            ESP_LOGI(TAG, "-----------awaits to be waken up-----------");
            xEventGroupSetBits(sr->_event_group, SR_EVENT_TIMEOUT);
            if (sr->_callback) sr->_callback(SR_EVT_TIMEOUT, "", sr->_vad_level);
        }

        vTaskDelay(pdMS_TO_TICKS(1));
    }
    if (mn_data) {
        mn->destroy(mn_data);
        mn_data = nullptr;
    }
    if (mn_commands_allocated) {
        esp_mn_commands_free();
    }
    sr->_detect_task = nullptr;
    vTaskDelete(NULL);
}

/* ── internal ── */

void SpeechRecognition::processWakeup(int ws, int model_index, int word_index)
{
    if (ws == WAKENET_DETECTED) {
        ESP_LOGI(TAG, "*** WAKE WORD model=%d word=%d ***", model_index, word_index);
        xEventGroupSetBits(_event_group, SR_EVENT_WAKEUP);
        if (_callback) {
            char msg[64];
            snprintf(msg, sizeof(msg), "Wake word %d detected", model_index);
            _callback(SR_EVT_WAKEUP, msg, _vad_level);
        }
    }
}

void SpeechRecognition::processDetect(int cid)
{
    for (const auto& cmd : _command_phrases) {
        if (cmd.command_id == cid) {
            _last_command_id = cid;
            _last_command = cmd.label.empty() ? cmd.phrase : cmd.label;
            ESP_LOGI(TAG, "*** COMMAND [%d] %s ***", cid, _last_command.c_str());
            xEventGroupSetBits(_event_group, SR_EVENT_COMMAND);
            if (_callback) _callback(SR_EVT_COMMAND, _last_command, _vad_level);
            return;
        }
    }

    if (cid >= 0 && cid < (int)_commands.size()) {
        _last_command_id = cid;  _last_command = _commands[cid];
        ESP_LOGI(TAG, "*** COMMAND [%d] %s ***", cid, _last_command.c_str());
        xEventGroupSetBits(_event_group, SR_EVENT_COMMAND);
        if (_callback) _callback(SR_EVT_COMMAND, _last_command, _vad_level);
    }
}
